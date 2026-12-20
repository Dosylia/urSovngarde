#pragma once

struct World;
struct TransportService;
struct UpdateEvent;

/**
 * @brief Tells the server every 2 s which characters this game has loaded, and as what: its own, a copy or a stand-in.
 * The server hands characters over by these reports, and passes the fight of each one this game runs to the next owner.
 * Each entry also says where the character stands here and its health, which the server compares across games (DriftService).
 */
struct PresenceService
{
    /**
     * Watch the frame's updates, to report on each 2 s mark of the server's clock once the server has accepted this player.
     *
     * @param aWorld The client's world.
     * @param aDispatcher Where the frame's update comes from.
     * @param aTransport The connection to the server, and its clock.
     */
    PresenceService(World& aWorld, entt::dispatcher& aDispatcher, TransportService& aTransport) noexcept;
    ~PresenceService() noexcept = default;

    TP_NOCOPYMOVE(PresenceService);

    //! Games report on the same 2 s marks of the server's clock, so two reports describe one moment.
    static constexpr uint64_t kReportEveryMs = 2000;

protected:
    /**
     * Send the report when the server's clock passes a new mark.
     *
     * @param acEvent The frame's update.
     */
    void OnUpdate(const UpdateEvent& acEvent) noexcept;

private:
    World& m_world;
    TransportService& m_transport;
    //! The last mark of the server's clock reported on, counted in kReportEveryMs.
    uint64_t m_lastMark{};

    entt::scoped_connection m_updateConnection;
};
