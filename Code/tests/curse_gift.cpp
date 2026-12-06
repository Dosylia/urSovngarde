#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <limits>

#include <catch2/catch.hpp>

#include <Messages/CurseGiftRequest.h>
#include <Messages/NotifyCurseGift.h>

#include <CurseGiftRules.h>
#include <Services/CurseState.h>

#include "MessageRoundTrip.h"

using namespace std::chrono_literals;

namespace
{
// Two players a few steps apart in the same place, the setting on: an ask that goes on.
CurseGiftRules::AskCheck Allowed()
{
    CurseGiftRules::AskCheck check{};
    check.Enabled = true;
    check.AskerId = 1;
    check.GiverId = 2;
    check.GiverHere = true;
    check.Kind = CurseGift::kWerewolfBlood;
    check.PlacesKnown = true;
    check.SamePlace = true;
    check.Distance = 120.f;
    return check;
}
} // namespace

TEST_CASE("the curse messages keep who, which curse and the step", "[curse]")
{
    CurseGiftRequest request{};
    request.PlayerId = 0x1234;
    request.Kind = CurseGift::kVampireLordBite;
    request.Step = CurseGiftStep::kCannotGive;
    REQUIRE(RoundTrip(request) == request);

    NotifyCurseGift notify{};
    notify.PlayerId = 7;
    notify.Kind = CurseGift::kWerewolfBlood;
    notify.Step = CurseGiftStep::kTooFar;
    REQUIRE(RoundTrip(notify) == notify);
}

TEST_CASE("the server passes an ask on only when allowed, near and to someone else", "[curse]")
{
    REQUIRE(CurseGiftRules::CheckAsk(Allowed()) == CurseGiftStep::kAsk);

    auto check = Allowed();
    check.Enabled = false;
    REQUIRE(CurseGiftRules::CheckAsk(check) == CurseGiftStep::kTurnedOff);

    check = Allowed();
    check.GiverId = check.AskerId;
    REQUIRE(CurseGiftRules::CheckAsk(check) == CurseGiftStep::kNotAvailable);

    check = Allowed();
    check.GiverHere = false;
    REQUIRE(CurseGiftRules::CheckAsk(check) == CurseGiftStep::kNotAvailable);

    check = Allowed();
    check.Kind = CurseGift::kCount;
    REQUIRE(CurseGiftRules::CheckAsk(check) == CurseGiftStep::kNotAvailable);

    // 600 units is about 8.5 m: across a room, not next to each other.
    check = Allowed();
    check.Distance = 600.f;
    REQUIRE(CurseGiftRules::CheckAsk(check) == CurseGiftStep::kTooFar);

    check = Allowed();
    check.SamePlace = false;
    REQUIRE(CurseGiftRules::CheckAsk(check) == CurseGiftStep::kTooFar);

    check = Allowed();
    check.PlacesKnown = false;
    REQUIRE(CurseGiftRules::CheckAsk(check) == CurseGiftStep::kTooFar);

    check = Allowed();
    check.Distance = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(CurseGiftRules::CheckAsk(check) == CurseGiftStep::kTooFar);
}

TEST_CASE("only the giver's answer to a waiting ask goes through, once, within the minute", "[curse]")
{
    using Clock = std::chrono::steady_clock;
    const Clock::time_point cStart{};
    CurseGiftRules::WaitingAsks asks;

    REQUIRE(asks.Add(1, 2, CurseGift::kVampireBite, cStart) == CurseGiftStep::kAsk);
    // One ask at a time for each asker, whoever they ask.
    REQUIRE(asks.Add(1, 3, CurseGift::kWerewolfBlood, cStart + 1s) == CurseGiftStep::kAlreadyAsked);

    // Another player, another curse, or the asker answering for the giver: no such ask.
    REQUIRE_FALSE(asks.Take(1, 3, CurseGift::kVampireBite, cStart + 2s));
    REQUIRE_FALSE(asks.Take(1, 2, CurseGift::kVampireLordBite, cStart + 2s));
    REQUIRE_FALSE(asks.Take(2, 1, CurseGift::kVampireBite, cStart + 2s));

    REQUIRE(asks.Take(1, 2, CurseGift::kVampireBite, cStart + 30s));
    REQUIRE_FALSE(asks.Take(1, 2, CurseGift::kVampireBite, cStart + 31s));

    // Answered, the asker may ask again; after 61 s the ask has run out.
    REQUIRE(asks.Add(1, 2, CurseGift::kVampireBite, cStart + 40s) == CurseGiftStep::kAsk);
    REQUIRE_FALSE(asks.Take(1, 2, CurseGift::kVampireBite, cStart + 101s));
    REQUIRE(asks.Add(1, 2, CurseGift::kVampireBite, cStart + 102s) == CurseGiftStep::kAsk);

    // A player who leaves takes their asks with them, as asker or as giver.
    REQUIRE(asks.Add(4, 1, CurseGift::kWerewolfBlood, cStart + 103s) == CurseGiftStep::kAsk);
    asks.Forget(1);
    REQUIRE_FALSE(asks.Take(1, 2, CurseGift::kVampireBite, cStart + 104s));
    REQUIRE_FALSE(asks.Take(4, 1, CurseGift::kWerewolfBlood, cStart + 104s));
}

TEST_CASE("a player gives only the curse they carry, alive", "[curse]")
{
    CurseState::Curses vampire{};
    vampire.Vampire = true;
    REQUIRE(CurseState::CanGive(CurseGift::kVampireBite, vampire));
    REQUIRE_FALSE(CurseState::CanGive(CurseGift::kVampireLordBite, vampire));
    REQUIRE_FALSE(CurseState::CanGive(CurseGift::kWerewolfBlood, vampire));

    CurseState::Curses lord = vampire;
    lord.VampireLord = true;
    REQUIRE(CurseState::CanGive(CurseGift::kVampireLordBite, lord));

    CurseState::Curses werewolf{};
    werewolf.Werewolf = true;
    REQUIRE(CurseState::CanGive(CurseGift::kWerewolfBlood, werewolf));
    REQUIRE_FALSE(CurseState::CanGive(CurseGift::kVampireBite, werewolf));

    // Sanguinare Vampiris is not vampirism yet: nothing to bite with.
    CurseState::Curses carrier{};
    carrier.Sanguinare = true;
    REQUIRE_FALSE(CurseState::CanGive(CurseGift::kVampireBite, carrier));

    werewolf.Dead = true;
    REQUIRE_FALSE(CurseState::CanGive(CurseGift::kWerewolfBlood, werewolf));
}

TEST_CASE("a player never takes both curses, nor one they have, nor the Lord's bite before vampirism", "[curse]")
{
    using CurseState::CheckReceive;
    using CurseState::Refusal;
    const CurseState::Curses cMortal{};
    REQUIRE(CheckReceive(CurseGift::kVampireBite, cMortal) == Refusal::kNone);
    REQUIRE(CheckReceive(CurseGift::kWerewolfBlood, cMortal) == Refusal::kNone);
    REQUIRE(CheckReceive(CurseGift::kVampireLordBite, cMortal) == Refusal::kNotVampire);

    CurseState::Curses werewolf{};
    werewolf.Werewolf = true;
    REQUIRE(CheckReceive(CurseGift::kVampireBite, werewolf) == Refusal::kOtherCurse);
    REQUIRE(CheckReceive(CurseGift::kVampireLordBite, werewolf) == Refusal::kOtherCurse);
    REQUIRE(CheckReceive(CurseGift::kWerewolfBlood, werewolf) == Refusal::kAlreadyHas);

    CurseState::Curses vampire{};
    vampire.Vampire = true;
    REQUIRE(CheckReceive(CurseGift::kWerewolfBlood, vampire) == Refusal::kOtherCurse);
    REQUIRE(CheckReceive(CurseGift::kVampireBite, vampire) == Refusal::kAlreadyHas);
    REQUIRE(CheckReceive(CurseGift::kVampireLordBite, vampire) == Refusal::kNone);

    vampire.VampireLord = true;
    REQUIRE(CheckReceive(CurseGift::kVampireLordBite, vampire) == Refusal::kAlreadyHas);

    CurseState::Curses carrier{};
    carrier.Sanguinare = true;
    REQUIRE(CheckReceive(CurseGift::kVampireBite, carrier) == Refusal::kAlreadyHas);
    REQUIRE(CheckReceive(CurseGift::kWerewolfBlood, carrier) == Refusal::kSanguinare);
    REQUIRE(CheckReceive(CurseGift::kVampireLordBite, carrier) == Refusal::kNotVampire);

    CurseState::Curses dead{};
    dead.Dead = true;
    REQUIRE(CheckReceive(CurseGift::kVampireBite, dead) == Refusal::kDead);
}
