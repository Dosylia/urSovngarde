#include <Messages/TradeHandOverReport.h>

#include <DecodeGuard.h>
#include <Messages/ByteEnum.h>
#include <TiltedCore/Serialization.hpp>

using TiltedPhoques::Serialization;

/**
 * Write the token and the report.
 *
 * @param aWriter Where the message goes.
 */
void TradeHandOverReport::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Token);
    ByteEnum::Write(aWriter, Report);
}

/**
 * Read the token and the report.
 *
 * @param aReader Where the message comes from.
 */
void TradeHandOverReport::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Token = Serialization::ReadVarInt(aReader);
    Report = ByteEnum::Read<HandOverReport>(aReader);
    if (Report > kLastHandOverReport)
        DecodeGuard::Fail();
}
