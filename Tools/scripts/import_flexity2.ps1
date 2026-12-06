# Imports the Flexity 2 tram model. See SourceArt/README.md for where the
# download goes. Close the editor first.
#
# Runs import_flexity2.py in two stages, each in its own editor session:
# Interchange only imports once per scripted session.
param([string]$Engine = "C:\Program Files\Epic Games\UE_5.8")

$project = (Resolve-Path (Join-Path $PSScriptRoot "..\..\OzTrains.uproject")).Path
$script = Join-Path $PSScriptRoot "import_flexity2.py"
$editor = Join-Path $Engine "Engine\Binaries\Win64\UnrealEditor-Cmd.exe"

foreach ($stage in "body", "doors") {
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
Write-Host "Done: /Game/ThirdParty/Flexity2/DA_Flexity2"
