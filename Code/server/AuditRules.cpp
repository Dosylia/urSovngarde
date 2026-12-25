#include "AuditRules.h"

#include <AuditKinds.h>

#include <algorithm>
#include <cmath>

namespace AuditRules
{
namespace
{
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
    case AuditKinds::kNpcHeld: return 5;
    case AuditKinds::kNpcWorn:
    case AuditKinds::kNpcDressed:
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
} // namespace

/**
 * Judge a copy of an NPC against its owner's game, for a kind every game reports for each NPC it shows (AuditKinds::IsCopyAgainstOwner).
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
    case AuditKinds::kNpcDressed: return JudgeSame(acOwner, acCopy, 2);
    case AuditKinds::kNpcMount: return JudgeSame(acOwner, acCopy, 1);
    case AuditKinds::kNpcHeld: return JudgeSame(acOwner, acCopy, 5);
    default: return std::nullopt;
    }
}

/**
 * Judge a party member's game against its leader's, for a kind each game reports of its quests (quest stages, scenes playing, quest items) or its world (doors, locks, containers, the war).
 * A quest in one game only is on purpose: the leader's quests from before the party never travel, and a stage set in one game only is told as a missed stage set.
 * A scene playing in one game only differs; for a quest item the missing side is the count its game answered the server's ask with.
 * The world is compared only where both games show it; a war objective the member's game finished first is on purpose, as members follow the leader's war forward only.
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
 * Tell whether a kind is compared only where both games show it: the doors and containers of a cell both players are in, the war once both games run it.
 *
 * @param aKind The kind.
 * @return True for the world's kinds.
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
    case AuditKinds::kGroundItems: return true;
    default: return false;
    }
}

/**
 * Tell whether a kind compares a party member's game with its leader's.
 *
 * @param aKind The kind.
 * @return True for quest stages, scenes playing, quest items, and the world's doors, locks, containers and war.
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
 * @param aOutcome What the game said (AuditKinds: 1 played or launched, 0 refused or not launched, 2 not played as dead).
 * @return True for an attack its copy refused, a projectile it did not launch, or a line it would not start.
 */
bool IsRefusal(const uint16_t aKind, const int64_t aOutcome) noexcept
{
    return OutcomeIndexOf(aKind).has_value() && aOutcome == AuditKinds::kEventRefused;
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
    return BodyPointJudgement{cUnits <= BodyAgreeUnits(aKind) ? Verdict::kAgrees : Verdict::kDiffers, cUnits};
}
} // namespace AuditRules
