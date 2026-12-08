param(
    [Parameter(Mandatory)] [string] $Csc,
    [string] $Archive,
    [string] $StandaloneInstaller
)

$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path (Join-Path $PSScriptRoot '../..')).Path
$temp = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
$fixture = Join-Path $temp ("spectate-install-test-" + [Guid]::NewGuid().ToString('N'))
$game = Join-Path $fixture 'Game with spaces'
$loader = Join-Path $game 'BepInEx'
$installed = Join-Path $loader 'plugins/BazzarSpectate'
$package = Join-Path $fixture 'package'
$payload = Join-Path $package 'BazzarSpectate'
$updaterName = 'BazzarSpectateUpdater.exe'
$installer = Join-Path $package 'Install Bazaar Spectate.exe'
$actor = $null
$worker = $null

function Invoke-Checked([string] $Program, [string[]] $Arguments, [int] $Expected = 0) {
    $process = Start-Process -FilePath $Program -ArgumentList $Arguments -PassThru -WindowStyle Hidden
    if (!$process.WaitForExit(45000)) {
        Stop-Process -Id $process.Id
        throw "Timed out: $Program"
    }
    if ($process.ExitCode -ne $Expected) { throw "Unexpected exit code $($process.ExitCode): $Program" }
}

function Compile([string] $Output, [string[]] $Sources, [string[]] $References = @(), [string] $Target = 'winexe') {
    & $Csc /nologo "/target:$Target" /platform:x64 "/out:$Output" @References @Sources
    if ($LASTEXITCODE) { throw "Cannot compile $Output" }
}

function Assert-Installed([string] $Expected) {
    $actual = (Get-Content -LiteralPath (Join-Path $installed 'test-version.txt') -Raw).Trim()
    if ($actual -cne $Expected) { throw "Expected $Expected, installed $actual" }
}

try {
    New-Item -ItemType Directory -Path "$game/TheBazaar_Data/Managed", "$loader/core", $package -Force | Out-Null
    New-Item -ItemType File -Path "$game/TheBazaar_Data/Managed/TheBazaarRuntime.dll", "$loader/core/BepInEx.dll" | Out-Null
    $actorSource = Join-Path $fixture 'FakeGame.cs'
    @'
using System.IO;
using System.Threading;

internal static class FakeGame
{
    private static void Main(string[] args)
    {
        while (!File.Exists(args[0])) Thread.Sleep(50);
    }
}
'@ | Set-Content -LiteralPath $actorSource -Encoding utf8
    $gameExe = Join-Path $game 'TheBazaar.exe'
    Compile $gameExe @($actorSource) @() 'exe'

    if ($Archive) {
        Expand-Archive -LiteralPath $Archive -DestinationPath $package
    } else {
        New-Item -ItemType Directory -Path "$payload/media", "$payload/companion/plugins/platforms" -Force | Out-Null
        $sources = @("$repo/game/installer/GameProcess.cs", "$repo/game/installer/PluginInstall.cs")
        Compile $installer ($sources + "$repo/game/installer/Installer.cs" + "$repo/game/installer/StandalonePackage.cs") @(
            '/reference:System.Windows.Forms.dll', '/reference:System.IO.Compression.FileSystem.dll')
        Compile (Join-Path "$payload/media" $updaterName) ($sources + "$repo/game/installer/TestUpdater.cs") @(
            '/reference:System.Windows.Forms.dll', '/reference:System.Drawing.dll')
        Set-Content -LiteralPath "$payload/test-version.txt" -Value '0.3.0-dev.30' -Encoding utf8
        Set-Content -LiteralPath "$payload/BazzarSpectate.dll" -Value 'fixture plugin' -Encoding utf8
        Set-Content -LiteralPath "$payload/media/spectate-game-bridge.exe" -Value 'fixture bridge' -Encoding utf8
        Set-Content -LiteralPath "$payload/companion/ratcast.exe" -Value 'fixture companion' -Encoding utf8
        Set-Content -LiteralPath "$payload/companion/plugins/platforms/qwindows.dll" -Value 'fixture Qt platform' -Encoding utf8
        $manifest = @('0.3.0-dev.30') + @(Get-ChildItem -LiteralPath $payload -Recurse -File | Sort-Object FullName | ForEach-Object {
            $relative = $_.FullName.Substring($payload.Length + 1).Replace('\', '/')
            (Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant() + [char]9 + $relative
        })
        Set-Content -LiteralPath "$package/package-manifest.txt" -Value $manifest -Encoding utf8
    }

    $initial = (Get-Content -LiteralPath "$payload/test-version.txt" -Raw).Trim()
    if ($initial -notmatch '^(\d+\.\d+\.\d+-dev\.)(\d+)$') { throw 'Invalid fixture version' }
    $next = $Matches[1] + (1 + [int] $Matches[2])
    Invoke-Checked $installer @('--install-game', ('"' + $game + '"'))
    Assert-Installed $initial
    $updater = Join-Path $loader $updaterName
    foreach ($file in @(Get-Content -LiteralPath "$package/package-manifest.txt" | Select-Object -Skip 1)) {
        $hash, $relative = $file -split '\t', 2
        if ((Get-FileHash -LiteralPath (Join-Path $installed $relative)).Hash -ne $hash) {
            throw "Installed file differs: $relative"
        }
    }

    $standaloneDir = (New-Item -ItemType Directory -Path "$fixture/standalone only").FullName
    $standalone = Join-Path $standaloneDir 'Bazaar-Spectate-Setup-x64.exe'
    if ($StandaloneInstaller) {
        Copy-Item -LiteralPath $StandaloneInstaller -Destination $standalone
    } else {
        $sourceArchive = $Archive
        if (!$sourceArchive) {
            $sourceArchive = Join-Path $fixture 'fixture.zip'
            Compress-Archive -Path "$package/*" -DestinationPath $sourceArchive
        }
        & "$repo/tools/build-standalone-installer.ps1" -Stub $installer -Archive $sourceArchive -OutputPath $standalone
    }
    Invoke-Checked $standalone @('--install-game', ('"' + $game + '"'))
    Assert-Installed $initial
    if ($Archive) {
        $clean = Join-Path $fixture 'Clean game'
        New-Item -ItemType Directory -Path "$clean/TheBazaar_Data/Managed", "$clean/MonoBleedingEdge" -Force | Out-Null
        Copy-Item -LiteralPath $gameExe -Destination "$clean/TheBazaar.exe"
        New-Item -ItemType File -Path "$clean/TheBazaar_Data/Managed/TheBazaarRuntime.dll" | Out-Null
        Invoke-Checked $standalone @('--install-game', ('"' + $clean + '"'))
        if (!(Test-Path -LiteralPath "$clean/BepInEx/core/BepInEx.dll") -or
            (Get-Content -LiteralPath "$clean/BepInEx/plugins/BazzarSpectate/test-version.txt" -Raw).Trim() -ne $initial) {
            throw 'Standalone installer failed to install the bundled loader and plugin into a clean game.'
        }
    }
    $damaged = Join-Path $standaloneDir 'damaged.exe'
    Copy-Item -LiteralPath $standalone -Destination $damaged
    $stream = [IO.File]::OpenWrite($damaged)
    try {
        $null = $stream.Seek(-8, [IO.SeekOrigin]::End)
        $bytes = [BitConverter]::GetBytes([long]-1)
        $stream.Write($bytes, 0, $bytes.Length)
    } finally { $stream.Dispose() }
    Invoke-Checked $damaged @('--install-game', ('"' + $game + '"')) 1
    Assert-Installed $initial

    # Reconstruct the first rename of an interrupted install, then retry with an invalid package.
    # Recovery must happen before the next candidate is validated.
    $recovery = Join-Path $loader 'BazzarSpectate.previous'
    [IO.Directory]::Move($installed, $recovery)
    $manifestPath = Join-Path $package 'package-manifest.txt'
    $savedManifest = Join-Path $fixture 'saved-package-manifest.txt'
    [IO.File]::Move($manifestPath, $savedManifest)
    try {
        Invoke-Checked $installer @('--install-game', ('"' + $game + '"')) 1
        Assert-Installed $initial
        if (Test-Path -LiteralPath $recovery) { throw 'Installer did not consume the recovery copy' }
    } finally {
        [IO.File]::Move($savedManifest, $manifestPath)
    }

    $channel = Join-Path $fixture 'channel'
    $objects = Join-Path $channel 'objects'
    New-Item -ItemType Directory -Path $objects -Force | Out-Null
    $versionFile = Join-Path $fixture 'new-version.txt'
    Set-Content -LiteralPath $versionFile -Value $next -Encoding utf8
    $versionHash = (Get-FileHash -LiteralPath $versionFile).Hash.ToLowerInvariant()
    $rows = @(Get-Content -LiteralPath "$package/package-manifest.txt" | Select-Object -Skip 1 | ForEach-Object {
        if ($_ -match '\ttest-version\.txt$') { $versionHash + [char]9 + 'test-version.txt' } else { $_ }
    })
    Set-Content -LiteralPath "$channel/manifest.txt" -Value (@($next) + $rows) -Encoding utf8
    Set-Content -LiteralPath "$loader/BazzarSpectate.update-source.txt" -Value $channel -Encoding utf8
    $probeOutput = Join-Path $fixture 'probe.txt'
    $probe = Start-Process -FilePath $updater -ArgumentList '--probe-from-game' -WindowStyle Hidden -PassThru -RedirectStandardOutput $probeOutput
    if (!$probe.WaitForExit(15000)) {
        Stop-Process -Id $probe.Id
        throw 'Update probe timed out'
    }
    if ($probe.ExitCode -ne 0 -or (Get-Content -LiteralPath $probeOutput -Raw).Trim() -cne "available|$next") {
        throw 'The installed updater did not offer the new version'
    }

    # Older companions still read this status file instead of probe stdout.
    Invoke-Checked $updater @('--check-from-game')
    $legacyStatus = Join-Path $loader 'BazzarSpectate.update-status.txt'
    if ((Get-Content -LiteralPath $legacyStatus -Raw).Trim() -cne "available|$next") {
        throw 'The legacy updater check no longer reports the offered version'
    }
    Assert-Installed $initial

    Set-Content -LiteralPath "$objects/$versionHash" -Value 'corrupt update' -Encoding utf8
    [IO.Directory]::Move($installed, $recovery)
    Invoke-Checked $updater @('--apply-source', ('"' + $channel + '"')) 1
    Assert-Installed $initial
    if (Test-Path -LiteralPath $recovery) { throw 'Updater did not consume the recovery copy' }

    # Older updaters kept their rollback copy inside a random staging directory.
    $legacyWork = Join-Path $loader ('.su-' + [IO.Path]::GetRandomFileName())
    New-Item -ItemType Directory -Path $legacyWork | Out-Null
    $legacyBackup = Join-Path $legacyWork 'previous'
    [IO.Directory]::Move($installed, $legacyBackup)
    Invoke-Checked $updater @('--apply-source', ('"' + $channel + '"')) 1
    Assert-Installed $initial
    if (Test-Path -LiteralPath $legacyBackup) { throw 'Updater did not recover the legacy staging copy' }
    Copy-Item -LiteralPath $versionFile -Destination "$objects/$versionHash" -Force

    $stop = Join-Path $fixture 'close-game.txt'
    $actor = Start-Process -FilePath $gameExe -ArgumentList ('"' + $stop + '"') -WindowStyle Hidden -PassThru
    $worker = Start-Process -FilePath $updater -ArgumentList '--from-game' -WindowStyle Hidden -PassThru
    $status = Join-Path $loader 'BazzarSpectate.update-status.txt'
    $deadline = [DateTime]::UtcNow.AddSeconds(25)
    do {
        Start-Sleep -Milliseconds 100
        $message = if (Test-Path -LiteralPath $status) { Get-Content -LiteralPath $status -Raw -ErrorAction SilentlyContinue }
        if ($worker.HasExited) { throw "Updater exited before the fixture game: $message" }
    } until ($message -like "$next 已下载*" -or [DateTime]::UtcNow -ge $deadline)
    if ($message -notlike "$next 已下载*") { throw "Updater did not stage the package while the game was open: $message" }
    Assert-Installed $initial
    New-Item -ItemType File -Path $stop | Out-Null
    if (!$actor.WaitForExit(8000) -or !$worker.WaitForExit(20000) -or $worker.ExitCode -ne 0) {
        throw 'Updater did not complete after the fixture game closed'
    }
    Assert-Installed $next

    Invoke-Checked $installer @('--install-game', ('"' + $game + '"')) 1
    Assert-Installed $next
    Write-Output "ZIP and standalone EXE install, damaged EXE rejection, interrupted recovery, update discovery, apply on close, and downgrade rejection passed ($initial → $next)."

    $otherPlugin = Join-Path $loader 'plugins/OtherPlugin.dll'
    $configuration = Join-Path $loader 'config/BazaarSpectate.cfg'
    $recording = Join-Path $fixture 'recording.mp4'
    $backup = Join-Path $loader 'BazzarSpectate.previous'
    New-Item -ItemType Directory -Path (Split-Path -Parent $configuration), $backup -Force | Out-Null
    foreach ($kept in @($otherPlugin, $configuration, $recording)) {
        Set-Content -LiteralPath $kept -Value 'keep'
    }
    Copy-Item -LiteralPath "$installed/test-version.txt", "$installed/BazzarSpectate.dll" -Destination $backup
    $uninstallStop = Join-Path $fixture 'close-game-for-uninstall.txt'
    $actor = Start-Process -FilePath $gameExe -ArgumentList ('"' + $uninstallStop + '"') -WindowStyle Hidden -PassThru
    $worker = Start-Process -FilePath $updater -ArgumentList '--uninstall-from-game' -WindowStyle Hidden -PassThru
    $deadline = [DateTime]::UtcNow.AddSeconds(10)
    do {
        Start-Sleep -Milliseconds 100
        $message = Get-Content -LiteralPath $status -Raw -ErrorAction SilentlyContinue
        if ($worker.HasExited) { throw "Uninstaller exited before the fixture game: $message" }
    } until ($message -like '已确认卸载*' -or [DateTime]::UtcNow -ge $deadline)
    if ($message -notlike '已确认卸载*') { throw "Uninstaller did not wait for game exit: $message" }
    Assert-Installed $next
    New-Item -ItemType File -Path $uninstallStop | Out-Null
    if (!$actor.WaitForExit(8000) -or !$worker.WaitForExit(15000) -or $worker.ExitCode -ne 0) {
        throw 'Uninstaller did not complete after the fixture game closed'
    }
    foreach ($removed in @($installed, $backup, "$loader/BazzarSpectate.removed")) {
        if (Test-Path -LiteralPath $removed) { throw "Uninstall left a loadable or recoverable copy: $removed" }
    }
    foreach ($kept in @($otherPlugin, $configuration, $recording, "$loader/core/BepInEx.dll", $gameExe)) {
        if (!(Test-Path -LiteralPath $kept)) { throw "Uninstall removed a file outside the plugin: $kept" }
    }
    Invoke-Checked $standalone @('--install-game', ('"' + $game + '"'))
    Assert-Installed $initial

    $linkTarget = (New-Item -ItemType Directory -Path "$fixture/linked-recordings").FullName
    $linkedRecording = Join-Path $linkTarget 'keep.mp4'
    Set-Content -LiteralPath $linkedRecording -Value 'keep'
    $junction = Join-Path $installed 'linked-recordings'
    New-Item -ItemType Junction -Path $junction -Target $linkTarget | Out-Null
    try {
        Invoke-Checked $updater @('--uninstall-from-game') 1
        if (!(Test-Path -LiteralPath $linkedRecording) -or (Get-Content -LiteralPath $status -Raw) -notlike '卸载失败*') {
            throw 'Uninstaller did not reject a linked directory with its files intact'
        }
        Assert-Installed $initial
    } finally {
        [IO.Directory]::Delete($junction)
    }
    Write-Output 'Uninstall on game exit, preservation of sibling files, reinstall, and linked directory rejection passed.'
} finally {
    foreach ($process in @($actor, $worker)) {
        if ($process -and !$process.HasExited) { Stop-Process -Id $process.Id }
    }
    if (Test-Path -LiteralPath $fixture) {
        $resolved = (Resolve-Path -LiteralPath $fixture).Path
        if (![IO.Path]::GetDirectoryName($resolved).Equals($temp, 'OrdinalIgnoreCase') -or
            [IO.Path]::GetFileName($resolved) -notmatch '^spectate-install-test-[a-f0-9]{32}$') {
            throw 'Refusing to remove an unexpected fixture directory'
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
