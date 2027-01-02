#include <TiltedOnlinePCH.h>

#ifdef SKYRIMVR
#include <Games/Skyrim/Interface/UI.h>
#include <Helpers/PatchCheck.h>
#include <Helpers/Throttle.h>

#include <atomic>
#include <mutex>

/**
 * While a menu runs unpaused, its draw, the controller poll and the queued tasks run one after the other, as they do in a paused game.
 * The poll and the tasks let plugins call into the open menu: one asks a menu, from a queued task, what lies under the pointer.
 * In a running game the poll and the tasks run side by side on two threads, and the draw can run at the same moment.
 * A menu's movie used by two threads at once crashes the game.
 *
 * Not kept apart here: the fourth job list itself, where the menus' messages run beside that list's other jobs.
 * Nor are menus the mod leaves paused by its own list (kAllowList in UI.cpp), such as crafting and dialogue.
 */
namespace
{
/**
 * The game's check at the end of a frame's fourth job list, which runs the menus' messages.
 * While it says yes, the lists after it, with the poll and the tasks, wait until the frame is drawn.
 * The game does so for some of its menus; the unpaused ones are added.
 */
constexpr uintptr_t kWaitForDrawCheck = 0x649ADB;
// The frame's job that polls the controllers, and the function that runs the queued tasks; no address library names them.
constexpr uintptr_t kPollControllers = 0x64A0C0;
constexpr uintptr_t kRunQueuedTasks = 0x5BC100;

using TWaitForDraw = bool(const UI* apUI);
using TMenuWork = void(void* apThis);

TWaitForDraw* RealWaitForDraw = nullptr;
TMenuWork* RealDrawMenus = nullptr;
TMenuWork* RealPollControllers = nullptr;
TMenuWork* RealRunQueuedTasks = nullptr;

// Held by the poll or the tasks while a menu runs unpaused.
// A paused game runs the two one after the other on one thread, so neither ever waits for the other inside.
std::mutex s_pollOrTasks;
// How many of the three jobs are at work right now.
std::atomic<uint32_t> s_jobsAtWork{0};

/**
 * Count a moment when two of the jobs ran side by side with a menu unpaused, and say so at most every 10 s.
 *
 * @param acpJob The job that began while another was at work.
 */
void NoteOverlap(const char* acpJob)
{
    static std::mutex s_lock;
    static Throttle s_lines(std::chrono::seconds(10));
    static uint32_t s_overlaps = 0;

    std::scoped_lock lock(s_lock);
    ++s_overlaps;
    if (!s_lines.TakeTurn())
        return;
    spdlog::warn("MenuJobs: the draw, the poll or the tasks ran side by side while a menu was open, {} time(s) since the last line; last the {}", s_overlaps, acpJob);
    s_overlaps = 0;
}

/** Counts a job as at work for as long as it lives. */
class JobAtWork
{
public:
    /**
     * Count a job that begins, and note it when another is at work on an unpaused menu.
     *
     * @param acpJob The job, for the log.
     */
    explicit JobAtWork(const char* acpJob)
    {
        const bool cIsAlone = s_jobsAtWork.fetch_add(1) == 0;
        if (!cIsAlone && IsAnyMenuOpenUnpaused())
            NoteOverlap(acpJob);
    }

    /** Count the job as over. */
    ~JobAtWork()
    {
        s_jobsAtWork.fetch_sub(1);
    }

    JobAtWork(const JobAtWork&) = delete;
    JobAtWork& operator=(const JobAtWork&) = delete;
};

/**
 * Tell whether the frame's later jobs wait until the menus are drawn: as the game decides, and for every menu that runs unpaused.
 *
 * @param apUI The game's UI.
 * @return True when they wait.
 */
bool HookWaitForDraw(const UI* apUI)
{
    return RealWaitForDraw(apUI) || IsAnyMenuOpenUnpaused();
}

/**
 * The menus drawn: by the main thread, or by a job thread while the game is paused or loading.
 *
 * @param apUI The game's UI.
 */
void HookDrawMenus(void* apUI)
{
    const JobAtWork cJob("draw");
    RealDrawMenus(apUI);
}

/**
 * Run the controller poll or the queued tasks, after the other one when a menu runs unpaused.
 *
 * @param acpJob The job, for the log.
 * @param apRun The game's function that does it.
 * @param apThis Its first argument.
 */
void RunAlone(const char* acpJob, TMenuWork* apRun, void* apThis)
{
    std::unique_lock lock(s_pollOrTasks, std::defer_lock);
    if (IsAnyMenuOpenUnpaused())
        lock.lock();
    const JobAtWork cJob(acpJob);
    apRun(apThis);
}

/**
 * The frame's job that polls the controllers; plugins turn them into menu input there.
 *
 * @param apJobData What the job list hands the job; the game does not use it.
 */
void HookPollControllers(void* apJobData)
{
    RunAlone("controller poll", RealPollControllers, apJobData);
}

/**
 * The tasks the game and its plugins queued, run once a frame.
 *
 * @param apUnused The first argument; the game does not use it.
 */
void HookRunQueuedTasks(void* apUnused)
{
    RunAlone("queued tasks", RealRunQueuedTasks, apUnused);
}

/**
 * Hook a game function that no address library names, when it starts with the expected bytes.
 *
 * @param apReal Where the way to the game's own function goes.
 * @param apHook The function to run instead.
 * @param apFunction The game's function.
 * @param acExpected Its first bytes.
 */
void HookUnnamedJob(TMenuWork** apReal, TMenuWork* apHook, uint8_t* apFunction, const std::initializer_list<uint8_t> acExpected)
{
    if (!PatchCheck::Is(apFunction, acExpected))
    {
        spdlog::error("MenuJobs: {} is not the expected job ({}), leaving it alone; a plugin in an unpaused menu can crash the game", fmt::ptr(apFunction),
                      PatchCheck::Bytes(apFunction, acExpected.size()));
        return;
    }
    *apReal = reinterpret_cast<TMenuWork*>(apFunction);
    TP_HOOK(apReal, apHook);
}

TiltedPhoques::Initializer s_menuJobsHooks(
    []()
    {
        auto* pGame = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));

        uint8_t* pWaitForDraw = pGame + kWaitForDrawCheck;
        if (PatchCheck::IsCall(pWaitForDraw))
            TiltedPhoques::SwapCall(pWaitForDraw, RealWaitForDraw, &HookWaitForDraw);
        else
            spdlog::error("MenuJobs: {} is not the check at the end of a job list ({}), leaving it alone; an unpaused menu can be drawn while a plugin calls into it", fmt::ptr(pWaitForDraw),
                          PatchCheck::Bytes(pWaitForDraw, PatchCheck::kCallLength));

        POINTER_SKYRIMSE(TMenuWork, s_drawMenus, 79947, 79947);
        RealDrawMenus = s_drawMenus.Get();
        TP_HOOK(&RealDrawMenus, HookDrawMenus);

        HookUnnamedJob(&RealPollControllers, HookPollControllers, pGame + kPollControllers, {0x48, 0x8B, 0x0D, 0xD9, 0x16, 0x9A, 0x02, 0xE9, 0x64, 0x1A, 0xF7, 0xFF});
        HookUnnamedJob(&RealRunQueuedTasks, HookRunQueuedTasks, pGame + kRunQueuedTasks, {0x48, 0x83, 0xEC, 0x28, 0xE8, 0x47, 0xED, 0xD3, 0xFF, 0x48, 0x8B, 0x0D, 0x68, 0x16, 0xA4, 0x02});
    });
} // namespace
#endif
