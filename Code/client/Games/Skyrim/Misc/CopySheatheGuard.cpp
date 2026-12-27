#include <TiltedOnlinePCH.h>

#include <Actor.h>
#include <Games/ActorExtension.h>
#include <intrin.h>

// Keeps another player's copy from putting its weapon away on its own.
// A copy is an NPC to this game, and its AI (or other game code) asks to sheathe out of combat through Actor::DrawWeaponMagicHands.
// That function asks for the sheathe action, which this game refuses on a copy (HookPerformAction), and then leaves the copy in "wantToSheathe".
// While it waits so, a weapon its owner equips with the hands out is hung in its sheath, and the copy's own draws are cut short.
// The owner's own sheathe reaches the copy through Actor::SetWeaponDrawnEx, with g_forceAnimation set, and is let through.

extern thread_local bool g_forceAnimation;

#ifdef SKYRIMVR
namespace
{
// Actor::DrawWeaponMagicHands (SE 36289): its slot in Character's vtable (byte 0x540).
constexpr size_t kDrawWeaponMagicHandsSlot = 0xA8;
// Character's vtable, by the address library id the save guard also uses.
constexpr uint64_t kCharacterVtableId = 261397;

using TDrawWeaponMagicHands = void(Actor* apThis, bool aDraw);
TDrawWeaponMagicHands* RealDrawWeaponMagicHands = nullptr;

/**
 * Log a sheathe refused on a copy: the first from each place in the game that asks, then a count once a minute.
 *
 * @param aFormId The copy's form id.
 * @param apCaller Where in the game the sheathe was asked from.
 */
void NoteRefusedSheathe(const uint32_t aFormId, const void* apCaller) noexcept
{
    static std::mutex s_lock;
    static std::unordered_set<uintptr_t> s_callersLogged;
    static uint32_t s_refusedSinceLastCount = 0;
    static std::chrono::steady_clock::time_point s_nextCount{};

    std::scoped_lock lock(s_lock);
    ++s_refusedSinceLastCount;
    const uintptr_t cCaller = reinterpret_cast<uintptr_t>(apCaller) - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    if (s_callersLogged.insert(cCaller).second)
        spdlog::info("CopySheatheGuard: copy {:X} was asked to put its weapon away by this game (from +{:X}); refused, its owner decides", aFormId, cCaller);
    const auto cNow = std::chrono::steady_clock::now();
    if (cNow >= s_nextCount)
    {
        s_nextCount = cNow + std::chrono::minutes(1);
        spdlog::info("CopySheatheGuard: {} sheathes asked by this game on copies refused since the last line", s_refusedSinceLastCount);
        s_refusedSinceLastCount = 0;
    }
}

/**
 * The game's draw or sheathe of an actor's weapon and magic hands: a sheathe of another player's copy is refused unless this game forces it.
 *
 * @param apThis The actor.
 * @param aDraw True to draw, false to sheathe.
 */
void HookDrawWeaponMagicHands(Actor* apThis, const bool aDraw)
{
    if (!aDraw && !g_forceAnimation && apThis->GetExtension()->IsRemotePlayer())
    {
        NoteRefusedSheathe(apThis->formID, _ReturnAddress());
        return;
    }
    RealDrawWeaponMagicHands(apThis, aDraw);
}

/**
 * Put the hook in Character's vtable slot: a plugin that detours the function itself still runs behind it.
 * Another player's copy is a Character, so its every call goes through that slot.
 */
void HookCopySheatheGuard() noexcept
{
    VersionDbPtr<void*> vtable(kCharacterVtableId);
    auto* pVtable = reinterpret_cast<void**>(vtable.Get());
    void** pSlot = pVtable ? &pVtable[kDrawWeaponMagicHandsSlot] : nullptr;
    DWORD oldProtect = 0;
    if (!pSlot || !*pSlot || !VirtualProtect(pSlot, sizeof(void*), PAGE_READWRITE, &oldProtect))
    {
        spdlog::error("CopySheatheGuard: Character's DrawWeaponMagicHands slot not found; a copy's own AI can still leave it waiting for a sheathe");
        return;
    }
    RealDrawWeaponMagicHands = reinterpret_cast<TDrawWeaponMagicHands*>(*pSlot);
    *pSlot = reinterpret_cast<void*>(&HookDrawWeaponMagicHands);
    VirtualProtect(pSlot, sizeof(void*), oldProtect, &oldProtect);
    spdlog::info("CopySheatheGuard: in Character's vtable, before +{:X}", reinterpret_cast<uintptr_t>(RealDrawWeaponMagicHands) - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)));
}
} // namespace

static TiltedPhoques::Initializer s_copySheatheGuardHook([]() { HookCopySheatheGuard(); });
#endif
