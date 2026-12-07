#pragma once

struct TESObjectREFR;
struct Actor;
struct TESBoundObject;

/**
 * A reference named by its form id, for the logs, and by its handle, which finds nothing once the game has deleted it.
 */
struct ActivateEventRef
{
    uint32_t FormId;
    uint32_t Handle;
};

/**
 * @brief In-game activation (i.e. interacting with an object).
 */
struct ActivateEvent
{
    /**
     * An activation to handle on the client's next update.
     *
     * @param aObject The used reference, held by its handle: picking up an item deletes it before that update.
     * @param aActivator Who used it, held by its handle as well.
     * @param apObjectToGet The item to take, or null; a base form, which the game never deletes.
     * @param aCount How many of that item.
     * @param aDefaultProcessing The activation only does what the game does by default, without the object's scripts.
     * @param aUnk1 Passed back to the game's Activate unchanged.
     * @param aPreActivationOpenState A door's state before the activation; none for anything else.
     * @param aActivateFlag The activation was held back and is carried out when handled.
     * @param aActivationBlocked A script blocked the object's activation when it was activated.
     */
    ActivateEvent(const ActivateEventRef& aObject, const ActivateEventRef& aActivator, TESBoundObject* apObjectToGet, int32_t aCount, bool aDefaultProcessing, uint8_t aUnk1, TESObjectREFR::OpenState aPreActivationOpenState, bool aActivateFlag = false, bool aActivationBlocked = false)
        : Object(aObject)
        , Activator(aActivator)
        , pObjectToGet(apObjectToGet)
        , Count(aCount)
        , DefaultProcessing(aDefaultProcessing)
        , Unk1(aUnk1)
        , PreActivationOpenState(aPreActivationOpenState)
        , ActivateFlag(aActivateFlag)
        , ActivationBlocked(aActivationBlocked)
    {
    }

    ActivateEventRef Object;
    ActivateEventRef Activator;
    TESBoundObject* pObjectToGet;
    int32_t Count;
    bool DefaultProcessing;
    uint8_t Unk1;
    TESObjectREFR::OpenState PreActivationOpenState;
    bool ActivateFlag;
    //! A script blocked the object's activation (BlockActivation) when it was activated, read then and not when the event is handled.
    bool ActivationBlocked;
};
