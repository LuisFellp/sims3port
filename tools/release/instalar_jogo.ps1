# Extracts the game files the port needs from YOUR copy of The Sims 3 (Android): the APK and the OBB.
# Only the assets/ folder of each archive is extracted, next to sims3port.exe:
#   <apk>  assets/*  ->  apk\assets\*      (The Sims 3.s3e, app.icf, s3e.icf, ...)
#   <obb>  assets/*  ->  obbx\assets\*     (HighRes\res.dz, LowRes\res.dz, audio\*.mp3, ...)
# usage: instalar_jogo.ps1 <file.apk> <file.obb>   (order does not matter; or drag both onto instalar_jogo.cmd)
param([Parameter(ValueFromRemainingArguments = $true)][string[]]$Files)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$dest = Split-Path -Parent $MyInvocation.MyCommand.Path

function Expand-Assets([string]$zipPath, [string]$target) {
    $zip = [System.IO.Compression.ZipFile]::OpenRead($zipPath)
    try {
        $n = 0
        foreach ($e in $zip.Entries) {
            if (-not $e.FullName.StartsWith('assets/') -or $e.FullName.EndsWith('/')) { continue }
            $rel = $e.FullName.Substring(7) -replace '/', '\'
            if ($rel -match '(^|\\)\.\.(\\|$)') { continue }  # never write outside the target folder
            $out = Join-Path $target $rel
            New-Item -ItemType Directory -Force (Split-Path -Parent $out) | Out-Null
            [System.IO.Compression.ZipFileExtensions]::ExtractToFile($e, $out, $true)
            $n++
        }
        return $n
    } finally { $zip.Dispose() }
}

if (-not $Files -or $Files.Count -eq 0) {
    Write-Host "Uso: arraste o .apk e o .obb do The Sims 3 (Android) para instalar_jogo.cmd"
    Write-Host "     ou: powershell -File instalar_jogo.ps1 <arquivo.apk> <arquivo.obb>"
    exit 1
}
$apk = $false; $obb = $false
foreach ($f in $Files) {
    $zip = [System.IO.Compression.ZipFile]::OpenRead($f)
    $names = $zip.Entries | ForEach-Object FullName
    $zip.Dispose()
    if ($names -contains 'assets/The Sims 3.s3e') {
        $n = Expand-Assets $f (Join-Path $dest 'apk\assets'); $apk = $true
        Write-Host "APK: $n arquivos -> apk\assets"
    } elseif ($names | Where-Object { $_ -like 'assets/*/res.dz' }) {
        $n = Expand-Assets $f (Join-Path $dest 'obbx\assets'); $obb = $true
        Write-Host "OBB: $n arquivos -> obbx\assets"
    } else {
        Write-Host "Ignorado (nao parece o APK nem o OBB do The Sims 3): $f"
    }
}
if (-not $apk) { Write-Host "Falta o APK (precisa conter assets/The Sims 3.s3e)." }
if (-not $obb) { Write-Host "Falta o OBB (main.*.com.eamobile.sims3*.obb)." }
if ($apk -and $obb) { Write-Host "Pronto. Abra sims3port.exe." }
