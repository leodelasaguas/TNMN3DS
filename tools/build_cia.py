"""Empaqueta TNMN3DS.cia (instalable con FBI).

Antes: python tools/build_romfs.py  y  make
Necesita makerom y bannertool en el PATH o en la carpeta de --tools.
El banner y el sonido salen de tu copia del juego (extract/ y romfs/).
"""
import argparse
import shutil
import subprocess
import sys
import wave
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / "build" / "cia"
ART = ROOT / "extract" / "gdre" / "Assets"


def tool(name: str, folder: str) -> str:
    for candidate in (Path(folder) / f"{name}.exe", Path(folder) / name):
        if folder and candidate.is_file():
            return str(candidate)
    found = shutil.which(name)
    if not found:
        sys.exit(f"Falta {name}: ponlo en el PATH o usa --tools CARPETA")
    return found


def make_banner(path: Path) -> None:
    banner = Image.new("RGBA", (256, 128), (226, 205, 166, 255))
    title = Image.open(ART / "Graphics" / "Other" / "Title.png").convert("RGBA")
    title.thumbnail((150, 104), Image.LANCZOS)
    banner.alpha_composite(title, (10 + (150 - title.width) // 2, 4))
    agent = Image.open(ROOT / "icon.png").convert("RGBA").resize((80, 80), Image.LANCZOS)
    banner.alpha_composite(agent, (168, 16))
    draw = ImageDraw.Draw(banner)
    draw.rectangle((0, 108, 255, 127), fill=(50, 1, 17, 255))
    font = ImageFont.truetype(str(ART / "Fonts" / "NotoSans-VariableFont_wdth,wght.ttf"), 12)
    draw.text((128, 117), "Proyecto fan no oficial \u00b7 Free fan port",
              font=font, fill=(240, 225, 215, 255), anchor="mm")
    banner.save(path)


def make_jingle(path: Path) -> None:
    """bannertool admite como maximo 3 segundos de audio."""
    with wave.open(str(ROOT / "romfs" / "audio" / "sfx_door.wav")) as src:
        params = src.getparams()
        frames = src.readframes(min(src.getnframes(), int(src.getframerate() * 2.9)))
    with wave.open(str(path), "wb") as dst:
        dst.setparams(params)
        dst.writeframes(frames)


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--tools", default="", help="carpeta con makerom y bannertool")
    args = ap.parse_args()
    makerom = tool("makerom", args.tools)
    bannertool = tool("bannertool", args.tools)

    elf = ROOT / "TNMN3DS.elf"
    if not elf.is_file():
        sys.exit("Falta TNMN3DS.elf: compila primero con make")
    WORK.mkdir(parents=True, exist_ok=True)
    make_banner(WORK / "banner.png")
    make_jingle(WORK / "jingle.wav")

    def run(*cmd: str) -> None:
        subprocess.run(cmd, check=True, cwd=ROOT)

    run(bannertool, "makebanner", "-i", str(WORK / "banner.png"),
        "-a", str(WORK / "jingle.wav"), "-o", str(WORK / "banner.bnr"))
    run(bannertool, "makesmdh", "-s", "That's Not My Neighbor",
        "-l", "That's Not My Neighbor 3DS - Fan port gratuito",
        "-p", "Fan port (leodelasaguas)", "-i", str(ROOT / "icon.png"),
        "-o", str(WORK / "icon.icn"))
    run(makerom, "-f", "cia", "-o", str(ROOT / "TNMN3DS.cia"), "-target", "t",
        "-exefslogo", "-elf", str(elf), "-rsf", str(ROOT / "cia" / "app.rsf"),
        "-icon", str(WORK / "icon.icn"), "-banner", str(WORK / "banner.bnr"))
    print(f"TNMN3DS.cia  {(ROOT / 'TNMN3DS.cia').stat().st_size / 1e6:.1f} MB")


if __name__ == "__main__":
    main()
