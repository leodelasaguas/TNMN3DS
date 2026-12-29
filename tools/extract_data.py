#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
extract_data.py — Convierte los datos del proyecto recuperado (extract/gdre)
en tablas binarias compactas para el motor de 3DS, dentro de romfs/data/.

Genera:
    romfs/data/texts.bin      Todos los recursos de texto: id -> {espanol, ingles}
    romfs/data/neighbors.bin  Los 20 vecinos de la Campaña con sus datos reales

Los ficheros generados contienen textos/datos del juego: viven en romfs/,
que esta ignorada por git y nunca se sube al repositorio.

Uso:
    python tools/extract_data.py
    python tools/extract_data.py --report   # ademas, informes en extract/reports/
"""

from __future__ import annotations

import argparse
import os
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import gdre  # noqa: E402

ROOT = gdre.ROOT
OUT = ROOT / "romfs" / "data"
REPORTS = ROOT / "extract" / "reports"

# Orden de los vecinos en el juego (enum NEIGHBORS de Campaing/game_manager.gd)
NEIGHBOR_ORDER = [
    "Roman", "Lois", "Robertsky", "Albertsky", "Angus", "Elenois", "Selenne",
    "Arnold", "Gloria", "Izaack", "Margarette", "Nacha", "Anastacha", "Mia",
    "Afton", "Francis", "Steven", "Mclooy", "Alf", "Rafttellyn",
]

# Nombres de personalidad (enum implicito por indice en el juego)
PERSONALITIES = ["Cultured", "Egocentric", "Friendly", "Loving", "Prepotent", "Serious", "Very_Kind"]


def cstr(s: str, size: int, field: str) -> bytes:
    """Codifica una cadena UTF-8 en un campo fijo con NUL final."""
    b = s.encode("utf-8")
    if len(b) >= size:
        raise ValueError(f"Campo {field} demasiado largo ({len(b)} >= {size}): {s!r}")
    return b + b"\x00" * (size - len(b))


# --------------------------------------------------------------------------
# Textos
# --------------------------------------------------------------------------
def build_texts() -> dict[str, dict[str, str]]:
    """Lee TODOS los recursos de texto (script_class="Text") del proyecto.

    Incluye Resources/Text/Texts (menus, documentos, trabajos...) y
    Resources/Dialogs/* (saludos, respuestas, Chester, telefono, 3312...).
    El id es el nombre del fichero sin extension. Los 5 textos Ending_0x que
    existen a la vez en Dialogs/Chester y Dialogs/Clown se distinguen como
    "Ending_0x" (Chester) y "Clown_Ending_0x" (Clown).
    """
    texts: dict[str, dict[str, str]] = {}
    for path in sorted(gdre.GDRE.rglob("*.tres")):
        try:
            with open(path, "r", encoding="utf-8", errors="replace") as f:
                head = f.read(300)
        except OSError:
            continue
        if 'script_class="Text"' not in head:
            continue
        name = path.stem
        if path.parent.name == "Clown" and name.startswith("Ending_"):
            name = "Clown_" + name
        elif name in texts:
            # Cualquier otro choque: no pisar; avisar
            print(f"  ! texto duplicado ignorado: {path} (ya existe {name})")
            continue
        rec = gdre.read_text_resource(path)
        texts[name] = {"es": rec.get("spanish", ""), "en": rec.get("english", "")}
    return texts


def text_index_map(texts: dict[str, dict[str, str]]) -> dict[str, int]:
    """Indice de cada texto en texts.bin (las entradas van ordenadas por nombre)."""
    return {name: i for i, name in enumerate(sorted(texts))}


def write_texts(texts: dict[str, dict[str, str]], out: Path) -> None:
    names = sorted(texts)
    pool = bytearray()
    entries = []
    # Cabecera: magic(4) + count(4) + count * 3 u32 = 8 + 12*count
    header_size = 8 + 12 * len(names)
    for name in names:
        offs = []
        for s in (name, texts[name]["es"], texts[name]["en"]):
            offs.append(header_size + len(pool))
            pool += s.encode("utf-8") + b"\x00"
        entries.append(offs)
    out.parent.mkdir(parents=True, exist_ok=True)
    with open(out, "wb") as f:
        f.write(b"TXT1")
        f.write(struct.pack("<I", len(names)))
        for offs in entries:
            f.write(struct.pack("<III", *offs))
        f.write(pool)


# --------------------------------------------------------------------------
# Vecinos de la Campaña
# --------------------------------------------------------------------------
def parse_neighbor(path: Path) -> dict:
    text = path.read_text(encoding="utf-8", errors="replace")
    ext, props = gdre.parse_tres_resources(text)
    strings = gdre.parse_tres_strings(text, ("name_", "last_name", "id", "exp_date", "apartment"))

    def ext_path(key: str) -> str:
        return ext.get(gdre.ext_ref(props.get(key, "")), "")

    job = Path(ext_path("job_text")).stem if ext_path("job_text") else ""
    details = Path(ext_path("details_text")).stem if ext_path("details_text") else ""
    photo = Path(ext_path("photo")).stem if ext_path("photo") else ""
    return {
        "name": strings.get("name_", ""),
        "last_name": strings.get("last_name", ""),
        "id": strings.get("id", ""),
        "exp_date": strings.get("exp_date", ""),
        "apartment": strings.get("apartment", ""),
        "job": job,
        "details": details,
        "photo": photo,
        "personality": int(props.get("personality", "0")),
        "is_female": 1 if gdre.is_true(props.get("is_female", "false")) else 0,
    }


def build_neighbors() -> list[dict]:
    base = gdre.GDRE / "Resources" / "Neighbors_Data" / "Campaing"
    by_name = {}
    for path in sorted(base.glob("*_Data.tres")):
        key = path.name[: -len("_Data.tres")]
        by_name[key] = parse_neighbor(path)
    result = []
    for idx, key in enumerate(NEIGHBOR_ORDER):
        if key not in by_name:
            raise SystemExit(f"Falta el recurso de vecino: {key}")
        rec = by_name[key]
        rec["index"] = idx
        result.append(rec)
    return result


def write_neighbors(neighbors: list[dict], out: Path) -> None:
    # Registro de tamano fijo (ver docs/FORMATS.md)
    with open(out, "wb") as f:
        f.write(b"NBR1")
        f.write(struct.pack("<I", len(neighbors)))
        for n in neighbors:
            f.write(cstr(n["name"], 32, "name"))
            f.write(cstr(n["last_name"], 32, "last_name"))
            f.write(cstr(n["job"], 48, "job"))
            f.write(cstr(n["id"], 16, "id"))
            f.write(cstr(n["exp_date"], 12, "exp_date"))
            f.write(cstr(n["photo"], 64, "photo"))
            f.write(cstr(n["details"], 48, "details"))
            f.write(cstr(n["apartment"], 12, "apartment"))
            f.write(struct.pack("<III", n["personality"], n["is_female"], n["index"]))


# --------------------------------------------------------------------------
# Tablas de dialogo (Objects/Dialog_Manager/dialogs.gd -> dialogs.bin)
# --------------------------------------------------------------------------
# Orden de las 11 tablas de 7 personalidades en dialogs.bin
DIALOG_TABLES = [
    "greetings", "allow_in_responses", "appearance_responses", "deny_entry_responses",
    "entry_request_ok", "entry_request_not_showed", "entry_request_missing",
    "id_ok", "id_not_showed", "id_missing", "today_list_ok",
]
# Orden de las 17 respuestas especiales (indice unico) en dialogs.bin
DIALOG_SINGLES = [
    "WHATEVER_TEXT", "HAT_TEXT", "ALLOW_IN_REVEAL_DOPPEL_TEXT",
    "NOT_ALLOWED_DOPPEL_01_TEXT", "NOT_ALLOWED_DOPPEL_02_TEXT",
    "NOT_ALLOWED_DOPPEL_03_TEXT", "NOT_ALLOWED_DOPPEL_04_TEXT",
    "NOT_ALLOWED_DOPPEL_STAY_TEXT",
    "NOT_TODAY_LIST_DOPPEL_01_TEXT", "NOT_TODAY_LIST_DOPPEL_02_TEXT",
    "NOT_TODAY_LIST_DOPPEL_03_TEXT",
    "NO_ENTRY_REQUEST_DOPPEL_01_TEXT", "NO_ENTRY_REQUEST_DOPPEL_02_TEXT",
    "NO_ENTRY_REQUEST_DOPPEL_03_TEXT",
    "NO_ID_DOPPEL_01_TEXT", "NO_ID_DOPPEL_02_TEXT", "NO_ID_DOPPEL_03_TEXT",
]


def _resolve_script_consts(script: Path, umap: dict[str, str]) -> dict[str, str]:
    """const X = preload("uid://...") -> {X: nombre_del_recurso_sin_extension}."""
    out: dict[str, str] = {}
    for line in script.read_text(encoding="utf-8", errors="replace").splitlines():
        m = re.match(r'^const\s+(\w+)\s*=\s*preload\("(uid://[a-z0-9]+)"\)', line.strip())
        if m:
            path = umap.get(m.group(2), "")
            if path:
                out[m.group(1)] = Path(path).stem
    return out


def build_dialogs(texts: dict[str, dict[str, str]]) -> dict:
    """Lee dialogs.gd y devuelve las tablas ya como indices de texts.bin."""
    idx = text_index_map(texts)
    umap = gdre.build_uid_map()
    src = gdre.GDRE / "Objects" / "Dialog_Manager" / "dialogs.gd"
    raw = src.read_text(encoding="utf-8", errors="replace")
    consts = _resolve_script_consts(src, umap)

    def resolve(token: str) -> int:
        token = token.strip()
        stem = consts.get(token)
        if stem is None:
            raise SystemExit(f"dialogs.gd: constante desconocida {token!r}")
        if stem not in idx:
            raise SystemExit(f"dialogs.gd: texto inexistente {stem!r} ({token})")
        return idx[stem]

    tables = []
    for name in DIALOG_TABLES:
        m = re.search(r'^var\s+' + re.escape(name) + r'\s*:\s*Array\s*=\s*\[(.*?)\]', raw, re.M | re.S)
        if not m:
            raise SystemExit(f"dialogs.gd: no encuentro la tabla {name}")
        items = [t.strip() for t in m.group(1).replace("\n", " ").split(",") if t.strip()]
        if len(items) != 7:
            raise SystemExit(f"dialogs.gd: {name} tiene {len(items)} entradas (esperaba 7)")
        tables.append([resolve(t) for t in items])
    singles = []
    for name in DIALOG_SINGLES:
        if name not in consts:
            raise SystemExit(f"dialogs.gd: falta la constante {name}")
        stem = consts[name]
        if stem not in idx:
            raise SystemExit(f"dialogs.gd: texto inexistente {stem!r}")
        singles.append(idx[stem])
    return {"tables": tables, "singles": singles}


def write_dialogs(dlg: dict, out: Path) -> None:
    with open(out, "wb") as f:
        f.write(b"DLG1")
        f.write(struct.pack("<I", len(dlg["tables"])))
        for t in dlg["tables"]:
            f.write(struct.pack("<7I", *t))
        f.write(struct.pack("<I", len(dlg["singles"])))
        f.write(struct.pack(f"<{len(dlg['singles'])}I", *dlg["singles"]))


# --------------------------------------------------------------------------
# Datos de la Campana (campaign.bin)
# --------------------------------------------------------------------------
# Poster del cartel de búsqueda (1..32) -> indice de vecino (get_neighbor_idx_of_wanted_doppel)
WANTED_MAP = [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
              0, 15, 3, 4, 12, 5, 6, 9, 16, 13, 12, 19]

# get_doppel_job(idx): trabajo alternativo de la entry request falsa (uid de cada vecino)
FAKE_JOB_UIDS = [
    "uid://bmllbccqeg52f", "uid://fs7wf0r1xacq", "uid://dkp2ys05e5ylo", "uid://bimcfj3fmmwku",
    "uid://crnjgma6xkpcu", "uid://c2oyfvqg5selt", "uid://dtfi38imwqknw", "uid://vaxg1h5hsn7d",
    "uid://dtfi38imwqknw", "uid://d0jo4d0thl4p7", "uid://vmdq4iidax6y", "uid://c5aihdmn2qs86",
    "uid://d0jo4d0thl4p7", "uid://c5aihdmn2qs86", "uid://d1dhbn3ei1krr", "uid://b2h7tudxmunli",
    "uid://d0jo4d0thl4p7", "uid://crnjgma6xkpcu", "uid://rsjmxf8rervi", "uid://fs7wf0r1xacq",
]

# get_partner(neighbor): tipo de familiar que contesta al telefono (indice 0..11)
PARTNER_OF = [9, 5, 0, 0, 1, 7, 7, 9, 5, 9, 1, 2, 6, 4, 3, 8, 1, 8, 9, 5]

# Telefonos (set_callable_numbers): (numero, vecino 0..19 o 0xFF si es especial)
PHONE_BOOK = [
    (3312, 0xFF, 0),   # 0: DDD / protocolo 3312
    (1152, 0, 0),      # 1: Roman
    (2668, 2, 0),      # 2: Robertsky
    (5513, 4, 1),      # 3: Angus (vive solo)
    (6996, 5, 0),      # 4: Elenois
    (5123, 7, 0),      # 5: Arnold
    (7332, 9, 1),      # 6: Izaack (vive solo)
    (6431, 10, 1),     # 7: Margarette (vive solo)
    (1346, 11, 0),     # 8: Nacha
    (1425, 13, 0),     # 9: Mia
    (4122, 15, 1),     # 10: Francis (vive solo)
    (4242, 16, 0),     # 11: Steven
    (4258, 18, 0),     # 12: Alf
]

# Textos con nombre propio que usa la Campana (clave -> uid), ademas de los
# const de phone_calls.gd (clave "phone.<const>") y los de dialogs.gd
# (clave "dlg.<const>"). El motor los busca por nombre con camp_text("clave").
NAMED_TEXT_UIDS = {
    "chester.q1": "uid://b3enkjoetqc8u", "chester.q2": "uid://b7438iyn523bu",
    "chester.q3": "uid://b3n3n2e7bddbl", "chester.q4": "uid://bii0l1g1h1yxp",
    "chester.q5": "uid://ddodsfb3ykit6", "chester.q6": "uid://brp65aslum6oq",
    "chester.correct": "uid://sgcgww72pvhw", "chester.wrong": "uid://dipxqumcvfklp",
    "chester.win": "uid://bw0eajh8xwu3u", "chester.after": "uid://bbbikcj7mqmi5",
    "chester.badge": "uid://c1h3aw26l632i",
    "chester.only_numbers": "uid://b4lnjivwkxdai",
    "chester.ufo_1": "uid://dvcn60iokw0qc",
    "chester.ufo_2": "uid://dg62xfjbttd3n",
    "chester.ufo_3": "uid://b8bvjfrcj4eso",
    "chester.ufo_4": "uid://c4snlf7v7e7tt",
    "chester.ufo_5": "uid://cs3virx5qletn",
    "chester.ufo_6": "uid://bduksapdur0k0",
    "agent.3312_question": "uid://dn63jqgw7mhd3",
    "agent.jail_1": "uid://j2m057xcqnvf", "agent.jail_2": "uid://cachqlwae88k6",
    "doppel.end_1": "uid://57nmb0au3qwj", "doppel.end_2": "uid://22ek7gxr1lnv",
    "doppel.end_3": "uid://csgiinh0um5r7", "doppel.end_4": "uid://nfl85ivnqvgw",
    "spy.1": "uid://bwsolxrsemgft", "spy.2": "uid://beoqheierx17h",
    "conspiracy.1": "uid://d0ulnbts8ub2h",
    "conspiracy.2": "uid://d1h6ip66qfba3",
    "conspiracy.3": "uid://bjtsvxagh0xm3",
    "conspiracy.4": "uid://dh0qla854lwbk",
    "conspiracy.5": "uid://dxm2ogfkwj3ly",
    "conspiracy.6": "uid://6w7ay16tr1v3",
    "night.1": "uid://5ktwix2iqv3t", "night.2": "uid://cbqcnvic75x0n",
    "night.3": "uid://dsb7hv5ltym32", "night.4": "uid://dh8cjyxeryns5",
    "clown.title": "uid://4tnjnk22fx1f", "clown.body": "uid://5mi5ybuiunjv",
    "employee.1": "uid://c73l0trinoiyv", "employee.2": "uid://i8d4k72u5cma",
    "employee.3": "uid://dc5qs0bkwblff", "employee.4": "uid://chhwjxbtf3udh",
    "employee.5": "uid://wargw22v8ab4", "employee.6": "uid://430a5gqffcbp",
    "employee.7": "uid://ch3j57y0q0qgl",
    "employee.document": "uid://dg4dugfvta7xs",
    "henry.1": "uid://c86yhdvwfsmgc", "henry.2": "uid://dhhnoqkq1mgdj",
    "henry.3": "uid://omhnmebtg3hy", "henry.4": "uid://toqprd81tpkb",
    "3312.in_progress": "uid://blegmfmv1chon", "3312.call": "uid://1ixuqlsqyk00",
    "3312.cleaning": "uid://c60cn2khcudsp", "3312.got_it": "uid://bgednf314jklc",
    "3312.done": "uid://cxuhsm1nm0vpv",
    "phone.waiting": "uid://c7gh1d3wowhok", "phone.no_response": "uid://b3dquxoybasc1",
    "3312.choose_apartments": "uid://bs6g871rd2qtd",
    "day3.1": "uid://d0qxqd516v7xt", "day3.2": "uid://ckbw8irvs6u28",
    "day3.3": "uid://wyrnqveh085y", "day3.4": "uid://353lwu7xj62c",
    "day3.5": "uid://dlcme4rkbl01u", "day3.6": "uid://2r06w0hh8wrr",
    "day3.7": "uid://bs5r64s3qo7mn",
    "day5.2": "uid://dk5m7ba4l5gyv", "day5.3": "uid://drc5t5w3rf6a1",
    "day7.1": "uid://bwlk460ta6o0i", "day7.2": "uid://c2klqg4lkigfl",
}


def build_campaign(texts: dict[str, dict[str, str]]) -> dict:
    idx = text_index_map(texts)
    umap = gdre.build_uid_map()

    def stem_of_uid(uid: str) -> str:
        path = umap.get(uid)
        if not path:
            raise SystemExit(f"uid sin resolver: {uid}")
        return Path(path).stem

    def idx_of_stem(stem: str) -> int:
        if stem not in idx:
            raise SystemExit(f"texto inexistente: {stem}")
        return idx[stem]

    jobs = [idx_of_stem(stem_of_uid(u)) for u in FAKE_JOB_UIDS]

    # Textos con nombre
    named: dict[str, int] = {}
    for key, uid in NAMED_TEXT_UIDS.items():
        named[key] = idx_of_stem(stem_of_uid(uid))
    # Constantes de dialogs.gd y phone_calls.gd
    for prefix, rel in (("dlg", "Objects/Dialog_Manager/dialogs.gd"),
                        ("phone", "Objects/Phone_Call_Manager/phone_calls.gd")):
        consts = _resolve_script_consts(gdre.GDRE / rel, umap)
        for cname, stem in consts.items():
            key = prefix + "." + cname.lower()
            if prefix == "phone" and cname == "WHATEVER_TEXT":
                key = "dlg.whatever_text"   # es el mismo texto que WHATEVER_TEXT
            if stem in idx:
                named.setdefault(key, idx[stem])
    return {
        "wanted_map": WANTED_MAP, "jobs": jobs, "partners": PARTNER_OF,
        "phone_book": PHONE_BOOK, "named": named,
    }


def write_campaign(camp: dict, out: Path) -> None:
    named = camp["named"]
    keys = sorted(named)
    pool = bytearray()
    entries = []
    for k in keys:
        entries.append((len(pool), named[k]))
        pool += k.encode("utf-8") + b"\x00"
    with open(out, "wb") as f:
        f.write(b"CMP1")
        f.write(bytes(camp["wanted_map"]))                       # 32 bytes
        f.write(struct.pack("<20I", *camp["jobs"]))             # 80
        f.write(bytes(camp["partners"]))                         # 20
        f.write(struct.pack("<I", len(camp["phone_book"])))
        for num, nb, alone in camp["phone_book"]:
            f.write(struct.pack("<HBB", num, nb, alone))
        f.write(struct.pack("<I", len(entries)))
        for off, tidx in entries:
            f.write(struct.pack("<II", off, tidx))
        f.write(pool)


# --------------------------------------------------------------------------
# Informe: constantes de dialogs.gd -> fichero de texto
# --------------------------------------------------------------------------
def write_dialogs_report() -> None:
    """Ayuda al port: traduce los preload("uid://...") de dialogs.gd a nombres."""
    REPORTS.mkdir(parents=True, exist_ok=True)
    umap = gdre.build_uid_map()
    src = gdre.GDRE / "Objects" / "Dialog_Manager" / "dialogs.gd"
    lines = src.read_text(encoding="utf-8", errors="replace").splitlines()
    out_lines = []
    for line in lines:
        m = re.match(r'^const\s+(\w+)\s*=\s*preload\("(uid://[a-z0-9]+)"\)', line.strip())
        if m:
            path = umap.get(m.group(2), "?")
            out_lines.append(f"{m.group(1):45s} -> {Path(path).stem}")
        else:
            out_lines.append(line)
    (REPORTS / "dialogs_resolved.gd").write_text("\n".join(out_lines), encoding="utf-8")


def main() -> int:
    ap = argparse.ArgumentParser(description="Datos del juego -> romfs/data/*.bin")
    ap.add_argument("--report", action="store_true", help="escribir informes en extract/reports/")
    args = ap.parse_args()

    if not gdre.GDRE.is_dir():
        raise SystemExit("No existe extract/gdre (ejecuta antes GDRE Tools --recover)")

    print("Leyendo textos...")
    texts = build_texts()
    write_texts(texts, OUT / "texts.bin")
    print(f"  {len(texts)} textos -> {OUT / 'texts.bin'}")

    print("Leyendo vecinos de la Campana...")
    neighbors = build_neighbors()
    write_neighbors(neighbors, OUT / "neighbors.bin")
    print(f"  {len(neighbors)} vecinos -> {OUT / 'neighbors.bin'}")
    for n in neighbors:
        print(f"   {n['index']:2d}  {n['name']} {n['last_name']:<14} {n['apartment']}  "
              f"DNI {n['id']}  {n['exp_date']}  pers={n['personality']}  "
              f"{'M' if n['is_female'] else 'H'}")

    print("Tablas de dialogo...")
    dialogs = build_dialogs(texts)
    write_dialogs(dialogs, OUT / "dialogs.bin")
    print(f"  {len(dialogs['tables'])} tablas x 7 + {len(dialogs['singles'])} especiales -> {OUT / 'dialogs.bin'}")

    print("Datos de la Campana...")
    camp = build_campaign(texts)
    write_campaign(camp, OUT / "campaign.bin")
    print(f"  {len(camp['phone_book'])} telefonos, {len(camp['named'])} textos con nombre -> {OUT / 'campaign.bin'}")

    if args.report:
        write_dialogs_report()
        print(f"Informe -> {REPORTS / 'dialogs_resolved.gd'}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
