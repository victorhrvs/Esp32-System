#!/usr/bin/env python3
"""Gera banco SQLite offline (grade espacial B-Tree) de limites maxspeed do OSM para Android."""

from __future__ import annotations

import argparse
import json
import math
import os
import sqlite3
import sys
from typing import Optional

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import audit_speed_limits as asl  # noqa: E402

DEFAULT_OSM_JSON = os.path.join("dist", "osm_brasilia_30km.json")
DEFAULT_OUTPUT_DB = os.path.join(
    "other_projects", "AutoMonitor", "app", "src", "main", "assets", "speed_limits.db"
)
DEFAULT_REGION_LABEL = "brasilia-30km"

# Constantes de grade espacial (devem ser identicas no Kotlin/Android)
SCHEMA_VERSION = "1"
CELL_DEG = 0.002
CELL_OFFSET = 100000
CELL_SHIFT = 20


def encode_cell_id(row: int, col: int) -> int:
    return ((row + CELL_OFFSET) << CELL_SHIFT) | (col + CELL_OFFSET)


def _parse_single_speed(raw: Optional[str]) -> Optional[int]:
    if not raw:
        return None
    match = asl.OSM_SPEED_RE.match(raw)
    if not match:
        return None
    value = float(match.group(1))
    unit = (match.group(2) or "km/h").lower()
    if unit == "mph":
        value *= asl.MPH_TO_KMH
    rounded = int(round(value))
    return rounded if 5 <= rounded <= 200 else None


def parse_oneway(tags: dict[str, str]) -> int:
    raw = (tags.get("oneway") or "").strip().lower()
    if raw in ("yes", "true", "1"):
        return 1
    if raw in ("-1", "reverse"):
        return -1
    return 0


def parse_directional_speeds(tags: dict[str, str]) -> tuple[Optional[int], Optional[int]]:
    base = _parse_single_speed(tags.get("maxspeed"))
    fwd = _parse_single_speed(tags.get("maxspeed:forward"))
    bwd = _parse_single_speed(tags.get("maxspeed:backward"))
    return (fwd if fwd is not None else base, bwd if bwd is not None else base)


def build_database_from_data(
    data: dict,
    output_db_path: str,
    region_label: str = DEFAULT_REGION_LABEL,
) -> tuple[int, int, int]:
    """Cria speed_limits.db a partir de JSON Overpass. Retorna (ways, segments, size_bytes)."""
    parent = os.path.dirname(os.path.abspath(output_db_path))
    if parent:
        os.makedirs(parent, exist_ok=True)
    if os.path.exists(output_db_path):
        os.remove(output_db_path)

    conn = sqlite3.connect(output_db_path)
    try:
        cur = conn.cursor()
        cur.execute("PRAGMA journal_mode = OFF;")
        cur.execute("PRAGMA synchronous = OFF;")
        cur.execute(
            """
            CREATE TABLE meta (
                key TEXT PRIMARY KEY,
                value TEXT NOT NULL
            )
            """
        )
        cur.execute(
            """
            CREATE TABLE segments (
                id INTEGER PRIMARY KEY,
                lat1 REAL NOT NULL,
                lon1 REAL NOT NULL,
                lat2 REAL NOT NULL,
                lon2 REAL NOT NULL,
                speed_fwd INTEGER,
                speed_bwd INTEGER,
                oneway INTEGER NOT NULL,
                name TEXT
            )
            """
        )
        cur.execute(
            """
            CREATE TABLE segment_cells (
                cell_id INTEGER NOT NULL,
                seg_id INTEGER NOT NULL
            )
            """
        )

        way_count = 0
        seg_id = 0
        seg_batch: list[tuple] = []
        cell_batch: list[tuple[int, int]] = []

        for elem in data.get("elements") or []:
            if elem.get("type") != "way":
                continue
            tags = elem.get("tags") or {}
            highway = str(tags.get("highway") or "").strip().lower()
            if highway not in asl.DRIVABLE_HIGHWAYS:
                continue

            speed_fwd, speed_bwd = parse_directional_speeds(tags)
            if speed_fwd is None and speed_bwd is None:
                continue

            geom = elem.get("geometry") or []
            coords = [
                (float(node["lat"]), float(node["lon"]))
                for node in geom
                if "lat" in node and "lon" in node
            ]
            if len(coords) < 2:
                continue

            oneway = parse_oneway(tags)
            name = str(tags.get("name") or tags.get("ref") or "").strip() or None
            way_count += 1

            for i in range(len(coords) - 1):
                lat1, lon1 = coords[i]
                lat2, lon2 = coords[i + 1]
                seg_id += 1
                seg_batch.append(
                    (seg_id, lat1, lon1, lat2, lon2, speed_fwd, speed_bwd, oneway, name)
                )
                r_min = int(math.floor(min(lat1, lat2) / CELL_DEG))
                r_max = int(math.floor(max(lat1, lat2) / CELL_DEG))
                c_min = int(math.floor(min(lon1, lon2) / CELL_DEG))
                c_max = int(math.floor(max(lon1, lon2) / CELL_DEG))
                for r in range(r_min, r_max + 1):
                    for c in range(c_min, c_max + 1):
                        cell_batch.append((encode_cell_id(r, c), seg_id))

            if len(seg_batch) >= 5000:
                cur.executemany(
                    "INSERT INTO segments VALUES (?,?,?,?,?,?,?,?,?)", seg_batch
                )
                cur.executemany("INSERT INTO segment_cells VALUES (?,?)", cell_batch)
                seg_batch.clear()
                cell_batch.clear()

        if seg_batch:
            cur.executemany(
                "INSERT INTO segments VALUES (?,?,?,?,?,?,?,?,?)", seg_batch
            )
            cur.executemany("INSERT INTO segment_cells VALUES (?,?)", cell_batch)

        cur.execute("CREATE INDEX idx_segment_cells_cell ON segment_cells(cell_id)")
        cur.executemany(
            "INSERT INTO meta (key, value) VALUES (?, ?)",
            [
                ("schema_version", SCHEMA_VERSION),
                ("cell_deg", str(CELL_DEG)),
                ("region", region_label),
                ("way_count", str(way_count)),
                ("segment_count", str(seg_id)),
            ],
        )
        conn.commit()
        cur.execute("ANALYZE;")
        cur.execute("VACUUM;")
    finally:
        conn.close()

    size_bytes = os.path.getsize(output_db_path)
    return way_count, seg_id, size_bytes


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Converte cache JSON da Overpass API em speed_limits.db offline para Android."
    )
    parser.add_argument("--osm-json", default=DEFAULT_OSM_JSON, help="JSON de entrada da Overpass API.")
    parser.add_argument("--out-db", default=DEFAULT_OUTPUT_DB, help="Caminho de saida do speed_limits.db.")
    parser.add_argument("--region", default=DEFAULT_REGION_LABEL, help="Identificador da regiao gravado em meta.")
    return parser


def main(argv: Optional[list[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    if not os.path.isfile(args.osm_json):
        print(f"[ERRO] Arquivo OSM JSON nao encontrado: {args.osm_json}", file=sys.stderr)
        return 1

    print(f"[DB] Lendo {args.osm_json}...")
    with open(args.osm_json, "r", encoding="utf-8") as fh:
        data = json.load(fh)

    way_count, seg_count, size_bytes = build_database_from_data(
        data=data,
        output_db_path=args.out_db,
        region_label=args.region,
    )
    print(
        f"[DB] Gerado: {args.out_db} | vias={way_count} | segmentos={seg_count} | "
        f"tamanho={size_bytes / (1024 * 1024):.2f} MB ({size_bytes} B)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
