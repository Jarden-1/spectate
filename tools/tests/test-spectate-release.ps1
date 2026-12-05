$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent (Split-Path -Parent $PSScriptRoot)
$releaseScript = Join-Path $repo 'tools/release-spectate.ps1'
$commit = (& git -C $repo rev-parse --verify HEAD).Trim()
if ($LASTEXITCODE) { throw 'Cannot determine the fixture source commit.' }
$version = '0.0.0-dev.9999'
$fixtures = Join-Path $repo "out/release-test/$([Guid]::NewGuid().ToString('N'))"

function New-Candidate($Name, $SourceCommit) {
    $folder = Join-Path $fixtures $Name
    $stage = (New-Item -ItemType Directory -Path "$folder/BazzarSpectate" -Force).FullName
    Set-Content -LiteralPath "$stage/test-version.txt" -Value $version -Encoding ascii
    Set-Content -LiteralPath "$stage/payload.txt" -Value $Name -Encoding ascii
    $manifest = @($version) + @(Get-ChildItem -LiteralPath $stage -File | Sort-Object Name | ForEach-Object {
        "$((Get-FileHash -LiteralPath $_.FullName).Hash.ToLowerInvariant())`t$($_.Name)"
    })
    Set-Content -LiteralPath "$folder/package-manifest.txt" -Value $manifest -Encoding utf8
    Set-Content -LiteralPath "$folder/source-commit.txt" -Value $SourceCommit -Encoding ascii
    Set-Content -LiteralPath "$folder/Install Bazaar Spectate.exe" -Value 'installer stub' -Encoding ascii
    $archive = Join-Path $fixtures "$Name.zip"
    Compress-Archive -Path "$folder/*" -DestinationPath $archive
    return $archive
}

$archives = @((New-Candidate first $commit), (New-Candidate second $commit))
$jobs = foreach ($archive in $archives) {
    Start-Job -ArgumentList $releaseScript, $version, $archive -ScriptBlock {
        param($Script, $Version, $Archive)
        $ErrorActionPreference = 'Stop'
        & $Script -Version $Version -UseStagedBuild -StagedArchive $Archive
    }
}
$released = @()
try {
    foreach ($job in $jobs) {
        $result = @(Receive-Job -Job $job -Wait)
        if ($job.State -ne 'Completed' -or $result[-1] -notmatch '^Verified .+ · [a-f0-9]{64} · (.+)$') {
            throw 'A concurrent release failed.'
        }
        $released += $Matches[1]
    }
} finally { $jobs | Remove-Job -Force }

if ($released[0] -eq $released[1]) { throw 'Parallel releases used the same candidate directory.' }
for ($index = 0; $index -lt $released.Count; $index++) {
    $folder = $released[$index]
    $record = Get-Content -LiteralPath "$folder/release.json" -Raw | ConvertFrom-Json
    $hash = (Get-FileHash -LiteralPath $archives[$index]).Hash.ToLowerInvariant()
    $standaloneHash = (Get-FileHash -LiteralPath "$folder/Bazaar-Spectate-Setup-x64.exe").Hash.ToLowerInvariant()
    $payload = (Get-Content -LiteralPath "$folder/verified-package/BazzarSpectate/payload.txt" -Raw).Trim()
    $wire = "$((Get-FileHash -LiteralPath "$folder/verified-package/BazzarSpectate/payload.txt").Hash.ToLowerInvariant())`tpayload.txt"
    if ($record.sourceCommit -cne $commit -or $record.version -cne $version -or $record.archiveSha256 -cne $hash -or
        $record.installerSha256 -cne $standaloneHash -or
        $payload -cne [IO.Path]::GetFileNameWithoutExtension($archives[$index]) -or
        !(Get-Content -LiteralPath "$folder/test-update/manifest.txt").Contains($wire)) {
        throw 'The release provenance, archive, and channel disagree.'
    }
}

$dirty = New-Candidate dirty "$commit-dirty"
try {
    & $releaseScript -Version $version -UseStagedBuild -StagedArchive $dirty
    throw 'Dirty source unexpectedly reached publication.'
} catch {
    if ($_.Exception.Message -notlike '*differs from the clean release commit*') { throw }
}
Write-Output 'Parallel release isolation, ZIP provenance, and dirty-source rejection passed.'
