#include <string.h>
#include "unity.h"
#include "ble_service.h"

static int s_init_calls = 0;
static int s_deinit_calls = 0;
static int s_scan_calls = 0;

static bool mock_init(void) { s_init_calls++; return true; }
static void mock_deinit(void) { s_deinit_calls++; }
static bool mock_start_scan(void) { s_scan_calls++; return true; }
static void mock_stop_scan(void) {}

TEST_CASE("ble_service usa reference counting sob demanda", "[bluetooth]")
{
    s_init_calls = 0;
    s_deinit_calls = 0;
    s_scan_calls = 0;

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

    ble_service_set_ops(NULL);
}
