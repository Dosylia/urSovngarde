#include <catch2/catch.hpp>

#include <Games/Skyrim/Watches/BipedRootRules.h>

using namespace BipedRootRules;

// The watch must never call a live root gone (a false alarm at every weapon removal), and must call a cleared or destroyed one gone.

namespace
{
// Where the game's image starts, and BSBatchRenderer's type information record in SkyrimVR 1.4.15, as a real offset into it.
constexpr uintptr_t kImageStart = 0x140000000ull;
constexpr uint32_t kRecordOffset = 0x1A31D48;
constexpr uint32_t kOtherOffset = 0x1A31D40;
constexpr uint32_t kSomeReferences = 5;
constexpr uint8_t kArmourFormType = 26;
constexpr uint8_t kOneHandedSword = 1;

constexpr PartFacts kAttachedSword{.HasModel = true, .ModelHasParent = true, .ItemFormType = kWeaponFormType, .WeaponType = kOneHandedSword};
} // namespace

TEST_CASE("type information names its own place in the image", "[biped_root]")
{
    REQUIRE(IsTypeInformation(kTypeInformationSignature, kRecordOffset, kImageStart + kRecordOffset, kImageStart));
}

TEST_CASE("cleared or reused memory is not type information", "[biped_root]")
{
    REQUIRE_FALSE(IsTypeInformation(0, 0, kImageStart + kRecordOffset, kImageStart));
    REQUIRE_FALSE(IsTypeInformation(kTypeInformationSignature, kOtherOffset, kImageStart + kRecordOffset, kImageStart));
    REQUIRE_FALSE(IsTypeInformation(kTypeInformationSignature, 0, 0, kImageStart));
    REQUIRE_FALSE(IsTypeInformation(kTypeInformationSignature, 0, kImageStart, kImageStart));
    REQUIRE_FALSE(IsTypeInformation(kTypeInformationSignature, kRecordOffset, kRecordOffset, kImageStart));
}

TEST_CASE("a root is judged live only when it is a game object with references", "[biped_root]")
{
    REQUIRE(JudgeRoot({.Readable = true, .HasTypeInformation = true, .References = 1}) == RootState::Live);
    REQUIRE(JudgeRoot({.Readable = false}) == RootState::Unreadable);
    REQUIRE(JudgeRoot({.Readable = true, .HasTypeInformation = false, .References = kSomeReferences}) == RootState::NotAnObject);
    REQUIRE(JudgeRoot({.Readable = true, .HasTypeInformation = true, .References = 0}) == RootState::NoReferences);
}

TEST_CASE("only a missing root or a live one is not gone", "[biped_root]")
{
    REQUIRE_FALSE(IsGone(RootState::None));
    REQUIRE_FALSE(IsGone(RootState::Live));
    REQUIRE(IsGone(RootState::Unreadable));
    REQUIRE(IsGone(RootState::NotAnObject));
    REQUIRE(IsGone(RootState::NoReferences));
}

TEST_CASE("only an attached weapon that is not a staff may be looked up under the root", "[biped_root]")
{
    REQUIRE(MayLookUpUnderRoot(kAttachedSword));

    PartFacts staff = kAttachedSword;
    staff.WeaponType = kStaffWeaponType;
    REQUIRE_FALSE(MayLookUpUnderRoot(staff));

    PartFacts loose = kAttachedSword;
    loose.ModelHasParent = false;
    REQUIRE_FALSE(MayLookUpUnderRoot(loose));

    PartFacts noModel = kAttachedSword;
    noModel.HasModel = false;
    REQUIRE_FALSE(MayLookUpUnderRoot(noModel));

    PartFacts armour = kAttachedSword;
    armour.ItemFormType = kArmourFormType;
    REQUIRE_FALSE(MayLookUpUnderRoot(armour));

    REQUIRE_FALSE(MayLookUpUnderRoot(PartFacts{}));
}
