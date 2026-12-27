#include "PlayerManager.h"
#include "Player.h"

static PlayerManager* s_pInstance = nullptr;

PlayerManager::PlayerManager()
{
    s_pInstance = this;
}

PlayerManager::~PlayerManager() noexcept
{
    s_pInstance = nullptr;
}

PlayerManager* PlayerManager::Get() noexcept
{
    if (!s_pInstance)
    {
        spdlog::error("Invalid access to playermanager");
        return nullptr;
    }

    return s_pInstance;
}

Player* PlayerManager::Create(ConnectionId_t aConnectionId) noexcept
{
    const auto itor = m_players.find(aConnectionId);
    if (itor == std::end(m_players))
    {
        const auto [insertedItor, inserted] = m_players.emplace(aConnectionId, MakeUnique<Player>(aConnectionId));
        if (inserted)
        {
            return insertedItor.value().get();
        }
    }

    return nullptr;
}

void PlayerManager::Remove(Player* apPlayer) noexcept
{
    m_players.erase(apPlayer->GetConnectionId());
}

Player* PlayerManager::GetByConnectionId(ConnectionId_t aConnectionId) noexcept
{
    const auto itor = m_players.find(aConnectionId);
    if (itor != std::end(m_players))
    {
        return itor.value().get();
    }

    return nullptr;
}

Player const* PlayerManager::GetByConnectionId(ConnectionId_t aConnectionId) const noexcept
{
    const auto itor = m_players.find(aConnectionId);
    if (itor != std::end(m_players))
    {
        return itor.value().get();
    }

    return nullptr;
}

Player* PlayerManager::GetById(uint32_t aId) noexcept
{
    auto itor = std::begin(m_players);
    const auto end = std::end(m_players);

    for (; itor != end; ++itor)
        if (itor.value()->GetId() == aId)
            return itor.value().get();

    return nullptr;
}

Player const* PlayerManager::GetById(uint32_t aId) const noexcept
{
    auto itor = std::begin(m_players);
    const auto end = std::end(m_players);

    for (; itor != end; ++itor)
        if (itor.value()->GetId() == aId)
            return itor.value().get();

    return nullptr;
}

Player* PlayerManager::GetByUsername(const String& acUsername) const noexcept
{
    auto itor = std::begin(m_players);
    const auto end = std::end(m_players);

    for (; itor != end; ++itor)
        if (itor.value()->GetUsername() == acUsername)
            return itor.value().get();

    return nullptr;
}

Player const* PlayerManager::GetByUsername(const String& acUsername) noexcept
{
    auto itor = std::begin(m_players);
    const auto end = std::end(m_players);

    for (; itor != end; ++itor)
        if (itor.value()->GetUsername() == acUsername)
            return itor.value().get();

    return nullptr;
}

uint32_t PlayerManager::Count() const noexcept
{
    return static_cast<uint32_t>(m_players.size());
}

/**
 * List the server ids of every connected player who plays, loading ones and those in the main menu included: watchers left out.
 *
 * @param apLeaving A player who is disconnecting, still listed, and must not count; null when nobody is.
 * @return Their server ids.
 */
std::vector<uint32_t> PlayerManager::ListPlayingIds(const Player* apLeaving) const noexcept
{
    std::vector<uint32_t> ids;
    for (const auto& [cConnectionId, cpPlayer] : m_players)
    {
        if (cpPlayer.get() != apLeaving && !cpPlayer->IsWatcher())
            ids.push_back(cpPlayer->GetId());
    }
    return ids;
}
