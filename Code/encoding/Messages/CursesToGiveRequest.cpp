#include <Messages/CursesToGiveRequest.h>

/**
 * Write the message's fields after its opcode.
 *
 * @param aWriter Where the message is written.
 */
void CursesToGiveRequest::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(Curses, 8);
}

/**
 * Read the message's fields, as SerializeRaw wrote them.
 *
 * @param aReader Where the message is read from.
 */
void CursesToGiveRequest::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    uint64_t curses = 0;
    aReader.ReadBits(curses, 8);
    Curses = static_cast<CurseGiftSet>(curses);
}
