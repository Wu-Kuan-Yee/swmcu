#Requires -Version 5.1
<#
.SYNOPSIS
    Build and package swmcu for Windows.

.DESCRIPTION
    Configures and builds swmcu, deploys the Qt runtime with windeployqt into a
    staging directory, creates a portable zip archive and, when NSIS (makensis)
    is available, a per-user installer built from packaging/windows/swmcu.nsi.

    Artifacts (default: <repo>\dist):
      swmcu-<version>-windows-<arch>.zip
      swmcu-<version>-windows-<arch>-setup.exe   (when makensis is available)

.PARAMETER QtPath
    Qt for Windows kit prefix (for example C:\Qt\6.8.3\msvc2022_64). Defaults to
    $env:QT_WINDOWS_PATH, then $env:QT_ROOT_DIR.

.EXAMPLE
    $env:QT_WINDOWS_PATH = "C:\Qt\6.8.3\msvc2022_64"
    .\scripts\package-windows.ps1

.EXAMPLE
    .\scripts\package-windows.ps1 -SkipBuild -BuildDir build -NoInstaller
#>
[CmdletBinding()]
param(
    [string]$BuildDir = $env:SWMCU_BUILD_DIR,
    [string]$DistDir = $env:SWMCU_DIST_DIR,
    [string]$Version = $env:SWMCU_VERSION,
    [string]$Arch = $env:SWMCU_ARCH,
    [string]$QtPath = $(if ($env:QT_WINDOWS_PATH) { $env:QT_WINDOWS_PATH } else { $env:QT_ROOT_DIR }),
    [string]$BuildConfig = $(if ($env:SWMCU_BUILD_CONFIG) { $env:SWMCU_BUILD_CONFIG } else { 'Release' }),
    [switch]$SkipBuild,
    [switch]$Reconfigure,
    [switch]$NoZip,
    [switch]$NoInstaller,
    [switch]$RequireInstaller
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

function Write-Log {
    param([string]$Message)
    Write-Host "[swmcu] $Message"
}

function Write-Warn {
    param([string]$Message)
    Write-Host "[swmcu] warning: $Message" -ForegroundColor Yellow
}

function Fail {
    param([string]$Message)
    throw "[swmcu] error: $Message"
}

function Invoke-Native {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [string[]]$Arguments = @()
    )
    Write-Log ("run: {0} {1}" -f $FilePath, ($Arguments -join ' '))
    & $FilePath @Arguments
    if ($LASTEXITCODE -ne 0) {
        Fail ("command failed with exit code {0}: {1}" -f $LASTEXITCODE, $FilePath)
    }
}

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

# --- Version ---------------------------------------------------------------
if (-not $Version) {
    $Version = '1.0.0'
    $cmakeFile = Join-Path $RepoRoot 'CMakeLists.txt'
    if (Test-Path $cmakeFile) {
        $match = Select-String -Path $cmakeFile -Pattern 'project\s*\([^)]*VERSION\s+([0-9]+(?:\.[0-9]+){1,2})' |
            Select-Object -First 1
        if ($match) {
            $Version = $match.Matches[0].Groups[1].Value
        }
    }
}

# --- Architecture ----------------------------------------------------------
if (-not $Arch) {
    switch ($env:PROCESSOR_ARCHITECTURE) {
        'AMD64' { $Arch = 'x86_64' }
        'ARM64' { $Arch = 'arm64' }
        'x86' { $Arch = 'x86' }
        default { $Arch = 'x86_64' }
    }
}

if (-not $BuildDir) { $BuildDir = Join-Path $RepoRoot 'build' }
if (-not $DistDir) { $DistDir = Join-Path $RepoRoot 'dist' }
$BuildDir = [System.IO.Path]::GetFullPath($BuildDir)
$DistDir = [System.IO.Path]::GetFullPath($DistDir)

# --- Qt discovery ----------------------------------------------------------
if (-not $QtPath) {
    foreach ($tool in @('qtpaths6.exe', 'qmake6.exe', 'qmake.exe')) {
        $cmd = Get-Command $tool -ErrorAction SilentlyContinue
        if ($cmd) {
            try {
                $queryFlag = if ($tool -like 'qtpaths*') { '--query' } else { '-query' }
                $candidate = (& $cmd.Source $queryFlag QT_INSTALL_PREFIX 2>$null | Select-Object -First 1)
                if ($candidate) {
                    $candidate = $candidate.Trim()
                    if (Test-Path $candidate) {
                        $QtPath = $candidate
                        break
                    }
                }
            } catch {
                # Try the next tool.
            }
        }
    }
}
if (-not $QtPath) {
    Fail 'Qt for Windows not found. Set QT_WINDOWS_PATH (or QT_ROOT_DIR) to the Qt kit prefix.'
}
if (-not (Test-Path $QtPath)) {
    Fail "Qt prefix does not exist: $QtPath"
}
$QtPath = (Resolve-Path $QtPath).Path

Write-Log "Qt prefix: $QtPath"
Write-Log "version: $Version; arch: $Arch; build config: $BuildConfig"

New-Item -ItemType Directory -Force -Path $DistDir | Out-Null

# --- Build -----------------------------------------------------------------
if (-not $SkipBuild) {
    New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null
    $cacheFile = Join-Path $BuildDir 'CMakeCache.txt'
    $enable3d = if ($env:SWMCU_ENABLE_3D) { $env:SWMCU_ENABLE_3D } else { 'ON' }
    $packageTests = if ($env:SWMCU_PACKAGE_BUILD_TESTS) { $env:SWMCU_PACKAGE_BUILD_TESTS } else { 'OFF' }
    $configureArgs = @(
        '-S', $RepoRoot,
        '-B', $BuildDir,
        "-DCMAKE_BUILD_TYPE=$BuildConfig",
        "-DSWMCU_ENABLE_3D=$enable3d",
        "-DSWMCU_BUILD_TESTS=$packageTests"
    )
    if ($Reconfigure -or -not (Test-Path $cacheFile)) {
        $qtCmake = Join-Path $QtPath 'bin\qt-cmake.bat'
        if (Test-Path $qtCmake) {
            Invoke-Native -FilePath $qtCmake -Arguments $configureArgs
        } else {
            Invoke-Native -FilePath 'cmake' -Arguments ($configureArgs + "-DCMAKE_PREFIX_PATH=$QtPath")
        }
    } else {
        Write-Log "reusing existing build directory: $BuildDir"
    }
    Invoke-Native -FilePath 'cmake' -Arguments @('--build', $BuildDir, '--config', $BuildConfig, '--parallel')
}

# --- Locate executable -----------------------------------------------------
$exeCandidates = @(
    (Join-Path $BuildDir 'swmcu.exe'),
    (Join-Path $BuildDir "$BuildConfig\swmcu.exe"),
    (Join-Path $BuildDir "bin\$BuildConfig\swmcu.exe"),
    (Join-Path $BuildDir 'bin\swmcu.exe'),
    (Join-Path $BuildDir 'RelWithDebInfo\swmcu.exe')
)
$ExePath = $exeCandidates | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $ExePath) {
    Fail "could not find swmcu.exe under $BuildDir; build the app first or drop -SkipBuild"
}
Write-Log "executable: $ExePath"

# --- Stage and deploy Qt runtime ------------------------------------------
$stageName = "swmcu-$Version-windows-$Arch"
$stageDir = Join-Path (Join-Path $DistDir 'stage') $stageName
if (Test-Path $stageDir) {
    Remove-Item -Recurse -Force $stageDir
}
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null
Copy-Item -Force $ExePath (Join-Path $stageDir 'swmcu.exe')

$windeployqt = $null
foreach ($name in @('windeployqt.exe', 'windeployqt6.exe')) {
    $candidate = Join-Path $QtPath "bin\$name"
    if (Test-Path $candidate) {
        $windeployqt = $candidate
        break
    }
}
if (-not $windeployqt) {
    $cmd = Get-Command windeployqt.exe -ErrorAction SilentlyContinue
    if ($cmd) { $windeployqt = $cmd.Source }
}
if (-not $windeployqt) {
    Fail "windeployqt.exe not found under $QtPath\bin or on PATH; cannot deploy the Qt runtime."
}

$deployArgs = @('--verbose', '1', '--dir', $stageDir)
if ($BuildConfig -match '^Debug') {
    $deployArgs = @('--debug') + $deployArgs
} else {
    $deployArgs = @('--release') + $deployArgs
}
$qmlDir = Join-Path $RepoRoot 'qml'
if (Test-Path $qmlDir) {
    $deployArgs += @('--qmldir', $qmlDir)
}
if ($QtPath -match 'msvc|mingw') {
    $deployArgs += '--compiler-runtime'
}
$deployArgs += (Join-Path $stageDir 'swmcu.exe')
Invoke-Native -FilePath $windeployqt -Arguments $deployArgs

$licenseFile = Join-Path $RepoRoot 'LICENSE'
if (Test-Path $licenseFile) {
    Copy-Item -Force $licenseFile (Join-Path $stageDir 'LICENSE')
}

# --- Zip -------------------------------------------------------------------
$artifacts = @()
$zipPath = Join-Path $DistDir "$stageName.zip"
if (-not $NoZip) {
    if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
    Compress-Archive -Path $stageDir -DestinationPath $zipPath -CompressionLevel Optimal
    Write-Log "created $zipPath"
    $artifacts += $zipPath
}

# --- NSIS installer --------------------------------------------------------
if (-not $NoInstaller) {
    $makensis = $null
    if ($env:SWMCU_MAKENSIS) {
        if (Test-Path $env:SWMCU_MAKENSIS) { $makensis = $env:SWMCU_MAKENSIS }
    }
    if (-not $makensis) {
        $cmd = Get-Command makensis.exe -ErrorAction SilentlyContinue
        if ($cmd) { $makensis = $cmd.Source }
    }
    if (-not $makensis) {
        foreach ($root in @($env:ProgramFiles, ${env:ProgramFiles(x86)})) {
            if ($root) {
                $candidate = Join-Path $root 'NSIS\makensis.exe'
                if (Test-Path $candidate) { $makensis = $candidate; break }
            }
        }
    }

    if ($makensis -and (Test-Path $makensis)) {
        $numericVersion = $Version -replace '[^0-9.].*$', ''
        $parts = @($numericVersion -split '\.' | ForEach-Object {
                if ($_ -match '^\d+$') { [int]$_ } else { 0 }
            })
        while ($parts.Count -lt 4) { $parts += 0 }
        $versionNum = ($parts[0..3] -join '.')

        $installerPath = Join-Path $DistDir "$stageName-setup.exe"
        if (Test-Path $installerPath) { Remove-Item -Force $installerPath }
        $nsiFile = Join-Path $RepoRoot 'packaging\windows\swmcu.nsi'
        $nsisArgs = @(
            "/DAPP_VERSION=$Version",
            "/DAPP_VERSION_NUM=$versionNum",
            "/DAPP_ARCH=$Arch",
            "/DSTAGE_DIR=$stageDir",
            "/DOUT_FILE=$installerPath"
        )
        $iconPath = Join-Path $RepoRoot 'resources\icons\swmcu.ico'
        if (Test-Path $iconPath) {
            $nsisArgs += "/DAPP_ICON=$iconPath"
        }
        $nsisArgs += $nsiFile
        Invoke-Native -FilePath $makensis -Arguments $nsisArgs
        Write-Log "created $installerPath"
        $artifacts += $installerPath
    } elseif ($RequireInstaller) {
        Fail 'makensis.exe not found; install NSIS or pass -NoInstaller.'
    } else {
        Write-Warn 'makensis.exe not found; skipping the NSIS installer (zip archive was still produced).'
    }
}

if ($artifacts.Count -eq 0) {
    Fail 'no artifact was produced; check -NoZip/-NoInstaller options.'
}

Write-Log "done. Artifacts in ${DistDir}:"
foreach ($artifact in $artifacts) {
    $item = Get-Item $artifact
    Write-Host ("  {0} ({1:N1} MB)" -f $item.FullName, ($item.Length / 1MB))
}
