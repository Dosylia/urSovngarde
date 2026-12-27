#include <World.h>
#include <Components.h>
#include <Actor.h>
#include <PlayerCharacter.h>
#include <Games/ActorExtension.h>

namespace Utils
{

std::optional<uint32_t> GetServerId(entt::entity aEntity) noexcept
{
    const auto* pLocalComponent = World::Get().try_get<LocalComponent>(aEntity);
    const auto* pRemoteComponent = World::Get().try_get<RemoteComponent>(aEntity);
    const auto* pObjectComponent = World::Get().try_get<ObjectComponent>(aEntity);

    uint32_t serverId = -1;
    if (pLocalComponent)
        serverId = pLocalComponent->Id;
    else if (pRemoteComponent)
        serverId = pRemoteComponent->Id;
    else if (pObjectComponent)
        serverId = pObjectComponent->Id;
    else
    {
        const auto* pFormIdComponent = World::Get().try_get<FormIdComponent>(aEntity);
        spdlog::debug("{}: This entity has neither a local or remote component: {:X}, form id: {:X}", __FUNCTION__, to_integral(aEntity), pFormIdComponent ? pFormIdComponent->Id : 0);
        return std::nullopt;
    }

    return {serverId};
}

std::optional<entt::entity> FindEntityByServerId(const uint32_t aServerId) noexcept
{
    const auto localView = World::Get().view<LocalComponent>();
    const auto localIt = std::find_if(
        localView.begin(), localView.end(),
        [localView, aServerId](const entt::entity aEntity) { return localView.get<LocalComponent>(aEntity).Id == aServerId; });
    if (localIt != localView.end())
        return *localIt;

    const auto remoteView = World::Get().view<RemoteComponent>();
    const auto remoteIt = std::find_if(
        remoteView.begin(), remoteView.end(),
        [remoteView, aServerId](const entt::entity aEntity) { return remoteView.get<RemoteComponent>(aEntity).Id == aServerId; });
    if (remoteIt != remoteView.end())
        return *remoteIt;

    const auto objectView = World::Get().view<ObjectComponent>();
    const auto objectIt = std::find_if(
        objectView.begin(), objectView.end(),
        [objectView, aServerId](const entt::entity aEntity) { return objectView.get<ObjectComponent>(aEntity).Id == aServerId; });
    if (objectIt != objectView.end())
        return *objectIt;

    return std::nullopt;
}

std::optional<ActorOwnershipToken> GetLocalOwnershipToken(const uint32_t aFormId) noexcept
{
    auto view = World::Get().view<FormIdComponent, LocalComponent>();
    const auto it = std::find_if(view.begin(), view.end(), [view, aFormId](const entt::entity aEntity) { return view.get<FormIdComponent>(aEntity).Id == aFormId; });
    if (it == view.end())
        return std::nullopt;

    const auto& localComponent = view.get<LocalComponent>(*it);
    if (localComponent.OwnershipEpoch == 0)
        return std::nullopt;

    return ActorOwnershipToken{localComponent.Id, localComponent.OwnershipEpoch};
}

std::optional<ActorOwnershipToken> GetRemoteOwnershipToken(const uint32_t aFormId) noexcept
{
    auto view = World::Get().view<FormIdComponent, RemoteComponent>();
    const auto it = std::find_if(view.begin(), view.end(), [view, aFormId](const entt::entity aEntity) { return view.get<FormIdComponent>(aEntity).Id == aFormId; });
    if (it == view.end())
        return std::nullopt;

    const auto& remoteComponent = view.get<RemoteComponent>(*it);
    if (remoteComponent.OwnershipEpoch == 0)
        return std::nullopt;

    return ActorOwnershipToken{remoteComponent.Id, remoteComponent.OwnershipEpoch};
}

std::optional<ActorOwnershipToken> GetBodyTakeToken(const Actor* apBody, const NiPoint3* apDropAt) noexcept
{
    // Dead, not dying: a dying body's drop is its death drop, which every game makes for itself.
    if (!apBody || !apBody->actorState.IsDead())
        return std::nullopt;

    // A non-player's body this game does not run; its own bodies already send their changes.
    const ActorExtension* pExtension = const_cast<Actor*>(apBody)->GetExtension();
    if (!pExtension || !pExtension->IsRemote() || pExtension->IsPlayer())
        return std::nullopt;

    // Within this player's reach, so taken by them rather than by something else in the world.
    constexpr float cReach = 400.f;
    const PlayerCharacter* pPlayer = PlayerCharacter::Get();
    if (!pPlayer)
        return std::nullopt;
    const glm::vec3 cAt = apDropAt ? static_cast<glm::vec3>(*apDropAt) : static_cast<glm::vec3>(apBody->position);
    if (glm::distance(cAt, static_cast<glm::vec3>(pPlayer->position)) > cReach)
        return std::nullopt;

    return GetRemoteOwnershipToken(apBody->formID);
}

/**
 * Find another player's character in this game.
 *
 * @param aWorld The mod's world, which knows the players' characters.
 * @param aPlayerId The player's id on the server.
 * @return The character, or null when that player has none here.
 */
Actor* FindPlayerActor(World& aWorld, const uint32_t aPlayerId) noexcept
{
    auto view = aWorld.view<FormIdComponent, PlayerComponent>();
    for (const auto cEntity : view)
    {
        if (view.get<PlayerComponent>(cEntity).Id == aPlayerId)
            return Cast<Actor>(TESForm::GetById(view.get<FormIdComponent>(cEntity).Id));
    }
    return nullptr;
}

void ShowHudMessage(const TiltedPhoques::String& acMessage)
{
    using TShowHudMessage = void(const char*, const char*, bool);

    POINTER_SKYRIMSE(TShowHudMessage, s_showHudMessage, 52933, 52050);

    s_showHudMessage(acMessage.c_str(), nullptr, false);
}

/**
 * Show one of the mod's lines on the HUD, with the mod's name in front, as "urSovngarde: ...".
 *
 * @param acText The line, without the mod's name.
 */
void ShowModHudMessage(const TiltedPhoques::String& acText)
{
    ShowHudMessage(TiltedPhoques::String("urSovngarde: ") + acText);
}

} // namespace Utils
