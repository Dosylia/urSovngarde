#pragma once

#include <glm/glm.hpp>

/**
 * Where this game's player looks from and which way: the headset in VR, else the character's head facing its heading.
 */
namespace PlayerView
{
// A standing character's mouth above their feet, in game units; the eyes are taken to be there too.
constexpr float kHeadHeight = 120.f;

/**
 * Get where the player's eyes are and which way they look.
 * While the world map is open the headset is at the map's camera, so the character's head is taken then.
 *
 * @param aPosition Set to the eyes' place in the world, in game units.
 * @param aForward Set to the unit direction the player looks.
 * @param aRight Set to the unit direction to the player's right.
 * @return False, with nothing set, when there is no player yet.
 */
bool GetEyePose(glm::vec3& aPosition, glm::vec3& aForward, glm::vec3& aRight) noexcept;
} // namespace PlayerView
