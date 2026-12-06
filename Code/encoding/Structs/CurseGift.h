#pragma once

#include <chrono>
#include <cstdint>
#include <string>

#include <TiltedCore/Buffer.hpp>

/** What one player can pass to another, when both agree. */
enum class CurseGift : uint8_t
{
    kVampireBite,     //!< Sanguinare Vampiris: the game's own disease then turns the receiver into a vampire.
    kVampireLordBite, //!< The Vampire Lord power, for a receiver who is a vampire already.
    kWerewolfBlood,   //!< The Beast Form power.
    kCount,
};

//! A set of curses, in CursesToGiveRequest and NotifyCursesToGive: bit n stands for the CurseGift of value n.
using CurseGiftSet = uint8_t;

//! Every curse there is, as a set.
constexpr CurseGiftSet cAllCurseGifts = (1u << static_cast<uint8_t>(CurseGift::kCount)) - 1;

/**
 * Make the set that holds one curse.
 *
 * @param aKind The curse.
 * @return The set with that curse alone.
 */
constexpr CurseGiftSet CurseGiftBit(const CurseGift aKind) noexcept
{
    return static_cast<CurseGiftSet>(1u << static_cast<uint8_t>(aKind));
}

//! How long an ask waits for the giver's answer.
//! A player in a headset first has to open the menu to answer.
constexpr std::chrono::seconds cCurseAskWait{60};

/** Where an ask for a curse stands, in CurseGiftRequest and NotifyCurseGift. */
enum class CurseGiftStep : uint8_t
{
    kAsk,          //!< The asker wants the curse from the other player.
    kAccepted,     //!< The giver agreed: the asker's own game gives the curse to its player.
    kDeclined,     //!< The giver said no.
    kCannotGive,   //!< The giver's game found that its player has no such curse to pass on.
    kTurnedOff,    //!< The server's setting does not let players pass curses.
    kTooFar,       //!< The two players are not next to each other.
    kAlreadyAsked, //!< The asker has an ask waiting already.
    kNotAvailable, //!< The other player is not on the server, or no ask waits for this answer (it ran out).
    kCount,
};

/**
 * Name a curse in words, for logs and the players' messages.
 *
 * @param aKind The curse; an unknown value is named as such.
 * @return A short phrase such as "a vampire's bite".
 */
const char* CurseGiftName(CurseGift aKind) noexcept;

/**
 * Name the curses of a set in words, for the logs.
 *
 * @param aCurses The set.
 * @return The curses' names joined by commas, such as "a vampire's bite, a werewolf's blood", or "none".
 */
std::string DescribeCurseGiftSet(CurseGiftSet aCurses) noexcept;

/**
 * Name a step in words, for the logs.
 *
 * @param aStep The step; an unknown value is named as such.
 * @return A short phrase such as "accepted".
 */
const char* DescribeCurseGiftStep(CurseGiftStep aStep) noexcept;

/**
 * Write the fields both curse messages carry: the other player, the curse and the step.
 *
 * @param aWriter Where the message is written.
 * @param aPlayerId Player id of the other player.
 * @param aKind The curse.
 * @param aStep The step.
 */
void WriteCurseGiftFields(TiltedPhoques::Buffer::Writer& aWriter, uint32_t aPlayerId, CurseGift aKind, CurseGiftStep aStep) noexcept;

/**
 * Read the fields both curse messages carry, as WriteCurseGiftFields wrote them.
 *
 * @param aReader Where the message is read from.
 * @param aPlayerId Set to the other player's id.
 * @param aKind Set to the curse; an unknown value is kept as it came, for the receiver to refuse.
 * @param aStep Set to the step; an unknown value is kept as it came, for the receiver to refuse.
 */
void ReadCurseGiftFields(TiltedPhoques::Buffer::Reader& aReader, uint32_t& aPlayerId, CurseGift& aKind, CurseGiftStep& aStep) noexcept;
