#include <TiltedOnlinePCH.h>

#include <Helpers/PatchCheck.h>

#include <dinput.h>

#ifndef SKYRIMVR

namespace
{
// The flat game's keyboard setup (AE 68781) loads its DirectInput cooperative level this far in, as `mov r8d, <level>`, then calls SetCooperativeLevel.
constexpr uint32_t kKeyboardSetupId = 68781;
constexpr size_t kLevelInstructionOffset = 0x55;
// `mov r8d, <4-byte value>` is 41 B8, then the value.
constexpr uint8_t kMovR8dPrefix = 0x41;
constexpr uint8_t kMovR8dOpcode = 0xB8;
constexpr size_t kLevelValueOffset = 2;
constexpr size_t kLevelInstructionLength = kLevelValueOffset + sizeof(uint32_t);
// The game's own level: the keyboard for itself alone, only while in front, Windows key off.
constexpr uint32_t kGameLevel = DISCL_EXCLUSIVE | DISCL_FOREGROUND | DISCL_NOWINKEY;
static_assert(kGameLevel <= 0xFF, "the check below reads the level as one byte, then three zero bytes");
// Ours: shared with other programs, in the background too.
constexpr uint32_t kSharedLevel = DISCL_NONEXCLUSIVE | DISCL_BACKGROUND;

/**
 * Let other programs share the keyboard with the flat game, so a game in a window does not take the media keys.
 * The game asks DirectInput for the keyboard alone: exclusive, only while in front, Windows key off.
 * This asks for it shared and in the background, DirectInput's own default for a keyboard given no level.
 * The game does not look at the call's result.
 * Our input hook still takes keys only while the game's window is in front (RendererWindow::IsForeground).
 */
void ShareKeyboard() noexcept
{
    const VersionDbPtr<uint8_t> keyboardSetup(kKeyboardSetupId);
    uint8_t* pLevel = PatchCheck::At(keyboardSetup.Get(), kLevelInstructionOffset);
    if (!PatchCheck::Is(pLevel, {kMovR8dPrefix, kMovR8dOpcode, kGameLevel, 0x00, 0x00, 0x00}))
    {
        spdlog::warn("Keyboard: the game's cooperative level is not the expected instruction ({}), leaving it alone", PatchCheck::Bytes(pLevel, kLevelInstructionLength));
        return;
    }
    TiltedPhoques::Put<uint32_t>(pLevel + kLevelValueOffset, kSharedLevel);
}

TiltedPhoques::Initializer s_keyboardSharing([]() { ShareKeyboard(); });
} // namespace

#endif
