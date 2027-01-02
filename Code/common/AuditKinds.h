#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * The kinds the sync audit compares, shared by the games and the server.
 * Each id is fixed for good: a kind that changes its meaning gets a new id, so a game and a server of different builds never read one another wrong.
 * They live outside the wire format, so adding one changes no protocol; a server leaves out kinds it does not know.
 */
namespace AuditKinds
{
enum Kind : uint16_t
{
    kNone = 0,
    //! An NPC dead in one game and alive in its owner's (presence report).
    kNpcLife = 1,
    //! An NPC far from where its owner's game has it (presence report).
    kNpcPlace = 2,
    //! An NPC at another health than in its owner's game (presence report).
    kNpcHealth = 3,
    //! An NPC the server gave a game that this game does not show (server only).
    kNpcMissing = 4,
    //! Two characters of one NPC at one spot, run by different games (server only).
    kNpcDouble = 5,
    //! An NPC in another cell or world than in its owner's game. Subject: server id; numbers: cell mod, cell base, world mod, world base.
    kNpcCell = 6,
    //! The game's hour against the server's. Subject 0; numbers: hour in thousandths, 1 while a shared skip runs.
    kGameTime = 7,
    //! The weather a party member's game shows against its leader's. Subject 0; numbers: weather mod, weather base, 1 indoors, world mod, world base, 1 for the world map's weather.
    kWeather = 8,
    //! How late a game's reports arrive against their own moment (server only): one-way delay plus clock offset.
    kClock = 9,
    //! A test event, sent only by the rig's bot, to prove the event matching. Subject and detail: anything; tick: when.
    kProbe = 10,
    //! How far an NPC's feet swung against its pelvis over the report's window, read from its nodes. Subject: server id; numbers: span, samples.
    kNpcLegs = 11,
    //! How high an NPC's pelvis is over its lower foot: standing, sitting or lying. Subject: server id; numbers: height.
    kNpcPosture = 12,
    //! The horse under an NPC, found by its pelvis. Subject: server id; numbers: the horse's server id, 0 for none.
    kNpcMount = 13,
    //! An NPC's knock state, its own on a copy. Subject: server id; numbers: the state, 0 when up.
    kNpcKnock = 14,
    //! The armour the game says an NPC wears (its worn items, not the 3D attached). Subject: server id; numbers: how many pieces, a fingerprint of which, then its pieces' packed GameIds, the lowest first, as many as fit (kWornPiecesAt), to name the one that differs.
    kNpcWorn = 15,
    //! What an NPC holds. Subject: server id; numbers: right weapon mod and base (all ones for one made at run time), 1 when its hand node holds something, 1 when a sheath holds a weapon, 1 when the left hand holds something.
    kNpcHeld = 16,
    //! Kept unused: hostility asked about a player's copy in one game and about the real player in the other, two different questions.
    kNpcHostileRetired = 17,
    //! An attack, block, bash, recoil or stagger: performed in the actor's owner's game, played or refused on each copy. Subject: server id; detail: the owner's tick of it; numbers: the action's name fingerprint, then 1 played, 0 refused, 2 not played as dead, 3 not shown here.
    kAction = 18,
    //! A hit one actor landed on another, as each game saw the contact. Subject: the one hit, by server id; detail: the hitter's server id.
    kHit = 19,
    //! A projectile launched by its shooter's game and replayed in the others. Subject: the shooter's server id; detail: the projectile's GameId, packed; numbers: 1 launched, 0 refused, 3 not shown here, 4 no such projectile here.
    kProjectile = 20,
    //! An NPC dying, as each game saw it fall dead. Subject: server id.
    kDeath = 21,
    //! Events a game noted and could not send, as more waited than one report takes. Subject 0; numbers: how many since its last report.
    kEventsDropped = 22,
    //! A line an actor spoke, as each game played it: its own, or replayed from the speaker's game. Subject: the speaker's server id; detail: the voice file's fingerprint; numbers: 1 played, 0 the game would not start it, 3 not heard here (too far, no 3D, dead).
    kLine = 23,
    //! A party quest's stage in a game. Subject: the quest's GameId, packed; numbers: its stage, 1 when completed, 1 when failed.
    kQuestStage = 24,
    //! A quest stage set in a game, when it was. Subject: the quest's GameId, packed; detail: the stage.
    kQuestStageSet = 25,
    //! A scene playing in a game. Subject: the scene's GameId, packed; numbers: its phase.
    kScene = 26,
    //! A quest item the player holds. Subject: the item's GameId, packed; numbers: how many.
    kQuestItem = 27,
    //! How many of an item the player holds in any stack, the answer to the server's ask (an item handed over carries no quest mark). Subject: the item's GameId, packed; numbers: how many.
    kItemHeld = 28,
    //! Where a projectile hit first, in its shooter's game and in each game that replayed it. Subject: the shooter's server id; detail: the shot's key, made from its launch point; numbers: the impact's x, y and z in game units, the server id of the actor hit (0 for none), the collision layer hit, 1 when this game launched it itself and 0 for a replay. No numbers from a game that could not launch it: it is not expected to land there.
    kImpact = 29,
    //! A door open or shut, in the cell its game's player is in; neither a load door nor one moving. Subject: the door's GameId, packed; numbers: 1 open, 0 shut.
    kDoorOpen = 30,
    //! A door's or a container's lock, in the cell its game's player is in. Subject: its GameId, packed; numbers: 1 locked, 0 not, the lock level.
    kObjectLock = 31,
    //! What a container holds beyond what its form gives it, once its game has its contents. Subject: its GameId, packed; numbers: how many kinds of item, a fingerprint of which and how many.
    kContainerContents = 32,
    //! Who holds a hold in the civil war, as a game has it. Subject: the hold's place in the war's list; numbers: its owner.
    kHoldOwner = 33,
    //! A civil war objective's flags, as a game has them. Subject: the objective; numbers: its flags (shown, completed, failed).
    kWarObjective = 34,
    //! An object used: by its user's own game, and replayed in each other game. Subject: the object's GameId, packed; detail: the user's server id; numbers: 1 done, 0 refused (a door in another state here), 3 not shown here (its cell not loaded, the object missing).
    kActivation = 35,
    //! The references of the player's cell the party leader's scripts switch for the whole party that are switched off; outdoors, a worldspace's persistent references (most enable parents) are in no cell's list and are not read. Subject: the cell's GameId, packed; numbers: how many, a fingerprint of which.
    kSwitchedOff = 36,
    //! The items lying in the player's cell that both games should show: placed ones and drops the server shares, no light source, no quest alias. Subject: the cell's GameId, packed; numbers: how many kinds, a fingerprint of which and how many of each (not where: they roll).
    kGroundItems = 37,
    //! Where a VR player's neck is at a mark, in its own game and in each game showing its copy; not the head, which a player's own game pulls into the neck, out of the headset's view. Subject: the player's server id; detail: the mark and the joint (BodyPointKey); numbers: x, y and z in game units, 1 when the owner's trackers drive the copy's legs (kBodyLegsDrivenAt), its height over the hips (kBodyOverHipsAt), how it moves (kBodyVelocityAt).
    kBodyNeck = 38,
    //! Where a VR player's hands are at a mark (as kBodyNeck).
    kBodyHands = 39,
    //! Where a VR player's hips are at a mark (as kBodyNeck).
    kBodyHips = 40,
    //! Where a VR player's feet are at a mark (as kBodyNeck).
    kBodyFeet = 41,
    //! Which of the pieces an NPC wears its body shows, the dead too, so one that wears its clothes but shows none is found; no skin, hair or shield. Subject: server id; numbers: the slots as bits, a fingerprint of which pieces.
    kNpcDressed = 42,
    //! Where a dead NPC's body lies, by its drawn pelvis; only for a humanoid. Subject: server id; numbers: x, y and z in game units.
    kNpcBody = 43,
    //! How a puzzle's pillar, ring, claw lock or gate stands, in the cell its game's player is in; none that is turning. Subject: its GameId, packed; numbers: its position, 1 when the mod keeps it the same in every game and 0 for a gate left to each.
    kPuzzlePiece = 44,
    //! The weapon whose model hangs on an NPC's body, in its hand or its sheath: what a player sees on it, whatever the game has equipped. Subject: server id; numbers: the weapon's mod and base (all ones for one made at run time), 0 and 0 for none.
    kNpcWeaponShown = 45,
    //! One thing of a list the server asked for in full, as its fingerprint differed from another game's (IsFingerprint). Subject: what the list is of; detail: the thing's GameId, packed, or 0 to say that the list follows; numbers: the kind asked about, how many of the thing.
    kListed = 46,
    //! A player's character, or its copy, standing in a game, enabled and with its 3D. Subject: the player's server id; numbers: 1.
    kPlayerShown = 47,
    //! The armour a player wears, as kNpcWorn. Subject: the player's server id.
    kPlayerWorn = 48,
    //! Which of the pieces a player wears its body shows, as kNpcDressed. Subject: the player's server id.
    kPlayerDressed = 49,
    //! What a player has in its hands. Subject: server id; numbers: right item mod and base, left item mod and base, 1 when drawn, 1 when the right one is a weapon, 1 when a hand shows it (a bow hangs in the left one).
    kPlayerHeld = 50,
    //! A player's race and sex. Subject: server id; numbers: race mod and base, 1 for a woman.
    kPlayerLook = 51,
    //! Whether a player is down, bleeding out or dead. Subject: server id; numbers: 1 when down.
    kPlayerDown = 52,
    //! An NPC's race and the size its body is drawn at. Subject: server id; numbers: race mod and base, the size in kScaleParts.
    kNpcLook = 53,
    //! An NPC one game shows and never shared, told once by that game alone. Subject: its form id there; numbers: its base's mod and base (all ones for one made at run time).
    kNpcUnshared = 54,
    //! A game that drew no frame for a while, out of a loading screen, told by that game alone. Subject 0; numbers: the milliseconds.
    kStoodStill = 55,
    //! The objectives a party quest shows, for a quest a stage of which was set this session. Subject: the quest's GameId, packed; numbers: how many it shows or has finished, a fingerprint of which and how.
    kQuestObjectives = 56,
    //! How a player's drawn weapon sits in a hand, as the hand sees it. Subject: server id; detail: the hand, 0 left, 1 right; numbers: where it is from the hand (x, y, z in kGripUnitParts of a unit), how it is turned in it (a quaternion's w, x, y, z in kScaleParts), the size it is drawn at in kScaleParts.
    kPlayerGrip = 57,
    //! A player's health, as its health bar shows it. Subject: server id; numbers: its health and the most it can have, in whole points.
    kPlayerHealth = 58,
    //! One past the last kind.
    kCount
};

/**
 * Name a kind for the log, short and stable, so a reader can find it.
 *
 * @param aKind The kind.
 * @return Its name, such as "npc-place"; "unknown" for an id this build does not know.
 */
constexpr const char* NameOf(const uint16_t aKind) noexcept
{
    switch (aKind)
    {
    case kNpcLife: return "npc-life";
    case kNpcPlace: return "npc-place";
    case kNpcHealth: return "npc-health";
    case kNpcMissing: return "npc-missing";
    case kNpcDouble: return "npc-double";
    case kNpcCell: return "npc-cell";
    case kGameTime: return "game-time";
    case kWeather: return "weather";
    case kClock: return "clock";
    case kProbe: return "probe";
    case kNpcLegs: return "npc-legs";
    case kNpcPosture: return "npc-posture";
    case kNpcMount: return "npc-mount";
    case kNpcKnock: return "npc-knock";
    case kNpcWorn: return "npc-worn";
    case kNpcHeld: return "npc-held";
    case kAction: return "action";
    case kHit: return "hit";
    case kProjectile: return "projectile";
    case kDeath: return "death";
    case kEventsDropped: return "dropped-events";
    case kLine: return "line";
    case kQuestStage: return "quest-stage";
    case kQuestStageSet: return "quest-stage-set";
    case kScene: return "scene";
    case kQuestItem: return "quest-item";
    case kItemHeld: return "item-held";
    case kImpact: return "impact";
    case kDoorOpen: return "door-open";
    case kObjectLock: return "lock";
    case kContainerContents: return "container";
    case kHoldOwner: return "hold-owner";
    case kWarObjective: return "war-objective";
    case kActivation: return "activation";
    case kSwitchedOff: return "switched-off";
    case kGroundItems: return "ground-items";
    case kNpcDressed: return "npc-dressed";
    case kNpcWeaponShown: return "npc-weapon-shown";
    case kNpcBody: return "npc-body";
    case kListed: return "listed";
    case kPuzzlePiece: return "puzzle-piece";
    case kBodyNeck: return "body-neck";
    case kBodyHands: return "body-hands";
    case kBodyHips: return "body-hips";
    case kBodyFeet: return "body-feet";
    case kPlayerShown: return "player-shown";
    case kPlayerWorn: return "player-worn";
    case kPlayerDressed: return "player-dressed";
    case kPlayerHeld: return "player-held";
    case kPlayerLook: return "player-look";
    case kPlayerDown: return "player-down";
    case kNpcLook: return "npc-look";
    case kNpcUnshared: return "npc-unshared";
    case kStoodStill: return "stood-still";
    case kQuestObjectives: return "quest-objectives";
    case kPlayerGrip: return "player-grip";
    case kPlayerHealth: return "player-health";
    default: return "unknown";
    }
}

//! Where an impact's numbers (kImpact) hold the actor hit, the collision layer, and whether the game launched it itself; x, y and z come first.
constexpr size_t kImpactHitAt = 3;
constexpr size_t kImpactLayerAt = 4;
constexpr size_t kImpactOwnLaunchAt = 5;

/**
 * Fold a number into a fingerprint (FNV-1a), byte by byte.
 *
 * @param aHash The fingerprint so far; kFingerprintStart for none.
 * @param aValue The number.
 * @return The fingerprint with it.
 */
constexpr uint64_t FoldInto(uint64_t aHash, const uint64_t aValue) noexcept
{
    for (int i = 0; i < 8; ++i)
    {
        aHash ^= (aValue >> (i * 8)) & 0xFF;
        aHash *= 0x100000001B3ull;
    }
    return aHash;
}

//! A fingerprint of nothing yet.
constexpr uint64_t kFingerprintStart = 0xCBF29CE484222325ull;

/**
 * Fold a list of numbers into a fingerprint, in their order.
 *
 * @param acValues The numbers.
 * @return The fingerprint.
 */
inline uint64_t FingerprintOfList(const std::vector<uint64_t>& acValues) noexcept
{
    uint64_t fingerprint = kFingerprintStart;
    for (const uint64_t cValue : acValues)
        fingerprint = FoldInto(fingerprint, cValue);
    return fingerprint;
}

//! A form made at run time has no id another game shares: its mod and base are reported as this.
constexpr uint32_t kMadeAtRunTime = 0xFFFFFFFF;

//! What a game did with an event it replayed (actions, projectiles, lines, activations): the outcome numbers the server reads.
enum EventOutcome : int64_t
{
    kEventRefused = 0,     //!< the game would not do it
    kEventDone = 1,        //!< done, played, launched
    kEventDeadHere = 2,    //!< not done, as the actor lies dead here
    kEventNotShownHere = 3, //!< not done, as this game does not show what it needs
    kEventNoSuchFormHere = 4 //!< not done, as what it needs exists in the other game only: a mod it lacks, or a form a mod made while playing
};

//! The most events one report carries; a game keeps no more, and the server takes no more from one report.
constexpr size_t kMostEventsPerReport = 512;

//! Games report on the same marks of the server's clock, this far apart, so two games' reports describe one moment.
constexpr uint64_t kReportEveryMs = 2000;

/**
 * Tell which report mark a moment of the server's clock falls on.
 *
 * @param aTick The moment, on the server's clock.
 * @return The mark, counted in kReportEveryMs.
 */
constexpr uint64_t MarkOf(const uint64_t aTick) noexcept
{
    return aTick / kReportEveryMs;
}

//! Where a body point's numbers hold whether the owner's trackers drive the copy's legs; x, y and z come first.
constexpr size_t kBodyLegsDrivenAt = 3;
//! Where a body point's numbers hold its height over the same body's hips, in game units: a body's size, whatever the legs do.
constexpr size_t kBodyOverHipsAt = 4;
//! Where a body point's numbers hold how it moves, in game units a second along x, y and z.
constexpr size_t kBodyVelocityAt = 5;
//! How many parts a size or a turn of 1 is told in (kNpcLook, kPlayerGrip).
constexpr int64_t kScaleParts = 1000;
//! How many parts of a game unit a weapon's place in the hand is told in (kPlayerGrip).
constexpr int64_t kGripUnitParts = 10;
//! Where the numbers of what an NPC or a player wears begin to name its pieces.
constexpr size_t kWornPiecesAt = 2;

//! The low bits of a body point's detail that hold its joint; the mark is above them.
constexpr uint32_t kBodyJointBits = 4;

/**
 * Make the detail of a body point from its mark and its joint, the same in every game.
 *
 * @param aMark The mark (MarkOf).
 * @param aJoint The joint: 0 neck, 1 left hand, 2 right hand, 3 hips, 4 left foot, 5 right foot.
 * @return The detail.
 */
constexpr uint64_t BodyPointKey(const uint64_t aMark, const uint64_t aJoint) noexcept
{
    return aMark << kBodyJointBits | aJoint;
}

/**
 * Read the joint out of a body point's detail.
 *
 * @param aDetail The detail (BodyPointKey).
 * @return The joint.
 */
constexpr uint32_t JointOfBodyPoint(const uint64_t aDetail) noexcept
{
    return static_cast<uint32_t>(aDetail & ((1u << kBodyJointBits) - 1));
}

/**
 * Tell whether a kind is a point of a player's body.
 *
 * @param aKind The kind.
 * @return True for neck, hands, hips and feet.
 */
constexpr bool IsBodyPoint(const uint16_t aKind) noexcept
{
    return aKind >= kBodyNeck && aKind <= kBodyFeet;
}

/**
 * Fold a name into a short fingerprint, the same in every game whatever its case: an action's graph event, a voice file's path.
 *
 * @param acpName The name; may be null.
 * @return Its fingerprint (FNV-1a over the lower-case name); 0 for none.
 */
inline uint32_t FingerprintOf(const char* acpName) noexcept
{
    if (!acpName)
        return 0;
    uint32_t hash = 0x811C9DC5u;
    for (const char* p = acpName; *p; ++p)
    {
        hash ^= static_cast<uint8_t>(std::tolower(static_cast<unsigned char>(*p)));
        hash *= 0x01000193u;
    }
    return hash;
}

/**
 * Pack a server mod id and a base id into one number, as records carry GameIds.
 *
 * @param aModId The server mod id.
 * @param aBaseId The id within that mod.
 * @return Both in one number, the mod in the high half.
 */
constexpr uint64_t PackGameId(const uint32_t aModId, const uint32_t aBaseId) noexcept
{
    return static_cast<uint64_t>(aModId) << 32 | aBaseId;
}

//! The most things of one list a game sends.
constexpr size_t kMostListed = 400;
//! The most lists a game sends in one report.
constexpr size_t kMostListsPerReport = 16;

/**
 * Tell whether a kind carries a fingerprint of a list the server can ask for in full (kListed).
 *
 * @param aKind The kind.
 * @return True for what lies in a cell, what is switched off there, and what a container holds.
 */
constexpr bool IsFingerprint(const uint16_t aKind) noexcept
{
    return aKind == kContainerContents || aKind == kSwitchedOff || aKind == kGroundItems;
}

/**
 * Tell whether a kind is told by one game about itself, with nothing to compare: what it says is the problem.
 *
 * @param aKind The kind.
 * @return True for an NPC it never shared, and for a time it stood still.
 */
constexpr bool IsToldAlone(const uint16_t aKind) noexcept
{
    return aKind == kNpcUnshared || aKind == kStoodStill;
}

/**
 * Tell whether a kind compares a copy of an NPC or a player with its owner's game, record against record at one mark.
 *
 * @param aKind The kind.
 * @return True for the kinds every game reports for each NPC and each player it shows.
 */
constexpr bool IsCopyAgainstOwner(const uint16_t aKind) noexcept
{
    return (aKind >= kPlayerWorn && aKind <= kNpcLook) || aKind == kPlayerGrip || aKind == kPlayerHealth || aKind == kNpcCell || aKind == kNpcDressed || aKind == kNpcBody || aKind == kNpcWeaponShown || (aKind >= kNpcLegs && aKind <= kNpcHeld);
}
} // namespace AuditKinds
