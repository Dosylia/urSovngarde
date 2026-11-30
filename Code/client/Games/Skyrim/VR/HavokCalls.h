#pragma once

#include <cstdint>

/**
 * The game's Havok functions and globals the body sync calls, each looked up in one place with the flat game's id and the VR id.
 * The flat game (SkyrimSE.exe 1.7.104) takes Anniversary Edition ids, VR the SE ids its address library is keyed by.
 * A function with no known flat address (the private VR ids from 9000001 up) comes back null on flat.
 */
namespace HavokCalls
{
/** hkpWorld::addEntity: puts a body in a Havok world with an activation mode, and returns it. */
using TAddEntity = void*(void* apWorld, void* apEntity, int aActivation);
/** hkpWorld::removeEntity: takes a body out of its world; MSVC returns its hkBool through a hidden pointer after `this`, as HIGGS calls it. */
using TRemoveEntity = bool*(void* apWorld, bool* apResult, void* apEntity);
/** hkpEntity::setPositionAndRotation: moves a body to a position and an orientation (a quaternion), both in Havok units. */
using TSetPositionAndRotation = void(void* apEntity, const float* apPosition, const float* apRotation);
/** hkpEntity::activate: wakes a body up so the next step moves it. */
using TActivate = void(void* apEntity);
/** hkpEntity::addContactListener and removeContactListener: hands a body's contact events to a listener, or stops it. */
using TContactListener = void(void* apEntity, void* apListener);
/** hkUFloat8's conversion from a float, the compact form a body keeps its maximum angular velocity in. */
using TRealToUFloat8 = bool(uint8_t& aOut, const float& acValue);

/**
 * Get the game's function that puts a body in a Havok world.
 *
 * @return The function, or null where this game has no known address (flat).
 */
TAddEntity* AddEntity() noexcept;

/**
 * Get the game's function that takes a body out of its Havok world.
 *
 * @return The function, or null where this game has no known address (flat).
 */
TRemoveEntity* RemoveEntity() noexcept;

/**
 * Get the game's function that moves a body to a position and an orientation.
 *
 * @return The function, or null where this game has no known address (flat).
 */
TSetPositionAndRotation* SetPositionAndRotation() noexcept;

/**
 * Get the game's function that wakes a body up.
 *
 * @return The function, or null when the game's address library lacks it.
 */
TActivate* Activate() noexcept;

/**
 * Get the game's function that hands a body's contact events to a listener.
 *
 * @return The function, or null when the game's address library lacks it.
 */
TContactListener* AddContactListener() noexcept;

/**
 * Get the game's function that stops handing a body's contact events to a listener.
 *
 * @return The function, or null when the game's address library lacks it.
 */
TContactListener* RemoveContactListener() noexcept;

/**
 * Get the game's conversion of a float to the compact form a body keeps its maximum angular velocity in.
 *
 * @return The function, or null where this game has no known address (flat).
 */
TRealToUFloat8* RealToUFloat8() noexcept;

/**
 * Read how many Havok units make one game unit (about 0.0143, the game's own constant).
 *
 * @return The scale, or 0 when the game's address library lacks it.
 */
float WorldScale() noexcept;
} // namespace HavokCalls
