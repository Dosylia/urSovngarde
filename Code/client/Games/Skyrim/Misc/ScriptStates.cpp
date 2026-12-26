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
} // namespace ScriptStates
