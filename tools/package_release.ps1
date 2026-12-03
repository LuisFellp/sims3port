# Builds the release folder dist\Sims3Port-<version>\ (and a .zip of it): sims3port.exe + DLLs + the
# app-local Visual C++ runtime + LEIA-ME/ini/installer + licenses + source.zip (git archive of HEAD).
# Never includes game files (apk/, obbx/, *.s3e, *.dz): the user extracts them from their own copy.
# usage: pwsh tools\package_release.ps1 [-Config RelWithDebInfo] [-NoZip]
param([string]$Config = 'RelWithDebInfo', [switch]$NoZip)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root
$bin = Join-Path $root "build\$Config"
if (-not (Test-Path "$bin\sims3port.exe")) { throw "build first: build.cmd $Config" }

$ver = (git describe --always --dirty).Trim()
$name = "Sims3Port-$ver"
$out = Join-Path $root "dist\$name"
if (Test-Path $out) { throw "$out already exists (delete it or commit to get a new version)" }
New-Item -ItemType Directory -Force "$out\licenses" | Out-Null

# Program + DLLs it loads (dumpbin /dependents: unicorn, SDL2, liblzma, libz; the rest is Windows).
Copy-Item "$bin\sims3port.exe", "$bin\SDL2.dll", "$bin\unicorn.dll", "$bin\liblzma.dll", "$bin\libz.dll" $out

# Visual C++ runtime, app-local (Microsoft allows redistributing the files in VC\Redist\MSVC\...\CRT).
$vs = 'C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools'
$crt = Get-ChildItem "$vs\VC\Redist\MSVC\*\x64\Microsoft.VC14*.CRT" | Sort-Object FullName | Select-Object -Last 1
if (-not $crt) { throw "VC redist CRT folder not found under $vs" }
foreach ($d in 'msvcp140.dll', 'msvcp140_atomic_wait.dll', 'vcruntime140.dll', 'vcruntime140_1.dll') {
    Copy-Item (Join-Path $crt.FullName $d) $out
}

# Docs, settings template, game-file installer.
Copy-Item tools\release\LEIA-ME.txt, tools\release\sims3port.ini, tools\release\instalar_jogo.ps1, tools\release\instalar_jogo.cmd $out

# Licenses: the port (GPL-2.0-or-later; the GPL text ships with Unicorn's copyright file) + third parties.
$share = "build\vcpkg_installed\x64-windows\share"
Copy-Item "$share\unicorn\copyright" "$out\COPYING.txt"
Copy-Item "$share\unicorn\copyright" "$out\licenses\unicorn.txt"
Copy-Item "$share\sdl2\copyright" "$out\licenses\SDL2.txt"
Copy-Item "$share\liblzma\copyright" "$out\licenses\liblzma.txt"
Copy-Item "$share\zlib\copyright" "$out\licenses\zlib.txt"
Copy-Item "$share\minimp3\copyright" "$out\licenses\minimp3.txt"
$dyn = "build\deps\dynarmic"
Copy-Item "$dyn\LICENSE.txt" "$out\licenses\dynarmic.txt"
foreach ($e in 'fmt', 'mcl', 'robin-map', 'zycore', 'zydis') {
    Copy-Item (Get-ChildItem "$dyn\externals\$e\LICENSE*" | Select-Object -First 1).FullName "$out\licenses\dynarmic-$e.txt"
}
Copy-Item "$dyn\externals\xbyak\COPYRIGHT" "$out\licenses\dynarmic-xbyak.txt"
Get-ChildItem third_party -Recurse -Include LICENSE*, COPYING*, *.LICENSE | ForEach-Object {
    Copy-Item $_.FullName "$out\licenses\$($_.Directory.Name)-$($_.Name).txt"
}

# Corresponding source (GPL): the committed tree only, so no game files can slip in.
git archive --format zip -o "$out\source.zip" HEAD
if ($ver -like '*-dirty') { Write-Warning "working tree has uncommitted changes: source.zip is HEAD only" }

# Safety net: nothing from the game.
$bad = Get-ChildItem $out -Recurse -Include *.s3e, *.dz, *.apk, *.obb, *.so
if ($bad) { throw "game files in the package: $($bad.FullName -join ', ')" }

if (-not $NoZip) {
    Compress-Archive -Path $out -DestinationPath "$out.zip" -Force
    Write-Host "dist\$name.zip  ($([math]::Round((Get-Item "$out.zip").Length / 1MB, 1)) MB)"
}
Write-Host "dist\$name\"
