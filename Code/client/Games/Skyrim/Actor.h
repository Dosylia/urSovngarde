#pragma once

#include <Games/Events.h>
#include <TESObjectREFR.h>

#include <Magic/MagicTarget.h>
#include <Forms/TESActorBase.h>
#include <Misc/ActorState.h>
#include <Misc/IPostAnimationChannelUpdateFunctor.h>
#include <Forms/MagicItem.h>
#include <Magic/ActorMagicCaster.h>

#include <Structs/Inventory.h>
#include <Structs/Factions.h>
#include <Structs/ActorValues.h>

struct TESNPC;
struct TESRace;
struct ExActor;
struct ExPlayerCharacter;
struct ActorExtension;
struct AIProcess;
struct CombatController;
struct TESIdleForm;

struct Actor : TESObjectREFR
{
    static constexpr FormType Type = FormType::Character;

    // Allocs and calls constructor
    static GamePtr<Actor> New() noexcept;
    // Places a brand new actor in the world
    static GamePtr<Actor> Create(TESNPC* apBaseForm) noexcept;
    static GamePtr<Actor> Spawn(uint32_t aBaseFormId) noexcept;

    virtual void sub_9C();
    virtual void sub_9D();
    virtual void sub_9E();
    virtual void sub_9F();
    virtual void sub_A0();
    virtual void UnequipObject(void* apUnk1, TESBoundObject* apObject, int32_t aUnk2, void* aUnk3);
    virtual void sub_A2();
    virtual void sub_A3();
    virtual void sub_A4();
    virtual void sub_A5();
#ifdef SKYRIMVR
    // Second VR-only virtual (the first is in TESObjectREFR): every Actor virtual from here on is two slots higher on VR.
    // It sits right before DrawWeaponMagicHands (VR slot 0xA8, CommonLibVR-NG), so SetWeaponDrawn() lands on the right slot.
    virtual void VR_Unk_A7();
#endif
    virtual void SetWeaponDrawn(bool aDraw);
    virtual void sub_A7();
    virtual void sub_A8();
    virtual void SetPosition(const NiPoint3& acPoint, bool aUpdateCharController = true);
    virtual void sub_AA();
    virtual void Resurrect(bool aResetInventory);
    virtual void sub_AC();
    virtual void sub_AD();
    virtual void sub_AE();
    virtual void sub_AF();
    virtual void sub_B0();
    virtual void sub_B1();
    virtual void sub_B2();
    virtual void sub_B3();
    virtual void sub_B4();
    virtual void sub_B5();
    virtual void sub_B6();
    virtual void sub_B7();
    virtual void sub_B8();
    virtual void sub_B9();
    virtual void sub_BA();
    virtual void PayFine(TESFaction* apFaction, bool aGoToJail, bool aRemoveStolenItems);
    virtual void sub_BC();
    virtual void sub_BD();
    virtual void sub_BE();
    virtual void sub_BF();
    virtual void sub_C0();
    virtual void sub_C1();
    virtual void sub_C2();
    virtual void SetRefraction(bool aEnable, float aRefraction);
    virtual void sub_C4();
    virtual void sub_C5();
    virtual void sub_C6();
    virtual void sub_C7();
    virtual void sub_C8();
    virtual void sub_C9();
    virtual void sub_CA();
    virtual void sub_CB();
    virtual void sub_CC();
    virtual void AttachArrow();
    virtual void sub_CE();
    virtual void sub_CF();
    virtual void sub_D0();
    virtual void sub_D1();
    virtual bool sub_D2() const;
    virtual void sub_D3();
    virtual void sub_D4();
    virtual void sub_D5();
    virtual void sub_D6();
    virtual void sub_D7();
    virtual void sub_D8();
    virtual void sub_D9();
    virtual void sub_DA();
    virtual void sub_DB();
    virtual void sub_DC();
    virtual void sub_DD();
    virtual void sub_DE();
    virtual void PutCreatedPackage(struct TESPackage*, bool = false, bool = true, bool = true); // 14069BBF0
    virtual void UpdateAlpha();
    virtual void sub_E1();
    virtual void sub_E2();
    virtual void sub_E3();
    virtual void sub_E4();
    virtual void sub_E5();
    virtual void sub_E6();
    virtual void sub_E7();
    virtual void sub_E8();
    virtual void sub_E9();
    virtual void sub_EA();
    virtual void sub_EB();
    virtual void sub_EC();
    virtual void sub_ED();
    virtual void sub_EE();
    virtual void sub_EF();
    // these 4 are not virtual funcs in fallout 4
    virtual bool MoveToHigh();
    virtual bool MoveToLow();
    virtual bool MoveToMiddleLow();
    virtual bool MoveToMiddleHigh();
    virtual bool sub_F4();
    virtual void sub_F5();
    virtual void sub_F6();
    virtual void sub_F7();
    virtual void sub_F8();
    virtual void sub_F9();
    virtual void sub_FA();
    virtual void sub_FB();
    virtual void sub_FC();
    virtual void sub_FD();
    virtual void sub_FE();
    virtual void sub_FF();
    virtual void sub_100();
    virtual void sub_101();
    virtual void sub_102();
    virtual void sub_103();
    virtual void sub_104();
    virtual void sub_105();
    virtual void sub_106();
    virtual void sub_107();
    virtual void sub_108();
    virtual void InitializeMovementControllerNPC();
    virtual void sub_10A();
    virtual void sub_10B();
    virtual void sub_10C();
    virtual void sub_10D();
    virtual void KillImpl(Actor* apAttacker, float aDamage, bool aSendEvent, bool aRagdollInstant);
    virtual void DrinkPotion(TESBoundObject* apItem, ExtraDataList* apExtraDataList); // 90% sure about this
    virtual void sub_110();
    virtual void sub_111();
    virtual void sub_112();
    virtual void sub_113();
    virtual void sub_114();
    virtual bool sub_115();
    virtual bool sub_116();
    virtual void sub_117();
    virtual void sub_118();
    virtual void sub_119();
    virtual void sub_11A();
    virtual void sub_11B();
    virtual void sub_11C();
    virtual void sub_11D();
    virtual void sub_11E();
    virtual void sub_11F();
    virtual void sub_120();
    virtual void sub_121();
    virtual void sub_122();
    virtual void sub_123();
    virtual void sub_124();
    virtual void sub_125();
    virtual void sub_126();
    virtual void sub_127();

    // Real functions
    void DualCastSpell(TESObjectREFR* apDesiredTarget) noexcept;
    void InterruptCast(bool abRefund) noexcept;

    // Casting
    ActorExtension* GetExtension() noexcept;
    ExActor* AsExActor() noexcept;
    ExPlayerCharacter* AsExPlayerCharacter() noexcept;

    // Getters
    float GetSpeed() noexcept;
    TESForm* GetEquippedWeapon(uint32_t aSlotId) const noexcept;
    TESForm* GetEquippedAmmo() const noexcept;
    Actor* GetCommandingActor() const noexcept;
    // in reality this is a BGSLocation
    TESForm* GetCurrentLocation();
    float GetActorValue(uint32_t aId) const noexcept;
    float GetActorPermanentValue(uint32_t aId) const noexcept;
    Inventory GetActorInventory() const noexcept;
    MagicEquipment GetMagicEquipment() const noexcept;
    Inventory GetEquipment() const noexcept;
    int32_t GetGoldAmount() const noexcept;
    // Returns the engine-recorded static leveled pick, or nullptr if unavailable.
    // Changing baseForm directly does not update this record.
    TESNPC* GetLeveledPick() const noexcept;
    uint16_t GetLevel() const noexcept;
    Factions GetFactions() const noexcept;
    ActorValues GetEssentialActorValues() const noexcept;
    /**
     * Check whether this actor is dead, or dies at the start of the next frame from a kill asked for here (IsAboutToDie).
     *
     * @return True for both, so code that runs after Kill in the same update finds it dead.
     */
    [[nodiscard]] bool IsDead() const noexcept;
    [[nodiscard]] bool IsDragon() const noexcept;
    //! Whether a race is a person's, which all share the human skeletons and animation graph.
    [[nodiscard]] static bool IsPersonRace(const TESRace* apRace) noexcept;
    /**
     * Tell whether a race is a vampire's: the game's vampire races carry the Vampire keyword.
     *
     * @param apRace The race; may be null.
     * @return True for a vampire race; false for any other or none.
     */
    [[nodiscard]] static bool IsVampireRace(const TESRace* apRace) noexcept;
    //! Whether a save writes a reference hidden with a stand-in as enabled; without it, nothing of a player's follower is hidden.
    [[nodiscard]] static bool IsSaveGuarded() noexcept;
    //! Whether the game's equip code can run on this actor: an AI process with its middle-high data, as actors loaded here have.
    [[nodiscard]] bool HasLoadedProcess() const noexcept;
    /**
     * Get the high process data: what the game keeps only for an actor near the player, such as its line, voice and lip file.
     *
     * @return The data's first byte, for the offsets callers read; null for an actor without it.
     */
    [[nodiscard]] const uint8_t* GetHighProcessData() const noexcept;
    [[nodiscard]] bool IsWearingBodyPiece() const noexcept;
    [[nodiscard]] bool ShouldWearBodyPiece() const noexcept;
    [[nodiscard]] bool IsPlayerSummon() const noexcept;
    [[nodiscard]] bool IsInCombat() const noexcept;
    [[nodiscard]] Actor* GetCombatTarget() const noexcept;
    [[nodiscard]] bool HasPerk(uint32_t aPerkFormId) const noexcept;
    [[nodiscard]] uint8_t GetPerkRank(uint32_t aPerkFormId) const noexcept;
    //! The race a Vampire Lord wears (Dawnguard's DLC1VampireBeastRace).
    static constexpr uint32_t cVampireLordRaceId = 0x200283A;
    //! The race a werewolf wears (Skyrim.esm's WerewolfBeastRace).
    static constexpr uint32_t cWerewolfRaceId = 0xCDD84;
    /**
     * Tell whether a race is one of beast form: a werewolf's or a Vampire Lord's.
     *
     * @param aRaceId The race's form id.
     * @return True for those two races.
     */
    [[nodiscard]] static constexpr bool IsBeastRace(const uint32_t aRaceId) noexcept { return aRaceId == cVampireLordRaceId || aRaceId == cWerewolfRaceId; }
    [[nodiscard]] bool IsVampireLord() const noexcept;
    /**
     * Tell whether this actor is a werewolf now, in beast form.
     *
     * @return True while it wears the werewolf race.
     */
    [[nodiscard]] bool IsWerewolf() const noexcept;

    // Setters
    void SetSpeed(float aSpeed) noexcept;
    void SetLevelMod(uint32_t aLevel) noexcept;
    void SetActorValue(uint32_t aId, float aValue) noexcept;
    void ForceActorValue(ActorValueOwner::ForceMode aMode, uint32_t aId, float aValue) noexcept;
    void SetActorValues(const ActorValues& acActorValues) noexcept;
    void SetCommandingActor(BSPointerHandle<TESObjectREFR> aCommandingActor) noexcept;
    void SetFactions(const Factions& acFactions) noexcept;
    void SetFactionRank(const TESFaction* apFaction, int8_t aRank) noexcept;
    void ForcePosition(const NiPoint3& acPosition) noexcept;
    /**
     * Draw or sheathe this actor's weapon with its animation, even on a copy whose actions come from its owner.
     * A draw asked during a sheathe that was only asked for keeps the weapon drawn, with no animation.
     *
     * @param aDraw True to draw, false to sheathe.
     */
    void SetWeaponDrawnEx(bool aDraw) noexcept;
    void SetPackage(TESPackage* apPackage) noexcept;
    /**
     * Give this actor the items of an inventory, worn ones worn, and its spells in hand; an NPC keeps its quest items as well.
     * The items are left alone when the actor already has exactly these.
     * An NPC's worn items are equipped as the game equips them, a weapon in hand that stays is left there, and the game equips nothing of its own meanwhile.
     * A player's copy gets its worn items marked worn, and its hands from InventoryService::ApplyHandEquipment.
     *
     * @param acInventory The items to have.
     */
    void SetActorInventory(const Inventory& acInventory) noexcept;
    void SetMagicEquipment(const MagicEquipment& acEquipment) noexcept;
    void SetEssentialEx(bool aSet) noexcept;
    void SetNoBleedoutRecovery(bool aSet) noexcept;
    void SetPlayerRespawnMode(bool aSet = true) noexcept;
    void SetPlayerTeammate(bool aSet) noexcept;

    // Actions
    void UnEquipAll() noexcept;
    void RemoveFromAllFactions() noexcept;
    void QueueUpdate() noexcept;
    bool InitiateMountPackage(Actor* apMount) noexcept;
    void GenerateMagicCasters() noexcept;
    void DispelAllSpells(bool aNow = false) noexcept;
    /**
     * Have this actor die; never a player.
     * On VR it dies at the start of the next frame, on the main thread (FrameStartKills); IsDead already says so.
     *
     * @param apKiller Its killer, or null; a protected NPC this game owns dies only with this game's player as the killer.
     */
    void Kill(Actor* apKiller = nullptr) noexcept;
    /**
     * Kill this actor here and now; on VR only for the main thread (Kill).
     *
     * @param apKiller Its killer, or null.
     * @param aOnOwnersWord Whether it dies as a copy: even when protected or essential, since its owner's game decided.
     */
    void KillNow(Actor* apKiller, bool aOnOwnersWord) noexcept;
    /**
     * Check whether a kill asked for here (Kill) is still to be carried out, at the start of the next frame.
     *
     * @return True until the game has killed it, or the kill is called off.
     */
    bool IsAboutToDie() const noexcept;
    /**
     * Check whether Kill is killing this copy now, on this thread, as its owner's game said it died.
     *
     * @return True inside that call; always false on flat, which does not mark it.
     */
    [[nodiscard]] bool IsDyingOnOwnersWord() const noexcept;
    /**
     * Bring a dead actor back to life where it lies, with its inventory and its 3D kept.
     * The game's own Resurrect is called with its 3D attached, on flat and VR alike.
     * No Reset follows: it unloads the actor, and a copy unloaded that way is removed, announced again and comes back dead, over and over.
     * A body a spell is raising (IsBeingRaised) is left to its spell: the game's Resurrect ends every spell on the body, and a raise that ends turns it to ash.
     * Such a body only gets the health a revival would give, if it has none: a copy's health follows its owner's only as that changes.
     * A copy resurrected here is then watched until its revival lasts (ActorValueService::WatchCopyRevival).
     */
    void Respawn() noexcept;
    void PickUpObject(TESObjectREFR* apObject, int32_t aCount, bool aUnk1, float aUnk2) noexcept;
    void DropObject(TESBoundObject* apObject, ExtraDataList* apExtraData, int32_t aCount, NiPoint3* apLocation, NiPoint3* apRotation) noexcept;
    void DropOrPickUpObject(const Inventory::Entry& arEntry, NiPoint3* apPoint, NiPoint3* apRotate) noexcept;
    // Returns what the game's speak function returns.
    //! apSoundHandle receives the game's BSSoundHandle, three words. Its first, the sound id, stays -1 when no sound started.
    float SpeakSound(const char* pFile, uint32_t* apSoundHandle = nullptr);
    void StartCombatEx(Actor* apTarget) noexcept;
    void SetCombatTargetEx(Actor* apTarget) noexcept;
    void StartCombat(Actor* apTarget) noexcept;
    void StopCombat() noexcept;
    // The game's own answer, as its friendly-hit rule asks it.
    bool IsHostileToActor(Actor* apActor) noexcept;
    bool PlayIdle(TESIdleForm* apIdle) noexcept;
    void FixVampireLordModel() noexcept;
    bool RemoveSpell(MagicItem* apSpell) noexcept;
    /**
     * Tell whether this actor knows a spell, power, ability or disease, as the game's own HasSpell answers.
     *
     * @param apSpell The spell form; may be null.
     * @return True when the actor has it; false when not, for null, or when the game's function is missing.
     */
    bool HasSpell(TESForm* apSpell) const noexcept;
    /**
     * Give this actor a spell, power, ability or disease the way scripts do, with the game's own notice to the player.
     *
     * @param apSpell The spell form; may be null.
     * @return True when the game added it; false when not, for null, or when the game's function is missing.
     */
    bool AddSpell(TESForm* apSpell) noexcept;

    enum ActorFlags
    {
        IS_A_MOUNT = 1 << 1,
        IS_COMMANDED_ACTOR = 1 << 16,
        IS_ESSENTIAL = 1 << 18,
        IS_PROTECTED = 1 << 19,
    };

    // flags1
    enum ActorFlags1
    {
        HAS_SCENE_DATA = 1 << 3,
    };

    bool IsMount() const noexcept { return flags2 & ActorFlags::IS_A_MOUNT; }

    bool IsEssential() const noexcept { return flags2 & ActorFlags::IS_ESSENTIAL; }
    void SetEssential(bool aSetEssential) noexcept
    {
        if (aSetEssential)
            flags2 |= ActorFlags::IS_ESSENTIAL;
        else
            flags2 &= ~ActorFlags::IS_ESSENTIAL;
    }

    //! Protected by its base or a quest: only this game's player can kill it, others put it down.
    //! The game sets it again from the base and the quests before each kill.
    bool IsProtected() const noexcept { return flags2 & ActorFlags::IS_PROTECTED; }
    bool IsCommandedActor() const noexcept { return flags2 & ActorFlags::IS_COMMANDED_ACTOR; }
    /**
     * Whether a spell is raising this body: dead, and already commanded by the one who raised it.
     * The game counts a raised body dead for its first moments.
     * A raise starts only in the game that runs the body (MagicTarget::IsRaiseOnCopy), so a copy is being raised only when this game ran it as the raise began.
     * A copy of another player's summon is commanded by this game's own mark (ActorExtension::CommandedAsSummonCopy), which says nothing of a raise.
     *
     * @return True while the body is dead and commanded by a spell.
     */
    [[nodiscard]] bool IsBeingRaised() const noexcept;
    //! This game's player's follower (Actor::boolBits kPlayerTeammate, bit 26; flags1 is boolBits).
    bool IsPlayerTeammate() const noexcept { return (flags1 & (1u << 26)) != 0; }
    //! This player's follower: a teammate in the game's CurrentFollowerFaction, which is what the game's and the frameworks' follower quests give her.
    //! Quest scripts set the teammate flag alone on story NPCs, who are not hidden from another player whose quest may need them.
    [[nodiscard]] bool IsPlayerFollower() const noexcept;

public:
    enum ChangeFlags : uint32_t
    {
        CHANGE_ACTOR_LIFESTATE = 1 << 10,
        CHANGE_ACTOR_EXTRA_PACKAGE_DATA = 1 << 11,
        CHANGE_ACTOR_EXTRA_MERCHANT_CONTAINER = 1 << 12,
        CHANGE_ACTOR_EXTRA_DISMEMBERED_LIMBS = 1 << 17,
        CHANGE_ACTOR_LEVELED_ACTOR = 1 << 18,
        CHANGE_ACTOR_DISPOSITION_MODIFIERS = 1 << 19,
        CHANGE_ACTOR_TEMP_MODIFIERS = 1 << 20,
        CHANGE_ACTOR_DAMAGE_MODIFIERS = 1 << 21,
        CHANGE_ACTOR_OVERRIDE_MODIFIERS = 1 << 22,
        CHANGE_ACTOR_PERMANENT_MODIFIERS = 1 << 23,
    };

    struct ActorValueModifiers
    {
        float permanentModifier;
        float temporaryModifier;
        float damageModifier;
    };

    struct SpellItemEntry
    {
        SpellItem* pItem;
        float unk8;
        SpellItemEntry* pNext;
    };

    MagicTarget magicTarget;
    ActorValueOwner actorValueOwner;
    ActorState actorState;
    BSTEventSink<void*> tdEvent;
    BSTEventSink<void*> cmfEvent;
    IPostAnimationChannelUpdateFunctor unk78;
    uint32_t flags1;
    float headTrackingUpdateDelay;
    uint32_t unk84;
    AIProcess* currentProcess;
    uint32_t dialogueHandle;
    uint32_t combatHandle;
    uint32_t killerHandle;
    uint32_t unk98;
    float fVoiceTimer;
    uint32_t unkA0;
    uint32_t unkA4;
    int32_t iThiefCrimeStamp;
    int32_t iActionValue;
    float fTimerOnAction;
    uint32_t unkB4[5];
    void* pad138[2];
    struct IMovementDrivenControl* movementDrivenControl; // MovementControllerNPC
    uint32_t unk0D4;
    CombatController* pCombatController;
    void* unkDC;
    uint32_t unkE0;
    uint32_t unkE4;
    uint32_t unkE8;
    uint32_t unkEC;
    uint32_t unk178;               // F0
    uint32_t unk17C;               // F4
    SpellItemEntry* spellItemHead; // F8
    BSTSmallArray<TESForm*> addedSpells;
    ActorMagicCaster* casters[4];
    MagicItem* magicItems[4];
    TESForm* equippedShout;
    uint32_t someRefrHandle;
    TESRace* race;
    float weight; // set to -1.0 by extra container changes data ctor, asuming it's the weight
    uint32_t flags2;
    void* unk200[4];
    struct BGSDialogueBranch* dialogueBranch;
    ActorValueModifiers healthModifiers;
    ActorValueModifiers staminaModifiers;
    ActorValueModifiers magickaModifiers;
    ActorValueModifiers voiceModifiers;
    float fLastUpdate;
    uint32_t iLastSeenTime;
    void* actorWeightData;
    float fArmorRating;
    float fArmorBaseFactorSum;
    uint8_t unk194;
    uint8_t unk195;
    uint8_t unk196;
    uint8_t flag197;

    uint8_t pad198[8];
    BSRecursiveLock actorLock;
    uint8_t padActorEnd[0x2B0 - 0x284];

    // void Save_Reversed(uint32_t aChangeFlags, Buffer::Writer& aWriter);
};

#ifndef SKYRIMVR
static_assert(offsetof(Actor, currentProcess) == 0xF8);
static_assert(offsetof(Actor, flags1) == 0xE8);
static_assert(offsetof(Actor, actorValueOwner) == 0xB8);
static_assert(offsetof(Actor, actorState) == 0xC0);
static_assert(offsetof(Actor, flags2) == 0x204);
static_assert(offsetof(Actor, unk194) == 0x278);
static_assert(offsetof(Actor, fVoiceTimer) == 0x110);
static_assert(offsetof(Actor, unk84) == 0xF0);
static_assert(offsetof(Actor, unk17C) == 0x184);
static_assert(offsetof(Actor, pCombatController) == 0x160);
static_assert(offsetof(Actor, magicItems) == 0x1C8);
static_assert(offsetof(Actor, equippedShout) == 0x1E8);
static_assert(offsetof(Actor, actorLock) == 0x284);
static_assert(sizeof(Actor) == 0x2B8);
#else
// VR uses the SE layout.
static_assert(offsetof(Actor, currentProcess) == 0xF0);
static_assert(offsetof(Actor, flags1) == 0xE0);
static_assert(offsetof(Actor, actorValueOwner) == 0xB0);
static_assert(offsetof(Actor, actorState) == 0xB8);
static_assert(offsetof(Actor, flags2) == 0x1FC);
static_assert(offsetof(Actor, unk194) == 0x270);
static_assert(offsetof(Actor, fVoiceTimer) == 0x108);
static_assert(offsetof(Actor, unk84) == 0xE8);
static_assert(offsetof(Actor, unk17C) == 0x17C);
static_assert(offsetof(Actor, pCombatController) == 0x158);
static_assert(offsetof(Actor, magicItems) == 0x1C0);
static_assert(offsetof(Actor, equippedShout) == 0x1E0);
static_assert(offsetof(Actor, actorLock) == 0x27C);
static_assert(sizeof(Actor) == 0x2B0);
#endif
static_assert(sizeof(Actor::SpellItemEntry) == 0x18);
