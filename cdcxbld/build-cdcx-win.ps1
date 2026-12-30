param(
    [string]$QtRoot = "C:\Qt",
    [string]$QtFlavor = "msvc2022_64",
    [string]$BuildDir = "c:\users\dwight\build-cdcx",
    [string]$BuildType = "Release",
    [int]$Jobs = 0
)

$ErrorActionPreference = "Stop"

$repoDir = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$srcDir = Join-Path $repoDir "cdcx"
$vcVars = "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat"

if (-not (Test-Path (Join-Path $srcDir "CMakeLists.txt"))) {
    throw "CMakeLists.txt not found at '$srcDir'"
}
if (-not (Test-Path $vcVars)) {
    throw "vcvarsall.bat not found at '$vcVars'"
}

# Find the latest complete Qt 6 installation matching $QtFlavor
$qtCandidate = Get-ChildItem -Path $QtRoot -Directory -ErrorAction SilentlyContinue |
    Where-Object {
        $_.Name -match '^\d+\.\d+(\.\d+)?$' -and
        ([version]$_.Name).Major -ge 6 -and
        (Test-Path (Join-Path $_.FullName "$QtFlavor\bin\qt-cmake.bat")) -and
        (Test-Path (Join-Path $_.FullName "$QtFlavor\bin\qmake.exe"))
    } |
    Sort-Object { [version]$_.Name } -Descending |
    Select-Object -First 1

if (-not $qtCandidate) {
    throw "No complete Qt 6 $QtFlavor installation found in '$QtRoot'"
}

$qtDir = Join-Path $qtCandidate.FullName $QtFlavor
Write-Host "Using Qt: $qtDir"
Write-Host "Source:   $srcDir"
Write-Host "Build:    $BuildDir"

# Import MSVC x64 environment variables from vcvarsall.bat
$envDump = & cmd.exe /d /s /c "call `"$vcVars`" x64 >nul && set"
if ($LASTEXITCODE -ne 0) {
    throw "vcvarsall.bat failed with exit code $LASTEXITCODE"
}
foreach ($line in $envDump) {
    $eq = $line.IndexOf('=')
    if ($eq -gt 0) {
        Set-Item -Path "Env:$($line.Substring(0, $eq))" -Value $line.Substring($eq + 1)
    }
}

# Put Qt and its bundled tools first on PATH
$extraPaths = @(
    (Join-Path $qtDir "bin"),
    (Join-Path $QtRoot "Tools\CMake_64\bin"),
    (Join-Path $QtRoot "Tools\Ninja")
) | Where-Object { Test-Path $_ }
$env:PATH = ($extraPaths + $env:PATH) -join ";"

if (-not (Test-Path $BuildDir)) {
    New-Item -ItemType Directory -Path $BuildDir | Out-Null
}

# Only run CMake configure when the build tree is missing/incomplete or the
# requested build type changed. Re-running configure on every invocation
# rewrites .qt/qml_imports/CDC-X_conf.cmake, which makes CMake AUTOGEN think
# the UI/moc outputs are stale and forces a full rebuild of CDC-X. Ninja will
# still automatically re-run CMake if any CMakeLists.txt or .cmake input
# changes.
$buildNinja = Join-Path $BuildDir "build.ninja"
$cacheFile = Join-Path $BuildDir "CMakeCache.txt"
$needsConfigure = -not ((Test-Path $buildNinja) -and (Test-Path $cacheFile))
if (-not $needsConfigure) {
    $cacheTypeLine = Select-String -Path $cacheFile -Pattern '^CMAKE_BUILD_TYPE:STRING=(.*)$' -ErrorAction SilentlyContinue | Select-Object -First 1
    $cachedBuildType = if ($cacheTypeLine) { $cacheTypeLine.Matches[0].Groups[1].Value.Trim() } else { "" }
    if ($cachedBuildType -ne $BuildType) {
        Write-Host "Build type changed from '$cachedBuildType' to '$BuildType'; reconfiguring."
        $needsConfigure = $true
    }
}

if ($needsConfigure) {
    # Configure with forward-slash paths for CMake
    $qmakeCmake = (Join-Path $qtDir "bin\qmake.exe") -replace '\\', '/'
    $srcCmake = $srcDir -replace '\\', '/'
    $buildCmake = $BuildDir -replace '\\', '/'

    & (Join-Path $qtDir "bin\qt-cmake.bat") `
        "-DQT_QMAKE_EXECUTABLE=$qmakeCmake" `
        "-DCMAKE_BUILD_TYPE=$BuildType" `
        -S $srcCmake `
        -B $buildCmake `
        -G Ninja
    if ($LASTEXITCODE -ne 0) {
        throw "CMake configure failed with exit code $LASTEXITCODE"
    }
} else {
    Write-Host "Build tree already configured; skipping CMake configure."
}

# Check whether there is any actual build work before touching buildtime.h.
# Previously this script always ran dumptime.exe first, which touched main.cpp
# and bumped buildtime.h on every invocation, forcing a full rebuild even when
# nothing had changed (the main.cpp touch also invalidates CMake AUTOGEN and
# rebuilds all UI consumers).
$ninjaExe = Join-Path $QtRoot "Tools\Ninja\ninja.exe"
if (-not (Test-Path $ninjaExe)) {
    $ninjaExe = "ninja"
}
$buildTimeHeader = Join-Path $srcDir "buildtime.h"
$dryRunOutput = & $ninjaExe -C $BuildDir -n 2>$null | Out-String
if ($LASTEXITCODE -ne 0) {
    throw "Ninja dry run failed with exit code $LASTEXITCODE"
}
$needsBuild = ($dryRunOutput -notmatch "no work to do") -or (-not (Test-Path $buildTimeHeader))

if (-not $needsBuild) {
    Write-Host "No source changes; CDC-X is up to date."
    return
}

# Refresh the embedded build timestamp only when an actual build will happen.
# Write buildtime.h directly instead of using dumptime.exe, since dumptime.exe
# also touches main.cpp (unnecessary for CMake and costly with AUTOGEN).
$stamp = [DateTimeOffset]::UtcNow.ToUnixTimeSeconds().ToString()
$buildTimeText = "#define BUILDTIME `"$stamp`"`n"
[System.IO.File]::WriteAllText($buildTimeHeader, $buildTimeText, (New-Object System.Text.ASCIIEncoding))

# Use CMake's generator-agnostic parallel option. With no explicit job count,
# --parallel uses CMAKE_BUILD_PARALLEL_LEVEL or the native tool's default
# (Ninja defaults to CPU count + 2).
$buildArgs = @("--build", $BuildDir, "--parallel")
if ($Jobs -gt 0) {
    Write-Host "Parallel jobs: $Jobs"
    $buildArgs += $Jobs
} else {
    Write-Host "Parallel jobs: default"
}
& cmake @buildArgs
if ($LASTEXITCODE -ne 0) {
    throw "Build failed with exit code $LASTEXITCODE"
}
