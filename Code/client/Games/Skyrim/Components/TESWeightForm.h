#pragma once

#include <Components/BaseFormComponent.h>

/** The weight part of a base form: every carried item. */
struct TESWeightForm : BaseFormComponent
{
    virtual ~TESWeightForm();

    float weight; // the weight of one
};
