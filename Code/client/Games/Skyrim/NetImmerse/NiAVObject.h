#pragma once

#include <NetImmerse/NiObjectNET.h>

struct BSFixedString;

struct NiAVObject : NiObjectNET
{
    virtual ~NiAVObject();

    virtual void sub_26();
    virtual void sub_27();
    virtual void sub_28();
    virtual void sub_29();
    virtual NiAVObject* GetByName(BSFixedString& aName);

    /**
     * Find the part of this name in the 3D below this node, this node included, as the game looks a part up.
     *
     * @param acName The part's name.
     * @return The part; null when there is none.
     */
    [[nodiscard]] NiAVObject* FindByName(const BSFixedString& acName) noexcept;

    uint8_t pad30[0x110 - 0x30];
};

static_assert(sizeof(NiAVObject) == 0x110);
