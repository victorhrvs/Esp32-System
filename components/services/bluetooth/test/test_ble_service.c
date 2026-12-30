#include <string.h>
#include "unity.h"
#include "ble_service.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#endif

static int s_init_calls = 0;
static int s_deinit_calls = 0;
static int s_scan_calls = 0;
static int s_hid_conn_calls = 0;
static int s_hid_disc_calls = 0;

static bool mock_init(void) { s_init_calls++; return true; }
static void mock_deinit(void) { s_deinit_calls++; }
static bool mock_start_scan(void) { s_scan_calls++; return true; }
static void mock_stop_scan(void) {}
static bool mock_connect_hid(const uint8_t mac[6], uint8_t addr_type, ble_hid_type_t hint)
{
    (void)mac; (void)addr_type; (void)hint;
    s_hid_conn_calls++;
    return true;
}
static void mock_disconnect_hid(const uint8_t mac[6])
{
    (void)mac;
    s_hid_disc_calls++;
}

static void reset_counters(void)
{
    s_init_calls = 0;
    s_deinit_calls = 0;
    s_scan_calls = 0;
    s_hid_conn_calls = 0;
    s_hid_disc_calls = 0;
    ble_service_reset_for_test();
    (void)system_config_clear_paired_hids();
    (void)system_config_save_hid_auto_reconnect(false);
}

TEST_CASE("ble_service usa reference counting sob demanda", "[bluetooth]")
{
    reset_counters();
    ble_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .start_scan = mock_start_scan,
        .stop_scan = mock_stop_scan,
    };
    ble_service_set_ops(&ops);

    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_FALSE(ble_service_start_scan());

    TEST_ASSERT_TRUE(ble_service_acquire());
    TEST_ASSERT_TRUE(ble_service_acquire());
    TEST_ASSERT_EQUAL_INT(2, ble_service_get_refcount());
    TEST_ASSERT_EQUAL_INT(1, s_init_calls);

    TEST_ASSERT_TRUE(ble_service_start_scan());
    TEST_ASSERT_TRUE(ble_service_is_scanning());
    TEST_ASSERT_EQUAL_INT(1, s_scan_calls);

    ble_service_release();
    TEST_ASSERT_TRUE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(0, s_deinit_calls);

    ble_service_release();
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(1, s_deinit_calls);

    ble_service_reset_for_test();
}

TEST_CASE("ble_service limita 2 HID simultaneos e retem stack ativo", "[bluetooth]")
{
    reset_counters();
    ble_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .connect_hid = mock_connect_hid,
        .disconnect_hid = mock_disconnect_hid,
    };
    ble_service_set_ops(&ops);

    uint8_t m1[6] = {1, 2, 3, 4, 5, 1};
    uint8_t m2[6] = {1, 2, 3, 4, 5, 2};
    uint8_t m3[6] = {1, 2, 3, 4, 5, 3};

    TEST_ASSERT_TRUE(ble_service_acquire());
    TEST_ASSERT_TRUE(ble_service_connect_hid(m1, 0, BLE_HID_TYPE_KEYBOARD));
    TEST_ASSERT_TRUE(ble_service_connect_hid(m2, 0, BLE_HID_TYPE_MOUSE));
    TEST_ASSERT_EQUAL_INT(2, ble_service_get_connected_hid_count());
    TEST_ASSERT_TRUE(ble_service_is_mouse_connected());

    /* Terceiro HID deve ser rejeitado */
    TEST_ASSERT_FALSE(ble_service_connect_hid(m3, 0, BLE_HID_TYPE_GAMEPAD));
    TEST_ASSERT_EQUAL_INT(2, ble_service_get_connected_hid_count());
    TEST_ASSERT_EQUAL_INT(2, s_hid_conn_calls);

    /* Liberar tela BLE nao desliga stack enquanto houver HID conectado */
    ble_service_release();
    TEST_ASSERT_TRUE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(0, s_deinit_calls);

    /* Desconectar ambos desliga stack */
    ble_service_disconnect_hid(m1);
    TEST_ASSERT_TRUE(ble_service_is_active());
    ble_service_disconnect_hid(m2);
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(1, s_deinit_calls);
    TEST_ASSERT_EQUAL_INT(2, s_hid_disc_calls);

    /* Esquecer remove da lista persistida */
    system_paired_hid_t paired[SYSTEM_CONFIG_MAX_PAIRED_HIDS];
    TEST_ASSERT_EQUAL_INT(2, ble_service_get_paired_hids(paired, SYSTEM_CONFIG_MAX_PAIRED_HIDS));
    TEST_ASSERT_TRUE(ble_service_forget_paired_hid(m1));
    TEST_ASSERT_EQUAL_INT(1, ble_service_get_paired_hids(paired, SYSTEM_CONFIG_MAX_PAIRED_HIDS));

    ble_service_reset_for_test();
}

TEST_CASE("ble_service boot_auto_reconnect nao liga BLE sem pareados ou desabilitado", "[bluetooth]")
{
    reset_counters();
    ble_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .connect_hid = mock_connect_hid,
        .disconnect_hid = mock_disconnect_hid,
    };
    ble_service_set_ops(&ops);

    /* Desabilitado */
    TEST_ASSERT_FALSE(ble_service_boot_auto_reconnect());
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(0, s_init_calls);

    /* Habilitado mas sem dispositivos pareados */
    TEST_ASSERT_TRUE(ble_service_set_auto_reconnect(true));
    TEST_ASSERT_FALSE(ble_service_boot_auto_reconnect());
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(0, s_init_calls);

    /* Com pareado e toggle ligado -> ativa BLE e conecta */
    system_paired_hid_t item = {
        .mac = {0x11, 0x22, 0x33, 0x44, 0x55, 0x66},
        .addr_type = 0,
        .hid_type = BLE_HID_TYPE_GAMEPAD,
        .name = "Controle",
    };
    TEST_ASSERT_TRUE(system_config_upsert_paired_hid(&item));
    TEST_ASSERT_TRUE(ble_service_boot_auto_reconnect());
    TEST_ASSERT_TRUE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(1, s_init_calls);
    TEST_ASSERT_EQUAL_INT(1, ble_service_get_connected_hid_count());

    ble_service_reset_for_test();
    (void)system_config_clear_paired_hids();
    (void)system_config_save_hid_auto_reconnect(false);
}

TEST_CASE("ble_service helpers puros OBD2 e wake Android", "[bluetooth]")
{
    /* Exponential back-off 2s..60s */
    TEST_ASSERT_EQUAL_UINT32(2000, ble_service_calc_reconnect_delay_ms(0));
    TEST_ASSERT_EQUAL_UINT32(4000, ble_service_calc_reconnect_delay_ms(1));
    TEST_ASSERT_EQUAL_UINT32(8000, ble_service_calc_reconnect_delay_ms(2));
    TEST_ASSERT_EQUAL_UINT32(16000, ble_service_calc_reconnect_delay_ms(3));
    TEST_ASSERT_EQUAL_UINT32(32000, ble_service_calc_reconnect_delay_ms(4));
    TEST_ASSERT_EQUAL_UINT32(60000, ble_service_calc_reconnect_delay_ms(5));
    TEST_ASSERT_EQUAL_UINT32(60000, ble_service_calc_reconnect_delay_ms(20));

    /* Wake payload */
    char buf[24];
    TEST_ASSERT_EQUAL_UINT32(6, (uint32_t)ble_service_format_wake_payload(false, 0, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("IDLE:0", buf);
    TEST_ASSERT_EQUAL_UINT32(9, (uint32_t)ble_service_format_wake_payload(true, 42, buf, sizeof(buf)));
    TEST_ASSERT_EQUAL_STRING("CAR_ON:42", buf);

    /* Advertising service data [0x50, 0xFF, wake, seq] */
    uint8_t svc[4] = {0};
    ble_service_build_wake_svc_data(false, 9, svc);
    TEST_ASSERT_EQUAL_HEX8(0x50, svc[0]);
    TEST_ASSERT_EQUAL_HEX8(0xFF, svc[1]);
    TEST_ASSERT_EQUAL_HEX8(0x00, svc[2]);
    TEST_ASSERT_EQUAL_HEX8(0x00, svc[3]);
    ble_service_build_wake_svc_data(true, 9, svc);
    TEST_ASSERT_EQUAL_HEX8(0x01, svc[2]);
    TEST_ASSERT_EQUAL_HEX8(0x09, svc[3]);

    /* Parse epoch time: 4-byte LE, ASCII decimal e rejeicao */
    uint32_t epoch = 0;
    const uint8_t le_ok[4] = {0x00, 0x09, 0x6E, 0x67}; /* 0x676E0900 = 1735264512 */
    TEST_ASSERT_TRUE(ble_service_parse_time_payload(le_ok, 4, &epoch));
    TEST_ASSERT_EQUAL_UINT32(0x676E0900U, epoch);

    const char *ascii_ok = "1735264512";
    TEST_ASSERT_TRUE(ble_service_parse_time_payload((const uint8_t *)ascii_ok, strlen(ascii_ok), &epoch));
    TEST_ASSERT_EQUAL_UINT32(1735264512U, epoch);

    const char *too_old = "1000000";
    TEST_ASSERT_FALSE(ble_service_parse_time_payload((const uint8_t *)too_old, strlen(too_old), &epoch));
    const char *bad_txt = "abc123";
    TEST_ASSERT_FALSE(ble_service_parse_time_payload((const uint8_t *)bad_txt, strlen(bad_txt), &epoch));

    /* Reconhecimento de nome OBDII / ODBII */
    TEST_ASSERT_TRUE(ble_service_is_obd_device_name("OBDII"));
    TEST_ASSERT_TRUE(ble_service_is_obd_device_name("IOS-Vlink ODBII"));
    TEST_ASSERT_FALSE(ble_service_is_obd_device_name("BT Keyboard"));
    TEST_ASSERT_FALSE(ble_service_is_obd_device_name(""));
    TEST_ASSERT_FALSE(ble_service_is_obd_device_name(NULL));
}

TEST_CASE("ble_service trigger_phone_app_wake_ex diferencia falha, adv e GATT", "[bluetooth]")
{
    reset_counters();
    TEST_ASSERT_EQUAL(BLE_WAKE_FAILED, ble_service_trigger_phone_app_wake_ex());
    ble_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
    };
    ble_service_set_ops(&ops);
    TEST_ASSERT_TRUE(ble_service_set_phone_server_enabled(true));
    TEST_ASSERT_EQUAL(BLE_WAKE_ADVERTISING, ble_service_trigger_phone_app_wake_ex());
    ble_service_reset_for_test();
}

TEST_CASE("ble_service sessao OBD2 e servidor Android retem stack sob demanda", "[bluetooth]")
{
    reset_counters();
    ble_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .start_scan = mock_start_scan,
        .stop_scan = mock_stop_scan,
    };
    ble_service_set_ops(&ops);

    TEST_ASSERT_TRUE(ble_service_set_phone_server_enabled(true));
    TEST_ASSERT_TRUE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(1, s_init_calls);

    ble_obd_config_t obd = {
        .target_mac = {0x81, 0x23, 0x45, 0x67, 0x86, 0xBA},
        .passkey = 1234,
    };
    TEST_ASSERT_TRUE(ble_service_obd_start(&obd));
    TEST_ASSERT_TRUE(ble_service_obd_is_active());

    TEST_ASSERT_TRUE(ble_service_set_phone_server_enabled(false));
    TEST_ASSERT_TRUE(ble_service_is_active()); /* OBD ainda segura stack */
    TEST_ASSERT_EQUAL_INT(0, s_deinit_calls);

    ble_service_obd_stop();
    TEST_ASSERT_FALSE(ble_service_obd_is_active());
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(1, s_deinit_calls);

    ble_service_reset_for_test();
}

static ble_hid_mouse_state_t s_last_hid_mouse_state = BLE_HID_MOUSE_OFF;
static int s_hid_mouse_send_count = 0;
static uint8_t s_hid_mouse_last_btns = 0;
static int8_t s_hid_mouse_last_dx = 0;
static int8_t s_hid_mouse_last_dy = 0;
static int8_t s_hid_mouse_last_wh = 0;

static void mock_hid_mouse_state_cb(ble_hid_mouse_state_t st)
{
    s_last_hid_mouse_state = st;
}

static void mock_hid_mouse_send_hook(uint8_t buttons, int8_t dx, int8_t dy, int8_t wheel)
{
    s_hid_mouse_send_count++;
    s_hid_mouse_last_btns = buttons;
    s_hid_mouse_last_dx = dx;
    s_hid_mouse_last_dy = dy;
    s_hid_mouse_last_wh = wheel;
}

TEST_CASE("ble_service format_static_random_addr garante bits BLE validos", "[bluetooth]")
{
    uint8_t all_zero[6] = {0, 0, 0, 0, 0, 0};
    ble_service_format_static_random_addr(all_zero);
    TEST_ASSERT_EQUAL_HEX8(0xC0, all_zero[5] & 0xC0);
    TEST_ASSERT_TRUE(all_zero[0] != 0 || all_zero[1] != 0 || all_zero[2] != 0 ||
                     all_zero[3] != 0 || all_zero[4] != 0 || (all_zero[5] & 0x3F) != 0);

    uint8_t all_one[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    ble_service_format_static_random_addr(all_one);
    TEST_ASSERT_EQUAL_HEX8(0xC0, all_one[5] & 0xC0);
    TEST_ASSERT_FALSE(all_one[0] == 0xFF && all_one[1] == 0xFF && all_one[2] == 0xFF &&
                      all_one[3] == 0xFF && all_one[4] == 0xFF && (all_one[5] & 0x3F) == 0x3F);

    ble_service_format_static_random_addr(NULL); /* nao deve crashar */
}

TEST_CASE("ble_service hid_mouse pausa modo normal e restaura no stop", "[bluetooth]")
{
    reset_counters();
    s_last_hid_mouse_state = BLE_HID_MOUSE_OFF;
    s_hid_mouse_send_count = 0;

    ble_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .start_scan = mock_start_scan,
        .stop_scan = mock_stop_scan,
    };
    ble_service_set_ops(&ops);
    ble_service_set_hid_mouse_send_hook(mock_hid_mouse_send_hook);

    /* Cenario 1: phone_sync ativo antes -> pausado durante Trackpad -> restaurado no stop */
    TEST_ASSERT_TRUE(ble_service_set_phone_server_enabled(true));
    TEST_ASSERT_TRUE(ble_service_is_active());
    TEST_ASSERT_TRUE(ble_service_is_phone_server_enabled());
    TEST_ASSERT_EQUAL_INT(1, s_init_calls);

    TEST_ASSERT_FALSE(ble_service_hid_mouse_start(NULL));
    TEST_ASSERT_FALSE(ble_service_hid_mouse_send(1, 5, -3, 0));

    ble_hid_mouse_config_t cfg = {
        .device_name = "ESP32-S3 Trackpad",
        .random_addr = {0x12, 0x34, 0x56, 0x78, 0x9A, 0x01},
        .on_state_changed = mock_hid_mouse_state_cb,
    };
    TEST_ASSERT_TRUE(ble_service_hid_mouse_start(&cfg));
    TEST_ASSERT_TRUE(ble_service_hid_mouse_is_active());
    TEST_ASSERT_FALSE(ble_service_is_phone_server_enabled());
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(1, s_deinit_calls);
    TEST_ASSERT_EQUAL_INT(BLE_HID_MOUSE_ADVERTISING, s_last_hid_mouse_state);

    /* Scan deve ser bloqueado enquanto modo trackpad esta ativo */
    TEST_ASSERT_FALSE(ble_service_start_scan());

    /* Simula conexao do host e envio de relatorio */
    ble_service_mock_set_hid_mouse_state(BLE_HID_MOUSE_CONNECTED);
    TEST_ASSERT_EQUAL_INT(BLE_HID_MOUSE_CONNECTED, ble_service_hid_mouse_get_state());
    TEST_ASSERT_TRUE(ble_service_hid_mouse_send(0x01, 12, -8, 2));
    TEST_ASSERT_EQUAL_INT(1, s_hid_mouse_send_count);
    TEST_ASSERT_EQUAL_HEX8(0x01, s_hid_mouse_last_btns);
    TEST_ASSERT_EQUAL_INT(12, s_hid_mouse_last_dx);
    TEST_ASSERT_EQUAL_INT(-8, s_hid_mouse_last_dy);
    TEST_ASSERT_EQUAL_INT(2, s_hid_mouse_last_wh);

    TEST_ASSERT_TRUE(ble_service_hid_mouse_pair_new());
    TEST_ASSERT_EQUAL_INT(BLE_HID_MOUSE_PAIRING, ble_service_hid_mouse_get_state());

    ble_peer_addr_t p = { .mac = {0xAA, 0xBB, 0xCC, 0x11, 0x22, 0x33}, .addr_type = 0 };
    TEST_ASSERT_EQUAL_INT(1, ble_service_hid_mouse_forget_peers(&p, 1));

    ble_service_hid_mouse_stop();
    TEST_ASSERT_FALSE(ble_service_hid_mouse_is_active());
    TEST_ASSERT_EQUAL_INT(BLE_HID_MOUSE_OFF, ble_service_hid_mouse_get_state());
    TEST_ASSERT_TRUE(ble_service_is_phone_server_enabled());
    TEST_ASSERT_TRUE(ble_service_is_active());
    TEST_ASSERT_EQUAL_INT(2, s_init_calls);

    /* Cenario 2: BLE desligado antes -> permanece desligado no stop */
    TEST_ASSERT_TRUE(ble_service_set_phone_server_enabled(false));
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_TRUE(ble_service_hid_mouse_start(&cfg));
    ble_service_hid_mouse_stop();
    TEST_ASSERT_FALSE(ble_service_is_active());
    TEST_ASSERT_FALSE(ble_service_is_phone_server_enabled());

    ble_service_reset_for_test();
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
static bool wait_for_adv(bool expected, int timeout_ms)
{
    int elapsed = 0;
    while (elapsed < timeout_ms) {
        if (ble_service_is_advertising() == expected) {
            return true;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
        elapsed += 50;
    }
    return (ble_service_is_advertising() == expected);
}

TEST_CASE("ble_service radio real: scan, GATT 0xFF50, CAR_ON e alternancia HIDD", "[bluetooth][hw]")
{
    ble_service_reset_for_test();

    TEST_ASSERT_TRUE(ble_service_set_phone_server_enabled(true));
    TEST_ASSERT_TRUE(ble_service_acquire());
    TEST_ASSERT_TRUE(wait_for_adv(true, 2000));

    /* Disparo de wakeup CAR_ON mantem advertising ativo */
    TEST_ASSERT_TRUE(ble_service_trigger_phone_app_wake());
    vTaskDelay(pdMS_TO_TICKS(100));
    TEST_ASSERT_TRUE(ble_service_is_advertising());

    /* Scan BLE real */
    TEST_ASSERT_TRUE(ble_service_start_scan());
    vTaskDelay(pdMS_TO_TICKS(150));
    ble_service_stop_scan();
    TEST_ASSERT_FALSE(ble_service_is_scanning());

    /* Alternancia para modo exclusivo Trackpad HID Mouse (valida fix rc=4) */
    uint8_t rnd_addr[6] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0x01};
    ble_service_format_static_random_addr(rnd_addr);
    ble_hid_mouse_config_t cfg = {
        .device_name = "ESP32-S3 Trackpad",
    };
    memcpy(cfg.random_addr, rnd_addr, sizeof(rnd_addr));

    TEST_ASSERT_TRUE(ble_service_hid_mouse_start(&cfg));
    TEST_ASSERT_TRUE(ble_service_hid_mouse_is_active());
    TEST_ASSERT_TRUE(wait_for_adv(true, 2000));

    /* Retorna ao modo normal e restaura advertising GATT 0xFF50 */
    ble_service_hid_mouse_stop();
    TEST_ASSERT_FALSE(ble_service_hid_mouse_is_active());
    TEST_ASSERT_TRUE(wait_for_adv(true, 2000));

    TEST_ASSERT_TRUE(ble_service_set_phone_server_enabled(false));
    ble_service_release();
    TEST_ASSERT_EQUAL_INT(0, ble_service_get_refcount());
    TEST_ASSERT_FALSE(ble_service_is_active());

    ble_service_reset_for_test();
}
#endif
