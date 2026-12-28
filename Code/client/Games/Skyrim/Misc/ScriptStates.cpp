#include <TiltedOnlinePCH.h>

#include <Misc/BSScript.h>
#include <Misc/GameVM.h>
#include <Misc/ScriptStates.h>
#include <TESObjectREFR.h>

namespace
{
// The script engine's type number of a placed object: its form type, REFR.
constexpr uint32_t kReferenceType = 61;

/**
 * Hands each script's name and state on to a function.
 */
struct StateReader final : BSScript::IScriptVisitor
{
    explicit StateReader(const std::function<void(std::string_view, std::string_view)>& acVisitor)
        : Visitor(acVisitor)
    {
    }

    uint32_t Visit(BSScript::Object* apScript, bool) override
    {
        const char* pName = apScript && apScript->pType ? apScript->pType->name.AsAscii() : nullptr;
        const char* pState = apScript ? apScript->currentState.AsAscii() : nullptr;
        Visitor(pName ? pName : "", pState ? pState : "");
        return kContinue;
    }

    const std::function<void(std::string_view, std::string_view)>& Visitor;
};

/**
 * Puts each script that is in one state into another.
 */
struct StateChanger final : BSScript::IScriptVisitor
{
    StateChanger(const char* acpFrom, const char* acpTo)
        : pFrom(acpFrom)
        , pTo(acpTo)
    {
    }

    uint32_t Visit(BSScript::Object* apScript, bool) override
    {
        const char* pState = apScript ? apScript->currentState.AsAscii() : nullptr;
        if (pState && _stricmp(pState, pFrom) == 0)
            apScript->currentState.Set(pTo);
        return kContinue;
    }

    const char* pFrom;
    const char* pTo;
};

/**
 * The values of a call to a function that takes none.
 */
struct NoArguments final : BSScript::IFunctionArguments
{
    bool Prepare(Statement*) noexcept override { return true; }
};
} // namespace

namespace ScriptStates
{
/**
 * Go through the state of each script on an object.
 *
 * @param apObject The object; its cell must be loaded.
 * @param acVisitor Called with each script's name and its state, empty for a script in none.
 */
void ForEach(const TESObjectREFR* apObject, const std::function<void(std::string_view, std::string_view)>& acVisitor) noexcept
{
    auto* pPolicy = BSScript::IObjectHandlePolicy::Get();
    if (!apObject || !pPolicy)
        return;
    StateReader reader(acVisitor);
    GameVM::Get()->virtualMachine->ForEachBoundObject(pPolicy->GetHandleForObject(kReferenceType, apObject), &reader);
}

/**
 * Have the scripts on an object run one of their own functions, one that takes nothing; a script without it does nothing.
 *
 * @param apObject The object; its cell must be loaded.
 * @param acpFunction The function's name.
 */
void Run(const TESObjectREFR* apObject, const char* acpFunction) noexcept
{
    auto* pPolicy = BSScript::IObjectHandlePolicy::Get();
    if (!apObject || !pPolicy)
        return;
    NoArguments nothing;
    GameVM::Get()->virtualMachine->SendEvent(pPolicy->GetHandleForObject(kReferenceType, apObject), BSFixedString(acpFunction), &nothing);
}

/**
 * Put the scripts on an object that are in one state into another; the events of leaving and entering a state are not run.
 *
 * @param apObject The object; its cell must be loaded.
 * @param acpFrom The state's name, in any case; scripts in another state are left alone.
 * @param acpTo The name of the state they are put into.
 */
void Change(const TESObjectREFR* apObject, const char* acpFrom, const char* acpTo) noexcept
{
    auto* pPolicy = BSScript::IObjectHandlePolicy::Get();
    if (!apObject || !pPolicy)
        return;
    StateChanger changer(acpFrom, acpTo);
    GameVM::Get()->virtualMachine->ForEachBoundObject(pPolicy->GetHandleForObject(kReferenceType, apObject), &changer);
}
} // namespace ScriptStates
