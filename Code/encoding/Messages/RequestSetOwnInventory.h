#pragma once

#include "Message.h"

#include <Structs/Inventory.h>

/**
 * After loading a save, a game sends the server everything its player carries.
 * A load sends no inventory changes, so the server would otherwise keep listing what the player had before it.
 */
struct RequestSetOwnInventory final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestSetOwnInventory;

    /**
     * Make the message, to be filled with what the player carries.
     */
    RequestSetOwnInventory()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the inventory.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the inventory.
     *
     * @param aReader Where the message comes from.
     */
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    /**
     * Compare two messages.
     *
     * @param acRhs The other message.
     * @return True when both carry the same inventory.
     */
    bool operator==(const RequestSetOwnInventory& acRhs) const noexcept { return GetOpcode() == acRhs.GetOpcode() && Content == acRhs.Content; }

    Inventory Content{};
};
