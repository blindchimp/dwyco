# Builds the helpers using the latest Qt installed in C:\Qt.
# Binaries end up in C:\Users\<user>\build-helper (same as vcbuild.bat).
#
# Uses jom (Qt's parallel, nmake-compatible make) instead of nmake.
# With -Jobs 0 (the default), jom chooses the job count itself (logical CPU count).

param(
    [int]$Jobs = 0
)

$ErrorActionPreference = 'Stop'

$D = $env:USERPROFILE
$SHADOW_NAME = Join-Path $D 'build-helper'
$REPO = Split-Path -Parent $PSScriptRoot

$VCVARS = 'C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvarsall.bat'
if (-not (Test-Path $VCVARS)) {
    throw "vcvarsall.bat not found at $VCVARS"
}

# Pick the newest Qt version directory under C:\Qt that has an msvc2022_64 build.
$qtRoot = 'C:\Qt'
$qtDir = Get-ChildItem $qtRoot -Directory |
    Where-Object { $_.Name -match '^\d+\.\d+\.\d+$' } |
    Sort-Object { [version]$_.Name } -Descending |
    ForEach-Object {
        $q = Join-Path $_.FullName 'msvc2022_64'
        if (Test-Path (Join-Path $q 'bin\qmake.exe')) { $q }
    } |
    Select-Object -First 1

if (-not $qtDir) {
    throw "No Qt msvc2022_64 installation found under $qtRoot"
}

# Locate jom (bundled with Qt Creator). Fall back to PATH if it is not there.
$jom = Join-Path $qtRoot 'Tools\QtCreator\bin\jom\jom.exe'
if (-not (Test-Path $jom)) {
    $jomCmd = Get-Command jom.exe -ErrorAction SilentlyContinue
    if ($jomCmd) {
        $jom = $jomCmd.Source
    } else {
        throw "jom.exe not found (looked in '$qtRoot\Tools\QtCreator\bin\jom' and PATH)"
    }
}

$env:PATH = (Join-Path $qtDir 'bin') + ';' + $env:PATH
Write-Host "Using Qt: $qtDir"
Write-Host "Using jom: $jom"

# Import the MSVC environment from vcvarsall into this PowerShell process.
$envLines = & cmd.exe /c "`"$VCVARS`" x64 >nul && set"
foreach ($line in $envLines) {
    $idx = $line.IndexOf('=')
    if ($idx -gt 0) {
        Set-Item -Path "env:$($line.Substring(0, $idx))" -Value $line.Substring($idx + 1)
    }
}

New-Item -ItemType Directory -Force -Path $SHADOW_NAME | Out-Null
Push-Location $SHADOW_NAME
try {
    qmake -v
    if ($LASTEXITCODE -ne 0) { throw "qmake -v failed" }

    qmake CONFIG+=release -spec win32-msvc DWYCO_CONFDIR=helperbld (Join-Path $REPO 'helpers.pro')
    if ($LASTEXITCODE -ne 0) { throw "qmake failed" }

    $jomArgs = @()
    if ($Jobs -gt 0) {
        Write-Host "Parallel jobs: $Jobs"
        $jomArgs += @('/J', $Jobs)
    } else {
        Write-Host 'Parallel jobs: default (jom uses logical CPU count)'
    }
    & $jom @jomArgs release
    if ($LASTEXITCODE -ne 0) { throw "jom failed" }
}
finally {
    Pop-Location
}

Write-Host "Helpers built in $SHADOW_NAME"
