#include "Player.h"
#include <GameServer.h>

static uint32_t GenerateId()
{
    // NOTE(Vince): Start counting like a MAD man at 1, so we can pass this value to lua without
    // having to add 1 to it
    static constinit std::atomic<uint32_t> s_counter{1};
    return s_counter.fetch_add(1);
}

Player::Player(ConnectionId_t aConnectionId)
    : m_id(GenerateId())
    , m_connectionId(aConnectionId)
{
}

Player::Player(Player&& aRhs) noexcept
    : m_id{std::exchange(aRhs.m_id, 0)}
    , m_connectionId{std::exchange(aRhs.m_connectionId, 0)}
    , m_character{std::exchange(aRhs.m_character, std::nullopt)}
    , m_mods{std::exchange(aRhs.m_mods, {})}
    , m_modIds{std::exchange(aRhs.m_modIds, {})}
    , m_npcPlugins{std::exchange(aRhs.m_npcPlugins, {})}
    , m_discordId{std::exchange(aRhs.m_discordId, 0)}
    , m_endpoint{std::exchange(aRhs.m_endpoint, {})}
    , m_username{std::exchange(aRhs.m_username, {})}
    , m_party{std::exchange(aRhs.m_party, {})}
    , m_questLog{std::exchange(aRhs.m_questLog, {})}
    , m_cell{std::exchange(aRhs.m_cell, {})}
    , m_standing{aRhs.m_standing}
    , m_place{std::exchange(aRhs.m_place, {})}
    , m_hiddenFromPublicPage{aRhs.m_hiddenFromPublicPage}
    , m_flat{aRhs.m_flat}
    , m_watcher{aRhs.m_watcher}
{
}

CellIdComponent& Player::GetCellComponent() noexcept
{
    return m_cell;
}

const CellIdComponent& Player::GetCellComponent() const noexcept
{
    return m_cell;
}

QuestLogComponent& Player::GetQuestLogComponent() noexcept
{
    return m_questLog;
}

const QuestLogComponent& Player::GetQuestLogComponent() const noexcept
{
    return m_questLog;
}

void Player::SetDiscordId(uint64_t aDiscordId) noexcept
{
    m_discordId = aDiscordId;
}

void Player::SetEndpoint(String aEndpoint) noexcept
{
    m_endpoint = std::move(aEndpoint);
}

void Player::SetUsername(String aUsername) noexcept
{
    // Strips control characters, which would split log lines and reach the public server page; UTF-8 letters stay.
    String clean;
    for (const char c : aUsername)
    {
        const auto byte = static_cast<unsigned char>(c);
        if (byte >= 0x20 && byte != 0x7F)
            clean += c;
    }
    while (!clean.empty() && clean.back() == ' ')
        clean.pop_back();
    while (!clean.empty() && clean.front() == ' ')
        clean.erase(clean.begin());
    if (clean.empty())
        clean = "Player";

    m_username = std::move(clean);
}

void Player::SetMods(Vector<String> aMods) noexcept
{
    m_mods = std::move(aMods);
}

void Player::SetModIds(Vector<uint16_t> aModIds) noexcept
{
    m_modIds = std::move(aModIds);
}

void Player::SetCharacter(entt::entity aCharacter) noexcept
{
    m_character = aCharacter;
}

void Player::SetStringCacheId(uint32_t aStringCacheId) noexcept
{
    m_stringCacheId = aStringCacheId;
}

void Player::SetLevel(uint16_t aLevel) noexcept
{
    m_level = aLevel;
}

void Player::SetCellComponent(const CellIdComponent& aCellComponent) noexcept
{
    m_cell = aCellComponent;
}

void Player::Send(const ServerMessage& acServerMessage, TiltedPhoques::EPacketFlags aFlags) const
{
    GameServer::Get()->Send(GetConnectionId(), acServerMessage, aFlags);
}

void Player::SendUnreliable(const ServerMessage& acServerMessage) const
{
    GameServer::Get()->SendUnreliable(GetConnectionId(), acServerMessage);
}
