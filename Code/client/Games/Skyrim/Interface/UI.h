#pragma once

#include <Games/Skyrim/BSCore/BSTHashMap.h>
#include <Misc/BSFixedString.h>

struct IMenu;

struct UIMessage
{
    enum UI_MESSAGE_TYPE
    {
        kUpdate = 0,
        kShow = 1,
        kReshow = 2,
        kHide = 3,
        kForceHide = 4,

        kScaleformEvent = 6,  // BSUIScaleformData
        kUserEvent = 7,       // BSUIMessageData
        kInventoryUpdate = 8, // InventoryUpdateData
        kUserProfileChange = 9,
        kMUStatusChange = 10,
        kResumeCaching = 11,
        kUpdateController = 12,
        kChatterEvent = 13
    };

    BSFixedString menu;
    UI_MESSAGE_TYPE eType;
    uint32_t pad0C;
    void* data;
    bool isPooled;
    uint8_t pad19;
    uint16_t pad1A;
    uint32_t pad1C;
};

class UI
{
public:
    static UI* Get();

    //! Points the game's own world-space enemy meter (WSEnemyMeters, the bar NPCs get) at an actor, as a hit does.
    //! Handle 0 clears it. The message copies the shape of the game's own sends.
    static void SetEnemyMeterTarget(uint32_t aHandle, uint16_t aLevel);
    //! When the game itself last pointed the meter at a real enemy; our driver leaves the meter alone then.
    static std::chrono::steady_clock::time_point LastGameEnemyMeterTargetAt();
    //! How many loading screens the game has queued since it started (a load door, fast travel, a loaded save).
    //! PlayerService takes the end of each as a safe point; the client's update does not see the screen itself.
    static uint32_t LoadingScreensQueued();

    /**
     * Tell whether a menu holds the world still now.
     *
     * @return True when one does; false too before the game made its UI.
     */
    static bool IsGamePaused() noexcept;

    bool GetMenuOpen(const BSFixedString& acName) const;
    void CloseAllMenus();
    void DebugLogAllMenus();
#ifdef SKYRIMVR
    //! Queues a message and handles the queue at once, as the main thread does in a paused frame.
    //! Only on the main thread at the start of a frame, while none of the frame's jobs run.
    void RunMessageNow(void* apQueue, const BSFixedString& acMenu, UIMessage::UI_MESSAGE_TYPE aType, void* apData);
#endif

    IMenu* FindMenuByName(const BSFixedString& acName);

    /**
     * Find a menu that is open now.
     *
     * @param acName The menu's name, as the game knows it ("ContainerMenu", "Sleep/Wait Menu").
     * @return The menu; null when it is not open or the game's UI does not exist yet.
     */
    static IMenu* FindOpenMenu(const BSFixedString& acName) noexcept;

    /**
     * Find the game's UI message queue, where menus are asked to show, hide and update.
     *
     * @return The queue; null before the game made it.
     */
    static void* MessageQueue() noexcept;

#ifdef SKYRIMVR
    /**
     * Make a UI message's data from the queue's own factory, as the game does before queueing it.
     *
     * @param acpName The data's type name ("HUDData", "MessageBoxData").
     * @return The data, from the game's heap; null when the queue or the factory is missing.
     */
    static void* CreateMessageData(const char* acpName) noexcept;
#endif

    BSFixedString* LookupMenuNameByInstance(IMenu* apMenu);

public:
    using TCreate = IMenu*(UIMessage*);

    struct UIMenuEntry
    {
        IMenu* spMenu; // Actually a scaleform ptr TODO: reverse that stuff.
        TCreate* create;
    };

    char pad_0[0x110]; // Too lazy to reverse inheritance for now.

    // All currently opened menus
    GameArray<IMenu*> menuStack;

    // A map of name to the entry, the game will only create the menu instance
    // if the menu is opened, and frees it otherwise.
    creation::BSTHashMap<BSFixedString, UIMenuEntry> menuMap;

    uint64_t spinlock;
    // These offsets are a bit unreliable.
    //
    //
    // char pad_2[0x18];
    uint32_t numPausesGame;                // 160 (= 0) += 1 if (imenu->flags & 0x00001)
    uint32_t numItemMenus;                 // 164 (= 0) += 1 if (imenu->flags & 0x02000)
    uint32_t numDisablePauseMenu;          // 168 (= 0) += 1 if (imenu->flags & 0x00080)
    uint32_t numAllowSaving;               // 16C (= 0) += 1 if (imenu->flags & 0x00800)
    uint32_t numDontHideCursorWhenTopmost; // 170 (= 0) += 1 if (imenu->flags & 0x04000)
    uint32_t numCustomRendering;           // 174 (= 0) += 1 if (imenu->flags & 0x08000)
    uint32_t numApplicationMenus;          // 178 (= 0) += 1 if (imenu->flags & 0x20000)
    bool modal;                            // 17C (= 0)  = 1 if (imenu->flags & 0x00010)
    uint8_t pad17D;
    uint16_t pad17E;
    char pad_180[0x1C0 - 0x180];
    bool menuSystemVisible;
    bool closingAllMenus;
    uint16_t pad1C2;
    uint32_t pad1C4;
};

// intellisense is too dumb but the compiler knows.
static_assert(sizeof(UI) == 0x1C8);
static_assert(offsetof(UI, UI::numPausesGame) == 0x160);

#ifdef SKYRIMVR
// Admission policy for newly opened skills and map menus. Existing menus keep their flags until closed.
bool UnpausedMenusOnline() noexcept;

// Uses the open menu's flags, so its fixes survive disconnects and server setting changes.
bool IsMenuOpenUnpaused(const BSFixedString& acName) noexcept;

// Whether one of those menus is currently open without pausing, whatever the current server setting.
bool IsOptionalMenuOpenUnpaused() noexcept;

/**
 * Check whether any menu is open that the mod let run without pausing the game.
 *
 * @return True while one is open.
 */
bool IsAnyMenuOpenUnpaused() noexcept;

// Whether a menu that pauses by its own flag is open, whether or not it was unpaused for play online.
bool IsPausingMenuOpen() noexcept;

// Called by the main loop on the main thread at the start of each frame: records that thread and counts the frame.
void UnpausedMenusOnMainLoop() noexcept;

// The game's main thread, the one that draws; 0 before the first frame.
uint32_t GameMainThreadId() noexcept;

// How many frames the main loop has begun.
uint64_t MainLoopFrame() noexcept;
#endif
