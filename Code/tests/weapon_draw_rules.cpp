// Whether a copy that arrived still needs its weapon drawn or sheathed by force, and which (client/Services/WeaponDrawRules.h, common/WeaponDrawEvents.h).

#include <catch2/catch.hpp>

#include <Services/WeaponDrawRules.h>

using namespace WeaponDrawRules;

TEST_CASE("a copy that played its owner's draw since it arrived is not forced", "[weapon-draw]")
{
    // It came sheathed at 4000; its owner drew at 4500 and attacked at 4600.
    REQUIRE(HasPlayedOwnersDraw(OwnerActions{4000, 4600, true, 4500}));
    // The draw its owner made before is no draw of the copy's.
    REQUIRE_FALSE(HasPlayedOwnersDraw(OwnerActions{4000, 4600, true, 3900}));
    REQUIRE_FALSE(HasPlayedOwnersDraw(OwnerActions{}));
}

TEST_CASE("a copy whose game refused the draw takes its owner's newer state, and is forced to it", "[weapon-draw]")
{
    REQUIRE_FALSE(HasPlayedOwnersDraw(OwnerActions{4000, 4600, true, 0}));
    REQUIRE(IsToBeDrawn(false, OwnerActions{4000, 4600, true, 0}));
    REQUIRE_FALSE(IsToBeDrawn(true, OwnerActions{4000, 4600, false, 0}));
}

TEST_CASE("the history a copy comes with does not count as new, whatever weapon state it was made in", "[weapon-draw]")
{
    // Arrived drawn, replaying a walk from before the draw; arrived sheathed, replaying an attack from before the sheathe.
    REQUIRE(IsToBeDrawn(true, OwnerActions{4000, 3500, false, 0}));
    REQUIRE(IsToBeDrawn(true, OwnerActions{4000, 4000, false, 0}));
    REQUIRE_FALSE(IsToBeDrawn(false, OwnerActions{4000, 3500, true, 0}));
}

TEST_CASE("a draw or a sheathe says itself where the weapon goes, whatever state was recorded with it", "[weapon-draw]")
{
    REQUIRE(IsWeaponOut("WeapEquip", cSheathed) == true);
    REQUIRE(IsWeaponOut("Unequip", cDrawn) == false);
    REQUIRE(IsWeaponOut("WeapUnEquip", 4) == false);
}

TEST_CASE("any other action says it by its state; asked to sheathe and sheathing say nothing, and the state the copy came with holds", "[weapon-draw]")
{
    for (const uint32_t cState : {cAskedToDraw, cDrawing, cDrawn})
        REQUIRE(IsWeaponOut("attackStart", cState) == true);
    REQUIRE(IsWeaponOut("moveStart", cSheathed) == false);
    for (const uint32_t cState : {4u, 5u})
        REQUIRE_FALSE(IsWeaponOut("moveStart", cState).has_value());
    REQUIRE(IsToBeDrawn(true, OwnerActions{4000, 5000, std::nullopt, 0}));
    REQUIRE_FALSE(IsToBeDrawn(false, OwnerActions{4000, 5000, std::nullopt, 0}));
}

TEST_CASE("a copy whose draw never started is drawn again, though its owner's action wrote drawn over it", "[weapon-draw]")
{
    // The first pass asked for the draw and the game did not start it; the owner's attack then wrote its own state.
    REQUIRE_FALSE(IsDrawDone(cDrawn, DrawPass{false, false, true, true}));
    // Where the sheath cannot be read, the state is believed.
    REQUIRE(IsDrawDone(cDrawn, DrawPass{false, false, true, std::nullopt}));
    // It started late after all: the weapon is in the hand.
    REQUIRE(IsDrawDone(cDrawn, DrawPass{false, false, true, false}));
}

TEST_CASE("a copy that arrives is forced once whatever its state, and one really drawn not again", "[weapon-draw]")
{
    REQUIRE_FALSE(IsDrawDone(cDrawn, DrawPass{true, false, false, std::nullopt}));
    REQUIRE(IsDrawDone(cDrawn, DrawPass{false, false, false, true}));
    REQUIRE(IsDrawDone(cDrawn, DrawPass{true, true, false, true}));
    REQUIRE_FALSE(IsDrawDone(cAskedToDraw, DrawPass{false, false, true, std::nullopt}));
}

TEST_CASE("only the game's equip and unequip events draw or sheathe", "[weapon-draw]")
{
    REQUIRE(WeaponDrawEvents::DrawsWeapon("WeapForceEquip") == true);
    REQUIRE_FALSE(WeaponDrawEvents::DrawsWeapon("attackStart").has_value());
    REQUIRE_FALSE(WeaponDrawEvents::DrawsWeapon("").has_value());
}
