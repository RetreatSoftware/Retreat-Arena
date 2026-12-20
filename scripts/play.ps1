# Hand play (build and run the C++ game). Builds the game (native-release), starts a server in the background and
# opens client windows (each joins the arena). Run through play.bat or play-lan.bat.
#   play.bat [-ClientCount 2] [-Port 5000]
#   play-lan.bat [-Port 5000] [-WebPort 8443] [-LanAddress <ip>]
# -Lan (what play-lan.bat sets): also builds the browser page (web-release, a few minutes the first time) and serves it on the
# local network; players open the printed address in Chrome or Edge, and no client window opens. Closing every client
# window (or Ctrl+C in LAN mode) stops the server; it stops only what it started.
param(
    [int]$Port = 5000,
    [ValidateRange(1, 8)][int]$ClientCount = 1,
    [switch]$Lan,
    [int]$WebPort = 8443,
    [string]$LanAddress = ''
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$exe = Join-Path $root 'game\build\native-release\app\arena.exe'
$logs = Join-Path $root 'target\play'
$serverLog = Join-Path $logs 'server.log'
$serverErrors = Join-Path $logs 'server.errors.log'

Push-Location $root
try {
    Write-Host 'play: building the C++ game (native-release; the first time takes a while)...'
    node scripts/cpp/cpp.mjs build native-release
    if ($LASTEXITCODE -ne 0) { throw "play: the C++ build failed; see the errors above." }

    $serverArguments = @('--headless', '--no-render', '--real-time', '--server', $Port)
    if ($Lan) {
        $pinText = Get-Content (Join-Path $root 'game\engine.pin') -Raw
        if ($pinText -notmatch '(?m)^commit\s+([0-9a-f]{40})') { throw 'play: game\engine.pin has no commit line.' }
        $engineDir = $env:RETREAT_ENGINE_DIR
        if (-not $engineDir) { $engineDir = Join-Path 'C:\retreat-tools\engine' $Matches[1].Substring(0, 12) }
        Write-Host 'play: building the browser page (web-release)...'
        node (Join-Path $engineDir 'scripts\web\build_web.mjs') --cpp web-release --app arena --title 'Arena' `
            --build-dir game/build/web-release/app --assets assets --out target/web_lan
        if ($LASTEXITCODE -ne 0) { throw 'play: the web build failed; see the errors above.' }
        $serverArguments += @('--serve-web', (Join-Path $root 'target\web_lan'), '--web-port', $WebPort)
        if ($LanAddress) { $serverArguments += @('--lan-address', $LanAddress) }
    }
} finally {
    Pop-Location
}

New-Item -ItemType Directory -Force $logs | Out-Null
Remove-Item $serverLog, $serverErrors -ErrorAction SilentlyContinue

$processes = @()
try {
    $server = Start-Process $exe -ArgumentList $serverArguments -WorkingDirectory (Split-Path $exe) `
        -NoNewWindow -PassThru -RedirectStandardOutput $serverLog -RedirectStandardError $serverErrors
    $processes += $server

    # The server prints `signaling http://<address>:<port>` when it listens (no certificate: plain HTTP signaling).
    $url = $null
    $deadline = (Get-Date).AddSeconds(90)
    while (-not $url) {
        if ($server.HasExited -or (Get-Date) -gt $deadline) {
            throw "play: the server did not start listening on port $Port (is an old server still running?). Logs: $serverLog and $serverErrors"
        }
        $line = Select-String -Path $serverLog, $serverErrors -Pattern 'signaling (http://\S+)' -ErrorAction SilentlyContinue | Select-Object -First 1
        if ($line) { $url = $line.Matches[0].Groups[1].Value } else { Start-Sleep -Milliseconds 200 }
    }
    Write-Host "play: server running on port $Port (log: $serverLog)"

    if ($Lan) {
        Write-Host ''
        Write-Host 'play: the server prints below where players on this network open the page (Chrome or Edge).'
        Write-Host '  If Windows asks about the firewall, allow the app on Private networks. Ctrl+C here stops the server.'
        # The page address lines come a moment after the `signaling` line: wait for them (at most 10 s).
        for ($wait = 0; $wait -lt 20 -and -not (Select-String -Path $serverLog, $serverErrors -Pattern 'players open' -ErrorAction SilentlyContinue); $wait++) { Start-Sleep -Milliseconds 500 }
        Get-Content $serverLog, $serverErrors -ErrorAction SilentlyContinue | Where-Object { $_ -match 'http' } | Write-Host
        $server | Wait-Process
    } else {
        $clients = foreach ($number in 1..$ClientCount) {
            Start-Process $exe -ArgumentList '--connect', $url -WorkingDirectory (Split-Path $exe) -NoNewWindow -PassThru
        }
        $processes += $clients
        Write-Host "play: $ClientCount client window(s) started. Close them to stop the server."
        $clients | Wait-Process
        # The server saves a character's place when its connection ends: give it a moment before it is stopped.
        Start-Sleep -Seconds 3
    }
} finally {
    $processes | Where-Object { -not $_.HasExited } | Stop-Process -Force
}
