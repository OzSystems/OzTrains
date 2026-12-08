# Imports the CC0 tree and plant models (fetch_models.py) into
# /Game/OzTrains/Environment/Vegetation, one editor session per model
# (Interchange imports only once per scripted session). Close the editor first.
#
#   powershell -File Tools/scripts/import_models.ps1
param(
    [string[]]$Models = @("jacaranda_tree", "island_tree_01", "island_tree_02", "island_tree_03", "shrub_01", "shrub_02", "shrub_04", "grass_bermuda_01"),
    [string]$Engine = "C:\Program Files\Epic Games\UE_5.8"
)
$ErrorActionPreference = "Stop"
$root = (Resolve-Path (Join-Path $PSScriptRoot "..\..")).Path
$project = Join-Path $root "OzTrains.uproject"
$script = Join-Path $PSScriptRoot "import_models.py"
$editor = Join-Path $Engine "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"

foreach ($model in $Models) {
    Write-Host "Importing $model"
    $env:OZ_MODEL = $model
    & $editor $project -run=pythonscript "-script=$script" -EnablePlugins=PythonScriptPlugin -unattended -nosplash -nop4 |
        Select-String -Pattern "IMPORTED|Error:|RuntimeError|Traceback" | ForEach-Object { $_.Line }
}
Remove-Item Env:\OZ_MODEL -ErrorAction SilentlyContinue
