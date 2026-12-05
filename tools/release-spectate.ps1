param(
    [Parameter(Mandatory)] [ValidatePattern('^\d+\.\d+\.\d+-dev\.\d+$')] [string] $Version,
    [string] $GamePath,
    [string] $Csc,
    [string] $CMake = 'cmake',
    [switch] $UseStagedBuild,
    [ValidatePattern('^[a-zA-Z0-9_.@-]+$')] [string] $PublishHost,
    [uri] $PublicBaseUrl = 'https://bazaar.zhanghaoyang.cn'
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
if (!$UseStagedBuild) {
    if (!$GamePath -or !$Csc) { throw 'Supply the game path and C# compiler to build the release.' }
    & "$PSScriptRoot/build-game-mod.ps1" -GamePath $GamePath -Csc $Csc -CMake $CMake -TestVersion $Version
}
$staged = (Get-Content -LiteralPath "$repo/out/game-mod/BazzarSpectate/test-version.txt" -Raw).Trim()
if ($staged -cne $Version) { throw "Staged package is $staged, expected $Version." }

$release = (New-Item -ItemType Directory -Path "$repo/out/releases/$Version" -Force).FullName
$page = Join-Path $release 'index.html'
$template = Get-Content -LiteralPath "$repo/website/spectate/index.html" -Raw
$marker = '<span class="version">测试版</span>'
if ([regex]::Matches($template, [regex]::Escape($marker)).Count -ne 1) { throw 'Expected one download version marker.' }
$template.Replace($marker, ('<span class="version">' + $Version + '</span>')) |
    Set-Content -LiteralPath $page -Encoding utf8 -NoNewline
$channel = Join-Path $release 'test-update'
& "$PSScriptRoot/publish-test-update.ps1" -ChannelPath $channel -VerifyDownload -DownloadPage $page
$archive = 'Bazaar-spectate-Windows-x64.zip'
Copy-Item -LiteralPath "$repo/out/$archive" -Destination (Join-Path $release $archive)
$archivePath = Join-Path $release $archive
$hash = (Get-FileHash -LiteralPath $archivePath -Algorithm SHA256).Hash.ToLowerInvariant()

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
    & ssh -o BatchMode=yes $PublishHost "python3 $remote/publish-spectate-site.py $remote $hash"
    if ($LASTEXITCODE) { throw "Publication failed. Remote staging directory: $remote" }

    $base = $PublicBaseUrl.AbsoluteUri.TrimEnd('/')
    $public = (New-Item -ItemType Directory -Path (Join-Path $release 'public-verification') -Force).FullName
    foreach ($path in @('download', 'test-update/manifest.txt', "files/$archive")) {
        $name = ($path -split '/')[-1]
        $timeout = if ($name -eq $archive) { 300 } else { 20 }
        Invoke-WebRequest -Uri "$base/${path}?release=$Version" -OutFile (Join-Path $public $name) -TimeoutSec $timeout -NoProxy
    }
    if (!(Get-Content -LiteralPath "$public/download" -Raw).Contains('<span class="version">' + $Version + '</span>') -or
        (Get-FileHash -LiteralPath "$public/manifest.txt").Hash -ne (Get-FileHash -LiteralPath "$channel/manifest.txt").Hash -or
        (Get-FileHash -LiteralPath "$public/$archive").Hash -ne $hash) {
        throw 'Public download page, manifest, or ZIP disagrees with the verified release.'
    }
}
Write-Output "Verified $Version · $hash · $release"
