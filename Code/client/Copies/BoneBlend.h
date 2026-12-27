#pragma once

#include <Structs/VRPose.h>

#include <glm/gtc/quaternion.hpp>

/**
 * Blend the bones of two poses of one body, the legs only when both poses carry them: the sender's trackers can come and go.
 *
 * @param acBefore The earlier pose.
 * @param acAfter The later pose.
 * @param aPart How far from the earlier to the later, 0 to 1.
 * @param aOut Gets the blended bones and whether they hold the legs; its other fields are left as they are.
 */
inline void BlendBones(const VRPose& acBefore, const VRPose& acAfter, const float aPart, VRPose& aOut) noexcept
{
    aOut.HasLegs = acBefore.HasLegs && acAfter.HasLegs;
    const size_t cBoneCount = aOut.HasLegs ? VRPose::kBoneCount : VRPose::kUpperBoneCount;
    for (size_t i = 0; i < cBoneCount; ++i)
        aOut.Bones[i] = glm::slerp(static_cast<glm::quat>(acBefore.Bones[i]), static_cast<glm::quat>(acAfter.Bones[i]), aPart);
}
