#include <Messages/NotifyTradeEnd.h>

#include <DecodeGuard.h>
#include <Messages/ByteEnum.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write the trade, the other player and the reason.
 *
 * @param aWriter Where the message goes.
 */
void NotifyTradeEnd::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, TradeId);
    Serialization::WriteVarInt(aWriter, PartnerId);
    ByteEnum::Write(aWriter, Reason);
}

/**
 * Read the trade, the other player and the reason.
 *
 * @param aReader Where the message comes from.
 */
void NotifyTradeEnd::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    TradeId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    PartnerId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    Reason = ByteEnum::Read<TradeEnd>(aReader);
    if (Reason > kLastTradeEnd)
        DecodeGuard::Fail();
}
