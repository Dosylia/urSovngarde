#pragma once

#include <windows.h>

/**
 * Tells a fault that the code running into it catches itself (__try, __except) from a crash.
 * Windows shows every fault to our crash handler first, before any __except gets to see it.
 * A plugin that guards a risky call would otherwise have its guard turned into a crash: the report and the crash logger end the game there.
 */
namespace HandledFault
{
/**
 * Find the code that is sure to catch a fault: an __except (EXCEPTION_EXECUTE_HANDLER) around it, on the same thread.
 * The callers are walked as Windows walks them, and nothing is changed or run.
 * Where that cannot be told for sure none is found: past code without unwind data, as the game's own is under our launcher, and for a guard that asks a filter first.
 *
 * @param acFault The fault, as a vectored exception handler is given it.
 * @return An address in the function that catches it; null when none is sure to.
 */
const void* FindCatcher(const EXCEPTION_POINTERS& acFault) noexcept;
} // namespace HandledFault
