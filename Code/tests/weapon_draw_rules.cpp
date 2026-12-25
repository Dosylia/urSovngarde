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

TEST_CASE("a draw played before the copy got its inventory is forced again, as the weapon was not on the body then", "[weapon-draw]")
{
    // It came sheathed with a history up to 4000, and its graph played its owner's draw of 4500 right before the inventory was given.
    const Queued cQueued = AtArrival(false, OwnerActions{4000, 4500, true, 4500});
    REQUIRE(cQueued.Drawn);
    REQUIRE_FALSE(HasPlayedOwnersDraw(OwnerActions{cQueued.NewestAction, 4500, true, 4500}));
    REQUIRE(IsToBeDrawn(cQueued.Drawn, OwnerActions{cQueued.NewestAction, 4500, true, 4500}));
    // A draw its owner makes after that is its own, and nothing is forced.
    REQUIRE(HasPlayedOwnersDraw(OwnerActions{cQueued.NewestAction, 5200, true, 5200}));
}

TEST_CASE("a copy that got its inventory with nothing new replayed is queued as it came", "[weapon-draw]")
{
    const Queued cDrawnOne = AtArrival(true, OwnerActions{4000, 3500, false, 0});
    REQUIRE(cDrawnOne.Drawn);
    REQUIRE(cDrawnOne.NewestAction == 4000);
    REQUIRE_FALSE(AtArrival(false, OwnerActions{}).Drawn);
    // Its owner sheathed in the meantime, which the copy's game refused.
    REQUIRE_FALSE(AtArrival(true, OwnerActions{4000, 4600, false, 0}).Drawn);
}

TEST_CASE("a draw or a sheathe that came to nothing is told once it had its time", "[weapon-draw]")
{
    // Staggered while drawing; staggered while sheathing.
    REQUIRE(HasDrawFailed(cSheathed, true, cDrawTakesMs));
    REQUIRE(HasDrawFailed(cDrawn, false, cDrawTakesMs + 500));
    // Ended as said, not given its time yet, or nothing said since the last telling.
    REQUIRE_FALSE(HasDrawFailed(cSheathed, true, 900));
    REQUIRE_FALSE(HasDrawFailed(cDrawn, true, 60000));
    REQUIRE_FALSE(HasDrawFailed(cSheathed, false, 60000));
    REQUIRE_FALSE(HasDrawFailed(cDrawn, std::nullopt, 60000));
}

TEST_CASE("a draw or a sheathe still under way has not come to nothing, however long it takes", "[weapon-draw]")
{
    // Held by a menu that pauses the game, or slowed with time itself.
    REQUIRE_FALSE(HasDrawFailed(cAskedToDraw, true, 60000));
    REQUIRE_FALSE(HasDrawFailed(cDrawing, true, 60000));
    REQUIRE_FALSE(HasDrawFailed(cAskedToSheathe, false, 60000));
    REQUIRE_FALSE(HasDrawFailed(cSheathing, false, 60000));
}

TEST_CASE("only the game's equip and unequip events draw or sheathe", "[weapon-draw]")
{
    REQUIRE(WeaponDrawEvents::DrawsWeapon("WeapForceEquip") == true);
    REQUIRE_FALSE(WeaponDrawEvents::DrawsWeapon("attackStart").has_value());
    REQUIRE_FALSE(WeaponDrawEvents::DrawsWeapon("").has_value());
}
