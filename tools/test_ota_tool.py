"""Testes unitarios e de fronteira para tools/ota_tool.py."""

from __future__ import annotations

import io
import os
import struct
import subprocess
import sys
import tempfile
import threading
import unittest
from http.server import BaseHTTPRequestHandler, HTTPServer
from unittest import mock
from urllib.parse import parse_qs, urlparse

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import ota_tool  # noqa: E402


def make_fake_bin(
    size: int = 512,
    magic: int = 0xE9,
    chip_id: int = 0x0009,
    app_magic: int = 0xABCD5432,
    project: str = "esp32s3_system",
    version: str = "1.2.3",
) -> bytes:
    buf = bytearray(max(size, ota_tool.MIN_HEADER_LEN))
    buf[0] = magic
    struct.pack_into("<H", buf, 12, chip_id)
    struct.pack_into("<I", buf, 32, app_magic)
    buf[48 : 48 + len(version)] = version.encode("utf-8")[:31]
    buf[80 : 80 + len(project)] = project.encode("utf-8")[:31]
    buf[112:120] = b"12:00:00"
    buf[128:139] = b"Dec 26 2026"
    buf[144:150] = b"v6.1.1"
    return bytes(buf[:size])


class _MockOtaServerState:
    def __init__(self, expected_pin: str = "123456") -> None:
        self.expected_pin = expected_pin
        self.status_override = 200
        self.last_headers: dict[str, str] = {}
        self.last_body = b""
        self.stop_called = False
        self.log_chunks = [b"I (100) main: boot ok\n", b"I (200) ui: ready\n"]


def _start_mock_server(state: _MockOtaServerState):
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, format: str, *args) -> None:  # noqa: A002
            return

        def do_POST(self) -> None:
            length = int(self.headers.get("Content-Length", "0"))
            body = self.rfile.read(length) if length > 0 else b""
            state.last_headers = {k.lower(): v for k, v in self.headers.items()}
            state.last_body = body

            if self.path == "/ota":
                if state.status_override != 200:
                    self.send_response(state.status_override)
                    self.end_headers()
                    self.wfile.write(b"rejected")
                    return
                if self.headers.get("X-OTA-Pin") != state.expected_pin:
                    self.send_response(401)
                    self.end_headers()
                    self.wfile.write(b"bad pin")
                    return
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.end_headers()
                self.wfile.write(b'{"ok":true,"message":"Rebooting"}')
                return

            if self.path == "/logs/stop":
                if self.headers.get("X-OTA-Pin") != state.expected_pin:
                    self.send_response(401)
                    self.end_headers()
                    return
                state.stop_called = True
                self.send_response(200)
                self.end_headers()
                self.wfile.write(b'{"ok":true}')
                return

            self.send_response(404)
            self.end_headers()

        def do_GET(self) -> None:
            parsed = urlparse(self.path)
            if parsed.path == "/status":
                self.send_response(200)
                self.send_header("Content-Type", "application/json")
                self.end_headers()
                self.wfile.write(b'{"state":"ready"}')
                return

            if parsed.path == "/logs":
                if self.headers.get("X-OTA-Pin") != state.expected_pin:
                    self.send_response(401)
                    self.end_headers()
                    return
                qs = parse_qs(parsed.query)
                since = int(qs.get("since", ["0"])[0])
                payload = state.log_chunks[since] if since < len(state.log_chunks) else b""
                next_seq = min(since + 1, len(state.log_chunks))
                active = "1" if next_seq < len(state.log_chunks) else "0"
                self.send_response(200)
                self.send_header("X-Log-Seq", str(next_seq))
                self.send_header("X-Log-Active", active)
                self.end_headers()
                self.wfile.write(payload)
                return

            self.send_response(404)
            self.end_headers()

    srv = HTTPServer(("127.0.0.1", 0), Handler)
    thread = threading.Thread(target=srv.serve_forever, daemon=True)
    thread.start()
    return srv, thread


class TestOtaTool(unittest.TestCase):
    def _write_tmp(self, data: bytes) -> str:
        fd, path = tempfile.mkstemp(suffix=".bin")
        with os.fdopen(fd, "wb") as fh:
            fh.write(data)
        self.addCleanup(lambda p=path: os.path.exists(p) and os.unlink(p))
        return path

    def test_validate_pin_boundaries(self) -> None:
        self.assertEqual("000000", ota_tool.validate_pin(" 000000 "))
        self.assertEqual("987654", ota_tool.validate_pin("987654"))
        for bad in ("", "12345", "1234567", "12345a", "abcdef"):
            with self.assertRaises(ota_tool.OtaToolError):
                ota_tool.validate_pin(bad)

    def test_validate_firmware_bin_valid_and_boundaries(self) -> None:
        path = self._write_tmp(make_fake_bin(size=512, project="esp32s3_system", version="2.3.4"))
        info = ota_tool.validate_firmware_bin(path)
        self.assertEqual("esp32s3_system", info.project_name)
        self.assertEqual("2.3.4", info.version)
        self.assertEqual(512, info.size_bytes)
        self.assertEqual(64, len(info.sha256))

        # Exatamente no limite da particao passa; +1 byte falha
        self.assertEqual(512, ota_tool.validate_firmware_bin(path, max_size_bytes=512).size_bytes)
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(path, max_size_bytes=511)

        # Arquivo inexistente, curto ou vazio
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(path + ".missing")
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(self._write_tmp(b""))
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(self._write_tmp(b"\xE9" * (ota_tool.MIN_HEADER_LEN - 1)))

        # Magic, chip_id, app_desc magic e project_name errados
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(self._write_tmp(make_fake_bin(magic=0xAA)))
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(self._write_tmp(make_fake_bin(chip_id=0x0005)))
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(self._write_tmp(make_fake_bin(app_magic=0x11223344)))
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(self._write_tmp(make_fake_bin(project="esp32s3_unit_test")))

    def test_build_wpa2_profile_xml_escapes_special_chars(self) -> None:
        xml = ota_tool.build_wpa2_profile_xml("ESP32<&>OTA", "Pass<1&2>word")
        self.assertIn("ESP32&lt;&amp;&gt;OTA", xml)
        self.assertIn("Pass&lt;1&amp;2&gt;word", xml)
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.build_wpa2_profile_xml("", "ABCD1234")
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.build_wpa2_profile_xml("ESP32-OTA-1234", "1234567")

    def test_parse_netsh_ptbr_and_en(self) -> None:
        pt_conn = """
        Nome                   : Wi-Fi
        Estado                 : Conectado
        SSID                   : MinhaRede&Casa
        Perfil                 : MinhaRede&Casa
        """
        st = ota_tool.parse_netsh_interface_info(pt_conn)
        self.assertTrue(st.connected)
        self.assertEqual("MinhaRede&Casa", st.ssid)
        self.assertEqual("MinhaRede&Casa", st.profile_name)

        en_disc = """
        Name                   : Wi-Fi
        State                  : disconnected
        """
        st2 = ota_tool.parse_netsh_interface_info(en_disc)
        self.assertFalse(st2.connected)
        self.assertIsNone(st2.ssid)
        self.assertIsNone(st2.profile_name)

        # Segunda linha Estado nao pode sobrescrever a primeira
        multi_state = """
        Nome                   : Wi-Fi
        Estado                 : Conectado
        AP SSID                : ESP32-OTA-E141
        Perfil                 : ESP32-OTA-E141
        Estado                 : Desconectado
        """
        st3 = ota_tool.parse_netsh_interface_info(multi_state)
        self.assertTrue(st3.connected)
        self.assertEqual("ESP32-OTA-E141", st3.ssid)
        self.assertEqual("ESP32-OTA-E141", st3.profile_name)

    def test_wifi_manager_connect_succeeds_via_host_probe_when_netsh_hides_ssid(self) -> None:
        state = _MockOtaServerState("123456")
        srv, _ = _start_mock_server(state)
        self.addCleanup(srv.server_close)
        self.addCleanup(srv.shutdown)
        host = f"127.0.0.1:{srv.server_address[1]}"

        hidden_ssid_out = """
        Nome                   : Wi-Fi
        Estado                 : Conectado
        """
        fake_ok = subprocess.CompletedProcess(args=["netsh"], returncode=0, stdout=hidden_ssid_out, stderr="")
        mgr = ota_tool.WindowsWifiManager(ssid="ESP32-OTA-E141", password="ENL43H4M", enabled=True, host=host)
        with mock.patch.object(ota_tool, "_run_netsh", return_value=fake_ok):
            mgr.connect(timeout_s=2.0)
            self.assertTrue(mgr._profile_added)
            self.assertTrue(mgr._did_connect)
            mgr.cleanup()
            self.assertFalse(mgr._profile_added)

    def test_upload_ota_headers_and_error_codes(self) -> None:
        state = _MockOtaServerState("654321")
        srv, _ = _start_mock_server(state)
        self.addCleanup(srv.server_close)
        self.addCleanup(srv.shutdown)
        host = f"127.0.0.1:{srv.server_address[1]}"

        fw_path = self._write_tmp(make_fake_bin(size=512))
        fw = ota_tool.validate_firmware_bin(fw_path)

        res = ota_tool.upload_ota(host, fw, pin="654321", keep_log=True, progress_cb=None)
        self.assertTrue(res["ok"])
        self.assertEqual("654321", state.last_headers.get("x-ota-pin"))
        self.assertEqual("1", state.last_headers.get("x-ota-keep-log"))
        self.assertEqual(512, len(state.last_body))

        for code in (400, 401, 409, 413, 423):
            state.status_override = code
            with self.assertRaises(ota_tool.OtaToolError) as ctx:
                ota_tool.upload_ota(host, fw, pin="654321", progress_cb=None)
            self.assertIn(str(code), str(ctx.exception))

    def test_monitor_wifi_logs_and_stop(self) -> None:
        state = _MockOtaServerState("112233")
        srv, _ = _start_mock_server(state)
        self.addCleanup(srv.server_close)
        self.addCleanup(srv.shutdown)
        host = f"127.0.0.1:{srv.server_address[1]}"

        buf = io.StringIO()
        rc = ota_tool.monitor_wifi_logs(host, pin="112233", max_polls=5, output_stream=buf)
        self.assertEqual(0, rc)
        text = buf.getvalue()
        self.assertIn("boot ok", text)
        self.assertIn("ready", text)

        self.assertTrue(ota_tool.stop_remote_logs(host, "112233"))
        self.assertTrue(state.stop_called)

    def test_cli_max_size_arg_supermini_limit(self) -> None:
        args = ota_tool.build_arg_parser().parse_args(["--max-size", "2031616", "--flash"])
        self.assertEqual(2031616, args.max_size)

        exact_ok = self._write_tmp(make_fake_bin(size=2031616))
        self.assertEqual(
            2031616,
            ota_tool.validate_firmware_bin(exact_ok, max_size_bytes=2031616).size_bytes,
        )
        too_big = self._write_tmp(make_fake_bin(size=2031617))
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(too_big, max_size_bytes=2031616)

    def test_validate_firmware_bin_esp32c6_and_s3_chip_id(self) -> None:
        args = ota_tool.build_arg_parser().parse_args(["--chip", "esp32c6", "--flash"])
        self.assertEqual("esp32c6", args.chip)

        c6_bin = self._write_tmp(make_fake_bin(size=512, chip_id=0x000D))
        s3_bin = self._write_tmp(make_fake_bin(size=512, chip_id=0x0009))

        info_c6 = ota_tool.validate_firmware_bin(c6_bin, max_size_bytes=3670016, expected_chip="esp32c6")
        self.assertEqual(512, info_c6.size_bytes)
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(s3_bin, max_size_bytes=3670016, expected_chip="esp32c6")

        info_s3 = ota_tool.validate_firmware_bin(s3_bin, max_size_bytes=4194304, expected_chip="esp32s3")
        self.assertEqual(512, info_s3.size_bytes)
        with self.assertRaises(ota_tool.OtaToolError):
            ota_tool.validate_firmware_bin(c6_bin, max_size_bytes=4194304, expected_chip="esp32s3")

    def test_wifi_cache_save_load_resolve_and_clear(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            cache_path = os.path.join(td, "wifi_cache.json")
            # Inexistente -> vazio
            self.assertEqual({"last_ssid": "", "networks": {}}, ota_tool.load_wifi_cache(cache_path))

            # Salva e resolve automaticamente
            ota_tool.save_wifi_cache_entry("ESP32-OTA-AB12", "FIXA2345", cache_path=cache_path)
            ssid, pw, used = ota_tool.resolve_cached_wifi_creds("", "", cache_path=cache_path)
            self.assertTrue(used)
            self.assertEqual("ESP32-OTA-AB12", ssid)
            self.assertEqual("FIXA2345", pw)

            # Reset limpa cache
            ssid2, pw2, used2 = ota_tool.resolve_cached_wifi_creds(
                "", "", reset_wifi=True, cache_path=cache_path
            )
            self.assertFalse(used2)
            self.assertEqual("", ssid2)
            self.assertEqual("", pw2)

            # Arquivo corrompido nao quebra
            with open(cache_path, "w", encoding="utf-8") as fh:
                fh.write("{invalido")
            self.assertEqual({"last_ssid": "", "networks": {}}, ota_tool.load_wifi_cache(cache_path))


if __name__ == "__main__":
    unittest.main()
