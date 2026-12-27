#pragma once

#include <Components/BaseFormComponent.h>

/** The gold value part of a base form: weapons, armor, books, misc items, soul gems, keys. */
struct TESValueForm : BaseFormComponent
{
    virtual ~TESValueForm();

    int32_t value; // the value of one
};
