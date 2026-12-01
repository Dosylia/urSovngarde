#pragma once
// TEMPORARY (T-242): this whole file is a diagnostic, removed once T-242's cause is known.

#ifdef SKYRIMVR
/** TEMPORARY (T-242): who jumps where at TESObjectREFR::Activate's entry, which this client and FalseEdgeVR.dll both hook. */
namespace ActivateEntryWatch
{
/**
 * TEMPORARY (T-242): keep and log TESObjectREFR::Activate's first bytes once this client's hooks are in, before SKSE loads.
 * Called in TiltedOnlineApp::BeginMain, right before it loads SKSE VR.
 */
void RecordOurEntryJump() noexcept;

/**
 * TEMPORARY (T-242): log who jumps where at TESObjectREFR::Activate's entry and at the door's call to it, once every SKSE
 * plugin has loaded, and every copy of our entry jump in code memory with where that copy lands.
 * Called once, at the first update (TiltedOnlineApp.cpp).
 */
void LogJumpsAfterPlugins() noexcept;
} // namespace ActivateEntryWatch
#endif
