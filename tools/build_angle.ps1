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
if (-not (Test-Path (Join-Path $dt "python3_bin_reldir.txt"))) {
    # first run: bootstrap depot_tools' own Python/CIPD tools (DEPOT_TOOLS_UPDATE=0 would skip it)
    $env:DEPOT_TOOLS_UPDATE = "1"
    & cmd /c (Join-Path $dt "update_depot_tools.bat")
    $env:DEPOT_TOOLS_UPDATE = "0"
}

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
    if (Test-Path "build/.git") {  # undo this script's SDK patches below, or gclient refuses to sync build/
        git -C build checkout -- vs_toolchain.py toolchain/win/setup_toolchain.py config/win/BUILD.gn
    }
    git checkout -- src/libANGLE/renderer/vulkan/vk_renderer.cpp
    # Port patch: enable VK_AMD_anti_lag on ANGLE's VkDevice when the driver lists it, for --antilag
    # (vkAntiLagUpdateAMD is then called by the port on ANGLE's device, see src/hle/fsr_vk.cpp).
    $f = "src/libANGLE/renderer/vulkan/vk_renderer.cpp"
    $t = Get-Content $f -Raw
    $anchor = "void Renderer::enableDeviceExtensionsNotPromoted(const vk::ExtensionNameList &deviceExtensionNames)`n{`n"
    if (-not $t.Contains($anchor)) { $anchor = $anchor.Replace("`n", "`r`n") }
    if (-not $t.Contains($anchor)) { throw "anti-lag patch: anchor not found in $f" }
    $patch = $anchor + @"
    // sims3port: VK_AMD_anti_lag (its single feature bit is supported whenever the extension is listed)
    if (ExtensionFound(VK_AMD_ANTI_LAG_EXTENSION_NAME, deviceExtensionNames))
    {
        static VkPhysicalDeviceAntiLagFeaturesAMD antiLagFeatures = {
            VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ANTI_LAG_FEATURES_AMD, nullptr, VK_TRUE};
        mEnabledDeviceExtensions.push_back(VK_AMD_ANTI_LAG_EXTENSION_NAME);
        vk::AddToPNextChain(&mEnabledFeatures, &antiLagFeatures);
    }

"@
    Set-Content $f $t.Replace($anchor, $patch) -NoNewline
    gclient sync --no-history --shallow -j 8
    if ($LASTEXITCODE) { throw "gclient sync failed" }
    # Chromium's build pins the Windows SDK of its packaged toolchain (10.0.28000.0 at this commit). With
    # DEPOT_TOOLS_WIN_TOOLCHAIN=0 the local SDK is used instead: point the pin at the newest one installed.
    $kits = "${env:ProgramFiles(x86)}\Windows Kits\10\Include"
    $sdk = (Get-ChildItem $kits -Directory | Where-Object { Test-Path (Join-Path $_.FullName "um") } |
            Sort-Object { [version]$_.Name } | Select-Object -Last 1).Name
    if (-not $sdk) { throw "no Windows 10/11 SDK found in $kits" }
    foreach ($f in "build/vs_toolchain.py", "build/toolchain/win/setup_toolchain.py") {
        $t = Get-Content $f -Raw
        $n = $t -replace "SDK_VERSION = '10\.0\.\d+\.0'", "SDK_VERSION = '$sdk'"
        if ($n -ne $t) { Set-Content $f $n -NoNewline; Write-Host "$f -> Windows SDK $sdk" }
    }
    # ...and NTDDI_VERSION to the newest NTDDI_WIN11_* constant that SDK defines (the pinned SDK has newer ones)
    $ddk = Get-Content (Join-Path $kits "$sdk\shared\sdkddkver.h")
    $ntddi = ($ddk | Select-String '#define (NTDDI_WIN11_[A-Z]+)\s' | Select-Object -Last 1).Matches[0].Groups[1].Value
    $f = "build/config/win/BUILD.gn"
    $t = Get-Content $f -Raw
    $n = $t -replace '"NTDDI_VERSION=NTDDI_WIN11_[A-Z]+"', "`"NTDDI_VERSION=$ntddi`""
    if ($n -ne $t) { Set-Content $f $n -NoNewline; Write-Host "$f -> $ntddi" }
    # args.gn written directly: PowerShell strips the inner quotes of target_cpu="x64" on a native command line
    $gnArgs = @(
        'is_debug=false', 'is_component_build=false', 'target_cpu="x64"', 'symbol_level=1',
        'angle_enable_vulkan=true', 'angle_enable_d3d11=true', 'angle_enable_d3d9=false',
        'angle_enable_gl=false', 'angle_enable_null=false', 'angle_build_tests=false',
        'angle_enable_swiftshader=false', 'angle_enable_wgpu=false', 'dawn_use_built_dxc=false', 'angle_has_frame_capture=false', 'build_angle_deqp_tests=false'
    )
    New-Item -ItemType Directory -Force "out/Release" | Out-Null
    $gnArgs | Set-Content "out/Release/args.gn" -Encoding ascii
    gn gen out/Release
    if ($LASTEXITCODE) { throw "gn gen failed" }
    $j = @(); if ($Jobs -gt 0) { $j = @("-j", "$Jobs") }
    autoninja -C out/Release libEGL libGLESv2 @j
    if ($LASTEXITCODE) { throw "build failed" }
    $bin = Join-Path $root "build\angle-bin"
    New-Item -ItemType Directory -Force $bin | Out-Null
    # vulkan-1.dll: the Khronos loader built from source. ANGLE loads it from its own folder; it finds the
    # installed GPU driver through the registry like the system copy does.
    foreach ($f in "libEGL.dll", "libGLESv2.dll", "vulkan-1.dll") { Copy-Item (Join-Path "out\Release" $f) $bin -Force }
    Copy-Item LICENSE (Join-Path $bin "ANGLE_LICENSE.txt") -Force
    Copy-Item "third_party\vulkan-loader\src\LICENSE.txt" (Join-Path $bin "VULKAN_LOADER_LICENSE.txt") -Force
    (git rev-parse HEAD) | Set-Content (Join-Path $bin "ANGLE_COMMIT.txt")
    Write-Host "ANGLE $Commit -> $bin"
} finally {
    Pop-Location
}
