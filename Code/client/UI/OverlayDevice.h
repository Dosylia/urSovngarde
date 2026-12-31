#pragma once

#ifdef SKYRIMVR

#include <cstdint>

#include <dxgiformat.h>

struct ID3D11Texture2D;

/**
 * Our own graphics device on the headset's GPU, one for all the pictures SteamVR shows on our overlays.
 * SteamVR opens each picture from its own process and takes any number of changes to it this way.
 * Through IVROverlay::SetOverlayRaw it takes about 200 pictures from one game and then refuses every other, whatever their size.
 * Every call comes from the game's update, which can move between threads but never runs twice at once.
 */
namespace OverlayDevice
{
/**
 * Make the device, on the GPU the headset is connected to, as SteamVR needs the pictures there.
 * It takes tens of milliseconds, so the dashboard tab makes it as it starts, before any banner is due.
 *
 * @return True when the device is there, made now or by an earlier try; a failure is logged, and after ten it is not tried again.
 */
bool Make() noexcept;

/**
 * Make an empty picture, shared so SteamVR can open it from its own process.
 *
 * @param aWidth Its width in pixels.
 * @param aHeight Its height in pixels.
 * @param aFormat How a pixel is laid out, four bytes each.
 * @return The picture, to be released by the caller; null when it could not be made.
 */
ID3D11Texture2D* MakePicture(uint32_t aWidth, uint32_t aHeight, DXGI_FORMAT aFormat) noexcept;

/**
 * Write new pixels into a picture and show it on an overlay.
 *
 * @param aOverlay The overlay's SteamVR handle.
 * @param apPicture The picture, from MakePicture.
 * @param apPixels All its pixels, top row first, four bytes each.
 * @param aWidth Its width in pixels.
 * @return SteamVR's answer, a vr::EVROverlayError: 0 when it took the picture.
 */
int SendPicture(uint64_t aOverlay, ID3D11Texture2D* apPicture, const uint8_t* apPixels, uint32_t aWidth) noexcept;
} // namespace OverlayDevice

#endif
