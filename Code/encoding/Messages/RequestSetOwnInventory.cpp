#include <Messages/RequestSetOwnInventory.h>

/**
 * Write the inventory.
 *
 * @param aWriter Where the message goes.
 */
void RequestSetOwnInventory::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Content.Serialize(aWriter);
}

/**
 * Read the inventory.
 *
 * @param aReader Where the message comes from.
 */
void RequestSetOwnInventory::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);

    Content.Deserialize(aReader);
}
