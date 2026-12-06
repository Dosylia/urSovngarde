#pragma once

#include "Message.h"

#include <Structs/CurseGift.h>

//! To the giver: another player asks for a curse (kAsk).
//! To the asker: the giver's answer (kAccepted, kDeclined, kCannotGive), or why the server refused the ask or its answer.
struct NotifyCurseGift final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifyCurseGift;

    NotifyCurseGift()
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

    bool operator==(const NotifyCurseGift& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && PlayerId == acRhs.PlayerId && Kind == acRhs.Kind && Step == acRhs.Step;
    }

    //! Player id of the other player: the asker for an ask, the giver for an answer.
    uint32_t PlayerId{};
    CurseGift Kind{CurseGift::kVampireBite};
    CurseGiftStep Step{CurseGiftStep::kAsk};
};
