#!/usr/bin/env python3
"""Auditoria de concordancia entre maparadar.asc e limites maxspeed do OpenStreetMap."""

from __future__ import annotations

import argparse
import collections
import csv
import json
import math
import os
import re
import sys
import time
from dataclasses import dataclass
from typing import Iterable, Optional

import requests

DEFAULT_MAPARADAR_PATH = os.path.join(
    "other_projects", "AutoMonitor", "app", "src", "main", "assets", "maparadar.asc"
)
DEFAULT_CENTER_LAT = -15.7939
DEFAULT_CENTER_LON = -47.8828
DEFAULT_RADIUS_KM = 30.0
DEFAULT_REGION_NAME = "brasilia-30km"
DEFAULT_CACHE_PATH = os.path.join("dist", "osm_brasilia_30km.json")
DEFAULT_RADAR_TYPES = (
    "Radar Fixo",
    "Semaforo com Radar",
    "Radar Movel",
    "Policia Rodoviaria",
)
OVERPASS_MIRRORS = (
    "https://overpass-api.de/api/interpreter",
    "https://overpass.kumi.systems/api/interpreter",
    "https://overpass.private.coffee/api/interpreter",
)
OVERPASS_USER_AGENT = "Esp32-System-Audit/1.0"
OVERPASS_TILE_THRESHOLD_DEG = 0.35
GRID_DEG = 0.005
METERS_PER_DEG_LAT = 111320.0
MPH_TO_KMH = 1.609344

# Bounding boxes (south, west, north, east) para capitais e polos brasileiros
REGION_PRESETS: dict[str, tuple[float, float, float, float]] = {
    "sp": (-23.82, -46.83, -23.36, -46.36),
    "rj": (-23.08, -43.80, -22.74, -43.10),
    "bh": (-20.06, -44.07, -19.77, -43.85),
    "curitiba": (-25.65, -49.40, -25.34, -49.18),
    "poa": (-30.27, -51.31, -29.93, -51.02),
    "df": (-16.05, -48.29, -15.50, -47.31),
    "recife": (-8.16, -35.02, -7.93, -34.86),
    "salvador": (-13.02, -38.54, -12.74, -38.30),
    "fortaleza": (-3.89, -38.64, -3.69, -38.40),
    "campinas": (-23.06, -47.24, -22.73, -46.89),
    "goiania": (-16.84, -49.44, -16.54, -49.13),
    "florianopolis": (-27.84, -48.61, -27.38, -48.35),
}

# Defaults conservadores do CTB (usados somente para avaliar fallback em vias sem maxspeed)
CTB_HIGHWAY_DEFAULTS_KMH: dict[str, int] = {
    "living_street": 20,
    "residential": 30,
    "unclassified": 40,
    "tertiary": 50,
    "tertiary_link": 50,
    "secondary": 60,
    "secondary_link": 60,
    "primary": 60,
    "primary_link": 60,
    "trunk": 80,
    "trunk_link": 80,
    "motorway": 100,
    "motorway_link": 100,
}
DRIVABLE_HIGHWAYS = frozenset(CTB_HIGHWAY_DEFAULTS_KMH.keys())
DRIVABLE_HIGHWAY_REGEX = "^(" + "|".join(sorted(DRIVABLE_HIGHWAYS)) + ")$"

SPEED_IN_LABEL_RE = re.compile(r"(\d+)\s*km", re.IGNORECASE)
OSM_SPEED_RE = re.compile(r"^\s*(\d+(?:\.\d+)?)\s*(km/h|kmh|kph|mph)?\s*$", re.IGNORECASE)


class AuditError(RuntimeError):
    """Erro operacional esperado no utilitario de auditoria."""


@dataclass(frozen=True)
class BBox:
    south: float
    west: float
    north: float
    east: float

    def contains(self, lat: float, lon: float) -> bool:
        return self.south <= lat <= self.north and self.west <= lon <= self.east


@dataclass(frozen=True)
class RadarPoint:
    lat: float
    lon: float
    kind: str
    speed_kmh: int
    raw_info: str


@dataclass(frozen=True)
class OsmWay:
    way_id: int
    name: str
    highway: str
    explicit_speeds: tuple[int, ...]
    ctb_fallback: Optional[int]
    coords: tuple[tuple[float, float], ...]


@dataclass(frozen=True)
class AuditResult:
    radar: RadarPoint
    status: str  # EXACT, OSM_HIGHER, OSM_LOWER, NO_MAXSPEED, NO_ROAD
    nearest_way: Optional[OsmWay]
    distance_m: Optional[float]
    matched_osm_speed: Optional[int]
    any_nearby_exact_match: bool
    ctb_status: Optional[str]  # EXACT, CTB_HIGHER, CTB_LOWER, NO_FALLBACK


@dataclass(frozen=True)
class AuditSummary:
    region_label: str
    bbox: BBox
    total_radars: int
    radars_by_type: dict[str, int]
    total_osm_ways: int
    explicit_osm_ways: int
    total_osm_segments: int
    explicit_osm_segments: int
    est_sqlite_explicit_mb: float
    est_sqlite_all_mb: float
    status_counts: dict[str, int]
    explicit_evaluated: int
    exact_nearest_count: int
    exact_any_nearby_count: int
    osm_higher_count: int
    osm_lower_count: int
    delta_buckets: dict[str, int]
    ctb_evaluated: int
    ctb_exact_count: int
    ctb_higher_count: int
    ctb_lower_count: int
    by_speed: dict[int, dict[str, int]]
    by_type: dict[str, dict[str, int]]
    top_risks: list[AuditResult]


def parse_bbox_str(raw: str) -> BBox:
    parts = [p.strip() for p in (raw or "").split(",")]
    if len(parts) != 4:
        raise AuditError(f"bbox invalida: '{raw}'. Esperado 'south,west,north,east'.")
    try:
        south, west, north, east = (float(p) for p in parts)
    except ValueError as exc:
        raise AuditError(f"bbox contem numero invalido: '{raw}'.") from exc
    if not (-90.0 <= south < north <= 90.0 and -180.0 <= west < east <= 180.0):
        raise AuditError(f"bbox fora dos limites validos: '{raw}'.")
    return BBox(south=south, west=west, north=north, east=east)


def bbox_from_center(lat: float, lon: float, radius_km: float) -> BBox:
    if not (-90.0 <= lat <= 90.0 and -180.0 <= lon <= 180.0):
        raise AuditError(f"Centro invalido: ({lat}, {lon}).")
    if radius_km <= 0.0:
        raise AuditError(f"Raio invalido: {radius_km} km (deve ser > 0).")
    dlat = (radius_km * 1000.0) / METERS_PER_DEG_LAT
    cos_lat = max(math.cos(math.radians(lat)), 0.1)
    dlon = (radius_km * 1000.0) / (METERS_PER_DEG_LAT * cos_lat)
    return BBox(
        south=max(-90.0, lat - dlat),
        west=max(-180.0, lon - dlon),
        north=min(90.0, lat + dlat),
        east=min(180.0, lon + dlon),
    )


def haversine_m(lat1: float, lon1: float, lat2: float, lon2: float) -> float:
    r = 6371000.0
    p1 = math.radians(lat1)
    p2 = math.radians(lat2)
    dp = math.radians(lat2 - lat1)
    dl = math.radians(lon2 - lon1)
    a = math.sin(dp / 2.0) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2.0) ** 2
    return 2.0 * r * math.atan2(math.sqrt(a), math.sqrt(max(0.0, 1.0 - a)))


def parse_maparadar_line(line: str) -> Optional[RadarPoint]:
    """Faz parse de 'lon, lat, \"Radar Fixo - 60 km\\h\"'."""
    stripped = (line or "").strip()
    if not stripped or stripped.startswith("#"):
        return None
    parts = stripped.split(",", 2)
    if len(parts) < 3:
        return None
    try:
        lon = float(parts[0].strip())
        lat = float(parts[1].strip())
    except ValueError:
        return None
    if not (-90.0 <= lat <= 90.0 and -180.0 <= lon <= 180.0):
        return None

    info = parts[2].strip().strip('"').strip()
    if not info:
        return None
    kind = info.split("-", 1)[0].strip()
    match = SPEED_IN_LABEL_RE.search(info)
    speed = int(match.group(1)) if match else 0
    return RadarPoint(lat=lat, lon=lon, kind=kind, speed_kmh=speed, raw_info=info)


def load_maparadar(
    path: str,
    bbox: BBox,
    allowed_types: Optional[set[str]] = None,
    center: Optional[tuple[float, float]] = None,
    radius_km: Optional[float] = None,
) -> list[RadarPoint]:
    if not os.path.isfile(path):
        raise AuditError(f"Arquivo maparadar nao encontrado: {path}")
    allowed_norm = (
        {t.strip().lower() for t in allowed_types if t.strip()} if allowed_types else None
    )
    points: list[RadarPoint] = []
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            pt = parse_maparadar_line(line)
            if pt is None or pt.speed_kmh <= 0:
                continue
            if allowed_norm is not None and pt.kind.lower() not in allowed_norm:
                continue
            if not bbox.contains(pt.lat, pt.lon):
                continue
            if center is not None and radius_km is not None:
                if haversine_m(center[0], center[1], pt.lat, pt.lon) > radius_km * 1000.0:
                    continue
            points.append(pt)
    return points


def parse_osm_maxspeed_values(tags: dict[str, str]) -> tuple[int, ...]:
    """Extrai limites numericos em km/h de maxspeed, :forward e :backward."""
    speeds: set[int] = set()
    for key in ("maxspeed", "maxspeed:forward", "maxspeed:backward"):
        raw = tags.get(key)
        if not raw:
            continue
        match = OSM_SPEED_RE.match(raw)
        if not match:
            continue
        value = float(match.group(1))
        unit = (match.group(2) or "km/h").lower()
        if unit == "mph":
            value *= MPH_TO_KMH
        rounded = int(round(value))
        if 5 <= rounded <= 200:
            speeds.add(rounded)
    return tuple(sorted(speeds))


def infer_ctb_fallback_kmh(highway: str) -> Optional[int]:
    return CTB_HIGHWAY_DEFAULTS_KMH.get((highway or "").strip().lower())


def parse_overpass_json(data: dict) -> list[OsmWay]:
    ways: list[OsmWay] = []
    for elem in data.get("elements") or []:
        if elem.get("type") != "way":
            continue
        tags = elem.get("tags") or {}
        highway = str(tags.get("highway") or "").strip().lower()
        if highway not in DRIVABLE_HIGHWAYS:
            continue
        geom = elem.get("geometry") or []
        coords = tuple(
            (float(node["lat"]), float(node["lon"]))
            for node in geom
            if "lat" in node and "lon" in node
        )
        if len(coords) < 2:
            continue
        ways.append(
            OsmWay(
                way_id=int(elem.get("id", 0)),
                name=str(tags.get("name") or tags.get("ref") or "(sem nome)"),
                highway=highway,
                explicit_speeds=parse_osm_maxspeed_values(tags),
                ctb_fallback=infer_ctb_fallback_kmh(highway),
                coords=coords,
            )
        )
    return ways


def load_osm_ways_from_json(path: str) -> list[OsmWay]:
    if not os.path.isfile(path):
        raise AuditError(f"Arquivo JSON do OSM nao encontrado: {path}")
    with open(path, "r", encoding="utf-8") as fh:
        data = json.load(fh)
    return parse_overpass_json(data)


def _split_bbox_tiles(bbox: BBox, threshold_deg: float = OVERPASS_TILE_THRESHOLD_DEG) -> list[BBox]:
    lat_span = bbox.north - bbox.south
    lon_span = bbox.east - bbox.west
    if lat_span <= threshold_deg and lon_span <= threshold_deg:
        return [bbox]
    mid_lat = (bbox.south + bbox.north) / 2.0
    mid_lon = (bbox.west + bbox.east) / 2.0
    return [
        BBox(bbox.south, bbox.west, mid_lat, mid_lon),
        BBox(bbox.south, mid_lon, mid_lat, bbox.east),
        BBox(mid_lat, bbox.west, bbox.north, mid_lon),
        BBox(mid_lat, mid_lon, bbox.north, bbox.east),
    ]


def _fetch_overpass_tile(bbox: BBox, timeout_s: int) -> dict:
    query = (
        f"[out:json][timeout:{timeout_s}];"
        f'way["highway"~"{DRIVABLE_HIGHWAY_REGEX}"]'
        f"({bbox.south:.6f},{bbox.west:.6f},{bbox.north:.6f},{bbox.east:.6f});"
        "out geom;"
    )
    headers = {"User-Agent": OVERPASS_USER_AGENT}
    last_error = ""
    for url in OVERPASS_MIRRORS:
        try:
            print(f"[OSM] Consultando {url}...")
            resp = requests.post(
                url,
                data={"data": query},
                headers=headers,
                timeout=timeout_s + 20,
            )
            if resp.status_code == 200:
                return resp.json()
            last_error = f"{url} -> HTTP {resp.status_code}"
        except Exception as exc:  # noqa: BLE001
            last_error = f"{url} -> {exc}"
    raise AuditError(
        f"Falha ao consultar Overpass API ({last_error}). "
        "Tente uma area menor ou forneca --osm-json / --osm-pbf."
    )


def fetch_overpass_highways(
    bbox: BBox,
    cache_path: Optional[str] = None,
    timeout_s: int = 120,
) -> list[OsmWay]:
    """Consulta vias trafegaveis via Overpass API com tiling 2x2, mirrors e cache em disco."""
    if cache_path and os.path.isfile(cache_path):
        print(f"[OSM] Usando cache local: {cache_path}")
        return load_osm_ways_from_json(cache_path)

    tiles = _split_bbox_tiles(bbox)
    merged_by_id: dict[int, dict] = {}
    for idx, tile in enumerate(tiles, start=1):
        if len(tiles) > 1:
            print(
                f"[OSM] Tile {idx}/{len(tiles)} "
                f"({tile.south:.4f},{tile.west:.4f},{tile.north:.4f},{tile.east:.4f})"
            )
        tile_data = _fetch_overpass_tile(tile, timeout_s=timeout_s)
        for elem in tile_data.get("elements") or []:
            if elem.get("type") == "way" and "id" in elem:
                merged_by_id[int(elem["id"])] = elem
        if idx < len(tiles):
            time.sleep(1.0)

    data = {"elements": list(merged_by_id.values())}
    if cache_path:
        parent = os.path.dirname(os.path.abspath(cache_path))
        if parent:
            os.makedirs(parent, exist_ok=True)
        with open(cache_path, "w", encoding="utf-8") as fh:
            json.dump(data, fh)
        print(f"[OSM] Cache salvo em: {cache_path} ({len(merged_by_id)} vias)")

    return parse_overpass_json(data)


def load_osm_ways_from_pbf(path: str, bbox: BBox) -> list[OsmWay]:
    """Carrega vias de um .osm.pbf offline (requer pacote opcional pyosmium)."""
    if not os.path.isfile(path):
        raise AuditError(f"Arquivo PBF nao encontrado: {path}")
    try:
        import osmium  # type: ignore[import-not-found]
    except ImportError as exc:
        raise AuditError(
            "Leitura direta de .osm.pbf requer 'osmium' instalado (pip install osmium). "
            "Alternativa sem deps extras: use Overpass (--preset/--center/--bbox) ou --osm-json."
        ) from exc

    collected: list[OsmWay] = []

    class WayHandler(osmium.SimpleHandler):  # type: ignore[misc]
        def way(self, w) -> None:  # noqa: ANN001
            highway = str(w.tags.get("highway") or "").strip().lower()
            if highway not in DRIVABLE_HIGHWAYS:
                return
            coords: list[tuple[float, float]] = []
            in_box = False
            for node in w.nodes:
                if not node.location.valid():
                    continue
                lat = node.location.lat
                lon = node.location.lon
                coords.append((lat, lon))
                if bbox.contains(lat, lon):
                    in_box = True
            if not in_box or len(coords) < 2:
                return
            tags = {k: v for k, v in w.tags}
            collected.append(
                OsmWay(
                    way_id=int(w.id),
                    name=str(tags.get("name") or tags.get("ref") or "(sem nome)"),
                    highway=str(highway),
                    explicit_speeds=parse_osm_maxspeed_values(tags),
                    ctb_fallback=infer_ctb_fallback_kmh(str(highway)),
                    coords=tuple(coords),
                )
            )

    handler = WayHandler()
    handler.apply_file(path, locations=True)
    return collected


def point_to_segment_distance_m(
    lat: float,
    lon: float,
    lat1: float,
    lon1: float,
    lat2: float,
    lon2: float,
) -> float:
    """Distancia minima em metros de um ponto (lat, lon) a um segmento via projecao local."""
    cos_lat = max(math.cos(math.radians(lat)), 0.1)
    scale_x = METERS_PER_DEG_LAT * cos_lat
    scale_y = METERS_PER_DEG_LAT

    ax = (lon1 - lon) * scale_x
    ay = (lat1 - lat) * scale_y
    bx = (lon2 - lon) * scale_x
    by = (lat2 - lat) * scale_y

    abx = bx - ax
    aby = by - ay
    ab_len_sq = abx * abx + aby * aby
    if ab_len_sq <= 1e-12:
        return math.hypot(ax, ay)

    t = -(ax * abx + ay * aby) / ab_len_sq
    if t < 0.0:
        t = 0.0
    elif t > 1.0:
        t = 1.0
    px = ax + t * abx
    py = ay + t * aby
    return math.hypot(px, py)


class SpatialRoadIndex:
    """Indice em grade (~550 m) para acelerar consulta de segmentos proximos."""

    def __init__(self, ways: Iterable[OsmWay], cell_deg: float = GRID_DEG) -> None:
        self._cell_deg = cell_deg
        self._buckets: dict[tuple[int, int], list[tuple[OsmWay, float, float, float, float]]] = (
            collections.defaultdict(list)
        )
        for way in ways:
            coords = way.coords
            for i in range(len(coords) - 1):
                lat1, lon1 = coords[i]
                lat2, lon2 = coords[i + 1]
                r_min = int(math.floor(min(lat1, lat2) / cell_deg))
                r_max = int(math.floor(max(lat1, lat2) / cell_deg))
                c_min = int(math.floor(min(lon1, lon2) / cell_deg))
                c_max = int(math.floor(max(lon1, lon2) / cell_deg))
                seg = (way, lat1, lon1, lat2, lon2)
                for r in range(r_min, r_max + 1):
                    for c in range(c_min, c_max + 1):
                        self._buckets[(r, c)].append(seg)

    def query_ways_within(
        self, lat: float, lon: float, max_dist_m: float
    ) -> list[tuple[OsmWay, float]]:
        dlat = max_dist_m / METERS_PER_DEG_LAT
        cos_lat = max(math.cos(math.radians(lat)), 0.1)
        dlon = max_dist_m / (METERS_PER_DEG_LAT * cos_lat)
        r_min = int(math.floor((lat - dlat) / self._cell_deg))
        r_max = int(math.floor((lat + dlat) / self._cell_deg))
        c_min = int(math.floor((lon - dlon) / self._cell_deg))
        c_max = int(math.floor((lon + dlon) / self._cell_deg))

        best_by_way: dict[int, tuple[OsmWay, float]] = {}
        for r in range(r_min, r_max + 1):
            for c in range(c_min, c_max + 1):
                for way, lat1, lon1, lat2, lon2 in self._buckets.get((r, c), ()):
                    dist = point_to_segment_distance_m(lat, lon, lat1, lon1, lat2, lon2)
                    if dist <= max_dist_m:
                        prev = best_by_way.get(way.way_id)
                        if prev is None or dist < prev[1]:
                            best_by_way[way.way_id] = (way, dist)
        return sorted(best_by_way.values(), key=lambda item: item[1])


def _select_matched_speed(radar_speed: int, osm_speeds: tuple[int, ...]) -> tuple[str, int]:
    if radar_speed in osm_speeds:
        return "EXACT", radar_speed
    closest = min(osm_speeds, key=lambda spd: abs(spd - radar_speed))
    if closest > radar_speed:
        return "OSM_HIGHER", closest
    return "OSM_LOWER", closest


def run_audit(
    radars: list[RadarPoint],
    ways: list[OsmWay],
    max_dist_m: float = 35.0,
) -> list[AuditResult]:
    index = SpatialRoadIndex(ways)
    prefer_explicit_dist = min(25.0, max_dist_m)
    results: list[AuditResult] = []

    for radar in radars:
        candidates = index.query_ways_within(radar.lat, radar.lon, max_dist_m)
        if not candidates:
            results.append(
                AuditResult(
                    radar=radar,
                    status="NO_ROAD",
                    nearest_way=None,
                    distance_m=None,
                    matched_osm_speed=None,
                    any_nearby_exact_match=False,
                    ctb_status=None,
                )
            )
            continue

        any_exact = any(radar.speed_kmh in way.explicit_speeds for way, _dist in candidates)

        # Prefere via com maxspeed explicito dentro de min(25m, max_dist_m) para reduzir ruido de calcada/ramo
        chosen_way, chosen_dist = candidates[0]
        for way, dist in candidates:
            if dist > prefer_explicit_dist:
                break
            if way.explicit_speeds:
                chosen_way, chosen_dist = way, dist
                break

        if chosen_way.explicit_speeds:
            status, matched_speed = _select_matched_speed(
                radar.speed_kmh, chosen_way.explicit_speeds
            )
            ctb_status = None
        else:
            status = "NO_MAXSPEED"
            matched_speed = None
            if chosen_way.ctb_fallback is None:
                ctb_status = "NO_FALLBACK"
            elif chosen_way.ctb_fallback == radar.speed_kmh:
                ctb_status = "EXACT"
            elif chosen_way.ctb_fallback > radar.speed_kmh:
                ctb_status = "CTB_HIGHER"
            else:
                ctb_status = "CTB_LOWER"

        results.append(
            AuditResult(
                radar=radar,
                status=status,
                nearest_way=chosen_way,
                distance_m=chosen_dist,
                matched_osm_speed=matched_speed,
                any_nearby_exact_match=any_exact,
                ctb_status=ctb_status,
            )
        )
    return results


def summarize_audit(
    region_label: str,
    bbox: BBox,
    radars: list[RadarPoint],
    ways: list[OsmWay],
    results: list[AuditResult],
    top_n: int = 15,
) -> AuditSummary:
    status_counts: dict[str, int] = {
        "EXACT": 0,
        "OSM_HIGHER": 0,
        "OSM_LOWER": 0,
        "NO_MAXSPEED": 0,
        "NO_ROAD": 0,
    }
    radars_by_type: dict[str, int] = collections.Counter(r.kind for r in radars)
    delta_buckets: dict[str, int] = {
        "0": 0,
        "+10": 0,
        "+20": 0,
        ">=+30": 0,
        "-10": 0,
        "-20": 0,
        "<=-30": 0,
    }
    by_speed: dict[int, dict[str, int]] = collections.defaultdict(
        lambda: {"total": 0, "explicit": 0, "exact": 0, "higher": 0, "lower": 0}
    )
    by_type: dict[str, dict[str, int]] = collections.defaultdict(
        lambda: {"total": 0, "explicit": 0, "exact": 0, "higher": 0, "lower": 0}
    )

    exact_any_nearby = 0
    ctb_exact = 0
    ctb_higher = 0
    ctb_lower = 0
    ctb_evaluated = 0
    risks: list[AuditResult] = []

    for res in results:
        status_counts[res.status] = status_counts.get(res.status, 0) + 1
        sp_row = by_speed[res.radar.speed_kmh]
        ty_row = by_type[res.radar.kind]
        sp_row["total"] += 1
        ty_row["total"] += 1

        if res.status in ("EXACT", "OSM_HIGHER", "OSM_LOWER"):
            sp_row["explicit"] += 1
            ty_row["explicit"] += 1
            if res.any_nearby_exact_match:
                exact_any_nearby += 1
            diff = (res.matched_osm_speed or 0) - res.radar.speed_kmh
            if diff == 0:
                sp_row["exact"] += 1
                ty_row["exact"] += 1
                delta_buckets["0"] += 1
            elif diff > 0:
                sp_row["higher"] += 1
                ty_row["higher"] += 1
                risks.append(res)
                if diff <= 10:
                    delta_buckets["+10"] += 1
                elif diff <= 20:
                    delta_buckets["+20"] += 1
                else:
                    delta_buckets[">=+30"] += 1
            else:
                sp_row["lower"] += 1
                ty_row["lower"] += 1
                if diff >= -10:
                    delta_buckets["-10"] += 1
                elif diff >= -20:
                    delta_buckets["-20"] += 1
                else:
                    delta_buckets["<=-30"] += 1
        elif res.status == "NO_MAXSPEED" and res.ctb_status in (
            "EXACT",
            "CTB_HIGHER",
            "CTB_LOWER",
        ):
            ctb_evaluated += 1
            if res.ctb_status == "EXACT":
                ctb_exact += 1
            elif res.ctb_status == "CTB_HIGHER":
                ctb_higher += 1
            else:
                ctb_lower += 1

    total_segments = sum(max(0, len(w.coords) - 1) for w in ways)
    explicit_ways = [w for w in ways if w.explicit_speeds]
    explicit_segments = sum(max(0, len(w.coords) - 1) for w in explicit_ways)
    # Estimativa conservadora para SQLite + indice R-Tree (~120 bytes por segmento)
    est_sqlite_explicit_mb = (explicit_segments * 120.0) / (1024.0 * 1024.0)
    est_sqlite_all_mb = (total_segments * 120.0) / (1024.0 * 1024.0)

    risks.sort(
        key=lambda r: (
            -((r.matched_osm_speed or 0) - r.radar.speed_kmh),
            r.distance_m or 999.0,
        )
    )
    explicit_evaluated = (
        status_counts["EXACT"] + status_counts["OSM_HIGHER"] + status_counts["OSM_LOWER"]
    )
    return AuditSummary(
        region_label=region_label,
        bbox=bbox,
        total_radars=len(radars),
        radars_by_type=dict(sorted(radars_by_type.items(), key=lambda i: -i[1])),
        total_osm_ways=len(ways),
        explicit_osm_ways=len(explicit_ways),
        total_osm_segments=total_segments,
        explicit_osm_segments=explicit_segments,
        est_sqlite_explicit_mb=est_sqlite_explicit_mb,
        est_sqlite_all_mb=est_sqlite_all_mb,
        status_counts=status_counts,
        explicit_evaluated=explicit_evaluated,
        exact_nearest_count=status_counts["EXACT"],
        exact_any_nearby_count=exact_any_nearby,
        osm_higher_count=status_counts["OSM_HIGHER"],
        osm_lower_count=status_counts["OSM_LOWER"],
        delta_buckets=delta_buckets,
        ctb_evaluated=ctb_evaluated,
        ctb_exact_count=ctb_exact,
        ctb_higher_count=ctb_higher,
        ctb_lower_count=ctb_lower,
        by_speed=dict(sorted(by_speed.items())),
        by_type=dict(sorted(by_type.items(), key=lambda i: -i[1]["total"])),
        top_risks=risks[:top_n],
    )


def _pct(num: int, den: int) -> str:
    if den <= 0:
        return "0.0%"
    return f"{(100.0 * num) / den:.1f}%"


def format_report_markdown(summary: AuditSummary) -> str:
    b = summary.bbox
    lines = [
        f"# Auditoria de Concordância: `maparadar.asc` × OpenStreetMap",
        "",
        f"- **Região:** `{summary.region_label}` (`{b.south:.4f}, {b.west:.4f}, {b.north:.4f}, {b.east:.4f}`)",
        f"- **Radares analisados:** **{summary.total_radars}**",
        f"- **Vias OSM na área:** **{summary.total_osm_ways}** ({summary.explicit_osm_ways} com `maxspeed` explícito — {_pct(summary.explicit_osm_ways, summary.total_osm_ways)})",
        f"- **Estimativa SQLite R-Tree offline:** ~**{summary.est_sqlite_explicit_mb:.2f} MB** (só `maxspeed` explícito) | ~**{summary.est_sqlite_all_mb:.2f} MB** (todas as vias)",
        "",
        "## 1. Cobertura OSM nos pontos de radar",
        "",
        "| Status | Quantidade | % do total |",
        "| :--- | ---: | ---: |",
        f"| Com `maxspeed` explícito | {summary.explicit_evaluated} | {_pct(summary.explicit_evaluated, summary.total_radars)} |",
        f"| Via encontrada sem `maxspeed` | {summary.status_counts['NO_MAXSPEED']} | {_pct(summary.status_counts['NO_MAXSPEED'], summary.total_radars)} |",
        f"| Nenhuma via no raio | {summary.status_counts['NO_ROAD']} | {_pct(summary.status_counts['NO_ROAD'], summary.total_radars)} |",
        "",
        "## 2. Índice real de concordância (apenas vias com `maxspeed` explícito)",
        "",
        "| Métrica | Quantidade | % |",
        "| :--- | ---: | ---: |",
        f"| **Exato (via mais próxima)** | {summary.exact_nearest_count} | **{_pct(summary.exact_nearest_count, summary.explicit_evaluated)}** |",
        f"| Exato (qualquer via no raio — pistas duplas/viadutos) | {summary.exact_any_nearby_count} | {_pct(summary.exact_any_nearby_count, summary.explicit_evaluated)} |",
        f"| **OSM > Radar (risco de multa)** | {summary.osm_higher_count} | **{_pct(summary.osm_higher_count, summary.explicit_evaluated)}** |",
        f"| OSM < Radar (conservador) | {summary.osm_lower_count} | {_pct(summary.osm_lower_count, summary.explicit_evaluated)} |",
        "",
        f"Distribuição de desvios (`OSM - Radar`): "
        f"`0`: {summary.delta_buckets['0']} | "
        f"`+10`: {summary.delta_buckets['+10']} | "
        f"`+20`: {summary.delta_buckets['+20']} | "
        f"`>=+30`: {summary.delta_buckets['>=+30']} | "
        f"`-10`: {summary.delta_buckets['-10']} | "
        f"`-20`: {summary.delta_buckets['-20']} | "
        f"`<=-30`: {summary.delta_buckets['<=-30']}",
        "",
        "## 3. Desempenho do fallback CTB (nas vias sem `maxspeed`)",
        "",
        f"- Avaliadas: **{summary.ctb_evaluated}** | "
        f"Exato: **{summary.ctb_exact_count}** ({_pct(summary.ctb_exact_count, summary.ctb_evaluated)}) | "
        f"CTB > Radar (risco): **{summary.ctb_higher_count}** ({_pct(summary.ctb_higher_count, summary.ctb_evaluated)}) | "
        f"CTB < Radar: **{summary.ctb_lower_count}** ({_pct(summary.ctb_lower_count, summary.ctb_evaluated)})",
        "",
        "## 4. Quebra por velocidade do radar",
        "",
        "| Radar (km/h) | Total | Com `maxspeed` | Exato | OSM > Radar | OSM < Radar |",
        "| ---: | ---: | ---: | ---: | ---: | ---: |",
    ]
    for spd, row in summary.by_speed.items():
        lines.append(
            f"| {spd} | {row['total']} | {row['explicit']} | "
            f"{row['exact']} ({_pct(row['exact'], row['explicit'])}) | "
            f"{row['higher']} | {row['lower']} |"
        )

    lines.extend(
        [
            "",
            "## 5. Quebra por tipo de radar",
            "",
            "| Tipo | Total | Com `maxspeed` | Exato | OSM > Radar | OSM < Radar |",
            "| :--- | ---: | ---: | ---: | ---: | ---: |",
        ]
    )
    for kind, row in summary.by_type.items():
        lines.append(
            f"| {kind} | {row['total']} | {row['explicit']} | "
            f"{row['exact']} ({_pct(row['exact'], row['explicit'])}) | "
            f"{row['higher']} | {row['lower']} |"
        )

    if summary.top_risks:
        lines.extend(
            [
                "",
                "## 6. Maiores divergências de risco (`OSM > Radar`)",
                "",
                "| Via | Classe | Radar | OSM | Delta | Dist. | Mapa |",
                "| :--- | :--- | ---: | ---: | ---: | ---: | :--- |",
            ]
        )
        for res in summary.top_risks:
            way = res.nearest_way
            delta = (res.matched_osm_speed or 0) - res.radar.speed_kmh
            osm_url = (
                f"https://www.openstreetmap.org/?mlat={res.radar.lat:.6f}"
                f"&mlon={res.radar.lon:.6f}#map=18/{res.radar.lat:.6f}/{res.radar.lon:.6f}"
            )
            lines.append(
                f"| {way.name if way else '-'} | `{way.highway if way else '-'}` | "
                f"{res.radar.speed_kmh} | {res.matched_osm_speed} | +{delta} | "
                f"{res.distance_m:.1f} m | [OSM]({osm_url}) |"
            )

    lines.append("")
    return "\n".join(lines)


def write_csv_report(path: str, results: list[AuditResult]) -> None:
    parent = os.path.dirname(os.path.abspath(path))
    if parent:
        os.makedirs(parent, exist_ok=True)
    with open(path, "w", encoding="utf-8", newline="") as fh:
        writer = csv.writer(fh)
        writer.writerow(
            [
                "lat",
                "lon",
                "radar_kind",
                "radar_kmh",
                "status",
                "osm_kmh",
                "delta_kmh",
                "any_nearby_exact",
                "distance_m",
                "osm_way_id",
                "osm_name",
                "osm_highway",
                "ctb_fallback_kmh",
                "ctb_status",
            ]
        )
        for res in results:
            way = res.nearest_way
            delta = (
                (res.matched_osm_speed - res.radar.speed_kmh)
                if res.matched_osm_speed is not None
                else ""
            )
            writer.writerow(
                [
                    f"{res.radar.lat:.6f}",
                    f"{res.radar.lon:.6f}",
                    res.radar.kind,
                    res.radar.speed_kmh,
                    res.status,
                    res.matched_osm_speed if res.matched_osm_speed is not None else "",
                    delta,
                    "1" if res.any_nearby_exact_match else "0",
                    f"{res.distance_m:.1f}" if res.distance_m is not None else "",
                    way.way_id if way else "",
                    way.name if way else "",
                    way.highway if way else "",
                    way.ctb_fallback if (way and way.ctb_fallback is not None) else "",
                    res.ctb_status or "",
                ]
            )


def _resolve_region(
    args: argparse.Namespace,
) -> tuple[str, BBox, Optional[tuple[float, float]], Optional[float], bool]:
    chosen = sum(bool(x) for x in (args.preset, args.bbox, args.center))
    if chosen > 1:
        raise AuditError("Informe apenas uma regiao: --preset, --bbox ou --center.")
    if chosen == 0:
        bbox = bbox_from_center(DEFAULT_CENTER_LAT, DEFAULT_CENTER_LON, args.radius_km)
        return (
            f"brasilia (r={args.radius_km:g}km)",
            bbox,
            (DEFAULT_CENTER_LAT, DEFAULT_CENTER_LON),
            args.radius_km,
            True,
        )
    if args.preset:
        key = args.preset.strip().lower()
        if key not in REGION_PRESETS:
            opts = ", ".join(sorted(REGION_PRESETS))
            raise AuditError(f"Preset desconhecido: '{args.preset}'. Disponiveis: {opts}.")
        return key, BBox(*REGION_PRESETS[key]), None, None, False
    if args.bbox:
        return "custom-bbox", parse_bbox_str(args.bbox), None, None, False

    parts = [p.strip() for p in args.center.split(",")]
    if len(parts) != 2:
        raise AuditError(f"--center invalido: '{args.center}'. Esperado 'lat,lon'.")
    try:
        lat, lon = float(parts[0]), float(parts[1])
    except ValueError as exc:
        raise AuditError(f"--center contem numero invalido: '{args.center}'.") from exc
    bbox = bbox_from_center(lat, lon, args.radius_km)
    return f"center({lat:.4f},{lon:.4f},r={args.radius_km:g}km)", bbox, (lat, lon), args.radius_km, False


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description=(
            "Auditoria de concordancia entre maparadar.asc e OpenStreetMap (maxspeed). "
            "Padrao: Brasilia (-15.7939, -47.8828), raio 30 km."
        )
    )
    parser.add_argument(
        "--preset",
        help=f"Regiao predefinida ({', '.join(sorted(REGION_PRESETS))}).",
    )
    parser.add_argument("--bbox", help="Area 'south,west,north,east'.")
    parser.add_argument("--center", help="Centro 'lat,lon' (padrao: Brasilia -15.7939,-47.8828).")
    parser.add_argument(
        "--radius-km",
        type=float,
        default=DEFAULT_RADIUS_KM,
        help="Raio em km (padrao: 30).",
    )
    parser.add_argument(
        "--maparadar",
        default=DEFAULT_MAPARADAR_PATH,
        help="Caminho do maparadar.asc.",
    )
    parser.add_argument(
        "--types",
        default=",".join(DEFAULT_RADAR_TYPES),
        help="Tipos de alerta separados por virgula.",
    )
    parser.add_argument(
        "--max-dist-m",
        type=float,
        default=35.0,
        help="Distancia maxima (m) para associar um radar a uma via OSM (padrao: 35).",
    )
    parser.add_argument("--osm-json", help="Arquivo JSON exportado da Overpass API (offline).")
    parser.add_argument("--osm-cache", help="Salva/reusa resposta da Overpass API em disco.")
    parser.add_argument("--osm-pbf", help="Arquivo .osm.pbf offline (requer pip install osmium).")
    parser.add_argument("--out-csv", help="Salva relatorio detalhado em CSV.")
    parser.add_argument("--out-md", help="Salva relatorio resumido em Markdown.")
    parser.add_argument("--top", type=int, default=15, help="Qtd. de maiores divergencias.")
    return parser


def _normalize_negative_geo_args(argv: list[str]) -> list[str]:
    """Permite passar coordenadas negativas sem '=' (ex.: --center -23.5,-46.6)."""
    out: list[str] = []
    i = 0
    while i < len(argv):
        token = argv[i]
        if token in ("--bbox", "--center") and i + 1 < len(argv) and argv[i + 1].startswith("-"):
            out.append(f"{token}={argv[i + 1]}")
            i += 2
        else:
            out.append(token)
            i += 1
    return out


def main(argv: Optional[list[str]] = None) -> int:
    parser = build_parser()
    raw_argv = list(sys.argv[1:] if argv is None else argv)
    args = parser.parse_args(_normalize_negative_geo_args(raw_argv))
    try:
        region_label, bbox, center, radius_km, is_default_region = _resolve_region(args)
        allowed_types = {t.strip() for t in args.types.split(",") if t.strip()}
        radars = load_maparadar(
            args.maparadar,
            bbox=bbox,
            allowed_types=allowed_types,
            center=center,
            radius_km=radius_km,
        )
        print(f"[RADAR] {len(radars)} ponto(s) carregado(s) em '{region_label}'.")

        cache_path = args.osm_cache
        if is_default_region and not cache_path and not args.osm_json and not args.osm_pbf:
            cache_path = DEFAULT_CACHE_PATH

        if args.osm_json:
            ways = load_osm_ways_from_json(args.osm_json)
        elif args.osm_pbf:
            ways = load_osm_ways_from_pbf(args.osm_pbf, bbox)
        else:
            ways = fetch_overpass_highways(bbox, cache_path=cache_path)
        print(f"[OSM] {len(ways)} via(s) trafegavel(is) carregada(s).")

        results = run_audit(radars, ways, max_dist_m=args.max_dist_m)
        summary = summarize_audit(
            region_label=region_label,
            bbox=bbox,
            radars=radars,
            ways=ways,
            results=results,
            top_n=args.top,
        )
        report_md = format_report_markdown(summary)
        print()
        print(report_md)

        if args.out_md:
            parent = os.path.dirname(os.path.abspath(args.out_md))
            if parent:
                os.makedirs(parent, exist_ok=True)
            with open(args.out_md, "w", encoding="utf-8", newline="\n") as fh:
                fh.write(report_md)
            print(f"[OUT] Markdown salvo em: {args.out_md}")

        if args.out_csv:
            write_csv_report(args.out_csv, results)
            print(f"[OUT] CSV salvo em: {args.out_csv}")
        return 0
    except AuditError as exc:
        print(f"[ERRO] {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
