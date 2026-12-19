#pragma once

#include <Events/PacketEvent.h>
#include <Structs/GameId.h>

struct World;
struct UpdateEvent;
struct RequestQuestUpdate;
struct RequestWarState;
struct RequestSceneActionDone;

/**
 * @brief Dispatch quest sync messages.
 *
 * This service is currently not in use.
 */
class QuestService
{
public:
    QuestService(World& aWorld, entt::dispatcher& aDispatcher);

private:
    void OnQuestChanges(const PacketEvent<RequestQuestUpdate>& aChanges) noexcept;
    void OnWarState(const PacketEvent<RequestWarState>& acMessage) noexcept;
    /**
     * Tell the rest of the party that a scene's package action is complete in the game that runs its NPC.
     *
     * @param acMessage The scene and the action, from that game.
     */
    void OnSceneActionDone(const PacketEvent<RequestSceneActionDone>& acMessage) noexcept;

    World& m_world;

    entt::scoped_connection m_questUpdateConnection;
    entt::scoped_connection m_warStateConnection;
    entt::scoped_connection m_sceneActionDoneConnection;
    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_joinConnection;
};
