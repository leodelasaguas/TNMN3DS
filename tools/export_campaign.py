#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
export_campaign.py — Exporta los datos de la Campaña a romfs/data/.

Genera:
    romfs/data/neigh_gfx.bin      Capas y variantes visuales de los 20 vecinos.
                                  Se extraen de Objects/Body_Parts/<Vecino>/*.tscn
                                  (nodos Sprite2D / AnimatedSprite2D) y de sus
                                  scripts .gd, que se interpretan con un pequeno
                                  subconjunto de GDScript (el que usan esos
                                  scripts: if/elif/else, match, asignaciones de
                                  propiedades, talk(), reveal(), make_doppel(),
                                  make_wanted_doopel()).
    work/campaign/neigh_tex.json  Lista {name, src} de las texturas de vecino a
                                  convertir (la usa build_romfs.py).

Formato binario: ver docs/FORMATS.md (seccion "data/neigh_gfx.bin").

Las texturas NO se copian aqui: solo se anotan nombres y parametros. El
contenido del juego vive en extract/gdre y en romfs/ (ambos ignorados por git).
"""

from __future__ import annotations

import json
import math
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gdre  # noqa: E402
import export_motion

ROOT = gdre.ROOT
GDRE = gdre.GDRE
OUT = ROOT / "romfs" / "data"
WORK = ROOT / "work" / "campaign"

# Orden de los vecinos (enum NEIGHBORS de Scenes/Campaing/game_manager.gd)
NEIGHBOR_DIRS = [
    "Roman", "Lois", "Robertsky", "Albertsky", "Angus", "Elenois", "Selenne",
    "Arnold", "Gloria", "Izaack", "Margarette", "Nacha", "Anastacha", "Mia",
    "Afton", "Francis", "Steven", "Mclooy", "Alf", "Rafttellyn",
]

# get_neighbor_idx_of_wanted_doppel() en Scenes/Campaing/game_manager.gd.
# Un indice por póster (1..32), con el enum NEIGHBORS original (0..19).
WANTED_POSTER_NEIGHBOR = [
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15,
    16, 17, 18, 19, 0, 15, 3, 4, 12, 5, 6, 9, 16, 13, 12, 19,
]

# Escala a la que se exportan texturas y coordenadas de los vecinos:
# escena 1920x1080 -> nodo Characters (escala 0.75) -> pantalla superior
# (cover 240/1080 = 0.2222): 0.75 * 0.2222 = 1/6.
CHAR_DIV = 6.0

# Lienzo de retrato 427x240: cover 400x240 de la escena 1920x1080. El origen
# del nodo raíz del vecino se sitúa en la posición que ocupa en Campaña
# (975, 350) en la escena original. Cada capa se coloca en
# anchor + origen_local / CHAR_DIV (sin el antiguo factor 0.9).
PORTRAIT_COVER_SCALE = 240.0 / 1080.0
PORTRAIT_ANCHOR_X = (400.0 - 1920.0 * PORTRAIT_COVER_SCALE) * 0.5 + \
    975.0 * PORTRAIT_COVER_SCALE
PORTRAIT_ANCHOR_Y = 350.0 * PORTRAIT_COVER_SCALE

# --------------------------------------------------------------------------
# Lector de valores y escenas de Godot (.tscn/.tres en texto)
# --------------------------------------------------------------------------
_NUM_RE = re.compile(r'-?(?:\d+\.\d*(?:[eE][+-]?\d+)?|\.\d+|\d+(?:[eE][+-]?\d+)?)')


def _skip_ws(s: str, i: int) -> int:
    while i < len(s) and s[i] in " \t\r\n":
        i += 1
    return i


def gd_parse_value(s: str, i: int = 0):
    """Lee un valor de Godot en texto (cadena, numero, array, dict, Vector2...)."""
    i = _skip_ws(s, i)
    c = s[i]
    if c == '"':
        j = i + 1
        buf = []
        while s[j] != '"':
            if s[j] == "\\":
                buf.append(s[j:j + 2])
                j += 2
            else:
                buf.append(s[j])
                j += 1
        return gdre.unescape_godot("".join(buf)), j + 1
    if c in "&^" and s[i + 1] == '"':
        return gd_parse_value(s, i + 1)
    if c == "[":
        arr = []
        j = i + 1
        while True:
            j = _skip_ws(s, j)
            if s[j] == "]":
                return arr, j + 1
            v, j = gd_parse_value(s, j)
            arr.append(v)
            j = _skip_ws(s, j)
            if s[j] == ",":
                j += 1
    if c == "{":
        d = {}
        j = i + 1
        while True:
            j = _skip_ws(s, j)
            if s[j] == "}":
                return d, j + 1
            k, j = gd_parse_value(s, j)
            j = _skip_ws(s, j)
            if s[j] != ":":
                raise ValueError(f"dict Godot: falta ':' en {s[i:i+60]!r}")
            j += 1
            v, j = gd_parse_value(s, j)
            d[k] = v
            j = _skip_ws(s, j)
            if s[j] == ",":
                j += 1
    if c == "-" or c.isdigit() or c == ".":
        m = _NUM_RE.match(s, i)
        if m and m.group(0) not in ("-", ".", "-."):
            t = m.group(0)
            if "." in t or "e" in t or "E" in t:
                return float(t), m.end()
            return int(t), m.end()
    m = re.match(r"[A-Za-z_][A-Za-z0-9_]*", s[i:])
    if m:
        name = m.group(0)
        j = i + len(name)
        if name == "true":
            return True, j
        if name == "false":
            return False, j
        if name == "null":
            return None, j
        k = _skip_ws(s, j)
        if k < len(s) and s[k] == "(":
            args = []
            k += 1
            while True:
                k = _skip_ws(s, k)
                if s[k] == ")":
                    k += 1
                    if name in ("Vector2", "Vector2i") and len(args) == 2:
                        return (float(args[0]), float(args[1])), k
                    if name in ("ExtResource", "SubResource", "Resource", "NodePath") and args:
                        return f'{name}("{args[0]}")', k
                    return ("call", name, args), k
                v, k = gd_parse_value(s, k)
                args.append(v)
                k = _skip_ws(s, k)
                if s[k] == ",":
                    k += 1
        return name, j
    raise ValueError(f"valor de Godot no reconocido: {s[i:i+60]!r}")


def _parse_props(body: str) -> dict:
    """Interpreta las lineas 'clave = valor' de un bloque .tscn (valores multilinea)."""
    props = {}
    i = 0
    n = len(body)
    while True:
        i = _skip_ws(body, i)
        if i >= n:
            break
        m = re.match(r"([A-Za-z_][A-Za-z0-9_/]*)\s*=\s*", body[i:])
        if not m:
            # linea rara: saltar hasta el siguiente salto de linea
            nl = body.find("\n", i)
            if nl < 0:
                break
            i = nl + 1
            continue
        key = m.group(1)
        i += m.end()
        try:
            val, i = gd_parse_value(body, i)
        except Exception:  # noqa: BLE001 - valor exotico: ignorar
            nl = body.find("\n", i)
            if nl < 0:
                break
            i = nl + 1
            continue
        props[key] = val
    return props


def _hdr_attrs(hdr: str) -> dict:
    """Atributos de cabecera [node name="X" type="Y" parent="Z"]."""
    out = {}
    for m in re.finditer(r'([A-Za-z_]+)=("(?:[^"\\]|\\.)*"|\[[^\]]*\]|[^\s\]]+)', hdr):
        k, v = m.group(1), m.group(2)
        if v.startswith('"') and v.endswith('"'):
            out[k] = gdre.unescape_godot(v[1:-1])
        else:
            out[k] = v
    return out


def parse_tscn(path: Path) -> dict:
    """Devuelve {ext, subs, nodes} de un .tscn en texto."""
    text = path.read_text(encoding="utf-8", errors="replace")
    blocks = re.split(r"(?m)^(?=\[)", text)
    ext, subs, nodes = {}, {}, []
    for blk in blocks:
        if not blk.startswith("["):
            continue
        nl = blk.find("\n")
        hdr = blk[1:nl] if nl >= 0 else blk[1:].rstrip("]")
        body = blk[nl + 1:] if nl >= 0 else ""
        kind = hdr.split()[0] if hdr.split() else ""
        attrs = _hdr_attrs(hdr)
        if kind == "ext_resource":
            ext[attrs.get("id", "")] = {
                "path": attrs.get("path", "").replace("res://", ""),
                "type": attrs.get("type", ""),
            }
        elif kind == "sub_resource":
            subs[attrs.get("id", "")] = {"type": attrs.get("type", ""), "props": _parse_props(body)}
        elif kind == "node":
            parent = attrs.get("parent")
            if parent is None or parent == ".":
                npath = attrs.get("name", "")
            else:
                npath = parent.rstrip("/") + "/" + attrs.get("name", "")
            nodes.append({
                "name": attrs.get("name", ""),
                "type": attrs.get("type", ""),
                "parent": parent,
                "path": npath,
                "props": _parse_props(body),
            })
    return {"ext": ext, "subs": subs, "nodes": nodes}


# --------------------------------------------------------------------------
# Matrices 2D (para transformar capas de padres a hijas)
# --------------------------------------------------------------------------
_ID = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)  # m00 m01 m10 m11 tx ty


def mat_mul(a, b):
    return (
        a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3],
        a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3],
        a[0] * b[4] + a[1] * b[5] + a[4], a[2] * b[4] + a[3] * b[5] + a[5],
    )


def trs_matrix(px: float, py: float, rot: float, sx: float, sy: float):
    c, s = math.cos(rot), math.sin(rot)
    return (c * sx, -s * sy, s * sx, c * sy, px, py)


# --------------------------------------------------------------------------
# Piezas del vecino (cabeza o cuerpo): escena + script
# --------------------------------------------------------------------------
class Part:
    def __init__(self, kind: str, tscn_path: Path, offset):
        self.kind = kind  # "head" / "body"
        self.scene = parse_tscn(tscn_path)
        self.offset = offset  # desplazamiento del cuerpo dentro del vecino
        nodes = self.scene["nodes"]
        self.nodes = nodes
        by_path = {}
        for idx, nd in enumerate(nodes):
            nd["idx"] = idx
            by_path[nd["path"]] = idx
        self.by_path = by_path
        # Padre de cada nodo (indice; -1 para la raiz)
        self.parent = [-1] * len(nodes)
        for idx, nd in enumerate(nodes):
            par = nd["parent"]
            if par in (None, "."):
                self.parent[idx] = -1
            else:
                self.parent[idx] = by_path.get(par.rstrip("/"), -1)
        # Script asociado al nodo raiz
        self.script_path = None
        self.vars_map = {}
        self.member_init = {}
        self.consts = {}
        self.funcs = {}
        self.anims = {}  # node idx -> {"default": nombre, "list": [{name,fps,loop,frames:[tex_path]}]}
        self._build_scene_info()
        script_rel = nodes[0]["props"].get("script") if nodes else None
        if isinstance(script_rel, str):
            m = re.match(r'ExtResource\("([^"]+)"\)', script_rel)
            if m:
                sp = self.scene["ext"].get(m.group(1), {}).get("path", "")
                if sp:
                    self.script_path = GDRE / sp
                    self._parse_script(self.script_path)

    def _tex_path(self, val):
        """De un valor texture = ExtResource("2") devuelve la ruta relativa del PNG."""
        if not isinstance(val, str):
            return None
        m = re.match(r'ExtResource\("([^"]+)"\)', val)
        if not m:
            return None
        info = self.scene["ext"].get(m.group(1))
        if not info:
            return None
        p = info["path"]
        if p.endswith(".png"):
            return p
        return None

    def effective_z(self, idx: int) -> int:
        """z_index efectivo de Godot: suma relativa de padres salvo z_as_relative=false."""
        total = 0
        while idx >= 0:
            props = self.nodes[idx]["props"]
            raw = props.get("z_index", 0)
            try:
                total += int(raw)
            except (TypeError, ValueError):
                pass
            rel = props.get("z_as_relative", True)
            if rel is False or (isinstance(rel, str) and rel.lower() == "false"):
                break
            idx = self.parent[idx]
        return total

    def _build_scene_info(self):
        for idx, nd in enumerate(self.nodes):
            props = nd["props"]
            t = nd["type"]
            if t == "Sprite2D":
                tex = self._tex_path(props.get("texture"))
                nd["_tex"] = tex
            elif t == "AnimatedSprite2D":
                sf = props.get("sprite_frames", "")
                m = re.match(r'SubResource\("([^"]+)"\)', sf) if isinstance(sf, str) else None
                anims = []
                default = "default"
                if m:
                    sub = self.scene["subs"].get(m.group(1), {}).get("props", {})
                    for a in sub.get("animations", []) or []:
                        frames = []
                        for fr in a.get("frames", []) or []:
                            tp = fr.get("texture", "") if isinstance(fr, dict) else ""
                            frames.append(self._tex_path(tp))
                        anims.append({
                            "name": a.get("name", "default"),
                            "fps": float(a.get("speed", 5.0)),
                            "loop": bool(a.get("loop", 1)),
                            "frames": frames,
                        })
                an = props.get("animation")
                if isinstance(an, str) and an:
                    default = an
                nd["_tex"] = None
                self.anims[idx] = {"default": default, "list": anims}

    def _parse_script(self, path: Path):
        src = path.read_text(encoding="utf-8", errors="replace")
        lines = src.splitlines()
        i = 0
        while i < len(lines):
            raw = lines[i]
            s = raw.strip()
            if not s or s.startswith("#"):
                i += 1
                continue
            m = re.match(r"^@onready\s+var\s+(\w+)\s*(?::\s*(\w+))?\s*=\s*\$(.+?)\s*$", s)
            if m:
                np = re.sub(r"\s*/\s*", "/", m.group(3).strip())
                self.vars_map[m.group(1)] = np
                i += 1
                continue
            m = re.match(r"^var\s+(\w+)\s*(?::\s*[\w\[\]]+)?\s*(?:=\s*(.+))?$", s)
            if m and not raw.startswith((" ", "\t")):
                self.member_init[m.group(1)] = m.group(2)
                i += 1
                continue
            m = re.match(r"^const\s+(\w+)\s*(?::\s*[\w\[\]]+)?\s*=\s*(.+)$", s)
            if m:
                self.consts[m.group(1)] = m.group(2)
                i += 1
                continue
            m = re.match(r"^func\s+(\w+)\s*\(([^)]*)\)\s*(?:->\s*[\w\[\]]+\s*)?:\s*$", s)
            if m:
                name = m.group(1)
                params = []
                for p in m.group(2).split(","):
                    p = p.strip()
                    if not p:
                        continue
                    pname = p.split(":")[0].split("=")[0].strip()
                    dflt = p.split("=", 1)[1].strip() if "=" in p else None
                    params.append((pname, dflt))
                i += 1
                body = []
                while i < len(lines):
                    r2 = lines[i]
                    if r2.strip() == "":
                        i += 1
                        continue
                    if not r2[:1].isspace():
                        break
                    body.append((_indent(r2), _strip_comment(r2).rstrip()))
                    i += 1
                stmts, _ = _parse_block(body, 0, _min_indent(body))
                self.funcs[name] = (params, stmts)
                continue
            i += 1


def _indent(line: str) -> int:
    n = 0
    for ch in line:
        if ch == "\t":
            n += 4
        elif ch == " ":
            n += 1
        else:
            break
    return n


def _strip_comment(line: str) -> str:
    """Quita comentarios '#' fuera de cadenas."""
    in_str = False
    i = 0
    while i < len(line):
        c = line[i]
        if c == '"' and (i == 0 or line[i - 1] != "\\"):
            in_str = not in_str
        elif c == "#" and not in_str:
            return line[:i]
        i += 1
    return line


def _min_indent(body):
    m = None
    for ind, text in body:
        if not text.strip():
            continue
        if m is None or ind < m:
            m = ind
    return m if m is not None else 0


# --------------------------------------------------------------------------
# Parser de sentencias GDScript (subconjunto)
# --------------------------------------------------------------------------
def _parse_block(lines, i, indent):
    """Devuelve (lista_sentencias, siguiente_indice) para las lineas con esa sangria."""
    stmts = []
    while i < len(lines):
        ind, text = lines[i]
        s = text.strip()
        if not s:
            i += 1
            continue
        if ind < indent:
            break
        if ind > indent:
            # linea con mas sangria de la esperada: ignorar
            i += 1
            continue
        if s.startswith("if ") and s.endswith(":"):
            branches = []
            cond = s[3:-1].strip()
            i += 1
            body, i = _parse_block(lines, i, _next_indent(lines, i, indent))
            branches.append((cond, body))
            else_body = []
            while i < len(lines):
                ind2, t2 = lines[i]
                s2 = t2.strip()
                if not s2:
                    i += 1
                    continue
                if ind2 != indent:
                    break
                if s2.startswith("elif ") and s2.endswith(":"):
                    c2 = s2[5:-1].strip()
                    i += 1
                    b2, i = _parse_block(lines, i, _next_indent(lines, i, indent))
                    branches.append((c2, b2))
                elif s2 == "else:":
                    i += 1
                    else_body, i = _parse_block(lines, i, _next_indent(lines, i, indent))
                    break
                else:
                    break
            stmts.append(("if", branches, else_body))
            continue
        if s.startswith("match ") and s.endswith(":"):
            expr = s[6:-1].strip()
            i += 1
            case_indent = _next_indent(lines, i, indent)
            cases = []
            while i < len(lines):
                ind2, t2 = lines[i]
                s2 = t2.strip()
                if not s2:
                    i += 1
                    continue
                if ind2 < case_indent:
                    break
                if ind2 > case_indent:
                    i += 1
                    continue
                if not s2.endswith(":"):
                    i += 1
                    continue
                pat = s2[:-1].strip()
                i += 1
                body, i = _parse_block(lines, i, _next_indent(lines, i, case_indent))
                cases.append((pat, body))
            stmts.append(("match", expr, cases))
            continue
        if s in ("pass", "break", "continue"):
            i += 1
            continue
        if s.startswith("return"):
            expr = s[6:].strip() or None
            stmts.append(("return", expr))
            i += 1
            continue
        if s.startswith("var "):
            m = re.match(r"^var\s+(\w+)\s*(?::\s*[\w\[\]]+)?\s*(?:=\s*(.+))?$", s)
            if m:
                stmts.append(("var", m.group(1), m.group(2)))
            i += 1
            continue
        # asignacion?
        m = re.match(r"^(.+?)\s*(\+=|-=|\*=|/=|=)\s*(.+)$", s)
        if m and not re.match(r"^(if|elif|while|for|return|match)\b", s):
            # evitar confundir comparaciones '==' (el regex ya las separa)
            stmts.append(("assign", m.group(1).strip(), m.group(2), m.group(3).strip()))
            i += 1
            continue
        stmts.append(("expr", s))
        i += 1
    return stmts, i


def _next_indent(lines, i, parent_indent):
    while i < len(lines):
        ind, text = lines[i]
        if text.strip():
            return ind if ind > parent_indent else parent_indent + 1
        i += 1
    return parent_indent + 1


# --------------------------------------------------------------------------
# Expresiones GDScript
# --------------------------------------------------------------------------
_TOK_RE = re.compile(r"""
    (?P<ws>[ \t]+)
  | (?P<num>\d+\.\d*|\.\d+|\d+)
  | (?P<str>"(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*')
  | (?P<id>[A-Za-z_][A-Za-z0-9_]*)
  | (?P<op>==|!=|<=|>=|\+=|-=|\*=|/=|[+\-*/%<>()\[\].,=:])
""", re.X)


def tokenize(s: str):
    toks = []
    i = 0
    while i < len(s):
        m = _TOK_RE.match(s, i)
        if not m:
            raise ValueError(f"token GDScript desconocido en {s[i:i+30]!r}")
        i = m.end()
        kind = m.lastgroup
        if kind == "ws":
            continue
        toks.append((kind, m.group(0)))
    toks.append(("eof", ""))
    return toks


class ExprParser:
    def __init__(self, s: str):
        self.toks = tokenize(s)
        self.i = 0

    def peek(self):
        return self.toks[self.i]

    def take(self):
        t = self.toks[self.i]
        self.i += 1
        return t

    def expect(self, val):
        t = self.take()
        if t[1] != val:
            raise ValueError(f"se esperaba {val!r} y llego {t[1]!r}")
        return t

    def parse(self):
        e = self.expr(0)
        if self.peek()[0] != "eof":
            raise ValueError(f"sobra {self.peek()[1]!r} en expresion")
        return e

    def expr(self, min_prec):
        left = self.unary()
        while True:
            t = self.peek()
            if t[0] == "op" and t[1] in ("+", "-", "*", "/", "%", "==", "!=", "<", ">", "<=", ">="):
                op = t[1]
            elif t[0] == "id" and t[1] in ("and", "or", "in"):
                op = t[1]
            else:
                break
            prec = {"or": 1, "and": 2, "in": 3, "==": 3, "!=": 3, "<": 3, ">": 3, "<=": 3, ">=": 3,
                    "+": 4, "-": 4, "*": 5, "/": 5, "%": 5}[op]
            if prec < min_prec:
                break
            self.take()
            right = self.expr(prec + 1)
            left = ("bin", op, left, right)
        return left

    def unary(self):
        t = self.peek()
        if (t[0] == "op" and t[1] == "-") or (t[0] == "id" and t[1] == "not"):
            self.take()
            return ("un", t[1], self.unary())
        return self.postfix()

    def postfix(self):
        node = self.primary()
        while True:
            t = self.peek()
            if t[0] == "op" and t[1] == ".":
                self.take()
                name = self.take()[1]
                if self.peek()[1] == "(":
                    self.take()
                    args = []
                    while self.peek()[1] != ")":
                        args.append(self.expr(0))
                        if self.peek()[1] == ",":
                            self.take()
                    self.expect(")")
                    node = ("call", ("attr", node, name), args)
                else:
                    node = ("attr", node, name)
            elif t[0] == "op" and t[1] == "(":
                self.take()
                args = []
                while self.peek()[1] != ")":
                    args.append(self.expr(0))
                    if self.peek()[1] == ",":
                        self.take()
                self.expect(")")
                node = ("call", node, args)
            elif t[0] == "op" and t[1] == "[":
                self.take()
                idx = self.expr(0)
                self.expect("]")
                node = ("index", node, idx)
            else:
                break
        return node

    def primary(self):
        t = self.take()
        if t[0] == "num":
            return ("num", float(t[1]) if "." in t[1] else int(t[1]))
        if t[0] == "str":
            return ("str", gdre.unescape_godot(t[1][1:-1]))
        if t[0] == "id":
            if t[1] == "true":
                return ("const", True)
            if t[1] == "false":
                return ("const", False)
            if t[1] == "null":
                return ("const", None)
            return ("id", t[1])
        if t[0] == "op" and t[1] == "(":
            e = self.expr(0)
            self.expect(")")
            return e
        raise ValueError(f"token inesperado {t[1]!r}")


def parse_expr(s: str):
    return ExprParser(s).parse()


# --------------------------------------------------------------------------
# Valores especiales del interprete
# --------------------------------------------------------------------------
class Vec2:
    __slots__ = ("x", "y")

    def __init__(self, x=0.0, y=0.0):
        self.x = float(x)
        self.y = float(y)

    def __add__(self, o):
        if isinstance(o, Vec2):
            return Vec2(self.x + o.x, self.y + o.y)
        return NotImplemented

    def __sub__(self, o):
        if isinstance(o, Vec2):
            return Vec2(self.x - o.x, self.y - o.y)
        return NotImplemented

    def __mul__(self, o):
        if isinstance(o, Vec2):
            return Vec2(self.x * o.x, self.y * o.y)
        if isinstance(o, (int, float)):
            return Vec2(self.x * o, self.y * o)
        return NotImplemented

    __rmul__ = __mul__

    def __truediv__(self, o):
        if isinstance(o, (int, float)):
            return Vec2(self.x / o, self.y / o)
        return NotImplemented

    def __neg__(self):
        return Vec2(-self.x, -self.y)


class TextRef:
    __slots__ = ("name",)

    def __init__(self, name):
        self.name = name

    def __repr__(self):
        return f"TextRef({self.name})"


class TexRef:
    __slots__ = ("path",)

    def __init__(self, path):
        self.path = path


class SpriteRef:
    __slots__ = ("part", "idx", "node_path")

    def __init__(self, part, idx, node_path):
        self.part = part
        self.idx = idx
        self.node_path = node_path


class VecField:
    """Referencia a .position o .scale de un nodo (permite leer y escribir .x/.y)."""
    __slots__ = ("st", "field")

    def __init__(self, st, field):
        self.st = st
        self.field = field

    def get(self):
        if self.field == "position":
            return Vec2(self.st.px, self.st.py)
        return Vec2(self.st.sx, self.st.sy)

    def set(self, v):
        vx, vy = v.x, v.y
        if self.field == "position":
            self.st.px, self.st.py = vx, vy
        else:
            self.st.sx, self.st.sy = vx, vy


class NeighborRef:
    pass


class ParentRef:
    __slots__ = ("level",)

    def __init__(self, level):
        self.level = level


class StubObj:
    """Settings / Localization u otros objetos que no afectan al dibujo."""
    __slots__ = ("name",)

    def __init__(self, name):
        self.name = name


class NeedChoice(Exception):
    def __init__(self, idx, a, b):
        self.idx, self.a, self.b = idx, a, b


class SState:
    __slots__ = ("vis", "px", "py", "rot", "sx", "sy", "fh", "fv")

    def __init__(self, vis=True, px=0.0, py=0.0, rot=0.0, sx=1.0, sy=1.0, fh=False, fv=False):
        self.vis, self.px, self.py, self.rot = vis, px, py, rot
        self.sx, self.sy, self.fh, self.fv = sx, sy, fh, fv

    def copy(self):
        return SState(self.vis, self.px, self.py, self.rot, self.sx, self.sy, self.fh, self.fv)


# --------------------------------------------------------------------------
# Modelo visual de un vecino (cabeza + cuerpo)
# --------------------------------------------------------------------------
class VisModel:
    def __init__(self, idx: int, name: str):
        self.idx = idx
        self.name = name
        base = GDRE / "Objects" / "Body_Parts" / name
        self.head = Part("head", base / f"{name.lower()}_head.tscn", (0.0, 0.0))
        self.body = Part("body", base / f"{name.lower()}_body.tscn", (0.0, 525.0))
        self.parts = [self.body, self.head]  # orden de dibujo: cuerpo y luego cabeza
        self.tex_names = {}   # ruta png -> nombre corto (nb_...)
        self.tex_index = {}   # ruta png -> indice global
        self.tex_list = []    # [(nombre, ruta)]
        self._init_states()
        self._assign_textures()

    def _init_states(self):
        self.init = []
        for part in self.parts:
            sts = []
            for nd in part.nodes:
                p = nd["props"]
                pos = p.get("position", (0.0, 0.0))
                sc = p.get("scale", (1.0, 1.0))
                if isinstance(pos, str):
                    pos = (0.0, 0.0)
                if isinstance(sc, str):
                    sc = (1.0, 1.0)
                rot = p.get("rotation", 0.0)
                sts.append(SState(
                    vis=bool(p.get("visible", True)),
                    px=float(pos[0]), py=float(pos[1]), rot=float(rot) if isinstance(rot, (int, float)) else 0.0,
                    sx=float(sc[0]), sy=float(sc[1]),
                    fh=bool(p.get("flip_h", False)), fv=bool(p.get("flip_v", False)),
                ))
            self.init.append(sts)

    def _add_tex(self, path):
        if path is None or path in self.tex_index:
            return
        stem = Path(path).stem
        base = "nb_" + re.sub(r"[^a-z0-9]+", "_", stem.lower()).strip("_")
        nm = base
        k = 2
        while nm in self.tex_names.values():
            nm = f"{base}_{k}"
            k += 1
        self.tex_index[path] = len(self.tex_list)
        self.tex_names[path] = nm
        self.tex_list.append((nm, path))

    def _assign_textures(self):
        for part in self.parts:
            for idx, nd in enumerate(part.nodes):
                if nd["type"] == "Sprite2D":
                    self._add_tex(nd.get("_tex"))
                elif nd["type"] == "AnimatedSprite2D":
                    for an in part.anims.get(idx, {}).get("list", []):
                        for fr in an["frames"]:
                            self._add_tex(fr)

    # ---- utilidades de estado ----
    def node_idx(self, part_i: int, var_name: str):
        part = self.parts[part_i]
        np = part.vars_map.get(var_name)
        if np is None:
            return None
        return part.by_path.get(np)

    def eff_visible(self, states, part_i, idx):
        part = self.parts[part_i]
        while idx >= 0:
            if not states[part_i][idx].vis:
                return False
            idx = part.parent[idx]
        return True

    def world_matrix(self, states, part_i, idx, cache):
        if idx in cache:
            return cache[idx]
        part = self.parts[part_i]
        st = states[part_i][idx]
        local = trs_matrix(st.px, st.py, st.rot, st.sx, st.sy)
        par = part.parent[idx]
        if par < 0:
            world = local
            if part_i == 0:  # cuerpo: desplazamiento del nodo Body en neighbor.tscn
                world = mat_mul(trs_matrix(part.offset[0], part.offset[1], 0.0, 1.0, 1.0), local)
        else:
            world = mat_mul(self.world_matrix(states, part_i, par, cache), local)
        cache[idx] = world
        return world

    def compute_layers(self, states):
        """Devuelve la lista plana de capas dibujables con su estado final."""
        layers = []
        slot_of = {}  # (part_i, node_idx) -> slot global
        n_slots = 0
        for pi, part in enumerate(self.parts):
            for idx, nd in enumerate(part.nodes):
                if nd["type"] == "AnimatedSprite2D":
                    slot_of[(pi, idx)] = n_slots
                    n_slots += 1
        for pi, part in enumerate(self.parts):
            cache = {}
            for idx, nd in enumerate(part.nodes):
                t = nd["type"]
                if t not in ("Sprite2D", "AnimatedSprite2D"):
                    continue
                if t == "Sprite2D" and not nd.get("_tex"):
                    continue
                if t == "AnimatedSprite2D" and idx not in part.anims:
                    continue
                m = self.world_matrix(states, pi, idx, cache)
                rot = math.atan2(m[2], m[0])
                sx = math.hypot(m[0], m[2])
                sy = math.hypot(m[1], m[3])
                st = states[pi][idx]
                lay = {
                    "x": m[4] / CHAR_DIV,
                    "y": m[5] / CHAR_DIV,
                    "rot": rot,
                    "sx": sx,
                    "sy": sy,
                    "visible": self.eff_visible(states, pi, idx),
                    "fh": st.fh,
                    "fv": st.fv,
                    "tex_src": nd.get("_tex") if t == "Sprite2D" else None,
                    "slot": slot_of.get((pi, idx)) if t == "AnimatedSprite2D" else None,
                    "key": (pi, idx),
                    "z": part.effective_z(idx),
                }
                layers.append(lay)
        return layers, n_slots, slot_of


def layers_equal(a, b):
    if a["visible"] != b["visible"] or a["fh"] != b["fh"] or a["fv"] != b["fv"]:
        return False
    if a["slot"] != b["slot"] or a["tex_src"] != b["tex_src"]:
        return False
    for k in ("x", "y", "rot", "sx", "sy"):
        d = a[k] - b[k]
        if d < 0:
            d = -d
        if d > 1e-4:
            return False
    return True


# --------------------------------------------------------------------------
# Interprete GDScript (subconjunto usado por los Body_Parts)
# --------------------------------------------------------------------------
class Interp:
    def __init__(self, model: VisModel, choices=None):
        self.m = model
        self.states = [[s.copy() for s in part] for part in model.init]
        self.choices = choices  # None = eleccion determinista (minimo)
        self.rand_i = 0
        self.nflags = {"special": False, "answer": None, "monster": False, "mute": False,
                       "peach": False, "hoon": False, "lev": False}
        self.talk_plays = {}  # (part_i, node_idx, timeslot) -> nombre anim
        self.anim_set = {}    # (part_i, node_idx) -> nombre anim
        self.timeslot = None
        self.ctx = 1          # parte del script en ejecucion (1 = cabeza, 0 = cuerpo)
        self.locals = []
        self.members = {}     # (part_i, nombre) -> valor
        self.depth = 0
        for pi, part in enumerate(model.parts):
            for nm, expr in part.member_init.items():
                if expr:
                    try:
                        self.members[(pi, nm)] = self.eval(parse_expr(expr))
                    except Exception:  # noqa: BLE001
                        pass

    # ---- ejecucion ----
    def call(self, part_i, fname, args=None):
        part = self.m.parts[part_i]
        if fname not in part.funcs:
            return None
        params, stmts = part.funcs[fname]
        if self.depth > 24:
            return None
        self.depth += 1
        old_ctx, old_locals = self.ctx, self.locals
        self.ctx = part_i
        frame = {}
        args = list(args or [])
        for k, (pname, dflt) in enumerate(params):
            if k < len(args):
                frame[pname] = args[k]
            elif dflt is not None:
                frame[pname] = self.eval(parse_expr(dflt))
            else:
                frame[pname] = None
        self.locals = [frame]
        try:
            self.exec_block(stmts)
        finally:
            self.locals = old_locals
            self.ctx = old_ctx
            self.depth -= 1
        return None

    def exec_block(self, stmts):
        for st in stmts:
            k = st[0]
            if k == "if":
                done = False
                for cond, body in st[1]:
                    if self.truthy(self.eval(parse_expr(cond))):
                        self.exec_block(body)
                        done = True
                        break
                if not done and st[2]:
                    self.exec_block(st[2])
            elif k == "match":
                val = self.eval(parse_expr(st[1]))
                matched = False
                for pat, body in st[2]:
                    if self._pat_matches(pat, val):
                        self.exec_block(body)
                        matched = True
                        break
                _ = matched
            elif k == "assign":
                self.exec_assign(st[1], st[2], st[3])
            elif k == "var":
                val = self.eval(parse_expr(st[2])) if st[2] else None
                self.locals[-1][st[1]] = val
            elif k == "expr":
                self.eval(parse_expr(st[1]))
            elif k == "return":
                if st[1]:
                    self.eval(parse_expr(st[1]))
                return

    def _pat_matches(self, pat, val):
        for p in pat.split(","):
            p = p.strip()
            if p == "_":
                return True
            try:
                pv = self.eval(parse_expr(p))
            except Exception:  # noqa: BLE001
                continue
            if pv == val and isinstance(pv, (int, float, str)) and not isinstance(val, bool):
                return True
            if pv is val:
                return True
        return False

    def truthy(self, v):
        if isinstance(v, (StubObj, ParentRef, NeighborRef, SpriteRef, TextRef)):
            return True
        return bool(v)

    # ---- acceso a nombres ----
    def lookup_var(self, name):
        """Devuelve ('local'|'member'|'sprite'|'const', valor)."""
        for frame in reversed(self.locals):
            if name in frame:
                return "local", frame[name]
        if (self.ctx, name) in self.members:
            return "member", self.members[(self.ctx, name)]
        part = self.m.parts[self.ctx]
        if name in part.vars_map:
            idx = part.by_path.get(part.vars_map[name])
            if idx is not None:
                return "sprite", SpriteRef(self.ctx, idx, part.vars_map[name])
        if name in part.consts:
            try:
                return "const", self.eval(parse_expr(part.consts[name]))
            except Exception:  # noqa: BLE001
                return "const", None
        if name in ("Settings", "Localization", "Input", "Global", "Record"):
            return "stub", StubObj(name)
        return None, None

    def eval(self, node):
        k = node[0]
        if k in ("num", "str", "const"):
            return node[1]
        if k == "id":
            name = node[1]
            kind, val = self.lookup_var(name)
            if kind:
                return val
            if name == "Vector2":
                return ("func", "Vector2")
            return None
        if k == "attr":
            obj = self.eval(node[1])
            return self.get_attr(obj, node[2])
        if k == "un":
            v = self.eval(node[2])
            if node[1] == "not":
                return not self.truthy(v)
            if node[1] == "-":
                if isinstance(v, Vec2):
                    return -v
                return -v
            return None
        if k == "bin":
            op = node[1]
            if op == "and":
                return self.truthy(self.eval(node[2])) and self.truthy(self.eval(node[3]))
            if op == "or":
                return self.truthy(self.eval(node[2])) or self.truthy(self.eval(node[3]))
            a = self.eval(node[2])
            b = self.eval(node[3])
            return self.binop(op, a, b)
        if k == "call":
            return self.eval_call(node)
        if k == "index":
            return None
        return None

    def binop(self, op, a, b):
        try:
            if op == "==":
                return a == b
            if op == "!=":
                return a != b
            if op == "in":
                return a in b
            if op == "<":
                return a < b
            if op == ">":
                return a > b
            if op == "<=":
                return a <= b
            if op == ">=":
                return a >= b
            if op == "+":
                if isinstance(a, Vec2) or isinstance(b, Vec2):
                    return a + b
                if isinstance(a, str) or isinstance(b, str):
                    return str(a) + str(b)
                return a + b
            if op == "-":
                return a - b
            if op == "*":
                return a * b
            if op == "/":
                return a / b
            if op == "%":
                return a % b
        except Exception:  # noqa: BLE001
            return None
        return None

    def get_attr(self, obj, name):
        if isinstance(obj, tuple) and len(obj) == 2 and obj[0] == "func":
            if obj[1] == "Vector2" and name == "ONE":
                return Vec2(1, 1)
            if obj[1] == "Vector2" and name == "ZERO":
                return Vec2(0, 0)
            return None
        if isinstance(obj, StubObj):
            if obj.name == "Settings":
                if name == "hide_tripo":
                    return False
                if name == "text_for_colors":
                    return False
                if name == "language":
                    return "EN"
                return None
            if obj.name == "Localization":
                if name == "LANGUAGE":
                    return StubObj("LANGUAGE")
                return TextRef("?")
            if obj.name == "LANGUAGE":
                return name
            return None
        if isinstance(obj, SpriteRef):
            st = self.states[obj.part][obj.idx]
            nd = self.m.parts[obj.part].nodes[obj.idx]
            if name == "visible":
                return st.vis
            if name in ("position", "scale"):
                return VecField(st, name)
            if name == "rotation":
                return st.rot
            if name == "flip_h":
                return st.fh
            if name == "flip_v":
                return st.fv
            if name in ("texture", "sprite_frames", "animation", "frame", "playing", "speed_scale", "self_modulate", "modulate"):
                return None
            _ = nd
            return None
        if isinstance(obj, VecField):
            v = obj.get()
            return v.x if name == "x" else v.y if name == "y" else None
        if isinstance(obj, Vec2):
            return obj.x if name == "x" else obj.y if name == "y" else None
        if isinstance(obj, NeighborRef):
            if name == "is_special_appearance_answer":
                return self.nflags["special"]
            if name == "appearance_answer":
                return self.nflags["answer"]
            if name == "is_monster_voice":
                return self.nflags["monster"]
            if name == "is_mute_doppel":
                return self.nflags["mute"]
            if name == "is_peach":
                return self.nflags["peach"]
            if name == "is_hoon":
                return self.nflags["hoon"]
            return None
        return None

    def eval_call(self, node):
        fn = node[1]
        args = [self.eval(a) for a in node[2]]
        if fn[0] == "id":
            name = fn[1]
            return self.call_builtin(name, args, None)
        if fn[0] == "attr":
            obj = self.eval(fn[1])
            return self.call_method(obj, fn[2], args)
        return None

    def call_builtin(self, name, args, _):
        if name == "randi_range":
            a, b = int(args[0]), int(args[1])
            if a > b:
                a, b = b, a
            if self.choices is None:
                return a
            if self.rand_i < len(self.choices):
                v = self.choices[self.rand_i]
                self.rand_i += 1
                return v
            raise NeedChoice(self.rand_i, a, b)
        if name in ("randf_range", "randf"):
            return 0.0
        if name in ("randomize", "print", "str", "int") and name in ("randomize", "print"):
            return None
        if name == "str":
            return str(args[0]) if args else ""
        if name == "int":
            return int(args[0]) if args else 0
        if name == "float":
            return float(args[0]) if args else 0.0
        if name == "abs":
            return abs(args[0])
        if name == "Vector2":
            if len(args) == 2:
                return Vec2(args[0], args[1])
            return Vec2(0, 0)
        if name in ("load", "preload"):
            return self.resolve_resource(args[0] if args else "")
        if name == "get_parent":
            return ParentRef(1)
        if name in self.m.parts[self.ctx].funcs:
            self.call(self.ctx, name, args)
            return None
        # cualquier otra funcion propia (p.ej. del script base): ignorar
        return None

    def resolve_resource(self, s):
        if not isinstance(s, str):
            return None
        path = None
        if s.startswith("uid://"):
            path = self.m.uid_map.get(s)
            if not path:
                return None
        elif s.startswith("res://"):
            path = s[6:]
        if not path:
            return None
        if path.endswith(".tres"):
            if "/Texts/" in path or "/Text/" in path:
                return TextRef(Path(path).stem)
            return None
        if path.endswith(".import"):
            path = path[:-len(".import")]
        if path.endswith(".png"):
            return TexRef(path)
        return None

    def call_method(self, obj, method, args):
        if isinstance(obj, ParentRef):
            # self (nodo cabeza/cuerpo) -> get_parent() = Head/Body -> get_parent() = Neighbor
            if method == "get_parent":
                return NeighborRef() if obj.level == 1 else ParentRef(obj.level + 1)
            return None
        if isinstance(obj, NeighborRef):
            return self.call_neighbor(obj, method, args)
        if isinstance(obj, SpriteRef):
            st = self.states[obj.part][obj.idx]
            if method == "play":
                aname = args[0] if args and isinstance(args[0], str) else None
                part = self.m.parts[obj.part]
                is_anim_sprite = part.nodes[obj.idx]["type"] == "AnimatedSprite2D"
                if aname is not None and is_anim_sprite:
                    key = (obj.part, obj.idx)
                    if self.timeslot is not None:
                        self.talk_plays[(key[0], key[1], self.timeslot)] = aname
                    else:
                        self.anim_set[key] = aname
                return None
            if method == "hide":
                st.vis = False
                return None
            if method == "show":
                st.vis = True
                return None
            if method == "stop":
                return None
            return None
        if isinstance(obj, StubObj):
            return None
        return None

    def call_neighbor(self, obj, method, args):
        if method == "make_appearance_body_doppel":
            # make_doppel() del cuerpo (script sin argumentos)
            self.call(0, "make_doppel", [])
            return None
        if method == "make_levitates":
            if args:
                self.nflags["lev"] = bool(args[0])
            return None
        if method == "chose_voice" or method == "play_voice":
            return None
        return None

    def exec_assign(self, target: str, op: str, rhs: str):
        val = self.eval(parse_expr(rhs))
        try:
            tgt = parse_expr(target)
        except Exception:  # noqa: BLE001
            return

        def apply(cur):
            if op == "=":
                return val
            if op == "+=":
                return self.binop("+", cur, val)
            if op == "-=":
                return self.binop("-", cur, val)
            if op == "*=":
                return self.binop("*", cur, val)
            if op == "/=":
                return self.binop("/", cur, val)
            return cur

        def set_member_of(obj, prop, value=None, is_component=False):
            if isinstance(obj, NeighborRef):
                if prop == "is_special_appearance_answer":
                    self.nflags["special"] = self.truthy(value)
                elif prop == "appearance_answer":
                    self.nflags["answer"] = value
                elif prop == "is_monster_voice":
                    self.nflags["monster"] = self.truthy(value)
                elif prop == "is_mute_doppel":
                    self.nflags["mute"] = self.truthy(value)
                elif prop == "is_peach":
                    self.nflags["peach"] = self.truthy(value)
                elif prop == "is_hoon":
                    self.nflags["hoon"] = self.truthy(value)
                return
            if isinstance(obj, SpriteRef):
                st = self.states[obj.part][obj.idx]
                if prop == "visible":
                    st.vis = self.truthy(value)
                elif prop == "flip_h":
                    st.fh = self.truthy(value)
                elif prop == "flip_v":
                    st.fv = self.truthy(value)
                elif prop == "rotation":
                    st.rot = float(value or 0.0)
                elif prop in ("position", "scale"):
                    fld = VecField(st, prop)
                    if is_component:
                        cur = fld.get()
                        if prop == "position":
                            nv = Vec2(value, cur.y) if is_component == "x" else Vec2(cur.x, value)
                        else:
                            nv = Vec2(value, cur.y) if is_component == "x" else Vec2(cur.x, value)
                        fld.set(nv)
                    elif isinstance(value, Vec2):
                        fld.set(value)
                return
            if isinstance(obj, StubObj):
                return
            if isinstance(obj, Vec2) and prop in ("x", "y"):
                if prop == "x":
                    obj.x = float(value)
                else:
                    obj.y = float(value)

        if tgt[0] == "id":
            name = tgt[1]
            # local?
            for frame in reversed(self.locals):
                if name in frame:
                    frame[name] = apply(frame[name])
                    return
            if (self.ctx, name) in self.members:
                self.members[(self.ctx, name)] = apply(self.members[(self.ctx, name)])
                return
            # miembro no inicializado (p.ej. appearance_doppel)
            kind, _ = self.lookup_var(name)
            if kind is None:
                if name in self.m.parts[self.ctx].member_init:
                    self.members[(self.ctx, name)] = apply(None)
                    return
                # constante u otra cosa: ignorar
                return
            return
        if tgt[0] == "attr":
            base = tgt[1]
            prop = tgt[2]
            # caso: a.b.c = v  (position.x, scale.y)
            if base[0] == "attr":
                obj = self.eval(base[1])
                sub = base[2]
                if isinstance(obj, SpriteRef) and sub in ("position", "scale") and prop in ("x", "y"):
                    st = self.states[obj.part][obj.idx]
                    fld = VecField(st, sub)
                    cur = getattr(fld.get(), prop)
                    nv = apply(cur)
                    v = fld.get()
                    if prop == "x":
                        v.x = float(nv)
                    else:
                        v.y = float(nv)
                    fld.set(v)
                    return
                if isinstance(obj, StubObj):
                    return
                if isinstance(obj, NeighborRef):
                    set_member_of(obj, prop, apply(None))
                    return
                # Vec2 devuelto por valor (no modificable)
                return
            if base[0] == "call":
                obj = self.eval(base)
                if isinstance(obj, (NeighborRef, SpriteRef, StubObj)):
                    if isinstance(obj, StubObj) and base[1][1] == "get" and base[1][2] == "get_parent":
                        pass
                    set_member_of(obj, prop, apply(None))
                return
            if base[0] == "id":
                obj = self.eval(base)
                if isinstance(obj, StubObj):
                    return
                set_member_of(obj, prop, apply(self.get_attr(obj, prop)))
                return


# --------------------------------------------------------------------------
# Exploracion de variantes de un vecino
# --------------------------------------------------------------------------
KIND_BASE, KIND_WANTED, KIND_SOFT, KIND_HARD, KIND_REVEAL = 0, 1, 2, 3, 4


def _res_key(res):
    """Clave para deduplicar resultados visuales (overrides + flags + anim + texto)."""
    _layers, overrides, state_anim, flags, ans = res
    return (tuple(o[0] for o in overrides),
            tuple((round(o[1]["x"], 3), round(o[1]["y"], 3), o[1]["visible"], o[1]["fh"], o[1]["fv"],
                   round(o[1]["rot"], 3), round(o[1]["sx"], 3), round(o[1]["sy"], 3)) for o in overrides),
            tuple(tuple(r) for r in state_anim), flags, ans)

# Mapa uid se rellena una vez (ver build_neigh_gfx)
_UID_MAP = {}


def _resolve_uid_map():
    global _UID_MAP
    if _UID_MAP:
        return _UID_MAP
    # Incluye .uid, .tres, .tscn y .import (uid -> ruta, p.ej. PNG sin .import)
    _UID_MAP = gdre.build_uid_map()
    return _UID_MAP


def _snapshot(model: VisModel, it: Interp, base_layers, slot_of):
    layers, n_slots, _ = model.compute_layers(it.states)
    overrides = []
    for li, (a, b) in enumerate(zip(base_layers, layers)):
        if not layers_equal(a, b):
            overrides.append((li, b))
    # animaciones por slot y estado (0 parado, 1 hablando, 2 parado revelado, 3 hablando revelado)
    part = model.parts
    # indice de slots: mismo orden que compute_layers
    slot_keys = [None] * n_slots
    for (pi, idx), s in slot_of.items():
        slot_keys[s] = (pi, idx)
    anim_ids = model._anim_ids  # rellenado por _build_anim_table
    state_anim = [[0xFFFF] * n_slots for _ in range(4)]
    for s, key in enumerate(slot_keys):
        for t in range(4):
            nm = it.talk_plays.get((key[0], key[1], t))
            if nm is None:
                nm = it.anim_set.get(key)
            if nm is not None:
                aid = anim_ids.get((key[0], key[1], nm))
                if aid is not None:
                    state_anim[t][s] = aid
    fl = it.nflags
    flags = 0
    if fl["special"]:
        flags |= 1
    if fl["monster"]:
        flags |= 2
    if fl["mute"]:
        flags |= 4
    if fl["peach"]:
        flags |= 8
    if fl["hoon"]:
        flags |= 16
    if fl["lev"]:
        flags |= 32
    ans = fl["answer"].name if isinstance(fl["answer"], TextRef) else None
    return layers, overrides, state_anim, flags, ans


def _explore(model: VisModel, base_layers, slot_of, plan, prefixes=((),),
             prefix_weights=None):
    """Ejecuta plan(it) explorando todas las elecciones de randi_range.

    `prefixes` fija las decisiones aleatorias previas (las de _ready de la
    variante base): cada resultado es (decisiones, res, probabilidad), donde
    res es la tupla de _snapshot(). Si hay ramificaciones dentro de plan se
    exploran todas y se acumula la probabilidad condicional de cada tirada.
    """
    out = []

    def dfs(extra, prefix, probability):
        choices = list(prefix) + extra
        it = Interp(model, choices)
        try:
            plan(it)
        except NeedChoice as nc:
            if nc.idx != len(choices):
                return
            if nc.idx < len(prefix):
                return  # el prefijo no encaja con esta rama
            choice_count = nc.b - nc.a + 1
            for v in range(nc.a, nc.b + 1):
                dfs(extra + [v], prefix, probability / choice_count)
            return
        out.append((tuple(choices), _snapshot(model, it, base_layers, slot_of),
                    probability))

    for pre in prefixes:
        probability = (prefix_weights.get(tuple(pre), 0.0)
                       if prefix_weights is not None else 1.0)
        if probability > 0.0:
            dfs([], list(pre), probability)
    return out


def _run_talk(it: Interp, value: bool, reveal: bool, timeslot: int):
    it.timeslot = timeslot
    it.call(1, "talk", [value, reveal])
    it.timeslot = None


def build_neighbor(idx: int, name: str, tex_out: dict) -> dict:
    model = VisModel(idx, name)
    model.uid_map = _resolve_uid_map()
    model._anim_ids = {}

    # Tabla de animaciones del vecino
    anims = []
    slot_keys = []
    slot_defaults = []
    for pi, part in enumerate(model.parts):
        for nidx, nd in enumerate(part.nodes):
            if nd["type"] == "AnimatedSprite2D" and nidx in part.anims:
                slot_index = len(slot_keys)
                slot_keys.append((pi, nidx))
                info = part.anims[nidx]
                default_id = 0
                for an in info["list"]:
                    aid = len(anims)
                    anims.append({
                        "name": an["name"], "slot": slot_index, "fps": an["fps"],
                        "loop": an["loop"], "frames": an["frames"],
                    })
                    model._anim_ids[(pi, nidx, an["name"])] = aid
                    if an["name"] == info["default"]:
                        default_id = aid
                if info["list"] and info["default"] not in [a["name"] for a in info["list"]]:
                    default_id = slot_index_first_anim = len(anims) - len(info["list"])
                    _ = slot_index_first_anim
                slot_defaults.append(default_id)

    # Mapa (pi, nidx) -> slot global (mismo orden que compute_layers, que recorre
    # los nodos en orden y asigna slots a los AnimatedSprite2D)
    slot_of = {}
    sn = 0
    for pi, part in enumerate(model.parts):
        for nidx, nd in enumerate(part.nodes):
            if nd["type"] == "AnimatedSprite2D" and nidx in part.anims:
                slot_of[(pi, nidx)] = sn
                sn += 1

    # Estado "por defecto" = escena tal cual (sin _ready)
    it0 = Interp(model, None)
    base_layers, n_slots, _ = model.compute_layers(it0.states)
    assert n_slots == len(slot_keys)

    variants = []  # dicts: kind, param, base, flags, ans, overrides, state_anim
    seen = {}

    def add(kind, param, base_i, res, probability):
        _layers, overrides, state_anim, flags, ans = res
        key = (kind, param, base_i) + _res_key(res)
        if key in seen:
            variants[seen[key]]["weight"] += probability
            return
        seen[key] = len(variants)
        variants.append({
            "kind": kind, "param": param, "base": base_i, "flags": flags, "ans": ans,
            "overrides": overrides, "state_anim": state_anim,
            "weight": probability,
        })

    # --- variantes base (_ready con sus randomizaciones + talk en 4 estados) ---
    def plan_base(it):
        it.call(1, "_ready", [])
        it.call(0, "_ready", [])
        _run_talk(it, False, False, 0)
        _run_talk(it, True, False, 1)
        _run_talk(it, False, True, 2)
        _run_talk(it, True, True, 3)

    base_results = _explore(model, base_layers, slot_of, plan_base)
    base_idx_of = {}   # prefijo de elecciones -> id de estado base (canonico)
    base_probability_of = {}
    base_states = {}   # clave de estado final -> id de estado base
    for prefix, res, probability in base_results:
        k = _res_key(res)
        if k not in base_states:
            base_states[k] = len(base_states)
        bid = base_states[k]
        base_idx_of[tuple(prefix)] = bid
        base_probability_of[tuple(prefix)] = probability
        # Las variantes base NO se deduplican: el motor elige una al azar, y
        # asi cada resultado tiene la probabilidad real de sus ramas (p.ej.
        # el sombrero oculto 1/4 en vez de 1/2).
        _layers, overrides, state_anim, flags, ans = res
        variants.append({"kind": KIND_BASE, "param": 0, "base": bid, "flags": flags, "ans": ans,
                         "overrides": overrides, "state_anim": state_anim,
                         "weight": probability})

    def prefixes():
        return list(base_idx_of.keys())

    def base_of(prefix):
        return base_idx_of.get(tuple(prefix), 0)

    # --- wanted(n) para n = 1..32 ---
    for n in range(1, 33):
        def plan_w(it, n=n):
            it.call(1, "_ready", [])
            it.call(0, "_ready", [])
            it.call(1, "make_wanted_doopel", [n])
            it.call(0, "make_wanted_doopel", [n])
            _run_talk(it, False, False, 0)
            _run_talk(it, True, False, 1)

        for pre, res, probability in _explore(
                model, base_layers, slot_of, plan_w, prefixes(), base_probability_of):
            add(KIND_WANTED, n, base_of(pre), res, probability)

    # --- appearance doppel suave / duro ---
    for hard, kind in ((False, KIND_SOFT), (True, KIND_HARD)):
        def plan_d(it, hard=hard):
            it.call(1, "_ready", [])
            it.call(0, "_ready", [])
            it.call(1, "make_doppel", [hard])
            _run_talk(it, False, False, 0)
            _run_talk(it, True, False, 1)

        for pre, res, probability in _explore(
                model, base_layers, slot_of, plan_d, prefixes(), base_probability_of):
            add(kind, 0, base_of(pre), res, probability)

    # --- reveal ---
    def plan_rev(it):
        it.call(1, "_ready", [])
        it.call(0, "_ready", [])
        it.call(1, "reveal", [])
        _run_talk(it, False, True, 2)
        _run_talk(it, True, True, 3)

    for pre, res, probability in _explore(
            model, base_layers, slot_of, plan_rev, prefixes(), base_probability_of):
        add(KIND_REVEAL, 0, base_of(pre), res, probability)

    # Retrato estático de revelación aplicado a las capas base exactas, sin
    # mezclar una elección aleatoria de _ready() en esta textura.
    reveal_it = Interp(model, None)
    reveal_it.call(1, "reveal", [])
    _run_talk(reveal_it, False, True, 2)
    _run_talk(reveal_it, True, True, 3)
    _, reveal_overrides, reveal_state_anim, _, _ = _snapshot(
        model, reveal_it, base_layers, slot_of)
    reveal_variant = {
        "overrides": reveal_overrides,
        "state_anim": reveal_state_anim,
    }

    # Texturas usadas por este vecino: pasarlas al diccionario global
    for nm, src in model.tex_list:
        tex_out.setdefault(nm, src)

    result = {
        "idx": idx, "name": name, "n_slots": n_slots, "slot_defaults": slot_defaults,
        "layers": base_layers, "slot_of": slot_of, "anims": anims, "variants": variants,
        "reveal_variant": reveal_variant,
    }
    result["mouth_tracks"] = build_mouth_tracks(model, result)
    result["mouth_front_keys"], result["mustache_keys"] = \
        build_mouth_foreground_keys(model, result)
    result["head_back_keys"], result["head_mid_keys"] = \
        build_head_split_keys(result)
    result["head_behind_keys"], result["body_front_keys"] = \
        build_z_split_keys(result)
    return result


def build_mouth_tracks(model: VisModel, nb: dict) -> list[dict]:
    """Agrupa bocas contiguas por velocidad; separa bloques si hay capas en medio."""
    tracks: list[dict] = []
    for part_index, part in enumerate(model.parts):
        current = None
        last_node_index = None
        for node_index, node in enumerate(part.nodes):
            if node.get("type") != "AnimatedSprite2D":
                continue
            path = node.get("path", node.get("name", "")).lower()
            if "mouth" not in path and "jaw" not in path:
                continue
            slot = nb["slot_of"].get((part_index, node_index))
            if slot is None:
                continue
            clips = [a for a in nb["anims"]
                     if a["slot"] == slot and
                     a["name"].lower().startswith("talk")]
            if not clips:
                continue
            fps = float(clips[0]["fps"])
            contiguous = (current is not None and
                          current["part"] == part_index and
                          last_node_index is not None and
                          node_index == last_node_index + 1 and
                          math.isclose(current["fps"], fps))
            if not contiguous:
                current = {"part": part_index, "fps": fps, "period": 1,
                           "keys": set(), "first_node": node_index,
                           "last_node": node_index}
                tracks.append(current)
            else:
                current["last_node"] = node_index
            current["keys"].add((part_index, node_index))
            for clip in clips:
                frame_count = max(1, len(clip["frames"]))
                if clip["loop"]:
                    current["period"] = math.lcm(current["period"], frame_count)
                else:
                    current["period"] = max(current["period"], frame_count)
            last_node_index = node_index
    tracks.sort(key=lambda item: (item["part"], item["first_node"]))
    return tracks


def build_z_split_keys(nb: dict) -> tuple[set, set]:
    """Capas que Godot dibuja antes del cuerpo (z<0) o despues de la cabeza (z>0)."""
    behind = set()
    body_front = set()
    for layer in nb["layers"]:
        part_index, node_index = layer["key"]
        z = int(layer.get("z", 0))
        if z < 0:
            if part_index != 1:
                raise ValueError(
                    f"{nb['name']}: capa de cuerpo con z={z} requiere otra textura")
            behind.add((part_index, node_index))
        elif z > 0:
            if part_index != 0:
                raise ValueError(
                    f"{nb['name']}: capa de cabeza con z={z} requiere otra textura")
            body_front.add((part_index, node_index))
    z_by_key = {layer["key"]: int(layer.get("z", 0)) for layer in nb["layers"]}
    for track in nb.get("mouth_tracks", []):
        for key in track["keys"]:
            if z_by_key.get(key, 0) != 0:
                raise ValueError(f"{nb['name']}: boca con z distinto de 0")
    return behind, body_front


def build_head_split_keys(nb: dict) -> tuple[set, set]:
    """Separa la cabeza (z=0) en capas traseras e intermedias respecto a las bocas."""
    tracks = nb["mouth_tracks"]
    head_tracks = [track for track in tracks if track["part"] == 1]
    if not head_tracks:
        return set(), set()
    first_node = min(track["first_node"] for track in head_tracks)
    head_keys = [(layer["key"], layer["key"][1]) for layer in nb["layers"]
                 if layer["key"][0] == 1 and layer.get("z", 0) == 0]
    back = {key for key, node_index in head_keys if node_index < first_node}
    mid = set()
    ordered = sorted(head_tracks, key=lambda item: item["first_node"])
    for left, right in zip(ordered, ordered[1:]):
        low, high = left["last_node"], right["first_node"]
        mid |= {key for key, node_index in head_keys
                if low < node_index < high}
    return back, mid


def build_mouth_foreground_keys(model: VisModel,
                                nb: dict) -> tuple[set, set]:
    """Separa las capas delanteras de la cabeza y el bigote animado de Alf."""
    if not nb["mouth_tracks"]:
        return set(), set()
    mouth_nodes = {key for track in nb["mouth_tracks"] for key in track["keys"]}
    last_mouth_by_part = {}
    for part_index, node_index in mouth_nodes:
        last_mouth_by_part[part_index] = max(
            node_index, last_mouth_by_part.get(part_index, -1))

    foreground = set()
    mustache = set()
    is_alf = model.name.lower() == "alf"
    for layer in nb["layers"]:
        part_index, node_index = layer["key"]
        if layer.get("z", 0) != 0:
            continue
        if part_index not in last_mouth_by_part or \
                node_index <= last_mouth_by_part[part_index]:
            continue
        node = model.parts[part_index].nodes[node_index]
        if node.get("type") != "Sprite2D":
            continue
        key = (part_index, node_index)
        path = node.get("path", "")
        if is_alf and (path == "Mustache" or path.startswith("Mustache/")):
            mustache.add(key)
        else:
            foreground.add(key)
    return foreground, mustache


def export_mouth_tracks(nb: dict, out_dir: Path, tex_out: dict,
                        variant, suffix: str, pose_talk: int,
                        pose_stop: int) -> None:
    """Rasteriza boca Stop y Talk/Talk_Doppel como capas transparentes."""
    for group_index, track in enumerate(nb["mouth_tracks"]):
        stop_part = f"mouth_g{group_index}_stop"
        path = write_static_portrait(
            nb, out_dir, variant, suffix, animation_pose=pose_stop,
            animation_frame=0, layer_keys=track["keys"],
            output_part=stop_part)
        texture_name = f"nb_actor_{nb['name'].lower()}{suffix}_{stop_part}"
        tex_out[texture_name] = "@work/" + path.relative_to(ROOT / "work").as_posix()
        for frame_index in range(track["period"]):
            output_part = (f"mouth_g{group_index}_talk_{frame_index:02d}")
            path = write_static_portrait(
                nb, out_dir, variant, suffix, animation_pose=pose_talk,
                animation_frame=frame_index, layer_keys=track["keys"],
                output_part=output_part)
            texture_name = (f"nb_actor_{nb['name'].lower()}{suffix}_"
                            f"{output_part}")
            tex_out[texture_name] = "@work/" + path.relative_to(ROOT / "work").as_posix()


def export_body_layers(nb: dict, out_dir: Path, tex_out: dict,
                       variant, suffix: str) -> None:
    """Exporta cuerpo z=0 y, si existe, cuerpo positivo delante de la cabeza."""
    name = nb["name"].lower()
    body = write_static_portrait(
        nb, out_dir, variant, suffix, part_index=0,
        exclude_layer_keys=nb.get("body_front_keys", set()),
        output_part="body")
    tex_out[f"nb_actor_{name}{suffix}_body"] = (
        "@work/" + body.relative_to(ROOT / "work").as_posix())
    if nb.get("body_front_keys"):
        front = write_static_portrait(
            nb, out_dir, variant, suffix,
            layer_keys=nb["body_front_keys"], output_part="body_front")
        tex_out[f"nb_actor_{name}{suffix}_body_front"] = (
            "@work/" + front.relative_to(ROOT / "work").as_posix())


def export_head_layers(nb: dict, out_dir: Path, tex_out: dict,
                       variant, suffix: str, moving: set = frozenset()) -> None:
    """Exporta cabeza trasera, intermedia (si existe) y delantera."""
    name = nb["name"].lower()
    if nb.get("head_behind_keys"):
        behind = write_static_portrait(
            nb, out_dir, variant, suffix, layer_keys=nb["head_behind_keys"], exclude_layer_keys=moving,
            output_part="head_behind")
        tex_out[f"nb_actor_{name}{suffix}_head_behind"] = (
            "@work/" + behind.relative_to(ROOT / "work").as_posix())
    back = write_static_portrait(
        nb, out_dir, variant, suffix, layer_keys=nb["head_back_keys"], exclude_layer_keys=moving,
        output_part="head")
    tex_out[f"nb_actor_{name}{suffix}_head"] = (
        "@work/" + back.relative_to(ROOT / "work").as_posix())
    front = write_static_portrait(
        nb, out_dir, variant, suffix, layer_keys=nb["mouth_front_keys"], exclude_layer_keys=moving,
        output_part="head_front")
    tex_out[f"nb_actor_{name}{suffix}_head_front"] = (
        "@work/" + front.relative_to(ROOT / "work").as_posix())
    if nb.get("head_mid_keys"):
        mid = write_static_portrait(
            nb, out_dir, variant, suffix, layer_keys=nb["head_mid_keys"], exclude_layer_keys=moving,
            output_part="head_mid")
        tex_out[f"nb_actor_{name}{suffix}_head_mid"] = (
            "@work/" + mid.relative_to(ROOT / "work").as_posix())


def export_mouth_foreground(nb: dict, out_dir: Path, tex_out: dict,
                            variant, suffix: str) -> None:
    """Exporta el bigote animado de Alf como capa separada."""
    layer_keys = nb.get("mustache_keys", set())
    if not layer_keys:
        return
    path = write_static_portrait(
        nb, out_dir, variant, suffix, layer_keys=layer_keys,
        output_part="mustache")
    texture_name = f"nb_actor_{nb['name'].lower()}{suffix}_mustache"
    tex_out[texture_name] = "@work/" + path.relative_to(ROOT / "work").as_posix()


def write_mouth_track_header(neighbors: list[dict]) -> None:
    """Publica velocidades, periodos y capas intermedias para el compositor C."""
    tracks = [nb["mouth_tracks"] for nb in neighbors[:len(NEIGHBOR_DIRS)]]
    count = len(tracks)
    max_tracks = max((len(item) for item in tracks), default=0)
    if max_tracks > 2:
        raise ValueError(f"Hay {max_tracks} grupos de boca; falta ampliar C")

    def row(values, fallback):
        return "{ " + ", ".join(values + [fallback] * (2 - len(values))) + " }"

    counts = ",\n    ".join(str(len(item)) for item in tracks)
    mid_flags = ", ".join(
        "1" if nb.get("head_mid_keys") else "0"
        for nb in neighbors[:len(NEIGHBOR_DIRS)])
    behind_flags = ", ".join(
        "1" if nb.get("head_behind_keys") else "0"
        for nb in neighbors[:len(NEIGHBOR_DIRS)])
    body_front_flags = ", ".join(
        "1" if nb.get("body_front_keys") else "0"
        for nb in neighbors[:len(NEIGHBOR_DIRS)])
    fps_rows = []
    period_rows = []
    for item in tracks:
        fps_rows.append(row([f"{track['fps']:.3f}f" for track in item], "0.0f"))
        period_rows.append(row([str(track["period"]) for track in item], "0"))
    header = (
        "/* Generado por tools/export_campaign.py desde las pistas Talk del original. */\n"
        "#pragma once\n\n"
        f"#define CAMPAIGN_MOUTH_MAX_TRACKS 2\n"
        f"static const u8 g_campaign_mouth_track_count[{count}] = {{\n    {counts}\n}};\n"
        f"static const u8 g_campaign_head_mid[{count}] = {{\n    {mid_flags}\n}};\n"
        f"static const u8 g_campaign_head_behind[{count}] = {{\n    {behind_flags}\n}};\n"
        f"static const u8 g_campaign_body_front[{count}] = {{\n    {body_front_flags}\n}};\n"
        f"static const float g_campaign_mouth_track_fps[{count}][2] = {{\n    "
        + ",\n    ".join(fps_rows) +
        "\n};\n"
        f"static const u8 g_campaign_mouth_track_period[{count}][2] = {{\n    "
        + ",\n    ".join(period_rows) +
        "\n};\n"
    )
    (ROOT / "include" / "campaign_mouth_tracks.h").write_text(
        header, encoding="utf-8", newline="\n")


def write_static_portrait(nb: dict, out_dir: Path, variant=None, suffix: str = "",
                          part_index: int | None = None,
                          animation_name: str | None = None,
                          animation_frame: int = 0,
                          animation_pose: int | None = None,
                          layer_keys: set | None = None,
                          exclude_layer_keys: set | None = None,
                          output_part: str | None = None) -> Path:
    """Compone el retrato entero o una parte de la jerarquia Body/Head."""
    from PIL import Image

    canvas = Image.new("RGBA", (427, 240), (0, 0, 0, 0))
    anim_frames = [a["frames"] for a in nb["anims"]]
    layers = [dict(layer) for layer in nb["layers"]]
    if variant:
        for index, override in variant["overrides"]:
            layers[index].update(override)
    # Godot dibuja por z_index efectivo creciente y conserva el orden de arbol
    # (Body antes que Head) cuando coincide; el sort de Python es estable.
    layers.sort(key=lambda layer: int(layer.get("z", 0)))
    for layer in layers:
        if part_index is not None and layer.get("key", (-1, -1))[0] != part_index:
            continue
        if layer_keys is not None and layer.get("key") not in layer_keys:
            continue
        if exclude_layer_keys is not None and layer.get("key") in exclude_layer_keys:
            continue
        if not layer["visible"]:
            continue
        src = layer["tex_src"]
        if layer["slot"] is not None:
            slot = layer["slot"]
            aid = nb["slot_defaults"][slot] if slot < len(nb["slot_defaults"]) else -1
            if animation_name:
                for animation_index, animation in enumerate(nb["anims"]):
                    if (animation["slot"] == slot and
                            animation["name"] == animation_name):
                        aid = animation_index
                        break
            if variant and "state_anim" in variant:
                pose = (animation_pose if animation_pose is not None else
                        (2 if suffix == "_reveal" else 0))
                state = variant["state_anim"][pose]
                if (animation_pose is not None and slot < len(state) and
                        state[slot] != 0xFFFF):
                    aid = state[slot]
                elif (not animation_name and animation_pose is None and
                      slot < len(state) and
                        state[slot] != 0xFFFF):
                    aid = state[slot]
            if 0 <= aid < len(anim_frames) and anim_frames[aid]:
                frames = anim_frames[aid]
                clip = nb["anims"][aid]
                if clip["loop"]:
                    frame = animation_frame % len(frames)
                else:
                    frame = min(animation_frame, len(frames) - 1)
                src = frames[frame]
        if not src:
            continue
        path = GDRE / src
        if not path.is_file():
            continue
        with Image.open(path) as original:
            sprite = original.convert("RGBA")
        w = max(1, round(sprite.width * abs(layer["sx"]) / CHAR_DIV))
        h = max(1, round(sprite.height * abs(layer["sy"]) / CHAR_DIV))
        sprite = sprite.resize((w, h), Image.Resampling.LANCZOS)
        if layer["fh"]:
            sprite = sprite.transpose(Image.Transpose.FLIP_LEFT_RIGHT)
        if layer["fv"]:
            sprite = sprite.transpose(Image.Transpose.FLIP_TOP_BOTTOM)
        angle = -math.degrees(layer["rot"])
        if abs(angle) > 0.01:
            sprite = sprite.rotate(angle, resample=Image.Resampling.BICUBIC, expand=True)
        x = round(PORTRAIT_ANCHOR_X + layer["x"] - sprite.width / 2)
        y = round(PORTRAIT_ANCHOR_Y + layer["y"] - sprite.height / 2)
        left, top = max(0, x), max(0, y)
        right, bottom = min(canvas.width, x + sprite.width), min(canvas.height, y + sprite.height)
        if right > left and bottom > top:
            crop = sprite.crop((left - x, top - y, right - x, bottom - y))
            canvas.alpha_composite(crop, (left, top))
    out_dir.mkdir(parents=True, exist_ok=True)
    if output_part is not None:
        filename = f"nb_actor_{nb['name'].lower()}{suffix}_{output_part}.png"
    elif part_index is None:
        filename = f"nb_char_{nb['name'].lower()}{suffix}.png"
    else:
        part = {0: "body", 1: "head", 2: "mouth", 3: "hands"}.get(
            part_index, "part")
        filename = f"nb_actor_{nb['name'].lower()}{suffix}_{part}.png"
    out = out_dir / filename
    canvas.save(out, "PNG")
    return out


# --------------------------------------------------------------------------
# Escritura de romfs/data/neigh_gfx.bin
# --------------------------------------------------------------------------
def write_neigh_gfx(neighbors: list[dict], tex_out: dict, out_path: Path):
    # Tabla global de texturas (nombre -> ruta origen; se invierte para buscar por ruta)
    tex_names = list(tex_out.keys())
    tex_id = {nm: i for i, nm in enumerate(tex_names)}
    src_to_name = {src: nm for nm, src in tex_out.items()}

    def tid(src):
        return tex_id[src_to_name[src]] if src else 0xFFFF

    pool = bytearray()

    def pool_add(s):
        if s is None:
            return 0xFFFF
        off = len(pool)
        pool.extend(s.encode("utf-8") + b"\x00")
        return off

    blobs = []
    for nb in neighbors:
        b = bytearray()
        n_slots = nb["n_slots"]
        b += struct.pack("<BBH", n_slots, 0, 0)
        for s in range(n_slots):
            b += struct.pack("<H", nb["slot_defaults"][s])
        b += struct.pack("<I", len(nb["layers"]))
        for l in nb["layers"]:
            tex = tid(l["tex_src"])
            slot = l["slot"] if l["slot"] is not None else 0xFF
            flags = (1 if l["visible"] else 0) | (2 if l["fh"] else 0) | (4 if l["fv"] else 0)
            b += struct.pack("<fffffHBB", l["x"], l["y"], l["rot"], l["sx"], l["sy"], tex, slot, flags)
        b += struct.pack("<I", len(nb["anims"]))
        for a in nb["anims"]:
            noff = pool_add(a["name"])
            b += struct.pack("<HHfBBH", noff, a["slot"], a["fps"], 1 if a["loop"] else 0, 0, len(a["frames"]))
            for fr in a["frames"]:
                b += struct.pack("<H", tid(fr))
        b += struct.pack("<I", len(nb["variants"]))
        for v in nb["variants"]:
            aoff = pool_add(v["ans"])
            b += struct.pack("<BBBBHH", v["kind"], v["param"] & 0xFF, v["base"] & 0xFF, v["flags"], aoff, len(v["overrides"]))
            for t in range(4):
                for s in range(n_slots):
                    b += struct.pack("<H", v["state_anim"][t][s])
            for li, l in v["overrides"]:
                flags = (1 if l["visible"] else 0) | (2 if l["fh"] else 0) | (4 if l["fv"] else 0)
                b += struct.pack("<HBBfffff", li, flags, 0, l["x"], l["y"], l["rot"], l["sx"], l["sy"])
        blobs.append(bytes(b))

    # Cabecera
    head = bytearray()
    head += b"NGX1"
    head += struct.pack("<I", len(neighbors))
    head += struct.pack("<I", len(tex_names))
    # offsets se calculan despues
    base_hdr = 20 + 4 * len(neighbors)  # magic, n_neigh, n_tex, tex_off, pool_off, neigh_off[n]
    # nombres de texturas
    texoff = base_hdr
    texbytes = bytearray()
    for nm in tex_names:
        texbytes += nm.encode("ascii") + b"\x00"
    pooloff = texoff + len(texbytes)
    blobs_off = pooloff + len(pool)
    neigh_off = []
    cur = blobs_off
    for blob in blobs:
        neigh_off.append(cur)
        cur += len(blob)

    out = bytearray()
    out += b"NGX1"
    out += struct.pack("<I", len(neighbors))
    out += struct.pack("<I", len(tex_names))
    out += struct.pack("<I", texoff)
    out += struct.pack("<I", pooloff)
    for o in neigh_off:
        out += struct.pack("<I", o)
    assert len(out) == texoff
    out += texbytes
    assert len(out) == pooloff
    out += pool
    assert len(out) == blobs_off
    for blob in blobs:
        out += blob
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(bytes(out))
    return len(out), len(tex_names)


def write_doppel_variants(neighbors: list[dict], out_path: Path):
    """Escribe probabilidades, rasgos y respuestas de variantes de apariencia."""
    pool = bytearray()

    def pool_add(value):
        if value is None:
            return 0xFFFF
        off = len(pool)
        pool.extend(value.encode("utf-8") + b"\x00")
        return off

    blobs = []
    for nb in neighbors[:len(NEIGHBOR_DIRS)]:
        by_kind = [
            [v for v in nb["variants"] if v["kind"] == KIND_SOFT],
            [v for v in nb["variants"] if v["kind"] == KIND_HARD],
        ]
        blob = bytearray(struct.pack("<HH", len(by_kind[0]), len(by_kind[1])))
        for variants in by_kind:
            if not variants or not math.isclose(
                    sum(v.get("weight", 0.0) for v in variants), 1.0,
                    rel_tol=1e-5, abs_tol=1e-5):
                raise ValueError(
                    f"Probabilidades de variantes no suman 1: {nb['name']} "
                    f"{len(variants)} {sum(v.get('weight', 0.0) for v in variants)}")
            if len(variants) > 255:
                raise ValueError(f"Demasiadas variantes para {nb['name']}")
            for index, variant in enumerate(variants):
                ans_off = pool_add(variant["ans"])
                blob += struct.pack("<BBHf", variant["flags"], index,
                                    ans_off, variant["weight"])
        blobs.append(bytes(blob))

    header_size = 12 + 4 * len(blobs)
    offsets = []
    cursor = header_size
    for blob in blobs:
        offsets.append(cursor)
        cursor += len(blob)
    pool_off = cursor

    out = bytearray(b"DVP1")
    out += struct.pack("<II", len(blobs), pool_off)
    for offset in offsets:
        out += struct.pack("<I", offset)
    for blob in blobs:
        out += blob
    out += pool
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(bytes(out))
    return len(out)


def write_wanted_variants(neighbors: list[dict], out_path: Path):
    """Escribe las variantes visuales/verbales de los 32 pósteres buscados."""
    pool = bytearray()
    blocks = []

    def pool_add(value):
        if value is None:
            return 0xFFFF
        off = len(pool)
        if off >= 0xFFFF:
            raise ValueError("Pool de respuestas WVP1 excede el offset u16")
        pool.extend(value.encode("utf-8") + b"\x00")
        return off

    for poster, neighbor_idx in enumerate(WANTED_POSTER_NEIGHBOR, 1):
        nb = neighbors[neighbor_idx]
        variants = [v for v in nb["variants"]
                    if v["kind"] == KIND_WANTED and v["param"] == poster]
        if not variants or not math.isclose(
                sum(v.get("weight", 0.0) for v in variants), 1.0,
                rel_tol=1e-5, abs_tol=1e-5):
            raise ValueError(f"Variantes/pesos de póster inválidos: {poster}")
        if len(variants) > 255:
            raise ValueError(f"Demasiadas variantes para el póster {poster}")
        block = bytearray(struct.pack("<BBH", neighbor_idx, 0, len(variants)))
        for index, variant in enumerate(variants):
            ans_off = pool_add(variant["ans"])
            block += struct.pack("<BBHf", variant["flags"], index,
                                 ans_off, variant["weight"])
        blocks.append(bytes(block))

    header_size = 12 + 4 * len(blocks)
    offsets = []
    cursor = header_size
    for block in blocks:
        offsets.append(cursor)
        cursor += len(block)
    pool_off = cursor

    out = bytearray(b"WVP1")
    out += struct.pack("<II", len(blocks), pool_off)
    for offset in offsets:
        out += struct.pack("<I", offset)
    for block in blocks:
        out += block
    out += pool
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(bytes(out))
    return len(out)


# --------------------------------------------------------------------------
# Personajes especiales (indices 20..24): Chester, Enmascarado, Espia, Agente
# y Doppelganger. Son escenas planas: se exportan sus capas tal cual con los
# mismos blobs NGX1 (arbol: nodos raiz + subarbol Body desplazado (0,525)).
# --------------------------------------------------------------------------
SPECIALS = [
    # (indice, nombre, tscn, overrides de visibilidad por ruta de nodo, anim por defecto)
    (20, "Chester", "Objects/Characters/Chester/chester.tscn", {}, "Stop"),
    (21, "Masked", "Objects/Characters/Masked/Masked.tscn",
     {"Body/Masked_Body": True, "Head/Masked_Head": True,
      "Body/Masked_Girl_Body": False, "Head/Masked_Girl_Head": False}, None),
    (22, "Spy", "Objects/Characters/Spy/Spy.tscn", {}, None),
    (23, "Agent", "Objects/Characters/DDD_Agent/ddd_agent.tscn", {}, None),
    (24, "Doppelganger", "Objects/Characters/Doppelganger/doppelganger.tscn", {}, "Stop"),
]


def _ext_path(scene: dict, val) -> str | None:
    if not isinstance(val, str):
        return None
    m = re.match(r'ExtResource\("([^"]+)"\)', val)
    if not m:
        return None
    p = scene["ext"].get(m.group(1), {}).get("path", "")
    return p if p.endswith(".png") else None


def build_special(idx: int, name: str, tscn_rel: str, vis_over: dict, default_anim, tex_out: dict) -> dict:
    scene = parse_tscn(GDRE / tscn_rel)
    nodes = scene["nodes"]
    by_path = {nd["path"]: i for i, nd in enumerate(nodes)}
    # Matrices de mundo (el orden del .tscn coloca a los padres antes que a los hijos)
    world = {}
    vis = {}
    for i, nd in enumerate(nodes):
        p = nd["props"]
        pos = p.get("position", (0.0, 0.0))
        sc = p.get("scale", (1.0, 1.0))
        rot = p.get("rotation", 0.0)
        if not isinstance(pos, tuple):
            pos = (0.0, 0.0)
        if not isinstance(sc, tuple):
            sc = (1.0, 1.0)
        if not isinstance(rot, (int, float)):
            rot = 0.0
        local = trs_matrix(float(pos[0]), float(pos[1]), float(rot), float(sc[0]), float(sc[1]))
        parent = nd["parent"]
        if parent in (None, "."):
            world[i] = local
            vis[i] = bool(p.get("visible", True))
        else:
            pi = by_path.get(parent.rstrip("/"), -1)
            world[i] = mat_mul(world[pi], local) if pi >= 0 else local
            vis[i] = vis[pi] and bool(p.get("visible", True))
    for path, v in vis_over.items():
        i = by_path.get(path)
        if i is not None:
            nd = nodes[i]
            par = nd["parent"]
            base = vis[by_path[par.rstrip("/")]] if par not in (None, ".") else True
            vis[i] = base and v
            # propagar a hijos
            for j, nd2 in enumerate(nodes):
                if nd2["path"].startswith(path + "/"):
                    vis[j] = v

    # Texturas y nombres (mismo esquema que los vecinos: nb_ + stem en minusculas)
    tex_index: dict[str, str] = {}
    tex_list: list[tuple[str, str]] = []

    def add_tex(path):
        if path is None or path in tex_index:
            return
        stem = Path(path).stem
        base = "nb_" + re.sub(r"[^a-z0-9]+", "_", stem.lower()).strip("_")
        nm = base
        k = 2
        while nm in tex_index.values() or (nm in tex_out and tex_out[nm] != path):
            nm = f"{base}_{k}"
            k += 1
        tex_index[path] = nm
        tex_list.append((nm, path))

    layers = []
    anims = []
    slot_of = {}
    slot_defaults = []
    state_anim = [[], [], [], []]
    for i, nd in enumerate(nodes):
        t = nd["type"]
        if t not in ("Sprite2D", "AnimatedSprite2D"):
            continue
        p = nd["props"]
        m = world[i]
        rot = math.atan2(m[2], m[0])
        sx = math.hypot(m[0], m[2])
        sy = math.hypot(m[1], m[3])
        lay = {
            "x": m[4] / CHAR_DIV, "y": m[5] / CHAR_DIV, "rot": rot, "sx": sx, "sy": sy,
            "visible": vis[i], "fh": bool(p.get("flip_h", False)), "fv": bool(p.get("flip_v", False)),
            "tex_src": None, "slot": None,
        }
        if nd["path"].endswith("/Hands"):
            lay["key"] = (3, i)
        elif nd["path"] == "Body" or nd["path"].startswith("Body/"):
            lay["key"] = (0, i)
        elif nd["path"].endswith("/Mouth") or "/Mouth/" in nd["path"]:
            lay["key"] = (2, i)
        elif nd["path"].startswith("Head/"):
            lay["key"] = (1, i)
        if t == "Sprite2D":
            src = _ext_path(scene, p.get("texture"))
            if not src:
                continue
            add_tex(src)
            lay["tex_src"] = src
        else:
            sf = p.get("sprite_frames", "")
            mm = re.match(r'SubResource\("([^"]+)"\)', sf) if isinstance(sf, str) else None
            if not mm:
                continue
            sub = scene["subs"].get(mm.group(1), {}).get("props", {})
            slot = len(slot_defaults)
            slot_of[i] = slot
            default_id = None
            stop_id = talk_id = None
            for a in sub.get("animations", []) or []:
                frames = []
                for fr in a.get("frames", []) or []:
                    src = _ext_path(scene, fr.get("texture", "") if isinstance(fr, dict) else "")
                    add_tex(src)
                    frames.append(src)
                aname = a.get("name", "default")
                aid = len(anims)
                anims.append({"name": aname, "slot": slot, "fps": float(a.get("speed", 5.0)),
                              "loop": bool(a.get("loop", 1)), "frames": frames})
                if aname == default_anim:
                    default_id = aid
                    stop_id = aid
                if aname == "Talk":
                    talk_id = aid
            if default_id is None:
                default_id = len(anims) - len(sub.get("animations", []) or [])
            if stop_id is None:
                stop_id = default_id
            if talk_id is None:
                talk_id = default_id
            slot_defaults.append(default_id)
            state_anim[0].append(stop_id)
            state_anim[1].append(talk_id)
            state_anim[2].append(stop_id)
            state_anim[3].append(talk_id)
            lay["slot"] = slot
        layers.append(lay)

    for nm, src in tex_list:
        tex_out.setdefault(nm, src)

    # Variante base unica (sin overrides); las animaciones van en state_anim
    variants = [{
        "kind": KIND_BASE, "param": 0, "base": 0, "flags": 0, "ans": None,
        "overrides": [], "state_anim": state_anim,
    }]
    return {
        "idx": idx, "name": name, "n_slots": len(slot_defaults), "slot_defaults": slot_defaults,
        "layers": layers, "anims": anims, "variants": variants,
    }


def export_motion_layers(model_idx: int, nb: dict, out_dir: Path,
                         tex_out: dict, variant, suffix: str,
                         entries: list) -> set:
    """Exporta los ojos animados de una variante; devuelve sus capas."""
    from PIL import Image

    name = nb["name"].lower()
    if name in export_motion.WANTED_ONLY and not suffix.startswith("_wanted"):
        return set()
    scene = (GDRE / "Objects" / "Body_Parts" / nb["name"] /
             f"{name}_head.tscn")
    if not scene.is_file():
        return set()
    tracks = export_motion.scene_tracks(scene)
    if not tracks:
        return set()
    model = VisModel(model_idx, nb["name"])
    head = model.parts[1]
    layers = [dict(layer) for layer in nb["layers"]]
    for index, override in (variant["overrides"] if variant else []):
        layers[index].update(override)
    visible = {layer["key"] for layer in layers if layer["visible"]}

    moving = set()
    for number, (node, (length, times, values)) in enumerate(sorted(tracks.items())):
        index = head.by_path.get(node)
        key = (1, index)
        if index is None or key not in visible:
            continue
        path = write_static_portrait(nb, out_dir, variant, suffix,
                                     layer_keys={key},
                                     output_part=f"eye{number:02d}")
        with Image.open(path) as canvas:
            box = canvas.getbbox()
            if not box:
                continue
            canvas.crop(box).save(path)
        parent = head.parent[index]
        m = (model.world_matrix(model.init, 1, parent, {}) if parent >= 0
             else (1.0, 0.0, 0.0, 1.0, 0.0, 0.0))
        base = model.init[1][index]
        dx, dy = [], []
        for vx, vy in values:
            ox, oy = vx - base.px, vy - base.py
            dx.append((m[0] * ox + m[1] * oy) / CHAR_DIV)
            dy.append((m[2] * ox + m[3] * oy) / CHAR_DIV)
        tex = f"nb_actor_{name}{suffix}_eye{number:02d}"
        tex_out[tex] = "@work/" + path.relative_to(ROOT / "work").as_posix()
        entries.append({"head": f"nb_actor_{name}{suffix}_head", "tex": tex,
                        "x": box[0], "y": box[1], "w": box[2] - box[0],
                        "h": box[3] - box[1], "length": length,
                        "t": times, "dx": dx, "dy": dy})
        moving.add(key)
    return moving


def build_neigh_gfx(verbose: bool = True):
    """Exporta romfs/data/neigh_gfx.bin + work/campaign/neigh_tex.json."""
    _resolve_uid_map()
    tex_out: dict[str, str] = {}  # nombre -> ruta origen (relativa a gdre)
    neighbors = []
    motion: list = []
    for idx, name in enumerate(NEIGHBOR_DIRS):
        nb = build_neighbor(idx, name, tex_out)
        neighbors.append(nb)
        portrait_dir = ROOT / "work" / "campaign" / "portraits"
        base_variants = [v for v in nb["variants"] if v["kind"] == KIND_BASE]
        if not base_variants:
            raise ValueError(f"Falta el estado base de {name}")
        base_variant = base_variants[0]
        # El runtime necesita cuerpo, cabeza trasera/delantera y boca separadas
        # para respetar el orden de capas original (Mouth entre medias).
        export_body_layers(nb, portrait_dir, tex_out, base_variant, "")
        export_head_layers(
            nb, portrait_dir, tex_out, base_variant, "",
            export_motion_layers(idx, nb, portrait_dir, tex_out,
                                 base_variant, "", motion))
        export_mouth_tracks(nb, portrait_dir, tex_out, base_variant, "", 1, 0)
        export_mouth_foreground(nb, portrait_dir, tex_out, base_variant, "")
        # Mantener las jerarquias originales Body/Head separadas permite
        # reproducir sus pistas de AnimationPlayer en el runtime 3DS.
        for kind, suffix in ((KIND_SOFT, "_doppel_soft"),
                             (KIND_HARD, "_doppel_hard")):
            part_variants = [v for v in nb["variants"] if v["kind"] == kind]
            for variant_index, variant in enumerate(part_variants):
                variant_suffix = f"{suffix}_{variant_index:02d}"
                export_body_layers(nb, portrait_dir, tex_out, variant,
                                   variant_suffix)
                export_head_layers(
                    nb, portrait_dir, tex_out, variant, variant_suffix,
                    export_motion_layers(idx, nb, portrait_dir, tex_out,
                                         variant, variant_suffix, motion))
                export_mouth_tracks(nb, portrait_dir, tex_out, variant,
                                    variant_suffix, 1, 0)
                export_mouth_foreground(nb, portrait_dir, tex_out, variant,
                                        variant_suffix)
        for poster, target_idx in enumerate(WANTED_POSTER_NEIGHBOR, 1):
            if target_idx != idx:
                continue
            wanted_variants = [v for v in nb["variants"]
                               if v["kind"] == KIND_WANTED and v["param"] == poster]
            if not wanted_variants:
                raise ValueError(f"Falta variante del póster {poster} para {name}")
            for variant_index, variant in enumerate(wanted_variants):
                variant_suffix = f"_wanted_{poster:02d}_{variant_index:02d}"
                export_body_layers(nb, portrait_dir, tex_out, variant,
                                   variant_suffix)
                export_head_layers(
                    nb, portrait_dir, tex_out, variant, variant_suffix,
                    export_motion_layers(idx, nb, portrait_dir, tex_out,
                                         variant, variant_suffix, motion))
                export_mouth_tracks(nb, portrait_dir, tex_out, variant,
                                    variant_suffix, 1, 0)
                export_mouth_foreground(nb, portrait_dir, tex_out, variant,
                                        variant_suffix)
        export_head_layers(nb, portrait_dir, tex_out, nb["reveal_variant"],
                           "_reveal")
        export_mouth_tracks(nb, portrait_dir, tex_out, nb["reveal_variant"],
                            "_reveal", 3, 2)
        export_mouth_foreground(nb, portrait_dir, tex_out,
                                nb["reveal_variant"], "_reveal")
        if verbose:
            kinds = {}
            for v in nb["variants"]:
                kinds[v["kind"]] = kinds.get(v["kind"], 0) + 1
            print(f"  {idx:2d} {name:11s} capas={len(nb['layers']):3d} slots={nb['n_slots']} "
                  f"anims={len(nb['anims']):2d} variantes={kinds}")
    # Personajes especiales (20..24) al final, en el mismo formato NGX1
    for idx, name, tscn_rel, vis_over, default_anim in SPECIALS:
        nb = build_special(idx, name, tscn_rel, vis_over, default_anim, tex_out)
        neighbors.append(nb)
        portrait = write_static_portrait(nb, ROOT / "work" / "campaign" / "portraits")
        tex_out["nb_char_" + name.lower()] = "@work/" + portrait.relative_to(ROOT / "work").as_posix()
        if idx in (20, 21, 22, 23, 24):
            portrait_dir = ROOT / "work" / "campaign" / "portraits"
            actor_name = name.lower()
            parts = ((0, "body"), (1, "head"), (2, "mouth"), (3, "hands")) \
                if idx == 24 else (
                    ((0, "body"), (1, "head"), (2, "mouth"))
                    if idx in (20, 23) else ((0, "body"), (1, "head")))
            for part_index, part_name in parts:
                part = write_static_portrait(nb, portrait_dir,
                                             part_index=part_index)
                tex_out[f"nb_actor_{actor_name}_{part_name}"] = (
                    "@work/" + part.relative_to(ROOT / "work").as_posix())
            if idx in (20, 24):
                for frame_index in range(5):
                    part = write_static_portrait(
                        nb, portrait_dir, suffix=f"_talk_{frame_index:02d}",
                        part_index=2, animation_name="Talk",
                        animation_frame=frame_index)
                    tex_out[f"nb_actor_{actor_name}_mouth_talk_{frame_index:02d}"] = (
                        "@work/" + part.relative_to(ROOT / "work").as_posix())
        if verbose:
            print(f"  {idx:2d} {name:11s} capas={len(nb['layers']):3d} slots={nb['n_slots']} "
                  f"anims={len(nb['anims']):2d} (especial)")
    size, ntex = write_neigh_gfx(neighbors, tex_out, OUT / "neigh_gfx.bin")
    write_mouth_track_header(neighbors)
    export_motion.write_header(motion, ROOT / "include" / "motion_layers.h")
    print(f"  capas de ojos animados: {len(motion)}")
    variant_size = write_doppel_variants(neighbors, OUT / "doppel_variants.bin")
    wanted_size = write_wanted_variants(neighbors, OUT / "wanted_variants.bin")
    WORK.mkdir(parents=True, exist_ok=True)
    tex_json = [{"name": nm, "src": src,
                 "div": 1.0 if nm.startswith(("nb_char_", "nb_actor_")) else CHAR_DIV}
                for nm, src in tex_out.items()]
    (WORK / "neigh_tex.json").write_text(json.dumps(tex_json, indent=1), encoding="utf-8")
    if verbose:
        print(f"  neigh_gfx.bin: {size} bytes, {ntex} texturas -> {WORK / 'neigh_tex.json'}")
        print(f"  doppel_variants.bin: {variant_size} bytes")
        print(f"  wanted_variants.bin: {wanted_size} bytes")
    return neighbors


def main() -> int:
    if not gdre.GDRE.is_dir():
        raise SystemExit("No existe extract/gdre")
    print("Exportando graficos de vecinos...")
    build_neigh_gfx()
    return 0


if __name__ == "__main__":
    sys.exit(main())
