"""Which live scripts to run for a change: those of the areas its files belong to.

A change tested with its own script alone can break another thing of the same area.
A shield put away for an NPC took the dagger out of another player's left hand, and only live-equip and live-offhand-bow could tell.

live-check.py --changed [<commit>] runs them; with --list it only names them.
"""
import os
import re
import subprocess

# What every change to the game's or the server's code runs.
BASICS = ('live-copy', 'live-npc', 'live-equip')

# Each area: the source files that belong to it, by a part of their path, and its scripts.
# A file can belong to several. A script of the default set belongs to one at least (test_tests_for_change.py).
AREAS = (
    ('what characters wear and hold', r'Inventory|Equip|Games/Overrides|BipedAnim|PlayerCopyWeapon|BodyCoverItem|DefaultObjectManager|WeaponDraw|TESObjectREFR|Skyrim/Actor\.',
     'live-equip live-offhand-bow live-npc-shield-away live-copy-weapon-swap live-sword-from-spell live-sword-copy-arrived-drawn live-handoff-gear live-handoff-hands live-equip-while-away'
     ' live-copy-swaps-to-bow live-npc-arrives-armed live-body-arrives-dressed live-copy-body-cover live-copy-outfit-change live-load-inventory'),
    ('a VR player\'s body and hands', r'Skyrim/VR/|Watches/|CopyReferee|AnimationSystem|BodyPose|PlayerLook|BehaviorVar|BehaviorOrig|PlaybackClock|InterpolationSystem',
     'live-walk live-hand-height live-hands live-weapon-grip live-copy-walk-posed live-pose-kept live-copy-size live-body-judged live-spell-drawn live-sword-from-spell live-copy-quiet live-loss-playback live-journey live-npc-steps-lost'),
    ('spells and shots', r'Magic|Spell|Projectile|Effects/|PvpRules|Pvp',
     'live-spell-drawn live-spell-hand-art live-spell-heal-light live-spell-swap-hand live-pvp-spell-perks live-pvp-spell-elements live-pvp-projectile live-heal-perks live-spell-damage live-handoff-bow'),
    ('fights', r'Combat|HitEvent|HitByNobody|NpcHit|CopyBlow|ActorValue|Damage|Faction',
     'live-copy-swing-friendly live-friendly-hit live-hit-npc live-owner-blow live-protected-kill live-protected-copy-dies live-defender live-handoff-fight live-factions'),
    ('deaths and bodies', r'Death|Dead|Kill|FallStop|HeldElsewhere|Ragdoll|Havok|Corpse|DragonAction',
     'live-death live-dead-stays-dead live-death-copy live-protected-copy-dies live-corpse-moving live-corpse-owner-alive live-corpse-place live-body-owner live-body-take live-body-hold live-body-judged live-body-arrives-dressed'),
    ('who comes, goes and runs whom', r'CharacterService|Copies/(?:Close|Copy|Recent|Spawn|Stance|Frame|Npc)|Audit/(?:ShownBody|LegSwing)|SpawnReveal|Takeover|Presence|Ownership|LeveledNpc|LeveledList|CellLookup|Skyrim/Actor\.|TESObjectREFR|PlayerTeleport|DriftService',
     'live-copy-removed live-copy-door-race live-copy-through-door live-door-copy-load live-npc-indoors live-npc-grace-outdoors live-teleport-far live-takeover-aiwalk live-standin-takeover live-handoff-gear'
     ' live-levelled-copy-rebuild live-copies-left-3 live-copy-bleedout live-copy-knockdown live-dead-switch live-follower-shared live-creatures'
     ' live-npc-arrives-armed live-npc-joins-armed live-npc-joins-seated live-npc-steps-lost live-takeover-lost live-temp-rejoin'),
    ('going down and getting up', r'Revive|Downed|PlayerService|Banner',
     'live-death live-death-line live-down live-down-heal live-revive live-revive-copy-stuck live-revive-giveup live-copy-bleedout live-copy-knockdown'),
    ('doors, locks and levers', r'ObjectService|Door|Lock(?!.*Clock)|TurningPiece|Activat',
     'live-door-state live-door-range live-door-echo live-copy-through-door live-lock-range live-lever-bridge live-activate-temp live-npc-indoors'),
    ('things in the world', r'DroppedItem|WorldObject|ExtraData',
     'live-world-object live-world-object-grab live-dropmove live-book-taken live-activate-picked-up live-game-drops'),
    ('quests and scenes', r'Quest|Scene|WarState|ReferenceEnable|IntroWait',
     'live-quest-hold live-quest-item live-quest-item-copy live-ref-enable-leader live-ref-enable-member live-scene-sync live-scene-dialogue live-war-behind live-marker-not-relayed'),
    ('trades', r'Trade', 'live-trade-basic live-trade-decline live-trade-missing live-trade-equipped live-trade-extra live-trade-ask live-trade-window'),
    ('curses', r'Curse', 'live-curse-gift live-curse-buttons'),
    ('menus and the map', r'Menu|Map(?!s)|Overlay|client/UI|Interface/|Marker|Waypoint|InputService',
     'live-map-marker live-marker-not-relayed live-map-close live-menu-hold live-menu-take live-trade-window live-waypoint-cell live-fast-travel'),
    ('loading, joining and leaving', r'SaveLoad|LoadingScreen|Transport|Connect|Discovery|LauncherLink|MainLoop|World\.|GameServer|ModSystem|Mods\b|PlayerCharacter|encoding/',
     'live-load live-load-inventory live-rename-load live-copy-quiet live-safepoint-travel live-crowd-rejoin live-door-copy-load'),
    ('the hour and the weather', r'Weather|Calendar|HourMove|Sleep|SharedSkip|ServerClock|TimeSkip|Sky/', 'live-audit-time live-time live-weather-lead live-pose-kept-after-sleep'),
    ('the party', r'Party|Follower|Whereabouts|DownWhere', 'live-party-balance live-follower live-follower-shared live-partyfall live-down-where'),
    ('the sync audit', r'Audit|Drift', 'live-audit-probe live-audit-time live-audit-player live-audit-quiet live-weapon-grip'),
    ('the game\'s scripts', r'Papyrus|ScriptExtender|GameVM|SkyrimVM|BSScript', 'live-script-list live-activate-temp live-temp-disable'),
)
# Where the scripts are.
SCRIPTS = 'Code/bot/scripts/'
_SOURCES = re.compile(r'^Code/(?:client|server|common|encoding)/.*\.(?:cpp|h|inl)$')


def changed_files(commit=None):
    """
    List the files that changed, those taken away and those not added to git yet too.

    @param commit What they are compared with; the last commit when not given.
    @return Their paths in the repository.
    """
    def git(*words):
        return subprocess.run(['git', *words], capture_output=True, text=True, check=True).stdout.splitlines()
    top = git('rev-parse', '--show-toplevel')[0]
    changed = git('-C', top, 'diff', '--name-only', commit or 'HEAD')
    # A script that was taken away cannot run.
    changed = [name for name in changed if not name.startswith(SCRIPTS) or os.path.exists(os.path.join(top, name))]
    return changed + git('-C', top, 'ls-files', '--others', '--exclude-standard')


def tests_for(files, default_order):
    """
    Pick the live scripts for a change.

    @param files The changed files' paths in the repository.
    @param default_order The default set, in the order it runs in.
    @return The scripts, in the default set's order and the others before its last one; the areas with their files; and the source files no area knows.
    """
    files = [name.replace('\\', '/') for name in files]
    sources = [name for name in files if _SOURCES.match(name)]
    areas = [(area, [name for name in sources if re.search(pattern, name)], tests.split()) for area, pattern, tests in AREAS]
    areas = [(area, found, tests) for area, found, tests in areas if found]
    known = {name for _, found, _ in areas for name in found}
    edited = [re.sub(r'.*/|\.txt$', '', name) for name in files if re.match(r'Code/bot/scripts/live-.*\.txt$', name)]
    picked = list(dict.fromkeys((list(BASICS) if sources else []) + [test for _, _, tests in areas for test in tests] + edited))
    # The default set's last script leaves the player where the next one finds nobody.
    last = default_order[-1]
    ordered = [test for test in default_order if test in picked and test != last] + [test for test in picked if test not in default_order]
    return ordered + [last] * (last in picked), areas, [name for name in sources if name not in known]


def explain(tests, areas, unknown):
    """
    Say in plain words which scripts a change needs and why.

    @param tests The scripts.
    @param areas The areas with their files.
    @param unknown The source files no area knows.
    @return The lines.
    """
    lines = ['%d live scripts for this change:' % len(tests)] + ['  ' + name for name in tests]
    lines += ['The areas it touches:'] + ['  %s: %s' % (area, ', '.join(sorted({re.sub(r'.*/', '', name) for name in found}))) for area, found, _ in areas]
    if unknown:
        lines += ['No live script belongs to: ' + ', '.join(unknown)]
    return lines
