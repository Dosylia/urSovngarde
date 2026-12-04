#include "BGSCreatedObjectManager.h"

BGSCreatedObjectManager* BGSCreatedObjectManager::Get() noexcept
{
    POINTER_SKYRIMSE(BGSCreatedObjectManager*, pObjManager, 400320, 514172);
    return *pObjManager.Get();
}

/**
 * Count one more holder of a potion or poison a player brewed; an item the manager does not know is left alone.
 *
 * @param apItem The brewed item.
 */
void BGSCreatedObjectManager::IncrementRef(AlchemyItem* apItem) noexcept
{
    TP_THIS_FUNCTION(TIncrementRef, void, BGSCreatedObjectManager, AlchemyItem*);
    POINTER_SKYRIMSE(TIncrementRef, incrementRef, 36170, 36170);
    TiltedPhoques::ThisCall(incrementRef, this, apItem);
}

/**
 * Count one holder fewer of a potion or poison a player brewed; at none the game deletes the item later.
 *
 * @param apItem The brewed item.
 */
void BGSCreatedObjectManager::DecrementRef(AlchemyItem* apItem) noexcept
{
    TP_THIS_FUNCTION(TDecrementRef, void, BGSCreatedObjectManager, AlchemyItem*);
    POINTER_SKYRIMSE(TDecrementRef, decrementRef, 36171, 36171);
    TiltedPhoques::ThisCall(decrementRef, this, apItem);
}
