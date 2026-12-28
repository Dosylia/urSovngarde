#pragma once

#include <cstdint>

#include <Structs/CurseGift.h>

/**
 * Which curses this player carries, and what follows for passing them on or taking one.
 * Plain values in and out, so the unit tests check the rules without the game (CurseGiftService reads the game and applies them).
 * A player never holds both curses through a gift: the game's own quests cure one before they give the other, and a gift cannot cure.
 */
namespace CurseState
{
/** What this player carries, read from the game. */
struct Curses
{
    //! A vampire: a vampire race, or the Vampire Lord's race or power.
    bool Vampire{};
    //! Has the Vampire Lord power, or is a Vampire Lord now.
    bool VampireLord{};
    //! Has the Beast Form power, or is a werewolf now.
    bool Werewolf{};
    //! Carries Sanguinare Vampiris, which turns them into a vampire when it runs its course.
    bool Sanguinare{};
    bool Dead{};
};

/** Why this player cannot take a curse. */
enum class Refusal : uint8_t
{
    kNone,
    kDead,
    kAlreadyHas,
    kOtherCurse, //!< A vampire cannot take a werewolf's blood, nor a werewolf a bite.
    kNotVampire, //!< A Vampire Lord's bite is for a vampire.
    kSanguinare, //!< A werewolf's blood waits until Sanguinare Vampiris is cured.
};

/**
 * Tell whether this player can pass a curse on.
 *
 * @param aKind The curse asked for.
 * @param acCurses What this player carries.
 * @return True when the player carries it and is alive.
 */
bool CanGive(CurseGift aKind, const Curses& acCurses) noexcept;

/**
 * Decide whether this player may take a curse.
 *
 * @param aKind The curse.
 * @param acCurses What this player carries.
 * @return kNone when it may be given; otherwise why not.
 */
Refusal CheckReceive(CurseGift aKind, const Curses& acCurses) noexcept;

/**
 * List the curses this player can pass on now, for the other players' menus.
 *
 * @param acCurses What this player carries.
 * @return Each curse CanGive allows.
 */
CurseGiftSet CursesToGive(const Curses& acCurses) noexcept;

/**
 * List the curses this player may take now, for this player's menu.
 *
 * @param acCurses What this player carries.
 * @return Each curse CheckReceive allows.
 */
CurseGiftSet CursesToTake(const Curses& acCurses) noexcept;

/**
 * Say why a curse cannot be taken, in words for the player.
 *
 * @param aRefusal The reason.
 * @return A short phrase that follows "you cannot take it: ".
 */
const char* Describe(Refusal aRefusal) noexcept;
} // namespace CurseState
