#include "unity.h"
#include "app_manager.h"

static int s_a_starts = 0;
static int s_a_stops = 0;
static int s_b_starts = 0;
static int s_b_stops = 0;
static bool s_trig_flag = false;

static bool a_start(const app_runtime_api_t *api) { (void)api; s_a_starts++; return true; }
static void a_stop(void) { s_a_stops++; }
static bool b_start(const app_runtime_api_t *api) { (void)api; s_b_starts++; return true; }
static void b_stop(void) { s_b_stops++; }
static bool trig_check(void *ctx) { (void)ctx; return s_trig_flag; }

static const app_desc_t s_app_a = {
    .id = "app_a",
    .name = "App A",
    .page_count = 2,
    .on_start = a_start,
    .on_stop = a_stop,
};

static const app_desc_t s_app_b = {
    .id = "app_b",
    .name = "App B",
    .page_count = 1,
    .on_start = b_start,
    .on_stop = b_stop,
};

TEST_CASE("app_manager garante apenas 1 app ativo por vez", "[core]")
{
    s_a_starts = s_a_stops = s_b_starts = s_b_stops = 0;
    app_manager_init(NULL);
    TEST_ASSERT_TRUE(app_manager_register(&s_app_a));
    TEST_ASSERT_TRUE(app_manager_register(&s_app_b));
    TEST_ASSERT_EQUAL_INT(2, app_manager_get_count());

    TEST_ASSERT_TRUE(app_manager_launch("app_a"));
    TEST_ASSERT_EQUAL_INT(1, s_a_starts);
    TEST_ASSERT_EQUAL_PTR(&s_app_a, app_manager_get_active());

    TEST_ASSERT_TRUE(app_manager_launch("app_b"));
    TEST_ASSERT_EQUAL_INT(1, s_a_stops);
    TEST_ASSERT_EQUAL_INT(1, s_b_starts);
    TEST_ASSERT_EQUAL_PTR(&s_app_b, app_manager_get_active());

    TEST_ASSERT_TRUE(app_manager_stop_active());
    TEST_ASSERT_EQUAL_INT(1, s_b_stops);
    TEST_ASSERT_NULL(app_manager_get_active());
}

TEST_CASE("app_manager dispara gatilho na borda de subida", "[core]")
{
    s_a_starts = s_a_stops = s_b_starts = s_b_stops = 0;
    s_trig_flag = false;
    app_manager_init(NULL);
    TEST_ASSERT_TRUE(app_manager_register(&s_app_a));

    app_trigger_t trig = {
        .name = "mock_adc",
        .app_id = "app_a",
        .should_activate = trig_check,
        .auto_switch = true,
    };
    TEST_ASSERT_TRUE(app_manager_register_trigger(&trig));

    app_manager_poll_triggers();
    TEST_ASSERT_NULL(app_manager_get_active());

    s_trig_flag = true;
    app_manager_poll_triggers();
    TEST_ASSERT_EQUAL_PTR(&s_app_a, app_manager_get_active());
    TEST_ASSERT_EQUAL_INT(1, s_a_starts);

    /* Mantendo true não reinicia o app */
    app_manager_poll_triggers();
    TEST_ASSERT_EQUAL_INT(1, s_a_starts);
}
