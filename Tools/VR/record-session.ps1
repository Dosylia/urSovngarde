# Starts the session recorder: an unseen bot that keeps every character's movement during real play, for rig replays.
# It reads Code\bot\scripts\record-session.txt from the source tree, so the build folder needs no copy of it.
#
#   powershell -ExecutionPolicy Bypass -File Tools\VR\record-session.ps1
#   powershell -ExecutionPolicy Bypass -File Tools\VR\record-session.ps1 -Server 127.0.0.1:10578
#
# Stop it with Ctrl+C in its window: it saves what it holds before it ends.
# The captures land in build\windows\x64\release\captures, its log in build\windows\x64\release\logs\recorder-<date>.log.

param(
    [string]$Server = '127.0.0.1:10578',
    [string]$Name = 'Recorder'
)

$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$release = Join-Path $root 'build\windows\x64\release'
$script = Join-Path $root 'Code\bot\scripts\record-session.txt'
$log = Join-Path $release ("logs\recorder-{0}.log" -f (Get-Date -Format 'yyyy-MM-dd-HHmm'))

# The log folder first: the redirection opens its file before the bot could make the folder.
New-Item -ItemType Directory -Force (Join-Path $release 'logs') | Out-Null

# No run limit: a play session lasts as long as it lasts.
# The same console, so Ctrl+C reaches the bot itself and it saves before it ends.
Write-Host "Recording on $Server as '$Name'; log $log. Ctrl+C to stop."
Start-Process -FilePath (Join-Path $release 'STBot.exe') -WorkingDirectory $release -NoNewWindow -Wait `
    -ArgumentList @("`"$script`"", '--server', $Server, '--name', "`"$Name`"", '--max-runtime', '0') `
    -RedirectStandardOutput $log -RedirectStandardError ($log -replace '\.log$', '.err.log')
