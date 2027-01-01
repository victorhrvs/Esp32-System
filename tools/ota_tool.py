#!/usr/bin/env python3
"""Utilitario CLI de PC para OTA e streaming de logs Wi-Fi (ESP32-S3-Touch-LCD-1.47)."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from typing import Callable, Optional
from xml.sax.saxutils import escape as xml_escape

import requests

EXPECTED_PROJECT_NAME = "esp32s3_system"
EXPECTED_CHIP_ID_ESP32S3 = 0x0009
EXPECTED_CHIP_ID_ESP32C6 = 0x000D
CHIP_IDS = {
    "esp32s3": EXPECTED_CHIP_ID_ESP32S3,
    "esp32c6": EXPECTED_CHIP_ID_ESP32C6,
}
ESP_IMAGE_MAGIC = 0xE9
ESP_APP_DESC_MAGIC = 0xABCD5432
MIN_HEADER_LEN = 288
DEFAULT_MAX_OTA_BYTES = 4 * 1024 * 1024
DEFAULT_HOST = "192.168.4.1"
PIN_PATTERN = re.compile(r"^[0-9]{6}$")


def default_wifi_cache_path() -> str:
    base = os.environ.get("LOCALAPPDATA") or os.path.expanduser("~")
    return os.path.join(base, "esp32-system", "wifi_cache.json")


def load_wifi_cache(cache_path: Optional[str] = None) -> dict:
    path = cache_path or default_wifi_cache_path()
    if not os.path.isfile(path):
        return {"last_ssid": "", "networks": {}}
    try:
        with open(path, "r", encoding="utf-8") as fh:
            data = json.load(fh)
        if not isinstance(data, dict):
            return {"last_ssid": "", "networks": {}}
        nets = data.get("networks")
        if not isinstance(nets, dict):
            nets = {}
        last = data.get("last_ssid")
        if not isinstance(last, str):
            last = ""
        return {"last_ssid": last, "networks": nets}
    except Exception:
        return {"last_ssid": "", "networks": {}}


def save_wifi_cache_entry(ssid: str, password: str, cache_path: Optional[str] = None) -> None:
    if not ssid or not password:
        return
    path = cache_path or default_wifi_cache_path()
    data = load_wifi_cache(path)
    data["last_ssid"] = ssid
    data["networks"][ssid] = password
    parent = os.path.dirname(path)
    if parent:
        os.makedirs(parent, exist_ok=True)
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(data, fh, indent=2)


def clear_wifi_cache(ssid: Optional[str] = None, cache_path: Optional[str] = None) -> None:
    path = cache_path or default_wifi_cache_path()
    if not os.path.isfile(path):
        return
    if not ssid:
        try:
            os.remove(path)
        except OSError:
            pass
        return
    data = load_wifi_cache(path)
    data["networks"].pop(ssid, None)
    if data.get("last_ssid") == ssid:
        data["last_ssid"] = next(iter(data["networks"].keys()), "")
    parent = os.path.dirname(path)
    if parent:
        os.makedirs(parent, exist_ok=True)
    with open(path, "w", encoding="utf-8") as fh:
        json.dump(data, fh, indent=2)


def resolve_cached_wifi_creds(
    ssid: str,
    password: str,
    reset_wifi: bool = False,
    cache_path: Optional[str] = None,
) -> tuple[str, str, bool]:
    """Retorna (ssid, password, used_cache)."""
    if reset_wifi:
        clear_wifi_cache(None, cache_path=cache_path)
    if ssid and password:
        return ssid, password, False
    cache = load_wifi_cache(cache_path)
    nets = cache.get("networks", {})
    if ssid and not password and isinstance(nets.get(ssid), str) and nets[ssid]:
        return ssid, nets[ssid], True
    if not ssid and not password:
        last_ssid = cache.get("last_ssid", "")
        if last_ssid and isinstance(nets.get(last_ssid), str) and nets[last_ssid]:
            return last_ssid, nets[last_ssid], True
    return ssid, password, False


@dataclass(frozen=True)
class FirmwareInfo:
    path: str
    size_bytes: int
    version: str
    project_name: str
    idf_version: str
    build_date: str
    build_time: str
    sha256: str


@dataclass(frozen=True)
class WifiInterfaceState:
    connected: bool
    interface_name: str
    ssid: Optional[str] = None
    profile_name: Optional[str] = None


class OtaToolError(RuntimeError):
    """Erro operacional esperado no utilitario OTA."""


def validate_pin(pin: str) -> str:
    cleaned = (pin or "").strip()
    if not PIN_PATTERN.match(cleaned):
        raise OtaToolError("PIN invalido: informe exatamente 6 digitos numericos.")
    return cleaned


def validate_firmware_bin(
    bin_path: str,
    max_size_bytes: int = DEFAULT_MAX_OTA_BYTES,
    expected_project: str = EXPECTED_PROJECT_NAME,
    expected_chip: str = "esp32s3",
) -> FirmwareInfo:
    if expected_chip not in CHIP_IDS:
        raise OtaToolError(
            f"Target desconhecido: '{expected_chip}' (suportados: {', '.join(CHIP_IDS)})."
        )
    expected_chip_id = CHIP_IDS[expected_chip]
    if not bin_path or not os.path.isfile(bin_path):
        raise OtaToolError(f"Arquivo .bin nao encontrado: {bin_path}")

    size_bytes = os.path.getsize(bin_path)
    if size_bytes < MIN_HEADER_LEN:
        raise OtaToolError(
            f"Arquivo .bin muito pequeno ({size_bytes} B < {MIN_HEADER_LEN} B)."
        )
    if max_size_bytes > 0 and size_bytes > max_size_bytes:
        raise OtaToolError(
            f"Arquivo .bin excede a particao OTA ({size_bytes} B > {max_size_bytes} B)."
        )

    with open(bin_path, "rb") as fh:
        header = fh.read(MIN_HEADER_LEN)
        hasher = hashlib.sha256(header)
        while True:
            chunk = fh.read(65536)
            if not chunk:
                break
            hasher.update(chunk)

    magic = header[0]
    if magic != ESP_IMAGE_MAGIC:
        raise OtaToolError(f"Magic byte invalido: 0x{magic:02X} (esperado 0xE9).")

    (chip_id,) = struct.unpack_from("<H", header, 12)
    if chip_id != expected_chip_id:
        raise OtaToolError(
            f"Chip ID invalido: 0x{chip_id:04X} (esperado {expected_chip} 0x{expected_chip_id:04X})."
        )

    (app_magic,) = struct.unpack_from("<I", header, 32)
    if app_magic != ESP_APP_DESC_MAGIC:
        raise OtaToolError(
            f"esp_app_desc magic invalido: 0x{app_magic:08X} (esperado 0xABCD5432)."
        )

    version = header[48:80].split(b"\x00", 1)[0].decode("utf-8", errors="replace")
    project_name = header[80:112].split(b"\x00", 1)[0].decode("utf-8", errors="replace")
    build_time = header[112:128].split(b"\x00", 1)[0].decode("utf-8", errors="replace")
    build_date = header[128:144].split(b"\x00", 1)[0].decode("utf-8", errors="replace")
    idf_version = header[144:176].split(b"\x00", 1)[0].decode("utf-8", errors="replace")

    if expected_project and project_name != expected_project:
        raise OtaToolError(
            f"Projeto invalido no .bin: '{project_name}' (esperado '{expected_project}')."
        )

    return FirmwareInfo(
        path=bin_path,
        size_bytes=size_bytes,
        version=version,
        project_name=project_name,
        idf_version=idf_version,
        build_date=build_date,
        build_time=build_time,
        sha256=hasher.hexdigest(),
    )


def build_wpa2_profile_xml(ssid: str, password: str) -> str:
    if not ssid or len(ssid.encode("utf-8")) > 32:
        raise OtaToolError("SSID invalido (1..32 bytes).")
    if not password or len(password) < 8 or len(password) > 63:
        raise OtaToolError("Senha WPA2 invalida (8..63 caracteres).")

    safe_ssid = xml_escape(ssid)
    safe_pass = xml_escape(password)
    return (
        '<?xml version="1.0"?>\n'
        '<WLANProfile xmlns="http://www.microsoft.com/networking/WLAN/profile/v1">\n'
        f"  <name>{safe_ssid}</name>\n"
        "  <SSIDConfig>\n"
        "    <SSID>\n"
        f"      <name>{safe_ssid}</name>\n"
        "    </SSID>\n"
        "  </SSIDConfig>\n"
        "  <connectionType>ESS</connectionType>\n"
        "  <connectionMode>manual</connectionMode>\n"
        "  <MSM>\n"
        "    <security>\n"
        "      <authEncryption>\n"
        "        <authentication>WPA2PSK</authentication>\n"
        "        <encryption>AES</encryption>\n"
        "        <useOneX>false</useOneX>\n"
        "      </authEncryption>\n"
        "      <sharedKey>\n"
        "        <keyType>passPhrase</keyType>\n"
        "        <protected>false</protected>\n"
        f"        <keyMaterial>{safe_pass}</keyMaterial>\n"
        "      </sharedKey>\n"
        "    </security>\n"
        "  </MSM>\n"
        "</WLANProfile>\n"
    )


def parse_netsh_interface_info(output: str) -> WifiInterfaceState:
    iface_name = "Wi-Fi"
    connected = False
    state_seen = False
    ssid: Optional[str] = None
    profile: Optional[str] = None

    for raw_line in (output or "").splitlines():
        line = raw_line.strip()
        if ":" not in line:
            continue
        key, val = line.split(":", 1)
        k = key.strip().lower()
        v = val.strip()

        if k in ("nome", "name") and iface_name == "Wi-Fi":
            iface_name = v or iface_name
        elif k in ("estado", "state") and not state_seen:
            low = v.lower()
            if low in ("conectado", "connected"):
                connected = True
                state_seen = True
            elif low in ("desconectado", "disconnected"):
                connected = False
                state_seen = True
        elif k in ("ssid", "ap ssid") and ssid is None:
            ssid = v or None
        elif k in ("perfil", "profile") and profile is None:
            profile = v or None

    return WifiInterfaceState(
        connected=connected,
        interface_name=iface_name,
        ssid=ssid if connected else None,
        profile_name=profile if connected else None,
    )


def _probe_host_ready(host: str) -> bool:
    if not host:
        return False
    try:
        resp = requests.get(f"http://{host}/status", timeout=1.0)
        return resp.status_code == 200
    except Exception:
        return False


def _run_netsh(args: list[str]) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        ["netsh", "wlan"] + args,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=False,
    )


class WindowsWifiManager:
    """Gerencia conexao temporaria ao SoftAP no Windows via netsh com limpeza garantida."""

    def __init__(
        self,
        ssid: str,
        password: str,
        enabled: bool = True,
        host: str = DEFAULT_HOST,
    ) -> None:
        self.ssid = ssid
        self.password = password
        self.enabled = enabled
        self.host = host
        self._prev_state: Optional[WifiInterfaceState] = None
        self._profile_added = False
        self._did_connect = False

    def capture_previous(self) -> Optional[WifiInterfaceState]:
        if not self.enabled:
            return None
        res = _run_netsh(["show", "interfaces"])
        if res.returncode != 0:
            raise OtaToolError(f"Falha ao consultar interface Wi-Fi: {res.stderr.strip() or res.stdout.strip()}")
        self._prev_state = parse_netsh_interface_info(res.stdout)
        return self._prev_state

    def connect(self, timeout_s: float = 20.0) -> None:
        if not self.enabled:
            return
        if self._prev_state is None:
            self.capture_previous()

        if self._prev_state and self._prev_state.connected and (
            self._prev_state.ssid == self.ssid or self._prev_state.profile_name == self.ssid
        ):
            print(f"[Wi-Fi] Ja conectado em '{self.ssid}'.")
            return

        if not self._profile_added:
            xml = build_wpa2_profile_xml(self.ssid, self.password)
            tmp_path = None
            try:
                with tempfile.NamedTemporaryFile(
                    mode="w", suffix=".xml", encoding="utf-8", delete=False
                ) as tmp:
                    tmp.write(xml)
                    tmp_path = tmp.name
                res = _run_netsh(["add", "profile", f"filename={tmp_path}", "user=current"])
                if res.returncode != 0:
                    raise OtaToolError(
                        f"Falha ao registrar perfil Wi-Fi temporario: {res.stdout.strip() or res.stderr.strip()}"
                    )
                self._profile_added = True
            finally:
                if tmp_path and os.path.exists(tmp_path):
                    os.unlink(tmp_path)

        print(f"[Wi-Fi] Conectando em '{self.ssid}'...")
        res = _run_netsh(["connect", f"name={self.ssid}"])
        if res.returncode != 0:
            raise OtaToolError(
                f"Falha ao conectar em '{self.ssid}': {res.stdout.strip() or res.stderr.strip()}"
            )
        self._did_connect = True
        last_connect_try = time.time()
        last_state = WifiInterfaceState(connected=False, interface_name="Wi-Fi")

        deadline = time.time() + timeout_s
        while time.time() < deadline:
            if _probe_host_ready(self.host):
                print(f"[Wi-Fi] Conectado em '{self.ssid}' ({self.host} respondeu).")
                return
            chk = _run_netsh(["show", "interfaces"])
            last_state = parse_netsh_interface_info(chk.stdout)
            if last_state.connected and (
                last_state.ssid == self.ssid or last_state.profile_name == self.ssid
            ):
                print(f"[Wi-Fi] Conectado em '{self.ssid}'.")
                return
            if (time.time() - last_connect_try) >= 4.0 and not last_state.connected:
                _run_netsh(["connect", f"name={self.ssid}"])
                last_connect_try = time.time()
            time.sleep(0.5)
        raise OtaToolError(
            f"Timeout ao aguardar conexao em '{self.ssid}' "
            f"(ultimo estado netsh: connected={last_state.connected}, "
            f"ssid={last_state.ssid!r}, perfil={last_state.profile_name!r})."
        )

    def cleanup(self) -> None:
        if not self.enabled:
            return
        try:
            if self._did_connect:
                _run_netsh(["disconnect"])
            if self._profile_added:
                _run_netsh(["delete", "profile", f"name={self.ssid}"])
                print(f"[Wi-Fi] Perfil temporario '{self.ssid}' removido.")
                self._profile_added = False
            if self._prev_state and self._prev_state.connected and self._prev_state.profile_name:
                prev_prof = self._prev_state.profile_name
                if prev_prof != self.ssid:
                    print(f"[Wi-Fi] Restaurando rede anterior '{prev_prof}'...")
                    _run_netsh(["connect", f"name={prev_prof}"])
        except Exception as exc:  # pragma: no cover - defensive cleanup
            print(f"[Wi-Fi] Aviso na limpeza: {exc}", file=sys.stderr)


class _ProgressFileReader:
    def __init__(self, path: str, total_bytes: int, on_progress: Callable[[int, int], None]) -> None:
        self._fh = open(path, "rb")
        self._total = total_bytes
        self._sent = 0
        self._on_progress = on_progress

    def __len__(self) -> int:
        return self._total

    def read(self, size: int = 8192) -> bytes:
        chunk = self._fh.read(size if size and size > 0 else 8192)
        if chunk:
            self._sent += len(chunk)
            self._on_progress(self._sent, self._total)
        return chunk

    def close(self) -> None:
        self._fh.close()

    def __enter__(self) -> "_ProgressFileReader":
        return self

    def __exit__(self, *args: object) -> None:
        self.close()


def _print_progress(sent: int, total: int) -> None:
    pct = 100.0 if total <= 0 else (sent * 100.0 / total)
    bar_w = 28
    filled = int(round(bar_w * min(pct, 100.0) / 100.0))
    bar = "#" * filled + "-" * (bar_w - filled)
    sys.stdout.write(
        f"\r[OTA] [{bar}] {pct:5.1f}% ({sent // 1024}/{total // 1024} KB)"
    )
    sys.stdout.flush()


def wait_for_host(host: str, timeout_s: float = 20.0) -> dict:
    url = f"http://{host}/status"
    deadline = time.time() + timeout_s
    last_err = ""
    while time.time() < deadline:
        try:
            resp = requests.get(url, timeout=2.0)
            if resp.status_code == 200:
                return resp.json()
            last_err = f"HTTP {resp.status_code}"
        except Exception as exc:
            last_err = str(exc)
        time.sleep(0.5)
    raise OtaToolError(f"ESP32-S3 inacessivel em {url} ({last_err}).")


def upload_ota(
    host: str,
    fw: FirmwareInfo,
    pin: str,
    keep_log: bool = False,
    progress_cb: Optional[Callable[[int, int], None]] = _print_progress,
    timeout_s: float = 120.0,
) -> dict:
    pin = validate_pin(pin)
    url = f"http://{host}/ota"
    headers = {
        "X-OTA-Pin": pin,
        "Content-Type": "application/octet-stream",
        "Content-Length": str(fw.size_bytes),
    }
    if keep_log:
        headers["X-OTA-Keep-Log"] = "1"

    cb = progress_cb if progress_cb is not None else (lambda _s, _t: None)
    with _ProgressFileReader(fw.path, fw.size_bytes, cb) as body:
        resp = requests.post(url, data=body, headers=headers, timeout=timeout_s)
    if progress_cb is not None:
        sys.stdout.write("\n")
        sys.stdout.flush()

    if resp.status_code == 200:
        try:
            return resp.json()
        except Exception:
            return {"ok": True, "message": resp.text.strip()}

    detail = resp.text.strip()
    hints = {
        400: "Arquivo .bin rejeitado pelo dispositivo.",
        401: "PIN incorreto.",
        409: "Conflito de estado (sessao OTA inativa ou upload ja em andamento).",
        413: "Firmware excede o tamanho da particao OTA.",
        423: "Sessao bloqueada apos 5 tentativas de PIN incorreto.",
    }
    hint = hints.get(resp.status_code, "Falha no servidor OTA.")
    raise OtaToolError(f"HTTP {resp.status_code}: {hint} ({detail})")


def stop_remote_logs(host: str, pin: str) -> bool:
    try:
        resp = requests.post(
            f"http://{host}/logs/stop",
            headers={"X-OTA-Pin": pin},
            timeout=2.5,
        )
        return resp.status_code == 200
    except Exception:
        return False


def monitor_wifi_logs(
    host: str,
    pin: str,
    reconnect_fn: Optional[Callable[[], None]] = None,
    max_polls: Optional[int] = None,
    output_stream=None,
) -> int:
    pin = validate_pin(pin)
    out = output_stream if output_stream is not None else sys.stdout
    since = 0
    polls = 0
    reconnect_attempts = 0

    out.write("[Logs] Conectando ao stream Wi-Fi... (Ctrl+C para encerrar)\n")
    out.flush()

    try:
        while max_polls is None or polls < max_polls:
            polls += 1
            try:
                resp = requests.get(
                    f"http://{host}/logs",
                    params={"since": str(since)},
                    headers={"X-OTA-Pin": pin},
                    timeout=5.0,
                )
            except Exception:
                reconnect_attempts += 1
                if reconnect_fn is not None and reconnect_attempts <= 6:
                    time.sleep(1.0)
                    try:
                        reconnect_fn()
                    except Exception:
                        pass
                    continue
                if reconnect_attempts > 15:
                    raise OtaToolError("Conexao perdida com o servidor de logs Wi-Fi.")
                time.sleep(0.5)
                continue

            reconnect_attempts = 0
            if resp.status_code == 401 or resp.status_code == 423:
                raise OtaToolError(f"Acesso aos logs negado (HTTP {resp.status_code}).")
            if resp.status_code != 200:
                time.sleep(0.4)
                continue

            next_seq = resp.headers.get("X-Log-Seq")
            if next_seq and next_seq.isdigit():
                since = int(next_seq)

            if resp.text:
                out.write(resp.text)
                out.flush()

            if resp.headers.get("X-Log-Active") == "0":
                out.write("\n[Logs] Sessao encerrada pelo dispositivo.\n")
                out.flush()
                return 0
    except KeyboardInterrupt:
        out.write("\n[Logs] Encerrando logs Wi-Fi no ESP32-S3...\n")
        out.flush()
        stop_remote_logs(host, pin)
        return 0
    return 0


def run_serial_monitor(port: str) -> int:
    print(f"[Serial] Abrindo monitor serial em {port} (Ctrl+C para sair)...")
    try:
        import serial  # type: ignore
    except ImportError as exc:
        raise OtaToolError(f"pyserial indisponivel: {exc}")

    try:
        with serial.Serial(port, 115200, timeout=0.5) as ser:
            while True:
                data = ser.read(1024)
                if data:
                    sys.stdout.write(data.decode("utf-8", errors="replace"))
                    sys.stdout.flush()
    except KeyboardInterrupt:
        print("\n[Serial] Monitor encerrado.")
    return 0


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        description="Utilitario CLI de upload OTA e logs Wi-Fi para ESP32-S3-Touch-LCD-1.47"
    )
    p.add_argument("--flash", action="store_true", help="Enviar firmware .bin via OTA HTTP")
    p.add_argument("--monitor", action="store_true", help="Monitorar logs Wi-Fi em tempo real")
    p.add_argument("--no-wifi-switch", action="store_true", help="Nao alternar Wi-Fi do Windows via netsh")
    p.add_argument("--bin", dest="bin_path", default="build/esp32s3_system.bin", help="Caminho do .bin")
    p.add_argument("--max-size", dest="max_size", type=int, default=DEFAULT_MAX_OTA_BYTES,
                   help="Tamanho maximo da particao OTA em bytes (padrao: 4194304)")
    p.add_argument("--chip", choices=sorted(CHIP_IDS.keys()), default="esp32s3",
                   help="Chip alvo esperado no header do .bin (padrao: esp32s3)")
    p.add_argument("--host", default=DEFAULT_HOST, help="IP do SoftAP (padrao: 192.168.4.1)")
    p.add_argument("--ssid", default="", help="SSID exibido na tela do ESP32-S3 (ESP32-OTA-XXXX)")
    p.add_argument("--password", default="", help="Senha WPA2 de 8 chars exibida na tela")
    p.add_argument("--reset-wifi", action="store_true", help="Ignorar/limpar cache local de senha Wi-Fi")
    p.add_argument("--pin", default="", help="PIN de 6 digitos exibido na tela")
    p.add_argument("--port", default="", help="Opcional: usar monitor serial USB (ex.: COM4)")
    return p


def main(argv: Optional[list[str]] = None) -> int:
    args = build_arg_parser().parse_args(argv)
    if not args.flash and not args.monitor:
        args.flash = True
        args.monitor = True

    fw: Optional[FirmwareInfo] = None
    if args.flash:
        fw = validate_firmware_bin(
            args.bin_path,
            max_size_bytes=args.max_size,
            expected_chip=args.chip,
        )
        print(
            f"[BIN] OK: project={fw.project_name} ver={fw.version} "
            f"size={fw.size_bytes} B ({fw.size_bytes / 1024:.1f} KB) "
            f"idf={fw.idf_version} build='{fw.build_date} {fw.build_time}'"
        )
        print(f"[BIN] SHA-256: {fw.sha256}")

    pin = args.pin.strip() if args.pin else ""
    ssid = args.ssid.strip() if args.ssid else ""
    password = args.password.strip() if args.password else ""

    if args.monitor and args.port and not args.flash:
        return run_serial_monitor(args.port)

    use_wifi_switch = not args.no_wifi_switch
    used_cache = False
    if use_wifi_switch:
        ssid, password, used_cache = resolve_cached_wifi_creds(
            ssid, password, reset_wifi=bool(args.reset_wifi)
        )
        if used_cache:
            print(f"[Wi-Fi] Usando credenciais em cache: {ssid} (use -ResetWifi para trocar)")
    if use_wifi_switch and not ssid:
        ssid = input("SSID do SoftAP (exibido na tela, ex. ESP32-OTA-XXXX): ").strip()
    if use_wifi_switch and not password:
        password = input("Senha WPA2 (exibida na tela): ").strip()
    if not pin:
        pin = input("PIN de 6 digitos (exibido na tela ou app Android): ").strip()
    pin = validate_pin(pin)

    wifi_mgr = WindowsWifiManager(
        ssid=ssid,
        password=password,
        enabled=use_wifi_switch,
        host=args.host,
    )
    try:
        if use_wifi_switch:
            wifi_mgr.capture_previous()
            try:
                wifi_mgr.connect(timeout_s=20.0)
            except OtaToolError:
                if used_cache:
                    print(f"[Wi-Fi] Falha com senha em cache para {ssid}; limpando cache.")
                    clear_wifi_cache(ssid)
                    password = input("Nova senha WPA2 (exibida na tela): ").strip()
                    wifi_mgr.password = password
                    wifi_mgr.connect(timeout_s=20.0)
                else:
                    raise
            save_wifi_cache_entry(ssid, password)

        if args.flash and fw is not None:
            wait_for_host(args.host, timeout_s=15.0)
            keep_log = bool(args.monitor and not args.port)
            print(f"[OTA] Enviando '{fw.path}' para http://{args.host}/ota (keep_log={keep_log})...")
            res = upload_ota(args.host, fw, pin=pin, keep_log=keep_log)
            print(f"[OTA] Sucesso: {res.get('message', 'Rebooting')}")

        if args.monitor:
            if args.port:
                return run_serial_monitor(args.port)
            if args.flash:
                print("[Logs] Aguardando reboot do ESP32-S3 (~3-6s)...")
                time.sleep(3.5)
                if use_wifi_switch:
                    wifi_mgr.connect(timeout_s=25.0)
            wait_for_host(args.host, timeout_s=25.0)
            return monitor_wifi_logs(
                args.host,
                pin=pin,
                reconnect_fn=(lambda: wifi_mgr.connect(timeout_s=15.0)) if use_wifi_switch else None,
            )
    except OtaToolError as exc:
        print(f"[ERRO] {exc}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\n[INFO] Operacao cancelada pelo usuario.")
        return 130
    finally:
        wifi_mgr.cleanup()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
