#include <TiltedOnlinePCH.h>

#ifdef SKYRIMVR

#include <UI/OverlayDevice.h>

#include <Games/Skyrim/VR/VRRuntime.h>

#include <openvr/openvr.h>

#include <d3d11.h>
#include <dxgi.h>

namespace
{
// Every picture has four bytes a pixel.
constexpr uint32_t kBytesPerPixel = 4;
// The banners ask again at every change, and each failed try costs time and a log line.
constexpr int kMostFailedTries = 10;

// Never released: Windows takes them back as the game ends.
ID3D11Device* s_pDevice = nullptr;
ID3D11DeviceContext* s_pContext = nullptr;
int s_failedTries = 0;
} // namespace

namespace OverlayDevice
{
/**
 * Make the device, on the GPU the headset is connected to, as SteamVR needs the pictures there.
 * It takes tens of milliseconds, so the dashboard tab makes it as it starts, before any banner is due.
 *
 * @return True when the device is there, made now or by an earlier try; a failure is logged, and after ten it is not tried again.
 */
bool Make() noexcept
{
    if (s_pDevice)
        return true;
    if (s_failedTries >= kMostFailedTries)
        return false;

    int32_t adapterIndex = -1;
    if (auto* pSystem = static_cast<vr::IVRSystem*>(VRRuntime::GetOpenVRInterface(vr::IVRSystem_Version)))
        pSystem->GetDXGIOutputInfo(&adapterIndex);

    IDXGIFactory1* pFactory = nullptr;
    IDXGIAdapter1* pAdapter = nullptr;
    if (SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(&pFactory))) && adapterIndex >= 0)
        pFactory->EnumAdapters1(adapterIndex, &pAdapter);

    // Without the headset's GPU, the default one.
    const HRESULT cResult = D3D11CreateDevice(pAdapter, pAdapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &s_pDevice, nullptr, &s_pContext);

    if (pAdapter)
        pAdapter->Release();
    if (pFactory)
        pFactory->Release();

    if (FAILED(cResult))
    {
        ++s_failedTries;
        spdlog::error("OverlayDevice: D3D11CreateDevice failed ({:#x})", static_cast<uint32_t>(cResult));
        return false;
    }
    return true;
}

/**
 * Make an empty picture, shared so SteamVR can open it from its own process.
 *
 * @param aWidth Its width in pixels.
 * @param aHeight Its height in pixels.
 * @param aFormat How a pixel is laid out, four bytes each.
 * @return The picture, to be released by the caller; null when it could not be made.
 */
ID3D11Texture2D* MakePicture(const uint32_t aWidth, const uint32_t aHeight, const DXGI_FORMAT aFormat) noexcept
{
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = aWidth;
    desc.Height = aHeight;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = aFormat;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.MiscFlags = D3D11_RESOURCE_MISC_SHARED; // SteamVR opens it from its own process

    ID3D11Texture2D* pPicture = nullptr;
    if (FAILED(s_pDevice->CreateTexture2D(&desc, nullptr, &pPicture)))
        return nullptr;
    return pPicture;
}

/**
 * Write new pixels into a picture and show it on an overlay.
 *
 * @param aOverlay The overlay's SteamVR handle.
 * @param apPicture The picture, from MakePicture.
 * @param apPixels All its pixels, top row first, four bytes each.
 * @param aWidth Its width in pixels.
 * @return SteamVR's answer, a vr::EVROverlayError: 0 when it took the picture.
 */
int SendPicture(const uint64_t aOverlay, ID3D11Texture2D* apPicture, const uint8_t* apPixels, const uint32_t aWidth) noexcept
{
    s_pContext->UpdateSubresource(apPicture, 0, nullptr, apPixels, aWidth * kBytesPerPixel, 0);

    // Nothing ever presents on this device, so without a flush the upload stays queued and SteamVR reads a blank texture.
    // Flush so the pixels are on the GPU before the compositor opens it.
    s_pContext->Flush();

    vr::Texture_t texture{apPicture, vr::TextureType_DirectX, vr::ColorSpace_Auto};
    return static_cast<int>(VRRuntime::GetOpenVROverlay()->SetOverlayTexture(aOverlay, &texture));
}
} // namespace OverlayDevice

#endif
