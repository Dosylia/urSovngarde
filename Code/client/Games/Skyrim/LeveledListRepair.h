#pragma once

struct TESObjectREFR;
struct TESForm;

/**
 * Leveled lists held in an inventory as items, which older builds gave NPCs and saves kept.
 * The game cannot remove such a list: a load that resets the holder's outfit asks for it again and again, and freezes.
 */
namespace LeveledListRepair
{
/**
 * Take a leveled list out of a reference's inventory changes, as the game's own removal cannot.
 * The stack is unlinked and nothing is freed, so code walking the inventory at that moment goes on safely.
 *
 * @param apRef The reference holding it.
 * @param apItem The item the game asked to remove; anything but a leveled list is left alone.
 * @return True when a leveled list was taken out.
 */
bool TakeOut(TESObjectREFR* apRef, const TESForm* apItem) noexcept;
} // namespace LeveledListRepair
