// When an actor's place changed through a load door or a teleport (server/Components/CellIdComponent.h): the server then forgets the actions kept for its copies.

#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <glm/glm.hpp>

#include <Structs/GameId.h>

#define TP_INTERNAL_COMPONENTS_GUARD
#include <Components/CellIdComponent.h>
#undef TP_INTERNAL_COMPONENTS_GUARD

TEST_CASE("A load door or a teleport takes an actor to another place, a walk does not", "[cell-place]")
{
    const GameId cTamriel(0, 0x3C);
    const GameId cSovngarde(0, 0x2EE41);
    const CellIdComponent cInn(GameId(0, 0x5DE24));
    const CellIdComponent cHouse(GameId(0, 0x5DE25));
    const CellIdComponent cSquare(GameId(0, 0x9732), cTamriel, GridCellCoords(3, -21));
    const CellIdComponent cNextToSquare(GameId(0, 0x9733), cTamriel, GridCellCoords(3, -20));
    const CellIdComponent cHall(GameId(0, 0x2EE42), cSovngarde, GridCellCoords(3, -21));

    SECTION("out of an inn, into it, to another house, to another world")
    {
        REQUIRE(cInn.IsApartFrom(cSquare));
        REQUIRE(cSquare.IsApartFrom(cInn));
        REQUIRE(cInn.IsApartFrom(cHouse));
        REQUIRE(cSquare.IsApartFrom(cHall));
    }
    SECTION("not within a cell, nor from cell to cell outdoors")
    {
        REQUIRE_FALSE(cInn.IsApartFrom(cInn));
        REQUIRE_FALSE(cSquare.IsApartFrom(cNextToSquare));
    }
    SECTION("not when a place is not known")
    {
        REQUIRE_FALSE(cInn.IsApartFrom(CellIdComponent{}));
        REQUIRE_FALSE(CellIdComponent{}.IsApartFrom(cSquare));
    }
}
