# Installs and uninstalls the finished package in folders of its own, and checks
# what's left after each step. Run with the package's folder:
#   pwsh tests/install_test.ps1 -Package dist/HytaleVR
param([Parameter(Mandatory)][string]$Package)

$ErrorActionPreference = 'Stop'
$Package = (Resolve-Path -LiteralPath $Package).Path
$installer = Join-Path $Package 'install.ps1'
$root = Join-Path ([IO.Path]::GetTempPath()) "hytalevr-install-test-$PID"
$saved = $env:APPDATA, $env:LOCALAPPDATA
$env:APPDATA = Join-Path $root 'Roaming'
$env:LOCALAPPDATA = Join-Path $root 'Local'
$client = Join-Path $env:APPDATA 'Hytale/install/release/package/game/latest/Client'
$dll = Join-Path $client 'opengl32.dll'
$user = Join-Path $env:APPDATA 'Hytale/UserData'
$jar = Join-Path $user 'Mods/HytaleVR.jar'
$settings = Join-Path $user 'Settings.json'
$data = Join-Path $env:LOCALAPPDATA 'HytaleVR'
$before = '{"ViewBobbingEffect": true, "CameraShakeEffect": true, "FieldOfView": 75}'
$script:failed = 0

function Check($ok, [string]$what) {
    if (-not $ok) { $script:failed++ }
    Write-Host "$(if ($ok) { 'ok  ' } else { 'FAIL' }) $what"
}
function Read-Host { 'y' }  # yes to setting another mod aside
if ($IsLinux) { function Unblock-File { } }

try {
    foreach ($name in 'VERSION.txt', 'README.txt', 'LICENSE', 'NOTICE', 'Install.bat', 'Uninstall.bat',
        'licenses/DearImGui.txt', 'licenses/MinHook.txt', 'licenses/nlohmann-json.txt', 'licenses/OpenVR.txt',
        'files/opengl32.dll', 'files/HytaleVR.jar', 'files/HytaleVR/openvr_api.dll', 'files/HytaleVR/actions.json',
        'files/HytaleVR/bindings_oculus_touch.json', 'files/HytaleVR/bindings_knuckles.json',
        'files/HytaleVR/bindings_vive_controller.json') {
        Check (Test-Path -LiteralPath (Join-Path $Package $name)) "the package has $name"
    }
    $version = (Get-Content -LiteralPath (Join-Path $Package 'VERSION.txt') -Raw).Trim()
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::OpenRead((Join-Path $Package 'files/HytaleVR.jar'))
    $reader = New-Object IO.StreamReader ($zip.GetEntry('manifest.json').Open())
    $manifest = $reader.ReadToEnd() | ConvertFrom-Json
    $zip.Dispose()
    Check ($manifest.Version -eq $version) "the server plugin is $version like the mod ($($manifest.Version))"

    New-Item -ItemType Directory -Force -Path $client, $user | Out-Null
    Set-Content -LiteralPath (Join-Path $client 'HytaleClient.exe') -Value 'not the game'
    Set-Content -LiteralPath $settings -Value $before -NoNewline
    Set-Content -LiteralPath $dll -Value 'another mod' -NoNewline

    & $installer
    Check ((Get-FileHash $dll).Hash -eq (Get-FileHash (Join-Path $Package 'files/opengl32.dll')).Hash) 'the mod is installed'
    Check (Test-Path $jar) 'and the server plugin'
    Check ((Get-Content (Join-Path $data 'install.json') -Raw | ConvertFrom-Json).version -eq $version) 'the version is noted'
    Check ((Get-Content $settings -Raw) -match '"ViewBobbingEffect": false') "Hytale's settings are set for VR"

    # An update over it, with the note of the first install gone.
    Remove-Item (Join-Path $data 'install.json')
    Set-Content (Join-Path $data 'settings.ini') 'mine'
    & $installer
    Check ((Get-Content (Join-Path $data 'backup/opengl32.dll') -Raw) -eq 'another mod') 'updating keeps the other mod, not our own, as the backup'
    Check ((Get-Content (Join-Path $data 'settings.ini')) -eq 'mine') 'and your settings'

    & $installer -Uninstall
    Check ((Get-Content $dll -Raw) -eq 'another mod') 'uninstalling puts the other mod back'
    Check (-not (Test-Path $jar)) 'and removes the server plugin'
    Check (-not (Test-Path $data)) 'and the settings and logs'
    Check ((Get-Content $settings -Raw) -eq $before) "Hytale's settings are as they were"

    # The keys the mod gives Hytale's controls go, the player's own stay.
    $entry = { param($name, $id, $key) '"{0}": {{"Name": "{0}", "Id": {1}, "Bindings": [{{"SourceType": 0, "Scancode": {2}}}]}}' -f $name, $id, $key }
    $mine = '{"InputActions": {' + (& $entry 'Jump' 4 9) + ', ' + (& $entry 'PushToTalk' 49 105) + '}}'
    Set-Content -LiteralPath $settings -Value $mine -NoNewline
    New-Item -ItemType Directory -Force -Path $data | Out-Null
    Copy-Item -LiteralPath $settings -Destination (Join-Path $data 'hytale_settings_before_vr.json')
    $played = '{"InputActions": {' + (& $entry 'ToggleVoiceChat' 50 106) + ', ' + (& $entry 'Jump' 4 9) + ', ' +
        (& $entry 'PushToTalk' 49 105) + ', ' + (& $entry 'Ability4ItemAction' 15 104) + '}}'
    Set-Content -LiteralPath $settings -Value $played -NoNewline
    & $installer -Uninstall
    Check ((Get-Content $settings -Raw) -eq $mine) "the keys Hytale VR gave Hytale's controls are gone, yours aren't"
    Set-Content -LiteralPath $settings -Value $before -NoNewline

    # The data folder is gone, by hand: the rest still goes.
    & $installer
    Remove-Item $data -Recurse -Force
    & $installer -Uninstall
    Check (-not (Test-Path $dll) -and -not (Test-Path $jar)) 'uninstalling works without the data folder'

    # Another mod came after us: it stays, and the one from before isn't lost.
    Set-Content -LiteralPath $dll -Value 'another mod' -NoNewline
    & $installer
    Set-Content -LiteralPath $dll -Value 'a newer mod' -NoNewline
    & $installer -Uninstall
    Check ((Get-Content $dll -Raw) -eq 'a newer mod') "uninstalling leaves a mod that isn't ours"
    Check ((Get-Content (Join-Path $client 'opengl32_before_hytalevr.dll') -Raw) -eq 'another mod') 'and keeps the older one beside it'
} finally {
    $env:APPDATA, $env:LOCALAPPDATA = $saved
    Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:failed) { Write-Host "$script:failed failed"; exit 1 }
exit 0
