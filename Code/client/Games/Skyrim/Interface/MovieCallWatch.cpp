// TEMPORARY (T-241): this whole file is a diagnostic, removed once T-241's cause is known.
// T-241: the game crashes in Scaleform's ActionScript code, reading a null value (SkyrimVR.exe+0xF41CF7, +0xF3F4AA,
// +0xF3FC3A), a few seconds after the Inventory or Magic menu opens unpaused while connected. The crashing thread is a
// job thread running a plugin's call into a menu's movie. Whether another thread was in that movie at the same moment
// is not known: these lines say it.
#include <Interface/MovieCallWatch.h>

#include <array>
#include <atomic>
#include <chrono>
#include <intrin.h>
#include <string>

#ifdef SKYRIMVR
#include <CrashHandler.h>
#include <Games/Skyrim/Interface/UI.h>
#endif

/**
 * TEMPORARY (T-241): log the movie a menu opened unpaused runs, so the watch's lines can be matched to that menu.
 *
 * @param acpMenuName The menu's name as the game knows it, such as "InventoryMenu"; null is logged as "?".
 * @param apMovie The menu's movie (IMenu::uiMovie); null when it has none.
 */
void MovieCallWatch::LogMenuMovie(const char* acpMenuName, const void* apMovie) noexcept
{
    spdlog::info("Movie call watch (T-241): {} runs movie {}", acpMenuName ? acpMenuName : "?", fmt::ptr(apMovie));
}

#ifdef SKYRIMVR
namespace
{
/** TEMPORARY (T-241): GFxValue::ObjectInterface::Invoke, a call into a movie's ActionScript by name (SE 80233, VR from the address library; CommonLib's signature). */
using TMovieInvoke = bool(void* apInterface, void* apObject, void* apResult, const char* acpName, const void* apArgs, uint64_t aArgCount,
                          bool aIsDisplayObject);
TMovieInvoke* RealMovieInvoke = nullptr;

/** TEMPORARY (T-241): UI::ProcessMessages, which hands the queued messages to the menus (key 82082, VR 0xF1A770). */
using TUiProcessMessages = void(UI* apUI);
TUiProcessMessages* RealUiProcessMessages = nullptr;

// TEMPORARY (T-241): how many calls into movies are followed at once; a call beyond them is counted, not followed.
constexpr size_t kFollowedCallSlots = 16;
// TEMPORARY (T-241): how many overlaps a session logs one by one; the rest are only counted.
constexpr uint32_t kOverlapsLoggedOneByOne = 20;
// TEMPORARY (T-241): how often the counts are logged, in milliseconds.
constexpr int64_t kSummaryIntervalMs = 10000;

/** TEMPORARY (T-241): what a thread is doing in Scaleform. */
enum class MovieUse
{
    CallIntoMovie, // a call into one movie by name, from a plugin or the game
    UiQueue,       // the handling of the UI's message queue, which runs the menus' ProcessMessage
};

/** TEMPORARY (T-241): one thread's use of Scaleform, as a log line names it. */
struct MovieUser
{
    MovieUse Use;
    uint32_t Thread;
    const void* Movie; // the movie called into; null for the UI queue
    void* Caller;      // the code that called into the movie; null for the UI queue
};

/** TEMPORARY (T-241): a call into a movie in progress, read by the other threads. */
struct FollowedCall
{
    std::atomic<uint32_t> Thread{0}; // 0 while the slot is free
    std::atomic<const void*> Movie{nullptr};
    std::atomic<void*> Caller{nullptr};
};

/** TEMPORARY (T-241): what was counted since the last summary line. */
struct MovieCallCounts
{
    std::atomic<uint64_t> Calls{0}; // calls made outside the UI queue's handling
    std::atomic<uint64_t> CallsOffMainThread{0};
    std::atomic<uint64_t> OverlapsWithUiQueue{0};
    std::atomic<uint64_t> OverlapsInSameMovie{0};
    std::atomic<uint64_t> CallsNotFollowed{0};
};

// TEMPORARY (T-241): the calls into movies in progress on all threads.
std::array<FollowedCall, kFollowedCallSlots> s_followedCalls;
// TEMPORARY (T-241): the thread handling the UI's message queue right now; 0 when none.
std::atomic<uint32_t> s_uiQueueThread{0};
// TEMPORARY (T-241): the counts for the next summary line, and how many overlaps this session logged one by one.
MovieCallCounts s_counts;
std::atomic<uint32_t> s_overlapsLogged{0};
// TEMPORARY (T-241): when the next summary line is due, in steady clock milliseconds; 0 before the first call.
std::atomic<int64_t> s_nextSummaryAtMs{0};
// TEMPORARY (T-241): how deep this thread is in calls into movies and in the UI queue's handling; only the outermost is followed.
thread_local uint32_t t_movieCallDepth = 0;
thread_local uint32_t t_uiQueueDepth = 0;

/**
 * TEMPORARY (T-241): name a thread for a log line, saying whether it is the game's main thread.
 *
 * @param aThread The thread's id.
 * @return Such as "the main thread 3884" or "thread 15484 (not the main thread 3884)".
 */
std::string DescribeThread(uint32_t aThread)
{
    const uint32_t cMainThread = GameMainThreadId();
    if (aThread == cMainThread)
        return fmt::format("the main thread {}", aThread);
    return fmt::format("thread {} (not the main thread {})", aThread, cMainThread);
}

/**
 * TEMPORARY (T-241): say who uses Scaleform, for a log line.
 *
 * @param acUser The thread and what it does there.
 * @return Such as "a call into movie 0x... from OpenCompositeInput.dll+0x58e00 on thread 15484 (not the main thread 3884)".
 */
std::string DescribeMovieUser(const MovieUser& acUser)
{
    if (acUser.Use == MovieUse::UiQueue)
        return fmt::format("the UI queue's handling on {}", DescribeThread(acUser.Thread));

    char caller[MAX_PATH + 64];
    CrashAddress::Describe(acUser.Caller, caller, sizeof(caller));
    return fmt::format("a call into movie {} from {} on {}", fmt::ptr(acUser.Movie), caller, DescribeThread(acUser.Thread));
}

/**
 * TEMPORARY (T-241): count an overlap, and log it while this session has logged fewer than kOverlapsLoggedOneByOne.
 *
 * @param acStarting The use that began.
 * @param acRunning The use already running on another thread when it began.
 */
void ReportOverlap(const MovieUser& acStarting, const MovieUser& acRunning)
{
    if (acStarting.Use == MovieUse::UiQueue || acRunning.Use == MovieUse::UiQueue)
        s_counts.OverlapsWithUiQueue.fetch_add(1);
    else
        s_counts.OverlapsInSameMovie.fetch_add(1);

    if (s_overlapsLogged.fetch_add(1) >= kOverlapsLoggedOneByOne)
        return;
    spdlog::warn("Movie call watch (T-241): {} began while {} was running", DescribeMovieUser(acStarting), DescribeMovieUser(acRunning));
}

/**
 * TEMPORARY (T-241): report the calls into movies running on other threads as a use begins: for a call, those into the
 * same movie; for the UI queue's handling, all of them.
 *
 * @param acStarting The use that begins.
 */
void ReportCallsRunningElsewhere(const MovieUser& acStarting)
{
    for (const FollowedCall& slot : s_followedCalls)
    {
        const uint32_t cThread = slot.Thread.load();
        const void* pMovie = slot.Movie.load();
        if (cThread == 0 || cThread == acStarting.Thread || !pMovie)
            continue;
        if (acStarting.Use == MovieUse::CallIntoMovie && pMovie != acStarting.Movie)
            continue;
        ReportOverlap(acStarting, MovieUser{MovieUse::CallIntoMovie, cThread, pMovie, slot.Caller.load()});
    }
}

/**
 * TEMPORARY (T-241): report the UI queue handled on another thread as a call into a movie begins.
 *
 * @param acCall The call that begins.
 */
void ReportUiQueueRunningElsewhere(const MovieUser& acCall)
{
    const uint32_t cUiQueueThread = s_uiQueueThread.load();
    if (cUiQueueThread == 0 || cUiQueueThread == acCall.Thread)
        return;
    ReportOverlap(acCall, MovieUser{MovieUse::UiQueue, cUiQueueThread, nullptr, nullptr});
}

/**
 * TEMPORARY (T-241): every 10 s, log what was counted and start counting again.
 * A period with no call off the main thread and no overlap logs nothing.
 */
void LogSummaryWhenDue()
{
    const int64_t cNowMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    int64_t dueAtMs = s_nextSummaryAtMs.load();
    if (cNowMs < dueAtMs || !s_nextSummaryAtMs.compare_exchange_strong(dueAtMs, cNowMs + kSummaryIntervalMs))
        return;
    // The first call only starts the first period.
    if (dueAtMs == 0)
        return;

    const uint64_t cCalls = s_counts.Calls.exchange(0);
    const uint64_t cCallsOffMainThread = s_counts.CallsOffMainThread.exchange(0);
    const uint64_t cOverlapsWithUiQueue = s_counts.OverlapsWithUiQueue.exchange(0);
    const uint64_t cOverlapsInSameMovie = s_counts.OverlapsInSameMovie.exchange(0);
    const uint64_t cCallsNotFollowed = s_counts.CallsNotFollowed.exchange(0);
    if (cCallsOffMainThread == 0 && cOverlapsWithUiQueue == 0 && cOverlapsInSameMovie == 0)
        return;
    spdlog::info("Movie call watch (T-241): since the last line, {} calls into movies outside the UI queue, {} of them off the main thread; "
                 "{} overlaps with the UI queue handled on another thread, {} with another thread's call into the same movie; {} calls not followed",
                 cCalls, cCallsOffMainThread, cOverlapsWithUiQueue, cOverlapsInSameMovie, cCallsNotFollowed);
}

/**
 * TEMPORARY (T-241): the movie an object interface belongs to.
 *
 * @param apInterface A GFxValue::ObjectInterface; null gives null.
 * @return Its first member, the movie root (CommonLib's layout); null for a null interface.
 */
const void* MovieOfInterface(const void* apInterface)
{
    return apInterface ? *static_cast<const void* const*>(apInterface) : nullptr;
}

/**
 * TEMPORARY (T-241): take a free slot for a call into a movie that begins, so the other threads can see it.
 *
 * @param acCall The call that begins.
 * @return Its slot, or null when every slot is taken (the call is then counted, not followed).
 */
FollowedCall* FollowCall(const MovieUser& acCall)
{
    for (FollowedCall& slot : s_followedCalls)
    {
        uint32_t freeThread = 0;
        if (!slot.Thread.compare_exchange_strong(freeThread, acCall.Thread))
            continue;
        slot.Caller.store(acCall.Caller);
        slot.Movie.store(acCall.Movie);
        return &slot;
    }
    s_counts.CallsNotFollowed.fetch_add(1);
    return nullptr;
}

/**
 * TEMPORARY (T-241): free the slot of a call that ended.
 *
 * @param apSlot The slot FollowCall gave; null does nothing.
 */
void EndFollowedCall(FollowedCall* apSlot)
{
    if (!apSlot)
        return;
    apSlot->Movie.store(nullptr);
    apSlot->Caller.store(nullptr);
    apSlot->Thread.store(0);
}

/**
 * TEMPORARY (T-241): count a call into a movie that begins outside the UI queue's handling, follow it, and report what
 * it meets on other threads.
 *
 * @param apInterface The movie's object interface, as Invoke got it.
 * @param apCaller The code that called Invoke.
 * @return The call's slot, for EndFollowedCall; null when it is not followed.
 */
FollowedCall* BeginFollowedCall(const void* apInterface, void* apCaller)
{
    const uint32_t cThread = GetCurrentThreadId();
    s_counts.Calls.fetch_add(1);
    if (cThread != GameMainThreadId())
        s_counts.CallsOffMainThread.fetch_add(1);

    const MovieUser cCall{MovieUse::CallIntoMovie, cThread, MovieOfInterface(apInterface), apCaller};
    FollowedCall* pSlot = FollowCall(cCall);
    ReportUiQueueRunningElsewhere(cCall);
    ReportCallsRunningElsewhere(cCall);
    LogSummaryWhenDue();
    return pSlot;
}

/**
 * TEMPORARY (T-241): the game's call into a movie's ActionScript by name, followed while it runs.
 *
 * @param apInterface The movie's object interface (GFxValue::ObjectInterface).
 * @param apObject The ActionScript object the function belongs to.
 * @param apResult Where the function's result goes; null when the caller wants none.
 * @param acpName The function's name.
 * @param apArgs The arguments, aArgCount values; null when there are none.
 * @param aArgCount How many arguments.
 * @param aIsDisplayObject Whether the object is a display object (a movie clip, a button or a text field).
 * @return What the game's Invoke returns: true when the movie ran the function.
 */
bool HookMovieInvoke(void* apInterface, void* apObject, void* apResult, const char* acpName, const void* apArgs, uint64_t aArgCount, bool aIsDisplayObject)
{
    const bool cOutermost = t_movieCallDepth == 0 && t_uiQueueDepth == 0;
    ++t_movieCallDepth;
    FollowedCall* pSlot = cOutermost ? BeginFollowedCall(apInterface, _ReturnAddress()) : nullptr;
    const bool cRan = RealMovieInvoke(apInterface, apObject, apResult, acpName, apArgs, aArgCount, aIsDisplayObject);
    EndFollowedCall(pSlot);
    --t_movieCallDepth;
    return cRan;
}

/**
 * TEMPORARY (T-241): the handling of the UI's message queue, followed while it runs.
 *
 * @param apUI The game's UI.
 */
void HookUiProcessMessages(UI* apUI)
{
    const bool cOutermost = t_uiQueueDepth == 0;
    const uint32_t cThread = GetCurrentThreadId();
    ++t_uiQueueDepth;
    if (cOutermost)
    {
        s_uiQueueThread.store(cThread);
        ReportCallsRunningElsewhere(MovieUser{MovieUse::UiQueue, cThread, nullptr, nullptr});
    }

    RealUiProcessMessages(apUI);

    if (cOutermost)
    {
        // Cleared only if no other thread took the queue in between.
        uint32_t ownThread = cThread;
        s_uiQueueThread.compare_exchange_strong(ownThread, 0);
    }
    --t_uiQueueDepth;
}

// TEMPORARY (T-241): puts in the two hooks; one whose address does not resolve is left out and logged by TP_HOOK.
TiltedPhoques::Initializer s_movieCallWatchInit(
    []()
    {
        POINTER_SKYRIMSE(TMovieInvoke, s_movieInvoke, 80233, 80233);
        RealMovieInvoke = s_movieInvoke.Get();
        TP_HOOK(&RealMovieInvoke, HookMovieInvoke);

        POINTER_SKYRIMSE(TUiProcessMessages, s_uiProcessMessages, 79945, 82082);
        RealUiProcessMessages = s_uiProcessMessages.Get();
        TP_HOOK(&RealUiProcessMessages, HookUiProcessMessages);

        spdlog::info("Movie call watch (T-241): on; it logs calls into menus' movies that meet another thread");
    });
} // namespace
#endif
