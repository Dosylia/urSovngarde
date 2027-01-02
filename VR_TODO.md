# Skyrim Together VR: TODO

What is still to do, and nothing else. The full story -- session reports, investigations, the evidence for every fix
-- is in git and in `VR_HISTORY.md` (everything this file held up to 2026-10-07, word for word); `KNOWN_ISSUES.md` says
what is known to be broken and why. Cleaned on 2026-10-13: proven and closed entries removed (git keeps them), the
rig-tested work folded into the checklist below. Cleaned on 2026-10-31: finished work and the stories of open items moved to
`VR_HISTORY.md`, "Moved from the TODO, 2026-10-31", word for word.

`[ ]` open, `[!]` waiting on a test or action. An item play confirms moves to `VR_HISTORY.md`, word for word. Open bugs come first
under "Open work". Reordered on 2026-11-14: each section first holds what was reported or changed from
2026-11-02, then what has not been reported since 2026-11-01; owner actions, design questions and rig tools come last.

**Aims, in order** (2026-09-25): no crashes; the game in sync for both players; VRIK and HIGGS interactions seen by
everyone; dead bodies in sync; NPCs never below the floor; weapon hits land where the weapon is. Since 2026-10-06:
sword fights that feel like Blade & Sorcery -- the other player's sword and body are physics objects in your game, and
the defender's screen decides whether a hit was blocked.

The launcher and the online side (relay, invite codes, the public server page, crash triage) are tracked in their own
repos' `TODO.md`: `C:\dev\urSovngarde-launcher` and `C:\dev\urSovngarde-hub`.

## Waiting on a test or action

- [ ] **The other game's NPCs and weapons, found by the sync audit after the play of 2027-01-01. Fixed (client only, same protocol), rig-tested on FUS, not seen in play.**
  Build v1.9.84-26-g63d20adb-dirty.32efb89. Each test named here failed on a build without the fix and passes on this one:
  - T-398, an NPC that arrives without the weapon it should hold: `live-npc-joins-armed`.
  - T-400, an NPC that stays seated or lying and slides after someone joins: `live-npc-joins-seated`.
  - T-403, a bandit or other random NPC doubled after a reconnect: `live-temp-rejoin`.
  - T-406, a player's bow that stays on the back when it is taken out with a sword drawn: `live-copy-swaps-to-bow`. Crossbows are not covered.
  - T-395, the follow-up to the guard's shield: `live-npc-shield-away` covers the shield as a whole, not the follow-up alone.
  Not proven: T-399, an NPC that walks on the spot. `live-npc-steps-lost` failed on the old build, then passed once and failed four times on the first builds with the fix; its last two runs, on 04e45f7 and on this build, passed.
  In play: does an NPC beside you stand empty-handed, sit in the air, stand there twice or walk on the spot after the other player joins or reconnects? Draw a bow with a sword out: does the other player see it in your hand?
- [ ] **T-404: a bandit from a level list has another race and size in each game.** Not fixed. Seen once, two games on the rig, 2027-01-02 (`npc-look`: race 13746, size 1030 against race 13744, size 1000; base F62D7, pick 3DE69).
  Likely: the pick takes its looks from a list of its own, which each game rolls again when it builds the copy. Next: a red test with that base and pick.
- [ ] **T-405: eight rig tests still give no answer.** `live-creatures` (the lurker), `live-scene-sync`, `-owner`, `-rejoin`, `live-copy-line-saved`, `live-takeover-replayed-idle`, `live-npc-fight-switch`, `live-weapon-grip-left` (needs the left-handed setting).
  On a build without their fixes (2027-01-02), 14 of 19 tests failed as they must. `live-copy-came-dead` and `live-copy-player-knock` passed there, so they do not catch their bug; `live-leader-claim-near`, `live-revive-copy` and `live-takeover-walk` were invalid.
- [ ] **T-264: a downed player sees how long is left, and the party is told where they lie. New (client only, same protocol), rig-tested on FUS, not seen in play.**
  Down: a bar near the top of the view drains over the server's `uDownedSeconds` (60), under "You are down: 45 s to be revived"; after a revive "X revived you" shows for 4 s. The flat game shows the same words as a HUD line every 15 s.
  Party: 5 s after "X is down" and then every 15 s, a HUD line such as "X is down, 35 m ahead on your left, 40 s left", with "and above you" or "and below you" from 3 m, "right next to you", or "out of sight" while their body is not loaded.
  The place is where the body lies in the reader's own game, which is the one to hold a hand on: a downed copy stays where it fell there. It is measured from the player's own character, as the open world map moves the headset to its camera (999 m were told for 20 m).
  A plugin's siege bar waits behind the countdown and comes back after it. A text line, not a marker on the body: that would need a new game address.
  All banners, the bar, the death card and the place name now reach SteamVR as the dashboard tab's page does (`OverlayDevice`). Through `SetOverlayRaw` SteamVR took 201 pictures from one program and then refused every other (`could not be drawn (23)`), so about 50 s of the countdown cost the player "YOU DIED". A long siege with its bar could reach that before too.
  Rig: `live-down-where`, `live-down-meter` and `live-revive-timeout` (a whole minute down) red without the change and green with it (v1.9.84-19-g8cee0452-dirty.387c10d); `live-revive-held` and `-hand` are green on that build, and five other down and revive scripts on 6dfe24a, before the last clean-up. Pictures of the headset view show the bar, the death card and the place name in the right colours.
  In play, once both players have this build, five minutes in a party: go down and let the bar run out once, and be revived once. Is the bar readable and calm, does "YOU DIED" follow, do the direction words fit where the friend looks, also with the map open? Log: `VRBanner: meter 'You are down: ...'`, `Revive: X is down, ...`; `could not be drawn` must not appear. Once in five rig starts the game stood still for about 0.2 s, just after the first bar: our own update took 222 ms in that second, and the game's main thread waited inside SteamVR for another mod's overlay (`Stall: no frame for 207 ms`). The last three of the five were timed frame by frame and had no frame over 50 ms. Cause unknown, and the log does not name the part of our update: say if going down hitches, and read `mod update ... max` in the next `Perf last 30 s` line.
  Not tested: the flat game (it only compiles), the bar together with a real siege, and the voice chat with the map open, which now hears friends from where the player stands and not from the map's camera (`PlayerView`).
- [ ] **T-344: the game crashed indoors while playing together (`SkyrimVR.exe+0x24E6D0`, one player, twice, v1.9.83, 2026-12-20 and 2026-12-22). Fixed (client only, same protocol), rig-tested on FUS and MGO, not seen in play.**
  On the rig it takes a save loaded indoors while another player is outdoors. The load clears the world space the game keeps for its own player (`TES` +0x140); walking through a door does not. Read in the game's code: running short of memory clears it too.
  Our `LoadCell` then loads an outdoor cell away from the player: for a map marker, a respawn, a teleport to a player, or an NPC the server moves (`MoveActor`). The game finishes that cell's large objects with its own player's world space, and without one it crashes on an object that already has a cell.
  Now it uses the world space of the cell that was loaded (`TESWorldSpace.cpp`). `LargeObjects:` in the client log means the change could not be made.
  Rig, `live-indoors-others-outside` (the player saves and loads in Helgen's keep, seven bots are outside): two runs without the fix crashed within a second of the load, called from `+0x24E7FF`; two runs with it (v1.9.84-18-g5e3a15d0-dirty.2a37518) stayed up. Riverwood's houses, cliff, fence and boulders stood in the picture taken when the player stepped out (one night picture, one direction). `live-map-marker` and `live-fast-travel` are ok too.
  On MGO one run with the same build is ok as well (2026-12-31), without a `LargeObjects:` line; no run without the fix there.
  Not known: whether the player with the two reports had loaded a save there or ran short of memory. A report's call stack with `+0x24E7FF` would show it is the same crash.
  In play: load a save in a dungeon while another player is outdoors, then step out: the rocks and cliffs around the door must be there.
  Not tested: two outdoor worlds. Before, a cell loaded in Skyrim while the player was on Solstheim gave its large objects to Solstheim; now they stay in Skyrim (read in the code). In play: one player on Solstheim, one in Skyrim, then travel to the other: the big rocks must stand right in both.
- [ ] **T-393: the game crashed right after the other player's body was loaded anew (`SkyrimVR.exe+0x5944EA8`, one player, once, v1.9.84, 2026-12-30). Fixed (client only, same protocol), covered by a unit test; the neighbouring rig tests are green, not seen in play.**
  The frame end searches a new body for its skeleton. At that moment another thread gave the body's root its eighth child, and the game raises a full list's size before it makes the longer list.
  Our walks counted by that size and read one place past the old list. They now count the places in use, as the game's own walks do, and read that count before the list.
  From the crash dump: the root had 8 of 8 places used, and the search stopped at exactly the root's eighth child.
  `child_slots` in TPTests plays the game's steps one by one; it fails with the old count and passes on build v1.9.84-16-g92623f3c-dirty.1ea25ed.
  Two threads have to meet within one allocation, so a rig run without a crash proves nothing about it.
  Every walk over a body now stops at the places in use and must still find weapons and sheaths.
  Rig on FUS, 2026-12-30, same build: `live-copy-weapon-swap`, `live-sword-copy-arrived-drawn` and `live-copy-posed-after-trip` ok.
- [ ] **T-392: a save made while playing together crashed the game at every load (`SkyrimVR.exe+0x66DEDD`, one player, v1.9.84, 2026-12-29). Fixed (client only, same protocol), rig-tested on FUS, not seen in play.**
  Since T-343 (first in v1.9.84) a copy runs no AI, so a line its own scene starts waits until its owner's game has the NPC speak again: 28 s and more on the rig, 0.01 s for an NPC this game runs.
  A save made then holds the line as waiting. A load that does not find the line's record leaves it empty, and the game reads it.
  Now a copy's waiting line goes into the save as over (`SaveGuard: <NPC>, run by another game, had a line waiting; written to the save as over`), and a line without its record is ended (`Dialogue: <NPC> had a line without its record, ended it`), so a save that is already broken loads again.
  The same hook now also passes on the game's fifth argument, which it had dropped, and lets go of a line it refuses for another player's body, which stayed in memory before (read in the game's code, not tested on the rig).
  Rig, build v1.9.84-15-g8d4129eb-dirty.0774b09: `live-copy-line-saved` checks the save; without the fix the same save held the line as waiting.
  The crash came with the player's own call stack from a save altered by the toolbox's `saved-line.py empty`; with the fix that save loads and the NPC says his line.
  A real save made together with the fix (2026-12-30) loads too: the scene went on from phase 4 and the NPC said its last line a few seconds after the load.
  Cause unknown: why the record was missing in that player's game. On FUS it is found each time, also right after a start; the player's save would tell (`saved-line.py show <save.ess>`).
  Play check: the player loads the crashing quicksave with a build that has the fix.
- [ ] **An NPC this game takes over says a line that has waited since its scene started it, late. Open, seen on the rig only.**
  The same waiting lines as in T-392: at the gain the NPC's own AI is back and goes on with the line, and it is sent to the party.
  Rig, 2026-12-30, `live-copy-line-saved`: the line waited from about 12:35:41, the scene was stopped at 12:35:51, and right after `Gained ownership of actor 300022 (form 1A67D)` at 12:35:53 the log has `Dialogue: 1A67D ... says ...MQ102__000D50D0_1.wav; sent`.
  Not simply to be ended at the gain: when the old owner left in the middle of the line, the scene may need it to go on.
- [ ] **The sync audit, step 1: each game reports what it shows, the server says where two players' games differ. Built, rig-tested, in play once (2026-12-25). A protocol change: every client and server update together.**
  Each game sends a general report every 2 s (`RequestAuditReport`): its NPCs' cells, its hour, its weather, and events with their moments; what each kind means is in `common/AuditKinds.h`, outside the protocol, so later kinds need no protocol change.
  The server compares each kind on its own watch (`AuditLedger`), matches events across games (`AuditEvents`), and checks by itself which NPCs each game should show and doubles of one NPC (`AuditService`).
  Life, place and health from the presence report moved onto the same book, each on its own watch; the old `Drift:` lines are now `Audit:` lines.
  It logs `Audit: differs` / `agrees again` / `still differed` / `missed`, a line per kind each minute, each game's report delay, and the session's totals when the last player leaves.
  The server's log level from STServer.ini now takes effect (it was set before the file was read); a mistyped level keeps info.
  Unit tests `[audit]` (ledger, events, rules, wire). Rig: `live-audit-time` (the bot plants 3 a.m., named in its game only), `live-audit-probe` (a test event the player's game never saw, named missed), `live-audit-quiet` (90 s, 30 hours compared, nothing opened); two games: `two-games-bugs.py audit` (the second game hides its copy: named missing there within 15 s).
  Reports reach the server 4 to 36 ms after their moment on the rig (one PC); between two PCs, the minute lines will say.
  Play check: play a session as usual, then read the report; check that what it calls different is what you saw.
- [ ] **The sync audit, step 2: what each NPC shows, read in each game from its body. Built, rig-tested, in play once (2026-12-25). Same protocol as step 1.**
  Each game reads, for every NPC it runs fully (near its player), from the nodes its graph drew (`Audit/ShownBody`): how far the feet swing against the pelvis in the pelvis's own frame over 2 s (walking 25 and up, standing 8 and less), how high the pelvis is over the feet (standing, sitting, lying), the horse right under the pelvis at a rider's height (one standing on the saddle reads as on no horse), what hangs in the hand and shield nodes and the sheaths, its knock state, and the armour it is said to wear (a fingerprint of which pieces, the dead too).
  The server compares each with the owner's game at the same mark, each kind on its own watch. Hostility was tried and dropped: one game asked about a player's copy, the other about the real player.
  Unit tests `[audit]` (`audit_npcs.cpp`). Two games, `two-games-bugs.py audit-npcs` (a placed bandit): legs, posture, horse, knock and armour agreed through the quiet minute; the copy pushed down is named; its walk started on the spot often does not take, and the test then says it was not run; a copy's armour and weapon cannot be planted, as the mod puts its gear back.
  Play check: as for step 1; the report names what NPCs showed differently.
- [ ] **The sync audit, step 3: a fight's attacks, hits, projectiles and deaths, seen in each game and matched across them. Built, rig-tested in part, in play once (2026-12-25). Same protocol as step 1.**
  An attack, block, bash, recoil or stagger is noted by its owner's game with its moment, and by each copy as it plays, refuses or cannot play it (`Audit/FightAudit`); the server pairs them by the owner's moment and says which game refused or missed it, and how late the copies played it.
  A hit is noted by every game that saw the contact; the server expects it in the game that decides it (the player's when an NPC hits a player, the hitter's when a player hits an NPC, the victim's owner's otherwise; between players none, as a blade and an arrow are decided in different games) and names a hit that game never saw (`AuditHits`).
  A projectile is noted at its launch and at each replay (launched, refused, or not shown there); each game notes an NPC's death when it falls there.
  Copies replaying their owner's last actions as they arrive, games out of the range actions are sent to, and events a game had to drop are kept out of the misses.
  An action a VR player's copy refuses is not counted: the copy is posed by its owner's headset and hands, not by its animations.
  Two games, a bandit fighting both players (`two-games-bugs.py audit-fights`), second run: 48 attacks matched, copies playing them 61 ms after their owner on average (72 at most); every one of 11 hits reached the game that decides it; the bandit's death seen in both games.
  The first run's "hits the deciding game missed" came from the test itself: its players were in god mode, so their own game never ran the blow (the test now gives health instead).
  Play check: a fight together; the report names attacks the other player's game would not show and hits that never reached the game that decides them.
- [ ] **The sync audit, where spells and arrows land: the first impact of each projectile in its shooter's game and in each replay. Built, rig-tested in part, in play once (2026-12-25). VR only. Same protocol as step 1.**
  The base `Projectile::AddImpact` is hooked on VR (checked against its first bytes at start-up, left alone otherwise); every projectile kind's impact ends in it.
  Each game remembers the projectiles it launched or replayed and notes the first impact: the point, the actor hit, the collision layer (`Audit/ImpactAudit`).
  One shot is known in every game by its shooter and the exact point it left from, as the replay launches from the point the shooter's game sent.
  The server compares each game's impact with the shooter's game's: within half a metre on the same actor agrees; it logs how far apart they were, and a shot a copy launched by itself (its owner never fired it).
  Flat games have no hook: they are not expected to report impacts, and a flat shooter's shots are not compared.
  Unit tests `[audit]` (`audit_impacts.cpp`). Two games (`two-games-bugs.py audit-impacts`, the bandit to one side, no player in a line of fire): three runs, 9 impacts each (6 Firebolts, 3 from each player, and 3 arrows), all matched, 2 to 8 cm apart on average, 19 cm at most.
  No difference can be planted on the rig: a copy moved or switched off in one game is put back where its owner has it before the bolt arrives (both hit it 1 to 3 cm apart). The differing side is covered by the unit tests only.
  In play 2026-12-25 evening: of 385 shots, 191 impacts were called missed. Nearly all were spells a mod makes at run time, about 160 of them, which the other game cannot launch ("Spells made at run time stay unseen" below), and a few were shots fired on a pause.
  Now a game that cannot launch a shot says so, with why: such a shot is no longer called missed, and a spell the other game lacks is named once a session (`no such form`). The spells themselves are still not seen there.
  Play check: a fight with spells and bows; the report gives how far apart they landed and names the ones that hit something else.
- [ ] **The sync audit, step 5: doors, locks, containers, objects used, and the civil war, in each game. Built, rig-tested, in play once (2026-12-25). Same protocol as step 1.**
  Each game reports the doors (open or shut; not load doors, not moving, not one its own script moved while it does not lead), the locks (level only when locked) and the container contents (quest items left out, only once its game made them) of the cell its player is in, as the mod syncs only that cell's objects; and who holds each hold and the war objectives, while its war quest runs.
  The server compares a party member's game with the leader's for what both show, a little slower than other kinds (3 reports to open); a member ahead in the war is on purpose, and so are its holds then.
  A use of an object is noted by the user's game and by each game replaying it (done, refused, not shown); the games reporting the object are expected to see it.
  Unit tests `[audit]` (`audit_world.cpp`). Two games (`two-games-bugs.py audit-world`, both players through Mistwatch's door into the fort): 90 door and 210 lock comparisons alike, a jail door opened in the first game seen in the second 7 ms later, 270 hold and 660 objective comparisons alike, the hold the second game alone gave another owner named.
  Play check: a session together; the report names doors, locks and chests that differ, uses one game missed, and the war where it differs.
  Also which references the leader's scripts switch for the party are switched off in the player's cell, and the items lying there (placed ones and drops the server shares; no light sources, no quest items; stacks added up).
  Two games, the same test (2026-12-25): 30 comparisons a minute of each; the chest the second game alone switched off was named, and agreed again once switched back on.
- [ ] **A chest holds different gold in the two games (found by the audit, 2026-12-24, rig). Fixed, not in play.**
  Mistwatch02's container 4496A: 84 gold in the first game, 70 in the second, the other two items alike, after both players entered (the rig's two games load different saves).
  The mod gives a player entering a cell the server's contents (`OnAssignObjectsResponse`); why the gold stayed different is not known yet.
  Seen again on 2026-12-25, both runs alike: as the first game enters, its log says `Announcing this cell again`, then `RemoveAllItems: 4496A still held items after its removals ran out; what is left stays`.
  A cell announced twice gets its own list back from the server, so every container there is emptied and filled again; this one is not emptied fully, and what stays is added on top (70 + 14 gold). One player alone can meet it.
  Ruled out by reading the code: loot tables rolled again (`AddOrRemoveItem` and `RemoveAllItems` both leave the base container's leveled lists alone).
  Cause (rig, 2026-12-25): when all the items of an extra list are taken out, the game can leave that list on the item, counting below zero (50 coins taken, a list counting -50). The next emptying took it for one coin, so the pile went coin by coin (56 removals) until the allowed number ran out, with 14 left.
  Fixed: a list used up by a removal is taken out of the item, and one counting zero or less counts as nothing, also in what is sent to the server. Rig, final build: 70 and 70 gold.
- [ ] **An arrow on a fort's floor is an Iron Arrow in one game and a Nordic Arrow in the other (found by the audit, 2026-12-25, rig). Small, not planned.**
  Mistwatch02's reference 92D4F is placed as a random arrow, and each game rolls it for itself; the player who picks it up gets their own game's arrow.
- [ ] **A door locked in one game and open in the other while neither player is in its cell (found by the rig, 2026-12-24). Small, not planned.**
  Mistwatch's wooden door 3F562 was locked in the second game only. The mod syncs a cell's doors and chests to a player who enters that cell, and a door is used from beside it, so in play this can only show for a door on the very edge of an outdoor cell; the rig used it from the next cell.
- [ ] **The sync audit, step 6: where each VR player's neck, hands, hips and feet are, in their own game and where the other game draws them. Built, rig-tested, in play once (2026-12-25). Same protocol as step 1.**
  Both games read the joints for one same moment, every 2 s of the server's clock: the player's own body in the update that sends it, the copy as the last frame really drew it (`Audit/BodyAudit`), each blended from the two readings around that moment.
  The server compares each joint on its own: 10 cm for neck, hands and hips, 20 cm for feet. Without a body-tracking plugin a copy walks by its own animation, so its feet are on purpose, and its hips and neck are compared sideways and by the neck's height over the hips.
  The head is not compared: a player's own game pulls it into the neck, 1.8 units over it against 7.4 on the copy. Bodies are left out while a menu or the map is open. Flat players' bodies are not compared.
  Unit tests `[audit]` (`audit_bodies.cpp`). Two games (`two-games-bugs.py audit-bodies`, standing, turning the hands and walking): neck, hands, hips and feet 1 to 2 cm off on average; at most 9 cm, but for one hand once at 17 (2026-12-25, final build).
  Edge case seen: a player whose headset lies on the floor (head 43 units up, hands 7) has its copy's hands 24 to 30 cm off, as the copy's arms do not reach that far.
  Play check: a session together; the report gives how far off each part was drawn at most.
- [ ] **The sync audit also compares dead bodies and puzzles. Built, rig-tested, not in play. Same protocol as step 1.**
  Where a dead humanoid's body lies is compared by its pelvis, and named when it is more than 128 units from its owner's (`npc-body`). A body that settles by itself ends 10 to 60 units off.
  Where each pillar, ring, claw lock and puzzle gate stands is compared too (`puzzle-piece`); a gate its puzzle never moved is named as one the mod leaves to each game.
  An NPC that wears something else now has the differing pieces named, up to six of them.
  Two games (`two-games-bugs.py dead-bodies` and `puzzles`): every body thrown on an unfixed build was named, with how far; a gate shut in one game only was named.
- [ ] **The sync audit, step 4: lines heard, quest stages, stages set, scenes and quest items, in each game. Built, rig-tested, in play once (2026-12-25). Same protocol as step 1.**
  Every line a game plays is noted (its own from the speak hook, a replayed one where it starts, and one dropped as too far, without 3D, dead, or never started), once even when the game starts it twice; the server matches them by speaker and voice file across the games showing the speaker.
  Each game notes every stage of a party quest it sets (stage 0, the start, left out) with its moment; the server expects it in every game of the party within 35 s.
  Only what changed this session is compared with the party leader: the stage of quests a stage was set of, the quest items each player got since connecting (a game lacking one is asked how many it holds in any stack, as an item handed over carries no quest mark), and the scenes of party quests playing while the two are in range.
  Two games (`two-games-bugs.py audit-quests`, the Jagged Crown at stage 100 and its escort scene started in the first game): the stage set seen in both, the quest's stage alike in all 21 comparisons, the scene started in one game only named, lines matched 13 to 54 ms apart in this run and the fight's; one Mistwatch NPC's line the second game would not start, and one bandit taunt heard in its owner's game only.
  Play check: a quest together; the report names stages one game did not reach, scenes playing in one game only, lines one player did not hear.
- [ ] **An NPC's copy refused its owner's attacks, its weapon in its sheath while its owner had it in the hand (found by the audit, 2026-12-22 to 12-25). Fixed, rig-tested, not in play.**
  Cause: a copy is given the drawn or sheathed state it came with twice, half a second and two seconds after it arrives. An NPC that drew in between played its owner's draw, then the second pass put the weapon away again; the game refuses attacks from there for the whole fight.
  So every NPC who drew as a player came into range could stand there not swinging.
  Fixed: once the copy has played its owner's own draw or sheathe since it arrived, nothing is forced; when its game refused that, the owner's newer state is given instead (`Services/WeaponDrawRules.h`). The server also takes the drawn state from the draw itself, not only from the twice-a-second report.
  Unit tests `[weapon-draw]`. Two games (`two-games-bugs.py npc-draw`): a bandit drawing as its copy arrives had 28 attacks refused before and 1 after, its weapon in the hand in both games; one already fighting when the second game connected had its live attacks taken too, but for one of 13.
  In the last run (2026-12-25, final build) that second bandit drew and sheathed but never attacked, so that run says nothing about its attacks; the test must ask for some.
  A forced draw the game does not start is made again on VR (the put-away weapon entry below).
  Play check: come into range of NPCs as a fight starts; they swing at both players, weapon in hand.
- [ ] **The game crashes now and then with QuickLoot VR installed, as in the FUS list (rig, 2026-12-25 09:24, `SkyrimVR.exe+0x13548f8`). Fixed, not in play.**
  The mod keeps a deleted node's memory aside for up to two minutes, as some plugins write to bones the game has deleted. QuickLoot VR keeps its `LootMenu` node after the game deleted it and goes on placing it, and the memory was given back while it still did.
  In the crash a light's list pointer read 0xBD96000040A00000: the numbers -0.073 and 5.0, the z and y the plugin writes for that node (`freed node 'LootMenu' was written ... position (-10.000, 5.000, -0.094)`), at the very place in the memory.
  FUS logs of 2026-12-20 show three more given back while still written; the MGO list has no such plugin. The character creation crashes at `+0x1354C40` below are of the same kind: a position written over a pointer.
  The same position also turned up in other bodies' freed bones (12-20 and 12-25), so it can write there again long after, and the same value put back each frame could not be seen.
  Fixed: memory found written even once, and the `LootMenu` node always, is never given back (`BoneHoldRules`), a few hundred bytes each; a freed node's position is changed by the smallest step, so the same value put back is seen. The log's minute line counts those `kept for good`.
  Rig (2026-12-25, final build): two `LootMenu` nodes kept two minutes after they were freed, one written in 48 looks, the other in one only; no crash in the run.
  Play check: long FUS sessions with looting; no crash in the lighting code, and `kept for good` in the log stays small.
- [ ] **An NPC's put-away weapon does not show on its copy (found by the audit, one rig run, 2026-12-25). A likely cause fixed, not seen failing since.**
  A bandit whose copy came with its weapon out put it away a few seconds later: both games then have it sheathed and their animations agree, but the copy shows the weapon neither in its hand nor in its sheath, while the owner's shows it in its sheath (`npc-held ... in hand 0, in a sheath 0 there, in hand 0, in a sheath 1`), for 36 s, until it left.
  Seen once more on the rig: a copy made while a two-handed weapon was out had it neither drawn nor in a sheath, and said drawn once its owner had put it away. Twelve more tries were right.
  Likely cause, from the log: of a copy's two forced draws the first can stop at "asked to draw" (2 of 5 arrivals); when an action of its owner writes "drawn" over that, the second is skipped, and the weapon never comes out.
  Now the second is made again while the weapon, a bow too, still hangs in its sheath (`WeaponDrawRules::IsDrawDone`, VR only: a flat game cannot read the sheath yet), with unit tests. Reproduce: `two-games-bugs.py npc-sheathe`.
  Rig (2026-12-25, final build): 12 of 12 alike, drawn and put away, five of the copies made while the weapon was out. A bow was not tried.
  The test's earlier greens said little: out of a fight the bandit put its weapon back by itself before it was read. It is kept alerted now, and says NOT RUN when its own game does not have the weapon out.
- [ ] **NPCs dead in one game's save and alive in the other's (found by the audit, 2026-12-22). They die at once now; a body one game no longer has is left.**
  Read again on 2026-12-25: the game that has them dead sends their owner a killing blow, and all eight fell dead in the owner's game within 0.3 s (four outdoors as the second game connected, four in the fort), the server told each time.
  What the audit still names (`npc-missing`) is the body: the first game's save has cleaned it away, so only the second player sees a corpse there. The first reading, that they still stood for minutes, was taken from that line and is not shown by any log.
  To look at: one of them, killed while the second game was still loading the fort, stood dead and was laid down three times in 4 s (`BodyStand: dead C013E ... try 3`); whether it lay after that is not in the log.
  Related: "Rejoin near bodies" below, and "Dead on one side". Reproduce: `two-games-bugs.py audit` on the rig's two saves.

- [ ] **A sword equipped with the fists out stayed in the copy's sheath for about 7 s (play 2026-12-20 16:51). Fixed, rig-tested, not seen in play.**
  The step that moves a drawn copy's weapon from its sheath to its hand after a second (`PlayerCopyWeapon`) watched only players whose draw or sheathe had been relayed since their copy was made; a copy that arrived with its hands out was never watched, and the step never ran in that session's logs.
  Now a player's copy is watched from its arrival with the state the spawn carries (VR only); the entry waits for the copy's actor, and a re-sent spawn with the same state keeps the tries already made.
  Rig: `live-sword-copy-arrived-drawn` (the bot draws, leaves and comes back so its copy is made with its hands out, then equips a sword): red before (the sword in the copy's sheath for over 20 s), green now (in its hand 1.3 to 1.4 s after the equip, three runs, no re-sent spawn before the equip).
  Play check: fists out, wait until the other player sees you, then equip a sword; it shows in your copy's hand within about 2 s. Log on the other side: `PlayerCopyWeapon: copy X showed Y in its sheath for a second`.
- [ ] **The sword also showed late in the player's own hand (same moment). Not explained; a log line added.**
  On the rig a sword equipped with the fists out reaches the player's own hand 33 to 98 ms after the equip (`live-own-sword-wait`, eight equips), so neither the mod nor the game holds it back there.
  In play the player was punching (three swings while it waited) at about 21 frames a second; the rig's scripted controller swing does not count as a punch, so that case could not be tried.
  `OwnWeaponWait` lines now say how long each equip with the hands out took to reach the seen hand, and every draw slower than 1.5 s, with the swings and put-aways meanwhile (`[own-weapon-wait]` unit tests).
  Play check: equip a sword with the fists out, once standing and once while punching; read `OwnWeaponWait:` in your own log.

- [ ] **Measure how far the two games drift apart** (sync plan step 0). Each game's 2 s presence report now carries every character's place and health, on the server's clock; the server's DriftService compares each copy with its owner's game and logs `Drift:` lines (a difference that opens, how long it lasted, a summary each minute). Only measures: nothing is sent back or put right.
      A protocol change: every client and the server need this build together. Built, 12 unit tests (`[drift]`), reviewed; not in any deployed folder.
      Rig, two real games on one PC: a quiet minute gave 254 comparisons of 20 characters, none differing; a copy's health lowered in the second game alone (10 against 50) opened a `Drift:` line within 4 s. A copy moved 600 units snapped back to its owner's place, so nothing to report there.
      Found on the way: a copy's health changed in its own game stays changed, as the owner sends health only when its own changes.
      Since the sync audit these are `Audit:` lines, of the kinds for an NPC's life, place and health.
      First play, 2026-12-20 16:25-16:55 (MGO, build 4abe5821): 500 to 1100 comparisons a minute of 30 to 58 characters; place and life agreed but for a few 3-7 s gaps around hand-overs.
      What players saw go wrong was what NPCs did (walking on the spot, standing on a horse, gear gone), which the report does not carry yet: their action, mount and worn items are the next things to add.
- [ ] **A copy's health that changes in its own game is never put right** (drift, 2026-12-20). Copies sat at 10 health against 35 at their owner for 96 s; the owner sends health only when its own changes. Seen on the rig too (a copy lowered to 10 stayed at 10 against 50).
      Fixed, uncommitted, not seen in play: the owner sends each living NPC's health and its most every 3 s, and the copy takes a gap over 10 points and a tenth (at most 50) of the owner's health (`CopyHealthCorrection`, 5 unit tests), not raised within 1.5 s of a blow in its own game.
      Build 4abe5821-dirty.9e271b3, FUS only. Rig, two real games, `two-games-bugs.py copy-health`: red on the build before (copy 20, owner 50, 8 s after the copy lost 30), green on the fix (50 and 50).
      live-npc, live-copy-health-first and live-copy-bleedout ok, twice. One rig crash on the first run, not reproduced in two reruns: SkyrimVR.exe+0x2B57C3 from +0x70881E on a job thread, reading 0x500000009, a bear this game had taken over on its stack; the one health correction before it was one the old rule made too.
- [ ] **NPCs walk on the spot after the other player reconnects** (2026-12-20 16:29, the AP Helgen inn). On the disconnect every copy became the game's own for 4 s and its AI started a walk (`ActionFlood ... NPC_TurnToWalkRight90`); back as copies, the one `moveStop` sent was refused (`ReplayDiag: refused 'moveStop' on AAF99`), and since T-343 a copy's AI no longer ends a walk.
      The owner stood (`SceneSync: scene 8A2000FA has stood in phase 7`), so the copy walked against the wall until removed 2 minutes later.
      Likely fix, not built without a reproduction: the path that makes a reconnecting game's NPC a copy again (CharacterService, "its assignment went to another game") does not call `InterpolationSystem::WatchLostStride`, which the hand-over path does.
      On the rig (2026-12-25, `two-games-bugs.py rejoin-walk`, final build): a bandit both saves have ran offline in the second game (feet swinging 44 to 63 units), and its copy stood after the reconnect in all three tries, told a speed of 0.
      Its owner's is restrained, so it really stands: walking back to its post, or with its AI off mid-step, it still reports a walking speed, and earlier reds came from that.
      With Mirabelle Ervine as the NPC (two MGO games, build fc28d29, 2026-12-23) the test passed too: offline the second game walked her (feet swinging 146 units), and 15 s after the reconnect her copy stood (0), as her owner did. So that path does not reproduce it; what differed in play is not known.
      Left as it is until it is seen failing: the likely fix is one line.
- [ ] **A dead NPC's copy goes naked when its owner changes its gear after the death** (Lokir, 2026-12-20 16:34). The owner took the bound-hands item off the body and put three pieces on; each armor equip on the copy takes all worn armor off and puts it back (`InventoryService::OnNotifyEquipmentChanges`), three times in 24 ms on a fresh ragdoll.
      Nothing repairs it: the naked NPC check skips the dead. `two-games-bugs.py dead-gear` puts three pieces on a dead NPC and has not shown it so far; `live-dead-copy-hands` checks weapons and arrows only.
- [ ] **A beheading's second body falls without end after it changes owner** (2026-12-20 16:35, the first prisoner). Each game's beheading mod made its own body (known, line about the two bodies under "Helgen"), the server then swapped their owners, and the body player 2's game now owned fell to z -1195355: FallStop only catches copies.
- [ ] **After a reconnect, the other player's copy has a changed skeleton and more of its pose left to the game** (2026-12-20, after the shared sleep). Player 2 reconnected 24 s after waking; every copy of player 1 made after it went from 168 nodes and 220 flattened bones to about 211 and 177 within 10 s, and "transforms not written again" tripled (6.8k-13.6k to 25k-39k per 10 s).
      The sleep itself left one 166-degree head step in player 1's own pose, sent once. Fits "player 2 saw player 1 weird" (T-9); not known yet whether player 2 reconnected because the body already looked wrong.

- [ ] **Bodies fall through the floor in the other game (play 2026-12-25 evening, both players, build 490b1d8). Cause found, fixed in the client, rig-tested, not in play.**
  Everything an NPC does is sent with its owner's life state. Its copy took that state over, so a last movement of a dying NPC marked the copy dead before the death message came; the message then found it "already dead here" and did nothing.
  Such a copy never goes through the game's own death, and its body has no ground under it. In that session 39 deaths came by the message first and none fell; 13 came by the movement first and all 13 fell.
  A body made here for an NPC already dead in its owner's game was marked the same way just before it was to be killed: 20 of 25 fell. This is what killed the stand-ins of 2026-11-21 (see "Player 2's game slowed to 6 fps").
  Now only the death message lets a copy die (`ReplayedLifeRule`, unit tests `[replayed-life]`), and a dying NPC's last movements wait for it, half a second at most.
  Rig, two games, NPCs killed while they fight: before, 4 of 17 bodies fell, the 4 that were marked first; after, none of 20. Eight bodies already dead when the second player arrived: none fell.
  A body that still falls is put back up once only, until its owner has it somewhere else (not seen on the rig, as none fell).
  Play check: no `already dead here when its owner's word arrived`, and few or no `CorpseFall:` lines.
- [ ] **Bodies are flung away as they die in the other game (play 2026-12-25 evening, and every rig run before this). Cause found, fixed on VR, rig-tested, not in play.**
  The client's update runs on one of the game's job threads, in the middle of a frame, and killed a copy there. The physics then drove the body to a standing pose in a single step, and what it stood off that pose became speed.
  Measured on two games: hips 61 units under where that pose has them gave about 3600 units a second. The same NPC in its owner's game, killed by the game itself on its main thread, never got a push (24 deaths, 4 units up at most).
  Now a kill is carried out on the main thread at the start of the next frame (`FrameStartKills`), for a copy and for an NPC killed by another player's blow alike.
  How the body falls when another player's blow kills the NPC is not measured: in the one attempt no blow killed.
  `Actor::IsDead` says dead from the moment the kill is asked for, so what runs after it in the same update finds it dead, as before.
  A death is also told in the update that sees it, not up to 250 ms later: the copy stood at its owner's hip height meanwhile. That alone took the flings from thousands of units to hundreds.
  Rig, two games, six NPCs killed one by one: with both old ways the copies rose up to 6106 units and lay up to 4402 from their owner's; with the fix, in 36 deaths the copies rose 24 units at most, and 35 lay within 94 units of their owner's.
  Each game still lets the body fall by its own physics, so it can roll elsewhere on a slope or be knocked about by whoever stands in it. It is moved to its owner's place once the player looks away, as before.
  One of those 36 did: pushed 321 units sideways in its first second, in a fight at arm's length with player 1. What pushed it is not known.
  The test's second player never turns its head, so there a body in view is never put right; two out of view were, from about 80 units to about 30.
  Making the copy fall along its owner's bones from the first moment would end that too: an idea, not started.
  Rig tests: `two-games-bugs.py dead-bodies`, and `cleared-room`: the second player comes into a room the first has cleared, and finds the bodies lying the same.
  The flat game still kills in its update; whether its copies are flung was not measured.
  Play check: bodies fall where they die in both games; the audit's `npc-body` lines name one that does not.
- [ ] **A copy can die when its owner's highest health drops (rig only, 2026-12-26). Not fixed.**
  The lower maximum and the lower health are both sent, and the copy loses that health twice. One set from 490 to 8 left its copy at -473: dead, while its owner's NPC lived on, and nothing puts a dead copy back up.
  Seen only when a test set an NPC's health by script. In the play of 2026-12-25 evening the sync audit found no NPC dead in one game only.
  The health an NPC copy has must be kept when its maximum is lowered (`ActorValueService::OnActorMaxValueChanges`).
- [ ] **A cut-off head's body falls and comes back over and over (play 2026-12-25 19:25 and 19:28).** Not changed itself, but it should stop with the entry above.
  The beheading mod's second body was made 25 times in player 2's game: it fell, was switched off, and was asked for again. The mod is not on the rig, so this is only seen in play.
- [ ] **A pillar puzzle, its gate and a claw door stand differently in the two games (play 2026-12-25 evening, build 490b1d8). Fixed in client and server, rig-tested, not in play. Protocol change: every player and the server need the same build.**
  Each game turned its own pillars from where its own save had them, and nothing compared them; a use made while a pillar turned was lost in one game. A claw door opened only for the player with the claw.
  Now the server keeps where each pillar, ring, claw lock and puzzle gate stands. What was used in this session counts for everyone, else the game of the player who joined first; the other games turn theirs to match (`TurningPieceService`, `TurningPieceRules`, `TurningPieceRecord`, unit tests `[turning-pieces]`).
  A gate is shared only once the puzzle's lever or a pillar moved it, as the same script is on trap and quest gates of those dungeons.
  Rig, two games, Bleak Falls: pillars that start differently are the same within 10 s of coming in; lever, wrong lever, a pillar turned off again, both players on one pillar, and coming back after it was solved all end the same, gate included; the claw door opens for both. Before the fix the pillars, the gate and the lock differed.
  A review then found cases that went wrong, all reproduced on the rig before they were changed: in Saarthal one use turns several pillars, and the games turned them back over and over; at Reachwater Rock the claw opened the inner locks for its owner only.
  Pieces that hang on the used one now count as used with it, a claw lock is told whenever it opens, and followers turn a piece only after the pieces it hangs on.
  A pillar's script loses count when two pillars turn at the same instant, and the puzzle's lever then moves nothing for good. A game that followed another turned them all at once; it now turns one a second.
  Two uses that reached the client in the same frame were never told, as the pillar already stood still again by then, and 3 seconds later it was turned back: 3 of 20 quick solves on the rig, and none of 30 with the fix.
  The player who joined first now has an unused puzzle right also when the other game looked at it first.
  Rig on that build (`two-games-bugs.py puzzles`): Saarthal's four pillars turned once each in both games and the claw opened all four locks at Reachwater Rock.
  In Bleak Falls either player's lever moved the gate in both games, also after the second game had turned its pillars back to match.
  A gate moved by something else than its puzzle is left to each game again, unless this game was the last to say where it stands.
  Open: once on the rig, a pillar of the second game was used by one of that game's own characters at the moment the test turned it, and nobody is known to have used it. Both games then agreed on the wrong position.
  It did not come back in 20 repeats of that moment. The log now names who used a piece (`TurningPiece: ... used by ...`).
  Known: a gate opened in an earlier session is brought in line only at the next use of the lever or a pillar. After many quick uses of a pillar the other game may show it wrong for about 3 seconds.
  Known: a player who pulls the lever in the first 10 seconds or so after coming in, while the pillars still turn to match, can open the gate in the other game only. The next pull puts it right.
  Known: who came in first and turned only some pillars can see the others turn when the player who joined first comes in with another save. Both games still show the same.
  Known: a player who joins with all four Saarthal pillars standing elsewhere sees them turn for up to about 24 seconds. What that player uses meanwhile further down the chain can be undone, in both games.
  Known from a review, not seen: when both players use the same pillar within a moment of each other, the later use can be undone in both games.
  Known from a review, not seen: a pillar used in the first 3 seconds after coming in, before its cell was looked at, can stay different until its next use.
  Known from a review, not seen: a pillar turned to match at the same instant as another is used can still lose the script's count, and that game's lever then moves nothing.
  Not covered: the second chain of pillars in Kolbjorn Barrow, the trapdoor in Folgunthur and one outdoor gate (they are doors, not activators), and an outdoor puzzle over two cells, which is noticed only when used.
  Not tried: the other puzzle dungeons, three players, and the flat game.
  Play check: the puzzle and the door look the same to both players; `TurningPiece:` lines in the client log say what was used here and what was moved to match.
- [ ] **A pillar in Saarthal turned twice from one use (rig, two games, dev, FUS, 2026-12-28, once in seven runs). Cause unknown, not seen in play.**
  Both games agreed (the third pillar at 2 instead of 1). The first game logged a use of that pillar by its own player (`TurningPiece: 725B7 used by 14 of this game`) at the moment the first pillar's use reached it; nobody touched it, and no line says this mod moved it.
  50 uses in one game, 25 connected and 25 offline, were all right, so it may need two games. Interactive Activators VR uses rings in the player's name; whether it did so here is not proven.
  Next: 25 uses with two games, with the caller of that use logged.
- [ ] **A claw door's rings did not turn for the other player (play 2026-12-27 09:14 on MGO). Fixed, rig-tested with two games on FUS and MGO, not in play. Client only, no protocol change; every player needs the new client to see it.**
  The rings' scripts were already in step. Interactive Activators VR, in both modlists, draws a wheel of its own that only a hand turns, and keeps the script's animations from it.
  Now a game turns that wheel itself, in about two seconds, once its script stands where the other games have the ring (`TurningPieceService::ShowWhereItStands`, `VRBodySync::TurnPart`). The angles are those of the ring models: 0, 119 and 242 degrees on the outer ring, 0, 112 and 235 on the others.
  That mod must not be told by its own event (`StartState01` to `03`): for 20 seconds after one it copies a leftover spin onto the wheel, which jumps every frame and stops anywhere. It does so by itself as a door loads, so a ring just found is put straight too.
  A ring or pillar left between two symbols has a script that takes no use any more; once another game says where it stands it goes back to its last position after 10 seconds and follows from there.
  Rig (`two-games-bugs.py rings`, Reachwater Rock): the turned rings stop on their symbols, and after three turns each the door looks exactly as at first. On 98c6d708 the picture did not change, and a ring left between two symbols never followed.
  Again on dev after main came in (v1.9.84-9-g4eb6a970-dirty.2a3209a, FUS, 2026-12-28): `rings` 4 of 4.
  Not on the rig: a ring turned by a real hand, and two players on one ring at once.
  Known: a ring whose script is already between two positions as its door is first seen stays so until a hand turns it.
  Since a review: a wheel still being turned as a save is loaded or the connection ends is put straight to its symbol, so that mod does not take a half-turned one for a turn by the player.
  Play check: each player turns a ring by hand and the other watches it; the log says `TurningPiece: ring ... its wheel is turned there`.
  Play check: grab a ring while it is turning by itself, and hold one still for more than 10 seconds while the other player turns it. Nobody knows yet what the hand and the turning do to each other; the ring should end on a symbol, the same for both.
- [ ] **What one player swept off a table stayed on it for the other (play 2026-12-27 09:30 on MGO). Fixed, rig-tested with two games on FUS and MGO, not in play. Client only, no protocol change.**
  Five or more objects that began to move at once were taken for a cell settling or a blast and not sent (`27 objects began moving at once ... not sent`), so they stayed where they were in the other game.
  Now those that lay still before are sent once each, where they come to rest; a cell that is still settling is left out as before (`DroppedItemService::UpdateWorldObjects`).
  Rig (`two-games-bugs.py swept-table`, the Bannered Mare): the 11 to 24 things thrown off a table all lay within 30 units of the same place in both games in four runs of the test as it is now, three on FUS and one on MGO; before the fix 11 of 19 did not.
  Not all of it follows when the other player stands right at the table: in two of the first runs 1 of 22 and 5 of 21 things ended elsewhere. The log explains one of them (`moved next to another player's copy; not sent`, left to that player's own game on purpose); the cause of the others is unknown.
  The test now keeps the second player further off and counts only what lay on or by the table.
  Since a review: loading a save or losing the connection starts the watch over, so things the save puts back on the table are not taken for a sweep; and a thing this game was not watching yet when another player moved it counts as watched from then on, so it needs the same 4 seconds of rest as any other. One it was watching already keeps its older time; no log shows harm from that.
  Rig on dev, FUS, 2026-12-28: `swept-table` ok (28 things), `table-load` ok and red on the same build without that call (34 things of the loaded save sent as a sweep; none jumped in that run).
  Open: a blast that both games play. `blast-in-both` is red on dev (one run on FUS, 2026-12-28, both games sending): of 19 things 18 lay the same in both games, and 9 of them jumped 213 to 692 units in the second game, 2.5 to 5 seconds after the blast.
  Each game throws the things its own way and sends where they come to rest, and the later word counts. The 19th lay 312 units apart: the first game left it to the other (`590EE moved next to another player's copy; not sent`), and the second did not send it either.
  Letting one game decide would end the second case, not the jumps: the other game has still thrown the things its own way. To decide by player 2.
- [ ] **T-310: new players are told how to open the in-game menu. Built, rig-tested on FUS, not in play. Client only, no protocol change.**
  15 seconds after the last loading screen a message says "press and hold both thumbsticks to open the menu" (`VRPanel.cpp`), once per game start.
  It stops for good once the menu was opened that way: `%LOCALAPPDATA%\SkyrimTogetherVR\menu-opened-once` remembers it for this Windows user, on every modlist. Deleting that file brings the message back.
  Rig, on dev after the merge of main: shown at the first start, `live-menu-chord.py` 5 of 5 wrote the file, no message at the next start.
  Play check: a player who never opened the menu can read the message in the headset, and it is gone at the next start after opening it.
- [ ] **A thing that keeps rolling can not be taken by the other player (play 2026-12-27 09:30 on MGO). Open.**
  A slowly rolling egg and some carrots were sent as moving for 55 to 75 seconds by player 2's game, and player 1's game held them in place meanwhile. HIGGS most likely cannot take a held object; that part is not proven.
  Idea: stop sending one that only creeps, or let go of it here when this player's hand comes near.
- [ ] **Play 2026-12-25 on MGO (5ef3764, both players, 43 minutes): the sync audit's first real session.** Every fault the players noted was in the logs; the entries below say what is fixed since.
  No fault in: who is alive, deaths, quest stages, doors, the war, the time of day, the weather. Locks and chests differed once each.
  Of 246 attacks, blocks and staggers the other game should have shown, 6 were refused; 4 more were missed, all after player 1's crash. The QuickLoot VR crash was not tested: MGO does not have that mod.
  The audit's false alarms: animals counted as naked or badly dressed (nearly all of `npc-dressed`), and hands and hips a few centimetres over the limit while moving. Both changed since: only pieces taken from what an NPC wears are compared, so an animal's skin no longer counts, and a joint is judged against the path it moved on.
  To look at: until both entered Whiterun, player 2's copy in player 1's game hit every NPC around it twice a second (23697 `hit` events player 2's game never had), as an aura would.
- [ ] **Player 1's game was ended at 12:02:59 by this client's own crash handler (play 2026-12-25).** Fixed in 313cc6c, rig-tested, not in play.
  TheNewGentleman, on its own thread, read an actor that had just been removed. Its code has a guard around that read (`__except`), so the game would have gone on.
  Windows shows every fault to this client's handler first. It took the fault for a crash: it wrote a small dump, with every thread held for 24 s, and called the crash logger, which ends the game.
  Now such a fault is let through when the code that ran into it is sure to catch it (`HandledFault`): the log says `HandledFault:` and nothing else happens.
  Rig: a small DLL with the same kind of fault and guard ended the game in 4 s on 5ef3764, with the same calls in `process-end.log` as in the session; on 313cc6c the game ran on. Unit tests `[handled-fault]`.
  Still treated as a crash, as before: a fault in the game's own code or past it, which has no unwind data, and a guard that asks a filter first.
  Of the 20 crash reports kept on this PC since 2026-12-05, only this one had a guard around its fault.
  Play check: a `HandledFault:` line in the log of a game that went on.
- [ ] **Nothing new loads for 20 s, and a weapon taken out meanwhile cannot be seen (play 2026-12-25 11:38 and 12:02, player 1).** Cause not known, not fixed.
  From 12:02:36 no 3D loaded for about 20 s after walking to Bleak Falls Barrow; the same had happened at 11:38 near Whiterun. Player 2's game loaded the same places in time.
  The greatsword equipped at 12:02:40 showed in player 1's hand only at 12:02:59. Every other weapon that session took under 2 s.
  Not the disk (137 MB/s read, no read over 36 ms, no error), not memory running out, not the frame rate (about 30 fps meanwhile).
  A lead only: a thread of Extended Projected Materials Framework (XPMF.dll, part of MGO) was fully busy around both stalls, but also between them.
  313cc6c logs where every thread is when a character close by or this player's weapon has waited 5 s for its model: `SlowLoad:` and `Threads:` lines, three times a session at most (temporary).
  Rig: no `SlowLoad` line in two games that loaded normally; the `Threads:` report, triggered by hand, took half a second and the game ran on. A real stall was not reproduced.
  Play check: when a weapon or an NPC cannot be seen for some seconds, note the time and keep the log.
- [ ] **A loading screen over 25 s is made longer by this client's own freeze report.** Known from the logs, not changed.
  The watchdog writes a small dump in every load that long, with every thread held: 8 s in the session of 2026-12-25, 1 to 15 s in others.
- [ ] **An NPC that sits or lies down was not seen moving when a player whose game does not run it moved it (play 2026-12-25 11:30, Embry and Sigrid). Fixed, rig-tested, not seen in play.**
  Such an NPC is not taken over (`WhyHeldNpcStaysWithOwner`), as it could lose its seat, and only the game that ran an NPC sent its bones.
  Now the holder's game sends the bones of such an NPC too, the server passes them on, and the game that runs the NPC draws them. The same goes for another player's follower, a temporary NPC and a rider.
  Not for a creature without a human's skeleton, as a pose holds a human's bones: how a hand bends it is seen only by the player holding it.
  One that stays with its owner (a horse, or a summoned wolf) is not sent at all; the holder's log ends `left to its owner, and only this player sees the hold`.
  One that stands (a wild wolf, a spider) is taken over as before, and the others see where it goes; the holder's log ends `asking for it, so that this side sends where it is, not how it is bent, as it has no humanoid skeleton`.
  An NPC that gets up from its seat in the hand is taken over once it has been on its feet for 2 s, so that a copy that reads as standing for a moment does not cost it its seat (`HeldClaimRule.h`).
  The protocol is unchanged, so old and new builds can play together, but it shows only when both games and the server have the new build.
  Tests: bot pair `heldbones` red on the server before and green; rig on FUS (2026-12-25, build v1.9.83-106-g4d887261-dirty.bc1fb4f): `live-npc-held-elsewhere` ok (Lydia standing, the bones sent by the bot) and `live-npc-held` ok; both ok again on v1.9.83-107-gfeed5cb9-dirty.9bb123b, with the 2 s wait. A real hand on an NPC that sits can only be checked in play.
  Play check: the player who joined the other one takes a sitting NPC by the arm or the head for some seconds and moves the hand; the other player sees it move, and it stays in its seat. Then the other way round.
  In the holder's log: `HeldActor: NPC <form> (server id <id>) is held here, but it sits or lies in furniture, which a takeover could make it leave; left to its owner, which is sent its bones`.
  In the other player's log: `HeldActor: NPC <form> (server id <id>), which this game runs, is in another player's hand; showing what the hand does to it`, and after the hold `is no longer shown in another player's hand, after <ms> ms`.
- [ ] **A dead body held still in a hand could drop for the other player (rig, 2026-12-25). An older bug, fixed, rig-tested, not seen in play.**
  Its game stopped sending it for good when the search for its bones, every 5 s, fell on the update that found it lying still: about half the holds of a minute.
  Rig on FUS (2026-12-25, build v1.9.83-107-gfeed5cb9-dirty.7f58647): `live-body-hold`, which holds the body for a minute, ok three times.
  Its neighbours on dirty.fc27337, where only a log line is newer: `live-copy-carried`, `live-corpse-dragged` and `live-npc-held` ok.
  Play check: hold a dead body still for a minute; it stays in the hand on the other player's screen.
- [ ] **A raised corpse that crumbled in its owner's game stayed a whole body in the other one (play 2026-12-25 11:57).** Not fixed.
  The necromancer died, and 8 s later the body lost its 3D in player 1's game. Its character went to player 2's game, which still showed a body; the audit named it missing for 231 s. That the game turned it to ash is taken from how raised bodies end, not from a log line.
- [ ] **A head cut off in one game floats in the other, over a body that keeps its own (play 2026-12-25 11:59).** Cause known, not fixed.
  The beheading mod makes a second actor for the head. It is sent as an ordinary NPC, without what hides the rest of it, and the beheading itself is not sent. Related: "A beheading's second body falls without end".
- [ ] **NPC copies walk on the spot, or glide with still legs (play 2026-12-25 11:49, Nelkir; `npc-legs`).** Cause not known.
  157 times in the session, 55 of them over 10 s, the longest 118 s; 139 in player 2's game, as player 1's runs most NPCs. 88 glided while their owner's walked, 69 walked on the spot while their owner's stood.
  Nelkir's copy refused a `moveStop` just before one of them, so a refused start or stop that is never made again is the first thing to check.
  Seen on the rig (313cc6c): `two-games-bugs.py npc-sheathe audit`, where the second player reconnects several times; ten NPCs then walked on the spot in that player's game while their owner's stood.
- [ ] **Found by a review of the whole audit set (2026-12-25), by reading the code. None was seen in play or on the rig.**
  Fixed in 313cc6c, not in play:
  - The audit read NPCs' bodies from the mod's own update, beside other game threads; a weapon or body swapped at that instant could crash the game. It now reads between frames on the main thread: 0.6 ms at most on the rig, 1.4 ms once right after a load (`audit` in the `Perf` line, with its longest).
  - An NPC who draws while its copy still waits for its 3D: the draw played before the inventory was given, and the queued one was dropped. The copy is now given what its owner did meanwhile (`AtArrival`).
  - An NPC whose draw or sheathe is broken off: the server took the new state from the action. Its owner now says so after 3 s (`Weapon of ...: its last draw came to nothing`), once the weapon is all the way out or away; one left halfway is not corrected.
  - `ShownBody` forgets the nodes it kept at a loading screen.
  Rig: `npc-draw` and `npc-sheathe` pass; unit tests `[weapon-draw]`. The broken-off draw was caught once on the rig, an NPC whose fight ended as it drew, and the server was told; the early draw was not seen happening.
  Still open:
  An NPC given its inventory by the mod loses the game's note that its leveled items were already rolled (`DropSpentList`); a script that then changes its outfit could give it a second set.
  A chest or NPC with a quest item: a tempered or enchanted item put back there may come back plain (`RemoveNonQuestItems`). Older than this set.
  The QuickLoot VR fix starts only once an NPC with a face is loaded: a save loaded in an empty house is not covered until then.
  After a loading screen the skipped frame ends should be counted, or one false `body` line follows.
  Rig tests that can pass without proving much: npc-draw and npc-sheathe do not check that the reconnect worked, audit-fights passes when every attack was refused, dead-gear does not check that the pieces went on. audit-quests can fail by reading the log too early.

### Next play session

All of this needs build dd9f756 or later, on both players and the server (a protocol change: an older client cannot join). Do what you can, in any order. Each line says what
to do, what you should see, and what to read in the log if you don't. "It looked fine" is a result too: say so.

Before you start: don't play the vanilla Helgen intro together. Player 2 stays tied, because Ralof is a copy in that game and
his scene never finishes. Use an alternate start, or connect after the intro.

- [ ] **Under a loading screen the frame end no longer touches the world (third code audit, 2026-12-23). New, rig-tested, not seen in play.**
  The frame end poses the other players' copies, gives them their places and drives their weapon bodies.
  Under every loading screen it ran on the loading screen's own thread, while the main thread loaded and freed the 3D, cells and Havok worlds it touched: `a frame ended on thread X, not the game's main thread Y` right after `Menu queued: Mist Menu`, in 58 sessions on player 2's PC.
  It now does nothing on any thread but the main one; in play it runs on the main thread, as a measurement of the held-NPC look showed (since removed).
  Same build, from the same audit: a player who leaves as their character appears here no longer crashes the overlay (`OverlayService::OnWaitingFor3DRemoved`), the chat's set-time command is raised on the game thread, and `Voice: could not open a voice for player <n>` is logged once per player instead of up to 60 times a second.
  Build v1.9.83-89-g62ff0107-dirty.fc28d29 in both play folders; no protocol change. Rig (FUS, 2026-12-23): `live-load-copy-removed` ok, 12 save loads while connected with the bot's copy near, about 500 to 1,500 frame ends skipped under each loading screen, the game alive; `live-copy-walk-posed` and `live-copy-through-door` ok (that script takes the NPC through the door, not the player, so it crosses no loading screen). Every TEMPORARY line of that session came right after a loading screen, none in play.
  Rig (MGO, 2026-12-23): the new `live-copy-posed-after-trip` ok, the copy posed at every frame end again after the player's own trip into Riverwood's inn and back (two loading screens); two MGO games played 30 minutes of tests with the same lines only after loading screens.
  Play check: go through doors and fast travel with the other player near; their copy is posed (arms, weapon) within a second after each load. Once a session your log says `VRBodySync: a frame ended on thread <n>, not the game's main thread <m> (a loading screen); such frames leave the world and the copies alone`.
  Then read every `VRBodySync: TEMPORARY <n> frame ends skipped on thread <t> in the <s> s up to this one on the main thread`: each must come right after `Menu queued: Loading Menu` or `Mist Menu`.
  One with no loading screen before it means frames end off the main thread in play too, and the other player's copy flickers to the game's stance at those frames: report it.

- [ ] **A living NPC held with HIGGS is now seen by the other player (T-164). New, rig-tested, not seen in play. A protocol change: every player and the server need the new build.**
  Player 2 grabs a living NPC that stands near player 1 by an arm or the head, holds it for a few seconds and moves the hand; on player 1's screen the arm or the head follows that hand. Then player 1 grabs one.
  In the holder's log: `HeldActor: <form> (<name>) is in this player's right hand`, `HeldActor: NPC <form> (server id <id>) is held here; asking for it`, `Gained ownership of actor <id> (form <form>)`, `VRBodySync: NPC <form> is held here, sending its bones to the other players`.
  In the other player's log: `VRBodySync: posing NPC <form> from its owner's bones (a hand holds it over there)`.
  Not handed over: the holder's log says why (`left to its owner`), or the server's log says `Rejected claim of an NPC in a player's hand`.
  How long HIGGS holds a standing NPC is not known yet: `HeldActor: <form> is out of this player's hands after <ms> ms` says.
  Then player 2 grabs an enemy in a fight: it is handed over the same way, and fights on in both games after the hand lets go.
  Then player 2 grabs an NPC sitting on a bench or chair: it stays seated in both games, and the holder's log says `it sits or lies in furniture, which a takeover could make it leave; left to its owner, which is sent its bones` (the item above on NPCs that sit says what the other player sees).
  The rig held only knocked-down NPCs, and its HIGGS let go of them after about a second.
  A TEMPORARY line in the holder's and the other player's log: `HeldActor: TEMPORARY this game gave back the last reference to <n> bodies (the last of <form>), <m> of them still in a world` must never show an m above 0.
- [ ] **A save loaded while connected crashed when the other player's copy was removed at that moment (T-351, `SkyrimVR.exe+0x714EB2`). Fixed, rig-tested, not seen in play.**
  Cause: a removed copy is switched off at the next frame start, and once the game has built its load request it carries that out only inside the load, after the load has deleted the copy; the switch-off then ran on the deleted copy and crashed in the movement code (stack: `BGSSaveLoadGame::LoadGame`, `BSTaskPool_HandleTask`, `TESObjectREFR::Disable`, `MovementControllerNPC::dtor`).
  Now a switch-off waits from the moment the game builds its load request (SkyrimVR+0x594D80) until the load has finished, as the load deletes the copy itself.
  Every load builds that request: from the journal or the main menu, the game's reload after a death, which does not pass `Load_Impl` (six such loads while connected in this PC's logs), and a yes at the missing-content question.
  The hook on `Load_Impl` now takes the game's own arguments: before, every load it saw got device 1 instead of -1 and an undefined check for missing content, so that question may now come more or less often than before.
  Rig, `live-load-copy-removed` (the journal open, the bot leaves as the load is asked for): red on the build before (removal 7 ms before the request, the crash 440 ms later), green on v1.9.83-85-gb04ce659-dirty.e66d12f (two of twelve loads hit that window, the switch-off left to the load 2 and 7 ms after the request, the game alive).
  Not covered: a switch-off at the start of the frame in which the request is then built (on the rig also DevBench building it on its own thread during that frame start, so a rare red of `live-load-copy-removed` on MGO is not the fix failing), and loading screens of doors and travel (not known whether they do the same).
  Dropped items and projectiles another game removes are switched off with the same disable, which does not wait for a load (`DroppedItemService.cpp`, `Projectile.cpp`): a load crash with one of those in its stack is likely this.
  A yes to the missing-content question builds the request too: seen in the MGO play of 2026-12-25, in the same millisecond.
  Play check: nothing to do on purpose. When a save is loaded from the journal while connected, the log may say `CopyOff: <form> left as it is: a save load was asked for, and the load deletes it`, and the game loads; in the hub, no more `+0x714EB2` crashes right after `SaveLoad: load requested`.
- [ ] **A left-handed player's sword jumped to their copy's right hand once they stood still. Fixed, rig-tested, not seen in play.**
  Whether a weapon's grip could be reached was measured from the skeleton's attach node, which a left-handed sword shares with the shield, and the game's animation can move it far from the hand (52 units on the rig).
  It is measured from the hand now.
  Rig: `live-weapon-grip-left` red on the build before, green with the fix.
  Play check: a left-handed player draws and stands still for half a minute; the sword stays in the left hand on the other screen.
  Untested on MGO's XPMSE skeleton.
- [ ] **A new party leader kept the old leader's weather for good. Fixed, rig-tested, not seen in play.**
  A member's game forces the leader's weather over its own, and nothing let it go when that member became leader, so it never changed again for the whole party.
  Rig: `live-weather-lead` red on the build before, green with the fix.
  Play check: the leader hands over the lead; the weather goes on changing for both.
- [ ] **A copy that comes with its sword drawn stays half-drawn (rig, 2026-12-18; broke with 347e056a). Fixed, rig-tested, not seen in play.**
  Since `CopySheatheGuard`, the second pass of a draw found the copy already drawn and forced it again, which left it in "wantToDraw" for good: the sword was in the hand, but blade stop and clashes did nothing against it (`live-blade` failed three times in three).
  Now a copy drawn by the second pass is left as it is.
  Play check: draw your sword, then walk up to the other player from out of view; their sword stops on yours. Log: `Weapon of player copy X already drawn, left as it is (second pass)`.
- [ ] **Four small faults found by reading the code (2026-12-18). Fixed; only the first has a unit test, none seen in play.**
  `/settime` with a minute of 59 moved the clock to the next hour.
  `/kick` removed a player who was in another party than the leader's.
  A chat message from a player with no character yet was handled as if they had one (server).
  A leader who handed leadership over kept starting road encounters.
- [ ] **27 small faults found by the code review of 2026-12-26 (client and server, same protocol). Built, unit and bot tests ok, rig-tested on FUS; none seen in play.**
  Server: a second login on one connection crashed it; anyone could set the time in an admin's name; an admin's game read the server's log lines as answers about NPCs; a list of dropped items this server cannot read is now put aside as `dropped_items.bin.old`.
  Client, after a lost connection: an NPC or a body in the other player's hand kept that pose, an item in it hung in the air, and a friend's server was tried again only at its last address.
  Client, crashes on missing things: a spell whose caster is gone, a projectile the game did not make, a spell, shout or enchantment this game does not have.
  Experience earned alone is no longer given to a party joined later.
  Build v1.9.83-109-g3567ac4e-dirty.466a940, 2026-12-26: `TPTests` 516 of 516, `run-bot-tests.ps1 -Script second-login.txt` (new) ok, all 17 pairs of `run-all-pairs.ps1` ok; a server started with an unreadable list put it aside, and with a real one loaded its 38 items.
  Rig, FUS, same build, 2026-12-26: `live-corpse-drag-lost` (new: the connection dies while the other player drags a body) red on v1.9.83-107, where the body stayed at that player's hand even after the reconnect, ok now.
  `regress.py sweep --impact`: 22 of 27 scripts ok, no crash; `live-arrow-hand`, `live-corpse-place`, `live-load-offline`, `live-defender` and `live-takeover-lost` gave no pass, as on the builds of 2026-12-24 on the same PC.
  Play check: the other player holds an item in the air, or an NPC, and you disconnect with the menu's button in that moment; the item falls and the NPC moves normally again.
  (The other player leaving, or a server that dies, is no test for the item: it is let go after two seconds without news anyway.)
  A dead body the other player drags in that moment lies again where the drag began, as its ragdoll here never moved; after a reconnect it goes to its place.
  Both cast spells with one and with both hands; the other sees them.
- [ ] **On MGO's skeleton (XPMSE), the other player slid and walked oddly. Fixed, rig-tested on MGO, not seen in play since.**
  The walk animation's rebuild switched itself off: XPMSE and other skeleton mods put helper bones between the bones, and the rebuild took them for something outside the skeleton.
  The legs were then left as the last pose was drawn while the body travelled. In play, 2026-12-19, both games logged `the walk animation's rebuild is off` at the start.
  Rig: `live-copy-walk-posed` on MGO red before (a drawn foot moved 1 to 3 units while the copy travelled 250), and it now checks the drawn legs, not the game's animation.
  Since 859d1fd the rebuild covers the whole body (item "After a sleep, the other player's fingers..."); `live-copy-walk-posed` on MGO, 2026-12-21: ok in the second run (the chest at most 10 units off the hips); in the first, on the freshly started rig, the copy was never posed.
  Play check: walk and run beside each other; the other player's legs step. Log: no `rebuild is off` line.
- [ ] **The other player's drawn sword sat wrong in their hand. Fixed, rig-tested, not seen in play since.**
  The pose moved the node that holds the weapon and left the weapon's model where the walk animation had it: on the rig's MGO, 22 units and about 30 degrees off the owner's grip.
  Everything below the holder is now placed from it, and the referee has a rule for it (`weapon-loose`).
  Rig: `live-weapon-grip` now compares the client's `GripDiag` lines; after the fix the copy's sword reads the same place and angle as the owner's own.
  It was also drawn at the body's size (15% small on the rig's character); it is drawn at full size now, as its owner sees it, and its blade contact reaches as far.
  The copy's blade length now comes from the weapon's own data; it was read from a box that did not match where the copy's sword was drawn.
  The weapon's physics body, what a hand or an object bumps into, keeps the body's size.
  Play check: each draws a sword and compares. Log: `GripDiag` lines, temporary, own and copy in the same words.
- [!] **Another player's body flickers again outdoors around Helgen (T-9; play 2026-12-19 21:29-21:34, after sleeping). Not fixed, cause not found; TEMPORARY logging.**
  In Seen's game the copy's pose was lost at more than a quarter of the frame ends for its whole life (`moved by something else`), its bones reached 7 times their length, and some rotations were no rotations (`a bone the renderer cannot use`). The other game saw less of it.
  It follows a sleep, as the players saw it: since 2026-12-12, a 10 s window with more than a tenth of its frame ends lost came only after one (12-13, 12-16, 12-19), apart from one single window and the warped-bodies build of 12-17. Not every sleep brings it.
  On 12-19 the copy was clean before the sleep; the one made about a minute after it was bad from its first window. A guess, not shown: the game updates that copy while the frame end is writing its pose.
  Rig, 2026-12-20 (MGO): `live-pose-kept-after-sleep` read clean before the wait, after it, for a copy made after it, and after a loading screen (0 to 2 frame ends lost in 10 s). It does not reproduce the flicker.
  Not reproduced on the rig: at the Helgen spot the test copy was never drawn. `live-pose-kept` now allows 2 such frame ends in 10 s, not 99; not run since the change.
  Play check: play around Helgen together, then send both logs, whether it flickered or not. Read `PoseKeepDiag: copy X, why it moved:`.
- [ ] **After a sleep, the other player's fingers, and the sword or shield in their hands, hung loose by their hips (play 2026-12-19 and 2026-12-20, in every session after a sleep). Fixed, rig-tested on MGO, not seen in play.**
  The pose is written onto a copy and written again after the game's own update of it. A bone that rounding had moved, or that the game updated at the same moment, was skipped and kept the walk animation's place, and the pose only turned it along with the hand, so it never came back.
  Not caused by the sleep itself: a copy that stands still with its arms down shows it too, more often in a quiet room.
  Now the whole body, not only the legs, is built again from the walk animation at every frame end before the pose goes on, and a node that only moves along with its parent is kept square.
  Rig on MGO, `two-games-helgen.py` (two real games sleep in the inn): on the played build 87d5aa6 the fingers were 43 to 48 units from where the owner had them from 3 s after waking on; on 859d1fd 1 to 3 units. The script now checks it.
  Play check: sleep together, then hold your hands up in front of each other; the fingers and a drawn weapon stay in the hands.
  This rebuild now also runs for a player with leg trackers, whose legs the pose writes over it; the rig has no leg trackers, so only play can check that their copy's legs still follow the trackers.
- [ ] **NPCs said only the first sentence of a line in the other player's game, or the rest came late (play 2026-12-20). Fixed (client, same protocol), seen working on the rig, not seen in play.**
  Since T-343 a copy runs no AI: its scene starts a line, but only the AI goes on to the line's next sentence.
  Now a later sentence (a voice file ending in `_2.wav` and on) from the speaker's game is played on the copy as it comes.
  Rig on MGO, 2026-12-20, `two-games-helgen.py`: in the inn `Dialogue: AAF98 (server id ...) says ..._3.wav in scene 8A2000FA (sender's phase 3); a copy says only a line's first sentence by itself, so the sender's plays`.
  Play check: a long line in a scene is heard whole in both games.
- [ ] **Alduin slid through the air at the execution instead of flying (play 2026-12-20). Fixed (client, same protocol), rig-tested, not seen in play.**
  A member's game leaves him to the leader's game to announce for 5 s (item below), and its own script had him perch meanwhile. As a copy he then refused the flight his owner started, as a perched dragon's graph does, and slid in his perch.
  Now a dragon that did something by itself just before it became a copy starts its graph anew with its owner's first action, and an actor that appears passes on what it did just before.
  Rig on MGO: `live-dragon-acted-first` red on the played build 87d5aa6 (2026-12-20), ok on 859d1fd (2026-12-21).
  Two real games, 9fa38a4, 2026-12-21 (`two-games-helgen.py`): he landed on the tower in both games and flew in both, 3271 and 3496 units.
  Play check: he lands on the tower and flies off in both games. Log of the game that does not run him: `Animation: copy 32DB7 had acted by itself here; its graph starts anew with its owner's '...'`.
- [ ] **An NPC taken over while seated, or just out of a cart, froze for good, and the Helgen execution with it (play 2026-12-20; rig, two real games). Fixed (client, same protocol), rig-tested, not seen in play.**
  Since T-343 a copy's AI does not run, so the game that takes an NPC over gets it with whatever idle its graph still plays.
  Gained seated, this game's AI takes the seat away within about 3 s (sit state 3 to 0) while the graph stays in the furniture's idle (`bAnimationDriven` true); every action of the AI is then refused, and the NPC never moves again.
  Seen in the play of 2026-12-20 (Ulfric and the riders at 16:38, AAF9A and AAF9B at 16:27) and on the rig: the officer 654F7 stood on her way to the block, and scene CD68E stood in phase 33 (859d1fd, two runs; her owner's game read sit state 0, animation-driven true).
  Before T-343 she stayed seated as a copy and walked on (play 2026-12-19, rig 2026-12-20).
  The same hold comes without a seat: Moava 8A075136 was gained walking by her owner's reports, just out of her cart, with her copy's graph still in the cart's idle; her AI did nothing after the gain and phase 14 of CD68E never ended (fce97ce, rig 2026-12-21 run 12; in three other runs her AI moved her on).
  Now an NPC gained seated is watched for 6 s and sent the furniture's exit once its graph has held the idle alone for 1 s; one gained standing in an idle while its owner had it moving is watched for 8 s and sent the exit after 4 s.
  Rig on MGO, fce97ce and 9fa38a4, 2026-12-21: `Takeover: NPC X lost its seat to this game's AI after the gain, its graph still in the furniture's idle; its graph took 'IdleFurnitureExit' to leave it` for 4 or 5 NPCs in each of three runs, the officer among them; she then walked toward the block by herself.
  The watch of an NPC gained standing (9fa38a4) has not fired yet: in run 13 Moava was gained standing still, and her AI walked her on by itself.
  Rig on MGO, efe0d21, 2026-12-21, `live-takeover-replayed-idle`: a copy now keeps the seat a replayed table idle gives it (sit state 3), and the seat watch took Tolfdir out of it at each of four gains; he walked off within 3 s. The test still counts invalid: on MGO this game never asks for him by nearness (no `Sending ownership claim for actor 1C1A1`), and he comes only when the bot leaves, after its checks. It was unreliable there before too (2026-12-19: invalid twice, failed, ok). Cause of the missing claim unknown.
  Play check: the execution at Helgen goes on to the dragon; nobody stands frozen after the other player leaves. Log: the line above, or `Takeover: NPC X was gained walking by its owner's reports with its graph still in an idle here, and it stayed there; ...`.
  In its 8 s the watch of an NPC gained standing cannot tell a held idle from one this game's AI has just started on it, so it could cut such an idle short. Watch for an NPC that stands up out of an idle right after a hand-over, with that log line.
- [ ] **On MGO a man's genitals sometimes showed through his armor in the other player's game (MGO sessions up to 2026-12-25). Fixed (client, same protocol), rig-tested, not seen in play.**
  MGO's mod "The New Gentleman" makes each man in armor wear an invisible cover item (`TheNewGentleman.esp` AFF), and it does so in both games. Our equip hook refused it on a copy, as only the owner's game may dress one.
  An NPC's owner mostly sends the cover as an equip; a player's own game never does (0 of 101 equips in player 2's logs). So after a change of armor the player's copy had none until it was made again.
  Now a copy puts that one item on by itself, and the owner's adding and removing of it is not applied to the copy (`ModCompat/BodyCoverItem`). Without the mod, as on FUS, nothing changes.
  Rig on MGO, `live-copy-body-cover` (new, MGO only; an NPC run by the bot): cover not worn on v1.9.83-105-g490b1d8c (twice), ok on v1.9.83-108-g770a1509-dirty.8bfa35f, 2026-12-26; `live-equip` and `live-equip-twice` ok.
  Play check: each player changes armor while the other looks; nothing shows through. Each game fixes what its own player sees, so both need the build. Log of the one who looks: `BodyCover: copy X puts its cover item on`.
- [ ] **Ralof stood naked when the dragon came (play 2026-12-20, stage 100 of the intro). Fixed for the copy (client, same protocol), rig-tested, not seen in play.**
  At stage 100 the game that runs him changes his outfit: the cuffs, his cuirass and boots come off, and a new Stormcloak cuirass and boots (Sentinel's, in MGO) go on. An outfit gives its items without an item change.
  So the other game was told to put on a cuirass its copy did not have; the game ignores such an equip, and the copy stood in no cuirass.
  Now a copy is first given an armour its owner put on, as hand items already were (`NpcEquipmentCheck::GiveIfMissing`).
  Rig on MGO: `live-copy-outfit-change` red on the played build 87d5aa6 (twice), ok on 9fa38a4, 2026-12-21; `live-handoff-gear` ok. Two real games, 9fa38a4, run 13: his armour on in both games after stage 100, after the title, after the escape and in the keep.
  Player 1 saw him naked in her own game too; her log has his new cuirass on him there (3 worn pieces a second after the change), and the rig did not show it. That part: cause unknown.
  Play check: when the dragon comes, Ralof wears his cuirass in both games. If not, in the other game: `Equipment sync: remote actor 2BF9E could not be given X, which its owner put on`.
- [ ] **At the execution in Helgen the officer stopped short of the chopping block, so the first prisoner never died (rig, two real games, 2026-12-21; not reached in play since T-343). Cause unknown.**
  The block strikes once the headsman, the officer and the prisoner have each used it (its script `HeadChopBlockHookupScript`). In runs 11 and 13 (fce97ce, 9fa38a4) the headsman and the prisoner sat at it, and the officer 654F7 stood 188 units from it on her package `MQ101FortGuard1SitBlock`, sit state 0, her graph animation-driven, in both games. Scene CD68E stood in phase 41 and stage 90 never came.
  She was not handed over then: the game that runs her had walked her there by itself from her marker, 878 units away.
  Before T-343 she sat at the block within 3 s (rig 2026-12-20 run 6, play 2026-12-19).
  `two-games-helgen.py` has her use the block after 45 s and logs it as OPEN ("captain at the block"); the axe then fell 19 s later and the rest of the intro ran.
  Next: which idle holds her graph there, and whether a copy near her (whose AI no longer runs) stands in her way.
  Play check: the officer pushes the first prisoner down and the axe falls.
- [!] **From play on MGO, 2026-12-19: three things not fixed.**
  After sleeping, one player's copy stayed about 270 units from where its owner had it for 14 s (`broke hands: 261.02`); the walk fix above may or may not change it.
  After waking, a body looked bent out of shape (screenshot); the referee read nothing wrong then. Most likely the loose hands of the item above, which the referee does not read.
  Parts of a held spell's effect were off the hand. Not reproduced.
  The other player's game crashed in RaceMenu's skee64.dll, called from OBody, on an Imperial soldier in the intro; nothing of ours is on that stack.
  Seen again on the rig, 2026-12-20, in the second game as a test loaded a save (`skee64.dll+0x16ec3b`, from OBody).
- [!] **A copy that jumps a long way can stay drawn where it was (rig, 2026-12-19; not seen in play as such; cause unknown).**
  `live-capture-file` made the bot's copy jump about 1,400 units; the game had it at the new place, and for ten seconds or more its body was drawn at the old one.
  Twice in three runs with a long jump. Probably older than this build, not proven.
  Log: `Referee: copy X broke intact: 1337 (limit 500)`, then `hands -- owner` with the copy's hands over 1,000 units off.
- [ ] **A party member who became leader did not take over the NPCs around them. Fixed, not tested on the rig, not seen in play.**
  Only joining a party as leader claimed them.
  The claims now also follow a lead taken over, 3 s later, so a leader who left has had its NPCs handed on first.
  Play check: the leader hands over the lead near a fight or a walking NPC; the NPCs keep moving and can be hurt as before.
- [ ] **A crafted network message could take the server down or run it out of memory. Fixed, unit-tested.**
  A faction count over the limit threw out of a reader that must not throw, and inventory and actor value lists had no limit at all.
  Such a message is now dropped whole.
- [ ] **The other player's hands stayed well below where they were, when their copy did not crouch with them. Fixed, rig-tested, not seen in play.**
  The copy's arm was bent to the owner's hand only when the gap was 15 units or less in any direction.
  Now that much of any gap is closed: up to 30 units in height and 15 sideways, so a wider gap never makes the arm jump or move the wrong way.
  Rig: `live-hand-height` red on the build before (hands 19 units off), green with the fix (0.0).
  Rig on MGO's XPMSE skeleton, 859d1fd, 2026-12-21: ok, 18 hands at a median of 0.0 units.
  Play check: player 1 crouches or stands tall with a hand out; on the other screen the hand is at the same height.
- [ ] **A copy left waiting to sheathe kept the next weapon on its hip. Fixed, rig-tested, not seen in play.**
  A forced sheathe starts no animation on a copy, so it could wait for good, and the owner's next draw was never applied.
  The draw now ends the wait.
  Rig: the long two-player script `live-journey`, sword step (failed before, the sword hung in its sheath for 40 s).
  Log: `Weapon of player copy X set drawn (first pass); the game went from wantToSheathe to drawn`.
- [ ] **Quest scenes stop in one player's game when an NPC of theirs is run by the other (T-135; play 2026-12-19, Helgen with Alternate Perspective). Fixed in 41f6e838 (client and server, a protocol change: every player and the server need it), not seen in play.**
  A scene's phase without conditions waits for its NPCs' packages, and a package ends only in the game that runs the NPC; in the other game the scene stood there for good. Helgen stopped at stage 70: the inn scene 8A2000FA never ended, so Matlara never came free for the next scene (CD68E). In the tower, scene D0594 stood in phase 16 in player 2's game.
  Now the game that runs the NPC says when its package is done, and the others go on (`SceneService`). Unit test `[scene-sync]`; rig on MGO, 2026-12-19: `live-scene-sync` ok (a scene stands 45 s on an NPC the bot runs, then goes on and ends) and `live-scene-sync-owner` ok (this game runs the NPC and tells the party).
  `live-scene-sync` has been red since T-343 (2026-12-21 on MGO, 2026-12-24 and 2026-12-30 on FUS: `scene 2726E over`): the copy's own line no longer ends by itself, and the bot tells only the two package actions, not dialogue action 3 as a real game does; the script needs a `scenedone 2726E 3`, not tried.
  The game that runs the NPC says it again every 5 s while its scene plays, so a player who joins, comes back or loads a save in the middle hears it too; rig on MGO, 2026-12-19: `live-scene-sync-rejoin` ok, and red on the build before.
  Not covered: a scene that has already ended in the game that runs its NPC while it still plays in another, as nobody is left to say it.
  Rig on MGO, 2026-12-20, two real games (`two-games-helgen.py`): the whole of Helgen was played twice, from the inn into the keep, and every stage checked came in both games.
  Since T-343 a copy does not finish its lines either, and a phase waits for those too: on the played build 87d5aa6 the execution scene CD68E stood in phase 0 in both games for good (play 2026-12-20; rig, two real games: stages 85, 90 and 100 never came).
  Since 859d1fd the game that runs the NPC tells the party about its finished lines as well. Rig on MGO, 2026-12-20, `two-games-helgen.py`: the scene went on together from phase 0 to phase 33, where the officer's freeze held it (item "An NPC taken over while seated, or just out of a cart, froze for good").
  Rig on MGO, 9fa38a4, 2026-12-21, two real games: the whole intro from the inn into the keep, every stage in both games, both players able to move 0.2 s after the title (in play 2026-12-20 player 2 could not move until player 1 left, because Ralof's line in scene D0594 never ended there). The execution needed the test's help at the block (item "At the execution in Helgen the officer stopped short").
  Play check: the whole of Helgen together. Read `SceneSync: package action N of scene X is complete for Y, run here; told the party` (or `dialogue action`) and, in the other log, `set complete here in phase N`. If a scene still stops: `SceneSync: scene X has stood in phase N for 45 s, waiting on package action ...` names the NPC and who runs it.
  A finished line from the game that runs the NPC moves the other game's scene on, even while its copy, which started the line a little later, still speaks; listen for the end of a line cut off by the next one.
- [ ] **In the keep at Helgen, Ralof went to his friend's body and stayed there, saying nothing (play 2026-12-19 21:52). Fixed (client, same protocol), rig-tested with two real games, not seen in play.**
  Player 1's game, which ran Ralof, was still loading the keep when player 2's reached stages 220, 200 and 250 of the intro, and got all three in the same moment. A stage's scripts run a moment after it is set, and a later stage picks its scripts by what the earlier one set, so his scene never began there; player 2's waited for him (`scene 4E1E2 has stood in phase 1 for 45 s`).
  Now every game runs stages one after another: the next waits until the scripts of the one before are done, 2 s at most (`QuestService`).
  In the leader's game a lower stage still goes before one a playing scene holds back (unit test `[held-stage]`).
  Rig on MGO, 2026-12-20: in `two-games-helgen.py` player 2 goes into the keep first, and Ralof's scene 4E1E2 played in both games. The old build never got that far on the rig, so there is no red run.
  Play check: enter the keep one after the other. Log: `Quest stage N for 3372B waits for the stages before it`, then `Applying held quest stage N for 3372B, the stages before it have run`.
- [ ] **Alduin appeared at the execution and did nothing, so the story stopped (play 2026-12-19 21:33). Fixed (client, same protocol), rig-tested with two real games, not seen in play.**
  Both games' scripts switch him on. Player 2's game announced him first and then handed him to player 1's, the leader's. He had been a copy there as he appeared, so the one action that starts him was lost, and he did nothing more.
  Now an NPC that a member's own script switches on is left to the leader's game to announce for 5 s, as long as the leader is there too.
  It is not waited for while the server still has it as another game's: at the tower the script switches him off and on again, nobody announces him then, and player 2's game ran him by itself for those 5 s (builds 5d8029a and 8b461a3 on the rig).
  Rig on MGO, 2026-12-20, `two-games-helgen.py`: he flew in both games (7134 units). On 46da546 he was player 1's again 0.02 s after the switch at the tower.
  Play check: he lands, shouts and flies off in both games. Log of the one who does not lead, if nothing came from the leader's game: `Actor 32DB7: no character from the leader's game within 5 s of its switch on; announced here`.
- [ ] **A body dressed by a script in its first moment lay there naked for the other player (play 2026-12-19 21:33, the beheading mod's second body at Helgen). Fixed (client, same protocol), seen working in the rig's log, not seen in play.**
  Its clothes came while the copy still waited for its 3D, and the copy then put on what it had worn as it was made. Now such a change goes into what the copy is still to be given.
  Rig on MGO, 2026-12-20: `CopyInventory: waiting copy 100035, ... applied to the inventory it is still to be given`.
  Not fixed: each game's mod still makes a body of its own, so there are two. The other game's one then falls through the ground and is switched off after about 7 s (`CorpseFall:`, then `FallStop:`); see "Player 2's game slowed to 6 fps" for that fault of copies that come as a body.
- [ ] **An NPC stands frozen after the other game hands it over (T-320; play 2026-12-19, Torolf AAF97, the second half of the stop above). Fixed in 33ba7fc1, not seen in play.**
  The server replays an NPC's last idle on a copy made late, so a copy could sit "at a table" with no table; taken over like that, its AI was refused every action. Torolf was taken over like that three times in the two logs, and did nothing in the 6 s after each time.
  Now the server forgets the idles of an NPC that went through a door (`went to another place: the N actions kept for its copies are forgotten`, server log), and the game that takes such an NPC over takes it out of the idle (`Takeover: NPC X sat in its furniture as a copy here by its graph alone; its graph took ...`). Unit tests `[replayed-idle]`, `[cell-place]`; rig on MGO `live-takeover-replayed-idle` ok: the NPC leaves the pose and walks off within 3 s of the gain.
- [ ] **Cart riders climbed out through the middle of the cart and died in a heap, and the cart horses stopped on the way (T-321, O-19; play 2026-12-19 12:58 and 21:29). 33ba7fc1 was not enough; fixed now in client and server (same protocol), rig-tested with two real games, not seen in play.**
  Two ways led there. The leader's game asked for seated riders 2 s after the cart stopped; since 33ba7fc1 only once a rider has been off its seat for 2 s.
  And the server by itself handed the leader every NPC its game had announced, 10 s after its arrival, in the middle of the ride: about 20 at once, with the driver, the prisoners and both horses among them. A horse taken over stops, and the cart behind runs into it. The server cannot see that an NPC rides.
  Now the server no longer does that. The leader's game asks for each NPC itself once it is near and not riding, and for a cart horse once it has stood for 2 s.
  It asks for none in the first 10 s after a loading screen or the connection: the server holds such a claim back and grants it at the end, and a horse that stood when it was asked for was walking by then (rig, 2026-12-20).
  Player 1's server and player 1's game need the new build together: an older client on the new server would no longer take over the NPCs around its player.
  Rig on MGO, `two-games-helgen.py`: red on 2026-12-20 morning without the server's part (the driver and the prisoners died, the ride stopped at stage 42), green with it (all live, the intro goes on); with the 10 s wait too, neither horse was taken over. Bot pair `leaderannounce` ok, unit test `[rider-claim]`.
  Play check: the carts' ride and arrival in Helgen; both players see each rider climb out at the back. Not explained: the naked NPC spinning under the second cart.
- [ ] **One player is fined for what the other did (T-322; play 2026-12-19 12:52, the inn at Helgen: player 2's Flames, player 1's bounty). Cause not certain; a guard and TEMPORARY logging since 33ba7fc1.**
  Player 1's game raised two theft alarms while player 2's Flames played on their copy there. The game bills its own player for a theft by its player or by an actor marked as its follower. A theft by a copy that carries that mark is no longer reported here; a theft by any other copy is, so this game's guards and shopkeepers still react to it.
  Rig on FUS and MGO, 2026-12-19: `live-copy-theft` ok (the copy's theft fines nobody, marked or not; the player's own does).
  Nothing of ours gives a player's copy that mark, so it is not known that this was the cause.
  Read `TheftDiag: theft by X (...)`: who was named, whether marked as a follower, which object, and the code it was reported from. If it names player 1's own character, or a copy without the mark followed by a bounty, the guard does not cover it and that code is the cause.
- [ ] **The tower wall Alduin breaks stayed whole in player 2's game (T-323; play 2026-12-19 13:11). Cause not certain; TEMPORARY logging since 33ba7fc1.**
  The wall (6CF54) is dragon furniture: it opens as the dragon using it bites. In player 2's game Alduin is a copy, which refused most of what it was sent and uses no furniture. `DragonActionDiag:` now logs in both games what a dragon performed, or its copy replayed, and whether it was taken: compare `PerchTowerAttackSmashBite` and what came before it.
  In play both games were offline when the tower scene began and connected in the middle of it (13:10:40 and 13:10:49). Two real games on the rig, f29fba0, 2026-12-19, stages of D0593 set by script: with both connected from the start the wall broke in both games. There player 2's Alduin had gone to the wall through his own AI (`EnterPerchTowerAttackInstant`, target 6CF54) 66 ms before he became a copy.
  In play 2026-12-19 21:50, both connected from the start, the wall broke in both games. On the rig on 2026-12-20 the bite was taken in both games too; the wall itself was not compared there. `two-games-helgen.py` compares it now, not run since.
  Rig on MGO, 9fa38a4, 2026-12-21, `two-games-helgen.py`, both connected from the start: the wall broke in the first game only (its piece moved 383 and 0 units). The second game replayed the bite (`PerchTowerAttackSmashBite`, taken) on its copy of Alduin.
  Not tried to the end: player 2 connecting between the perch and the bite. `python Tools/VR/two-games-cutscene.py MQ101DragonAttack 10 15 20 22 25 30 35 40 --load --at 6CF54 --limit 40 --join-after 35` does that and compares the wall (its piece `Chunk06`, 383 units between whole and broken) in both games.
- [ ] **A player who joins during a quest never gets the stage it has reached (rig, two real games, f29fba0, 2026-12-19). Not fixed, not seen in play as such.**
  Player 2 joined after stage 50 of D0593, set by script in the leader's game: two minutes later its quest was still at stage 0, though the 988 references the leader's scripts had switched arrived at once. The server sends a stage only when it changes (`QuestService::OnQuestChanges`); `Party::QuestStages` only drops doubles.
  32 of 489 objects near the tower then differed, among them the stone blocks `HelgenStoneBlock01` to `05` and 26 invisible walls, gone for the leader only. Why those were not among the 988 is unknown. Rig check: the line above with `10 22 25 35 40 50 --join-after 50`.
- [ ] **Lokir (654FB) lay dead in player 1's game only (T-324; play 2026-12-19 12:57 and 21:29, on the cart). Fixed (client, same protocol), rig-tested with two real games, not seen in play.**
  His own quest script killed him there (`MQ101LokirScript.OnHit`): it kills him once an archer it looks for hits him. PLANCK reports every physical bump as a hit by nobody, and a copy riding the cart bumps into its seat and its neighbours (16 hits on him in 20 s); where no archer is set, the script takes nobody for the archer.
  Now a hit by nobody on a copy is not told to this game's scripts; the game that runs the NPC still has its own hits, and a hit with an attacker goes through (`Copies/HitByNobody.cpp`).
  Rig on MGO, `two-games-helgen.py`, 2026-12-20: red on three builds before (dead in the leader's game only), green with it.
  Play check: the ride; Lokir sits, talks and runs in both games. Log: `HitByNobody: copy 654FB was hit by nobody here`. TEMPORARY `SpawnDeathDiag:` stays for any other copy that dies here alone.
- [ ] **An error box from "Save & Load Accelerator for SKSE Cosaves" stopped the start of the game (`Memory could not be allocated sufficiently close to the SKSE64 DLL`, 0xC0000017; player 2's PC, MGO, rig, 2026-12-20). Not fixed: a fix is written and left out for now, as player 2 decided; not seen in play.**
  Windows sometimes puts SKSE at the lowest free address, which the launcher had kept free from `0x78000000` on. That mod looks for memory up to 2 GB below SKSE, so it fails for any address under `0x80000000`; the game waits until someone presses OK.
  It is rare: 9 of about 145 starts on player 2's PC landed at `0x78000000`, and only MGO has that mod.
  The fix keeps everything below `0x80000000` blocked while SKSE loads (`kSkseReach` in `SELowZone`). Tried in one such start on the rig: SKSE landed at `0x80000000`, with no box and all 189 plugins loaded.
  Log: `SKSE VR is at 0x78000000` is a start it can happen in.
- [ ] **Both games crashed on loading a save after a player's own potion had been dropped (rig, two real games, 2026-12-19 23:32). Cause unknown, not seen in play as such.**
  `SkyrimVR.exe+0x29b46c`: the game deletes the dropped item and reads the potion it was made of, which is freed already. Our sync had put that potion in the world.
  The hub has the same crash twice from sessions without our mod, so it may be the game's own. Test: one game, offline, drop a brewed potion, load a save.
- [ ] **The two cart drivers are swapped between the games (seen in both logs, 2026-12-19). Not fixed.** Quest 3372B fills its aliases 17 and 29 in a different order in each game, so a line or a package meant for one driver reaches the other. Related: T-75.
- [ ] **A body pushed with a sword, which the other game runs, was not seen moving by the other player (T-318; play 2026-12-16 20:32, the spider). Fixed in 8e9094b6 (client only, same protocol), not seen in play.**
  Player 2's game ran the spider's corpse; player 1's sword pushed it with her hand 74 units off (`no hand of this player's is on it (nearest 74 units); left to its owner`), and her game later put it back. A body another game runs was taken over only with one of this player's hands within 40 units.
  Now a drawn blade within 25 units of the body counts too, once the body had lain still for 1 s (a body falling from the killing blow is never taken), and not while another player's hand is within 40 units of it (a hand holding it wins over a blade poking it): `BodyClaimRule.h`, unit test `[body-claim]`. The body's nodes are walked only while a blade comes within the body's reach of its root (measured once a second). The rig cannot push with a blade; `live-body-grab` covers the hand path. On MGO that script was red on 2026-12-19, its first runs there: this game asks for the bear, gets it and sends it, then HIGGS lets go while the player walks off far faster than on FUS (2612 units in 10 s against about 550). On FUS it is ok on the build after (8 checks), so the change to the sword did not break the hand path there; it never ran on MGO with an older build. Cause not certain. Play check: drag a body by hand on MGO.
  Play check: push a corpse of the other game's with your sword, the hand well off; the other player sees it move, and your log says `Body X is moving here with this player's blade on it`. A refusal says what the blade did (`no blade of this player's touched it`, `last touched it N ms before it moved`, `another player's hand holds it`, `lay still only N ms before`).
  Play check: one player holds a body still in a hand while the other pokes it with a sword; it must stay with the holder, not go back and forth (`asking for it` lines in both logs).
- [ ] **Skeever bodies the other game runs, pushed there, were not seen moving here (play 2026-12-16 20:31-20:33). Cause unknown.**
  Player 1's game ran the skeevers and sent her moves of 3B9F9 and 3B9F7 (`is being moved here and has no humanoid skeleton; sending where it is` at 20:30:46 and 20:30:50 on her clock). In player 2's game the copies were then far from where her game had them: `CorpseFall: 3B9F9's ragdoll lies 2666 units below where its owner's corpse is`, then `CorpseDiag: 3B9F9's ragdoll lies 13961 units from where its owner's corpse is, in the player's view; it waits until the player looks away`; `3B9F8's ragdoll lies 79 units ... it waits until the player looks away`. Her pushes never reached the sword check above, since her game ran them. No log mentions the desiccated corpses of the same report.
- [ ] **NPC attacks on player 2 did no damage (T-319; play 2026-12-16 20:32, the spider). Cause unknown; TEMPORARY diagnostics in dab9af29, not seen in play.**
  Player 2 saw the spider attack him for about 10 s at the end of the fight (20:32:12 to 20:32:24 on his clock) and was never hurt; player 1's game saw him at full health just after. Player 1's game ran the spider, set it on player 2 after each of his hits, and it spat venom twice (20:31:55, 20:32:09); whom it bit was not logged.
  TEMPORARY `NpcHitDiag`: in each player's game, every 10 s during a fight, each NPC copy's attacks replayed within 500 units of the player (taken, refused) and each NPC's hits on the player; in the game that runs an NPC, a line each time it turns its fight onto a player, off one, or to the other (`NpcHitDiag: X (name) now fights player N, D units away, before ...`). Rig: `live-npc-fight-switch` on dab9af29 logged the bear's fight on the player, then its switch to the bot's character (the script's step back onto the player could not be set up in the game and was dropped).
  Play check: let an NPC the other game runs attack you; say whether you were hurt, and read `NpcHitDiag:` in both players' logs.
  Seen in the same fight, not the cause: player 2's heavy blows (10 and 11) threw his copies of a bandit and the spider to the ground for 6 s each while their owner's game had them fighting on (get-ups refused three times, then the 6 s fallback). A fix (stand at the first refused get-up) was held back on 2026-12-16 to keep the batch small.
- [ ] **The menu a trade opened closes when the trade ends (T-263; asked 2026-12-16). Built in fae62a4d (client only), not seen in play.**
  Completed, declined or cancelled: the trade window and the menu close (`Trade: closed the menu that trade N opened`); a menu the player opened before the trade stays open.
  Rig: `live-trade-close-menu` red on bd97e189, green on fae62a4d (a completed and a cancelled trade close the menu, no cancel of its own is sent, a menu the player opened stays); `live-trade-window` ok.

- [ ] **Another VR player's spells drawn off its copy's hands (play 2026-12-16 20:10-20:11 on bd97e189: smoke off at first, then the whole spell). Fixed in 347e056a (client), not seen in play.**
  Player 1's log: from 20:10:53 to 20:11:28 the copy's magic nodes sat 31 and 33 units from its hands instead of 10, while its hands were where its owner held them.
  Cause: the pose carried each magic node along with the hand, and since the pose replay each frame end starts from the last one's transforms; a frame without a pose (out of view, the owner in a menu, the bot's replay ending) let the hand move back to the animation without it, and the gap stayed until the copy was next unposed.
  Now `PlaceBelowMagicNodes` puts each magic node where its own local transform puts it under the hand as posed, every frame end, before the spell art is hung from it.
  `SpellArtDiag` now also says how far each magic node is from where its local puts it (about 0 when placed).
  Rig: `live-spell-swap-hand` (the bot replays the player's stream, swaps spells and a sword while its copy has no pose, then replays again): red on 71139b9 (magic nodes 64 and 69 units off the hands for 20 s), green on 5108412 (every reading 8 units); `live-spell-hand-art` and `live-spell-heal-light` pass.
  `live-spell-hand-art` had shown the same jump (62 and 68 units) and passed, as it checks only the art against the magic node.
  Not explained by these logs: the sword "several seconds" late or a spell shown instead (20:14). Its weapon was placed in the hand from 20:13:28; from 20:13:57 its owner was in the journal and sent no new pose, so the copy stood still as it should.
  Rig on the fixed build: `live-hands`, `live-copy-size`, `live-weapon-grip`, `live-pose-kept`, `live-copy-weapon-swap`, `live-sword-pause`, `live-torch-hand`, `live-blade` pass; `live-copy-walk-posed` failed once (chest 25 from the hips), then passed twice on the build before the fix and twice on the fixed one; `live-weapon-grip-left` was invalid (the rig could not switch on left-handed mode).
  Play check: ready spells, open and close a menu, walk out of view and back; the spells stay in the copy's hands. Log: `SpellArtDiag: ... magic node N from the hand` stays about 10.
- [ ] **A sword equipped while the copy's hands are out stayed in its sheath (screenshot 2026-12-16: a spell in the copy's left hand, the sword at its hip). Fixed in 347e056a, seen on the rig, not in play.**
  Two causes, both measured on the rig (`WeaponNodeDiag`, TEMPORARY: what hangs below each weapon and sheath node, every 5 s per copy):
  the copy's own AI asked every second to put its weapon away (`Actor::DrawWeaponMagicHands`), its graph refused the sheathe, and it sat in "wantToSheathe";
  and a weapon equipped on a copy whose hands are out is hung in its sheath, and only the equip animation's draw event moves it to the hand, which a copy never plays.
  Now `CopySheatheGuard` (Character's vtable slot for DrawWeaponMagicHands) refuses a copy's sheathe unless this game forces it, as the owner's own sheathe does (`SetWeaponDrawnEx`).
  And `PlayerCopyWeapon` moves a weapon its owner holds drawn from the copy's sheath to its hand after a second, with the game's own call from that draw event (Actor virtual 0x5B0): no animation, no sound.
  Rig: `live-sword-from-spell` (Flames in both hands, then the sword equipped with the hands out) red before (the sword under WeaponSword for 25 s), green now (under WEAPON, 7 units from the hand, 2 s after the equip).
  `live-sword-pause`, `live-copy-weapon-swap` (whose swords also sat in sheaths before; never checked), `live-spell-swap-hand`, `live-weapon-grip` pass.
  Tried and dropped on the way: a forced draw at the equip, a take-back of the asked-for sheathe, a sheathe-then-draw, and a guard on the ActorState setter (it refused the end of every real sheathe).
  Known gap: a copy whose owner has not drawn or sheathed since the copy came (it arrived drawn, or after a reconnection) is not checked until its owner does.
  Play check: with spells ready, swap one hand to a sword; the other player sees the sword in the hand within about 2 s. Sheathe; the copy sheathes. Log: `PlayerCopyWeapon: copy X showed Y in its sheath ... moved to its hand`, and `CopySheatheGuard:` lines.

- [ ] **Trading starts by talking (T-263): committed in bd97e189, on FUS and MGO (client, menu, server); rig green, not seen in play.**
  Activating another player opens the game's message box with their name, "Let's trade" and "Never mind"; an invitation opens a box for the invited player, "X wants to trade with you", Trade or Not now, once they are out of menus and loading screens.
  Trade opens the trade window for both; Not now tells the inviter "X said not now". The player list's Trade button is gone. On flat no box opens yet: activating invites at once, as before.
  Rig on 1ef92b4: `live-trade-activate` (talk, Never mind, then Let's trade), `live-trade-ask` (the box, Not now, Trade with the real Activate key, a box that waits for an open inventory), `live-trade-window` and `live-trade-decline` pass; the red half was not run on the old build (its checks read log lines and a box only this change makes).
  Known limit: a box closes itself (its "no" pressed through the game) only when it is the box shown; one still queued behind a game box shows later, and pressing it does nothing.
  Play check: talk to the other player, press Let's trade; the other player gets the box in front of them without opening a menu; Trade opens the window on both sides. If pressing Let's trade or Trade behaves like Never mind or Not now, the button numbering is off (log line `ChoiceBox: the game answered with N`).

- [ ] **On MGO the sliding fix warped another player's copy (play 2026-12-17 19:41 on 6dbe082: hands twisted and far off, a giant weapon, the body growing, a hand at infinity). Guarded, rig-tested on FUS only, not seen in play.**
  MGO's skeleton (XPMSE) hangs NPC Spine1 below "CME Spine [Spn0]" and "CME UBody", helper nodes between the waist and the skeleton root.
  The walk animation's rebuild (665a8aeb) only carries such nodes and seated the whole upper body on "CME Spine" each frame: the hips sat 122-129 units off on average and the error compounded.
  Both logs: 166-211 nodes on the rebuild's list (16-22 on FUS), copy hands 10-20 units from the owner's, a hand rotation stretched 1.5 times; MGO's log has no rebuild line before 2026-12-17, so this was its first run there.
  Now `StanceRebuildUnderstands` leaves the list empty, so the copy is posed as before 665a8aeb (legs may slide), when a node between NPC Spine1 and the skeleton root is not an "NPC" bone or Spine1 has no flattened bone; it logs once which.
  The rig has no XPMSE skeleton: on FUS the check stays quiet (17-18 nodes listed) and `live-copy-walk-posed`, `live-hands`, `live-copy-size`, `live-pose-kept`, `live-sword-from-spell`, `live-spell-swap-hand` pass.
  Play check on MGO: walk side by side; the copy keeps its shape. Log: `VRBodySync: the walk animation's rebuild is off for a copy's skeleton: ... CME Spine [Spn0]`.
  Still open: sliding on MGO, which needs the rebuild to rebuild the CME nodes too, and a rig profile with MGO's skeleton so body changes are tested on it.

- [ ] **Another VR player's copy slides (seen 2026-12-13 08:20 by both players on 7382ddec). Cause found in play logs (f3276f7, MGO, 16:46-16:48); fixed in 6abb428 (FUS and MGO, client and server), not committed, not seen in play yet.**
  Rig on 6abb428 (cannot be red for this): `live-copy-walk-posed` (feet up to 75 units, chest within 9 of the hips), `live-pose-kept`, `live-copy-size`, `live-spell-hand-art`, `live-spell-heal-light`, `live-copy-weapon-swap` all pass.
  Play check: walk side by side in view; the copy's legs walk, and its `LegLocalDiag` lines show the foot moving while the copy is in view and travelling.
  Physics bones below the waist (skirts, tails) now follow their parent instead of being held, and a copy in its knock ragdoll is left to the ragdoll; watch those in play.
  Play, 2026-12-13 16:46:59 and 16:47:04 (player 1's game, player 2's copy 136 and 310 units away, in view, posed every frame end): the walk animation still turned the calf (up to 69 degrees) while the drawn foot moved 3 and 5 units against the pelvis, as the copy travelled 573 and 411 units.
  So in play the pose replay holds the legs in one stride while the animation runs underneath; on MGO the animation moves the calf node only (its flattened local never changed in play, but changes about 220 of 300 frames on the FUS rig), which may be why the rig does not show it.
  The kept-aside change below is now in the tree: each frame end builds the lower body again from the animation's locals and seats the upper body on it.
  Thought first: the pose replay keeps every bone, legs too, so the walk animation would never reach them (PoseKeepDiag: every frame end finds the bones where the last one left them).
  The rig says otherwise: on 7382ddec a posed copy replaying a real walk swings its feet 45-47 units against its pelvis (`live-copy-walk-posed`), as walking legs do.
  A change that builds the legs and waist again from the animation each frame end, and seats the upper body on them, was built and is green on the rig (feet 53, chest within 9 of the hips, `live-spell-hand-art` and `live-pose-kept` pass); it was kept aside, as the rig cannot show the bug it fixes.
  `live-copy-walk-posed` now records a real walk (the walk key), keeps the copy in view so it stays posed, reads it during the playback, and checks `copy feet moving` and `copy chest on hips`: a guard, not a red test.
  In play, check (build f3276f7 or later, both players): walk next to each other for a minute. Each game logs, every 5 s per copy, `LegLocalDiag: ...`: whether the walk animation turns the calf, whether the foot moves against the pelvis as drawn, how far the copy travelled, and whether the game runs it in high process.
  Rig, 2026-12-13: once in seven runs a copy froze whole: its animation did not change at all (0 of 300 frames) while it travelled, and its drawn body fell behind its place; in every other run the calf turned 25-75 degrees and the foot swung 35 units.
  From play: legs still while the body moved, only walking tried; no sliding on e3ea6cb the evening before, when arms grew and shrank instead. So it came with the changes between e3ea6cb and 7382ddec, most likely the arm fix there (the root no longer written back for a living player; kept bones carried along with the root).
- **Crash 2026-12-13 08:27 (player 1): another player readied Healing, and its light under the copy's hand crashed the game. Fixed (3379352, FUS and MGO), not committed.**
  Our own TEMPORARY SpellArtDiag counted the children of every object under the magic nodes; a light has none, and its colour was read as a child list (`VRBodySync::LogSpellArt`). Now only a node's children are counted.
  Rig: `live-spell-heal-light` (the bot readies Healing in both hands while its copy is posed): red on 7382ddec (the game crashed at 0x1459374BC, as in play), green on 3379352 (the light is listed under the hand, the game goes on). `live-spell-hand-art` passes.
- **Helgen intro: one Headsman, one Priestess, one set of Thalmor (a protocol change: every player and the server need build 9fa1119 or later, uncommitted).** Play the intro together, in a party.
  Each game made its own set when it started the intro (quest aliases that "create a reference"), and showed the other game's too: two of each (12-12 17:50).
  Now a party member's own actor for such an alias is hidden behind the party leader's, as a ghost, and its server character is released; the leader always keeps its own.
  It comes back when the leader's actor leaves this game, or when the party or its leader changes; when the leader's game deletes its actor, the member's stays off.
  Rig: `live-quest-twin` (the bot leads and owns a fighter made for ArenaWagerFighterQuest's alias 0; the game starts that quest and makes its own): red on e4ce557 (the check switched off: two fighters, nothing gives way), green on 9fa1119. Unit tests `[quest-twins]`.
  Not seen in play. In play, check: the member sees one Headsman and one Priestess, and the intro still moves on for the member. Log: `QuestTwins: actor X of this game gives way to Y`.
  Known limits: a leader's actor rebuilt here (cell reload) shows the member's own for up to 2 s; a leader who reconnects gets a new player id, so actors made before no longer match; the rig used a quest fighter, not the intro itself.
- **Helgen intro: a Thalmor its own game's script switches off is gone for everyone (uncommitted).** The script disabled each game's Thalmor, and the other game took them over alive, so they fought next to the carts (12-12).
  Now a temporary actor its own game switched off while its cell is loaded is released as deleted, not handed over.
  Rig: `live-temp-disable` red on c61ad5e, green on e4c0b98; `live-activate-temp` and `live-copy-abandon` still pass. Not seen in play.
- **The recorder is a watcher, not a player (a protocol change, uncommitted).** It joined the party, the sleep vote ("Waiting for Recorder") and was handed NPCs (12-12).
  Now a watcher is left out of the party, the sleep vote, NPC hand-overs, the hour count and the public page.
  Rig: bot pair `sleepwatch` red then green; `live-record-unseen` green on 9fa1119. Not seen in play.
- **Crash 12-12 17:51:59 (player 1, Helgen): a rider died while its horse had no AI process.** Not fixed, not reproduced.
  `Actor::Kill` (0x14060C340) knocks the dead rider's mount with force 0 so the rider falls off, and calls its process's `KnockExplosion` (0x140686920) without checking for one; the process was null.
  The rider was most likely the Thalmor FF001BF0 that player 1's game had taken over from player 2's, the hand-over the entry above stops. Which horse it was, and why it had no process, is not in the log.

- **NPCs thrown when many are gained at once (T-73; a temporary measurement, client only).** Not seen in play with it.
  Look: after a loading screen into a busy town, when many `Gained ownership of actor` lines land in one second, say whether any NPC flew.
  Then read the `TakeoverDiag: NPC <id> went at most <n> units from where it was gained in the 3 s after` lines of that second: over 1000 units means it was thrown.
  Rig: `live-takeover-crowd` passed on 2026-12-07; it judges nothing without the measurement.
- **Passing vampirism or lycanthropy, and a new vampire's look (T-268; a protocol change: every player and the server need the build with all T-268 commits, `TPProcess.exe` and the menu page too).** Not seen in play.
  Look: one player becomes a vampire (`player.setrace NordRaceVampire` in the console, or the three days of Sanguinare Vampiris), then is cured; the other player sees the vampire's face, then the old one, with no reload.
  In the changing player's log: `PlayerService: the player's race changed from ... to ...; sending their look so the others rebuild their copy`; in the server log `Respawn: player N's character ... sent a new look`.
  Gift: stand next to each other (about 7 m at most); the asker opens the menu's player list and presses an ask on the other player's row.
  A row offers only the asks that can work: `Ask for a bite` from a vampire to a player with no curse, `Ask for a Lord's bite` from a Vampire Lord to a vampire, `Ask for beast blood` from a werewolf to a player with no curse; none while either player is dead or the host's switch is off.
  The giver sees a line in the headset and, in the same row, `Give your ...` and `Refuse`; after `Give`, the asker's game shows the game's own notice of the new disease or power.
  Watch the rows change within about two seconds when a player becomes a werewolf or a vampire, or is cured; too far apart, or a second ask while one waits, is still refused after pressing, with a line saying why.
  In the server log every ask and answer is one `CurseGift:` line, and `CurseGift: player N '...' can pass on: ...` when a player's curses change; in each game's log `CurseGift: player N gave ...; spell ... added` or why not.
  Rig: `live-race-look` red on the build without the fix, ok with it; `live-curse-gift` ok (the giver's game answers by itself); `live-curse-buttons` ok 20/20 on build 467f85f (the rows, an ask and a Give pressed in the menu page), red on b4d1bba (without the two menu fixes below).
  The first T-268 commit (69889fbb) alone has dead ask and answer buttons (the page could not call the game, and an ask that came before the list was first opened never showed): play only with the later T-268 commits too.
  Off switch for the host: `bEnableCurseGifts` under `[Gameplay]` in the server's ini (on by default).
- **NPC presence report, step 1 (a protocol change: every player and the server need the same new build).** Nothing to do in play: fight NPCs as usual, ideally three or four players at a bandit camp.
  Each game tells the server every 2 s which NPCs it has loaded, as its own, a copy or a stand-in; nothing about ownership changes yet. Afterwards read the server log:
  `Presence: removing actor X after ... while another game still has it loaded` is a drop that step 2 (server only: never remove an NPC a game still has, hand it only to a game that has it) would have prevented;
  every 30 s `Presence: N characters on the server, ... removed in the last 30 s, M of them while another game still had them loaded` gives the share, and the per-player lines count
  `it runs that the server gives to another game` and `it shows as a copy that the server gives to it`, two games disagreeing about the same NPC; `N of these two kinds already so at the last census` are the ones that lasted 30 s or more, the rest are hand-overs still in flight (a report can be 2 s old). Both logs are TEMPORARY and go once step 2 is decided.
  The 2026-11-05 four-player session had 242 removals at Halted Stream Camp and 222 at Silent Moons Camp, many within a second of a hand-over; how many were still seen elsewhere is what this measures.
  Where it stands (2026-11-06): built on top of 2200fbc6 (protocol `c5173cc4`), the message round trip is a unit test, the bot suite passes, not yet in a release, not yet seen in play.
  Build v1.9.8-7-ge2835e3d (2026-11-07), client and server, FUS and MGO; TPTests 114 pass. Not yet seen in play; every player needs this client.
  Rig, 2026-11-06, two real games (`two-games-bugs.py`, FUS testing profile, one save): the reports arrive and agree with the server (0 to 3 characters loaded in no game).
  Removals while the other game still had the NPC: brawl 4 of 35, Windhelm and reconnects 7 of 131, `walk-away` (new: the owner leaves four cells, the other stays) 0 of 71, where the staying game kept all 7 placed NPCs and took them over.
  No disagreement lasted to the next census. Four games with different mod lists, levelled stand-ins and a leader change, as on 2026-11-05, are not something the rig reproduces, so step 2 waits for a real session's numbers.
- **NPC sync, step 2: hand-offs follow what each game has loaded (server only, uncommitted).** Nothing to do in play: play near each other and apart as usual, NPC-heavy places best.
  The 11-08 session had 348 NPCs removed while the other game still had them, and most hand-offs "out of its range" (1,639 in the server logs since 11-02) were of an NPC exactly three cells from its owner, still loaded and run there.
  Cause: the server ranged each player from the cell they stood in. The game's loaded cells are centred where its last grid shift said, which trails the player by up to a cell, so the server's range was a cell off.
  The game also keeps running some actors a cell or two beyond its loaded cells (critters on the rig), which no grid rule can know.
  Now: walking into the next cell keeps the centre of the last grid shift; an owner whose presence report still has an NPC keeps it; a new owner is first a game that reports the NPC loaded, then one in range; a game's release drops its report of that NPC.
  A game just given an NPC keeps it 6 s, until its reports can say it runs it. Voice, doors and locks go from the cell the player stands in to the other game's loaded cells.
  Build: server v1.9.81-10-g09417770-dirty.e214e4b on FUS (server only, same protocol); also in 6abe2b0 below, which changes the protocol for the plugin warning.
  Rig, `live-range-centre` (the player steps three cells north, each time just past the edge, so the game's centre stays a cell behind): on the old server the bot's bear at the start was never sent and 19 NPCs the game still ran were handed to the bot.
  With the centre fix alone, 3 critters the game kept beyond its loaded cells were still handed away; with both, every check passes and the census counts 0 removals while another game had them.
  On e214e4b `live-range-centre`, `live-door-range` and `live-lock-range` pass, and the bot pairs `cellwalk` (now walking with the game's trailing centre, `gridshift lag`), `rangeback`, `range` and `ownerchurn`.
  Not seen in play. In the server log, `Handoff: ... out of its range and not running it` should be rare and `Presence: removing actor` far below the 11-08 count.
- **NPC sync: a warning when two players' NPC mods differ (a protocol change: every player and the server need the same new build, uncommitted).** Nothing to do but connect.
  Each game lists the plugins that add or edit NPCs or levelled NPC lists (38 on FUS) and sends it once connected; the server compares each pair of players.
  Both are told in chat and on a banner ("Not the same NPC mods as ..."), with the plugins only one of them has; a pair is told once per server run for the same difference.
  The owner's and player 2's games differed on 11-08 only by plugins that add no NPCs (water, collision, terrain), so they should see no warning.
  In both logs of the 11-08 session, all 644 NPCs one game ran and the other showed had the same name in both games.
  An NPC seen differently came after the server removed it while the other game still had it: that game's own reference took over with its own roll (`is a normal local creature again`, 34 times); step 2 above is the fix for that.
  A game's list goes once per connection; a list with more than 4096 plugins drops the message; names are read under a fault guard.
  Build v1.9.81-10-g09417770-dirty.6abe2b0, client and server, on FUS and MGO; TPTests 122 pass (the new messages' round trip).
  Rig on 6abe2b0, `live-npc-plugins` and `live-range-centre` green. `live-npc-plugins`: the game read its 38 plugins, the bot named one only it has, both were told, and a second report of the same lists told nobody. New behaviour, so no earlier build to fail on.
  Not seen in play. In the log: `NpcPlugins: N plugins add or change NPCs` at the first connection, `NpcPlugins: X has other NPC plugins` when told.
- **NPC sync, step 3: an NPC that changes hands keeps its creature, its fight and its weapon (a protocol change: every player and the server need the same new build, uncommitted).** Nothing to do in play: play near each other, fight together, and walk away from each other mid-fight.
  A game that shows an NPC on a stand-in (its own reference rolled another creature, or is not loaded there) now takes the NPC over on that copy when its owner walks away, instead of declining it.
  Before, the server then removed the NPC and that game's own, different creature came back (`is a normal local creature again`, 34 times on 11-08). A game with the real reference still goes first.
  The owner's game now tells the server whom each of its NPCs fights, in its presence report every 2 s; the next owner's game sets the NPC on the same target (`Combat: actor X ... fights Y here, as at its last owner`).
  Before, the new owner's AI started the NPC afresh: on 11-04 to 11-08, 26 of 37 NPCs gained with the weapon drawn put it away within 3 s (seven soldiers at a disconnect, a Blood Dragon mid-fight).
  A copy's weapon is no longer sheathed by force when it is already sheathed: that left it waiting for a sheathe that never played, and the game that took it over asked to sheathe over a hundred times a second, refused each time, for good (the `ActionFlood ... (Unequip)` after 500 of 2,287 gains in the logs).
  Health is right already: a bear hurt in one game was handed to the other with the health it had (210, told 210); no change made for "heals back up".
  A copy this game runs goes when the leader switches its reference off; it stayed standing before, unknown to the server, its own reference hidden.
  An NPC is not handed on fighting the character of a player who is leaving.
  Builds 70726c8 (stand-in), 33b5b65 (fight), bd757f8 (weapon), 746d82f, 10f31ee (after a review), ab8a07e (services), 3b220ce (after a full review), 51e8473 (3b220ce with the scene line fix merged in), 52d2ce2, a82e5cd, last b1908eb (committed as d0c73bc0 and bb428339, with the second scene line fix) (with the three Helgen fixes below, after a second review), client and server, on FUS and MGO; TPTests 122 pass (round trips of the two new fields).
  3b220ce: a walk two cells from the game's trailing centre no longer counts as an arrival that holds the leader's claims for 10 s; arrivals are measured from where the player stood, as before the range change (found by reading; the rig's teleports cannot make that case). The NPC plugin messages share one list format and one way to join names.
  ab8a07e is the same behaviour split into services: the server's presence and next-owner choice in `PresenceService`, the client's presence report in its own `PresenceService`, fights in `CombatService` (one rule for "set this NPC on that target"), copies and stand-ins in `CopyRegistry`, the gain stop and diagnostics in `Takeover`, and one helper each for weapon state, temporary ids and finding an entity by form id.
  Rig on ab8a07e: all eleven scripts below green again, and the pairs `range`, `rangeback`, `cellwalk`, `ownerchurn`. One run crashed in the renderer during `live-range-centre`'s cell jumps (`SkyrimVR.exe+0x1305447`, `BSShaderAccumulator::AccumulateObject` on a freed object, as the 10-31 fast-travel crash); none of our actors in it; the rerun on a fresh game passed.
  Rig on 10f31ee: `live-standin-switched-off` (RED on 746d82f: the copy stayed), `live-standin-return` (the copy a game ran is not announced again when the player comes back; the game had disposed of it), and the five below again, all green.
  Rig on 746d82f, all green: `live-standin-takeover` (taken on the copy, it follows the player with its own AI, it dies and the bot hears it), `live-handoff-fight` (a gained Anoriath fights the player), `live-handoff-fight-told` (a real game's bear set on the bot: the bot is told), `live-handoff-gear` (no stuck sheathe, no flood, no redress), `live-handoff-health`, and `live-equip`, `live-equip-twice`, `live-copy-weapon-swap`.
  Red before each fix: `live-standin-takeover` on 6abe2b0 (declined, the creature vanished), `live-handoff-fight` with no fight reported (not in combat), `live-handoff-fight-told` on 70726c8 (bot not told), `live-handoff-gear` on 33b5b65 (stuck wanting to sheathe, the flood).
  A follower such as Lydia cannot be set on the player at all: the game drops that fight at once, so the rig uses Anoriath.
  A copy taken over runs its base's AI, not its reference's: no patrol links or quest aliases; stand-ins are levelled rolls or references not loaded there, so mostly creatures and bandits.
  Not seen in play. In the log: `Hand-off of X (server id S) taken on the copy standing in for reference R`, `Combat: actor X ... fights`, `TakeoverDiag: ... weapon 0` rather than 4 at a gain, no `ActionFlood ... (Unequip)`; `GainDiag: NPC X gained N units from its last owner's newest report` measures the jump the other games see.
  Still open: "jumps to another spot" waits for `GainDiag` numbers from a session; "slides or skates" waits for evidence.
- **Party of three or four: enemy damage (client only).** Enemies now deal 120% to a player when two, three or four of the party are within 50 m; it was 135% for three and 150% for four, which with the
  server's difficulty took players from full to down in about 2 s on 2026-11-05. Their health bonus is unchanged. Say whether fights still feel fair. The line `Balance: now N of the party within 50 m` shows the numbers.
- **Party voice heard only nearby (client and menu only).** A new checkbox under "Voice chat" in the urSovngarde menu's settings: "Hear your party only within 30 m, like everyone else".
  It changes only what the player who ticks it hears; the others still hear that player's voice from any distance unless they tick it too.
  With it on, a party member is placed in the world and fades out at 30 m like any other player; one whose body is not loaded in this game is not heard.
  To see: in a party, voice on, one player ticks it and walks away. Past 30 m that player stops hearing the other; with it off, the other is heard centred, like a radio.
  In the log: `Voice: the party is heard only nearby` (or `at any distance`) when the box changes, and once at each start when it is on.
  Build v1.9.81-6-gd6c5b2c6-dirty.c96c491, client, its menu helper `TPProcess.exe` and the menu `UI` folder, on FUS only; server unchanged, same protocol. No rig test: the rig has no microphone or second speaker. Not yet seen in play.
- **An NPC talking to the other player (client only).** Player 1 talks to a quest NPC while player 2 stands beside them; player 2 says whether they hear the NPC and whether its mouth moves.
  Above all a quest scene, such as the College tour: player 2 should hear every line once. Read `this scene said nothing here` (the fix playing a line) and `this scene speaks here too` (the local scene voicing it).
- **A copy's or a chest's items set without the game freezing (client only, uncommitted on 65b14ee7).** Nothing to do in play: siege battles, loot, trade and open chests as usual.
  In the 11-07 play the game's remove-everything call looped forever in player 2's game, on the copy of the siege's Stormcloak Archer FE09F882 as it spawned (at 15:51 and 19:48).
  The stuck thread, named with the build's symbols: `CharacterService::RunRemoteUpdates` → `Actor::SetActorInventory` → `TESObjectREFR::SetInventory` → the game's `InventoryChanges::RemoveAllItems` → `RemoveItem`, over and over, memory 38 to 71 GB.
  65b14ee7's count check caught about 25 other archers that session, not that one. The owner's game also held 15 chests whose items' extra data counted -1 to -5, which it then skipped, so their items were added again at each reapply.
  Now the game's call is gone: each list and each item is removed once per pass, by its own pointer, and one that does not go is logged and left; a list counting 0 or less is set to 1 first.
  Levelled lists an inventory carries with its items are no longer added to a copy or a chest; copies had held them as items (count 2 after two sets on the first try of this fix).
  Build v1.9.8-8-g65b14ee7-dirty.973eea0 (also the battle page's `urSS_Battle`), client on FUS and MGO, server unchanged (same protocol); TPTests 114 pass.
  Rig, two real games, a Sungard battle of 50 a side, twice: no freeze, no `kept item` line, about 115 copies' items set; 138 of 163 soldiers held the same item kinds in both games, against 97 of 167 on the first try.
  The freeze itself did not come on the rig, on the old build either (a fresh battle; in play it came at a second battle), so the fix is checked by its own bound, not by a reproduced freeze.
  Two copies still held 7 more item kinds than their owners (their own gear and the owner's); cause not known.
  To see: no freeze in a battle with player 2 near. In the log: `RemoveAllItems: X kept item Y` names an item a removal left; `counted 1 so that it can be removed` is a broken list mended.
- **Another player's copy flickering between their pose and the game's own stance (client only).** A bug report's video (2026-11-07) shows a copy, a mage holding a spell, jump between the player's real pose and the plain spell stance, standing farther back, several times a second.
  On the rig the sending game's body is now and then in another state for one update: an arm turned about 175 degrees, or the hips at the root instead of where VRIK stands them; the other game played those updates, and its copy jumped there and back.
  `PoseSpike: copy X: N poses in 30 s jumped away from the one before and straight back (shown as they came)` counts the one-update jumps.
  Say whether a copy flickers, and when. Read `PoseSpike:` and the temporary `PoseFlipDiag:` lines: `local player 14: ... steps ..., N came back` on the sender, `copy X: ...` where they arrive, `copy X posed at N of M frame ends`, and `copy X had no pose at N of M updates` (the arms back to the animation, the stance in the video).
  The step counts leave out the hands (a wrist flicks that fast in a swing) and poses that arrived late or twice (`N came late or twice and were left out`).
  `had no pose` also comes when the other player opens the map or skills menu, since no pose is sent then; it counts frames shown, not updates received.
  Both games need the build for the logs: each writes its own half of the lines. The change below is in the watching game only.
  Play logs of 2026-11-11 (both games, v1.9.8-12 then v1.9.81): the one-update jumps are real but rare, about one a minute (47 in 77,000 poses on one side, 20 in 43,000 on the other, 4 `PoseSpike` lines in an hour), too few for "several times a second". The copies were posed at only part of the frame ends, and almost every other one was "out of view". The filter for the jumps tried on the rig stays unshipped.
  Likely cause, UNVERIFIED: the view check tested the copy's own spine bone, which holds the game's animation or our last pose depending on the frame, 70 to 80 units apart. Near the cone's edge the copy was then in view and out in turn, posed and not posed in turn: the stance in the video.
  Change (uncommitted, built as v1.9.81-2-g5720bfc5-dirty.6848f6e, deployed to FUS): a live copy is checked where it is drawn (its root moved by the pose's hips, at chest height), and once in view it stays posed until 10 degrees past the cone. Bodies keep their check.
  To see: no flicker, with the other player at the side of your view too. If it flickers: `PoseFlipDiag: copy X posed at ...` now ends with `switched between posed and not N times` (a few per 10 s is looking around; dozens is the flicker) and `the view check at its bones would have decided otherwise at N` (how often the old check differed).
  Rig: `live-hands` passed on this build (copies still posed, hands 0.0 units off); the rig's headset does not turn, so it cannot show the flicker. Not seen in play yet.
  Play 2026-11-21 12:45 to 12:52 on MGO, both games on 9279a515, Whiterun: player 2 flickered constantly for player 1, and the session was cut short for it. Player 1's log does not see it:
    - the copy was posed at 122 to 254 of about 200 to 250 frame ends per 10 s, switching between posed and not 1 to 6 times per 10 s (dozens would be this flicker), with `out of view` the only big reason; one `PoseSpike` in 6 minutes; no `had no pose`;
    - its movement played steadily (about 77 ms behind, updates every 53 ms), its reference and drawn root agreed, it was the only copy of player 2 until the reconnect at 12:52:20, and no equipment or model change repeated;
    - player 2's own pose had 1 to 6 big arm steps per 30 s, except 36 and 53 at 12:50:27 to 12:51:27 (crouched, head about 85 above the root), and 10 `bone the renderer cannot use` frames (forearms and hands, rotation columns 0.7 to 1.15 long);
    - player 1's game ran at 20 to 26 fps there.
    Player 1's headset video of 12:51:34 to 12:51:40, frame by frame: player 2 stood still, and his whole body jumped between two places, a nearer one facing the viewer and a farther one turned aside, each with a whole steady pose, switching every 1 to 10 video frames (in one second at frames 1, 4, 11, 19, 20).
    Over the same 10 s the log has the copy posed at 204 of 205 frame ends, and the received poses did not jump back and forth. So the switch happens after our frame-end write (`Hook_StopTimer`, which also moves the whole skeleton to the pose's root): at some frames the drawn body is the game's own, at the copy's reference, and at others ours.
    Likely, UNVERIFIED: something of the game's re-places the copy's bones after our write and before the draw at some frames only; how far the two places are apart is how far the owner's posed root is from the copy's reference, which is not logged.
    TEMPORARY logging in build 8825f9f (client and server on FUS, MGO and the flat rig; logging only): `PoseKeepDiag: copy X, N s: ...` every 10 s from the game watching a VR player's copy:
      at how many frame ends its pelvis was still where the last one put it and at how many something else had moved it (and how often that switched), how far each frame end moved the whole body to the pose's hips, and how many positions given to it moved its 3D at once.
      For live copies the pose carries no root position, only the hips against the root (the VRIK body stands behind it), so that shift is the distance between the two places.
      Flat rig baseline, the VR player's copy at 60 fps: moved by something else at 442 of 589 frame ends (switching 193 times), the shift 49 units on average and 55 at most, 0 of 592 positions moved its 3D at once.
      The 11-18 pictures of that same copy all showed our pose, so being moved between two frame ends does not by itself mean the game's stance is drawn: the play numbers of a flickering copy are to be read against this baseline.
      If they do not differ, the check has to be made at the draw itself (the shader accumulator's walk), a hook in the render path.
    Play 2026-11-21 16:15 to 16:56 on MGO (8825f9f logging, then bfe1cd00): player 2 flickered again for player 1, from 16:36:56 to 16:38:31 by player 1's report; in that window `PoseKeepDiag` for player 2's copy switched between left alone and moved 16 to 63 times per 10 s, against 0 almost everywhere else in the session; it stopped after a pause and came back later. Player 2's game showed short bursts too for player 1's copy (no flicker reported there).
    Found in the logs: the pose is written on the game's main thread (thread 23960, the one our main-loop hook runs on), while our update, which places and turns each copy (ForcePosition, SetRotation), runs from the Papyrus VM update on six different worker threads at no fixed point in the frame; a placement or a turn rebuilds the skeleton from the animation. Likely cause, UNVERIFIED: when one of those lands after the pose and before the draw, the game's own stance is drawn, 20 to 50 units from where the pose puts the body.
    Change in build 99f1165 (client and server on FUS, MGO and the flat rig): a VR player's posed copy is no longer placed or turned by the interpolation; its place is kept and given on the main thread at the frame end, right before its pose (`PosedCopyPlacement`; the places kept when a frame end starts are the ones it gives, and each interpolation step drops its older one). `PoseKeepDiag` lines end with how many places were given at the frame end.
      Rig (flat watching the VR player's copy, 60 fps): `cross-pose.py --frames 20` passed (arms up in every picture, posed at every frame end); the copy followed the VR player 300 units to 0 units off; 595 of 595 places given at the frame end. The game still moves the copy's body between frame ends at about 60% of frames (its character controller carrying out the place later), as before, which the pictures never show.
      Not seen in play: whether the flicker is gone in a headset.
      Play 2026-11-22 12:44 on MGO (5a18cd8c), reported by player 2 for a few seconds, maybe with menus: on player 2's side, `PoseKeepDiag` for player 1's copy switched 16, 24 and 14 times per 10 s at 12:43:13 to 12:43:33, and 15 and 28 at 12:44:33 to 12:44:43; 0 to 2 elsewhere, up to 14 later.
      Player 2's panel was open 12:43:48 to 12:43:57 and 12:44:16 to 12:44:25, between those windows rather than during them.
- **Dead bodies, at connect and after (needs eed5ad8 on both games).** The first player plays alone a little, then the second connects near an old fight. Bodies lie down in both games, and stay down when you walk away and back.
  An older save may still hold bodies that stand: they should drop within a few seconds of you coming near. If one stands: its form id, and `BodyStand:` in the log. The dead creatures of "Dead on one side" are not all covered, see below.
- **A dragon fight with both players near (needs 8f303ba on both games).** The game must not stop. A `NonFinite:` line in either log is the guard catching what froze the game on 10-31, and it names
  the actor's place: say the time. If the game does stop: `FreezeWatchdog:` in the log and `logs\freeze.small.dmp`.
- **Fast travel from the map, a few times, and some plain closes (needs a114d97, player 1 is enough).** The rig cannot pick a marker, so this is the
  one way to see it. The map goes, the fast travel starts, the game does not crash. Plain closes bring the world back at once.
  If not: every close should read `Map menu: hide handled on thread N (the main thread), the map unpaused`. Say the time of anything odd.
- **PvP on: held spells go where they are aimed.** Hold Flames, then Sparks, on each other, and turn your hand away with your body still facing them. On the other screen the spell
  follows your hand, not your chest. A wide flame reaches them when it hits; a thin beam can pass a little to the side, as the copy's hand is not exactly yours.
  Say how far off it looked, and when. If not: both logs have `SpellAimDiag:` once a second, the caster's the real angle, the other's the same angle and how far that player is from it.
- **PvP on: one damage rule.** A hit by sword, arrow or spell on the other player now takes what an NPC's hit takes. So a sword hit of about 21 is about 105 at our difficulty, and a power
  attack can kill at once. Say whether that feels right or too hard: it is one number to soften. An arrow takes one hit's health, not two, and a dodged arrow takes nothing.
  If not: `PvP: hit remote player X for N` and `PvP: spell X hits on remote player` in the attacker's log, `PvP: spell hits from player` and `PvP: an arrow from copy X takes N` in the other's.
- **A fight with NPCs, then look at the bodies.** Bodies stay put while you look at them; one in the wrong place moves when you
  look away. No NPC lies dead on one screen while it fights on the other, and a dead one never stays on its feet. A named townsperson the other
  player kills dies in both games, and any bounty is theirs.
  If not: `CorpseDiag: X's ragdoll lies N units ...`, `already dead here`, `KillingBlow: X (server id S) killed here by this player`.
- **Drag a body in front of the other player,** hold it still, then let go. On their screen it stays in your hand and never
  flashes back to where you picked it up. Take a weapon off a body with your hand: they no longer find it on that body.
  If not: `CorpseDiag:`, `BodyTake: X xN taken off Y, a body another game runs`.
- **Ride away from bodies.** After a fight, leave the bodies behind and go on. No body flickers or jumps.
  If not: `CorpseDiag: own body X sent N units`.
- **Rejoin near bodies.** One player disconnects after a fight and comes back. Bodies stay with the game that killed them, unless a
  hand takes them. A creature that died while that game was offline lies dead, not standing. No NPC killed earlier gets up.
  If not: `Gained ownership of actor`, `DeathWins: X (server id S) is dead here but alive in its owner's game`.
- **Doors in a civil war quest,** with the party leader running the quest or the siege. A door a script opens or closes moves for
  both players, and the member sees the siege's camps, barricades and catapults.
  If not, on the leader: `Door X (...) opened|closed by a script here; sent`. On the member: `Door X: opened|closed in another
  game`, `ReferenceEnable: N reference(s) the leader's scripts switched`.
- **An Ice Wraith.** Both PCs need its behaviour folder, `SkyrimTogetherRebornBehaviors/IceWraith`. Fight one with both players
  near. Its copy moves as it does in its owner's game and does not slide.
  If not: `SlideDiag`, `Ghost: reference X was enabled again`.
- **A follower out of an inn.** One player takes a follower out of an inn while the other stays inside. Her copy goes with her for the player left inside, and that player's own reference is as it was.
  If not: `Follower: <id> (server id <id>) is player <n>'s, far from here`, `Ghost: reference`.
- **An NPC handed over mid-walk (needs the build with the action trails).** Stay in a town with people walking about, and let the party
  leader go through a door or away and come back: about 10 s after the leader arrives, its game takes the NPCs over. Watch the walkers on the
  leader's screen. When one slides (body moving, legs still), note the time, the NPC's name and whose screen, and say so.
  Then read, in that player's log and the other's: `TakeoverDiag: NPC X gained, its last replays as a copy:`, `TakeoverDiag: NPC X, what this
  game's AI performed on it in the 6 s after the gain:`, `TakeoverDiag: copy X, its last replays 5 s after its first:` (each action `+` taken,
  `-` refused), and `Takeover: NPC X was moving as a copy here`.
- **A weapon taken by hand off a body the other game runs (needs the next build).** Do it with the other player watching, holding the same
  kind of weapon if you can. They see the item once, in your hand, and it goes when you stow it or lies where you let it fall. It
  is gone from the body, and their own weapon stays in their hand.
  If not: `BodyTake: X xN taken off Y`, then `DroppedItem: dropped X`.

- **Win a hold with both players in the war.** The member's journal completes that hold and shows the next one, without any console command. Read
  `WarState: the war changed here` on the leader and `WarState: following the leader's war here` on the member. A player who rejoins catches up within 30 s.
- **Loot several bodies in a row while the other player watches from in front.** The looter's copy stands still in each menu, in the pose
  it had, with no snapping of arms or body at each opening and closing. If not: `VRBodySync: actor X hands --`, and whether `owner` and `copy` differ
  while `Menu queued: ContainerMenu` is open on the looter.
- **Walk up to NPCs in a town, moving in and out through a door or gate.** An NPC that changes hands mid-walk does not freeze in a stride. Note
  the time of any NPC sliding, crouching or swimming: those did not reproduce and are still unexplained.
  If not: `Takeover: NPC X was moving as a copy here`, `TakeoverDiag: NPC X as it is gained`.
- **Pull an item off a body the other player's game runs,** then drop something from your inventory. Both show for the other player.
  If not: `BodyTake: X xN taken off Y`, `Dropped item`.
- **Leave an interior while the other player stays in it, then walk straight back in (O-15 item 1).** The other player is there at once, not after a minute.
  In play 2026-12-12 player 1 was invisible to player 2 for about 75 s after this; fixed in the uncommitted client of 2026-12-12 (`RunSpawnUpdates` places a waiting copy of a player indoors), rig `live-copy-interior-return` red before, green after; not seen in play.
  If not: in the returning player's log, the other player's `CharacterSpawnRequest` just after the load out, and no `SpawnReveal: copy ...` once back inside.
- **A cart ride of an alternate start together, such as Alternate Perspective's Helgen (O-15 item 3, O-19).** The drivers and prisoners stay seated all the way, and the ride goes on to Helgen.
  On 2026-12-13 the leader's game took the riders over mid-ride as each came within 6000 units, and each died or got up within a second; the intro then waited at MQ101 stage 42 for the dead driver's `ExitCartEnd`.
  Since 2026-12-13 the leader's game leaves such an NPC alone while it rides; since 33ba7fc1 also while the cart stands; since the build of 2026-12-20 the server hands none over by itself, and the cart horses are left alone too (see "Cart riders" above); rig `two-games-helgen.py`, `live-leader-claim-rider`.
  Not covered: escorts on foot.
  If not: in the leader's log, `LeaderClaim: actor X (server id Y) rides in its owner's game` and `... has been off its seat for 2 s; asked for now` against the ride's times. TEMPORARY `SeatDiag:` lines in both logs:
  `SeatDiag: NPC X becomes a copy here (...)` and `1 s after becoming a copy` (the sit state as a game gives the driver up), `after this game ran 'IdleCartDriverExit' on it (taken|refused)` and `5 s after 'IdleCartDriverExit'` (did the exit finish, was a fight on).

If there is time:

- **A revive:** the revived player's copy stands up on the reviver's screen. Read `Revive: player N '...' 5 s after the revive,
  copy X here: ... head H ...` (H about 105 standing, under 30 lying).
- **A heal:** Healing Hands or Heal Other on the other player heals what it would on an NPC. Read `the caster's perks make it N times as strong`.
- **The map, player 2 and together:** 60 closes online, no freeze. Read `Map menu: hide handled on thread N (the main thread), the map unpaused`
  at each close, and no `put on a list again` or `led back`.
- **Followers.** Each player brings a different follower, and each sees both, following their own player. Then both have the same one: only the party leader's exists, the other player has none while connected, and theirs is back with their items after they leave the session.
  Save and reload once in each case, connected and after leaving. Read `Follower:`, `Ghost: reference`, `SaveGuard:`, and that nobody's follower is missing after leaving. A granted sleep's OK button and a door with a follower are worth a look too.
- **Look at the other player:** stand in front of them while they hold their hands out, palms up, then have them run past you with
  smooth locomotion. Hands and palms are as they hold them, the legs run, and the face looks like theirs. Only a headset can tell.

After the session the logs answer the rest: `Stall:`, `Silence:`, `ThreadOwners:`, `Connection:`, `VRBodySync: actor X body --`, and
`logs/process-end.log` if a game vanishes.

### Reported or changed from 2026-11-02
- [ ] **Copies are checked all the time by a referee, and every rig script fails when it reports a break (rig only).**
  Each frame a posed player copy is measured: all bones near its actor, bone lengths, size, hands where its owner has them, spell and weapon at the hand, a held weapon present and drawn.
  Log: `Referee: copy X broke <rule>: value (limit)`; a script that breaks a rule on purpose says `# referee allows: <rule>` in its header.
  The bot now draws when the pose it replays holds a weapon, and claims a weapon only in a hand it equipped one in.
  Each rig script now leaves the player's hands as it found them: a bow left equipped by one failed the two after it, and a drawn sword the walk test.
  A dead body another game is dragging is measured too (in one piece, where its owner has it, bone lengths): `Referee: body X ...`, rig `live-body-judged`.
  A bow or a left-hand weapon missing from the copy's hand fails a run (`live-offhand-bow`).
  A fault that comes and goes faster than every half second counts as staying.
  Not covered yet: living NPC copies, what other actors and the world look like, and anything the game undoes after the pose is written.
  A script that plays the player back to a copy that is never posed is now reported invalid instead of passing.
  A headset or hand held by one script is let go when it ends, and the bot no longer reports outdoor grid squares while indoors (its copy was removed right after it appeared).
- [!] **A potion or poison brewed in one player's game did not exist in the others** (T-270). Changed in build v1.9.83-25-gb660d696-dirty.c414e1e, a protocol change (e6120af7: every player and the server need it); rig and bots only, not seen in play.
      A brewed potion or poison has a form id only its own game has, so another game could not find it (`which this game does not have`, `Object to add not found`) and a poisoned weapon arrived clean.
      An item now carries the brew's effects (`Inventory::Entry::BrewedPotion` and `BrewedPoison`, base `FFFFFFFF:0`), and the other game makes the same brew with the game's own manager of player-made items, which hands back one it already has.
      Rig, `live-brewed-potion` (the bot drops two brewed potions and a dagger with a brewed poison; the player picks them up, drinks one potion and drops the other): red on b660d696, green on c414e1e (23 checks); bot pair `brewed` (a late arrival is given both from the server's memory) passes.
      To see in play: one player brews a potion and a poison, drops the potion and a poisoned weapon, the other picks them up: the same name and effects, the weapon poisoned. In the picking player's log neither `which this game does not have` nor `its poison ... was not found or made here`.
      Not covered yet: drinking a brewed potion or a hit with a brewed poison is not shown to the others (the equip and spell messages still name the brewer's id), and potions brewed or ingredients harvested are not sent when they are made (the fork's hook on AE 19688).
      A drop stored by an older server as `FFFFFFFF:<id>` without effects stays unknown; each game logs `which this game does not have` for it once per session.
- [!] **A left-handed player's copy held the sword in its right hand** (T-271). Changed in build v1.9.83-20-g9328115a-dirty.dde6082, a protocol change (671ab137: every player and the server need it); rig only, not seen in play.
      Left-handed (`bLeftHandedMode=1` under `[VRInput]` in SkyrimPrefs.ini), the game hangs the right slot's sword off the left hand and the shield off the right one; the pose now says so (`VRPose::LeftHanded`), and the copy puts each where its owner holds it.
      Rig: `live-weapon-grip-left` (the rig profile set left-handed) and `live-weapon-grip` (the right-handed control) ok.
      To see in play with a left-handed player: the sword in the copy's left hand, and in the other player's log `VRBodySync: actor X holds its weapons left-handed: WEAPON` under 15 units `from the left hand`.
      Also, which the rig cannot test: the blade stop and clashes with the left-handed player's sword (`BladeStop: our left blade ...` in that player's log), and a shield parry in their right hand.
- [!] **A long frame every 30 frames on players' PCs since v1.9.82** (reported 2026-11-23 and 2026-11-26 by two players: "micro lags every second", only with urSovngarde loaded, connected or not; the same modlist through MO2 alone runs normally).
      In the first player's log the long frames are one in every 29 to 31 in all 17 windows of a session (`63 frames over 50 ms` of about 1900, p99 145-177 ms), with `mod update avg 0.5 ms`; that player's older build ran 88-89 fps with 0-5 a window.
      The second player's log is the same: 59 long frames in windows of about 1780 frames, p99 about 116 ms.
      The only work our client did every 30 frames was the bone hold's read of the player's bones (`BoneHold::Update`, since 5976743d), on the main loop outside the timed update.
      In 6 of the first player's 8 `Stall:` reads (the main thread sampled inside a frame of 200 ms or more) the main thread is in that read: `BoneHold::Update` -> `GuardedRead::Text` -> `ReadableMemory::IsReadable` -> `VirtualQuery`, inside the system call.
      `GuardedRead::Text` asks Windows about each character of a name, and the read climbs the first-person skeleton up to 32 levels by name, so one read makes hundreds to thousands of those calls.
      So the same read takes about 1 ms on FUS and MGO here and well over 100 ms on those PCs: the number of calls is the same, each call is slower there.
      Change in build v1.9.82-1-gcd8daec9-dirty.f33599c (client on FUS): the player's bones are read again only when the body root or the first-person hand is another node (a race change, character creation), each time with `BoneHold: the player's skeleton changed; N bones read again in X ms`.
      Rig: `live-race-rebuild` ok, the line after each race change, 166 bones in 1.0 ms.
      Added after it, not built: the read keeps a `ReadableMemory::CacheScope` open, so the memory blocks already found answer almost all of those questions and a read after a load or a race change is no long frame on those PCs either.
      To see on those players' PCs: no long frame every 30 frames in `Perf last 30 s`, the line only after a load or a race change, and its time.
      Seen in play 2026-11-26 on f33599c (the second player's PC): 0 to 4 long frames a window and 68-71 fps, against 52-64 long frames and 55-64 fps on v1.9.82 the same day; each read after a load took 109-126 ms there (`BoneHold: the player's skeleton changed; 209 bones read again in 109.1 ms`), which the cache change is for.
- [!] **A boss waiting in a scripted idle is stuck after the party leader's game takes it** (play 2026-11-22 on MGO, v1.9.82, Bleak Falls Barrow). Cause found, reproduced on the rig, change made; not seen in play.
      The giant spider 3A1E1 and the Draugr Overlord 9BCD6 are ambush NPCs, each linked to its furniture in Skyrim.esm (46BEF `FrostSpiderAmbush01`, 480B7 `DragonPriestCoffinMarker`). They reached the host's game as copies replaying the owner's `idleSleepHoleEnterInstant` and `idleSleepSarcEnterInstant`, and that game had each copy activate its furniture (`Activation of 46BEF by 3A1E1, another game's actor, not sent`).
      Gained 10 s later with no sit state here (`flags1 0x41`), the host's AI then had every action refused (`combatStanceStart- x428`, `WeapUnEquip- x216` in 6 s), until the spider was hit at 23:11 and the Overlord at 23:30.
      The hand-over was the server's party leader assignment (`Ownership: party leader assignment of actor 500105 by player 5 held back until 10 s after their arrival`), not the client's claim: no `Sending ownership claim` for either. A check in `IsLeaderClaimable` would not have held it.
      TEMPORARY `ClaimDiag: NPC X gained: sit/sleep state N, furniture used here as a copy X, its last owner's speed N, bAnimationDriven ...` beside `TakeoverDiag` at every gain.
      Rig, `live-boss-ambush-takeover` (the bot registers the spider in cell 371DE, this game, the leader, moves to her): the copy here used its furniture by itself, with no idle replayed, and was gained with `sit/sleep state 0, furniture used here as a copy 46BEF, ... bAnimationDriven true`; then `combatStanceStart- x718` in 6 s and 0 units moved in 25 s, as in play (v1.9.83-2-gbf4816fa-dirty.b97f4cc).
      So a copy's graph can hold its furniture's idle while the game has no sit state, and the gained NPC's AI cannot get it out.
      Change: an NPC gained whose copy here used furniture and still sits by its graph alone (sit state 0, `bAnimationDriven` true) is sent the furniture exits of Skyrim.esm's exit idles a quarter second after the gain, in turn until its graph takes one (`Takeover: NPC X sat in its furniture as a copy here by its graph alone; its graph took 'idleSleepHoleExitStart' to leave it`).
      `IdleForceDefaultState` alone was not taken by the spider (only human graphs have it), so it comes last.
      Rig on v1.9.83-2-gbf4816fa-dirty.9e6863a (client on FUS and MGO): `live-boss-ambush-takeover` ok, her graph took `idleSleepHoleExitStart`, one flood of refused actions during the exit's first second and none after, and she moved 377 units toward the player (0 on the build before). The Overlord's coffin (`IdleSleepSarcExitStart`) has no rig test.
      To see in play: Bleak Falls Barrow with the host arriving after another player; the spider and the Overlord come out and fight, that line for them, and no `ActionFlood` of refused actions.

- [!] **The map freeze, player 2 and together** (cause and fix in KNOWN_ISSUES, "Freeze after closing the unpaused map"). Seen fixed by player 1,
      30 closes online on 2026-10-30. To see: "The map, player 2 and together".
      Since build 82f3689 (with ec6f79e9) the loop guard on the list draw goes in at the first map open, not at start, so CSX 3.19.2 and later can
      start; a hook that never went live is now logged as one. No rig run yet. To see: `RenderPassWatch: each list is checked for a loop before it is drawn`
      after the first map open, and no freeze at a close.
      FUS 5.1.0 ships CSX 3.19.2 (2026-11-12). Its first rig start logged 20 `RenderPassWatch: renderer ... still holds pass ... from frame N in frame N+2` errors in the first minute, none on the old list; that check only logs and stops after 20.
      The map was not opened in that run.
- [!] **Crash when another game's voice line reached a copy with no AI process** (`AIProcess::GetLipAnim`, VR 0x659B00, from
      `OnNotifyDialogue`; a second player at a siege battle's start, 2026-11-05 18:09, v1.9.8). The game's speak call reads the speaker's
      process unchecked, and a soldier switched on a second before had none yet. A sent line now waits for the process, up to the
      3 s retry. Build 82f3689, no rig test: the rig cannot make a copy speak in the moment it has no process.
      To see: no crash at a battle's start, and `waiting for its AI process` lines now and then.
- [!] **Our browser helper outlived a crashed game and froze Mod Organizer** (2026-10-20; each helper now ends with the game, build 1a569f4).
      `helper-exit-check -StuckMain` red, then ok; rig only, and not confirmed in play. To see: after a crash, no `TPProcess.exe` left in Task
      Manager and Mod Organizer starts.
      One did outlive its game on 2026-10-31: a `TPProcess.exe --type=gpu-process` started at 10:36 by the 43-second rig session on 8ad48b5 was still alive at 16:20, its
      parent gone, 2 MB. The crash at 15:05 that day left none. How that one survived is not known, so a GPU helper may not be covered by the fix.
      Two more on 2026-11-05, both started the second their game ended: a renderer at 00:56:11, at a rig game's crash, and a
      `gpu-process` at 13:15:52, the same second the rig quit its game. Their parents were gone, and they held `TPProcess.exe`,
      so the launcher's update to v1.9.8 stopped until its "Stop TPProcess.exe" button ended them.
      Lead, not confirmed: a helper started as the game ends may never reach `WinMain`, where it starts watching the game.
      One possible reason is Mod Organizer's file system creating each child suspended, to inject into it, and resuming it after.
      The 2 MB of the 10-31 one fits a process that never started.
      Next time one is left, read its threads (`Win32_Thread`, `ThreadWaitReason` 5 is suspended) and its `--pid=` switch before ending it.
      A fix that covers every case is a job object with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE` for the helpers: the system ends them when the game dies.
- [!] **Join a friend from the headset** (asked for on 2026-11-13). The menu on the SteamVR dashboard has "Join a friend":
      the Steam friends playing urSovngarde, each with Join, a code field when the launcher is open, and the player's own
      code while they host with it. How a join ends also shows on the HUD, for a player who closed the dashboard.
      - Steam friends, no launcher needed: each game shows its Steam friends where it plays (rich presence `ursovngarde`):
        the server it is on, or, when it hosts, its home and virtual LAN networks and its public address (one STUN question,
        only while sharing is on). A friend's game picks the way it can reach (same house, a virtual LAN both are on, the
        public address), up to three tried in turn, without touching `connect.txt`. A menu setting turns sharing off.
        A host behind the launcher's relay shows only its code, joinable with the launcher open.
      - Codes, through the launcher: the game passes it `launcher-request.json` and reads `launcher.json`, both beside
        `connect.txt`, then connects to what the launcher wrote. The launcher's side is built (2026-11-14, not committed,
        for the launcher release after 0.4.86 if that is out): tested in the launcher alone, not yet with the game or a real code.
      Build ba120a7 (client, TPProcess.exe, menu page by hand), FUS only, not MGO. TPTests 122 (8 `[steamjoin]` cases).
      Rig: `live-launcher-join.py` (a stand-in launcher) red on 4d40ba5's old page, 8 of 8 on ba120a7;
      `live-steam-join.py` 6 of 6 on ba120a7, with no red run (no build without the feature is kept). The rig has one Steam
      account, so it joins itself: the same-house route only. Not seen in play: a friends list between two accounts, a
      public-address or virtual LAN join, and the Windows firewall for a host's server all need two PCs.
      Also in it: the menu's Disconnect and Cancel now stop the reconnect attempts too, and the client log no longer
      holds a menu event's arguments (Connect's password was in it).

### Owner actions and decisions

- [!] **The website's "What a report holds":** the launcher's SteamVR logs (done in the launcher, not committed) need the same addition once a
      launcher release carries them.
- [!] **VirusTotal key** in `%USERPROFILE%\.str-vt-key`, for `Tools\VR\scan-release.ps1` (scans a release before it is
      published). If a helper `.bat` is ever flagged: move the helpers to a separate manual-tools zip.
- [!] **Parties on a public server:** with `bAnnounceServer` off, every stranger lands in one party (shared XP, quest
      sync, teleport to party members). Decide what a public server does with parties.

### Not reported since 2026-11-01

- [!] **The Civil War journal and holds stopped following the leader** (session 2026-10-31 14:26 and 20:34: player 2's quest did not move on to Liberate Hjaalmarch, and it had
      "never really synced since Liberate Falkreath"). Fix in the tree on 7eedbbe1, a protocol change: `RequestWarState` and `NotifyWarState`, so every player and the server need the new build. Not seen in play.
      The battle quests run on the leader only, so in a member's game `Remote quest updated: CWFortSiegeCapital, stage: 9000; running here no`: the scripts that give a hold to the winner and move the journal on never run there.
      Player 2's save read on the rig: `CW` active and on the right side (`WarIsActive` 1, `playerAllegiance` 2), `Liberate Falkreath` shown and not completed, Falkreath still owned by the other side.
      `Remote quest 19E53 already reached stage 4, current stage: 255` was a real part of it. `CW` allows repeated stages and reaches stage 4 once per hold, when the player reports in (player 1 at 14:25:52 and 20:34:20): it completes the report objectives, shows the camps and the next hold. A member refused every one after its first. A member now runs them again on a quest with that flag; a leader still takes a member's stage only once. `GetCurrentStageID` is a high mark: it stayed 255 after stage 4 ran.
      Player 2's saves, read on the rig: `CW` had stage 0 alone on 10-11; 0 and 255, war stopped, `MQ302` at 320 with stage 40 done on 10-16. That player did not play `MQ302` and used console commands in those weeks, and a member also applies every stage it is sent; the logs of those days are gone, so which of the two set it is unknown. Stage 4 came by 10-25 and set the war active again.
      Stage 255 cannot be taken back; no gameplay check of it found beyond one package on `GetStage >= 100`. `MQ302` at 320 and `MQ305` at 12 still run in that save, which is no fault in itself: `MQ302` also ran on at 320 in the 10-18 07:09 save, with the main quest finished and `CW` at 256. That later saves have lower stages (10-18 19:31: `MQ305` at 12, no `CW` 256) means an older save was loaded or a quest reset. Nothing to fix.
      The leader now sends who owns each hold (`CWOwner` on the hold's location) and each `CWObj` objective's state, within 2 s of a change and every 30 s for whoever fell behind. A member sets the same through the natives the war script uses. A member's own war is not sent, and a leader not in the war yet sends nothing.
      - Rig, two real games on a copy of player 2's save, local server: a hold won reached the member in under 2 s, with `Completed: Liberate Falkreath Hold` in its journal; an objective the leader does not have went at the next send; a member's change did not reach the leader; a member away while a hold fell caught up 27 s after coming back; one log line per change and no repeats.
      - Same rig, stages: the member's war stopped with stage 255 (`WarIsActive` -1), and the leader's stage 4 set it active again in 0.5 s (`Remote quest updated: 19E53, stage: 4; running here yes; run again`). A member's stage 4 was still refused on the leader. Play on d40cc8b and e6c7900c is the unfixed side: both refused it. 14 of 14 checks; bot pairs 14 of 14 on this protocol, before the repeated stages, which are client only.
      - Not carried: the rest of what winning a hold does in the member's world (the jarl, garrisons) unless a relayed `ReferenceEnable` does it, a `CW` script's own variables and globals (an objective's percentage text), and the leader's mission quests, which still run on the leader only. A member whose `CWObj` does not run gets the holds, and the objectives wait.
      - `Gameplay:bEnableMiscQuestSync` still decides whether `CW`, a quest of type None, syncs its stages at all. This new message does not depend on it.
      - To see: "Win a hold with both players in the war".
      - 2026-11-21, build 1bd985f (client and server on FUS and MGO; same protocol; rig only, not seen in play): a member follows the leader's war forward only.
        Before, a member copied the leader's war exactly, so a leader whose war was behind gave back the member's won holds and un-completed and hid its finished objectives, and the member's save kept that; the lead passes to the next member whenever the leader leaves, so the player who is behind could lead after any reconnect.
        Now a member's objectives only gain flags (shown, completed, failed) and an objective already completed or failed in this game is left alone; when an objective is completed or failed in this game but not in the leader's, the leader's holds are not taken (`WarState: the leader's war is behind this game's`, once per state).
        Left as it was: a member that loads an older save while connected does not catch up until it reconnects, and a member runs a repeated stage sent by anyone.
        A finished objective can still be shown when the leader shows it; nothing else changes on it.
        Rig: `live-war-behind` (the bot leads and sends a war that is behind, then one that caught up): RED on 979d41c (hold 16770 went back to the other side, objective 101 un-completed and hidden), 9 of 9 on 92e590f, 8 of 8 on 1bd985f.
        Coarse on purpose: one objective finished here and not by the leader stops every hold from following until the leader finishes it too; a member's holds then stay its own, the safe side.
        A finer rule, per hold, needs this player's side from the war's own script data; and an objective the leader's war hides or opens again is not followed (whether the vanilla war does either is not read).
- [!] **A player's copy snapped between two poses at each menu** (session 2026-10-31 14:52, player 2 watching player 1 loot; fix in the tree on
      82bc61ca, client only, no protocol change; each player needs it for the others to see them right; not seen in play).
      In a full menu the game shows a second body. `CaptureLocalPose` read its bones and sent them, so each opening and closing snapped the copy,
      and looting 25 bodies in 3 minutes looked like the copy fighting an animation. In that session, with a loot menu open on the owner the copy's
      hands matched in 5% of samples (median gap 27.6 units) and with no menu near in 62% (median 0.1).
      While a menu that pauses by its own flag is open and the game shows another body than the last one read, the last pose is sent again, heading held.
      - Rig, two real games, local server, one corpse, the menu 21 s open and 21 s shut: unfixed 0 of 17 samples with the hands on target with a loot menu open, 0 of 5 in the
        journal, gap 28.5. Fixed: median gap 0.0 in both, and 8 of 8 in the looting rhythm. The read body changed `0x18c5cd380` to `0x18c54a000` at each opening and back at each closing.
        Hands were within 0.4 units of the held pose in the first half second after closing, so nothing waits for the body to settle. The rig has no real VR arms.
      - Left alone: the skills and map menus still send no pose, so the copy plays its animation there.
      - Open, cause unknown, not a menu: the copy's hand can jump 12 to 18 units at any time on the rig, menu shut or held (2 and 5 of about 22 samples shut on two runs of the fixed build, 1 of 22 unfixed).
        `ReachHands` corrected at most 15 units, so a body that swayed across that limit could flip between corrected and not. Not seen in play as such.
        Changed 2026-12-19: see "The other player's hands stayed well below where they were" at the top.
- [!] **An NPC taken over while it walks** (play session 2026-10-31 07:55 on c382599; again 2026-11-15 15:55, Ahlam 1A6A5 on player 1)
      - 2026-11-15/16, two real games on player 2's PC (toolbox `tools/two-games-takeover.py`, measured by legs against travel): about 1 in 5 NPCs
        gained mid-walk whose new AI walks them on slides on the new owner's screen; NPCs a game ran from the start never slid (about 25).
        The engine sends the walk start only once (`ActionMoveStart` from the movement message handler at SkyrimVR.exe+0x60B7C0), so a start
        refused while the NPC was a copy never comes again. Kinds seen in the action trails: the copy's last replay a stop; a frozen turn-to-walk
        blend (`CyclicFreeze`); a motion-driven idle; and graphs that took `moveStart` as copies yet refuse every turn and start after the gain.
        Nothing sent to the graph fixed them (`moveStart` at once or retried for 6 s, `IdleForceDefaultState` then `moveStart`, which turned a
        walker into a slider, `CyclicCrossBlend`). Cause not known. New copies also slid about 1 in 10, refusing their first replays.
        A copy-side `moveStart` while the owner walks seemed to help (0 of 5) but the rig game crashed twice in the AI movement code with it
        (SkyrimVR.exe+0x115bc08 and +0x115dc27, `MovementControllerAI`), so it is not used. The next build carries only the TEMPORARY action
        trails, for a play session (see the next-session item "An NPC handed over mid-walk").
      Players saw NPCs frozen, sliding, and swimming on snow. All three reports were on player 1, just after that game gained the NPC:
      claims at 08:08:28 and 08:08:53, a leader assignment at 08:11:38. That session had 117 gains in 22 min, against 43 in 25 on
      10-30. Nothing in c382599 was found that causes it: `VR_HISTORY.md` has the same symptom around 10-04. Nothing resets a graph
      or `actorState` at a gain (`SetRemote(false)` only clears a bit).
      - Rig, deployed c382599, read from the game's own actor. The bot's Ralof walks as the game's copy, from a player's recording,
        and the game claims him, through the follower path because `replay` holds the bot's script:
        - gained mid-walk, 2 runs of 2: he stops dead within 0.6 s and holds a stride, feet rocking 5-28 units from the pelvis about
          every 6 s, with `Speed` 0. No slide. It lasted 3.5 min, until an AI order moved him;
        - gained after he stopped: nothing, feet 11-15;
        - gained mid-walk with an AI order already given: his AI walks him on, `Speed` 315 to 328, and stops him cleanly;
        - gained standing with an AI order already given: `Speed` 363 at once, 344 units in about 1.2 s, then he stood with `Speed`
          361 and relaxed legs for the 27 s watched. Not explained, and the change below does not touch it;
        - `moveStop` sent to a held stride cleared it on the next sample, and an AI order right after walked him 735 units with his
          legs moving.
      - In the tree, not built (client only, no protocol change): an NPC its owner's last two reports had moving when it was gained is
        looked at again 500 ms later. If this game's AI has it at no speed, it gets the graph's `moveStop`. If the AI walks it on, it is
        left alone. Dead, dying, downed or knocked bodies, mounts and anything not on its feet are left out. One line each time:
        `Takeover: NPC X was moving as a copy here (speed N), and this game's AI has it standing|walks it on`.
      - Build 1299bb5 read the graph's speed at the gain, and the stop never fired: `live-takeover-walk` read 0 with every report
        saying 315, and `live-takeover-aiwalk` read 305. So this game's AI writes the graph's speed on a copy, and reports load over it
        later in the tick. Reports are the only reading no local write reaches, and every kind of actor has them. `iState` is
        no test: it is a posture (`iState_NPCBowDrawn`, `iState_NPCBlocking`, `iState_NPC1HM`), 21 of the 32 graphs do not sync it, and on
        the rig it stayed 6 after a `moveStop` and after his AI had walked him and stopped him.
      - Rig test `live-takeover-walk`, judged on his legs read from the game: RED on c382599 on `npc feet still` (a foot moved 46
        units). Its controls, which must pass with and without the stop: `live-takeover-stand`, an NPC that stood (4 units), and
        `live-takeover-aiwalk`, an NPC his AI walks on (legs moving, 856 units in 3 s, no stop), both ok on c382599. All three to
        run on the next build, where the walk also has to log the stop. Not seen in play.
      - The game that loses the NPC: `live-takeover-lost`, 2 runs of 2 on c382599, shows no held stride, so nothing is changed there.
        The game's own Lydia follows the player by her AI, the bot claims her mid-walk and sends back what the game reported while she
        stood, about 8 reports a second. She settles, a foot moving 9 units in 5 s, once with a jump of 1355 units at the claim
        and once with 43. Not known why she settles and a gained NPC does not: one NPC, a bot as the new owner.
      - TEMPORARY, in the tree: `TakeoverDiag: NPC X as it is gained|3 s after the gain` (flags1, flags2, weapon state, speed, graph
        speed, `iState`) and `SwimDiag: own NPC X starts|stops swimming`.
      - `ActionFlood: ... 46BAF (Unequip)` starts 1.0 s after the gain for 21 of the 23 gained actors that flooded on player 1, and it
        proves nothing yet. It is in the logs since 10-26, actors never gained flood too (15 of 34 on player 2), only 23 of 54 gains
        on player 1 and 9 of 63 on player 2 show it, and on the rig it came only with the teammate flag. The weapon state in
        `TakeoverDiag` should say more.
      - Rig limits: the copy's source is a bot replaying a player's run, with that player's VR pose on the NPC. That is why
        `live-takeover-walk-walking.png` shows him prone: no `SwimDiag`, `IsSwimming` False. The claim goes through the follower path, where
        a follower keeps its gear.
      - Limits of the stop:
        - 500 ms is wall-clock: a gain inside a pausing menu reads the report's speed, logs "walks it on" and is not looked at again;
        - an AI starting to walk in the very tick of the look can lose that start;
        - a body walking on the spot against a wall has legs moving and reports no speed, so it is not looked at;
        - the stop is a graph event, so it is not relayed: the other games get only the reports;
        - a copy frozen on its way here is not queued, as it reads no speed.
      - QuietStop reads the speed the same way: see "QuietStop misses a walking NPC copy whose own AI stands", in open work.
      - Not known: whether the held stride is what players saw; how often a gain finds a moving copy (the `Takeover:` lines will
        count it); what the sliding and the swimming were; how long a normal NPC's own AI takes to move it (Ralof's package is a
        sandbox in Riverwood, and it never moved him). A Ralof that was never a copy did not take `KeepOffsetFromActor` at all, near
        the player or with the teammate flag and `EvaluatePackage`, and one gained did: not explained.
      - Copies running the game's AI all along: the 305 and the 0 above say something local writes a copy's graph each frame, and
        `HookActorProcess` skipped nothing in the rig on 1299bb5, one run: `ActorProcessDiag: of 2 calls, 2 had their argument on the
        stack, 0 saw an actor, 0 skipped it`. Two calls in a whole game also say that hook barely runs. Not seen in play.
        If that hook is ever made to skip, a walking AI starts cold at the gain and this has to be tested again.
      - Only two real games can show: a walking patrol NPC or a follower gained on the next build, legs against travel in the first 5 s;
        the previous owner's and a third player's screens after a real leader claim; that NPC asked back; a player coming into
        range after such a takeover, as the server replays `moveStart`; `Takeover:` lines from combat, swimming and idles, taken or not taken.
      Play 2026-11-21 on MGO (21d21bb), Riverwood, three seen on player 2's screen, all copies, all the same pattern: an idle's start taken, the action that ends it refused, and the copy then moved by its owner's positions in that pose:
        - 09:15, an NPC walking while digging the floor: woodcutter 1348C, last replays `IdleWoodPickUpEnterInstant+ NPC_TurnToWalkLeft180-`;
        - 09:16, Ivy (FE11B0EA, a modded NPC in her shop) sliding: her copy was made three times in 18 s, and `SlideDiag` counted hundreds of moves a minute with no speed and no direction;
        - 09:17, the child Frodnar (1348B) sitting on the floor while moving: last replays end `IdleSitCrossLeggedEnter+`, then `refused 'IdleStopInstant'` at 09:17:34; player 2's game had gained and lost him at 09:16:19.
        The trails this entry asked for are in both logs of that session (09:14 to 09:18).
- [!] **Loot taken by hand off a body the other game runs stayed on that game's body** (from comparing with the
      Cydaphex port, 2026-10-21). A hand takes loot off a body through the game's own drop (HIGGS does): the item
      comes out into the world, with no container in between. For a body another game runs, only a container
      transfer to the player was sent, so the owner's body kept the item and its owner could still take it there.
      One item became two.
      - Now a drop out of a dead body (dead, not dying: a dying body's drop is the death drop each game makes for
        itself) of a non-player that another game runs, within 400 units of this player, is sent with the owner's
        token (`Utils::GetBodyTakeToken`, both drop paths: `RemoveItem` and `Actor::DropObject`). The server already
        takes such a change from a nearby player, as for looting, and passes it on to the owner.
      - The log says `BodyTake: X xN taken off Y, a body another game runs`.
      - New rig test `live-body-take`: the bot owns a dead NPC carrying an iron dagger (`additem ... npc`), and the
        game drops the dagger off its copy next to the player.
      - Red on 587f7d8: the bot, still the owner, got no change for the dagger. Build cdec699, deployed to the tools
        folder. Green: the bot got the dagger's -1. `live-game-drops` 2/2.
      - Also fixed in live-check: `DO pickup own` called `Activate` with one argument, which DevBench now refuses
        (HTTP 400, nothing run), so `live-game-drops` failed without testing anything.
      - Not seen in play. To see: one player takes a weapon off a body with their hand, and the other player no
        longer finds it on that body.
      - Not tested: that the game's own death drop happens while the body is dying (it is left out on that
        assumption, as the Cydaphex port does).
      - The item taken existed only in the taker's world (play session 2026-10-31 08:04:55 and 08:05:05, a body player 2's game ran).
        In the tree, not built (client only): such a take also fires `ItemDroppedEvent`, with its worn flags cleared, so the
        other game places it where it lies. `Actor::DropObject` stays as it is: it sends `Drop`, so that game drops the item
        itself, and an announcement would make two. `live-body-take` now also checks that the other game is told: RED on c382599
        (the bot was told nothing), green to run on the next build. Not seen in play.
      - Limits of that change:
        - a take off a body the taker's own game runs is still not shown to the other player. That is the next step, held until
          this case has been seen working in a session;
        - the take's -1 can be refused (stale epoch, out of range) while the item is still announced, so it is on the body and on the floor;
        - a same-base item within 200 units on the other game is adopted instead of a new one placed;
        - stowed before the server answers, one round trip, the server's item stays, as for a player's own drop;
        - two players taking at the same moment both keep one, as for any drop;
        - two takes of the same base inside a round trip can swap ids, as pending items match by base;
        - a dead follower's body in her player's game may keep the item, if she still counts as a teammate;
        - a script dropping something off a dead copy within 400 units is announced too: with three or more players extra items can appear.
      - Only two real games can show: the other player sees it once, at the hand, following it, and it goes on stow; a worn weapon
        taken while the other player holds the same kind stays in their hand; a take with the same item lying near; a take
        that shoves the body, with a claim in flight; a fast stow on a real ping.
- [!] **The published Linux server archive crashes when a client joins, on the newer systems it can run on** (fixed by the
      local `gamenetworkingsockets` recipe in `xmake-repo`, 34fe6f91; Linux server only, not released yet). CI on f0eeccfc: a client joins the
      staged server on amd64 and on arm64. To see: a game client joins the next release's archive on a Linux host. The public server is not
      affected; which build it runs is still not written down.
      FUS's fork fixed the same cause the other way (18126f99, 75ad014e): Linux moves to OpenSSL 3.5.7, where ours keeps 1.1.1w, which is end of
      life. Their CI checks for undefined OpenSSL symbols, and has no client joining. A merge must take the root `xmake.lua` and both recipe
      files from one side: a mix links two OpenSSLs into one server. Moving Linux to OpenSSL 3 is worth doing on its own, after the hotfix.
- [!] **A server that comes with a mod** (611853fb, no protocol change, not in a release; rig only). `Data\SKSE\Plugins\urSovngarde\connect.txt`, in the
      format of `connect.txt`, gives a player with no server of their own a list's server. A list ships it as a small mod, and anyone else drags a
      zip into MO2. The player's file wins whenever it names a server: the launcher writes it for every join, a friend's code as a local tunnel.
      No port means 10578. README-mod-manager has the steps.
      Rig: `live-connect-default` red on 4716f50 (`no server in`), 5 of 5 on d40cc8b. With a dead address in the mod's file, the game joined the
      server in the player's own (one run, 3ca977d). Unit tests: `Code/tests/connect_file.cpp`. The rig's file sits in MO2's Overwrite, so this
      shows the read through MO2, not a real mod.
      To see, with no `connect.txt` of your own: drag a zip into MO2, no warning, tick it, start the game. `VRConnectService: the server comes from
      a mod's connect file`, then connected. Then, with that mod ticked, a friend's code through the launcher reaches the friend.
      Known gap: the launcher reads only the player's file, so it shows no server here, and after a join the way back is deleting that file.
      Left out on purpose: a FOMOD (it would only help the Nexus copy), an MCM menu, per-player feature switches (the server-wide ones are in
      `STServer.ini`), several servers in one file, a tool that writes the zip.
- [!] **Quest scenes together** (the quest port, build 3d08be4, and the narrower hold, 626a969). A stage goes once per party, a member's stage
      is held only while it changes a check of a playing scene's running phase or the next one, and lines carry the sender's scene phase.
      Not confirmed in play. To see: a quest scene with both players near, nobody's scene stuck, no stage played twice, few holds, each
      naming a scene's next step. Read `Holding member quest stage`, `QuestHold:`. Still possible: a branch phase gated on a held stage is
      skipped on the leader.
- [!] **Quest items lying in the world reach the other players** (build 154378b, then 4ef72be). Player 2's log on 2026-10-24 14:42:
      `QuestItem: picked up quest object 5AF48 (reference 5AF49); sent to the other players`, the Ebony Claw. Sent, but the other game's side
      is in no log kept, and it is not confirmed in play. To see: one player picks up a claw lying in the world, the other has a claw, both
      doors open. A player stuck like this: `player.additem 5AF48 1` (the Ebony Claw), then the keyhole.
- [!] **Healing perks on another player** (protocol bb9f5d95). A heal cast on another player carries the caster's perks. The caster's side
      ran in play, 45 times from 2026-10-18 to 10-28 (`Magic: spell X on remote player Y: the caster's perks make it 1.50 times as strong`).
      What the healed player got is not logged, and it is not confirmed in play. To see: "A heal", in "Next play session".
- [!] **Dead NPCs in two games** (builds 14b3d55, d6b97f6, 10b98ee5). A copy of a protected or essential NPC dies on its owner's word, and
      this player's killing blow on another player's protected NPC is taken in the killer's game, any bounty theirs (`KillingBlow: X (server
      id S) killed here by this player`, not yet in a real log; rig only). `DeathWins` ran in play on 10-28, 10-30 and 10-31. Not known from
      10-26: why bandit CC591 took 27 killing blows and never died in its owner's game. To see: "A fight with NPCs, then look at the bodies".
- [!] **A dead copy standing, when its owner's health got there before its death** (fixed in build 474ec2b, not seen in play). `live-copy-health-first`
      red, then green; rig only. How often it happens in play is not known. The fox of the 10-30 rejoin was the same kind (`ValuesUntilKilled`,
      build aa045e7): `Character N came dead; killed now that it has its 3D` ran in play on 10-31, and whether a copy then stood is not known.
- [!] **A copy's body is shifted after it lands** (build 4df623a). A move waits until the player sees neither end of it, and a body its owner
      moves is moved the moment the bones stop. The wait ran in play: `CorpseDiag: X's ragdoll lies N units ..., in the player's view; it waits
      until the player looks away`, 8 lines on 2026-10-31. A body held still in a hand keeps being sent (fa5e36c). Not confirmed in play.
      To see: "A fight with NPCs, then look at the bodies", "Drag a body in front of the other player". Left as it is: a body put on a
      table within 64 units falls back when the bones stop.
- [!] **A door a script opens (`SetOpen`) is never sent** (build 4df623a, client only). The party leader's game sends the doors its scripts move.
      Rig red, then ok; no quest has moved a door in play yet: no `Door X (...) opened|closed by a script here; sent` in a real log. To see:
      "Doors in a civil war quest". Limits, none shown in play: a door a member's script moved ignores the kept state until someone uses it in
      that game's sight, through a save loaded while connected too; a leader's script that moves a door in the one round trip after
      arriving can be undone; a script reaches every player in the door's cell, party or not.
      Rig check with two real games, not run yet: `Tools/VR/two-games-cutscene.py <quest> [stage ...]` compares every door near both players after each stage.
- [!] **A siege for the member** (f6e9063). The battle quests run on the leader only, so its game relays the references its scripts switch
      (`ReferenceEnable:`, in play since 10-25). Not yet seen: a siege's camps, barricades and catapults for player 2. The hostile faction
      (CWSoldierPlayerEnemyFaction 74A4F) reaches NPCs the leader's game owns through the faction sync; NPCs player 2's game owns never get
      it (the bounty). To see: "Doors in a civil war quest".
- [!] **Followers: each player's is known to the server, and shown to the others on a copy** (uncommitted build on 26f2792c, protocol 7b2006a6, not seen in play; every player needs it). Replaces a follower left in your interior, one follower bouncing between two saves, and most of a follower's effect on the other player's save.
      A follower is the game's teammate flag plus `CurrentFollowerFaction`; the flag alone is a quest's and stays an ordinary NPC. A living one is run only by her player's game while they are connected. Other players show her on a temporary copy, and their own reference is not moved or rewritten, only disabled while loaded nearby, and written to a save as enabled.
      In both saves, only the party leader's exists. The other player has no follower while connected, cannot dismiss her or recruit another, and gets theirs back with their items.
      Rig on FUS: `live-follower-copy`, `-save`, `-teammate-only`, `-shared`, `-shared-leader`, `-far-hidden`, `live-follower`, `-left`, `-stays-in`, `live-gone-here`, `live-teleport-far`, `live-teleport-far-loaded`, `live-npc-grace-outdoors`, `live-copy-through-door` ok; see below for the rest. MGO: the game starts, loads and connects; `live-follower-copy` could not run there, as Lydia is disabled in that save (INVALID).
      Open, from the rig:
      - One crash loading a save while connected, in 5 runs of `live-follower-save` that got that far (`SkyrimVR.exe+0x93f0f9`, 2026-11-01 18:52, just after `FormGuard: script handle FFFFFF0011D6`). The handle is not the copy's and nothing had been deleted; it looks like KNOWN_ISSUES' script engine crash on a freed temporary form, but that is not proven. A sixth run ended 30 s after the load with status 0 and no crash block, cause unknown.
      - `live-npc-grace`: the player's console `moveto` to her landed outside Helgen, so the rest of the script did not apply. She is an ordinary NPC there, on no follower path; not run on an older build, so whether it is new is unknown.
      - `live-takeover-lost`: `ref A2C94 feet still 5 15` failed, a foot moving 79 units against the pelvis. She is an ordinary NPC there too. See "An NPC handed over mid-walk".
      Known limits: a quest disabling a reference while it is hidden here is undone when it comes back, and is written to a save as enabled. A quest NPC with the follower faction is hidden for the other player too, whose own quest may need her. Followers from a framework without that faction stay ordinary NPCs. `kHiddenHere` is not cleared by a load.
- [!] **An arrow takes one hit** (92ff338d, then f997b6a). The defender's replayed arrow decides, and the attacker's report is dropped while one
      may be in flight (`PvP: a hit of N from player P not taken: its projectile is replayed here, and that copy's hit decides`). No red run:
      the bot cannot launch a projectile. Not confirmed in play. To see: "PvP on, spells and arrows".
- [!] **An Ice Wraith's copy** (the sliding of 2026-10-24 19:27: a game with no descriptor for its graph sends empty animation variables). Decided
      2026-10-31: a replacer from the capture, `GameFiles/.../SkyrimTogetherRebornBehaviors/IceWraith`, goes out with the release, and both
      players need it. `live-creature-icewraith`: 324 of 324 updates with variables; the bot reads what is sent, no copy's look. To see: "An Ice Wraith".
- [!] **Crash at a fast travel from the map** (`SkyrimVR.exe+0x13085EE`, player 1 on d40cc8b, 2026-10-31 15:05; cause and fix in KNOWN_ISSUES,
      "Crash after closing the unpaused map"). Build a114d97 runs the unpaused map's close on the main thread at the start of a frame.
      Rig: `live-map-close` red on d40cc8b (the hide on a worker), green on a114d97 (Cancel, message box, a hit, a load), and `live-map-pointer` ok on b493cbb.
      That shows where the hide runs. It does not show the crash gone: it came once in hundreds of closes, never in the rig. Not seen in play.
      A real fast travel from the map cannot run in the rig. To see: "Fast travel from the map".
- [!] **Fingers not synced on MGO's skeleton** (a thumbs up or a pointing finger not seen, play 2026-11-22 on MGO). Cause found, change made; not seen in play.
      Since f997b6a MGO's bone array resolves, but every MGO session of 2026-11-22 logged `local finger bones not found` once and `finger bones not found by shape` for each copy, so fingers went neither way.
      MGO's skeleton (XPMSE, "XP32 True Ragdoll Physics") puts a helper bone with no offset (CME) above the hand's children and above each finger bone: hand, CME Hand, F0, CME F0, F1, CME F1, F2. The search wanted five chains of three bones right below the hand and found one.
      Change in build v1.9.83-10-g38e46247-dirty.e6041df (client on C:\Fus_new and C:\MGO): the search (`FingerChains`, unit tests `[fingerchains]` with FUS's and MGO's hands) looks through bones that sit on their parent, and posing a finger goes through those helpers' own transforms, their scale included.
      The bend was then still written only to the flattened bone, and XPMSE draws each finger from a node of its own: on the played build 87d5aa6 the owner bent a finger 74 degrees and the copy showed the walk animation's 6 to 17.
      Since 859d1fd both are written; read from the second rig game's memory on 2026-12-20, every finger bone of the copy is drawn as sent.
      New log lines: `VRBodySync: local finger bones found through helper bones; the fingers are sent; chains of three bones below the hands: left 5, right 5; helper bones looked through: 24`, the same for a copy, and the chain counts at the end of both failure lines.
      Rig on MGO: `live-fingers` RED on 9e6863a (both failure lines), ok on e6041df (`fingers posed (left true, right true)` on the bot's copy). On FUS this rig never poses the bot's copy, so only the sending side shows there (no failure line).
      Only a session's first script gets the replayed pose's fingers and hand check on this rig, as `live-hands` fails after another script: run `live-fingers` first.
      To see in play on MGO: another player's thumbs up and pointing finger on their copy, both ways, and between an MGO and a FUS player.
- [!] **Freeze 2026-10-25 14:51: the autosave entering the Palace of the Kings never finished** (fixed on a98ad845 + the ExtraDataList lock change).
      A race microseconds wide, so no rig test makes it fail. To see: no freeze after a load with the other player's marker near. Not seen
      again in the 349 loading screens of 10-25 to 10-31, which is no proof.
- [!] **Crash fixes the hub has yet to show** (hub counts of 2026-10-31). v1.9.7 is a day old, with 3 player reports, and none of these is on it:
      that is no data yet, not gone.
      - `+0xC53E1B`, the game started before SteamVR or the headset was ready: 24 reports, last on v1.9.6. Now a "VR could not start" dialog
        (build 1a569f4). It has never shown in a real log; `VRStart: OpenVR started` is in every one.
      - `+0x5785B91`, an actor with no cell at connect, and `+0x117C20`, placing another player's dropped item: 1 report each, v1.9.5 (build 0567985).
      - `VisitForms`, a freed form cast: 1 report, v1.9.4 (build 1a569f4).
      - `AnimationSystem::Update`, `VCRUNTIME140.dll+0x5052` and `+0x4C3A`: 2 reports, v1.9.6. `GetById` now refuses a dead object (KNOWN_ISSUES section 6).
      - `+0xD8A96D`, 19 ms after a copy used a load door: 1 report, v1.9.6. A copy no longer uses one on its own (`DoorCopy:`, in play).
      - `DisableFunctor`, hub #24: 3 reports on 1 install, none on a release build; the last two came from saves made before the fix (build 154378b).
        No autosave from the 2026-10-18 evening in Korvanjund should be loaded.
- [!] **Small fixes no session has shown** (no red run possible, or rig only; each one's story is in `VR_HISTORY.md`).
      - Close the game in the "VR could not start" dialog ends the game at once (`Exit:`).
      - A removed actor is no longer looked up by its id (`Discovery: X came back at the same address with another handle`).
      - A new copy under a reused id no longer gets up, slides or stays put on the old copy's account.
      - Both grips held 3 s give up the wait when down (`the player gave up the wait`).
      - A door whose activation a script blocks is not sent (`Door X activated by Y, but a script blocks its activation; not sent`).
      - A door locked here is never opened on arrival (`left shut, it is locked here`).
      - A quest object reaches the picker's copy once (`QuestItem: X already reached copy Y through its owner's pick-up; not added again`).
      - A waiting copy's reused id; equipping an NPC with no AI process (`Equipment sync: remote actor X has no AI process here; change not
        applied`); an actor with no cell at connect (`Actor X has a cell now; announced to the server`).
- [!] **The other player's body looks off:** hands a little low with the palms together, legs not walking or running with smooth locomotion, the
      face "looks off". An old report, from before 2026-10-13. Measured on the session of 2026-10-30: hands not low (451 lines), no general
      sliding; palms and face not measured. Only a headset can tell: "Look at the other player".
- [!] **Stillborn Cave crash in the rig:** console travel out of that cave crashes Community Shaders 0.8.7
      (`CommunityShaders.dll+0x1208c8`, read at 0x144 during the loading screen's draw, no other mod on the stack), 3 of
      3, with or without a death (`live-cave-travel`). Not seen in play. To know whether the mod is involved at all:
      the same trip with it unloaded (a modlist switch for one run).
- [!] **A friend's orc shown as "a naked white nordic skin with black face"** (Discord, yamb7161, 2026-10-11, v1.9.3,
      their own server): every player copy in their log has an empty name and level 1, and their two mod lists differ.
      Needs the server owner's log and both `plugins.txt`; the `Player copy appearance` line (next release) then says
      which part of the appearance did not load.
      An empty name and level 1 on every copy is also what a cut connect request produces (see "The connect request
      of a large mod list was cut short"). Check that server's `connected with N mods` line: from about 1800 plugins
      up, it was this.

### Test tools

- [!] **The desync suite: playing to find desyncs** (`Tools/VR/desync-suite.py`, `play.py`, guide `Tools/VR/README-desync-suite.md`; test tools, a bot `listen`/`moveto`/`reportevery`, one client line `Entity: local actor`, no protocol change).
      The real game and the bot fight, die, drop and return while a scanner compares them every second. Stands at: built and run on FUS on 2026-10-30, results in `build\desync\report.html`.
      `scanner-proof` (planted mismatches on the real game) saw all three in 7 of 9 runs; the 2 misses came during full runs, cause unknown, and the test now writes what it knew when it misses.
      Not covered yet: real VR arms and HIGGS holds on the other player, its swing animation, a second real screen, NPCs below the floor, and the bot taking NPCs over when a game leaves.
      Leads it found on v1.9.7, none seen in play yet (all rig, FUS):
      - After this game reconnects, NPCs it owns stand far from where the server has them for 10 s or more: Sabre Cat 1372 units, Imperial Captain 1438 (`reconnect-game-repeated`, 2 of 5 runs).
      - A player who rejoins is drawn twice for about 9 s, the old copy beside the new one: `FF0012DC` removed 9 s after `FF0012D7` appeared (`duplicate-player`, 3 runs).
      - Actors jump away and back: Stormcloak Archer `8C0059F1`, Imperial Archer `8C00C3DA` (`flicker`, 3 runs). Cause unknown.
      - The game ended in `live-dropmove`, with a crash block at `rip 0`, Mistwatch, 2026-10-31 01:27, dump `crash_UTC_2026-10-31_00-27-51.small.dmp`; 945 threads at the time. Once; cause unknown.
      - Threads rose by 177 in 20 minutes of fights with no travel (`soak`), and reached 1096 after many cell travels, nearly all `ucrtbase.dll+0x2cd00`. Alpha-32 of DynDOLOD's DLL is enabled in the test profile.
      - Action floods: `13002` 5713 refusals in the soak, `46BAF` (Unequip) 5219 and `132AF` in bandit fights. What they cost is unknown.
      - On the bot's side a killing blow arrives after an offline kill (`reconnect-fox`), so the fox of the 2026-10-30 session lies in what the owner's game does with it: needs a look in play.
- [!] **The two-game test: two real games on one PC** (`Tools/VR/two-games.py`, `two-games-anchor.py`, `headless.ps1 up -Twin`, guide in `Tools/VR/README-desync-suite.md`; an extra test, not in `--all`; no protocol change).
      Stands at: two runs on 2026-10-31, FUS, build v1.9.7-1-g34fe6f91 plus this work, 10 minutes each, both games alive and connected, no window stalled, each drew the other player.
      Local server: first 60 fps, second about 118 fps, ping 0.
      A Debian 12 server on a test VPS, over the internet (`headless.ps1 up -ServerAddress`): first 60 fps, second about 220 fps, ping 13 to 15 ms, quality 1.00, no disconnects; the copy stood 1 unit from a standing player and typically 23 units (at most 32) behind a walking one.
      Not played in these two runs: fights, hits, HIGGS or real VR arms.
      Waiting on: the relay. One launcher cannot be both host and join (its program holds a `single-instance` setting and an `ownGame` answer; not tried), it has no command line, and its source is not readable from this PC.
      It needs either a small command-line relay join in the launcher, or the relay's protocol, so a test tool can join from this PC.
      What the two games disagree on so far is all far from both players, 9000 units or more:
      - Living NPCs up to 2399 units apart: the game that has them out of range gets no more updates (`InterpDiag starved: ... stale 90973 ms, 2.9 cells away`), so its copy stands still. It has not been checked that they catch up when a player comes near.
      - Imperial Archer `8C00C3DA` died with `ActionFlood: actor 8C00C3DA performed action 937F4 (JumpFallDirectional) 60 times in a second`, and its corpse lay 5406 units apart between the games, with `CorpseDiag: ... in the player's view; it waits`. Whether it is put right when a player arrives has not been checked; why it died is unknown.
      - Refused actions repeat per frame, not per time: the same `46BAF` (Unequip) flood is 120 a second at 60 fps and about 420 at 220 fps, on NPCs this far away.
      `Tools/VR/two-games-bugs.py` plays the 2026-10-31 session's bug list on two real clients with a scanner comparing them; run for an hour on 2026-10-31 on the test server, no game ended. What it found, all rig, none of it fixed:
      - **Reproduced: bodies after a reconnect, in both games.** A body lies drawn twice, and one can fall for good.
        Falling: Old Orc copy `FF00127E` (server id 600049) went -263, -10061, -61814, -189177, -394730 units below where it lay in the 30 s after a rejoin, in the paced first game, with its 3D on. Others: 600046 down to -533718, 300052 by -12687. All three had `Transferring ownership of local actor ... worldspace: 0, cell: 0, position: (0, 0, 0)` before; 14 ids per game had that line, and whether all of them fell was not counted. The real session has that line too (08:15:30), for another id. Cause unknown.
        Twice: a player who leaves and rejoins registers the body it owns again under a new server id, while the other game keeps the old one: `FF00122E` was 50004C, then 10003C, then 60004C (`Entity: local actor FF00122E has server id`), and the other game got a further copy (`Character 60004C (FF001227) came dead`), still there 30 s later. An Aspiring Mage was 400003 and came back as 200001, two bodies for 25 s.
        Not seen in the case where the owner stays and the other player rejoins: there the old copy loses its 3D and one body is drawn.
      - **Seen, may be the rig: a dead copy's ragdoll thrown up.** Bandit Highwayman copy at +891 while its owner's corpse lay at -10477, 5 s after death, in the second game, which runs at up to 220 fps; `CorpseDiag` put it back 105 s later. Also 3930 units up once.
      - **Partly: respawn.** The copy is removed and a new one made, about 0.2 s with nothing drawn (`FF001235` to `FF00123C`). The head was there in pictures every 0.5 s from the start of the respawn; they are dark.
      - **Not settled: spells on NPCs.** From the hands, swept, on this game's own NPC, two passes each: Sparks took 59 and 76 online, 88 and 101 offline (the 101 ended with the NPC nearly dead); Firebolt took 0 and 225 online, 306 and 343 offline. So they can hurt online, but one online pass of 39 charged Firebolts did nothing, and offline never did that. Two passes are too few, and the sweep's aim varies.
      - **Open: spells on the other player.** Sparks from the hands: the target's log says `127 hit(s), 5 damage ... taken` each second, and with regeneration off its health stayed at 2000.0 for the 6 s. A Firebolt fired by the game took it to 1990.4, so the reading works. Spells from the hands on an NPC the other game owns have not been measured with a sweep.
      - **Not reproduced: drops.** Every drop reached the other game, both ways and with it in a paused menu, except one taken for an item already lying there (`DroppedItem: 5 was already lying here as FF001230, 145 units from where it was dropped`). The session's log has no `DroppedItem` line at all, so the dropper's log is still needed.
      - **Not reproduced: a body disappearing when a player comes close** (walked up to 20 units, both ways), but real dragging needs hands.
      - **Not reproduced in one pass: NPC animations at Windhelm.** 7 NPCs, up to 89 samples each, no sneak or swim difference and no moving without walking; the weapon drawn differed on Stormcloak Chief (18 of 18) and Soldier (14 of 14). With no change of owner in that pass; the pass with owners changing did not run.
      - **Not tested: doors.** The one pass never got a player through a door.

## Open work

### Reported or changed from 2026-11-02
- [ ] **Found by the third code audit (2026-12-23), not fixed: two crash or sync risks that need a decision or a fact first.**
      A cell with more than 255 doors and containers loses some of them from sync: `AssignObjectsRequest` and `AssignObjectsResponse` write their count in 8 bits (`Objects.size() & 0xFF`), and `ObjectService::OnCellChange` sends the whole cell in one request.
      The fix (a wider count, or several requests) is a protocol change: for the owner to batch with the next one.
      The ragdoll hook on the call to `hkbRagdollDriver::postPhysics` (`HookPostPhysicsOnce`, VR address id 9000012) rewrites that call the first time a copy is posed, mid-play, while animation jobs may be running it: a rare crash risk, once a session.
      It must still go in after PLANCK's own hook on the same call; moving it to a quiet moment needs PLANCK's install moment read from its source first.
- [ ] **After a player loaded a save while connected, the server still listed their old inventory. Fixed, rig-tested, not seen in play.**
      The client sends only changes, and a load sends none, so a copy of that player built afterwards could carry items the save does not have.
      After a load the game now sends everything the player carries, and the server replaces its list with it.
      This is a protocol change: the server and every player need the new build.
      Rig: `live-load-inventory`; the old build fails it (the server was never told the item was gone).
      Log: `Loaded a save: sent the server the N entries the player carries`; server: `loaded a save: inventory list replaced`.
- [ ] **Two drop findings from the rig, cause unknown** (seen 2026-12-04 while testing T-270, not reported in play).
      A stack another player dropped arrives as one: the bot drops two plain potions of minor healing as one item (`dropitem 3EADD 2`), the game logs `DroppedItem: placed N (3EADD x2)` and sends the pick-up with count 2, yet the player holds 1 (`GetItemCount`). Two brewed potions the same.
      A scripted `DropObject` of a weapon with a brewed poison reached the bot without its poison, while the pick-up of the same dagger carried it; a player's own drop from the inventory was not checked.
- [ ] **Shared sleep and wait: time moves when every player confirms** (the owner's go, 2026-11-21; upstream PR #953's design, rewritten into ours). Stages 1 to 6 and the anti-spam wait built and rig-tested (last 4190b25), not seen in play. PROTOCOL CHANGE: client and server go out together.
      Rules: every connected player confirms the Sleep/Wait menu, those loading or in the main menu included; the shortest length wins; the vote runs out after 60 s and names who did not confirm; closing the menu, combat or leaving withdraws, and the others are told. Each game keeps its own player's choice of sleeping or waiting; only the hours are shared. `Gameplay:bEnableSleep` stays the switch, off by default until play shows it holds; the plugin hour move keeps today's rules. Replaces the unpaused menu, so it should end the stutter entry below too.
      A bot counts as a connected player and never confirms, so a player sleeping beside a bot waits for it and the vote runs out: any bot test of sleep needs the bot to confirm first.
      Stage 1, server vote and messages (`RequestTimeSkip`, `NotifyTimeSkip`, `SleepVote`, `SleepVoteService`): TPTests green on eaeabac.
      Stage 2, the games vote (`SleepWaitOk`, `LocalSleepVote`, the client `SleepVoteService`): the OK press is held as the player's vote, and once all agree each game presses its own OK for the agreed hours from the main loop, flat and VR. The VR Sleep/Wait menu pauses again, as in the game. Build 8dd986e (client and server on FUS, flat client on the flat rig; rig only, not seen in play), TPTests 190 of 190.
      Rig, `Tools/Flat/cross-sleep.py`, flat and VR rigs together: `--one` (only the flat player confirms) RED on the build before it (the VR clock jumped 1.06 h without the VR player confirming, the flat menu closed at once), green on 8dd986e (no clock moved, the vote ran out after 60 s and named the VR player, the flat menu stayed open); both confirm green (both games rested 1 h, closed the menu, both at 10.43); `--sleep-off` and `--sleep-off --vr` green with Gameplay:bEnableSleep off, a no-change check with no red run (the rest began 0.1-0.2 s after the press, the menu closed when it ended, the hour went back).
      Stage 3, clock and date (`SharedSkipClock`, CalendarService's shared skip): while a game rests an agreed skip it keeps its own clock, then its days passed count the whole skip (never less, even when the rest is cut short), a personal date moves by it, and the clock follows the server again. Build b2dfe8c (client and server on FUS, flat client on the flat rig; rig only, not seen in play), TPTests 199 of 199.
      Rig: `--midnight` (the shared hour moved to 23:18 first) RED with the stage 2 VR client 8dd986e beside the stage 3 flat one: the VR game stayed on its day and its days passed grew 0.19 h for a 1 h rest, while the flat game moved to the next day and counted 1.2 h; green with both on b2dfe8c (both to the next day of their own calendars, days passed +1.06 h, same hour); both confirm green with the new days-passed check; `--sleep-off` green (rest at once, the hour went back).
      Seen on the rig: the time resync reaches each game about 17 ms before its own OK runs, handled by stage 3; a rest in the rig autosaves (the rig puts those saves aside).
      Stage 3's review fixes (a game that never rested still says so, the clock published at the skip's end, one skip at a time, no plugin hour move during one): build 1e7a597 (client and server on FUS, flat client on the flat rig; rig only), TPTests 199 of 199; `--midnight` green again, with both clocks sampled through the rest and never stepping back.
      Stage 4, NPCs of a game waiting in the vote: not reproduced, so no fix. `--hold` (the waiting player's game runs a cow the other game shows, 40 s in the paused menu) was not red on 1e7a597's predecessor b2dfe8c, flat or VR (`--vr`): both games keep sending movement while the menu pauses them, so the server never counts them silent and hands nothing away. `--hold` stays as a guard.
      Stage 5 probe: the rig's picture of the VR game (DevBench's native capture) shows neither the open menu nor the HUD, so whether a VR player sees the vote's HUD line over the menu is for a play session to tell.
      Stage 5, the vote in the menu (`SleepWaitVoteLine`, `GFxValue`, `GFxMovieView`): while a vote is open, the Sleep/Wait menu shows "Waiting for <name> (1/2)" to a player in it and "1/2 ready to rest 1 h" to one not yet in it, in place of its question, which comes back once nobody is ready. Build 033b316 (client and server on FUS, flat client on the flat rig; rig only), TPTests 199 of 199.
      Rig: `--menu-line` reads the field back from the menu's movie: RED on 1e7a597 (nothing written), green on 033b316 (VR with Dear Diary's menu, flat with the game's own; the question back after the vote closed); both confirm green again.
      Waiting on a play session: whether the line is seen in the headset and fits the question's field.
      Stage 6, the old party sleep removed (a second protocol change): the single sleeper and its watch, the unpaused menu and its control lock are gone; the vote is the only shared sleep.
      The plugin hour move (`urSovngarde_SetPartyHour`) keeps its rules and answer codes in its own messages (`RequestHourMove`, `NotifyHourMove`, `RequestCombatState`, `HourMoveService`); answer 5 (busy) now also covers a vote open or a game still resting from one.
      Anti-spam (the owner's ask): a player who withdraws, or whose vote ran out, waits 30 s before confirming again and the menu says "Rest again in N s"; OK pressed again for the same length sends nothing; one player's changes of length reach the others at most every 5 s.
      A press that crossed the vote's end on its way is dropped without the wait; a server clock that went back ends the wait instead of stretching it.
      Build 0338335 (client and server on FUS, flat client on the flat rig; rig only, not seen in play), TPTests 220 of 220.
      Rig, the plugin hour move asked from the flat game (the party's leader), the same check on 033b316 and on 0338335: a move 3 h on answers 1 and moves both clocks 3.02 h on both; the hour it is already answers 1 and moves nothing on both; a move while the VR player's vote is open moved both clocks 2 h on 033b316 and answers 5 (busy) on 0338335, no clock moved.
      Both confirm and `--menu-line` green again on 0338335.
      The wait seen on the rig: a press 18 s after that player's withdrawal was refused with 13 s left, the menu showed "Rest again in 13 s", then the vote's line again once the wait was over; flat and VR both.
      `cross-sleep.py` now presses again once such a wait is over, as each run ends with a withdrawal.
      Clean-code pass after the owner's review (one type check in `GFxValue`, wrappers removed, no behaviour change): build a99cb54, TPTests 220 of 220, `--menu-line` green; FUS and the flat rig back on the main folder's build after.
      The connected players' list moved into `PlayerManager::ListIds` (owner's review, no behaviour change): build 4190b25, TPTests 220 of 220, `--menu-line` green.
      Next play session on MGO: `Gameplay:bEnableSleep` and `bEnablePvp` are on in MGO's server config; MGO needs the main build with this work, client and server, before it.
      Waiting on a play session: the menu lines in the headset, and whether 30 s feels right.
      Play 2026-11-22 on MGO (5a18cd8c, both games): player 2 was told he cannot wait in this location every time, anywhere, and never reached the menu; player 1 could open it.
      Player 2's log holds only player 1's `SleepVote` lines (12:00, 12:01, 12:16) and no vote of his own, so two players never voted.
      Cause: the game's own refusal (`sNoWaitInCell`), from the chargen flags his save keeps: the intro (MQ101) switches waiting off at stages 10, 65 and 80 and on again only at 255.
      On 10-22 his game went on from a save older than 255 while player 1's had passed it, so 255 was never relayed to him again; MQ101 finished at 1000 with waiting still off.
      His Sleep/Wait menu has not opened once since 11-18 (player 1's 30 times). Root issue: stages are relayed as they happen, so a game that goes back to an older save misses the ones between (KNOWN_ISSUES).
      Repair, in the tree, not built: after each load and after another game's intro stage, when MQ101 is done, one of its stages 10, 65 or 80 ran here, 255 never did, and waiting is still off, waiting is switched back on (`IntroWaitRepair`); 6 unit cases.
      The stage 10/65/80 condition leaves alone the alternate starts (MGO's Alternate Perspective finishes MQ101 without 255 and clears the flag itself).
      To see in play: player 2's log says `IntroWaitRepair:` after a load and his Sleep/Wait menu opens; that is also the first two-player vote.
- [!] **A downed player gets up by levelling up** (play 2026-11-21 13:59 on MGO, 8825f9f, player 1). Fixed in build 3f94616 (client and server on FUS, flat client on the flat rig; not on MGO yet; rig only, not seen in play).
      Player 1 went down at 13:59:21 (`player is down, waiting for a revive`), opened the skills menu while down and levelled up at 13:59:25; at 13:59:26 `the bleedout ended by itself 5348 ms after going down; respawning`, and the respawn skipped the wait.
      Cause: the level-up adds +10 to the chosen attribute (`ConfirmLevelUpAttributeCallback::Run`, the actor value owner's ModActorValue), so health goes from 0 to above it, and the game stands a bleeding-out player up as soon as health is above zero, whatever `SetNoBleedoutRecovery` says; a potion's or a spell's refill does the same.
      The game does it from its own update, before ours runs (our update runs from the Papyrus VM's), so taking the health back each update alone came too late (tried, still red).
      Fix: `DownedHold` refuses the game's change of this game's player from bleedout to alive (`Actor::SetLifeState`, SE 36604, AE 37612) while the down holds; PlayerService holds it while down and waiting (not after a loaded save or in a brawl) and lets go at once for a revive, a respawn, a loaded save or the death system turned off; the health is then taken back (`health came back while down ... taken back`).
      `live-down-heal` (health raised by 10 as a level-up does, then refilled as a potion does, before and after a respawn): RED on 8825f9f (both downs ended), green on 3f94616 (9 of 9: the player stays down and bleeding out, `DownedHold: the game would stand the downed player up ...; kept down`); `live-revive` 10 of 10 on fd4509d (a revive still stands the player up); on flat, a death through the hooked function did not crash.
      Not tested: a real level-up in a headset, a real potion, what the other player sees of the refused stand-up, a save loaded while down, the flat game's down.
      The 503 ms `ended by itself` at 13:57:44 (no heal seen) is not explained.
      Play 2026-11-22 12:00:55 on MGO (5a18cd8c, PvP on), player 2 downed by player 1's sword: `the bleedout ended by itself 33 ms after going down`, then the respawn, with player 1 alive beside him.
      33 ms is the down's first frame, and the hold started only on the frame after: the down set health to exactly 0, then the hold was off until the next update.
      The same down at 12:42 shows the game tries that stand-up during a down (`DownedHold: the game would stand the downed player up`, 12:42:35, refused).
      His health was about 0 then; the -30 player 1 received came from the next blow during the fade.
      Change, in the tree, not built (the game was running): the hold starts in the frame the down starts (`PlayerService::IsDownHeld`, used both places), and the `ended by itself` line now gives the life state and health, so a death (1 or 2) can be told from a stand-up (0).
      Build cc7da40 (client on FUS; same protocol). `live-down-firstframe` (small heals right behind the blow, one lands in the frame after the down): RED on 5a18cd8c (`the bleedout ended by itself 14 ms after going down`, the player stood and respawned), green on cc7da40 (`DownedHold: ... kept down` in the down's own millisecond, health taken back, down until given up).
      A fast health regeneration did not do it (not red on 5a18cd8c): the game gives a downed player no regeneration; a heal still running does.
      Not seen in play yet.
- [ ] **Player 1's game froze for good: three of the game's threads waiting on each other while it loaded an NPC** (play 2026-11-22 12:54:06 on MGO, 5a18cd8c). Not fixed, cause in the game's own code; whether ours makes it likelier is not known.
      Reported as a crash; the game stayed open, `last frame` growing, until it was closed; no crash dump, so the launcher sent nothing.
      The main thread waits in `Main::Render` for a frame job.
      That job (`MagicCaster::FindTargets`, then `Actor::GetGhost`) waits to read the extra data lock of NPC 000BDF90, a levelled actor (base 317D3) about 2 cells from player 1, never named in our log.
      A third thread holds that lock for writing inside `TESObjectREFR::Set3D` for the same NPC, and loops in the IOManager's wait (SE 73900, resending an event with no listener) for that NPC's `QueuedCharacter` task.
      The task stays in state 3 and no thread holds it: the main thread would run it, and the main thread waits for the job.
      No frame of ours on either stuck thread. Read from the freeze dump and from the frozen game's memory (no debugger).
      The holding thread runs the game's `QueuedPromoteReferencesTask`: promoting that reference replays its saved changes and loads its 3D synchronously, holding the persistence lock and the NPC's extra-data lock.
      A fourth thread, the Papyrus VM's frame job, waits for that persistence lock while a quest alias fill promotes a reference; the main thread waits for both jobs.
      The alias fills come from quest FE305801, started and stopped in pairs every 5 s (888 times that day); very likely a mod's NPC potion scan (its script is Stop, wait 0.5 s, Start), not certain: the light plugin count lands on another plugin.
      Nothing of ours promotes references, fills aliases or loads 3D; our code is on the VM job only as the wrapper around the game's VM update. Not seen in the four other freeze dumps (11-21 16:35, player 2's 14:19, 16:57 and today's).
      The 11-21 16:23 and 16:24 freezes were a busy Papyrus VM job that recovered, not this chain; the rig's `live-load` record is inventory code, also not this.
      Verdict: a game deadlock made likelier by a quest restarted every 5 s; no fix of ours.
- [ ] **No death screen and no down messages on OpenComposite** (play 2026-11-22 12:33 on MGO, 5a18cd8c, both players). Not fixed.
      Both players fell and the party was down; each got a dark fade into the respawn, no "YOU DIED", no "You are down", no "<name> is reviving you"; only the HUD line after a revive showed.
      Both games run on OpenComposite (`VRRuntime: ... the SteamVR menu and the banners are off`), where the banners are off since build afb0604, as OpenComposite's overlay calls abort.
      So with OpenComposite nothing replaces them. The owner wants the banners on every kind of game.
      Build 0bf88d0 (client on FUS; same protocol): on OpenComposite the same pictures are drawn into the game's eye images (`BannerEyeImages` through `VREyeDraw`), head-locked, with the fades, the banner over the meter, both over the panel; SteamVR's overlays moved unchanged into `BannerOverlays`; the way is chosen by the runtime.
      Flat, proposed: the same pictures through ImGui's foreground draw list at the frame end, the banner a little below the middle, the meter at the top.
      After review fixes (one handover for picture, place and alpha; the meter reuses its buffer; the pixel checks and picture slots in their own files): TPTests 243 of 243.
      Rig on SteamVR, 0bf88d0: the death card, "Bot is reviving you" and the place name shown through the overlays with the same lines as before; `live-revive-held` and `live-down-firstframe` green; `live-death-line`'s Netch part invalid (the Netch never hit), its console part green.
      Not tested: OpenComposite itself (needs Unleashed ticked on the rig, a modlist change, the owner's yes), then a headset for the fades and the place.
- [ ] **Player 2's game froze for about 35 s, a script running on a job thread** (play 2026-11-22 12:40:33 to 12:41:10 on MGO, 5a18cd8c). Recovered by itself. Not read further.
      The main thread waited for a frame job; one job thread ran the Papyrus VM's registered updates at a full core the whole time (`SkyrimVM::ProcessRegisteredUpdates`); the dump does not name the script.
- [ ] **NPCs suddenly pushed and flying everywhere for player 1** (play 2026-11-22 about 12:04 on MGO, 5a18cd8c; player 1: "like they suddenly got pushed and flew everywhere"). Not fixed, not reproduced.
      Player 1 came out of a 22 s loading screen into Markarth at 12:03:42 (player 1's clock, about 4 s behind player 2's); about 50 copies of player 2's NPCs arrived with it (soldiers and generals of both sides, horses, chickens, goats, guards).
      At 12:03:48 player 1 handed away 11 NPCs; at 12:03:52, player 2's 12:03:56, player 1 took over about 15 of the copies at once (horses, the cart driver, a goat, chickens, a guard, Torom): the moment of the report.
      No fall, ragdoll, knock or non-finite line in that minute; `GainDiag` says each was gained 0 or 1 unit from its last owner's report, so not a jump of ours.
      Likely, unverified: bodies released to the game's physics at once, overlapping or held against each other, pushed apart. Next: a rig run handing over a crowd of copies at once, watching their speeds after the gain.
- [ ] **A mod's carts: no wheels, an invisible cart, prisoners riding a flying cart** (play 2026-11-21 14:06 to 14:09 on MGO, 8825f9f, seen by player 1).
      The carts are a mod's actors named Goods (FE01EB60, FE01EB2E); their drivers and prisoners were copies in player 1's game of NPCs player 2's game spawned (`IdleCartDriverSway`, `IdleCartPrisonerASway`, `BSway`, `DSway`).
      Imperial soldiers attacked a cart player 1 could not see. Which part of a Goods copy's 3D does not come through (the wheels and body as worn items or attached nodes, or the whole model) is not read yet.
- [ ] **The wrong NPC on a cart: a Dawnguard for player 1, a miner for player 2** (play 2026-11-21 14:07 on MGO, 8825f9f).
      Player 2's game spawned a Miner (FF001F35) at 14:04:57; at 14:04:55 player 1's game made the copy of server id 10003D (FF001FB3) from local base 401422C (Dawnguard). Likely the same character with its base resolved wrongly here; that the two are the same is not checked yet.
- [ ] **A chicken carried by player 1 not seen by player 2** (play 2026-11-21 14:05 on MGO, 8825f9f).
      The chickens there (106C22, 106C23) were loaded in both games but never got a server id in either, so each game had its own; why they were never assigned is not in the logs.
- [ ] **Player 1's game froze twice for about 25 s near NPCs, with an equipment loop on Aela** (play 2026-11-21 16:23 and 16:24 on MGO, bfe1cd00; reported as "a child's body touched player 1, then a long freeze; again when getting close to any NPC").
      `FreezeWatchdog` at 16:23:26 and 16:24:55 (`no frame of ours for 25 s`), with stalls before each; the main thread waiting in the game with hdtsmp64.dll (HDT-SMP) and AccuratePenetration.dll in its stack; both recovered.
      From 16:22:42 to 16:24:30 player 1's game sent Aela's (1A697) `equips 0:1397D` with count 100 about 25 to 30 times a second (paused during the first freeze, stopped when the second began); player 2's game received it 2101 times and logged `RemoveAllItems: 1A697 holds 101 of item 1397D in extra data but counts 100`.
      Candidate, not shown: each equip makes HDT-SMP rebuild her physics. Why the equip repeats (the 101 against 100 count, our equipment check, her AI) is not read yet.
      The dumps are lost: the watchdog wrote every dump to the same `freeze.small.dmp`, and a loading screen at 16:35 overwrote both.
      Since build v1.9.83-4-ge0dcf44b-dirty.8736182 (client on C:\Fus_new, not seen in play) the newest freeze is still `freeze.small.dmp`, and the five before it are kept beside it as `freeze_UTC_<time>.small.dmp` (`SmallDump::KeepEarlierFreeze`, unit test `[smalldump]`).
      Reports and `collect-logs` still carry the newest only: read the earlier ones in the player's `logs` folder.
- [ ] **Player 1 bumped into an NPC there only for player 2** (play 2026-11-21 16:36 on MGO, bfe1cd00, around a loading screen). Not read yet.
      In player 1's log that second: player 2's previous copy FF001FCF disabled and held 60 s (9 handles still on it), copy FF001FF4 `came back with its cell after its removal; ... switched off`, and wolf copy FF001FF5 standing in for reference DC556 not loaded there. Which one, if any, player 1 bumped into is not known; the time may be player 2's clock (2 s ahead).
- [ ] **Player 2's game slowed to 6 fps and froze for a moment near the cart fight** (play 2026-11-21 14:12 to 14:17 on MGO, 8825f9f).
      Likely cause found 2026-11-21 evening: a dead rabbit fell through the world in player 2's game and kept falling. Copy FF002065 stood in for reference 105985 at 14:11:22 (`came back as a body; laid down`); at 14:11:38 `CorpseFall: FF002065's ragdoll lies 387 units below where its owner's corpse is`, at 14:11:40 our code moved it from height -4822 back to -786, and it fell again.
      Player 2's game ran it from 14:17:32 (`own body FF002065 sent 1280 units from its last report`, 193 lines), at height -1,110,000 and still dropping 1280 units per report at the session's end. The frame rate fell as it fell: 15 then 6 fps from 14:12, 5 at 14:14, 3 at 14:15, 2 from 14:17 to the end at 14:19, never recovering.
      Havok in every busy stack fits a body far outside the physics world. The wolf below may be the same kind of thing.
      Study 2026-11-21 (no build):
        - The rabbit fell freely from the moment its ragdoll went live (387 units in 1.1 s, about 14 s after it was laid down and 1 s after BodyStand took its last 1 health), and after each of PlaceCorpse's three lifts to the owner's height plus 20; nothing under it held it.
        - PlaceCorpse then gave up (`left there until that moves`): its rule after two moves that did not bring a body nearer is meant for a body that rests elsewhere (live-corpse-fallen: the owner's corpse reported 400 units up), not for one that sinks deeper at each look. Nothing else stops a body falling, a copy or one this game runs.
        - A frog at 09:17:35 fell through at its death the same way, and one lift put it back for good (20 units off). Three more `CorpseFall` lines today (9A724, FF001063, FF00122C) are not read yet.
      Plan, to choose from:
        - A. A body still sinking at each look (deeper by more than about 200 units since the last) is never given up on, and each lift puts it on this game's ground at that spot (`TES::GetLandHeight`, SE 13198, AE 13344) plus a lift, not at the owner's height.
        - B. A fall stop: a dead body more than about 2048 units under where it should be and still sinking after its lifts is stopped. A copy is switched off here (its owner's game keeps the real corpse); a body this game runs is put back where it last lay, then switched off if it sinks again.
        - C. The `CorpseFall` line also gives this game's ground height under the body against the owner's corpse height, to tell a body started inside the ground from ground without collision.
        Test: a new rig script with a body pushed 2000 units under the ground that must come back up or be switched off, red on the current build; `live-corpse-fallen` must stay green.
      From 14:12 to about 14:16 player 2 ran at 15, 6, 27, 10 fps, frames up to a second; our update stayed under 1 ms. Every `Stutter:` busiest thread and the 14:17:09 `FreezeWatchdog` were in Havok (MOPP mesh queries, height field, the broad phase).
      The freeze dump: two threads in `bhkWorld::PickObject` raycasts (one from `PPB.dll`) through the broad phase and MOPP, others waiting for the physics world's write lock (one through HIGGS); no frame of ours in a busy stack.
      Candidate of ours, not shown to be the cause: from 14:12:39 to 14:16:27 player 1's game sent a dead wolf (847DF) as being moved, and player 2's game moved that whole body 16 to 97 units at every frame end to follow (`has no humanoid skeleton; moved its whole tree`). Why player 1's game counted that body as moving is not read yet.
      Cleared 2026-11-21 evening: player 1 really carried that wolf (took items from it, then walked with it), and player 2's frame rate had already dropped before its first move, so it is not the cause.
      Cause found and reproduced 2026-11-21 evening (rig, main e5bc52eb):
        - both endless falls of the day (the rabbit at 14:11 and a deer at 16:15) were stand-ins: copies made for a body already dead in its owner's game, whose reference this game did not have loaded, about 2 cells from the player;
        - the spawn killed such a copy in the moment its 3D appeared (the spawn's move made it at once), so it died with nothing played; the 3D step found it dead (`came back as a body; laid down`) and sent `RagdollInstant`;
        - it lay still while the player was far, and once the player came within about 3000 units its ragdoll fell through the ground at free-fall speed and kept falling, whether its 1 health was taken or not; an ordinary copy killed by the 3D step held at the same spot;
        - the other falls of the day were other kinds (a ragdoll gone live in the ground, one lift; thrown at death; placed before its cell loaded; the owner's own body moving) and recovered or were given up on.
      In this branch (fix/falling-bodies); rig only, not seen in play:
        - a guard, not a fix: a copy made here whose ragdoll lies more than 2048 units under its owner's corpse and still drops (64 units within 1.5 s) is switched off; removed then, it is asked for again when this game announces its cell (`FallStop:`); seen firing on the rig at 2088 units, about 1.5 s into a fall;
        - a diagnostic until the cause is known: an NPC copy given a death between its spawn and its 3D step is logged once with the stack that killed it (`SpawnDeathDiag:`);
        - the switch-off queue for copies is its own unit (`FrameStartSwitchOff`), shared by the old callers and the guard.
      Tried and taken out, as nothing showed they help: the spawn not killing a copy that already has its 3D (a stand-in still came back as a body and fell with it), and bringing such a copy back to kill it again with its 3D (never met the failing state).
      Rig, `Tools/Flat/cross-body-fall.py` (the flat game kills rabbit 105985 and carries the body to the rigs' start; the VR player arrives 9000 units off, waits, comes to 3000):
        - RED on e5bc52eb (the stand-in came back as a body and fell from -10471 to -43924 in 12 s); the same fall reproduced by hand three times that evening;
        - the next morning no stand-in reached its 3D step dead on any build (14 stand-ins), so the failing state could not be made again; what killed those stand-ins early is not known, and the re-sent spawn's kill (`came back ... correcting`) and the health broadcast's kill did not log in any of those runs;
        - stand-ins forced to arrive dead with no 3D at all held when laid down: only a death while the 3D exists but is not ready leaves a ragdoll without ground.
      Watch in logs: `SpawnDeathDiag:` names the killer; `FallStop:` says the guard stopped a fall; several `FallStop:` lines for the same reference within a minute would mean the ground is missing at that spot here and the copy is made and stopped again and again.
      Seen on the way, not from this change: the VR rig game crashed once at SkyrimVR.exe+0x372f37 (a TESNPC function, file loading on the stack) about 1 s after it made stand-ins for skeletons at a far teleport spot, on e5bc52eb; dump kept locally.
      Not changed: a spawn re-sent to an existing copy still kills it at once when its state is wrong (`came back ... correcting`); a narrow window for a copy still waiting for its 3D.
- [ ] **Items on a table vanish for the player whose body is inside the table** (play 2026-11-21 09:11 on MGO, 21d21bb). Low.
      Player 1's body was inside the table; in player 2's game its copy knocked four items, held back for a moment (`moved next to another player's copy; not sent`), then sent as they kept falling (`is being moved here`), and player 1's game moved them to where they landed there.
      The guard against a copy's push covers only its first second.
- [ ] **Other players' names overlap at the top left of the view in VR** (play 2026-11-21 09:14 on MGO). The original mod's party panel (`group` component, pinned at the top left, unchanged since the original web UI); it needs a place in the headset.
- [ ] **OpenComposite through our launcher: players with it ticked now run on it, with the panel inside the game as their menu** (found 2026-11-17 never used; made to work 2026-11-18, build afb0604, rig only, not seen in play).
      OpenComposite replaces SteamVR's `openvr_api.dll` in the game folder; FUS ships OpenComposite Unleashed 5.0.0 as an option (off, its DLL shipped hidden), MGO 4.0 ships 4.3.0 ticked.
      Rig, build d3591f6, FUS with Unleashed ticked once: Root Builder put Unleashed's DLL in the game folder, yet the game loaded `Steam\openvr_api.dll` and ran on SteamVR, no crash, the dashboard made.
      Cause: the launcher limits DLL lookups to listed folders (`loader/PathRerouting.cpp`, `SetDefaultDllDirectories`), and `steam::Load` adds Steam's own folder, which holds an `openvr_api.dll`; the game folder's copy loses.
      A player without SteamVR installed cannot start the game through our launcher.
      If our launcher loaded the game folder's DLL, the game would close at the main menu: OpenComposite's `CreateDashboardOverlay` and `SetOverlayRaw` are stubs that abort (plain OpenComposite at `VRDashboard.cpp:151`; Unleashed gives a hidden overlay, then aborts at the tab icon, `:201`; VRBanner's `SetOverlayRaw` likewise). Read from their source; never run that way.
      Decided 2026-11-18: OpenComposite Unleashed works in the next release (the in-game menu's step S9: the game folder's DLL, the guard, OpenComposite's keyboard characters, and the loaded DLL's path in the `VRRuntime:` line); the launcher says nothing about it until then; crash reports carry `OCUnleashedSKSE.log` and `OpenCompositeInput.log`, with a line on the privacy page before release. Its rig run needs Unleashed ticked in FUS once, put back after.
      Decided 2026-11-17: SteamVR stays forced until the in-game menu exists; then the game folder's DLL, and a guard: OpenComposite found by its name in the loaded DLL's data sections (present in FUS's and MGO's Unleashed, absent from SteamVR's; a missing `vrclient_x64.dll` is no test), no dashboard or banner overlays, one log line, all OpenVR interfaces taken in one place.
      2026-11-18, build afb0604 (client and launcher on FUS; no protocol change; rig only, not seen in play):
        - the launcher loads the game folder's `openvr_api.dll` by its path before Steam's folder joins the lookups (`loader/OpenVRLoader.cpp`), so the game gets a player's OpenComposite;
        - with OpenComposite the dashboard and the banners are off and the panel inside the game is the menu;
        - the `VRRuntime:` line names the runtime and whether the file came from the game folder, never its path, which can hold the Windows user name;
        - rig, FUS with Unleashed 5.0.0 ticked once, put back after (the mod list identical byte for byte): red on the build before (the game loaded Steam's copy and ran on SteamVR);
        - on afb0604 the game folder's Unleashed file loaded, the line said OpenComposite, no dashboard, `live-menu-chord.py` 5/5, `live-menu-open.py` 10/10 (the panel drawn into OpenComposite's eye images), `live-menu-laser.py` 5/5;
        - the same build with Unleashed off: the game folder's SteamVR file, the dashboard made, chord 5/5, menu 10/10, laser 5/5, `live-menu-keyboard.py` 7/7;
        - not tested: MGO's Unleashed 4.3.0, which MGO ships ticked, so its players get the panel instead of the SteamVR tab with this build;
        - not done: OpenComposite's keyboard characters (`WM_OC_CHAR`); the page's keyboard covers typing.
        - to see in a headset: the panel, its laser and the chord on OpenComposite; the SteamVR tab as before.
      2026-11-18, build e850fea (client, server and page on FUS and MGO; same protocol; rig only, not seen in play):
        - OpenComposite installed for the whole PC is found too: it replaces SteamVR's runtime file while the game keeps SteamVR's `openvr_api.dll`, so it shows only once VR is up; the line then adds ", installed for the whole PC";
        - that case is untested: it needs the PC's SteamVR setting changed; SteamVR's own runtime file does not hold OpenComposite's name, so SteamVR players are not taken for it;
        - the `VRRuntime:` line is now written when the game takes its compositor, so crash reports from then on carry it: on the rig 39 s before the SteamVR tab was made; on afb0604 it came after the tab.
      2026-11-18, build fdb6f08 (client and server on FUS and MGO; same protocol; rig only): VR up with neither SteamVR's runtime file nor OpenComposite's name now leaves the SteamVR tab off instead of using its overlays; SteamVR's runtime file is held while it is read; rig: SteamVR found at VR start, the tab made, `live-menu-open.py` 10/10.
      Seen in play 2026-11-18 21:07, build fdb6f08, MGO with Unleashed ticked, Virtual Desktop's OpenXR runtime active, two players:
        - the line said OpenComposite from the game folder's file; SteamVR was not running; the owner found it much smoother than SteamVR;
        - the panel, first seen in a headset: opened and closed by both sticks four times (21:14 to 21:23), all worked; the page looks exactly like the SteamVR tab;
        - the owner: the pointer is rough, as nothing shows where it aims until the dot lands on the page; a hand raised in front of the panel disappears behind it (the panel is drawn over the finished image, without depth); the hand has to stay below the panel to point;
        - after 22 minutes the game closed in Community Shaders 3.18 (TruePBR's landscape material lookup read a null, on a render job thread) during a burst of NPC and 3D loading; none of our code on the stack; the game held 30 GB of committed memory.
- [!] **A start-up crash in Mod Organizer's file system, through our `GetModuleFileNameA` hook** (`usvfs_x64.dll+87CFA`, `+6CC7C` on usvfs 0.5.5.1; public machines 11-08 to 11-14, one twice, at start-up or at the main menu). Fixed in 7fcedea1; build v1.9.81-17-g1eec55cc-dirty.f071edf, client and server on FUS and MGO, not seen in play.
      The launcher's ANSI hook called usvfs's internal `GetModuleFileNameW` handler itself, for any caller (the Steam overlay loading a DLL, a mod during a loader call). That handler takes usvfs's global lock, and usvfs's context was null: a write to 0xE0.
      Now the ANSI hook answers for our own module as before, and otherwise calls the system's `GetModuleFileNameW`, which reaches usvfs's handler only through usvfs's own detour. Its size is now in characters; it was twice the buffer.
      Not covered: three reports reach the same null lock through usvfs's own paths with none of our code on the stack, two of them after a heap corruption. Why usvfs's context goes null is not known.
      Rig on 56ac0c2: the game started under Mod Organizer, SKSE found its 94 plugins, a save loaded and the game connected. The crash itself cannot be made on demand, so there is no red run.
      Uncommitted on top, in f071edf: our own module's path given to a zero-size buffer returns 0 instead of reading the caller's buffer, and a path that does not fit returns the buffer's size with `ERROR_INSUFFICIENT_BUFFER`, as the system does; a buffer over 65535 characters no longer comes back empty. No caller of ours hits either. Rig on f071edf: started, SKSE found its 94 plugins, connected.
      To see: no `usvfs_x64.dll` crash at start-up in the reports of players on the next release.
- [ ] **The rig's game freezes at a load while connected** (`live-load`, 2026-11-15, on 56ac0c2 and on 0c05e7ce, the last commit before the NPC sync overhaul). Not fixed, cause unknown, not reported in play.
      Both builds: the save's load reverts each actor, and the game's own inventory code (`Actor::RemoveOutfitItems`, an unequip, extra data reads) never finished, with no frame of ours for over 3 minutes.
      Our hooks were on that stack each time, with an owner lookup per call: 56ac0c2 in `HookRemoveInventoryItem` and `Utils::GetLocalOwnershipToken`, 0c05e7ce in `UnEquipHook`, `GetLocalOwnershipToken` and `TESObjectREFR::GetItemFromExtraData`.
      So the NPC sync overhaul did not bring it. Since `live-load` last passed (11-05, 070635b) both the code (the copy items and hand changes) and the rig's mod list (FUS 5.1.0 since 11-12) changed; which one brought it is not known.
      The bot's player copy was in the cell, its items just set (168 worn entries). In play, the host loaded a save while connected on 11-14 at 15:37 and it went through.
      Next: `live-load` on the 11-05 build against FUS 5.1.0 tells code from mod list; a full dump of the freeze (`freeze.small.dmp` holds stacks only) would show which actor's inventory the game walks.
- [!] **After saves loaded while connected, the player dies at zero health instead of going down for a revive** (rig, `live-load`, 2026-12-23). Fixed 2026-12-23 (build 975dd900-dirty.5844949), green on the rig, not seen in play.
      A save keeps the player's essential flag as it was when it was made, and the death system set it only when the server's settings arrived at connect (`PlayerService::ToggleDeathSystem`).
      `live-essential-after-load` showed it on 975dd900: `Actor.IsEssential` on the player true while connected, false after `DO load last`; true after it with the fix.
      `PlayerService` now sets it again on every load while connected with the death system on; offline loads are left alone.
      The symptom: `player.damageav 100000` killed the player (`Death sync: local actor 14 is now dead`) with no `PlayerService: player is down` line, and the game loaded the last save by itself.
      It is why `live-load` ended INVALID: with the fix, after two loads while connected, the player went down and waited for a revive (`live-load` ok, 16 checks, its first valid run with the down part).
      Next: in play, a player who loaded a save in a session goes down at zero health (`PlayerService: player is down, waiting for a revive`).
- [!] **A frozen copy of the other player in a building, and a nameless Imperial soldier in the other game** (2026-11-15 09:08 and 09:13, each time the players went into a building one after the other). Fixed in build 89a8563, rig could not reproduce it, not seen in play.
      Player 2's game had player 1's copy in the shop (09:08, Riverwood Trader) and in Gerdur's house (09:13), a cell it had not loaded, so the copy had no 3D. The server then removed it there.
      The game still held the copy, so it waited to be freed for up to a minute, and stayed switched on: since build d6c5b2c6 a removed copy with no 3D is not switched off, as that can crash.
      When player 2 walked in, the cell loaded, the game built the copy again and player 2's game announced it as its own NPC (`Entity: local actor FF000D4B has server id 200023`).
      Player 1's game then made a nameless copy of it (`local base FF000D9F ()`), drawn as a default Imperial soldier, once with a white face on a dark body. Both went when the minute ran out.
      How the copy got into the unloaded cell is not settled: it used the load door replayed from player 1's game 40 ms before the server removed it, and the guard that keeps copies off load doors logged nothing.
      Fix: a removed copy still waiting to be freed that comes back with its cell is never announced, is switched off now that it has its 3D, and waits its minute again (`OwnCopy: ... came back with its cell after its removal; not announced, to be switched off`).
      The waiting list's own check (every 250 ms) also switches off a waiting copy once it has 3D, so a skipped switch-off is tried again.
      Rig: five tries on b1908eb (the bot's player through Mistwatch's door, 2 s and 40 ms before its removal; the player leaving and coming back; the copy moved inside by script) never left a removed copy without 3D: each time it was removed with its 3D and switched off.
      In play, check: go into buildings one after the other; no frozen copy of the other player inside, no Imperial soldier, and the `OwnCopy:` line in the log of the one who entered second.
- [ ] **Brawl session, 2026-11-15 20:37-20:49** (build 9ab38c9, both logs read).
      Quests: the main quest's stages reached player 2 within seconds (Before the Storm to 200, Bleak Falls Barrow 10 to 90). The brawl is the game's DGIntimidateQuest, a miscellaneous quest, and the server syncs none of those (`bEnableMiscQuestSync`, off since upstream; the owner keeps it off); player 2's game rolled its own brawl with another target.
      Player 1 died while player 2 revived her (20:45): losing a brawl ends the bleedout and the game stands the player up, and the downed system took that for a bleedout that ran out and respawned her.
        Fixed, not seen in play: a down in a brawl (DGIntimidateQuest running and a fist's blow) is left to the game, which stands the player up, so the server never declares a death, alone or with the partner far; the setting that keeps a player down for a revive is put back after it, which the brawl's script clears; a down that outlasts the brawl quest becomes a normal down (`PlayerService.cpp`). Build d3591f6; no rig test (the brawl quest needs its aliases filled by its dialogue); `live-revive-giveup` and `live-death` ok.
      Amren stuck for player 2 during the brawl: player 2's copy fell into its own ragdoll (20:44:13), its get-up was refused three times, and it lay there while player 1's game had him up and chasing; player 2 could neither find nor hit him. Again in the Drunken Huntsman.
        Fixed, not seen in play: once every get-up is refused, after 6 s, with its owner's NPC standing over 100 units away, the copy is put on its feet there with the game's own move, noted to discovery so its 3D dropping for a frame does not remove it, once in 30 s at most (`InterpolationSystem.cpp`, KnockDown).
        Seen in play 2026-12-16 (a spider, a bandit: up after 6.2 and 6.1 s). Build d3591f6. The rig never reproduced the refused get-ups (`live-copy-knockdown` 5 runs: the copy got up each time); it fails now and then on the jump to its owner's place after getting up (up to 802 units), on the old build too.
      Player 1 heard the low-health heartbeat afterwards; the log shows it started and stopped at each of her three downs. When and how long is still to ask.
- [ ] **Companions session, 2026-11-15 15:42-16:17** (build 6271913, both logs and the server's read).
      Vilkas without his shield in player 2's game (16:01): player 1's game ran him and sent, at 16:01:08, the unequip of his shield (a light-plugin item) its hook saw; the game then wore it again with no change a hook sees, and player 2's copy kept the unequip. Player 1 saw the shield on after he handed over his sword.
        The hook queues a change before the game makes it, and the equipment sent with it is read a frame later, so it can already show the shield back on; only the player had a periodic equipment snapshot, and a snapshot carried only weapons and torches.
        Fix written, not built: after each equipment change of an NPC the owner's game reads its gear again 1 s and 3 s later and sends a snapshot when it differs, or at once when the change was undone by the time it was sent (`Services/Generic/NpcEquipmentCheck.cpp`); a snapshot now puts on the owner's shield; a copy given new armor no longer puts back the old piece of the same slot. Rig test to make: a re-equip no hook sees.
      Eorlund walking off while player 2 traded with him (16:05): player 1's game ran him (server: until 16:07:46) and his routine went on; in single player the trade menu pauses everything.
        Owner's decision (2026-11-15): no hand-over of an NPC to the game of the player talking or trading with it, too much risk.
      A sword drawn while the other game is paused does not show: the weapon-drawn message only updates the server's record for later arrivals, so a copy draws only by replaying the owner's draw, and a paused game refuses replays (player 2's journal pause 16:05:31-16:07:19 refused them throughout); nothing corrects the copy afterwards. Player 1 confirmed: player 2 was paused, player 1 drew, player 2 never saw it.
        Fix written, not built: the server relays a player's weapon-drawn state to the others (`NotifyDrawWeapon`, which no client handled), and a game running unpaused draws or sheathes a player's copy that has shown the other state for 1.5 s (`Services/Generic/PlayerCopyWeapon.cpp`, through CharacterService's two-pass draw). Server change; same protocol.
        A draw the owner made while this game was paused is drawn a second after it runs again, whatever the copy's state says (its owner's later actions can set it to drawn with the sword left sheathed); other mismatches after 1.5 s; two tries per state; none for a copy down or dying. Build 9ab38c9 (after a review: a pause in the 2 s before the state counts, as the state follows the draw by up to 1.5 s; a forced draw that started is not played again; the flag is dropped for a copy down or with a draw queued), client and server on FUS; `live-sword-pause` and `live-equip` ok on it.
        Rig (`live-sword-pause`, a bot, one game): red on fd3f66c (the copy never drew); on fcaa5d2 the draw was asked for 1 s after the journal closed and started (sheathed to drawing), then the copy sheathed again, as a bot sends no animation data to hold it drawn. A copy arriving goes through the same two passes and stays drawn in play. Not seen in play.
        The two-game rig cannot check it on FUS 5.1.0: the second game recompiles Community Shaders' cache (1 h 48 min) and never reaches the menu.
      Jorrvaskr NPCs flickering for player 2 after player 1 walked out (16:15:54): the server handed five of them to player 2 at 16:15:59, taken over at 16:16:01 where player 1's game last had them (0 units off); the repeated refused actions seen afterwards also happen in normal ownership, so they are not the cause. Player 2's game paused at 16:16:13 (journal) until the disconnect at 16:16:45. Cause not found; player 2's description of what flickered is needed.
      Player 2's copies were fed on time in Jorrvaskr (1-30 ms stale); both games ran about 35 fps.
- [ ] **Stuck at Gerdur in Before the Storm** (2026-11-15, the players left the session there). Not fixed; what closed the conversation is not known.
      Stage 50 comes from Gerdur's line "The Jarl needs to know if there's a dragon on the loose..." (DF01D), reached by itself after "There's something you could do for me" (DF023).
      That chain starts from her forcegreet (package 9A053, after stage 42) or from the player's topic "Do you have any supplies I could take?" (DF022, while stage 50 is not done and MQ00's DragonFlag is set), each through her supplies (GiftMenu).
      Player 1's game, 09:11: forcegreet, stage 42 (her key), supplies, then DF023 at 09:11:21.147; the Dialogue Menu closed at 09:11:23.303, during that line, so DF01D never played. Player 1 asked again and chose the Whiterun topic, not the supplies one.
      The close came 2 ms after a fox copy was spawned (re-sent every 3 s); no other close of the session came near a spawn, and a Whiterun line playing during a later spawn was not cut. Player input (closing the supplies, then the dialogue) is the other explanation.
      In player 2's game Gerdur was a copy, which runs no package, so player 2's two conversations with her (09:13:28, :34) had no forcegreet line.
      09:15:52: player 2 walked out of Riverwood and the quest's Player alias script (MQ102PlayerScript) set stage 55, its skip once the quest is past stage 50 (stage 52 ended the mill scene); player 1's game took it. Stage 50 never ran, so MQ102 stage 30 was never set.
      Rig: the 09:14 autosave loads with Gerdur beside the player, stage 52, DragonFlag true, her forcegreet spent (current package GerdurSleepHome22x9). A conversation started by script crashes the plain game (`SkyrimVR.exe+0x6E5BF9`), no rig tool picks a topic, and the bot cannot start indoors, so the cut cannot be replayed on the rig.
      To go on in that save: ask Gerdur for supplies again; entering Dragonsreach also moves MQ102 on (MQ102PlayerScript sets its stage 75).
      Again 2026-11-21 on MGO (21d21bb), Riverwood: "talk to the Jarl" showed for player 2 only, when leaving the village. Player 1's game ran Gerdur and she never forcegreeted (no stage 42 this time), so stage 50 never ran.
        Every MQ102 stage crossed both ways within about 2 s (35, 40, 23, 47, then 55 from player 2's game leaving Riverwood, then 52); stages from the other game run their scripts here (`ScriptSetStage`).
        Player 1's game took stage 55 and still showed no Jarl objective, so the objective most likely comes from the player alias script itself before it sets 55, which does not cross; not read in the script.
- [!] **Naming the character at creation reconnected the game at the Helgen Keep door, and Ralof's keep scene stopped** (play 2026-11-14 15:29:42, both players in the vanilla intro). Fixed in build a82e5cd (client and server, a protocol change), not seen in play.
      The game connected as "Prisoner"; character creation renamed it, and at the next loading screen, the keep door, it reconnected (`the character is now '<the new name>', was 'Prisoner' when connecting; connecting again`).
      A reconnect hands away everything the game runs: player 2 became leader and took Ralof at 15:29:55, in the middle of his keep scene, which player 1's relayed stage 250 had started there 10 s earlier while he was still a copy.
      In player 2's game Ralof then said no scene line at all until he went down at 15:34:48; in player 1's solo replay, one game running him throughout, the same scene ran phases 3 to 16 in 45 s.
      The players hit him because he was stuck: both their blades and Flames, until he lay in bleedout (`DownedTravel: own NPC 2BF9E ... life state 7`).
      Fix: a name that changes with no save loaded since the last check (no `TESLoadGameEvent`, no trip through the main menu) is the same character renamed in play. Its look, face tints and name go to the server in place (`RequestRespawn`, two new fields), the server renames the player (`Rename: player N 'old' is now 'new'`, `NotifyPlayerName`), and the other games rebuild the copy. A save loaded still reconnects. A protocol change.
      Character creation took 7 minutes to show: it closed at 15:22:25, and the name check waits for a loading screen. Now the look and name also go the moment the race menu closes (`the race menu closed; the character's look and name '...' sent`).
      Not covered: the menu page's player list keeps the old name until the next connect. The race menu path has no rig test: the rig cannot close the menu by hand.
      Rig: `live-rename-load` (a rename by script, then a loading screen): red on 51e8473 (4 of 6 checks: it connected again), green on cd7ec0a and a82e5cd. A second review: a race menu closing after a save load not yet checked leaves the decision to the name check, and a send that fails is tried again.
      `live-load-other-character` (a save load must still connect again) could not run: every save loaded from inside the rig's game froze it, 3 of 3, connected or not (see Rig and test tools).
      In play, check: create the character together and walk into Helgen Keep: no `connecting again` line, and the other player reads the new name over the copy.
- [!] **A quest companion turned on the other player at their hits** (play 2026-11-14 15:32 to 15:34 and 15:48, Helgen Keep, Ralof). Fixed in build a82e5cd, not seen in play.
      MQ101 stage 240 calls `IgnoreFriendlyHits` on Ralof and Hadvar. Another player's hit arrives as a health message, so the game's friendly-hit rule never ran, and `FightBack` set Ralof on that player's copy at every hit, 13 times in player 2's game and twice in player 1's, hits of 0 included.
      Fix: for a hit from a party member, `FightBack` leaves alone a follower, and an NPC told to ignore friendly hits that is no enemy of this game's player, as the game's own rule does (`Combat: actor X lets player N's hit go, as the game does for a friendly hit`). The flag alone is not enough: the siege mod sets it on both sides. Party, not the PvP setting: both the players' server and the rig run with PvP on.
      Rig: `live-friendly-hit` (a friendly NPC with the flag: no fight; the flag cleared: the fight starts; a bear with the flag: the fight starts): red on 51e8473 (3 of 7), green on 52d2ce2. A fresh review caught the siege case on the first version, and the rig the PvP gate on the second.
- [!] **Helgen Keep's collapse never played in the member's game** (play 2026-11-14 15:42:41, player 2). Fixed in build cd7ec0a, not seen in play.
      The collapse is played by trigger box BACC8 in the game whose player walks in, and the trigger then switches itself off. The leader's relay sent that switch-off, and player 2's game applied it 55 ms after stage 310, before player 2 got there (`ReferenceEnable: BACC8 (base BACC7, form type 24) switched off here, as the leader's game has it`).
      Fix: a trigger box (an activator with a primitive shape) is neither sent nor applied, live or at a join, so each game's trigger fires for its own player (`ReferenceEnable: trigger X (base Y) left off|on here`). Its stage goes once per party, as before.
      Risk: a trigger whose script spawns things now spawns in each game, as "Scripted scenes run in each game" below.
      Rig: `live-trigger-stays` (the leader switches the trigger and a marker off: the marker follows, the trigger stays; the same after a rejoin): red on 51e8473 (3 of 5), green on cd7ec0a.
      In play, check: the member reaches the hallway after the host, and the collapse plays for them too (`ReferenceEnable: trigger BACC8 (base BACC7) left on here`).
- [ ] **The same session, read and left as they are** (2026-11-14). Ralof's jump across the cave at 15:50:44 was the quest's own `MoveTo` (MQ102B stage 1). The bear woke at player 1's first arrow (combat stage 730, 82 ms later) and was not held by our code.
      Small: player 2's copy of Ralof ran on the spot for up to 11 s with no reports before `QuietStop` (15:52:40), not after its 1.5 s; `JumpDiag` lines name no actor.
- [!] **An NPC's lines not heard by the other player** (10-31 14:25 and 11-01 12:38: Ulfric talking to player 1, silent for player 2; 2026-11-11 19:43: Faralda at the College bridge, silent for player 2). Cause found 2026-11-13, fix not yet seen in play.
      Cause: scene lines. In the 11-11 College tour (scene D67DC, Mirabelle and Ancano) player 2's game dropped 16 of the host's 21 lines as `which plays here too; the local line is kept`, and its own copies never said them: a copy cannot complete its owner's packages.
      Greetings and menu dialogue play: on the two-games rig (2026-11-13) player 1 talked to Faralda by hand and player 2 heard every line, confirmed by ear and by recording.
      Fix, no rig test (the tour scene is not set up on the rig): a scene line left to the local scene plays after all when no copy says a line of that scene here (within 3 s for the first line, 800 ms once that scene was silent).
      Lines: `this scene said nothing here for N ms, so the sender's line plays`, or `this scene speaks here too, so it voices the line`.
      2026-11-14, Helgen (scene AC133, Ralof): Ralof spoke twice for player 2; the copy was silent at the 800 ms check and its own scene said the line anyway. Now the scene here keeps the line whenever any copy speaks in that scene (whichever variant or moment); no play test yet.
      Rig: talk to an NPC by pointing the virtual hand at it and pressing E; a dialogue opened with the hand pointing at nothing crashes the plain game (`SkyrimVR.exe+0x6E5BF9`, also without our client).
      2026-11-11 on c57f1e6a: all of Faralda's lines the host's game spoke reached player 2's game and logged `started here`, 92 to 224 units away; player 2 heard none, and her lips did not seem to move.
      Player 2 did hear her when player 2's own game spoke her greeting, in its own dialogue menu with her.
      Rig, 2026-11-11, recording this PC's sound output: a line relayed to a copy (a temporary Lydia, and Faralda owned by a bot that leads the party) is heard, about as loud as the player's own line.
      The line's waveform was found in the recording (match 0.20 and 0.42, against about 0.1 with no line), so the relay works when nothing else happens to the copy; what silences it in play is not known.
      From the game's code: the console's `SpeakSound` and the game's dialogue mark the speaker as talking for the line's length (high process data +0x454 and +0x2F8), and our relay does not; the rig hears the line without it, so that is not shown to matter.
      Earlier cause, fixed in build v1.9.7-15-g6826e679-dirty.355ef2d:
      Cause: the game's first speak call for a voice line only starts loading its lip file, and returns with no sound. We asked once, so a line played only when its lip file was already loaded: about 1 line in 9 in both sessions.
      Fix: a line that made no sound waits for its lip file, read as the game reads it, then is asked for again, for up to 3 s. A line drops if its speaker dies or goes, or a local scene voices it. An actor past 4096 units is not asked again.
      Rig: `live-npc-line`, measured on 23ad300, gave sound id -1 and duration 0 for real lines, and a real sound of about 8 s once asked again. On 355ef2d they wait 15 to 16 ms for the lip file, then start. `live-quest-hold` ok.
      Nothing on the rig shows whether the mouth moves. In play, check: player 2 hears a conversation at normal distance, and the NPC's mouth moves. Player 2 should hear many more lines overall, as most were silent; if barks overlap, say so. `the game had not started it` in the log is a line lost.
- [ ] **A copy switched off while a game job still ran it** (2026-11-12 23:08:14, a public pair, report 20261112-220845; also 2026-10-18 on v1.9.4). Not fixed: the change below is not shown to touch it.
      2026-12-23: one path of this crash found and fixed, a copy switched off just after a save load was asked for (T-351, in "Next play session"). The Skeever and T-255 cases below had no save load; whether a door's or a travel's loading screen does the same is not known.
      The server removed a dead Skeever copy (FF0008BE) the game still held. The client's update switched it off at once (`Temporary Remote Held ... disabled and queued`), and 11 ms later a movement job of the game read it, deleted by then (`SkyrimVR.exe+0x714EB2`, MovementControllerNPC, the copy in R15 with form id 0).
      The client's update runs on the game's job threads, beside the jobs that run actors. The October fix kept such a switch-off away from the game's own temporary actors; our own copies were still switched off that way.
      Now the three places that switch off a removed copy queue it, and the main loop switches it off at the start of the next frame, on the main thread (`CopyOff: X switched off at the start of a frame, on the main thread`).
      Rig: `live-copy-removed` on a0f2f73 and 74a329c, each time 6 of 6 copies switched off on the main thread about a frame after their removal, the game alive. No red run: the race cannot be made on demand.
      But the game's switch-off is only a request: on 57331c6 every copy logged `the disable not landed yet` right after it, and lost its 3D 13 to 40 ms later. The game carries it out on its own schedule, wherever it was asked from, so moving the request moves nothing that matters.
      Since 57331c6 a copy with no 3D is not switched off at all (`CopyOff: X left as it is: it has no 3D`), the rule the October fix applies to the game's own actors, and the queue drops a copy queued twice.
      The skeever was dead, and 11 ms after the request the game had deleted it (form id 0) while 2 handles were still on it. Next: whether the game deletes a dead temporary actor at once when it is switched off, a variant of `live-copy-removed` with the bears killed first.
      If it does, a dead copy must not be switched off while held; it waits as it is until the game lets go. To see: no more `+0x714EB2` crashes in the hub.
      Rig 2026-11-29, new `live-copy-grid-edge` (two bears of the bot's at the start, one killed, the player four cells north until the start leaves the loaded cells): the server removed the three copies there, the dead bear among them, while the game held them (2 handles each).
      They were switched off on the main thread 10 ms later, in a detached cell, out of high process, about 14,000 units away, and 60 s later `Temporary Remote Deleted ...: the game let go of it`: the game did not delete the dead copy itself, and lived on. The crash's case, a copy deleted 11 ms after its switch-off, is still not made.
      TEMPORARY diagnostic (`CopyRemovalDiag`) in build v1.9.83-7-ga9747043-dirty.71278bd (client on C:\Fus_new, not seen in play): `CopyOff` lines name the copy's place (`cell X, attached, in high process, dead or dying, N units from the player`), `CopyWait: X (queued by server|discovery|leftover) found ... ms after it was queued` tells a copy the game got rid of during its wait, and `CopyPlace: X removed with its 3D; ...` a removal with its 3D still on.
      Rig on 71278bd: `live-copy-grid-edge` ok 6/6 and red on e0dcf44b-dirty.8736182 (its `CopyOff` lines have no place); `live-copy-removed` ok 6/6. No rig script reaches `CopyPlace`: the copies lose their 3D with their cell. Remove the diagnostic once a `+0x714EB2` report or a play log answers the question.
      Rig 2026-12-01 on v1.9.83-15-gaed3343f-dirty.af93685, a crash of the same kind at a later moment: a bear copy of `live-copy-removed` (FF000D4B, held with 3 handles, switched off on the main thread, no 3D) was freed 60 s later (`Temporary Remote Deleted ...: the game let go of it`), and 85 ms after that the game read it.
      The crash: `SkyrimVR.exe+0x346f9e` in `BGSEntryPointPerkEntry::CheckConditionFilters`, under `BGSEntryPoint::HandleEntryPoint`, `TESObjectREFR::FindReferenceFor3D` and `CrossHairPickData::Pick`; the freed copy in RCX, named by the crash handler's list of recent deletes.
      So a crosshair pick still found the copy through some 3D after its handle count fell to `kOwnHolds`: that count after 60 s does not prove the game is done with a copy. What 3D still pointed at it is not known. The same scripts again, on a fresh game, freed 6 bears with the game alive.
- [ ] **A null call on an AI thread updating an actor's face** (2026-11-08 21:36, player 2, Fort Greymoor, report 20261108-203703). The same crash as the eye tracking entry below, followed there.
      `SkyrimVR.exe+0x5EB6C9` under `Actor::IsMoving` / `UpdateActor3DPosition` / `ProcessLists::UpdateHighActors`, `BSFaceGenAnimationData` and `"NPCEyeBone"` in the registers; no code of ours on the stack. 3 s before, Stormcloak soldier 8C00A309 changed hands three times.
- [ ] **Crashes in character creation, connected, with no other player nearby** (2026-11-08 19:46:49 and 20:01:00, two new games at Helgen, the RaceSex Menu open for 17 s and 35 s; 20:05:00, Realm of Lorkhan, connected by the auto-connect 3 s after the menu opened, crash 8 s later). Cause unknown.
      2026-11-16: two of these crashed at SkyrimVR.exe+3E95D0, in the game's face morph and head part update (function 26406). Five crash logs from another PC (2026-11-11 to 11-15, plain SkyrimVR.exe without this mod, RaceMenu VR loaded) crash in that same function at +3E85D7, on female head parts with male or Khajiit parts in the same face: the same game code failing without this mod, so likely a face mod's doing here too; not proven.
      Three of three were connected; player 2's character creation with the mod but not connected went fine. That points at something that runs only while connected, but no such code is found yet.
      Each time a part of the player's head read a pointer from freed memory, after a race or sex change. 20:05 is the same crash as 19:46 (`FemaleHeadHighElf`).
      Not connected (20:09, server stopped), the menu stayed open 14 minutes with no crash. The same game then crashed while saving, still not connected (20:15:52): the script engine's save read a garbage pointer from its own data (`SkyrimVR.exe+0xc6dbb0` under `+0x12ac40c`, `mov r8, [rdx]`).
      All four crashes were on v1.9.8-16-geed70ddc and in brand-new games, so the build and the new game are not told apart yet. The builds before it that day had no crash of this kind, but they only loaded existing saves.
      Not reproduced on the rig: console race and sex changes, Papyrus face, tint and weight changes (over 1100 steps, connected, also connecting mid-way), on a finished and on a new character; the rig cannot drive the VR menu itself.
      All three character creation crashes are one fault: a head part's shader property (`[geometry+0x168]`) freed while the part still held it.
      Diagnostic `HeadPartWatch` (TEMPORARY): logs a head part holding a freed property, and the stack of the release that destroyed one while a part held it. Deployed v1.9.8-17-gfab767c9-dirty.52e2ab5, FUS and MGO, client and server; it runs from the main loop on the main thread, its guarded reads tell the crash handler to leave their faults alone, and an address a new property took is not reported. Rig: 37 head rebuilds in character creation, no false line.
      Seen in play once on it (22:00, the owner): a new game in Realm of Lorkhan, connected 4 s after the menu opened as at 20:05, 2 min 46 s in the menu, 29 head rebuilds, a save after; no crash and no `HeadPartWatch:` fault line.
      So it does not happen every time; what differed from the three crashes is not known (that build, a freshly started server, nobody else on it).
      `HeadPartWatch` removed 2026-11-20: never a fault line in 35 character creations across 135 client logs, and the crashes it was for were the WEAPON and SHIELD bone fault found below, fixed on 11-13; every later crash at `+0x1354C40` was on a build from before that fix.
      19:46: the menu updated the head (`MaleHeadImperial` under its `BSFaceGenNiNode`) and read its shader property's fade node as garbage (`SkyrimVR.exe+0x3e95d0`, `mov eax, [rcx+0x10C]`).
      20:01: 4 s after the race change (`Animation graph project of actor 14 changed`), the shadow scene's update wrote through a garbage pointer from the brows (`FemaleBrowsHuman06`; `SkyrimVR.exe+0x1354c40`, `mov dword ptr [rcx+0x18], 0`).
      No code of ours is on either stack. Our only code touching a head's shader property tints other players' copies, and there was none; the VR body code writes only to copies' skeletons. The menu paused the game as it does without the mod.
      To tell: character creation on the same PC without connecting (the server stopped until it is done; the game retries and joins within a minute of it starting again). A crash there too is not the mod's; none there makes it ours.
      2026-11-13, FUS 5.1.0 (CSX 3.19.2-VR, Engine Fixes 7.9.0, address library 0.275.0), build 57331c6: player 1 crashed in character creation at Helgen, connected, at `+0x1354C40` again (19:08:02), on the player's own `clothes_underwear` mesh this time, not a head part.
      Player 2 crashed a minute later in the same lighting code (`+0x1355720`, his body mesh), 9 minutes into play and NOT connected. Neither session had a 3D change of ours (`RecentModelChanges: this client changed no actor's 3D`).
      Read from the game code: the shadow pass takes the mesh's shader property (geometry +0x168), passes its light data (`BSShaderProperty::lightData`, +0x70) on, and writes through it. It held two floats, not a pointer.
      The calls are inside address-library id 100997 (0x1354D20), the function Community Shaders' Light Limit Fix patches (`LightLimitFix.h:164`, see KNOWN_ISSUES on the combined library). The hub has it on two more machines (10-18, 10-20).
      The full dump of the 19:08 crash says otherwise: the shader property was overwritten from +0x48 to +0x77 with twelve floats, a clean 90-degree axis-swap rotation and the position (-0.23, -3.14, 7.16).
      +0x48 to +0x77 is where a node keeps its local rotation and position, so something wrote a bone's local transform through a pointer to memory that is now this shader property: a write to a freed bone.
      The dump shows no plugin hook on the crashing call path, and the shader mod moves no bones. So the lead is now whatever drives the player's own skeleton each frame and keeps bone pointers across a rebuild of it (VRIK, HIGGS, PLANCK; FBT is new in 5.1.0 but 11-08 predates it); character creation rebuilds that skeleton at every race change.
      Ours: `WriteLocal` in VRBodySync writes bone transforms only on other players' copies and checks the node's vtable first; player 2 had no copies (not connected). Not proven for any mod.
      Cause found on the rig, 2026-11-13: opening the character creation menu (or changing race) rebuilds the player's skeleton, but the player's animation graph 0 keeps two entries of its bone table (`WEAPON`, entry 43, and `SHIELD`, entry 42) on the old, freed nodes.
      Each frame the animation's pose-to-node loop (SkyrimVR.exe+0xB3C260, the rotation through +0x1E0510) writes those bones' pose into the freed memory; whatever takes that memory next is corrupted. The crash's twelve floats are `WEAPON`'s pose: (-0.225, -3.141, 7.159).
      Shown by: freed named nodes held 1.5 s (the player's 120 s) with their transforms compared (`NodeQuarantine: freed node 'WEAPON' ... was written`); a hardware write watch on the held `SHIELD` caught three writes from +0x1E05DF under +0xB3C383, on the main thread.
      Not a plugin hook and not our code: the bone table is the game's own (`BShkbAnimationGraph::boneNodes`, +0x160); our graph code only reads and writes behaviour variables. Why the game does not rebind those two entries is not known (a mod moving the weapon nodes would fit).
      Fix in build v1.9.81-6-gd6c5b2c6-dirty.a24c019: at the start of every frame the player's graphs, and every tenth frame the loaded actors' graphs, are checked; an entry on a held freed node is moved to the node of the same name in the graph's 3D, or emptied when there is none (the pose loop skips an empty one).
      It relies on the hold: freed named nodes keep their memory for a moment, so nothing is corrupted before the repair (`GraphRebind: actor 14's animation graph 0 entry 43 ('WEAPON') pointed at a freed node; moved to ...`).
      Rig on a24c019: the menu's first opening left both entries stale, both were moved within 70 ms, and nothing reached a freed node for the rest of the run (a second opening, race and sex changes, two loads). Not seen in play.
      To see: a character created in VR without a crash, and `GraphRebind:` lines in players' logs; a `NodeQuarantine: ... was written` line after a repair would mean another writer.
      Since b81ae54 the hold, the repair and the write watch live in `BoneHold.cpp`, to stay; the temporary eye bone check (`EyeBoneWatch.cpp`) only looks at the nodes its destructor hook destroys. Rig on b81ae54: both entries moved 34 ms after the menu opened, nothing written after.
- [ ] **An NPC announced again every 4 to 5 s when the game it is handed to declines it** (2026-11-08 14:46:09 to :25, rabbits 107D04 and 107D15; 12:04 to 12:06, Stormcloak Archer 8C00A316, 18 times). Not fixed.
      The owner's player walked out of range, so the server handed the NPC to player 2. Player 2's game declined (`Hand-off of ... declined: a copy of ours stands in`), the server removed the character, and the owner's game, which still had it loaded, announced it again (`is gone from the server while ... stands here; announced again`).
      Each round, player 2's copy is deleted and made again. Which side should break the loop is open. The leader's claim fix below does not touch this loop.
- [ ] **A crash in the game's update of a Sparks beam, on a cow the leader's game had just taken over** (2026-11-14 01:46:49, a public machine on v1.9.81, Falkreath, `SkyrimVR.exe+0x28DEC3`). Cause unknown, not reproduced.
      The leader's game claimed three cows it showed as copies of the other player's (01:46:35 to :40); 9 to 14 s later the other player's Thalmor Justiciar cast Sparks at them, replayed here.
      The crash read the child list of a cow's head bone ("Scull") while the bone was intact but its child list had lost its storage, on a game worker thread running the beam's update; Locational Damage was looking a bone up by name.
      Our crash block: none of our deletions in a register; our last changes to that cow were the forced weapon toggles at its spawn, 54 and 55 s before, and no 3D rebuilt.
      Rig on 10f31ee: `live-crash-cow-sparks` (three cows taken over, 45 replayed Sparks casts, with Locational Damage loaded) did not crash; the beams hit and killed the cows.
      To see: the game's crash dump of that crash (not sent with the report), or the same address in another report.
- [ ] **A dead horse that could still be ridden** (2026-11-08 14:22, the host's game). Cause unknown.
      The host killed horse 798EB at 14:20:58 (`BodyStand: dead 798EB had 289 health; taken` at its death). Its prompt then read "Steal", and at 14:22:08 the host's game reported riding it (`Mount: copy FF001386 of rider 12 told to ride copy 798EB` in player 2's log).
      It read "Search" after player 2 touched it; no log line says what changed. Build 1a16be1 adds the TEMPORARY `Mount: X starts to ride Y, whose life state here is ...`, logged when a ride starts on a horse that is not plainly alive.
- [ ] **A crash in the game's AI four seconds into a big battle** (play, 2026-11-04 21:25, the leader's game, 472df4d, confirmed by the player). `+0x743dc2`, a copy past a page end in an array erase.
      The chain is an AI job, then ActorKnowledge `0x7434f0` (SE 41632), erasing from its own list at `+0x28` through an iterator. That iterator pointed 4 MB from the list's current start, so the list had been reallocated while it was walked. Our detection hook (`0x743170`) is a different function, not on the stack, and changes no list.
      A second earlier, 63 soldiers had been switched on together, stacked on two spots, all entering combat. Our code had only claimed them, reported their equipment and relayed their dialogue. The second writer is not in the dumps.
      Read as the engine under load. A second sighting with the soldiers spread out and started in groups would call for a closer look.
- [ ] **A body that comes back into a game stands up until our net lays it down** (play, 2026-11-02 18:24 to 18:35 on d91bd5b, 50 to 100 soldiers, two players: "soldiers standing back up" at the end). Build 8543729, no test, not seen in play.
      18 of the 20 bodies that really stood (pelvis 57 or more; the first low readings of 50 to 56 are probably bodies on a slope) were already dead when a `CharacterSpawnRequest` brought them back, with `Disabled actor is being re-enabled`. The spawn's last step acts only when the reference's state differs from the owner's, so a body dead in both plays nothing, and its new 3D stands. `BodyStand:` caught them 5 to 55 s later: it needs two looks 2 s apart, and at most 24 bodies a pass.
      The owner saw them at the end of the last battle, Imperials only, and the logs agree: from 18:34 every body that stood through a spawn was an Imperial (host 7 back, player 2 6 stood, no Stormcloak). Why that side's bodies left the range is not read. `BodyStand: ... had 1 health; taken` (about 270 at player 2) is the copy's health floor, not the cause.
      The change: that step lays such a body down at once, logging `came back as a body`. It needs a red run: kill a soldier, take the other player out of range and back.
      Open: what disables these bodies (`Actor removed`, then a disabled reference at the next spawn). FE00E8F3 and FE00E8FB stood at the host with no spawn, on their owner's game, and three tries did not move them.
- [ ] **PLANCK crashes at the main menu since v1.9.8, for players on a Quest 3 or 3S through Steam Link** (hub `planck-right-hand-at-load`; two machines, 11-05 and 11-06).
      `activeragdoll.dll+0x24D04` reads through a null pointer next to the player's `RightWandNode`, called from HIGGS's hook of the player's update in the AI job, 0.3 to 1 s after the main menu's scene loads (the "VR Playroom", player "Prisoner").
      Same PCs and headsets on v1.9.7: 7 of 8 and 4 of 5 starts got into the game; on v1.9.8, 2 of 12 and 3 of 15. A Quest 3 through Steam Link on v1.9.6 and v1.9.7 never hit it (26 starts).
      Not found in v1.9.7..v1.9.8: nothing new touches hands, HIGGS or PLANCK at the main menu, and the client logs the same lines in the same order on both. The moved `Main::Update` hook (CBPC fix) is the only change there that runs every frame; HIGGS does not hook that call.
      Both crashing machines run PLANCK 0.8.2: the crashing read sits at +0x24D04 only in 0.8.2 (0.8.1 has it at +0x24C04, the Lifetime-and-Collision fix DLL at +0x25224).
      The read is the same in all three: the first-person right hand from the player's node table, unchecked.
      Machines seen on 0.8.1 or the fix DLL never crashed there. Both crashing machines start straight into the VR Playroom: a start-up console command, no Main Menu.
      Rig, v1.9.8-4 with PLANCK 0.8.2, started into that room the same way (`headless.ps1 up -NoConnect -MainMenuCommand 'cow VRPlayroom 29 -5'`): "Prisoner" spawned, no fault.
      So the missing piece is Steam Link with a Quest 3 or 3S; the rig's controllers are virtual and there from the start.
      Next: a Steam Link start on a Quest, straight into the playroom with PLANCK 0.8.2, on v1.9.8 and then on v1.9.7.
- [ ] **A crash moving a dead follower's items to the dead-body cleanup coffin** (the owner's game, 11-07 19:53 and 11-08 12:14, each at the second siege battle).
      Both times Lydia died, and 9 to 12 s later `ReferenceEnable: A2C94 ... switched off here, as the leader's game has it`: a plugin in the leader's game switched her off with `urSovngarde_SwitchActor`, which is meant for placed actors.
      The party-hour jump then made the game's cleanup script empty the switched-off body into its coffin (reference 172B6, base F6891), and the game crashed on a freed extra-data list in the coffin's entry.
      Rig, the owner's 11-07 19:32 autosave (2026-11-08): kill Lydia, `Disable`, `RemoveAllItems` into 172B6 crashes with the play stack, with this client loaded and with the plain game; the same move without `Disable` works.
      So the crash is the game's own; the switch-off of a dead follower sets it up. A body without duplicate items was not tried: she holds 13 Sentinel cloaks and 6 Sentinel boots, how they came is not known.
      An earlier rig A/B passed F6891, the base, as the destination, which deletes the items instead of moving them; its "no crash" says nothing. With this client connected 5 kinds of item were back on her after it.
      The siege's call was its "set the fort's own people aside" step: its follower test is the game's teammate flag, which the game clears at death. The siege now skips the dead (deployed 2026-11-08 12:55, not seen in play).
      Guard here too (uncommitted, built v1.9.8-11-g4f4002ca-dirty.03a7b50, FUS and MGO): a leader's switch-off leaves on a dead actor whose reference a master file holds, logging `ReferenceEnable: dead X (base Y) left on here`; the leader's game does not send it either (`not switched off for the party`). A plugin's own placed or spawned dead still go, as the siege needs.
      Rig `live-dead-switch`: RED on the build before (Lydia switched off), GREEN on 03a7b50 (left on); her body then emptied into the coffin without a crash. Not seen in play.
      To see: no crash at a second battle after a follower died; no `ReferenceEnable: ... switched off` line for a follower.
- [ ] **A crash when a revived soldier's copy equips arrows** (player 2's game, 2026-11-08 14:29:45, first battle at Sungard, a Stormcloak reinforcement wave; both on 03a7b50).
      The copy FE09F8A8 came back as a body in that game and had its items set to its owner's; 70 ms later its owner revived it, and 3 s later its arrow equip crashed the game.
      The crash is in Enchantment Art Extender VR's equip handler (1.0.2.1, also in the owner's profile): on every equip of a living actor it reads the right hand's entry in the actor's AI process (+0x260) and that entry's extra data, and that extra data was freed.
      How that hand came to name freed extra data is not known. The copy had been switched on 106 ms before its items were set, and it was dead then; the arrows' extra data held 40 against a count of 26.
      Rig, the owner's 11-07 19:32 autosave, three ways (`live-dead-copy-hands`): Lydia dead in this game, made the bot's copy, her items set to the bot's (none; a worn bow and arrows; the same right after she was switched on), revived, then an arrow equip.
      Each time the game kept her hands right: it emptied them as her items went, filled them from the items set, and no hand named extra data her items did not hold. No crash, on 03a7b50 either.
      So the cause is open, and what is built is a guard at the place of the crash, not a fix of a reproduced fault.
      Guard (in v1.9.81): a hand whose extra data is not its own item's (freed, or since given to another item) is checked around each removal this client makes, before a revival, and before each equip or hand item from a copy's owner.
      Rig: `live-dead-copy-hands` passes (game alive, no `HandWatch:` line); it is a path check, not RED/GREEN, as the fault did not come.
      In play the guard crashed the game itself (2026-11-11, a public pair, SkyrimVR.exe+0x6896F7 twice in 4 minutes): Aela held a torch, passed to the other player at a join, her items were set to its items, and the guard let go of her left hand 16 and 45 ms before each crash.
      Letting go meant leaving the hand holding its item with no extra data list, and the game reads the list of a hand that holds a light with no null check. Across all reports, 26 let-gos of a right hand (weapons) crashed nothing; the only 2 of a left hand, both this torch, crashed.
      Change (uncommitted, v1.9.81-3-g546b5f93-dirty.75fadbc, client and server on FUS and MGO, client only in effect, same protocol): the hand is emptied, as an unequip leaves it.
      A player copy's hand emptied so is taken out of what this side put in its hands, and put there again at the next hand items from its owner while the owner still holds it; an item already in that hand is not equipped again.
      The guard logs `HandWatch: X (dead: ...) pointed its <hand> (item) at extra data ...; the hand is emptied`.
      Rig, with a temporary build that made the guard act on a copy's torch hand at an equip from its owner: RED with the old let-go (crash 1 ms after, at +0x1F0EEB, another game read of that list); GREEN with the emptied hand (game alive, the next equip went through).
      `live-torch-hand` (Lydia holding a torch at night becomes the bot's copy, her torch taken): in three runs the game emptied her hand itself; in one, on 75fadbc, it did not and the guard emptied it, the play fault, and the game lived on.
      `live-equip` and `live-equip-twice` pass on 75fadbc. The re-equip of an emptied player copy's hand has not run on the rig. How such a hand comes to name extra data its item no longer holds is still not known. Not seen in play.
      To see: no crash when NPCs holding torches pass to another player, at a join or as the party leader comes near. A `HandWatch:` line now says the hand was emptied; read which step logged it.
- [ ] **The siege's battle page keeps the battle going** (`urSS_Battle`, the siege plugin's page with the soldiers left and End battle as a 3 s hold).
      Opened unpaused by its plugin it took no laser clicks on the two-game rig (11-04); it opens pausing, as the setup page does, which takes them.
      Now on the unpaused menu list (VR only, connected only): the pause is cleared as it opens, and while it is open the player's controls and melee swings are held. Alone, it pauses.
      Build v1.9.8-8-g65b14ee7-dirty.da89bed (client, FUS and MGO), TPTests 114 pass; the siege session tests it on the two-game rig. Not yet seen in play.
      To see: in a battle with the page open, the fight goes on, the laser clicks the page, and a swing while pointing does not hit. In the log: `Menu opened while connected: urSS_Battle (runs unpaused)`.
- [ ] **An essential NPC copy stays down after its owner's NPC got up** (Lydia, player 2's game, 11-06 18:00-18:15).
      In the owner's game the battle kept dropping her into bleedout at -30 health. That health was copied onto her copy, and player 2's game put the copy into its own bleedout (life state 8, get-up queued, knock state 5).
      Copies run no AI, so the copy never gets up by itself. When the owner's Lydia got up, `bleedOutStop` was refused on the copy as an action and as a graph event. She lay or slid from 18:03.
      From 18:11 the copy counted as dead or dying, so `moveStart` and `TurnRight` were refused too and she stood still. Not fixed. The fallback (`IdleForceDefaultState`) runs for player copies only.
      Direction: an essential copy should not enter the game's own bleedout from a copied health, or should be taken out of it when its owner's life state is alive. `Tools/VR/bleedout-slide.py` holds an essential NPC in bleedout, a start for a red test.
- [ ] **A siege side does not show on player 2's copy in the leader's game** (11-06 17:51 and 17:56). The copy took its owner's factions 2 and 5 s before the leader's check (20 factions, the side one in them by the 19 and 20 counts), yet `IsInFaction` read no side.
      Rig, two real games on v1.9.8-4-g2200fbc6 (`two-games-switch.py sides`, 11-06 21:12): the second player joined, left and joined `urSS_SideImperial`, and the copy followed each time within 3 to 4 s at rank 0, -2, 0.
      So the faction travels; the play warnings stay unexplained. If they come back, log the copy's rank for each side at the leader's check.
- [ ] **A crash in the game's own AI job in big siege battles** (`SkyrimVR.exe+0x743D74`, a job thread, `Job_Non_render_safe_AI` through ActorKnowledge; 11-05 18:27 and 11-06 21:16, the leader's game).
      A function that removes entries from a list of shared pointers was given a garbage index (0xFB69C82C), as when the list changes under it. No frame of ours on the stack.
      The 11-06 one came in the rig, two games on one PC at 2 fps (frames of 469 ms on average). Not known whether our copies play a part; a full dump from a crash in real play would show whose list it was.
- [ ] **Findings from reading the game's code** (2026-10-31, checked against the game's instructions and public layouts). None of this ran on a real game, so every effect on play is inferred.
      Check each against our code before acting: two claims did not hold when that was done.
      - Fixed, not yet seen in play (T-109, 2026-12-10): on VR, `BSAnimationGraphManager` has `lock` at 0x98 and the active graph at 0xA8 (the game locks +0x98 at 0x1405020d0 and reads +0xA8 at 0x140b1d8b0); the client used the AE offsets 0xA0 and 0xB0 and now uses VR's.
        Rig: `live-walk` 7 of 7 and `live-copy` 22 of 22; `BehaviorVar::Patch` lines now say `manager index 0` where the build before said `manager index 3794558720`. To see in play: copies' legs and animation as before.
      - Fixed, not yet seen in play (T-343): `HookActorProcess` (id 37356) sat on a small alarm check on VR (0x1406226a0), never saw an actor and skipped nothing, so copies ran their own AI.
        It now sits on the actor's AI update, VR 0x1405dee70 (SE 36356): packages, what the actor notices, the fights it starts. The movement, the animation and the character controller run elsewhere and go on.
        Build v1.9.83-73-g81605463-dirty.1b59a1f, on FUS and MGO. Rig: `live-copy-own-ai` (a bear copy left near the player starts no fight) red twice on the build before, green on the fix.
        Unchanged on the rig against the build before: copies, NPCs, walking, knockdowns, weapon swaps, drawn spells, follower copies, fight hand-overs, stand-in takeover, AI-walk takeover, theft, crime, mounts.
        Not shown by the rig: the scene-sync tests and three takeover tests are invalid on both builds (their NPC is not where the script expects it), so quest scenes with a copy in them are untested.
        Risks to watch in play: a quest scene whose NPC is the other game's copy (Helgen), an NPC that stays remote by mistake now freezes, a taken-over NPC starts from its last package.
        Seen in play 2026-11-08 at Fort Greymoor: Stormcloak copies went red on the compass, kept combat music on and flickered for about a minute. That is the case the fix is for.
      - One check only: `ApplyAnimationVariables` (id 39004) reads a third argument in r8b, and the live `ForceAction` path passes none, so a copy may get the wrong variables after a forced action.
      - Confirmed, small: `InterruptCast` (SE 33630) is called without its bool, so a copy's magicka refund depends on a leftover register.
      - Suspect: `CalculateRealDamage` applies the multiplier the game skips for a fall, so the health change sent for fall damage is too high. A hit by a player never takes that path.
      - Suspect: `fYAngle` at launch data +0x50 is a pointer in a public layout, and we send its low half as an angle (`Projectile.cpp`, `CombatService.cpp`). It is on every arrow and spell replay.
      - Suspect, not read: `UnEquipShout` (a shout may stay on a copy), subtitles (text may be a `BSString`, so garbage or a crash), `StatsMenu` +0xC0 (skills menu unpaused), `AddSkillExperience`'s arguments, `MoveTo`'s handle.
      - Wrong, no effect today: `MenuControls` flags sit at +0x8B on VR; override 21600 is the `PlaySound` console handler; `DropObject` (id 40454) is PlayerCharacter's, which would corrupt memory on a copy,
        but the server never forwards a drop, so nothing reaches it.
      - Checked and right: `UI+0x1C9` and the cull's `+0x50`, as the map fix reads them. A replayed cast's slot reads only the six arguments we pass.
- [!] **Every address the client uses comes from its own table** (2026-11-11). Not in a release, not seen in play.
      104 ids the client uses on VR were answered only by the player's VR Address Library; releases older than 0.158 lack some of them (0.100 lacks 15, among them `Actor::DamageHealth`, `Actor::AddDeathItems` and the Havok contact listeners). They are now in `VRAddressOverrides.h`, copied from 0.275.0; no release from 0.100 on maps any of them elsewhere.
      The client also logs `VR Address Library <version>: <n> ids` at start and `SKSE plugins (<n>): <file> <version>, ...` at the first update, with the version Crash Logger shows, so a report without a Crash Logger log still names DynDOLOD's DLL version.
      The release workflow now refuses a tag not newer than every earlier one and runs the 14 bot pairs before it packages; neither has run on GitHub yet.
      Sleep/Wait no longer compares two addresses against its own constants, which could not fail once both were in the table; its byte and call checks stay.
      Rig: `live-clash` 11 of 11 on 75f7550 (sparks and contact listeners now from the table); build 3aef7f0 started, loaded and connected, both new lines as expected, Sleep/Wait hooks installed, no `did not resolve` line; deployed to FUS and MGO, client and server. To see: the next tag's workflow run, and no `did not resolve` line in players' logs.
      Why it matters (2026-11-12, one public machine on v1.9.81): `Address id 60493 did not resolve` in every session, and two crashes at `+1E05DB` (the weapon body left in physics). Two more crashes were in Havok with that line in the log (`+B3C2F1` with the same bhkWorldM and ahkpWorld registers, `+1114DA2` a second after a weapon body was placed), most likely the same.
- [!] **A crash as a jail sentence moves the player out, with another player's copy in the cell** (2026-11-08 23:17, a public v1.9.8 pair, Riften Jail, report 20261108-221734). Guarded, not seen in play.
      Player B accepted serving the sentence; 0.27 s later the game applied an effect (`PeakValueModifierEffect`) to player A's copy, and the effect's condition asked whether the player is in region C5853 (Skyrim.esm, edited by Azurite Weathers III).
      Player B had no cell at that moment, and `TESObjectCELL::GetRegionList` read a null cell (`SkyrimVR.exe+0x276DB9`, under `IsPlayerInRegion` and our pass-through `HookApplyActorEffect`).
      Guard: a copy's effect is not applied while the local player has no cell (`ApplyEffect: an effect on copy X not applied while this player has no cell`); a copy's values come from its owner.
      Which mod gave player A that effect is not known. Not tried on the rig: it cannot make that effect.
- [!] **Soldiers revived before a player joins are killed by that player's save** (siege at Fort Sungard, 2026-11-08 12:04). Fixed in 870f1af0, built and deployed v1.9.8-16-geed70ddc (FUS and MGO, client and server), not seen in play.
      The host's game revived the fort's soldiers at 12:03:26 (`Death sync: local actor 526EB is now alive, telling the server`). Player 2 joined at 12:04:02 with them dead in its save:
      `DeathWins: 526F2 (server id 1A) is dead here but alive in its owner's game`, and the host's game took `player 2's blow of 100000` (`health broadcast killed actor 526F2`). Player 2 saw them all dead and stripped as it spawned.
      Fix (a protocol change, `6b296bbe`: every player and the server need this build): the owner's revive report marks the character on the server, a death clears the mark, and an announcement from a game that saw the revive carries it.
      A game joining later follows the owner's life for a marked character instead of keeping its save's body (`Death sync: X is dead here, but its owner's game revived it since its last death; it follows its owner`).
      `s_lifeFollowsOwner` keeps only the leader's switch-on case. A kill player 2 made where the owner did not see it, after the owner's revive, is lost: the body stands up again, as at the owner.
      Rig: `live-dead-revived-joins` RED on the build before (body kept dead, killing blow sent), ok after; `live-dead-stays-dead` ok after. TPTests 114 pass (a round trip of the mark).
      To see: soldiers alive at the host stay alive for a player who joins mid-siege.
      Follow-up in the tree, not built: a copy still waiting for its 3D now takes the mark from newer server state as it takes the death state, and every copy keeps the mark from its spawn or assignment, so announcing it again from that game keeps the mark (`CharacterService.cpp`, client only).
- [!] **An NPC far from both players handed back and forth between their games** (2026-11-08 21:30 to 21:37, Stormcloak Soldier 8C00A309, about 10000 units from both, a new server id every 8 to 11 s). Fixed in build v1.9.8-16-geed70ddc-dirty.2e9c8bb, not seen in play.
      The leader's game claimed every copy it received, at any distance (`Sending ownership claim for actor 8A00A309`). Its discovery dropped the soldier as it left the leader's loaded area, the server found no taker, and player 2's game, which still had it loaded, announced it again.
      Now the leader's game claims a copy within 6000 units of its own player, a player's own follower at any distance, and any copy inside the player's interior cell, as before. A copy farther away stays with its owner and is claimed once it comes that near (`...; it came within 6000 units of this player`).
      Rig: `live-leader-claim-near` ok; on 1fcdc77 the copy was claimed at 7500 units (its far check failed; the run reads INVALID because the bot then owned no NPC to move).
      Regression run on 2e9c8bb: `live-npc`, `live-levelled`, `live-levelled-copy-rebuild`, `live-follower-stays-in` ok; `live-copy-through-door` ok on a fresh game (INVALID after other scripts had left Ralof the game's); `live-takeover-walk` INVALID twice, no baseline on this PC.
      The server no longer hands the leader an NPC because its discovery announced it: only the leader's own claim does, so the distance above holds for every way.
- [!] **A crash in the game's eye tracking on a freed eye bone** (2026-11-08 21:36:54, player 2, Fort Greymoor, Irileth; 2026-11-12 19:49 to 22:15, five times on one public machine, each on a follower copy of Jenassa; the hub links two more machines, one on a Whiterun guard that was no copy). Cause unknown, diagnostic deployed.
      The game's per-actor job (0x7084b0, 0x7032f0, 0x5eb3c0) looks up `NPCEyeBone` by name in the actor's 3D, takes a reference, and crashes giving it back: the bone was freed already while still a child in the skeleton. `+5EB6C6`, `null call from +5EB6C9` and the jump to heap memory are this one call.
      The five Jenassa copies were made 3 s to 2 min before each crash (`Follower: E1BA9 ... is player N's; copy ... shows her`).
      `RecentModelChanges` ran on them for the first time: this client's last changes to the copy's 3D were 1 s to 2 min before, so no one change of ours lines up.
      Build v1.9.81-4-g003ad8cb-dirty.74a329c adds the TEMPORARY `EyeBoneWatch`: the plain NiNode destructor is hooked, and an eye bone destroyed while a live parent still lists it is logged with the stack of that release (`EyeBoneWatch: eye bone ... freed while its parent ...`) and listed again in the crash block.
      Rig (`live-eye-bone-watch`): installed on the first loaded actor (`.?AVNiNode@@`, SkyrimVR.exe+0x17EEC08), silent through four trips that unloaded 140 actors, 60 fps. It has never caught a real case.
      Since 57331c6 it notes any plain node freed while a live parent lists it, not only the eye bone: a head bone released once too many frees the eye bone with it, as its child, and only the head bone's release shows the culprit.
      Its line is now `EyeBoneWatch: node X ('<name>') freed while its parent ...`; the first 20 are logged in full, then one in a hundred. Rig on 57331c6: silent through four trips that unloaded 142 actors, 60 fps.
      To see: an `EyeBoneWatch: node` line in any log; its stack names what freed the node.
      2026-11-20: no such crash in the hub's reports since 11-13 (17 reports after it), but all eight came from the release v1.9.81, which has neither the watch nor BoneHold, and no machine that crashed ever ran the watch. Kept until the next release has run a while with it.
      2026-11-26 on the owner's PC (v1.9.82-1-gcd8daec9-dirty.f33599c): the crash came 4.4 s after `GraphRebind` emptied 20 entries of a copy's graph (Irileth) that pointed at freed nodes, so those nodes had been freed longer than the 1.5 s hold.
      The object it called had no class table at all (RAX 0); a node still held has the hold's own, so that eye bone's memory had been given back already.
      Build v1.9.83-3-g3ebba8f5-dirty.b5da9cf (client on C:\Fus_new, not seen in play): TEMPORARY, freed named nodes are held 10 s instead of 1.5 s (`kHoldFor` in `BoneHold.cpp`).
      A call into a held node lands on its class table instead of crashing and names the caller and the delay: `NodeQuarantine: freed node '<name>' (...) was called through its class table N ms after its free, from <where>`.
      Also TEMPORARY: `GraphRebind: actor X's animation graph N is bound to root ...; its 3D now is ...`, once per graph found on freed nodes, says whether the actor's 3D was replaced or the graph's root lost the skeleton.
      Rig on b5da9cf: `live-eye-bone-watch`, `live-copy-weapon-swap` and `live-race-rebuild` ok, nothing reached a held node; a trip held 6554 of the 8192 nodes at once; at a race change the player's graph 0 was bound to its own 3D (`... the same node`), only its `WEAPON` and `SHIELD` entries stale.
      To see: a `NodeQuarantine: freed node 'NPCEyeBone' ... was called through its class table` line names what releases the eye bone late; a `GraphRebind: ... is bound to root` line for a copy says whether its 3D was replaced.
      2026-12-29, a report on v1.9.84 (Irileth, Dragonsreach, `+0x1E05DB`): the graph was bound to her own 3D (`... the same node`), so nothing replaced her 3D; her bone tree (`BSFlattenedBoneTree`, the node that keeps most bones in one array) was gone from it, and the pose loop wrote on through it.
      The hold knew only plain nodes, so the tree's memory went back at once. Rig, the tree detached on purpose: the same lines, then the same crash 25 s later.
      Change in build v1.9.84-12-g00766d17-dirty.23fdde6 (client only, installed nowhere, not seen in play): a freed bone tree is held with its bone array, and the animation's entries on it are emptied. A guard, not a fix: what takes the tree out is not known.
      Rig on the same code plus the forced cut: no crash after the tree was detached or released once too often, and the NPC whole after her cell was loaded anew; `live-eye-bone-watch` and `live-race-rebuild` ok.
      Its limit: the NPC stands frozen until the game loads her anew, and a short trip away does not always do that. `QueueNiNodeUpdate` on her makes it worse: her head goes.
      Only the player and the actors on the high process list are taken off a freed tree; for any other actor its bones go back after 10 s, written to or not.
      To see: `GraphRebind: actor X lost its bone tree ...; it was freed on thread N by <stack>` (TEMPORARY stack) names what took the tree out; an `EyeBoneWatch: node ... ('NPC Root [Root]') freed while its parent` line says it was released once too often.
      While the 10 s hold lasts it hides this crash, so the owner decides whether a release carries it. Once answered: `kHoldFor` back to 1.5 s and `DescribeGraphRoot` removed.
- [!] **An NPC revived at its owner stays a body in the other game** (rig, two real games, 2026-11-01). Build v1.9.7-16-g2fb3bc58-dirty.84d6682, its last part never run, not seen in play.
      A script called Resurrect on an Imperial Soldier in its owner's game only. On 355ef2d it stayed dead in the other game, 0 of 3 rounds alive, health -99902, the owner's killing blow: `Reset()` unloaded the copy, and it was announced again with the server's stale health.
      On VR `Respawn` no longer calls `Reset()`. On 11f01df, 5 of 10 rounds then held, with equal health and about 1 unit apart. In the others the copy is dead again 50 to 100 ms after the revive, health full, with no call to KillImpl. Why is not known. A Papyrus Resurrect from our code did no better, 5 of 10 as well.
      84d6682 repeats the revive each second, 5 times at most, until it lasts: `Death sync: remote actor ... fell dead again after its revival`. Rig on d91bd5b, 2026-11-02: 10 of 10 rounds alive in both, health equal, under 5 units apart, one repeat in 8 of them. Why the first fails is still not known.
      `ReviveActor` on a body switched off does not take: dead and off, revived, then switched on stayed dead in both games, 5 of 5. Switched on first, then revived: alive in both, 5 of 5, under 10 units.
      Build v1.9.7-19-g9d1c6bfb-dirty.8543729, a protocol change, rig only, not seen in play. `ReviveActor` on a body switched off, or without its 3D, now waits until it has both. Every copy's revival is watched from `Respawn`, and the watch ends when the owner says the copy is dead.
      A copy its owner revives while it waits for its 3D now comes up alive, where it stayed a body before. That timing did not occur on the rig, so this has no test.
      `two-games-switch reuse` (dead and off, revived, switched on): 0 of 5 on d91bd5b, 5 of 5 on 6f71647, 4 of 5 on 8543729. The miss was a real death: the soldier came back alive in both games, took three blows 4 s later and died in both, and the check read it 6 s after the revive.
      New calls for plugins: `urSovngarde_IsOwnedHere`, and `urSovngarde_FindPartyMemberWithoutPlugin`, which asks the server whether every party member has a plugin. Two real games: first answer -1, then 0 for a file everyone has and 1 with a name for one nobody has, either case of file name.
      Build v1.9.7-20-g46bcb065-dirty.d629d90, not a protocol change: `urSovngarde_ShowCard` shows the death screen's card in the calling game, and a title too long for the card is written smaller. Rig, in a game not connected: both cards logged as shown, one with no subtitle, and a call with no title refused. Unit test for the title, red not run; a drawn picture of a long title looked right. Not seen in a headset.
      Play 2026-11-03 20:24, a battle started right after one ended within a second: the member's game sent the leader 19 killing blows of 100000 in 200 ms. Its copies had stayed bodies, as the revive and the switch off came 30 ms apart, so `DeathWins` kept them dead against their owner.
      A member's game also announced the leader's freshly switched-on soldiers before the leader's did, all 63 in three battles, so they stood where the member's game had them.
      Fix, client only: an actor the leader's game switched on here, or whose owner revived its copy, follows its owner's life (`s_lifeFollowsOwner`, not DeathWins). And a member's game waits up to 5 s after the leader's switch on before it announces that actor. A body here whose life follows its owner's is never announced from here.
      Rig, `two-games-switch.py quickoff` (killed, revived and off at once, then on): red 0 of 3 on 572b143 with a killing blow each round, green 3 of 3 on 4bef572. `claimfirst`: the member first 0 of 8 even on 572b143, so the rig does not reproduce that race (one PC); on 4bef572 the member waited for the leader 8 times. Not seen in play.
      A fresh review then found a gap: the life mark was set only when the switch took here, not for an actor already on or still loading. It is now set as the leader's switch arrives. Also from the review: the mark needs a real revival of a placed reference, and both lists are cleared on disconnect.
      Build v1.9.7-22-g05512d93-dirty.472df4d with those fixes, client only, no protocol change, on FUS and MGO: `quickoff` 3 of 3, `claimfirst` the member waited for the leader 8 of 8 times, none through a member. Not seen in play.
      The race of (b) does show on the rig in a real siege battle: on 572b143 at 22:00, the second player at the attackers' camp ran 23 of the leader's fresh soldiers for 10 s or more. The leader's battle logged `16 left where another game runs them`; those soldiers ignored its march orders, and the gate never fell. That battle, run again on the fix, is (b)'s green check.
      Which real revives reach this (quest scripts, mods, Reanimate) is not known.
- [!] **The script engine on a stale form, at more places than the guard covered** (2026-11-02, two players in one party on the release v1.9.7, 7 of their 9 crashes that night, and once on the rig). Build v1.9.7-18-g8d7f58c4-dirty.d91bd5b, rig: starts, plays and loads with no crash, no `FormGuard:` line in that run, so the guard itself was not exercised; not seen in play.
      `FormGuard` is in no release yet, so those players had none. It covered one check, `+0x93CE11`, and only a form's own handle, so `+0x93F0F9` (with its landing at `+0x15DDEC1`) and `+0x93DB7E` went through, the first on the rig with the guard on.
      `+0x93F0F9` and `+0x93DB7E` are the same read: a form looked up from a handle, then a call through its vtable. An alias's or active effect's handle names its form in the same low 32 bits.
      Change: every slot of the handle policy that looks a form up now gets the invalid handle in place of one whose form is stale, for all handle kinds.
      The stale form in one crash, `FF000E3E`, is a temporary base of a levelled NPC, the game's own, and `RecentDeletes: nothing has been deleted this session`. Three restarts in a row died within 49 s of connecting, so a stale handle may sit in that host's save. Not read. No way to make this crash on demand, so no red run.
      To see: `FormGuard:` lines with no crash at these addresses. The guard's slots run for every script, so a mistake there shows at once at start-up.
- [!] **Three follower fixes after the overhaul** (review of 8d7f58c4). Build d91bd5b. `live-follower-save` ok, 7 checks, red not run; the rest below has no test.
      Release checks on d91bd5b, 2026-11-02: `live-load`, `live-death`, `live-teleport-far`, `live-copy-removed`, `live-revive` ok, 14 bot pairs passed. No `FormGuard:` line in any of them. Rig only: the overhaul has not been played.
      A hidden follower stays marked as hidden until her disable has landed, so a save in between writes her enabled, and the wait is 60 s, not 5. A load clears the mark, so a reference a loaded save has disabled is no longer enabled when its ghost is released.
      The runner takes tasks one at a time instead of `Drain`, which held its lock while they ran: Disconnect from the menu with a follower copy standing would have frozen the game, as a switch-on did on the leader. The rig's F6 takes another path, so only the menu shows it.
      To see: a follower missing after leaving, or a quest NPC appearing after a load while connected. Not fixed: `HideGhost` and the ghost checks have no loading-screen check, and a follower told to wait is only checked once for nobody near her.
- [!] **Calls for other plugins: leader check, switch an actor, revive an actor** (owner's yes on 2026-11-01, an exception to bugs only). Build 84d6682, no protocol change, client and server. Rig on 11f01df; 84d6682 changes nothing here but the revive.
      `urSovngarde_IsConnected`, `IsPartyLeader`, `SwitchActor`, `ReviveActor` in `Code/client/PluginCalls.cpp`, found with GetProcAddress on the main module: red on 355ef2d, found and right on 11f01df.
      Switch off, alive and dead: off in both games in 0.3 s, stayed off 45 s. Back on in 0.4 s, one soldier, 1 unit apart. The first on froze the leader's game, as draining the task queue held its lock: calls now run outside it.
      Revive of a body the member owns: alive in both, but 310 units apart 6 s later, and health 98 against 106. Not read further.
      A game that rejoins after a switch: not proven, the one run used a soldier already dead and off.
      `urSovngarde_ShowMeter` and `HideMeter`: a bar near the top of the view in an overlay of its own, the attackers' colour filling from the left, for a plugin's capture bar.
      `urSovngarde_SetPartyValue` (the leader only) and `GetPartyValue`: one number per key, kept by the server for the party and sent to its members, players who join later included. A protocol change.
      Build v1.9.7-21-g7e8251ef-dirty.572b143, a protocol change, client and server on FUS and MGO, not seen in a headset. Unit tests for the meter's picture and both messages pass; red not run, the calls did not exist before.
      Rig, two real games: the meter shown, changed in place and hidden in the first game, a fill that is not a number refused. The leader's value read by the member, then its change. A value set while the member was dropped reached it through the join.
      A meter not shown again for 10 s fades out. A fill update takes 0.07 ms to draw; a new label takes about 2.4 ms. The second game's meter cannot show on the rig (one SteamVR for both).
      `urSovngarde_GetBlowAttacker`: when another player's blow is applied as a change to an actor this game runs, the game's health damage call names no attacker; from inside that call, this answers that player's copy here.
      With it, a plugin hooking that call can give back a defender's blow on its own side's gate.
      Health given back after a blow is now sent at the next broadcast even when unchanged. Before, the server added every blow and was never corrected, so a hand-off or a joining player took a weakened actor. Copies still take a value only 25 or more away from theirs.
      Build v1.9.7-23-gd930658c-dirty.6bf0e6b, client only, FUS and MGO; unit tests pass; a reviewer's queued-small-blow finding fixed in it. No rig run of ours.
      Before it, on the rig: the owner held the hidden enemy at 1818.7 and a member's copy sat 59 lower. The check is a siege rig battle: a `sent unchanged` line, then the copy back at the owner's number.
      Left as they are: right after a hand-off, a late change from the previous owner's own NPC names that player as the striker. A blow given back still starts that actor's fight with the player who struck.
      `urSovngarde_SetPartyHour` (the leader, or a player in no party) and `GetPartyHourAnswer`: the shared clock moved forward to an hour, through the same server grant as a wait, so bEnableSleep on a private server and nobody of the party in combat.
      Build v1.9.7-23-gd930658c-dirty.070635b, client only, FUS and MGO; unit tests pass; a reviewer's three findings fixed in it.
      Rig, two real games: the leader moved 15:03 to 21:03, both games there within a second, a quarter day passed in both, the member's controls never locked; a member, an hour past 24 and the hour it is already: nothing moved. Not seen in play.
      The first try was refused: both players were in combat at the fort with no target. The server answers 2, 3, 6 were not run. MGO's server does not set bEnableSleep, so there it is refused.
      Left as it is: in the flat build only, a menu opened and closed within a round trip leaves a stale grant that a plugin's ask then takes.
      `urSovngarde_IsPlayerCopy`: true only for another player's live copy here; a copy left from that player's earlier connection, switched off until freed, answers false.
      The siege mod's own test (any temporary actor not owned here) also took that old copy and other games' humanoid NPC copies for players.
      Build v1.9.8-3-ge54d2693-dirty.e2e5284. Rig, two real games on v1.9.8-4-g2200fbc6 (`two-games-switch.py sides`): true for the second player's copy, false for an NPC and for the game's own player.
- [!] **A temporary actor its game deleted lived on in another game** (the siege's dragon, 11-06 17:55: deleted by the leader's plugin, given to player 2's game by the server, then back as a copy).
      The client let any local temporary actor go as if its cell had unloaded. Now one marked deleted while its cell is loaded is released as `Deleted`, and the server removes it from every game; a placed actor is still only let go.
      One the game has already freed is still handed on: the game also frees the temporary actors of a cell left by a door or a teleport, before the client notices, and a player still there should keep them.
      Protocol change: both players and the server need it. Build v1.9.8-3-ge54d2693-dirty.e2e5284 (client), server since 2128844, FUS and MGO.
      Not rig-tested: an actor nothing holds is freed the moment it is marked (Papyrus `Delete` and the console's `markfordelete` alike), so the rig cannot make the held, marked state the dragon was in.
      An interim build that took a freed actor as deleted was green in the rig, and was withdrawn after review for the door case.
      To see: a siege battle's end leaves no dragon in player 2's game, the leader's log has `Deleted: local actor ... released as deleted`, and the next battle has one dragon.
- [!] **8 GB more at every load, freezes and wrong colours: the siege plugin queued SKSE tasks 20 times a second through loads** (both players, 11-07; KNOWN_ISSUES has the details).
      Seen: textures in the wrong colours at load, loads up to 5 min 40 s, slow play, and freezes at the first load when the game passed the PC's 31 GB of RAM.
      Cause found by a rig A/B and the siege session's bisect: its glide thread (since 11-06 20:08) queued a task 20 times a second at all times; empty tasks did the same. This client plays no part.
      Fixed in the siege plugin (8eb27e9, deployed to FUS 15:19): the first `Health:` after a load on the owner's save is 8.7 GB, against 18.4 before, as on 11-05.
      To see in play: the colours right at load, `Health:` at the first load near 20 GB, no `FreezeWatchdog:` there. Seen needs the new siege DLL too.

### Not reported since 2026-11-01

- [ ] **Dead on one side, standing on the other, again** (14:29, 14:44, 14:52 on d40cc8b; see "Dead NPCs in two games"). Not fixed. At 14:52 it came after some time in place, not on a load.
      14:44, Death Hounds, dead for player 2 and standing for player 1, the case with a clear log: hound 1A002 (401A002 at its owner, player 2; 301A002 as player 1's copy). Player 1's blows from 14:44:13 to :17
      reach the owner as `health 121 to 104, already dead`, while the copy logs `kept at 1 health until its owner says it died`. The owner's log has no `is now dead, telling the server` for it. So no death word
      was sent, and those blows do not ask for one: the copy waits for a word that never comes.
      14:29, a guard dead for player 1 and standing for player 2: neither log has a death line from 14:28:00 to 14:29:40, and which guard it was is not known.
      14:52, Imperials getting up for player 1 while walking around, and an ice troll standing for player 2: no line says it, as nothing logs a body getting up.
      Next: an owner that gets a blow on an NPC already dead sends its death again. Find how the hound died with no line. Log a copy going from lying to standing, so the next session names the actor.
      Bandit CC591 of 10-26 (27 killing blows) may be the same thing; not checked.
- [ ] **QuietStop misses a walking NPC copy whose own AI stands** (next item, left out of the takeover build on purpose)
      `InterpolationSystem::Update` reads `LegSpeed` before that tick's variables load, so it reads what this game's AI wrote on the
      copy, not the owner's report (see "An NPC taken over while it walks"). A walking NPC copy whose AI stands reads 0. It is not stopped
      when its owner goes quiet, the `had no report ... but was not stopped` line needs a speed too, and the load goes on feeding the
      last report. It would walk on the spot, silently, until handed off or removed: what QuietStop exists to prevent.
      - Seen: nothing directly, as such a copy logs nothing. From the code. 7 of the 9 retained NPC stops were `not taken`, at speeds
        like 4 and 7, or 35-82 in corpse runs, which look like local values and not walking legs.
      - First: an NPC version of `live-copy-quiet`, which uses a player's copy only. It has to be RED on what the player sees: the copy's
        feet still swinging after its owner goes quiet.
      - Then: read `LegSpeed` after the load, as `WatchQuietCopy` does. The stop will then fire for more copies than today.
      - Old code, older than v1.9.7, so not a regression. Not built, not tested.
- [ ] **A revived player's copy still lying down, and below the floor while down** (session 2026-10-30, once). Player 2's copy sat below the floor
      while down (18:26:44, 10 s, its hands at foot level). At 18:26:54 `bleedOutStop` was refused and the fix fired (`not taken; IdleForceDefaultState
      taken`), yet 5 s later it still lay: `Revive: player 2 ... 5 s after the revive`, copy head 27.5 (about 105 standing, under 30 lying).
      The other four revives logged read 101.5 to 114.7, and the owner has seen nothing wrong with revives, so this is the log's word alone.
      Its owner's knock state 5 was copied onto a copy with no ragdoll (`keptMask` in AnimationSystem). `live-revive-copy` does not reproduce it.
      Each 5 s a copy with a VR pose logs `VRBodySync: actor X body -- reference z, 3D root z, head above the root, knock state`.
- [ ] **Player 2's game piles up threads, and they stand in DynDOLOD.DLL** Highest counts: 4959 on 2026-10-24, 2987 on 10-25, 998 on 10-28, 802 on
      10-30, 1195 on 10-31 (205 at 08:06, 1195 at 08:16). `ThreadOwners:` at 08:14 read DynDOLOD.DLL in 23 of 24. Player 1's game stays near 170 to 270,
      on v3.0.43. Cause found 2026-11-01: player 2's FUS profile has Alpha-43 installed (`DynDOLOD DLL NG and Scripts`) but switched off since at least 10-17, and still runs Alpha-32 (`DynDOLOD DLL NG`), as every crash log to 10-31 00:27 shows (`DynDOLOD.DLL v3.0.32`).
      Same session, 10-31 14:10 to 15:06: player 2 went from 221 to 3195 threads, player 1 stayed at 157 to 170. `ThreadOwners:` read DynDOLOD.DLL in 22 or 23 of 24 each time. Private memory is no sign of it: 14.4 to 20.9 GB for player 2, 20.4 to 23.0 GB for player 1. To do: player 2 swaps the two in Mod Organizer; to see: `Health: ... threads` stays under about 300 next session.
- [ ] **A player seen twice at a load door, and gone late** (session 2026-10-31 08:10, player 1 through Windhelm's gate, seen by player 2). Not changed; the
      same removal shows on 10-30, so probably old. Player 2's log: `Door 55FCB: FF0012F7 activated it in another game ...; done here too`, 23 ms later
      `CopyGone: FF0012F7 removed as remote; the actor is still there, no 3D`, then a new copy FF000C25 892 units away (`CharacterSpawnRequest, server id: 1`),
      which stood there until player 1's load ended (`Temporary Remote Held FF000C25`, 10 s later). It should go when the load starts. Open: `live-door-copy-replay`
      says the guard stops a replayed load door, yet this log has no `DoorCopy:` line for that copy. Which is it?
- [ ] **A dead NPC doubled after a reconnect** (session 2026-10-31 08:15, the Old Orc). Not changed; the rule involved predates the commit of 2026-10-31. One of the two
      copies fell through the floor for player 2; player 1 sees both. Player 2's game made the temporary NPC (FF0012D4, server id 100073). At player 2's disconnect it
      went to player 1 (`Gained ownership of actor 100073`). On reconnect player 2's game announced its own again (`Temporary actor FF0012D4 was made by the game, not by
      this client; kept on connect`) as a new character, 200008, so each game shows a copy of the other's. A temporary form cannot be matched between games by id.
      Again 2026-11-14 15:39:58 at player 2's rejoin: each game had made its own Imperial Captain and soldier in Helgen Keep (FF ids), each announced its pair, so each game had four.
      Still so on build fc28d29 (two MGO games on the rig, 2026-12-23): `two-games-bugs.py reconnect-body` killed 4 Old Orcs at one spot with 4 reconnects; afterwards one game drew 7 dead Old Orcs there and the other 8.
      Already after the second reconnect each game drew 3 bodies for 2 deaths. The game that left kept its own earlier body drawn after `Actor removed, form id: FF001C25`.
      The mages lying there during the reconnects doubled too: the scanner's `more-bodies` in the next test, `brawl` (2, then 3 bodies of one Aspiring Mage in one game, 1 in the other).
- [ ] **Body flickering and head missing for a few seconds after a respawn** (session 2026-10-31 08:00, player 2 respawning, an older bug by the players' account).
      Not looked at yet.
- [ ] **`SkyrimVR.exe+0x117B10`, probably moved to `+0x11E941`** A garbage pointer under Skjor's sword in Whiterun, 5 s after this game spawned him
      (1 report, v1.9.6, 2026-10-29). `+0x11E941` on v1.9.7 has the same machine, actor and sword on the stack (hub, 2026-10-31), so it
      probably moved rather than stopped. The two games had Skjor under two server ids, and his AI asked to unequip 150 times a second. Not
      proven; needs that player's `crash_UTC_2026-10-29_01-46-45.small.dmp`.
- [ ] **Freeze after DynDOLOD's threads piled up** (a public player on v1.9.4, 2026-10-18 08:52). 188 of 703 threads stood in DynDOLOD DLL NG, and the
      main thread waited 100 s after a loading screen. Likely cause, not proven: our far teleports loaded far exterior cells, and DynDOLOD starts an
      update thread for each; 4c41069 stops those teleports. Not yet tested: our own path, which needs persistent NPCs the bot owns let go far
      away. Other options: DynDOLOD DLL NG Alpha-33 exists, and the freeze dump could go to DynDOLOD's author.
- [ ] **A body's reported place jumps with the players** (session 2026-10-30, the flickering corpse at 18:33). `PlaceCorpse` moved player 1's ragdoll of
      the captain 134 times in 4 minutes. Limited in build d2fd00c (moves in a row wait 1, 2, 4, 8, then 16 s; rig only), cause open. 20 of 162 moves of
      1000 units or more came within 1 s after that game's own grid change, where chance gives 0.5. A body put where there is no floor falls, and
      the game puts it back about 1270 units from the player; whether play did the same is not known. `CorpseDiag: own body X sent N units` names
      each jump of 300 units or more, and ran in play on 2026-10-31. To see: "Ride away from bodies".
- [ ] **Late updates in a fight** (session 2026-10-30). Player 1 sees player 2 stop for 0.3 to 2.2 s, never the other way, and 21 of the 22 windows with a
      gap over 300 ms lie in the fight. The two longest match `Silence:` lines on player 2's side: that game stood still, the connection did
      not. What stops the game in a fight is open. `Stall:` and `Silence:` from 250 ms were in the logs of 2026-10-31, not read for this yet.
- [ ] **Slow frames with a rabbit held alive** (session 2026-10-30, 18:37:01 to 18:37:31, player 1: 178 frames over 50 ms, our update 0.37 ms). `Stutter:` now
      logs where the main thread and the busiest thread are, under 15 frames in a second. Forced in the rig it caught `D3DCOMPILER_47.dll`, a shader
      being compiled, a lead for hitches in play. No rig run of a held rabbit: it runs from the hand.
- [ ] **Seen once or twice, not explained, and what to read if it comes back**
      - Player 1's game ended mid-fight with no trace (2026-10-25 17:21:22): `logs/process-end.log`, then `Exit:`. A game that vanishes with neither was
        killed from outside, failed fast, or overflowed its stack.
      - A freeze on the loading screen into the Whiterun battle (player 1, 2026-10-24 20:03:30): the next freeze dump answers it, as a dump now keeps every stack.
      - A crash in the game's Havok world step 15 s after arriving through Dragonsreach's door in the same battle (`+0x1e05db`, player 1, 2026-10-25
        09:53:52, 1 report in the hub): a garbage pointer in Irileth's animation graph's data.
      - A confirmation box over the open map, then a 31 s loading screen, then the main menu (player 2, 2026-10-29 19:13:55). None of ours on the stack.
      - The prison's cell doors missing for player 2 (2026-10-25 19:40): `ReferenceEnable: X (base Y, form type T) switched off here` names them next time.
      - An ice wolf bounced owners and its body jumped about 8000 units into Helgen (2026-10-20 21:08): `Gained ownership`, `CorpseDiag`, `JumpDiag`.
      - Player 2's sliding lurker on MGO, not reproduced on this PC's MGO.
      - A freeze under HDT-SMP, 44 s (a public group, 2026-10-17, v1.9.3), 13 s after a burst of NPC copies. None of our code on either stack.
      - The Helgen prisoner carriage crashes HIGGS when grabbed (`+0xADF694`, 2 reports in the hub, v1.9.5): HIGGS reads its anti-tip action as a link.
        Not our code, unproven without our mod. Don't grab it.
- [ ] **Stutter while a party member sleeps** (2026-10-25). The Sleep/Wait menu no longer pauses while connected, so the world runs the slept hours in
      a few seconds: 16 and 15 frames over 50 ms in the two 30 s windows with the menu open, 0 in the one between. The slow frames are the game's.
      Candidate, not made: let the sleeper's menu pause as in the game, while the confirmation still waits for the server's grant. The rig cannot
      reproduce a long sleep: the arrow keys do not move the hour slider in VR.
      The shared sleep and wait entry's branch pauses the menu again, as in the game (stage 2); the stutter itself is not measured on it yet.
- [ ] **Scripted scenes run in each game** (second MGO session, 2026-10-21). AP's Thalmor ambush ran in both games, so each spawned its own Thalmor and
      got the other's as copies: twice the enemies. Player 2 found no loot on them; the log does not show why. The Helgen keep door stayed locked
      for player 1 and opened for player 2, each game running its own scene.
      Again 2026-11-14 15:40: player 2's copy of the keep scene (4E1E2) stayed at phase 15, waiting on Ralof, a copy there; the door the host's scene opened never opened for player 2. A relayed stage does not move a scene's phase.
      2026-12-12: the doubled actors a quest creates as it starts (Headsman, Priestess, Thalmor) are now hidden in a member's game behind the leader's; see "one Headsman" under the next play session. Spawns a script makes later (PlaceAtMe) are not covered.
- [ ] **A lantern moved by hand showed nothing on the other side** (2026-10-24 19:28, outdoors east of Windhelm). Neither game logged a world-object
      move, and which lantern, and what kind of object, is not known. Other carried objects do show (`WorldObject: X was put down over there`).
      Not confirmed either way.
- [ ] **Does a held arrow float ahead of the fingers in the archer's own headset?** (2026-10-24 15:03, seen on the other player's copy). Measured: the copy
      puts the arrowhead where the archer's game sends it, about 80 units from the hand bone, so it shows the archer's body hand as it is. The rig
      cannot show the archer's own view. Not confirmed either way.
- [ ] **Spells made at run time stay unseen in the other game** All 468 `No projectile found` events in the crash reports were launches of forms a mod
      made at run time (on MGO, NPC Spell Variance's copies; Alduin's breath too). Such an id means nothing in another game. Since bd2adc0 the
      launch is not made (`Remote projectile from X not launched: ...`). A real fix needs the other game to recognise the spell, which is not small.
- [ ] **Session B review items left unchanged for lack of evidence** (movement in packet-sized messages since 840c92c).
      - An NPC rider sent every 100 ms on a horse sent every 33 ms plays up to 100 ms behind it. Left with the parked Mounts item.
      - Each packet-sized chunk after a frame's first may still straddle two packets: it needs a TiltedConnect flag to send each chunk on its own.
- [ ] **Small known gaps** (from reviews and sessions; no report of any in play).
      - An owner in a menu that pauses the game keeps sending reports, so a quiet stop never applies: opened mid-step, their copy may still walk on the spot.
      - A copy waiting for its 3D keeps a death and inventory changes, but equipment changes made meanwhile are lost unless a spawn is re-sent.
      - A copy refused at a load door tries again while its package lasts, so it may stand there until its owner's position moves it.
      - Something moves a dead copy's reference with its living owner while the ragdoll stays (a bear in the rig, +600). Players do not see it; it
        may matter to distance checks on the reference.
- [ ] **Revive and respawn, what is left** (confirmed in play; the story is in `VR_HISTORY.md`).
      - A safe point in an interior: no respawn in a kept log was at one, and the rig has not tested it.
      - The respawn's knock (`KnockExplosion`) is skipped on VR, not fixed: it threw the player thousands of units.
      - The revive gesture is not done (options first, as the owner asked).
- [ ] **What holds a removed copy with 4 handles** (a copy at 2 has been a normal end since build 4df623a: `the game let go of it`, 35 lines in play on
      2026-10-31). `CopyFreedHeld: X freed after 60 s with 4 handle(s)`: 55 of 161 lines before that build, 3 on 2026-10-31, any kind of actor,
      ghost or not. Not seen in the rig's runs.
- [!] **Dead bodies standing: a body already dead here was given health** (session 2026-10-31 20:09, 20:12: a searchable guard standing, almost all NPCs standing for player 2 at connect, standing skeletons for player 1). Fixed in build eed5ad8, not seen in play.
      Cause: a copy that is to die gets 1 health so it lives until `Kill()` (`ValuesUntilKilled`). Three arrival paths gave it to a body already dead in this game, where no kill follows, so the body kept 1 health, got up and stood, still searchable. A save keeps that.
      Two real games on one save: the same corpse read -99877 health, lying, in its owner's game and 1 health, standing (pelvis 63 over the feet), in the second. Taking the health alone did not lay it down; `RagdollInstant` did. The first guess, the leveled rebuild, was wrong: with no rebuild they stood all the same.
      Fix: the arrival paths give that health only to a body alive here. A dead body is no longer rebuilt for its owner's leveled pick. Every 2 s, for bodies within 4096 units, a dead body's health goes and one that stands still gets `RagdollInstant` (`LayDownStandingBodies`, logs `BodyStand:`).
      Rig, two real games: 4 fresh games, every body with 3D lying with its owner's health, watched 45 s in 3. Before, 3 of 3 stood at 62 to 65 in the run with none rebuilt. One run on eed5ad8 read full health and standing 6 s after the bodies loaded; it did not come back and is not explained.
      `live-copy-came-dead` 3 ok, `live-death-copy` 6 ok, `live-body-hold` 4 ok, TPTests 111. The health line fired on real bodies; the lay-down branch has not, only the same event sent by hand. `Kill()` itself leaves 1 health too, and the line takes it.
      Not covered: the Death Hounds at 14:44 (a copy waiting for a death word, "Dead on one side"), creatures with no `NPC Pelvis` bone (their health goes, but they are not laid down).
- [!] **A freeze when a copy's weapon body is added** (rig 2026-10-31 from 21:36, three times in two-game runs, not reported in play). Fixed in build eed5ad8.
      `UpdateWeaponBodies` added the body at the frame end, under the world's write lock. `hkpWorld::addEntity` calls PLANCK, which took an SKSE lock, while a job running an SKSE task (Splashes of Storms' water check) held that lock and waited for the world's. Neither thread moved. Read live in the frozen game: who held what, by thread.
      Fix: the body is queued at the frame end and added at the start of the next frame, when no job runs (`AddPendingWeaponBodies`), holding its references and checked again. 12 two-game runs since, no freeze; at least 5 of them added bodies. `live-blade` ok alone, and failed its two blade-stop checks once right after another script, as it did on dd9f756.
      Still at the frame end: `ReleaseWeaponBody` takes the same lock. If PLANCK answers a removal too, the same freeze is possible there; it has not been seen.
- [!] **A full freeze when a dragon fight started** (session 2026-10-31 20:36 on e6c7900c, player 1's game). Fixed in build 8f303ba, not seen in play, not reproduced on the rig.
      Cause: the game's `NiPoint3::GetPolarAngle` (0x140C97030) wraps its angle in a loop a NaN never leaves (0x140C97095). The stall watcher caught one thread at that address at 20:36:45, and the freeze dump
      26 s later has it there, with the vector (-inf, +inf, +inf) on its stack. It comes from the movement planner (0x141189710): an infinite movement target minus a finite position.
      The actor stood at (135230, 9722, -11906), pitched 33 degrees up, so a flyer. The Elder Dragon's copy was made here at 20:36:22 and roared at 20:36:44.7, and the game stopped within a second.
      The dragon was player 2's, and that game went on. That the actor was the copy is inferred: no log gives the copy's place. Where the infinite target came from is not known. Our code only reads whether an actor flies.
      It fits copies running the game's movement step (`HookActorProcess`, in "Findings from reading the game's code").
      Fix: `GetPolarAngle` answers 0 for an infinite vector, and the planner treats an infinite target or position as no target, the game's own answer for one it cannot use. Each logs `NonFinite:` once a second.
      Rig: no red run. An infinite offset through `KeepOffsetFromActor` did not hang e6c7900c, twice, so the guard has never fired. `live-walk` 8 ok, both hooks installed, a real Elder Dragon beside the player ran at 100 fps. TPTests 111 ok.
- [!] **A follower with no server id after a hand-over, so the other player loses her** (10-31 14:43, and 11-01 12:42: Lydia fighting for player 2 alone). Fixed in build v1.9.7-12-g629aaced-dirty.090ea03, protocol change, not seen in play.
      Cause, both times: her owner's game dropped her (`Transferring ownership of local actor`), nobody was in range of her last place, so the server removed her (`Removing actor ... no eligible owner remains`). The other game still ran her, with no server id: `server id not found for form id A2C94`.
      Fix: `NotifyRemoveCharacter` says when the server no longer has a character (`Gone`), and a game where that reference stands announces it again and runs it.
      Rig: `live-gone-here` red on 629aaced, ok on 090ea03. A fresh reviewer's five findings on it are in the same build.
      In play, check: leave a city through a gate with a follower behind you. Both players must see her, and no `server id not found` line. A `Character ... is gone from the server while` line is the fix acting.
- [!] **A levelled NPC of another race became a stand-in that lost its name** (11-01 13:01, Nilheim: Guard for player 2, Bandit Marauder for player 1). Fixed in build v1.9.7-12-g629aaced-dirty.090ea03, not seen in play.
      Nilheim's bandits take their name from their own base and their looks from a levelled list. An Orc roll against a Nord roll counted as another kind of creature, so a stand-in of the bare pick replaced the reference.
      Fix: two people are never foreign; the reference takes the owner's pick and keeps its name.
      Rig: `live-person-race` ok on 090ea03, the game's Orc conformed to the bot's Nord and reads Guard. No red run; the red is the session's log (`Ghost: reference 72A8D rolled as Bandit Plunderer`).
      In play, check: no `Ghost: reference` line for people, and both players read the same name at Nilheim.
- [!] **The bridge east of Nilheim differs in player 1's save** (11-01 13:06). Not a sync bug. See KNOWN_ISSUES "A save can give a reference its vanilla base at a plugin's position".
      Repaired on player 1's install with a one-line swap file. Rig on save 68: the right bridge, deck at z 10120. Not seen in play. In play, check: both players walk the same bridge there.
- [!] **A party member's waypoint could crash the other players** (from upstream cc4a108a). Fixed in build v1.9.7-14-g9f8803db-dirty.142d7a0, not seen in play.
      The game's `SetWaypoint` takes a world space or a cell and reads its form type with no null check (`+0x6C75B7`). Our receiver turned a cell, or a form this game lacks, into a null.
      Rig: `live-waypoint-cell` crashed 090ea03 at `+0x6C75B7` on a form the game lacks, and is ok on 142d7a0 with a form it lacks and an interior cell. That red run did not show the interior cell, as the bot may not yet have been in the party.
- [!] **A nearby player with a shout from a mod you lack could crash you in combat** (from upstream 43bfd173). Fixed in build 142d7a0, not seen in play. No rig test: it takes a player whose list holds a shout the other game lacks.
      Spell list entries that do not resolve are removed after a copy loads, and each logs `Failed to resolve form`. Upstream's crash was on SE; VR's combat code was not read.
- [!] **A quest that fails to start here ended it for the party** (from upstream 83d8080f). Fixed in build 142d7a0, not seen in play. `live-quest-hold` ok, so normal starts still go out; no test makes a start fail.
- [!] **A death at the Dimhollow Crypt dragon wall put the player in the locked entrance** (from upstream 3e68a605). Respawn override added in build 142d7a0, not tested.
- [!] **DynDOLOD's references were switched in the other player's game** Each player generates a different `DynDOLOD.esp`, so the same id can name another object. They stay each game's own, in build 142d7a0, not seen in play.
      Rig: the game's start sent 67 such switches at 14:15 on 090ea03, and none on 142d7a0. `live-ref-enable-leader` ok.
- [!] **PvP spells: the caster's game decides, as for a sword** (play session 2026-10-31 07:55 on c382599: "the spells used to work but
      do not work anymore now. They do no damage"). The rule of that build, that the defender's replayed projectile decides, failed in play:
      - Flames and Sparks: the caster's game reported nothing, and the copy's beam touched the other player about a third of the time,
        so 15 damage in 8 s and 29 in 12 s, with player 2 back at 250 after each. The copy's aim is not the caster's.
      - Chain Lightning: the caster's game saw a hit for 30, the replay here missed, and the hit was dropped. Why it missed is not known.
      - `Flames 19`, `Fireball 30` and `live-pvp-projectile 17/17` came from a bot aiming a copy at a still player, and proved nothing about a real
        game. Nothing was measured against one. Those rig numbers do not describe the code as it is now.
      - v1.9.7 did no better: a beam's ticks were `not taken` and nothing reported them (code; rig on e20c11e), and Chain Lightning's report
        was dropped (2026-10-30 18:23:41). Beams last counted before b7e842c2 (2026-10-26).
      What worked is the path now used. An effect on a copy in the caster's game sent its hit and its burn on 2026-10-30 18:23:41 (`blow of 50`, then `blow of 0`, on an
      NPC that was a copy there), and a beam's small hits arrive every 250 ms (2026-10-31 08:01:35, though on the caster's own NPC). Melee on players: 18 of 18 hits of 21
      landed. Arrow replays landed on 2026-10-30, so arrows keep their rule. Whether a beam registers on a player's copy in the caster's game no log shows: the first
      session on this build answers it (`PvP: spell X hits on remote player`).
      Committed in f0eeccfc: a spell's or staff's damage runs on the copy in the caster's game as on an NPC, with the caster's perks, its burn and
      the multiplier for a hit on a player (see the entry below). Each hit goes as a health change with
      no tick, so the defender's rule does not weigh it: a blade cannot block a spell. The defender's replayed effect is only seen, its damage not
      taken, and it is not sent back. What a hand or a weapon delivers (a weapon's strike enchantment, a touch spell, a combat-hit spell) stays as on v1.9.7, weighed by the
      defender's rule, with no burn. A sword blow after a spell is no longer taken for the spell.
      Limits: a dodge on the defender's screen does not help, as with a sword. To look at in play: a ward in the defender's game does not stop a spell; only the copy's ward in
      the caster's game can, and whether it holds is not known. Absorb spells do nothing to a player, as on v1.9.7. A third player does not see the burn on the defender. A
      non-hostile damaging effect sends nothing. A burn on the defender from a replay that landed does its last ticks at the game's own multiplier if its caster's copy goes,
      and as well as the report if the copy is rebuilt mid-burn. A PROTOCOL CHANGE (a spell's hit has no tick): both players and the server update together.
      Scripts changed to this: `live-pvp-projectile`, `live-pvp-concentration`, `live-pvp-spell-perks`, `live-pvp-spell-elements`; they check one side only.
      Still open for play: a ward held against a spell, and Chain Lightning.
- [!] **PvP: where a held spell is drawn, and one damage rule** (session 2026-10-31 14:10 to 15:05: "a giant offset", "sometimes 20cm off, other time like whole meters"). Commit 4b2f8e0b, in build
      e6c7900c. Rig and two real games on one PC, not seen in play. A PROTOCOL CHANGE (`VRPose`): both players and the server update together.
      Why it was off: a held spell only sends "cast", and the other game casts it again on the copy. There the game aims a copy's flame or beam by its body, each frame. The caster's real
      one follows the hand, turned by the spell mods. In that session the caster's game landed 18 of 21 and 8 of 12 presses, and the replay touched the target on 6 and 2.
      The defender's rule was not the cause: spells have not gone through it since f0eeccfc.
      The fix: each frame the caster's game reads the angles the game has just given its spell from the hand (0x14076875B, 0x14075E987) and sends them with the pose (`VRPose::SpellAim`). The copy's
      flame and beam take them in the same two updates (four call swaps). Launch angles do not do: with a target near they gave its heading, 0.0 off, while the real beam was 112 degrees away.
      Damage: every hit of a player on a player, by sword, arrow or spell, uses the multiplier for a hit on a player, as an NPC's does (3 at our difficulty instead of 0.6, so 5 times what it was).
      An arrow: this game still decides that it hit, and its shooter's game now says how hard, as the copy has none of its owner's skill or perks. The highest report of one arrow counts, as an enchanted one reports twice.
      Two real games (helpers of `two-games-bugs.py`, the hand steered by `SpellAimDiag`): Flames on the target, sent 90, drawn 90, 7 of 7 seconds in both games, 24 a second off the target's real health.
      Hand turned away, body still facing: drawn with the hand, no touch, where a body-aimed copy would touch. Sparks in both hands: sent and drawn 89.8 and 13.4, real hits of 60 a second.
      On 3a8e1a1, with launch angles, the one flame that hit touched nothing in the other game in 6 s.
      Rig: `live-pvp-beam-aim` (a control without the aim, then Flames reaching the player and Sparks taking the angle; the bot's aim is level, so its Sparks passes over), `live-pvp-hand-aim` (Flames from the real hand, one step to 0.0 off, then real hits),
      `live-pvp-arrow-number` (150, 0 and 100 exactly), `live-pvp-spell-elements`, `live-pvp-spell-perks` (180 sent). TPTests 111 ok. A sword's own number was not swung in the rig: it is the same line as a spell's.
      Limits: one aim per player, so two hands aimed apart share it (6 of 85 casts in that session had two hands going). A thin beam is drawn from the copy's hand, 10 to 30 units from the real one, so it
      can pass beside a body at the right angle: Sparks touched nothing there, at 0.5 degrees off, while the real one hit. The first moment of a cast goes by the body, before the aim arrives; that effect is not taken.
      The second game of the two-game rig does not steer, so a real hit ran one way only; the other way, sent and drawn matched. An arrow's number has no shield in it (KNOWN_ISSUES, with three rarer arrow cases).
- [!] **MGO crashed at the main menu from v1.9.6-23 on, fix waiting on a play session** (player 2's PC, profile `MGO testing`; rig and one real start of release v1.9.7).
      Cause: `cbp.dll` (CBPC) detours `Main::Update` when the main menu opens, follows a jump at the function's start, and copies the bytes it finds there without relocating them. Since `0dfd9747` our hook sat on that function, so the copy held `HookMainLoop`'s first call, which landed in the heap. In 12 of 12 crashes the slot at `rsp` minus `rip` is that call's displacement.
      Fix: `SkyrimVM64.cpp` swaps the main loop's only call to `Main::Update` (`+0x5B6E8F`) and leaves the function alone. Rig on v1.9.7-11-g83be966c-dirty.13cdf81: past the main menu, save loaded, connected, `live-load` 9 of 9; the live chain read from memory is `hdtsmp64.dll`, `HookMainLoop`, then `cbp.dll` on `Main::Update`.
      Not run: the rest of the MGO scripts (doors, gameplay), which the rig was stopped before, and any FUS start with this build. In play, check on FUS and MGO that a save loads and that a granted sleep's OK button works.
      Build v1.9.7-15-g6826e679-dirty.355ef2d, client and server, deployed to FUS and MGO on 2026-11-01. Unit tests pass, and the rig ran on it on FUS only. Its protocol changed, so both players and the server need it together.
- [!] **A follower left at a city gate** (the rules above, not seen in play). She no longer stands on the other player's own reference: her copy goes when she leaves their range. Moving a reference into the city's persistent cell stays out, as it stood her stuck in Windhelm's gate on 2026-10-31.
      To see: one player takes a follower through Windhelm's gate while the other stays outside. Nothing of her stays behind.
- [!] **Engine Fixes' form cache: build the guard?** `+0x93CE11` and its group, hub #2: 5 reports, last on 2026-10-30, v1.9.6. The cache is suspected, not
      proven. How it can keep a freed form, and a candidate guard for the game's own lookups, are in KNOWN_ISSUES section 6. Not built. A game
      without `FormCaching` is the test that would prove or clear the cache, and player 2's now has it off, so player 2's next crashes are that test.
- [!] **Freeze at a load: the game's allocator purging cells waits for good** (player 1, 2026-10-18 21:29; the same stack as a public player's freeze
      at 08:52 and player 2's of 2026-10-11 21:36). FUS then ran the game's own allocator. Since 2026-10-25 it runs Engine Fixes VR 7.7.1 with
      `bOverrideMemoryManager = true`, which replaces it; whether that ended the freeze is not known. Ralof's `Spawn Actor` in those loads is the
      game building his 3D, not our spawn.
- [!] **A dead copy near the player lost its 3D and was made again** (T-249 in play: Helgen's Headsman, a new copy every 1.7 s without end; rig: `live-death-copy` once in 3 runs on 10-26, `live-body-grab` twice on 10-30). The Headsman's cause is fixed in build v1.9.83-15-gaed3343f-dirty.e869d85 (C:\Fus_new on player 2's PC), not seen in play.
      Cause: his base (Skyrim.esm `AA7D6`) carries the game's `DefaultDisableSelfOnLoad`, which switches him off as his 3D loads in a game whose MQ101 is at or past stage 250. Discovery then removed the copy, the client announced the cell again, and the server sent him again. `MQ101Horse` (`654E5`) carries the same script.
      Fix: a removed copy found switched off, when our own code did not switch it off (`ActorExtension::OffByOurCode`, set in `TESObjectREFR::Disable`), is not asked for again. This game's script wins and this player does not see him (`Reannounce: copy X was switched off by this game itself`).
      Rig on af93685: `live-copy-came-dead-headsman` ok twice (one copy, no `Announcing this cell again`), red on 052af22 (9 copies, 8 re-announces). A second Headsman the server sent in the next script was declined the same way, once. `live-copy-came-dead`, `live-copy-removed`, `live-copy-through-door` and `live-levelled-copy-rebuild` ok. On e869d85 (the same rule with a mark on the actor instead of a timed list): `live-copy-came-dead-headsman` and `live-levelled-copy-rebuild` ok.
      The 10-26 and 10-30 rig cases were other NPCs; whether a script switched them off is not known. `CopyGone: dead copy X lost its 3D N units from the player; ...` says more when it comes again.
      In play, check: no `Announcing this cell again` every 1.7 s near the Headsman; any other `Reannounce: copy X was switched off by this game itself` line, and which NPC it names.

### Design questions and features

- [ ] **NPCs popping in: which world wins** The spawn path re-enables an NPC the other game has active and moves it here (`Disabled actor is being
      re-enabled`, up to 10-30). The two games' worlds disagree: one game's quest scripts put a group away while the other still had it. A game
      that refused would have NPCs it cannot see attacking its player. A design question, not a bug in that line.
- [ ] **A load door locked here stays shut when the other player opened theirs** (the owner's call, 2026-10-21). A door that does not lead elsewhere
      now opens and unlocks here.
- [!] **A flying dragon whose owner goes silent is kept with that owner and hangs in the air** instead of being handed over and falling (server, `HandOffAbandonedActors`, 2026-12-10).
      Bot pair `dragonquiet` green, red without the change; not yet seen in play. Server log: `Handoff: dragon X flying in silent player Y's game stays theirs until they are back`.
      Still open: an owner whose game unloads a flying dragon (gone far away) gives it up, and it falls in the next owner's game; keeping it flying there needs flight carried with the hand-over.
- [!] **A living NPC in a HIGGS hand, seen by the other players** (T-164; the owner chose on 2026-12-22 that the holding game takes the NPC over, instead of sending the pull).
      The holding game picks the actors near the player and their bodies at the frame end (`FindHeldActors`), reads HIGGS's constraints on them right before the physics step (`ReadHoldsBeforeStep`), and asks for an NPC another game runs once a hand has held it for 300 ms.
      The claim carries the new `Held` flag of `RequestOwnershipClaim` (protocol `8e297a1c`): the server gives the NPC to the holder at once, leader or not, as it gives a dragged body.
      The holder's game then sends the NPC's bones while the hand holds it and 1 s after; the other games pose their copy from them.
      Left with its owner, whose game is sent the bones instead (bot test `heldbones`, 2026-12-25): a temporary NPC (the server keeps a living one with its owner), another player's follower.
      Left with its owner, so only the holder sees the hold: a mount and a flying dragon, whose skeletons a pose cannot hold.
      Also an NPC seated or in bed, or on a ride (a cart's seat, a moving horse), as the leader's claim waits for those: taken over there, it would lose its seat, or the cart would stop.
      After the hold the NPC stays with the holder's game, as a body a hand moved does; the leader's game takes it back only when it finds the NPC anew (a load, the leader coming back).
      Any player in reach can take a living NPC so, in a party or not, as with bodies.
      Rig on MGO: bot pair `heldclaim` red on the build before and green; `live-npc-held` ok (a knocked-down NPC, as HIGGS's script grab takes no standing one).
      Rig on FUS, build 0a00c23 (2026-12-23): `live-npc-held`, `live-protected-kill` and `live-leader-claim-near` ok.
      After a review, build dcc02b7 (2026-12-23, rig on FUS): `live-npc-held` and `live-leader-claim-near` ok; `live-takeover-replayed-idle` invalid as on 2026-12-21 (no nearness claim; the seat watch freed Tolfdir at the late gain).
      After a second review, build f35d197 (2026-12-23, rig on FUS): the look keeps each body's node too, reads the Havok body from its wrapper in the step, and keeps the bhkWorld it found. `live-npc-held` ok (now with Tolfdir disabled while his bodies are kept), `live-leader-claim-near` ok.
      Its measurement of the slowest look is answered and removed (95% under 0.21 ms, the worst 2.6 ms).
      Still TEMPORARY, to remove once a play session answers it: whether this game ever gives back the last reference to a body still in a world (rig: the line never came, the game still held the bodies); a body kept in its world after its NPC's 3D went could lead contact code to a freed node.
      A rig run with Tolfdir kept 60 units from the player through two loading screens (a travel and back): the game lived, each look under 0.2 ms.
      `live-follower` fails on `C:\Fus_new`: Lydia (A2C94) is disabled in that testing save, so the client never sees her; not this change.
      The two-game test `two-games-bugs.py held` could not run: the second game's HIGGS lets go at once (it runs as an overlay), so no game showed the other's hold yet.
      Not seen in play; an NPC held standing only play can show (the play check is in the next-session list).
- [!] **Grabbing the other player: a buzz on the grabbed hand** (decided 2026-10-10, no stagger). A `GrabRequest` from
      the grabber's game, passed on by the server as `NotifyGrab`, pulses that hand (`VRHaptics::Pulse`, like
      `PulseClashHaptics`); a protocol change. The hold detection of T-164 (`FindHeldActors`) could tell it; it skips player copies today.
- Checked 2026-10-24: another VR port detects no HIGGS hold either; its NPC "hand claim" takes the NPC over when a hand
  comes into reach, so PLANCK and HIGGS act on it in the grabbing game. That is the route under "Interesting things to add".
- [ ] **Your body pushing loose items** (decided 2026-10-12: the walker's game owns a pushed item). Since 2026-10-12 the
      other game no longer sends a move that starts next to a player's copy, so a walked-into item stays put on both
      sides. To do: collision bodies on the local player's legs and torso (as the weapon bodies are made) so the
      walker's own game pushes the item and sends the move. Neither HIGGS nor PLANCK has a setting for it.
- [ ] **Interesting things to add**
      - Corpses: they read a ragdoll's bodies directly and pull the body towards the owner's spot instead of
        teleporting it. Aims at our slow corpse placement (20-47 ms a move) and flung corpses. 1-2 days.
      - Held objects: drawn from the carrier's hand, and the server gives the object one owner. Aims at "held objects
        flicker". 2-3 days, protocol change.
      - NPC "hand claim": reach a living NPC and your game takes it over, before any grab. Since T-164 a hold takes it
        over; a claim on reach would add PLANCK's shoves and touches. Protocol change, risky around ownership changes.
      - Holsters shown on the other player: we have none. 3-5 days, protocol change.
      - Cheap: mouth movement from the voice audio we already receive; skin colour on player copies, which we never
        set (maybe the "white skin" half of the orc report).

### Rig and test tools

- [ ] **A save loaded from inside the rig's game freezes it** (2026-11-14, 3 of 3, connected or not, the 2024 intro save and the most recent one). The same 2024 save loads from the main menu, and in play saves loaded mid-game fine that day. Suspect: DevBench's `load` action since the FUS 5.1.0 move; not looked at. Until then `live-load-other-character` and `DO load` scripts cannot run.
- [ ] **Console travel can crash the rig's game** (2026-10-30, 4 in about 9; rig only, none of our frames on the stack, and the hub has none of these
      addresses). Scripts and `headless.ps1 up` now use Papyrus `MoveTo`. Still on console travel, each saying it needs a fresh `headless.ps1 up`:
      cave-travel, cw-battle, door-join, door-join-locked, npc-grace, respawn-cell, scene-dialogue, teleport-far, whiterun, world-object-reload.
- [ ] **`live-defender` can time its hits off a stray clash** (rig only; 2026-10-31, failed on 3 of 6 runs across c382599, 1299bb5 and 4716f50 with nothing else changed). The bot takes
      `atclash` from the first clash of the run. One before the script's own clash leaves its hits about 40 s old, past the 30 s the game keeps a clash, so they land
      where the script expects a block (`a hit of 30 ... lands, 43468 ms after it happened`). Clean runs read `64 ms before`. What touches the blade first is not known.
- [ ] **`live-map-pointer`'s second half closes nothing** (found 2026-10-31). Its last five rounds press Escape while the box is up, the box takes it, and the map stays open to
      the end of the script, so `the map closed while the box is still up` has never been tested. The first five rounds are real closes. `live-map-close` covers those paths.
- [ ] **Trustworthy rig tests** (asked 2026-10-17: fixes that pass in the rig keep failing in play). The rules: red before the fix, REQUIRE the preconditions,
      checks on what the player sees, report rig results as rig results, and after each play session "rig said / play said".
      Next: the scripts that leave the copy behind the headset (`live-revive-copy`, `live-creatures` and more), not judged one by one yet; the new
      suite as a whole; `live-copy-knockdown`'s `getup-jump 1 (up to 149 units)`, counted but not judged in its passing run; `live-copy-quiet` on
      MGO, on player 2's PC (red on v1.9.6, green on 1b7b5b5 or later), as this PC's MGO profile cannot walk in the rig; and a choice for the
      owner: let the rig set the monitors to 60 Hz while it runs.
      2026-11-20, four scripts that cannot pass as they are (found on 979d41c, the same on c852168):
        - `live-arrow-nock` checks for `arrow put on the string`, a line the code no longer writes, and the copy's bow stays sheathed (`has its weapon sheathed; not attached`);
        - `live-blade` gets no VR pose from the bot (`no VR pose data for remote actor`), so no blade meets;
        - `live-corpse-dragged` can miss its whole-tree line: the line is written once in 5 s, and the bot's first drag pose can land before live-check takes the log mark (red once on 979d41c with the game's lines matching a green run, green on the rerun);
        - `live-scene-dialogue` has never passed, and leaves the player in Whiterun's own world, so the scripts after it find nobody (run it last, or with a fresh `headless.ps1 up` after it, as said above).

## Parked and later

- [ ] **A raised body turns to ash for its caster and walks on for the other player** (GitHub issue 7, 2026-11-19: the joining player cast Raise Dead on a corpse while the host's game ran it; Realm of Lorkhan's necromancer class; version not given). Parked 2026-11-20: not reproduced, and the reporter cannot be reached; no fix without a reproduction. 2026-11-21: fixed again in f1074ee after play showed the 8ed959b fix left the copy lying dead (rig only), see below.
      REOPENED by play 2026-11-21 16:10 on MGO (bfe1cd00): player 2 raised a dead wolf player 1's game runs (DC8E1); player 1's game raised it (`is now alive`), and in player 2's game its copy (FF001AF4) stayed lying dead.
        Player 2's log: `Revive: FF001AF4 is raised by a spell; not resurrected, as that would end the spell and turn it to ash (health now 22)`, then `set alive by its owner (now dead: true)`. The copy is commanded by the caster's spell but never gets up, and our rule now refuses the resurrection that used to stand it up.
        The rig called it raised because `cross-raise.py` judges a body by the caster's command (IsCommandedActor), not by whether it stands; a copy raised by a relayed spell reads dead in Papyrus, and that was taken for standing without a look.
        So the 8ed959b greens below were false: the copy they called raised was lying dead and commanded.
      Fixed in build f1074ee (client and server on FUS, flat client on the flat rig; rig only; not on MGO yet; not seen in play):
        - a raise runs only in the game that runs the body (`MagicTarget::IsRaiseOnCopy`): the caster's game runs the game's own check on its copy alone (`WouldTakeEffect`), sends the raise to the owner only if it passes, and makes no effect on the copy; a raise relayed from another game is not run on a copy either;
        - the copy then gets up with a plain resurrection on its owner's `alive`, with no spell on it to end;
        - `cross-raise.py` now reads a body as standing only when Papyrus has it alive, follows only a copy of the same creature, and has `--strong`, a bear (level 12) too strong for Raise Zombie (level 6).
        The reported case, `cross-raise.py --tries 2 --hit-after 1`: red on 00318e7c (in every try the VR copy lay dead while the flat game had it raised, with play's two log lines), green on 423ccc5, a version that also commanded the copy (4 of 4 valid), and on f1074ee (2 of 2 valid: standing in both games, health kept, through the hit).
        The flat player raising a body it runs, `--own-body --caster flat`: green on 423ccc5 and f1074ee, 1 of 1 valid each (the VR copy stands).
        `--strong`: red on 63e7be2, the same fix without the check (the raise was sent and the flat game raised the bear), green on 423ccc5 (2 of 2 valid) and f1074ee (1 of 1 valid): refused here (`is refused by the game here`), and the bear stays dead in both games; 9 more tries were invalid, the spell missing the bear.
        Still open, not from this change:
        - VR player raising a body the VR game runs, `--own-body`: the VR body stands; the flat copy gets up, then about 3 s later the flat game takes its 3D (`CopyGone ... no 3D`) and a new copy comes 2 s later standing (3 of 3); no raise runs on that copy now, so the ash explanation below was wrong for flat: a flat resurrection of a copy loses its 3D on its own (cross-play only, the VR copy keeps it);
        - Papyrus `IsHostileToActor` reads a raised body's copy as hostile to that game's player, where a body that player raised in their own game reads not hostile; and the owner's body raised by the other player's copy reads hostile to the owner's player; whether a follower or the body attacks in play is not shown (the rig has no followers).
          Commanding the copy by this game's player, as a summon's copy is, did not change that reading; it was tried and taken out, as it made the server treat the body as a summon and could block the copy's revival.
          Next: a rig test with a follower in the caster's game, to see whether she attacks the raised copy; only if she does, find what the game's raise does to make its body friendly to the raiser.
        - From the review, to decide: a raised body handed to another game (its owner leaves, or it follows the raiser far from the owner and the server moves it) becomes a plain living creature there, with no raise to end it; before this fix a handed-over raise did not work either.
        - From the review: raising another game's body gives the caster no Conjuration experience, as the game gives it only once the effect is made on the target, and the copy now gets none.
      From the code: a spell the local player casts on a copy is applied here and also sent to the other games (`ShouldSync` holds back summons, invisibility and wards, not reanimation), so the body's own game raises it too. That game then reports it alive, and this game resurrects its copy to match.
      Rig, 2026-11-20, `Tools/Flat/cross-raise.py` (flat game leads and runs a dead skeever, the VR player raises its copy with Raise Zombie by RemoteCast; flat client and FUS client on v1.9.81-27-gc64bd5dd-dirty.c852168): NOT reproduced. Both games showed the skeever raised for the 12 s watched; the flat game's `is now alive` came about a second after the cast, the copy was resurrected mid-raise (`set alive by its owner`) and stayed raised.
      Seen on the way: `BodyStand:` takes the health off a body being raised, as Papyrus counts it dead for its first second (a local raise went from 15 health to 0), so a fresh zombie is left at 0 health; it stayed up on the rig, and whether that plays any part is not shown.
      Not covered by the rig: two VR games over a real connection, a human corpse, Realm of Lorkhan's scripts (a summon limit of three) in both games, a fight around the raised body, the release v1.9.81. What would bring it back: both players' `tp_client.log` from such a session (`Death sync: local actor ... is now alive` on the host, the copy's lines on the caster).
      Rig, 2026-11-21, `Tools/Flat/cross-raise.py` with a health check in both games, a light hit and `--tries` (flat client and FUS client on 1bd985f):
        - the reported case, the VR player raising a body the flat game runs: not reproduced in 4 raises (one more invalid), with the hit 12 s or 1 s after the cast; the VR copy reads 0 health for about 2 s, the hit at 1 s took it to -5, and it stayed raised once the owner's 15 arrived, as the owner decides a copy's death;
        - the VR game raising a body it runs itself: BodyStand takes the fresh zombie's health (`BodyStand: dead FF001266 had 15 health; taken`, 15 to 0 within 0.7 s of the cast), the theory of the review; the zombie stayed raised at 0 and at -5 after the hit for the 12 s watched (a hit through Papyrus, not a real blow);
        - in that same case the flat game's copy vanished in all 3 tries and never came back: on `set alive by its owner` it lost its 3D, was removed (`CopyGone ... no 3D`), and a new dead copy was made and removed every 1.5 s;
        - the reverse, the flat game raising a body it runs, kept the VR copy raised (2 of 2).
      The flat loop has its cause in the code: `Actor::Respawn` on flat still calls `Resurrect(false)` then `Reset()`, which unloads the actor, the reason the VR branch dropped it; the VR branch also watches a copy's revival, flat does not. A flat (cross-play) bug, not issue 7.
      Partly fixed in build 21d21bb (client and server on FUS, flat client on the flat rig; rig only): flat now resurrects as VR does (the game's Resurrect with its 3D, Anniversary Edition id 37321, no Reset) and watches a copy's revival.
        The loop is gone: the flat copy stays alive with its 3D for about 4 s after its owner's revival, instead of being removed at once and made again dead every 1.5 s.
        Still wrong: about 4 to 5 s after the revival the game unloads that copy's 3D anyway (`CopyGone ... no 3D`, nothing of ours asks for it); in one try a new copy came 2 s later standing but no longer raised, in the other none came within the 12 s watched.
        `cross-raise.py` now counts a body without 3D as gone and follows a copy the game replaced; `--own-body` is red on 1bd985f and still red on 21d21bb for that reason.
      Diagnostic build bf0134d (FUS and the flat rig only; a temporary watch on the copies' Set3D, and a 5 s grace in discovery for a copy revived in the last 10 s), 2026-11-21:
        - the 3D is taken away by the game itself (Set3D with no 3D, called from the game function at AE id 12358, about SE 12233), and it does not come back within the grace, so a grace is no fix;
        - just before, the owner's VR game reports the raised skeever alive and then dead 0.25 s later with no hit (`is now alive` 22.649, `is now dead` 22.900; the next try 0.27 s apart); the flat copy follows, revived then killed, and a raised body that dies turns to ash, its 3D gone about 3 s later;
        - in the VR game BodyStand had taken the dead body's health before the raise (`dead FF001263 had 15 health; taken`), and in 2 of 3 tries the VR zombie died after the light hit and went to ash in the caster's own game: issue 7's symptom, in the case where the caster's game runs the body.
      Cause, 2026-11-21, from the game code and the bf0134d run:
        - the owner's `is now dead` 0.25 s after `is now alive` is a real death: the skeever is killed by damage, the raise gives back its 15 health while Papyrus still counts the body dead, BodyStand takes that health, and the zombie gets up at 0 and dies at once or at the first hit, then turns to ash in the caster's own game;
        - the flat copy's lost 3D: the relayed raise runs on the copy too, and the owner's `alive` made this game resurrect it mid-raise; the game's Resurrect dispels every spell first (`MagicTarget::DispelAllSpells` near its start, read in the VR game image), a raise that ends turns the body to ash, and its 3D goes about 3 s later; the VR copies in the same spot kept theirs, a difference not explained;
        - a copy raised by a relayed spell keeps reading dead in Papyrus while it stands and fights (seen for over 4 s), so no time limit can tell it from a dead body.
      Fixed in build 8ed959b (client and server on FUS, flat client on the flat rig; rig only; not on MGO yet):
        - a body a spell is raising, dead and commanded by a spell (`Actor::IsBeingRaised`), is not resurrected and only gets its health back if it has none (`Revive: ... is raised by a spell; not resurrected`); a copy of another player's summon carries this game's own commanded mark and is left out;
        - BodyStand leaves such a body alone; flat resurrects as VR does; the temporary Set3D watch and discovery grace are gone;
        - the death-sync delay the plan had is not needed: that death was real.
        `cross-raise.py --own-body --tries 3 --hit-after 1`: red on bf0134d (two zombies died at the light hit and turned to ash in the VR game, the third's flat copy vanished), green on 8ed959b (3 of 3: raised in both games, health kept, through the hit).
        The reported case, `cross-raise.py --tries 2 --hit-after 1`: 2 of 2 on 8ed959b. On f89e41c, the fix without its health step, the VR copy stayed raised at 0 and then -5 health: BodyStand takes a dead copy's health before the raise, and a copy's health follows its owner's only as that changes.
        A version that looked for a reanimate effect on the body crashed the VR rig game on a just-killed skeever (a freed entry in its effect list) and was dropped.
        Not seen in play. Issue 7's own case (two VR games, a human corpse, Realm of Lorkhan) is still not reproduced; it has the same ingredients (the caster's game resurrecting its copy mid-raise on the owner's word), so the fix may cover it.
        Not covered: a copy raised in front of this game by a relayed Dead Thrall, then killed here only while its owner has it alive, stays a body until it is removed and made again.
- [ ] **Mounts** (parked 2026-10-12). The rider's `MountRequest` crosses and the other game gives the rider's copy the
      mount package, which it accepts, but the copy never gets on: copies run no AI of their own. Tried in the rig and
      reverted: `Actor::PutActorOnMountQuick` (vtable 0xAE on VR) returns false; letting the copy's AI run with its
      position free for 10 s left it beside the horse. Next if taken up: build the rider/mount `ExtraInteraction` on
      the copy, then `PutActorOnMountQuick` (real reverse work on VR).
      Checked 2026-11-05: cmpayc's fork has upstream's mount code unchanged, the same as ours; nothing to borrow.
      Seen in play 2026-12-19 and on the rig 2026-12-20 (Helgen, Alternate Perspective): Hadvar, Tullius and Elenwen sit on their horses in one game only, so the other player sees a horse without a rider (`Mount: copy 198BC of rider 36 told to ride copy 527F1 of mount 30; the game refused it`).
      `two-games-helgen.py` reports them as `OPEN`. Tullius and Elenwen then went to Helgen on foot, taken over by the leader's game while they still stood beside their horses.
      The siege mod's cavalry needs it, and ships switched off until then (NPC riders the host seats with
      `InitiateMountPackage`). What it takes besides seating the copy:
      - A mount asked before rider and horse have server ids is dropped without a log line (`OnMountEvent`); hold it until both exist.
      - `NotifyMount` goes once, to the players in range: the server keeps no rider-to-horse state, so a game that loads the
        pair later, or joins, sees the rider on foot. The pair belongs in the actor's spawn data (protocol change).
      - No dismount message or hook exists (a knockdown's get-up, `Dismount`, the horse's death).
      - Hand-offs move each actor alone (`TransferToNextOwner`, the out-of-range sweep): with three players a rider and its
        horse can split. A mounted pair should move together.
      - A seated copy must not be placed at the owner's reported position, or interpolation fights the saddle.
      - Mounted combat on a copy has never been tested.
- [ ] **NPCs pulled back when a player joins** (2026-10-14): NPCs that walked away in the host's game, then were removed
      by the server for want of an owner, come back where the joiner's save has them. A fix that remembered the last
      released place was tried and removed the same evening: some release positions are bad ((0, 0, 0) for an unloaded
      actor, far under the floor), and Imperial guards ended up stacked. A redo must accept only sane positions.
      Still parked (2026-10-31): no report of it since 10-14, and no log line measures it. The removed attempt (d30525f0)
      took any release position and teleported on it. The server can refuse (0, 0, 0), but it holds no ground height, so it
      cannot tell "far under the floor". Bringing that teleport back blind risks the stacking again, for a case nobody has
      seen lately. What would move it: a play report of NPCs pulled back, with both players' logs. The (0, 0, 0) half has a
      clean test: a release whose actor is already gone carries cell 0 too (`Transferring ownership ... cell: 0`, seen in the
      rig on 2026-10-31), and `OnOwnershipTransferRequest` ignores such a place.
- [ ] **Civil War battle mods** (installed on the host PC 2026-10-16: Open Civil War 2.8.0 and Populated Skyrim Civil War 3.0,
      plugins before DynDOLOD.esp; profile backups `*.bak-20261016-civilwar`). Populated places its 324 soldiers in its plugin,
      the best case for sync; Crowded Civil War (downloaded, not installed) spawns its soldiers by script and is kept for later.
      The other player installs the same two.
      Rig 2026-10-16, `live-cw-battle` (build v1.9.3-13-g8fa68305-dirty.d3c1974): Populated's Great Battle 2 near Whiterun
      (32 soldiers, always on, no quest needed), player and bot both there. Passes: the bot held 59 copies, every soldier
      once (no base id under two server ids), the host stayed at 60 fps (p99 under 33 ms, mod update under 3 ms), the
      fight played out, no crash in the battle. Not tested: Open Civil War's sieges and reinforcements (need a quest
      start), a real second game. Seen in play: not yet.
      One run crashed in CommunityShaders.dll+0x1208c8 (read at 0x144) at the start of the loading screen out of Mistwatch;
      the same crash came three times on 2026-10-12, all at Mistwatch loading screens in the rig, so it is not the battle
      mods. Watch for it in play: a crash right as a loading screen starts.
- [ ] **A small in-headset overlay for chat:** chat shows only on the dashboard tab.
- [ ] **A menu inside the game, for players without SteamVR** (asked 2026-11-17; decided the same day: build the full in-game menu). Players on OpenComposite have no SteamVR dashboard, so no join, "Join a friend", chat, settings, players or party page.
      Suggested: keep the dashboard for SteamVR and add an in-game panel showing the same page (M–L, a new feature: after the polishing phase unless decided otherwise).
      Where to draw it: an ordinary overlay moved every frame (needs the game's D3D11 device, which the VR client does not take today, `BSGraphicsRenderer.cpp:112-146`), or drawn into the eye images at the compositor's `Submit` (any runtime; upscalers and frame generation may run after it).
      Input: our own laser from the controller pose, events into the page as `VRDashboard.cpp:321-346` does; the hard part is keeping the game from swinging or casting on the trigger while the player aims at the panel.
      Text: a keyboard on the page itself, plus OpenComposite Unleashed's keyboard characters (`WM_OC_CHAR`) in `InputService::WndProc`.
      Cheaper steps: chat as HUD lines and a controller combination for connect, disconnect and rejoin (S); an MCM page for rejoin, Steam friends and settings (M, an ESP change, a second UI).
      Decided 2026-11-17: the full menu in the game, beside the SteamVR dashboard, which stays; it must work for flat players too; the game does not pause while it is open, and the game's input is held back instead; one shared logic with the dashboard, in services, no logic written twice, well tested.
      Still open: how it opens (to choose after looking at which controller combinations a big modlist such as MGO leaves free), where it sits.
      2026-11-17, build 391a228 (client and server on FUS, flat client on the flat rig; no protocol change; rig only, not seen in play):
        - the connect, launcher-link and Steam friends services now run on flat too, with the flat game's own folder (%LOCALAPPDATA%\SkyrimTogetherSE); flat F6 and the menu's own connect form go through the connect service, which then reconnects to that server after a drop;
        - one place opens and closes the menu on every surface (`MenuService`: SteamVR tab, flat F2/Esc, the in-game panel to come, other plugins through `urSovngarde_SetMenuOpen` / `urSovngarde_IsMenuOpen`); the page is told where it is shown;
        - rig: `live-launcher-join.py --flat` stopped at the code field on 506ac4c and passes 8/8 on 391a228; `live-menu-open.py --flat` had no menu calls on 506ac4c and passes 7/7; a real F2 and Esc close the open flat menu; VR `live-launcher-join.py` 8/8 and `live-steam-join.py` 6/6 unchanged; in VR the menu call is refused until the panel is drawn;
        - measured for the panel: each frame the game submits one double-wide eye texture (2224x1112 on the rig, RGBA8, render target, no depth) on its own D3D11 device, twice per frame, from the main thread in game.
      2026-11-17, build 01ee381 (with the flat/VR damage rule, a protocol change; client and server on FUS, flat client on the flat rig; rig only, not seen in play):
        - the game's own input is held while the menu is open, without a pause (`GameInputHold`, on the poll's call that hands the events to the game, VR +0x81, AE +0x7B): no press reaches the game, sticks reach it at rest, and a button pressed in the menu counts only once let go; HIGGS and PLANCK read the controllers themselves and are not held;
        - rig: `live-menu-hold.py --flat` red on ead49b5 (W walked the player 530 units with the menu open), green on 01ee381 (0 units open, 527 and 525 closed); in VR input passes through it (468 units), the menu itself waits for the panel;
        - the flat test rig no longer takes the mouse and keyboard of the person at the PC: it connects by itself, hands the focus back when its game opens, and a game it starts (`URSOVNGARDE_TEST_RIG`) takes DevBench's keys in the background while the real keyboard and mouse are not read; a gamepad still is.
      2026-11-17, build d984bba (client and server on FUS, same protocol as 01ee381; rig only, not seen in play):
        - the page is one picture source (`VRPage`) shared by its presenters, with one input path (`PageInput`) and one place for the VR runtime's interfaces (`VRRuntime`); the SteamVR dashboard is now only its presenter, its behaviour unchanged by reading (it pauses the game, so the input hold is off for it); the rig cannot open the dashboard, so the headset is its test: open the tab, click, type, close;
        - the panel inside the game (`VRPanel`, `VREyeDraw`): the page drawn into the game's own eye images just before they go to the VR runtime, on the game's device, both eyes at the left eye's Submit, mipmapped; fixed to the head for now (1.4 m wide, 1.25 m ahead, a little below the eyes); shown only once everything was made on the game's device;
        - rig: `live-menu-open.py` in VR had the panel call refused on 01ee381 and passes 10/10 on d984bba (opened on the panel, the page renders, the left eye's pixel under the panel centre went from the game's 39,35,34 to the page's 18,21,24); `live-menu-hold.py` in VR 4/4 (0 units with the panel open); `live-launcher-join.py` 8/8.
        - to see in a headset: both eyes show the panel at the same depth; text readable; the dashboard as before.
      2026-11-18, build 026adac (client on FUS, same protocol; rig only, not seen in play):
        - a laser from either controller points at the panel: a dot shows where, a fresh trigger pull clicks, the stick scrolls, the other hand's pull takes the pointer over (that pull only switches); the controllers come from the game's own nodes and devices (`VRControllers`), so any runtime and the rig's controllers work; the grip count for giving up now counts per hand;
        - rig: `live-menu-laser.py` red on 4932966 (no pointer, no click, no scroll), 5/5 on 026adac: aimed at the centre the page got the pointer within 10 page pixels, one pull is one click, the stick scrolls, a pull on "Join a friend" opens its panel;
        - measured: the game's wand node points along its +y; about 74.5 game units to the metre on the rig, while the laser assumes 70 times the headset node's scale (1.0), hence the small offset; not verified: the left-handed setting, a Vive wand's resting thumb on the touchpad scrolling, the hover left on a button when the laser leaves the panel.
      2026-11-18, page only (UI on FUS, client 026adac; rig only, not seen in play):
        - a keyboard on the page for the panel inside the game (`app-keyboard`): it comes up while a text field has the focus on the panel surface only, types where the caret is (letters, digits, a symbols page, shift for one capital, space, backspace, Enter as the real key, close), and its keys never take the focus;
        - rig: `live-menu-keyboard.py` red on the earlier page (the field took the focus, no keyboard came up), 7/7 on the new one through the laser: a pull on the chat field, pulls on h and i type "hi", the field keeps the focus, backspace, close; `live-menu-open.py` 10/10 and `live-menu-laser.py` 5/5 on it;
        - the page's own browser test (`playwright/specs/keyboard.e2e-spec.ts`) is written, but the page's test runner does not start Chrome 157 on this PC, for its older tests too.
      Decided 2026-11-18: the panel opens and closes by holding both thumbstick clicks for a second (free in MGO and FUS; on Vive wands both touchpad presses); the panel's own close button closes it too.
      2026-11-18 evening, client on FUS (sha256 EE41363C, its version string still reads b0e8a40) and the page in FUS's UI folder; rig only, not seen in play:
        - the chord: both thumbstick clicks held a second open the panel, and close it (`VRPanel`); a short press or one stick does nothing; `live-menu-chord.py` red on the build before it (both held opened nothing), 5/5 after;
        - the keyboard's review fixes: it comes up only for a field the player presses (the page focuses the chat by itself on opening), away from that field, with a line showing what is typed (dots for passwords); keys act on the press, show their real case, a double shift locks capitals, sizes no longer follow the text-size setting, backspace on an empty field changes nothing; `live-menu-keyboard.py` 7/7, `live-menu-laser.py` 5/5, `live-menu-open.py` 10/10 on it.
      2026-11-18, build afb0604 (client and launcher on FUS; rig only, not seen in play):
        - OpenComposite: the launcher gives the game the game folder's VR file, and on OpenComposite the panel is the only menu; rig results in the OpenComposite entry;
        - the menu does not open over a loading screen; held both sticks where it cannot open, a line on the HUD says so; a thumb lifted for a moment restarts the second, and one hold does one thing.
      2026-11-18, build e850fea (client, server and page on FUS and MGO; rig only, not seen in play):
        - the keyboard's review fixes reached the game's page only now (the page in FUS had been built before them): `live-menu-keyboard.py` 7/7, `live-menu-laser.py` 5/5, `live-menu-open.py` 10/10, `live-menu-chord.py` 5/5 on it;
        - MGO ships OpenComposite Unleashed 4.3.0 ticked, so its players now get the panel instead of the SteamVR tab; 4.3.0 is untested.
      Still open: the chord's stick presses reach the game during its second (a sprint on FUS's left stick); the laser's 70 units to the metre against the 74.5 measured; the left-handed setting; Vive touchpads, WMR sticks and Index buttons unverified.
      Decided 2026-11-18 after the first headset use: a visible beam from the pointing controller and a marker for the hand, drawn over the panel, as SteamVR draws its controllers over its menu; the panel stays in the room where it was opened instead of following the head.
      2026-11-18, build 1ce3164 (client on FUS and MGO; same protocol; rig only, not seen in play):
        - the panel opens in front of the headset, level, and stays in the game's world while the head moves; it comes back in front when the player ends up over 3 m from it (a door);
        - a gold beam from the pointing controller to where it lands (2 m ahead when it misses), a round dot there, and a pale ring at each hand, drawn over the panel; each checked once per game by reading the eye image's pixel back;
        - back on the panel, the page is told where the pointer is even for the pixel it last had;
        - rig: `live-menu-room.py` red on fdb6f08 (0/4: the panel turned with the head, no beam, no ring), 4/4 on 1ce3164 (head turned 40 degrees: aimed where it opened, the pointer at the page centre; aimed where a head-fixed panel would be, none; beam 200,169,110 and ring 235,235,235 in the eye image); the re-entry check red on 50ac9cf (0 moves), green on 1ce3164; `live-menu-laser.py` 6/6, `live-menu-keyboard.py` 7/7, `live-menu-open.py` 10/10, `live-menu-chord.py` 5/5;
        - the tests open the panel while DevBench holds the headset at 1.6 m, as the panel stays where it opened.
      2026-11-19, build daa699d (client on FUS and MGO; same protocol; rig only, not seen in play): the reviewer's fixes.
        - the panel can open only while the headset's node reads (otherwise the menu would hold the game's input with nothing shown; a guard, the rig cannot make the node fail);
        - a controller behind the panel points nowhere; opened looking straight up, the panel goes ahead, not behind;
        - each mark's pixel check tries again until its colour shows, 20 tries at most; the node checks are atomic;
        - rig: `live-menu-room.py` red on 1ce3164 (4/6: from behind the pointer reached the page; looking straight up the panel went behind), 6/6 on daa699d; `live-menu-laser.py` 6/6 (the re-entry check now needs both moves), `live-menu-keyboard.py` 7/7, `live-menu-open.py` 10/10, `live-menu-chord.py` 5/5.
      2026-11-19, build f9bcc1a (client and server on FUS and MGO; same protocol; rig only, not seen in play): the readability pass over this month's VR files, meant to change no behaviour.
        - every function documented in its header and .cpp, long functions cut into named steps (the SteamVR tab, the panel, the eye drawing), shared helpers for what several files did their own way (readable memory, finite numbers, game-to-glm, module sections, vectors in log lines, graphics object release, the panel colour over a pixel), the shaders' colours written from the C++ constants;
        - edges that do change: the tab's setup no longer leaks a device or picture when a later step fails and it tries again; the panel reads the headset once per frame; the view check for posing copies retries its headset lookup instead of giving up for the session when the first lookup came before the player's VR body; broken headset numbers count as out of view, as before the pass;
        - two reviewers read the whole set; their findings were applied before this build;
        - rig: `live-menu-open.py` 10/10, `live-menu-laser.py` 6/6, `live-menu-room.py` 6/6 (beam 200,169,110 and ring 235,235,235 drawn from the shader's written colours), `live-menu-keyboard.py` 7/7, `live-menu-chord.py` 5/5, `live-hands` ok (16 hands, median 0.0 units), on 39bfe66 and again on f9bcc1a.
      Next: the owner's headset check of the beam, the rings and the panel staying put; then the SteamVR tab (refactored).
- [ ] **VR FPS Stabilizer crash at loading screens** (seen 2026-11-15, on the rig). The game closes in VRFpsStabilizer.dll+0xFFF6, on that plugin's own thread, reading 0xFFFFFFFFFFFFFFFF, during a loading screen.
      Five times in the client logs we still have: 11-13 21:25, 11-14 03:53 and 10:07, 11-15 16:41 and 17:24, all on rig runs, with and without a connection, on several builds; not in our code.
      A sixth on 11-19 21:29, on the rig while the start save loaded (build f9bcc1a): the same address and read of 0xFFFFFFFFFFFFFFFF, only that plugin's thread on the stack; the next start worked.
      The plugin ("VR FPS Stabilizer" 1.4.13) has been in the FUS list since at least December 2024; our logs only reach back to 11-13. Its author's pinned note: the plugin reads SteamVR's frame timings all the time, and faults when they go away, so its fault is usually the result of another crash.
      Here it was the first fault (our handler caught nothing earlier), and SteamVR still had the game: at 17:24:58 the game faulted, SteamVR lost it at 17:25:04, after the dump.
      All five were rig runs, with the rig's null headset, whose SteamVR statistics count every frame as dropped (1525 of 1525 at 17:25); the plugin reads those timings. Probably rig-only; none seen in play.
      Not looked into: whether turning the plugin off in the rig's runs stops it.
- [ ] **A flat (non-VR) player with VR players** (asked on Reddit, 2026-10-09). Possible in principle: the repo still
      builds the flat client, and `Code/encoding` has no VR-only message, so both builds share the protocol and the
      server. Missing: (1) the VR player on the flat screen -- VR swings are not animations, and the poses we send
      (`VRPose`) are applied only in VR builds, so the flat side would pose arms and weapon from them, the bulk of the
      work; (2) form ids meaning the same thing on both sides (`SkyrimVR.esm` against the Creation Club files, VR-only
      plugins), with a rule for the expected differences; (3) a flat block counted in the defender's rule, which knows
      only VR blade contact; (4) the flat build untested since the fork, testing needs a Skyrim SE copy. Only once VR to
      VR is solid.
      2026-11-15: a flat rig, `Tools/Flat/flat-rig.ps1 up|down|status` and `Tools/Flat/deploy-flat-client.ps1`, a Mod Organizer instance of its own named by the `SKYRIM_FLAT_ROOT` user variable, Skyrim 1.7.104, DevBench on port 8922.
      The flat build starts, loads the world and connects to the test server, announcing its NPCs, at 60 fps (build 01b63b9). Its first connect crashed in `BSReadWriteLock` and its sound calls passed SE ids: both now take Anniversary Edition ids in the flat slot, the VR ids unchanged.
      Known on flat: the client reads keys only while its window is in front, and that now holds for DevBench's keys too.
      DevBench's keyboard was not ready because our focus hook took the input poll's first bytes before it; the hook now goes on at the first update, on top of DevBench's (build 6271913, rig: keys walk the flat player, refused on 01b63b9).
      Both rigs at once: `flat-rig.ps1 up` first, then `headless.ps1 up -AutoConnect`, which presses no F6 (the VR game takes F6 whatever window is in front).
      Mod Organizer runs once per PC unless given `--multiple`; both scripts add it only when another instance's runs, and `flat-rig.ps1 down` closes its own.
      A VR game beside the flat one wrote `tp_client_instance_2.log`, so the rig read a stale log; the log slot now belongs to one folder (6271913, rig: the VR game kept `tp_client.log`).
      2026-11-15 probe, one VR rig game and one flat rig game on one server (01b63b9, then 6271913), rig only, not seen in play:
        - both are let in; the server and both games warn that the plugins differ, and the VR game shows its banner;
        - each sees the other where it is, within a unit, 45 ms behind with 3 ms jitter; weapon drawn, equipping, running and the party leader's weather come through;
        - a flat sword hit landed on the VR player (`Defender's rule: a hit of 8 from player 1 lands`), with no blade check, as expected;
        - each game draws the other player's copy crouched, though neither is sneaking: the VR side's behaviour mods add variables to the human graph's list (`ConstructModdedDescriptor`), so the two games read each other's animation values in different slots; the same happens between two players with different behaviour mods; sending the variables by name would fix it;
        - the flat player's swing is not drawn in VR: the game refused `attackStart` on his copy (`ReplayDiag`), its target id unresolved there;
        - on flat, the VR player's appearance names a form from a VR-only plugin and 25 of her items are not found; 20 lock changes on VR-only references fail as errors;
        - NPCs: each side rolled other creatures for the same references (23 ghosts in VR, 36 on flat), carried by stand-ins; no crash, no error beyond those.
      Crouch fix written, not built (protocol change: both players update): a modded descriptor keeps the original graph's variables first, in the original order, with a placeholder where its graph lacks one, and its mod's own variables after them; a game whose list is not as long as the sender's applies only that shared part (`BehaviorVar.cpp`, `AnimationGraphDescriptor.h`, `TESObjectREFR.cpp`).
      Rig check to run: the same two games, the copies standing upright with a weapon drawn, and whether the flat swing then plays in VR (likely the same cause: its target arrives empty, but NPC attacks on player copies play with empty targets too).
      Open from the code: actions carry the owner's raw action, idle and target ids, not server ids, so they match only where both games load the same plugin at the same index; index 05 is `SkyrimVR.esm` in VR and the Fishing Creation Club file on flat.
      A behaviour mod's own variables keep one slot per name its replacer file lists (a placeholder where the graph lacks it), so their slots follow the file, not each game's graph; a short or empty list leaves the slots it lacks alone. Still open: two players whose replacer files differ but give lists of equal length would mix those extra slots.
      Not changed, to watch: in first person a modded human graph not yet patched gets the plain descriptor (`BehaviorVar::Patch`); in the probe the VR player was patched normally.
      The VR player's arms on flat, first version written, not built: the flat client stores the pose and poses the copy's arms, hands and weapon at the frame end (`VRBodySync::SetRemotePose`, `OnFrameEnd`, the three `ClearRemotePose`); on flat only remote players are posed (no NPC bodies, whose placement uses VR's physics); weapon physics, blade contact and nocked arrows stay VR only; the game's camera decides which copies are on screen (`Camera/CameraView.cpp`); the missing-pose warning now fires only for a player who had a pose.
      Unknowns for the rig: whether the game animates the copy again before it is drawn (a one-frame lag or flicker), the flattened bone array on Anniversary Edition (off on flat until measured, since a wrong offset would be written to; fingers keep the animation, and if the flat skin follows that array the arms may not move at all), skeleton mods that turn bone axes differently.
      2026-11-15 rig, builds 435c542 and fd3f66c (protocol change: client and server on FUS, flat rig; MGO not yet), not seen in play:
        - crouch: both copies stand normally with a weapon drawn (VR player's copy on flat in a sword-and-shield ready stance, flat player's copy in VR upright); crouched on 6271913;
        - flat swing in VR: 3 of 3 swings landed and none of the flat player's attacks was refused in VR; every one was refused on 6271913;
        - VR arms on flat: with the rig's headset held at standing height the flat copy's head stood 114 above its root and its hands matched the owner's to the decimal, but the body was not drawn at all; the flat log showed its spine with a rotation the renderer refuses (`rotation row 0.6752`); posing is off on flat again at its one entry (`InterpolationSystem.cpp`, fd3f66c), the rest of the code stays; next: find what corrupts that spine (instrumented build).
        - one rig start crashed in the third-party VRFpsStabilizer.dll while the save loaded (16:41:47); see "VR FPS Stabilizer crash at loading screens".
        - the default live suite on fd3f66c, for the slot order every VR player now uses: 26 of 39 ok in one pass; of the rest, re-run by name, knockdown, protected copy dies, body hold, world object, quest item copy, copy door race and NPC grace outdoors were ok (order-dependent the first time); one batch did not run (the stabilizer crash).
          Not ok, none traced to this change: PvP spell elements (the second spell hit for 40, the test wants 60: its last pass was 10-31, on the old install, so probably the new list's spell values; still red on 2026-11-20, on c8bc2c2 as on c852168), copy bleedout (ok, then no answer: the bot's recording lacked the get-up), load and door state (no answer both times: DevBench timed out while the game's main thread stalled; load did the same twice that morning on older builds), ref enable leader (no answer both times: the bot runs out of time in phase 3; last ok 11-01, old install).
          Not run on an older build, so those last ones are unexplained rather than cleared.
      Seen on the way, not cross-play: the VR game sent 509 lock changes in ten minutes, 66 of them for one reference (20177CA), and did the same with no other player at 12:31.
      2026-11-17 study (read-only) of the full experience, sizes S/M/L:
        - VR body on flat (measure S, fix M–L): both builds hook the renderer's end, but on flat the frame is already submitted there; the bad spine looks like our rotations blended with the animation's. Needs a later hook point or posing through the animation's pose track, and the Anniversary Edition bone array measured.
        - Actions, idles and targets as server ids, not raw ids (S–M, protocol change, helps VR to VR too).
        - Combat (M once designed): flat applies every hit at once; a VR player's held hit can never be dropped by a flat parry (no pose, no weapon body). Owner decides block, parry window, stagger, power attacks, killmoves, and whether mixed PvP starts off.
        - Held flames and beams aim along the body on flat (VR-only aim hook, M); nocked arrows VR-only.
        - Plugins: a by-name list of expected differences (`SkyrimVR.esm`, the Creation Club files, VR-only mods) and a wider difference log than NPCs (S); a flat modlist (L, outside code).
        - Shipping (M): CI and releases are VR-only; the flat client accepts only 1.7.104.0 (`Code/client/main.cpp:12`); `VRConnectService`, `LauncherLinkService` and `SteamFriendsService` are VR-only (`World.cpp:75-79`), so a flat game started by the launcher would not join by itself; flat F6 joins only 127.0.0.1 (`DebugService.cpp`), in every build of ours.
        - Launcher (L, its own repo): a flat/VR choice at first start and a switch in its settings, with each mode's setup kept; about 20 files assume VR. Hosting and relay are unchanged if both clients share the protocol.
        - Smaller: give-up when downed needs both grips (flat waits out the timer), carried bodies differ, plugin cards and the siege meter have no flat screen, a flat player's map pauses their game (untested).
        - Testing: `live-check.py` needs a port and game argument and a short cross check (about 10–15 minutes a run).
      Decided 2026-11-17: two packages, the launcher downloading the chosen one; plugin differences warn, with a list of expected ones left out of the warning; the launcher keeps its name, its texts worded per mode; flat and VR players cannot hurt each other until the combat rules are designed (fighting NPCs together unaffected).
      Still open: the combat rules; when (a new feature, after the polishing phase).
      2026-11-17, actions as server ids (step 1): parked, no red. Rig on v1.9.81-22-gc0257cb2 (flat rig and VR rig, one server), not seen in play:
        - The DLC order differs: FUS loads Dragonborn at 02 and Dawnguard at 04, flat 1.7.104 the other way round; HearthFires is 03 in both. So a Dawnguard or Dragonborn form crosses as the wrong one.
        - Each player played Dawnguard's `IdleDialogueWelcomeHandGesture` on itself; a bot saw all three actions go out each way, its id naming a Dragonborn landscape record in the other game.
        - Yet the flat player's copy in VR raised its hand 30 units for it (55 for Skyrim.esm's `IdleWave`): the replay carries the idle's event name, and the game plays that when the idle id names nothing usable.
        - In the owner's VR play logs every refused replay had its action and idle resolved; none was refused over an id.
        - Still wrong, not shown in play: an action from a plugin at another index comes back empty (Dawnguard's Vampire Lord actions between flat and VR, the likeliest real red if anyone transforms); a target on another player's copy, or on the player, names another actor or none (an NPC's target 14 resolved to the receiving game's own player); an idle id that happens to name another idle plays that one.
        - Rig check: `Tools/Flat/cross-idle.py`, the copy's hand rise against a wave from Skyrim.esm; only the flat-to-VR half runs, since DevBench's Papyrus on flat has no NetImmerse functions to read node positions.
      2026-11-17, no damage between a flat and a VR player (step 2, the owner's decision; a protocol change: every player and the server need the same new build). Build v1.9.81-22-gc0257cb2-dirty.01ee381 on FUS (client and server) and the flat rig; MGO not yet. Rig green, not seen in play:
        - `Tools/Flat/cross-pvp.py` 2 of 2: a Fireball each way took no health (the attacker logs `PvP: no hit between this player and copy ...: its player plays ...`).
        - `live-pvp-spell-perks` ok: two VR players still hurt each other.
        - A bot started with `--flat` hit the VR player with a spell and a weapon; the VR game took neither (`PvP: a hit of 30 from player 4 not taken`).
        - Each game says when connecting whether it is flat (`AuthenticationRequest.IsFlat`); the server's player list names the flat players (`NotifyPlayerList.FlatPlayers`), and a party kick now sends the full list, the kicked player still in it.
        - One rule, `PvpRules`: two players may hurt each other when the server's PvP is on, never when one plays flat and the other VR. Every check that read the PvP setting asks it: a hit sent by the attacker, another player's hit landing here (replayed arrows included), a spell's damage and a remote caster's effects. The defender also drops a relayed hit from a player it may not fight. Heals, buffs and fights against NPCs are unchanged.
        - Red on 391a228 (both rigs, the owner's server has PvP on): the flat player's Fireball took 65 health from the VR player, the VR player's 98 from the flat player (`Tools/Flat/cross-pvp.py`).
        - Not covered by the rig check: an arrow between the two (the defender's own game decides it), melee swings.
        - Seen on the way, not changed: a spell with any restore-health effect counts as healing, so its damage effects pass every PvP check.
      2026-11-17, the VR player's body on flat (step 3), measured on a flat build with a TEMPORARY probe (flat rig only, not seen in play):
        - With the VR rig's headset at standing height, the posed copy is drawn on flat; the spine stayed a true rotation in every sample, so the 11-15 "body not drawn" did not come back.
        - With the VR hands held above the head, the flat copy raises both arms when its bones' world transforms are written; written as locals alone the animation wins.
        - Each next frame the game puts the animation's transforms back and ours are written again at the frame end: a one-frame lag or flicker is possible and only play or a frame-timed capture can show it.
        - The flat bone array (needed for fingers) is at `BSFlattenedBoneTree`+0x130, its count at +0x128; still off on flat.
        - Why the 11-15 "body not drawn" did not come back is not known. Candidates: the animation-slot fix since then, or the headset's height in that run. If it comes back in play, the probe's numbers above are the reference (spine rows 1.000, world back to parent times local each frame).
      2026-11-17, the VR player's arms on flat, posing on for good (InterpolationSystem calls `SetRemotePose` on flat too; the probe removed). Build v1.9.81-22-gc0257cb2-dirty.fd913d1 on FUS (client and server, same protocol as 01ee381) and the flat rig; rig green, not seen in play:
        - `Tools/Flat/cross-pose.py`: the VR player's weapon sheathed and hands raised from the sides to above the head at 1 m/s; the flat copy's raised arms changed 19.9% of the picture above its head, against 3.8% in the following second. RED without the change: 8.1% against 9.4% (the copy kept the animation's arms).
        - On flat only another player's copy is posed; an NPC body's pose stays unused there. A knocked-down remote player in its ragdoll is still posed, as in VR.
        - Still open, each its own item: a one-frame lag or flicker (the game puts the animation back each frame and ours is written at the frame end; only play or a frame-timed capture shows it); fingers through the flat bone array; the copy keeps the VR player's body size (`HasScale`), as in VR.
      State on 2026-11-17 at the stop: steps 2 and 3 uncommitted, fd913d1 on FUS, MGO and the flat rig; next, the flicker check and fingers on flat, then step 4 (the plugin rule).
      2026-11-18, the flicker check of the VR player's pose on flat (rig only, flat fd913d1 and VR 4932966, not seen in play):
        - `Tools/Flat/cross-pose.py --frames 30`: 30 pictures of the flat copy at no fixed moment, the VR hands held above the head. None showed the game's own stance, and the flat game posed the copy at every frame end in that time.
        - The pictures differ among themselves: 19 with the elbows bent, 9 with the arms straight up, 2 bent forward at the waist. The VR rig's own sender logged 12 to 26 bone steps of 45 degrees or more per 30 s (`PoseFlipDiag: local player 14`), up to 180 degrees at the head and an upper arm: the rig's synthetic controllers flip its VR body, and the copy shows those poses as sent.
        - About twice in 10 s the flat game leaves the copy unposed for one frame end, its bone check refusing a bone (`has a bone the renderer cannot use`). The line now names that bone: on b0e8a40 the right upper arm (a rotation row 1.10) and the left hand (rows 1.05, 1.31, 0.61, scale 0.85), so a bone's world is sometimes a blend of two rotations, not a rotation. Same rate before the fingers change; cause not looked at.
        - Limits: 30 frames rule out a pose dropped every other or every third frame, not one dropped now and then. No picture of the copy unposed can be made beside them: DevBench's free camera also drives the game's view check. `--frames` now judges by the flat game's own count of unposed frame ends; not run in that form yet.
      2026-11-18, fingers on flat (build v1.9.81-22-gc0257cb2-dirty.b0e8a40, flat client on the flat rig, client on FUS, same protocol; MGO not updated; rig only, not seen in play):
        - The flat bone array is read at `BSFlattenedBoneTree`+0x130 with its count at +0x128, with VR's plausibility check; the copy's fingers and flattened bones are then posed as on VR.
        - `Tools/Flat/cross-pose.py --fingers`: RED on fd913d1 (`no usable flattened bone array`, `finger bones not found`), green on b0e8a40. A close picture of the copy's right hand shows the fingers changed from the animation's to the VR hand's.
        - The rig's controllers cannot curl the VR player's fingers (no button, touch or trigger axis moved them), so a closing hand on flat is not tested; only a real VR player can show it.
        - Reviewed 2026-11-18 evening: no fault in the C++. The checks could pass without measuring: `--frames` passed on a copy never posed (no unposed count is written then), `--fingers` passed on missing warnings alone. Now `--frames` also needs the flat game's posed-copy lines in that time, and `--fingers` needs a new one-time "fingers posed" line from the flat game and no "local finger bones not found" from the VR game. The bone warning says "rotation columns" (what it measures). Built in 1ce3164 (the menu lane's build from the shared tree): client on FUS and MGO, flat client on the flat rig. Both checks still to run once, when nobody plays.
      State on 2026-11-18 at the stop: b0e8a40 built and deployed (flat rig, FUS client), uncommitted; next, the reviewer on today's changes, then step 4 (the plugin rule).
      2026-11-18, flat packaging (step 6). Build v1.9.81-22-gc0257cb2-dirty.fabd6b3 on FUS (client and server) and the flat rig; MGO not yet; rig only, no real install from a zip yet:
        - The flat client is `urSovngardeSE.exe` (product name urSovngarde, described as the Skyrim Special Edition co-op); `SkyrimTogether.exe` is upstream's program. The rig scripts, `update.ps1`, `setup-connect.ps1` and `collect-logs.ps1` know the new name, and the old one where a folder may still hold it.
        - `make-release.ps1 -Flat -ClientFolder <flat client folder>` makes `urSovngarde-SE-<version>.zip` ("urSovngarde SE", "urSovngarde SE mod", "Server") and `-update.zip` (exe and pdb). The full SE zip has no pdb, so it stays smaller than VR's (about 170 MB against 175 MB compressed on fabd6b3; a first count of 186 MB for VR included old builds set aside in the FUS folder, which the script now leaves out), and launchers before this change still pick the VR zip as the biggest. The release workflow builds both and fails if the SE zip is not smaller.
        - Rig: the renamed client starts under Mod Organizer, loads the start save and connects; with the VR rig on the same server `Tools/Flat/cross-pvp.py` passed 2 of 2.
        - Seen once, not the rename: the first flat rig start timed out because loading the start save became a new game (the Helgen cart, the game's new-game message and never a save load); the next start loaded it normally.
        - The launcher's install of the local SE zip (its own repo, test folders only): into a Mod Organizer set up for Skyrim Special Edition (531 files, mod "urSovngarde SE" ticked, SkyrimTogether.esp enabled, executable "urSovngarde SE") and into a plain game folder; it reads the same build and protocol from urSovngardeSE.exe as from VR's exe; a VR zip into a flat setup and the reverse are refused before anything is written.
        - A join through the launcher in flat mode, rig only: the launcher (flat mode, connect automatically on) wrote `%LOCALAPPDATA%\SkyrimTogetherSE\connect.txt` as address, an empty password line and `autoconnect=on`. The flat game started with `flat-rig.ps1 up -KeepConnect` connected by itself from that file to the test server (e850fea, same protocol). The launcher's own reader then saw it connected and read the build from urSovngardeSE.exe.
        - Not done: the launcher starting the flat game itself (the rig's Mod Organizer is set up by hand); a join by a friend's code through the relay on flat; the READMEs in the SE zip still speak of VR; no tag has built the SE zips on GitHub yet.
      2026-11-18 evening: build v1.9.81-22-gc0257cb2-dirty.fdb6f08 (same protocol 2573329c, made from the shared tree) is on FUS and MGO, client and server, so MGO now carries steps 2 and 3, the fingers and the rest above; the flat rig keeps fabd6b3. Not seen in play.
      2026-11-18, each game's own plugins left out of the NPC-plugin warning (step 4, the owner's 11-17 decision; server only, no protocol change). Server v1.9.81-22-gc0257cb2-dirty.c6a0f4e on FUS (after the reviewer's fixes: the pair rule in `PluginRules::FilterForPair` with same-game tests, the server's "left out" line only beside a warning sent, the check reading only lines after each game's newest connection); MGO's server not yet; rig only, not seen in play:
        - Between a flat and a VR player the server leaves out SkyrimVR.esm on the VR side and flat Skyrim's free Creation Club files on the flat side (`_ResourcePack.esl`, Fishing, Saints & Seducers, Rare Curios, Survival Mode), and logs what it left out. Between two players of the same game every difference stays, so a VR player's ported Creation Club file still warns. The rule is its own file, `Code/server/PluginRules.*`, with unit tests (`Code/tests/plugin_rules.cpp`).
        - `Tools/Flat/cross-plugins.py`: RED on the server before (19:14 run: the warning named SkyrimVR.esm, Fishing and Saints & Seducers; the flat player was told "only you have" the two Creation Club files), green on 6d203b3 and again on c6a0f4e, 4 of 4 each (the flat player sees "31 only there, 0 only here", the VR player "0 only there, 31 only here", the server names what it left out).
        - The VR rig's FUS mods still warn, as they should: a flat player needs the same NPC mods. A flat modlist is still open (the owner's call).
- [ ] **SkyrimNet with the mod** (low priority; an MGO player asked 2026-10-23 whether both work together). Not started.
      SkyrimNet (AI dialogue for NPCs; MGO's optional "AI and Speech" section, beta 24, off in the host's profile) runs
      on its own in each game. Its lines play through the game's audio manager, not the `SpeakSound` call we sync, so
      the other player never hears them. Its AI packages (follow, wait, walk up to talk) fight our position sync on
      copies, since copies run their own AI. It likely takes the other player's character for an NPC (UNVERIFIED).
      Never run together with the mod. Everything below runs only when `SkyrimNet.esp` is loaded.
      - Step 1, no protocol change: put the other player's character and every copy the other game owns in
        `SkyrimNet_ActorBlacklistFaction` (SkyrimNet's own filter: no talk, memories or actions), and take an NPC out
        when this game becomes its owner. Our faction sync must not send that faction, and `Actor::SetFactions` clears
        every faction before applying the owner's, so it is put back after. Each player then talks only to the NPCs
        their own game runs. Setup note for MGO players: only one of the games runs SkyrimNet's Game Master.
      - Step 2: `PublicRegisterEventCallback("dialogue", ...)` (SkyrimNet's `CppAPI/PublicAPI.h`; it runs on
        SkyrimNet's threads, so queue the work to the game thread) gives each line's text and speaker. Send it as a
        subtitle (`SubtitleRequest`) so the other player reads it on their copy, and hide it on a timer, since no voice
        line ends it there. Maybe also `RegisterDialogue` in the other game so both NPCs remember it (UNVERIFIED: it
        may make that NPC answer).
      - Not planned: the voice itself (SkyrimNet has no call to speak a given text, and capturing its audio is fragile
        and a protocol change), and actions on NPCs the other game runs (an ownership handover that fights the party
        leader rule).
      - Testing needs SkyrimNet set up on both PCs, with an OpenRouter key and credit; the rig has no SkyrimNet.
