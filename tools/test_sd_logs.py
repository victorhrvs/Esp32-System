#!/usr/bin/env python3
"""Testes unitarios para tools/sd_logs.py."""

from __future__ import annotations

import json
import os
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, HTTPServer
from urllib.parse import parse_qs, urlparse

import ota_tool
import sd_logs


class _MockSdLogsState:
    def __init__(self, pin: str) -> None:
        self.pin = pin
        self.files = {
            "sys_boot_0001.log": (
                "[--:--:--] I (10) main: Backlight -> OFF\n"
                "[--:--:--] W (20) ble_service: OBD2 disconnected\n"
                "[--:--:--] I (30) obd_reader: CAR_STATE: OFF -> ON\n"
            ).encode("utf-8"),
            "sys_20261231_230000.log": (
                "[23:00:01] I (40) phone_sync: GPS 0xFF52 first rx\n"
                "[23:00:02] I (50) phone_sync: R-19 updated: 0 -> 60 km/h\n"
            ).encode("utf-8"),
        }
        self.corrupt_file: str | None = None
        self.cleared = False
        self.stopped = False


def _start_mock_server(state: _MockSdLogsState) -> tuple[HTTPServer, threading.Thread]:
    class Handler(BaseHTTPRequestHandler):
        def _auth_ok(self) -> bool:
            return self.headers.get("X-OTA-Pin", "") == state.pin

        def _send_json(self, code: int, obj: dict) -> None:
            raw = json.dumps(obj).encode("utf-8")
            self.send_response(code)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(raw)))
            self.end_headers()
            self.wfile.write(raw)

        def do_GET(self) -> None:  # noqa: N802
            parsed = urlparse(self.path)
            if not self._auth_ok():
                self.send_response(401)
                self.end_headers()
                return
            if parsed.path == "/sdlogs/list":
                items = [{"name": k, "size": len(v)} for k, v in state.files.items()]
                total = sum(x["size"] for x in items)
                self._send_json(200, {"files": items, "total_bytes": total, "dropped_bytes": 0})
                return
            if parsed.path == "/sdlogs/file":
                q = parse_qs(parsed.query)
                name = (q.get("name") or [""])[0]
                if not sd_logs.is_safe_log_filename(name) or name not in state.files:
                    self.send_response(404)
                    self.end_headers()
                    return
                body = state.files[name]
                if state.corrupt_file == name:
                    body = body[:-3]
                self.send_response(200)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return
            self.send_response(404)
            self.end_headers()

        def do_POST(self) -> None:  # noqa: N802
            if not self._auth_ok():
                self.send_response(401)
                self.end_headers()
                return
            if self.path == "/sdlogs/clear":
                deleted = len(state.files)
                state.files.clear()
                state.cleared = True
                self._send_json(200, {"ok": True, "deleted": deleted})
                return
            if self.path == "/sdlogs/stop":
                state.stopped = True
                self._send_json(200, {"ok": True})
                return
            self.send_response(404)
            self.end_headers()

        def log_message(self, fmt: str, *args) -> None:  # noqa: A003
            return

    srv = HTTPServer(("127.0.0.1", 0), Handler)
    th = threading.Thread(target=srv.serve_forever, daemon=True)
    th.start()
    return srv, th


class TestSdLogs(unittest.TestCase):
    def setUp(self) -> None:
        self._tmpdir = tempfile.TemporaryDirectory()

    def tearDown(self) -> None:
        self._tmpdir.cleanup()

    def test_safe_filename_and_incremental_selection(self) -> None:
        self.assertTrue(sd_logs.is_safe_log_filename("sys_boot_0001.log"))
        self.assertFalse(sd_logs.is_safe_log_filename("../evil.log"))
        self.assertFalse(sd_logs.is_safe_log_filename("a/b.log"))
        self.assertFalse(sd_logs.is_safe_log_filename("a.csv"))

        existing = os.path.join(self._tmpdir.name, "a.log")
        with open(existing, "wb") as fh:
            fh.write(b"12345")

        remote = [
            {"name": "a.log", "size": 5},       # igual -> pula
            {"name": "b.log", "size": 10},      # novo -> baixa
            {"name": "../x.log", "size": 10},   # invalido -> ignora
        ]
        sel = sd_logs.select_files_to_download(remote, self._tmpdir.name, download_all=False)
        self.assertEqual([{"name": "b.log", "size": 10}], sel)

        sel_all = sd_logs.select_files_to_download(remote, self._tmpdir.name, download_all=True)
        self.assertEqual(2, len(sel_all))

    def test_download_summary_and_clear_protection(self) -> None:
        state = _MockSdLogsState("482910")
        srv, _ = _start_mock_server(state)
        self.addCleanup(srv.server_close)
        self.addCleanup(srv.shutdown)
        host = f"127.0.0.1:{srv.server_address[1]}"

        # Se um arquivo vier truncado, deve abortar ANTES de limpar
        state.corrupt_file = "sys_boot_0001.log"
        with self.assertRaises(ota_tool.OtaToolError):
            sd_logs.download_and_summarize(
                host=host,
                pin="482910",
                out_dir=self._tmpdir.name,
                clear_after=True,
                stop_after=False,
            )
        self.assertFalse(state.cleared)

        # Agora com integridade OK: baixa, resume, limpa e encerra
        state.corrupt_file = None
        paths, summary = sd_logs.download_and_summarize(
            host=host,
            pin="482910",
            out_dir=self._tmpdir.name,
            clear_after=True,
            stop_after=True,
        )
        self.assertEqual(2, len(paths))
        self.assertEqual(1, summary["backlight_off"])
        self.assertEqual(1, summary["obd2_disconnected"])
        self.assertEqual(1, summary["car_state_changes"])
        self.assertEqual(1, summary["r19_updates"])
        self.assertEqual(1, summary["gps_first_rx"])
        self.assertTrue(state.cleared)
        self.assertTrue(state.stopped)


if __name__ == "__main__":
    unittest.main()
