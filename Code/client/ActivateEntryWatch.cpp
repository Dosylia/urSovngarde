// TEMPORARY (T-242): this whole file is a diagnostic, removed once T-242's cause is known.
// T-242: on one player's PC the game runs code at an address in no memory (0x13FC68915) when an NPC opens a door.
// FalseEdgeVR.dll's ActivateHook calls what it holds as the original TESObjectREFR::Activate and lands there.
// This client hooks that function's entry with MinHook before SKSE loads (TESObjectREFR.cpp), so a plugin hooking the entry
// later finds our relative jump there; a copy of that jump run from another address lands somewhere else.
// These lines say who jumps where at the entry and at the door's call to it, and where code memory holds a copy of
// our jump and where that copy lands. Addresses are named by CrashAddress::Describe, T-241's diagnostic.
#include <ActivateEntryWatch.h>

#ifdef SKYRIMVR
#include <CrashHandler.h>

#include <Windows.h>

#include <array>
#include <cstring>
#include <string>

namespace
{
// TEMPORARY (T-242): where our own loader maps the game image, and its span, as the crash handler counts them.
constexpr uintptr_t kGameImageBase = 0x140000000ull;
constexpr uintptr_t kGameImageSpan = 0x8000000ull;
// TEMPORARY (T-242): the game's call to TESObjectREFR::Activate when an NPC's pathing opens a door (VR 1.4.15, in the
// function at +0x60AC20). In every crash of T-242, FalseEdgeVR's ActivateHook returns right after it.
constexpr uintptr_t kDoorActivateCallOffset = 0x60AE06;
// TEMPORARY (T-242): how far a 32-bit displacement reaches; the trampolines of hooks on the game live within it.
constexpr uintptr_t kRel32Reach = 0x80000000ull;
// TEMPORARY (T-242): how many of Activate's first bytes are kept and logged.
constexpr size_t kEntryBytesKept = 16;
// TEMPORARY (T-242): the length of a jump or call with a 32-bit displacement (E8 or E9), the part of our entry searched for.
constexpr size_t kRel32BranchSize = 5;
// TEMPORARY (T-242): how many branches are followed from one address.
constexpr int kBranchesFollowed = 4;
// TEMPORARY (T-242): how many copies of our entry jump are logged one by one; the rest are only counted.
constexpr int kCopiesLogged = 20;

// TEMPORARY (T-242): Activate's first bytes once our hooks were in, kept by RecordOurEntryJump.
std::array<uint8_t, kEntryBytesKept> s_ourEntryBytes{};
// TEMPORARY (T-242): whether s_ourEntryBytes holds them.
bool s_ourEntryRecorded = false;

/**
 * TEMPORARY (T-242): TESObjectREFR::Activate's entry, the address TESObjectREFR.cpp hooks (SE 19796, VR 19369).
 *
 * @return The entry, or null when the address library lacks it.
 */
const uint8_t* ActivateEntry() noexcept
{
    POINTER_SKYRIMSE(uint8_t, s_activateEntry, 19796, 19369);
    return s_activateEntry.Get();
}

/**
 * TEMPORARY (T-242): whether a range of memory can be read without faulting.
 *
 * @param aAddress The range's first byte.
 * @param aSize The range's length, in bytes.
 * @return True when one committed, readable region holds the whole range.
 */
bool IsReadable(uintptr_t aAddress, size_t aSize) noexcept
{
    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(reinterpret_cast<LPCVOID>(aAddress), &info, sizeof(info)) || info.State != MEM_COMMIT)
        return false;
    if (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))
        return false;
    return aAddress + aSize <= reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize;
}

/**
 * TEMPORARY (T-242): name an address as the crash handler does, "module+offset" or "<alloc base>+offset".
 *
 * @param aAddress The address.
 * @return The address and its name, or "<not readable>" when nothing readable is there.
 */
std::string NameAddress(uintptr_t aAddress) noexcept
{
    if (!IsReadable(aAddress, 1))
        return fmt::format("0x{:X} <not readable>", aAddress);
    char name[256];
    CrashAddress::Describe(reinterpret_cast<void*>(aAddress), name, sizeof(name));
    return fmt::format("0x{:X} {}", aAddress, name);
}

/**
 * TEMPORARY (T-242): the bytes at an address, in hex.
 *
 * @param aAddress The first byte.
 * @param aCount How many bytes.
 * @return The bytes separated by spaces, or "<not readable>".
 */
std::string HexBytes(uintptr_t aAddress, size_t aCount) noexcept
{
    if (!IsReadable(aAddress, aCount))
        return "<not readable>";
    const auto* pBytes = reinterpret_cast<const uint8_t*>(aAddress);
    std::string text;
    for (size_t i = 0; i < aCount; ++i)
        text += fmt::format("{}{:02X}", i ? " " : "", pBytes[i]);
    return text;
}

/**
 * TEMPORARY (T-242): where the branch at an address goes: E8 or E9 (32-bit displacement), EB (8-bit), FF 25 (through a pointer).
 *
 * @param aAddress The branch's first byte.
 * @return Its destination, or 0 when the code there is no such branch or cannot be read.
 */
uintptr_t BranchDestination(uintptr_t aAddress) noexcept
{
    if (!IsReadable(aAddress, 6))
        return 0;
    const auto* pCode = reinterpret_cast<const uint8_t*>(aAddress);
    int32_t displacement = 0;
    if (pCode[0] == 0xE8 || pCode[0] == 0xE9)
    {
        std::memcpy(&displacement, pCode + 1, sizeof(displacement));
        return aAddress + kRel32BranchSize + static_cast<intptr_t>(displacement);
    }
    if (pCode[0] == 0xEB)
        return aAddress + 2 + static_cast<int8_t>(pCode[1]);
    if (pCode[0] != 0xFF || pCode[1] != 0x25)
        return 0;
    std::memcpy(&displacement, pCode + 2, sizeof(displacement));
    const uintptr_t cPointer = aAddress + 6 + static_cast<intptr_t>(displacement);
    uintptr_t destination = 0;
    if (IsReadable(cPointer, sizeof(destination)))
        std::memcpy(&destination, reinterpret_cast<const void*>(cPointer), sizeof(destination));
    return destination;
}

/**
 * TEMPORARY (T-242): the chain of branches from an address, each named, as "a -> b -> c".
 *
 * @param aAddress Where the chain starts.
 * @return The chain; it stops at code that is not a branch, or after kBranchesFollowed branches.
 */
std::string BranchChain(uintptr_t aAddress) noexcept
{
    std::string chain = NameAddress(aAddress);
    uintptr_t current = aAddress;
    for (int branch = 0; branch < kBranchesFollowed; ++branch)
    {
        current = BranchDestination(current);
        if (!current)
            break;
        chain += " -> " + NameAddress(current);
    }
    return chain;
}

/**
 * TEMPORARY (T-242): whether a region is code memory outside the game image, where hooks put their trampolines.
 *
 * @param acInfo The region, as VirtualQuery describes it.
 * @return True for committed, executable and readable memory outside the game image.
 */
bool IsCodeOutsideGame(const MEMORY_BASIC_INFORMATION& acInfo) noexcept
{
    const auto cStart = reinterpret_cast<uintptr_t>(acInfo.BaseAddress);
    if (cStart >= kGameImageBase && cStart < kGameImageBase + kGameImageSpan)
        return false;
    if (acInfo.State != MEM_COMMIT || (acInfo.Protect & (PAGE_GUARD | PAGE_NOACCESS)))
        return false;
    return (acInfo.Protect & (PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

/**
 * TEMPORARY (T-242): log every copy of our entry jump in code memory within a 32-bit jump of the game, and where each
 * copy lands when run from where it is.
 */
void LogCopiesOfOurEntryJump() noexcept
{
    const uintptr_t cSearchEnd = kGameImageBase + kGameImageSpan + kRel32Reach;
    int copiesFound = 0;
    MEMORY_BASIC_INFORMATION info{};
    for (uintptr_t region = kGameImageBase - kRel32Reach;
         region < cSearchEnd && VirtualQuery(reinterpret_cast<LPCVOID>(region), &info, sizeof(info));
         region = reinterpret_cast<uintptr_t>(info.BaseAddress) + info.RegionSize)
    {
        if (!IsCodeOutsideGame(info))
            continue;
        const auto* pRegion = reinterpret_cast<const uint8_t*>(info.BaseAddress);
        for (size_t offset = 0; offset + kRel32BranchSize <= info.RegionSize; ++offset)
        {
            if (std::memcmp(pRegion + offset, s_ourEntryBytes.data(), kRel32BranchSize) != 0)
                continue;
            if (++copiesFound > kCopiesLogged)
                continue;
            const auto cCopy = reinterpret_cast<uintptr_t>(pRegion + offset);
            spdlog::info("Activate entry watch (T-242): a copy of our entry jump at {} lands at {}", NameAddress(cCopy),
                         NameAddress(BranchDestination(cCopy)));
        }
    }
    spdlog::info("Activate entry watch (T-242): {} copies of our entry jump in code memory near the game", copiesFound);
}
} // namespace

/**
 * TEMPORARY (T-242): keep and log TESObjectREFR::Activate's first bytes once this client's hooks are in, before SKSE loads.
 * Called in TiltedOnlineApp::BeginMain, right before it loads SKSE VR.
 */
void ActivateEntryWatch::RecordOurEntryJump() noexcept
{
    const uint8_t* pEntry = ActivateEntry();
    if (!pEntry)
    {
        spdlog::info("Activate entry watch (T-242): TESObjectREFR::Activate did not resolve");
        return;
    }
    std::memcpy(s_ourEntryBytes.data(), pEntry, s_ourEntryBytes.size());
    s_ourEntryRecorded = true;
    const auto cEntry = reinterpret_cast<uintptr_t>(pEntry);
    spdlog::info("Activate entry watch (T-242): with our hooks in, before SKSE, the entry starts {}; {}",
                 HexBytes(cEntry, kEntryBytesKept), BranchChain(cEntry));
}

/**
 * TEMPORARY (T-242): log who jumps where at TESObjectREFR::Activate's entry and at the door's call to it, once every SKSE
 * plugin has loaded, and every copy of our entry jump in code memory with where that copy lands.
 * Called once, at the first update (TiltedOnlineApp.cpp).
 */
void ActivateEntryWatch::LogJumpsAfterPlugins() noexcept
{
    const uint8_t* pEntry = ActivateEntry();
    if (!pEntry || !s_ourEntryRecorded)
        return;
    const auto cEntry = reinterpret_cast<uintptr_t>(pEntry);
    const bool cRewritten = std::memcmp(pEntry, s_ourEntryBytes.data(), kRel32BranchSize) != 0;
    spdlog::info("Activate entry watch (T-242): after SKSE, the entry starts {} ({}); {}", HexBytes(cEntry, kEntryBytesKept),
                 cRewritten ? "rewritten since our hooks" : "as our hooks left it", BranchChain(cEntry));

    const uintptr_t cDoorCall = kGameImageBase + kDoorActivateCallOffset;
    spdlog::info("Activate entry watch (T-242): the door's call at SkyrimVR.exe+0x{:X} is {}; {}", kDoorActivateCallOffset,
                 HexBytes(cDoorCall, kRel32BranchSize), BranchChain(cDoorCall));

    if (s_ourEntryBytes[0] == 0xE9)
        LogCopiesOfOurEntryJump();
    else
        spdlog::info("Activate entry watch (T-242): our entry does not start with a 32-bit jump; no copies searched");
}
#endif
