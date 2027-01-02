
target("TPTests")
    set_kind("binary")
    set_group("Tests")
    add_includedirs(
        ".", "../encoding", "../client", "../server")
    add_headerfiles("**.h")
    add_files("*.cpp")
    -- The public server's admin keys: pure code, the hash handed in (no OpenSSL here).
    add_files("../server/AdminKeys.cpp")
    -- The client's remote playback timing has no game dependencies.
    add_files("../client/Systems/PlaybackClock.cpp")
    -- Who may revive whom (ReviveRules): plain values in and out.
    add_files("../server/ReviveRules.cpp")
    -- Which plugin differences between two players are worth a warning (PluginRules): plain values in and out.
    add_files("../server/PluginRules.cpp")
    -- Who has confirmed the shared time skip, which length wins and when the vote runs out (SleepVote): plain values in and out.
    add_files("../server/SleepVote.cpp")
    -- Which games still rest an agreed shared skip (RestingPlayers): plain values in and out.
    add_files("../server/RestingPlayers.cpp")
    -- How far a plugin's hour move takes the shared clock (HourMove): plain values in and out.
    add_files("../server/HourMove.cpp")
    -- When a copy differs from its owner's game (DriftRules): plain values in and out.
    add_files("../server/DriftRules.cpp")
    -- The sync audit's book, event matching and rules: plain values in and out.
    add_files("../server/AuditLedger.cpp")
    add_files("../server/AuditEvents.cpp")
    add_files("../server/AuditRules.cpp")
    add_files("../server/AuditAsks.cpp")
    add_files("../server/AuditLists.cpp")
    add_files("../server/AuditHits.cpp")
    -- The server's trade rules.
    add_files("../server/TradeBook.cpp")
    -- This game's escrow of a trade's exchange.
    add_files("../client/Services/Generic/TradeEscrow.cpp")
    -- Who may ask whom for a curse, and the asks that wait for an answer (CurseGiftRules): plain values in and out.
    add_files("../server/CurseGiftRules.cpp")
    -- Which curses this game's player may give or take (CurseState): plain values in and out.
    add_files("../client/Services/Generic/CurseState.cpp")
    -- The shared clock, for the hours a sleep adds.
    add_files("../common/DateTime.cpp")
    -- Where a Steam friend's server is reached from: plain values in and out.
    add_files("../client/Services/Generic/SteamJoin.cpp")
    -- This game's part in the shared time skip vote (LocalSleepVote): plain values in and out.
    add_files("../client/Services/Generic/LocalSleepVote.cpp")
    -- This game's clock across a shared time skip (SharedSkipClock): plain values in and out.
    add_files("../client/Services/Generic/SharedSkipClock.cpp")
    -- The words of a downed player's countdown and of where a downed party member lies (DownedText): plain values in and out.
    add_files("../client/Services/Generic/DownedText.cpp")
    -- Where the in-game panel opens and where a laser lands on it: plain numbers in and out.
    add_files("../client/UI/Menu/PanelGeometry.cpp")
    -- Which bones of a skeleton's flat bone array are a hand's fingers: plain indices in and out.
    add_files("../client/Games/Skyrim/VR/FingerChains.cpp")
    -- The session recorder's rules: when it votes, where its host is, how its pieces are named; plain values in and out.
    add_files("../bot/VoteAlong.cpp", "../bot/HostWhereabouts.cpp", "../bot/RecordingChunks.cpp")
    add_includedirs("../common", "..")
    add_deps("SkyrimEncoding")
    if is_plat("windows") then
        -- SmallDump.h (client) writes minidumps.
        add_syslinks("dbghelp")
        -- Which faults are caught by the code that runs into them (HandledFault): Windows' own unwind data only.
        add_files("../client/Helpers/HandledFault.cpp")
        -- The VR banner's pictures are drawn with GDI, in the game's fonts read from its zlib-compressed font library.
        add_files("../client/UI/Banner/BannerPicture.cpp")
        add_syslinks("gdi32", "user32")
        add_packages("zlib")
        -- The panel's marks in the eye images: plain numbers, with Direct3D's viewport type.
        add_files("../client/UI/Menu/EyeGeometry.cpp")
        -- Where the banner and the meter are shown relative to the headset: plain numbers, in the eye geometry's corners.
        add_files("../client/UI/Banner/BannerPlacement.cpp")
    else
        -- Windows minidumps: on Linux this file broke the server's CI build from 2026-10-07 (c5d3236e).
        remove_files("smalldump.cpp")
        remove_files("handled_fault.cpp")
        remove_files("banner.cpp")
        remove_files("eye_geometry.cpp")
        remove_files("banner_placement.cpp")
        -- PatchCheck.h asks Windows what memory a call leads to.
        remove_files("patch_check.cpp")
        -- NiRead.h compares names with Windows' _stricmp.
        remove_files("child_slots.cpp")
    end
    add_packages(
        "tiltedcore",
        "hopscotch-map",
        "catch2",
        "mimalloc",
        "glm")
