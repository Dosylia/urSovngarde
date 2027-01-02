#pragma once

#include <AuditAsks.h>
#include <AuditEvents.h>
#include <AuditHits.h>
#include <AuditKinds.h>
#include <AuditLedger.h>
#include <AuditLists.h>

#include <Events/PacketEvent.h>
#include <Structs/AuditRecord.h>

#include <array>

struct World;
struct UpdateEvent;
struct PlayerLeaveEvent;
struct RequestAuditReport;
struct Player;
struct CharacterComponent;
struct OwnerComponent;
struct CellIdComponent;

/**
 * @brief The sync audit: where two players' games differ, from what each game reports it shows and saw (step 0 of the sync plan, widened).
 *
 * Each game reports its states on the 2 s marks of the server's clock, and its events with their moments (RequestAuditReport).
 * Each kind is compared on its own watch (AuditLedger): a difference seen in enough reports in a row opens an "Audit: differs" line, and its end an "Audit: agrees again" one.
 * Two games' states are compared once both reports of one mark are in.
 * Events are matched across the games that should have seen them (AuditEvents).
 * Every minute, and when the last player leaves, each kind's totals are logged as "Audit: minute" and "Audit: session" lines a tool reads.
 * It only measures: nothing is sent to put anything right.
 * Only while Gameplay:bEnableSyncAudit is on, and it is off by default: with it off the games report nothing and nothing is compared.
 */
struct AuditService
{
    /**
     * Take reports, compare on the server's updates, and close a departing player's watches.
     *
     * @param aWorld The server's world.
     * @param aDispatcher Where the server's events come from.
     */
    AuditService(World& aWorld, entt::dispatcher& aDispatcher) noexcept;
    ~AuditService() noexcept = default;

    TP_NOCOPYMOVE(AuditService);

    /**
     * Give the book every kind counts in, for services that compare on their own (DriftService).
     *
     * @return The book.
     */
    AuditLedger::Book& Book() noexcept { return m_book; }

    /**
     * Name a player for the log.
     *
     * @param aPlayerId The player's id.
     * @return "player 3 'name'", or "player 3" when they have left.
     */
    std::string NamePlayer(uint32_t aPlayerId) const noexcept;

    /**
     * Name a character for the log, by its server id and its form.
     *
     * @param aCharacter The character's server id.
     * @return "actor 1A (form 1000A2C8E)", or "actor 1A" when it is gone.
     */
    std::string NameCharacter(uint32_t aCharacter) const noexcept;

    /**
     * Tell whether the players' games are to be compared (Gameplay:bEnableSyncAudit).
     *
     * @return True when the setting is on.
     */
    static bool IsEnabled() noexcept;

    /**
     * Read the server's clock, which the book counts in.
     *
     * @return The server's tick in milliseconds.
     */
    static uint64_t NowMs() noexcept;

    /**
     * Log a difference that opened or ended, in plain words; at most kMostLines of a kind a minute, the rest counted.
     *
     * @param aChange What happened to it.
     * @param aKind The kind.
     * @param aSubject What it is about.
     * @param aPlayerId The game, by player id; 0 for the server as a whole.
     * @param acWhat What differs, in words, for an opening.
     * @param aNowMs Now.
     */
    void LogChange(AuditLedger::Change aChange, uint16_t aKind, uint64_t aSubject, uint32_t aPlayerId, const std::string& acWhat, uint64_t aNowMs) noexcept;

    /**
     * Log the differences still open as their watches are forgotten; at most kMostLines of a kind a minute, the rest counted.
     *
     * @param acForgotten Those differences.
     * @param acpWhy Why they are forgotten, in words.
     */
    void LogForgotten(const std::vector<AuditLedger::Forgotten>& acForgotten, const char* acpWhy) noexcept;

    //! The most lines of one kind written in a minute; the rest are counted in the minute's lines.
    static constexpr uint32_t kMostLines = 50;

protected:
    /**
     * Keep a game's states, count how late the report came, and take its events.
     *
     * @param acMessage The report.
     */
    void OnAuditReport(const PacketEvent<RequestAuditReport>& acMessage) noexcept;

    /**
     * Four times a second, while the setting is on: compare the reports whose partners are in, run the server's own checks, count due events, and log the minute when it ends.
     *
     * @param acEvent The server's update.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;

    /**
     * Close a departing player's watches, and end the session when nobody is left.
     *
     * @param acEvent The player who disconnected.
     */
    void OnPlayerLeave(const PlayerLeaveEvent& acEvent) noexcept;

private:
    /**
     * Start or stop comparing, when the setting changed since the last update.
     * Stopping logs what was counted so far and forgets it, so no event seen by one game only is judged when it starts again.
     *
     * @param aNowMs Now.
     */
    void FollowSetting(uint64_t aNowMs) noexcept;

    //! One report of a game: its states by kind and subject, and when it took and sent them.
    struct Report
    {
        uint64_t SampleTick{};
        //! Which 2 s mark of the server's clock it was taken on.
        uint64_t Mark{};
        uint64_t ArrivalTick{};
        //! Whether the comparisons of this report were made.
        bool Compared{};
        //! Whether it said where its NPCs are: a game that loads NPCs and reports them.
        bool ReportsNpcs{};
        TiltedPhoques::Map<uint64_t, AuditRecord> States{};
    };

    //! A game's latest two reports: a partner's report of the same mark may come after this game's next one.
    struct Reports
    {
        Report Latest{};
        Report Previous{};
    };

    //! An NPC's place as the server last saw it, and since when, so a copy following it through a door is given time.
    struct PlaceSeen
    {
        uint64_t Place{};
        uint64_t Since{};
    };

    /**
     * Key a state record by its kind, subject and detail.
     *
     * @param aKind The kind.
     * @param aSubject The subject.
     * @param aDetail The detail.
     * @return The key.
     */
    static uint64_t StateKey(uint16_t aKind, uint64_t aSubject, uint64_t aDetail) noexcept;

    /**
     * Find a game's report of one mark, the latest or the one before.
     *
     * @param aPlayerId The game, by player id.
     * @param aMark The mark.
     * @return The report; null when that game has none of that mark.
     */
    const Report* ReportOf(uint32_t aPlayerId, uint64_t aMark) const noexcept;

    /**
     * Find a state a game reported at one mark.
     *
     * @param aPlayerId The game, by player id.
     * @param aMark The mark.
     * @param aKind The kind.
     * @param aSubject The subject.
     * @param aDetail The detail.
     * @return The record; null when that game did not report it then.
     */
    const AuditRecord* StateOf(uint32_t aPlayerId, uint64_t aMark, uint16_t aKind, uint64_t aSubject, uint64_t aDetail = 0) const noexcept;

    /**
     * Find the games that should see an event: for a probe every game with a character, for an actor's action, projectile or death every game showing that actor,
     * for a hit the one game that decides it.
     *
     * A line is expected in every game showing its speaker, and a stage set in every game of the setter's party.
     *
     * @param aKind The kind.
     * @param aSubject What it is about.
     * @param aDetail Its second key.
     * @param aReporterId The game that reported this sighting, by player id.
     * @return Their player ids.
     */
    std::vector<uint32_t> ShouldSee(uint16_t aKind, uint64_t aSubject, uint64_t aDetail, uint32_t aReporterId) const noexcept;

    /**
     * Find the games of a player's party, that player's own included.
     *
     * @param aPlayerId The player.
     * @return Their player ids; only that player when it is in no party.
     */
    std::vector<uint32_t> PartyOf(uint32_t aPlayerId) const noexcept;

    /**
     * Judge a party member's quest stages, scenes playing, quest items, and the doors, locks, containers and war both games show, against its leader's game at the same mark.
     * While the member's war is ahead of the leader's, its holds stay as they are on purpose.
     *
     * @param apPlayer The member.
     * @param acReport The member's report.
     * @param aNowMs Now.
     */
    void CompareWithLeader(Player* apPlayer, const Report& acReport, uint64_t aNowMs) noexcept;

    /**
     * Tell whether a member's game is ahead of its leader's in the war: on some objective it has every flag the leader's has, and more.
     *
     * @param acPairs The member's and the leader's records, by key.
     * @return True when it is.
     */
    static bool IsMemberWarAhead(const TiltedPhoques::Map<uint64_t, std::pair<const AuditRecord*, const AuditRecord*>>& acPairs) noexcept;

    /**
     * Tell whether a party member and its leader are in range of each other, so a scene plays for both.
     *
     * @param acMember The member.
     * @param aLeaderId The leader's player id.
     * @return True when the leader's character is in the member's loaded cells.
     */
    bool AreTogether(const Player& acMember, uint32_t aLeaderId) const noexcept;

    /**
     * Find the count a game answered for an item, or have it asked (SendQuestions).
     *
     * @param aPlayerId The game asked, by player id.
     * @param acReport Its report.
     * @param aItem The item, as a packed GameId.
     * @param aNowMs Now.
     * @return Its answer's record; null while none came yet.
     */
    const AuditRecord* AnswerOrAsk(uint32_t aPlayerId, const Report& acReport, uint64_t aItem, uint64_t aNowMs) noexcept;

    /**
     * Ask each game what the comparisons want to know of it, all in one message.
     *
     * @param aNowMs Now.
     */
    void SendQuestions(uint64_t aNowMs) noexcept;

    /**
     * Have a member's and its leader's game asked for a list in full, as its fingerprints differ.
     *
     * @param acRecord The record whose fingerprint differs.
     * @param aMemberId The member, by player id.
     * @param aLeaderId The leader, by player id.
     * @param aNowMs Now.
     */
    void AskForList(const AuditRecord& acRecord, uint32_t aMemberId, uint32_t aLeaderId, uint64_t aNowMs) noexcept;

    /**
     * Take the lists a game was asked for out of its report.
     *
     * @param aPlayerId The game, by player id.
     * @param acRecords The report's records.
     */
    void TakeLists(uint32_t aPlayerId, const TiltedPhoques::Vector<AuditRecord>& acRecords) noexcept;

    /**
     * Log what the lists both games sent differ in.
     *
     * @param aNowMs Now.
     */
    void LogLists(uint64_t aNowMs) noexcept;

    /**
     * Say how a member's quest record differs from its leader's, for the line that opens a difference.
     *
     * @param aKind The kind.
     * @param apMember The member's record; null when it has none.
     * @param apLeader The leader's record; null when it has none.
     * @param aLeaderId The leader's player id.
     * @return The words.
     */
    std::string DescribeAgainstLeader(uint16_t aKind, const AuditRecord* apMember, const AuditRecord* apLeader, uint32_t aLeaderId) const noexcept;

    /**
     * Find the games showing an actor: its owner's and every game whose report has it, or for a player's character, every game whose loaded cells take it in.
     *
     * @param aCharacter The actor's server id.
     * @return Their player ids.
     */
    std::vector<uint32_t> GamesShowing(uint32_t aCharacter) const noexcept;

    /**
     * Find the game that decides a hit: the victim's own game when a player is hit, the hitter's when a player hits, otherwise the game that runs the victim.
     *
     * @param aVictim The one hit, by server id.
     * @param aHitter The one who hit, by server id.
     * @return That game's player id; 0 when it cannot be told.
     */
    uint32_t DecidingGameOfHit(uint32_t aVictim, uint32_t aHitter) const noexcept;

    /**
     * Find the game that runs a character: its player's for a player's character, its owner's for an NPC.
     *
     * @param aCharacter The character's server id.
     * @return That game's player id; 0 when it has none.
     */
    uint32_t OwnerGameOf(uint32_t aCharacter) const noexcept;

    /**
     * Tell whether a character is a dragon, whose range the games load wider.
     *
     * @param aEntity The character.
     * @return True for a dragon.
     */
    bool IsDragon(entt::entity aEntity) const noexcept;

    /**
     * Tell whether a game runs a character.
     *
     * @param aEntity The character.
     * @param acPlayer The game.
     * @return True when that game is its owner.
     */
    bool IsOwnerOf(entt::entity aEntity, const Player& acPlayer) const noexcept;

    /**
     * Find the player whose character an entity is.
     *
     * @param aCharacter The server id.
     * @return The player; null for an NPC.
     */
    const Player* PlayerOfCharacter(uint32_t aCharacter) const noexcept;

    /**
     * Count the hits whose deciding game had time to report, and log those it never saw.
     *
     * @param aNowMs Now.
     */
    void TakeDueHits(uint64_t aNowMs) noexcept;

    /**
     * Log a fight event a game missed or refused, in plain words; a projectile that does not exist in the other game is named once a session.
     *
     * @param acOutcome The event, once its window passed.
     * @param aRefused Whether a game refused it.
     */
    void LogEventProblem(const AuditEvents::Outcome& acOutcome, bool aRefused) noexcept;

    /**
     * Log and count what one game tells of itself alone, which is a problem by itself: a time it stood still, an NPC it never shared.
     *
     * @param aPlayerId The game, by player id.
     * @param acRecord What it told (AuditKinds::IsToldAlone).
     * @param aNowMs Now.
     */
    void TakeToldAlone(uint32_t aPlayerId, const AuditRecord& acRecord, uint64_t aNowMs) noexcept;

    /**
     * Take a report's events, those whose moment is near now, at most AuditKinds::kMostEventsPerReport.
     *
     * @param aPlayerId The game, by player id.
     * @param acRecords The report's records.
     * @param aNowMs Now.
     */
    void TakeEvents(uint32_t aPlayerId, const TiltedPhoques::Vector<AuditRecord>& acRecords, uint64_t aNowMs) noexcept;

    /**
     * Tell whether a report can be compared: every other reporting game's report of its mark is in, or it has waited long enough.
     *
     * @param aPlayerId The game, by player id.
     * @param acReport Its report.
     * @param aNowMs Now.
     * @return True when it can.
     */
    bool IsReadyToCompare(uint32_t aPlayerId, const Report& acReport, uint64_t aNowMs) const noexcept;

    /**
     * Compare each game's report once its partners are in: its hour, its weather against its party leader's, and its NPCs' cells against their owners'.
     *
     * @param aNowMs Now.
     */
    void CompareReadyReports(uint64_t aNowMs) noexcept;

    /**
     * Judge one game's hour against the server's.
     *
     * @param aPlayerId The game, by player id.
     * @param acReport The report.
     * @param aNowMs Now.
     */
    void CompareGameTime(uint32_t aPlayerId, const Report& acReport, uint64_t aNowMs) noexcept;

    /**
     * Judge one party member's weather against its leader's at the same mark, under one sky only.
     *
     * @param apPlayer The member.
     * @param acReport The member's report.
     * @param aNowMs Now.
     */
    void CompareWeather(Player* apPlayer, const Report& acReport, uint64_t aNowMs) noexcept;

    /**
     * Judge each NPC one game shows as a copy against its owner's game at the same mark, for every kind each game reports per NPC.
     *
     * @param aPlayerId The game, by player id.
     * @param acReport The report.
     * @param aNowMs Now.
     */
    void CompareCopyStates(uint32_t aPlayerId, const Report& acReport, uint64_t aNowMs) noexcept;

    /**
     * Tell whether the clothes a copy of an NPC or a player shows are to be judged against its owner's, at one mark (AuditRules::IsDressJudged).
     *
     * @param aPlayerId The game with the copy, by player id.
     * @param aOwnerId The owner's game.
     * @param aMark The mark.
     * @param acShown What the copy's body shows (AuditKinds::kNpcDressed, AuditKinds::kPlayerDressed).
     * @return True when both games said what it wears, and that leaves the clothes shown to be judged.
     */
    bool IsDressJudged(uint32_t aPlayerId, uint32_t aOwnerId, uint64_t aMark, const AuditRecord& acShown) const noexcept;

    /**
     * Tell whether a player's copy holds what its player holds, at one mark: only then does it say anything how the weapons sit in the hands.
     *
     * @param aPlayerId The game with the copy, by player id.
     * @param aOwnerId The player's own game.
     * @param aMark The mark.
     * @param aCharacter The player's server id.
     * @return True when both games said so and agree (AuditKinds::kPlayerHeld).
     */
    bool HoldTheSame(uint32_t aPlayerId, uint32_t aOwnerId, uint64_t aMark, uint64_t aCharacter) const noexcept;

    /**
     * Say how a copy differs from its owner's game for one kind, for the line that opens a difference.
     *
     * @param acCopy The copy's record.
     * @param acOwner The owner's record.
     * @param aOwnerId The owner's player id.
     * @return The words.
     */
    std::string DescribeCopyState(const AuditRecord& acCopy, const AuditRecord& acOwner, uint32_t aOwnerId) const noexcept;

    /**
     * Judge whether each game shows the NPCs the server gives it, once things settle.
     *
     * @param aNowMs Now.
     */
    void CheckNpcsShown(uint64_t aNowMs) noexcept;

    /**
     * Find a game's latest report, when it is fresh and shows its own player: that game is in the world, in no loading screen.
     *
     * @param acPlayer The game's player.
     * @param aNowMs Now.
     * @return The report; null otherwise, and for a game of a build that does not tell its players.
     */
    const Report* ReportInWorld(const Player& acPlayer, uint64_t aNowMs) const noexcept;

    /**
     * Judge whether each game shows every other player in its loaded cells, and none outside them.
     *
     * @param aNowMs Now.
     */
    void CheckPlayersShown(uint64_t aNowMs) noexcept;

    /**
     * Judge whether one game shows one other player as it should.
     *
     * @param acSeen The player who should be seen.
     * @param acCell Where that player is.
     * @param acViewer The game's player.
     * @param acReport The game's latest report.
     * @param aNowMs Now.
     */
    void JudgePlayerShown(const Player& acSeen, const CellIdComponent& acCell, const Player& acViewer, const Report& acReport, uint64_t aNowMs) noexcept;

    /**
     * Note where an NPC is, and since when it has been there.
     *
     * @param aCharacter The NPC's server id.
     * @param acCell Its cell component.
     * @param aNowMs Now.
     * @param aPlaces The places seen this check, added to.
     * @return Since when it has been in that place.
     */
    uint64_t NotePlace(uint32_t aCharacter, const CellIdComponent& acCell, uint64_t aNowMs, TiltedPhoques::Map<uint32_t, PlaceSeen>& aPlaces) const noexcept;

    /**
     * Judge whether one game shows one NPC as it should.
     *
     * @param aEntity The NPC.
     * @param acCharacter Its character component.
     * @param acOwner Its owner component.
     * @param acCell Its cell component.
     * @param aPlaceSince Since when it has been in its place.
     * @param acPlayer The game.
     * @param aNowMs Now.
     */
    void JudgeShown(entt::entity aEntity, const CharacterComponent& acCharacter, const OwnerComponent& acOwner, const CellIdComponent& acCell, uint64_t aPlaceSince,
                    const Player& acPlayer, uint64_t aNowMs) noexcept;

    /**
     * Tell whether a game has the plugin an NPC comes from: without it, the game cannot show the NPC, which the plugin warning already says.
     *
     * @param acPlayer The game.
     * @param acCharacter The NPC.
     * @param aEntity The NPC's entity, for its reference.
     * @return True when it has the plugins of the NPC's reference and base.
     */
    bool HasPluginOf(const Player& acPlayer, const CharacterComponent& acCharacter, entt::entity aEntity) const noexcept;

    /**
     * Tell whether a game has every plugin another game's record names something of (AuditRules::PluginsNamed).
     *
     * @param acPlayer The game.
     * @param acRecord The other game's record.
     * @return True when it has them.
     */
    bool HasPluginsOf(const Player& acPlayer, const AuditRecord& acRecord) const noexcept;

    /**
     * Look for one NPC twice at one spot, run by two games.
     *
     * @param aNowMs Now.
     */
    void CheckDoubles(uint64_t aNowMs) noexcept;

    /**
     * Count the events whose window has passed, and log those a game missed.
     *
     * @param aNowMs Now.
     */
    void TakeDueEvents(uint64_t aNowMs) noexcept;

    /**
     * Compare where a shot landed in each game that saw it land with where it landed in its shooter's game, count it, and log it when they differ.
     *
     * @param acOutcome The impact, once its window passed.
     */
    void JudgeImpact(const AuditEvents::Outcome& acOutcome) noexcept;

    /**
     * Compare where each game drew one joint of a player's copy at a mark with where the player's own game drew it, and log a difference that opens or ends.
     *
     * @param acOutcome The joint at that mark, once its window passed.
     * @param aNowMs Now.
     */
    void JudgeBodyPoint(const AuditEvents::Outcome& acOutcome, uint64_t aNowMs) noexcept;

    /**
     * Count how far apart two games had one thing they were already compared on, for the averages.
     * One half a cell away is a teleport or a place gone wrong: it differs, but one such distance would hide all the others in the average.
     *
     * @param aKind The kind.
     * @param aUnits The distance, in game units.
     */
    void CountApart(uint16_t aKind, int64_t aUnits) noexcept;

    /**
     * Find the games that tell where a character's shots land: those showing it that hook impacts, the VR games; none when its own game does not, as then no impact counts.
     *
     * @param aCharacter The shooter's server id.
     * @return Their player ids.
     */
    std::vector<uint32_t> GamesTellingImpacts(uint32_t aCharacter) const noexcept;

    /**
     * Find the games that show an object: those whose latest report gave its lock, as each game reports the doors and containers of its player's cell.
     *
     * @param aObject The object's GameId, packed.
     * @return Their player ids.
     */
    std::vector<uint32_t> GamesShowingObject(uint64_t aObject) const noexcept;

    /**
     * Tell whether an impact is of a shot a copy launched itself, in a game that does not run its shooter: no shot of its owner, so nothing to match.
     *
     * @param acRecord The impact.
     * @param aPlayerId The game that reported it, by player id.
     * @return True for a copy's own shot.
     */
    bool IsCopysOwnShot(const AuditRecord& acRecord, uint32_t aPlayerId) const noexcept;

    /**
     * Count a shot a copy launched itself as missed by its owner's game, and log it: the other games see a projectile its owner never fired.
     *
     * @param acRecord The impact.
     * @param aPlayerId The game that reported it, by player id.
     */
    void NoteCopysOwnShot(const AuditRecord& acRecord, uint32_t aPlayerId) noexcept;

    /**
     * Name the games of a list for the log.
     *
     * @param acGames The games, by player id.
     * @return Their names, joined by commas.
     */
    std::string NameGames(const std::vector<uint32_t>& acGames) const noexcept;

    /**
     * Tell whether one more line of a kind may be written this minute; one that may not is counted.
     *
     * @param aKind The kind.
     * @return True when it may.
     */
    bool MayWriteLine(uint16_t aKind) noexcept;

    /**
     * Name what a record or watch is about, for the log: a character for NPC kinds, the game for the rest.
     *
     * @param aKind The kind.
     * @param aSubject The subject.
     * @param aDetail The detail, for a kind whose second actor is in it (a hit's hitter).
     * @return Its name.
     */
    std::string NameSubject(uint16_t aKind, uint64_t aSubject, uint64_t aDetail = 0) const noexcept;

    /**
     * Log each kind's minute, each game's clock and what was held back, then start a new minute.
     *
     * @param aNowMs Now.
     */
    void LogMinute(uint64_t aNowMs) noexcept;

    /**
     * Log each kind's session, every kind even with nothing compared, then start a new session.
     *
     * @param aNowMs Now.
     */
    void LogSession(uint64_t aNowMs) noexcept;


    World& m_world;
    AuditLedger::Book m_book;
    AuditEvents::Matcher m_events;
    AuditHits::Witness m_hits;
    AuditAsks::Questions m_questions;
    AuditLists::Waiting m_lists;
    //! Events each game dropped this minute before sending them, by player id.
    TiltedPhoques::Map<uint32_t, uint64_t> m_droppedByGames;
    TiltedPhoques::Map<uint32_t, Reports> m_reports;
    //! Each game's report delays this minute, by player id.
    TiltedPhoques::Map<uint32_t, std::vector<int64_t>> m_clockDelays;
    //! Each NPC's place as last seen, by server id.
    TiltedPhoques::Map<uint32_t, PlaceSeen> m_npcPlaces;
    //! The doubles found at the last search, so those gone are closed.
    TiltedPhoques::Set<uint64_t> m_doubles;
    //! The projectiles already named as not existing in another game, by packed GameId.
    TiltedPhoques::Set<uint64_t> m_lackedForms;
    //! When each game's first report came, by player id: the players already named in the log, and how long each has reported.
    TiltedPhoques::Map<uint32_t, uint64_t> m_firstReportMs;
    //! Lines written this minute, and those held back, by kind.
    std::array<uint32_t, AuditKinds::kCount> m_linesThisMinute{};
    std::array<uint32_t, AuditKinds::kCount> m_linesHeldBack{};
    //! Events dropped this minute: too far from now, too many in one report, or too many waiting.
    uint32_t m_eventsDropped{};
    //! Whether the games are being compared: the setting, as of the last update.
    bool m_isComparing{};
    uint64_t m_nextPassMs{};
    uint64_t m_nextWorldCheckMs{};
    uint64_t m_minuteEndsMs{};

    entt::scoped_connection m_reportConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_leaveConnection;
};
