#pragma once

struct World;
struct ImguiService;
struct TransportService;
struct UpdateEvent;
struct DisconnectedEvent;
struct NotifyPlayerList;
struct NotifyPartyInfo;
struct NotifyPartyInvite;
struct NotifyPartyJoined;
struct NotifyPartyLeft;
struct NotifyPartyPlugin;
struct NotifyPartyValue;

/**
 * @brief Manages the party of the local player.
 */
struct PartyService
{
    PartyService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransportService) noexcept;
    ~PartyService() = default;

    TP_NOCOPYMOVE(PartyService);

    [[nodiscard]] bool IsInParty() const noexcept { return m_inParty; }
    [[nodiscard]] bool IsLeader() const noexcept { return m_isLeader; }
    [[nodiscard]] uint32_t GetLeaderPlayerId() const noexcept { return m_leaderPlayerId; }

    const Vector<uint32_t>& GetPartyMembers() const noexcept { return m_partyMembers; }
    //! The party's players within 50 m of this one, this one included: what enemies are scaled to (GameplayFormulas::PartyEnemyHealth).
    [[nodiscard]] uint32_t GetPlayersNearby() const noexcept { return m_playersNearby; }
    const Map<uint32_t, String>& GetPlayers() const noexcept { return m_players; }
    /**
     * Find another player's name, as the server's player list says.
     *
     * @param aPlayerId Player id.
     * @param acpUnknown What to say when the player is not in the list.
     * @return The name, or the text for an unknown player.
     */
    String GetPlayerName(uint32_t aPlayerId, const char* acpUnknown) const noexcept
    {
        const auto cName = m_players.find(aPlayerId);
        return cName != m_players.end() ? cName->second : String(acpUnknown);
    }
    //! Whether another player plays flat Skyrim rather than Skyrim VR, as the server's player list says.
    [[nodiscard]] bool IsFlatPlayer(uint32_t aPlayerId) const noexcept { return std::find(m_flatPlayers.begin(), m_flatPlayers.end(), aPlayerId) != m_flatPlayers.end(); }
    Map<uint32_t, uint64_t>& GetInvitations() noexcept { return m_invitations; }

    void CreateParty() const noexcept;
    void LeaveParty() const noexcept;
    void CreateInvite(const uint32_t aPlayerId) const noexcept;
    void AcceptInvite(const uint32_t aInviterId) const noexcept;
    void KickPartyMember(const uint32_t aPlayerId) const noexcept;
    void ChangePartyLeader(const uint32_t aPlayerId) const noexcept;

protected:
    void OnUpdate(const UpdateEvent& acEvent) noexcept;
    void OnDisconnected(const DisconnectedEvent& acEvent) noexcept;
    void OnPlayerList(const NotifyPlayerList& acPlayerList) noexcept;
    /**
     * Take the party's members and leader as the server has them now.
     * A lead that changed hands is announced (PartyLeadChangedEvent), and road encounters follow it.
     *
     * @param acPartyInfo The party as the server has it.
     */
    void OnPartyInfo(const NotifyPartyInfo& acPartyInfo) noexcept;
    void OnPartyInvite(const NotifyPartyInvite& acPartyInvite) noexcept;
    void OnPartyJoined(const NotifyPartyJoined& acPartyJoined) noexcept;
    void OnPartyLeft(const NotifyPartyLeft& acPartyLeft) noexcept;
    void OnPartyPlugin(const NotifyPartyPlugin& acMessage) noexcept;
    void OnPartyValue(const NotifyPartyValue& acMessage) noexcept;

private:
    void DestroyParty() noexcept;
    void CountPlayersNearby() noexcept;
    void SetPlayersNearby(uint32_t aPlayers) noexcept;

    Map<uint32_t, String> m_players;
    Vector<uint32_t> m_flatPlayers;
    Map<uint32_t, uint64_t> m_invitations;
    uint64_t m_nextUpdate{0};

    bool m_inParty = false;
    bool m_isLeader = false;
    uint32_t m_leaderPlayerId;
    Vector<uint32_t> m_partyMembers;
    uint32_t m_playersNearby = 1;

    World& m_world;
    TransportService& m_transport;

    entt::scoped_connection m_updateConnection;
    entt::scoped_connection m_disconnectConnection;
    entt::scoped_connection m_playerListConnection;
    entt::scoped_connection m_partyInfoConnection;
    entt::scoped_connection m_partyInviteConnection;
    entt::scoped_connection m_partyJoinedConnection;
    entt::scoped_connection m_partyLeftConnection;
    entt::scoped_connection m_partyPluginConnection;
    entt::scoped_connection m_partyValueConnection;
};
