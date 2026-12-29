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

# Update buildtime.h
& (Join-Path $srcDir "dumptime.exe") (Join-Path $srcDir "main.cpp") (Join-Path $srcDir "buildtime.h")
if ($LASTEXITCODE -ne 0) {
    throw "dumptime.exe failed with exit code $LASTEXITCODE"
}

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
