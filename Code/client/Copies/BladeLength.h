#pragma once

#include <algorithm>
#include <cstdlib>
#include <optional>

/**
 * How far a weapon's blade reaches, from the fixed box its game data carries (the form's object bounds, in model units).
 * A weapon model holds its grip at the origin with the blade along +Y, so the box says the length without reading anything drawn.
 * Pure, so the unit tests check it (Code/tests/blade_length.cpp).
 */
namespace BladeLength
{
/**
 * One corner of a form's box.
 */
struct Corner
{
    int x = 0;
    int y = 0;
    int z = 0;
};

//! A box that reaches less far than this past the grip is no blade.
constexpr int kShortest = 8;

/**
 * Whether the form carries a box at all: some plugins leave it empty.
 *
 * @param acOne One corner.
 * @param acOther The opposite one.
 * @return True when any number in it is not zero.
 */
[[nodiscard]] inline bool HasBox(const Corner& acOne, const Corner& acOther) noexcept
{
    return acOne.x || acOne.y || acOne.z || acOther.x || acOther.y || acOther.z;
}

/**
 * The blade's length from the grip to the tip, for what is held at one end and long along +Y.
 *
 * @param acOne One corner of the box.
 * @param acOther The opposite one.
 * @return The length in model units, or nothing for a box that is not a blade's: a shield, or a bow held at its middle.
 */
[[nodiscard]] inline std::optional<float> Of(const Corner& acOne, const Corner& acOther) noexcept
{
    const int cTip = std::max(acOne.y, acOther.y);
    const int cButt = std::min(acOne.y, acOther.y);
    const int cAlong = cTip - cButt;
    if (cTip < kShortest || cTip < -cButt * 3 / 2 || std::abs(acOne.x - acOther.x) >= cAlong || std::abs(acOne.z - acOther.z) >= cAlong)
        return std::nullopt;
    return static_cast<float>(cTip);
}
} // namespace BladeLength
