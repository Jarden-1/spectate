param(
    [Parameter(Mandatory)] [string] $InstallDir,
    [Parameter(Mandatory)] [string] $LogDir
)

$ErrorActionPreference = 'Stop'
$package = (Resolve-Path -LiteralPath $InstallDir).Path
$exe = Join-Path $package 'ratcast.exe'
foreach ($required in @('ratcast.exe', 'plugins/platforms/qwindows.dll', 'plugins/imageformats/qsvg.dll')) {
    if (!(Test-Path -LiteralPath (Join-Path $package $required) -PathType Leaf)) {
        throw "Windows package is missing $required"
    }
}

Add-Type -AssemblyName System.Windows.Forms
$tag = [Guid]::NewGuid().ToString('N').Substring(0, 12)
$root = (New-Item -ItemType Directory -Force -Path $LogDir).FullName
$scratch = (New-Item -ItemType Directory -Path (Join-Path $root "run-$tag")).FullName
$profileRoot = [Environment]::GetFolderPath('LocalApplicationData')
$variables = @{
    PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    TEMP = $scratch
    TMP = $scratch
    QT_PLUGIN_PATH = $null
    QT_QPA_PLATFORM_PLUGIN_PATH = $null
    QML_IMPORT_PATH = $null
    QML2_IMPORT_PATH = $null
    QT_QUICK_CONTROLS_STYLE = $null
    QT_QPA_PLATFORM = 'windows'
    QT_QUICK_BACKEND = $null
    QSG_RHI_PREFER_SOFTWARE_RENDERER = '1'
    SPECTATE_ROOM_API = 'http://127.0.0.1:1'
    SPECTATE_NATIVE_CARD_ART = $null
}
$oldEnvironment = @{}

# Warnings like a missing SVG in a live QML window do not make Qt exit.
$qmlFailure = '(?i)QQmlApplicationEngine.*failed to load|\b(?:ReferenceError|TypeError|SyntaxError):|' +
    '\b(?:QML\b|\.qml:\d+)[^\r\n]*(?:cannot open|cannot load|error (?:loading|decoding)|' +
    'cannot assign|unable to assign|binding loop|required property|is not a type|is not installed|is unavailable)'

function Test-PackageEntry([string] $Name, [string[]] $Arguments, [string] $StateFile) {
    $profile = "package-$Name-$tag"
    $profileDir = Join-Path $profileRoot "Bazzar spectate-$profile"
    $profileLog = Join-Path $profileDir 'ratcast.log'
    $stderr = Join-Path $scratch "$Name.stderr.txt"
    $stdout = Join-Path $scratch "$Name.stdout.txt"
    $process = $null
    try {
        $process = Start-Process -FilePath $exe -WorkingDirectory $scratch -WindowStyle Hidden -PassThru `
            -ArgumentList (@('--profile', $profile) + $Arguments) `
            -RedirectStandardError $stderr -RedirectStandardOutput $stdout
        $clock = [Diagnostics.Stopwatch]::StartNew()
        $readyAt = $null
        while ($clock.Elapsed.TotalSeconds -lt 25) {
            [Windows.Forms.Application]::DoEvents()
            $process.Refresh()
            $logs = @($profileLog, $stderr, $stdout) | Where-Object { Test-Path -LiteralPath $_ }
            if ($logs) {
                $errors = Select-String -LiteralPath $logs -Pattern $qmlFailure
                if ($errors) {
                    $messages = $errors | Select-Object -Last 12 | ForEach-Object Line
                    throw "$Name reported a QML load, resource or binding error.`n$($messages -join "`n")"
                }
            }
            if ($process.HasExited) { throw "$Name exited during startup ($($process.ExitCode))." }

            if ($null -eq $readyAt -and (Test-Path -LiteralPath $profileLog)) {
                if ($StateFile) {
                    if (Test-Path -LiteralPath $StateFile) {
                        try {
                            $state = Get-Content -LiteralPath $StateFile -Raw -Encoding utf8 |
                                ConvertFrom-Json -ErrorAction Stop
                            if ($state -and $state.PSObject.Properties['settingsProtected'] -and
                                $state.PSObject.Properties['watching']) { $readyAt = $clock.Elapsed }
                        } catch [System.ArgumentException] {
                            # Ignore a transient read while the channel publishes the next snapshot.
                        } catch [System.InvalidOperationException] {
                        } catch [System.Management.Automation.ItemNotFoundException] {
                        }
                    }
                } elseif (Select-String -LiteralPath $profileLog -Pattern '\[people\] home node ' -Quiet) {
                    $readyAt = $clock.Elapsed
                }
            }
            if ($null -ne $readyAt -and ($clock.Elapsed - $readyAt).TotalSeconds -ge 2) {
                Write-Output "PASS: installed $Name entry started without QML resource or binding errors."
                return
            }
            Start-Sleep -Milliseconds 100
        }
        throw "$Name did not reach its ready state within 25 seconds."
    } finally {
        if ($process -and !$process.HasExited) {
            $process.Kill()
            $null = $process.WaitForExit(5000)
        }
        if (Test-Path -LiteralPath $profileLog) {
            Copy-Item -LiteralPath $profileLog -Destination (Join-Path $scratch "$Name.qt.log")
        }
        if (Test-Path -LiteralPath $profileDir -PathType Container) {
            $resolved = (Resolve-Path -LiteralPath $profileDir).Path
            $item = Get-Item -LiteralPath $profileDir
            if ((Split-Path -Parent $resolved) -eq $profileRoot -and
                (Split-Path -Leaf $resolved) -eq "Bazzar spectate-$profile" -and
                !($item.Attributes -band [IO.FileAttributes]::ReparsePoint)) {
                Remove-Item -LiteralPath $resolved -Recurse -Force
            }
        }
    }
}

$form = $null
Write-Output "Package diagnostics: $scratch"
try {
    foreach ($name in $variables.Keys) {
        $oldEnvironment[$name] = [Environment]::GetEnvironmentVariable($name)
        [Environment]::SetEnvironmentVariable($name, $variables[$name])
    }

    Test-PackageEntry -Name 'desktop' -Arguments @()

    $session = [Guid]::NewGuid().ToString('N')
    $channel = (New-Item -ItemType Directory -Path (Join-Path $scratch "BazzarSpectate-$session")).FullName
    $form = [Windows.Forms.Form]::new()
    $form.Text = 'Spectate package verification'
    $form.ShowInTaskbar = $false
    $form.Width = 800
    $form.Height = 600
    $form.Show()
    [Windows.Forms.Application]::DoEvents()
    Test-PackageEntry -Name 'spectate' `
        -Arguments @('--game-window', $form.Handle.ToInt64(), '--game-session', $session) `
        -StateFile (Join-Path $channel 'state.json')
} finally {
    if ($null -ne $form) { $form.Dispose() }
    foreach ($name in $oldEnvironment.Keys) {
        [Environment]::SetEnvironmentVariable($name, $oldEnvironment[$name])
    }
}
