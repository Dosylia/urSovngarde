#include <TiltedOnlinePCH.h>

#include <Copies/RecentModelChanges.h>

#include <Actor.h>

#include <atomic>
#include <chrono>

namespace RecentModelChanges
{
namespace
{
struct Entry
{
    uint64_t Address{};
    uint32_t FormId{};
    Kind What{};
    uint64_t Stamp{}; // steady_clock ticks
};

Entry s_ring[kCount]{};
std::atomic<uint32_t> s_next{0};

const char* KindName(const Kind aKind) noexcept
{
    switch (aKind)
    {
    case Kind::ItemsChanged: return "items changed";
    case Kind::Equip: return "equipped";
    case Kind::Unequip: return "unequipped";
    case Kind::WeaponDrawn: return "weapon drawn or sheathed";
    case Kind::Disable: return "switched off";
    case Kind::Enable: return "switched on";
    case Kind::Moved: return "moved";
    case Kind::Killed: return "killed";
    case Kind::Revived: return "revived";
    case Kind::Rebuilt: return "rebuilt";
    case Kind::Deleted: return "deleted";
    }
    return "?";
}

/**
 * Read the clock the ring's entries are stamped with.
 *
 * @return steady_clock ticks now.
 */
uint64_t ReadClockTicks() noexcept
{
    return static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
}

/**
 * Count how long before a moment a ring entry was written, for the log.
 *
 * @param aStamp The entry's steady_clock ticks.
 * @param aNow The moment, in the same ticks.
 * @return Milliseconds between them; 0 for a stamp after the moment.
 */
uint64_t CountMillisecondsBetween(const uint64_t aStamp, const uint64_t aNow) noexcept
{
    // steady_clock ticks are nanoseconds on MSVC; this only has to be readable, not exact.
    return aNow > aStamp ? (aNow - aStamp) / 1000000ull : 0ull;
}

/**
 * Find the newest change to one actor's 3D that the ring still holds, of the kinds asked for.
 *
 * @param apActor The actor; null finds none.
 * @param acIsWanted Tells whether a kind of change is asked for.
 * @return The change, or null when the ring holds none.
 */
template <class TIsWanted> const Entry* FindNewestChange(const Actor* apActor, const TIsWanted& acIsWanted) noexcept
{
    const uint32_t cWritten = s_next.load(std::memory_order_relaxed);
    if (!apActor || cWritten == 0)
        return nullptr;

    const uint64_t cAddress = reinterpret_cast<uint64_t>(apActor);
    const uint32_t cHeld = cWritten < kCount ? cWritten : static_cast<uint32_t>(kCount);
    for (uint32_t i = 1; i <= cHeld; ++i)
    {
        const Entry& entry = s_ring[(cWritten - i) % kCount];
        if (entry.Address == cAddress && entry.FormId == apActor->formID && acIsWanted(entry.What))
            return &entry;
    }
    return nullptr;
}
} // namespace

void Note(const Actor* apActor, const Kind aKind) noexcept
{
    if (!apActor)
        return;

    const uint64_t cAddress = reinterpret_cast<uint64_t>(apActor);
    const uint64_t cStamp = ReadClockTicks();
    if (const uint32_t cWritten = s_next.load(std::memory_order_relaxed); cWritten != 0)
    {
        Entry& newest = s_ring[(cWritten - 1) % kCount];
        if (newest.Address == cAddress && newest.FormId == apActor->formID && newest.What == aKind)
        {
            newest.Stamp = cStamp;
            return;
        }
    }

    const uint32_t cSlot = s_next.fetch_add(1, std::memory_order_relaxed) % kCount;
    s_ring[cSlot] = Entry{cAddress, apActor->formID, aKind, cStamp};
}

void Report(const uint64_t* apRegisters, const size_t aRegisterCount, const uint64_t* apStack, const size_t aStackWords) noexcept
{
    constexpr uint32_t cNewestShown = 16;
    static const char* const kRegisterNames[] = {"Rax", "Rcx", "Rdx", "Rbx", "Rsi", "Rdi", "Rbp", "R8", "R9", "R10", "R11", "R12", "R13", "R14", "R15"};

    const uint32_t cWritten = s_next.load(std::memory_order_relaxed);
    if (cWritten == 0)
    {
        spdlog::error("RecentModelChanges: this client changed no actor's 3D this session.");
        return;
    }

    const uint64_t cNow = ReadClockTicks();
    const uint32_t cHeld = cWritten < kCount ? cWritten : static_cast<uint32_t>(kCount);
    spdlog::error(
        "RecentModelChanges: the last changes this client made to an actor's 3D, newest first, checked against the crashing registers and the crashing thread's stack ({} words).",
        aStackWords);

    bool matched = false;
    for (uint32_t i = 1; i <= cHeld; ++i)
    {
        const Entry& entry = s_ring[(cWritten - i) % kCount];
        if (!entry.Address)
            continue;

        int inRegister = -1;
        for (size_t r = 0; r < aRegisterCount && inRegister < 0; ++r)
            if (apRegisters[r] == entry.Address)
                inRegister = static_cast<int>(r);

        int64_t onStack = -1;
        for (size_t w = 0; w < aStackWords && onStack < 0; ++w)
            if (apStack[w] == entry.Address)
                onStack = static_cast<int64_t>(w);

        const bool cFound = inRegister >= 0 || onStack >= 0;
        matched = matched || cFound;
        if (i > cNewestShown && !cFound)
            continue;

        const uint64_t cAgo = CountMillisecondsBetween(entry.Stamp, cNow);
        const char* pRegister = inRegister >= 0 && static_cast<size_t>(inRegister) < std::size(kRegisterNames) ? kRegisterNames[inRegister] : "a register";
        spdlog::error(
            "    {:#018x}  form {:X}  {}  {} ms ago{}", entry.Address, entry.FormId, KindName(entry.What), cAgo,
            inRegister >= 0 ? fmt::format("   <<<< IN {}", pRegister)
            : onStack >= 0  ? fmt::format("   <<<< ON THE CRASHING THREAD'S STACK at rsp+0x{:x}", static_cast<uint64_t>(onStack) * sizeof(uint64_t))
                            : std::string());
    }

    if (!matched)
        spdlog::error("    none of these actors is in a crashing register or on the crashing thread's stack.");
}

/**
 * Describe the newest change this client made to one actor's 3D, for a watch's log line.
 * Not for the crash block: it allocates its text.
 *
 * @param apActor The actor; null gives the "none" text.
 * @return Such as "equipped 1913 ms ago", or "none noted" when the ring holds none for it.
 */
std::string DescribeNewestChange(const Actor* apActor) noexcept
{
    const Entry* pNewest = FindNewestChange(apActor, [](const Kind) { return true; });
    if (!pNewest)
        return "none noted";
    return fmt::format("{} {} ms ago", KindName(pNewest->What), CountMillisecondsBetween(pNewest->Stamp, ReadClockTicks()));
}

/**
 * Find when this client last moved, rebuilt, switched off or deleted one actor's 3D, as far as the ring still holds.
 * Code that keeps pointers into an actor's 3D drops them when this moves on.
 *
 * @param apActor The actor.
 * @return That change's moment in steady_clock ticks; 0 when the ring holds none.
 */
uint64_t NewestRebuildStamp(const Actor* apActor) noexcept
{
    const Entry* pNewest = FindNewestChange(
        apActor, [](const Kind aKind) { return aKind == Kind::Moved || aKind == Kind::Rebuilt || aKind == Kind::Disable || aKind == Kind::Deleted; });
    return pNewest ? pNewest->Stamp : 0;
}
} // namespace RecentModelChanges
