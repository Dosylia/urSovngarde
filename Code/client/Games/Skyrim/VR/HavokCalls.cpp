#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/VR/HavokCalls.h>

namespace
{
// Ids from 9000001 up are private to our VR address table (VRAddressOverrides.h), from PLANCK's VR offsets.
// No address library has them, so on flat the same id finds nothing and the getter returns null.
constexpr uint32_t kAddEntityVrId = 9000001;
constexpr uint32_t kSetPositionAndRotationVrId = 9000002;
constexpr uint32_t kRemoveEntityVrId = 9000003;
constexpr uint32_t kRealToUFloat8VrId = 9000010;
} // namespace

/**
 * Get the game's function that puts a body in a Havok world.
 *
 * @return The function, or null where this game has no known address (flat).
 */
HavokCalls::TAddEntity* HavokCalls::AddEntity() noexcept
{
    POINTER_SKYRIMSE(TAddEntity, s_addEntity, kAddEntityVrId, kAddEntityVrId);
    return s_addEntity.Get();
}

/**
 * Get the game's function that takes a body out of its Havok world.
 *
 * @return The function, or null where this game has no known address (flat).
 */
HavokCalls::TRemoveEntity* HavokCalls::RemoveEntity() noexcept
{
    POINTER_SKYRIMSE(TRemoveEntity, s_removeEntity, kRemoveEntityVrId, kRemoveEntityVrId);
    return s_removeEntity.Get();
}

/**
 * Get the game's function that moves a body to a position and an orientation.
 *
 * @return The function, or null where this game has no known address (flat).
 */
HavokCalls::TSetPositionAndRotation* HavokCalls::SetPositionAndRotation() noexcept
{
    POINTER_SKYRIMSE(TSetPositionAndRotation, s_setPositionAndRotation, kSetPositionAndRotationVrId, kSetPositionAndRotationVrId);
    return s_setPositionAndRotation.Get();
}

/**
 * Get the game's function that wakes a body up.
 *
 * @return The function, or null when the game's address library lacks it.
 */
HavokCalls::TActivate* HavokCalls::Activate() noexcept
{
    POINTER_SKYRIMSE(TActivate, s_activate, 60849, 60096); // hkpEntity::activate
    return s_activate.Get();
}

/**
 * Get the game's function that hands a body's contact events to a listener.
 *
 * @return The function, or null when the game's address library lacks it.
 */
HavokCalls::TContactListener* HavokCalls::AddContactListener() noexcept
{
    POINTER_SKYRIMSE(TContactListener, s_addContactListener, 60844, 60094); // hkpEntity::addContactListener
    return s_addContactListener.Get();
}

/**
 * Get the game's function that stops handing a body's contact events to a listener.
 *
 * @return The function, or null when the game's address library lacks it.
 */
HavokCalls::TContactListener* HavokCalls::RemoveContactListener() noexcept
{
    POINTER_SKYRIMSE(TContactListener, s_removeContactListener, 60845, 60095); // hkpEntity::removeContactListener
    return s_removeContactListener.Get();
}

/**
 * Get the game's conversion of a float to the compact form a body keeps its maximum angular velocity in.
 *
 * @return The function, or null where this game has no known address (flat).
 */
HavokCalls::TRealToUFloat8* HavokCalls::RealToUFloat8() noexcept
{
    POINTER_SKYRIMSE(TRealToUFloat8, s_toUFloat8, kRealToUFloat8VrId, kRealToUFloat8VrId);
    return s_toUFloat8.Get();
}

/**
 * Read how many Havok units make one game unit (about 0.0143, the game's own constant).
 *
 * @return The scale, or 0 when the game's address library lacks it.
 */
float HavokCalls::WorldScale() noexcept
{
    POINTER_SKYRIMSE(float, s_worldScale, 188105, 231896); // bhkWorld's world scale
    return s_worldScale.Get() ? *s_worldScale.Get() : 0.f;
}
