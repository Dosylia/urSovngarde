#pragma once

#include "OverlayClient.hpp"

struct TransportService;

namespace TiltedPhoques
{
struct OverlayRenderHandler;
}

/**
 * @brief Renders the UI overlay.
 */
struct OverlayClient : TiltedPhoques::OverlayClient
{
    OverlayClient(TransportService& aTransport, TiltedPhoques::OverlayRenderHandler* apHandler);
    virtual ~OverlayClient() noexcept;

    bool OnProcessMessageReceived(CefRefPtr<CefBrowser> browser, CefRefPtr<CefFrame> frame, CefProcessId source_process, CefRefPtr<CefProcessMessage> message) override;

    TP_NOCOPYMOVE(OverlayClient);

private:
    void ProcessConnectMessage(CefRefPtr<CefListValue> aEventArgs);
    void ProcessDisconnectMessage();
    void ProcessRevealPlayersMessage();

    /**
     * Pass one of the trade window's calls to the trade service, on the game's thread.
     * tradeInvite (player id), tradeAnswer (accept), tradeOffer ("index:count,..." of the listed stacks), tradeConfirm (accept), tradeCancel.
     *
     * @param acEventName The call's name.
     * @param aEventArgs Its arguments.
     */
    void ProcessTradeMessage(const std::string& acEventName, CefRefPtr<CefListValue> aEventArgs);
    void ProcessChatMessage(CefRefPtr<CefListValue> aEventArgs);
    void ProcessSetTimeCommand(CefRefPtr<CefListValue> aEventArgs);
    void ProcessTeleportMessage(CefRefPtr<CefListValue> aEventArgs);
    void ProcessToggleDebugUI();

    TransportService& m_transport;
};
