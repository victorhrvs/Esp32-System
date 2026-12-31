#!/usr/bin/env python3
"""Utilitario CLI para validacao, empacotamento e publicacao de Releases (S3 e C6)."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass
from datetime import datetime, timezone
from typing import Optional

import requests

TOOLS_DIR = os.path.dirname(os.path.abspath(__file__))
if TOOLS_DIR not in sys.path:
    sys.path.insert(0, TOOLS_DIR)

import ota_tool  # noqa: E402

SEMVER_TAG_PATTERN = re.compile(
    r"^v(0|[1-9]\d*)\.(0|[1-9]\d*)\.(0|[1-9]\d*)"
    r"(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?"
    r"(?:\+([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?$"
)
GITHUB_HTTPS_PATTERN = re.compile(r"^https?://github\.com/([^/]+/[^/]+?)(?:\.git)?/?$")
GITHUB_SSH_PATTERN = re.compile(r"^git@github\.com:([^/]+/[^/]+?)(?:\.git)?$")
CONVENTIONAL_PREFIX_PATTERN = re.compile(
    r"^(feat|fix|refactor|perf|docs|test|chore|build|ci)(?:\([^)]+\))?!?:\s*(.+)$",
    re.IGNORECASE,
)

EXPECTED_PROJECT_NAME = ota_tool.EXPECTED_PROJECT_NAME
DEFAULT_APP_BIN_NAME = "esp32s3_system.bin"
MAX_VERSION_BYTES = 31
MIN_MERGED_BIN_BYTES = 0x20000
SHA256SUMS_FILENAME = "SHA256SUMS.txt"
RELEASE_NOTES_FILENAME = "RELEASE_NOTES.md"
GITHUB_API_BASE = "https://api.github.com"


class ReleaseToolError(RuntimeError):
    """Erro operacional esperado no utilitario de release."""


@dataclass(frozen=True)
class BoardProfile:
    board_id: str
    display_name: str
    chip: str
    flash_size: str
    max_ota_bytes: int
    default_build_dir: str
    sdkconfig_defaults: str
    ota_cli_extra_flag: str


@dataclass(frozen=True)
class PackagedArtifact:
    board: BoardProfile
    ota_filename: str
    ota_path: str
    ota_size: int
    ota_sha256: str
    merged_filename: str
    merged_path: str
    merged_size: int
    merged_sha256: str
    fw_info: ota_tool.FirmwareInfo


BOARD_PROFILES: tuple[BoardProfile, ...] = (
    BoardProfile(
        board_id="esp32-s3-touch-lcd-1.47",
        display_name="Waveshare ESP32-S3-Touch-LCD-1.47",
        chip="esp32s3",
        flash_size="16MB",
        max_ota_bytes=4 * 1024 * 1024,
        default_build_dir="build_release_s3",
        sdkconfig_defaults="sdkconfig.defaults",
        ota_cli_extra_flag="",
    ),
    BoardProfile(
        board_id="esp32-c6-touch-lcd-1.47",
        display_name="Waveshare ESP32-C6-Touch-LCD-1.47",
        chip="esp32c6",
        flash_size="8MB",
        max_ota_bytes=3584 * 1024,
        default_build_dir="build_release_c6",
        sdkconfig_defaults="sdkconfig.esp32c6",
        ota_cli_extra_flag="-C6",
    ),
)

BOARD_PROFILES_BY_ID: dict[str, BoardProfile] = {
    profile.board_id: profile for profile in BOARD_PROFILES
}


def validate_semver_tag(version: str) -> tuple[str, bool]:
    """Valida tag SemVer vX.Y.Z[-pre][+build] e retorna (version, is_prerelease)."""
    cleaned = (version or "").strip()
    if not SEMVER_TAG_PATTERN.match(cleaned):
        raise ReleaseToolError(
            f"Versao invalida: '{version}'. Use SemVer com prefixo 'v' (ex.: v1.0.0 ou v1.0.0-beta.1)."
        )
    if len(cleaned.encode("utf-8")) > MAX_VERSION_BYTES:
        raise ReleaseToolError(
            f"Versao muito longa ({len(cleaned.encode('utf-8'))} B > {MAX_VERSION_BYTES} B para esp_app_desc_t)."
        )
    core_and_pre = cleaned.split("+", 1)[0]
    is_prerelease = "-" in core_and_pre
    return cleaned, is_prerelease


def parse_github_repo_slug(remote_url: str) -> str:
    """Extrai 'owner/repo' de uma URL HTTPS ou SSH do GitHub."""
    cleaned = (remote_url or "").strip()
    for pattern in (GITHUB_HTTPS_PATTERN, GITHUB_SSH_PATTERN):
        match = pattern.match(cleaned)
        if match:
            return match.group(1)
    raise ReleaseToolError(
        f"URL remota nao e um repositorio GitHub suportado: '{remote_url}'."
    )


def _run_git(repo_root: str, args: list[str], check: bool = True) -> subprocess.CompletedProcess[str]:
    proc = subprocess.run(
        ["git", *args],
        cwd=repo_root,
        text=True,
        capture_output=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if check and proc.returncode != 0:
        detail = (proc.stderr or proc.stdout).strip() or f"exit {proc.returncode}"
        raise ReleaseToolError(f"Falha ao executar git {' '.join(args)}: {detail}")
    return proc


def check_git_clean(repo_root: str) -> list[str]:
    """Retorna linhas sujas do repositorio (ignorando estado sujo de submodulos)."""
    proc = _run_git(repo_root, ["status", "--porcelain", "--ignore-submodules=dirty"])
    return [line.rstrip("\r") for line in proc.stdout.splitlines() if line.strip()]


def get_remote_url(repo_root: str, remote: str = "origin") -> str:
    return _run_git(repo_root, ["remote", "get-url", remote]).stdout.strip()


def get_git_short_sha(repo_root: str) -> str:
    return _run_git(repo_root, ["rev-parse", "--short", "HEAD"]).stdout.strip()


def get_git_head_sha(repo_root: str) -> str:
    return _run_git(repo_root, ["rev-parse", "HEAD"]).stdout.strip()


def get_previous_version_tag(repo_root: str, current_version: str) -> Optional[str]:
    proc = _run_git(repo_root, ["tag", "--list", "v*", "--sort=-v:refname"])
    for raw_tag in proc.stdout.splitlines():
        tag = raw_tag.strip()
        if not tag or tag == current_version:
            continue
        if SEMVER_TAG_PATTERN.match(tag):
            return tag
    return None


def collect_commits(repo_root: str, prev_tag: Optional[str]) -> list[tuple[str, str]]:
    rev_range = f"{prev_tag}..HEAD" if prev_tag else "HEAD"
    proc = _run_git(repo_root, ["log", rev_range, "--no-merges", "--format=%h%x1f%s"])
    commits: list[tuple[str, str]] = []
    for line in proc.stdout.splitlines():
        if "\x1f" not in line:
            continue
        short_sha, subject = line.split("\x1f", 1)
        commits.append((short_sha.strip(), subject.strip()))
    return commits


def categorize_commits(commits: list[tuple[str, str]]) -> dict[str, list[tuple[str, str]]]:
    sections: dict[str, list[tuple[str, str]]] = {
        "Novidades": [],
        "Correções": [],
        "Melhorias e Manutenção": [],
        "Outras alterações": [],
    }
    for sha, subject in commits:
        match = CONVENTIONAL_PREFIX_PATTERN.match(subject)
        if not match:
            sections["Outras alterações"].append((sha, subject))
            continue
        prefix = match.group(1).lower()
        if prefix == "feat":
            sections["Novidades"].append((sha, subject))
        elif prefix == "fix":
            sections["Correções"].append((sha, subject))
        else:
            sections["Melhorias e Manutenção"].append((sha, subject))
    return sections


def compute_sha256(file_path: str) -> str:
    hasher = hashlib.sha256()
    with open(file_path, "rb") as fh:
        while True:
            chunk = fh.read(65536)
            if not chunk:
                break
            hasher.update(chunk)
    return hasher.hexdigest()


def _format_size_mb(size_bytes: int) -> str:
    return f"{size_bytes / (1024 * 1024):.2f} MB ({size_bytes:,} B)".replace(",", ".")


def validate_release_sdkconfig(sdkconfig_path: str, expected_chip: str) -> None:
    """Valida target, desativacao do modo headless bench e rollback habilitado."""
    if not os.path.isfile(sdkconfig_path):
        raise ReleaseToolError(f"sdkconfig nao encontrado: {sdkconfig_path}")

    with open(sdkconfig_path, "r", encoding="utf-8", errors="replace") as fh:
        lines = {line.strip() for line in fh}

    expected_target_line = f'CONFIG_IDF_TARGET="{expected_chip}"'
    if expected_target_line not in lines:
        raise ReleaseToolError(
            f"Target incorreto em {sdkconfig_path}: esperado {expected_target_line}."
        )
    if "CONFIG_SYSTEM_HEADLESS_BENCH=y" in lines:
        raise ReleaseToolError(
            f"CONFIG_SYSTEM_HEADLESS_BENCH=y detectado em {sdkconfig_path}; "
            "proibido em releases Waveshare S3/C6."
        )
    if "CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y" not in lines:
        raise ReleaseToolError(
            f"CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y ausente em {sdkconfig_path}."
        )


def load_flasher_args(
    build_dir: str,
    expected_chip: str,
    expected_flash_size: str,
) -> tuple[list[str], list[tuple[str, str]]]:
    """Carrega e valida flasher_args.json do diretorio de build."""
    flasher_args_path = os.path.join(build_dir, "flasher_args.json")
    if not os.path.isfile(flasher_args_path):
        raise ReleaseToolError(f"flasher_args.json nao encontrado: {flasher_args_path}")

    with open(flasher_args_path, "r", encoding="utf-8") as fh:
        data = json.load(fh)

    extra = data.get("extra_esptool_args") or {}
    actual_chip = extra.get("chip")
    if actual_chip != expected_chip:
        raise ReleaseToolError(
            f"Chip invalido em {flasher_args_path}: '{actual_chip}' (esperado '{expected_chip}')."
        )

    flash_settings = data.get("flash_settings") or {}
    actual_flash_size = flash_settings.get("flash_size")
    if actual_flash_size != expected_flash_size:
        raise ReleaseToolError(
            f"Flash size invalido em {flasher_args_path}: '{actual_flash_size}' "
            f"(esperado '{expected_flash_size}')."
        )

    write_flash_args = list(data.get("write_flash_args") or [])
    if not write_flash_args:
        raise ReleaseToolError(f"write_flash_args ausente em {flasher_args_path}.")

    flash_files = data.get("flash_files") or {}
    if not flash_files:
        raise ReleaseToolError(f"flash_files vazio em {flasher_args_path}.")

    try:
        sorted_entries = sorted(flash_files.items(), key=lambda item: int(item[0], 16))
    except ValueError as exc:
        raise ReleaseToolError(f"Offset invalido em {flasher_args_path}: {exc}") from exc

    addr_files: list[tuple[str, str]] = []
    for offset, rel_path in sorted_entries:
        abs_path = os.path.join(build_dir, rel_path)
        if not os.path.isfile(abs_path):
            raise ReleaseToolError(
                f"Arquivo referenciado em {flasher_args_path} nao encontrado: {abs_path}"
            )
        addr_files.append((offset, abs_path))

    return write_flash_args, addr_files


def merge_firmware_bin(
    python_exe: str,
    chip: str,
    write_flash_args: list[str],
    addr_files: list[tuple[str, str]],
    output_path: str,
) -> None:
    """Gera binario completo em offset 0x0 usando esptool merge-bin (sem pad)."""
    cmd = [
        python_exe,
        "-m",
        "esptool",
        "--chip",
        chip,
        "merge-bin",
        "-o",
        output_path,
        *write_flash_args,
    ]
    for offset, path in addr_files:
        cmd.extend([offset, path])

    proc = subprocess.run(
        cmd,
        text=True,
        capture_output=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout).strip() or f"exit {proc.returncode}"
        raise ReleaseToolError(f"esptool merge-bin falhou para {chip}: {detail}")

    if not os.path.isfile(output_path):
        raise ReleaseToolError(f"Binario merged nao foi gerado: {output_path}")

    merged_size = os.path.getsize(output_path)
    if merged_size < MIN_MERGED_BIN_BYTES:
        raise ReleaseToolError(
            f"Binario merged muito pequeno ({merged_size} B < {MIN_MERGED_BIN_BYTES} B): {output_path}"
        )
    with open(output_path, "rb") as fh:
        magic = fh.read(1)
    if magic != bytes([ota_tool.ESP_IMAGE_MAGIC]):
        got = f"0x{magic[0]:02X}" if magic else "EOF"
        raise ReleaseToolError(
            f"Magic byte invalido no inicio de {output_path}: {got} (esperado 0xE9)."
        )


def package_board(
    profile: BoardProfile,
    build_dir: str,
    version: str,
    out_dir: str,
    python_exe: str,
) -> PackagedArtifact:
    """Valida e empacota OTA + Merged bin para uma placa."""
    validate_release_sdkconfig(os.path.join(build_dir, "sdkconfig"), profile.chip)

    app_bin_path = os.path.join(build_dir, DEFAULT_APP_BIN_NAME)
    try:
        fw_info = ota_tool.validate_firmware_bin(
            app_bin_path,
            max_size_bytes=profile.max_ota_bytes,
            expected_project=EXPECTED_PROJECT_NAME,
            expected_chip=profile.chip,
        )
    except ota_tool.OtaToolError as exc:
        raise ReleaseToolError(f"[{profile.board_id}] {exc}") from exc

    if fw_info.version != version:
        raise ReleaseToolError(
            f"[{profile.board_id}] Versao embutida no .bin divergente: "
            f"'{fw_info.version}' (esperado '{version}'). "
            "Verifique se -D PROJECT_VER foi passado ao idf.py build."
        )

    os.makedirs(out_dir, exist_ok=True)
    ota_filename = f"{profile.board_id}-{version}-ota.bin"
    merged_filename = f"{profile.board_id}-{version}-merged.bin"
    ota_path = os.path.join(out_dir, ota_filename)
    merged_path = os.path.join(out_dir, merged_filename)

    shutil.copy2(app_bin_path, ota_path)

    write_flash_args, addr_files = load_flasher_args(
        build_dir=build_dir,
        expected_chip=profile.chip,
        expected_flash_size=profile.flash_size,
    )
    merge_firmware_bin(
        python_exe=python_exe,
        chip=profile.chip,
        write_flash_args=write_flash_args,
        addr_files=addr_files,
        output_path=merged_path,
    )

    ota_size = os.path.getsize(ota_path)
    merged_size = os.path.getsize(merged_path)
    ota_sha = compute_sha256(ota_path)
    merged_sha = compute_sha256(merged_path)

    return PackagedArtifact(
        board=profile,
        ota_filename=ota_filename,
        ota_path=ota_path,
        ota_size=ota_size,
        ota_sha256=ota_sha,
        merged_filename=merged_filename,
        merged_path=merged_path,
        merged_size=merged_size,
        merged_sha256=merged_sha,
        fw_info=fw_info,
    )


def expected_asset_filenames(version: str) -> list[str]:
    names: list[str] = []
    for profile in BOARD_PROFILES:
        names.append(f"{profile.board_id}-{version}-ota.bin")
        names.append(f"{profile.board_id}-{version}-merged.bin")
    names.append(SHA256SUMS_FILENAME)
    return names


def write_sha256sums(out_dir: str, artifacts: list[PackagedArtifact]) -> str:
    """Grava SHA256SUMS.txt em UTF-8 com LF."""
    os.makedirs(out_dir, exist_ok=True)
    sums_path = os.path.join(out_dir, SHA256SUMS_FILENAME)
    lines: list[str] = []
    for art in artifacts:
        lines.append(f"{art.ota_sha256}  {art.ota_filename}")
        lines.append(f"{art.merged_sha256}  {art.merged_filename}")
    content = "\n".join(lines) + "\n"
    with open(sums_path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(content)
    return sums_path


def render_release_notes(
    version: str,
    is_prerelease: bool,
    repo_slug: str,
    commit_sha: str,
    prev_tag: Optional[str],
    commits: list[tuple[str, str]],
    artifacts: list[PackagedArtifact],
    release_date: Optional[str] = None,
) -> str:
    """Monta notas de release em Portugues prontas para o GitHub Releases."""
    date_str = release_date or datetime.now(timezone.utc).strftime("%Y-%m-%d")
    idf_ver = artifacts[0].fw_info.idf_version if artifacts else "desconhecido"

    lines: list[str] = [
        f"# Release {version}",
        "",
        f"- **Data:** {date_str}",
        f"- **Commit:** `{commit_sha}`",
        f"- **ESP-IDF:** `{idf_ver}`",
        f"- **Tipo:** {'Pré-lançamento (Pre-release)' if is_prerelease else 'Versão estável'}",
        "",
    ]

    if is_prerelease:
        lines.extend(
            [
                "> **Aviso de Pré-lançamento:** esta versão é destinada a testes em bancada ou campo antes de uma release estável.",
                "",
            ]
        )

    lines.extend(["## Alterações", ""])
    sections = categorize_commits(commits)
    has_commits = False
    for title, items in sections.items():
        if not items:
            continue
        has_commits = True
        lines.append(f"### {title}")
        for sha, subject in items:
            lines.append(f"- {subject} (`{sha}`)")
        lines.append("")

    if not has_commits:
        lines.extend(["- Release inicial empacotada para ESP32-S3 e ESP32-C6.", ""])

    if prev_tag:
        lines.extend(
            [
                f"**Changelog completo:** https://github.com/{repo_slug}/compare/{prev_tag}...{version}",
                "",
            ]
        )

    lines.extend(
        [
            "## Arquivos da Release",
            "",
            "| Placa | Arquivo | Uso | Tamanho | SHA-256 (início) |",
            "| :--- | :--- | :--- | :--- | :--- |",
        ]
    )
    for art in artifacts:
        lines.append(
            f"| **{art.board.display_name}** | `{art.ota_filename}` | Atualização OTA (`http://192.168.4.1`) | "
            f"{_format_size_mb(art.ota_size)} | `{art.ota_sha256[:12]}...` |"
        )
        lines.append(
            f"| **{art.board.display_name}** | `{art.merged_filename}` | 1ª gravação USB (`0x0`) | "
            f"{_format_size_mb(art.merged_size)} | `{art.merged_sha256[:12]}...` |"
        )

    lines.extend(
        [
            "",
            f"Checksums completos em `{SHA256SUMS_FILENAME}`.",
            "",
            "> **Segurança de Hardware:** nunca grave imagens de **ESP32-S3 (`chip_id 0x0009`)** em **ESP32-C6 (`chip_id 0x000D`)** ou vice-versa. O `ota_service` e o `tools/ota_tool.py` bloqueiam trocas acidentais automaticamente.",
            "",
            "## Como Instalar",
            "",
        ]
    )

    for art in artifacts:
        extra_flag = f" {art.board.ota_cli_extra_flag}" if art.board.ota_cli_extra_flag else ""
        lines.extend(
            [
                f"### {art.board.display_name} (`{art.board.chip}`, Flash `{art.board.flash_size}`)",
                "",
                "**1ª gravação via USB (`esptool`, imagem completa em `0x0`):**",
                "```powershell",
                f"python -m esptool --chip {art.board.chip} -p COMx -b 460800 write-flash 0x0 {art.merged_filename}",
                "```",
                "",
                "**Atualização via OTA (dispositivo já com firmware compatível):**",
                f"1. Na placa, abra **`System Info -> Configurações -> Atualização OTA`**.",
                f"2. Conecte no Wi-Fi `ESP32-OTA-XXXX` e envie `{art.ota_filename}` em `http://192.168.4.1`, ou use o script CLI:",
                "```powershell",
                f".\\tools\\ota.ps1{extra_flag} -Flash -Bin \"{art.ota_filename}\" -Ssid \"ESP32-OTA-XXXX\" -Pass \"SENHA\" -Pin \"123456\"",
                "```",
                "",
            ]
        )

    lines.extend(
        [
            "## Verificar Integridade (SHA-256)",
            "",
            "```powershell",
            "# PowerShell",
            "Get-FileHash -Algorithm SHA256 *.bin",
            "```",
            "",
            "```bash",
            "# Linux / macOS / Git Bash",
            f"sha256sum -c {SHA256SUMS_FILENAME}",
            "```",
            "",
        ]
    )

    return "\n".join(lines)


def write_release_notes(out_dir: str, content: str) -> str:
    os.makedirs(out_dir, exist_ok=True)
    notes_path = os.path.join(out_dir, RELEASE_NOTES_FILENAME)
    with open(notes_path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(content)
    return notes_path


def _ensure_and_push_tag(repo_root: str, version: str) -> None:
    head_sha = get_git_head_sha(repo_root)
    existing = _run_git(
        repo_root,
        ["rev-parse", "--verify", f"refs/tags/{version}^{{commit}}"],
        check=False,
    )
    if existing.returncode == 0:
        tag_sha = existing.stdout.strip()
        if tag_sha != head_sha:
            raise ReleaseToolError(
                f"A tag local '{version}' ja existe e aponta para {tag_sha[:7]}, "
                f"mas HEAD e {head_sha[:7]}."
            )
    else:
        _run_git(repo_root, ["tag", "-a", version, "-m", f"Release {version}"])
    _run_git(repo_root, ["push", "origin", version])


def _publish_via_gh(
    gh_exe: str,
    version: str,
    notes_path: str,
    asset_paths: list[str],
    draft: bool,
    prerelease: bool,
) -> str:
    cmd = [
        gh_exe,
        "release",
        "create",
        version,
        *asset_paths,
        "--title",
        version,
        "--notes-file",
        notes_path,
    ]
    if draft:
        cmd.append("--draft")
    if prerelease:
        cmd.append("--prerelease")

    proc = subprocess.run(
        cmd,
        text=True,
        capture_output=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout).strip() or f"exit {proc.returncode}"
        raise ReleaseToolError(f"gh release create falhou: {detail}")
    return proc.stdout.strip()


def _publish_via_rest_api(
    repo_slug: str,
    version: str,
    notes_text: str,
    asset_paths: list[str],
    draft: bool,
    prerelease: bool,
    token: str,
    api_base: str = GITHUB_API_BASE,
) -> str:
    base = api_base.rstrip("/")
    headers = {
        "Authorization": f"Bearer {token}",
        "Accept": "application/vnd.github+json",
        "X-GitHub-Api-Version": "2022-11-28",
    }
    payload = {
        "tag_name": version,
        "name": version,
        "body": notes_text,
        "draft": draft,
        "prerelease": prerelease,
    }
    resp = requests.post(
        f"{base}/repos/{repo_slug}/releases",
        headers=headers,
        json=payload,
        timeout=30,
    )
    if resp.status_code not in (200, 201):
        raise ReleaseToolError(
            f"Falha ao criar Release via API GitHub (HTTP {resp.status_code}): {resp.text.strip()}"
        )
    release_data = resp.json()
    upload_url_tmpl = release_data.get("upload_url", "")
    upload_url = upload_url_tmpl.split("{", 1)[0]
    if not upload_url:
        raise ReleaseToolError("Resposta da API GitHub nao retornou upload_url.")

    for path in asset_paths:
        filename = os.path.basename(path)
        content_type = (
            "text/plain; charset=utf-8"
            if filename.endswith(".txt")
            else "application/octet-stream"
        )
        asset_headers = {**headers, "Content-Type": content_type}
        with open(path, "rb") as fh:
            up_resp = requests.post(
                f"{upload_url}?name={filename}",
                headers=asset_headers,
                data=fh,
                timeout=120,
            )
        if up_resp.status_code not in (200, 201):
            raise ReleaseToolError(
                f"Falha ao enviar asset '{filename}' (HTTP {up_resp.status_code}): {up_resp.text.strip()}"
            )

    return str(release_data.get("html_url", f"https://github.com/{repo_slug}/releases"))


def publish_release(
    repo_root: str,
    version: str,
    out_dir: str,
    draft: bool = True,
    force_prerelease: bool = False,
    token: Optional[str] = None,
    api_base: str = GITHUB_API_BASE,
) -> str:
    """Cria/envia a tag Git e publica a Release via gh CLI ou GitHub REST API."""
    cleaned_version, semver_prerelease = validate_semver_tag(version)
    is_prerelease = semver_prerelease or force_prerelease

    notes_path = os.path.join(out_dir, RELEASE_NOTES_FILENAME)
    if not os.path.isfile(notes_path):
        raise ReleaseToolError(f"Arquivo de notas nao encontrado: {notes_path}")

    asset_paths: list[str] = []
    for name in expected_asset_filenames(cleaned_version):
        full = os.path.join(out_dir, name)
        if not os.path.isfile(full):
            raise ReleaseToolError(f"Asset obrigatorio ausente: {full}")
        asset_paths.append(full)

    repo_slug = parse_github_repo_slug(get_remote_url(repo_root))
    gh_exe = shutil.which("gh")
    resolved_token = token or os.environ.get("GITHUB_TOKEN") or os.environ.get("GH_TOKEN")

    if not gh_exe and not resolved_token:
        raise ReleaseToolError(
            "Nem 'gh' CLI nem GITHUB_TOKEN/GH_TOKEN foram encontrados.\n"
            f"Para publicar manualmente, crie a release em https://github.com/{repo_slug}/releases/new "
            f"anexando os 5 arquivos de '{out_dir}' e colando '{notes_path}'."
        )

    _ensure_and_push_tag(repo_root, cleaned_version)

    if gh_exe:
        return _publish_via_gh(
            gh_exe=gh_exe,
            version=cleaned_version,
            notes_path=notes_path,
            asset_paths=asset_paths,
            draft=draft,
            prerelease=is_prerelease,
        )

    with open(notes_path, "r", encoding="utf-8") as fh:
        notes_text = fh.read()
    return _publish_via_rest_api(
        repo_slug=repo_slug,
        version=cleaned_version,
        notes_text=notes_text,
        asset_paths=asset_paths,
        draft=draft,
        prerelease=is_prerelease,
        token=resolved_token or "",
        api_base=api_base,
    )


def _cmd_preflight(args: argparse.Namespace) -> int:
    version, is_prerelease = validate_semver_tag(args.version)
    repo_slug = parse_github_repo_slug(get_remote_url(args.repo_root))
    dirty_lines = check_git_clean(args.repo_root)
    if dirty_lines and not args.allow_dirty:
        preview = "\n".join(f"  {line}" for line in dirty_lines[:20])
        raise ReleaseToolError(
            "Arvore Git com alteracoes nao commitadas:\n"
            f"{preview}\n"
            "Faca commit das alteracoes ou use -AllowDirty para empacotamento local de validacao."
        )
    if dirty_lines:
        print(f"[WARN] Arvore Git suja permitida via --allow-dirty ({len(dirty_lines)} item(ns)).")
    kind = "pre-release" if is_prerelease else "estavel"
    print(f"[PREFLIGHT] OK: repo={repo_slug} version={version} ({kind})")
    return 0


def _cmd_package(args: argparse.Namespace) -> int:
    version, is_prerelease = validate_semver_tag(args.version)
    repo_slug = parse_github_repo_slug(get_remote_url(args.repo_root))
    commit_sha = get_git_short_sha(args.repo_root)
    prev_tag = get_previous_version_tag(args.repo_root, version)
    commits = collect_commits(args.repo_root, prev_tag)

    build_dirs = {
        "esp32-s3-touch-lcd-1.47": os.path.abspath(args.s3_build),
        "esp32-c6-touch-lcd-1.47": os.path.abspath(args.c6_build),
    }
    out_dir = os.path.abspath(args.out_dir)

    artifacts: list[PackagedArtifact] = []
    for profile in BOARD_PROFILES:
        print(f"[PACKAGE] Validando e empacotando {profile.display_name}...")
        art = package_board(
            profile=profile,
            build_dir=build_dirs[profile.board_id],
            version=version,
            out_dir=out_dir,
            python_exe=sys.executable,
        )
        artifacts.append(art)
        print(
            f"[PACKAGE] {profile.board_id}: ver={art.fw_info.version} "
            f"ota={art.ota_size} B merged={art.merged_size} B"
        )

    sums_path = write_sha256sums(out_dir, artifacts)
    notes_content = render_release_notes(
        version=version,
        is_prerelease=is_prerelease,
        repo_slug=repo_slug,
        commit_sha=commit_sha,
        prev_tag=prev_tag,
        commits=commits,
        artifacts=artifacts,
    )
    notes_path = write_release_notes(out_dir, notes_content)
    print(f"[PACKAGE] Checksums: {sums_path}")
    print(f"[PACKAGE] Notas:     {notes_path}")
    print(f"[PACKAGE] Concluido em: {out_dir}")
    return 0


def _cmd_publish(args: argparse.Namespace) -> int:
    url = publish_release(
        repo_root=os.path.abspath(args.repo_root),
        version=args.version,
        out_dir=os.path.abspath(args.out_dir),
        draft=not args.no_draft,
        force_prerelease=args.prerelease,
    )
    print(f"[PUBLISH] Release criada: {url}")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Empacotamento e publicacao de releases ESP32-S3 / ESP32-C6."
    )
    sub = parser.add_subparsers(dest="command", required=True)

    p_pre = sub.add_parser("preflight", help="Valida versao SemVer, remote GitHub e arvore Git.")
    p_pre.add_argument("--repo-root", required=True)
    p_pre.add_argument("--version", required=True)
    p_pre.add_argument("--allow-dirty", action="store_true")
    p_pre.set_defaults(func=_cmd_preflight)

    p_pkg = sub.add_parser("package", help="Valida builds S3/C6 e gera artefatos de release.")
    p_pkg.add_argument("--repo-root", required=True)
    p_pkg.add_argument("--version", required=True)
    p_pkg.add_argument("--s3-build", required=True)
    p_pkg.add_argument("--c6-build", required=True)
    p_pkg.add_argument("--out-dir", required=True)
    p_pkg.set_defaults(func=_cmd_package)

    p_pub = sub.add_parser("publish", help="Cria tag e publica Release no GitHub.")
    p_pub.add_argument("--repo-root", required=True)
    p_pub.add_argument("--version", required=True)
    p_pub.add_argument("--out-dir", required=True)
    p_pub.add_argument("--no-draft", action="store_true")
    p_pub.add_argument("--prerelease", action="store_true")
    p_pub.set_defaults(func=_cmd_publish)

    return parser


def main(argv: Optional[list[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        return args.func(args)
    except ReleaseToolError as exc:
        print(f"[ERRO] {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
