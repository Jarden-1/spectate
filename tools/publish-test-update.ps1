param(
    [Parameter(Mandatory)] [string] $ChannelPath
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$stage = (Resolve-Path -LiteralPath (Join-Path $repo 'out/game-mod/BazzarSpectate')).Path
$version = (Get-Content -LiteralPath (Join-Path $stage 'test-version.txt') -Raw).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+-dev\.\d+$') { throw 'The staged test version is invalid.' }
$release = [version] ($version.Replace('-dev.', '.'))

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

$entries = @($version) + @(Get-ChildItem -LiteralPath $stage -File -Recurse | Sort-Object FullName | ForEach-Object {
    $file = $_
    $relative = $file.FullName.Substring($stage.Length + 1).Replace('\', '/')
    $hash = (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
    $object = Join-Path $objects $hash
    if (!(Test-Path -LiteralPath $object)) {
        $partial = "$object.$([Guid]::NewGuid().ToString('N')).pending"
        Copy-Item -LiteralPath $file.FullName -Destination $partial
        try { [IO.File]::Move($partial, $object) }
        finally { if (Test-Path -LiteralPath $partial) { Remove-Item -LiteralPath $partial } }
    }
    "$hash`t$relative"
})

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
