#include <Game/PlayerPlace.h>

#include <World.h>
#include <Game/Player.h>

/**
 * Find where a player's character stands, as this server last heard.
 *
 * @param aWorld The server's world.
 * @param apPlayer The player; may be null.
 * @param aCell Set to the character's cell when found.
 * @param aPosition Set to the character's position when found, in game units.
 * @return False when the player has no character, or the character has no cell or position yet.
 */
bool GetPlayerPlace(World& aWorld, const Player* apPlayer, CellIdComponent& aCell, glm::vec3& aPosition) noexcept
{
    if (!apPlayer)
        return false;
    const auto cCharacter = apPlayer->GetCharacter();
    if (!cCharacter || !aWorld.valid(*cCharacter))
        return false;
    const auto* pCell = aWorld.try_get<CellIdComponent>(*cCharacter);
    const auto* pMovement = aWorld.try_get<MovementComponent>(*cCharacter);
    if (!pCell || !pMovement)
        return false;
    aCell = *pCell;
    aPosition = pMovement->Position;
    return true;
}

/**
 * Tell whether two characters are in the same place: the same worldspace outdoors, or the same interior cell.
 *
 * @param acFirst The first character's cell.
 * @param acSecond The second character's cell.
 * @return True when a distance between them means something.
 */
bool IsSamePlace(const CellIdComponent& acFirst, const CellIdComponent& acSecond) noexcept
{
    return acFirst.IsInInteriorCell() ? acFirst.Cell == acSecond.Cell : acFirst.WorldSpaceId == acSecond.WorldSpaceId;
}
