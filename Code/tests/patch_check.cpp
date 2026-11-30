// The checks a code patch makes before it writes over a game instruction (client/Helpers/PatchCheck.h).

#include <catch2/catch.hpp>

#include <Helpers/PatchCheck.h>

#include <cstdint>
#include <cstring>

namespace
{
// Three pages side by side: executable, data only, and reserved without memory behind it.
struct Pages
{
    static constexpr size_t cPage = 0x1000;

    Pages()
    {
        pBase = static_cast<uint8_t*>(VirtualAlloc(nullptr, 3 * cPage, MEM_RESERVE, PAGE_NOACCESS));
        if (!pBase)
            return;
        VirtualAlloc(pBase, cPage, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        VirtualAlloc(pBase + cPage, cPage, MEM_COMMIT, PAGE_READWRITE);
    }

    ~Pages()
    {
        if (pBase)
            VirtualFree(pBase, 0, MEM_RELEASE);
    }

    uint8_t* Code() const noexcept { return pBase; }
    uint8_t* Data() const noexcept { return pBase + cPage; }
    uint8_t* Reserved() const noexcept { return pBase + 2 * cPage; }

    uint8_t* pBase = nullptr;
};

// Writes "call apTarget" at apAt.
void PutCall(uint8_t* apAt, const uint8_t* apTarget)
{
    apAt[0] = PatchCheck::kCallOpcode;
    const auto cOffset = static_cast<int32_t>(apTarget - (apAt + PatchCheck::kCallLength));
    std::memcpy(apAt + PatchCheck::kCallOffsetPosition, &cOffset, sizeof(cOffset));
}
} // namespace

TEST_CASE("A patch accepts a call only when it leads to code", "[patchcheck]")
{
    Pages pages;
    REQUIRE(pages.Code());
    uint8_t* pAt = pages.Code();

    PutCall(pAt, pages.Code() + 0x100);
    CHECK(PatchCheck::IsCall(pAt));

    // Bytes that only start with E8, as when the offset is wrong: the target is data, or nothing at all.
    PutCall(pAt, pages.Data() + 0x100);
    CHECK_FALSE(PatchCheck::IsCall(pAt));
    PutCall(pAt, pages.Reserved() + 0x100);
    CHECK_FALSE(PatchCheck::IsCall(pAt));

    // A jump where a call was expected.
    PutCall(pAt, pages.Code() + 0x100);
    pAt[0] = 0xE9;
    CHECK_FALSE(PatchCheck::IsCall(pAt));

    CHECK_FALSE(PatchCheck::IsCall(nullptr));
}

TEST_CASE("A call's target is counted from the end of the call", "[patchcheck]")
{
    // E8 10 00 00 00 at 0x1000 goes to 0x1000 + 5 + 0x10; E8 FB FF FF FF (-5) goes back to the call itself.
    const uint8_t cForward[5] = {0xE8, 0x10, 0x00, 0x00, 0x00};
    const uint8_t cToItself[5] = {0xE8, 0xFB, 0xFF, 0xFF, 0xFF};
    CHECK(PatchCheck::CallTargetOf(cForward) == reinterpret_cast<uintptr_t>(cForward) + 0x15);
    CHECK(PatchCheck::CallTargetOf(cToItself) == reinterpret_cast<uintptr_t>(cToItself));

    // The offset alone: +0x10 forward, -5 back; and only E8 starts a relative call.
    CHECK(PatchCheck::CallOffsetOf(cForward) == 0x10);
    CHECK(PatchCheck::CallOffsetOf(cToItself) == -5);
    const uint8_t cJump[5] = {0xE9, 0x10, 0x00, 0x00, 0x00};
    CHECK(PatchCheck::IsRelativeCall(cForward));
    CHECK_FALSE(PatchCheck::IsRelativeCall(cJump));
    CHECK_FALSE(PatchCheck::IsRelativeCall(nullptr));
}

TEST_CASE("A patch expecting one call takes only that call", "[patchcheck]")
{
    Pages pages;
    REQUIRE(pages.Code());
    uint8_t* pAt = pages.Code();
    const uint8_t* pExpected = pages.Code() + 0x100;

    PutCall(pAt, pExpected);
    CHECK(PatchCheck::IsCallTo(pAt, reinterpret_cast<uintptr_t>(pExpected)));
    CHECK_FALSE(PatchCheck::IsCallTo(pAt, reinterpret_cast<uintptr_t>(pExpected) + 1));

    // The same offset after a jump is not a call.
    pAt[0] = 0xE9;
    CHECK_FALSE(PatchCheck::IsCallTo(pAt, reinterpret_cast<uintptr_t>(pExpected)));
    CHECK_FALSE(PatchCheck::IsCallTo(nullptr, reinterpret_cast<uintptr_t>(pExpected)));
}

TEST_CASE("A call swap takes the game's call or another plugin's swap of it, and nothing else", "[patchcheck]")
{
    Pages pages;
    REQUIRE(pages.Code());
    uint8_t* pAt = pages.Code();
    // The "game" is the first half of the code page; its second half stands for a plugin's code.
    const auto cGameBegin = reinterpret_cast<uintptr_t>(pages.Code());
    const auto cGameEnd = cGameBegin + Pages::cPage / 2;
    const uint8_t* pMainUpdate = pages.Code() + 0x100;

    PutCall(pAt, pMainUpdate);
    CHECK(PatchCheck::IsCallToOrSwapped(pAt, pMainUpdate, cGameBegin, cGameEnd));

    // Another plugin swapped the call first: it leads to that plugin's code, outside the game.
    PutCall(pAt, pages.Code() + Pages::cPage / 2 + 0x40);
    CHECK(PatchCheck::IsCallToOrSwapped(pAt, pMainUpdate, cGameBegin, cGameEnd));

    // A call to another function of the game is some other call: the offset is wrong for this game.
    PutCall(pAt, pages.Code() + 0x200);
    CHECK_FALSE(PatchCheck::IsCallToOrSwapped(pAt, pMainUpdate, cGameBegin, cGameEnd));

    // A call outside the game that does not lead to code is no swap either.
    PutCall(pAt, pages.Data() + 0x40);
    CHECK_FALSE(PatchCheck::IsCallToOrSwapped(pAt, pMainUpdate, cGameBegin, cGameEnd));

    // Main::Update's address not known: nothing is taken.
    PutCall(pAt, pMainUpdate);
    CHECK_FALSE(PatchCheck::IsCallToOrSwapped(pAt, nullptr, cGameBegin, cGameEnd));
}

TEST_CASE("A patch accepts only the bytes it expects", "[patchcheck]")
{
    // mov rbx, [rsp+0x58], the projectile handle read.
    const uint8_t cRead[]{0x48, 0x8B, 0x5C, 0x24, 0x58};
    CHECK(PatchCheck::Is(cRead, {0x48, 0x8B, 0x5C, 0x24, 0x58}));
    CHECK_FALSE(PatchCheck::Is(cRead, {0x48, 0x8B, 0x5C, 0x24, 0x50}));
    CHECK_FALSE(PatchCheck::Is(nullptr, {0x48}));

    // jne +0x1D, the favorites menu's branch; then the same place after another plugin's jump.
    const uint8_t cBranch[]{0x75, 0x1D};
    CHECK(PatchCheck::IsShortConditionalJump(cBranch));
    const uint8_t cJump[]{0xEB, 0x1D};
    CHECK_FALSE(PatchCheck::IsShortConditionalJump(cJump));
    // A near conditional jump is six bytes, and two NOPs would leave four of them behind.
    const uint8_t cNearBranch[]{0x0F, 0x85, 0x10, 0x00, 0x00, 0x00};
    CHECK_FALSE(PatchCheck::IsShortConditionalJump(cNearBranch));
    CHECK_FALSE(PatchCheck::IsShortConditionalJump(nullptr));
}

TEST_CASE("A patch left off names the bytes it found", "[patchcheck]")
{
    const uint8_t cCall[]{0xE8, 0x8F, 0x1C, 0x00, 0x00};
    CHECK(PatchCheck::Bytes(cCall, 5) == "e8 8f 1c 00 00");
    CHECK(PatchCheck::Bytes(nullptr, 5) == "no address");

    uint8_t function[0x40]{};
    CHECK(PatchCheck::At(function, 0x15) == function + 0x15);
    CHECK(PatchCheck::At(nullptr, 0x15) == nullptr);
}

TEST_CASE("A function that starts with another plugin's jump is taken as hooked, and named in the log", "[patchcheck]")
{
    // A relative jump and an indirect one, as MinHook and other hook libraries write them.
    const uint8_t cRelative[]{0xE9, 0x10, 0x20, 0x30, 0x40, 0x90};
    const uint8_t cIndirect[]{0xFF, 0x25, 0x00, 0x00, 0x00, 0x00};
    CHECK(PatchCheck::IsHookJump(cRelative));
    CHECK(PatchCheck::IsHookJump(cIndirect));
    CHECK(PatchCheck::OtherHookNote(cRelative) == " (on top of another plugin's hook: e9 10 20 30 40 90)");

    // The game's own first instruction, an indirect call (FF 15) and no address at all are not hooks.
    const uint8_t cGameCode[]{0x48, 0x89, 0x5C, 0x24, 0x10, 0x48};
    const uint8_t cIndirectCall[]{0xFF, 0x15, 0x00, 0x00, 0x00, 0x00};
    CHECK_FALSE(PatchCheck::IsHookJump(cGameCode));
    CHECK_FALSE(PatchCheck::IsHookJump(cIndirectCall));
    CHECK_FALSE(PatchCheck::IsHookJump(nullptr));
    CHECK(PatchCheck::OtherHookNote(cGameCode).empty());
}
