#pragma once

#include "ExtraData.h"
#include <Games/Primitives.h>

struct TESQuest;

//! A quest alias as the quest's record defines it (BGSBaseAlias): only the fields read here.
struct QuestAliasDefinition
{
    //! How the quest fills the alias as it starts.
    enum FillType : uint16_t
    {
        kConditions = 0,
        kForced = 1,
        kFromAlias = 2,
        kFromEvent = 3,
        kCreated = 4,
        kFromExternal = 5,
        kUniqueActor = 6,
    };

    virtual ~QuestAliasDefinition();

    void* pName;
    TESQuest* pOwningQuest;
    uint32_t aliasId;
    uint32_t flags;
    uint16_t fillType;
};

static_assert(offsetof(QuestAliasDefinition, pOwningQuest) == 0x10);
static_assert(offsetof(QuestAliasDefinition, aliasId) == 0x18);
static_assert(offsetof(QuestAliasDefinition, fillType) == 0x20);

//! One quest alias that holds the reference (BGSRefAliasInstanceData).
struct QuestAliasInstance
{
    TESQuest* pQuest;
    const QuestAliasDefinition* pAlias;
    void* pInstancedPackages;
};

//! The quest aliases a reference is held by.
struct ExtraAliasInstanceArray : BSExtraData
{
    inline static constexpr auto eExtraData = ExtraDataType::AliasInstanceArray;

    virtual ~ExtraAliasInstanceArray();

    GameArray<QuestAliasInstance*> aliases;
    //! Taken by the game's scripts as they fill or clear an alias (ForceRefTo, Clear).
    mutable BSReadWriteLock lock;
};

static_assert(offsetof(ExtraAliasInstanceArray, aliases) == 0x10);
static_assert(offsetof(ExtraAliasInstanceArray, lock) == 0x28);
