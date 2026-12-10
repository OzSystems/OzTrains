# Imports the Flexity 2 tram model. See SourceArt/README.md for where the
# download goes. Close the editor first.
#
# Runs import_flexity2.py in two stages, each in its own editor session:
# Interchange only imports once per scripted session.
#
#   import_flexity2.ps1                   the free Flexity 2 (SourceArt/ThirdParty/Flexity2)
#   import_flexity2.ps1 -Tram GLinkTram   the G:link model (SourceArt/ThirdParty/GLinkTram)
param([string]$Tram = "Flexity2", [string]$Engine = "C:\Program Files\Epic Games\UE_5.8")

$project = (Resolve-Path (Join-Path $PSScriptRoot "..\..\OzTrains.uproject")).Path
$script = Join-Path $PSScriptRoot "import_flexity2.py"
$editor = Join-Path $Engine "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"

$env:OZ_TRAM = $Tram
foreach ($stage in "body", "doors", "sections") {
    Write-Host "Importing: $stage"
    $env:OZ_IMPORT_STAGE = $stage
    & $editor $project -run=pythonscript "-script=$script" -EnablePlugins=PythonScriptPlugin -unattended -nopause -nosplash | Out-Null

    # The editor exits non-zero for any logged error, including harmless
    # Interchange material warnings, so judge by the script's own result.
    $log = Join-Path (Split-Path $project) "Saved\Logs\OzTrains.log"
    if (-not (Select-String -Path $log -Pattern "Python script executed successfully" -Quiet)) {
        throw "The $stage stage failed. See Saved/Logs/OzTrains.log."
    }
}
Remove-Item Env:OZ_IMPORT_STAGE
Remove-Item Env:OZ_TRAM
Write-Host "Done: /Game/ThirdParty/$Tram/DA_$Tram"
