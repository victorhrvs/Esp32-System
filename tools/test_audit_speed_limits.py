"""Testes unitarios e de fronteira para tools/audit_speed_limits.py (100% offline)."""

from __future__ import annotations

import csv
import json
import os
import sys
import tempfile
import unittest

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import audit_speed_limits as asl  # noqa: E402


class TestParsersAndGeometry(unittest.TestCase):
    def test_parse_maparadar_line_variants(self) -> None:
        pt = asl.parse_maparadar_line('-46.655000, -23.561000, "Radar Fixo - 60 km\\h"')
        self.assertIsNotNone(pt)
        assert pt is not None
        self.assertAlmostEqual(pt.lat, -23.561)
        self.assertAlmostEqual(pt.lon, -46.655)
        self.assertEqual(pt.kind, "Radar Fixo")
        self.assertEqual(pt.speed_kmh, 60)

        pt_slash = asl.parse_maparadar_line('-46.65, -23.56, "Semaforo com Radar - 50 km/h"')
        assert pt_slash is not None
        self.assertEqual(pt_slash.kind, "Semaforo com Radar")
        self.assertEqual(pt_slash.speed_kmh, 50)

        pt_zero = asl.parse_maparadar_line('-46.65, -23.56, "Lombada - 0 km\\h"')
        assert pt_zero is not None
        self.assertEqual(pt_zero.speed_kmh, 0)

        for bad in ("", "# comment", "bad,line", "abc,def,\"Radar - 60 km\\h\"", "999,999,\"X - 60\""):
            self.assertIsNone(asl.parse_maparadar_line(bad))

    def test_parse_osm_maxspeed_values(self) -> None:
        self.assertEqual(asl.parse_osm_maxspeed_values({"maxspeed": "60"}), (60,))
        self.assertEqual(asl.parse_osm_maxspeed_values({"maxspeed": "80 km/h"}), (80,))
        self.assertEqual(asl.parse_osm_maxspeed_values({"maxspeed": "50 mph"}), (80,))
        self.assertEqual(
            asl.parse_osm_maxspeed_values({"maxspeed:forward": "70", "maxspeed:backward": "50"}),
            (50, 70),
        )
        self.assertEqual(asl.parse_osm_maxspeed_values({"maxspeed": "BR:urban"}), ())
        self.assertEqual(asl.parse_osm_maxspeed_values({}), ())

    def test_point_to_segment_distance_m(self) -> None:
        # On segment
        d_on = asl.point_to_segment_distance_m(-23.56, -46.65, -23.56, -46.66, -23.56, -46.64)
        self.assertLess(d_on, 0.1)
        # Perpendicular (~11.1 m north for 0.0001 deg lat)
        d_perp = asl.point_to_segment_distance_m(-23.5599, -46.65, -23.56, -46.66, -23.56, -46.64)
        self.assertAlmostEqual(d_perp, 11.132, delta=0.5)
        # Zero-length segment
        d_deg = asl.point_to_segment_distance_m(-23.56, -46.65, -23.56, -46.65, -23.56, -46.65)
        self.assertAlmostEqual(d_deg, 0.0, delta=0.01)

    def test_bbox_validation_and_center(self) -> None:
        bbox = asl.parse_bbox_str("-23.8,-46.8,-23.4,-46.4")
        self.assertTrue(bbox.contains(-23.56, -46.65))
        self.assertFalse(bbox.contains(-22.0, -46.65))
        for bad in ("-23.4,-46.8,-23.8,-46.4", "1,2,3", "a,b,c,d"):
            with self.assertRaises(asl.AuditError):
                asl.parse_bbox_str(bad)
        cb = asl.bbox_from_center(-23.56, -46.65, 5.0)
        self.assertTrue(cb.contains(-23.56, -46.65))

    def test_default_region_is_brasilia_30km_and_filters_non_drivable(self) -> None:
        parser = asl.build_parser()
        args = parser.parse_args([])
        label, bbox, center, radius_km, is_default = asl._resolve_region(args)
        self.assertTrue(is_default)
        self.assertIn("brasilia", label)
        self.assertEqual(center, (-15.7939, -47.8828))
        self.assertEqual(radius_km, 30.0)
        self.assertTrue(bbox.contains(-15.7939, -47.8828))

        data = {
            "elements": [
                {
                    "type": "way",
                    "id": 10,
                    "tags": {"highway": "footway", "name": "Calcada"},
                    "geometry": [{"lat": -15.79, "lon": -47.88}, {"lat": -15.791, "lon": -47.88}],
                },
                {
                    "type": "way",
                    "id": 11,
                    "tags": {"highway": "service", "name": "Estacionamento"},
                    "geometry": [{"lat": -15.79, "lon": -47.88}, {"lat": -15.791, "lon": -47.88}],
                },
                {
                    "type": "way",
                    "id": 12,
                    "tags": {"highway": "primary", "name": "Eixo Monumental", "maxspeed": "60"},
                    "geometry": [{"lat": -15.79, "lon": -47.88}, {"lat": -15.791, "lon": -47.88}],
                },
            ]
        }
        ways = asl.parse_overpass_json(data)
        self.assertEqual([w.way_id for w in ways], [12])


class TestEndToEndAudit(unittest.TestCase):
    def test_synthetic_audit_summary_and_exports(self) -> None:
        bbox = asl.BBox(-23.60, -46.70, -23.50, -46.60)
        overpass_data = {
            "elements": [
                {
                    "type": "way",
                    "id": 1,
                    "tags": {"highway": "primary", "name": "Av. Exata", "maxspeed": "60"},
                    "geometry": [
                        {"lat": -23.5600, "lon": -46.6600},
                        {"lat": -23.5600, "lon": -46.6500},
                    ],
                },
                {
                    "type": "way",
                    "id": 2,
                    "tags": {"highway": "trunk", "name": "Av. Risco", "maxspeed": "80"},
                    "geometry": [
                        {"lat": -23.5500, "lon": -46.6600},
                        {"lat": -23.5500, "lon": -46.6500},
                    ],
                },
                {
                    "type": "way",
                    "id": 3,
                    "tags": {"highway": "secondary", "name": "Av. Conservadora", "maxspeed": "40"},
                    "geometry": [
                        {"lat": -23.5400, "lon": -46.6600},
                        {"lat": -23.5400, "lon": -46.6500},
                    ],
                },
                {
                    "type": "way",
                    "id": 4,
                    "tags": {"highway": "secondary", "name": "Av. Sem Maxspeed"},
                    "geometry": [
                        {"lat": -23.5300, "lon": -46.6600},
                        {"lat": -23.5300, "lon": -46.6500},
                    ],
                },
            ]
        }

        with tempfile.TemporaryDirectory() as tmp:
            radar_file = os.path.join(tmp, "maparadar.asc")
            with open(radar_file, "w", encoding="utf-8") as fh:
                fh.write('-46.655000, -23.560020, "Radar Fixo - 60 km\\h"\n')  # EXACT
                fh.write('-46.655000, -23.550020, "Radar Fixo - 60 km\\h"\n')  # OSM_HIGHER (+20)
                fh.write('-46.655000, -23.540020, "Semaforo com Radar - 50 km\\h"\n')  # OSM_LOWER (-10)
                fh.write('-46.655000, -23.530020, "Radar Fixo - 60 km\\h"\n')  # NO_MAXSPEED (CTB EXACT=60)
                fh.write('-46.655000, -23.510000, "Radar Fixo - 50 km\\h"\n')  # NO_ROAD
                fh.write('-46.655000, -23.560020, "Lombada - 0 km\\h"\n')  # Ignored (0 km/h)

            osm_file = os.path.join(tmp, "osm.json")
            with open(osm_file, "w", encoding="utf-8") as fh:
                json.dump(overpass_data, fh)

            out_csv = os.path.join(tmp, "audit.csv")
            out_md = os.path.join(tmp, "audit.md")

            rc = asl.main(
                [
                    "--bbox",
                    f"{bbox.south},{bbox.west},{bbox.north},{bbox.east}",
                    "--maparadar",
                    radar_file,
                    "--osm-json",
                    osm_file,
                    "--out-csv",
                    out_csv,
                    "--out-md",
                    out_md,
                ]
            )
            self.assertEqual(rc, 0)

            with open(out_md, "r", encoding="utf-8") as fh:
                md_text = fh.read()
            self.assertIn("Av. Risco", md_text)
            self.assertIn("+20", md_text)
            self.assertIn("33.3%", md_text)  # 1/3 exact among explicit ways

            with open(out_csv, "r", encoding="utf-8", newline="") as fh:
                rows = list(csv.DictReader(fh))
            self.assertEqual(len(rows), 5)
            statuses = [r["status"] for r in rows]
            self.assertEqual(statuses, ["EXACT", "OSM_HIGHER", "OSM_LOWER", "NO_MAXSPEED", "NO_ROAD"])
            self.assertEqual(rows[3]["ctb_status"], "EXACT")


if __name__ == "__main__":
    unittest.main()
