#pragma once

#include <glm/glm.hpp>

#include <cstdint>

/**
 * TEMPORARY: where a drawn weapon sits in the hand, on the owner's screen and on the copy's, in the same words so the two compare.
 * The owner's line is its own first-person weapon against its body's hand; the copy's line is what the frame end placed.
 * The two should read the same: a difference is the error the other player sees.
 * One line for each hand when what it holds changes, and every 10 s.
 */
namespace GripDiag
{
/**
 * Where a node is in the world.
 */
struct Frame
{
    glm::mat3 Rotation{1.f};
    glm::vec3 At{0.f};
    float Scale = 1.f;
};

/**
 * A drawn weapon and the hand it is measured against.
 */
struct Held
{
    Frame Hand;                  // the third-person hand
    Frame Weapon;                // the weapon's own node under the attach node
    Frame WeaponOnAttach;        // that node's local transform
    Frame Attach;                // the attach node it hangs under
    const char* pName = nullptr; // that node's name
    float Radius = 0.f;          // of its world bound, 0 when it has none
};

/**
 * Log the local player's own weapon in one hand.
 *
 * @param aSide The hand, 0 left, 1 right.
 * @param acHeld The weapon and the body's hand.
 * @param apFirstPersonHand The first-person hand on that side, which VR moves with the controller; null when not found.
 */
void NoteOwn(size_t aSide, const Held& acHeld, const Frame* apFirstPersonHand) noexcept;

/**
 * Log a copy's weapon in one hand, once the frame end has placed it.
 *
 * @param aFormId The copy.
 * @param aSide The hand, 0 left, 1 right.
 * @param acHeld The weapon and the copy's hand.
 */
void NoteCopy(uint32_t aFormId, size_t aSide, const Held& acHeld) noexcept;
} // namespace GripDiag
