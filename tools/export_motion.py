"""Ojos y pupilas animados de las cabezas (pistas "Move" del original).

Cada nodo cuya posición anima un AnimationPlayer se exporta como una capa
pequeña aparte, junto con su recorrido en píxeles del lienzo del retrato.
"""
from __future__ import annotations

import re
from pathlib import Path

# Solo mueven los ojos en su variante de cartel (make_wanted_doopel): en el
# resto de variantes el script nunca llama a play("Move").
WANTED_ONLY = {"mia", "albertsky", "roman"}

_BLOCK = re.compile(r"^\[(.+?)\]\s*$(.*?)(?=^\[|\Z)", re.M | re.S)


def _attr(header: str, name: str) -> str:
    match = re.search(name + r'="([^"]*)"', header)
    return match.group(1) if match else ""


def _numbers(text: str) -> list[float]:
    return [float(v) for v in re.findall(r"-?\d+(?:\.\d+)?(?:e-?\d+)?", text)]


def scene_tracks(path: Path) -> dict[str, tuple[float, list, list]]:
    """nodo -> (duración, tiempos, posiciones) de la animación "Move"."""
    subs, players = {}, []
    for match in _BLOCK.finditer(path.read_text(encoding="utf-8")):
        header, body = match.group(1), match.group(2)
        if header.startswith("sub_resource"):
            subs[_attr(header, " id")] = (_attr(header, "type"), body)
        elif header.startswith("node") and 'type="AnimationPlayer"' in header:
            players.append((_attr(header, "parent"), body))
    out = {}
    for parent, body in players:
        lib = re.search(r'libraries/\S*\s*=\s*SubResource\("([^"]+)"\)', body)
        if not lib:
            continue
        move = re.search(r'&"Move": SubResource\("([^"]+)"\)', subs[lib.group(1)][1])
        if not move:
            continue
        anim = subs[move.group(1)][1]
        length = re.search(r"^length = ([\d.]+)", anim, re.M)
        for index, target in re.findall(
                r'^tracks/(\d+)/path = NodePath\("([^"]+):position"\)', anim, re.M):
            keys = re.search(r"^tracks/%s/keys = \{(.*?)^\}" % index, anim,
                             re.M | re.S).group(1)
            times = _numbers(re.search(r'"times": PackedFloat32Array\((.*?)\)',
                                       keys).group(1))
            raw = keys.split('"values": [', 1)[1]
            values = [tuple(_numbers(v)) for v in re.findall(r"Vector2\((.*?)\)", raw)]
            node = target if parent in ("", ".") else f"{parent}/{target}"
            out[node] = (float(length.group(1)) if length else 1.0, times, values)
    return out


def write_header(entries: list[dict], out_path: Path) -> None:
    lines = [
        "/* Generado por tools/export_campaign.py desde las pistas Move del original. */",
        "#pragma once",
        "typedef struct {",
        "    const char *head;     /* textura de cabeza a la que pertenece */",
        "    const char *tex;      /* capa que se mueve */",
        "    short x, y, w, h;     /* posicion en el lienzo del retrato */",
        "    float length;",
        "    unsigned char keys;",
        "    const float *t, *dx, *dy;",
        "} MotionLayer;",
    ]
    rows = []
    for n, e in enumerate(entries):
        for field in ("t", "dx", "dy"):
            values = ", ".join(f"{v:.3f}f" for v in e[field])
            lines.append(f"static const float g_motion_{field}{n}[] = {{ {values} }};")
        rows.append(
            f'    {{ "{e["head"]}", "{e["tex"]}", {e["x"]}, {e["y"]}, {e["w"]}, {e["h"]}, '
            f'{e["length"]:.3f}f, {len(e["t"])}, g_motion_t{n}, g_motion_dx{n}, g_motion_dy{n} }},')
    lines += ["static const MotionLayer g_motion_layers[] = {"] + rows + ["};"]
    out_path.write_text("\n".join(lines) + "\n", encoding="utf-8")
