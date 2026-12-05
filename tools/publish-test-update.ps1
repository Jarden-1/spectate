param(
    [Parameter(Mandatory)] [string] $ChannelPath,
    [switch] $VerifyDownload,
    [string] $DownloadPage,
    [string] $PackageRoot,
    [string] $ArchivePath
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (!$PackageRoot) { $PackageRoot = Join-Path $repo 'out/game-mod' }
if (!$ArchivePath) { $ArchivePath = Join-Path $repo 'out/Bazaar-spectate-Windows-x64.zip' }
$stage = (Resolve-Path -LiteralPath (Join-Path $PackageRoot 'BazzarSpectate')).Path
$version = (Get-Content -LiteralPath (Join-Path $stage 'test-version.txt') -Raw).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+-dev\.\d+$') { throw 'The staged test version is invalid.' }
$release = [version] ($version.Replace('-dev.', '.'))
$entries = @(Get-Content -LiteralPath (Join-Path (Split-Path -Parent $stage) 'package-manifest.txt'))
if ($entries[0] -cne $version) { throw 'The package manifest version differs from the staged installation.' }
$actual = @($version) + @(Get-ChildItem -LiteralPath $stage -File -Recurse | Sort-Object FullName | ForEach-Object {
    $relative = $_.FullName.Substring($stage.Length + 1).Replace('\', '/')
    $hash = (Get-FileHash -LiteralPath $_.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    "$hash`t$relative"
})
if (Compare-Object $entries $actual -SyncWindow 0) { throw 'Staged files differ from the package manifest.' }

if ($VerifyDownload) {
    $page = if ($DownloadPage) { Get-Content -LiteralPath $DownloadPage -Raw }
        else { Get-Content -LiteralPath (Join-Path $repo 'website/spectate/index.html') -Raw }
    $expectedBadge = if ($DownloadPage) { '<span class="version">' + $version + '</span>' }
        else { '<span class="version">测试版</span>' }
    if (!$page.Contains($expectedBadge)) {
        throw 'The download page version differs from the package manifest.'
    }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $ArchivePath).Path)
    try {
        $zipFiles = @{}
        foreach ($entry in $zip.Entries) {
            if (!$entry.Name) { continue }
            $key = $entry.FullName.Replace('\', '/')
            if ($zipFiles.ContainsKey($key)) { throw "Duplicate ZIP entry: $key" }
            $zipFiles[$key] = $entry
        }
        if (!$zipFiles.ContainsKey('Install Bazaar Spectate.exe') -or !$zipFiles.ContainsKey('package-manifest.txt') -or
            @($zipFiles.Keys -like 'BazzarSpectate/*').Count -ne ($entries.Count - 1)) {
            throw 'The download ZIP is incomplete or contains extra plugin files.'
        }
        $manifestReader = [IO.StreamReader]::new($zipFiles['package-manifest.txt'].Open())
        try { $zipManifest = @($manifestReader.ReadToEnd().TrimEnd() -split '\r?\n') }
        finally { $manifestReader.Dispose() }
        if (Compare-Object $entries $zipManifest -SyncWindow 0) { throw 'The ZIP manifest differs from the staged package.' }
        $sha = [Security.Cryptography.SHA256]::Create()
        try {
            foreach ($row in ($entries | Select-Object -Skip 1)) {
                $expected, $relative = $row -split "`t", 2
                $entry = $zipFiles["BazzarSpectate/$relative"]
                if (!$entry) { throw "Missing ZIP entry: $relative" }
                $stream = $entry.Open()
                try { $hash = [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-', '').ToLowerInvariant() }
                finally { $stream.Dispose() }
                if ($hash -cne $expected) { throw "ZIP hash mismatch: $relative" }
            }
        } finally { $sha.Dispose() }
    } finally { $zip.Dispose() }
}

$channel = [IO.Path]::GetFullPath($ChannelPath)
if ($channel.Equals($stage, 'OrdinalIgnoreCase') -or
    $channel.StartsWith("$stage\", 'OrdinalIgnoreCase')) {
    throw 'The test channel must be outside the staged installation.'
}
$manifest = Join-Path $channel 'manifest.txt'
$prior = @()
if (Test-Path -LiteralPath $manifest) {
    $prior = @(Get-Content -LiteralPath $manifest)
    if (!$prior -or $prior[0] -notmatch '^\d+\.\d+\.\d+-dev\.\d+$') {
        throw 'The published test version is invalid.'
    }
    $published = [version] ($prior[0].Replace('-dev.', '.'))
    if ($release -lt $published) {
        throw "Cannot publish $version over $($prior[0])."
    }
}
$objects = Join-Path $channel 'objects'
New-Item -ItemType Directory -Path $objects -Force | Out-Null

foreach ($row in ($entries | Select-Object -Skip 1)) {
    $hash, $relative = $row -split "`t", 2
    $object = Join-Path $objects $hash
    if (Test-Path -LiteralPath $object) {
        if ((Get-FileHash -LiteralPath $object -Algorithm SHA256).Hash -ne $hash) {
            throw "A channel object has the wrong hash: $hash"
        }
    } else {
        $partial = "$object.$([Guid]::NewGuid().ToString('N')).pending"
        Copy-Item -LiteralPath (Join-Path $stage $relative) -Destination $partial
        try { [IO.File]::Move($partial, $object) }
        finally { if (Test-Path -LiteralPath $partial) { Remove-Item -LiteralPath $partial } }
    }
}

if ($prior -and $published -eq $release -and (Compare-Object $prior $entries -SyncWindow 0)) {
    throw 'Increment -TestVersion before publishing a different build.'
}
$pending = "$manifest.$([Guid]::NewGuid().ToString('N')).pending"
[IO.File]::WriteAllLines($pending, [string[]]$entries, [Text.UTF8Encoding]::new($false))
try {
    if (Test-Path -LiteralPath $manifest) {
        [IO.File]::Replace($pending, $manifest, [System.Management.Automation.Language.NullString]::Value)
    } else {
        [IO.File]::Move($pending, $manifest)
    }
} finally {
    if (Test-Path -LiteralPath $pending) { Remove-Item -LiteralPath $pending }
}
Write-Output "$version · $channel"
