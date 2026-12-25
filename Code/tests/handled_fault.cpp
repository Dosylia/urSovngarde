// Which faults the code that runs into them catches itself, so they are no crash (client/Helpers/HandledFault.h).
// The faults are real ones of this process: a call to an address with nothing there, as a freed object makes.

#include <catch2/catch.hpp>

#include <Helpers/HandledFault.h>

#include <cstring>
#include <string>
#include <thread>

namespace
{
const void* s_pCatcher = nullptr;
int s_faults = 0;
//! A fault of this file's own, left to Windows; the test program takes any access violation it sees for its own crash.
constexpr DWORD cOwnFault = 0xE0001234;

/**
 * Ask who catches each fault, as our crash handler does, then have a bad call return as though it had done nothing.
 *
 * @param apFault The fault.
 * @return Whether the program goes on from there.
 */
LONG WINAPI AskWhoCatches(PEXCEPTION_POINTERS apFault)
{
    const DWORD cCode = apFault->ExceptionRecord->ExceptionCode;
    if (cCode != EXCEPTION_ACCESS_VIOLATION && cCode != cOwnFault)
        return EXCEPTION_CONTINUE_SEARCH;
    ++s_faults;
    s_pCatcher = HandledFault::FindCatcher(*apFault);
    if (cCode == cOwnFault)
        return EXCEPTION_CONTINUE_SEARCH;
    apFault->ContextRecord->Rip = *reinterpret_cast<const DWORD64*>(apFault->ContextRecord->Rsp);
    apFault->ContextRecord->Rsp += sizeof(DWORD64);
    return EXCEPTION_CONTINUE_EXECUTION;
}

/** Asks for each fault while it lives. */
struct Asking
{
    void* pHandler = AddVectoredExceptionHandler(1, &AskWhoCatches);
    Asking()
    {
        s_pCatcher = nullptr;
        s_faults = 0;
    }
    ~Asking() { RemoveVectoredExceptionHandler(pHandler); }
};

using TFunction = void();
TFunction* volatile s_pNowhere = reinterpret_cast<TFunction*>(~0ull);

const int* volatile s_pNoNumber = nullptr;

/**
 * Read a number: so little that the compiler gives the function no unwind data.
 *
 * @param acpNumber Where it is.
 * @return The number.
 */
__declspec(noinline) int ReadAt(const int* acpNumber)
{
    return *acpNumber;
}

__declspec(noinline) void CallNowhere()
{
    s_pNowhere();
    s_faults += 0;
}

__declspec(noinline) void CallNowhereWithAnObjectAlive()
{
    std::string text(64, 'x');
    CallNowhere();
    s_faults += text.size() == 64 ? 0 : 1;
}

__declspec(noinline) bool Guarded(TFunction* apWhat)
{
    __try
    {
        apWhat();
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return true;
    }
    return false;
}

__declspec(noinline) void GuardedByAFilter(TFunction* apWhat)
{
    __try
    {
        apWhat();
    }
    __except (GetExceptionCode() == EXCEPTION_INT_DIVIDE_BY_ZERO ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
    {
        s_faults += 100;
    }
}

__declspec(noinline) void WithSomethingToFinish(TFunction* apWhat)
{
    __try
    {
        apWhat();
    }
    __finally
    {
        s_faults += 0;
    }
}

__declspec(noinline) void FaultAfterAGuard()
{
    Guarded([] {});
    CallNowhere();
}
} // namespace

TEST_CASE("a fault inside a guard that takes everything is caught there", "[handled-fault]")
{
    Asking asking;
    Guarded(&CallNowhere);
    REQUIRE(s_faults == 1);
    REQUIRE(s_pCatcher != nullptr);
}

TEST_CASE("a call through a pointer to nothing at all is caught like any other fault", "[handled-fault]")
{
    TFunction* const cpWas = s_pNowhere;
    s_pNowhere = nullptr;
    {
        Asking asking;
        Guarded(&CallNowhere);
    }
    s_pNowhere = cpWas;
    REQUIRE(s_faults == 1);
    REQUIRE(s_pCatcher != nullptr);
}

TEST_CASE("Windows agrees: the guard found is the one that catches it", "[handled-fault]")
{
    Asking asking;
    REQUIRE(Guarded([] { RaiseException(cOwnFault, 0, 0, nullptr); }));
    REQUIRE(s_faults == 1);
    REQUIRE(s_pCatcher != nullptr);
}

TEST_CASE("the guard is found past callers with objects to destroy or something to finish, and on a thread of its own", "[handled-fault]")
{
    Asking asking;
    Guarded(&CallNowhereWithAnObjectAlive);
    REQUIRE(s_pCatcher != nullptr);
    s_pCatcher = nullptr;
    Guarded([] { WithSomethingToFinish(&CallNowhere); });
    REQUIRE(s_pCatcher != nullptr);
    s_pCatcher = nullptr;
    std::thread([] { Guarded(&CallNowhere); }).join();
    REQUIRE(s_pCatcher != nullptr);
    REQUIRE(s_faults == 3);
}

TEST_CASE("a fault past a guard, or with something to finish only, is caught by no one", "[handled-fault]")
{
    Asking asking;
    GuardedByAFilter(&FaultAfterAGuard);
    REQUIRE(s_pCatcher == nullptr);
    GuardedByAFilter([] { WithSomethingToFinish(&CallNowhere); });
    REQUIRE(s_pCatcher == nullptr);
    REQUIRE(s_faults == 2);
}

TEST_CASE("for a fault right in the program's own code without unwind data, as the game's is, no guard is sure", "[handled-fault]")
{
    static int s_read = 0;
    Asking asking;
    Guarded([] { s_read = ReadAt(s_pNoNumber); });
    REQUIRE(s_faults == 1);
    REQUIRE(s_pCatcher == nullptr);
}

TEST_CASE("past code without unwind data, as the game's is, no guard is sure", "[handled-fault]")
{
    // sub rsp, 28h; call rcx; add rsp, 28h; ret
    constexpr unsigned char cCode[] = {0x48, 0x83, 0xEC, 0x28, 0xFF, 0xD1, 0x48, 0x83, 0xC4, 0x28, 0xC3};
    void* pCode = VirtualAlloc(nullptr, sizeof(cCode), MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    REQUIRE(pCode);
    std::memcpy(pCode, cCode, sizeof(cCode));
    static void (*s_pThrough)(TFunction*);
    s_pThrough = reinterpret_cast<void (*)(TFunction*)>(pCode);

    Asking asking;
    Guarded([] { s_pThrough(&CallNowhere); });
    REQUIRE(s_faults == 1);
    REQUIRE(s_pCatcher == nullptr);
    VirtualFree(pCode, 0, MEM_RELEASE);
}
