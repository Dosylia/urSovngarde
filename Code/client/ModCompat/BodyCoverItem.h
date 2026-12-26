#pragma once

struct Actor;
struct TESForm;

/**
 * The invisible item the mod "The New Gentleman" makes an actor wear under armor, so that no part of its body shows through.
 * The mod runs in every player's game and looks after every actor there, copies too, so this item is each game's own business.
 */
namespace BodyCoverItem
{
/**
 * Check whether a form is that item.
 *
 * @param acpForm The form, or null.
 * @return True for the mod's cover item; false for any other form, and always when the mod is not installed.
 */
bool Is(const TESForm* acpForm) noexcept;

/**
 * Check whether a copy may put on an item because this game's own mod asks for it, not the copy's owner.
 *
 * @param acCopy The copy.
 * @param acpItem The item.
 * @param aIsQueued True when the equip is only queued and comes again as the real one.
 * @return True for the cover item, as long as the copy is loaded here and does not wear it yet.
 */
bool MayCopyPutOn(const Actor& acCopy, const TESForm* acpItem, bool aIsQueued) noexcept;
} // namespace BodyCoverItem
