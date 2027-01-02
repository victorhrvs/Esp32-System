#include "ota_service.h"
#include "ota_github.h"
#include "wifi_service.h"
#include "system_hal.h"
#include "system_config_storage.h"
#include "storage_service.h"
#include "sd_log_service.h"
#include "phone_sync.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"

#if defined(PC_SIMULATOR)
#include "lvgl.h"
#endif

static const char *TAG = "ota_service";

static const char s_wpa2_charset[33] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";

static ota_service_ops_t s_custom_ops = {0};
static bool s_has_custom_ops = false;

static ota_state_t s_state = OTA_STATE_IDLE;
static ota_session_creds_t s_creds = {0};
static uint32_t s_bytes_written = 0;
static uint32_t s_total_bytes = 0;
static int s_pin_failures = 0;
static uint32_t s_last_activity_ms = 0;
static uint32_t s_reboot_due_ms = 0;
static bool s_reboot_pending = false;
static bool s_stop_log_pending = false;
static bool s_stop_sd_log_pending = false;
static bool s_lock_release_pending = false;
static bool s_wifi_acquired_by_ota = false;
static bool s_phone_sync_acquired_by_ota = false;
static bool s_http_running = false;
static bool s_log_active = false;
static bool s_sd_log_active = false;
static bool s_log_client_seen = false;
static bool s_keep_log_after_reboot = false;
static bool s_upload_header_validated = false;
static bool s_upload_ota_begun = false;
static size_t s_upload_max_part = 0;
static uint8_t s_hdr_buf[OTA_IMG_HEADER_MIN_LEN];
static size_t s_hdr_filled = 0;
static char s_message[64] = {0};
static char s_new_version[32] = {0};

static ota_log_ring_t s_log_ring = {0};
static bool s_has_pending_boot_log = false;
static ota_session_creds_t s_pending_boot_creds = {0};

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"

#define OTA_NVS_NAMESPACE "ota_log"
#define OTA_NVS_KEY_BLOB  "oneshot"

static httpd_handle_t s_httpd = NULL;
static esp_ota_handle_t s_ota_handle = 0;
static const esp_partition_t *s_ota_part = NULL;
static portMUX_TYPE s_ring_mux = portMUX_INITIALIZER_UNLOCKED;
static bool s_log_sink_installed = false;

static uint32_t default_rng(void)
{
    return esp_random();
}

static uint32_t default_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static void lock_ring(void)
{
    portENTER_CRITICAL(&s_ring_mux);
}

static void unlock_ring(void)
{
    portEXIT_CRITICAL(&s_ring_mux);
}

static void ota_log_sink_cb(const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0U) {
        return;
    }
    lock_ring();
    if (s_log_ring.buf != NULL && s_log_ring.capacity > 0U) {
        ota_log_ring_write(&s_log_ring, data, len);
    }
    unlock_ring();
}

static void install_log_hook(void)
{
    if (s_log_ring.buf == NULL) {
        (void)ota_log_ring_init(&s_log_ring, OTA_LOG_RING_DEFAULT_SIZE);
    }
    if (!s_log_sink_installed) {
        sd_log_service_set_mirror_sink(ota_log_sink_cb);
        s_log_sink_installed = true;
    }
}

static void uninstall_log_hook(void)
{
    if (s_log_sink_installed) {
        sd_log_service_set_mirror_sink(NULL);
        s_log_sink_installed = false;
    }
    lock_ring();
    ota_log_ring_deinit(&s_log_ring);
    unlock_ring();
}

static bool save_oneshot_nvs(const ota_session_creds_t *creds)
{
    if (creds == NULL) {
        return false;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(OTA_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_open write failed: %s", esp_err_to_name(err));
        return false;
    }
    err = nvs_set_blob(h, OTA_NVS_KEY_BLOB, creds, sizeof(*creds));
    if (err == ESP_OK) {
        err = nvs_commit(h);
    }
    nvs_close(h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs save oneshot failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

static bool load_and_erase_oneshot_nvs(ota_session_creds_t *out)
{
    if (out == NULL) {
        return false;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(OTA_NVS_NAMESPACE, NVS_READWRITE, &h);
    if (err != ESP_OK) {
        return false;
    }
    size_t sz = sizeof(*out);
    err = nvs_get_blob(h, OTA_NVS_KEY_BLOB, out, &sz);
    bool valid = (err == ESP_OK && sz == sizeof(*out) &&
                  out->ssid[0] != '\0' && out->password[0] != '\0' && out->pin[0] != '\0');
    (void)nvs_erase_all(h);
    (void)nvs_commit(h);
    nvs_close(h);
    if (!valid) {
        memset(out, 0, sizeof(*out));
        return false;
    }
    out->ssid[sizeof(out->ssid) - 1U] = '\0';
    out->password[sizeof(out->password) - 1U] = '\0';
    out->pin[sizeof(out->pin) - 1U] = '\0';
    out->ip[sizeof(out->ip) - 1U] = '\0';
    return true;
}

static bool default_ota_begin(size_t size)
{
    s_ota_part = esp_ota_get_next_update_partition(NULL);
    if (s_ota_part == NULL) {
        ESP_LOGE(TAG, "No OTA update partition available");
        return false;
    }
    esp_err_t err = esp_ota_begin(s_ota_part, size > 0 ? size : OTA_WITH_SEQUENTIAL_WRITES, &s_ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        s_ota_part = NULL;
        return false;
    }
    return true;
}

static bool default_ota_write(const uint8_t *data, size_t len)
{
    if (s_ota_part == NULL) {
        return false;
    }
    esp_err_t err = esp_ota_write(s_ota_handle, data, len);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_write failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

static bool default_ota_end(void)
{
    if (s_ota_part == NULL) {
        return false;
    }
    esp_err_t err = esp_ota_end(s_ota_handle);
    s_ota_handle = 0;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        s_ota_part = NULL;
        return false;
    }
    return true;
}

static void default_ota_abort(void)
{
    if (s_ota_part != NULL) {
        (void)esp_ota_abort(s_ota_handle);
        s_ota_handle = 0;
        s_ota_part = NULL;
    }
}

static bool default_ota_set_boot(void)
{
    if (s_ota_part == NULL) {
        return false;
    }
    esp_err_t err = esp_ota_set_boot_partition(s_ota_part);
    s_ota_part = NULL;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition failed: %s", esp_err_to_name(err));
        return false;
    }
    return true;
}

static void default_restart(void)
{
    sd_log_service_flush_now(500);
    ESP_LOGI(TAG, "Restarting into updated firmware...");
    esp_restart();
}

static const char s_ota_html[] =
    "<!DOCTYPE html><html lang=\"pt-BR\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>ESP32-S3 OTA</title>"
    "<style>"
    "body{margin:0;padding:24px;background:#121218;color:#f0f0f0;font-family:system-ui,sans-serif;}"
    ".card{max-width:420px;margin:0 auto;background:#1e202c;border:1px solid #3c3c50;border-radius:10px;padding:20px;}"
    "h1{font-size:18px;margin:0 0 14px;color:#fff;}"
    "label{display:block;font-size:13px;color:#b4bedc;margin:12px 0 4px;}"
    "input[type=text],input[type=file]{width:100%;box-sizing:border-box;padding:10px;border-radius:6px;"
    "border:1px solid #3c3c50;background:#16161e;color:#f0f0f0;font-size:15px;}"
    ".chk{display:flex;align-items:center;gap:8px;margin-top:12px;font-size:13px;color:#b4bedc;}"
    "button{width:100%;margin-top:16px;padding:12px;border:0;border-radius:6px;background:#0056a5;"
    "color:#fff;font-size:15px;font-weight:600;cursor:pointer;}"
    "button:disabled{opacity:.5;cursor:not-allowed;}"
    ".bar{height:12px;background:#16161e;border-radius:6px;overflow:hidden;margin-top:14px;border:1px solid #2d2f3c;}"
    ".fill{height:100%;width:0%;background:#00a859;transition:width .15s;}"
    "#msg{margin-top:10px;font-size:13px;color:#b4bedc;min-height:20px;}"
    "</style></head><body><div class=\"card\">"
    "<h1>ESP32-S3 Atualizacao OTA</h1>"
    "<label for=\"pin\">PIN de 6 digitos (exibido na tela)</label>"
    "<input id=\"pin\" type=\"text\" maxlength=\"6\" inputmode=\"numeric\" placeholder=\"000000\">"
    "<label for=\"file\">Firmware (.bin)</label>"
    "<input id=\"file\" type=\"file\" accept=\".bin\">"
    "<div class=\"chk\"><input id=\"log\" type=\"checkbox\"><label for=\"log\" style=\"margin:0\">Manter Logs Wi-Fi apos reiniciar</label></div>"
    "<button id=\"btn\">Enviar Firmware</button>"
    "<div class=\"bar\"><div id=\"fill\" class=\"fill\"></div></div>"
    "<div id=\"msg\">Pronto para envio.</div>"
    "</div><script>"
    "const btn=document.getElementById('btn'),fill=document.getElementById('fill'),msg=document.getElementById('msg');"
    "btn.onclick=function(){"
    "const pin=document.getElementById('pin').value.trim();"
    "const f=document.getElementById('file').files[0];"
    "if(!/^[0-9]{6}$/.test(pin)){msg.textContent='Informe o PIN de 6 digitos.';return;}"
    "if(!f){msg.textContent='Selecione um arquivo .bin.';return;}"
    "btn.disabled=true;fill.style.width='0%';msg.textContent='Enviando...';"
    "const x=new XMLHttpRequest();"
    "x.open('POST','/ota',true);"
    "x.setRequestHeader('X-OTA-Pin',pin);"
    "if(document.getElementById('log').checked)x.setRequestHeader('X-OTA-Keep-Log','1');"
    "x.upload.onprogress=function(e){if(e.lengthComputable){const p=Math.round(e.loaded*100/e.total);fill.style.width=p+'%';msg.textContent='Gravando '+p+'%...';}};"
    "x.onload=function(){btn.disabled=false;if(x.status===200){fill.style.width='100%';msg.textContent='Concluido! Reiniciando...';}else{msg.textContent='Erro ('+x.status+'): '+x.responseText;}};"
    "x.onerror=function(){btn.disabled=false;msg.textContent='Falha de rede durante o envio.';};"
    "x.send(f);"
    "};</script></body></html>";

static const char s_sdlogs_html[] =
    "<!DOCTYPE html><html lang=\"pt-BR\"><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>ESP32 Logs SD</title>"
    "<style>"
    "body{margin:0;padding:18px;background:#121218;color:#f0f0f0;font-family:system-ui,sans-serif;}"
    ".card{max-width:560px;margin:0 auto;background:#1e202c;border:1px solid #3c3c50;border-radius:10px;padding:18px;}"
    "h1{font-size:18px;margin:0 0 12px;}"
    "label{display:block;font-size:13px;color:#b4bedc;margin-bottom:4px;}"
    "input{width:100%;box-sizing:border-box;padding:10px;border-radius:6px;border:1px solid #3c3c50;background:#16161e;color:#f0f0f0;font-size:15px;}"
    ".row{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px;}"
    "button{flex:1;min-width:110px;padding:10px;border:0;border-radius:6px;background:#0056a5;color:#fff;font-size:14px;font-weight:600;cursor:pointer;}"
    "button.danger{background:#a52222;}button.ok{background:#00874a;}button:disabled{opacity:.5;}"
    "table{width:100%;border-collapse:collapse;margin-top:14px;font-size:13px;}"
    "td,th{padding:7px 4px;border-bottom:1px solid #2d2f3c;text-align:left;}"
    "td.sz{text-align:right;color:#b4bedc;white-space:nowrap;}"
    "#msg{margin-top:10px;font-size:13px;color:#b4bedc;min-height:18px;}"
    "</style></head><body><div class=\"card\">"
    "<h1>ESP32 Logs no Cartao SD</h1>"
    "<label for=\"pin\">PIN de 6 digitos (tela ou app Android)</label>"
    "<input id=\"pin\" type=\"text\" maxlength=\"6\" inputmode=\"numeric\" placeholder=\"000000\">"
    "<div class=\"row\">"
    "<button id=\"btnLoad\">Carregar lista</button>"
    "<button id=\"btnAll\" class=\"ok\">Baixar todos</button>"
    "<button id=\"btnClr\" class=\"danger\">Limpar logs</button>"
    "</div>"
    "<div id=\"msg\">Informe o PIN e clique em Carregar lista.</div>"
    "<table id=\"tbl\"><thead><tr><th>Arquivo</th><th style=\"text-align:right\">Tam</th><th></th></tr></thead><tbody></tbody></table>"
    "</div><script>"
    "const pinEl=document.getElementById('pin'),msg=document.getElementById('msg'),tb=document.querySelector('#tbl tbody');"
    "pinEl.value=sessionStorage.getItem('sd_pin')||'';"
    "let lastFiles=[];"
    "function getPin(){const p=pinEl.value.trim();if(!/^[0-9]{6}$/.test(p)){msg.textContent='Informe o PIN de 6 digitos.';return null;}sessionStorage.setItem('sd_pin',p);return p;}"
    "async function dl(name){const p=getPin();if(!p)return;msg.textContent='Baixando '+name+'...';"
    "const r=await fetch('/sdlogs/file?name='+encodeURIComponent(name),{headers:{'X-OTA-Pin':p}});"
    "if(!r.ok){msg.textContent='Erro ('+r.status+') ao baixar '+name;return;}"
    "const b=await r.blob();const u=URL.createObjectURL(b);const a=document.createElement('a');a.href=u;a.download=name;a.click();URL.revokeObjectURL(u);msg.textContent='Baixado: '+name;}"
    "async function load(){const p=getPin();if(!p)return;msg.textContent='Consultando SD...';"
    "const r=await fetch('/sdlogs/list',{headers:{'X-OTA-Pin':p}});"
    "if(!r.ok){msg.textContent='Erro ('+r.status+'): verifique o PIN.';return;}"
    "const j=await r.json();lastFiles=j.files||[];tb.innerHTML='';"
    "lastFiles.forEach(f=>{const tr=document.createElement('tr');"
    "tr.innerHTML='<td>'+f.name+'</td><td class=\"sz\">'+(f.size/1024).toFixed(1)+' KB</td><td style=\"text-align:right\"><button style=\"padding:5px 9px;font-size:12px;min-width:auto\">Baixar</button></td>';"
    "tr.querySelector('button').onclick=()=>dl(f.name);tb.appendChild(tr);});"
    "msg.textContent=lastFiles.length+' arquivo(s), '+((j.total_bytes||0)/1024).toFixed(1)+' KB'+(j.dropped_bytes?(' | Drops: '+j.dropped_bytes+' B'):'');}"
    "document.getElementById('btnLoad').onclick=load;"
    "document.getElementById('btnAll').onclick=async()=>{if(!lastFiles.length)await load();for(const f of lastFiles){await dl(f.name);}};"
    "document.getElementById('btnClr').onclick=async()=>{const p=getPin();if(!p||!confirm('Apagar todos os logs do SD?'))return;"
    "const r=await fetch('/sdlogs/clear',{method:'POST',headers:{'X-OTA-Pin':p}});"
    "if(!r.ok){msg.textContent='Erro ('+r.status+') ao limpar.';return;}const j=await r.json();msg.textContent='Removidos: '+(j.deleted||0);load();};"
    "</script></body></html>";

static void set_http_status_code(httpd_req_t *req, int code)
{
    switch (code) {
        case 200: httpd_resp_set_status(req, "200 OK"); break;
        case 400: httpd_resp_set_status(req, "400 Bad Request"); break;
        case 401: httpd_resp_set_status(req, "401 Unauthorized"); break;
        case 409: httpd_resp_set_status(req, "409 Conflict"); break;
        case 413: httpd_resp_set_status(req, "413 Content Too Large"); break;
        case 423: httpd_resp_set_status(req, "423 Locked"); break;
        default:  httpd_resp_set_status(req, "500 Internal Server Error"); break;
    }
}

static const char *state_to_str(ota_state_t st)
{
    switch (st) {
        case OTA_STATE_READY:      return "ready";
        case OTA_STATE_UPLOADING:  return "uploading";
        case OTA_STATE_SUCCESS:    return "success";
        case OTA_STATE_ERROR:      return "error";
        case OTA_STATE_LOCKED:     return "locked";
        case OTA_STATE_EXPIRED:        return "expired";
        case OTA_STATE_LOG_ACTIVE:     return "log_active";
        case OTA_STATE_SD_LOGS_ACTIVE: return "sd_logs_active";
        default:                       return "idle";
    }
}

static size_t get_max_ota_part_size(void)
{
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    return (part != NULL) ? part->size : (4U * 1024U * 1024U);
}

static esp_err_t http_get_index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, s_ota_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t http_get_status_handler(httpd_req_t *req)
{
    ota_status_t st;
    ota_service_get_status(&st);
    int left = OTA_MAX_PIN_ATTEMPTS - st.pin_failures;
    if (left < 0) {
        left = 0;
    }
    char json[256];
    snprintf(json, sizeof(json),
             "{\"state\":\"%s\",\"progress\":%u,\"bytes_written\":%u,\"total_bytes\":%u,"
             "\"pin_attempts_left\":%d,\"remaining_ms\":%u,\"message\":\"%s\"}",
             state_to_str(st.state),
             (unsigned)st.progress_pct,
             (unsigned)st.bytes_written,
             (unsigned)st.total_bytes,
             left,
             (unsigned)st.remaining_ms,
             st.message);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, json, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t http_post_ota_handler(httpd_req_t *req)
{
    char pin_hdr[16] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Pin", pin_hdr, sizeof(pin_hdr)) != ESP_OK) {
        pin_hdr[0] = '\0';
    }

    char keep_hdr[8] = {0};
    bool keep_log = false;
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Keep-Log", keep_hdr, sizeof(keep_hdr)) == ESP_OK) {
        keep_log = (keep_hdr[0] == '1');
    }

    size_t max_part = get_max_ota_part_size();
    int code = ota_service_handle_upload_begin(pin_hdr, req->content_len, max_part, keep_log);
    if (code != 200) {
        set_http_status_code(req, code);
        httpd_resp_set_type(req, "text/plain");
        return httpd_resp_sendstr(req, s_message[0] != '\0' ? s_message : "Upload rejected");
    }

    uint8_t *buf = malloc(4096);
    if (buf == NULL) {
        ota_service_handle_upload_abort("Sem memoria para buffer HTTP");
        set_http_status_code(req, 500);
        return httpd_resp_sendstr(req, "Out of memory");
    }

    size_t remaining = req->content_len;
    while (remaining > 0) {
        size_t to_read = remaining > 4096 ? 4096 : remaining;
        int received = httpd_req_recv(req, (char *)buf, to_read);
        if (received <= 0) {
            if (received == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            free(buf);
            ota_service_handle_upload_abort("Conexao interrompida");
            set_http_status_code(req, 500);
            return httpd_resp_sendstr(req, "Receive error");
        }
        code = ota_service_handle_upload_chunk(buf, (size_t)received);
        if (code != 200) {
            free(buf);
            set_http_status_code(req, code);
            httpd_resp_set_type(req, "text/plain");
            return httpd_resp_sendstr(req, s_message[0] != '\0' ? s_message : "Invalid chunk");
        }
        remaining -= (size_t)received;
    }

    free(buf);
    code = ota_service_handle_upload_finish();
    set_http_status_code(req, code);
    httpd_resp_set_type(req, "application/json");
    if (code == 200) {
        return httpd_resp_sendstr(req, "{\"ok\":true,\"message\":\"Rebooting\"}");
    }
    return httpd_resp_sendstr(req, "{\"ok\":false,\"message\":\"Finalize failed\"}");
}

static esp_err_t http_get_logs_handler(httpd_req_t *req)
{
    char pin_hdr[16] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Pin", pin_hdr, sizeof(pin_hdr)) != ESP_OK) {
        pin_hdr[0] = '\0';
    }
    int auth = ota_service_verify_pin_attempt(pin_hdr);
    if (auth != 200) {
        set_http_status_code(req, auth);
        return httpd_resp_sendstr(req, "Unauthorized");
    }

    s_log_client_seen = true;
    s_last_activity_ms = default_now_ms();

    uint64_t cursor = 0;
    char query[64] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        char val[32] = {0};
        if (httpd_query_key_value(query, "since", val, sizeof(val)) == ESP_OK) {
            cursor = (uint64_t)strtoull(val, NULL, 10);
        }
    }

    /* Long-poll curto de ate 300ms para entrega responsiva sem travar sockets */
    uint8_t out[2048];
    size_t got = 0;
    for (int i = 0; i < 6 && s_log_active && !s_stop_log_pending; i++) {
        lock_ring();
        got = ota_log_ring_read(&s_log_ring, &cursor, out, sizeof(out));
        unlock_ring();
        if (got > 0) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    char seq_hdr[32];
    snprintf(seq_hdr, sizeof(seq_hdr), "%llu", (unsigned long long)cursor);
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Log-Seq", seq_hdr);
    httpd_resp_set_hdr(req, "X-Log-Active", (s_log_active && !s_stop_log_pending) ? "1" : "0");
    return httpd_resp_send(req, (const char *)out, (ssize_t)got);
}

static esp_err_t http_post_logs_stop_handler(httpd_req_t *req)
{
    char pin_hdr[16] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Pin", pin_hdr, sizeof(pin_hdr)) != ESP_OK) {
        pin_hdr[0] = '\0';
    }
    int auth = ota_service_verify_pin_attempt(pin_hdr);
    if (auth != 200) {
        set_http_status_code(req, auth);
        return httpd_resp_sendstr(req, "Unauthorized");
    }

    s_stop_log_pending = true;
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true,\"message\":\"Stopping Wi-Fi logs\"}");
}

static esp_err_t http_get_sdlogs_index_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, s_sdlogs_html, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t http_get_sdlogs_list_handler(httpd_req_t *req)
{
    char pin_hdr[16] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Pin", pin_hdr, sizeof(pin_hdr)) != ESP_OK) {
        pin_hdr[0] = '\0';
    }
    int auth = ota_service_verify_pin_attempt(pin_hdr);
    if (auth != 200) {
        set_http_status_code(req, auth);
        return httpd_resp_sendstr(req, "Unauthorized");
    }

    s_log_client_seen = true;
    s_last_activity_ms = default_now_ms();
    sd_log_service_flush_now(500);

    sd_log_file_info_t *files = (sd_log_file_info_t *)calloc(48, sizeof(sd_log_file_info_t));
    if (files == NULL) {
        set_http_status_code(req, 500);
        return httpd_resp_sendstr(req, "Out of memory");
    }
    uint64_t total_bytes = 0ULL;
    int count = sd_log_service_list_files(files, 48, &total_bytes);
    if (count > 48) {
        count = 48;
    }
    sd_log_status_t st;
    sd_log_service_get_status(&st);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    (void)httpd_resp_sendstr_chunk(req, "{\"files\":[");
    char item[160];
    for (int i = 0; i < count; i++) {
        snprintf(item, sizeof(item), "%s{\"name\":\"%.63s\",\"size\":%u}",
                 (i > 0) ? "," : "", files[i].name, (unsigned)files[i].size_bytes);
        (void)httpd_resp_sendstr_chunk(req, item);
    }
    free(files);
    snprintf(item, sizeof(item),
             "],\"total_bytes\":%llu,\"active_file\":\"%.63s\",\"dropped_bytes\":%u}",
             (unsigned long long)total_bytes, st.active_file, (unsigned)st.dropped_bytes);
    (void)httpd_resp_sendstr_chunk(req, item);
    return httpd_resp_sendstr_chunk(req, NULL);
}

static esp_err_t http_get_sdlogs_file_handler(httpd_req_t *req)
{
    char pin_hdr[16] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Pin", pin_hdr, sizeof(pin_hdr)) != ESP_OK) {
        pin_hdr[0] = '\0';
    }
    int auth = ota_service_verify_pin_attempt(pin_hdr);
    if (auth != 200) {
        set_http_status_code(req, auth);
        return httpd_resp_sendstr(req, "Unauthorized");
    }

    char query[128] = {0};
    char fname[SD_LOG_FILENAME_MAX] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK ||
        httpd_query_key_value(query, "name", fname, sizeof(fname)) != ESP_OK ||
        !sd_log_is_safe_filename(fname)) {
        set_http_status_code(req, 400);
        return httpd_resp_sendstr(req, "Invalid filename");
    }

    s_log_client_seen = true;
    s_last_activity_ms = default_now_ms();
    sd_log_service_set_download_busy(true);
    sd_log_service_flush_now(500);

    char full_path[192];
    if (!sd_log_service_build_file_path(fname, full_path, sizeof(full_path))) {
        sd_log_service_set_download_busy(false);
        set_http_status_code(req, 400);
        return httpd_resp_sendstr(req, "Invalid path");
    }

    FILE *fp = NULL;
    if (storage_service_sdcard_lock(1500)) {
        fp = fopen(full_path, "rb");
        storage_service_sdcard_unlock();
    }
    if (fp == NULL) {
        sd_log_service_set_download_busy(false);
        httpd_resp_set_status(req, "404 Not Found");
        return httpd_resp_sendstr(req, "File not found");
    }

    size_t flen = strlen(fname);
    bool is_csv = (flen > 4U && strcmp(fname + (flen - 4U), ".csv") == 0);
    char disp_hdr[128];
    snprintf(disp_hdr, sizeof(disp_hdr), "attachment; filename=\"%s\"", fname);
    httpd_resp_set_type(req, is_csv ? "text/csv; charset=utf-8" : "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Content-Disposition", disp_hdr);

    char *chunk = (char *)malloc(2048);
    if (chunk == NULL) {
        if (storage_service_sdcard_lock(1000)) {
            (void)fclose(fp);
            storage_service_sdcard_unlock();
        }
        sd_log_service_set_download_busy(false);
        set_http_status_code(req, 500);
        return httpd_resp_sendstr(req, "Out of memory");
    }

    esp_err_t send_err = ESP_OK;
    while (send_err == ESP_OK) {
        size_t n = 0U;
        if (storage_service_sdcard_lock(1000)) {
            n = fread(chunk, 1U, 2048U, fp);
            storage_service_sdcard_unlock();
        } else {
            send_err = ESP_FAIL;
            break;
        }
        if (n == 0U) {
            break;
        }
        send_err = httpd_resp_send_chunk(req, chunk, (ssize_t)n);
        s_last_activity_ms = default_now_ms();
    }

    free(chunk);
    if (storage_service_sdcard_lock(1000)) {
        (void)fclose(fp);
        storage_service_sdcard_unlock();
    }
    sd_log_service_set_download_busy(false);
    if (send_err != ESP_OK) {
        return send_err;
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t http_post_sdlogs_clear_handler(httpd_req_t *req)
{
    char pin_hdr[16] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Pin", pin_hdr, sizeof(pin_hdr)) != ESP_OK) {
        pin_hdr[0] = '\0';
    }
    int auth = ota_service_verify_pin_attempt(pin_hdr);
    if (auth != 200) {
        set_http_status_code(req, auth);
        return httpd_resp_sendstr(req, "Unauthorized");
    }
    s_last_activity_ms = default_now_ms();
    int deleted = sd_log_service_clear_all();
    httpd_resp_set_type(req, "application/json");
    if (deleted < 0) {
        set_http_status_code(req, 409);
        return httpd_resp_sendstr(req, "{\"ok\":false,\"message\":\"Download in progress\"}");
    }
    char json[64];
    snprintf(json, sizeof(json), "{\"ok\":true,\"deleted\":%d}", deleted);
    return httpd_resp_sendstr(req, json);
}

static esp_err_t http_post_sdlogs_stop_handler(httpd_req_t *req)
{
    char pin_hdr[16] = {0};
    if (httpd_req_get_hdr_value_str(req, "X-OTA-Pin", pin_hdr, sizeof(pin_hdr)) != ESP_OK) {
        pin_hdr[0] = '\0';
    }
    int auth = ota_service_verify_pin_attempt(pin_hdr);
    if (auth != 200) {
        set_http_status_code(req, auth);
        return httpd_resp_sendstr(req, "Unauthorized");
    }
    s_stop_sd_log_pending = true;
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true,\"message\":\"Stopping SD logs Wi-Fi\"}");
}

static esp_err_t http_get_favicon_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

static esp_err_t http_get_logs_redirect_handler(httpd_req_t *req)
{
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "/sdlogs");
    return httpd_resp_send(req, NULL, 0);
}

static bool s_http_want_sd_logs = false;

static bool default_start_http(bool ota_enabled, bool log_enabled)
{
    if (s_httpd != NULL) {
        (void)httpd_stop(s_httpd);
        s_httpd = NULL;
    }

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size = 8192;
    cfg.recv_wait_timeout = 15;
    cfg.send_wait_timeout = 10;
    cfg.max_open_sockets = 4;
    cfg.max_uri_handlers = 14;
    cfg.lru_purge_enable = true;

    esp_err_t err = httpd_start(&s_httpd, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "httpd_start failed: %s", esp_err_to_name(err));
        s_httpd = NULL;
        return false;
    }

    static const httpd_uri_t uri_status = {
        .uri = "/status",
        .method = HTTP_GET,
        .handler = http_get_status_handler,
    };
    static const httpd_uri_t uri_favicon = {
        .uri = "/favicon.ico",
        .method = HTTP_GET,
        .handler = http_get_favicon_handler,
    };
    (void)httpd_register_uri_handler(s_httpd, &uri_status);
    (void)httpd_register_uri_handler(s_httpd, &uri_favicon);

    if (ota_enabled) {
        static const httpd_uri_t uri_index = {
            .uri = "/",
            .method = HTTP_GET,
            .handler = http_get_index_handler,
        };
        static const httpd_uri_t uri_ota = {
            .uri = "/ota",
            .method = HTTP_POST,
            .handler = http_post_ota_handler,
        };
        (void)httpd_register_uri_handler(s_httpd, &uri_index);
        (void)httpd_register_uri_handler(s_httpd, &uri_ota);
    }

    if (log_enabled) {
        static const httpd_uri_t uri_logs = {
            .uri = "/logs",
            .method = HTTP_GET,
            .handler = http_get_logs_handler,
        };
        static const httpd_uri_t uri_logs_stop = {
            .uri = "/logs/stop",
            .method = HTTP_POST,
            .handler = http_post_logs_stop_handler,
        };
        (void)httpd_register_uri_handler(s_httpd, &uri_logs);
        (void)httpd_register_uri_handler(s_httpd, &uri_logs_stop);
    }

    if (s_http_want_sd_logs) {
        if (!ota_enabled) {
            static const httpd_uri_t uri_sd_root = {
                .uri = "/",
                .method = HTTP_GET,
                .handler = http_get_sdlogs_index_handler,
            };
            (void)httpd_register_uri_handler(s_httpd, &uri_sd_root);
        }
        if (!log_enabled) {
            static const httpd_uri_t uri_logs_redir = {
                .uri = "/logs",
                .method = HTTP_GET,
                .handler = http_get_logs_redirect_handler,
            };
            (void)httpd_register_uri_handler(s_httpd, &uri_logs_redir);
        }
        static const httpd_uri_t uri_sd_page = {
            .uri = "/sdlogs",
            .method = HTTP_GET,
            .handler = http_get_sdlogs_index_handler,
        };
        static const httpd_uri_t uri_sd_list = {
            .uri = "/sdlogs/list",
            .method = HTTP_GET,
            .handler = http_get_sdlogs_list_handler,
        };
        static const httpd_uri_t uri_sd_file = {
            .uri = "/sdlogs/file",
            .method = HTTP_GET,
            .handler = http_get_sdlogs_file_handler,
        };
        static const httpd_uri_t uri_sd_clear = {
            .uri = "/sdlogs/clear",
            .method = HTTP_POST,
            .handler = http_post_sdlogs_clear_handler,
        };
        static const httpd_uri_t uri_sd_stop = {
            .uri = "/sdlogs/stop",
            .method = HTTP_POST,
            .handler = http_post_sdlogs_stop_handler,
        };
        (void)httpd_register_uri_handler(s_httpd, &uri_sd_page);
        (void)httpd_register_uri_handler(s_httpd, &uri_sd_list);
        (void)httpd_register_uri_handler(s_httpd, &uri_sd_file);
        (void)httpd_register_uri_handler(s_httpd, &uri_sd_clear);
        (void)httpd_register_uri_handler(s_httpd, &uri_sd_stop);
    }

    ESP_LOGI(TAG, "HTTP server started (ota=%d log=%d sd_logs=%d)",
             (int)ota_enabled, (int)log_enabled, (int)s_http_want_sd_logs);
    return true;
}

static void default_stop_http(void)
{
    if (s_httpd != NULL) {
        (void)httpd_stop(s_httpd);
        s_httpd = NULL;
        ESP_LOGI(TAG, "HTTP server stopped");
    }
}

#else
/* Stubs portáveis para PC_SIMULATOR e HOST_TESTING */
static uint32_t s_fallback_rng_state = 0x13579BDFU;
static bool s_mock_oneshot_present = false;
static ota_session_creds_t s_mock_oneshot_creds = {0};

static uint32_t default_rng(void)
{
    s_fallback_rng_state = s_fallback_rng_state * 1664525U + 1013904223U;
    return s_fallback_rng_state;
}

static uint32_t default_now_ms(void)
{
#if defined(PC_SIMULATOR)
    return (uint32_t)lv_tick_get();
#else
    return 0U;
#endif
}

static void install_log_hook(void)
{
    if (s_log_ring.buf == NULL) {
        (void)ota_log_ring_init(&s_log_ring, OTA_LOG_RING_DEFAULT_SIZE);
    }
}

static void uninstall_log_hook(void)
{
    ota_log_ring_deinit(&s_log_ring);
}

static bool save_oneshot_nvs(const ota_session_creds_t *creds)
{
    if (creds == NULL) {
        return false;
    }
    s_mock_oneshot_creds = *creds;
    s_mock_oneshot_present = true;
    return true;
}

static bool load_and_erase_oneshot_nvs(ota_session_creds_t *out)
{
    if (out == NULL || !s_mock_oneshot_present) {
        return false;
    }
    *out = s_mock_oneshot_creds;
    memset(&s_mock_oneshot_creds, 0, sizeof(s_mock_oneshot_creds));
    s_mock_oneshot_present = false;
    return true;
}

static bool s_http_want_sd_logs = false;

static bool default_start_http(bool ota_enabled, bool log_enabled)
{
    (void)ota_enabled;
    (void)log_enabled;
    (void)s_http_want_sd_logs;
    return true;
}

static void default_stop_http(void) {}
static void default_restart(void) {}
static bool default_ota_begin(size_t size) { (void)size; return true; }
static bool default_ota_write(const uint8_t *data, size_t len) { (void)data; (void)len; return true; }
static bool default_ota_end(void) { return true; }
static void default_ota_abort(void) {}
static bool default_ota_set_boot(void) { return true; }
#endif

static uint32_t op_rng(void)
{
    return (s_has_custom_ops && s_custom_ops.rng != NULL) ? s_custom_ops.rng() : default_rng();
}

static uint32_t op_now_ms(void)
{
    return (s_has_custom_ops && s_custom_ops.now_ms != NULL) ? s_custom_ops.now_ms() : default_now_ms();
}

static bool op_start_http(bool ota_enabled, bool log_enabled, bool sd_logs_enabled)
{
    s_http_want_sd_logs = sd_logs_enabled;
    return (s_has_custom_ops && s_custom_ops.start_http != NULL)
               ? s_custom_ops.start_http(ota_enabled, log_enabled)
               : default_start_http(ota_enabled, log_enabled);
}

static void op_stop_http(void)
{
    if (s_has_custom_ops && s_custom_ops.stop_http != NULL) {
        s_custom_ops.stop_http();
    } else {
        default_stop_http();
    }
}

static void op_restart(void)
{
    if (s_has_custom_ops && s_custom_ops.restart_device != NULL) {
        s_custom_ops.restart_device();
    } else {
        default_restart();
    }
}

static bool op_ota_begin(size_t size)
{
    return (s_has_custom_ops && s_custom_ops.ota_begin != NULL)
               ? s_custom_ops.ota_begin(size)
               : default_ota_begin(size);
}

static bool op_ota_write(const uint8_t *data, size_t len)
{
    return (s_has_custom_ops && s_custom_ops.ota_write != NULL)
               ? s_custom_ops.ota_write(data, len)
               : default_ota_write(data, len);
}

static bool op_ota_end(void)
{
    return (s_has_custom_ops && s_custom_ops.ota_end != NULL)
               ? s_custom_ops.ota_end()
               : default_ota_end();
}

static void op_ota_abort(void)
{
    if (s_has_custom_ops && s_custom_ops.ota_abort != NULL) {
        s_custom_ops.ota_abort();
    } else {
        default_ota_abort();
    }
}

static bool op_ota_set_boot(void)
{
    return (s_has_custom_ops && s_custom_ops.ota_set_boot != NULL)
               ? s_custom_ops.ota_set_boot()
               : default_ota_set_boot();
}

static void set_message(const char *msg)
{
    if (msg == NULL) {
        s_message[0] = '\0';
        return;
    }
    snprintf(s_message, sizeof(s_message), "%s", msg);
}

static uint16_t read_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void publish_wifi_session_pin(const char *mode)
{
    if (s_has_custom_ops) {
        return;
    }
    if (!s_phone_sync_acquired_by_ota) {
        if (phone_sync_acquire()) {
            s_phone_sync_acquired_by_ota = true;
        } else {
            ESP_LOGW(TAG, "Could not acquire phone_sync for PIN share");
            return;
        }
    }
    (void)phone_sync_set_wifi_session(mode, s_creds.ssid, s_creds.pin);
}

static void clear_and_release_phone_sync(void)
{
    if (s_phone_sync_acquired_by_ota) {
        phone_sync_clear_wifi_session();
        phone_sync_release();
        s_phone_sync_acquired_by_ota = false;
    } else if (!s_has_custom_ops && phone_sync_is_active()) {
        phone_sync_clear_wifi_session();
    }
}

static void release_radio_and_http(void)
{
    clear_and_release_phone_sync();
    if (s_http_running) {
        op_stop_http();
        s_http_running = false;
    }
    if (s_wifi_acquired_by_ota) {
        wifi_service_stop_softap();
        wifi_service_release();
        s_wifi_acquired_by_ota = false;
    }
}

static void reset_upload_state(void)
{
    s_bytes_written = 0;
    s_total_bytes = 0;
    s_hdr_filled = 0;
    s_upload_header_validated = false;
    s_upload_ota_begun = false;
    s_upload_max_part = 0;
    s_keep_log_after_reboot = false;
    s_new_version[0] = '\0';
}

/* ==== Funções puras ==== */

static void generate_wpa2_password(uint32_t (*r)(void), char out[16])
{
    for (int i = 0; i < OTA_WPA2_PASS_LEN; i++) {
        uint32_t v = r();
        out[i] = s_wpa2_charset[v & 31U];
    }
    out[OTA_WPA2_PASS_LEN] = '\0';
}

bool ota_service_generate_session_credentials(const uint8_t mac[6],
                                              const char *persistent_pass,
                                              uint32_t (*rng_fn)(void),
                                              ota_session_creds_t *out)
{
    if (mac == NULL || out == NULL) {
        return false;
    }
    uint32_t (*r)(void) = (rng_fn != NULL) ? rng_fn : op_rng;
    memset(out, 0, sizeof(*out));

    snprintf(out->ssid, sizeof(out->ssid), "ESP32-OTA-%02X%02X", mac[4], mac[5]);
    snprintf(out->ip, sizeof(out->ip), "%s", OTA_SOFTAP_IP);

    size_t plen = (persistent_pass != NULL) ? strlen(persistent_pass) : 0U;
    if (plen >= 8U && plen < sizeof(out->password)) {
        memcpy(out->password, persistent_pass, plen + 1U);
    } else {
        generate_wpa2_password(r, out->password);
    }

    uint32_t pin_num = r() % 1000000U;
    snprintf(out->pin, sizeof(out->pin), "%06u", (unsigned)pin_num);
    return true;
}

bool ota_service_generate_credentials(const uint8_t mac[6],
                                      uint32_t (*rng_fn)(void),
                                      ota_session_creds_t *out)
{
    return ota_service_generate_session_credentials(mac, NULL, rng_fn, out);
}

static bool load_or_create_persistent_pass(char out_pass[16])
{
    if (system_config_load_softap_pass(out_pass, 16U)) {
        return true;
    }
    generate_wpa2_password(op_rng, out_pass);
    return system_config_save_softap_pass(out_pass);
}

bool ota_service_rotate_softap_password(char *out_pass, size_t out_sz)
{
    char new_pass[16];
    generate_wpa2_password(op_rng, new_pass);
    if (!system_config_save_softap_pass(new_pass)) {
        return false;
    }
    if (out_pass != NULL && out_sz > 0U) {
        snprintf(out_pass, out_sz, "%s", new_pass);
    }
    ESP_LOGI(TAG, "SoftAP persistent password rotated");
    if (s_state == OTA_STATE_READY) {
        return ota_service_start_ota();
    }
    if (s_state == OTA_STATE_LOG_ACTIVE) {
        return ota_service_start_log_session();
    }
    if (s_state == OTA_STATE_SD_LOGS_ACTIVE) {
        return ota_service_start_sd_log_session();
    }
    return true;
}

bool ota_service_pin_equals_const_time(const char *expected, const char *provided)
{
    if (expected == NULL || provided == NULL) {
        return false;
    }
    size_t elen = strlen(expected);
    size_t plen = strlen(provided);
    if (elen != OTA_PIN_LEN || plen != OTA_PIN_LEN) {
        return false;
    }
    unsigned char diff = 0U;
    for (size_t i = 0; i < OTA_PIN_LEN; i++) {
        diff |= (unsigned char)(expected[i] ^ provided[i]);
    }
    return (diff == 0U);
}

ota_image_check_result_t ota_service_validate_image_header(const uint8_t *buf,
                                                           size_t len,
                                                           size_t total_size,
                                                           size_t max_partition_size,
                                                           char *out_version,
                                                           size_t out_version_sz)
{
    if (out_version != NULL && out_version_sz > 0) {
        out_version[0] = '\0';
    }
    if (buf == NULL || len < OTA_IMG_HEADER_MIN_LEN) {
        return OTA_IMG_ERR_TOO_SHORT;
    }
    if (total_size < OTA_IMG_HEADER_MIN_LEN ||
        (max_partition_size > 0 && total_size > max_partition_size)) {
        return OTA_IMG_ERR_SIZE;
    }
    if (buf[0] != 0xE9U) {
        return OTA_IMG_ERR_MAGIC;
    }
    /* ESP-IDF esp_image_header_t: chip_id @ offset 12 (S3 = 0x0009, C6 = 0x000D) */
    if (read_le16(buf + 12) != OTA_EXPECTED_CHIP_ID) {
        return OTA_IMG_ERR_CHIP;
    }
    /* esp_image_header_t (24 B) + esp_image_segment_header_t (8 B) = 32 B */
    if (read_le32(buf + 32) != 0xABCD5432U) {
        return OTA_IMG_ERR_APP_DESC;
    }
    /* esp_app_desc_t: version @ 32 + 16 = 48 (32 B), project_name @ 32 + 48 = 80 (32 B) */
    char proj[33];
    memcpy(proj, buf + 80, 32);
    proj[32] = '\0';
    if (strcmp(proj, OTA_EXPECTED_PROJECT_NAME) != 0) {
        return OTA_IMG_ERR_PROJECT;
    }
    if (out_version != NULL && out_version_sz > 0) {
        char ver[33];
        memcpy(ver, buf + 48, 32);
        ver[32] = '\0';
        snprintf(out_version, out_version_sz, "%s", ver);
    }
    return OTA_IMG_OK;
}

bool ota_service_check_battery_ok(float *out_voltage)
{
    if (out_voltage != NULL) {
        *out_voltage = 0.0f;
    }
    system_hal_info_t info;
    memset(&info, 0, sizeof(info));
    if (!system_hal_get_info(&info) || !info.has_battery) {
        /* ADC indisponivel: permite iniciar OTA */
        return true;
    }
    if (out_voltage != NULL) {
        *out_voltage = info.battery_voltage_v;
    }
    return (info.battery_voltage_v >= OTA_MIN_BATTERY_VOLTAGE_V);
}

bool ota_service_is_session_expired(uint32_t now_ms,
                                    uint32_t last_activity_ms,
                                    uint32_t timeout_ms,
                                    ota_state_t state)
{
    if (state != OTA_STATE_READY && state != OTA_STATE_LOG_ACTIVE &&
        state != OTA_STATE_SD_LOGS_ACTIVE) {
        return false;
    }
    if (timeout_ms == 0U) {
        return true;
    }
    int32_t delta = (int32_t)(now_ms - last_activity_ms);
    if (delta < 0) {
        return false;
    }
    return ((uint32_t)delta >= timeout_ms);
}

/* ==== Ring buffer circular ==== */

bool ota_log_ring_init(ota_log_ring_t *r, size_t capacity)
{
    if (r == NULL || capacity == 0U) {
        return false;
    }
    ota_log_ring_deinit(r);
    r->buf = (uint8_t *)calloc(capacity, 1U);
    if (r->buf == NULL) {
        return false;
    }
    r->capacity = capacity;
    r->write_seq = 0;
    return true;
}

void ota_log_ring_deinit(ota_log_ring_t *r)
{
    if (r == NULL) {
        return;
    }
    free(r->buf);
    r->buf = NULL;
    r->capacity = 0;
    r->write_seq = 0;
}

void ota_log_ring_write(ota_log_ring_t *r, const uint8_t *data, size_t len)
{
    if (r == NULL || r->buf == NULL || r->capacity == 0U || data == NULL || len == 0U) {
        return;
    }
    if (len >= r->capacity) {
        data += (len - r->capacity);
        len = r->capacity;
    }
    for (size_t i = 0; i < len; i++) {
        size_t pos = (size_t)(r->write_seq % (uint64_t)r->capacity);
        r->buf[pos] = data[i];
        r->write_seq++;
    }
}

size_t ota_log_ring_read(const ota_log_ring_t *r, uint64_t *cursor, uint8_t *out, size_t max_len)
{
    if (r == NULL || r->buf == NULL || r->capacity == 0U || cursor == NULL || out == NULL || max_len == 0U) {
        return 0U;
    }
    uint64_t wseq = r->write_seq;
    uint64_t oldest = (wseq > (uint64_t)r->capacity) ? (wseq - (uint64_t)r->capacity) : 0ULL;
    uint64_t cur = *cursor;
    if (cur < oldest) {
        cur = oldest;
    }
    if (cur >= wseq) {
        *cursor = wseq;
        return 0U;
    }
    uint64_t avail = wseq - cur;
    size_t to_copy = (avail > (uint64_t)max_len) ? max_len : (size_t)avail;
    for (size_t i = 0; i < to_copy; i++) {
        size_t pos = (size_t)((cur + i) % (uint64_t)r->capacity);
        out[i] = r->buf[pos];
    }
    *cursor = cur + to_copy;
    return to_copy;
}

/* ==== Controle de ciclo de vida ==== */

void ota_service_set_ops(const ota_service_ops_t *ops)
{
    if (ops != NULL) {
        s_custom_ops = *ops;
        s_has_custom_ops = true;
    } else {
        memset(&s_custom_ops, 0, sizeof(s_custom_ops));
        s_has_custom_ops = false;
    }
    s_lock_release_pending = false;
}

bool ota_service_start_ota(void)
{
    ota_service_stop_log_session();
    ota_service_stop_sd_log_session();
    ota_service_stop_ota();

    float vbat = 0.0f;
    if (!ota_service_check_battery_ok(&vbat)) {
        char msg[64];
        snprintf(msg, sizeof(msg), "Bateria baixa (%.2fV < 3.50V)", (double)vbat);
        s_state = OTA_STATE_ERROR;
        set_message(msg);
        ESP_LOGW(TAG, "%s", msg);
        return false;
    }

    uint8_t mac[6] = {0};
    if (!wifi_service_get_mac(mac)) {
        mac[4] = 0x00;
        mac[5] = 0x01;
    }
    char pass[16] = {0};
    (void)load_or_create_persistent_pass(pass);
    if (!ota_service_generate_session_credentials(mac, pass, op_rng, &s_creds)) {
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao gerar credenciais");
        return false;
    }

    if (!wifi_service_acquire()) {
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao iniciar Wi-Fi");
        return false;
    }
    s_wifi_acquired_by_ota = true;

    if (!wifi_service_start_softap(s_creds.ssid, s_creds.password)) {
        release_radio_and_http();
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao criar SoftAP WPA2");
        return false;
    }

    if (!op_start_http(true, false, false)) {
        release_radio_and_http();
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao iniciar servidor HTTP");
        return false;
    }
    s_http_running = true;

    reset_upload_state();
    s_pin_failures = 0;
    s_reboot_pending = false;
    s_stop_log_pending = false;
    s_stop_sd_log_pending = false;
    s_lock_release_pending = false;
    s_last_activity_ms = op_now_ms();
    s_state = OTA_STATE_READY;
    set_message("Aguardando upload...");
    publish_wifi_session_pin("OTA");
    ESP_LOGI(TAG, "OTA ready on http://%s (SSID=%s)", s_creds.ip, s_creds.ssid);
    return true;
}

void ota_service_stop_ota(void)
{
    if (s_upload_ota_begun) {
        op_ota_abort();
        s_upload_ota_begun = false;
    }
    if ((!s_log_active && !s_sd_log_active) || s_lock_release_pending) {
        s_lock_release_pending = false;
        release_radio_and_http();
    }
    reset_upload_state();
    s_pin_failures = 0;
    s_reboot_pending = false;
    if (!s_log_active && !s_sd_log_active) {
        s_state = OTA_STATE_IDLE;
        set_message("");
    }
}

static bool start_log_server_with_creds(const ota_session_creds_t *creds)
{
    if (!wifi_service_acquire()) {
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao iniciar Wi-Fi");
        return false;
    }
    s_wifi_acquired_by_ota = true;

    if (!wifi_service_start_softap(creds->ssid, creds->password)) {
        release_radio_and_http();
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao criar SoftAP logs");
        return false;
    }

    if (!op_start_http(false, true, false)) {
        release_radio_and_http();
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao iniciar HTTP logs");
        return false;
    }
    s_http_running = true;

    s_creds = *creds;
    s_pin_failures = 0;
    s_log_active = true;
    s_sd_log_active = false;
    s_log_client_seen = false;
    s_stop_log_pending = false;
    s_stop_sd_log_pending = false;
    s_lock_release_pending = false;
    s_last_activity_ms = op_now_ms();
    s_state = OTA_STATE_LOG_ACTIVE;
    set_message("Aguardando PC conectar...");
    publish_wifi_session_pin("LOGS");
    ESP_LOGI(TAG, "Wi-Fi log server active on http://%s (SSID=%s)", s_creds.ip, s_creds.ssid);
    return true;
}

bool ota_service_start_log_session(void)
{
    ota_service_stop_ota();
    ota_service_stop_sd_log_session();
    ota_service_stop_log_session();

    uint8_t mac[6] = {0};
    if (!wifi_service_get_mac(mac)) {
        mac[4] = 0x00;
        mac[5] = 0x02;
    }
    char pass[16] = {0};
    (void)load_or_create_persistent_pass(pass);
    ota_session_creds_t creds;
    if (!ota_service_generate_session_credentials(mac, pass, op_rng, &creds)) {
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao gerar credenciais");
        return false;
    }

    install_log_hook();
    if (!start_log_server_with_creds(&creds)) {
        uninstall_log_hook();
        return false;
    }
    return true;
}

void ota_service_stop_log_session(void)
{
    if (!s_log_active && !s_stop_log_pending && !s_lock_release_pending) {
        return;
    }
    s_log_active = false;
    s_log_client_seen = false;
    s_stop_log_pending = false;
    s_lock_release_pending = false;
    release_radio_and_http();
    uninstall_log_hook();
    if (s_state == OTA_STATE_LOG_ACTIVE) {
        s_state = OTA_STATE_IDLE;
        set_message("");
    }
}

bool ota_service_start_sd_log_session(void)
{
    ota_service_stop_ota();
    ota_service_stop_log_session();
    ota_service_stop_sd_log_session();

    uint8_t mac[6] = {0};
    if (!wifi_service_get_mac(mac)) {
        mac[4] = 0x00;
        mac[5] = 0x03;
    }
    char pass[16] = {0};
    (void)load_or_create_persistent_pass(pass);
    if (!ota_service_generate_session_credentials(mac, pass, op_rng, &s_creds)) {
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao gerar credenciais");
        return false;
    }

    if (!wifi_service_acquire()) {
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao iniciar Wi-Fi");
        return false;
    }
    s_wifi_acquired_by_ota = true;

    if (!wifi_service_start_softap(s_creds.ssid, s_creds.password)) {
        release_radio_and_http();
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao criar SoftAP SD");
        return false;
    }

    if (!op_start_http(false, false, true)) {
        release_radio_and_http();
        s_state = OTA_STATE_ERROR;
        set_message("Falha ao iniciar HTTP SD");
        return false;
    }
    s_http_running = true;

    s_pin_failures = 0;
    s_sd_log_active = true;
    s_log_active = false;
    s_log_client_seen = false;
    s_stop_sd_log_pending = false;
    s_stop_log_pending = false;
    s_lock_release_pending = false;
    s_last_activity_ms = op_now_ms();
    s_state = OTA_STATE_SD_LOGS_ACTIVE;
    set_message("Aguardando download...");
    publish_wifi_session_pin("SDLOGS");
    ESP_LOGI(TAG, "SD log download server active on http://%s/sdlogs (SSID=%s)", s_creds.ip, s_creds.ssid);
    return true;
}

void ota_service_stop_sd_log_session(void)
{
    if (!s_sd_log_active && !s_stop_sd_log_pending) {
        return;
    }
    s_sd_log_active = false;
    s_log_client_seen = false;
    s_stop_sd_log_pending = false;
    s_lock_release_pending = false;
    release_radio_and_http();
    if (s_state == OTA_STATE_SD_LOGS_ACTIVE) {
        s_state = OTA_STATE_IDLE;
        set_message("");
    }
}

bool ota_service_boot_prepare_log_capture(void)
{
    memset(&s_pending_boot_creds, 0, sizeof(s_pending_boot_creds));
    s_has_pending_boot_log = false;

    if (!load_and_erase_oneshot_nvs(&s_pending_boot_creds)) {
        return false;
    }
    s_has_pending_boot_log = true;
    install_log_hook();
    ESP_LOGI(TAG, "Post-OTA one-shot Wi-Fi log capture armed (SSID=%s)", s_pending_boot_creds.ssid);
    return true;
}

bool ota_service_boot_start_pending_log_server(void)
{
    if (!s_has_pending_boot_log) {
        return false;
    }
    ota_session_creds_t creds = s_pending_boot_creds;
    memset(&s_pending_boot_creds, 0, sizeof(s_pending_boot_creds));
    s_has_pending_boot_log = false;

    if (!start_log_server_with_creds(&creds)) {
        uninstall_log_hook();
        return false;
    }
    return true;
}

void ota_service_tick(uint32_t now_ms)
{
    ota_github_tick(now_ms);
    if (s_reboot_pending) {
        if ((uint32_t)(now_ms - s_reboot_due_ms) < 0x80000000U) {
            s_reboot_pending = false;
            release_radio_and_http();
            op_restart();
        }
        return;
    }

    if (s_lock_release_pending) {
        s_lock_release_pending = false;
        release_radio_and_http();
        return;
    }

    if (s_stop_log_pending) {
        ota_service_stop_log_session();
        return;
    }

    if (s_stop_sd_log_pending) {
        ota_service_stop_sd_log_session();
        return;
    }

    if (s_state == OTA_STATE_READY || s_state == OTA_STATE_LOG_ACTIVE ||
        s_state == OTA_STATE_SD_LOGS_ACTIVE) {
        if (s_state == OTA_STATE_LOG_ACTIVE && s_log_client_seen) {
            return;
        }
        if (ota_service_is_session_expired(now_ms, s_last_activity_ms, OTA_INACTIVITY_TIMEOUT_MS, s_state)) {
            ESP_LOGW(TAG, "OTA/Log session expired after inactivity timeout");
            if (s_state == OTA_STATE_LOG_ACTIVE) {
                s_log_active = false;
                s_log_client_seen = false;
                release_radio_and_http();
                uninstall_log_hook();
            } else if (s_state == OTA_STATE_SD_LOGS_ACTIVE) {
                s_sd_log_active = false;
                s_log_client_seen = false;
                release_radio_and_http();
            } else {
                release_radio_and_http();
            }
            s_state = OTA_STATE_EXPIRED;
            set_message("Sessao expirada (5 min)");
        }
    }
}

void ota_service_get_status(ota_status_t *out)
{
    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    out->state = s_state;
    out->creds = s_creds;
    out->bytes_written = s_bytes_written;
    out->total_bytes = s_total_bytes;
    if (s_total_bytes > 0U) {
        uint64_t pct = ((uint64_t)s_bytes_written * 100ULL) / (uint64_t)s_total_bytes;
        out->progress_pct = (uint8_t)(pct > 100ULL ? 100ULL : pct);
    }
    out->pin_failures = s_pin_failures;
    out->log_client_seen = s_log_client_seen;
    snprintf(out->message, sizeof(out->message), "%s", s_message);

    if (s_state == OTA_STATE_READY ||
        s_state == OTA_STATE_SD_LOGS_ACTIVE ||
        (s_state == OTA_STATE_LOG_ACTIVE && !s_log_client_seen)) {
        int32_t delta_s = (int32_t)(op_now_ms() - s_last_activity_ms);
        uint32_t elapsed = (delta_s > 0) ? (uint32_t)delta_s : 0U;
        out->remaining_ms = (elapsed >= OTA_INACTIVITY_TIMEOUT_MS)
                                ? 0U
                                : (OTA_INACTIVITY_TIMEOUT_MS - elapsed);
    }
}

bool ota_service_is_busy(void)
{
    return (s_state == OTA_STATE_UPLOADING || s_state == OTA_STATE_SUCCESS || ota_github_is_busy());
}

bool ota_service_is_log_active(void)
{
    return s_log_active;
}

bool ota_service_is_sd_log_session_active(void)
{
    return s_sd_log_active;
}

/* ==== Fluxo de autenticacao e upload ==== */

int ota_service_verify_pin_attempt(const char *provided_pin)
{
    if (s_state == OTA_STATE_LOCKED) {
        set_message("Bloqueado: 5 PINs errados");
        return 423;
    }
    if (s_state != OTA_STATE_READY && s_state != OTA_STATE_LOG_ACTIVE &&
        s_state != OTA_STATE_SD_LOGS_ACTIVE) {
        return 409;
    }
    if (ota_service_pin_equals_const_time(s_creds.pin, provided_pin)) {
        return 200;
    }

    s_pin_failures++;
    ESP_LOGW(TAG, "Invalid PIN attempt (%d/%d)", s_pin_failures, OTA_MAX_PIN_ATTEMPTS);
    if (s_pin_failures >= OTA_MAX_PIN_ATTEMPTS) {
        if (s_state == OTA_STATE_LOG_ACTIVE) {
            s_log_active = false;
            uninstall_log_hook();
        } else if (s_state == OTA_STATE_SD_LOGS_ACTIVE) {
            s_sd_log_active = false;
        }
        s_state = OTA_STATE_LOCKED;
        set_message("Bloqueado: 5 PINs errados");
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
        if (!s_has_custom_ops && s_httpd != NULL) {
            /* Adia httpd_stop() para o tick() evitando deadlock dentro do handler HTTP */
            s_lock_release_pending = true;
            return 423;
        }
#endif
        release_radio_and_http();
        return 423;
    }
    char msg[64];
    snprintf(msg, sizeof(msg), "PIN incorreto (%d/%d)", s_pin_failures, OTA_MAX_PIN_ATTEMPTS);
    set_message(msg);
    return 401;
}

int ota_service_handle_upload_begin(const char *provided_pin,
                                    size_t content_length,
                                    size_t max_partition_size,
                                    bool keep_log_after_reboot)
{
    if (s_state == OTA_STATE_LOCKED) {
        return 423;
    }
    if (s_state == OTA_STATE_UPLOADING || s_state == OTA_STATE_SUCCESS) {
        set_message("Upload ja em andamento");
        return 409;
    }
    if (s_state != OTA_STATE_READY) {
        set_message("Sessao OTA inativa");
        return 409;
    }

    int auth = ota_service_verify_pin_attempt(provided_pin);
    if (auth != 200) {
        return auth;
    }

    if (content_length < OTA_IMG_HEADER_MIN_LEN) {
        set_message("Arquivo .bin muito pequeno");
        return 400;
    }
    if (max_partition_size > 0U && content_length > max_partition_size) {
        set_message("Firmware maior que particao OTA");
        return 413;
    }

    reset_upload_state();
    s_total_bytes = (uint32_t)content_length;
    s_upload_max_part = max_partition_size;
    s_keep_log_after_reboot = keep_log_after_reboot;
    s_last_activity_ms = op_now_ms();
    s_state = OTA_STATE_UPLOADING;
    /* Libera BLE durante gravacao flash para preservar RAM/estabilidade */
    clear_and_release_phone_sync();
    set_message("Validando firmware...");
    return 200;
}

static const char *img_err_msg(ota_image_check_result_t res)
{
    switch (res) {
        case OTA_IMG_ERR_TOO_SHORT: return "Cabecalho incompleto";
        case OTA_IMG_ERR_SIZE:      return "Tamanho de imagem invalido";
        case OTA_IMG_ERR_MAGIC:     return "Magic byte != 0xE9";
#if defined(CONFIG_IDF_TARGET_ESP32C6)
        case OTA_IMG_ERR_CHIP:      return "Chip != ESP32-C6";
#else
        case OTA_IMG_ERR_CHIP:      return "Chip != ESP32-S3";
#endif
        case OTA_IMG_ERR_APP_DESC:  return "esp_app_desc invalido";
        case OTA_IMG_ERR_PROJECT:   return "Projeto != esp32s3_system";
        default:                    return "Imagem invalida";
    }
}

int ota_service_handle_upload_chunk(const uint8_t *data, size_t len)
{
    if (s_state != OTA_STATE_UPLOADING || data == NULL) {
        return 409;
    }
    if (len == 0U) {
        return 200;
    }

    size_t offset = 0U;
    if (!s_upload_header_validated) {
        size_t need = OTA_IMG_HEADER_MIN_LEN - s_hdr_filled;
        size_t copy = (len < need) ? len : need;
        memcpy(s_hdr_buf + s_hdr_filled, data, copy);
        s_hdr_filled += copy;
        offset = copy;

        if (s_hdr_filled < OTA_IMG_HEADER_MIN_LEN) {
            return 200;
        }

        ota_image_check_result_t check = ota_service_validate_image_header(
            s_hdr_buf, s_hdr_filled, s_total_bytes, s_upload_max_part,
            s_new_version, sizeof(s_new_version));
        if (check != OTA_IMG_OK) {
            ota_service_handle_upload_abort(img_err_msg(check));
            return 400;
        }

        if (!op_ota_begin(s_total_bytes)) {
            ota_service_handle_upload_abort("Falha em esp_ota_begin");
            return 500;
        }
        s_upload_ota_begun = true;
        s_upload_header_validated = true;

        if (!op_ota_write(s_hdr_buf, s_hdr_filled)) {
            ota_service_handle_upload_abort("Falha ao gravar cabecalho");
            return 500;
        }
        s_bytes_written += (uint32_t)s_hdr_filled;
        set_message("Gravando firmware...");
    }

    if (offset < len) {
        size_t rem = len - offset;
        if (!op_ota_write(data + offset, rem)) {
            ota_service_handle_upload_abort("Falha ao gravar flash");
            return 500;
        }
        s_bytes_written += (uint32_t)rem;
    }
    s_last_activity_ms = op_now_ms();
    return 200;
}

int ota_service_handle_upload_finish(void)
{
    if (s_state != OTA_STATE_UPLOADING) {
        return 409;
    }
    if (!s_upload_header_validated || !s_upload_ota_begun) {
        ota_service_handle_upload_abort("Upload incompleto");
        return 400;
    }
    if (!op_ota_end()) {
        s_upload_ota_begun = false;
        ota_service_handle_upload_abort("Falha de integridade SHA256");
        return 500;
    }
    s_upload_ota_begun = false;

    if (!op_ota_set_boot()) {
        ota_service_handle_upload_abort("Falha ao ativar particao OTA");
        return 500;
    }

    if (s_keep_log_after_reboot) {
        if (!save_oneshot_nvs(&s_creds)) {
            ESP_LOGW(TAG, "Failed to persist one-shot Wi-Fi log creds");
        }
    }

    s_state = OTA_STATE_SUCCESS;
    s_reboot_pending = true;
    s_reboot_due_ms = op_now_ms() + OTA_REBOOT_DELAY_MS;
    set_message("Concluido! Reiniciando...");
    ESP_LOGI(TAG, "OTA update succeeded (%u bytes, ver='%s', keep_log=%d)",
             (unsigned)s_bytes_written, s_new_version, (int)s_keep_log_after_reboot);
    return 200;
}

void ota_service_handle_upload_abort(const char *reason)
{
    if (s_upload_ota_begun) {
        op_ota_abort();
        s_upload_ota_begun = false;
    }
    reset_upload_state();
    s_state = OTA_STATE_ERROR;
    set_message((reason != NULL && reason[0] != '\0') ? reason : "Erro no upload OTA");
    ESP_LOGE(TAG, "OTA upload aborted: %s", s_message);
}
