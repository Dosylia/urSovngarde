#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>

#include <catch2/catch.hpp>

#include <DecodeGuard.h>
#include <Messages/NotifyTradeEnd.h>
#include <Messages/NotifyTradeHandOver.h>
#include <Messages/NotifyTradeInvite.h>
#include <Messages/NotifyTradeState.h>
#include <Messages/TradeAnswerRequest.h>
#include <Messages/TradeCancelRequest.h>
#include <Messages/TradeConfirmRequest.h>
#include <Messages/TradeHandOverReport.h>
#include <Messages/TradeInviteRequest.h>
#include <Messages/TradeOfferRequest.h>
#include <Messages/TradeResumeRequest.h>

#include "MessageRoundTrip.h"

namespace
{
/**
 * Make an offer with one item of each kind the extra data carries: plain, tempered, enchanted by the player, poisoned, and a brewed potion.
 *
 * @return The offer.
 */
TradeOffer MixedOffer()
{
    TradeOffer offer{};

    Inventory::Entry gold{};
    gold.BaseId = GameId(0, 0xF);
    gold.Count = 250;
    offer.Entries.push_back(gold);

    Inventory::Entry temperedArmour{};
    temperedArmour.BaseId = GameId(0, 0x12E49);
    temperedArmour.Count = 1;
    temperedArmour.ExtraHealth = 1.6f;
    offer.Entries.push_back(temperedArmour);

    Inventory::Entry enchantedSword{};
    enchantedSword.BaseId = GameId(0, 0x12EB7);
    enchantedSword.Count = 1;
    enchantedSword.ExtraEnchantId = GameId(GameId::kTemporaryModId, 0);
    enchantedSword.ExtraEnchantCharge = 1200;
    enchantedSword.ExtraCharge = 850.5f;
    enchantedSword.EnchantData.IsWeapon = true;
    enchantedSword.EnchantData.Effects.push_back(Inventory::EffectItem{12.f, 0, 1, 40.f, GameId(0, 0x4605A)});
    enchantedSword.ExtraPoisonId = GameId(0, 0x3A5A4);
    enchantedSword.ExtraPoisonCount = 3;
    offer.Entries.push_back(enchantedSword);

    Inventory::Entry brewedPotion{};
    brewedPotion.BaseId = GameId(GameId::kTemporaryModId, 0);
    brewedPotion.Count = 2;
    brewedPotion.BrewedPotion.Effects.push_back(Inventory::EffectItem{25.f, 0, 0, 10.f, GameId(0, 0x3EB15)});
    offer.Entries.push_back(brewedPotion);

    return offer;
}

/**
 * Send a message through a buffer and read it back, checking that no reader saw it as damaged.
 *
 * @param acMessage The message to send.
 * @return The message as the receiver reads it.
 */
template <class T> T CleanRoundTrip(const T& acMessage)
{
    DecodeGuard::t_failed = false;
    T back = RoundTrip(acMessage);
    REQUIRE_FALSE(DecodeGuard::t_failed);
    return back;
}

/**
 * Read an offer from bytes written by a test, as the receiver would.
 *
 * @param aWrite Writes the bytes.
 * @param aOffer Set to what was read.
 * @return True when a reader saw the bytes as damaged.
 */
template <class F> bool ReadOfferFrom(F aWrite, TradeOffer& aOffer)
{
    // Room for the largest offer the tests write.
    constexpr std::size_t kBufferBytes = 8192;
    TiltedPhoques::Buffer buffer(kBufferBytes);
    TiltedPhoques::Buffer::Writer writer(&buffer);
    aWrite(writer);

    DecodeGuard::t_failed = false;
    TiltedPhoques::Buffer::Reader reader(&buffer);
    aOffer.Deserialize(reader);
    const bool cFailed = DecodeGuard::t_failed;
    DecodeGuard::t_failed = false;
    return cFailed;
}
} // namespace

TEST_CASE("a trade invitation and its answer keep their players", "[trade]")
{
    TradeInviteRequest invite{};
    invite.PlayerId = 0xFFFFFFFFu;
    REQUIRE(CleanRoundTrip(invite) == invite);

    TradeAnswerRequest answer{};
    answer.InviterId = 7;
    answer.Accept = GENERATE(true, false);
    REQUIRE(CleanRoundTrip(answer) == answer);

    NotifyTradeInvite notice{};
    notice.InviterId = 7;
    notice.ExpiresInMs = 30000;
    REQUIRE(CleanRoundTrip(notice) == notice);
}

TEST_CASE("an offer keeps every item's extra data, a brew and a player-made enchantment included", "[trade]")
{
    TradeOfferRequest request{};
    request.TradeId = 3;
    request.Offer = MixedOffer();

    REQUIRE(CleanRoundTrip(request) == request);
}

TEST_CASE("a confirmation keeps its revision, and a cancel its trade", "[trade]")
{
    TradeConfirmRequest confirm{};
    confirm.TradeId = 3;
    confirm.Revision = 41;
    confirm.Confirmed = GENERATE(true, false);
    REQUIRE(CleanRoundTrip(confirm) == confirm);

    TradeCancelRequest cancel{};
    cancel.TradeId = GENERATE(0u, 3u);
    REQUIRE(CleanRoundTrip(cancel) == cancel);
}

TEST_CASE("the trade state keeps both offers and both acceptances", "[trade]")
{
    NotifyTradeState state{};
    state.TradeId = 3;
    state.PartnerId = 9;
    state.Revision = 41;
    state.OwnOffer.Entries.push_back(MixedOffer().Entries[0]);
    state.PartnerOffer.Entries.push_back(MixedOffer().Entries[3]);
    state.OwnConfirmed = true;
    state.PartnerConfirmed = false;

    REQUIRE(CleanRoundTrip(state) == state);
}

TEST_CASE("an exchange step, its report and a resume keep their token", "[trade]")
{
    NotifyTradeHandOver step{};
    step.TradeId = 3;
    step.Token = 0xFEDCBA9876543210ull;
    step.Step = GENERATE(HandOverStep::kTakeOut, HandOverStep::kReceive, HandOverStep::kGiveBack, HandOverStep::kUnknown);
    step.Items.Entries.push_back(MixedOffer().Entries[1]);
    REQUIRE(CleanRoundTrip(step) == step);

    TradeHandOverReport report{};
    report.Token = 0xFEDCBA9876543210ull;
    report.Report = GENERATE(HandOverReport::kTakenOut, HandOverReport::kTakeOutFailed, HandOverReport::kApplied);
    REQUIRE(CleanRoundTrip(report) == report);

    TradeResumeRequest resume{};
    resume.Token = 0xFEDCBA9876543210ull;
    REQUIRE(CleanRoundTrip(resume) == resume);
}

TEST_CASE("a trade's end keeps its reason", "[trade]")
{
    NotifyTradeEnd end{};
    end.TradeId = 3;
    end.PartnerId = 9;
    end.Reason = GENERATE(TradeEnd::kCompleted, TradeEnd::kCancelled, TradeEnd::kDeclined, TradeEnd::kBusy, TradeEnd::kExpired, TradeEnd::kTooFar,
                          TradeEnd::kLeft, TradeEnd::kIdle, TradeEnd::kFailed, TradeEnd::kInCombat);

    REQUIRE(CleanRoundTrip(end) == end);
}

TEST_CASE("an offer that claims more entries than any real offer fails the whole message", "[trade]")
{
    TradeOffer offer{};
    const bool cFailed = ReadOfferFrom([](TiltedPhoques::Buffer::Writer& aWriter) { TiltedPhoques::Serialization::WriteVarInt(aWriter, TradeOffer::kMaxEntries + 1); }, offer);

    REQUIRE(cFailed);
    REQUIRE(offer.IsEmpty());
}

TEST_CASE("an offer of exactly the largest number of entries is read whole", "[trade]")
{
    TradeOffer sent{};
    for (uint32_t i = 0; i < TradeOffer::kMaxEntries; ++i)
    {
        Inventory::Entry entry{};
        entry.BaseId = GameId(0, 0x1000 + i);
        entry.Count = 1;
        sent.Entries.push_back(entry);
    }

    TradeOffer back{};
    const bool cFailed = ReadOfferFrom([&sent](TiltedPhoques::Buffer::Writer& aWriter) { sent.Serialize(aWriter); }, back);

    REQUIRE_FALSE(cFailed);
    REQUIRE(back == sent);
}

TEST_CASE("an item that claims more enchantment effects than any real one fails the whole message", "[trade]")
{
    constexpr uint64_t kHugeEffectCount = 1ull << 60;
    const auto cWrite = [](TiltedPhoques::Buffer::Writer& aWriter)
    {
        TiltedPhoques::Serialization::WriteVarInt(aWriter, 1);
        GameId(0, 0x12EB7).Serialize(aWriter);
        TiltedPhoques::Serialization::WriteVarInt(aWriter, 1);
        TiltedPhoques::Serialization::WriteFloat(aWriter, 0.f);
        GameId(0, 0).Serialize(aWriter);
        TiltedPhoques::Serialization::WriteVarInt(aWriter, 0);
        TiltedPhoques::Serialization::WriteVarInt(aWriter, kHugeEffectCount);
    };

    TradeOffer offer{};
    REQUIRE(ReadOfferFrom(cWrite, offer));
}

TEST_CASE("an exchange report with a value no real report has fails the whole message", "[trade]")
{
    TradeHandOverReport report{};
    report.Token = 1;
    report.Report = static_cast<HandOverReport>(static_cast<uint8_t>(kLastHandOverReport) + 1);

    DecodeGuard::t_failed = false;
    RoundTrip(report);
    REQUIRE(DecodeGuard::t_failed);
    DecodeGuard::t_failed = false;
}
