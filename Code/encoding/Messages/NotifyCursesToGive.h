#pragma once

#include "Message.h"

#include <Structs/CurseGift.h>

//! The curses another player can pass on now: sent when that player's set changes, and for every player already there to one who joins.
//! None while the server's setting does not let players pass curses.
struct NotifyCursesToGive final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyCursesToGive;

    NotifyCursesToGive()
        : ServerMessage(Opcode)
    {
    }

    /**
     * Write the message's fields after its opcode.
     *
     * @param aWriter Where the message is written.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the message's fields, as SerializeRaw wrote them.
     *
     * @param aReader Where the message is read from.
     */
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    bool operator==(const NotifyCursesToGive& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && PlayerId == acRhs.PlayerId && Curses == acRhs.Curses; }

    //! Player id of the player who can pass them on.
    uint32_t PlayerId{};
    CurseGiftSet Curses{};
};
