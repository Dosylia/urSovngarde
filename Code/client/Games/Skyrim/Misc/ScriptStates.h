#pragma once

#include <functional>
#include <string_view>

struct TESObjectREFR;

/**
 * The scripts on a placed object: the states they are in, as Papyrus names them (GotoState), and their functions.
 */
namespace ScriptStates
{
/**
 * Go through the state of each script on an object.
 *
 * @param apObject The object; its cell must be loaded.
 * @param acVisitor Called with each script's name and its state, empty for a script in none.
 */
void ForEach(const TESObjectREFR* apObject, const std::function<void(std::string_view, std::string_view)>& acVisitor) noexcept;
/**
 * Have the scripts on an object run one of their own functions, one that takes nothing; a script without it does nothing.
 *
 * @param apObject The object; its cell must be loaded.
 * @param acpFunction The function's name.
 */
void Run(const TESObjectREFR* apObject, const char* acpFunction) noexcept;
} // namespace ScriptStates
