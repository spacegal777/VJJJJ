# VJJJJ build helper.
# Uses the CMake and vcpkg bundled with Visual Studio 2022 so that whatever `cmake` happens to be
# first on PATH (e.g. an MSYS2 build) is never used.
#
#   scripts\build.ps1                    # configure + build Debug + run tests
#   scripts\build.ps1 -Config release    # RelWithDebInfo
#   scripts\build.ps1 -NoTest
#   scripts\build.ps1 -ConfigureOnly   # configure (installs vcpkg dependencies) only
param(
    [ValidateSet('debug', 'release')] [string] $Config = 'debug',
    [switch] $NoTest,
    [switch] $ConfigureOnly
)
# Native tools write warnings to stderr; Windows PowerShell 5.1 would turn those into terminating
# errors under 'Stop'. Failures are detected through $LASTEXITCODE instead.
$ErrorActionPreference = 'Continue'

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -version '[17.0,18.0)' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio 2022 with C++ tools not found.' }

$cmake = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe'
$ctest = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\ctest.exe'
if (-not $env:VCPKG_ROOT) { $env:VCPKG_ROOT = Join-Path $vs 'VC\vcpkg' }

# vcpkg runs `git` and `cmake` from PATH. MSYS2 builds of those (e.g. devkitPro) fail on Windows
# paths, so put Git for Windows and the VS-bundled CMake first, for this process only.
$gitForWindows = Join-Path $env:ProgramFiles 'Git\cmd'
if (Test-Path (Join-Path $gitForWindows 'git.exe')) { $env:PATH = "$gitForWindows;$env:PATH" }
$env:PATH = "$(Split-Path $cmake);$env:PATH"

# Keep vcpkg's caches inside the project's build directory (renames inside the per-user
# cache failed with "Improper link" on this machine).
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$cacheRoot = Join-Path $root 'build\vcpkg-cache'
foreach ($d in 'registries', 'downloads', 'archives') { New-Item -ItemType Directory -Force (Join-Path $cacheRoot $d) | Out-Null }
if (-not $env:X_VCPKG_REGISTRIES_CACHE) { $env:X_VCPKG_REGISTRIES_CACHE = Join-Path $cacheRoot 'registries' }
if (-not $env:VCPKG_DOWNLOADS) { $env:VCPKG_DOWNLOADS = Join-Path $cacheRoot 'downloads' }
if (-not $env:VCPKG_DEFAULT_BINARY_CACHE) { $env:VCPKG_DEFAULT_BINARY_CACHE = Join-Path $cacheRoot 'archives' }

Push-Location (Join-Path $PSScriptRoot '..')
try {
    & $cmake --preset msvc
    if ($LASTEXITCODE -ne 0) { throw 'configure failed' }
    if ($ConfigureOnly) { return }
    & $cmake --build --preset $Config
    if ($LASTEXITCODE -ne 0) { throw 'build failed' }
    if (-not $NoTest) {
        & $ctest --preset $Config
        if ($LASTEXITCODE -ne 0) { throw 'tests failed' }
    }
} finally {
    Pop-Location
}
