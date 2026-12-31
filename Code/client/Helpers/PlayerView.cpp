#include <Helpers/PlayerView.h>

#include <PlayerCharacter.h>
#ifdef SKYRIMVR
#include <Games/Skyrim/VR/VRBodySync.h>
#endif

namespace PlayerView
{
/**
 * Get where the player's eyes are and which way they look.
 * While the world map is open the headset is at the map's camera, so the character's head is taken then.
 *
 * @param aPosition Set to the eyes' place in the world, in game units.
 * @param aForward Set to the unit direction the player looks.
 * @param aRight Set to the unit direction to the player's right.
 * @return False, with nothing set, when there is no player yet.
 */
bool GetEyePose(glm::vec3& aPosition, glm::vec3& aForward, glm::vec3& aRight) noexcept
{
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return false;
#ifdef SKYRIMVR
    if (!VRBodySync::IsRigParked(pPlayer) && VRBodySync::HeadsetPose(aPosition, aForward, aRight))
        return true;
#endif
    const float cHeading = pPlayer->rotation.z;
    aPosition = glm::vec3(pPlayer->position.x, pPlayer->position.y, pPlayer->position.z + kHeadHeight);
    aForward = glm::vec3(std::sin(cHeading), std::cos(cHeading), 0.f);
    aRight = glm::vec3(std::cos(cHeading), -std::sin(cHeading), 0.f);
    return true;
}
} // namespace PlayerView
