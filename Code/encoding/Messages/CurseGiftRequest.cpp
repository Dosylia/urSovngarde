#include <Messages/CurseGiftRequest.h>

/**
 * Write the message's fields after its opcode.
 *
 * @param aWriter Where the message is written.
 */
void CurseGiftRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    WriteCurseGiftFields(aWriter, PlayerId, Kind, Step);
}

/**
 * Read the message's fields, as SerializeRaw wrote them.
 *
 * @param aReader Where the message is read from.
 */
void CurseGiftRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    ReadCurseGiftFields(aReader, PlayerId, Kind, Step);
}
