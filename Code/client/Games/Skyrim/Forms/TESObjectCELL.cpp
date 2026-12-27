#include <Forms/TESObjectCELL.h>
#include <TESObjectREFR.h>

/**
 * List the references of the cell whose base form is of one of some types.
 *
 * @param aFormTypes The types.
 * @return The references.
 */
Vector<TESObjectREFR*> TESObjectCELL::GetRefsByFormTypes(const Vector<FormType>& aFormTypes) const noexcept
{
    Vector<TESObjectREFR*> references{};

    for (TESObjectREFR* pRef : GetRefs())
    {
        for (FormType formType : aFormTypes)
        {
            if (pRef->baseForm->formType == formType)
                references.push_back(pRef);
        }
    }

    return references;
}

/**
 * List every reference of the cell that has its base form.
 *
 * @return The references.
 */
Vector<TESObjectREFR*> TESObjectCELL::GetRefs() const noexcept
{
    Vector<TESObjectREFR*> references{};

    if (!refData.refArray)
        return references;

    for (uint32_t i = 0; i < refData.capacity; i++)
    {
        TESObjectREFR* pRef = refData.refArray[i].Get();
        // A reference being made or deleted can have no base yet.
        if (pRef && pRef->baseForm)
            references.push_back(pRef);
    }

    return references;
}

void TESObjectCELL::GetCOCPlacementInfo(NiPoint3* aOutPos, NiPoint3* aOutRot, bool aAllowCellLoad) noexcept
{
    TP_THIS_FUNCTION(TGetCOCPlacementInfo, void, TESObjectCELL, NiPoint3*, NiPoint3*, bool);
    POINTER_SKYRIMSE(TGetCOCPlacementInfo, s_getCOCPlacementInfo, 19075, 19075);
    TiltedPhoques::ThisCall(s_getCOCPlacementInfo, this, aOutPos, aOutRot, aAllowCellLoad);
}
