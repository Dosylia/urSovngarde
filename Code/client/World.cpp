#include <TiltedOnlinePCH.h>

#include "World.h"
#include <CrashHandler.h>
#include <Helpers/PerfScope.h>

#include <Services/DiscoveryService.h>
#include <Services/InputService.h>
#include <Services/MenuService.h>
#include <Services/TransportService.h>
#include <Services/RunnerService.h>
#include <Services/ImguiService.h>
#include <Services/PapyrusService.h>
#include <Services/DiscordService.h>
#include <Services/ObjectService.h>
#include <Services/TurningPieceService.h>
#include <Services/DroppedItemService.h>
#include <Services/QuestService.h>
#include <Services/SceneService.h>
#include <Services/ActorValueService.h>
#include <Services/InventoryService.h>
#include <Services/MagicService.h>
#include <Services/CommandService.h>
#include <Services/CalendarService.h>
#include <Services/StringCacheService.h>
#include <Services/PlayerService.h>
#include <Services/CombatService.h>
#include <Services/CharacterService.h>
#include <Services/PresenceService.h>
#include <Services/AuditService.h>
#include <Games/Skyrim/Interface/IMenu.h>
#include <Games/Skyrim/Interface/UI.h>
#include <Services/WeatherService.h>
#include <Services/MapService.h>
#include <Services/VRConnectService.h>
#include <Services/LauncherLinkService.h>
#include <Services/SteamFriendsService.h>
#include <Services/TradeAskService.h>
#include <Services/TradeService.h>
#include <Services/VoiceService.h>
#include <Services/PlayerMarkerService.h>
#include <Services/ReviveService.h>
#include <Services/CurseGiftService.h>
#include <Services/SleepVoteService.h>

#include <Events/PreUpdateEvent.h>
#include <Events/UpdateEvent.h>

#include <ModCompat/BehaviorVar.h>  

World::World()
    : m_runner(m_dispatcher)
    , m_transport(*this, m_dispatcher)
    , m_modSystem(m_dispatcher)
    , m_lastFrameTime{std::chrono::high_resolution_clock::now()}
{
    ctx().emplace<ImguiService>();
    ctx().emplace<DiscoveryService>(*this, m_dispatcher);
    ctx().emplace<OverlayService>(*this, m_transport, m_dispatcher);
    ctx().emplace<InputService>(ctx().at<OverlayService>());
    ctx().emplace<MenuService>(*this, m_dispatcher);
    ctx().emplace<CharacterService>(*this, m_dispatcher, m_transport);
    ctx().emplace<DebugService>(m_dispatcher, *this, m_transport, ctx().at<ImguiService>());
    ctx().emplace<PapyrusService>(m_dispatcher);
    ctx().emplace<DiscordService>(m_dispatcher);
    ctx().emplace<ObjectService>(*this, m_dispatcher, m_transport);
    ctx().emplace<TurningPieceService>(*this, m_dispatcher, m_transport);
    ctx().emplace<DroppedItemService>(*this, m_dispatcher, m_transport);
    ctx().emplace<CalendarService>(*this, m_dispatcher, m_transport);
    ctx().emplace<QuestService>(*this, m_dispatcher);
    ctx().emplace<SceneService>(*this, m_dispatcher, m_transport);
    ctx().emplace<PartyService>(*this, m_dispatcher, m_transport);
    ctx().emplace<ActorValueService>(*this, m_dispatcher, m_transport);
    ctx().emplace<InventoryService>(*this, m_dispatcher, m_transport);
    ctx().emplace<MagicService>(*this, m_dispatcher, m_transport);
    ctx().emplace<CommandService>(*this, m_transport, m_dispatcher);
    ctx().emplace<PlayerService>(*this, m_dispatcher, m_transport);
    ctx().emplace<StringCacheService>(m_dispatcher);
    ctx().emplace<CombatService>(*this, m_transport, m_dispatcher);
    ctx().emplace<PresenceService>(*this, m_dispatcher, m_transport);
    ctx().emplace<AuditService>(*this, m_dispatcher, m_transport);
    ctx().emplace<WeatherService>(*this, m_transport, m_dispatcher);
    ctx().emplace<MapService>(*this, m_dispatcher, m_transport);
    ctx().emplace<VoiceService>(*this, m_dispatcher);
    ctx().emplace<PlayerMarkerService>(*this, m_dispatcher);
    ctx().emplace<ReviveService>(*this, m_dispatcher, m_transport);
    ctx().emplace<CurseGiftService>(*this, m_dispatcher, m_transport);
    ctx().emplace<SleepVoteService>(m_dispatcher, m_transport, ctx().at<CalendarService>());
    ctx().emplace<VRConnectService>(*this, m_dispatcher, m_transport);
    ctx().emplace<LauncherLinkService>(*this, m_dispatcher);
    ctx().emplace<SteamFriendsService>(*this, m_dispatcher, m_transport);
    ctx().emplace<TradeService>(*this, m_dispatcher, m_transport);
    ctx().emplace<TradeAskService>(*this, m_dispatcher);

    BehaviorVar::Get()->Init();
}

World::~World() = default;

void World::Update() noexcept
{
    FreezeWatchdog::Beat();

    const auto cNow = std::chrono::high_resolution_clock::now();
    const auto cDelta = cNow - m_lastFrameTime;
    m_lastFrameTime = cNow;

    const auto cDeltaSeconds = std::chrono::duration_cast<std::chrono::duration<double>>(cDelta).count();

    PerfFrame::Get().Reset();
    const auto cUpdateStart = std::chrono::steady_clock::now();

    m_dispatcher.trigger(PreUpdateEvent(cDeltaSeconds));

    // Force run this before so we get the tasks scheduled to run
    {
        PerfScope perfScope("RunnerService tasks");
        m_runner.OnUpdate(UpdateEvent(cDeltaSeconds));
    }
    m_dispatcher.trigger(UpdateEvent(cDeltaSeconds));

    const double frameMs = cDeltaSeconds * 1000.0;
    const double updateMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cUpdateStart).count();

    // A slow mod update is ours to fix, so it is reported as it happens (at most once a second).
    // Slow frames in general are summed up in ReportPerformance instead of one line per spike.
    if (updateMs > 5.0)
    {
        static std::chrono::steady_clock::time_point s_lastReport;
        const auto now = std::chrono::steady_clock::now();
        if (now - s_lastReport >= std::chrono::seconds(1))
        {
            const auto& perf = PerfFrame::Get();
            spdlog::warn("Mod update took {:.1f} ms, slowest section {} {:.1f} ms", updateMs, perf.SlowestSection ? perf.SlowestSection : "none", perf.SlowestMs);
            s_lastReport = now;
        }
    }

    ReportPerformance(frameMs, updateMs);
}

void World::ReportPerformance(double aFrameMs, double aUpdateMs) noexcept
{
    constexpr auto kInterval = std::chrono::seconds(30);

    // Frame gaps over 2 s are loading screens.
    if (aFrameMs < 2000.0)
    {
        m_perfFrameTimes.push_back(static_cast<float>(aFrameMs));
        m_perfUpdateTotalMs += aUpdateMs;
        m_perfUpdateMaxMs = std::max(m_perfUpdateMaxMs, aUpdateMs);
    }

    const auto now = std::chrono::steady_clock::now();
    if (m_perfIntervalStart == std::chrono::steady_clock::time_point{})
        m_perfIntervalStart = now;

    if (now - m_perfIntervalStart < kInterval || m_perfFrameTimes.empty())
        return;

    const size_t frames = m_perfFrameTimes.size();
    double totalMs = 0.0;
    size_t over50 = 0;
    for (float ms : m_perfFrameTimes)
    {
        totalMs += ms;
        over50 += ms > 50.f;
    }
    std::sort(m_perfFrameTimes.begin(), m_perfFrameTimes.end());
    const auto percentile = [this, frames](double aFraction) { return m_perfFrameTimes[std::min(frames - 1, static_cast<size_t>(frames * aFraction))]; };
    const double averageMs = totalMs / frames;

    std::string hooks;
    constexpr std::array<const char*, static_cast<size_t>(PerfCounter::kCount)> kNames{"VR pose", "inventory apply", "actor spawn", "equipment snapshot", "audit", "copy repairs"};
    auto& slots = PerfCounters::Get();
    for (size_t i = 0; i < slots.size(); ++i)
    {
        const uint64_t nanoseconds = slots[i].Nanoseconds.exchange(0);
        const uint32_t calls = slots[i].Calls.exchange(0);
        const uint64_t longest = slots[i].LongestNanoseconds.exchange(0);
        if (calls)
            hooks += fmt::format(", {} {:.2f} ms/frame ({} calls, longest {:.1f} ms)", kNames[i], nanoseconds / 1e6 / frames, calls, longest / 1e6);
    }

    // The pause counter and open menus show whether a menu holds the world; a star marks a menu with the pause flag.
    std::string pause;
    if (UI* pUi = UI::Get())
    {
        pause = fmt::format("; pause counter {}, {} menus open", pUi->numPausesGame, pUi->menuStack.length);
        for (uint32_t i = 0; i < pUi->menuStack.length && i < 12; ++i)
        {
            IMenu* pMenu = pUi->menuStack[i];
            const BSFixedString* pName = pMenu ? pUi->LookupMenuNameByInstance(pMenu) : nullptr;
            pause += fmt::format("{}{}{}", i == 0 ? ": " : ", ", pName ? pName->AsAscii() : "?", pMenu && pMenu->PausesGame() ? "*" : "");
        }
    }

    spdlog::info("Perf last {} s: {} frames, avg {:.1f} ms ({:.0f} fps), p95 {:.1f} ms, p99 {:.1f} ms, {} frames over 50 ms; mod update avg {:.2f} ms, max {:.1f} ms, longest frame {:.0f} ms{}{}",
                 std::chrono::duration_cast<std::chrono::seconds>(now - m_perfIntervalStart).count(), frames, averageMs, 1000.0 / averageMs, percentile(0.95),
                 percentile(0.99), over50, m_perfUpdateTotalMs / frames, m_perfUpdateMaxMs, m_perfFrameTimes.back(), hooks, pause);

    m_perfFrameTimes.clear();
    m_perfUpdateTotalMs = 0.0;
    m_perfUpdateMaxMs = 0.0;
    m_perfIntervalStart = now;
}

RunnerService& World::GetRunner() noexcept
{
    return m_runner;
}

TransportService& World::GetTransport() noexcept
{
    return m_transport;
}

ModSystem& World::GetModSystem() noexcept
{
    return m_modSystem;
}

uint64_t World::GetTick() const noexcept
{
    return m_transport.GetClock().GetCurrentTick();
}

void World::Create() noexcept
{
    if (!entt::locator<World>::has_value())
    {
        entt::locator<World>::emplace();
    }
}

World& World::Get() noexcept
{
    return entt::locator<World>::value();
}
