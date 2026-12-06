#include <Messages/NotifyCursesToGive.h>

/**
 * Write the message's fields after its opcode.
 *
 * @param aWriter Where the message is written.
 */
void NotifyCursesToGive::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    TiltedPhoques::Serialization::WriteVarInt(aWriter, PlayerId);
    aWriter.WriteBits(Curses, 8);
}

/**
 * Read the message's fields, as SerializeRaw wrote them.
 *
 * @param aReader Where the message is read from.
 */
void NotifyCursesToGive::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    PlayerId = TiltedPhoques::Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    uint64_t curses = 0;
    aReader.ReadBits(curses, 8);
    Curses = static_cast<CurseGiftSet>(curses);
}
