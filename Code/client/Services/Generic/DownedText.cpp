#include <Services/DownedText.h>

#include <cmath>

namespace DownedText
{
namespace
{
// Game units, about 70 to the metre.
constexpr float kUnitsPerMetre = 70.f;
// Closer than this, the body is next to the player and needs no direction.
constexpr float kNextToYou = 3.f * kUnitsPerMetre;
// Higher or lower than this, the body lies on another floor, which a level direction does not tell.
constexpr float kOtherFloor = 3.f * kUnitsPerMetre;
// The countdown's label shows the seconds in steps of this many.
constexpr uint32_t kLabelStep = 5;

// The edges between direction words, in degrees from straight ahead, either side.
constexpr float kAheadEdge = 30.f;
constexpr float kAheadSideEdge = 60.f;
constexpr float kSideEdge = 120.f;
constexpr float kBehindSideEdge = 150.f;
constexpr float kDegreesPerRadian = 57.2957795f;
} // namespace

/**
 * Write the label above the downed player's countdown bar.
 * The seconds go up to the next multiple of 5, so the label changes only every 5 s while the bar drains smoothly.
 *
 * @param aSecondsLeft Whole seconds left to be revived, rounded up.
 * @return For example "You are down: 45 s to be revived".
 */
std::string CountdownLabel(const uint32_t aSecondsLeft)
{
    const uint32_t cShown = (aSecondsLeft + kLabelStep - 1) / kLabelStep * kLabelStep;
    return "You are down: " + std::to_string(cShown) + " s to be revived";
}

/**
 * Say which way something lies from where the player looks.
 *
 * @param aAhead How far it lies ahead of the player, in any unit; negative is behind.
 * @param aRight How far it lies to the player's right, in the same unit; negative is to the left.
 * @return One of "ahead", "ahead on your right", "on your right", "behind you on your right", "behind you", and the same on the left.
 */
const char* DirectionWords(const float aAhead, const float aRight) noexcept
{
    const float cDegrees = std::abs(std::atan2(aRight, aAhead)) * kDegreesPerRadian;
    const bool cRight = aRight >= 0.f;
    if (cDegrees <= kAheadEdge)
        return "ahead";
    if (cDegrees <= kAheadSideEdge)
        return cRight ? "ahead on your right" : "ahead on your left";
    if (cDegrees <= kSideEdge)
        return cRight ? "on your right" : "on your left";
    if (cDegrees <= kBehindSideEdge)
        return cRight ? "behind you on your right" : "behind you on your left";
    return "behind you";
}

/**
 * Say where a body lies: how far, which way, and whether it lies on another floor.
 *
 * @param acToBody Where the body lies from the player.
 * @return For example "35 m ahead on your left", "20 m behind you and above you", "6 m below you", or "right next to you" within 3 m.
 */
std::string PlaceWords(const Offset& acToBody)
{
    const float cLevelDistance = std::hypot(acToBody.Ahead, acToBody.Right);
    const bool cOnOtherFloor = std::abs(acToBody.Up) >= kOtherFloor;
    if (cLevelDistance < kNextToYou && !cOnOtherFloor)
        return "right next to you";

    const std::string cHeightWords = acToBody.Up > 0.f ? "above you" : "below you";
    const std::string cMetres = std::to_string(std::lround(std::hypot(cLevelDistance, acToBody.Up) / kUnitsPerMetre)) + " m ";
    if (cLevelDistance < kNextToYou)
        return cMetres + cHeightWords;

    const std::string cPlace = cMetres + DirectionWords(acToBody.Ahead, acToBody.Right);
    return cOnOtherFloor ? cPlace + " and " + cHeightWords : cPlace;
}

/**
 * Write the line that tells a party member where a downed player lies and how long is left.
 *
 * @param acName The downed player's name.
 * @param acToBody Where their body lies from the player; nothing when their body is not loaded here.
 * @param aSecondsLeft Whole seconds left to revive them, rounded up.
 * @return For example "Player 2 is down, 35 m ahead on your left, 40 s left".
 */
std::string WhereLine(const std::string& acName, const std::optional<Offset>& acToBody, const uint32_t aSecondsLeft)
{
    const std::string cPlace = acToBody ? PlaceWords(*acToBody) : "out of sight";
    return acName + " is down, " + cPlace + ", " + std::to_string(aSecondsLeft) + " s left";
}
} // namespace DownedText
