#include "AuditRules.h"

#include <AuditKinds.h>
#include <PlayerCopyHealth.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace AuditRules
{
namespace
{
//! Where a weapon's numbers (AuditKinds::kPlayerGrip) hold its turn, and after it its size.
constexpr size_t cGripTurnAt = 3;
constexpr size_t cGripSizeAt = 7;

/**
 * Hold a coordinate a game reported within kFarthestImpactUnits, so a broken report cannot overflow what is worked out from it.
 *
 * @param aUnits The coordinate, in game units.
 * @return It, held.
 */
int64_t HeldUnits(const int64_t aUnits) noexcept
{
    return std::clamp(aUnits, -kFarthestImpactUnits, kFarthestImpactUnits);
}
} // namespace

/**
 * Judge a game's hour against the server's.
 *
 * @param aHourThousandths The game's hour, in thousandths of an hour.
 * @param aInSharedSkip Whether a shared skip runs in that game: it then keeps its own clock on purpose.
 * @param aServerHour The server's hour at that moment.
 * @return The verdict.
 */
Verdict JudgeGameTime(const int64_t aHourThousandths, const bool aInSharedSkip, const float aServerHour) noexcept
{
    if (aInSharedSkip)
        return Verdict::kOnPurpose;
    // Across midnight, 23.95 and 0.02 are close.
    const float cApart = std::fmod(std::fabs(static_cast<float>(aHourThousandths) / 1000.f - aServerHour), 24.f);
    const float cAround = std::min(cApart, 24.f - cApart);
    return cAround > kGameTimeApartHours ? Verdict::kDiffers : Verdict::kAgrees;
}

/**
 * Judge a party member's weather against its leader's.
 *
 * @param acMember What the member's game shows.
 * @param acLeader What the leader's game shows.
 * @return The verdict; nothing when the two are not under one sky (indoors, or in different worlds).
 */
std::optional<Verdict> JudgeWeather(const WeatherSeen& acMember, const WeatherSeen& acLeader) noexcept
{
    if (acMember.Indoors || acLeader.Indoors || acMember.World != acLeader.World)
        return std::nullopt;
    if (acMember.MapWeather || acLeader.MapWeather)
        return Verdict::kOnPurpose;
    return acMember.Weather == acLeader.Weather ? Verdict::kAgrees : Verdict::kDiffers;
}

/**
 * Judge an NPC's cell in one game against its owner's game.
 *
 * @param aOwnerCell The cell in the owner's game (a packed GameId; outdoors, the world counts, not the cell).
 * @param aOwnerWorld The world in the owner's game, 0 indoors.
 * @param aCopyCell The cell in the other game.
 * @param aCopyWorld The world in the other game, 0 indoors.
 * @return The verdict: outdoors the same world agrees, indoors the same cell.
 */
Verdict JudgeCell(const uint64_t aOwnerCell, const uint64_t aOwnerWorld, const uint64_t aCopyCell, const uint64_t aCopyWorld) noexcept
{
    // Outdoors a copy trails its owner across cell borders; only another world, or indoors against outdoors, is elsewhere.
    if (aOwnerWorld != 0 || aCopyWorld != 0)
        return aOwnerWorld == aCopyWorld ? Verdict::kAgrees : Verdict::kDiffers;
    return aOwnerCell == aCopyCell ? Verdict::kAgrees : Verdict::kDiffers;
}

/**
 * Judge whether a game shows an NPC as it should.
 *
 * @param acFacts What the server knows.
 * @return The verdict; nothing while things settle.
 */
std::optional<Verdict> JudgeExistence(const ExistenceFacts& acFacts) noexcept
{
    if (!acFacts.Settled)
        return std::nullopt;
    if (acFacts.Expected)
        return acFacts.Shown ? Verdict::kAgrees : Verdict::kDiffers;
    if (!acFacts.Shown)
        return std::nullopt;
    // Outdoors a copy whose NPC left the game's cells waits at their edge on purpose; indoors one left behind a door is a mistake.
    return acFacts.Outdoors ? Verdict::kOnPurpose : Verdict::kDiffers;
}

/**
 * Find pairs of characters that look like one NPC twice: the same base, in one place, within kDoubleApart, run by different games.
 *
 * @param acBodies The characters (made in a game, not references every game shares).
 * @return Each pair once, the lower id first.
 */
std::vector<std::pair<uint32_t, uint32_t>> FindDoubles(const std::vector<Body>& acBodies) noexcept
{
    std::vector<std::pair<uint32_t, uint32_t>> pairs;
    for (size_t i = 0; i < acBodies.size(); ++i)
    {
        for (size_t j = i + 1; j < acBodies.size(); ++j)
        {
            const Body& cA = acBodies[i];
            const Body& cB = acBodies[j];
            if (cA.Base != cB.Base || cA.Place != cB.Place || cA.Owner == cB.Owner)
                continue;
            if (std::hypot(cA.X - cB.X, cA.Y - cB.Y, cA.Z - cB.Z) > kDoubleApart)
                continue;
            pairs.emplace_back(std::min(cA.Id, cB.Id), std::max(cA.Id, cB.Id));
        }
    }
    return pairs;
}

namespace
{
/** What legs or a pelvis height say for sure, with a band between where they say nothing. */
enum class Pose : uint8_t
{
    kUnsure,
    kStill,
    kWalking,
    kStanding,
    kSitting,
    kLying,
};

/**
 * Tell what a legs swing says for sure.
 *
 * @param aSpan How far the feet swung.
 * @return Still, walking, or unsure between the two.
 */
Pose LegsPose(const int64_t aSpan) noexcept
{
    if (static_cast<float>(aSpan) >= kLegsWalking)
        return Pose::kWalking;
    return static_cast<float>(aSpan) <= kLegsStill ? Pose::kStill : Pose::kUnsure;
}

/**
 * Tell what a pelvis height says for sure.
 *
 * @param aHeight The pelvis over the lower foot.
 * @return Standing, sitting, lying, or unsure between them.
 */
Pose PelvisPose(const int64_t aHeight) noexcept
{
    const float cHeight = static_cast<float>(aHeight);
    if (cHeight >= kPelvisStanding)
        return Pose::kStanding;
    if (cHeight >= kPelvisSittingLowest && cHeight <= kPelvisSittingHighest)
        return Pose::kSitting;
    return cHeight <= kPelvisLying ? Pose::kLying : Pose::kUnsure;
}

/**
 * Judge two poses: different only when both are sure.
 *
 * @param aOwner The owner's game's pose.
 * @param aCopy The other game's.
 * @return The verdict.
 */
Verdict JudgePoses(const Pose aOwner, const Pose aCopy) noexcept
{
    const bool cBothSure = aOwner != Pose::kUnsure && aCopy != Pose::kUnsure;
    return cBothSure && aOwner != aCopy ? Verdict::kDiffers : Verdict::kAgrees;
}

/**
 * Judge the first numbers of two lists, which must be the same; the caller made sure both have that many.
 *
 * @param acOwner The owner's game's numbers.
 * @param acCopy The other game's.
 * @param aCount How many are compared.
 * @return The verdict.
 */
Verdict JudgeSame(const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy, const size_t aCount) noexcept
{
    for (size_t i = 0; i < aCount; ++i)
        if (acOwner[i] != acCopy[i])
            return Verdict::kDiffers;
    return Verdict::kAgrees;
}

/**
 * Tell how many numbers a record of a kind needs to be judged.
 *
 * @param aKind The kind.
 * @return The fewest numbers.
 */
size_t FewestNumbersOf(const uint16_t aKind) noexcept
{
    switch (aKind)
    {
    case AuditKinds::kNpcCell: return 4;
    case AuditKinds::kNpcBody: return 3;
    case AuditKinds::kNpcHeld: return 5;
    case AuditKinds::kPlayerHeld: return 7;
    case AuditKinds::kPlayerGrip: return 8;
    case AuditKinds::kPlayerLook:
    case AuditKinds::kNpcLook: return 3;
    case AuditKinds::kPlayerWorn:
    case AuditKinds::kPlayerDressed:
    case AuditKinds::kPlayerHealth:
    case AuditKinds::kNpcWorn:
    case AuditKinds::kNpcDressed:
    case AuditKinds::kNpcWeaponShown:
    case AuditKinds::kNpcLegs: return 2;
    default: return 1;
    }
}

/**
 * Pack two numbers of a record, a mod and a base, into one GameId.
 *
 * @param acNumbers The record's numbers.
 * @param aIndex Where the mod is.
 * @return The packed GameId.
 */
uint64_t GameIdAt(const std::vector<int64_t>& acNumbers, const size_t aIndex) noexcept
{
    return static_cast<uint64_t>(static_cast<uint32_t>(acNumbers[aIndex])) << 32 | static_cast<uint32_t>(acNumbers[aIndex + 1]);
}

/**
 * Judge what an NPC holds: its hands and sheath alike, and with a weapon in the hand, the same one.
 * Which weapon is put away is judged by what the body shows (AuditKinds::kNpcWeaponShown): a copy can have none equipped until it draws.
 *
 * @param acOwner The owner's game's numbers (AuditKinds::kNpcHeld).
 * @param acCopy The other game's.
 * @return The verdict.
 */
Verdict JudgeHeld(const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept
{
    constexpr size_t cInHandAt = 2;
    constexpr size_t cEnd = 5;
    const bool cSameHands = std::equal(acOwner.begin() + cInHandAt, acOwner.begin() + cEnd, acCopy.begin() + cInHandAt);
    const bool cSameWeapon = GameIdAt(acOwner, 0) == GameIdAt(acCopy, 0);
    return cSameHands && (cSameWeapon || acOwner[cInHandAt] == 0) ? Verdict::kAgrees : Verdict::kDiffers;
}

/**
 * Judge what a player's copy holds: the same item in each hand, drawn or not alike, and a weapon drawn really in its hand.
 * What the player's own hand node shows is not asked: a headset's own body holds its weapon elsewhere.
 *
 * @param acOwner The player's own game's numbers (AuditKinds::kPlayerHeld).
 * @param acCopy The other game's.
 * @return The verdict.
 */
Verdict JudgePlayerHeld(const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept
{
    constexpr size_t cDrawnAt = 4;
    constexpr size_t cIsWeaponAt = 5;
    constexpr size_t cHandShowsAt = 6;
    const bool cSame = std::equal(acOwner.begin(), acOwner.begin() + cDrawnAt + 1, acCopy.begin());
    const bool cShouldShow = acOwner[cDrawnAt] != 0 && acOwner[cIsWeaponAt] != 0;
    return cSame && (!cShouldShow || acCopy[cHandShowsAt] != 0) ? Verdict::kAgrees : Verdict::kDiffers;
}

/**
 * Work out a player's health as a share of the most it can have, as its health bar shows it.
 * A copy is kept from going lower than its least health, so less than that counts as that in every game.
 *
 * @param acNumbers The record's numbers (AuditKinds::kPlayerHealth).
 * @return The share in hundredths, at most 100; none when the most is not above 0.
 */
std::optional<int64_t> HealthShare(const std::vector<int64_t>& acNumbers) noexcept
{
    if (acNumbers[1] <= 0)
        return std::nullopt;
    const auto cMost = static_cast<float>(acNumbers[1]);
    const float cHealth = std::max(static_cast<float>(acNumbers[0]), PlayerCopyHealth::LeastAtStart(cMost));
    return std::min<int64_t>(std::llround(100.f * cHealth / cMost), 100);
}

/**
 * Judge the health of a player's copy: the same share of its bar, but for a little.
 *
 * @param acOwner The player's own game's numbers (AuditKinds::kPlayerHealth).
 * @param acCopy The other game's.
 * @return The verdict; none when a game gives no most.
 */
std::optional<Verdict> JudgePlayerHealth(const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept
{
    const auto cOwner = HealthShare(acOwner);
    const auto cCopy = HealthShare(acCopy);
    if (!cOwner || !cCopy)
        return std::nullopt;
    return std::abs(*cOwner - *cCopy) <= kPlayerHealthApart ? Verdict::kAgrees : Verdict::kDiffers;
}

/**
 * Judge how a copy of an NPC looks: the same race, and a body of the same size but for a little.
 *
 * @param acOwner The owner's game's numbers (AuditKinds::kNpcLook).
 * @param acCopy The other game's.
 * @return The verdict.
 */
Verdict JudgeNpcLook(const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept
{
    constexpr size_t cSizeAt = 2;
    return GameIdAt(acOwner, 0) == GameIdAt(acCopy, 0) && std::abs(acOwner[cSizeAt] - acCopy[cSizeAt]) <= kSizeApart ? Verdict::kAgrees : Verdict::kDiffers;
}

/**
 * Judge how a weapon sits in the hand of a player's copy: where its player's own hand has it, turned alike and of the same size.
 *
 * @param acOwner The player's own game's numbers (AuditKinds::kPlayerGrip).
 * @param acCopy The other game's.
 * @return The verdict; none when a turn is missing.
 */
std::optional<Verdict> JudgeGrip(const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept
{
    const std::optional<int64_t> cDegrees = GripDegreesBetween(acOwner, acCopy);
    if (!cDegrees)
        return std::nullopt;
    const bool cInPlace = UnitsBetween(acOwner, acCopy).value_or(0) <= kGripApart;
    const bool cSameSize = std::abs(acOwner[cGripSizeAt] - acCopy[cGripSizeAt]) <= kGripSizeApart;
    return cInPlace && cSameSize && *cDegrees <= kGripTurnedDegrees ? Verdict::kAgrees : Verdict::kDiffers;
}
} // namespace

/**
 * Measure how far a weapon is turned in one game's hand from how it is turned in another's.
 *
 * @param acOne One game's numbers (AuditKinds::kPlayerGrip).
 * @param acOther The other's.
 * @return The degrees between them; none when either has too few numbers or no turn.
 */
std::optional<int64_t> GripDegreesBetween(const std::vector<int64_t>& acOne, const std::vector<int64_t>& acOther) noexcept
{
    if (acOne.size() <= cGripSizeAt || acOther.size() <= cGripSizeAt)
        return std::nullopt;
    double dot = 0.0;
    double oneSquared = 0.0;
    double otherSquared = 0.0;
    for (size_t i = cGripTurnAt; i < cGripSizeAt; ++i)
    {
        const auto cOne = static_cast<double>(acOne[i]);
        const auto cOther = static_cast<double>(acOther[i]);
        dot += cOne * cOther;
        oneSquared += cOne * cOne;
        otherSquared += cOther * cOther;
    }
    if (oneSquared == 0.0 || otherSquared == 0.0)
        return std::nullopt;
    // A quaternion and its opposite are the same turn.
    const double cHalfCosine = std::min(std::abs(dot) / std::sqrt(oneSquared * otherSquared), 1.0);
    constexpr double cDegreesPerRadian = 57.29577951308232;
    return std::llround(2.0 * std::acos(cHalfCosine) * cDegreesPerRadian);
}

/**
 * Judge a copy of an NPC or a player against its owner's game, for a kind every game reports for each one it shows (AuditKinds::IsCopyAgainstOwner).
 *
 * @param aKind The kind.
 * @param acOwner The owner's game's numbers.
 * @param acCopy The other game's numbers.
 * @return The verdict; nothing for a kind this does not judge, or numbers too few.
 */
std::optional<Verdict> JudgeCopyState(const uint16_t aKind, const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept
{
    if (acOwner.size() < FewestNumbersOf(aKind) || acCopy.size() < FewestNumbersOf(aKind))
        return std::nullopt;
    switch (aKind)
    {
    case AuditKinds::kNpcCell: return JudgeCell(GameIdAt(acOwner, 0), GameIdAt(acOwner, 2), GameIdAt(acCopy, 0), GameIdAt(acCopy, 2));
    case AuditKinds::kNpcLegs: return JudgePoses(LegsPose(acOwner[0]), LegsPose(acCopy[0]));
    case AuditKinds::kNpcPosture: return JudgePoses(PelvisPose(acOwner[0]), PelvisPose(acCopy[0]));
    case AuditKinds::kNpcKnock: return (acOwner[0] != 0) == (acCopy[0] != 0) ? Verdict::kAgrees : Verdict::kDiffers;
    // A fingerprint alone could match two different sets by chance; the count goes with it.
    case AuditKinds::kNpcWorn:
    case AuditKinds::kNpcDressed:
    case AuditKinds::kPlayerWorn:
    case AuditKinds::kPlayerDressed:
    case AuditKinds::kNpcWeaponShown: return JudgeSame(acOwner, acCopy, 2);
    case AuditKinds::kPlayerLook: return JudgeSame(acOwner, acCopy, 3);
    case AuditKinds::kPlayerDown: return JudgeSame(acOwner, acCopy, 1);
    case AuditKinds::kPlayerHealth: return JudgePlayerHealth(acOwner, acCopy);
    case AuditKinds::kPlayerHeld: return JudgePlayerHeld(acOwner, acCopy);
    case AuditKinds::kNpcLook: return JudgeNpcLook(acOwner, acCopy);
    case AuditKinds::kPlayerGrip: return JudgeGrip(acOwner, acCopy);
    case AuditKinds::kNpcMount: return JudgeSame(acOwner, acCopy, 1);
    case AuditKinds::kNpcHeld: return JudgeHeld(acOwner, acCopy);
    case AuditKinds::kNpcBody: return UnitsBetween(acOwner, acCopy).value_or(0) <= kBodyLiesUnits ? Verdict::kAgrees : Verdict::kDiffers;
    default: return std::nullopt;
    }
}

/**
 * List the plugins a record names something of: what someone holds, shows or wears, or a race.
 * A game without such a plugin has nothing to show for it, whatever its copy does.
 *
 * @param aKind The kind.
 * @param acNumbers The record's numbers.
 * @return The server's ids of the plugins; none for a kind that names no form, and never the game's master nor the mark of a form made at run time.
 */
std::vector<uint32_t> PluginsNamed(const uint16_t aKind, const std::vector<int64_t>& acNumbers) noexcept
{
    std::vector<uint32_t> plugins;
    const auto cAdd = [&plugins](const int64_t aPlugin)
    {
        // 0 stands for nothing held or worn, and for the game's master, which every game has.
        if (aPlugin != 0 && static_cast<uint32_t>(aPlugin) != AuditKinds::kMadeAtRunTime)
            plugins.push_back(static_cast<uint32_t>(aPlugin));
    };
    switch (aKind)
    {
    case AuditKinds::kPlayerHeld:
        if (acNumbers.size() > 2)
            cAdd(acNumbers[2]);
        [[fallthrough]];
    case AuditKinds::kNpcHeld:
    case AuditKinds::kNpcWeaponShown:
    case AuditKinds::kNpcLook:
    case AuditKinds::kPlayerLook:
        if (!acNumbers.empty())
            cAdd(acNumbers[0]);
        break;
    case AuditKinds::kNpcWorn:
    case AuditKinds::kPlayerWorn:
        // Each piece is a packed GameId, its plugin in the upper half.
        for (size_t i = AuditKinds::kWornPiecesAt; i < acNumbers.size(); ++i)
            cAdd(static_cast<int64_t>(static_cast<uint64_t>(acNumbers[i]) >> 32));
        break;
    default: break;
    }
    return plugins;
}

/**
 * Tell whether the clothes a copy shows (AuditKinds::kNpcDressed) are to be judged against its owner's.
 * A copy in other clothes shows others too, which is a difference in what it wears; one that wears something and shows nothing is naked whatever it wears.
 *
 * @param acOwnerWorn What the NPC wears in its owner's game (AuditKinds::kNpcWorn).
 * @param acCopyWorn What the copy wears.
 * @param acCopyShown What the copy's body shows (AuditKinds::kNpcDressed).
 * @return True when they are.
 */
bool IsDressJudged(const std::vector<int64_t>& acOwnerWorn, const std::vector<int64_t>& acCopyWorn, const std::vector<int64_t>& acCopyShown) noexcept
{
    const bool cNaked = !acCopyWorn.empty() && acCopyWorn[0] != 0 && !acCopyShown.empty() && acCopyShown[0] == 0;
    return cNaked || JudgeCopyState(AuditKinds::kNpcWorn, acOwnerWorn, acCopyWorn) == Verdict::kAgrees;
}

/**
 * Judge a party member's game against its leader's, for a kind each game reports of its quests (quest stages, scenes playing, quest items) or its world (doors, locks, containers, puzzles, the war).
 * A quest in one game only is on purpose: the leader's quests from before the party never travel, and a stage set in one game only is told as a missed stage set.
 * A scene playing in one game only differs; for a quest item the missing side is the count its game answered the server's ask with.
 * The world is compared only where both games show it, a puzzle's piece by its position alone; a war objective the member's game finished first is on purpose, as members follow the leader's war forward only.
 *
 * @param aKind The kind.
 * @param apLeader The leader's game's numbers; null when it has no such record.
 * @param apMember The member's game's numbers; null when it has none.
 * @return The verdict; nothing for a kind this does not judge, or when neither has the record.
 */
std::optional<Verdict> JudgeAgainstLeader(const uint16_t aKind, const std::vector<int64_t>* apLeader, const std::vector<int64_t>* apMember) noexcept
{
    if (!IsAgainstLeader(aKind) || (!apLeader && !apMember))
        return std::nullopt;
    // An object or a war one game shows and the other does not is not compared: the other player is elsewhere, or not in the war yet.
    if ((!apLeader || !apMember) && IsComparedWhereBothShow(aKind))
        return std::nullopt;
    if (!apLeader || !apMember)
        return aKind == AuditKinds::kQuestStage ? Verdict::kOnPurpose : Verdict::kDiffers;
    if (*apLeader == *apMember)
        return Verdict::kAgrees;
    // Its second number says only whether the mod keeps it the same.
    if (aKind == AuditKinds::kPuzzlePiece && !apLeader->empty() && !apMember->empty() && apLeader->front() == apMember->front())
        return Verdict::kAgrees;
    // A member's game follows the leader's war forward only: an objective it finished first stays finished there.
    if (aKind == AuditKinds::kWarObjective && !apLeader->empty() && !apMember->empty() && IsAheadInWar((*apMember)[0], (*apLeader)[0]))
        return Verdict::kOnPurpose;
    return Verdict::kDiffers;
}

/**
 * Tell whether a member's game is ahead of its leader's on a war objective: it has every flag the leader's has, and more.
 * A member's game follows the leader's war forward only, so an objective it finished first stays finished there, and its holds are left as they are.
 *
 * @param aMemberFlags The member's game's flags for the objective.
 * @param aLeaderFlags The leader's game's flags for it.
 * @return True when the member is ahead.
 */
bool IsAheadInWar(const int64_t aMemberFlags, const int64_t aLeaderFlags) noexcept
{
    return aMemberFlags != aLeaderFlags && (aMemberFlags & aLeaderFlags) == aLeaderFlags;
}

/**
 * Tell whether a kind is compared only where both games show it: the doors, containers and puzzles of a cell both players are in, the war once both games run it, a quest's objectives once both set a stage of it.
 *
 * @param aKind The kind.
 * @return True for the world's kinds and a quest's objectives.
 */
bool IsComparedWhereBothShow(const uint16_t aKind) noexcept
{
    switch (aKind)
    {
    case AuditKinds::kDoorOpen:
    case AuditKinds::kObjectLock:
    case AuditKinds::kContainerContents:
    case AuditKinds::kHoldOwner:
    case AuditKinds::kWarObjective:
    case AuditKinds::kSwitchedOff:
    case AuditKinds::kPuzzlePiece:
    case AuditKinds::kQuestObjectives:
    case AuditKinds::kGroundItems: return true;
    default: return false;
    }
}

/**
 * Tell whether a kind compares a party member's game with its leader's.
 *
 * @param aKind The kind.
 * @return True for quest stages, scenes playing, quest items, and the world's doors, locks, containers, puzzles and war.
 */
bool IsAgainstLeader(const uint16_t aKind) noexcept
{
    return aKind == AuditKinds::kQuestStage || aKind == AuditKinds::kScene || aKind == AuditKinds::kQuestItem || IsComparedWhereBothShow(aKind);
}

/**
 * Find which of an event's numbers says what a game did with it: played or refused, launched or not.
 *
 * @param aKind The kind.
 * @return The number's place; nothing for a kind with no such number.
 */
std::optional<size_t> OutcomeIndexOf(const uint16_t aKind) noexcept
{
    switch (aKind)
    {
    case AuditKinds::kAction: return 1;
    case AuditKinds::kProjectile:
    case AuditKinds::kLine:
    case AuditKinds::kActivation: return 0;
    default: return std::nullopt;
    }
}

/**
 * Tell whether a game's word on an event is a refusal.
 *
 * @param aKind The kind.
 * @param aOutcome What the game said (AuditKinds::EventOutcome).
 * @return True for an attack its copy refused, a projectile it did not launch or does not have, or a line it would not start.
 */
bool IsRefusal(const uint16_t aKind, const int64_t aOutcome) noexcept
{
    return OutcomeIndexOf(aKind).has_value() && (aOutcome == AuditKinds::kEventRefused || aOutcome == AuditKinds::kEventNoSuchFormHere);
}

/**
 * Sum up how late a game's reports arrived.
 *
 * @param aDelaysMs Each report's arrival tick less its sample tick; sorted in place.
 * @return The least, median and most; all 0 for none.
 */
ClockStats StatsOf(std::vector<int64_t>& aDelaysMs) noexcept
{
    if (aDelaysMs.empty())
        return ClockStats{};
    std::sort(aDelaysMs.begin(), aDelaysMs.end());
    return ClockStats{static_cast<uint32_t>(aDelaysMs.size()), aDelaysMs.front(), aDelaysMs[aDelaysMs.size() / 2], aDelaysMs.back()};
}

/**
 * Compare each game's impact of one shot with the impact that counts, the shooter's game's.
 *
 * @param acImpacts Each game's impact numbers (AuditKinds::kImpact: x, y, z, actor hit, layer).
 * @param aCounting Which of them counts.
 * @return The comparison; none without the counting impact and one other, each with a point and the actor hit.
 */
std::optional<ImpactJudgement> JudgeImpacts(const std::vector<std::vector<int64_t>>& acImpacts, const size_t aCounting) noexcept
{
    constexpr size_t cNumbersNeeded = AuditKinds::kImpactHitAt + 1;
    if (aCounting >= acImpacts.size() || acImpacts[aCounting].size() < cNumbersNeeded)
        return std::nullopt;
    const std::vector<int64_t>& acCounting = acImpacts[aCounting];
    ImpactJudgement judgement{};
    bool comparedAny = false;
    for (size_t i = 0; i < acImpacts.size(); ++i)
    {
        const std::vector<int64_t>& acOther = acImpacts[i];
        if (i == aCounting || acOther.size() < cNumbersNeeded)
            continue;
        judgement.FarthestUnits = std::max(judgement.FarthestUnits, UnitsBetween(acOther, acCounting).value_or(0));
        judgement.HitDiffers = judgement.HitDiffers || acOther[AuditKinds::kImpactHitAt] != acCounting[AuditKinds::kImpactHitAt];
        comparedAny = true;
    }
    if (!comparedAny)
        return std::nullopt;
    judgement.Agrees = judgement.FarthestUnits <= kImpactAgreeUnits && !judgement.HitDiffers;
    return judgement;
}

/**
 * Measure how far apart two games put one point, each number held within kFarthestImpactUnits.
 *
 * @param acOne One game's x, y and z, in game units.
 * @param acOther The other's.
 * @return The distance in game units; none when either has fewer than three numbers.
 */
std::optional<int64_t> UnitsBetween(const std::vector<int64_t>& acOne, const std::vector<int64_t>& acOther) noexcept
{
    constexpr size_t cAxes = 3;
    if (acOne.size() < cAxes || acOther.size() < cAxes)
        return std::nullopt;
    double squares = 0.0;
    for (size_t axis = 0; axis < cAxes; ++axis)
    {
        const auto cApart = static_cast<double>(HeldUnits(acOne[axis]) - HeldUnits(acOther[axis]));
        squares += cApart * cApart;
    }
    return std::llround(std::sqrt(squares));
}

/**
 * Find how far from its owner's a copy's joint may be drawn and still agree.
 *
 * @param aKind The kind (AuditKinds::IsBodyPoint).
 * @return The distance in game units: about 10 cm for the neck, hands and hips, 20 cm for the feet, which step while the rest is still.
 */
int64_t BodyAgreeUnits(const uint16_t aKind) noexcept
{
    return aKind == AuditKinds::kBodyFeet ? 14 : 7;
}

/**
 * Measure how far a copy's joint is from the path its owner's was on: the two readings of one moment can be kBodyReadingApartSeconds apart.
 * A joint before or behind its owner's on that path is excused that far; one beside it is not.
 *
 * @param acOwner The owner's numbers, with how the joint moves (AuditKinds::kBodyVelocityAt).
 * @param acCopy The copy's x, y and z.
 * @return The distance in game units; from the point itself when the owner's game told no movement, and none when either has no whole point.
 */
std::optional<int64_t> UnitsFromPath(const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept
{
    constexpr size_t cVelocityAt = AuditKinds::kBodyVelocityAt;
    constexpr size_t cAxes = 3;
    const auto cFromPoint = UnitsBetween(acOwner, acCopy);
    if (!cFromPoint || acOwner.size() < cVelocityAt + cAxes)
        return cFromPoint;
    double alongPath = 0.0;
    double speedSquared = 0.0;
    std::array<double, cAxes> apart{};
    std::array<double, cAxes> moves{};
    for (size_t axis = 0; axis < cAxes; ++axis)
    {
        apart[axis] = static_cast<double>(HeldUnits(acCopy[axis]) - HeldUnits(acOwner[axis]));
        moves[axis] = static_cast<double>(std::clamp(acOwner[cVelocityAt + axis], -kFastestJointUnits, kFastestJointUnits));
        alongPath += apart[axis] * moves[axis];
        speedSquared += moves[axis] * moves[axis];
    }
    if (speedSquared == 0.0)
        return cFromPoint;
    constexpr double cMostSeconds = kBodyReadingApartSeconds;
    const double cSeconds = std::clamp(alongPath / speedSquared, -cMostSeconds, cMostSeconds);
    double squares = 0.0;
    for (size_t axis = 0; axis < cAxes; ++axis)
    {
        const double cLeft = apart[axis] - moves[axis] * cSeconds;
        squares += cLeft * cLeft;
    }
    return std::llround(std::sqrt(squares));
}

/**
 * List the pieces of armour one game says an NPC wears and another says it does not.
 * Each game names its lowest ids, as many as fit, so one is listed only when the other game would have named it too.
 *
 * @param acHere The numbers of the game that has them (AuditKinds::kNpcWorn).
 * @param acOther The other game's numbers.
 * @return The pieces' packed GameIds.
 */
std::vector<uint64_t> PiecesOnlyIn(const std::vector<int64_t>& acHere, const std::vector<int64_t>& acOther) noexcept
{
    constexpr size_t cFirst = AuditKinds::kWornPiecesAt;
    std::vector<uint64_t> onlyHere;
    if (acHere.size() < cFirst || acOther.size() < cFirst)
        return onlyHere;
    const auto cNamedByOther = acOther.begin() + cFirst;
    const bool cOtherNamesAll = acOther[0] <= static_cast<int64_t>(acOther.size() - cFirst);
    for (auto it = acHere.begin() + cFirst; it != acHere.end(); ++it)
    {
        const bool cOtherWouldNameIt = cOtherNamesAll || (cNamedByOther != acOther.end() && static_cast<uint64_t>(*it) < static_cast<uint64_t>(acOther.back()));
        if (cOtherWouldNameIt && std::find(cNamedByOther, acOther.end(), *it) == acOther.end())
            onlyHere.push_back(static_cast<uint64_t>(*it));
    }
    return onlyHere;
}

/**
 * Judge where a game has one joint of a player's copy against where the player's own game has it, at the same moment.
 * Without trackers a copy's legs walk by their own animation, so its feet are elsewhere on purpose, and its hips and neck are not lowered to the owner's crouch:
 * the hips are compared sideways only, and the neck sideways and by its height over the hips, so a copy of the wrong size still differs.
 *
 * @param aKind The kind (AuditKinds::IsBodyPoint).
 * @param acOwner The owner's numbers.
 * @param acCopy The copy's numbers, with whether trackers drive its legs.
 * @return The judgement; none when either has no whole point.
 */
std::optional<BodyPointJudgement> JudgeBodyPoint(const uint16_t aKind, const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept
{
    constexpr size_t cHeightAt = 2;
    if (!UnitsBetween(acOwner, acCopy))
        return std::nullopt;
    const bool cLegsDriven = acCopy.size() > AuditKinds::kBodyLegsDrivenAt && acCopy[AuditKinds::kBodyLegsDrivenAt] != 0;
    if (aKind == AuditKinds::kBodyFeet && !cLegsDriven)
        return BodyPointJudgement{Verdict::kOnPurpose, 0};
    std::vector<int64_t> copy = acCopy;
    if (!cLegsDriven && (aKind == AuditKinds::kBodyHips || aKind == AuditKinds::kBodyNeck))
    {
        const bool cBothOverHips = acOwner.size() > AuditKinds::kBodyOverHipsAt && acCopy.size() > AuditKinds::kBodyOverHipsAt;
        const int64_t cTaller = cBothOverHips ? HeldUnits(acCopy[AuditKinds::kBodyOverHipsAt]) - HeldUnits(acOwner[AuditKinds::kBodyOverHipsAt]) : 0;
        copy[cHeightAt] = HeldUnits(acOwner[cHeightAt]) + cTaller;
    }
    const int64_t cUnits = UnitsBetween(acOwner, copy).value_or(0);
    const bool cAgrees = UnitsFromPath(acOwner, copy).value_or(cUnits) <= BodyAgreeUnits(aKind);
    return BodyPointJudgement{cAgrees ? Verdict::kAgrees : Verdict::kDiffers, cUnits};
}
} // namespace AuditRules
