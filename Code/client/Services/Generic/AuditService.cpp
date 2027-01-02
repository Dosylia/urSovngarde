#include <TiltedOnlinePCH.h>

#include <Services/AuditService.h>
#include <Audit/BodyAudit.h>
#include <Audit/GameIdNumbers.h>

#include <AuditKinds.h>
#include <World.h>
#include <Utils.h>
#include <Events/UpdateEvent.h>
#include <Games/ActorExtension.h>
#include <Messages/NotifyAuditAsk.h>
#include <Messages/RequestAuditReport.h>
#include <Services/CalendarService.h>
#include <Services/TransportService.h>
#include <Services/WeatherService.h>

#include <Forms/TESObjectCELL.h>
#include <Forms/TESWeather.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Helpers/GameScreens.h>
#include <Helpers/PerfScope.h>
#include <Forms/TESWorldSpace.h>
#include <PlayerCharacter.h>
#include <Sky/Sky.h>
#include <TimeManager.h>

#include <atomic>
#include <mutex>

namespace
{

//! An event older than this when it is sent is dropped: the server would not believe its moment.
constexpr auto cOldestEvent = std::chrono::seconds(20);
//! A game that draws no frame for this long stands still for its player.
constexpr auto cStandstill = std::chrono::milliseconds(1000);

/**
 * An event noted, with the moment on this machine's steady clock, turned into the server's clock when it is sent.
 */
struct NotedEvent
{
    AuditRecord Record;
    std::chrono::steady_clock::time_point At;
    //! The subject, and the detail when DetailIsFormId, are form ids here, turned into server ids when sent.
    bool SubjectIsFormId{};
    bool DetailIsFormId{};
    //! A number that is an actor's form id here, turned into its server id when sent, 0 when it has none.
    std::optional<size_t> FormIdNumberAt{};
};

std::mutex s_eventsLock;
TiltedPhoques::Vector<NotedEvent> s_events;
//! Events noted and dropped since the last report, as more waited than one report takes.
uint32_t s_eventsDropped{};
//! Whether this game reports to the sync audit, set once a frame (ReportBetweenFrames).
std::atomic<bool> s_isReporting{};

/**
 * Keep an event noted, unless this game does not report, or as many wait as one report takes; one dropped for that is counted.
 *
 * @param aNoted The event.
 */
void Keep(NotedEvent&& aNoted) noexcept
{
    if (!s_isReporting)
        return;
    std::scoped_lock lock(s_eventsLock);
    if (s_events.size() < AuditKinds::kMostEventsPerReport)
        s_events.push_back(std::move(aNoted));
    else
        ++s_eventsDropped;
}
} // namespace

/**
 * Watch the frame's updates, to report on each 2 s mark, and the server's asks.
 *
 * @param aWorld The client's world.
 * @param aDispatcher Where the frame's update and the server's messages come from.
 * @param aTransport The connection to the server, and its clock.
 */
AuditService::AuditService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept
    : m_world(aWorld)
    , m_transport(aTransport)
    , m_npcs(aWorld)
    , m_players(aWorld)
    , m_quests(aWorld)
    , m_worldState(aWorld)
#ifdef SKYRIMVR
    , m_updateConnection(aDispatcher.sink<UpdateEvent>().connect<&AuditService::OnUpdate>(this))
#endif
    , m_askConnection(aDispatcher.sink<NotifyAuditAsk>().connect<&AuditService::OnAuditAsk>(this))
{
}

/**
 * Tell whether this game reports to the sync audit, as of this frame: online, on a server that compares its players' games (Gameplay:bEnableSyncAudit).
 * For what costs something to read only for the audit; callable from any thread.
 *
 * @return True when it does.
 */
bool AuditService::IsReporting() noexcept
{
    return s_isReporting;
}

/**
 * Note an event this game saw now, from any thread; it goes with the next report.
 *
 * @param aKind The kind (AuditKinds::Kind).
 * @param aSubject Whom or what it is about.
 * @param aDetail A second key.
 * @param aNumbers What it is, as the kind says.
 */
void AuditService::NoteEvent(const uint16_t aKind, const uint64_t aSubject, const uint64_t aDetail, const std::initializer_list<int64_t> aNumbers) noexcept
{
    Keep(NotedEvent{AuditRecord{aKind, aSubject, aDetail, 0, TiltedPhoques::Vector<int64_t>(aNumbers)}, std::chrono::steady_clock::now()});
}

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
void AuditService::NoteFormEvent(const uint16_t aKind, const uint32_t aSubjectFormId, const uint64_t aDetail, const bool aDetailIsFormId, const uint64_t aTick,
                                 const std::initializer_list<int64_t> aNumbers, const std::optional<size_t> aFormIdNumberAt) noexcept
{
    Keep(NotedEvent{AuditRecord{aKind, aSubjectFormId, aDetail, aTick, TiltedPhoques::Vector<int64_t>(aNumbers)}, std::chrono::steady_clock::now(), true, aDetailIsFormId,
                    aFormIdNumberAt});
}

#ifdef SKYRIMVR
/**
 * Read this player's own body in the update that sends it to the others, so both have the same moment.
 *
 * @param acEvent The frame's update.
 */
void AuditService::OnUpdate(const UpdateEvent&) noexcept
{
    if (IsReporting())
        BodyAudit::NoteOwnBody();
}
#endif

/**
 * Sample the NPCs, and send the report when the server's clock passes a new mark.
 * Only between frames on the main thread, from the main loop, while the client's update does not run.
 */
void AuditService::ReportBetweenFrames() noexcept
{
    // Online means the server has accepted this player: it kicks a connection that sends anything before.
    const bool cIsReporting = m_transport.IsOnline() && m_world.GetServerSettings().SyncAuditEnabled;
    // Only when it starts or stops: forgetting drops the body nodes kept too (ShownBody), which others read while nothing is reported.
    if (s_isReporting.exchange(cIsReporting) != cIsReporting)
        ForgetSession();
    if (!cIsReporting)
        return;
    PerfCounterScope perfScope(PerfCounter::kAudit);
    const bool cIsWorldAway = IsWorldAway();
    // Legs are judged by how far the feet swing over the window, and deaths by when they happen, so NPCs are sampled a few times a second.
    const auto cNow = std::chrono::steady_clock::now();
    TimeFrame(cNow, cIsWorldAway);
    if (!cIsWorldAway && cNow >= m_nextLegSample)
    {
        m_nextLegSample = cNow + std::chrono::milliseconds(250);
        m_npcs.Sample();
    }
    const uint64_t cTick = m_transport.GetClock().GetCurrentTick();
    const uint64_t cMark = AuditKinds::MarkOf(cTick);
    if (cMark == m_lastMark)
        return;
    m_lastMark = cMark;
    SendReport(cTick, cIsWorldAway);
}

/**
 * Forget what belongs to the session that ended, and the events noted while this game does not report.
 */
void AuditService::ForgetSession() noexcept
{
    {
        std::scoped_lock lock(s_eventsLock);
        s_events.clear();
        s_eventsDropped = 0;
    }
    m_quests.ForgetSession();
    m_npcs.ForgetAll();
    m_askedItems.clear();
    m_askedLists.clear();
    m_lastFrameAt = {};
    m_longestFrame = {};
}

/**
 * Keep the longest time between two frames since the last report; a loading screen is none.
 *
 * @param aNow Now.
 * @param aIsWorldAway Whether a loading screen hides the world, or came since the last frame.
 */
void AuditService::TimeFrame(const std::chrono::steady_clock::time_point aNow, const bool aIsWorldAway) noexcept
{
    if (!aIsWorldAway && m_lastFrameAt != std::chrono::steady_clock::time_point{})
        m_longestFrame = std::max(m_longestFrame, std::chrono::duration_cast<std::chrono::milliseconds>(aNow - m_lastFrameAt));
    m_lastFrameAt = aIsWorldAway ? std::chrono::steady_clock::time_point{} : aNow;
}

/**
 * Add the longest time this game stood still since the last report, when it was long enough to be seen, and start anew.
 *
 * @param aRecords The report's records.
 */
void AuditService::CollectStandstill(TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept
{
    const auto cLongest = std::exchange(m_longestFrame, {});
    if (cLongest >= cStandstill)
        aRecords.push_back(AuditRecord{AuditKinds::kStoodStill, 0, 0, 0, {static_cast<int64_t>(cLongest.count())}});
}

/**
 * Tell whether a loading screen is up, or came since the last call; the NPCs seen before it are then forgotten.
 *
 * @return True when one is or did, so nothing of the world is to be read.
 */
bool AuditService::IsWorldAway() noexcept
{
    const uint32_t cLoadingScreens = UI::LoadingScreensQueued();
    const bool cIsNewOne = cLoadingScreens != m_loadingScreens;
    m_loadingScreens = cLoadingScreens;
    if (!cIsNewOne && !GameScreens::IsLoading() && !GameScreens::IsMainMenu())
        return false;
    m_npcs.ForgetAll();
    return true;
}

/**
 * Take the lists to send with this report, the first asked first; the others wait for the next one.
 *
 * @return What the server asked for, at most AuditKinds::kMostListsPerReport.
 */
TiltedPhoques::Vector<AuditRecord> AuditService::TakeAskedLists() noexcept
{
    const auto cEnd = m_askedLists.begin() + std::min(m_askedLists.size(), AuditKinds::kMostListsPerReport);
    TiltedPhoques::Vector<AuditRecord> taken(m_askedLists.begin(), cEnd);
    m_askedLists.erase(m_askedLists.begin(), cEnd);
    return taken;
}

/**
 * Make and send the report of a mark.
 *
 * @param aTick The server's clock now.
 * @param aIsWorldAway Whether a loading screen hides the world, so only the clock, the weather and the events go.
 */
void AuditService::SendReport(const uint64_t aTick, const bool aIsWorldAway) noexcept
{
    RequestAuditReport report{};
    report.SampleTick = aTick;
    if (!aIsWorldAway)
    {
        m_npcs.Collect(report.Records);
        m_players.Collect(report.Records);
        m_quests.Collect(report.Records, aTick, ItemsToAnswer());
        m_worldState.Collect(report.Records);
        m_worldState.AddLists(TakeAskedLists(), report.Records);
    }
    CollectStandstill(report.Records);
    CollectGameTime(report.Records);
    CollectWeather(report.Records);
    TakeEvents(report.Records, aTick);
    m_transport.Send(report);
}

/**
 * Take the server's asks: how many of an item the player holds is answered in the reports of the next 30 s, a list in full in one of the next; other kinds are only logged.
 *
 * @param acMessage The asks.
 */
void AuditService::OnAuditAsk(const NotifyAuditAsk& acMessage) noexcept
{
    const auto cUntil = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    for (const AuditRecord& acAsk : acMessage.Asks)
    {
        const bool cIsList = AuditKinds::IsFingerprint(acAsk.Kind);
        if (acAsk.Kind == AuditKinds::kItemHeld && m_askedItems.size() < AuditKinds::kMostEventsPerReport)
            m_askedItems[acAsk.Subject] = cUntil;
        else if (cIsList && m_askedLists.size() < AuditKinds::kMostEventsPerReport)
            m_askedLists.push_back(acAsk);
        else if (acAsk.Kind != AuditKinds::kItemHeld && !cIsList)
            spdlog::info("Audit: the server asks about kind {} ({}) subject {:X}; this build does not answer it", acAsk.Kind, AuditKinds::NameOf(acAsk.Kind), acAsk.Subject);
    }
}

/**
 * List the items still being answered, dropping those asked too long ago.
 *
 * @return The items, as packed GameIds.
 */
TiltedPhoques::Set<uint64_t> AuditService::ItemsToAnswer() noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    TiltedPhoques::Set<uint64_t> items;
    for (auto it = m_askedItems.begin(); it != m_askedItems.end();)
    {
        if (cNow >= it->second)
        {
            it = m_askedItems.erase(it);
            continue;
        }
        items.insert(it->first);
        ++it;
    }
    return items;
}

/**
 * Add this game's hour, and whether a shared skip runs.
 *
 * @param aRecords The report's records.
 */
void AuditService::CollectGameTime(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    const TimeData* pTime = TimeData::Get();
    if (!pTime || !pTime->GameHour)
        return;
    const bool cInSkip = m_world.ctx().at<CalendarService>().IsSharedSkipRunning();
    aRecords.push_back(AuditRecord{AuditKinds::kGameTime, 0, 0, 0, {static_cast<int64_t>(std::lround(pTime->GameHour->f * 1000.f)), cInSkip ? 1 : 0}});
}

/**
 * Add the weather this game shows, and where the player is under it.
 *
 * @param aRecords The report's records.
 */
void AuditService::CollectWeather(TiltedPhoques::Vector<AuditRecord>& aRecords) const noexcept
{
    Sky* pSky = Sky::Get();
    const TESWeather* pWeather = pSky ? pSky->GetWeather() : nullptr;
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    const TESObjectCELL* pCell = pPlayer ? pPlayer->GetParentCellEx() : nullptr;
    if (!pWeather || !pCell)
        return;
    const TESWorldSpace* pWorld = pPlayer->GetWorldSpace();
    AuditRecord record{AuditKinds::kWeather, 0, 0, 0, {}};
    if (!AddGameIdNumbers(m_world.GetModSystem(), pWeather->formID, record.Numbers))
        return;
    record.Numbers.push_back(pCell->IsInterior() ? 1 : 0);
    if (!AddGameIdNumbers(m_world.GetModSystem(), pWorld ? pWorld->formID : 0, record.Numbers))
        return;
    record.Numbers.push_back(pWeather->formID == WeatherService::kMapWeatherId ? 1 : 0);
    aRecords.push_back(std::move(record));
}

/**
 * Add the events noted since the last report, each with its moment on the server's clock and its actors by server id, and how many were dropped.
 *
 * @param aRecords The report's records.
 * @param aNowTick The server's clock now.
 */
void AuditService::TakeEvents(TiltedPhoques::Vector<AuditRecord>& aRecords, const uint64_t aNowTick) const noexcept
{
    TiltedPhoques::Vector<NotedEvent> events;
    uint32_t dropped = 0;
    {
        std::scoped_lock lock(s_eventsLock);
        events.swap(s_events);
        dropped = std::exchange(s_eventsDropped, 0);
    }
    if (dropped != 0)
        aRecords.push_back(AuditRecord{AuditKinds::kEventsDropped, 0, 0, 0, {dropped}});
    const TiltedPhoques::Map<uint32_t, uint32_t> cServerIds = ServerIdsByForm();
    const auto cNow = std::chrono::steady_clock::now();
    for (NotedEvent& noted : events)
    {
        if (cNow - noted.At > cOldestEvent)
            continue;
        const auto cServerIdOf = [&cServerIds](const uint64_t aFormId)
        {
            const auto cFound = cServerIds.find(static_cast<uint32_t>(aFormId));
            return cFound != cServerIds.end() ? cFound->second : 0u;
        };
        if (noted.SubjectIsFormId)
            noted.Record.Subject = cServerIdOf(noted.Record.Subject);
        if (noted.DetailIsFormId)
            noted.Record.Detail = cServerIdOf(noted.Record.Detail);
        if (noted.FormIdNumberAt && *noted.FormIdNumberAt < noted.Record.Numbers.size())
        {
            int64_t& formIdNumber = noted.Record.Numbers[*noted.FormIdNumberAt];
            formIdNumber = formIdNumber != 0 ? cServerIdOf(static_cast<uint64_t>(formIdNumber)) : 0;
        }
        if (noted.Record.Subject == 0 || (noted.DetailIsFormId && noted.Record.Detail == 0))
            continue;
        // The server's clock then, when the caller did not give it: now, less the time the event waited here.
        const auto cWaitedMs = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(cNow - noted.At).count());
        if (noted.Record.Tick == 0)
            noted.Record.Tick = aNowTick > cWaitedMs ? aNowTick - cWaitedMs : 1;
        aRecords.push_back(std::move(noted.Record));
    }
}

/**
 * List every actor's server id here by its form id, once for a report's events.
 *
 * @return The server ids, by form id.
 */
TiltedPhoques::Map<uint32_t, uint32_t> AuditService::ServerIdsByForm() const noexcept
{
    TiltedPhoques::Map<uint32_t, uint32_t> ids;
    const auto localView = m_world.view<FormIdComponent, LocalComponent>();
    for (const auto cEntity : localView)
        ids[localView.get<FormIdComponent>(cEntity).Id] = localView.get<LocalComponent>(cEntity).Id;
    const auto remoteView = m_world.view<FormIdComponent, RemoteComponent>();
    for (const auto cEntity : remoteView)
        ids[remoteView.get<FormIdComponent>(cEntity).Id] = remoteView.get<RemoteComponent>(cEntity).Id;
    return ids;
}
