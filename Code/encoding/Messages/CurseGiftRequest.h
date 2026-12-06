#pragma once

#include "Message.h"

#include <Structs/CurseGift.h>

//! The asker asks another player for a curse (kAsk), or the giver answers an ask (kAccepted, kDeclined, kCannotGive).
//! The server checks it (CurseGiftRules) and passes it on with NotifyCurseGift.
struct CurseGiftRequest final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kCurseGiftRequest;

    CurseGiftRequest()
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

    bool operator==(const CurseGiftRequest& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && PlayerId == acRhs.PlayerId && Kind == acRhs.Kind && Step == acRhs.Step;
    }

    //! Player id of the other player: the giver for an ask, the asker for an answer.
    uint32_t PlayerId{};
    CurseGift Kind{CurseGift::kVampireBite};
    CurseGiftStep Step{CurseGiftStep::kAsk};
};
