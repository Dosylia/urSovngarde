#pragma once

#include <Audit/NpcAudit.h>
#include <Audit/PlayerAudit.h>
#include <Audit/QuestAudit.h>
#include <Audit/WorldAudit.h>
#include <Structs/AuditRecord.h>

#include <initializer_list>

struct World;
struct TransportService;
struct UpdateEvent;
struct NotifyAuditAsk;

/**
 * @brief Tells the server, for the sync audit, what this game shows and saw (RequestAuditReport): its hour and weather, what each NPC and player shows (NpcAudit, PlayerAudit), how long it stood still, its quests (QuestAudit), and its events.
 * States are read on the same 2 s marks of the server's clock as the presence report, so two games' reports describe one moment.
 * Events are noted when they happen, from any thread, and sent with the next report with their moment on the server's clock.
 * Each reading is the game's own, never a value received from another game, so the server's comparison means something.
 * The game is read between frames on its main thread: in a frame its jobs change bodies, inventories and cells.
 * On a server that does not compare its players' games (ServerSettings::SyncAuditEnabled), no game state is read for it, no event is kept and nothing is sent.
 */
struct AuditService
{
    /**
     * Watch the frame's updates, to report on each 2 s mark, and the server's asks.
     *
     * @param aWorld The client's world.
     * @param aDispatcher Where the frame's update and the server's messages come from.
     * @param aTransport The connection to the server, and its clock.
     */
    AuditService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~AuditService() noexcept = default;

    TP_NOCOPYMOVE(AuditService);

    /**
     * Note an event this game saw now, from any thread; it goes with the next report.
     *
     * @param aKind The kind (AuditKinds::Kind).
     * @param aSubject Whom or what it is about.
     * @param aDetail A second key.
     * @param aNumbers What it is, as the kind says.
     */
    static void NoteEvent(uint16_t aKind, uint64_t aSubject, uint64_t aDetail, std::initializer_list<int64_t> aNumbers) noexcept;

    /**
     * Note an event about an actor known here by its form id, from any thread; the form ids become server ids when the report is sent.
     * An event whose actor has no server id by then is dropped: no other game knows it.
     *
     * @param aKind The kind (AuditKinds::Kind).
     * @param aSubjectFormId The actor it is about, by form id in this game.
     * @param aDetail A second key; a form id too when aDetailIsFormId.
     * @param aDetailIsFormId Whether the detail is another actor's form id, to be turned into its server id.
     * @param aTick When it happened, on the server's clock; 0 for now.
     * @param aNumbers What it is, as the kind says.
     * @param aFormIdNumberAt Which number is another actor's form id, to be turned into its server id (0 when it has none); none for no such number.
     */
    static void NoteFormEvent(uint16_t aKind, uint32_t aSubjectFormId, uint64_t aDetail, bool aDetailIsFormId, uint64_t aTick, std::initializer_list<int64_t> aNumbers,
                              std::optional<size_t> aFormIdNumberAt = std::nullopt) noexcept;

    /**
     * Tell whether this game reports to the sync audit, as of this frame: online, on a server that compares its players' games (Gameplay:bEnableSyncAudit).
     * For what costs something to read only for the audit; callable from any thread.
     *
     * @return True when it does.
     */
    static bool IsReporting() noexcept;

    /**
     * Sample the NPCs, and send the report when the server's clock passes a new mark.
     * Only between frames on the main thread, from the main loop, while the client's update does not run.
     */
    void ReportBetweenFrames() noexcept;

protected:
#ifdef SKYRIMVR
    /**
     * Read this player's own body in the update that sends it to the others, so both have the same moment.
     *
     * @param acEvent The frame's update.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
#endif

    /**
     * Take the server's asks: how many of an item the player holds is answered in the reports of the next 30 s, a list in full in one of the next; other kinds are only logged.
     *
     * @param acMessage The asks.
     */
    void OnAuditAsk(const NotifyAuditAsk& acMessage) noexcept;

    /**
     * List the items still being answered, dropping those asked too long ago.
     *
     * @return The items, as packed GameIds.
     */
    TiltedPhoques::Set<uint64_t> ItemsToAnswer() noexcept;

private:
    /**
     * Forget what belongs to the session that ended, and the events noted while this game does not report.
     */
    void ForgetSession() noexcept;

    /**
     * Tell whether a loading screen is up, or came since the last call; the NPCs seen before it are then forgotten.
     *
     * @return True when one is or did, so nothing of the world is to be read.
     */
    bool IsWorldAway() noexcept;

    /**
     * Take the lists to send with this report, the first asked first; the others wait for the next one.
     *
     * @return What the server asked for, at most AuditKinds::kMostListsPerReport.
     */
    TiltedPhoques::Vector<AuditRecord> TakeAskedLists() noexcept;

    /**
     * Make and send the report of a mark.
     *
     * @param aTick The server's clock now.
     * @param aIsWorldAway Whether a loading screen hides the world, so only the clock, the weather and the events go.
     */
    void SendReport(uint64_t aTick, bool aIsWorldAway) noexcept;

    /**
     * Add this game's hour, and whether a shared skip runs.
     *
     * @param aRecords The report's records.
     */
    void CollectGameTime(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add the weather this game shows, and where the player is under it.
     *
     * @param aRecords The report's records.
     */
    void CollectWeather(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept;

    /**
     * Add the events noted since the last report, each with its moment on the server's clock and its actors by server id, and how many were dropped.
     *
     * @param aRecords The report's records.
     * @param aNowTick The server's clock now.
     */
    void TakeEvents(TiltedPhoques::Vector<AuditRecord>& aRecords, uint64_t aNowTick) const noexcept;

    /**
     * List every actor's server id here by its form id, once for a report's events.
     *
     * @return The server ids, by form id.
     */
    TiltedPhoques::Map<uint32_t, uint32_t> ServerIdsByForm() const noexcept;

    /**
     * Keep the longest time between two frames since the last report; a loading screen is none.
     *
     * @param aNow Now.
     * @param aIsWorldAway Whether a loading screen hides the world, or came since the last frame.
     */
    void TimeFrame(std::chrono::steady_clock::time_point aNow, bool aIsWorldAway) noexcept;

    /**
     * Add the longest time this game stood still since the last report, when it was long enough to be seen, and start anew.
     *
     * @param aRecords The report's records.
     */
    void CollectStandstill(TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;

    World& m_world;
    TransportService& m_transport;
    //! The last mark of the server's clock reported on (AuditKinds::MarkOf).
    uint64_t m_lastMark{};
    //! What each NPC shows here, its legs sampled between reports.
    NpcAudit m_npcs;
    //! What each player character shows here.
    PlayerAudit m_players;
    //! What this game's quests are at: stages, scenes playing, quest items held.
    QuestAudit m_quests;
    //! What this game's world is at: the doors and containers of the player's cell, and the civil war.
    WorldAudit m_worldState;
    //! The items the server asked how many the player holds of, as packed GameIds, and until when each is answered.
    TiltedPhoques::Map<uint64_t, std::chrono::steady_clock::time_point> m_askedItems;
    //! The lists the server asked for in full, each sent with one of the next reports (AuditKinds::IsFingerprint).
    TiltedPhoques::Vector<AuditRecord> m_askedLists;
    //! When the NPCs' legs are sampled next.
    std::chrono::steady_clock::time_point m_nextLegSample{};
    //! How many loading screens the game had queued by the last look (UI::LoadingScreensQueued).
    uint32_t m_loadingScreens{};
    //! When the last frame ended, none after a loading screen; and the longest time between two since the last report.
    std::chrono::steady_clock::time_point m_lastFrameAt{};
    std::chrono::milliseconds m_longestFrame{};

#ifdef SKYRIMVR
    entt::scoped_connection m_updateConnection;
#endif
    entt::scoped_connection m_askConnection;
};
