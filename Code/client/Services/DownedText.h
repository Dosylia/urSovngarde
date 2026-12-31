#pragma once

#include <cstdint>
#include <optional>
#include <string>

/**
 * The words that show a downed player's countdown, and where a downed party member lies.
 * Plain values in and out, so the unit tests check them without the game (PlayerService and ReviveService read the game and show them).
 */
namespace DownedText
{
/**
 * Where a body lies from the player, in game units, along the way the player looks.
 */
struct Offset
{
    float Ahead = 0.f; // negative is behind
    float Right = 0.f; // negative is to the left
    float Up = 0.f;    // negative is below
};

/**
 * Write the label above the downed player's countdown bar.
 * The seconds go up to the next multiple of 5, so the label changes only every 5 s while the bar drains smoothly.
 *
 * @param aSecondsLeft Whole seconds left to be revived, rounded up.
 * @return For example "You are down: 45 s to be revived".
 */
std::string CountdownLabel(uint32_t aSecondsLeft);

/**
 * Say which way something lies from where the player looks.
 *
 * @param aAhead How far it lies ahead of the player, in any unit; negative is behind.
 * @param aRight How far it lies to the player's right, in the same unit; negative is to the left.
 * @return One of "ahead", "ahead on your right", "on your right", "behind you on your right", "behind you", and the same on the left.
 */
const char* DirectionWords(float aAhead, float aRight) noexcept;

/**
 * Say where a body lies: how far, which way, and whether it lies on another floor.
 *
 * @param acToBody Where the body lies from the player.
 * @return For example "35 m ahead on your left", "20 m behind you and above you", "6 m below you", or "right next to you" within 3 m.
 */
std::string PlaceWords(const Offset& acToBody);

/**
 * Write the line that tells a party member where a downed player lies and how long is left.
 *
 * @param acName The downed player's name.
 * @param acToBody Where their body lies from the player; nothing when their body is not loaded here.
 * @param aSecondsLeft Whole seconds left to revive them, rounded up.
 * @return For example "Player 2 is down, 35 m ahead on your left, 40 s left".
 */
std::string WhereLine(const std::string& acName, const std::optional<Offset>& acToBody, uint32_t aSecondsLeft);
} // namespace DownedText
