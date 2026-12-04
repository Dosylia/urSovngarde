#pragma once

struct AlchemyItem;

struct BGSCreatedObjectManager
{
    static BGSCreatedObjectManager* Get() noexcept;

    /**
     * Count one more holder of a potion or poison a player brewed; an item the manager does not know is left alone.
     *
     * @param apItem The brewed item.
     */
    void IncrementRef(AlchemyItem* apItem) noexcept;

    /**
     * Count one holder fewer of a potion or poison a player brewed; at none the game deletes the item later.
     *
     * @param apItem The brewed item.
     */
    void DecrementRef(AlchemyItem* apItem) noexcept;
};
