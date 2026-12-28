#include <Services/CurseState.h>

namespace CurseState
{
/**
 * Tell whether this player can pass a curse on.
 *
 * @param aKind The curse asked for.
 * @param acCurses What this player carries.
 * @return True when the player carries it and is alive.
 */
bool CanGive(const CurseGift aKind, const Curses& acCurses) noexcept
{
    if (acCurses.Dead)
        return false;

    switch (aKind)
    {
    case CurseGift::kVampireBite: return acCurses.Vampire;
    case CurseGift::kVampireLordBite: return acCurses.VampireLord;
    case CurseGift::kWerewolfBlood: return acCurses.Werewolf;
    case CurseGift::kCount: break;
    }
    return false;
}

/**
 * Decide whether this player may take a curse.
 *
 * @param aKind The curse.
 * @param acCurses What this player carries.
 * @return kNone when it may be given; otherwise why not.
 */
Refusal CheckReceive(const CurseGift aKind, const Curses& acCurses) noexcept
{
    if (acCurses.Dead)
        return Refusal::kDead;

    switch (aKind)
    {
    case CurseGift::kVampireBite:
        if (acCurses.Vampire || acCurses.Sanguinare)
            return Refusal::kAlreadyHas;
        if (acCurses.Werewolf)
            return Refusal::kOtherCurse;
        return Refusal::kNone;
    case CurseGift::kVampireLordBite:
        if (acCurses.VampireLord)
            return Refusal::kAlreadyHas;
        if (acCurses.Werewolf)
            return Refusal::kOtherCurse;
        if (!acCurses.Vampire)
            return Refusal::kNotVampire;
        return Refusal::kNone;
    case CurseGift::kWerewolfBlood:
        if (acCurses.Werewolf)
            return Refusal::kAlreadyHas;
        if (acCurses.Vampire)
            return Refusal::kOtherCurse;
        if (acCurses.Sanguinare)
            return Refusal::kSanguinare;
        return Refusal::kNone;
    case CurseGift::kCount: break;
    }
    return Refusal::kAlreadyHas;
}

/**
 * List the curses this player can pass on now, for the other players' menus.
 *
 * @param acCurses What this player carries.
 * @return Each curse CanGive allows.
 */
CurseGiftSet CursesToGive(const Curses& acCurses) noexcept
{
    CurseGiftSet curses{};
    for (uint8_t kind = 0; kind < static_cast<uint8_t>(CurseGift::kCount); ++kind)
    {
        if (CanGive(static_cast<CurseGift>(kind), acCurses))
            curses |= CurseGiftBit(static_cast<CurseGift>(kind));
    }
    return curses;
}

/**
 * List the curses this player may take now, for this player's menu.
 *
 * @param acCurses What this player carries.
 * @return Each curse CheckReceive allows.
 */
CurseGiftSet CursesToTake(const Curses& acCurses) noexcept
{
    CurseGiftSet curses{};
    for (uint8_t kind = 0; kind < static_cast<uint8_t>(CurseGift::kCount); ++kind)
    {
        if (CheckReceive(static_cast<CurseGift>(kind), acCurses) == Refusal::kNone)
            curses |= CurseGiftBit(static_cast<CurseGift>(kind));
    }
    return curses;
}

/**
 * Say why a curse cannot be taken, in words for the player.
 *
 * @param aRefusal The reason.
 * @return A short phrase that follows "you cannot take it: ".
 */
const char* Describe(const Refusal aRefusal) noexcept
{
    switch (aRefusal)
    {
    case Refusal::kNone: return "nothing stops it";
    case Refusal::kDead: return "you are dead";
    case Refusal::kAlreadyHas: return "you have it already";
    case Refusal::kOtherCurse: return "vampirism and lycanthropy do not mix; be cured first";
    case Refusal::kNotVampire: return "a Vampire Lord's bite is for vampires; ask for a vampire's bite first";
    case Refusal::kSanguinare: return "cure Sanguinare Vampiris first";
    }
    return "unknown reason";
}
} // namespace CurseState
