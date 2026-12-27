#include <Messages/NotifyTradeHandOver.h>

#include <DecodeGuard.h>
#include <Messages/ByteEnum.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write the trade, the token, the step and its items.
 *
 * @param aWriter Where the message goes.
 */
void NotifyTradeHandOver::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, TradeId);
    Serialization::WriteVarInt(aWriter, Token);
    ByteEnum::Write(aWriter, Step);
    Items.Serialize(aWriter);
}

/**
 * Read the trade, the token, the step and its items.
 *
 * @param aReader Where the message comes from.
 */
void NotifyTradeHandOver::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    TradeId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    Token = Serialization::ReadVarInt(aReader);
    Step = ByteEnum::Read<HandOverStep>(aReader);
    if (Step > kLastHandOverStep)
        DecodeGuard::Fail();
    Items.Deserialize(aReader);
}
