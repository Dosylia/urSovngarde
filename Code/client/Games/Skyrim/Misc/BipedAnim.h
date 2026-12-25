#pragma once

#include <cstddef>
#include <cstdint>

struct TESForm;

/**
 * What an actor's body shows, slot by slot: the piece that goes there and the model that is really attached.
 * A piece can be worn with no model on the body, and the actor then stands there naked; the worn flags say nothing of it.
 */
struct BipedAnim
{
    /** One slot of the body. */
    struct Part
    {
        TESForm* pItem;        // the armour, the race's bare skin where nothing is worn, or a weapon
        void* pAddon;
        void* pModel;
        void* pSkinTexture;
        void* pShown3D;        // the model attached; null while it loads, or when it never came
        uint8_t unk28[0x50];
    };

    //! The body's slots, in the order of the armour slot bits (slot 30 of the game's editor first).
    static constexpr size_t kBodyPartCount = 32;
    //! With the slots weapons are put in after them.
    static constexpr size_t kPartCount = 42;

    uint32_t uiRefCount;
    uint32_t pad4;
    void* pRoot;
    Part Parts[kPartCount];
};

static_assert(sizeof(BipedAnim::Part) == 0x78);
static_assert(offsetof(BipedAnim::Part, pShown3D) == 0x20);
static_assert(offsetof(BipedAnim, Parts) == 0x10);
