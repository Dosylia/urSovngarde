#pragma once

#include "Message.h"

#include <Structs/CurseGift.h>

//! The curses this player can pass on now, sent each time that changes.
//! The server tells the other players (NotifyCursesToGive), so that their menus offer only the asks that can work.
struct CursesToGiveRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kCursesToGiveRequest;

    CursesToGiveRequest()
        : ClientMessage(Opcode)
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

    bool operator==(const CursesToGiveRequest& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Curses == acRhs.Curses; }

    CurseGiftSet Curses{};
};
