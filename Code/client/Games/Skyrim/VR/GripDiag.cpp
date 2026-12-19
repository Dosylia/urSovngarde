#include <TiltedOnlinePCH.h>

#include <Games/Skyrim/VR/GripDiag.h>

#include <algorithm>
#include <chrono>
#include <string>
#include <unordered_map>

namespace GripDiag
{
namespace
{
constexpr auto kEvery = std::chrono::seconds(10);

/**
 * What the last line for one hand said it held, and when.
 */
struct Said
{
    std::string Name;
    std::chrono::steady_clock::time_point At{};
};

std::unordered_map<uint64_t, Said> s_said; // frame end and pose capture, both on the main thread

/**
 * Whether one hand's line is due: what it holds is new, or the last line is old.
 *
 * @param aKey The actor's form id and the hand.
 * @param acpName The name of what it holds.
 * @return True when due; the line then counts as said.
 */
bool Due(const uint64_t aKey, const char* acpName) noexcept
{
    const auto cNow = std::chrono::steady_clock::now();
    Said& said = s_said[aKey];
    if (said.Name == acpName && cNow - said.At < kEvery)
        return false;
    said = {acpName, cNow};
    return true;
}

/**
 * The angle of one rotation from another.
 *
 * @param acFrom One rotation.
 * @param acTo The other.
 * @return The angle between them, in degrees.
 */
float DegreesBetween(const glm::mat3& acFrom, const glm::mat3& acTo) noexcept
{
    const glm::mat3 cTurn = glm::transpose(acFrom) * acTo;
    return glm::degrees(std::acos(std::clamp((cTurn[0][0] + cTurn[1][1] + cTurn[2][2] - 1.f) * 0.5f, -1.f, 1.f)));
}

/**
 * The words both lines share: the weapon as the hand sees it, then as its attach node holds it.
 *
 * @param acHeld The weapon and the hand.
 * @return The words.
 */
std::string InHand(const Held& acHeld) noexcept
{
    const glm::mat3 cInverse = glm::transpose(acHeld.Hand.Rotation);
    const float cScale = std::max(acHeld.Hand.Scale, 0.05f);
    const glm::vec3 cAt = cInverse * (acHeld.Weapon.At - acHeld.Hand.At) / cScale;
    const glm::vec3 cBlade = cInverse * acHeld.Weapon.Rotation[1];
    const glm::vec3 cEdge = cInverse * acHeld.Weapon.Rotation[0];
    const glm::vec3& cLocal = acHeld.WeaponOnAttach.At;
    const glm::vec3 cAttach = cInverse * (acHeld.Attach.At - acHeld.Hand.At) / cScale;
    return fmt::format("'{}' (scales: hand {:.2f}, weapon {:.2f}; attach node at ({:.1f}, {:.1f}, {:.1f})) in the hand's frame at ({:.1f}, {:.1f}, {:.1f}), blade ({:.2f}, {:.2f}, {:.2f}), edge ({:.2f}, {:.2f}, {:.2f}), size x{:.2f}; on its attach node at "
                       "({:.1f}, {:.1f}, {:.1f}) turned {:.0f} degrees; bound radius {:.1f}",
                       acHeld.pName, acHeld.Hand.Scale, acHeld.Weapon.Scale, cAttach.x, cAttach.y, cAttach.z, cAt.x, cAt.y, cAt.z, cBlade.x, cBlade.y, cBlade.z, cEdge.x, cEdge.y, cEdge.z, acHeld.Weapon.Scale / cScale, cLocal.x, cLocal.y, cLocal.z,
                       DegreesBetween(glm::mat3{1.f}, acHeld.WeaponOnAttach.Rotation), acHeld.Radius);
}
} // namespace

/**
 * Log the local player's own weapon in one hand.
 *
 * @param aSide The hand, 0 left, 1 right.
 * @param acHeld The weapon and the body's hand.
 * @param apFirstPersonHand The first-person hand on that side; null when not found.
 */
void NoteOwn(const size_t aSide, const Held& acHeld, const Frame* apFirstPersonHand) noexcept
{
    if (!Due(aSide, acHeld.pName))
        return;
    spdlog::info("GripDiag: own {} hand holds {}; the first-person hand is {:.1f} units and {:.0f} degrees off the body's", aSide ? "right" : "left", InHand(acHeld),
                 apFirstPersonHand ? glm::distance(apFirstPersonHand->At, acHeld.Hand.At) : -1.f,
                 apFirstPersonHand ? DegreesBetween(acHeld.Hand.Rotation, apFirstPersonHand->Rotation) : -1.f);
}

/**
 * Log a copy's weapon in one hand, once the frame end has placed it.
 *
 * @param aFormId The copy.
 * @param aSide The hand, 0 left, 1 right.
 * @param acHeld The weapon and the copy's hand.
 */
void NoteCopy(const uint32_t aFormId, const size_t aSide, const Held& acHeld) noexcept
{
    if (!Due((static_cast<uint64_t>(aFormId) << 1) | aSide, acHeld.pName))
        return;
    spdlog::info("GripDiag: copy {:X} {} hand holds {}", aFormId, aSide ? "right" : "left", InHand(acHeld));
}
} // namespace GripDiag
