#pragma once

// Checks a game instruction before a patch writes over it.
// A patch written over other bytes corrupts the game's code; a check that fails only leaves one feature off.
// Another plugin may have patched the same place first, so the bytes are not always the game's own.
//
// Header-only, without the game, so that the tests can check it.

#include <Windows.h>

#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>

namespace PatchCheck
{
// A relative call is one opcode byte, E8, then a signed 4-byte offset.
// The offset counts from the instruction right after the call, not from the call itself.
inline constexpr uint8_t kCallOpcode = 0xE8;
inline constexpr size_t kCallOffsetPosition = 1;
inline constexpr size_t kCallLength = kCallOffsetPosition + sizeof(int32_t);

//! The address aOffset bytes into a function, or null when the function's address is not known.
inline uint8_t* At(void* apFunction, size_t aOffset) noexcept
{
    return apFunction ? static_cast<uint8_t*>(apFunction) + aOffset : nullptr;
}

//! True when the bytes at apAddress are exactly acExpected.
inline bool Is(const uint8_t* apAddress, std::initializer_list<uint8_t> acExpected) noexcept
{
    return apAddress && std::memcmp(apAddress, acExpected.begin(), acExpected.size()) == 0;
}

/**
 * Check if an instruction starts with the relative call's opcode, E8.
 *
 * @param apAddress The instruction's first byte, or null when its address is not known.
 * @return True when the instruction is a relative call.
 */
inline bool IsRelativeCall(const uint8_t* apAddress) noexcept
{
    return apAddress && apAddress[0] == kCallOpcode;
}

/**
 * Read how far a relative call jumps: the signed 4-byte offset after its opcode.
 * It is copied out with memcpy, since an instruction need not sit on a 4-byte boundary.
 *
 * @param apCall The call's first byte; it must hold a relative call.
 * @return The jump in bytes, counted from the instruction right after the call; negative for a jump back.
 */
inline int32_t CallOffsetOf(const uint8_t* apCall) noexcept
{
    int32_t offset;
    std::memcpy(&offset, apCall + kCallOffsetPosition, sizeof(offset));
    return offset;
}

/**
 * Work out the address a relative call goes to: the instruction right after the call, moved by the call's offset.
 * For example, E8 10 00 00 00 at 0x1000 goes to 0x1005 + 0x10 = 0x1015.
 *
 * @param apCall The call's first byte; it must hold a relative call.
 * @return The address the call goes to.
 */
inline uintptr_t CallTargetOf(const uint8_t* apCall) noexcept
{
    const uintptr_t cNextInstruction = reinterpret_cast<uintptr_t>(apCall) + kCallLength;
    return cNextInstruction + static_cast<intptr_t>(CallOffsetOf(apCall));
}

/**
 * Check if an instruction is a relative call that leads to executable code.
 * The code can be outside the game: a plugin that swapped the call first points it at its own code.
 *
 * @param apAddress The instruction's first byte, or null when its address is not known.
 * @return True when it is a relative call (E8) whose target is committed, executable memory.
 */
inline bool IsCall(const uint8_t* apAddress) noexcept
{
    if (!IsRelativeCall(apAddress))
        return false;

    const uintptr_t cTarget = CallTargetOf(apAddress);

    MEMORY_BASIC_INFORMATION info{};
    if (!VirtualQuery(reinterpret_cast<const void*>(cTarget), &info, sizeof(info)) || info.State != MEM_COMMIT)
        return false;
    if (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))
        return false;

    return (info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0;
}

/**
 * Check if an instruction is a relative call to exactly one address, as when a patch expects the game's own call there.
 *
 * @param apAddress The instruction's first byte, or null when its address is not known.
 * @param aTarget The address the call must go to.
 * @return True when apAddress holds a relative call (E8) to aTarget.
 */
inline bool IsCallTo(const uint8_t* apAddress, const uintptr_t aTarget) noexcept
{
    return IsRelativeCall(apAddress) && CallTargetOf(apAddress) == aTarget;
}

/**
 * Check if a call is the game's call to a known function, or another plugin's swap of that call.
 * A plugin that swapped the call first points it at its own code, outside the game's image, and calls the function from there.
 * A call to any other function of the game is some other call, which a swap must leave alone.
 *
 * @param apAddress The call's first byte, or null when its address is not known.
 * @param apExpected The function the game calls there, or null when its address is not known.
 * @param aImageBegin The game image's first address.
 * @param aImageEnd The first address after the game image.
 * @return True when apAddress holds a call to executable code (IsCall) that is apExpected or lies outside the game's image.
 */
inline bool IsCallToOrSwapped(const uint8_t* apAddress, const void* apExpected, const uintptr_t aImageBegin, const uintptr_t aImageEnd) noexcept
{
    if (!apExpected || !IsCall(apAddress))
        return false;

    const uintptr_t cTarget = CallTargetOf(apAddress);
    const bool cIsExpected = cTarget == reinterpret_cast<uintptr_t>(apExpected);
    const bool cIsOutsideGame = cTarget < aImageBegin || cTarget >= aImageEnd;
    return cIsExpected || cIsOutsideGame;
}

//! True when apAddress holds a two-byte conditional jump: 70 to 7F, then its offset.
inline bool IsShortConditionalJump(const uint8_t* apAddress) noexcept
{
    return apAddress && apAddress[0] >= 0x70 && apAddress[0] <= 0x7F;
}

//! The aCount bytes at apAddress for a log line, such as "e8 8f 1c 00 00".
inline std::string Bytes(const uint8_t* apAddress, size_t aCount)
{
    if (!apAddress)
        return "no address";

    constexpr char cDigits[] = "0123456789abcdef";
    std::string text;
    for (size_t i = 0; i < aCount; ++i)
    {
        if (i)
            text += ' ';
        text += cDigits[apAddress[i] >> 4];
        text += cDigits[apAddress[i] & 0xF];
    }
    return text;
}

/**
 * Check if a function starts with another plugin's hook: a relative jump (E9) or an indirect one (FF 25).
 * MinHook carries such a jump into its trampoline, so a hook of ours can go on top of it.
 *
 * @param apAddress The function's first byte, or null.
 * @return True when it starts with one of those jumps.
 */
inline bool IsHookJump(const uint8_t* apAddress) noexcept
{
    return Is(apAddress, {0xE9}) || Is(apAddress, {0xFF, 0x25});
}

/**
 * Describe another plugin's hook at a function's start, for the line that says ours went on.
 * Read before our hook goes on: afterwards the first bytes are our own jump.
 *
 * @param apAddress The function's first byte, or null.
 * @return " (on top of another plugin's hook: e9 ...)" with its first six bytes, or nothing when no such hook is there.
 */
inline std::string OtherHookNote(const uint8_t* apAddress)
{
    return IsHookJump(apAddress) ? " (on top of another plugin's hook: " + Bytes(apAddress, 6) + ")" : std::string();
}
} // namespace PatchCheck
