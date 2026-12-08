# Packages a Windows build to play outside the editor: Packaged\Windows\OzTrains.exe.
#
#   package.ps1             Development build (logs, console on ~)
#   package.ps1 -Shipping   Shipping build
#   package.ps1 -NoModel    leave your imported tram model out (the tram shows as a box)
#
# A build with your tram model (Content/ThirdParty, from import_flexity2.py) or your
# Cesium connection (Content/CesiumSettings, which holds your token) is for your own
# testing only: the model's licence forbids passing it on, and the token is yours.
#
# The route reads Data/Processed from beside the game, as it does in the editor, so
# that is copied in after Unreal has packaged the rest.
param(
    [switch]$Shipping,
    [switch]$NoModel,
    [string]$Out,
    [string]$Engine = "C:\Program Files\Epic Games\UE_5.8"
)
$ErrorActionPreference = "Stop"

$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$project = Join-Path $root "OzTrains.uproject"
if (-not $Out) { $Out = Join-Path $root "Packaged" }
$config = if ($Shipping) { "Shipping" } else { "Development" }
$uat = Join-Path $Engine "Engine\Build\BatchFiles\RunUAT.bat"

$arguments = @("BuildCookRun", "-project=$project", "-noP4", "-platform=Win64", "-clientconfig=$config",
    "-build", "-cook", "-stage", "-pak", "-archive", "-archivedirectory=$Out", "-utf8output", "-unattended")

# The tram model is loaded by name from config, so it is cooked only if asked for.
$model = Join-Path $root "Content\ThirdParty\Flexity2"
if (-not $NoModel -and (Test-Path $model)) {
    $arguments += "-cookdir=$model"
    Write-Host "Including your tram model from $model (keep this build to yourself)."
}

& $uat @arguments
if ($LASTEXITCODE -ne 0) { throw "Packaging failed (exit code $LASTEXITCODE); the log above says why." }

$game = Join-Path $Out "Windows\OzTrains"
$data = Join-Path $game "Data\Processed"
if (Test-Path $data) { Remove-Item -Recurse -Force $data }
New-Item -ItemType Directory -Force (Split-Path $data) | Out-Null
Copy-Item -Recurse (Join-Path $root "Data\Processed") $data

Write-Host "Built: $(Join-Path $Out 'Windows\OzTrains.exe')"
