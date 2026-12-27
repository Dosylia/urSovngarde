#pragma once

#include "Message.h"
#include <Structs/GameId.h>

/**
 * A scene's package action is complete in the game of the party member that runs its NPC.
 */
struct NotifySceneActionDone final : ServerMessage
{
    static constexpr ServerOpcode Opcode = kNotifySceneActionDone;

    /**
     * Make an empty message.
     */
    NotifySceneActionDone()
        : ServerMessage(Opcode)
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
    bool operator==(const NotifySceneActionDone& acRhs) const noexcept
    {
        return GetOpcode() == acRhs.GetOpcode() && SceneId == acRhs.SceneId && ActionIndex == acRhs.ActionIndex;
    }

    GameId SceneId{};
    uint32_t ActionIndex{}; // the action's index in the scene's record, the same in every game
};
