#pragma once

#include "Message.h"
#include <Structs/GameId.h>

/**
 * A scene's package action is complete in the game that runs its NPC.
 * A package completes only in that game, so without this the other games' copies of the scene wait in its phase for good.
 */
struct RequestSceneActionDone final : ClientMessage
{
    static constexpr ClientOpcode Opcode = kRequestSceneActionDone;

    /**
     * Make an empty message.
     */
    RequestSceneActionDone()
        : ClientMessage(Opcode)
    {
    }

    /**
     * Write the scene and the action.
     *
     * @param aWriter Where the message goes.
     */
    void SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept override;

    /**
     * Read the scene and the action.
     *
     * @param aReader Where the message comes from.
     */
    void DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept override;

    /**
     * Compare two messages field by field.
     *
     * @param acRhs The other message.
     * @return True when both say the same thing.
     */
    bool operator==(const RequestSceneActionDone& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && SceneId == acRhs.SceneId && ActionIndex == acRhs.ActionIndex;
    }

    GameId SceneId{};
    uint32_t ActionIndex{}; // the action's index in the scene's record, the same in every game
};
