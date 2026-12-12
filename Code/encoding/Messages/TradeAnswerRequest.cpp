#include <Messages/TradeAnswerRequest.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write who asked and the answer.
 *
 * @param aWriter Where the message goes.
 */
void TradeAnswerRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, InviterId);
    Serialization::WriteBool(aWriter, Accept);
}

/**
 * Read who asked and the answer.
 *
 * @param aReader Where the message comes from.
 */
void TradeAnswerRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    InviterId = static_cast<uint32_t>(Serialization::ReadVarInt(aReader) & 0xFFFFFFFF);
    Accept = Serialization::ReadBool(aReader);
}
