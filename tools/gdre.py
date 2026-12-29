#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
gdre.py — Utilidades para leer el proyecto Godot recuperado (extract/gdre).

Lo usan extract_data.py y build_romfs.py. No escribe nada por si solo.

- Mapa uid -> ruta (los .gd/.tres/.tscn referencian recursos por uid://).
- Lector de recursos de texto (.tres con script_class="Text").
- Lector de .tres genericos (clave = valor, ExtResource, ext_resource).
"""

from __future__ import annotations

import os
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
GDRE = ROOT / "extract" / "gdre"
RAW = ROOT / "extract" / "raw"

# --------------------------------------------------------------------------
# Mapa de UIDs
# --------------------------------------------------------------------------
UID_HEADER_RE = re.compile(r'uid="(uid://[a-z0-9]+)"')


def build_uid_map(gdre: Path = GDRE) -> dict[str, str]:
    """Recorre el proyecto recuperado y devuelve uid://... -> ruta relativa (sin res://).

    Los uid aparecen en la cabecera de .tres/.tscn/'gd_resource' y en los
    ficheros .uid (uno por script). Los .import tambien llevan uid.
    """
    umap: dict[str, str] = {}
    for dirpath, _dirs, files in os.walk(gdre):
        for name in files:
            full = os.path.join(dirpath, name)
            rel = os.path.relpath(full, gdre).replace("\\", "/")
            # Ignorar carpetas internas de Godot
            if rel.startswith("."):
                continue
            if name.endswith(".uid"):
                try:
                    uid = open(full, "r", encoding="utf-8", errors="replace").read().strip()
                except OSError:
                    continue
                if uid.startswith("uid://"):
                    umap[uid] = rel[: -len(".uid")]
            elif name.endswith(".import"):
                # Los .import (texturas, sonidos...) llevan el uid del recurso
                # original; la ruta util es la del fichero sin ".import".
                try:
                    with open(full, "r", encoding="utf-8", errors="replace") as f:
                        head = f.read(400)
                except OSError:
                    continue
                m = UID_HEADER_RE.search(head)
                if m:
                    umap[m.group(1)] = rel[: -len(".import")]
            elif name.endswith((".tres", ".tscn")):
                try:
                    with open(full, "r", encoding="utf-8", errors="replace") as f:
                        head = f.read(400)
                except OSError:
                    continue
                m = UID_HEADER_RE.search(head)
                if m:
                    umap[m.group(1)] = rel
    return umap


# --------------------------------------------------------------------------
# Lectura de cadenas de Godot (.tres)
# --------------------------------------------------------------------------
def unescape_godot(s: str) -> str:
    """Deshace los escapes de cadena de Godot (\\n, \\t, \\", \\\\, \\uXXXX)."""
    out: list[str] = []
    i = 0
    n = len(s)
    while i < n:
        c = s[i]
        if c != "\\" or i + 1 >= n:
            out.append(c)
            i += 1
            continue
        e = s[i + 1]
        if e == "n":
            out.append("\n")
            i += 2
        elif e == "t":
            out.append("\t")
            i += 2
        elif e == "r":
            i += 2  # se ignoran CR sueltos
        elif e == '"':
            out.append('"')
            i += 2
        elif e == "\\":
            out.append("\\")
            i += 2
        elif e == "u" and i + 6 <= n:
            try:
                out.append(chr(int(s[i + 2:i + 6], 16)))
            except ValueError:
                out.append(e)
            i += 6
        else:
            out.append(e)
            i += 2
    return "".join(out)


def parse_tres_strings(text: str, keys: tuple[str, ...]) -> dict[str, str]:
    """Extrae claves de tipo cadena (posiblemente multilinea) de un .tres."""
    result: dict[str, str] = {}
    for key in keys:
        # La cadena termina en la primera comilla seguida de fin de linea.
        m = re.search(r'^' + re.escape(key) + r' = "(.*?)"[ \t]*\r?$', text, re.M | re.S)
        if m:
            result[key] = unescape_godot(m.group(1))
    return result


def parse_tres_resources(text: str) -> tuple[dict[str, str], dict[str, str]]:
    """Devuelve (ext_id -> ruta, propiedades sueltas del bloque [resource]).

    Las propiedades se devuelven como texto crudo; para cadenas usar
    parse_tres_strings cuando haga falta.
    """
    ext: dict[str, str] = {}
    for m in re.finditer(r'^\[ext_resource\b([^\]]*)\]', text, re.M):
        attrs = m.group(1)
        p = re.search(r'(?<![A-Za-z_])path="([^"]+)"', attrs)
        i = re.search(r'(?<![A-Za-z_])id="([^"]+)"', attrs)
        if p and i:
            ext[i.group(1)] = p.group(1).replace("res://", "")
    props: dict[str, str] = {}
    m = re.search(r'^\[resource\]\s*$(.*)', text, re.M | re.S)
    if m:
        body = m.group(1).split("\n[", 1)[0]
        for line in body.splitlines():
            mm = re.match(r'^([A-Za-z0-9_/]+) = (.*)$', line.strip())
            if mm:
                props[mm.group(1)] = mm.group(2).strip()
    return ext, props


def read_text_resource(path: Path) -> dict[str, str]:
    """Lee un .tres de tipo Text y devuelve {'uid', 'spanish', 'english'}."""
    text = path.read_text(encoding="utf-8", errors="replace")
    out = parse_tres_strings(text, ("spanish", "english"))
    m = UID_HEADER_RE.search(text[:400])
    if m:
        out["uid"] = m.group(1)
    return out


def ext_ref(value: str) -> str:
    """De 'ExtResource("2")' devuelve '2' (o '' si no lo es)."""
    m = re.match(r'ExtResource\("([^"]+)"\)', value)
    return m.group(1) if m else ""


def tres_str(value: str) -> str:
    """De una propiedad de texto ' = "hola"' devuelve 'hola' desescapado."""
    m = re.match(r'^"(.*)"$', value.strip())
    return unescape_godot(m.group(1)) if m else value.strip()


def is_true(value: str) -> bool:
    return value.strip().lower() == "true"
