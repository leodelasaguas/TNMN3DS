#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Texturas del tutorial (pelicula del D.D.D., agente y certificado).

Las compone desde extract/gdre (tu copia del juego) en work/tutorial/ y las
convierte a romfs/gfx/. Nada de esto se sube al repositorio.
"""

from __future__ import annotations

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

SCALE = 240.0 / 1080.0          # escena 1920x1080 -> lienzo 427x240


def build(br, tex3ds: str, force: bool) -> None:
    src = br.SRC / "Assets" / "Graphics"
    other = src / "Other"
    work = br.WORK / "tutorial"
    work.mkdir(parents=True, exist_ok=True)

    def load(path: Path) -> Image.Image:
        with Image.open(path) as im:
            return im.convert("RGBA")

    def grey(im: Image.Image) -> Image.Image:
        luma = im.convert("RGB").convert("L")
        return Image.merge("RGBA", (luma, luma, luma, im.getchannel("A")))

    def emit(name: str, im: Image.Image, fmt: str = "rgba5551") -> None:
        png = work / f"{name}.png"
        old = png.read_bytes() if png.exists() else b""
        im.save(png, "PNG")
        out = br.ROMFS / "gfx" / f"{name}.t3x"
        if force or old != png.read_bytes() or not out.exists():
            br._convert_texture(name, png, im.width, im.height, "stretch",
                                fmt, tex3ds, True)

    def scaled(im: Image.Image, factor: float = SCALE) -> Image.Image:
        return im.resize((max(1, round(im.width * factor)),
                          max(1, round(im.height * factor))), Image.LANCZOS)

    def full(name: str) -> Image.Image:
        return load(other / name).resize((427, 240), Image.LANCZOS)

    # Sprites de la pelicula (gris, como Shaders/grey.gdshader).
    for name, file, factor in (
            ("film_human", "Human_video.png", SCALE),
            ("film_doppel", "Doppel_video.png", SCALE),
            ("film_building", "Building_video.png", SCALE * 0.8),
            ("film_arrow", "Arrow_video.png", SCALE),
            ("film_henry", "Henry_video.png", SCALE)):
        emit(name, scaled(grey(load(other / file)), factor))
    emit("film_blood", scaled(load(other / "Blood.png"), SCALE * 1.55))

    for name, file in (("film_ddd_es", "D_D_D_Spanish.png"),
                       ("film_ddd_en", "D_D_D_English.png")):
        canvas = Image.new("RGBA", (1920, 1080), (0, 0, 0, 0))
        logo = scaled(load(other / file), 0.8)
        canvas.alpha_composite(logo, ((1920 - logo.width) // 2 + 200 - 200,
                                      (1080 - logo.height) // 2))
        emit(name, canvas.resize((427, 240), Image.LANCZOS))

    edges = full("Filter_video.png")
    edges.alpha_composite(edges.copy())
    edges.alpha_composite(full("Darkness_video.png"))
    emit("film_edges", edges, "rgba4444")
    emit("film_grain_0", full("Noise_01_video.png"), "rgba4444")
    emit("film_grain_1", full("Noise_03_video.png"), "rgba4444")
    emit("film_crux", full("Crux_video.png"))
    emit("film_letters", full("Letters_video.png"))
    emit("film_static", full("Interference_noise.png"), "rgba4444")

    # Mesa con los papeles del destello de 0,7 s (nodo Interference).
    table = Image.new("RGBA", (1920, 1080), (90, 90, 90, 255))
    papers = src / "Papers"

    def put(path: Path, cx: float, cy: float, sx: float = 1.0,
            sy: float | None = None) -> None:
        im = load(path)
        sy = sx if sy is None else sy
        im = im.resize((round(im.width * sx), round(im.height * sy)),
                       Image.LANCZOS)
        layer = Image.new("RGBA", table.size, (0, 0, 0, 0))
        layer.paste(im, (round(cx - im.width / 2), round(cy - im.height / 2)), im)
        table.alpha_composite(layer)

    put(other / "Table.png", 964, 537)
    put(papers / "Paper.png", 711, 809)
    put(papers / "Paper.png", 505, 619)
    put(other / "DDD_Logo_Crossed_Out.png", 301, 991, 0.5)
    put(papers / "Paper_02.png", 1490, 761)
    put(papers / "DDD_logo.png", 1445, 868)
    put(papers / "Little_Paper_02.png", 1725, 961)
    put(other / "UFO_Photo.png", 1707, 947, 2.0)
    put(papers / "Border.png", 1705, 944, 0.45, 0.4)
    draw = ImageDraw.Draw(table)
    font = ImageFont.truetype(str(br.SRC / "Assets" / "Fonts" / "Slasher.ttf"), 54)
    draw.text((120, 90), "Trojan horse Project", font=font, fill=(20, 20, 20, 255))
    draw.text((1110, 130), "Evolutionary Algorithm", font=font,
              fill=(20, 20, 20, 255))
    emit("film_table", grey(table).resize((427, 240), Image.LANCZOS), "rgb565")

    # Cifras de la cuenta atras (Numbers: Oswald 650 px).
    digit_font = ImageFont.truetype(
        str(br.SRC / "Assets" / "Fonts" / "Oswald-VariableFont_wght.ttf"), 144)
    for digit in "2345":
        canvas = Image.new("RGBA", (128, 192), (0, 0, 0, 0))
        ImageDraw.Draw(canvas).text((64, 96), digit, font=digit_font,
                                    anchor="mm", fill=(0, 0, 0, 255))
        emit(f"film_digit_{digit}", canvas)

    # Disfraz del Agente Pura Vida (ddd_agent.tscn Head/Hair y Glasses), en el
    # mismo lienzo 427x240 que las capas del agente.
    head_png = br.ROOT / "work" / "campaign" / "portraits" / "nb_actor_agent_head.png"
    if not head_png.exists():
        print("  ! falta la cabeza del agente; se omite el disfraz")
        return
    agent = src / "Characters" / "DDD_Agent"
    head_src = load(agent / "DDD_Head.png")
    head_box = load(head_png).getbbox()
    src_box = head_src.getbbox()
    ax = (head_box[0] + head_box[2]) / 2 - (
        (src_box[0] + src_box[2]) / 2 - head_src.width / 2) / 6.0
    ay = (head_box[1] + head_box[3]) / 2 - (
        (src_box[1] + src_box[3]) / 2 - head_src.height / 2) / 6.0
    hair = src / "Characters" / "Neighbors"

    def layer(name: str, parts) -> None:
        canvas = Image.new("RGBA", (427, 240), (0, 0, 0, 0))
        for file, x, y, sx, sy in parts:
            im = load(hair / file)
            im = im.resize((round(im.width * sx / 6), round(im.height * sy / 6)),
                           Image.LANCZOS)
            temp = Image.new("RGBA", canvas.size, (0, 0, 0, 0))
            temp.paste(im, (round(ax + x / 6 - im.width / 2),
                            round(ay + y / 6 - im.height / 2)), im)
            canvas.alpha_composite(temp)
        emit(name, canvas)

    layer("nb_actor_agent_cool_back", [("Mia_Hair.png", 0, -78, 0.95, 0.75)])
    layer("nb_actor_agent_cool_front", [("Steven_Eyes.png", -3, -67, 1, 1),
                                        ("Mia_Top_Hair.png", 13, -194, 1, 1)])
