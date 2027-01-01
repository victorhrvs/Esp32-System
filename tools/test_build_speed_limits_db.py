"""Testes unitarios offline para tools/build_speed_limits_db.py."""

from __future__ import annotations

import json
import math
import os
import sqlite3
import sys
import tempfile
import unittest

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import build_speed_limits_db as builder  # noqa: E402


class TestBuildSpeedLimitsDb(unittest.TestCase):
    def test_directional_and_oneway_parsing(self) -> None:
        self.assertEqual(builder.parse_oneway({"oneway": "yes"}), 1)
        self.assertEqual(builder.parse_oneway({"oneway": "-1"}), -1)
        self.assertEqual(builder.parse_oneway({}), 0)
        self.assertEqual(
            builder.parse_directional_speeds({"maxspeed": "60", "maxspeed:forward": "80"}),
            (80, 60),
        )
        self.assertEqual(
            builder.parse_directional_speeds({"maxspeed:backward": "50 mph"}),
            (None, 80),
        )
        self.assertEqual(builder.parse_directional_speeds({"maxspeed": "BR:urban"}), (None, None))

    def test_build_and_spatial_query(self) -> None:
        sample = {
            "elements": [
                {
                    "type": "way",
                    "id": 1,
                    "tags": {
                        "highway": "trunk",
                        "name": "Eixo Monumental",
                        "maxspeed": "60",
                        "oneway": "yes",
                    },
                    "geometry": [
                        {"lat": -15.7939, "lon": -47.8850},
                        {"lat": -15.7939, "lon": -47.8800},
                    ],
                },
                {
                    "type": "way",
                    "id": 2,
                    "tags": {
                        "highway": "primary",
                        "name": "Via Dupla",
                        "maxspeed:forward": "70",
                        "maxspeed:backward": "50",
                    },
                    "geometry": [
                        {"lat": -15.7900, "lon": -47.8820},
                        {"lat": -15.7910, "lon": -47.8820},
                    ],
                },
                {
                    "type": "way",
                    "id": 3,
                    "tags": {"highway": "secondary", "name": "Sem Maxspeed"},
                    "geometry": [
                        {"lat": -15.7920, "lon": -47.8820},
                        {"lat": -15.7930, "lon": -47.8820},
                    ],
                },
                {
                    "type": "way",
                    "id": 4,
                    "tags": {"highway": "footway", "name": "Calcada", "maxspeed": "10"},
                    "geometry": [
                        {"lat": -15.7939, "lon": -47.8850},
                        {"lat": -15.7939, "lon": -47.8800},
                    ],
                },
            ]
        }

        with tempfile.TemporaryDirectory() as tmp:
            osm_path = os.path.join(tmp, "osm.json")
            db_path = os.path.join(tmp, "speed_limits.db")
            with open(osm_path, "w", encoding="utf-8") as fh:
                json.dump(sample, fh)

            rc = builder.main(
                ["--osm-json", osm_path, "--out-db", db_path, "--region", "test-bsb"]
            )
            self.assertEqual(rc, 0)
            self.assertTrue(os.path.isfile(db_path))

            conn = sqlite3.connect(db_path)
            try:
                meta = dict(conn.execute("SELECT key, value FROM meta").fetchall())
                self.assertEqual(meta["schema_version"], "1")
                self.assertEqual(meta["way_count"], "2")
                self.assertEqual(meta["segment_count"], "2")

                cell_id = builder.encode_cell_id(
                    int(math.floor(-15.7939 / builder.CELL_DEG)),
                    int(math.floor(-47.8825 / builder.CELL_DEG)),
                )
                rows = conn.execute(
                    """
                    SELECT DISTINCT s.name, s.speed_fwd, s.speed_bwd, s.oneway
                    FROM segment_cells c
                    JOIN segments s ON s.id = c.seg_id
                    WHERE c.cell_id = ?
                    """,
                    (cell_id,),
                ).fetchall()
                self.assertEqual(rows, [("Eixo Monumental", 60, 60, 1)])
            finally:
                conn.close()


if __name__ == "__main__":
    unittest.main()
