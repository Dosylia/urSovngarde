#pragma once

struct NEW_REFR_DATA;
struct TESObjectCELL;
struct TESWorldSpace;
struct NiPoint3;
struct TESForm;
struct TESFaction;
struct Actor;
struct ImageSpaceModifierInstance;

struct GridCellArray
{
    virtual ~GridCellArray();

    virtual void UnloadAll();
    virtual void sub_02();
    virtual void SetCenter(int aX, int aY);
    virtual void ProcessDeltaChange(int aOffsetX, int aOffsetY);
    virtual void UnloadOffset(int aOffsetX, int aOffsetY);
    virtual void LoadOffset(int aOffsetX, int aOffsetY);
    virtual void MoveCell(int aFromX, int aFromY, int aToX, int aToY);
    virtual void SwapCells(int aFirstX, int aFirstY, int aSecondX, int aSecondY);

    uint32_t unk8;
    uint32_t unkC;
    uint32_t dimension;
    TESObjectCELL** arr;
};

static_assert(offsetof(GridCellArray, arr) == 0x18);

struct TES
{
    static TES* Get() noexcept;

    /**
     * Get the height of the land at a place outdoors, from the cell loaded there.
     *
     * @param acPosition The place, in game units; only its x and y count.
     * @param aHeight Receives the land's height there, in game units, when there is land.
     * @return False when there is no land loaded there: an interior, or a cell not loaded.
     */
    bool GetLandHeight(const NiPoint3& acPosition, float& aHeight) noexcept;

    uint8_t pad[0x78];
    GridCellArray* cells;

    uint8_t pad80[0xB0 - 0x80];
    int32_t centerGridX;
    int32_t centerGridY;
    int32_t currentGridX;
    int32_t currentGridY;
    TESObjectCELL* interiorCell;
    TESObjectCELL** interiorBuffer;
    TESObjectCELL** exteriorBuffer;
    uint8_t padD8[0x108 - 0xD8];
    GameValueList<NiPointer<ImageSpaceModifierInstance>> activeImageSpaceModifiers;
};

static_assert(offsetof(TES, cells) == 0x78);
static_assert(offsetof(TES, interiorCell) == 0xC0);
static_assert(offsetof(TES, exteriorBuffer) == 0xD0);
static_assert(offsetof(TES, activeImageSpaceModifiers) == 0x108);

struct ProcessLists
{
    static ProcessLists* Get() noexcept;

    uint8_t pad00[0x8];

    bool bProcessHigh;
    bool bProcessLow;
    bool bProcessMHigh;
    bool bProcessMLow;
    bool bProcessSchedule;
    uint8_t padD[0x3];
    int32_t numberHighActors;
    uint8_t pad14[0x30 - 0x14];
    GameArray<uint32_t> highActorHandleArray;
    GameArray<uint32_t> lowActorHandleArray;
    GameArray<uint32_t> middleHighActorHandleArray;
    GameArray<uint32_t> middleLowActorHandleArray;
    GameArray<uint32_t>* actorBuckets[4];
};

static_assert(offsetof(ProcessLists, highActorHandleArray) == 0x30);
static_assert(offsetof(ProcessLists, actorBuckets) == 0x90);

struct Mod
{
    uint8_t pad0[0x58];
    char filename[104];
    uint8_t pad60[0x438 - 0xC0];
    uint32_t flags;
    uint8_t pad43C[0x478 - 0x43C];
    uint8_t standardId;
    uint8_t padStandardId;
    uint16_t liteId;

    [[nodiscard]] bool IsLoaded() const noexcept { return standardId != 0xFF; }

    [[nodiscard]] bool IsLite() const noexcept { return ((flags >> 9) & 1) != 0; }

    [[nodiscard]] uint16_t GetId() const noexcept { return IsLite() ? liteId : standardId; }

    [[nodiscard]] uint32_t GetFormId(uint32_t aBaseId) const noexcept;
};

static_assert(offsetof(Mod, filename) == 0x58);
static_assert(offsetof(Mod, standardId) == 0x478);
static_assert(offsetof(Mod, liteId) == 0x47A);

struct ModManager
{
    static ModManager* Get() noexcept;

    uint32_t Spawn(NiPoint3& aPosition, NiPoint3& aRotation, TESObjectCELL* apParentCell, TESWorldSpace* apWorldSpace, Actor* apCharacter) noexcept;
    Mod* GetByName(const char* acpName) const noexcept;
    TESObjectCELL* GetCellFromCoordinates(int32_t aX, int32_t aY, TESWorldSpace* aWorldSpace, bool aSpawnCell) noexcept;

    // Form arrays start at 0x10 and are indexed by FormType, 0x18 bytes each.
    uint8_t pad0[0x118];
    GameArray<TESFaction*> factions;
    uint8_t pad130[0x748 - 0x130];
    GameArray<TESQuest*> quests;
    uint8_t pad760[0xD60 - 0x760];
    GameList<Mod> mods;
};

static_assert(offsetof(ModManager, factions) == 0x118);
static_assert(offsetof(ModManager, quests) == 0x748);
static_assert(offsetof(ModManager, mods) == 0xD60);

struct Setting
{
    /**
     * Get the value of a bool setting, which the game keeps in the first byte of its data.
     *
     * @return The value.
     */
    [[nodiscard]] bool AsBool() const noexcept { return (data & 0xFF) != 0; }

    void* unk0;
    uint64_t data;
    const char* name;
};

struct INISettingCollection
{
    static INISettingCollection* Get() noexcept;
    /**
     * Get the settings of SkyrimPrefs.ini: the game's INIPrefSettingCollection, which derives from INISettingCollection and keeps its layout.
     *
     * @return The collection, or null before the game made it.
     */
    static INISettingCollection* GetPrefs() noexcept;

    struct Entry
    {
        Setting* setting;
        Entry* next;
    };

    /**
     * Find a setting by its name, such as "bLeftHandedMode:VRInput", ignoring case.
     *
     * @param acpName The setting's name and section, joined by a colon.
     * @return The setting, or null when the collection has none of that name.
     */
    Setting* GetSetting(const char* acpName) noexcept;

    uint8_t unk0[0x118];
    Entry head;
};
