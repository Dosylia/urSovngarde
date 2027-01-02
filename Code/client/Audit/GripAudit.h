#pragma once

#include <Structs/AuditRecord.h>

#include <glm/gtc/quaternion.hpp>
#include <glm/vec3.hpp>

#include <cstddef>
#include <cstdint>

/**
 * Where each player's drawn weapons sit in the hands, for the sync audit: what the player's own headset draws, and what the frame end placed in the copy's hands.
 * A weapon is told as the hand sees it, so it reads the same however the hand turns or moves.
 */
namespace GripAudit
{
/** A weapon as the hand that holds it sees it. */
struct Grip
{
    //! Where the weapon's grip is from the hand, in game units.
    glm::vec3 At{};
    //! How it is turned in the hand.
    glm::quat Turn{1.f, 0.f, 0.f, 0.f};
    //! The size it is drawn at, 1 for its own.
    float Size{};
};

/**
 * Keep how a player's weapon sits in one hand as it was just drawn.
 *
 * @param aFormId The player character, or its copy.
 * @param aSide The hand, 0 left, 1 right.
 * @param acGrip The weapon as the hand sees it.
 */
void Note(uint32_t aFormId, size_t aSide, const Grip& acGrip) noexcept;

/**
 * Add a player's weapons, as last drawn, to a report; one not drawn since a moment ago is no longer in the hand.
 *
 * @param aFormId The player character, or its copy.
 * @param aServerId Its server id.
 * @param aRecords The report's records.
 */
void Add(uint32_t aFormId, uint32_t aServerId, TiltedPhoques::Vector<AuditRecord>& aRecords) noexcept;
} // namespace GripAudit
