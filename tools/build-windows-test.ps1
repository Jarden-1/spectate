param(
    [Parameter(Mandatory)] [string] $QtRoot,
    [Parameter(Mandatory)] [string] $VcpkgRoot,
    [string] $CMake = 'cmake',
    [string] $VcpkgExe
)

$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$build = Join-Path $repo 'build/windows-test'
$package = Join-Path $repo 'out/windows-test'
$manifest = Join-Path $build 'dependencies'
$installed = Join-Path $manifest 'vcpkg_installed'
if (!$VcpkgExe) { $VcpkgExe = Join-Path $VcpkgRoot 'vcpkg.exe' }
$triplet = 'x64-windows-release'

New-Item -ItemType Directory -Force $manifest | Out-Null
@{
    dependencies = @(
        @{
            name = 'ffmpeg'
            'default-features' = $false
            features = @('avcodec', 'avformat', 'swscale', 'nvcodec', 'amf', 'qsv', 'dav1d', 'svt-av1', 'aom', 'openh264')
        },
        'opus', 'pkgconf', 'webrtc-audio-processing'
    )
} | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $manifest 'vcpkg.json') -Encoding utf8

& $VcpkgExe install "--vcpkg-root=$VcpkgRoot" "--x-manifest-root=$manifest" "--x-install-root=$installed" `
    --overlay-ports="$repo/cmake/vcpkg-ports" `
    --overlay-triplets="$repo/cmake/vcpkg-triplets" --triplet $triplet --host-triplet $triplet
if ($LASTEXITCODE) { throw 'vcpkg dependency installation failed.' }

& $CMake -S $repo -B $build -G 'Visual Studio 17 2022' -A x64 `
    "-DCMAKE_TOOLCHAIN_FILE=$VcpkgRoot/scripts/buildsystems/vcpkg.cmake" `
    "-DVCPKG_TARGET_TRIPLET=$triplet" "-DVCPKG_INSTALLED_DIR=$installed" "-DCMAKE_PREFIX_PATH=$QtRoot" `
    -DRATCAST_BUILD_TESTS=OFF -DRATCAST_BUILD_TOOLS=OFF -DRATCAST_BUILD_APP=ON `
    -DRATCAST_WITH_FFMPEG=ON -DRATCAST_WITH_OPUS=ON -DRATCAST_WITH_WEBRTC_APM=ON -DRATCAST_UPDATES=OFF
if ($LASTEXITCODE) { throw 'CMake configuration failed.' }

& $CMake --build $build --config RelWithDebInfo --parallel 4
if ($LASTEXITCODE) { throw 'Windows build failed.' }
& $CMake --install $build --config RelWithDebInfo --prefix $package
if ($LASTEXITCODE) { throw 'Windows packaging failed.' }

Copy-Item -LiteralPath (Join-Path $repo 'LICENSE') -Destination $package
$executable = Join-Path $package 'ratcast.exe'
if (!(Test-Path -LiteralPath $executable)) {
    throw 'The package does not contain ratcast.exe.'
}

$probe = [System.Diagnostics.ProcessStartInfo]::new($executable, '--version')
$probe.WorkingDirectory = $package
$probe.UseShellExecute = $false
$probe.CreateNoWindow = $true
$probe.RedirectStandardOutput = $true
$probe.RedirectStandardError = $true
$probe.EnvironmentVariables['QT_QPA_PLATFORM'] = 'windows'
$probe.EnvironmentVariables['QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES'] = '1'
$probe.EnvironmentVariables.Remove('QT_PLUGIN_PATH')
$probe.EnvironmentVariables.Remove('QT_QPA_PLATFORM_PLUGIN_PATH')
$process = [System.Diagnostics.Process]::Start($probe)
try {
    if (!$process.WaitForExit(15000)) {
        $process.Kill()
        throw 'The packaged executable did not finish its startup check.'
    }
    if ($process.ExitCode -ne 0) {
        throw "The packaged executable exited with code $($process.ExitCode): $($process.StandardError.ReadToEnd())"
    }
} finally {
    $process.Dispose()
}

@'
@echo off
setlocal
set "SPECTATE_ROOM_API=https://api.zhanghaoyang.cn/spectate"
set "QT_QPA_PLATFORM=windows"
set "QT_PLUGIN_PATH="
set "QT_QPA_PLATFORM_PLUGIN_PATH="
start "" "%~dp0ratcast.exe" --profile host
start "" "%~dp0ratcast.exe" --profile viewer
'@ | Set-Content -LiteralPath (Join-Path $package 'Start test.cmd') -Encoding ascii

Write-Output $package
