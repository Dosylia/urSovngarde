#include <Messages/NotifyCurseGift.h>

/**
 * Write the message's fields after its opcode.
 *
 * @param aWriter Where the message is written.
 */
void NotifyCurseGift::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    WriteCurseGiftFields(aWriter, PlayerId, Kind, Step);
}

/**
 * Read the message's fields, as SerializeRaw wrote them.
 *
 * @param aReader Where the message is read from.
 */
void NotifyCurseGift::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    ReadCurseGiftFields(aReader, PlayerId, Kind, Step);
}
