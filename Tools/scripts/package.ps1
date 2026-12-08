# Packages a Windows build to play outside the editor: Packaged\Windows\OzTrains.exe.
#
#   package.ps1             Development build (logs, console on ~)
#   package.ps1 -Shipping   Shipping build
#   package.ps1 -NoModel    leave your third-party content out (the tram shows as a
#                           box, and there are no tram sounds)
#
# A build with your third-party content (Content/ThirdParty: the tram model from
# import_flexity2.ps1, the sounds from import_glink_sounds.py) is for your own
# testing only: their licences forbid passing them on.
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

# Third-party content is loaded by name, so it is cooked only if asked for.
$thirdParty = Join-Path $root "Content\ThirdParty"
if (-not $NoModel -and (Test-Path $thirdParty)) {
    $folders = Get-ChildItem $thirdParty -Directory | ForEach-Object { $_.FullName }
    if ($folders) {
        $arguments += "-cookdir=" + ($folders -join "+")
        Write-Host "Including your third-party content: $((Get-ChildItem $thirdParty -Directory).Name -join ', ') (keep this build to yourself)."
    }
}

& $uat @arguments
if ($LASTEXITCODE -ne 0) { throw "Packaging failed (exit code $LASTEXITCODE); the log above says why." }

$game = Join-Path $Out "Windows\OzTrains"
$data = Join-Path $game "Data\Processed"
if (Test-Path $data) { Remove-Item -Recurse -Force $data }
New-Item -ItemType Directory -Force (Split-Path $data) | Out-Null
Copy-Item -Recurse (Join-Path $root "Data\Processed") $data

Write-Host "Built: $(Join-Path $Out 'Windows\OzTrains.exe')"
