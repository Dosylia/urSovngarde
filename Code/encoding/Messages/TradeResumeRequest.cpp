#include <Messages/TradeResumeRequest.h>

#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write the token.
 *
 * @param aWriter Where the message goes.
 */
void TradeResumeRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Token);
}

/**
 * Read the token.
 *
 * @param aReader Where the message comes from.
 */
void TradeResumeRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Token = Serialization::ReadVarInt(aReader);
}
