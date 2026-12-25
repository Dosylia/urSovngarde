#include <Helpers/HandledFault.h>

namespace
{
constexpr size_t cMostFrames = 64;
//! More guarded stretches than this in one function means the data read is not a list of them.
constexpr DWORD cMostScopes = 64;
//! What the compiler writes for "__except (EXCEPTION_EXECUTE_HANDLER)" in place of a filter's address.
constexpr DWORD cTakesEveryFault = EXCEPTION_EXECUTE_HANDLER;

/**
 * Read how large a loaded program or DLL is.
 *
 * @param aBase Where it starts.
 * @return Its size in memory; 0 when there is none there.
 */
DWORD ImageSizeAt(const DWORD64 aBase) noexcept
{
    const auto* pDos = reinterpret_cast<const IMAGE_DOS_HEADER*>(aBase);
    if (!pDos || pDos->e_magic != IMAGE_DOS_SIGNATURE)
        return 0;
    const auto* pNt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(aBase + pDos->e_lfanew);
    return pNt->Signature == IMAGE_NT_SIGNATURE ? pNt->OptionalHeader.SizeOfImage : 0;
}

/**
 * Tell whether an address lies in the program itself, where the game's code has no unwind data.
 *
 * @param aAddress The address.
 * @return True when it does.
 */
bool IsInProgram(const DWORD64 aAddress) noexcept
{
    const auto cBase = reinterpret_cast<DWORD64>(GetModuleHandleW(nullptr));
    return aAddress >= cBase && aAddress - cBase < ImageSizeAt(cBase);
}

/**
 * Tell whether a function's guarded stretches hold one that takes every fault around an address.
 * The same place in the unwind data holds other things for other kinds of functions, so the whole list must make sense.
 *
 * @param acScopes The function's list.
 * @param aAt The address, from its module's start.
 * @param aImageSize How large the module is.
 * @return True when one does.
 */
bool HasGuardAround(const SCOPE_TABLE_AMD64& acScopes, const DWORD aAt, const DWORD aImageSize) noexcept
{
    if (acScopes.Count == 0 || acScopes.Count > cMostScopes)
        return false;
    bool isGuarded = false;
    for (DWORD i = 0; i < acScopes.Count; ++i)
    {
        const auto& cScope = acScopes.ScopeRecord[i];
        if (cScope.BeginAddress >= cScope.EndAddress || cScope.EndAddress > aImageSize || cScope.HandlerAddress >= aImageSize || cScope.JumpTarget >= aImageSize)
            return false;
        // Without a place to go on from, the stretch only has something to finish (__finally).
        if (cScope.HandlerAddress == cTakesEveryFault && cScope.JumpTarget != 0 && aAt >= cScope.BeginAddress && aAt < cScope.EndAddress)
            isGuarded = true;
    }
    return isGuarded;
}

/**
 * Walk from a fault to its callers until one is sure to catch it.
 *
 * @param acFault The fault.
 * @return An address in the function that catches it; null when none is sure to.
 */
const void* WalkToCatcher(const EXCEPTION_POINTERS& acFault) noexcept
{
    const auto* pStack = reinterpret_cast<const NT_TIB*>(NtCurrentTeb());
    const auto cStackLow = reinterpret_cast<DWORD64>(pStack->StackLimit);
    const auto cStackHigh = reinterpret_cast<DWORD64>(pStack->StackBase);

    CONTEXT at = *acFault.ContextRecord;
    for (size_t frame = 0; frame < cMostFrames; ++frame)
    {
        // A call through a pointer to nothing faults at address 0; a caller at 0 is the end of the walk.
        if ((at.Rip == 0 && frame != 0) || at.Rsp < cStackLow || at.Rsp > cStackHigh - sizeof(DWORD64) || at.Rsp % sizeof(DWORD64) != 0)
            return nullptr;

        const DWORD64 cAddress = at.Rip;
        const DWORD64 cStackBefore = at.Rsp;
        DWORD64 base = 0;
        RUNTIME_FUNCTION* pFunction = RtlLookupFunctionEntry(cAddress, &base, nullptr);
        if (!pFunction)
        {
            // Only a fault right at a call, or in a function that leaves the stack alone, has its caller's address on top of the stack.
            if (frame != 0 || IsInProgram(cAddress))
                return nullptr;
            at.Rip = *reinterpret_cast<const DWORD64*>(at.Rsp);
            at.Rsp += sizeof(DWORD64);
            continue;
        }

        void* pHandlerData = nullptr;
        DWORD64 frameStart = 0;
        const auto* pHandler = RtlVirtualUnwind(UNW_FLAG_EHANDLER, base, cAddress, pFunction, &at, &pHandlerData, &frameStart, nullptr);
        const DWORD cImageSize = ImageSizeAt(base);
        if (pHandler && pHandlerData && cImageSize != 0 && HasGuardAround(*static_cast<const SCOPE_TABLE_AMD64*>(pHandlerData), static_cast<DWORD>(cAddress - base), cImageSize))
            return reinterpret_cast<const void*>(cAddress);
        if (at.Rsp <= cStackBefore)
            return nullptr;
    }
    return nullptr;
}
} // namespace

namespace HandledFault
{
/**
 * Find the code that is sure to catch a fault: an __except (EXCEPTION_EXECUTE_HANDLER) around it, on the same thread.
 * The callers are walked as Windows walks them, and nothing is changed or run.
 * Where that cannot be told for sure none is found: past code without unwind data, as the game's own is under our launcher, and for a guard that asks a filter first.
 *
 * @param acFault The fault, as a vectored exception handler is given it.
 * @return An address in the function that catches it; null when none is sure to.
 */
const void* FindCatcher(const EXCEPTION_POINTERS& acFault) noexcept
{
    // A broken stack can lead the walk to memory that is not there; no guard is sure then.
    __try
    {
        return WalkToCatcher(acFault);
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return nullptr;
    }
}
} // namespace HandledFault
