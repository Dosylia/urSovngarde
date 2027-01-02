#pragma once

// A headless Skyrim Together player. It speaks the client protocol (authenticate, assign a player character, send
// movement at 20 Hz, equip, take damage, die, respawn, reconnect) without a game behind it, so one person with a
// headset can test what a second player does to their screen. Phase 1: positions only, so the copy slides rather
// than walks; the appearance and outfit are cloned from the host so the receiving game builds the body from data it
// already accepts.

#include <EncodingPch.h>

// The transport's headers expect the standard clocks to be declared already.
#include <chrono>
#include <set>
#include <string>

#include <Client.hpp>
#include "CaptureFile.h"
#include "SessionRecorder.h"

#include <Messages/NotifyPlayerWhereabouts.h>
#include <Messages/NotifyTimeSkip.h>

#include <atomic>

#include <Messages/AssignCharacterResponse.h>
#include <Messages/CharacterSpawnRequest.h>
#include <Structs/AuditRecord.h>
#include <Structs/GameId.h>
#include <Structs/GridCellCoords.h>
#include <Structs/ReferenceUpdate.h>
#include <Structs/Inventory.h>
#include <Structs/TradeOffer.h>
#include <Structs/Tints.h>

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <chrono>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

struct ServerMessage;

struct Command
{
    std::string Name;
    std::vector<std::string> Args;
    int Line{};
};

struct BotOptions
{
    std::string Server = "127.0.0.1:10578";
    std::string Password;
    std::string Name = "Bot";
    std::optional<glm::vec2> Start; // where to look for the host first; else read from HostLog
    std::string HostLog;            // the host's tp_client.log, for the position guess
    float Spacing = 200.f;          // spawn this far from the host (game units)
    //! Tell the server this bot plays flat Skyrim, so games apply the rules between a flat and a VR player to it.
    bool Flat = false;
    //! The worldspace to look in, as the game's form id (Solstheim is 0x02000800 in a load order where
    //! Dragonborn.esm is index 2). Empty means Tamriel, which is where this used to be nailed down: the bot
    //! could not see a host anywhere else, and 2026-09-24 was spent discovering that rather than testing.
    std::optional<uint32_t> WorldSpaceFormId;
    //! The plugin that form id belongs to. The index inside the form id is this machine's load order, which the
    //! server does not share, so the plugin has to be named.
    std::string WorldSpacePlugin = "Skyrim.esm";
    //! Enter the world without a human to copy. The bot normally clones its appearance and inventory from a host
    //! player, which means no test can run unless someone is in a headset; with this it gives up waiting and goes
    //! in with an empty body. Nothing renders it, so it is only good for protocol behaviour -- health, death,
    //! ownership, party, spawns -- but that is most of what the bot is for, and two of these can test each other
    //! with nobody present.
    bool Standalone = false;
    float HostTimeout = 20.f; // seconds of looking for a host before giving up, with Standalone
    //! Hard ceiling on a whole run. A bot that cannot connect retries for ever and its script never advances, so
    //! no waitfor timeout can rescue it; unattended, that is a hang rather than a failed test. 0 disables it.
    float MaxRuntime = 300.f;
    //! Watch without a character (`unseen` in a script): the server relays everyone in range all the same, and no game draws a copy of the bot.
    bool Unseen = false;
    //! Confirm the shared time skip when this bot is the last player missing (`votealong` in a script), so a watching bot never holds a sleep up.
    bool VoteAlong = false;
};

//! Any character the server told us about, player or NPC. The bot cannot see a game, so this is the whole of
//! what it knows: it is what `expect` and `waitfor` are checked against.
struct KnownActor
{
    uint32_t ServerId{};
    //! The base form the server sent with an NPC's spawn. Empty for players and for NPCs this bot registered itself.
    GameId Base{};
    //! The placed reference the server sent with an NPC's spawn (a bandit placed in Mistwatch, say). Empty for
    //! temporary actors. What `ref:<hex>` in a script names.
    GameId Ref{};
    std::string Name;      // when the server named it
    float Health{};
    bool HealthKnown{};
    bool Dead{};
    bool IsPlayer{};
    bool OwnedByUs{};
    //! The epoch the server last told us this actor's ownership was at.
    //!
    //! Kept because every message in the ownership family is refused unless it carries the current one, and each
    //! transfer advances it. Handing an actor back with a stale epoch is silently ignored -- three separate bugs
    //! in this family were the same mistake (2026-09-26) -- so the number has to be stored, not guessed.
    uint32_t OwnershipEpoch{};
    //! Where its owner's game last reported it (ServerReferencesMoveRequest), for `markpos` and `movedfrommark`.
    glm::vec3 Position{};
    bool PositionKnown{};
    //! When its bones last came (a dead body being moved, an NPC in a player's hand), for `bonesago`.
    std::chrono::steady_clock::time_point BonesAt{};
    std::chrono::steady_clock::time_point LastChange{};
    //! What this actor was last seen equipping, by base form id. Empty once it unequips. Last, so that
    //! KnownActor{serverId} still initialises the id.
    std::vector<uint32_t> Equipped;
};

//! What a run is allowed to record. A test that collects everything drowns in movement, so a script says what it
//! cares about and the rest is counted but not written.
enum class Collect : uint32_t
{
    None = 0,
    Health = 1 << 0,
    Death = 1 << 1,
    Ownership = 1 << 2,
    Spawn = 1 << 3,
    Party = 1 << 4,
    Movement = 1 << 5,
    Equipment = 1 << 6,
    All = 0xFFFFFFFF
};

/** Which way the script line "loot" moves stacks between this bot and another game's NPC. */
enum class LootMove
{
    Take, // from the NPC to this bot
    Give, // from this bot to the NPC
    Put   // into the NPC only, to stock it before this bot holds anything
};

//! A character the server told us about; players only.
struct KnownPlayer
{
    uint32_t ServerId{};
    uint32_t PlayerId{};
    std::string Name;
    glm::vec3 Position{};
    glm::vec2 Rotation{};
    GameId CellId{};
    GameId WorldSpaceId{};
    //! Where the player's latest movement update was made; it tells a fresh position from one left over from before a cell change.
    GameId MovedInCell{};
    GameId MovedInWorldSpace{};
    TiltedPhoques::String AppearanceBuffer;
    uint32_t ChangeFlags{};
    Tints FaceTints{};
    Inventory InventoryContent{};
    float Health{};
    //! How many times the server has sent this character to us. The server re-sends a character to put a stale or
    //! missing copy right, so this counts repairs -- and a repair that never arrives is a copy left wrong, which
    //! is the whole invisible-player family of bugs. Assertable as `spawns other >= 2`.
    uint32_t Spawns{};
};

class Bot final : public TiltedPhoques::Client
{
public:
    Bot(BotOptions aOptions, std::vector<Command> aScript) noexcept;
    ~Bot() override = default;

    /**
     * Pump the network and the script until the script says stop, the run limit passes or a stop is asked for; save what is being recorded.
     *
     * @return The verdict: 0 when every check passed, 1 when one failed, 2 when none ran.
     */
    int Run() noexcept;

    /**
     * Ask every bot in this process to end its run as soon as it can, saving what it was recording (Ctrl+C, the console closing).
     */
    static void RequestStop() noexcept;

    // TiltedPhoques::Client
    void OnConsume(const void* apData, uint32_t aSize) override;
    void OnConnected() override;
    /**
     * Forget what the lost connection said, keep what was being recorded, and connect again unless the script disconnected on purpose.
     *
     * @param aReason Why the connection ended.
     */
    void OnDisconnected(EDisconnectReason aReason) override;
    void OnUpdate() override {}

private:
    enum class Phase
    {
        Idle,           // will connect on the next tick
        Connecting,
        Authenticating, // AuthenticationRequest sent
        Scouting,       // looking for the host's character around the start position
        Assigning,      // AssignCharacterRequest sent
        InWorld,        // has a character; movement flows, the script runs
        Detached,       // disconnected on purpose by the script; waits for "reconnect"
        Stopped
    };

    using Clock = std::chrono::steady_clock;

    template <class T> bool SendMsg(const T& acMessage, TiltedPhoques::EPacketFlags aFlags = TiltedPhoques::kReliable) noexcept;

    /**
     * One step of the bot: a recording piece when due, then what its phase does (connect, look for the host, move, run the script).
     */
    void Tick() noexcept;
    void ApplyFakeNetwork() noexcept;
    void SendAuthentication() noexcept;
    /**
     * Ask the server for the players around where the host is thought to be: a grid shift outdoors, or the host's interior.
     */
    void Scout() noexcept;
    /**
     * Look for the host where the server's whereabouts put them, instead of at the guessed start: a town's own worldspace or an interior.
     *
     * @param acHost The host's whereabouts entry.
     */
    void ScoutWhereThePlayerIs(const NotifyPlayerWhereabouts::Entry& acHost) noexcept;
    /**
     * Keep an unseen bot where the host is, by their whereabouts: look for them there while scouting, and follow them there once in.
     *
     * @param acHost The host's whereabouts entry.
     */
    void WatchWhereThePlayerIs(const NotifyPlayerWhereabouts::Entry& acHost) noexcept;
    /**
     * Enter the world without a character, in the host's cell, for a bot that only watches (`unseen`).
     */
    void GoInUnseen() noexcept;
    /**
     * Take part in the shared time skip vote as `votealong` says: confirm when last, end the rest after an agreed skip.
     *
     * @param acNotice Where the vote stands, as the server just sent it.
     */
    void AnswerTimeSkip(const NotifyTimeSkip& acNotice) noexcept;

    /**
     * Run one "trade ..." script line: invite, answer, offer, accept, cancel, resume, or set how the next exchange steps go.
     *
     * @param acArgs The line's words after "trade".
     * @return True: a trade line never waits; one it cannot read is logged and skipped.
     */
    bool RunTradeCommand(const std::vector<std::string>& acArgs) noexcept;

    /**
     * Handle a trade message from the server: an invitation, a trade's state, an exchange step or a trade's end.
     *
     * @param acMessage The message.
     * @return True when it was a trade message.
     */
    bool HandleTradeMessage(const ServerMessage& acMessage) noexcept;

    /**
     * Check a trade condition for "waitfor" and "expect".
     *
     * @param acArgs The condition's words, its name first.
     * @param aOutWhy Receives what the bot saw, for the log.
     * @return Whether it holds; nothing when the words are not a trade condition or cannot be read.
     */
    std::optional<bool> EvaluateTrade(const std::vector<std::string>& acArgs, std::string& aOutWhy) const noexcept;

    /**
     * Send a held take-out report once its hold has passed.
     */
    void StepTrade() noexcept;

    /**
     * Report how this bot did the current exchange step.
     *
     * @param aReport What it did.
     */
    void ReportHandOver(HandOverReport aReport) noexcept;
    /**
     * Save what the session recorder holds as one piece named by when it started, then go on recording the same way.
     */
    void SaveRecordingPiece() noexcept;
    /**
     * Save a recording piece once `recordsession start ... every <seconds>` has run that long.
     */
    void SaveRecordingPieceWhenDue() noexcept;
    //! Fills in what a host would have provided, so Assign can run with nobody else in the world.
    void UseEmptyBody() noexcept;
    void Assign() noexcept;
    void SendCellEntry() noexcept;
    /**
     * Whether the bot stands in an interior: it has a real cell and no worldspace.
     * A bot outdoors without a worldspace stands in a stand-in cell made for its grid square.
     */
    [[nodiscard]] bool IsIndoors() const noexcept;
    void SendMovement() noexcept;
    /**
     * Take a replayed pose as the one `holdpose` sends, keeping the fields that come only now and then.
     *
     * @param acPose The pose just replayed.
     */
    void KeepReplayedPose(const VRPose& acPose) noexcept;
    /**
     * Draw when a replayed pose starts holding a weapon and sheathe when it stops, as the player it was recorded from did.
     * A script that said `draw` decides itself. Only a draw this made is sheathed again.
     *
     * @param acPose The pose just replayed.
     */
    void MatchDrawToPose(const VRPose& acPose) noexcept;
    /**
     * Cut a replayed pose's claim of what the hands hold to the one-handed items this bot has equipped.
     * The recording holds what its player held, and the other games build the copy from what this bot equips.
     *
     * @param aPose The pose about to be sent.
     */
    void DropUnequippedWeapons(VRPose& aPose) const noexcept;
    /**
     * Tell the server this character's weapon is drawn or sheathed (DrawWeaponRequest).
     *
     * @param aDrawn True when drawn.
     */
    void SendWeaponDrawn(bool aDrawn) noexcept;
    void SendHealth(float aHealth) noexcept;
    /**
     * Send an audit report a test plants: an hour this bot's game shows, or a test event it saw now; or keep a state to report at every mark.
     *
     * @param acArgs "time <hour>", "probe <hex subject>", or "keep ..." (KeepAuditState).
     * @return True: the script goes on whatever happened.
     */
    bool RunAuditCommand(const std::vector<std::string>& acArgs) noexcept;
    /**
     * Keep a state to report at every mark of the server's clock, as a game does, in place of the one kept of the same kind and subject.
     *
     * @param acArgs "none" to keep nothing more, or "<kind> me|other|npc <number ...>": a number, "form:<hex>" for a Skyrim form's mod and base, or "pieces:<hex>,..." for worn pieces.
     */
    void KeepAuditState(const std::vector<std::string>& acArgs) noexcept;
    /**
     * Report the states kept (KeepAuditState), once at each new mark of the server's clock.
     */
    void ReportAuditStates() noexcept;
    void SendPresence() noexcept;
    void SendDeath(bool aDead) noexcept;
    //! An NPC this bot owns dies or comes back to life, as its owner's game reports it (death state and health).
    void SendNpcLife(KnownActor& aNpc, bool aDead, float aHealth) noexcept;
    void SendHit(uint32_t aTargetId, float aDelta, uint64_t aTick = 0) noexcept;
    /**
     * Equip or unequip as this bot's character, and keep what a replayed pose may claim the hands hold.
     *
     * @param aBaseId The item or spell, a form id of the base game's.
     * @param aSlot The equip slot: right, left or both; 0 for none, as for arrows.
     * @param aUnequip True to take it off.
     * @param aSpell True for a spell.
     * @param aBow True for a bow, which the left hand holds.
     */
    void SendEquip(uint32_t aBaseId, uint32_t aSlot, bool aUnequip, bool aSpell, bool aBow = false) noexcept;

    /**
     * Send the item changes of one stack moved between this bot and another game's NPC, the NPC's change first.
     *
     * @param aMove Which way the stack goes: taken from the NPC, given to it, or only put in it.
     * @param acNpc The NPC, with the ownership epoch its owner's game holds it at.
     * @param acItem The stack, its count positive.
     */
    void SendLootChanges(LootMove aMove, const KnownActor& acNpc, const Inventory::Entry& acItem) noexcept;

    /**
     * Take in one message from the server: what it says of players, actors, the world and the vote.
     *
     * @param acMessage The decoded message.
     */
    void HandleMessage(const ServerMessage& acMessage) noexcept;

    bool RunScript() noexcept;
    //! One line of the report, kept only while recording and only for an enabled kind.
    void Record(Collect aKind, const std::string& acText) noexcept;
    KnownActor& Actor(uint32_t aServerId) noexcept;
    //! Update-only: never invents a character. Only a spawn may do that.
    KnownActor* FindActor(uint32_t aServerId) noexcept;
    //! Shared by waitfor and expect. Returns nothing when the condition cannot be parsed.
    std::optional<bool> Evaluate(const std::vector<std::string>& acArgs, std::string& aOutWhy) const noexcept;
    void WriteReport(const std::string& acPath) const noexcept;
    bool ReadListenFile() noexcept;
    /**
     * Run one tick of a script command.
     *
     * @param acCommand The command.
     * @param aFirstTick True on the command's first tick.
     * @return True when the command is done and the script moves on.
     */
    bool StepCommand(const Command& acCommand, bool aFirstTick) noexcept;
    bool MoveTowards(const glm::vec3& acTarget, float aSpeed, float aDt) noexcept;

    const KnownPlayer* Host() const noexcept;
    //! The player id of the first other player whose character this bot was sent, or 0.
    uint32_t OtherPlayerId() const noexcept;
    //! A script's target: "other" (the other player's character), "base:<hex>" (the newest NPC copy of that base) or a server id; kNoId if none.
    uint32_t TargetId(const std::string& acWho) const noexcept;
    //! "ref:<hex>": the actor the server sent for that placed reference, the newest if it sent more than one; null if none.
    //! Checks and commands find it the same way.
    const KnownActor* ActorOfRef(const std::string& acWord) const noexcept;
    /**
     * Find the bones of the newest captured update that has some.
     *
     * @return Its pose, or null when nothing captured holds bones.
     */
    const VRPose* LastCapturedBones() const noexcept;
    //! The same, or the last one found once it has gone: what the server said about a player that left is still about that player.
    uint32_t OtherPlayerIdOrLast() const noexcept;
    /**
     * Move into the cell the host just entered, so a load door does not leave the bot outside.
     * A bot near a host who only crossed an outdoor cell border stays where it stands, and goes on with its walk.
     *
     * @param acCell The cell the host entered.
     * @param acWorldSpace Its worldspace, empty for an interior.
     */
    void FollowHostIntoCell(const GameId& acCell, const GameId& acWorldSpace) noexcept;
    /**
     * Tell the server this bot is now in a cell at a position, as a load door would: the cell entry, the grid outdoors, and the move.
     *
     * @param acCell The cell.
     * @param acWorldSpace Its worldspace, empty for an interior.
     * @param acPosition Where in it the bot stands.
     */
    void EnterCellAt(const GameId& acCell, const GameId& acWorldSpace, const glm::vec3& acPosition) noexcept;
    /**
     * Follow the host into the cell it went into, once this movement of the host's is from that cell.
     *
     * @param acPlayer The player whose movement just arrived; only the host's counts.
     */
    void FollowHostOnceThere(const KnownPlayer& acPlayer) noexcept;
    KnownPlayer* FindPlayerCharacter(uint32_t aServerId) noexcept;
    std::optional<glm::vec2> GuessStart() const noexcept;
    GameId Skyrim(uint32_t aBaseId) const noexcept { return GameId(m_skyrimModId, aBaseId); }

    BotOptions m_options;
    std::vector<Command> m_script;
    float m_reportEvery{};
    std::chrono::steady_clock::time_point m_nextReport{};
    size_t m_listenOffset{};
    std::chrono::steady_clock::time_point m_listenNext{};

    Phase m_phase = Phase::Idle;
    Clock::time_point m_phaseStart{};
    Clock::time_point m_lastMovement{};
    Clock::time_point m_lastTick{};
    Clock::time_point m_connectAt{};

    uint32_t m_playerId{};
    uint32_t m_skyrimModId{};
    uint32_t m_cookie{};
    uint32_t m_serverId{};
    // The server checks this on every change we ask for and silently drops the message when it does not match,
    // including when it is left at zero. Without it the bot can ask for anything and nothing ever happens.
    uint32_t m_ownershipEpoch{};
    // Whether this bot has a character at all. It cannot be inferred from m_serverId: the server hands out entity
    // ids from zero, so the first character on a freshly started server legitimately has id 0.
    bool m_hasCharacter{false};
    //! The grid square last reported to the server, so a walk that crosses one says so.
    int32_t m_reportedGridX{};
    int32_t m_reportedGridY{};
    bool m_gridReported{false};
    //! True when the cell id is one this bot invented for its grid square rather than a real one from a host.
    bool m_standaloneCell{false};
    //! Whether announcing a cell also sends the grid shift.
    //! Off sends the exterior-enter alone, which no game does for long: the server keeps the range where the last shift put it.
    //! A walk like the game's is "gridshift lag" (see the cellwalk pair).
    bool m_sendGridShift{true};
    //! "gridshift lag": cell changes go as the game sends them while walking.
    //! Its loaded cells' centre trails the cell the player stands in; here it moves by one cell once the player is two cells from it.
    bool m_gridShiftLags{false};
    //! The centre last sent in lag mode; unset after a door or a change of mode.
    std::optional<GridCellCoords> m_lagCentre;
    //! Whether this bot keeps an actor the server hands it, instead of handing it straight back.
    //!
    //! Off by default, because a bot has no game behind it and owning an actor means being asked to drive
    //! something it cannot drive -- every existing test relies on that. The ownership-churn pair turns it on,
    //! because handing an actor back and forth on purpose is the thing it measures.
    bool m_acceptOwnership{false};
    //! Whether the next death the server sends is dropped ("missdeath"), as by a copy that never got it.
    bool m_missNextDeath{false};
    //! The server id whose death was dropped, until that death comes again.
    std::optional<uint32_t> m_droppedDeathOf;
    // "npc fights": whom this bot's NPCs fight (a server id, 0 for nobody), told to the server in presence reports as a game does.
    // Unset, the bot sends no presence reports at all.
    std::optional<uint32_t> m_npcFightTarget;
    Clock::time_point m_lastPresence{};
    //! "audit keep": the states this bot's game reports to the sync audit at every mark, and the last mark it did.
    std::vector<AuditRecord> m_auditStates;
    uint64_t m_lastAuditMark{};
    bool m_followHostCell{true}; // false after `stay`
    //! The cell and worldspace the host went into, followed once the host's first position there arrives.
    //! The cell change comes before that position, and following at once put the bot where the host had just been.
    std::optional<std::pair<GameId, GameId>> m_hostCellToFollow;
    //! The NPCs this bot asked the server to register and has no answer for yet: cookie to reference. Kept apart from
    //! m_cookie so the response for its own character and the response for an NPC can be told apart. One per request:
    //! with a single cookie, a second "npc" sent before the first was answered overwrote it and the first answer was
    //! dropped (live-copies-left-2's two bears 10 ms apart, one "NPC registered", 2026-10-06).
    std::map<uint32_t, GameId> m_npcCookies;
    //! Registrations sent with "npc temp <base> dead": the NPC is known here as dead from its answer on, so `report` says so.
    std::set<uint32_t> m_npcDeadCookies;
    //! The server id of the NPC this bot registered last, for "mynpc": still found once another game runs it.
    uint32_t m_lastNpcId{0xFFFFFFFF};
    std::string m_serverVersion;

    glm::vec3 m_position{};
    float m_yaw{};
    GameId m_cell{};
    // Where "teleport away" left from, for "teleport back".
    glm::vec3 m_awayFrom{};
    GameId m_awayFromCell{};
    bool m_awayFromStandalone{false};
    bool m_isAway{false};
    GameId m_worldSpace{};
    float m_health = 100.f;
    float m_maxHealth = 100.f;
    Inventory m_inventory{};
    TiltedPhoques::String m_appearance;
    uint32_t m_changeFlags{};
    Tints m_faceTints{};
    bool m_hasBody = false;
    std::optional<glm::vec2> m_start;

    std::vector<KnownPlayer> m_players;
    //! The last downed state the server sent for each player id (NotifyDownedState): down, revived, respawned or fallen.
    std::map<uint32_t, std::string> m_downStates;
    //! The other player last found, for OtherPlayerIdOrLast.
    mutable uint32_t m_lastOtherPlayerId{0};
    //! `markpos <who>`: where that actor was reported when the script marked it, by server id, for `movedfrommark`.
    std::map<uint32_t, glm::vec3> m_positionMarks;
    //! How many times the server sent each downed state for each player id, for `downcount`.
    std::map<uint32_t, std::map<std::string, int>> m_downCounts;
    // Quest updates the server relayed to this bot, by quest base id (`questupdates`).
    std::map<uint32_t, int> m_questUpdates;
    //! The items the server passed on as taken or given by another player's character, by base id, for `invchanges`.
    std::map<uint32_t, int> m_inventoryChanges;
    //! Where the server said each player respawns (died, fallen or respawned); empty for the game's own spot.
    std::map<uint32_t, std::optional<glm::vec3>> m_respawnPoints;
    //! Why the server last refused a revive this bot asked for, or "none".
    std::string m_lastRefusal{"none"};
    //! The caster's perk factors of the effects other games applied (NotifyAddTarget), by spell and effect base id, in arrival order.
    std::map<uint32_t, std::map<uint32_t, std::vector<float>>> m_addTargets;
    //! Items lying in the world as the server has told this bot, by the server's id: what `drops` counts and
    //! `pickup any` takes. The server sends one when an item is dropped in range and again on entering its cell.
    std::map<uint32_t, Inventory::Entry> m_drops;
    // This bot's own drop: the first new item of the base it last dropped. Items already lying there (a save with drops
    // of its own) have lower ids or come first, so "the first known item" is not necessarily this bot's.
    GameId m_pendingDropBase{};
    uint32_t m_ownDrop = UINT32_MAX;
    uint32_t DropToHandle() const noexcept { return m_drops.count(m_ownDrop) ? m_ownDrop : m_drops.begin()->first; }
    uint32_t m_dropRemovals{};
    //! Where each of them lies now as far as this bot knows, and where it first heard of it -- what `dropmoved`
    //! measures. The first place outlives a pick-up, so a late re-send can still be measured against it.
    std::map<uint32_t, glm::vec3> m_dropPlaces;
    std::map<uint32_t, glm::vec3> m_dropFirstPlaces;
    //! Moves relayed to this bot by the server, which only sends them to players in range.
    uint32_t m_dropMoves{};
    uint32_t m_clashes{}; //!< clashes relayed to this bot (NotifyClash)
    //! "speak": a recording made by the client's microphone test (logs\voice_test.bin), replayed as this bot's voice
    //! with its own timing. Each piece: when, in ms from the start, and Steam's compressed bytes.
    struct VoicePiece
    {
        uint32_t AtMs{};
        std::vector<uint8_t> Bytes;
    };
    std::vector<VoicePiece> m_speech;
    size_t m_speechNext{};
    Clock::time_point m_speechStart{};
    uint32_t m_voiceSequence{};
    uint32_t m_voicesHeard{}; //!< pieces of other players' voices relayed to this bot (NotifyVoiceData)

    /** What the bot knows of its trade, and how the script wants its next exchange steps to go. */
    struct TradeScript
    {
        /** How this bot does the next take-out step. */
        enum class TakeOut : uint8_t
        {
            kReport, // reports it took the offer out
            kFail,   // reports it could not
            kHold,   // reports it took the offer out after HoldSeconds
            kVanish, // disconnects without reporting
        };

        /** How this bot does the next receive step. */
        enum class Receive : uint8_t
        {
            kApply,  // applies it and reports
            kVanish, // disconnects without applying
        };

        uint32_t TradeId{};       // the open or exchanging trade; 0 for none
        uint32_t InviterId{};     // the player of the last invitation this bot got
        uint32_t Revision{};      // the revision of the last state seen
        TradeOffer PartnerOffer{}; // what the other player offers
        bool OwnConfirmed{};
        bool PartnerConfirmed{};
        uint64_t Token{};         // this bot's token in the current exchange
        TakeOut TakeOutMode = TakeOut::kReport;
        float HoldSeconds{};      // with kHold: how long before reporting taken out
        std::optional<Clock::time_point> ReportDue{}; // when a held take-out report is sent
        Receive ReceiveMode = Receive::kApply;
        uint32_t Invitations{};   // invitations got
        uint32_t Received{};      // receive steps applied
        uint32_t GivenBack{};     // give-back and unknown steps applied
        TradeOffer LastReceived{}; // the items of the last receive step
        std::map<std::string, uint32_t> Ends{}; // trades ended, by reason in words
    };
    TradeScript m_trade{};
    uint32_t m_whereabouts{}; //!< NotifyPlayerWhereabouts received that named another player
    std::map<uint32_t, uint32_t> m_voicesHeardFrom; //!< the same, per speaker
    void UpdateSpeech(Clock::time_point aNow) noexcept;
    bool m_keepLeadership{false}; //!< "party lead": keep the party's leadership when the server gives it
    std::vector<uint32_t> m_partyMembers; //!< the player ids of the party, this bot's included, as the server last sent them
    uint32_t m_partyLeaderId{};           //!< the party leader's player id
    GameId m_npcReference{}; //!< the reference the last "npc" registered
    std::vector<std::pair<uint32_t, bool>> m_npcWorn; //!< what "equip ... npc" has its NPC wear, as (item, left hand), sent whole with each change
    bool m_npcFlying{}; //!< "npcfly": its movement updates say it is flying
    uint64_t m_lastClashTick{}; //!< when the last of them was seen, on the server's clock
    uint64_t m_firstClashTick{}; //!< and the first
    uint32_t m_objectMoves{}; //!< world-object moves relayed to this bot
    std::map<uint32_t, uint32_t> m_objectMovesOf; //!< those moves per Skyrim.esm object, for "objectmoves <hex>"
    uint32_t m_activationsBack{}; //!< activations relayed to this bot in its own name: its own, sent back by a game
    uint32_t m_activations{}; //!< every activation relayed to this bot, whoever did it
    //! The latest switch relayed to this bot for each reference the party leader's scripts switched (Skyrim.esm base id), for "refenabled".
    std::map<uint32_t, bool> m_refEnabled;
    //! Each Skyrim.esm door's state after its last use (DoorState), relayed here or sent by this bot, for "report".
    std::map<uint32_t, uint8_t> m_doorStates;
    //! Each Skyrim.esm reference's lock as another game last set it, for "report".
    std::map<uint32_t, bool> m_locks;
    std::vector<std::pair<uint32_t, std::string>> m_names; // player id -> username

    size_t m_pc = 0;
    Clock::time_point m_commandStart{};
    bool m_commandFresh = true;
    glm::vec3 m_walkTarget{};
    float m_walkSpeed{};
    //! `capture` and `replay`: the movement stream the server relayed for one character -- positions, animation
    //! variables, actions and VR pose, exactly as any client is given them -- and when each piece arrived. Replayed
    //! as this bot's own character (or an NPC it owns), it is a remote body that moves the way a real one does,
    //! which a bot walking in straight lines with no animation data never was.
    //! A movement update and a batch of actions (NotifyActionEvents) are separate entries, each at the time it arrived.
    //! The game's client sends a frame's early movement chunks before its actions, so an action is never tied to a movement update.
    using CapturedUpdate = ::CapturedUpdate;
    std::vector<CapturedUpdate> m_capture;
    //! `recordsession`: every player's stream at once, for a whole play session, saved as one capture file each.
    SessionRecorder m_sessionRecorder;
    //! `every <seconds>` on `recordsession start`: how often a piece is saved; 0 saves only on `stop`.
    float m_pieceEvery{};
    //! When the piece being recorded started, by the wall clock: its file name.
    std::chrono::system_clock::time_point m_pieceStartedAt{};
    //! The piece's start by the steady clock, for when it is due.
    Clock::time_point m_pieceStart{};
    //! Where the host was last looked for from their whereabouts, so a lookup is sent once per place.
    std::optional<NotifyPlayerWhereabouts::Entry> m_scoutedPlace;
    //! The interior to look for the host in, when their whereabouts put them indoors.
    GameId m_scoutCell{};
    //! Set by RequestStop.
    static std::atomic<bool> s_stopRequested;
    uint32_t m_captureId{};
    bool m_capturing{false};
    Clock::time_point m_captureStart{};
    Clock::time_point m_captureUntil{};
    size_t m_replayIndex{};
    //! The tick of the last replayed message: each one gets a later tick, or the game drops the second of a pair as a duplicate.
    uint64_t m_lastReplayTick{};
    uint32_t m_replayTarget{};
    int m_replayRound{};
    bool m_replaying{false};
    //! `quiet`: no movement goes out, not even the heartbeat, as when the owner's game freezes.
    bool m_quiet{false};
    glm::vec3 m_replayBase{};
    //! `handtargets`: hand positions (root space, left then right) written into every replayed VR pose instead of the
    //! recorded ones -- the rig's headset has no real controllers, so a recorded pose has the hands on the floor.
    bool m_hasHandTargets{false};
    glm::vec3 m_handTargets[2]{};
    //! `handlift`: how much higher than recorded a replayed VR pose says both hands are; 0 leaves them.
    float m_handLift{0.f};
    //! `holdpose on`: the last VR pose a replay sent as this bot's own goes on being sent with every movement after the
    //! replay ends, so the copy stays posed (a stream without a pose hands the copy back to its animation).
    bool m_holdPose{false};
    VRPose m_lastReplayedPose{};
    bool m_drawSetByScript{false}; // a script said `draw`, so replayed poses leave the weapon alone
    bool m_drewForPose{false};     // drawn because the replayed pose holds a weapon
    bool m_rightSlotHoldsItem{false}; // a one-handed item is equipped in the right slot, so a replayed pose may claim it (DropUnequippedWeapons)
    bool m_leftSlotHoldsItem{false};  // the same for the left slot
    // A held spell whose aim goes out with each movement, as a VR player's does; heading, then pitch.
    bool m_castAiming{false};
    float m_castAim[2]{};
    //! Where the NPC this bot registered stands, which is where a replay for it starts from.
    glm::vec3 m_npcPosition{};
    //! The base form of the last character captured, as the server names it: what "npc captured" registers a
    //! creature of. The bot only knows Skyrim.esm's mod id itself, and a Seeker is not in Skyrim.esm.
    GameId m_captureBase{};

    //! `burn`: who is being hurt and how many quarter-second batches have gone out.
    uint32_t m_burnTarget{};
    int m_burnSent{};
    Clock::time_point m_healthRestoreAt{};
    bool m_healthRestorePending = false;
    uint32_t m_reconnects{};
    bool m_leftParty = false;
    // How many shared time skips everyone agreed on since this bot joined ("timeskipsagreed").
    uint32_t m_timeSkipsAgreed = 0;

    // Testing controls. The point of these is that a run says pass or fail by itself, and collects only what the
    // script asked for, instead of leaving someone to read a log afterwards and guess.
    std::vector<KnownActor> m_actors;
    uint32_t m_collect = static_cast<uint32_t>(Collect::All);
    bool m_recording = false;
    std::string m_recordName;
    Clock::time_point m_recordStart{};
    std::vector<std::string> m_events;
    uint64_t m_suppressed = 0;
    uint32_t m_checksPassed = 0;
    std::vector<std::string> m_failures;
};
