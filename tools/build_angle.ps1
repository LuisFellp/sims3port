# Build ANGLE (libEGL.dll + libGLESv2.dll, Vulkan + D3D11 backends) from the official source at a pinned
# commit, for `sims3port --renderer vulkan` (NOTES.md "Plano da fase futura", phase A).
#   pwsh -File tools\build_angle.ps1 [-Commit <sha>] [-Jobs N]
# Output: build\angle\out\Release\{libEGL,libGLESv2}.dll, copied to build\angle-bin\ with ANGLE_COMMIT.txt.
# Needs: git, Python 3, Visual Studio 2022 with the Windows SDK (Debugging Tools). Downloads depot_tools and
# ANGLE's third-party dependencies (several GB) from chromium.googlesource.com. Nothing outside build\.
param(
    [string]$Commit = "6a70f1e0c2c34c5d8eef34670ad05c2764598805",  # angle main, 2026-12-04
    [int]$Jobs = 0
)
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$work = Join-Path $root "build\angle-work"
$dt = Join-Path $work "depot_tools"
$src = Join-Path $work "angle"
New-Item -ItemType Directory -Force $work | Out-Null

$env:DEPOT_TOOLS_WIN_TOOLCHAIN = "0"           # use the installed Visual Studio, not Google's toolchain
$env:DEPOT_TOOLS_UPDATE = "0"
$env:vs2022_install = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools"
git config --global core.longpaths true

if (-not (Test-Path $dt)) {
    git clone --depth 1 https://chromium.googlesource.com/chromium/tools/depot_tools.git $dt
}
$env:PATH = "$dt;$env:PATH"

if (-not (Test-Path (Join-Path $src ".git"))) {
    git clone https://chromium.googlesource.com/angle/angle $src
}
Push-Location $src
try {
    git fetch origin $Commit
    git checkout --detach $Commit
    if (-not (Test-Path (Join-Path $work ".gclient"))) {
        python scripts/bootstrap.py
    }
    gclient sync --no-history --shallow -j 8
    if ($LASTEXITCODE) { throw "gclient sync failed" }
    $args = @(
        'is_debug=false', 'is_component_build=false', 'target_cpu="x64"', 'symbol_level=1',
        'angle_enable_vulkan=true', 'angle_enable_d3d11=true', 'angle_enable_d3d9=false',
        'angle_enable_gl=false', 'angle_enable_null=false', 'angle_build_tests=false',
        'angle_enable_swiftshader=false', 'angle_has_frame_capture=false', 'build_angle_deqp_tests=false'
    ) -join ' '
    gn gen out/Release "--args=$args"
    if ($LASTEXITCODE) { throw "gn gen failed" }
    $j = @(); if ($Jobs -gt 0) { $j = @("-j", "$Jobs") }
    autoninja -C out/Release libEGL libGLESv2 @j
    if ($LASTEXITCODE) { throw "build failed" }
    $bin = Join-Path $root "build\angle-bin"
    New-Item -ItemType Directory -Force $bin | Out-Null
    foreach ($f in "libEGL.dll", "libGLESv2.dll") { Copy-Item (Join-Path "out\Release" $f) $bin -Force }
    Copy-Item LICENSE (Join-Path $bin "ANGLE_LICENSE.txt") -Force
    (git rev-parse HEAD) | Set-Content (Join-Path $bin "ANGLE_COMMIT.txt")
    Write-Host "ANGLE $Commit -> $bin"
} finally {
    Pop-Location
}
