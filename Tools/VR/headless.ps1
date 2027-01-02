# Runs the real game with nobody in the headset, for tests a bot alone cannot do.
#
#   powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 up        # SteamVR (null headset), server, game, last save, connected
#   powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 up -NoConnect   # the same without a server: the game alone
#   powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 up -ListServer  # the server in a mod's connect file, not connected yet: live-connect-default
#   powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 up -LeftHanded  # the game runs left-handed for this run: live-weapon-grip-left
#   powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 up -WithPlayer  # a player in the headset joins a rig game that leads (Tools\VR\play-together.py follows them)
#   powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 status
#   powershell -ExecutionPolicy Bypass -File Tools\VR\headless.ps1 down      # quit the game, stop what 'up' started, headset setting off
#
# First done by hand on 2026-10-01; this is those steps, in the order that worked. What it relies on:
#   - SteamVR's 'null' driver with two virtual controllers (the SkyrimVR Devkit's source, built and copied in by hand).
#     Valve's stock null driver has no controllers, and skyrimvrtools.dll crashes six seconds after a load without them.
#     A SteamVR update puts Valve's back: 'up' then copies the Devkit's build back from its spare (Confirm-ControllerDriver).
#     Controllers SteamVR turned off for being idle count as none, so 'up' also keeps them on for the run.
#     The driver is only active while a 'driver_null' block is in steamvr.vrsettings, which 'up' adds and 'down' removes.
#     SteamVR must be closed for either, because it rewrites that file when it exits.
#   - DevBench (an SKSE plugin, http://127.0.0.1:8921) to load the save and to quit.
#   - The client connecting by itself five seconds after a load (%LOCALAPPDATA%\SkyrimTogetherVR\connect.txt).
#
# 'down' closes SteamVR by force, because it ignores a polite close.
# It never touches the player's own Mod Organizer; it closes only one of this instance that a rig run started with --multiple.

param(
    [Parameter(Position = 0)][ValidateSet('up', 'down', 'status')][string]$Action = 'status',
    [string]$Save = '',                 # a save name; empty loads the fixed rig save below, or the most recent one if it is gone
    [switch]$NoConnect,                 # no server and no waiting for a connection: the game alone, mod loaded
    [string]$MainMenuCommand = '',      # a console command run at the main menu instead of loading a save (e.g. 'cow VRPlayroom 29 -5'); use with -NoConnect
    [string]$ServerAddress = '',        # address:port of a test server elsewhere: this one is joined and no local server starts
    [string]$ServerPassword = '',       # that server's password; it goes only into the connect file, which "down" puts back
    [switch]$Twin,                      # the game starts through two-games-anchor.py, which can start a second one (two-games.py)
    [switch]$AutoConnect,               # the launcher's "connect automatically" setting on: the game connects by itself, F6 is not pressed
    [switch]$ListServer,                # the player has no connect file: the test server is in a mod's, and the script connects
    [switch]$LeftHanded,                # the game runs left-handed (bLeftHandedMode in the profile's skyrimprefs.ini); "down" puts the file back
    # A player plays the first game in the headset, in their own SteamVR; the rig's game is the second, connects first and leads the party.
    # "down" then quits only the rig's game and leaves SteamVR running.
    [switch]$WithPlayer,
    [string]$PlayerSave = '',           # with -WithPlayer: the save the player's game loads, from the profile they have selected; empty takes their newest
    [switch]$Rehearsal,                 # with -WithPlayer: nobody plays; SteamVR's null headset stands in for the player's, and "down" quits both games
    [int]$LoadTimeout = 180,
    # Seconds the game has to reach the main menu: MGO takes about five and a half minutes, FUS under three.
    [int]$MenuTimeout = 600,
    # Where the player is put once the save has loaded: the tests start outside Mistwatch (Tamriel, cell 34 -9).
    # The most recent save is wherever the player last played. Empty leaves the player where the save has them.
    [string]$StartCell = 'Tamriel 34 -9',
    # Another MO2 executable to start instead of Skyrim Together, e.g. 'SKSE' to see whether something happens
    # without the mod at all. Implies -NoConnect.
    [string]$Shortcut = ''
)

if ($Shortcut) { $NoConnect = $true }
# The game's process: the launcher's own, or the game itself when another executable starts it.
# The game runs inside the mod's program: urSovngarde.exe, SkyrimTogetherVR.exe before the rename of 2026-10-09.
$gameProcess = if ($Shortcut) { @('SkyrimVR') } else { @('urSovngarde', 'SkyrimTogetherVR') }
$gamePattern = '^(' + ($gameProcess -join '|') + ')$'

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'PcFolders.ps1')

$steamRoot = $env:SKYRIM_STEAM_ROOT
if (-not $steamRoot) { $steamRoot = Get-PcFolder 'steam' }
if (-not $steamRoot) {
    $steamRoot = (Get-ItemProperty -Path 'HKLM:\SOFTWARE\WOW6432Node\Valve\Steam' -ErrorAction SilentlyContinue).InstallPath
}
if (-not $steamRoot) { $steamRoot = 'C:\Program Files (x86)\Steam' }
$settingsPath = Join-Path $steamRoot 'config\steamvr.vrsettings'
$fusRoot = Get-FusRoot
if (-not $fusRoot) { throw 'FUS installation not found. Set SKYRIM_FUS_ROOT, or this PC''s folders on the hub.' }
$mo2 = Join-Path $fusRoot 'ModOrganizer.exe'
$mo2Ini = Join-Path $fusRoot 'ModOrganizer.ini'
# The MO2 entry that runs the mod's program, found by its program: the launcher renames its title ("urSovngarde"), never its program.
function Get-ModEntryTitle([string]$ini) {
    if (-not (Test-Path -LiteralPath $ini)) { return $null }
    $titles = @{}
    $entry = $null
    $inside = $false
    foreach ($line in Get-Content -LiteralPath $ini) {
        if ($line -match '^\[') { $inside = $line -eq '[customExecutables]'; continue }
        if (-not $inside -or $line -notmatch '^(\d+)\\(binary|title)=(.*)$') { continue }
        $index, $field, $value = $Matches[1], $Matches[2], $Matches[3]
        if ($field -eq 'title') { $titles[$index] = $value }
        elseif ($value -match '(^|[\\/])(urSovngarde|SkyrimTogetherVR)\.exe$') { $entry = $index }
    }
    if ($entry) { return $titles[$entry] }
    return $null
}
$mo2Shortcut = if ($Shortcut) { $Shortcut } else { Get-ModEntryTitle $mo2Ini }
if (-not $mo2Shortcut) { $mo2Shortcut = 'SkyrimTogetherVR' }
$release = (Resolve-Path (Join-Path $PSScriptRoot '..\..\build\windows\x64\release')).Path
$clientDir = Get-ClientFolder $fusRoot
$clientLog = Join-Path $clientDir 'logs\tp_client.log'
$stateFile = Join-Path $env:TEMP 'st-headless-state.json'
# The game plays in the player's own MO2 profile, so whatever it saves lands among the player's saves.
# A test autosave (going through a door) becomes the newest save, and the player's next "Continue" would load it.
# It also carries another character id, which hides the real saves from the Load menu.
# So the saves folder is copied aside before the game starts and put back exactly as it was once the game has gone.
# Whatever the test game wrote or changed is moved to saves-made-by-rig\<time>; whatever it overwrote comes back from the copy.
# A run that died before putting it back is put right by the next "up" or "down".
# The game starts in the profile MO2 has selected, so that is the one whose saves are protected.
function Get-SelectedProfileDir {
    if (Test-Path -LiteralPath $mo2Ini) {
        $selected = Select-String -LiteralPath $mo2Ini -Pattern '^selected_profile=(@ByteArray\()?(.+?)\)?$' | Select-Object -First 1
        if ($selected) { return Join-Path $fusRoot "profiles\$($selected.Matches[0].Groups[2].Value)" }
    }
    return Join-Path $fusRoot 'profiles\FUS RO DAH (Basic + Appearance + Gameplay)'
}
$selectedProfileDir = Get-SelectedProfileDir
function Set-ProfilePaths([string]$dir) {
    $script:profileDir = $dir
    $script:profileName = Split-Path -Leaf $dir
    $script:savesDir = Join-Path $dir 'saves'
    $script:savesCopy = Join-Path $dir 'saves-before-rig'
    $script:savesCopyDone = Join-Path $dir 'saves-before-rig.complete'
    $script:rigSaves = Join-Path $dir 'saves-made-by-rig'
    $script:ownRigSaves = Join-Path $dir 'saves-rig'
    $script:prefsFile = Join-Path $dir 'skyrimprefs.ini'
    $script:prefsCopy = Join-Path $dir 'skyrimprefs.ini.before-rig'
}
# "up" writes the protected profile's folder into the state file before it copies a save, and every later call takes it from there.
# Read anew from MO2, a profile switched after a run died would hide where that run put its saves aside.
# Once that profile was selected again, the saves made meanwhile would be moved away as the test game's.
$runState = $null
if (Test-Path -LiteralPath $stateFile) { try { $runState = Get-Content -LiteralPath $stateFile -Raw | ConvertFrom-Json } catch { } }
Set-ProfilePaths $(if ($runState -and $runState.profileDir) { $runState.profileDir } else { $selectedProfileDir })
$devbench = 'http://127.0.0.1:8921'

function Test-Running([string]$pattern) {
    return [bool](Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.ProcessName -match $pattern })
}

function Invoke-Tool([string]$tool, [hashtable]$body, [int]$timeout = 15, [string]$at = $devbench) {
    $json = $body | ConvertTo-Json -Compress -Depth 6
    return Invoke-RestMethod -Uri "$at/api/tool/$tool" -Method Post -ContentType 'application/json' -Body $json -TimeoutSec $timeout
}

function Get-Health([string]$at = $devbench) {
    try { return Invoke-RestMethod -Uri "$at/api/health" -TimeoutSec 3 } catch { return $null }
}

# Drivers that hang SteamVR's start next to the null driver, switched off for the run where the owner has no setting of their own.
# With activateMultipleDrivers, SteamVR 2.18.4 loads the PlayStation VR2 add-on again once the null headset is active, and that second cleanup never returns.
$driversOffForRun = @('driver_playstation_vr2')
# Which of them 'up' switched off, so that 'down' takes out those blocks and no others.
$driversOffMarker = Join-Path $env:TEMP 'urSovngarde-headless-drivers-off.txt'
# SteamVR turns controllers off after five minutes without a move (power.turnOffControllersTimeout, 300 s), and the rig's only move when a test moves them.
# A controller turned off has no hand role, and at the next save load PapyrusVR reads the pose of "no device" and crashes (skyrimvrtools.dll+0x71B5).
# So for the run the timeout is a day; the marker keeps the player's own setting ('none' when there was none) for 'down' to put back.
$controllersOffAfterForRun = 86400.0
$controllersOffMarker = Join-Path $env:TEMP 'urSovngarde-headless-controllers-timeout.txt'

# SteamVR's folder, where OpenVR says it is (it may sit in another Steam library), else under Steam.
function Get-SteamVrDir {
    $paths = Join-Path $env:LOCALAPPDATA 'openvr\openvrpaths.vrpath'
    if (Test-Path -LiteralPath $paths) {
        $runtime = @((Get-Content -LiteralPath $paths -Raw | ConvertFrom-Json).runtime) | Where-Object { $_ -and (Test-Path -LiteralPath $_) } | Select-Object -First 1
        if ($runtime) { return $runtime }
    }
    return Join-Path $steamRoot 'steamapps\common\SteamVR'
}

# True when a null driver file is the Devkit's build: only it adds the two virtual controllers, and it carries their serial.
function Test-ControllerDriver([string]$path) {
    if (-not (Test-Path -LiteralPath $path)) { return $false }
    return [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($path)).Contains('CTRL2Serial')
}

# The null driver with controllers in place before SteamVR starts.
# A SteamVR update puts Valve's stock driver back, which has none, and the game then crashes in skyrimvrtools.dll at its first load.
# The Devkit's build is kept beside it as driver_null.dll.devkit the first time 'up' sees it, and copied back after an update.
# Valve's file is kept aside with the date, so nothing is lost.
function Confirm-ControllerDriver {
    $driver = Join-Path (Get-SteamVrDir) 'drivers\null\bin\win64\driver_null.dll'
    $spare = "$driver.devkit"
    if (Test-ControllerDriver $driver) {
        if (-not (Test-ControllerDriver $spare)) { Copy-Item -LiteralPath $driver -Destination $spare -Force; Write-Host "Kept a spare of the null driver with controllers: $spare" }
        return
    }
    if (-not (Test-ControllerDriver $spare)) { throw "SteamVR's null driver has no controllers (Valve's own, put back by a SteamVR update?), and there is no spare at $spare. Copy the Devkit's built driver_null.dll in, then run 'up' again." }
    $aside = "$driver.valve-" + (Get-Date -Format 'yyyyMMdd-HHmmss')
    if (Test-Path -LiteralPath $driver) { Move-Item -LiteralPath $driver -Destination $aside }
    Copy-Item -LiteralPath $spare -Destination $driver
    Write-Host "SteamVR's null driver had no controllers (a SteamVR update?): the Devkit's build is back, Valve's kept as $(Split-Path -Leaf $aside)." -ForegroundColor Yellow
}

# The settings file is JSON that SteamVR writes itself; it is read and written whole, and only the rig's keys are touched.
function Set-NullDriver([bool]$on) {
    if (Test-Running '^(vrserver|vrmonitor|vrcompositor)$') { throw 'SteamVR is running; its settings cannot be changed until it is closed.' }
    $text = [System.IO.File]::ReadAllText($settingsPath)
    $settings = $text | ConvertFrom-Json
    $names = @($settings.PSObject.Properties.Name)
    $changed = $false
    if ($on) {
        $block = [pscustomobject]@{ enable = $true; windowWidth = 1280; windowHeight = 720; renderWidth = 1024; renderHeight = 1024; displayFrequency = 90.0 }
        if ($names -contains 'driver_null') { $settings.driver_null = $block } else { $settings | Add-Member -NotePropertyName 'driver_null' -NotePropertyValue $block }
        $changed = $true
        $added = @($driversOffForRun | Where-Object { $names -notcontains $_ })
        foreach ($name in $added) { $settings | Add-Member -NotePropertyName $name -NotePropertyValue ([pscustomobject]@{ enable = $false }) }
        if ($added.Count) { Set-Content -LiteralPath $driversOffMarker -Value $added }
        # A marker left by a run that died is kept: it still holds the player's setting, not the rig's.
        if ($names -notcontains 'power') { $settings | Add-Member -NotePropertyName 'power' -NotePropertyValue ([pscustomobject]@{}) }
        $own = $settings.power.PSObject.Properties['turnOffControllersTimeout']
        if (-not (Test-Path -LiteralPath $controllersOffMarker)) { Set-Content -LiteralPath $controllersOffMarker -Value $(if ($own) { $own.Value } else { 'none' }) }
        if ($own) { $settings.power.turnOffControllersTimeout = $controllersOffAfterForRun }
        else { $settings.power | Add-Member -NotePropertyName 'turnOffControllersTimeout' -NotePropertyValue $controllersOffAfterForRun }
    }
    else {
        if ($names -contains 'driver_null') { $settings.PSObject.Properties.Remove('driver_null'); $changed = $true }
        if (Test-Path -LiteralPath $driversOffMarker) {
            foreach ($name in @(Get-Content -LiteralPath $driversOffMarker)) {
                if ($names -contains $name) { $settings.PSObject.Properties.Remove($name); $changed = $true }
            }
            Remove-Item -LiteralPath $driversOffMarker
        }
        if (Test-Path -LiteralPath $controllersOffMarker) {
            $was = (Get-Content -LiteralPath $controllersOffMarker -TotalCount 1).Trim()
            $power = $settings.PSObject.Properties['power']
            if ($power -and $was -eq 'none') {
                $power.Value.PSObject.Properties.Remove('turnOffControllersTimeout')
                # A power block that only held the rig's timeout goes with it.
                if (-not @($power.Value.PSObject.Properties).Count) { $settings.PSObject.Properties.Remove('power') }
            }
            elseif ($power) { $power.Value.turnOffControllersTimeout = [double]$was }
            $changed = $true
            Remove-Item -LiteralPath $controllersOffMarker
        }
    }
    if (-not $changed) { return }
    $out = $settings | ConvertTo-Json -Depth 20
    [System.IO.File]::WriteAllText($settingsPath, $out + "`n", (New-Object System.Text.UTF8Encoding($false)))
}

# A test that throws (a request timing out while the game is busy loading) counts as "not yet". With -NeedsGame the
# wait ends at once if the game has gone, instead of sitting out its timeout on a process that crashed.
# A save whose content is no longer all present asks at its load whether to go on, and the load waits for the answer.
# E, the activate key, answers yes.
function Confirm-LoadQuestion {
    try {
        if ((Invoke-Tool 'menu' @{ action = 'list' }).openMenus -contains 'MessageBoxMenu') {
            Invoke-Tool 'input' @{ action = 'down'; device = 'keyboard'; key = 'e'; maxHoldMs = 200; owner = 'headless' } | Out-Null
            Write-Host 'Answered the question the load asked.' -ForegroundColor Yellow
        }
    } catch { }
}

# With two games, -GamePid says which of them it needs.
function Wait-Until([scriptblock]$test, [int]$seconds, [string]$what, [switch]$NeedsGame, [int]$GamePid = 0) {
    $deadline = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $deadline) {
        $gameRuns = if ($GamePid) { [bool](Get-Process -Id $GamePid -ErrorAction SilentlyContinue) } else { Test-Running $gamePattern }
        if ($NeedsGame -and -not $gameRuns) {
            throw "The game closed while waiting for $what; see the newest crash log in Documents\My Games\Skyrim VR\SKSE."
        }
        $ok = $false
        try { $ok = [bool](& $test) } catch { $ok = $false }
        if ($ok) { return }
        Start-Sleep -Milliseconds 1500
    }
    throw "Timed out after $seconds s waiting for $what."
}

# Mod Organizer runs once per PC: a second start hands its shortcut to the first one started without --multiple, the only one that takes shortcuts.
# The Mod Organizers running, each with whether it is this instance's and whether it was started with --multiple.
function Get-Mo2Processes {
    $ownPath = [IO.Path]::GetFullPath($mo2)
    Get-CimInstance Win32_Process -Filter "Name='ModOrganizer.exe'" -ErrorAction SilentlyContinue | ForEach-Object {
        [pscustomobject]@{ Id = $_.ProcessId; Own = [bool]($_.ExecutablePath -and [IO.Path]::GetFullPath($_.ExecutablePath) -eq $ownPath); Multiple = [bool]($_.CommandLine -match '--multiple') }
    }
}

# One of this instance started with --multiple is a rig run's (a player never starts it that way): it takes no shortcut, and beside the player's own it would run the instance twice.
# So is one this run's start caused without --multiple: its pid is kept in the run's state as mo2Pids (Save-RigMo2Pids).
# A player's own is never in that list.
# Closed politely, and by force after 15 s.
function Get-RigMo2Pids {
    if (-not (Test-Path -LiteralPath $stateFile)) { return @() }
    try { return @((Get-Content -LiteralPath $stateFile -Raw | ConvertFrom-Json).mo2Pids | Where-Object { $_ }) } catch { return @() }
}

function Close-RigMo2 {
    $started = @(Get-RigMo2Pids)
    $rigMo2 = @(Get-Mo2Processes | Where-Object { $_.Own -and ($_.Multiple -or $started -contains $_.Id) })
    if ($rigMo2.Count -eq 0) { return }
    foreach ($entry in $rigMo2) { $process = Get-Process -Id $entry.Id -ErrorAction SilentlyContinue; if ($process) { $process.CloseMainWindow() | Out-Null } }
    # After the game, Root Builder clears the files it copied and rewrites its record; ended in the middle, the record is left empty.
    # An empty record makes Root Builder fail before every launch, so Mod Organizer starts nothing until it is moved aside.
    try { Wait-Until { -not ($rigMo2 | Where-Object { Get-Process -Id $_.Id -ErrorAction SilentlyContinue }) } 120 "the rig's Mod Organizer to close" }
    catch { $rigMo2 | ForEach-Object { Stop-Process -Id $_.Id -Force -ErrorAction SilentlyContinue } }
}

# Root Builder's record of the files it copied into the game folder, one per game version.
# An empty one (Mod Organizer ended while writing it) makes Root Builder fail before every launch: no game starts at all.
# Moved aside, Root Builder starts a fresh record at the next launch.
function Repair-RootBuilderRecord {
    $dataRoot = Join-Path $fusRoot 'plugins\data\RootBuilder'
    if (-not (Test-Path -LiteralPath $dataRoot)) { return }
    Get-ChildItem -LiteralPath $dataRoot -Recurse -Filter 'RootBuilderModData.json' -File | Where-Object { $_.Length -eq 0 } | ForEach-Object {
        $aside = '{0}.empty-{1}' -f $_.Name, (Get-Date -Format 'yyyyMMdd-HHmmss')
        Rename-Item -LiteralPath $_.FullName -NewName $aside
        Write-Host "Root Builder's record $($_.FullName) was empty (Mod Organizer ended while writing it); moved aside as $aside, so the game can start." -ForegroundColor Yellow
    }
}

# One more fact of the run in its state file, for "down" or a run that has to put this one right.
function Add-RunState([string]$name, $value) {
    $state = Get-Content -LiteralPath $stateFile -Raw | ConvertFrom-Json
    $state | Add-Member -NotePropertyName $name -NotePropertyValue $value -Force
    $state | ConvertTo-Json | Set-Content $stateFile
    $script:runState = $state
}

# The Mod Organizers of this instance a start caused: running a moment after it and not before, kept in the run's state for Close-RigMo2.
# With the player's own already open the shortcut goes to hers and nothing new stays, so it is not called then.
function Save-RigMo2Pids([int[]]$before) {
    $new = @()
    foreach ($attempt in 1..5) {
        Start-Sleep -Seconds 3
        $new = @(Get-Mo2Processes | Where-Object { $_.Own -and $before -notcontains $_.Id } | ForEach-Object { $_.Id })
        if ($new.Count -gt 0) { break }
    }
    if ($new.Count -eq 0) { return }
    Add-RunState 'mo2Pids' $new
    Write-Host "Mod Organizer started for the run: pid $($new -join ', '); it closes with the rig."
}

# Mod Organizer leaves plugin_loadcheck.tmp when it was ended while loading a plugin, and asks about that plugin at its next start.
# Nobody answers that question on the rig, so with no Mod Organizer of this instance running, the mark is removed: the plugin loads as usual.
function Clear-StalePluginCheck {
    $mark = Join-Path $fusRoot 'plugin_loadcheck.tmp'
    if (-not (Test-Path -LiteralPath $mark) -or @(Get-Mo2Processes | Where-Object { $_.Own }).Count -gt 0) { return }
    # The mark lists each plugin as it loads; the last one is the plugin it was loading when it was ended.
    $lastLoaded = @(Get-Content -LiteralPath $mark -ErrorAction SilentlyContinue | Where-Object { $_.Trim() }) | Select-Object -Last 1
    $plugin = if ($lastLoaded) { Split-Path -Leaf $lastLoaded.Trim() } else { '?' }
    Remove-Item -LiteralPath $mark -Force
    Write-Host "Mod Organizer was ended while loading its plugin '$plugin' last time; the question it would ask about it is cleared." -ForegroundColor Yellow
}

# The dialogs this instance's Mod Organizer shows, as "title: text and buttons" (its main window left out).
# They tell why the game did not start: a plugin error, a launch Windows refused.
# Every named element is read, since a dialog's text can be a text element or a plain pane.
function Get-Mo2Dialogs {
    Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
    $automation = [System.Windows.Automation.AutomationElement]
    $everything = [System.Windows.Automation.Condition]::TrueCondition
    $maxChars = 400
    foreach ($entry in @(Get-Mo2Processes | Where-Object { $_.Own })) {
        $ofProcess = New-Object System.Windows.Automation.PropertyCondition($automation::ProcessIdProperty, [int]$entry.Id)
        foreach ($window in $automation::RootElement.FindAll([System.Windows.Automation.TreeScope]::Children, $ofProcess)) {
            # The main window is titled "<game> - Mod Organizer v2.5.2"; its mod list would be read element by element.
            if ($window.Current.Name -match 'Mod Organizer v\d') { continue }
            $text = @($window.FindAll([System.Windows.Automation.TreeScope]::Descendants, $everything) | ForEach-Object { $_.Current.Name } | Where-Object { $_ }) -join ' / '
            if ($text) { "$($window.Current.Name): $($text.Substring(0, [Math]::Min($maxChars, $text.Length)))" }
        }
    }
}

# The wait for the game to start, which names what Mod Organizer shows when it runs out.
function Wait-GameStart {
    try { Wait-Until { Get-Health } 180 'DevBench to answer (the game to start)' }
    catch {
        $timeout = $_
        $dialogs = @(try { Get-Mo2Dialogs } catch { })
        if ($dialogs.Count -eq 0) { throw $timeout }
        throw "$($timeout.Exception.Message) Mod Organizer shows: $($dialogs -join ' | ')"
    }
}

# The rig's frame rate: SteamVR's null headset draws into a desktop window, so the game runs at the monitors' refresh
# rate (the fastest one), not at the headset's 90 Hz. HIGGS splits Havok's step by it: two steps a frame below 70 fps,
# as for the players near 45, and one above. A monitor left at 100 Hz makes a rig run that physics and timing tests
# cannot trust, so it is said before the run (and live-check keeps each run's frame rate in its history).
function Get-MonitorRates {
    Add-Type -AssemblyName System.Windows.Forms
    if (-not ('RigMonitorModes' -as [type])) {
        Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class RigMonitorModes
{
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    public struct DEVMODE
    {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmDeviceName;
        public short dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra;
        public int dmFields, dmPositionX, dmPositionY, dmDisplayOrientation, dmDisplayFixedOutput;
        public short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string dmFormName;
        public short dmLogPixels;
        public int dmBitsPerPel, dmPelsWidth, dmPelsHeight, dmDisplayFlags, dmDisplayFrequency;
    }
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    public static extern bool EnumDisplaySettings(string name, int mode, ref DEVMODE devmode);
    public static int RefreshRate(string device)
    {
        var d = new DEVMODE();
        d.dmSize = (short)Marshal.SizeOf(typeof(DEVMODE));
        return EnumDisplaySettings(device, -1, ref d) ? d.dmDisplayFrequency : 0;
    }
}
'@
    }
    foreach ($screen in [System.Windows.Forms.Screen]::AllScreens) {
        [pscustomobject]@{ Name = $screen.DeviceName; Hz = [RigMonitorModes]::RefreshRate($screen.DeviceName) }
    }
}

function Show-Status {
    $health = Get-Health
    $game = Test-Running $gamePattern
    $connected = 'unknown'
    if ($game -and (Test-Path $clientLog)) {
        # The last of the client's "Connected:" and "Disconnected from server" lines says which it is now.
        $last = Get-Content $clientLog -Tail 2000 | Select-String -Pattern '(Connected: the server accepted|Disconnected from server)' | Select-Object -Last 1
        if ($last) { $connected = $(if ($last.Matches[0].Groups[1].Value -like 'Connected*') { 'yes' } else { 'no' }) }
    }
    Write-Host ("game {0} | devbench {1} | connected {2} | SteamVR {3} | server {4}" -f `
        $(if ($game) { 'running' } else { 'not running' }), `
        $(if ($health) { "frame $($health.frame), $($health.lastLifecycle)" } else { 'no answer' }), `
        $connected, `
        $(if (Test-Running '^vrserver$') { 'running' } else { 'closed' }), `
        $(if (Test-Running '^(urSovngardeServer|SkyrimTogetherServer)$') { 'running' } else { 'stopped' }))
}

# The saves of a run that died are put back in the profile that run protected, before a new run protects the one MO2 has selected now.
# Every script that starts the game calls this, then writes the state file and copies the saves aside (Copy-SavesAside).
function Switch-ToSelectedProfile {
    if ($profileDir -eq $selectedProfileDir) { return }
    Restore-Saves
    if (Test-Path -LiteralPath $savesCopy) { throw "The saves of profile '$profileName' from an earlier run could not be put back ($savesCopy); not starting the game." }
    Set-ProfilePaths $selectedProfileDir
}

# The rig loads its save and quits the game through DevBench, so the game must start in a profile that has DevBench on.
# A player may play in one profile and keep another for the rig: each PC names its rig profile per install in its folders on the hub.
# That profile is selected for the run, and the player's selected_profile line is kept in ModOrganizer.ini.profile-before-rig.
# It is put back once Mod Organizer has closed, since Mod Organizer writes its settings when it closes.
$profileMark = "$mo2Ini.profile-before-rig"

function Test-DevBenchOn([string]$dir) {
    $list = Join-Path $dir 'modlist.txt'
    (Test-Path -LiteralPath $list) -and [bool](Select-String -LiteralPath $list -Pattern '^\+.*devbench' -Quiet)
}

function Test-OwnMo2Open { @(Get-Mo2Processes | Where-Object { $_.Own }).Count -gt 0 }

function Get-SelectedProfileLine { [regex]::Match([IO.File]::ReadAllText($mo2Ini), '(?m)^selected_profile=[^\r\n]*').Value }

function Set-SelectedProfileLine([string]$line) {
    $text = [regex]::Replace([IO.File]::ReadAllText($mo2Ini), '(?m)^selected_profile=[^\r\n]*', $line.Replace('$', '$$'))
    [IO.File]::WriteAllText($mo2Ini, $text, (New-Object System.Text.UTF8Encoding $false))
}

# This PC's rig profile for the install in use, from its folders on the hub: the named one that lies in this install's profiles folder.
function Get-NamedRigProfileDir {
    $profiles = [IO.Path]::GetFullPath((Join-Path $fusRoot 'profiles')).TrimEnd('\')
    foreach ($key in 'fusRigProfile', 'fus2RigProfile', 'mgoRigProfile') {
        $dir = Get-PcFolder $key
        if ($dir -and [IO.Path]::GetFullPath((Split-Path -Parent $dir)).TrimEnd('\') -eq $profiles) { return $dir }
    }
    return $null
}

# The profile the rig starts the game in: this PC's rig profile for the install, else the selected one when it has DevBench on, else the only profile that has it on.
function Get-RigProfileDir {
    $current = Split-Path -Leaf $selectedProfileDir
    $rig = Get-NamedRigProfileDir
    if ($rig) {
        if (-not (Test-Path -LiteralPath (Join-Path $rig 'modlist.txt'))) { throw "This PC's rig profile $rig (its folders on the hub) is not a Mod Organizer profile: it has no modlist.txt." }
        if (-not (Test-DevBenchOn $rig)) { throw "This PC's rig profile '$(Split-Path -Leaf $rig)' (its folders on the hub) has DevBench off: the rig needs DevBench to load its save." }
    }
    elseif (Test-DevBenchOn $selectedProfileDir) { return $selectedProfileDir }
    else {
        $withDevBench = @(Get-ChildItem -LiteralPath (Join-Path $fusRoot 'profiles') -Directory | Where-Object { Test-DevBenchOn $_.FullName })
        if ($withDevBench.Count -eq 0) { throw "Profile '$current' has DevBench off, and no other profile has it on: the rig needs DevBench to load its save." }
        if ($withDevBench.Count -gt 1) { throw "Profile '$current' has DevBench off, and several profiles have it on ($($withDevBench.Name -join ', ')): set this PC's rig profile on the hub (Jobs, the PC, Folders on this PC)." }
        $rig = $withDevBench[0].FullName
    }
    if ((Split-Path -Leaf $rig) -ne $current -and (Test-OwnMo2Open)) { throw "Mod Organizer is open in profile '$current': close it, so the rig can start the game in '$(Split-Path -Leaf $rig)'." }
    return $rig
}

# The rig's profile selected in Mod Organizer for the run, the player's choice kept first.
function Select-RigProfile([string]$dir) {
    $rigName = Split-Path -Leaf $dir
    $playerName = Split-Path -Leaf (Get-SelectedProfileDir)
    if ($playerName -eq $rigName) { return }
    if (Test-OwnMo2Open) { throw "Mod Organizer was opened in profile '$playerName' meanwhile: close it, so the rig can start the game in '$rigName'." }
    [IO.File]::WriteAllText($profileMark, (Get-SelectedProfileLine), (New-Object System.Text.UTF8Encoding $false))
    Set-SelectedProfileLine "selected_profile=@ByteArray($rigName)"
    Write-Host "The rig plays in profile '$rigName'; '$playerName' is selected again once Mod Organizer has closed."
}

# The player's profile selected again once no Mod Organizer of this instance runs; a run that died is put right by the next "up" or "down".
function Restore-SelectedProfile {
    if (-not (Test-Path -LiteralPath $profileMark)) { return }
    if (Test-OwnMo2Open) { Write-Host 'Mod Organizer is still open, so the rig''s profile is still selected; run "down" again once it has closed.' -ForegroundColor Red; return }
    $line = [IO.File]::ReadAllText($profileMark).Trim()
    if ($line -notmatch '^selected_profile=.') { Write-Host "The kept profile line in $profileMark is not one; Mod Organizer's profile is left as it is." -ForegroundColor Red; return }
    Set-SelectedProfileLine $line
    Remove-Item -LiteralPath $profileMark
    $script:selectedProfileDir = Get-SelectedProfileDir
    Write-Host "Mod Organizer's profile '$(Split-Path -Leaf $selectedProfileDir)' selected again."
}

function Copy-SavesAside {
    if (Test-Path -LiteralPath $savesCopy) { Restore-Saves }
    if (Test-Path -LiteralPath $savesCopy) { throw "The saves from an earlier run could not be put back ($savesCopy); not starting the game." }
    Remove-Item -LiteralPath $savesCopyDone -ErrorAction SilentlyContinue
    New-Item -ItemType Directory -Force -Path $savesCopy | Out-Null
    $files = @(Get-ChildItem -LiteralPath $savesDir -File)
    foreach ($f in $files) { Copy-Item -LiteralPath $f.FullName -Destination $savesCopy -Force }
    $copied = @(Get-ChildItem -LiteralPath $savesCopy -File)
    if ($copied.Count -ne $files.Count) { throw "Only $($copied.Count) of $($files.Count) saves were copied aside; not starting the game." }
    # Only a complete copy may ever be used to decide what the test game wrote.
    Set-Content -LiteralPath $savesCopyDone -Value $files.Count
    Write-Host "Saves of profile '$profileName' copied aside ($($files.Count) files); they are put back when the game is closed."
}

# The text of an ini file with one setting given a value: its own line changed, else a line added under its section, else the section added at the end.
function Set-IniValue([string]$text, [string]$section, [string]$name, [string]$value) {
    $line = [regex]"(?m)^$name[ \t]*=[^\r\n]*"
    if ($line.IsMatch($text)) { return $line.Replace($text, "$name=$value") }
    $header = [regex]"(?m)^\[$section\][^\r\n]*"
    if ($header.IsMatch($text)) { return $header.Replace($text, "`$0`r`n$name=$value", 1) }
    return $text + "`r`n[$section]`r`n$name=$value`r`n"
}

# "up -LeftHanded" keeps the profile's own skyrimprefs.ini beside it and sets left-handed mode; any "down" puts the copy back.
# A run cut short (the PC switched off) is put right by the next "down", as the saves are.
function Set-LeftHandedMode {
    if (-not (Test-Path -LiteralPath $prefsFile)) { throw "No skyrimprefs.ini in profile '$profileName'; cannot run left-handed." }
    if (-not (Test-Path -LiteralPath $prefsCopy)) { Copy-Item -LiteralPath $prefsFile -Destination $prefsCopy -Force }
    [IO.File]::WriteAllText($prefsFile, (Set-IniValue ([IO.File]::ReadAllText($prefsFile)) 'VRInput' 'bLeftHandedMode' '1'))
    Write-Host "Left-handed mode on in profile '$profileName' for this run; ""down"" puts its skyrimprefs.ini back."
}

# "up -WithPlayer" gives the rig's game its own settings in skyrimprefs.ini while that game starts: the game reads them then, and the player's game has read its own already.
# It draws smaller, and it never saves by itself: both games save into one folder, and autosaves have fixed names, so the rig's would replace the player's.
# The profile's own file is kept aside for the whole run, since the games write theirs back; "down" puts it back.
function Set-RigGamePrefs {
    if (-not (Test-Path -LiteralPath $prefsCopy)) { Copy-Item -LiteralPath $prefsFile -Destination $prefsCopy -Force }
    $text = Set-IniValue ([IO.File]::ReadAllText($prefsFile)) 'VRDisplay' 'fRenderTargetSizeMultiplier' $rigRenderScale
    foreach ($name in 'bSaveOnTravel', 'bSaveOnWait', 'bSaveOnRest', 'bSaveOnPause') { $text = Set-IniValue $text 'MAIN' $name '0' }
    [IO.File]::WriteAllText($prefsFile, $text)
}

function Restore-Prefs {
    if (-not (Test-Path -LiteralPath $prefsCopy)) { return }
    if (Test-Running '^(urSovngarde|SkyrimTogetherVR|SkyrimVR)$') { Write-Host 'The game is still running; skyrimprefs.ini NOT put back yet.' -ForegroundColor Red; return }
    Copy-Item -LiteralPath $prefsCopy -Destination $prefsFile -Force
    Remove-Item -LiteralPath $prefsCopy -Force
    Write-Host 'skyrimprefs.ini put back as it was.'
}

# A save that was only copied in for the run goes again; one a game saved over meanwhile is no copy any more, and is moved aside with the others.
function Remove-CopiedSave([string]$name, [string]$fromDir) {
    $copy = Get-Item -LiteralPath (Join-Path $savesDir $name) -ErrorAction SilentlyContinue
    $original = Get-Item -LiteralPath (Join-Path $fromDir $name) -ErrorAction SilentlyContinue
    if ($copy -and $original -and $copy.Length -eq $original.Length -and $copy.LastWriteTimeUtc -eq $original.LastWriteTimeUtc) { Remove-Item -LiteralPath $copy.FullName -Force }
}

function Restore-Saves {
    if (-not (Test-Path -LiteralPath $savesCopy)) { return }
    if (Test-Running '^(urSovngarde|SkyrimTogetherVR|SkyrimVR)$') { Write-Host 'The game is still running; saves NOT put back yet.' -ForegroundColor Red; return }
    if (-not (Test-Path -LiteralPath $savesCopyDone)) {
        # Copying aside stopped halfway, before the game was started: the saves were never touched.
        Remove-Item -LiteralPath $savesCopy -Recurse -Force
        Write-Host 'An incomplete copy of the saves was thrown away; the saves themselves were not touched.' -ForegroundColor Yellow
        return
    }
    $moved = 0; $restored = 0
    $quarantine = Join-Path $rigSaves (Get-Date -Format 'yyyyMMdd-HHmmss')
    $before = @{}
    foreach ($f in Get-ChildItem -LiteralPath $savesCopy -File) { $before[$f.Name] = $f }
    # A copy holding fewer files than were copied aside is no list of the saves: nothing is moved, and the copy stays for a person to look at.
    $expected = [int](Get-Content -LiteralPath $savesCopyDone -TotalCount 1)
    if ($before.Count -ne $expected) {
        Write-Host "The copy of the saves holds $($before.Count) of the $expected files copied aside; no save was moved, and the copy stays in $savesCopy." -ForegroundColor Red
        return
    }
    # The profile's own rig save was only copied in for the run: its copy goes, the original stays in saves-rig.
    if (Test-Path -LiteralPath $ownRigSaves) {
        foreach ($f in Get-ChildItem -LiteralPath $ownRigSaves -File) {
            if (-not $before[$f.Name]) { Remove-CopiedSave $f.Name $ownRigSaves }
        }
    }
    # So was the player's save of a run with a player (Copy-PlayerSave): the original stays in their own profile.
    foreach ($name in @($runState.copiedSaves | Where-Object { $_ })) {
        if (-not $before[$name]) { Remove-CopiedSave $name $runState.copiedFrom }
    }
    foreach ($f in Get-ChildItem -LiteralPath $savesDir -File) {
        $old = $before[$f.Name]
        if ($old -and $old.Length -eq $f.Length -and $old.LastWriteTimeUtc -eq $f.LastWriteTimeUtc) { continue }
        New-Item -ItemType Directory -Force -Path $quarantine | Out-Null
        Move-Item -LiteralPath $f.FullName -Destination $quarantine -Force
        $moved++
    }
    foreach ($name in $before.Keys) {
        if (-not (Test-Path -LiteralPath (Join-Path $savesDir $name))) {
            Copy-Item -LiteralPath $before[$name].FullName -Destination $savesDir -Force
            $restored++
        }
    }
    # The mark goes first: a copy whose removal stops halfway is then never taken for the whole list of saves again.
    Remove-Item -LiteralPath $savesCopyDone -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath $savesCopy -Recurse -Force
    if ($moved -or $restored) { Write-Host "Saves put back: $moved file(s) the test game wrote moved to $quarantine, $restored restored from the copy." -ForegroundColor Yellow }
    if ($moved -and $runState.withPlayer -and -not $runState.rehearsal) { Write-Host "The player's saves of this session are among them; none is in the profile they play in." -ForegroundColor Yellow }
    else { Write-Host 'Saves put back: the test game wrote nothing.' }
}

# The game connects by itself to whatever %LOCALAPPDATA%\SkyrimTogetherVR\connect.txt names, and that is the player's own file.
# If it names the public server, the test game would join the public server with the player's character.
# For the run it names the local test server (with -NoConnect too: then there is nothing to join).
# The player's file is put back by "down".
$connectFile = Join-Path $env:LOCALAPPDATA 'SkyrimTogetherVR\connect.txt'
$connectBackup = "$connectFile.before-rig"
# A mod's connect file: what MO2's Overwrite holds, the game sees in Data, so the mod list is not touched.
$listConnectFile = Join-Path $fusRoot 'overwrite\SKSE\Plugins\urSovngarde\connect.txt'

function Set-RigConnect {
    if (Test-Path -LiteralPath $connectBackup) { Restore-Connect }
    if (Test-Path -LiteralPath $connectFile) { Copy-Item -LiteralPath $connectFile -Destination $connectBackup -Force }
    else { Set-Content -LiteralPath $connectBackup -Value '' -NoNewline } # "there was none": removed again on restore
    $port = 10578
    $ini = Join-Path $release 'config\STServer.ini'
    if (Test-Path $ini) {
        $line = Select-String -LiteralPath $ini -Pattern '^\s*uPort\s*=\s*(\d+)' | Select-Object -First 1
        if ($line) { $port = [int]$line.Matches[0].Groups[1].Value }
    }
    New-Item -ItemType Directory -Force -Path (Split-Path $connectFile) | Out-Null
    $text = if ($ServerAddress) { $ServerAddress } else { "127.0.0.1:$port" }
    if ($ServerAddress -and $ServerPassword) { $text += "`r`n$ServerPassword" }
    if ($AutoConnect) { $text += "`r`nautoconnect=on" }
    if ($ListServer) {
        if (Test-Path -LiteralPath $listConnectFile) { throw "A connect file is already in Overwrite, and the rig does not replace it: $listConnectFile" }
        # By force: a read-only file left here would send the test game to the player's real server.
        if (Test-Path -LiteralPath $connectFile) { Remove-Item -LiteralPath $connectFile -Force }
        New-Item -ItemType Directory -Force -Path (Split-Path $listConnectFile) | Out-Null
        Set-Content -LiteralPath $listConnectFile -Value $text -Encoding ascii
        Write-Host "The player's connect file is aside, and the local test server (127.0.0.1:$port) is in a mod's for this run."
        return
    }
    Set-Content -LiteralPath $connectFile -Value $text -Encoding ascii
    Write-Host "Connect file set to the test server ($($text.Split("`r")[0])) for this run."
}

# The live scripts hit the player as another player does (live-copy, live-pvp-*), so the test server plays with PvP on.
# They also read the sync audit's lines in its log (live-audit-*, two-games-bugs.py), so the test server compares the games.
# The release folder's server is only the rig's and the bot tests'; the server writes its ini at its first start, with both off.
# An ini written before a setting existed does not hold it, so it is added there.
function Set-RigServerSettings {
    $ini = Join-Path $release 'config\STServer.ini'
    if (-not (Test-Path -LiteralPath $ini)) {
        Write-Host "No $ini yet: this first server start writes it with PvP and the sync audit off, and the next 'up' turns them on." -ForegroundColor Yellow
        return
    }
    $before = [IO.File]::ReadAllText($ini)
    $text = $before
    foreach ($name in 'bEnablePvp', 'bEnableSyncAudit') {
        if ($text -match "(?m)^$name=") { $text = $text -replace "(?m)^$name=[^\r\n]*", "$name=true" }
        else { $text = $text -replace '(?m)^\[Gameplay\][^\r\n]*', "`$0`r`n$name=true" }
    }
    if ($text -eq $before) { return }
    [IO.File]::WriteAllText($ini, $text)
    Write-Host 'The test server plays with PvP and the sync audit on, as the live scripts expect.'
}

function Restore-Connect {
    # Only a file naming this PC is the rig's. Nothing here may stop the player's own file coming back.
    $listServer = Get-Content -LiteralPath $listConnectFile -TotalCount 1 -ErrorAction SilentlyContinue
    if ($listServer -match '^127\.0\.0\.1:\d+$') { Remove-Item -LiteralPath (Split-Path $listConnectFile) -Recurse -Force -ErrorAction SilentlyContinue }
    if (-not (Test-Path -LiteralPath $connectBackup)) { return }
    if ((Get-Item -LiteralPath $connectBackup).Length -eq 0) { Remove-Item -LiteralPath $connectFile -ErrorAction SilentlyContinue }
    else { Copy-Item -LiteralPath $connectBackup -Destination $connectFile -Force }
    Remove-Item -LiteralPath $connectBackup -Force
    Write-Host 'Connect file put back as it was.'
}

function Write-RigQuit([string]$what) {
    $line = '{0} {1}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm:ss.fff'), $what
    Write-Host $line
    try { Add-Content -LiteralPath (Join-Path $clientDir 'logs\rig-quits.log') -Value $line } catch { }
}

# Whether a game is connected: in its session's part of its log (from its "Skyrim Together client, build" line), the last of
# "Connected: the server accepted" and "Disconnected from server" is the first.
function Test-Connected([string]$log) {
    $lines = @(Get-Content $log)
    $start = ($lines | Select-String -Pattern 'Skyrim Together client, build' | Select-Object -Last 1).LineNumber
    $last = $lines | Select-Object -Skip ([int]$start) | Select-String -Pattern '(Connected: the server accepted|Disconnected from server)' | Select-Object -Last 1
    [bool]($last -and $last.Matches[0].Groups[1].Value -like 'Connected*')
}

# The empty message box the game shows at the end of a load (SkyrimVR.exe+0x168507) is dropped by the client while the loading screen is up.
# Once it came a few milliseconds after (2026-10-03 11:18, loading STTest_Mistwatch), paused the game, and nobody was there to click it.
function Close-LeftMessageBox([string]$at = $devbench) {
    try {
        if ((Invoke-Tool 'menu' @{ action = 'list' } -at $at).openMenus -contains 'MessageBoxMenu') {
            Invoke-Tool 'menu' @{ action = 'close'; name = 'MessageBoxMenu' } -at $at | Out-Null
            Write-Host 'Closed a message box left open after the load.' -ForegroundColor Yellow
        }
    } catch { }
}

# ---- a player in the headset beside the rig's game (up -WithPlayer) ----
# The anchor (two-games-anchor.py) starts the player's game first, as SteamVR's scene application in their headset, and the rig's second, as an overlay.
# Both games need the two-game marker from their start: it lets the second one start, and gives each its own address library block.
$twoGamesMarker = Join-Path $env:LOCALAPPDATA 'SkyrimTogetherVR\two-games.on'
$secondGameAsk = Join-Path $env:TEMP 'two-games-second'
$rigDevbench = 'http://127.0.0.1:8922'
$rigClientLog = Join-Path $clientDir 'logs\tp_client_instance_2.log'
# Half the headset's size: two games share one graphics card, and nobody looks at the rig's picture.
$rigRenderScale = '0.5000'

# The rig's game gives way to the player's: a lower priority on the processor, and the graphics card's scheduler serves it after the player's (1 is below normal).
function Set-RigGameBelowPlayer([int]$processId) {
    $process = Get-Process -Id $processId
    $process.PriorityClass = 'BelowNormal'
    if (-not ('RigGpuPriority' -as [type])) {
        Add-Type -Name RigGpuPriority -Namespace '' -MemberDefinition '[DllImport("gdi32.dll")] public static extern int D3DKMTSetProcessSchedulingPriorityClass(System.IntPtr process, int priority);'
    }
    $status = [RigGpuPriority]::D3DKMTSetProcessSchedulingPriorityClass($process.Handle, 1)
    if ($status -ne 0) { Write-Host ("The rig's game keeps its priority on the graphics card: status 0x{0:X8}." -f $status) -ForegroundColor Yellow }
}

# The player's own character in the rig's profile: their newest save, or -PlayerSave, from the profile they play in, copied in once the saves are aside.
# Restore-Saves takes the copy out again; a save they make meanwhile goes to saves-made-by-rig, as every save the games write does.
function Copy-PlayerSave([string]$fromProfileDir) {
    $from = Join-Path $fromProfileDir 'saves'
    $save = if ($PlayerSave) { Get-Item -LiteralPath (Join-Path $from "$PlayerSave.ess") -ErrorAction SilentlyContinue }
            else { Get-ChildItem -LiteralPath $from -Filter '*.ess' -File | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1 }
    if (-not $save) { throw "No save $(if ($PlayerSave) { "'$PlayerSave' " })in $from for the player's game." }
    $copied = @()
    foreach ($f in Get-ChildItem -LiteralPath $from -File | Where-Object { $_.BaseName -eq $save.BaseName }) {
        if (Test-Path -LiteralPath (Join-Path $savesDir $f.Name)) { continue }
        Copy-Item -LiteralPath $f.FullName -Destination $savesDir
        $copied += $f.Name
    }
    Add-RunState 'copiedSaves' $copied
    Add-RunState 'copiedFrom' $from
    Write-Host "The player's game loads $($save.BaseName) from profile '$(Split-Path -Leaf $fromProfileDir)'."
    Write-Host "Every save made in this session, the player's too, goes to $rigSaves\<time> at ""down"", not to the profile they play in." -ForegroundColor Yellow
    return $save.BaseName
}

# The rig's game as the second one, beside the player's: asked of the anchor, drawn smaller, below the player's game in priority,
# then into the world and connected before the player's, so that it leads the party (the server makes the first player the leader).
function Start-RigBesidePlayer([int]$playerPid) {
    Set-RigGamePrefs
    New-Item -ItemType File -Force -Path $secondGameAsk | Out-Null
    $script:rigPid = $null
    Wait-Until { $script:rigPid = @(Get-Process $gameProcess -ErrorAction SilentlyContinue | Where-Object { $_.Id -ne $playerPid })[0].Id; [bool]$script:rigPid } 120 "the rig's game to start (see $env:TEMP\two-games-anchor.log)" -NeedsGame -GamePid $playerPid
    Add-RunState 'rigPid' $script:rigPid
    Set-RigGameBelowPlayer $script:rigPid
    Wait-Until { Get-Health $rigDevbench } 180 "the rig's game to answer on 8922" -NeedsGame -GamePid $script:rigPid
    Wait-Until { (Invoke-Tool 'menu' @{ action = 'list' } -at $rigDevbench).openMenus -contains 'Main Menu' } $MenuTimeout "the rig's game to reach the main menu" -NeedsGame -GamePid $script:rigPid
    # Both games have read it now: the profile's own file is in place again for anything that reads it later.
    Copy-Item -LiteralPath $prefsCopy -Destination $prefsFile -Force
    Invoke-Tool 'game' @{ action = 'load'; name = $Save } -at $rigDevbench | Out-Null
    Wait-Until { $h = Get-Health $rigDevbench; $h -and $h.lastLifecycle -eq 'postLoadGame' } $LoadTimeout "the rig's save to load" -NeedsGame -GamePid $script:rigPid
    Wait-Until { Close-LeftMessageBox $rigDevbench; Test-Connected $rigClientLog } 90 "the rig's game to connect" -NeedsGame -GamePid $script:rigPid
    Write-Host "The rig's game leads the party (pid $script:rigPid, DevBench 8922)."
}

# The player's game loads their save once the rig's leads, unless they loaded one themselves meanwhile; it connects by itself.
# In a rehearsal nobody is there to click away a message box left open after the load.
function Start-PlayerGame([string]$saveName, [int]$playerPid) {
    if ((Get-Health).lastLifecycle -eq 'postLoadGame') { Write-Host 'The player loaded a save of their own meanwhile.' -ForegroundColor Yellow }
    else {
        Wait-Until { (Invoke-Tool 'menu' @{ action = 'list' }).openMenus -contains 'Main Menu' } $MenuTimeout "the player's game to reach the main menu" -NeedsGame -GamePid $playerPid
        Invoke-Tool 'game' @{ action = 'load'; name = $saveName } | Out-Null
        Wait-Until { $h = Get-Health; $h -and $h.lastLifecycle -eq 'postLoadGame' } $LoadTimeout "the player's save to load" -NeedsGame -GamePid $playerPid
    }
    Wait-Until { if ($Rehearsal) { Close-LeftMessageBox }; Test-Connected $clientLog } 90 "the player's game to connect" -NeedsGame -GamePid $playerPid
}

# "down" of a run with a player quits the rig's game, the second one, by its process: the first is the player's.
function Stop-RigBesidePlayer([int]$rigPid) {
    if (-not $rigPid -or -not (Get-Process -Id $rigPid -ErrorAction SilentlyContinue)) { return }
    Write-RigQuit "the rig sent qqq to its game (pid $rigPid), beside the player's"
    try { Invoke-Tool 'console' @{ action = 'exec'; command = 'qqq' } 8 -at $rigDevbench | Out-Null } catch { }
    try { Wait-Until { -not (Get-Process -Id $rigPid -ErrorAction SilentlyContinue) } 40 "the rig's game to quit" }
    catch {
        Write-Host "The rig's game did not quit on its own; stopping it." -ForegroundColor Yellow
        Write-RigQuit "the rig's game did not quit on its own; the rig stopped it"
        Stop-Process -Id $rigPid -Force -ErrorAction SilentlyContinue
    }
}

# Quit the rig's game if it runs: the game's own quit first, a stop when it does not go.
function Stop-RigGame {
    if (-not (Test-Running $gamePattern)) { return }
    # The game's own quit. A kill would leave a crash report that reads like a real crash later.
    # Its time goes to logs\rig-quits.log beside the client's log, so that a crash block there can be matched to the rig's quit.
    Write-RigQuit 'the rig sent qqq to the game'
    try { Invoke-Tool 'console' @{ action = 'exec'; command = 'qqq' } 8 | Out-Null } catch { }
    try { Wait-Until { -not (Test-Running $gamePattern) } 40 'the game to quit' }
    catch {
        Write-Host 'The game did not quit on its own; stopping it.' -ForegroundColor Yellow
        Write-RigQuit 'the game did not quit on its own; the rig stopped it'
        Get-Process $gameProcess -ErrorAction SilentlyContinue | Stop-Process -Force
    }
}

function Stop-Everything {
    $state = $null
    if (Test-Path $stateFile) { $state = Get-Content $stateFile -Raw | ConvertFrom-Json }
    # The player's game is theirs to quit; until it has, everything else stays as it is. In a rehearsal nobody plays it, and it quits as a rig game does.
    $withPlayer = [bool]($state -and $state.withPlayer -and -not $state.rehearsal)
    if ($state -and $state.withPlayer) { Stop-RigBesidePlayer $state.rigPid }
    if ($withPlayer -and (Test-Running $gamePattern)) {
        Write-Host "The player's game is still running: quit it from its menu, then run ""down"" again. The server, the saves and the profile stay as they are until then." -ForegroundColor Yellow
        $script:downFailed = $true
        return
    }

    Stop-RigGame

    if ($state -and $state.startedServer) { Get-Process urSovngardeServer, SkyrimTogetherServer -ErrorAction SilentlyContinue | Stop-Process -Force }
    if (-not (Test-Running $gamePattern)) { Close-RigMo2 }
    # Mod Organizer started from its shortcut closes after the game, and writes its settings as it closes.
    if ((Test-Path -LiteralPath $profileMark) -and -not (Test-Running $gamePattern)) {
        try { Wait-Until { -not (Test-OwnMo2Open) } 30 'Mod Organizer to close' } catch { }
    }
    Restore-SelectedProfile

    # A game Mod Organizer was still starting when this began has appeared since: it goes too, or the saves stay aside.
    Stop-RigGame
    Restore-Saves
    if (-not (Test-Running $gamePattern)) { Restore-Connect }
    Restore-Prefs

    if ($state -and $state.markerMade -and -not (Test-Running $gamePattern)) { Remove-Item -LiteralPath $twoGamesMarker -ErrorAction SilentlyContinue }
    $settingOff = $false
    # SteamVR is the player's own, with their headset: it stays as it is.
    if ($withPlayer) { $settingOff = $true }
    else {
        # More than once if need be. SteamVR's parts restart one another: on 2026-10-02 a single pass left all five
        # running, the setting could not be removed, and the fake headset stayed switched on until somebody noticed.
        $closed = $false
        foreach ($attempt in 1..4) {
            foreach ($name in 'vrmonitor', 'vrstartup', 'vrdashboard', 'vrwebhelper', 'vrcompositor', 'vrserver', 'steamvr_room_setup') {
                Get-Process $name -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
            }
            Start-Sleep -Seconds 3
            if (-not (Test-Running '^(vrserver|vrmonitor|vrcompositor|vrdashboard|vrwebhelper|vrstartup)$')) {
                # Still gone a moment later, or it was only between two restarts.
                Start-Sleep -Seconds 3
                if (-not (Test-Running '^(vrserver|vrmonitor|vrcompositor|vrdashboard|vrwebhelper|vrstartup)$')) { $closed = $true; break }
            }
        }
        if (-not $closed) { Write-Host 'SteamVR is still running after four attempts to close it.' -ForegroundColor Red }

        try { Set-NullDriver $false; $settingOff = $true; Write-Host 'Headset setting off: the Quest starts normally again.' }
        catch { Write-Host "COULD NOT REMOVE the driver_null setting: $_" -ForegroundColor Red }
    }

    # Kept while the saves are still aside, so that the next "up" or "down" knows which profile they belong to.
    if (Test-Path -LiteralPath $savesCopy) { Write-Host "The saves of profile '$profileName' are still aside; run ""down"" again once the game has closed." -ForegroundColor Red }
    else { Remove-Item $stateFile -ErrorAction SilentlyContinue }
    if (-not $settingOff) {
        Write-Host 'THE FAKE HEADSET IS STILL SWITCHED ON. Close SteamVR and run "headless.ps1 down" again before playing.' -ForegroundColor Red
        $script:downFailed = $true
    }
}

if ($Action -eq 'status') { Show-Status; return }
if ($Action -eq 'down') { Stop-Everything; Show-Status; if ($script:downFailed) { exit 3 }; return }

# ---- up ----
if (Test-Running '^(urSovngarde|SkyrimTogetherVR|SkyrimVR)$') { throw 'The game is already running. If that is a real session, leave it alone; otherwise run "down" first.' }
if ($Rehearsal -and -not $WithPlayer) { throw '-Rehearsal goes with -WithPlayer.' }
if ($WithPlayer) {
    if ($LeftHanded -or $NoConnect -or $ListServer -or $MainMenuCommand -or $Shortcut) { throw '-WithPlayer takes none of -LeftHanded, -NoConnect, -ListServer, -MainMenuCommand, -Shortcut.' }
    # Nobody can press F6 for either game, and both games start through the anchor.
    $Twin = $true
    $AutoConnect = $true
}
# The player's own SteamVR with their headset: the rig's game joins it as an overlay and changes none of its settings.
$playersSteamVr = $WithPlayer -and -not $Rehearsal
if ($playersSteamVr) {
    if (-not (Test-Running '^vrserver$')) { throw 'SteamVR is not running: start it with the headset first, then run "up -WithPlayer".' }
}
else {
    if (Test-Running '^(vrserver|vrmonitor)$') { throw 'SteamVR is already running. If the headset is in use, leave it alone; otherwise close it first.' }
    Confirm-ControllerDriver
}

# A run with a player that died left the two-game marker, which lets a second game start: no game runs now, so it goes.
if ($runState -and $runState.markerMade) { Remove-Item -LiteralPath $twoGamesMarker -ErrorAction SilentlyContinue }
Restore-SelectedProfile
if (Test-Path -LiteralPath $profileMark) { throw 'The profile an earlier run selected could not be set back (Mod Organizer is open); not starting the game.' }
$rigProfileDir = Get-RigProfileDir
# The profile the player has selected, which their save comes from.
$playerProfileDir = $selectedProfileDir
$selectedProfileDir = $rigProfileDir
Switch-ToSelectedProfile

if (-not $WithPlayer) {
    $rates = @(Get-MonitorRates)
    $fastest = ($rates | Measure-Object -Property Hz -Maximum).Maximum
    Write-Host ('Monitors: ' + (($rates | ForEach-Object { '{0} {1} Hz' -f $_.Name, $_.Hz }) -join ', ') + "; the rig will run near $fastest fps.")
    if ($fastest -gt 60) {
        Write-Host "A monitor runs above 60 Hz: the game will run near $fastest fps with one physics step a frame, while the players run near 45 fps with two. Timing and physics results of this run do not stand for play; set the monitors to 60 Hz for those." -ForegroundColor Yellow
    }
}

$startedServer = $false
# The tests run on one fixed save per modlist, since the newest one changes with every play session and changes the results with it.
# The bot clones the player's equipment, and a save's effects (a cloak spell, a companion) can kill the bot's creatures.
# A profile's own rig save sits in its saves-rig folder, outside the player's saves, where it is never the newest one.
# "up" copies it in once the saves are aside, and "down" takes the copy out again (Restore-Saves).
# Without one, FUS's fixed save, which its saves folder holds; the newest save only when neither is there.
$ownRigSave = $null
if (-not $Save -and (Test-Path -LiteralPath $ownRigSaves)) {
    $ownRigSave = Get-ChildItem -LiteralPath $ownRigSaves -Filter '*.ess' -File | Select-Object -First 1
    if ($ownRigSave) {
        $Save = $ownRigSave.BaseName
        Write-Host "Loading this profile's rig save $Save from saves-rig (pass -Save to load another)."
    }
}
$rigSave = 'Save46_C232C981_0_517565656E20456D6D61_Tamriel_011038_20261011155852_30_1'
if (-not $Save -and (Test-Path -LiteralPath (Join-Path $savesDir "$rigSave.ess"))) {
    $Save = $rigSave
    Write-Host "Loading the rig's fixed save $rigSave (pass -Save to load another)."
}
# With a player the rig's game needs a character of its own: without a rig save, the newest of the rig's profile, chosen before the player's is copied in.
if ($WithPlayer -and -not $Save) {
    $newest = Get-ChildItem -LiteralPath $savesDir -Filter '*.ess' -File | Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
    if (-not $newest) { throw "Profile '$profileName' has no save for the rig's game." }
    $Save = $newest.BaseName
    Write-Host "The rig's game loads the newest save of profile '$profileName', $Save (pass -Save to load another)."
}
try {
    @{ startedServer = $false; save = $Save; startCell = $StartCell; profileDir = $profileDir; withPlayer = [bool]$WithPlayer; rehearsal = [bool]$Rehearsal } | ConvertTo-Json | Set-Content $stateFile
    Copy-SavesAside
    if ($LeftHanded) { Set-LeftHandedMode }
    if ($ownRigSave) {
        # The save and its script extender file, which share its name.
        Get-ChildItem -LiteralPath $ownRigSaves -File | Where-Object { $_.BaseName -eq $ownRigSave.BaseName } |
            ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $savesDir -Force }
    }
    if ($WithPlayer) {
        $playerSaveName = Copy-PlayerSave $playerProfileDir
        if ($playerSaveName -eq $Save) { Write-Host 'Both games load the same save: the two characters have the same name.' -ForegroundColor Yellow }
    }
    # Without the marker the second game closes at once, as it finds the first one's window.
    if ($Twin -and -not (Test-Path -LiteralPath $twoGamesMarker)) { New-Item -ItemType File -Force -Path $twoGamesMarker | Out-Null; Add-RunState 'markerMade' $true }
    Set-RigConnect

    if (-not $playersSteamVr) {
        Set-NullDriver $true
        Start-Process 'steam://rungameid/250820'
        # Steam can spend two minutes on install scripts before it starts SteamVR, as after an update of its common redistributables.
        Wait-Until { Test-Running '^vrserver$' } 240 'SteamVR to start'
        Start-Sleep -Seconds 12

        $vrLog = Join-Path $steamRoot 'logs\vrserver.txt'
        $loaded = Select-String -Path $vrLog -Pattern "Driver 'null' finished adding tracked device with serial number 'CTRL2Serial'" -Quiet
        if (-not $loaded) { throw "SteamVR is up, but the null driver did not add its controllers (see $vrLog). Is the built driver_null.dll still in place?" }
    }

    if (-not $NoConnect -and -not $ServerAddress -and -not (Test-Running '^(urSovngardeServer|SkyrimTogetherServer)$')) {
        Set-RigServerSettings
        Start-Process -FilePath (Join-Path $release 'urSovngardeServer.exe') -WorkingDirectory $release -WindowStyle Hidden
        $startedServer = $true
        Add-RunState 'startedServer' $true
        Start-Sleep -Seconds 4
    }

    # The player's own Mod Organizer is used as it is; with only another instance's running (the flat rig's), this one starts beside it.
    Close-RigMo2
    Select-RigProfile $rigProfileDir
    Clear-StalePluginCheck
    Repair-RootBuilderRecord
    $mo2Running = @(Get-Mo2Processes)
    $ownPrimary = @($mo2Running | Where-Object { $_.Own -and -not $_.Multiple })
    $mo2Options = if ($mo2Running.Count -gt 0 -and $ownPrimary.Count -eq 0) { '--multiple ' } else { '' }
    if ($Twin) {
        $python = (Get-Command python).Source
        $anchor = Join-Path $PSScriptRoot 'two-games-anchor.py'
        Start-Process -FilePath $mo2 -ArgumentList "${mo2Options}run `"$python`" -a `"$anchor`""
    }
    else { Start-Process -FilePath $mo2 -ArgumentList "${mo2Options}`"moshortcut://:$mo2Shortcut`"" }
    if ($ownPrimary.Count -eq 0) { Save-RigMo2Pids @($mo2Running | ForEach-Object { $_.Id }) }
    Wait-GameStart

    Wait-Until { (Invoke-Tool 'menu' @{ action = 'list' }).openMenus -contains 'Main Menu' } $MenuTimeout 'the main menu' -NeedsGame

    # The player's game waits at the main menu, having read skyrimprefs.ini, while the rig's starts, loads and connects first.
    if ($WithPlayer) {
        $playerPid = @(Get-Process $gameProcess -ErrorAction SilentlyContinue)[0].Id
        Add-RunState 'playerPid' $playerPid
        Start-RigBesidePlayer $playerPid
        Start-PlayerGame $playerSaveName $playerPid
        Write-Host "Up with a player: their game (pid $playerPid, DevBench 8921) joined the rig's (pid $script:rigPid, DevBench 8922). Next: python Tools\VR\play-together.py" -ForegroundColor Green
        Show-Status
        return
    }

    # A player's start-up command, as some setups run one at the main menu: the game is left where it takes it, not connected.
    if ($MainMenuCommand) {
        try { Invoke-Tool 'console' @{ action = 'exec'; command = $MainMenuCommand } | Out-Null } catch { Write-Host "The command gave no answer yet: $($_.Exception.Message)" }
        Start-Sleep -Seconds 30
        Write-Host "Up after '$MainMenuCommand' at the main menu; no save loaded, not connected." -ForegroundColor Green
        Show-Status
        return
    }

    if ($Save) { Invoke-Tool 'game' @{ action = 'load'; name = $Save } | Out-Null }
    else { Invoke-Tool 'game' @{ action = 'loadLast' } | Out-Null }
    Wait-Until { Confirm-LoadQuestion; $h = Get-Health; $h -and $h.lastLifecycle -eq 'postLoadGame' } $LoadTimeout 'the save to load' -NeedsGame

    if ($StartCell) {
        Start-Sleep -Seconds 3
        if ($StartCell -eq 'Tamriel 34 -9') {
            # Console travel can crash the game as it loads (VR_TODO, "Console travel"), and this is the rig's most run trip.
            # So it goes by Papyrus, to a persistent reference by Mistwatch. The fractions keep the offsets floats in PowerShell's JSON.
            # A long load holds DevBench's answer: a timeout here is no failure, the position below says whether the trip happened.
            $move = @{ action = 'call'; script = 'ObjectReference'; function = 'MoveTo'; self = @{ form = '0x14' }; args = @(@{ form = '0x4AFD9' }, -32.5, -911.5, 262.5, $false) }
            try { Invoke-Tool 'papyrus' $move | Out-Null } catch { Write-Host "MoveTo gave no answer yet: $($_.Exception.Message)" }
        } else {
            Invoke-Tool 'console' @{ action = 'exec'; command = "cow $StartCell" } | Out-Null
        }
        Start-Sleep -Seconds 3
        Wait-Until { -not ((Invoke-Tool 'menu' @{ action = 'list' }).openMenus -contains 'Loading Menu') } $LoadTimeout 'the start cell to load' -NeedsGame
        Start-Sleep -Seconds 5
        if ($StartCell -eq 'Tamriel 34 -9') {
            # With -AutoConnect the connection lands about now, and DevBench can drop a request while the game takes it in.
            $script:startY = $null
            Wait-Until { Confirm-LoadQuestion; $script:startY = (Invoke-Tool 'papyrus' @{ action = 'call'; script = 'ObjectReference'; function = 'GetPositionY'; self = @{ form = '0x14' } }).returned; $null -ne $script:startY } 60 'the player position' -NeedsGame
            $y = $script:startY
            if ([math]::Abs($y + 32896) -gt 600) { throw "The player is not at the start: y $y, wanted about -32896." }
        }
        Write-Host "Player put at the start: $StartCell"
    }

    if ($NoConnect) {
        Write-Host 'Up, not connected (no server was started).' -ForegroundColor Green
        Show-Status
        return
    }

    if ($ListServer) {
        Write-Host 'Up, not connected: the script presses F6.' -ForegroundColor Green
        Show-Status
        return
    }

    # Without the auto-connect setting the game connects only when F6 is pressed.
    # The client reads the key with GetAsyncKeyState, so it is pressed at the Windows level.
    # DevBench's keyboard input goes to the game's own input, which GetAsyncKeyState does not see.
    Start-Sleep -Seconds 6
    if (-not $AutoConnect) {
        if (-not ('RigKeys' -as [type])) {
            Add-Type -Name RigKeys -Namespace '' -MemberDefinition '[DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, System.UIntPtr extra);'
        }
        [RigKeys]::keybd_event(0x75, 0, 0, [UIntPtr]::Zero)
        Start-Sleep -Milliseconds 300
        [RigKeys]::keybd_event(0x75, 0, 2, [UIntPtr]::Zero)
        Write-Host 'Pressed F6 to connect.'
    }

    Wait-Until { Close-LeftMessageBox; Test-Connected $clientLog } 90 'the client to connect' -NeedsGame

    Write-Host 'Up.' -ForegroundColor Green
    Show-Status
}
catch {
    Write-Host "Failed: $_" -ForegroundColor Red
    Write-Host 'Cleaning up.' -ForegroundColor Yellow
    Stop-Everything
    exit 1
}
