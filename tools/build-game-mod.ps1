param(
    [Parameter(Mandatory)] [string] $GamePath,
    [Parameter(Mandatory)] [string] $Csc,
    [string] $CMake = 'cmake',
    [string] $ArtifactRoot,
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
$sourceExe = Join-Path $build 'bin/RelWithDebInfo/spectate-game-bridge.exe'
$defaultOut = Join-Path $repo 'out'
$out = (New-Item -ItemType Directory -Force $(if ($ArtifactRoot) { $ArtifactRoot } else { $defaultOut })).FullName
$sourceCommit = (& git -C $repo rev-parse --verify HEAD).Trim()
if ($LASTEXITCODE -or $sourceCommit -cnotmatch '^[a-f0-9]{40}$') { throw 'Cannot identify the source commit.' }
$sourceChanges = @(& git -C $repo status --porcelain --untracked-files=all --ignore-submodules=none)
if ($LASTEXITCODE) { throw 'Cannot check the build source status.' }
$work = Join-Path $out ('.spectate-build-' + [Guid]::NewGuid().ToString('N'))
$publishedPackage = Join-Path $out 'game-mod'
$archive = Join-Path $out 'Bazaar-spectate-Windows-x64.zip'
$desktopPackage = Join-Path $work 'desktop'
$package = Join-Path $work 'package'
$stage = Join-Path $package 'BazzarSpectate'
$media = Join-Path $stage 'media'
$companion = Join-Path $stage 'companion'
$previous = Join-Path $work 'previous'
$committed = $false
try {
    New-Item -ItemType Directory -Force $media, $companion | Out-Null

    $references = @(
        'mscorlib', 'System', 'System.Core', 'netstandard', 'UnityEngine',
        'UnityEngine.CoreModule', 'UnityEngine.AudioModule', 'UnityEngine.IMGUIModule', 'UnityEngine.TextRenderingModule', 'UnityEngine.PhysicsModule',
        'UnityEngine.JSONSerializeModule', 'UnityEngine.UnityWebRequestModule',
        'UnityEngine.UI', 'UnityEngine.ImageConversionModule', 'UnityEngine.TextCoreFontEngineModule',
        'Unity.TextMeshPro', 'Unity.Addressables', 'Unity.ResourceManager', 'TheBazaarRuntime', 'BazaarGameClient', 'BazaarGameShared', 'FMODUnity',
        'Newtonsoft.Json'
    ) | ForEach-Object { "/reference:$managed/$_.dll" }
    $sources = Get-ChildItem -LiteralPath "$repo/game/mod", "$repo/game/mod/ui" -Filter '*.cs' -File |
        Select-Object -ExpandProperty FullName
    & $Csc /nologo /target:library /nostdlib "/out:$stage/BazzarSpectate.dll" @references `
        "/reference:$bepInEx" "/reference:$game/BepInEx/core/0Harmony.dll" @sources
    if ($LASTEXITCODE) { throw 'Game plugin compilation failed.' }

    $targets = @('spectate-game-bridge', 'ratcast_app', 'ratcast_server_tool')
    if (Select-String -LiteralPath (Join-Path $build 'CMakeCache.txt') -Pattern '^RATCAST_BUILD_TOOLS:BOOL=ON$' -Quiet) {
        $targets += 'ratcast_send', 'ratcast_recv'
    }
    & $CMake --build $build --config RelWithDebInfo --target @targets --parallel 6
    if ($LASTEXITCODE) { throw 'Spectate Windows compilation failed.' }
    # The top-level install collects FFmpeg, Opus and the compiler runtime alongside Qt.
    & $CMake --install $build --config RelWithDebInfo --prefix $desktopPackage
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
    $installed = Select-String -LiteralPath (Join-Path $build 'CMakeCache.txt') -Pattern '^VCPKG_INSTALLED_DIR:[^=]+=(.+)$'
    $dependencyRoot = if ($installed) { $installed.Matches[0].Groups[1].Value } else { Join-Path $build 'dependencies/vcpkg_installed' }
    $dependencyShare = Join-Path $dependencyRoot 'x64-windows-release/share'
    foreach ($name in 'ffmpeg','svt-av1','aom','dav1d','fastfeat','libvpl','openh264','opus','abseil','amd-amf','ffnvcodec','webrtc-audio-processing') {
        $notice = Join-Path $dependencyShare "$name/copyright"
        if (Test-Path -LiteralPath $notice) {
            Copy-Item -LiteralPath $notice -Destination (Join-Path $notices "$name.txt")
        }
    }
    $updater = Join-Path $package 'BazzarSpectateUpdater.exe'
    $installSources = @("$repo/game/installer/GameProcess.cs", "$repo/game/installer/PluginInstall.cs")
    & $Csc /nologo /target:winexe /platform:x64 "/out:$updater" `
        /reference:System.Windows.Forms.dll /reference:System.Drawing.dll `
        "$repo/game/installer/TestUpdater.cs" @installSources
    if ($LASTEXITCODE) { throw 'Spectate test updater compilation failed.' }
    Copy-Item -LiteralPath $updater -Destination $media

    $manifest = Join-Path $package 'package-manifest.txt'
    $entries = @($TestVersion) + @(Get-ChildItem -LiteralPath $stage -File -Recurse | Sort-Object FullName | ForEach-Object {
        $relative = $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
        $hash = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
        "$hash`t$relative"
    })
    [IO.File]::WriteAllLines($manifest, [string[]]$entries, [Text.UTF8Encoding]::new($false))

    $installer = Join-Path $package 'Install Bazaar Spectate.exe'
    if (!$SkipArchive -or $Install) {
        & $Csc /nologo /target:winexe /platform:x64 "/out:$installer" `
            /reference:System.Windows.Forms.dll /reference:System.IO.Compression.FileSystem.dll `
            "$repo/game/installer/Installer.cs" "$repo/game/installer/StandalonePackage.cs" @installSources
        if ($LASTEXITCODE) { throw 'Game installer compilation failed.' }
    }

    $loaderName = 'BepInEx_win_x64_5.4.23.5.zip'
    $loaderPath = Join-Path $package $loaderName
    $cachedLoader = Join-Path $defaultOut "game-mod/$loaderName"
    if (Test-Path -LiteralPath $cachedLoader) { Copy-Item -LiteralPath $cachedLoader -Destination $loaderPath }
    if (!$SkipArchive) {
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

        $nextArchive = Join-Path $work 'Bazaar-spectate-Windows-x64.zip'
        $currentCommit = (& git -C $repo rev-parse --verify HEAD).Trim()
        if ($LASTEXITCODE -or $currentCommit -cne $sourceCommit) { throw 'The source commit changed during the build.' }
        $finalChanges = @(& git -C $repo status --porcelain --untracked-files=all --ignore-submodules=none)
        if ($LASTEXITCODE) { throw 'Cannot recheck the build source status.' }
        $provenance = Join-Path $package 'source-commit.txt'
        $sourceLabel = if ($sourceChanges -or $finalChanges) { "$sourceCommit-dirty" } else { $sourceCommit }
        [IO.File]::WriteAllText($provenance, "$sourceLabel`n", [Text.UTF8Encoding]::new($false))
        Compress-Archive -LiteralPath @($stage, $installer, $loaderPath, $updater, $manifest, $provenance) `
            -DestinationPath $nextArchive
    }

    if ($Install) {
        $process = Start-Process -FilePath $installer -ArgumentList '--install-game', ('"' + $game + '"') -Wait -PassThru -WindowStyle Hidden
        if ($process.ExitCode -ne 0) { throw 'Local installation failed. Close the game and confirm the staged version is current.' }
    }

    if (Test-Path -LiteralPath $publishedPackage) { [IO.Directory]::Move($publishedPackage, $previous) }
    $moved = $false
    try {
        [IO.Directory]::Move($package, $publishedPackage)
        $moved = $true
        if (!$SkipArchive) {
            if (Test-Path -LiteralPath $archive) { [IO.File]::Replace($nextArchive, $archive, [NullString]::Value) }
            else { [IO.File]::Move($nextArchive, $archive) }
        }
        $committed = $true
    } catch {
        if ($moved) { [IO.Directory]::Move($publishedPackage, $package) }
        if ([IO.Directory]::Exists($previous)) { [IO.Directory]::Move($previous, $publishedPackage) }
        throw
    }
    if ($SkipArchive) { Write-Output (Join-Path $publishedPackage 'BazzarSpectate') } else { Write-Output $archive }
} finally {
    if (($committed -or !(Test-Path -LiteralPath $previous)) -and (Test-Path -LiteralPath $work)) {
        $resolvedWork = (Resolve-Path -LiteralPath $work).Path
        if ((Split-Path -Parent $resolvedWork) -eq $out -and
            (Split-Path -Leaf $resolvedWork) -match '^\.spectate-build-[0-9a-f]{32}$') {
            Remove-Item -LiteralPath $resolvedWork -Recurse -Force
        }
    }
}
