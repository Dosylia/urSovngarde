#pragma once

#include "ExtraData.h"

/**
 * The objects whose use an object passes on to itself, as a gate its lever's (CommonLibVR-NG ExtraActivateRef, REF_ACTIVATE_DATA).
 */
struct ExtraActivateRef : BSExtraData
{
    inline static constexpr auto eExtraData = ExtraDataType::ActivateRef;

    struct Parent
    {
        uint32_t handle;
        float delay;
    };

    GameList<Parent> parents;
    uint8_t flags; // 1: it takes no use but theirs
};

static_assert(offsetof(ExtraActivateRef, parents) == 0x10);
static_assert(sizeof(ExtraActivateRef) == 0x28);
