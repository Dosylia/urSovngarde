#include <catch2/catch.hpp>

#include <Games/Skyrim/Interface/ChoiceBoxButton.h>
#include <Services/TradeAskRule.h>

namespace
{
/**
 * A moment when nothing stands in the way of the box.
 *
 * @return The moment.
 */
TradeAskRule::Moment FreeMoment()
{
    TradeAskRule::Moment moment{};
    moment.InWorld = true;
    return moment;
}
} // namespace

TEST_CASE("A trade invitation asks the player at once when nothing is in the way", "[trade]")
{
    REQUIRE(TradeAskRule::MayAskNow(FreeMoment()));
}

TEST_CASE("A trade invitation waits through a fight, being down, loading and open menus", "[trade]")
{
    TradeAskRule::Moment moment = FreeMoment();
    moment.InCombat = true;
    REQUIRE_FALSE(TradeAskRule::MayAskNow(moment));

    moment = FreeMoment();
    moment.Down = true;
    REQUIRE_FALSE(TradeAskRule::MayAskNow(moment));

    moment = FreeMoment();
    moment.InWorld = false;
    REQUIRE_FALSE(TradeAskRule::MayAskNow(moment));

    moment = FreeMoment();
    moment.GameMenuOpen = true;
    REQUIRE_FALSE(TradeAskRule::MayAskNow(moment));
}

TEST_CASE("A trade invitation leaves the box to the urSovngarde menu while it is open", "[trade]")
{
    TradeAskRule::Moment moment = FreeMoment();
    moment.OurMenuOpen = true;
    REQUIRE_FALSE(TradeAskRule::MayAskNow(moment));
}

TEST_CASE("An expired trade invitation never asks", "[trade]")
{
    TradeAskRule::Moment moment = FreeMoment();
    moment.Expired = true;
    REQUIRE_FALSE(TradeAskRule::MayAskNow(moment));
    REQUIRE(TradeAskRule::IsExpired(5000, 5000));
    REQUIRE_FALSE(TradeAskRule::IsExpired(4999, 5000));
}

TEST_CASE("Talking to another player opens its box only when the player is free", "[trade]")
{
    TradeAskRule::Moment moment = FreeMoment();
    REQUIRE(TradeAskRule::MayTalkNow(moment));
    moment.OurMenuOpen = true;
    REQUIRE(TradeAskRule::MayTalkNow(moment));
    moment = FreeMoment();
    moment.InCombat = true;
    REQUIRE_FALSE(TradeAskRule::MayTalkNow(moment));
    moment = FreeMoment();
    moment.GameMenuOpen = true;
    REQUIRE_FALSE(TradeAskRule::MayTalkNow(moment));
}

TEST_CASE("The game's message box names its buttons from 0; any other value is the last button, never a yes", "[trade]")
{
    REQUIRE(ChoiceBoxButton::FromGameMessage(0, 2) == 0);
    REQUIRE(ChoiceBoxButton::FromGameMessage(1, 2) == 1);
    REQUIRE(ChoiceBoxButton::FromGameMessage(4, 2) == 1);
    REQUIRE(ChoiceBoxButton::FromGameMessage(255, 2) == 1);
}
