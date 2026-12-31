"""Testes unitarios e de fronteira para tools/release_tool.py."""

from __future__ import annotations

import hashlib
import json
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
import release_tool  # noqa: E402


def make_fake_bin(
    size: int = 512,
    magic: int = 0xE9,
    chip_id: int = 0x0009,
    app_magic: int = 0xABCD5432,
    project: str = "esp32s3_system",
    version: str = "v1.0.0",
) -> bytes:
    buf = bytearray(max(size, ota_tool.MIN_HEADER_LEN))
    buf[0] = magic
    struct.pack_into("<H", buf, 12, chip_id)
    struct.pack_into("<I", buf, 32, app_magic)
    ver_bytes = version.encode("utf-8")[:31]
    buf[48 : 48 + len(ver_bytes)] = ver_bytes
    proj_bytes = project.encode("utf-8")[:31]
    buf[80 : 80 + len(proj_bytes)] = proj_bytes
    buf[112:120] = b"12:00:00"
    buf[128:139] = b"Dec 30 2026"
    buf[144:150] = b"v6.1.1"
    return bytes(buf[:size])


def write_fake_sdkconfig(
    path: str,
    chip: str,
    headless: bool = False,
    rollback: bool = True,
) -> None:
    lines = [
        f'CONFIG_IDF_TARGET="{chip}"',
        "CONFIG_SYSTEM_HEADLESS_BENCH=y" if headless else "# CONFIG_SYSTEM_HEADLESS_BENCH is not set",
        (
            "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y"
            if rollback
            else "# CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE is not set"
        ),
    ]
    with open(path, "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines) + "\n")


def setup_fake_build_dir(
    build_dir: str,
    profile: release_tool.BoardProfile,
    version: str = "v1.0.0",
    chip_id_override: int | None = None,
    app_size: int = 512,
    headless: bool = False,
    rollback: bool = True,
    missing_file: str | None = None,
) -> None:
    os.makedirs(os.path.join(build_dir, "bootloader"), exist_ok=True)
    os.makedirs(os.path.join(build_dir, "partition_table"), exist_ok=True)
    write_fake_sdkconfig(
        os.path.join(build_dir, "sdkconfig"),
        chip=profile.chip,
        headless=headless,
        rollback=rollback,
    )
    chip_id = (
        chip_id_override
        if chip_id_override is not None
        else ota_tool.CHIP_IDS[profile.chip]
    )
    app_bytes = make_fake_bin(size=app_size, chip_id=chip_id, version=version)
    with open(os.path.join(build_dir, "esp32s3_system.bin"), "wb") as fh:
        fh.write(app_bytes)

    extra_files = {
        "bootloader/bootloader.bin": b"\xe9" + b"\x00" * 63,
        "partition_table/partition-table.bin": b"\xaa" * 64,
        "ota_data_initial.bin": b"\xff" * 64,
    }
    for rel, content in extra_files.items():
        if rel == missing_file:
            continue
        with open(os.path.join(build_dir, rel), "wb") as fh:
            fh.write(content)

    flasher_args = {
        "write_flash_args": [
            "--flash-mode",
            "dio",
            "--flash-size",
            profile.flash_size,
            "--flash-freq",
            "80m",
        ],
        "flash_settings": {
            "flash_mode": "dio",
            "flash_size": profile.flash_size,
            "flash_freq": "80m",
        },
        "flash_files": {
            "0x0": "bootloader/bootloader.bin",
            "0x8000": "partition_table/partition-table.bin",
            "0xf000": "ota_data_initial.bin",
            "0x20000": "esp32s3_system.bin",
        },
        "extra_esptool_args": {
            "chip": profile.chip,
        },
    }
    with open(os.path.join(build_dir, "flasher_args.json"), "w", encoding="utf-8") as fh:
        json.dump(flasher_args, fh)


class TestVersionAndRemote(unittest.TestCase):
    def test_valid_semver_tags(self) -> None:
        self.assertEqual(release_tool.validate_semver_tag("v1.0.0"), ("v1.0.0", False))
        self.assertEqual(release_tool.validate_semver_tag("v0.2.15"), ("v0.2.15", False))
        self.assertEqual(
            release_tool.validate_semver_tag("v1.0.0-beta.1"), ("v1.0.0-beta.1", True)
        )
        self.assertEqual(
            release_tool.validate_semver_tag("v2.3.4-rc.1+build.42"),
            ("v2.3.4-rc.1+build.42", True),
        )
        self.assertEqual(
            release_tool.validate_semver_tag("v1.0.0+meta-1"),
            ("v1.0.0+meta-1", False),
        )

    def test_invalid_semver_tags(self) -> None:
        for bad in ("1.0.0", "v1.0", "v01.0.0", "v1.0.0-", "v1.0.0 beta", "", "v" + "1" * 31 + ".0.0"):
            with self.subTest(bad=bad):
                with self.assertRaises(release_tool.ReleaseToolError):
                    release_tool.validate_semver_tag(bad)

    def test_parse_github_repo_slug(self) -> None:
        self.assertEqual(
            release_tool.parse_github_repo_slug("https://github.com/victorhrvs/Esp32-System.git"),
            "victorhrvs/Esp32-System",
        )
        self.assertEqual(
            release_tool.parse_github_repo_slug("https://github.com/victorhrvs/Esp32-System"),
            "victorhrvs/Esp32-System",
        )
        self.assertEqual(
            release_tool.parse_github_repo_slug("git@github.com:victorhrvs/Esp32-System.git"),
            "victorhrvs/Esp32-System",
        )
        with self.assertRaises(release_tool.ReleaseToolError):
            release_tool.parse_github_repo_slug("https://gitlab.com/user/repo.git")


class TestSdkconfigAndGitChecks(unittest.TestCase):
    def test_validate_release_sdkconfig(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            cfg = os.path.join(tmp, "sdkconfig")
            write_fake_sdkconfig(cfg, "esp32s3")
            release_tool.validate_release_sdkconfig(cfg, "esp32s3")

            with self.assertRaises(release_tool.ReleaseToolError):
                release_tool.validate_release_sdkconfig(cfg, "esp32c6")

            write_fake_sdkconfig(cfg, "esp32s3", headless=True)
            with self.assertRaises(release_tool.ReleaseToolError):
                release_tool.validate_release_sdkconfig(cfg, "esp32s3")

            write_fake_sdkconfig(cfg, "esp32s3", rollback=False)
            with self.assertRaises(release_tool.ReleaseToolError):
                release_tool.validate_release_sdkconfig(cfg, "esp32s3")

    def test_check_git_clean(self) -> None:
        clean_proc = subprocess.CompletedProcess([], 0, stdout="", stderr="")
        dirty_proc = subprocess.CompletedProcess([], 0, stdout=" M README.md\n?? foo.txt\n", stderr="")
        with mock.patch("release_tool._run_git", return_value=clean_proc) as mocked:
            self.assertEqual(release_tool.check_git_clean("."), [])
            mocked.assert_called_once_with(
                ".", ["status", "--porcelain", "--ignore-submodules=dirty"]
            )
        with mock.patch("release_tool._run_git", return_value=dirty_proc):
            self.assertEqual(release_tool.check_git_clean("."), [" M README.md", "?? foo.txt"])


class TestPackagingAndNotes(unittest.TestCase):
    def _fake_merge_runner(self, cmd, **_kwargs):
        out_idx = cmd.index("-o") + 1
        out_path = cmd[out_idx]
        with open(out_path, "wb") as fh:
            fh.write(b"\xe9" + b"\x11" * release_tool.MIN_MERGED_BIN_BYTES)
        return subprocess.CompletedProcess(cmd, 0, stdout="", stderr="")

    def test_package_both_boards_and_sha256sums_and_notes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = os.path.join(tmp, "dist")
            artifacts = []
            for profile in release_tool.BOARD_PROFILES:
                bdir = os.path.join(tmp, profile.default_build_dir)
                setup_fake_build_dir(bdir, profile, version="v1.0.0")
                with mock.patch("release_tool.subprocess.run", side_effect=self._fake_merge_runner) as run_mock:
                    art = release_tool.package_board(
                        profile=profile,
                        build_dir=bdir,
                        version="v1.0.0",
                        out_dir=out_dir,
                        python_exe=sys.executable,
                    )
                called_cmd = run_mock.call_args.args[0]
                self.assertIn("merge-bin", called_cmd)
                self.assertNotIn("--pad-to-size", called_cmd)
                self.assertIn(profile.chip, called_cmd)
                artifacts.append(art)

            sums_path = release_tool.write_sha256sums(out_dir, artifacts)
            with open(sums_path, "r", encoding="utf-8") as fh:
                lines = [ln for ln in fh.read().splitlines() if ln]
            self.assertEqual(len(lines), 4)
            for line in lines:
                digest, fname = line.split("  ", 1)
                self.assertEqual(len(digest), 64)
                full = os.path.join(out_dir, fname)
                with open(full, "rb") as fh:
                    actual_digest = hashlib.sha256(fh.read()).hexdigest()
                self.assertEqual(actual_digest, digest)

            commits = [
                ("aaa1111", "feat: adicionar temas"),
                ("bbb2222", "fix(clock): corrigir timer"),
                ("ccc3333", "docs: atualizar README"),
                ("ddd4444", "ajuste geral"),
            ]
            notes = release_tool.render_release_notes(
                version="v1.0.0",
                is_prerelease=False,
                repo_slug="victorhrvs/Esp32-System",
                commit_sha="aaa1111",
                prev_tag="v0.9.0",
                commits=commits,
                artifacts=artifacts,
                release_date="2026-12-30",
            )
            self.assertIn("### Novidades", notes)
            self.assertIn("### Correções", notes)
            self.assertIn("### Melhorias e Manutenção", notes)
            self.assertIn("### Outras alterações", notes)
            self.assertIn("compare/v0.9.0...v1.0.0", notes)
            self.assertIn("esp32-s3-touch-lcd-1.47-v1.0.0-merged.bin", notes)
            self.assertIn("esp32-c6-touch-lcd-1.47-v1.0.0-merged.bin", notes)
            self.assertIn("--chip esp32s3", notes)
            self.assertIn("--chip esp32c6", notes)
            self.assertIn("write-flash 0x0", notes)
            self.assertIn("-C6 -Flash", notes)
            self.assertNotIn("Aviso de Pré-lançamento", notes)

            pre_notes = release_tool.render_release_notes(
                version="v1.0.0-beta.1",
                is_prerelease=True,
                repo_slug="victorhrvs/Esp32-System",
                commit_sha="aaa1111",
                prev_tag=None,
                commits=[],
                artifacts=artifacts,
                release_date="2026-12-30",
            )
            self.assertIn("Aviso de Pré-lançamento", pre_notes)
            self.assertNotIn("compare/", pre_notes)

    def test_package_rejects_swap_chip_wrong_version_oversize_missing_and_bad_magic(self) -> None:
        s3 = release_tool.BOARD_PROFILES_BY_ID["esp32-s3-touch-lcd-1.47"]
        c6 = release_tool.BOARD_PROFILES_BY_ID["esp32-c6-touch-lcd-1.47"]
        with tempfile.TemporaryDirectory() as tmp:
            out_dir = os.path.join(tmp, "out")

            # Chip swap (C6 chip_id in S3 build)
            b_swap = os.path.join(tmp, "swap")
            setup_fake_build_dir(b_swap, s3, chip_id_override=0x000D)
            with self.assertRaises(release_tool.ReleaseToolError):
                release_tool.package_board(s3, b_swap, "v1.0.0", out_dir, sys.executable)

            # Wrong embedded PROJECT_VER
            b_ver = os.path.join(tmp, "ver")
            setup_fake_build_dir(b_ver, s3, version="v0.9.9")
            with self.assertRaises(release_tool.ReleaseToolError):
                release_tool.package_board(s3, b_ver, "v1.0.0", out_dir, sys.executable)

            # Oversized C6 OTA binary (> 3584 KB)
            b_big = os.path.join(tmp, "big")
            setup_fake_build_dir(b_big, c6, app_size=3584 * 1024 + 1)
            with self.assertRaises(release_tool.ReleaseToolError):
                release_tool.package_board(c6, b_big, "v1.0.0", out_dir, sys.executable)

            # Missing bootloader binary referenced in flasher_args.json
            b_miss = os.path.join(tmp, "miss")
            setup_fake_build_dir(b_miss, s3, missing_file="bootloader/bootloader.bin")
            with self.assertRaises(release_tool.ReleaseToolError):
                release_tool.package_board(s3, b_miss, "v1.0.0", out_dir, sys.executable)

            # Bad magic byte on merged binary
            def bad_magic_runner(cmd, **_kwargs):
                out_path = cmd[cmd.index("-o") + 1]
                with open(out_path, "wb") as fh:
                    fh.write(b"\x00" * (release_tool.MIN_MERGED_BIN_BYTES + 16))
                return subprocess.CompletedProcess(cmd, 0, stdout="", stderr="")

            b_bad = os.path.join(tmp, "bad")
            setup_fake_build_dir(b_bad, s3)
            with mock.patch("release_tool.subprocess.run", side_effect=bad_magic_runner):
                with self.assertRaises(release_tool.ReleaseToolError):
                    release_tool.package_board(s3, b_bad, "v1.0.0", out_dir, sys.executable)


class TestPublishRelease(unittest.TestCase):
    def _populate_out_dir(self, out_dir: str, version: str) -> None:
        os.makedirs(out_dir, exist_ok=True)
        for name in release_tool.expected_asset_filenames(version):
            with open(os.path.join(out_dir, name), "wb") as fh:
                fh.write(f"content:{name}".encode("utf-8"))
        with open(os.path.join(out_dir, release_tool.RELEASE_NOTES_FILENAME), "w", encoding="utf-8") as fh:
            fh.write(f"# Release {version}\n")

    def test_publish_via_gh_cli(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            self._populate_out_dir(tmp, "v1.0.0-beta.1")
            with (
                mock.patch("release_tool.get_remote_url", return_value="https://github.com/victorhrvs/Esp32-System.git"),
                mock.patch("release_tool.shutil.which", return_value="C:/bin/gh.exe"),
                mock.patch("release_tool._ensure_and_push_tag") as tag_mock,
                mock.patch(
                    "release_tool.subprocess.run",
                    return_value=subprocess.CompletedProcess([], 0, stdout="https://github.com/victorhrvs/Esp32-System/releases/tag/v1.0.0-beta.1\n", stderr=""),
                ) as run_mock,
            ):
                url = release_tool.publish_release(tmp, "v1.0.0-beta.1", tmp, draft=True)
            tag_mock.assert_called_once_with(tmp, "v1.0.0-beta.1")
            cmd = run_mock.call_args.args[0]
            self.assertEqual(cmd[:4], ["C:/bin/gh.exe", "release", "create", "v1.0.0-beta.1"])
            self.assertIn("--draft", cmd)
            self.assertIn("--prerelease", cmd)
            self.assertIn("https://github.com/victorhrvs/Esp32-System/releases/tag/v1.0.0-beta.1", url)
            for name in release_tool.expected_asset_filenames("v1.0.0-beta.1"):
                self.assertIn(os.path.join(tmp, name), cmd)

    def test_publish_via_rest_api_mock_server(self) -> None:
        state: dict[str, object] = {"release_payload": None, "uploads": []}

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, format: str, *args) -> None:  # noqa: A002
                return

            def do_POST(self) -> None:
                parsed = urlparse(self.path)
                length = int(self.headers.get("Content-Length", "0"))
                body = self.rfile.read(length)
                if parsed.path == "/repos/victorhrvs/Esp32-System/releases":
                    state["release_payload"] = json.loads(body.decode("utf-8"))
                    port = self.server.server_address[1]
                    resp = {
                        "html_url": "https://github.com/victorhrvs/Esp32-System/releases/tag/v1.0.0",
                        "upload_url": f"http://127.0.0.1:{port}/upload{{?name,label}}",
                    }
                    raw = json.dumps(resp).encode("utf-8")
                    self.send_response(201)
                    self.send_header("Content-Type", "application/json")
                    self.send_header("Content-Length", str(len(raw)))
                    self.end_headers()
                    self.wfile.write(raw)
                    return

                if parsed.path == "/upload":
                    qs = parse_qs(parsed.query)
                    state["uploads"].append(
                        (qs["name"][0], self.headers.get("Content-Type", ""), body)
                    )
                    self.send_response(201)
                    self.send_header("Content-Type", "application/json")
                    self.end_headers()
                    self.wfile.write(b"{}")
                    return

                self.send_response(404)
                self.end_headers()

        server = HTTPServer(("127.0.0.1", 0), Handler)
        port = server.server_address[1]
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            with tempfile.TemporaryDirectory() as tmp:
                self._populate_out_dir(tmp, "v1.0.0")
                with (
                    mock.patch("release_tool.get_remote_url", return_value="https://github.com/victorhrvs/Esp32-System.git"),
                    mock.patch("release_tool.shutil.which", return_value=None),
                    mock.patch("release_tool._ensure_and_push_tag"),
                ):
                    url = release_tool.publish_release(
                        repo_root=tmp,
                        version="v1.0.0",
                        out_dir=tmp,
                        draft=True,
                        force_prerelease=False,
                        token="test-token",
                        api_base=f"http://127.0.0.1:{port}",
                    )
        finally:
            server.shutdown()
            server.server_close()

        self.assertEqual(url, "https://github.com/victorhrvs/Esp32-System/releases/tag/v1.0.0")
        payload = state["release_payload"]
        self.assertEqual(payload["tag_name"], "v1.0.0")
        self.assertTrue(payload["draft"])
        self.assertFalse(payload["prerelease"])
        uploads = state["uploads"]
        self.assertEqual(len(uploads), 5)
        upload_names = [u[0] for u in uploads]
        self.assertEqual(upload_names, release_tool.expected_asset_filenames("v1.0.0"))
        sums_upload = [u for u in uploads if u[0] == release_tool.SHA256SUMS_FILENAME][0]
        self.assertIn("text/plain", sums_upload[1])

    def test_publish_errors_without_credentials_or_mismatched_tag(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            self._populate_out_dir(tmp, "v1.0.0")
            with (
                mock.patch("release_tool.get_remote_url", return_value="https://github.com/victorhrvs/Esp32-System.git"),
                mock.patch("release_tool.shutil.which", return_value=None),
                mock.patch.dict(os.environ, {}, clear=True),
            ):
                with self.assertRaises(release_tool.ReleaseToolError) as ctx:
                    release_tool.publish_release(tmp, "v1.0.0", tmp, token=None)
            self.assertIn("releases/new", str(ctx.exception))

        def fake_git(_root, args, check=True):
            if args[:2] == ["rev-parse", "HEAD"]:
                return subprocess.CompletedProcess(args, 0, stdout="1111111\n", stderr="")
            if args[:2] == ["rev-parse", "--verify"]:
                return subprocess.CompletedProcess(args, 0, stdout="2222222\n", stderr="")
            return subprocess.CompletedProcess(args, 0, stdout="", stderr="")

        with mock.patch("release_tool._run_git", side_effect=fake_git):
            with self.assertRaises(release_tool.ReleaseToolError):
                release_tool._ensure_and_push_tag(".", "v1.0.0")


if __name__ == "__main__":
    unittest.main()
