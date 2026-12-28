#pragma once

#include <Games/Primitives.h>
#include <Forms/TESForm.h>
#include <NetImmerse/BSFaceGenNiNode.h>
#include "ExtraData.h"
#include <ExtraData/ExtraContainerChanges.h>
#include <Games/Animation/IAnimationGraphManagerHolder.h>
#include <Games/Misc/Lock.h>
#include <Games/Magic/MagicSystem.h>
#include <Magic/MagicCaster.h>
#include <Magic/MagicTarget.h>
#include <Structs/Inventory.h>
#include <ExtraData/ExtraDataList.h>

struct AnimationVariables;
struct BipedAnim;
struct TESWorldSpace;
struct TESBoundObject;
struct ExtraDataList;
struct TESActorBase;
struct TESContainer;
struct BGSScene;
class BrewedItem;

enum class ITEM_REMOVE_REASON
{
    kRemove,
    kSteal,
    kSelling,
    kDropping,
    kStoreInContainer,
    kStoreInTeammate
};

struct MatchingStack;

struct TESObjectREFR : TESForm
{
    enum ChangeFlags : uint32_t
    {
        CHANGE_REFR_MOVE = 1 << 1,
        CHANGE_REFR_HAVOK_MOVE = 1 << 2,
        CHANGE_REFR_CELL_CHANGED = 1 << 3,
        CHANGE_REFR_SCALE = 1 << 4,
        CHANGE_REFR_INVENTORY = 1 << 5,
        CHANGE_REFR_EXTRA_OWNERSHIP = 1 << 6,
        CHANGE_REFR_BASEOBJECT = 1 << 7,
        CHANGE_REFR_PROMOTED = 1 << 25,
        CHANGE_REFR_EXTRA_ACTIVATING_CHILDREN = 1 << 26,
        CHANGE_REFR_LEVELED_INVENTORY = 1 << 27,
        CHANGE_REFR_ANIMATION = 1 << 28,
        CHANGE_REFR_EXTRA_ENCOUNTER_ZONE = 1 << 29,
        CHANGE_REFR_EXTRA_CREATED_ONLY = 1 << 30,
        CHANGE_REFR_EXTRA_GAME_ONLY = 1u << 31,
    };

    enum OpenState : uint8_t
    {
        kNone = 0,
        kOpen,
        kOpening,
        kClosed,
        kClosing,
    };

    static TESObjectREFR* GetByHandle(uint32_t aHandle) noexcept;
    static uint32_t* GetNullHandle() noexcept;

    static void GetItemFromExtraData(Inventory::Entry& arEntry, ExtraDataList* apExtraDataList) noexcept;
    static ExtraDataList* GetExtraDataFromItem(const Inventory::Entry& arEntry) noexcept;

    /**
     * Name an item for the other players: its form's id, or, for a potion or poison brewed in this game, its effects with the id FFFFFFFF:0.
     *
     * @param acItem The item's base form, or the poison on a weapon.
     * @param aId Set to the id the other players know it by.
     * @param aBrew Set to the brew when it was brewed in this game; left empty otherwise.
     * @return False when the item's plugin is not known to the server.
     */
    static bool GetServerItemId(const TESForm& acItem, GameId& aId, Inventory::PotionData& aBrew) noexcept;

    /**
     * Find an item another player named: the form with its id, or the brew made here from its effects.
     *
     * @param acId The id as sent.
     * @param acBrew The item's brew made here, from the brew sent with the id.
     * @return The form, or null when this game does not have the item.
     */
    static TESForm* GetGameItem(const GameId& acId, const BrewedItem& acBrew) noexcept;

    virtual void sub_3B();
    virtual void sub_3C();
    virtual void sub_3D();
    virtual void sub_3E();
    virtual void Update3DPosition(bool abWarp);
    virtual void sub_40();
    virtual void sub_41();
    virtual void sub_42();
    virtual void sub_43();
    virtual void sub_44();
    virtual void sub_45();
    virtual void sub_46();
    virtual void sub_47();
    virtual void sub_48();
    virtual void sub_49();
    virtual BGSScene* GetCurrentScene() const; // ExtraDataType::SceneData; actors only while Actor::HAS_SCENE_DATA is set
    virtual void sub_4B();
    virtual void sub_4C();
    virtual void sub_4D();
    virtual void sub_4E();
    virtual void StopCurrentDialogue(bool aForce);
    virtual void sub_50();
    virtual void sub_51();
    virtual void sub_52();
    virtual void sub_53();
    virtual void sub_54();
    virtual void sub_55();
    virtual BSPointerHandle<TESObjectREFR> RemoveItem(TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc = nullptr, const NiPoint3* apRotate = nullptr);
    virtual void sub_57();
    virtual void sub_58();
    virtual void sub_59();
    virtual void AddObjectToContainer(TESBoundObject* apObj, ExtraDataList* aspExtra, int32_t aicount, TESObjectREFR* apOldContainer);
    virtual void sub_5B();
    virtual MagicCaster* GetMagicCaster(MagicSystem::CastingSource aeSource);
    virtual MagicTarget* GetMagicTarget();
    virtual void sub_5E();
    virtual void sub_5F();
    virtual void sub_60();
    virtual BSFaceGenNiNode* GetFaceGenNiNode();
    virtual void sub_62();
    virtual void sub_63();
    virtual void sub_64();
    virtual void DetachHavok();
    virtual void sub_66();
    virtual void sub_67();
    virtual void sub_68();
    virtual void sub_69();
    virtual void sub_6A();
    virtual void sub_6B();
    virtual void sub_6C();
    virtual void sub_6D();
    virtual void sub_6E();
    virtual void sub_6F();
    virtual NiNode* GetNiNode();
    virtual void sub_71();
    virtual void sub_72();
    virtual NiPoint3 GetBoundMin();
    virtual NiPoint3 GetBoundMax();
    virtual void sub_75();
    virtual void sub_76();
    virtual void sub_77();
    virtual void sub_78();
    virtual void sub_79();
    virtual void sub_7A();
    virtual void sub_7B();
    virtual void sub_7C();
    virtual void sub_7D();
    /**
     * Get what this reference's body shows, slot by slot (CommonLib's GetBiped1).
     *
     * @param aFirstPerson True for the player's first-person body.
     * @return Where the game keeps the pointer; the pointer is null for a reference without a body or 3D.
     */
    virtual BipedAnim** GetBiped(bool aFirstPerson);
    virtual void sub_7F();
    virtual void sub_80();
    virtual void sub_81();
#ifdef SKYRIMVR
    // VR-only virtual (AttachWeapon): every later virtual is one slot higher on VR.
    virtual void VR_AttachWeapon();
#endif
    virtual void sub_82();
    virtual void sub_83();
    virtual void SetObjectReference(TESBoundObject* apObject);
    virtual void sub_85();
    virtual void sub_86();
    virtual void sub_87();
    virtual void sub_88();
    virtual void DisableImpl();
    virtual void ResetInventory(bool abLeveledOnly);
    virtual void sub_8B();
    virtual void sub_8C();
    virtual void sub_8D();
    virtual void sub_8E();
    virtual void sub_8F();
    virtual void sub_90();
    virtual void sub_91();
    virtual void sub_92();
    virtual void sub_93();
    virtual void sub_94();
    virtual void sub_95();
    virtual void sub_96();
    // The actual parent cell is the field below at offset 0x60.
    // Use GetParentCellEx() when the effective cell is needed.
    virtual struct TESObjectCELL* GetSaveParentCell() const;
    virtual void SetParentCell(struct TESObjectCELL* apParentCell);
    virtual bool VirtIsDead(bool abNotEssential); // TODO: Use this or papyrus IsDead?
    virtual void sub_9A();
    virtual void sub_9B();

    void SetRotation(float aX, float aY, float aZ) noexcept;
    void SetLeveledCreature(TESActorBase* apOriginalBase, TESActorBase* apTemplateA) noexcept;

    BSPointerHandle<TESObjectREFR> GetHandle() const noexcept;
    uint32_t GetCellId() const noexcept;
    TESWorldSpace* GetWorldSpace() const noexcept;
    ExtraContainerChanges::Data* GetContainerChanges() const noexcept;
    ExtraDataList* GetExtraDataList() noexcept;
    Lock* GetLock() const noexcept;
    TESContainer* GetContainer() const noexcept;
    int64_t GetItemCountInInventory(TESForm* apItem) const noexcept;
    TESObjectCELL* GetParentCellEx() const noexcept;

    void SaveAnimationVariables(AnimationVariables& aWriter) const noexcept;
    void LoadAnimationVariables(const AnimationVariables& aReader) const noexcept;
    uint32_t GetAnimationVariableInt(BSFixedString* apVariableName) noexcept;

    /** A weapon an actor keeps in hand while its inventory is set anew. */
    struct KeptWeapon
    {
        //! The entry of the new inventory that asks for it.
        const Inventory::Entry* pWanted;
        TESBoundObject* pItem;
        //! Its worn list among the actor's items.
        const ExtraDataList* pList;
    };

    /**
     * Empty this inventory, whatever it holds.
     * Not the game's RemoveAllItems: after each removal it goes back to an item's first list, and loops forever when a removal leaves that list in place.
     * Here every removal must take its list away or lower the item's count; a list or an item that does neither is left, logged, and the rest still go.
     * The changes are read again after each removal, as unequipping can merge or free an item's other lists.
     *
     * @param acKept The weapons that stay in hand; none by default.
     */
    void RemoveAllItems(const Vector<KeptWeapon>& acKept = {}) noexcept;

    /**
     * Take out of this inventory the items an entry names: its base, its brew and its extra data, as many as it counts.
     * A stack with extra data goes with the game's own list for it, so an enchanted or tempered item goes and its plain twin stays.
     * Each removal is checked by counting again, within a budget; the change reaches the server and the other games as any removal does.
     *
     * @param acEntry The items to take out; its count is how many.
     * @return How many were taken out; fewer than the entry counts when this inventory held fewer.
     */
    int32_t RemoveMatchingItems(const Inventory::Entry& acEntry) noexcept;

    /**
     * Remove copies from one stack of an item, counting only the copies that match the entry as taken.
     * A loose removal the game took from another stack (a worn, tempered or enchanted copy) is put back, so only the entry's own copies ever go.
     *
     * @param apItem The item.
     * @param acStack The stack to remove from.
     * @param aCount How many copies to remove.
     * @param acEntry The entry the copies must match.
     * @param aOutPutBack Set true when copies of another stack had to be put back, so another try may still find the entry's own.
     * @return How many matching copies went; 0 when none did.
     */
    int32_t RemoveFromStack(TESBoundObject* apItem, const MatchingStack& acStack, int32_t aCount, const Inventory::Entry& acEntry, bool& aOutPutBack) noexcept;

    /**
     * Put back copies of other stacks of an item that a removal took although they did not match the entry.
     * Stacks that merge with each other are one group, put back once by what the group lost.
     *
     * @param acBefore The inventory's stacks of the item before the removal.
     * @param acEntry The entry the removal was for.
     * @return True when anything was put back.
     */
    bool PutBackOtherStacks(const Inventory& acBefore, const Inventory::Entry& acEntry) noexcept;

    /**
     * Count how many copies of an entry's items this inventory holds, extra data included: a worn stack never counts for an unworn entry.
     *
     * @param acEntry The items looked for; its count is not compared.
     * @return How many it holds.
     */
    int64_t CountMatchingItems(const Inventory::Entry& acEntry) const noexcept;
    //! Gives each item at least the count its extra data lists hold, a list counting 0 or less a count of 1, so that removing them ends.
    void MatchCountsToExtraData() noexcept;
    //! The hands emptied on an actor since the last call, as (item, left hand).
    static Vector<std::pair<TESForm*, bool>> TakeEmptiedHands(uint32_t aFormId) noexcept;
    /**
     * Remove every item that is no quest item from this inventory.
     *
     * @param aCurrentInventory What this inventory holds; the count of each entry removed is made negative.
     * @param acKept The weapons that stay in hand; none by default.
     * @return The form ids of the quest items, which stay.
     */
    Vector<uint32_t> RemoveNonQuestItems(Inventory& aCurrentInventory, const Vector<KeptWeapon>& acKept = {}) noexcept;
    void Delete() const noexcept;
    void Disable() const noexcept;
    //! The game's own ObjectReference.SetMotionType.
    //! For a loose object, kMotionKeyframed holds it where it is put and kMotionDynamic hands it back to physics.
    static constexpr int32_t kMotionDynamic = 1;
    static constexpr int32_t kMotionKeyframed = 4;
    void SetMotionType(int32_t aMotionType) const noexcept;
    void MoveTo(TESObjectCELL* apCell, const NiPoint3& acPosition) const noexcept;
    //! Moves the reference and its 3D where they are, as the game moves actors every frame.
    //! MoveTo builds the 3D again instead, which shows as the object blinking when done several times a second.
    void SetPositionInPlace(const NiPoint3& acPosition) noexcept;
    void PayGold(int32_t aAmount) noexcept;
    void PayGoldToContainer(TESObjectREFR* pContainer, int32_t aAmount) noexcept;
    bool SendAnimationEvent(BSFixedString* apEventName) noexcept;
    /**
     * Find a part of this object's 3D by its name.
     *
     * @param acpName The part's name.
     * @return The part; null when there is none, or its 3D is not loaded.
     */
    [[nodiscard]] NiAVObject* FindPart(const char* acpName) noexcept;

    bool Activate(TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing) noexcept;

    bool PlayAnimationAndWait(BSFixedString* apAnimation, BSFixedString* apEventName) noexcept;
    bool PlayAnimation(BSFixedString* apEventName) noexcept;

    Lock* CreateLock() noexcept;
    void LockChange() noexcept;

    const float GetHeight() noexcept;
    void EnableImpl() noexcept;
    OpenState GetOpenState() noexcept;
    void SetOpen(bool aOpen) noexcept;
    bool IsActivationBlocked() noexcept;

    Inventory GetInventory() const noexcept;
    Inventory GetInventory(std::function<bool(TESForm&)> aFilter) const noexcept;
    Inventory GetArmor() const noexcept;
    Inventory GetWornArmor() const noexcept;

    bool IsItemInInventory(uint32_t aFormID) const noexcept;

    /**
     * Empty this inventory and fill it with another, what is worn in it equipped.
     *
     * @param acInventory The inventory to set.
     * @param aAsOwner Whether the actor is this game's own from now on: its worn items are equipped as the game equips them (AddOrRemoveItem), and a weapon it already holds stays in hand.
     */
    void SetInventory(const Inventory& acInventory, bool aAsOwner = false) noexcept;

    /**
     * Set this inventory as SetInventory does, but leave the quest items it holds.
     *
     * @param aCurrentInventory What this inventory holds; the count of each entry removed is made negative.
     * @param acSourceInventory The inventory to set.
     * @param aAsOwner Whether the actor is this game's own from now on, as for SetInventory.
     */
    void SetInventoryRetainingQuestItems(Inventory& aCurrentInventory, const Inventory& acSourceInventory, bool aAsOwner = false) noexcept;
    //! aPickedUp: the change came from its owner's pick-up of a reference in the world, which reached the copy already when replayed.
    //! aAsOwner: the actor is this game's own from now on: a worn item is added unworn and then equipped, a bow or a two-handed weapon in both hands.
    void AddOrRemoveItem(const Inventory::Entry& arEntry, bool aIsSettingInventory = false, bool aPickedUp = false, bool aAsOwner = false) noexcept;
    void UpdateItemList(TESForm* pUnkForm) noexcept;

    BSHandleRefObject handleRefObject;
    uintptr_t unk1C;
    IAnimationGraphManagerHolder animationGraphHolder;
    TESForm* baseForm; // 40 SE
    NiPoint3 rotation;
    NiPoint3 position;
    TESObjectCELL* parentCell;
    void* loadedState;
    ExtraDataList extraData;
    BSRecursiveLock refLock;
    uint16_t scale;
    uint16_t referenceFlags;
};

#ifndef SKYRIMVR
static_assert(sizeof(TESObjectREFR) == 0xA0);
#else
static_assert(sizeof(TESObjectREFR) == 0x98); // VR uses the SE layout
#endif
static_assert(offsetof(TESObjectREFR, parentCell) == 0x60);
static_assert(offsetof(TESObjectREFR, loadedState) == 0x68);
