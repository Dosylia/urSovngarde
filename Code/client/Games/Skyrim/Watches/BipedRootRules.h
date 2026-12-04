#pragma once

#include <cstdint>

/**
 * TEMPORARY (T-199): the rules BipedRootWatch judges an actor's equipment record by, plain values in and out.
 * When the game removes an attached weapon from an equipment record, it looks the weapon's node up under the record's 3D root.
 * A root that is no longer a live game object makes that look-up call through freed memory (SkyrimVR.exe+0xD8A96D).
 */
namespace BipedRootRules
{
// A 64-bit type information record (the compiler's RTTI "complete object locator") starts with this signature.
constexpr uint32_t kTypeInformationSignature = 1;
// The game's form type of a weapon: FormType::Weapon (Forms/TESForm.h), which this plain header cannot include; the watch checks they match.
constexpr uint8_t kWeaponFormType = 41;
// The weapon type the game's part removal skips: a staff.
constexpr uint8_t kStaffWeaponType = 8;

/**
 * What an equipment record's 3D root is when one of its parts is removed.
 */
enum class RootState : uint8_t
{
    None,         //!< no root: nothing is looked up under it
    Live,         //!< a game object with references left
    Unreadable,   //!< its memory cannot be read at all
    NotAnObject,  //!< its first word is not a vtable with the game's type information: freed, then cleared or reused
    NoReferences, //!< still shaped as a game object, with no reference left: destroyed, its memory not reused yet
};

/**
 * What could be read of a root that is there.
 */
struct RootFacts
{
    bool Readable = false;           // its first word and its reference count could be read
    bool HasTypeInformation = false; // its first word points to a vtable with the game's type information before it
    uint32_t References = 0;
};

/**
 * What could be read of the part being removed.
 */
struct PartFacts
{
    bool HasModel = false;       // the part's 3D is there
    bool ModelHasParent = false; // that 3D is attached to a parent node
    uint8_t ItemFormType = 0;    // the form type of the part's item; 0 when it has none
    uint8_t WeaponType = 0;      // the weapon's type, read only for a weapon
};

/**
 * Check if a record in memory is the type information the compiler puts before every vtable, for a class of the image it lies in.
 * Such a record names its own place as an offset from the image's start: a cleared or reused piece of memory does not.
 *
 * @param aSignature The record's first 4 bytes.
 * @param aOwnOffset The record's own place as it names it, an offset from the image's start (its bytes 0x14 to 0x17).
 * @param aRecord Where the record lies in memory.
 * @param aImageStart Where the image starts in memory.
 * @return True when the record is type information for a class of that image.
 */
constexpr bool IsTypeInformation(const uint32_t aSignature, const uint32_t aOwnOffset, const uintptr_t aRecord, const uintptr_t aImageStart) noexcept
{
    return aSignature == kTypeInformationSignature && aRecord > aImageStart && aRecord - aImageStart == aOwnOffset;
}

/**
 * Judge a root that is there from what could be read of it.
 *
 * @param acRoot What could be read of it.
 * @return What the root is; never None.
 */
constexpr RootState JudgeRoot(const RootFacts& acRoot) noexcept
{
    if (!acRoot.Readable)
        return RootState::Unreadable;
    if (!acRoot.HasTypeInformation)
        return RootState::NotAnObject;
    if (acRoot.References == 0)
        return RootState::NoReferences;
    return RootState::Live;
}

/**
 * Check if a root is gone: something calls through freed memory if a node is looked up under it.
 *
 * @param aState What the root is.
 * @return True for a root that cannot be read, is no object, or has no reference left.
 */
constexpr bool IsGone(const RootState aState) noexcept
{
    return aState == RootState::Unreadable || aState == RootState::NotAnObject || aState == RootState::NoReferences;
}

/**
 * Check if removing a part may make the game look a node up under the record's root: an attached weapon that is not a staff.
 * The game also skips a part whose parent node passes one more test of its own, which is not run here, so this can say yes where the game does not look.
 *
 * @param acPart What could be read of the part.
 * @return True when the game may look under the root for it.
 */
constexpr bool MayLookUpUnderRoot(const PartFacts& acPart) noexcept
{
    return acPart.HasModel && acPart.ModelHasParent && acPart.ItemFormType == kWeaponFormType && acPart.WeaponType != kStaffWeaponType;
}
} // namespace BipedRootRules
