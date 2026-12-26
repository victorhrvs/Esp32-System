#include "unity.h"
#include "wifi_service.h"

static int s_wifi_inits = 0;
static int s_wifi_deinits = 0;

static bool mock_init(void) { s_wifi_inits++; return true; }
static void mock_deinit(void) { s_wifi_deinits++; }
static bool mock_connect(const char *ssid, const char *password)
{
    (void)ssid;
    (void)password;
    return true;
}
static void mock_disconnect(void) {}

TEST_CASE("wifi_service gerencia lifecycle via refcount", "[wifi]")
{
    s_wifi_inits = 0;
    s_wifi_deinits = 0;

    wifi_service_ops_t ops = {
        .init_stack = mock_init,
        .deinit_stack = mock_deinit,
        .connect_sta = mock_connect,
        .disconnect_sta = mock_disconnect,
    };
    wifi_service_set_ops(&ops);

    TEST_ASSERT_FALSE(wifi_service_is_active());
    TEST_ASSERT_FALSE(wifi_service_connect("Rede", "Senha"));

    TEST_ASSERT_TRUE(wifi_service_acquire());
    TEST_ASSERT_TRUE(wifi_service_acquire());
    TEST_ASSERT_EQUAL_INT(1, s_wifi_inits);
    TEST_ASSERT_TRUE(wifi_service_connect("Rede", "Senha"));

    wifi_service_release();
    TEST_ASSERT_EQUAL_INT(0, s_wifi_deinits);
    wifi_service_release();
    TEST_ASSERT_EQUAL_INT(1, s_wifi_deinits);
    TEST_ASSERT_FALSE(wifi_service_is_active());

    wifi_service_set_ops(NULL);
}
