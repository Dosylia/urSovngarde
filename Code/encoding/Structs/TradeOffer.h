#pragma once

// The game ids and inventory entries below need the core containers and buffers first.
#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Buffer.hpp>

#include "Inventory.h"

/**
 * What one player puts in a trade: items from their own inventory, each with its count and extra data.
 * The server keeps both offers; each game takes out exactly what the server kept for it.
 */
struct TradeOffer
{
    //! Most entries one offer holds; a larger count read from the network fails the whole message.
    static constexpr uint64_t kMaxEntries = 64;

    Vector<Inventory::Entry> Entries{};

    /**
     * Whether nothing is offered.
     *
     * @return True when the offer holds no entry.
     */
    [[nodiscard]] bool IsEmpty() const noexcept { return Entries.empty(); }

    /**
     * Whether two offers hold the same entries in the same order.
     *
     * @param acRhs The other offer.
     * @return True when every entry matches.
     */
    bool operator==(const TradeOffer& acRhs) const noexcept;

    /**
     * Write the entry count, then each entry with its extra data.
     *
     * @param aWriter Where the offer goes.
     */
    void Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept;

    /**
     * Read an offer written by Serialize; a count above kMaxEntries fails the whole message.
     *
     * @param aReader Where the offer comes from.
     */
    void Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept;

    /**
     * Make the offer the server keeps: entries that cannot be traded are dropped, stacks of the same item are merged.
     * Dropped: a count of zero or less, a worn or quest item, an empty base, a form only the sender's game has with no effects to rebuild it from.
     *
     * @return The cleaned offer, at most kMaxEntries entries, in the order the entries first appeared.
     */
    [[nodiscard]] TradeOffer Sanitized() const noexcept;

    /**
     * Whether an entry can go in a trade at all.
     * A form only the sender's game has must travel with what rebuilds it: a brew's effects, an enchantment's effects, a brewed poison's effects.
     *
     * @param acEntry The entry offered.
     * @return True when it may be traded.
     */
    [[nodiscard]] static bool IsTradable(const Inventory::Entry& acEntry) noexcept;
};

/** Why a trade ended, as both players are told. */
enum class TradeEnd : uint8_t
{
    kCompleted, // both games received what the other offered
    kCancelled, // a player cancelled or closed the trade window
    kDeclined,  // the invited player said no
    kBusy,      // the invited player is already trading
    kExpired,   // the invitation was not answered in time
    kTooFar,    // the players are out of each other's range
    kLeft,      // the other player disconnected before anything was taken out
    kIdle,      // the open trade saw no change for too long
    kFailed,    // a game could not take its offer out; each side got its own items back
    kInCombat,  // a player is in combat, so the trade cannot start or be confirmed
};

/** What a game is asked to do with items during the exchange. */
enum class HandOverStep : uint8_t
{
    kTakeOut,  // take your own offer out of your inventory
    kReceive,  // add what the other player offered
    kGiveBack, // the trade failed: put back what you took out
    kUnknown,  // the server knows no exchange with this token (it restarted): give back what you took out
};

/** What a game reports about an exchange step. */
enum class HandOverReport : uint8_t
{
    kTakenOut,      // the whole offer is out of the inventory
    kTakeOutFailed, // something was missing; nothing stays taken out
    kApplied,       // the items of kReceive or kGiveBack are in the inventory
};

//! The last value of each enum, so a reader can refuse a byte no real message holds.
constexpr TradeEnd kLastTradeEnd = TradeEnd::kInCombat;
constexpr HandOverStep kLastHandOverStep = HandOverStep::kUnknown;
constexpr HandOverReport kLastHandOverReport = HandOverReport::kApplied;

/**
 * Say why a trade ended, in words for the logs.
 *
 * @param aReason Why it ended.
 * @return A few words.
 */
const char* DescribeTradeEnd(TradeEnd aReason) noexcept;
