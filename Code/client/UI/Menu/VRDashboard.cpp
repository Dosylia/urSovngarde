#include <TiltedOnlinePCH.h>

#ifdef SKYRIMVR

#include <UI/Menu/VRDashboard.h>
#include <UI/Menu/VRPage.h>
#include <UI/Menu/PageInput.h>
#include <UI/OverlayDevice.h>

#include <Services/OverlayService.h>
#include <Services/MenuService.h>
#include <Games/Skyrim/VR/VRRuntime.h>
#include <World.h>
#include <Helpers/EmbeddedPicture.h>
#include <Helpers/SafeRelease.h>

#include <OverlayClient.hpp>

#include <openvr/openvr.h>

#include <d3d11.h>

/**
 * Remove the tab from SteamVR and release its picture.
 */
VRDashboard::~VRDashboard()
{
    if (m_pOverlay && m_handle)
        m_pOverlay->DestroyOverlay(m_handle);

    SafeRelease(m_pTexture);
}

/**
 * Keep the tab going: set it up once SteamVR is ready, send it new pictures of the page, and pass its input to the page.
 * Main thread, every frame.
 *
 * @param aOverlay The overlay service, which owns the page's browser.
 * @param aPage The menu page as pictures.
 */
void VRDashboard::Update(OverlayService& aOverlay, VRPage& aPage) noexcept
{
    if (m_failed)
        return;
    if (!m_initialized && !TryToStart())
        return;

    ProcessEvents(aOverlay, aPage);
    if (m_visible)
        UploadFrame(aPage);
    ForwardKeyboardRequest(aPage);
}

/**
 * Set the tab up, trying again every 2 seconds while OpenVR comes up, and giving up after 10 tries.
 *
 * @return True once the tab is ready.
 */
bool VRDashboard::TryToStart() noexcept
{
    // OpenComposite has no dashboard to put the menu on.
    if (VRRuntime::IsOpenComposite())
    {
        m_failed = true;
        return false;
    }

    // OpenVR can come up after the first frames.
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow < m_nextStartAttempt)
        return false;
    m_nextStartAttempt = cNow + std::chrono::seconds(2);

    m_initialized = InitializeOverlay();
    if (!m_initialized && ++m_startAttempts >= 10)
    {
        spdlog::error("VRDashboard: giving up, the Skyrim Together menu is not available in the headset");
        m_failed = true;
    }
    return m_initialized;
}

/**
 * Set the tab up: SteamVR's parts, a graphics device on the headset's GPU, the shared picture, and the tab itself.
 *
 * @return True when everything was made.
 */
bool VRDashboard::InitializeOverlay() noexcept
{
    int error = 0;
    const void* cpSystem = VRRuntime::GetOpenVRInterface(vr::IVRSystem_Version, &error);
    m_pOverlay = VRRuntime::GetOpenVROverlay();
    if (!cpSystem || !m_pOverlay)
    {
        spdlog::warn("VRDashboard: OpenVR interfaces unavailable (error {})", error);
        return false;
    }

    if (!OverlayDevice::Make() || !MakeSharedPicture() || !CreateTab())
        return false;

    spdlog::info("VRDashboard: Skyrim Together dashboard overlay created");
    return true;
}

/**
 * Make the picture SteamVR shows in the tab, shared so SteamVR can open it from its own process.
 *
 * @return True when the picture is there, made now or by an earlier try.
 */
bool VRDashboard::MakeSharedPicture() noexcept
{
    // Made once: a later try after another step failed keeps it.
    // Its format is the one the browser paints in.
    if (!m_pTexture)
        m_pTexture = OverlayDevice::MakePicture(VRPage::kWidth, VRPage::kHeight, DXGI_FORMAT_B8G8R8A8_UNORM);
    if (!m_pTexture)
        spdlog::error("VRDashboard: could not create the overlay texture");
    return m_pTexture != nullptr;
}

/**
 * Create the dashboard tab, with its size, its mouse input, and its icon.
 *
 * @return True when SteamVR created the tab.
 */
bool VRDashboard::CreateTab() noexcept
{
    const auto cError = m_pOverlay->CreateDashboardOverlay("skyrimtogether.menu", "urSovngarde", &m_handle, &m_thumbnailHandle);
    if (cError != vr::VROverlayError_None)
    {
        spdlog::error("VRDashboard: CreateDashboardOverlay failed ({})", static_cast<int>(cError));
        return false;
    }

    m_pOverlay->SetOverlayWidthInMeters(m_handle, 2.5f);

    // SteamVR's laser works the tab like a mouse, in the page's own pixels.
    m_pOverlay->SetOverlayInputMethod(m_handle, vr::VROverlayInputMethod_Mouse);
    const vr::HmdVector2_t cMouseScale{{static_cast<float>(VRPage::kWidth), static_cast<float>(VRPage::kHeight)}};
    m_pOverlay->SetOverlayMouseScale(m_handle, &cMouseScale);
    m_pOverlay->SetOverlayFlag(m_handle, vr::VROverlayFlags_SendVRSmoothScrollEvents, true);

    SetTabIcon();
    return true;
}

/**
 * Give the tab urSovngarde's icon, the same picture as the players' launcher, built into urSovngarde.exe.
 * Without it the tab still works, with SteamVR's own default icon.
 */
void VRDashboard::SetTabIcon() noexcept
{
    std::optional<EmbeddedPicture::Picture> icon = EmbeddedPicture::Load(L"URSOVNGARDE_ICON");
    if (!icon)
    {
        spdlog::warn("VRDashboard: the urSovngarde icon could not be read; the tab shows SteamVR's default icon");
        return;
    }
    const auto cError = m_pOverlay->SetOverlayRaw(m_thumbnailHandle, icon->Rgba.data(), icon->Width, icon->Height, 4);
    spdlog::info("VRDashboard: tab icon set, {}x{} (result {})", icon->Width, icon->Height, static_cast<int>(cError));
}

/**
 * Send SteamVR the newest picture of the page, when there is one it has not had.
 *
 * @param aPage The menu page as pictures.
 */
void VRDashboard::UploadFrame(VRPage& aPage) noexcept
{
    uint32_t contentPercent = 0;
    if (!aPage.CopyOverPanelIfNewer(m_pictureVersion, m_pixels, contentPercent))
        return;

    const int cResult = OverlayDevice::SendPicture(m_handle, m_pTexture, m_pixels.data(), VRPage::kWidth);

    if (m_logNextUpload)
    {
        m_logNextUpload = false;
        spdlog::info("VRDashboard: page frame sent to SteamVR (result {}), {}% of the page has content", cResult, contentPercent);
    }
}

/**
 * Pass the tab's events to the page and the menu: mouse, scroll, typed text, and the tab being opened or closed.
 *
 * @param aOverlay The overlay service, which owns the page's browser.
 * @param aPage The menu page as pictures.
 */
void VRDashboard::ProcessEvents(OverlayService& aOverlay, VRPage& aPage) noexcept
{
    OverlayApp* pApp = aOverlay.GetOverlayApp();

    vr::VREvent_t event{};
    while (m_pOverlay->PollNextOverlayEvent(m_handle, &event, sizeof(event)))
    {
        switch (event.eventType)
        {
        case vr::VREvent_MouseMove:
        case vr::VREvent_MouseButtonDown:
        case vr::VREvent_MouseButtonUp:
        {
            // OpenVR mouse coordinates start at the bottom left, the page's at the top left.
            m_mouseX = static_cast<uint16_t>(std::clamp(event.data.mouse.x, 0.f, static_cast<float>(VRPage::kWidth - 1)));
            m_mouseY = static_cast<uint16_t>(std::clamp(VRPage::kHeight - event.data.mouse.y, 0.f, static_cast<float>(VRPage::kHeight - 1)));

            if (event.eventType == vr::VREvent_MouseMove)
            {
                PageInput::MouseMove(pApp, m_mouseX, m_mouseY);
                break;
            }
            const auto cButton = event.data.mouse.button == vr::VRMouseButton_Right ? PageInput::Button::kRight : PageInput::Button::kLeft;
            if (event.eventType == vr::VREvent_MouseButtonUp)
                PageInput::MouseUp(pApp, m_mouseX, m_mouseY, cButton);
            else
                PageInput::MouseDown(pApp, m_mouseX, m_mouseY, cButton);
            break;
        }
        // OpenVR scrolls in notches, the page in wheel units.
        case vr::VREvent_ScrollSmooth: PageInput::MouseWheel(pApp, m_mouseX, m_mouseY, static_cast<int16_t>(event.data.scroll.ydelta * PageInput::kWheelNotch)); break;
        case vr::VREvent_KeyboardCharInput:
            PageInput::Text(pApp, event.data.keyboard.cNewInput, strnlen(event.data.keyboard.cNewInput, sizeof(event.data.keyboard.cNewInput)));
            break;
        case vr::VREvent_OverlayShown:
            spdlog::info("VRDashboard: tab opened (in game: {})", aOverlay.GetInGame());
            m_visible = true;
            m_logNextUpload = true;
            aPage.SetShownBy(VRPage::kDashboard, true);
            World::Get().ctx().at<MenuService>().Open(MenuSurface::kDashboard);
            break;
        case vr::VREvent_OverlayHidden:
            m_visible = false;
            aPage.SetShownBy(VRPage::kDashboard, false);
            World::Get().ctx().at<MenuService>().CloseOn(MenuSurface::kDashboard);
            break;
        default: break;
        }
    }
}

/**
 * Show SteamVR's keyboard when a text field on the page asks for one while the tab is open, and hide it when asked.
 *
 * @param aPage The menu page, which holds the field's request.
 */
void VRDashboard::ForwardKeyboardRequest(VRPage& aPage) noexcept
{
    // SteamVR's keyboard belongs to the tab; a request while the tab is closed is dropped, as the in-game panel uses the page's own keyboard.
    const VRPage::KeyboardRequest cRequest = aPage.TakeKeyboardRequest();
    if (cRequest == VRPage::KeyboardRequest::kShow && m_visible)
        m_pOverlay->ShowKeyboardForOverlay(m_handle, vr::k_EGamepadTextInputModeNormal, vr::k_EGamepadTextInputLineModeSingleLine, vr::KeyboardFlag_Minimal, "Skyrim Together", 256, "", 0);
    else if (cRequest == VRPage::KeyboardRequest::kHide)
        m_pOverlay->HideKeyboard();
}

#endif
