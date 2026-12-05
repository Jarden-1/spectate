param(
    [Parameter(Mandatory)] [ValidatePattern('^\d+\.\d+\.\d+-dev\.\d+$')] [string] $Version,
    [string] $GamePath,
    [string] $Csc,
    [string] $CMake = 'cmake',
    [switch] $UseStagedBuild,
    [string] $StagedArchive,
    [ValidatePattern('^[a-zA-Z0-9_.@-]+$')] [string] $PublishHost,
    [uri] $PublicBaseUrl = 'https://bazaar.zhanghaoyang.cn'
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$commit = (& git -C $repo rev-parse --verify HEAD).Trim()
if ($LASTEXITCODE -or $commit -cnotmatch '^[a-f0-9]{40}$') { throw 'Cannot identify the release source commit.' }
if ($StagedArchive -and !$UseStagedBuild) { throw 'Use -StagedArchive together with -UseStagedBuild.' }
$release = (New-Item -ItemType Directory -Path "$repo/out/releases/$Version/$([Guid]::NewGuid().ToString('N'))" -Force).FullName
$archive = 'Bazaar-spectate-Windows-x64.zip'
$archivePath = Join-Path $release $archive
$exe = 'Bazaar-Spectate-Setup-x64.exe'
$exePath = Join-Path $release $exe
if (!$UseStagedBuild) {
    if (!$GamePath -or !$Csc) { throw 'Supply the game path and C# compiler to build the release.' }
    & "$PSScriptRoot/build-game-mod.ps1" -GamePath $GamePath -Csc $Csc -CMake $CMake -TestVersion $Version -ArtifactRoot $release
} else {
    if (!$StagedArchive) { $StagedArchive = Join-Path $repo "out/$archive" }
    $inputStream = [IO.File]::Open((Resolve-Path -LiteralPath $StagedArchive).Path,
        [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::Read)
    try {
        $outputStream = [IO.File]::Open($archivePath, [IO.FileMode]::CreateNew)
        try { $inputStream.CopyTo($outputStream) }
        finally { $outputStream.Dispose() }
    } finally { $inputStream.Dispose() }
}
$packageRoot = Join-Path $release 'verified-package'
Expand-Archive -LiteralPath $archivePath -DestinationPath $packageRoot
$packageCommit = (Get-Content -LiteralPath "$packageRoot/source-commit.txt" -Raw).Trim()
if ($packageCommit -cne $commit) { throw "Candidate source '$packageCommit' differs from the clean release commit '$commit'." }
$staged = (Get-Content -LiteralPath "$packageRoot/BazzarSpectate/test-version.txt" -Raw).Trim()
if ($staged -cne $Version) { throw "Staged package is $staged, expected $Version." }

$page = Join-Path $release 'index.html'
$previousEncoding = [Console]::OutputEncoding
try {
    [Console]::OutputEncoding = [Text.Encoding]::UTF8
    $template = (& git -C $repo show "${commit}:website/spectate/index.html") -join "`n"
    if ($LASTEXITCODE) { throw 'Cannot read the download page from the candidate source commit.' }
} finally { [Console]::OutputEncoding = $previousEncoding }
$marker = '<span class="version">测试版</span>'
if ([regex]::Matches($template, [regex]::Escape($marker)).Count -ne 1) { throw 'Expected one download version marker.' }
$asset = 'website/spectate/card-table.webp'
$art = Join-Path $release 'card-table.webp'
$assetInfo = [Diagnostics.ProcessStartInfo]::new('git')
$assetInfo.UseShellExecute = $false
$assetInfo.RedirectStandardOutput = $true
foreach ($argument in @('-C', $repo, 'cat-file', 'blob', "${commit}:$asset")) {
    $assetInfo.ArgumentList.Add($argument)
}
$assetProcess = [Diagnostics.Process]::Start($assetInfo)
try {
    $stream = [IO.File]::Create($art)
    try { $assetProcess.StandardOutput.BaseStream.CopyTo($stream) }
    finally { $stream.Dispose() }
    $assetProcess.WaitForExit()
    if ($assetProcess.ExitCode) { throw 'Cannot read the site image from the candidate source.' }
} finally { $assetProcess.Dispose() }
$inline = [Convert]::ToBase64String([IO.File]::ReadAllBytes($art))
$template.Replace($marker, ('<span class="version">' + $Version + '</span>')).Replace(
    'src="card-table.webp"', ('src="data:image/webp;base64,' + $inline + '"')) |
    Set-Content -LiteralPath $page -Encoding utf8 -NoNewline
$stub = Join-Path $packageRoot 'Install Bazaar Spectate.exe'
& "$PSScriptRoot/build-standalone-installer.ps1" -Stub $stub -Archive $archivePath -OutputPath $exePath
$channel = Join-Path $release 'test-update'
& "$PSScriptRoot/publish-test-update.ps1" -ChannelPath $channel -VerifyDownload -DownloadPage $page `
    -PackageRoot $packageRoot -ArchivePath $archivePath
$hash = (Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash.ToLowerInvariant()
$exeHash = (Get-FileHash -LiteralPath $exePath -Algorithm SHA256).Hash.ToLowerInvariant()
[ordered]@{ version = $Version; sourceCommit = $commit; archiveSha256 = $hash; installerSha256 = $exeHash } |
    ConvertTo-Json | Set-Content -LiteralPath "$release/release.json" -Encoding utf8

if ($PublishHost) {
    if ($PublishHost.StartsWith('-')) { throw 'An SSH host must not begin with a dash.' }
    $site = '/var/www/bazzar-spectate'
    $remote = & ssh -o BatchMode=yes $PublishHost "mktemp -d $site/.publish.XXXXXXXXXX"
    if ($LASTEXITCODE -or $remote -notmatch '^/var/www/bazzar-spectate/\.publish\.[A-Za-z0-9]{10}$') {
        throw 'Could not allocate an isolated publication directory.'
    }
    $target = "${PublishHost}:${remote}/"
    & scp -o BatchMode=yes $archivePath $page "$channel/manifest.txt" "$PSScriptRoot/publish-spectate-site.py" $target
    if ($LASTEXITCODE) { throw "Upload failed. Remote staging directory: $remote" }
    & ssh -o BatchMode=yes $PublishHost "python3 $remote/publish-spectate-site.py $remote $hash $commit $exeHash"
    if ($LASTEXITCODE) { throw "Publication failed. Remote staging directory: $remote" }

    $base = $PublicBaseUrl.AbsoluteUri.TrimEnd('/')
    $public = (New-Item -ItemType Directory -Path (Join-Path $release 'public-verification') -Force).FullName
    foreach ($path in @('download', 'test-update/manifest.txt', "files/$archive", "files/$exe")) {
        $name = ($path -split '/')[-1]
        $timeout = if ($name -in $archive, $exe) { 300 } else { 20 }
        Invoke-WebRequest -Uri "$base/${path}?release=$Version" -OutFile (Join-Path $public $name) -TimeoutSec $timeout -NoProxy
    }
    if (!(Get-Content -LiteralPath "$public/download" -Raw).Contains('<span class="version">' + $Version + '</span>') -or
        (Get-FileHash -LiteralPath "$public/manifest.txt").Hash -ne (Get-FileHash -LiteralPath "$channel/manifest.txt").Hash -or
        (Get-FileHash -LiteralPath "$public/$archive").Hash -ne $hash -or
        (Get-FileHash -LiteralPath "$public/$exe").Hash -ne $exeHash) {
        throw 'Public page, update manifest, ZIP or EXE disagrees with the verified release.'
    }
}
Write-Output "Verified $Version · $hash · $release"
