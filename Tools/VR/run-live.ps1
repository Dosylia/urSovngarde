# The default suite in one go: the game brought up with nobody in the headset, the scripts of live-check.py's ALL run
# against it, one table per game session, and the game taken down again whatever happened.
#
#   powershell -ExecutionPolicy Bypass -File Tools\VR\run-live.ps1                  # all of them, in live-check.py's order
#   powershell -ExecutionPolicy Bypass -File Tools\VR\run-live.ps1 live-copy live-npc
#   powershell -ExecutionPolicy Bypass -File Tools\VR\run-live.ps1 -Batch 0         # one game for the whole run
#   powershell -ExecutionPolicy Bypass -File Tools\VR\run-live.ps1 -Batch 6         # a fresh game every 6 scripts
#
# A fresh game is started when the scripts have loaded enough areas (rig_batches.py), not after a number of scripts.
# The FUS modlist grows the game with every loading screen -- DynDOLOD DLL NG Alpha-32 leaves twelve threads behind per
# load, and the process gains about 0.4 GB per round trip, connected or not (measured 2026-10-03) -- and one game for
# the whole suite froze in the game's own allocator, and crashed in the AMD driver.
# It takes over the screen while it runs, and the away scripts move the player through loading screens. Nothing is saved.

[CmdletBinding(PositionalBinding = $false)]
param(
    [int]$Batch = -1,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Scripts
)

$ErrorActionPreference = 'Stop'
$headless = Join-Path $PSScriptRoot 'headless.ps1'
$check = Join-Path $PSScriptRoot 'live-check.py'

if (-not $Scripts -or $Scripts.Count -eq 0) { $Scripts = @(& python $check --list | Where-Object { $_ }) }

# Each session is one line of script names.
if ($Batch -lt 0) { $sessions = @(& python $check --sessions @Scripts | Where-Object { $_ }) }
elseif ($Batch -eq 0) { $sessions = @($Scripts -join ' ') }
else {
    $sessions = @()
    for ($i = 0; $i -lt $Scripts.Count; $i += $Batch) { $sessions += $Scripts[$i..([Math]::Min($i + $Batch, $Scripts.Count) - 1)] -join ' ' }
}

$code = 0
for ($i = 0; $i -lt $sessions.Count; $i++) {
    $these = @($sessions[$i] -split ' ')
    Write-Host ("Session {0} of {1}: {2}" -f ($i + 1), $sessions.Count, ($these -join ' ')) -ForegroundColor Cyan

    & powershell -ExecutionPolicy Bypass -File $headless up
    if ($LASTEXITCODE -ne 0) { Write-Host 'The game did not come up; this batch was not run.' -ForegroundColor Red; $code = 2; continue }
    try {
        & python $check @these
        if ($LASTEXITCODE -ne 0) { $code = 1 }
    }
    finally {
        & powershell -ExecutionPolicy Bypass -File $headless down
    }
}
exit $code
