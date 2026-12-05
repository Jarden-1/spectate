param(
    [Parameter(Mandatory)] [string] $Stub,
    [Parameter(Mandatory)] [string] $Archive,
    [Parameter(Mandatory)] [string] $OutputPath
)

$ErrorActionPreference = 'Stop'
$archiveFile = Get-Item -LiteralPath $Archive
if ($archiveFile.Length -le 0 -or $archiveFile.Length -gt 256MB) { throw 'Invalid standalone installer payload size.' }
$output = [IO.File]::Open($OutputPath, [IO.FileMode]::CreateNew)
try {
    foreach ($path in @($Stub, $archiveFile.FullName)) {
        $inputFile = [IO.File]::Open((Resolve-Path -LiteralPath $path).Path, [IO.FileMode]::Open,
            [IO.FileAccess]::Read, [IO.FileShare]::Read)
        try { $inputFile.CopyTo($output) }
        finally { $inputFile.Dispose() }
    }
    $footer = [IO.BinaryWriter]::new($output)
    try {
        $footer.Write([uint32]0x315A5053)
        $footer.Write([long]$archiveFile.Length)
    } finally { $footer.Dispose() }
} finally { $output.Dispose() }
