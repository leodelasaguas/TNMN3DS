#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
build_romfs.py — Convierte recursos de TU copia (extract/gdre) a formatos 3DS
dentro de romfs/ (carpeta ignorada por git; nunca se sube al repositorio).

Que hace:
    texturas : PNG -> redimensiona al tamano 3DS -> .t3x (tex3ds)
    fuentes  : TTF -> atlas de glifos .t3x + metricas .fnt
    audio    : OGG/WAV -> WAV PCM16 mono (para ndsp)
    icono    : icono del juego -> icon.png para el SMDH

Uso:
    python tools/build_romfs.py                 # todo
    python tools/build_romfs.py --only data     # datos y manifiesto de vecinos
    python tools/build_romfs.py --only tex      # interfaz, documentos y capas de vecinos
    python tools/build_romfs.py --only tex --jobs 8  # capas en paralelo
    python tools/build_romfs.py --only tex --force
    python tools/build_romfs.py --list          # muestra el manifiesto y sale

Requiere: Pillow, tex3ds en PATH (o DEVKITPRO/tools/bin), soundfile+numpy para audio.
El manifiesto de que se convierte esta en tools/assets_manifest.py.
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import json
import os
import shutil
import struct
import subprocess
import sys
import wave
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import assets_manifest as M  # noqa: E402
import gdre  # noqa: E402

try:
    from PIL import Image, ImageDraw, ImageFont
except ImportError:  # pragma: no cover
    raise SystemExit("Falta Pillow:  python -m pip install pillow")

ROOT = gdre.ROOT
SRC = gdre.GDRE
WORK = ROOT / "work" / "gfx"
ROMFS = ROOT / "romfs"


# --------------------------------------------------------------------------
# Localizar tex3ds
# --------------------------------------------------------------------------
def find_tex3ds() -> str:
    exe = "tex3ds.exe" if os.name == "nt" else "tex3ds"
    for base in (os.environ.get("DEVKITPRO"), r"C:\devkitPro"):
        if base:
            p = Path(base) / "tools" / "bin" / exe
            if p.exists():
                return str(p)
    p = shutil.which("tex3ds")
    if p:
        return p
    raise SystemExit("No encuentro tex3ds (instala devkitPro o define DEVKITPRO)")


def run_tex3ds(tex3ds: str, png: Path, out: Path, fmt: str) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    # Write to a temporary .t3x and only replace the destination after tex3ds
    # succeeds with a non-empty file. A failed or interrupted conversion must
    # never leave a 0-byte .t3x that the mtime check would later consider valid.
    tmp = out.with_name(f"{out.stem}.tmp{out.suffix}")
    try:
        if tmp.exists():
            tmp.unlink()
        cmd = [tex3ds, "-f", fmt, "-o", str(tmp), str(png)]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            raise RuntimeError(f"tex3ds fallo con {png.name}: {r.stderr.strip() or r.stdout.strip()}")
        if not tmp.exists() or tmp.stat().st_size < 16:
            size = tmp.stat().st_size if tmp.exists() else 0
            raise RuntimeError(f"tex3ds genero un .t3x vacio o invalido con {png.name}: {size} bytes")
        os.replace(tmp, out)
    finally:
        if tmp.exists():
            tmp.unlink()


def newer(dst: Path, *srcs: Path) -> bool:
    if not dst.exists() or dst.stat().st_size == 0:
        return True
    t = dst.stat().st_mtime
    return any(s.stat().st_mtime > t for s in srcs if s.exists())


# --------------------------------------------------------------------------
# Texturas
# --------------------------------------------------------------------------
def fit_image(im: Image.Image, w: int, h: int, mode: str) -> Image.Image:
    """Ajusta la imagen al destino. Sin bandas negras: 'cover' recorta."""
    iw, ih = im.size
    if mode == "stretch":
        return im.resize((w, h), Image.LANCZOS)
    if mode == "contain":
        k = min(w / iw, h / ih)
        nw, nh = max(1, round(iw * k)), max(1, round(ih * k))
        resized = im.resize((nw, nh), Image.LANCZOS)
        canvas = Image.new("RGBA", (w, h), (0, 0, 0, 0))
        canvas.paste(resized, ((w - nw) // 2, (h - nh) // 2))
        return canvas
    if mode == "cover":
        k = max(w / iw, h / ih)
        nw, nh = max(w, round(iw * k)), max(h, round(ih * k))
        resized = im.resize((nw, nh), Image.LANCZOS)
        left, top = (nw - w) // 2, (nh - h) // 2
        return resized.crop((left, top, left + w, top + h))
    raise ValueError(f"modo desconocido: {mode}")


def _convert_texture(name: str, src: Path, w: int, h: int, mode: str,
                     fmt: str, tex3ds: str, force: bool) -> bool:
    out_png = WORK / f"{name}.png"
    out_t3x = ROMFS / "gfx" / f"{name}.t3x"
    if not src.exists():
        try:
            shown = src.relative_to(SRC)
        except ValueError:
            shown = src
        print(f"  ! falta {shown} (salta {name})")
        return False
    # Manifest edits often add unrelated assets; only re-encode an existing
    # source when that source changed. Use --force after changing its fit/size.
    if not force and not newer(out_t3x, src):
        return False
    with Image.open(src) as im0:
        im = im0.convert("RGBA")
    flip_h = mode.endswith("_flip_h")
    fit_mode = mode[:-7] if flip_h else mode
    if fit_mode.startswith("crop_"):
        try:
            left, top, crop_w, crop_h = (
                int(value) for value in fit_mode[5:].split("_")
            )
        except (ValueError, TypeError) as exc:
            raise ValueError(f"recorte inválido para {name}: {fit_mode}") from exc
        if left < 0 or top < 0 or crop_w < 1 or crop_h < 1 or \
                left + crop_w > im.width or top + crop_h > im.height:
            raise ValueError(f"recorte fuera de {src}: {fit_mode}")
        im = im.crop((left, top, left + crop_w, top + crop_h))
        fit_mode = "stretch"
    if fit_mode == "alarm_glow":
        # Godot's PointLight2D adds the original grayscale Light.png with the
        # red color from office.tscn. Store that color and use source luminance
        # as alpha; draw_tex_additive() applies the matching additive blend.
        luminance = im.convert("L").resize((w, h), Image.LANCZOS)
        alpha = luminance
        im = Image.new("RGBA", (w, h), (159, 9, 0, 0))
        im.putalpha(alpha)
    else:
        im = fit_image(im, w, h, fit_mode)
    if flip_h:
        im = im.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
    has_alpha = im.getchannel("A").getextrema()[0] < 255
    use_fmt = ("rgba5551" if has_alpha else "rgb565") if fmt == "auto" else fmt
    out_png.parent.mkdir(parents=True, exist_ok=True)
    im.save(out_png, "PNG")
    run_tex3ds(tex3ds, out_png, out_t3x, use_fmt)
    print(f"  {name:24s} {w}x{h} {mode:7s} {use_fmt:9s} <- {src.name}")
    return True


def build_neighbor_textures(tex3ds: str, force: bool, jobs: int) -> None:
    manifest = ROOT / "work" / "campaign" / "neigh_tex.json"
    import export_campaign
    if not manifest.exists() or newer(manifest, Path(export_campaign.__file__)):
        export_campaign.build_neigh_gfx(verbose=False)
    if not manifest.exists():
        print("  ! no se generó work/campaign/neigh_tex.json; se omiten las capas")
        return
    try:
        items = json.loads(manifest.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        print(f"  ! manifiesto de capas inválido: {exc}")
        return

    # Los retratos planos se sustituyeron por Body/Head independientes para
    # aplicar las pistas originales del AnimationPlayer en la consola.
    import export_campaign
    for neighbor in export_campaign.NEIGHBOR_DIRS:
        for suffix in ("", "_doppel_soft", "_doppel_hard"):
            obsolete = ROMFS / "gfx" / f"nb_char_{neighbor.lower()}{suffix}.t3x"
            if obsolete.exists():
                obsolete.unlink()
        for suffix in ("_doppel_soft", "_doppel_hard"):
            for part in ("body", "head"):
                obsolete = ROMFS / "gfx" / (
                    f"nb_actor_{neighbor.lower()}{suffix}_{part}.t3x")
                if obsolete.exists():
                    obsolete.unlink()
    done = skipped = 0

    def convert_item(item: dict) -> bool:
        rel, name = item.get("src"), item.get("name")
        div = float(item.get("div", 6.0))
        if not rel or not name or div <= 0:
            return False
        src = ROOT / rel[1:] if rel.startswith("@") else SRC / rel
        if not src.exists():
            print(f"  ! falta {rel} (salta {name})", flush=True)
            return False
        out = ROMFS / "gfx" / f"{name}.t3x"
        if not force and not newer(out, src):
            return False
        with Image.open(src) as im0:
            im = im0.convert("RGBA")
        w, h = max(1, round(im.width / div)), max(1, round(im.height / div))
        if _convert_texture(name, src, w, h, "contain", "auto", tex3ds, True):
            return True
        return False

    # Each manifest entry writes a distinct PNG/T3X pair. Running tex3ds in
    # parallel cuts the multi-thousand frame animation export from hours to
    # minutes on a typical workstation.
    with ThreadPoolExecutor(max_workers=max(1, jobs)) as pool:
        for converted in pool.map(convert_item, items):
            if converted:
                done += 1
            else:
                skipped += 1
    print(f"  {done} capas convertidas, {skipped} sin cambios")


def build_textures(tex3ds: str, force: bool, jobs: int) -> None:
    print("== Texturas ==")
    done = skipped = 0
    campaign = getattr(M, "CAMPAIGN_TEXTURES", [])
    for name, rel, w, h, mode, fmt in [*M.TEXTURES, *campaign]:
        if _convert_texture(name, SRC / rel, w, h, mode, fmt, tex3ds, force):
            done += 1
        else:
            skipped += 1
    build_neighbor_textures(tex3ds, force, jobs)
    import build_tutorial
    build_tutorial.build(sys.modules[__name__], tex3ds, force)
    print(f"  {done} convertidas, {skipped} sin cambios")


# --------------------------------------------------------------------------
# Fuentes (atlas de glifos + metricas)
# --------------------------------------------------------------------------
def build_font(name: str, ttf_rel: str, size: int, tex3ds: str, force: bool) -> None:
    src = SRC / ttf_rel
    out_t3x = ROMFS / "fonts" / f"{name}.t3x"
    out_fnt = ROMFS / "fonts" / f"{name}.fnt"
    if not src.exists():
        print(f"  ! falta {ttf_rel} (salta fuente {name})")
        return
    if not force and not newer(out_t3x, src) and not newer(out_fnt, src):
        return

    font = ImageFont.truetype(str(src), size)
    # Fuentes variables: fijar peso Regular (400) si se puede
    try:
        font.set_variation_by_axes([400])
    except Exception:  # noqa: BLE001 - fuentes no variables
        pass

    ascent, descent = font.getmetrics()
    line_h = ascent + descent + 2
    pad = 1

    cps = [c for c in range(32, 127)] + [ord(c) for c in M.EXTRA_CHARS]
    glyphs = []  # (cp, bitmap_L, xoff, yoff, xadv)
    for cp in cps:
        ch = chr(cp)
        adv = int(round(font.getlength(ch)))
        if ch == " ":
            glyphs.append((cp, None, 0, 0, adv if adv > 0 else size // 3))
            continue
        bbox = font.getbbox(ch)
        if bbox is None or bbox[2] <= bbox[0] or bbox[3] <= bbox[1]:
            glyphs.append((cp, None, 0, 0, adv))
            continue
        gw, gh = bbox[2] - bbox[0], bbox[3] - bbox[1]
        tile = Image.new("L", (gw, gh), 0)
        ImageDraw.Draw(tile).text((-bbox[0], -bbox[1]), ch, font=font, fill=255)
        # Nacho no deja margen lateral en los trazos finos: "If" se lee "F"
        if name.startswith("dialog") and ch in "Il":
            adv += max(1, round(size / 13))
        glyphs.append((cp, tile, bbox[0], bbox[1], adv))

    # Empaquetar en filas dentro de un atlas de ancho fijo
    atlas_w = 512
    x = pad
    y = pad
    row_h = 0
    placed = []  # (cp, tile, ax, ay, xoff, yoff, xadv)
    for cp, tile, xoff, yoff, adv in glyphs:
        if tile is None:
            placed.append((cp, None, 0, 0, xoff, yoff, adv))
            continue
        gw, gh = tile.size
        if x + gw + pad > atlas_w:
            x = pad
            y += row_h + pad
            row_h = 0
        placed.append((cp, tile, x, y, xoff, yoff, adv))
        x += gw + pad
        row_h = max(row_h, gh)
    atlas_h = (y + row_h + pad) if row_h else 2

    # Textura LA8 blanca con alfa (tex3ds -f la8): L=255, A=glifo
    rgba = Image.new("RGBA", (atlas_w, atlas_h), (255, 255, 255, 0))
    for cp, tile, ax, ay, xoff, yoff, adv in placed:
        if tile is not None:
            white = Image.new("RGBA", tile.size, (255, 255, 255, 0))
            white.putalpha(tile)
            rgba.paste(white, (ax, ay))
    out_png = WORK / f"font_{name}.png"
    out_png.parent.mkdir(parents=True, exist_ok=True)
    rgba.save(out_png, "PNG")
    run_tex3ds(tex3ds, out_png, out_t3x, "la8")

    # Metricas: FNT1 | line_h u32 | ascent u32 | count u32 | count * {cp u32, x u16, y u16, w u16, h u16, xoff i16, yoff i16, xadv i16}
    out_fnt.parent.mkdir(parents=True, exist_ok=True)
    with open(out_fnt, "wb") as f:
        f.write(b"FNT1")
        f.write(struct.pack("<III", line_h, ascent, len(placed)))
        for cp, tile, ax, ay, xoff, yoff, adv in placed:
            gw, gh = tile.size if tile is not None else (0, 0)
            f.write(struct.pack("<IHHHHhhh", cp, ax, ay, gw, gh, xoff, yoff, adv))
    print(f"  fuente {name:6s} {size}px  atlas {atlas_w}x{atlas_h}  {len(placed)} glifos")


def build_fonts(tex3ds: str, force: bool) -> None:
    print("== Fuentes ==")
    for name, rel, size in M.FONTS:
        build_font(name, rel, size, tex3ds, force)


# --------------------------------------------------------------------------
# Audio
# --------------------------------------------------------------------------
def build_audio(force: bool) -> None:
    print("== Audio ==")
    try:
        import numpy as np
        import soundfile as sf
    except ImportError:
        print("  ! faltan soundfile/numpy: python -m pip install soundfile numpy")
        print("  (se salta el audio; el motor arranca sin sonido)")
        return

    out_dir = ROMFS / "audio"
    out_dir.mkdir(parents=True, exist_ok=True)
    for name, rel, target_sr in M.AUDIO:
        src = SRC / rel
        dst = out_dir / f"{name}.wav"
        if not src.exists():
            print(f"  ! falta {rel} (salta {name})")
            continue
        if not force and not newer(dst, src):
            continue
        data, sr = sf.read(str(src), always_2d=True, dtype="float32")
        mono = data.mean(axis=1)
        if sr != target_sr:
            # Remuestreo lineal (suficiente para musica/SFX en 3DS)
            n_out = int(round(len(mono) * target_sr / sr))
            x_old = np.linspace(0.0, 1.0, len(mono), endpoint=False)
            x_new = np.linspace(0.0, 1.0, n_out, endpoint=False)
            mono = np.interp(x_new, x_old, mono).astype("float32")
            sr = target_sr
        pcm = np.clip(mono, -1.0, 1.0)
        pcm16 = (pcm * 32767.0).astype("<i2")
        with wave.open(str(dst), "wb") as w:
            w.setnchannels(1)
            w.setsampwidth(2)
            w.setframerate(sr)
            w.writeframes(pcm16.tobytes())
        dur = len(pcm16) / sr
        print(f"  {name:18s} {dur:6.1f}s  {sr} Hz mono  {dst.stat().st_size // 1024} KB")


# --------------------------------------------------------------------------
# Icono del SMDH
# --------------------------------------------------------------------------
def build_icon() -> None:
    print("== Icono ==")
    src = SRC / "Assets" / "Icons" / "ThatsNotMyNeighbor.png"
    dst = ROOT / "icon.png"
    if not src.exists():
        print("  ! falta el icono del juego (se usara el de devkitPro)")
        return
    with Image.open(src) as im:
        im.convert("RGBA").resize((48, 48), Image.LANCZOS).save(dst, "PNG")
    print("  icon.png (48x48) listo")


# --------------------------------------------------------------------------
# Datos (delega en extract_data.py)
# --------------------------------------------------------------------------
def build_data() -> None:
    print("== Datos ==")
    import extract_data
    texts = extract_data.build_texts()
    extract_data.write_texts(texts, ROMFS / "data" / "texts.bin")
    neighbors = extract_data.build_neighbors()
    extract_data.write_neighbors(neighbors, ROMFS / "data" / "neighbors.bin")
    dialogs = extract_data.build_dialogs(texts)
    extract_data.write_dialogs(dialogs, ROMFS / "data" / "dialogs.bin")
    camp = extract_data.build_campaign(texts)
    extract_data.write_campaign(camp, ROMFS / "data" / "campaign.bin")
    print(f"  texts.bin ({len(texts)}), neighbors.bin ({len(neighbors)}), dialogs.bin y campaign.bin listos")
    # Los graficos de vecinos no dependen de los textos. No regenerar sus
    # miles de capas cada vez que solo cambian textos/campaña.bin.
    import export_campaign
    neigh_gfx = ROMFS / "data" / "neigh_gfx.bin"
    neigh_manifest = ROOT / "work" / "campaign" / "neigh_tex.json"
    if (not neigh_gfx.exists() or not neigh_manifest.exists() or
            newer(neigh_gfx, Path(export_campaign.__file__)) or
            newer(neigh_manifest, Path(export_campaign.__file__))):
        export_campaign.build_neigh_gfx(verbose=False)
    print("  neigh_gfx.bin y work/campaign/neigh_tex.json listos")


def _t3x_problem(path: Path) -> tuple[int, bytes] | None:
    """Devuelve (tamano, cabecera) si el .t3x no es un recurso valido."""
    try:
        size = path.stat().st_size
        with open(path, "rb") as f:
            head = f.read(16)
    except OSError:
        return (-1, b"")
    # tex3ds escribe la version 1 al inicio; cualquier cabecera valida ocupa
    # al menos 16 bytes. Un archivo de 0 bytes no es cargable por
    # C2D_SpriteSheetLoad y tex_get() devolveria NULL (capa invisible).
    if size < 16 or len(head) < 16 or head[:2] != b"\x01\x00":
        return (size, head[:4])
    return None


def validate_t3x_tree() -> int:
    """Verifica que ningun .t3x de romfs quede vacio/truncado y que todas las
    capas de vecinos del manifiesto tengan su .t3x presente."""
    total = 0
    bad: list[tuple[Path, int, bytes]] = []
    for path in sorted(ROMFS.rglob("*.t3x")):
        total += 1
        problem = _t3x_problem(path)
        if problem is not None:
            bad.append((path, problem[0], problem[1]))
    manifest = ROOT / "work" / "campaign" / "neigh_tex.json"
    expected = 0
    if manifest.exists():
        try:
            items = json.loads(manifest.read_text(encoding="utf-8"))
        except (OSError, json.JSONDecodeError) as exc:
            print(f"  ! manifiesto de capas ilegible: {exc}")
            return 1
        for item in items:
            name = item.get("name") if isinstance(item, dict) else None
            if not name:
                continue
            expected += 1
            path = ROMFS / "gfx" / f"{name}.t3x"
            if not path.exists():
                bad.append((path, -1, b"missing"))
                continue
            problem = _t3x_problem(path)
            if problem is not None:
                bad.append((path, problem[0], problem[1]))
    if bad:
        print(f"  ! {len(bad)} .t3x invalidos o ausentes (de {total} en romfs, "
              f"{expected} capas de vecino esperadas):")
        for path, size, head in bad[:20]:
            print(f"    {path.relative_to(ROMFS)}: {size} bytes, cabecera {head!r}")
        return len(bad)
    print(f"  {total} .t3x validados (todos con cabecera y tamano correctos; "
          f"{expected} capas de vecino presentes)")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description="Recursos del juego -> romfs/ para 3DS")
    ap.add_argument("--only", default="", help="tex | fonts | audio | icon | data (separados por comas)")
    ap.add_argument("--force", action="store_true", help="reconvertir aunque no haya cambios")
    ap.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 1),
                    help="conversiones de capas en paralelo (predeterminado: hasta 8)")
    ap.add_argument("--list", action="store_true", help="mostrar el manifiesto")
    args = ap.parse_args()

    if args.list:
        print("TEXTURAS:")
        for t in M.TEXTURES:
            print("  ", t)
        print("TEXTURAS DE CAMPAÑA:")
        for t in getattr(M, "CAMPAIGN_TEXTURES", []):
            print("  ", t)
        print("FUENTES:")
        for t in M.FONTS:
            print("  ", t)
        print("AUDIO:")
        for t in M.AUDIO:
            print("  ", t)
        return 0

    todo = {"tex", "fonts", "audio", "icon", "data"}
    todo = set(x.strip() for x in args.only.split(",") if x.strip()) or todo
    if not SRC.is_dir():
        raise SystemExit("No existe extract/gdre: ejecuta antes GDRE Tools --recover (ver tools/README.md)")

    tex3ds = find_tex3ds() if ({"tex", "fonts"} & todo) else ""
    # Los datos generan neigh_tex.json, que consume el paso de texturas.
    if "data" in todo:
        build_data()
    if "tex" in todo:
        build_textures(tex3ds, args.force, max(1, args.jobs))
    if "fonts" in todo:
        build_fonts(tex3ds, args.force)
    if "audio" in todo:
        build_audio(args.force)
    if "icon" in todo:
        build_icon()
    if {"tex", "fonts"} & todo:
        if validate_t3x_tree() != 0:
            return 1
    print("\nromfs/ listo.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
