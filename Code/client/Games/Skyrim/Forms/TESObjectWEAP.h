#pragma once

#include <Forms/TESBoundObject.h>

struct TESObjectWEAP : TESBoundObject
{
    /**
     * The weapon's kind, as its animations are chosen (weaponData.animationType).
     */
    enum class Kind : uint8_t
    {
        HandToHand = 0,
        OneHandSword = 1,
        OneHandDagger = 2,
        OneHandAxe = 3,
        OneHandMace = 4,
        TwoHandSword = 5,
        TwoHandAxe = 6,
        Bow = 7,
        Staff = 8,
        Crossbow = 9,
    };

    //! Where the kind sits in the weapon form, the same on flat and VR.
    static constexpr size_t kKindOffset = 0x19D;

    /**
     * Read the weapon's kind.
     *
     * @return Its kind.
     */
    [[nodiscard]] Kind GetKind() const noexcept { return *(reinterpret_cast<const Kind*>(reinterpret_cast<const uint8_t*>(this) + kKindOffset)); }

    /**
     * Whether the weapon is swung, one- or two-handed: its 3D hangs in a sheath and is drawn into the right hand.
     *
     * @return True for swords, daggers, axes, maces, greatswords and battleaxes.
     */
    [[nodiscard]] bool IsSwung() const noexcept
    {
        const Kind cKind = GetKind();
        return cKind >= Kind::OneHandSword && cKind <= Kind::TwoHandAxe;
    }

    /**
     * Whether the weapon is a bow: it counts as the right hand's, but is drawn into the left one.
     *
     * @return True for a bow; false for a crossbow, which hangs in the right hand.
     */
    [[nodiscard]] bool IsBow() const noexcept { return GetKind() == Kind::Bow; }
};
