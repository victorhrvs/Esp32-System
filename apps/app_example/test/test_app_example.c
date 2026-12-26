#include "unity.h"
#include "app_example.h"
#include "app_manager.h"

TEST_CASE("app_example aloca no start e libera no stop", "[app_example]")
{
    app_manager_init(NULL);
    const app_desc_t *desc = app_example_get_desc();
    TEST_ASSERT_NOT_NULL(desc);
    TEST_ASSERT_TRUE(app_manager_register(desc));
    TEST_ASSERT_FALSE(app_example_is_running());

    TEST_ASSERT_TRUE(app_manager_launch(desc->id));
    TEST_ASSERT_TRUE(app_example_is_running());
    TEST_ASSERT_EQUAL_UINT32(0, app_example_get_counter());
    TEST_ASSERT_EQUAL_UINT32(1, app_example_get_step());

    app_manager_tick(1000);
    TEST_ASSERT_EQUAL_UINT32(1, app_example_get_counter());

    TEST_ASSERT_TRUE(app_manager_stop_active());
    TEST_ASSERT_FALSE(app_example_is_running());
    TEST_ASSERT_EQUAL_UINT32(0, app_example_get_counter());
}
