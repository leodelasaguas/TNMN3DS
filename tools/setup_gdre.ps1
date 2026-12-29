# Descarga GDRE Tools (Godot RE Tools) en tools/bin/gdre.
# El binario NO se sube al repo (tools/bin/ esta en .gitignore).
# Uso:  powershell -ExecutionPolicy Bypass -File tools/setup_gdre.ps1
$ErrorActionPreference = "Stop"

$version = "v2.7.4"
$url = "https://github.com/GDRETools/gdsdecomp/releases/download/$version/GDRE_tools-$version-windows.zip"
$root = Split-Path -Parent $PSScriptRoot
$dest = Join-Path $root "tools\bin\gdre"
$exe = Join-Path $dest "gdre_tools.exe"
$zip = Join-Path $env:TEMP "gdre_tools-$version.zip"

if (Test-Path $exe) {
    Write-Host "GDRE Tools ya instalado en $dest"
    exit 0
}

New-Item -ItemType Directory -Force -Path $dest | Out-Null
Write-Host "Descargando GDRE Tools $version ..."
curl.exe -sL --retry 3 --retry-all-errors --max-time 600 -o $zip $url
if (!(Test-Path $zip) -or (Get-Item $zip).Length -lt 1MB) {
    throw "No se pudo descargar GDRE Tools"
}
Expand-Archive -Path $zip -DestinationPath $dest -Force
if (!(Test-Path $exe)) {
    # Algunos zips traen una subcarpeta
    $found = Get-ChildItem $dest -Recurse -Filter "gdre_tools.exe" | Select-Object -First 1
    if ($found) { $exe = $found.FullName } else { throw "No se encontro gdre_tools.exe dentro del zip" }
}
Write-Host "OK: $exe"
