# Builds the distribution zips (binary-only release, ADR-029):
#   build\dist\VJJJJ-<version>-win64.zip            the application
#   build\dist\VJJJJ-<version>-ffmpeg-source.zip    complete corresponding source of the FFmpeg DLLs (LGPL)
#
#   scripts\package.ps1            # Release build + tests, then package
#   scripts\package.ps1 -NoBuild   # package the existing Release build
param([switch] $NoBuild)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')

if (-not $NoBuild) {
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot 'build.ps1') -Config release
    if ($LASTEXITCODE -ne 0) { throw 'release build or tests failed' }
}

$version = (Get-Content (Join-Path $root 'vcpkg.json') -Raw | ConvertFrom-Json).version
$bin = Join-Path $root 'build\msvc\bin\RelWithDebInfo'
$installed = Join-Path $root 'build\msvc\vcpkg_installed'
$share = Join-Path $installed 'x64-windows\share'
$dist = Join-Path $root 'build\dist'
$name = "VJJJJ-$version-win64"
$stage = Join-Path $dist $name
if (-not (Test-Path (Join-Path $bin 'vjjjj_dev.exe'))) { throw "no Release build in $bin" }

if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
New-Item -ItemType Directory -Force $stage, (Join-Path $stage 'licenses'), (Join-Path $stage 'examples') | Out-Null

# Application, shaders, DLLs.
Copy-Item (Join-Path $bin 'vjjjj_dev.exe') (Join-Path $stage 'VJJJJ.exe')
foreach ($dll in 'avcodec-61.dll', 'avformat-61.dll', 'avutil-59.dll', 'swscale-8.dll', 'dxcompiler.dll', 'dxil.dll') {
    Copy-Item (Join-Path $bin $dll) $stage
}
Copy-Item -Recurse (Join-Path $bin 'shaders') (Join-Path $stage 'shaders')
Copy-Item (Join-Path $root 'examples\showcase.vjjjj') (Join-Path $stage 'examples')

# Visual C++ runtime, app-local (no installer needed).
$vs = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -version '[17.0,18.0)' -property installationPath
$crt = Get-ChildItem (Join-Path $vs 'VC\Redist\MSVC') -Directory | Where-Object { Test-Path (Join-Path $_.FullName 'x64\Microsoft.VC143.CRT') } |
    Sort-Object Name -Descending | Select-Object -First 1
if (-not $crt) { throw 'Visual C++ redistributable files not found' }
foreach ($dll in 'msvcp140.dll', 'msvcp140_atomic_wait.dll', 'vcruntime140.dll', 'vcruntime140_1.dll') {
    Copy-Item (Join-Path $crt.FullName "x64\Microsoft.VC143.CRT\$dll") $stage
}

# Documents and licenses.
foreach ($f in 'README.txt', 'LICENSE.txt', 'THIRD_PARTY_NOTICES.txt') { Copy-Item (Join-Path $root "packaging\$f") $stage }
foreach ($pkg in 'ffmpeg', 'ffnvcodec', 'directx-dxc', 'imgui', 'imgui-node-editor', 'nlohmann-json', 'spirv-cross') {
    Copy-Item (Join-Path $share "$pkg\copyright") (Join-Path $stage "licenses\$pkg.txt")
}
$ffsrc = Get-ChildItem (Join-Path $installed 'vcpkg\blds\ffmpeg\src') -Directory | Where-Object Name -like '*.clean' | Select-Object -First 1
$dxcsrc = Get-ChildItem (Join-Path $installed 'vcpkg\blds\directx-dxc\src') -Directory | Where-Object Name -like '*.clean' | Select-Object -First 1
if (-not $ffsrc -or -not $dxcsrc) { throw 'vcpkg build trees for ffmpeg / directx-dxc not found (needed for license texts and source)' }
Copy-Item (Join-Path $ffsrc.FullName 'COPYING.LGPLv2.1') (Join-Path $stage 'licenses\ffmpeg-LGPL-2.1.txt')
Copy-Item (Join-Path $dxcsrc.FullName 'LICENSE-MS.txt') (Join-Path $stage 'licenses\dxc-LICENSE-MS.txt')

# The FFmpeg build must stay LGPL (CLAUDE.md): refuse to package a GPL or non-free build.
$configLog = Join-Path $installed 'vcpkg\blds\ffmpeg\x64-windows-rel\ffbuild\config.log'
$configure = (Get-Content $configLog -TotalCount 1) -replace '^# ', ''
if ($configure -match '--enable-(gpl|nonfree|version3)') { throw "FFmpeg build is not LGPL 2.1: $configure" }

# Complete corresponding source of the FFmpeg DLLs: the patched tree that was compiled, plus how.
$srcName = "VJJJJ-$version-ffmpeg-source"
$srcStage = Join-Path $dist $srcName
if (Test-Path $srcStage) { Remove-Item -Recurse -Force $srcStage }
New-Item -ItemType Directory -Force $srcStage | Out-Null
Copy-Item -Recurse $ffsrc.FullName (Join-Path $srcStage 'ffmpeg-n7.1.1-vcpkg')
@"
Source code of the FFmpeg DLLs shipped with VJJJJ $version (avcodec-61, avformat-61, avutil-59, swscale-8).
The tree is FFmpeg n7.1.1 with the vcpkg port patches already applied. It was configured with:

$configure

and built with MSVC (Visual Studio 2022) through vcpkg (baseline 2025.08.27, port "ffmpeg" with
features avcodec, avformat, swscale, nvcodec). License: LGPL 2.1 or later (see COPYING.LGPLv2.1).
"@ | Set-Content -Encoding utf8 (Join-Path $srcStage 'BUILD.txt')

# Zips: Windows' own bsdtar (faster than Compress-Archive). Never the tar first on PATH (MSYS2).
$tar = Join-Path $env:SystemRoot 'System32/tar.exe'
$zip = Join-Path $dist "$name.zip"
$srcZip = Join-Path $dist "$srcName.zip"
Remove-Item -Force $zip, $srcZip -ErrorAction SilentlyContinue
& $tar -a -c -f $zip -C $dist $name
if ($LASTEXITCODE -ne 0) { throw 'zip failed' }
& $tar -a -c -f $srcZip -C $dist $srcName
if ($LASTEXITCODE -ne 0) { throw 'source zip failed' }
foreach ($z in $zip, $srcZip) { '{0}  {1:N1} MB' -f $z, ((Get-Item $z).Length / 1MB) }
