param(
    [Parameter(Mandatory)] [string] $GamePath,
    [Parameter(Mandatory)] [string] $Csc,
    [string] $CMake = 'cmake',
    [ValidatePattern('^\d+\.\d+\.\d+-dev\.\d+$')] [string] $TestVersion = '0.2.0-dev.1',
    [switch] $SkipArchive,
    [switch] $Install
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$game = (Resolve-Path -LiteralPath $GamePath).Path
$managed = Join-Path $game 'TheBazaar_Data/Managed'
$bepInEx = Join-Path $game 'BepInEx/core/BepInEx.dll'
if (!(Test-Path -LiteralPath $bepInEx)) { throw 'BepInEx 5 was not found in this game installation.' }

$build = Join-Path $repo 'build/windows-test'
$desktopPackage = Join-Path $repo 'out/windows-test'
$sourceExe = Join-Path $build 'bin/RelWithDebInfo/spectate-game-bridge.exe'
$stage = Join-Path $repo 'out/game-mod/BazzarSpectate'
$media = Join-Path $stage 'media'
$companion = Join-Path $stage 'companion'
New-Item -ItemType Directory -Force $media, $companion | Out-Null

$references = @(
    'mscorlib', 'System', 'System.Core', 'netstandard', 'UnityEngine',
    'UnityEngine.CoreModule', 'UnityEngine.IMGUIModule', 'UnityEngine.TextRenderingModule', 'UnityEngine.PhysicsModule',
    'UnityEngine.JSONSerializeModule', 'UnityEngine.UnityWebRequestModule',
    'UnityEngine.UI', 'UnityEngine.ImageConversionModule', 'UnityEngine.TextCoreFontEngineModule',
    'Unity.TextMeshPro', 'Unity.Addressables', 'Unity.ResourceManager', 'TheBazaarRuntime', 'BazaarGameClient', 'BazaarGameShared',
    'Newtonsoft.Json'
) | ForEach-Object { "/reference:$managed/$_.dll" }
$sources = Get-ChildItem -LiteralPath "$repo/game/mod" -Filter '*.cs' | Select-Object -ExpandProperty FullName
& $Csc /nologo /target:library /nostdlib "/out:$stage/BazzarSpectate.dll" @references `
    "/reference:$bepInEx" "/reference:$game/BepInEx/core/0Harmony.dll" @sources
if ($LASTEXITCODE) { throw 'Game plugin compilation failed.' }

& $CMake --build $build --config RelWithDebInfo --target spectate-game-bridge ratcast_app --parallel 6
if ($LASTEXITCODE) { throw 'Spectate Windows compilation failed.' }
& $CMake --install (Join-Path $build 'app') --config RelWithDebInfo --prefix $desktopPackage
if ($LASTEXITCODE) { throw 'Spectate Windows runtime deployment failed.' }
Get-ChildItem -LiteralPath $desktopPackage | Where-Object {
    $_.Name -in 'ratcast.exe','qt.conf','plugins','qml' -or $_.Extension -eq '.dll'
} | Copy-Item -Destination $companion -Recurse -Force
if (!(Test-Path -LiteralPath (Join-Path $companion 'plugins/platforms/qwindows.dll'))) {
    throw 'The Spectate package is missing the Windows Qt platform plugin.'
}
Copy-Item -LiteralPath $sourceExe -Destination $media
$runtime = '^(avcodec-|avformat-|avutil-|swscale-|SvtAv1Enc\.|aom\.|dav1d\.|fastfeat\.|libvpl\.|openh264-|opus\.|msvcp140|vcruntime140|concrt140)'
$libraries = Get-ChildItem -LiteralPath $desktopPackage -Filter '*.dll' | Where-Object Name -Match $runtime
if (!($libraries.Name -match '^avcodec-') -or !($libraries.Name -match '^swscale-')) {
    throw 'Build the Windows media package before packaging the game mod.'
}
$libraries | Copy-Item -Destination $media
Copy-Item -LiteralPath "$repo/LICENSE" -Destination $stage
Set-Content -LiteralPath (Join-Path $stage 'test-version.txt') -Value $TestVersion -Encoding ASCII
$notices = Join-Path $stage 'licenses'
New-Item -ItemType Directory -Force $notices | Out-Null
Copy-Item -LiteralPath "$repo/THIRD-PARTY-NOTICES.md" -Destination $notices
$dependencyShare = Join-Path $build 'dependencies/vcpkg_installed/x64-windows-release/share'
foreach ($name in 'ffmpeg','svt-av1','aom','dav1d','fastfeat','libvpl','openh264','opus','abseil','amd-amf','ffnvcodec','webrtc-audio-processing') {
    $notice = Join-Path $dependencyShare "$name/copyright"
    if (Test-Path -LiteralPath $notice) {
        Copy-Item -LiteralPath $notice -Destination (Join-Path $notices "$name.txt")
    }
}
$package = Split-Path -Parent $stage
$updater = Join-Path $package 'BazzarSpectateUpdater.exe'
& $Csc /nologo /target:winexe /platform:x64 "/out:$updater" `
    /reference:System.Windows.Forms.dll /reference:System.Drawing.dll `
    "$repo/game/installer/TestUpdater.cs" "$repo/game/installer/GameProcess.cs"
if ($LASTEXITCODE) { throw 'Spectate test updater compilation failed.' }
Copy-Item -LiteralPath $updater -Destination $media

if (!$SkipArchive) {
    & $Csc /nologo /target:winexe /platform:x64 "/out:$package/Install Bazzar spectate.exe" `
        /reference:System.Windows.Forms.dll /reference:System.IO.Compression.FileSystem.dll `
        "$repo/game/installer/Installer.cs" "$repo/game/installer/GameProcess.cs"
    if ($LASTEXITCODE) { throw 'Game installer compilation failed.' }

    $loaderName = 'BepInEx_win_x64_5.4.23.5.zip'
    $loaderPath = Join-Path $package $loaderName
    $loaderHash = '82F9878551030F54657792C0740D9D51A09500EEAE1FBA21106B0C441E6732C4'
    if (!(Test-Path -LiteralPath $loaderPath)) {
        $download = "$loaderPath.download"
        & curl.exe -fsSL --retry 2 --connect-timeout 12 --max-time 120 `
            "https://github.com/BepInEx/BepInEx/releases/download/v5.4.23.5/$loaderName" -o $download
        if ($LASTEXITCODE -or (Get-FileHash -LiteralPath $download -Algorithm SHA256).Hash -ne $loaderHash) {
            throw 'Could not download and verify the Windows x64 BepInEx loader.'
        }
        Move-Item -LiteralPath $download -Destination $loaderPath
    }
    if ((Get-FileHash -LiteralPath $loaderPath -Algorithm SHA256).Hash -ne $loaderHash) {
        throw 'The bundled BepInEx loader did not pass its SHA256 check.'
    }

    $archive = Join-Path $repo 'out/Bazzar-spectate-Windows-x64.zip'
    Compress-Archive -LiteralPath @($stage, (Join-Path $package 'Install Bazzar spectate.exe'), $loaderPath, $updater) `
        -DestinationPath $archive -Force
}

if ($Install) {
    $plugins = Join-Path $game 'BepInEx/plugins'
    $destination = Join-Path $plugins 'BazzarSpectate'
    New-Item -ItemType Directory -Force $destination | Out-Null
    Get-ChildItem -LiteralPath $stage | Copy-Item -Destination $destination -Recurse -Force
    Copy-Item -LiteralPath $updater -Destination (Join-Path $game 'BepInEx') -Force
}
if ($SkipArchive) { Write-Output $stage } else { Write-Output $archive }
