# The desync suite

`desync-suite.py` plays: the real game and the bot act in one world while a scanner compares them every second, and it says what differs, when, and on which NPC.
`play.py` is what plays: a VR body (a headset at standing height that turns to steer, hands that aim, the trigger) and pictures from two views.

## Run it

Nobody playing, the test profile selected, the shader cache moved aside (see the rig's notes), then:

```
powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 up -AutoConnect
python Tools\VR\desync-suite.py --selftest            the scanner against planted mismatches, no game
python Tools\VR\desync-suite.py scanner-proof          the same on the real game; run this first
python Tools\VR\desync-suite.py --all --live           every test and the older live scripts
powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 down
```

The report is `build\desync\report.html`, kept up to date as tests run, with `results.json` and a folder per test: the bot's log and the pictures taken when something failed.

## What the scanner compares

The game (DevBench), the bot (what the server told it) and the client's log, which says which form is which server id (`Entity: local actor X has server id Y`, `New entity remotely managed`).

| Finding | Means | Fails the test |
| --- | --- | --- |
| `life-differs` | dead on one side, alive on the other, for 5 s | yes |
| `place-differs` | over 300 units apart (a body: 150) for 5 s | yes |
| `came-back` | dead in this game, then alive again | yes |
| `cannot-finish` | alive at no health for 5 s | yes |
| `missing-here` | the server has it alive near this player, this game has lost it, for 10 s | yes |
| `duplicate-player` | the other player drawn twice | yes |
| `player-place` | this player is over 400 units from where the other is told it is | yes |
| `game-ended` | the game was gone at the end of a test; it is brought up again | yes |
| `health-differs` | another health for 4 s | reported |
| `unknown-to-server` | near this player, alive, not known to the server, for 15 s | reported |
| `flicker`, `3d-blinks` | jumping away and back, or losing its body, again and again | reported |

## What it cannot see

There is one real game, so what only a second screen would show (a wrong animation on the other side) cannot be judged.
The bot has no VR body and no swing animation, its height comes from what it is told, and it does not take NPCs over when a game leaves.
Doors, levers and bridges come from the older live scripts (`--live`), whose verdicts are in the same report.

## The two-game test

An extra test, not part of `--all`: two real games on this PC, one server, each showing the other player's real body.
Everything it needs is off unless asked for: the marker file for the first three lines below, the variable `TWO_GAMES_SECOND`, set by the anchor, for the second game's SteamVR role.

```
powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 up -AutoConnect -Twin
python Tools\VR\two-games.py --minutes 10
powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 down            twice: the second puts the saves back
```

`up -Twin` makes the marker file `%LOCALAPPDATA%\SkyrimTogetherVR\two-games.on`, and `down` takes it away again.

Results are in `build\desync\two-games`: `watch.json` and a picture from each game; the script prints the rest.
On a server elsewhere, add `-ServerAddress <address:port> -ServerPassword <password>` to `up`: no local server starts, and the password goes only into the connect file, which `down` puts back.
That server has to be built from the same protocol: `Tools\VR\check-linux-build.ps1` builds for Debian 12, and `urSovngardeServer` and `libSTServer.so` go together.
Every minute one player walks for 5 seconds, and the script reports how far the other game's copy is behind.

| What stood in the way | What the test does |
| --- | --- |
| The game quits when it finds its own window | With the marker, it skips that check (`Two games: a second game may start on this PC`) |
| Every start through Mod Organizer remounts its virtual folder | `two-games-anchor.py` is started once by Mod Organizer and starts both games |
| Plugins keep the address library in one named shared block | With the marker, each game has its own block |
| Community Shaders lets one game at a time use its shader cache, and the other compiles every shader again | `two-games-anchor.py` gives the second game a copy of the cache, deleted at the end |
| SteamVR kills the running scene application when another connects (`Kill process ...: SkyrimVR because it didn't quit in time`) | The second game joins as an overlay (`Two games: this game joins SteamVR as an overlay`) |

What differs from play: the second game has no compositor pacing, so it runs at about 120 fps, and has no dashboard tab (`VRDashboard: CreateDashboardOverlay failed (17)`).
Both games load the same save, so both players are the same character.
It does not cover the relay (see `VR_TODO.md`).

`two-games-bugs.py [--until HH:MM] [test ...]` plays reported bugs on the two clients: `spells-baseline`, `spells`, `respawn`, `corpse`, `drops`, `reconnect-body`, `door`, `npc-animation`, `brawl`, `copy-health` (a copy's health lowered in its own game comes back to its owner's; the note says PASS or FAIL), `held` (an NPC the first game runs, knocked down and held in the second player's HIGGS hand: the second game takes it over, and both games draw its head in one place; PASS or FAIL for each step).
Results are in `build\desync\two-games-bugs`: `results.json`, `findings.txt` and pictures.
F6 reaches both games, so the game that should stay connected is suspended for a moment while the key is pressed.

## Cutscenes, walls, doors and levers

The two-game test also compares the placed objects near both players: doors, activators, furniture, movable statics, and whatever Skyrim.esm lets a script switch on or off.
A finding says what differs: shown or hidden, open, locked, how far destroyed, over 50 units apart, or a piece of a breaking wall in another place.
An object not drawn in one of the games is no finding. DynDOLOD's stand-ins and temporary references are left out.

`two-games-cutscene.py` plays a quest's cutscene in both games and compares every object after each stage:

```
python Tools\VR\two-games-cutscene.py MQ101DragonAttack --list                                its stages and scenes, no game
python Tools\VR\two-games-cutscene.py MQ101DragonAttack 10 15 20 --load --at 6CF54
python Tools\VR\two-games-cutscene.py MQ101DragonAttack 22 25 35 --load --at 6CF54 --join-after 35
```

- `--at` puts both players by a reference: only what is near both is compared.
- `--load` loads the last save first, so that what an earlier run broke is whole again.
- `--join-after` keeps the second game offline until that stage has run: does a player who joins late see what the scene changed?
- `--limit` is how long a stage's scenes may play before the comparison; a scene still playing then is named in the results, and its later changes show at the next stage.
- About 500 objects take 20 to 60 s to compare, for each stage.

Results are in `build\desync\two-games-cutscene\<quest>`: `results.json`, `findings.txt` and pictures from both games.
Every stage there was reached by `SetCurrentStageID`, which skips what the player did to get there: confirm a finding from a save made at that point before calling it a bug.
Loose things a scene lets fall (a pot, a plate) are dropped by each game's own physics and can lie in different places.

`two-games-helgen.py` plays the whole Helgen intro of Alternate Perspective (MGO) in both games, from the inn to the keep, with no stage set by hand:

```
$env:SKYRIM_FUS_ROOT='C:\MGO'; & Tools\VR\headless.ps1 up -AutoConnect -Twin -StartCell ''
python Tools\VR\two-games-helgen.py [--until ride]
```

It checks that the riders live and stay seated, that the dragon flies and that the keep's scene plays in both games; a check that fails for an open item of `VR_TODO.md` reads `OPEN`.
The second game takes about 6 minutes to start, the intro 9 more. Results are in `build\desync\two-games-helgen`.

## Adding a test

A function `t_name(r)` in `desync-suite.py`, listed in `TESTS` and `ORDER`, with `r.spawn`, `r.kill`, `r.bot.send`, `r.expect` and `r.picture`; the scanner runs by itself.
A new finding goes in `Judge` and gets a planted case in `selftest`.
