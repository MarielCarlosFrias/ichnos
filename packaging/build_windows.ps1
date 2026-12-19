# Builds the Windows x64 release artifacts:
#   dist\Ichnos-<ver>-windows-x64.zip         portable, no install needed
#   dist\Ichnos-<ver>-windows-x64-setup.exe   NSIS installer (when makensis is available)
#
# Run from a Visual Studio developer prompt (or after ilammy/msvc-dev-cmd) with
# CMake, Ninja, Qt 6 (windeployqt on PATH, or QT_ROOT_DIR set), and optionally
# NSIS installed.
[CmdletBinding()]
param(
    [string]$BuildDir = "build/release",
    [string]$DistDir = "dist",
    [switch]$SkipBuild
)

$ErrorActionPreference = "Stop"
$Root = Split-Path -Parent $PSScriptRoot
Set-Location $Root

function Invoke-Checked {
    param([string]$Exe, [string[]]$Arguments)
    & $Exe @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "$Exe failed with exit code $LASTEXITCODE"
    }
}

$cmakeText = Get-Content -Raw (Join-Path $Root "CMakeLists.txt")
$versionMatch = [regex]::Match($cmakeText, 'VERSION\s+([0-9]+\.[0-9]+\.[0-9]+)')
if (-not $versionMatch.Success) {
    throw "Could not read project VERSION from CMakeLists.txt"
}
$version = $versionMatch.Groups[1].Value
$arch = "x64"
$stageName = "Ichnos-$version-windows-$arch"
$stage = Join-Path $Root "$DistDir\$stageName"
$dllDir = Join-Path $Root "$DistDir"
$buildPath = Join-Path $Root $BuildDir

if (-not $SkipBuild) {
    Invoke-Checked "cmake" @("--preset", "release")
    Invoke-Checked "cmake" @("--build", "--preset", "release")
}

if (Test-Path $stage) {
    Remove-Item -Recurse -Force $stage
}
New-Item -ItemType Directory -Force -Path $stage, (Join-Path $stage "icons"), (Join-Path $stage "i18n") | Out-Null

foreach ($exe in @("gui\ichnos-gui.exe", "cli\ichnos-cli.exe", "mcp\ichnos-mcp.exe")) {
    $source = Join-Path $buildPath $exe
    if (-not (Test-Path $source)) {
        throw "Missing build output: $source"
    }
    Copy-Item $source $stage
}
Copy-Item (Join-Path $Root "resources\icons\*.png") (Join-Path $stage "icons")
Copy-Item (Join-Path $Root "resources\i18n\*.qm") (Join-Path $stage "i18n")
Copy-Item (Join-Path $Root "resources\examples") (Join-Path $stage "examples") -Recurse
Copy-Item (Join-Path $Root "resources\catalog") (Join-Path $stage "catalog") -Recurse
Copy-Item (Join-Path $Root "LICENSE") $stage
Copy-Item (Join-Path $Root "THIRD_PARTY_LICENSES.md") $stage
Copy-Item (Join-Path $Root "README.md") $stage

$windeployqt = $env:WINDEPLOYQT
if (-not $windeployqt) {
    $cmd = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
    if ($cmd) {
        $windeployqt = $cmd.Source
    } elseif ($env:QT_ROOT_DIR) {
        $candidate = Join-Path $env:QT_ROOT_DIR "bin\windeployqt.exe"
        if (Test-Path $candidate) {
            $windeployqt = $candidate
        }
    }
}
if (-not $windeployqt) {
    throw "windeployqt.exe not found. Add Qt's bin directory to PATH, set QT_ROOT_DIR, or set WINDEPLOYQT."
}
foreach ($name in @("ichnos-gui.exe", "ichnos-cli.exe", "ichnos-mcp.exe")) {
    Invoke-Checked $windeployqt @(
        "--release",
        "--no-translations",
        "--compiler-runtime",
        "--dir", $stage,
        (Join-Path $stage $name)
    )
}

$zip = Join-Path $Root "$DistDir\$stageName.zip"
if (Test-Path $zip) {
    Remove-Item -Force $zip
}
Compress-Archive -Path $stage -DestinationPath $zip -CompressionLevel Optimal
Write-Host "Portable archive ready: $zip"

# NSIS installer (optional; skipped when makensis is not installed).
$makensis = $null
$cmd = Get-Command makensis.exe -ErrorAction SilentlyContinue
if ($cmd) {
    $makensis = $cmd.Source
} else {
    $candidates = @()
    if (${env:ProgramFiles(x86)}) {
        $candidates += Join-Path ${env:ProgramFiles(x86)} "NSIS\makensis.exe"
    }
    if ($env:ProgramFiles) {
        $candidates += Join-Path $env:ProgramFiles "NSIS\makensis.exe"
    }
    foreach ($candidate in $candidates) {
        if (Test-Path $candidate) {
            $makensis = $candidate
            break
        }
    }
}
if ($makensis) {
    $setup = Join-Path $Root "$DistDir\$stageName-setup.exe"
    if (Test-Path $setup) {
        Remove-Item -Force $setup
    }
    Invoke-Checked $makensis @(
        "/DAPP_VERSION=$version",
        "/DSOURCE=$stage",
        "/DOUTFILE=$setup",
        (Join-Path $PSScriptRoot "windows\ichnos.nsi")
    )
    Write-Host "NSIS installer ready: $setup"
} else {
    Write-Warning "makensis.exe not found; skipping the NSIS installer (portable zip was built)."
}

# Keep dist/ limited to distributable artifacts.
if (Test-Path $stage) {
    Remove-Item -Recurse -Force $stage
}
