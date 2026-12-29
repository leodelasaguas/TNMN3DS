# Compilar desde el código

Los jugadores **no necesitan esto**: basta con instalar el `.cia` de *Releases*.
El repositorio no incluye recursos del juego; salen de tu copia de Steam.

## Requisitos

- Windows, [devkitPro](https://devkitpro.org/wiki/Getting_Started) con `3ds-dev`.
- Python 3.10+ con `pip install pillow numpy soundfile`.
- Tu copia de *That's Not My Neighbor*.
- Para el `.cia`: [makerom](https://github.com/3DSGuy/Project_CTR/releases) y
  [bannertool](https://github.com/diasurgical/bannertool/releases).

## Pasos

Desde la raíz del repositorio, en PowerShell:

```powershell
powershell -ExecutionPolicy Bypass -File tools/setup_gdre.ps1
$game = "C:\Program Files (x86)\Steam\steamapps\common\That's not my Neighbor\That's not my neighbor.exe"
.\tools\bin\gdre\gdre_tools.exe --headless --recover="$game" --output="extract\gdre"

python tools/extract_data.py
python tools/export_campaign.py
python tools/build_romfs.py

$env:DEVKITPRO = "C:/devkitPro"
$env:DEVKITARM = "C:/devkitPro/devkitARM"
make                                            # TNMN3DS.3dsx
python tools/build_cia.py --tools <carpeta>     # TNMN3DS.cia
```

Si cambias solo recursos, borra `TNMN3DS.3dsx` antes de `make`.
