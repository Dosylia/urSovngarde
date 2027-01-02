#pragma once

#include "AuditLedger.h"

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

/**
 * How the sync audit judges each kind: the game's hour, the weather, an NPC that should be shown, doubles, the clock, and what each NPC shows against its owner's game.
 * Plain values in and out, so the unit tests check it without a server (AuditService applies it).
 */
namespace AuditRules
{
using AuditLedger::Verdict;

/** A game's hour further than this from the server's, in game hours (six game minutes, about 18 s of play at the usual time scale), is another time. */
constexpr float kGameTimeApartHours = 0.1f;

/** Two characters of one NPC closer than this, in game units, stand at one spot. */
constexpr float kDoubleApart = 150.f;

/** After a player's load, door or fast travel, this long passes before an NPC missing in their game counts: the game builds its copies first. */
constexpr uint64_t kSettleAfterCellEnterMs = 15000;

/** A game's hour is judged once it has reported this long: a joining game sends its first reports before the shared clock reaches it. */
constexpr uint64_t kSettleAfterJoinMs = 10000;

/** An NPC that changed cell this recently may not be in a game yet: its copy follows it through the door. */
constexpr uint64_t kSettleAfterNpcMovedMs = 5000;

/**
 * Judge a game's hour against the server's.
 *
 * @param aHourThousandths The game's hour, in thousandths of an hour.
 * @param aInSharedSkip Whether a shared skip runs in that game: it then keeps its own clock on purpose.
 * @param aServerHour The server's hour at that moment.
 * @return The verdict.
 */
Verdict JudgeGameTime(int64_t aHourThousandths, bool aInSharedSkip, float aServerHour) noexcept;

/** The weather one game shows, as its record says. */
struct WeatherSeen
{
    uint64_t Weather{};
    bool Indoors{};
    uint64_t World{};
    //! The world map's own weather, shown while the map is open.
    bool MapWeather{};
};

/**
 * Judge a party member's weather against its leader's.
 *
 * @param acMember What the member's game shows.
 * @param acLeader What the leader's game shows.
 * @return The verdict; nothing when the two are not under one sky (indoors, or in different worlds).
 */
std::optional<Verdict> JudgeWeather(const WeatherSeen& acMember, const WeatherSeen& acLeader) noexcept;

/**
 * Judge an NPC's cell in one game against its owner's game.
 *
 * @param aOwnerCell The cell in the owner's game (a packed GameId; outdoors, the world counts, not the cell).
 * @param aOwnerWorld The world in the owner's game, 0 indoors.
 * @param aCopyCell The cell in the other game.
 * @param aCopyWorld The world in the other game, 0 indoors.
 * @return The verdict: outdoors the same world agrees, indoors the same cell.
 */
Verdict JudgeCell(uint64_t aOwnerCell, uint64_t aOwnerWorld, uint64_t aCopyCell, uint64_t aCopyWorld) noexcept;

/** What the server knows about one NPC and one game, to judge whether the game shows it as it should. */
struct ExistenceFacts
{
    //! The game's loaded cells take the NPC in, and the game is neither its owner nor the follower's player.
    bool Expected{};
    //! The game's latest report has it.
    bool Shown{};
    //! The player's last load or door is long enough ago, the NPC has not just moved cell, its owner still reports it, and the game is not silent.
    bool Settled{};
    //! The NPC is outdoors: a copy left waiting at the edge of a game's cells is meant.
    bool Outdoors{};
};

/**
 * Judge whether a game shows an NPC as it should.
 *
 * @param acFacts What the server knows.
 * @return The verdict; nothing while things settle.
 */
std::optional<Verdict> JudgeExistence(const ExistenceFacts& acFacts) noexcept;

/** One server character, as the doubles search needs it. */
struct Body
{
    uint32_t Id{};
    //! Its base, packed; characters of one base may be one NPC twice.
    uint64_t Base{};
    //! Where it is: its world outdoors, its cell indoors, packed.
    uint64_t Place{};
    //! The game that runs it, by player id.
    uint32_t Owner{};
    float X{};
    float Y{};
    float Z{};
};

/**
 * Find pairs of characters that look like one NPC twice: the same base, in one place, within kDoubleApart, run by different games.
 *
 * @param acBodies The characters (made in a game, not references every game shares).
 * @return Each pair once, the lower id first.
 */
std::vector<std::pair<uint32_t, uint32_t>> FindDoubles(const std::vector<Body>& acBodies) noexcept;

/** Feet that swing this far against the pelvis over a report's window walk (the rig reads 28 to 75 walking). */
constexpr float kLegsWalking = 25.f;

/** Feet that swing no further than this stand (about 3 standing); between the two, legs count as neither. */
constexpr float kLegsStill = 8.f;

/** A pelvis at least this high over the lower foot stands. */
constexpr float kPelvisStanding = 60.f;

/** A pelvis within these heights sits; between them and standing or lying it counts as neither. */
constexpr float kPelvisSittingLowest = 25.f;
constexpr float kPelvisSittingHighest = 50.f;

/** A pelvis this low lies. */
constexpr float kPelvisLying = 15.f;

/** Two games' bodies of one NPC whose sizes differ by no more than this, in AuditKinds::kScaleParts, are of one size. */
constexpr int64_t kSizeApart = 30;

/** A weapon in a player's copy's hand no farther than this from where its player's own has it sits right, in AuditKinds::kGripUnitParts of a unit: about 4 cm. */
constexpr int64_t kGripApart = 30;

/** A weapon turned no more than this from how its player's own hand has it, in degrees, points the same way. */
constexpr int64_t kGripTurnedDegrees = 15;

/** A player's health differs when its share of the most it can have is further apart than this, in hundredths: a fight moves it a little at other times in each game. */
constexpr int64_t kPlayerHealthApart = 20;

/** A weapon whose size differs by no more than this from its player's own, in AuditKinds::kScaleParts, is of one size. */
constexpr int64_t kGripSizeApart = 100;

/** Two games' bodies of one dead NPC this close, in game units, lie at one place: about 1.8 m, as each game's own fall settles a little apart. */
constexpr int64_t kBodyLiesUnits = 128;

/**
 * List the pieces of armour one game says an NPC wears and another says it does not.
 * Each game names its lowest ids, as many as fit, so one is listed only when the other game would have named it too.
 *
 * @param acHere The numbers of the game that has them (AuditKinds::kNpcWorn).
 * @param acOther The other game's numbers.
 * @return The pieces' packed GameIds.
 */
std::vector<uint64_t> PiecesOnlyIn(const std::vector<int64_t>& acHere, const std::vector<int64_t>& acOther) noexcept;

/** How far apart, in seconds, the two readings of a joint's one moment can be: about a frame of a headset held at half rate. */
constexpr float kBodyReadingApartSeconds = 0.03f;

/** A joint told to move faster than this, in game units a second, is read as this fast: about 28 m a second. */
constexpr int64_t kFastestJointUnits = 2000;

/**
 * Judge a copy of an NPC or a player against its owner's game, for a kind every game reports for each one it shows (AuditKinds::IsCopyAgainstOwner).
 *
 * @param aKind The kind.
 * @param acOwner The owner's game's numbers.
 * @param acCopy The other game's numbers.
 * @return The verdict; nothing for a kind this does not judge, or numbers too few.
 */
std::optional<Verdict> JudgeCopyState(uint16_t aKind, const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept;

/**
 * List the plugins a record names something of: what someone holds, shows or wears, or a race.
 * A game without such a plugin has nothing to show for it, whatever its copy does.
 *
 * @param aKind The kind.
 * @param acNumbers The record's numbers.
 * @return The server's ids of the plugins; none for a kind that names no form, and never the game's master nor the mark of a form made at run time.
 */
std::vector<uint32_t> PluginsNamed(uint16_t aKind, const std::vector<int64_t>& acNumbers) noexcept;

/**
 * Tell whether the clothes a copy shows (AuditKinds::kNpcDressed) are to be judged against its owner's.
 * A copy in other clothes shows others too, which is a difference in what it wears; one that wears something and shows nothing is naked whatever it wears.
 *
 * @param acOwnerWorn What the NPC wears in its owner's game (AuditKinds::kNpcWorn).
 * @param acCopyWorn What the copy wears.
 * @param acCopyShown What the copy's body shows (AuditKinds::kNpcDressed).
 * @return True when they are.
 */
bool IsDressJudged(const std::vector<int64_t>& acOwnerWorn, const std::vector<int64_t>& acCopyWorn, const std::vector<int64_t>& acCopyShown) noexcept;

/**
 * Measure how far a weapon is turned in one game's hand from how it is turned in another's.
 *
 * @param acOne One game's numbers (AuditKinds::kPlayerGrip).
 * @param acOther The other's.
 * @return The degrees between them; none when either has too few numbers or no turn.
 */
std::optional<int64_t> GripDegreesBetween(const std::vector<int64_t>& acOne, const std::vector<int64_t>& acOther) noexcept;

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
std::optional<Verdict> JudgeAgainstLeader(uint16_t aKind, const std::vector<int64_t>* apLeader, const std::vector<int64_t>* apMember) noexcept;

/**
 * Tell whether a kind compares a party member's game with its leader's.
 *
 * @param aKind The kind.
 * @return True for quest stages, scenes playing, quest items, and the world's doors, locks, containers, puzzles and war.
 */
bool IsAgainstLeader(uint16_t aKind) noexcept;

/**
 * Tell whether a kind is compared only where both games show it: the doors, containers and puzzles of a cell both players are in, the war once both games run it, a quest's objectives once both set a stage of it.
 *
 * @param aKind The kind.
 * @return True for the world's kinds and a quest's objectives.
 */
bool IsComparedWhereBothShow(uint16_t aKind) noexcept;

/**
 * Tell whether a member's game is ahead of its leader's on a war objective: it has every flag the leader's has, and more.
 * A member's game follows the leader's war forward only, so an objective it finished first stays finished there, and its holds are left as they are.
 *
 * @param aMemberFlags The member's game's flags for the objective.
 * @param aLeaderFlags The leader's game's flags for it.
 * @return True when the member is ahead.
 */
bool IsAheadInWar(int64_t aMemberFlags, int64_t aLeaderFlags) noexcept;

/**
 * Find which of an event's numbers says what a game did with it: played or refused, launched or not.
 *
 * @param aKind The kind.
 * @return The number's place; nothing for a kind with no such number.
 */
std::optional<size_t> OutcomeIndexOf(uint16_t aKind) noexcept;

/**
 * Tell whether a game's word on an event is a refusal.
 *
 * @param aKind The kind.
 * @param aOutcome What the game said (AuditKinds::EventOutcome).
 * @return True for an attack its copy refused, a projectile it did not launch or does not have, or a line it would not start.
 */
bool IsRefusal(uint16_t aKind, int64_t aOutcome) noexcept;

/** How late one game's reports arrived over a while: one-way delay plus the offset of its clock. */
struct ClockStats
{
    uint32_t Count{};
    int64_t LeastMs{};
    int64_t MedianMs{};
    int64_t MostMs{};
};

/**
 * Sum up how late a game's reports arrived.
 *
 * @param aDelaysMs Each report's arrival tick less its sample tick; sorted in place.
 * @return The least, median and most; all 0 for none.
 */
ClockStats StatsOf(std::vector<int64_t>& aDelaysMs) noexcept;

//! Impacts of one shot this close, in game units (about half a metre), with the same actor hit, agree.
constexpr int64_t kImpactAgreeUnits = 35;
//! Centimetres in a game unit.
constexpr double kCmPerUnit = 100.0 / 70.0;
//! An impact coordinate is held to this many game units either way, far beyond any world, so a broken report cannot overflow the distance.
constexpr int64_t kFarthestImpactUnits = 10'000'000;

/** How the games' impacts of one shot compare with the impact that counts. */
struct ImpactJudgement
{
    //! The farthest another game's impact lay from the one that counts, in game units.
    int64_t FarthestUnits{};
    //! Whether another game's projectile hit another actor, or one where that one hit none, or none where it hit one.
    bool HitDiffers{};
    //! Whether the impacts agree: all close, the same actor hit.
    bool Agrees{};
};

/**
 * Compare each game's impact of one shot with the impact that counts, the shooter's game's.
 *
 * @param acImpacts Each game's impact numbers (AuditKinds::kImpact: x, y, z, actor hit, layer).
 * @param aCounting Which of them counts.
 * @return The comparison; none without the counting impact and one other, each with a point and the actor hit.
 */
std::optional<ImpactJudgement> JudgeImpacts(const std::vector<std::vector<int64_t>>& acImpacts, size_t aCounting) noexcept;

/**
 * Measure how far apart two games put one point, each number held within kFarthestImpactUnits.
 *
 * @param acOne One game's x, y and z, in game units.
 * @param acOther The other's.
 * @return The distance in game units; none when either has fewer than three numbers.
 */
std::optional<int64_t> UnitsBetween(const std::vector<int64_t>& acOne, const std::vector<int64_t>& acOther) noexcept;

/**
 * Find how far from its owner's a copy's joint may be drawn and still agree.
 *
 * @param aKind The kind (AuditKinds::IsBodyPoint).
 * @return The distance in game units: about 10 cm for the neck, hands and hips, 20 cm for the feet, which step while the rest is still.
 */
int64_t BodyAgreeUnits(uint16_t aKind) noexcept;

/**
 * Measure how far a copy's joint is from the path its owner's was on: the two readings of one moment can be kBodyReadingApartSeconds apart.
 * A joint before or behind its owner's on that path is excused that far; one beside it is not.
 *
 * @param acOwner The owner's numbers, with how the joint moves (AuditKinds::kBodyVelocityAt).
 * @param acCopy The copy's x, y and z.
 * @return The distance in game units; from the point itself when the owner's game told no movement, and none when either has no whole point.
 */
std::optional<int64_t> UnitsFromPath(const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept;

/** How a copy's joint compares with its owner's. */
struct BodyPointJudgement
{
    Verdict Result{};
    //! How far apart they are, in game units; 0 when it is not judged by distance.
    int64_t Units{};
};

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
std::optional<BodyPointJudgement> JudgeBodyPoint(uint16_t aKind, const std::vector<int64_t>& acOwner, const std::vector<int64_t>& acCopy) noexcept;
} // namespace AuditRules
