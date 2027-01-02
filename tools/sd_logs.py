#!/usr/bin/env python3
"""Utilitario CLI de PC para baixar logs salvos no cartao SD do ESP32."""

from __future__ import annotations

import argparse
import csv
import os
import re
import sys
from typing import Any, Dict, List, Optional

import requests

try:
    import ota_tool
except ImportError:  # pragma: no cover
    from tools import ota_tool  # type: ignore

DEFAULT_OUT_DIR = "sd_logs_downloads"
SAFE_LOG_RE = re.compile(r"^[A-Za-z0-9._-]+\.(?:log|csv)$")
SUMMARY_PATTERNS: Dict[str, str] = {
    "backlight_off": "Backlight -> OFF",
    "keep_screen_on": "keep_screen_on ->",
    "obd2_disconnected": "OBD2 disconnected",
    "car_state_changes": "CAR_STATE:",
    "elm327_err": "ELM327 err",
    "obd2_query_timeout": "OBD2 query timeout",
    "r19_updates": "R-19 updated:",
    "r19_expired": "R-19 expired",
    "gps_first_rx": "GPS 0xFF52 first rx",
}


def is_safe_log_filename(name: str) -> bool:
    if not name or ".." in name or "/" in name or "\\" in name or len(name) >= 64:
        return False
    return bool(SAFE_LOG_RE.match(name))


def select_files_to_download(
    remote_files: List[dict],
    out_dir: str,
    download_all: bool = False,
) -> List[dict]:
    selected: List[dict] = []
    for entry in remote_files:
        name = str(entry.get("name", ""))
        size = int(entry.get("size", 0))
        if not is_safe_log_filename(name):
            continue
        if download_all:
            selected.append({"name": name, "size": size})
            continue
        local_path = os.path.join(out_dir, name)
        if not os.path.isfile(local_path) or os.path.getsize(local_path) != size:
            selected.append({"name": name, "size": size})
    return selected


def summarize_log_files(paths: List[str]) -> Dict[str, int]:
    counts = {k: 0 for k in SUMMARY_PATTERNS}
    for path in paths:
        if not path.lower().endswith(".log") or not os.path.isfile(path):
            continue
        with open(path, "r", encoding="utf-8", errors="replace") as fh:
            for line in fh:
                for key, needle in SUMMARY_PATTERNS.items():
                    if needle in line:
                        counts[key] += 1
    return counts


def _to_float(val: Any, default: float = 0.0) -> float:
    if val is None or str(val).strip() == "":
        return default
    try:
        return float(val)
    except (TypeError, ValueError):
        return default


def _to_int(val: Any, default: int = 0) -> int:
    if val is None or str(val).strip() == "":
        return default
    try:
        return int(float(val))
    except (TypeError, ValueError):
        return default


def summarize_power_csv_files(paths: List[str]) -> Optional[Dict[str, Any]]:
    csv_paths = [p for p in paths if p.lower().endswith(".csv") and os.path.isfile(p)]
    if not csv_paths:
        return None

    total_active_ms = 0
    total_sleep_ms = 0
    total_wakes = 0
    comp_mah: Dict[str, float] = {
        "LCD/Backlight": 0.0,
        "CPU": 0.0,
        "Wi-Fi": 0.0,
        "BLE": 0.0,
        "IMU": 0.0,
        "SD": 0.0,
    }
    app_mah: Dict[str, float] = {}
    app_ms: Dict[str, int] = {}

    first_vbat_mv: Optional[int] = None
    last_vbat_mv: Optional[int] = None
    first_soc: Optional[int] = None
    last_soc: Optional[int] = None

    discharge_s = 0.0
    discharge_mv_sum = 0.0
    discharge_soc_sum = 0.0
    prev_dis_vbat: Optional[int] = None
    prev_dis_soc: Optional[int] = None
    row_count = 0

    for path in csv_paths:
        with open(path, "r", encoding="utf-8", errors="replace", newline="") as fh:
            reader = csv.DictReader(fh)
            for row in reader:
                row_count += 1
                active_ms = _to_int(row.get("active_ms"))
                sleep_ms = _to_int(row.get("sleep_ms"))
                win_ms = active_ms + sleep_ms
                if win_ms <= 0:
                    win_s = _to_float(row.get("win_s"))
                    win_ms = int(round(win_s * 1000.0))
                hours = win_ms / 3600000.0

                total_active_ms += active_ms
                total_sleep_ms += sleep_ms
                total_wakes += _to_int(row.get("wakes"))

                ma_cpu = _to_float(row.get("ma_cpu"))
                ma_lcd = _to_float(row.get("ma_lcd"))
                ma_wifi = _to_float(row.get("ma_wifi"))
                ma_ble = _to_float(row.get("ma_ble"))
                ma_imu = _to_float(row.get("ma_imu"))
                ma_sd = _to_float(row.get("ma_sd"))
                ma_total = _to_float(row.get("ma_total"))

                comp_mah["LCD/Backlight"] += ma_lcd * hours
                comp_mah["CPU"] += ma_cpu * hours
                comp_mah["Wi-Fi"] += ma_wifi * hours
                comp_mah["BLE"] += ma_ble * hours
                comp_mah["IMU"] += ma_imu * hours
                comp_mah["SD"] += ma_sd * hours

                app = (row.get("app") or "none").strip() or "none"
                app_mah[app] = app_mah.get(app, 0.0) + (ma_total * hours)
                app_ms[app] = app_ms.get(app, 0) + win_ms

                vbat_mv = _to_int(row.get("vbat_mv"))
                soc_pct = _to_int(row.get("soc_pct"))
                chg = _to_int(row.get("chg"))
                if vbat_mv >= 2000:
                    if first_vbat_mv is None:
                        first_vbat_mv = vbat_mv
                        first_soc = soc_pct
                    last_vbat_mv = vbat_mv
                    last_soc = soc_pct
                    if chg == 0:
                        if prev_dis_vbat is not None and prev_dis_soc is not None and win_ms > 0:
                            discharge_s += win_ms / 1000.0
                            discharge_mv_sum += float(vbat_mv - prev_dis_vbat)
                            discharge_soc_sum += float(soc_pct - prev_dis_soc)
                        prev_dis_vbat = vbat_mv
                        prev_dis_soc = soc_pct
                    else:
                        prev_dis_vbat = None
                        prev_dis_soc = None
                else:
                    prev_dis_vbat = None
                    prev_dis_soc = None

    if row_count == 0:
        return None

    total_ms = total_active_ms + total_sleep_ms
    total_mah = sum(comp_mah.values())
    avg_ma = (total_mah / (total_ms / 3600000.0)) if total_ms > 0 else 0.0
    sleep_pct = (100.0 * total_sleep_ms / total_ms) if total_ms > 0 else 0.0

    mv_per_h: Optional[float] = None
    soc_per_h: Optional[float] = None
    if discharge_s >= 60.0:
        mv_per_h = (discharge_mv_sum * 3600.0) / discharge_s
        soc_per_h = (discharge_soc_sum * 3600.0) / discharge_s

    comp_ranking = sorted(
        (
            {
                "name": name,
                "mah": mah,
                "pct": (100.0 * mah / total_mah) if total_mah > 0 else 0.0,
            }
            for name, mah in comp_mah.items()
        ),
        key=lambda item: item["mah"],
        reverse=True,
    )
    app_ranking = sorted(
        (
            {
                "name": name,
                "mah": mah,
                "ms": app_ms.get(name, 0),
                "pct": (100.0 * mah / total_mah) if total_mah > 0 else 0.0,
            }
            for name, mah in app_mah.items()
        ),
        key=lambda item: item["mah"],
        reverse=True,
    )

    return {
        "files": csv_paths,
        "rows": row_count,
        "total_ms": total_ms,
        "active_ms": total_active_ms,
        "sleep_ms": total_sleep_ms,
        "sleep_pct": sleep_pct,
        "wakes": total_wakes,
        "first_vbat_mv": first_vbat_mv,
        "last_vbat_mv": last_vbat_mv,
        "first_soc": first_soc,
        "last_soc": last_soc,
        "mv_per_h": mv_per_h,
        "soc_per_h": soc_per_h,
        "total_mah": total_mah,
        "avg_ma": avg_ma,
        "components": comp_ranking,
        "apps": app_ranking,
    }


def format_power_report(report: Dict[str, Any]) -> str:
    lines: List[str] = ["=== Relatorio de Energia (power_*.csv) ==="]
    dur_min = report["total_ms"] / 60000.0
    act_pct = 100.0 - report["sleep_pct"]
    lines.append(
        f"  Duracao: {dur_min:.1f} min ({report['rows']} amostras) | "
        f"Ativo: {act_pct:.1f}% | Light Sleep: {report['sleep_pct']:.1f}% | "
        f"Wakes: {report['wakes']}"
    )
    if report["first_vbat_mv"] is not None and report["last_vbat_mv"] is not None:
        lines.append(
            f"  Bateria: {report['first_vbat_mv']} mV ({report['first_soc']}%) -> "
            f"{report['last_vbat_mv']} mV ({report['last_soc']}%)"
        )
    if report["mv_per_h"] is not None and report["soc_per_h"] is not None:
        lines.append(
            f"  Descarga real (sem carga): {report['mv_per_h']:.1f} mV/h | "
            f"{report['soc_per_h']:.1f}%/h"
        )
    lines.append(
        f"  Consumo estimado: {report['total_mah']:.2f} mAh "
        f"(media {report['avg_ma']:.1f} mA)"
    )
    lines.append("  Ranking por componente:")
    for item in report["components"]:
        lines.append(f"    - {item['name']:14s} {item['mah']:6.2f} mAh ({item['pct']:5.1f}%)")
    lines.append("  Ranking por app:")
    for item in report["apps"]:
        mins = item["ms"] / 60000.0
        lines.append(
            f"    - {item['name']:14s} {item['mah']:6.2f} mAh ({item['pct']:5.1f}%) | {mins:5.1f} min"
        )
    return "\n".join(lines)


def collect_power_csv_paths(target: str) -> List[str]:
    if os.path.isfile(target):
        return [target]
    if os.path.isdir(target):
        return sorted(
            os.path.join(target, name)
            for name in os.listdir(target)
            if name.lower().endswith(".csv")
        )
    return []


def fetch_remote_file_list(host: str, pin: str, timeout_s: float = 15.0) -> dict:
    resp = requests.get(
        f"http://{host}/sdlogs/list",
        headers={"X-OTA-Pin": pin},
        timeout=timeout_s,
    )
    if resp.status_code != 200:
        raise ota_tool.OtaToolError(
            f"Falha ao listar logs (HTTP {resp.status_code}): {resp.text.strip()}"
        )
    data = resp.json()
    if not isinstance(data, dict) or not isinstance(data.get("files"), list):
        raise ota_tool.OtaToolError("Resposta JSON invalida de /sdlogs/list.")
    return data


def download_remote_file(
    host: str,
    pin: str,
    name: str,
    expected_size: int,
    out_dir: str,
    timeout_s: float = 30.0,
) -> str:
    if not is_safe_log_filename(name):
        raise ota_tool.OtaToolError(f"Nome de arquivo invalido: {name}")
    os.makedirs(out_dir, exist_ok=True)
    dest = os.path.join(out_dir, name)
    tmp = dest + ".part"
    written = 0
    with requests.get(
        f"http://{host}/sdlogs/file",
        params={"name": name},
        headers={"X-OTA-Pin": pin},
        stream=True,
        timeout=timeout_s,
    ) as resp:
        if resp.status_code != 200:
            raise ota_tool.OtaToolError(
                f"Falha ao baixar '{name}' (HTTP {resp.status_code})."
            )
        with open(tmp, "wb") as fh:
            for chunk in resp.iter_content(chunk_size=4096):
                if chunk:
                    fh.write(chunk)
                    written += len(chunk)
    if expected_size >= 0 and written != expected_size:
        try:
            os.remove(tmp)
        except OSError:
            pass
        raise ota_tool.OtaToolError(
            f"Tamanho divergente em '{name}': recebido {written} B, esperado {expected_size} B."
        )
    os.replace(tmp, dest)
    return dest


def clear_remote_logs(host: str, pin: str, timeout_s: float = 15.0) -> int:
    resp = requests.post(
        f"http://{host}/sdlogs/clear",
        headers={"X-OTA-Pin": pin},
        timeout=timeout_s,
    )
    if resp.status_code != 200:
        raise ota_tool.OtaToolError(
            f"Falha ao limpar logs no SD (HTTP {resp.status_code}): {resp.text.strip()}"
        )
    data = resp.json()
    return int(data.get("deleted", 0))


def stop_remote_sd_logs(host: str, pin: str, timeout_s: float = 5.0) -> bool:
    try:
        resp = requests.post(
            f"http://{host}/sdlogs/stop",
            headers={"X-OTA-Pin": pin},
            timeout=timeout_s,
        )
        return resp.status_code == 200
    except Exception:
        return False


def download_and_summarize(
    host: str,
    pin: str,
    out_dir: str,
    download_all: bool = False,
    clear_after: bool = False,
    stop_after: bool = False,
) -> tuple[List[str], Dict[str, int]]:
    listing = fetch_remote_file_list(host, pin)
    remote_files = listing["files"]
    dropped = int(listing.get("dropped_bytes", 0))
    print(
        f"[SD Logs] Remoto: {len(remote_files)} arquivo(s), "
        f"{int(listing.get('total_bytes', 0)) / 1024.0:.1f} KB"
        + (f" | Drops: {dropped} B" if dropped else "")
    )
    to_get = select_files_to_download(remote_files, out_dir, download_all=download_all)
    downloaded_paths: List[str] = []
    if not to_get:
        print("[SD Logs] Nenhum arquivo novo ou atualizado para baixar.")
    for item in to_get:
        name = item["name"]
        sz = int(item["size"])
        print(f"[SD Logs] Baixando {name} ({sz / 1024.0:.1f} KB)...")
        path = download_remote_file(host, pin, name, sz, out_dir)
        downloaded_paths.append(path)

    all_ok = len(downloaded_paths) == len(to_get)
    if clear_after and all_ok:
        deleted = clear_remote_logs(host, pin)
        print(f"[SD Logs] Logs remotos limpos ({deleted} arquivo(s) removido(s)).")

    if stop_after:
        stop_remote_sd_logs(host, pin)
        print("[SD Logs] Sessao Wi-Fi encerrada no ESP32.")

    summary = summarize_log_files(downloaded_paths)
    return downloaded_paths, summary


def build_arg_parser() -> argparse.ArgumentParser:
    p = argparse.ArgumentParser(
        description="Baixa logs salvos no cartao SD do ESP32 via SoftAP + PIN"
    )
    p.add_argument("--host", default=ota_tool.DEFAULT_HOST, help="IP do SoftAP (padrao: 192.168.4.1)")
    p.add_argument("--out-dir", default=DEFAULT_OUT_DIR, help="Pasta local de destino")
    p.add_argument("--all", dest="download_all", action="store_true", help="Baixar todos os arquivos")
    p.add_argument("--clear", action="store_true", help="Apagar logs no SD apos download verificado")
    p.add_argument("--stop-session", action="store_true", help="Encerrar SoftAP no ESP32 ao final")
    p.add_argument("--no-wifi-switch", action="store_true", help="Nao alternar Wi-Fi do Windows")
    p.add_argument("--reset-wifi", action="store_true", help="Ignorar/limpar cache local de senha Wi-Fi")
    p.add_argument("--analyze", default="", help="Analisa power_*.csv local (arquivo ou pasta) sem Wi-Fi")
    p.add_argument("--ssid", default="", help="SSID do SoftAP (ESP32-OTA-XXXX)")
    p.add_argument("--password", default="", help="Senha WPA2 fixa da placa")
    p.add_argument("--pin", default="", help="PIN de 6 digitos (tela ou app Android)")
    return p


def main(argv: Optional[List[str]] = None) -> int:
    args = build_arg_parser().parse_args(argv)
    if args.analyze:
        csv_paths = collect_power_csv_paths(args.analyze)
        report = summarize_power_csv_files(csv_paths)
        if report is None:
            print(f"[ERRO] Nenhum power_*.csv valido encontrado em: {args.analyze}", file=sys.stderr)
            return 1
        print(format_power_report(report))
        return 0

    use_wifi_switch = not args.no_wifi_switch
    ssid = args.ssid.strip()
    password = args.password.strip()
    pin = args.pin.strip()

    used_cache = False
    if use_wifi_switch:
        ssid, password, used_cache = ota_tool.resolve_cached_wifi_creds(
            ssid, password, reset_wifi=bool(args.reset_wifi)
        )
        if used_cache:
            print(f"[Wi-Fi] Usando credenciais em cache: {ssid} (use -ResetWifi para trocar)")
    if use_wifi_switch and not ssid:
        ssid = input("SSID do SoftAP (exibido na tela, ex. ESP32-OTA-XXXX): ").strip()
    if use_wifi_switch and not password:
        password = input("Senha WPA2 (exibida na tela): ").strip()
    if not pin:
        pin = input("PIN de 6 digitos (tela ou app Android): ").strip()
    try:
        pin = ota_tool.validate_pin(pin)
    except ota_tool.OtaToolError as exc:
        print(f"[ERRO] {exc}", file=sys.stderr)
        return 1

    wifi_mgr = ota_tool.WindowsWifiManager(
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
            except ota_tool.OtaToolError:
                if used_cache:
                    print(f"[Wi-Fi] Falha com senha em cache para {ssid}; limpando cache.")
                    ota_tool.clear_wifi_cache(ssid)
                    password = input("Nova senha WPA2 (exibida na tela): ").strip()
                    wifi_mgr.password = password
                    wifi_mgr.connect(timeout_s=20.0)
                else:
                    raise
            ota_tool.save_wifi_cache_entry(ssid, password)

        ota_tool.wait_for_host(args.host, timeout_s=15.0)
        paths, summary = download_and_summarize(
            host=args.host,
            pin=pin,
            out_dir=args.out_dir,
            download_all=bool(args.download_all),
            clear_after=bool(args.clear),
            stop_after=bool(args.stop_session),
        )
        if paths:
            print("\n=== Resumo Diagnostico ===")
            for k, v in summary.items():
                print(f"  {k}: {v}")
            power_report = summarize_power_csv_files(paths)
            if power_report is not None:
                print("")
                print(format_power_report(power_report))
            print(f"Salvos em: {os.path.abspath(args.out_dir)}")
    except ota_tool.OtaToolError as exc:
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
