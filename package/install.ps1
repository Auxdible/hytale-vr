# Hytale VR installer. Copies opengl32.dll next to HytaleClient.exe and the rest
# to %LOCALAPPDATA%\HytaleVR, or removes them with -Uninstall. Only the DLL goes
# in Hytale's game folder, which a Hytale update replaces, so settings survive.
param(
    [switch]$Uninstall,
    [string]$ClientDir
)

$ErrorActionPreference = 'Stop'
$package = Split-Path -Parent $MyInvocation.MyCommand.Path
$files = Join-Path $package 'files'
$dataDir = Join-Path $env:LOCALAPPDATA 'HytaleVR'
$savedClient = Join-Path $dataDir 'client-path.txt'

function Say([string]$text, [string]$color = 'Gray') { Write-Host $text -ForegroundColor $color }

function Resolve-Client([string]$path) {
    if (-not $path) { return $null }
    $path = $path.Trim().Trim('"')
    if (Test-Path -LiteralPath $path -PathType Leaf) { $path = Split-Path -Parent $path }
    foreach ($suffix in @('', 'Client', 'game\latest\Client', 'install\release\package\game\latest\Client',
                          'Hytale\install\release\package\game\latest\Client')) {
        $candidate = if ($suffix) { Join-Path $path $suffix } else { $path }
        if (Test-Path -LiteralPath (Join-Path $candidate 'HytaleClient.exe') -PathType Leaf) {
            return (Resolve-Path -LiteralPath $candidate).Path
        }
    }
    return $null
}

function Find-Client {
    $running = Get-Process HytaleClient -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($running -and $running.Path) { return Resolve-Client $running.Path }
    if (Test-Path -LiteralPath $savedClient) {
        $saved = Resolve-Client (Get-Content -LiteralPath $savedClient -Raw)
        if ($saved) { return $saved }
    }
    return Resolve-Client (Join-Path $env:APPDATA 'Hytale')
}

function Pick-Client {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = New-Object System.Windows.Forms.OpenFileDialog
    $dialog.Title = 'Find HytaleClient.exe'
    $dialog.Filter = 'Hytale client|HytaleClient.exe'
    if ($dialog.ShowDialog() -eq 'OK') { return Resolve-Client $dialog.FileName }
    return $null
}

function Wait-GameClosed {
    while (Get-Process HytaleClient -ErrorAction SilentlyContinue) {
        Say 'Hytale is running. Close it, then press Enter.' Yellow
        [void](Read-Host)
    }
}

# Whether an opengl32.dll is Hytale VR's, also when install.json is gone or from another build.
function Test-Ours([string]$path) {
    if (-not (Test-Path -LiteralPath $path -PathType Leaf)) { return $false }
    $bytes = [IO.File]::ReadAllBytes($path)
    return [Text.Encoding]::GetEncoding(28591).GetString($bytes).Contains('HytaleVR %s')  # its log's first line
}

function Hash([string]$path) { (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash }

# Older versions kept everything in a HytaleVR folder inside the Client folder.
# Move what matters out of it, then remove it.
function Move-OldData([string]$old) {
    if (-not (Test-Path -LiteralPath $old -PathType Container)) { return }
    New-Item -ItemType Directory -Force -Path $dataDir | Out-Null
    foreach ($name in @('settings.ini', 'hytale_settings_before_vr.json', 'install.json', 'backup', 'logs')) {
        $from = Join-Path $old $name
        $to = Join-Path $dataDir $name
        if ((Test-Path -LiteralPath $from) -and -not (Test-Path -LiteralPath $to)) {
            Move-Item -LiteralPath $from -Destination $to
        }
    }
    Remove-Item -LiteralPath $old -Recurse -Force
    Say "Moved Hytale VR's settings and logs to $dataDir."
}

# Hytale VR sets these in Hytale's own settings (src/core/hytale_settings.h),
# and raises the field of view to 120. Put back what the player had before,
# for each one still at its VR value.
$vrValues = New-Object System.Collections.Hashtable
$vrValues['ViewBobbingEffect'] = 'false'
$vrValues['ViewBobbingIntensity'] = '0'
$vrValues['CameraShakeEffect'] = 'false'
$vrValues['FirstPersonCameraShakeIntensity'] = '0'
$vrValues['ThirdPersonCameraShakeIntensity'] = '0'
$vrValues['SprintFovEffect'] = 'false'
$vrValues['EnableUtilityQuickSwap'] = 'true'

# The keys it gives controls you never changed (src/core/hytale_keys.h): F13 to F15.
$vrKeys = [ordered]@{ Ability4ItemAction = 104; PushToTalk = 105; ToggleVoiceChat = 106 }

$pattern = '"([^"]+)"(\s*:\s*)([^,}\]\s"]+)'

function Find-HytaleSettings {
    @('UserData\Settings.json', 'Settings.json') |
        ForEach-Object { Join-Path $env:APPDATA "Hytale\$_" } |
        Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
}

# Hytale VR does this itself as Hytale starts, but Hytale has read its settings
# by then. Doing it here makes them count from the first start.
function Set-HytaleSettings([string]$backupPath, [string]$ownSettings) {
    if ((Test-Path -LiteralPath $ownSettings) -and
        ([IO.File]::ReadAllText($ownSettings) -match '(?m)^\s*tune_hytale\s*=\s*(false|0|no|off)\s*$')) { return }
    $settings = Find-HytaleSettings
    if (-not $settings) { return }
    $text = [IO.File]::ReadAllText($settings)
    $result = [regex]::Replace($text, $pattern, {
        param($m)
        $key = $m.Groups[1].Value
        if ($vrValues.ContainsKey($key)) { return '"' + $key + '"' + $m.Groups[2].Value + $vrValues[$key] }
        return $m.Value
    })
    if ($result -ceq $text) { return }
    if (-not (Test-Path -LiteralPath $backupPath)) { Copy-Item -LiteralPath $settings -Destination $backupPath }
    [IO.File]::WriteAllText($settings, $result, (New-Object System.Text.UTF8Encoding $false))
    Say "Set Hytale's camera shake, view bobbing and off hand switching for VR. Uninstalling puts them back."
}

function Restore-HytaleSettings([string]$backupPath) {
    if (-not (Test-Path -LiteralPath $backupPath)) { return }
    $settings = Find-HytaleSettings
    if (-not $settings) { return }
    $before = New-Object System.Collections.Hashtable
    foreach ($m in [regex]::Matches([IO.File]::ReadAllText($backupPath), $pattern)) {
        $before[$m.Groups[1].Value] = $m.Groups[3].Value
    }
    $restored = New-Object System.Collections.Generic.List[string]
    $text = [IO.File]::ReadAllText($settings)
    $result = [regex]::Replace($text, $pattern, {
        param($m)
        $key = $m.Groups[1].Value
        $value = $m.Groups[3].Value
        $name = $key.ToLowerInvariant()
        $vr = $null
        if ($vrValues.ContainsKey($key)) { $vr = $vrValues[$key] }
        elseif ($name -notmatch 'sprint' -and ($name -match 'fieldofview' -or $name -eq 'fov')) { $vr = '120' }
        if ($vr -and $value -eq $vr -and $before.ContainsKey($key) -and $before[$key] -ne $value) {
            $restored.Add($key)
            return '"' + $key + '"' + $m.Groups[2].Value + $before[$key]
        }
        return $m.Value
    })
    # Keys it gave to controls that had none of yours. Without an entry Hytale uses its own again.
    foreach ($action in $vrKeys.Keys) {
        if ([IO.File]::ReadAllText($backupPath) -match "`"$action`"") { continue }
        $entry = "`"$action`"\s*:\s*\{[^{}\[\]]*`"Bindings`"\s*:\s*\[\s*\{[^{}]*`"Scancode`"\s*:\s*$($vrKeys[$action])\b[^{}]*\}\s*\][^{}\[\]]*\}"
        $without = [regex]::Replace($result, "$entry\s*,\s*|,\s*$entry|$entry", '')
        if ($without -cne $result) { $restored.Add($action); $result = $without }
    }
    if ($restored.Count -eq 0) { return }
    [IO.File]::WriteAllText($settings, $result, (New-Object System.Text.UTF8Encoding $false))
    Say "Put back your own Hytale settings: $(($restored | Select-Object -Unique) -join ', ')."
}

Say ''
Say 'Hytale VR' White
Say '---------'

$client = if ($ClientDir) { Resolve-Client $ClientDir } else { Find-Client }
if (-not $client) {
    Say "Couldn't find Hytale automatically. Pick HytaleClient.exe in the window that opens." Yellow
    $client = Pick-Client
}
if (-not $client) { throw 'No Hytale client folder was selected.' }
Say "Hytale client: $client"

$proxy = Join-Path $client 'opengl32.dll'
$record = Join-Path $dataDir 'install.json'
$backup = Join-Path $dataDir 'backup\opengl32.dll'

Wait-GameClosed
Move-OldData (Join-Path $client 'HytaleVR')

if ($Uninstall) {
    $pluginJar = Join-Path $env:APPDATA 'Hytale\UserData\Mods\HytaleVR.jar'
    $ours = Test-Ours $proxy
    if (-not $ours -and -not (Test-Path -LiteralPath $dataDir) -and -not (Test-Path -LiteralPath $pluginJar)) {
        Say 'Hytale VR is not installed.' Yellow
        exit 0
    }
    # A Hytale update may already have removed the DLL.
    if ($ours) { Remove-Item -LiteralPath $proxy -Force }
    if ((Test-Path -LiteralPath $backup) -and (Test-Path -LiteralPath $proxy)) {
        $aside = Join-Path $client 'opengl32_before_hytalevr.dll'
        Move-Item -LiteralPath $backup -Destination $aside -Force
        Say "Another mod's opengl32.dll is there now, so it stays. The one from before Hytale VR is $aside." Yellow
    } elseif (Test-Path -LiteralPath $backup) {
        Move-Item -LiteralPath $backup -Destination $proxy -Force
        Say 'Put back the opengl32.dll that was there before Hytale VR.'
    }
    if (Test-Path -LiteralPath $pluginJar) { Remove-Item -LiteralPath $pluginJar -Force }
    Restore-HytaleSettings (Join-Path $dataDir 'hytale_settings_before_vr.json')
    if (Test-Path -LiteralPath $dataDir) { Remove-Item -LiteralPath $dataDir -Recurse -Force }
    Say 'Hytale VR is uninstalled.' Green
    exit 0
}

if (-not (Test-Path -LiteralPath (Join-Path $files 'opengl32.dll'))) {
    throw "The package is incomplete: files\opengl32.dll is missing. Extract the whole zip first."
}

New-Item -ItemType Directory -Force -Path $dataDir | Out-Null

# Another mod's opengl32.dll (Aurora Shaders uses the same file name).
if ((Test-Path -LiteralPath $proxy) -and -not (Test-Ours $proxy)) {
    Say ''
    Say 'Another mod already uses opengl32.dll in this folder (Aurora Shaders does).' Yellow
    Say 'Hytale VR and that mod cannot run at the same time yet.' Yellow
    $answer = Read-Host 'Set the other mod aside and install Hytale VR? Uninstalling puts it back. (y/n)'
    if ($answer -notmatch '^(y|yes)$') { Say 'Nothing was changed.'; exit 1 }
    New-Item -ItemType Directory -Force -Path (Split-Path -Parent $backup) | Out-Null
    Move-Item -LiteralPath $proxy -Destination $backup -Force
}

Copy-Item -LiteralPath (Join-Path $files 'opengl32.dll') -Destination $proxy -Force
# The server plugin, for the worlds you host. In someone else's world, theirs counts.
$jar = Join-Path $files 'HytaleVR.jar'
if (Test-Path -LiteralPath $jar) {
    $mods = Join-Path $env:APPDATA 'Hytale\UserData\Mods'
    New-Item -ItemType Directory -Force -Path $mods | Out-Null
    Copy-Item -LiteralPath $jar -Destination (Join-Path $mods 'HytaleVR.jar') -Force
    Say "Copied the HytaleVR plugin to $mods. Turn it on in your world's mods list if Hytale asks."
}
Get-ChildItem -LiteralPath (Join-Path $files 'HytaleVR') -File | ForEach-Object {
    Copy-Item -LiteralPath $_.FullName -Destination (Join-Path $dataDir $_.Name) -Force
}
Get-ChildItem -LiteralPath $dataDir -File -Recurse | Unblock-File
Unblock-File -LiteralPath $proxy

$versionFile = Join-Path $package 'VERSION.txt'
$version = if (Test-Path -LiteralPath $versionFile) { (Get-Content -LiteralPath $versionFile -Raw).Trim() } else { 'unknown' }
@{
    version      = $version
    client       = $client
    proxy_sha256 = Hash $proxy
    installed_at = (Get-Date).ToString('s')
} | ConvertTo-Json | Set-Content -LiteralPath $record -Encoding UTF8

Set-Content -LiteralPath $savedClient -Value $client -Encoding UTF8

try {
    Set-HytaleSettings (Join-Path $dataDir 'hytale_settings_before_vr.json') (Join-Path $dataDir 'settings.ini')
} catch {
    Say "Couldn't change Hytale's settings ($($_.Exception.Message)). Hytale VR does it when Hytale starts." Yellow
}

Say ''
Say "Hytale VR $version is installed." Green
Say 'Start SteamVR if you like (Hytale VR can also start it), then start Hytale.'
Say 'Press F6 in game for the VR menu, then choose Enter VR.'
Say "Settings and logs are in $dataDir."
Say 'If a Hytale update removes Hytale VR, run Install.bat again. Your settings are kept.'
