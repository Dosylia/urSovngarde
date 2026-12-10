#pragma once

/**
 * @brief Dispatched whenever the game sets a lock on an object, changed or not.
 */
struct LockChangeEvent
{
    LockChangeEvent(uint32_t aFormId, bool aIsLocked, uint8_t aLockLevel, bool aCellLoaded)
        : FormId(aFormId)
        , IsLocked(aIsLocked)
        , LockLevel(aLockLevel)
        , CellLoaded(aCellLoaded)
    {
    }

    uint32_t FormId;
    bool IsLocked;
    uint8_t LockLevel;
    //! Whether the object's cell was loaded (attached) in this game when the lock was set: the event is handled a frame or more later.
    bool CellLoaded;
};
