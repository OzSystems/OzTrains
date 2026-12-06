# Starts the game outside the editor, filling the screen.
#
#   play.ps1                  play on your own
#   play.ps1 -Host            host a game others can join (port 7777)
#   play.ps1 -Join 10.0.0.5   join someone's game; 127.0.0.1 for one on this PC
#   play.ps1 -Windowed        a 1280x720 window instead, e.g. to run a host
#                             and a client side by side on one PC
#
# Steam is skipped (-nosteam) until hosting through Steam is written; players
# connect by address.
param(
    [Alias("Host")][switch]$HostGame,
    [string]$Join,
    [switch]$Windowed,
    [string]$Engine = "C:\Program Files\Epic Games\UE_5.8"
)

$project = (Resolve-Path (Join-Path $PSScriptRoot "..\..\OzTrains.uproject")).Path
$editor = Join-Path $Engine "Engine\Binaries\Win64\UnrealEditor.exe"

$arguments = @("`"$project`"")
if ($Join) {
    $arguments += $Join
} elseif ($HostGame) {
    $arguments += "/Game/OzTrains/Routes/TestOval/L_TestOval?listen"
}
$arguments += "-game", "-nosteam"
if ($Windowed) {
    $arguments += "-windowed", "-ResX=1280", "-ResY=720"
}

Start-Process $editor -ArgumentList $arguments
