#pragma once

#include <chrono>

struct ServerMessage;
struct Player
{
    Player(ConnectionId_t aConnectionId);
    ~Player() noexcept = default;

    Player(Player&&) noexcept;
    Player& operator=(Player&&) noexcept = default;

    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    [[nodiscard]] uint32_t GetId() const noexcept { return m_id; }
    [[nodiscard]] ConnectionId_t GetConnectionId() const noexcept { return m_connectionId; }
    [[nodiscard]] std::optional<entt::entity> GetCharacter() const noexcept { return m_character; }
    [[nodiscard]] PartyComponent& GetParty() noexcept { return m_party; }
    [[nodiscard]] const PartyComponent& GetParty() const noexcept { return m_party; }
    [[nodiscard]] const String& GetUsername() const noexcept { return m_username; }
    [[nodiscard]] const String& GetEndPoint() const noexcept { return m_endpoint; }
    [[nodiscard]] const uint64_t GetDiscordId() const noexcept { return m_discordId; }
    [[nodiscard]] const uint32_t GetStringCacheId() const noexcept { return m_stringCacheId; }
    [[nodiscard]] const uint16_t GetLevel() const noexcept { return m_level; }

    [[nodiscard]] CellIdComponent& GetCellComponent() noexcept;
    [[nodiscard]] const CellIdComponent& GetCellComponent() const noexcept;
    [[nodiscard]] QuestLogComponent& GetQuestLogComponent() noexcept;
    [[nodiscard]] const QuestLogComponent& GetQuestLogComponent() const noexcept;

    void SetDiscordId(uint64_t aDiscordId) noexcept;
    void SetEndpoint(String aEndpoint) noexcept;
    void SetUsername(String aUsername) noexcept;
    void SetMods(Vector<String> aMods) noexcept;
    [[nodiscard]] const Vector<String>& GetMods() const noexcept { return m_mods; }
    //! The server mod ids of the plugins this player's game has, as it said when connecting.
    [[nodiscard]] const Vector<uint16_t>& GetModIds() const noexcept { return m_modIds; }
    //! The plugins of its game that add or change NPCs (RequestNpcPlugins); empty until it says.
    void SetNpcPlugins(Vector<String> aPlugins) noexcept { m_npcPlugins = std::move(aPlugins); }
    [[nodiscard]] const Vector<String>& GetNpcPlugins() const noexcept { return m_npcPlugins; }
    void SetModIds(Vector<uint16_t> aModIds) noexcept;
    void SetCharacter(entt::entity aCharacter) noexcept;
    void SetStringCacheId(uint32_t aStringCacheId) noexcept;
    // TODO(cosideci): update on level up
    void SetLevel(uint16_t aLevel) noexcept;

    void SetCellComponent(const CellIdComponent& aCellComponent) noexcept;

    // For the public server page (PublicStatusService): the player's reported place, and whether they hid from the page.
    [[nodiscard]] const String& GetPlace() const noexcept { return m_place; }
    void SetPlace(String aPlace) noexcept { m_place = std::move(aPlace); }
    [[nodiscard]] bool IsHiddenFromPublicPage() const noexcept { return m_hiddenFromPublicPage; }
    void SetHiddenFromPublicPage(bool aHidden) noexcept { m_hiddenFromPublicPage = aHidden; }
    // Whether the player plays flat Skyrim rather than Skyrim VR, as its game said when connecting.
    [[nodiscard]] bool IsFlat() const noexcept { return m_flat; }
    void SetFlat(bool aFlat) noexcept { m_flat = aFlat; }
    //! A watcher has no character (the session recorder): it is never in a party, a sleep vote or the choice of an NPC's owner.
    [[nodiscard]] bool IsWatcher() const noexcept { return m_watcher; }
    void SetWatcher(bool aWatcher) noexcept { m_watcher = aWatcher; }

    void Send(const ServerMessage& acServerMessage, TiltedPhoques::EPacketFlags aFlags = TiltedPhoques::kReliable) const;
    // For voice: a lost packet is a short gap, never a delay behind a resend.
    void SendUnreliable(const ServerMessage& acServerMessage) const;

    // Voice turned on in this player's urSovngarde menu (VoiceStateRequest); off, they neither speak nor hear.
    [[nodiscard]] bool IsVoiceEnabled() const noexcept { return m_voiceEnabled; }
    void SetVoiceEnabled(bool aEnabled) noexcept { m_voiceEnabled = aEnabled; }

    // When the last movement snapshot came from this client.
    // A paused game sends none, so its actors go to nearby players meanwhile.
    [[nodiscard]] std::chrono::steady_clock::time_point GetLastMovementAt() const noexcept { return m_lastMovementAt; }
    void MarkMovement() noexcept { m_lastMovementAt = std::chrono::steady_clock::now(); }

    // When this player last entered a cell from elsewhere (a load, a door, a fast travel), not a walk between cells.
    [[nodiscard]] std::chrono::steady_clock::time_point GetLastCellEnterAt() const noexcept { return m_lastCellEnterAt; }
    void MarkCellEnter() noexcept { m_lastCellEnterAt = std::chrono::steady_clock::now(); }

    // The cell component's centre is that of the game's loaded cells, which trails the cell the player stands in by up to one.
    // Something the player does happens here; whether another game has it loaded goes by that game's cell component.
    [[nodiscard]] CellIdComponent GetStandingCell() const noexcept { return CellIdComponent{m_cell.Cell, m_cell.WorldSpaceId, m_standing}; }
    void SetStandingCoords(const GridCellCoords& acCoords) noexcept { m_standing = acCoords; }

private:
    uint32_t m_id{0};
    ConnectionId_t m_connectionId;
    std::optional<entt::entity> m_character;
    Vector<String> m_mods;
    Vector<uint16_t> m_modIds;
    Vector<String> m_npcPlugins;
    uint64_t m_discordId{0};
    String m_endpoint;
    String m_username;
    PartyComponent m_party;
    QuestLogComponent m_questLog;
    CellIdComponent m_cell;
    GridCellCoords m_standing{};
    uint32_t m_stringCacheId{0};
    uint16_t m_level{0};
    std::chrono::steady_clock::time_point m_lastMovementAt{};
    std::chrono::steady_clock::time_point m_lastCellEnterAt{};
    String m_place;
    bool m_hiddenFromPublicPage{false};
    bool m_flat{false};
    bool m_watcher{false};
    bool m_voiceEnabled{false};
};
