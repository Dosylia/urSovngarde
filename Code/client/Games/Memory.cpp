#include <TiltedOnlinePCH.h>

#include <Games/Memory.h>
#include <CrashHandler.h>
#include <Games/References.h>

#include <TiltedCore/MimallocAllocator.hpp>
#include <mimalloc.h>

#pragma optimize("", off)

struct GameHeap
{
    static GameHeap* Get()
    {
        POINTER_SKYRIMSE(GameHeap, s_gameHeap, 400188, 400188);

        return s_gameHeap.Get();
    }
};

TP_THIS_FUNCTION(TFormAllocate, void*, GameHeap, size_t aSize, size_t aAlignment, bool aAligned);
TP_THIS_FUNCTION(TFormFree, void, GameHeap, void* apPtr, bool aAligned);

TFormAllocate* RealFormAllocate = nullptr;
TFormFree* RealFormFree = nullptr;

static TiltedPhoques::MimallocAllocator s_allocator;

void* TP_MAKE_THISCALL(HookFormAllocate, GameHeap, size_t aSize, size_t aAlignment, bool aAligned)
{
    switch (aSize)
    {
    case sizeof(Actor): aSize = sizeof(ExActor); break;
    case sizeof(PlayerCharacter): aSize = sizeof(ExPlayerCharacter); break;
    default: break;
    }

    auto* pPointer = TiltedPhoques::ThisCall(RealFormAllocate, apThis, aSize, aAlignment, aAligned);

    if (!pPointer)
        return nullptr;

    ActorExtension* pExtension = nullptr;

    switch (aSize)
    {
    case sizeof(ExActor): pExtension = static_cast<ActorExtension*>(static_cast<ExActor*>(pPointer)); break;
    case sizeof(ExPlayerCharacter): pExtension = static_cast<ActorExtension*>(static_cast<ExPlayerCharacter*>(pPointer)); break;
    default: break;
    }

    if (pExtension)
    {
        new (pExtension) ActorExtension;
    }

    return pPointer;
}

void* Memory::Allocate(const size_t aSize) noexcept
{
    return TiltedPhoques::ThisCall(HookFormAllocate, GameHeap::Get(), aSize, 0, false);
}

void Memory::Free(void* apData) noexcept
{
    TiltedPhoques::ThisCall(RealFormFree, GameHeap::Get(), apData, false);
}

/**
 * Give memory back that the game allocated with an alignment of its own.
 * The game keeps such memory apart, and Free would hand it to the wrong side.
 *
 * @param apData The memory; null does nothing.
 */
void Memory::FreeAligned(void* apData) noexcept
{
    if (apData)
        TiltedPhoques::ThisCall(RealFormFree, GameHeap::Get(), apData, true);
}

static bool IsFormAllocateReplacedByEF(TFormAllocate** appOutEngineFixesAlloc) noexcept
{
    POINTER_SKYRIMSE(TFormAllocate, s_formAllocate, 68115, 66859);
    TFormAllocate* pFormAllocate = s_formAllocate.Get();

    auto opcodeBytes = reinterpret_cast<uint16_t*>(*pFormAllocate);
    uint8_t shift = 0;

    if (*opcodeBytes == 0x25FF) // 'jmp' opcode 'FF 25' and the 4-byte displacement bytes come before the virtual address we're after
        shift = 6;
    else if (*opcodeBytes == 0xB848) // 'mov' opcode '48 B8' comes before the virtual address we're after
        shift = 2;

    auto possibleEfAllocAddress = *reinterpret_cast<uintptr_t*>(reinterpret_cast<uint8_t*>(*pFormAllocate) + shift);

    MEMORY_BASIC_INFORMATION mbi;
    if (VirtualQuery((void*)possibleEfAllocAddress, &mbi, sizeof(mbi)) != 0)
    {
        if (mbi.AllocationBase == GetModuleHandleW(L"EngineFixes.dll"))
        {
            *appOutEngineFixesAlloc = reinterpret_cast<TFormAllocate*>(possibleEfAllocAddress);
            return true;
        }
    }
    return false;
}

static void RehookFormAllocate(TFormAllocate* apEngineFixesAllocate) noexcept
{
    RealFormAllocate = apEngineFixesAllocate;
    TP_HOOK_IMMEDIATE(&RealFormAllocate, HookFormAllocate);
}

// Set when the game calls exit (hooked in its import table below).
// The exit handlers and plugin DLL detach then free static data that mimalloc does not own, such as a plugin string.
// Memory released while the process exits doesn't need to go back to the heap, so frees are skipped.
// An atexit handler is not enough, because the game registers its own exit handlers later and they run first.
static std::atomic<bool> s_processExiting{false};

bool IsProcessExiting() noexcept
{
    return s_processExiting.load(std::memory_order_relaxed);
}

// The real CRT entries, so a pointer that is not ours can be given back to whoever really owns it.
//
// These hooks sit on the game's import table and send its allocations to mimalloc.
// A block allocated before the hooks went in, or by a DLL with its own CRT, can still be freed through the game's imports.
// Handed a pointer it never allocated, mimalloc would walk it as one of its own and crash, even during play.
using TRealFree = void(__cdecl*)(void*);
using TRealMsize = size_t(__cdecl*)(void*);
static TRealFree s_realFree = nullptr;
static TRealFree s_realAlignedFree = nullptr;
static TRealMsize s_realMsize = nullptr;

static void ResolveRealHeapEntries() noexcept
{
    HMODULE crt = GetModuleHandleA("ucrtbase.dll");
    if (!crt)
        crt = GetModuleHandleA("api-ms-win-crt-heap-l1-1-0.dll");
    if (!crt)
        return;

    s_realFree = reinterpret_cast<TRealFree>(GetProcAddress(crt, "free"));
    s_realAlignedFree = reinterpret_cast<TRealFree>(GetProcAddress(crt, "_aligned_free"));
    s_realMsize = reinterpret_cast<TRealMsize>(GetProcAddress(crt, "_msize"));
}

//! Whether mimalloc allocated this, and so whether mimalloc may be asked about it.
static inline bool IsOurs(const void* apData) noexcept
{
    return apData == nullptr || mi_is_in_heap_region(apData);
}

size_t Hook_msize(void* apData)
{
    if (!IsOurs(apData))
        return s_realMsize ? s_realMsize(apData) : 0;

    return mi_malloc_size(apData);
}

void Hookfree(void* apData)
{
    if (s_processExiting.load(std::memory_order_relaxed))
        return;

    if (!IsOurs(apData))
    {
        if (s_realFree)
            s_realFree(apData);
        return;
    }

    mi_free(apData);
}

void* Hookcalloc(size_t aCount, size_t aSize)
{
    return mi_calloc(aCount, aSize);
}

void* Hookmalloc(size_t aSize)
{
    return mi_malloc(aSize);
}

void Hook_aligned_free(void* apData)
{
    if (s_processExiting.load(std::memory_order_relaxed))
        return;

    if (!IsOurs(apData))
    {
        if (s_realAlignedFree)
            s_realAlignedFree(apData);
        return;
    }

    mi_free(apData);
}

void* Hook_aligned_malloc(size_t aSize, size_t aAlignment)
{
    return mi_malloc_aligned(aSize, aAlignment);
}

static TiltedPhoques::Initializer s_memoryHooks(
    []()
    {
        POINTER_SKYRIMSE(TFormAllocate, s_formAllocate, 68115, 66859);

        POINTER_SKYRIMSE(TFormFree, s_formFree, 68117, 66861);

        RealFormAllocate = s_formAllocate.Get();
        RealFormFree = s_formFree.Get();

        using T_msize = decltype(&Hook_msize);
        using Tfree = decltype(&Hookfree);
        using Tcalloc = decltype(&Hookcalloc);
        using Tmalloc = decltype(&Hookmalloc);
        using T_aligned_malloc = decltype(&Hook_aligned_malloc);
        using T_aligned_free = decltype(&Hook_aligned_free);
        T_msize Real_msize = nullptr;
        Tfree Realfree = nullptr;
        Tcalloc Realcalloc = nullptr;
        Tmalloc Realmalloc = nullptr;
        T_aligned_malloc Real_aligned_malloc = nullptr;
        T_aligned_free Real_aligned_free = nullptr;

        // Before the hooks, so a foreign pointer arriving at the very first free already has somewhere to go.
        ResolveRealHeapEntries();

        const char* cModuleName = "api-ms-win-crt-heap-l1-1-0.dll";

        TP_HOOK_IAT(_msize, cModuleName);
        TP_HOOK_IAT(free, cModuleName);
        TP_HOOK_IAT(calloc, cModuleName);
        TP_HOOK_IAT(malloc, cModuleName);
        TP_HOOK_IAT(_aligned_malloc, cModuleName);
        TP_HOOK_IAT(_aligned_free, cModuleName);

        TP_HOOK(&RealFormAllocate, HookFormAllocate);
    });

using T_initterm_e = decltype(&_initterm_e);
T_initterm_e Real_initterm_e = nullptr;

// If EngineFixes loaded, and it changed our FormAllocate hook, 
// reset it. Our hook works just fine chaining to theirs.
int __cdecl Hook_initterm_e(_PIFV* apFirst, _PIFV* apLast)
{
    // We want to run last, so pre-chain.
    auto retval = Real_initterm_e(apFirst, apLast); 
    
    // Check if EngineFixes messed with STR's modified alloc hook; if it did, treat EF as truth and rehook
    TFormAllocate* pEngineFixesAllocate = nullptr;
    if (GetModuleHandleW(L"EngineFixes.dll") && IsFormAllocateReplacedByEF(&pEngineFixesAllocate))
        RehookFormAllocate(pEngineFixesAllocate);

    return retval;
}

using Texit = void(__cdecl*)(int);
using T_exit = void(__cdecl*)(int);
using T_cexit = void(__cdecl*)();
Texit Realexit = nullptr;
T_exit Real_exit = nullptr;
T_cexit Real_cexit = nullptr;

// The first call logs one line before anything is torn down.
// A session that ends without an "Exit:" line ended some other way.
static void MarkProcessExiting(const char* acpLine) noexcept
{
    if (!s_processExiting.exchange(true))
        CrashLog::Line(acpLine, spdlog::level::info);
}

void __cdecl Hookexit(int aCode)
{
    MarkProcessExiting("Exit: the game is closing normally (exit)");
    Realexit(aCode);
}

void __cdecl Hook_exit(int aCode)
{
    MarkProcessExiting("Exit: the game is closing normally (_exit)");
    Real_exit(aCode);
}

void __cdecl Hook_cexit()
{
    MarkProcessExiting("Exit: the game is closing normally (_cexit)");
    Real_cexit();
}

void HookFormAllocateSentinelInit()
{
    TP_HOOK_IAT(_initterm_e, "api-ms-win-crt-runtime-l1-1-0.dll");

    // The game quits through these (see s_processExiting).
    TP_HOOK_IAT(exit, "api-ms-win-crt-runtime-l1-1-0.dll");
    TP_HOOK_IAT(_exit, "api-ms-win-crt-runtime-l1-1-0.dll");
    TP_HOOK_IAT(_cexit, "api-ms-win-crt-runtime-l1-1-0.dll");
}
#pragma optimize("", on)
