#include "app_manager.h"

#include <string.h>
#include "esp_log.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "esp_heap_caps.h"
#endif

static const char *TAG = "app_manager";

static const app_desc_t *s_apps[APP_MAX_COUNT];
static int s_app_count = 0;
static const app_desc_t *s_active_app = NULL;
static app_manager_hooks_t s_hooks = {0};

static app_trigger_t s_triggers[APP_MAX_TRIGGERS];
static bool s_trigger_prev[APP_MAX_TRIGGERS];
static int s_trigger_count = 0;

static void api_request_exit(void)
{
    (void)app_manager_stop_active();
}

static void api_notify_activity(void)
{
    if (s_hooks.on_activity != NULL) {
        s_hooks.on_activity();
    }
}

static void api_goto_page(uint8_t page_index)
{
    if (s_active_app == NULL || page_index >= s_active_app->page_count) {
        return;
    }
    if (s_hooks.on_goto_page != NULL) {
        s_hooks.on_goto_page(page_index);
    }
}

static void api_open_app_settings(void)
{
    if (s_active_app == NULL || s_active_app->on_open_settings == NULL) {
        return;
    }
    if (s_hooks.on_open_app_settings != NULL) {
        s_hooks.on_open_app_settings();
    }
}

static void api_set_display_orientation(app_orientation_t orient)
{
    if (s_hooks.on_set_orientation != NULL) {
        s_hooks.on_set_orientation(orient);
    }
}

static bool api_get_multitouch(app_multitouch_state_t *out)
{
    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));
    if (s_hooks.on_get_multitouch != NULL) {
        return s_hooks.on_get_multitouch(out);
    }
    return false;
}

static const app_runtime_api_t s_runtime_api = {
    .request_exit_to_launcher = api_request_exit,
    .notify_activity = api_notify_activity,
    .goto_page = api_goto_page,
    .open_app_settings = api_open_app_settings,
    .set_display_orientation = api_set_display_orientation,
    .get_multitouch = api_get_multitouch,
};

static void log_memory_snapshot(const char *phase, const char *app_id)
{
#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
    ESP_LOGI(TAG, "[%s:%s] RAM int free=%u B | PSRAM free=%u B",
             phase,
             app_id != NULL ? app_id : "none",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
#else
    ESP_LOGI(TAG, "[%s:%s]", phase, app_id != NULL ? app_id : "none");
#endif
}

void app_manager_init(const app_manager_hooks_t *hooks)
{
    app_manager_reset();
    if (hooks != NULL) {
        s_hooks = *hooks;
    }
}

void app_manager_reset(void)
{
    if (s_active_app != NULL) {
        (void)app_manager_stop_active();
    }
    memset(s_apps, 0, sizeof(s_apps));
    s_app_count = 0;
    s_active_app = NULL;
    memset(s_triggers, 0, sizeof(s_triggers));
    memset(s_trigger_prev, 0, sizeof(s_trigger_prev));
    s_trigger_count = 0;
    memset(&s_hooks, 0, sizeof(s_hooks));
}

bool app_manager_register(const app_desc_t *app)
{
    if (app == NULL || app->id == NULL || app->id[0] == '\0' || app->name == NULL) {
        ESP_LOGE(TAG, "Cannot register invalid app descriptor");
        return false;
    }
    if (app->page_count == 0 || app->page_count > APP_MAX_PAGES) {
        ESP_LOGE(TAG, "App '%s' has invalid page_count=%u", app->id, app->page_count);
        return false;
    }
    if (s_app_count >= APP_MAX_COUNT) {
        ESP_LOGE(TAG, "App registry full (%d)", APP_MAX_COUNT);
        return false;
    }
    if (app_manager_find_by_id(app->id) != NULL) {
        ESP_LOGW(TAG, "App '%s' already registered", app->id);
        return false;
    }

    s_apps[s_app_count++] = app;
    ESP_LOGI(TAG, "Registered app '%s' (%s, %u pages)", app->id, app->name, app->page_count);
    return true;
}

int app_manager_get_count(void)
{
    return s_app_count;
}

const app_desc_t *app_manager_get_at(int index)
{
    if (index < 0 || index >= s_app_count) {
        return NULL;
    }
    return s_apps[index];
}

const app_desc_t *app_manager_find_by_id(const char *app_id)
{
    if (app_id == NULL) {
        return NULL;
    }
    for (int i = 0; i < s_app_count; i++) {
        if (s_apps[i] != NULL && strcmp(s_apps[i]->id, app_id) == 0) {
            return s_apps[i];
        }
    }
    return NULL;
}

bool app_manager_stop_active(void)
{
    if (s_active_app == NULL) {
        return false;
    }

    const app_desc_t *stopping = s_active_app;
    s_active_app = NULL;

    log_memory_snapshot("before_stop", stopping->id);
    if (stopping->on_stop != NULL) {
        stopping->on_stop();
    }
    log_memory_snapshot("after_stop", stopping->id);

    if (s_hooks.on_app_stopped != NULL) {
        s_hooks.on_app_stopped(stopping);
    }
    return true;
}

bool app_manager_launch(const char *app_id)
{
    const app_desc_t *target = app_manager_find_by_id(app_id);
    if (target == NULL) {
        ESP_LOGW(TAG, "App '%s' not found", app_id != NULL ? app_id : "(null)");
        return false;
    }

    if (s_active_app == target) {
        return true;
    }

    if (s_active_app != NULL) {
        (void)app_manager_stop_active();
    }

    log_memory_snapshot("before_start", target->id);
    if (target->on_start != NULL && !target->on_start(&s_runtime_api)) {
        ESP_LOGE(TAG, "App '%s' failed to start", target->id);
        return false;
    }
    s_active_app = target;
    log_memory_snapshot("after_start", target->id);

    if (s_hooks.on_app_started != NULL) {
        s_hooks.on_app_started(target);
    }
    return true;
}

const app_desc_t *app_manager_get_active(void)
{
    return s_active_app;
}

bool app_manager_wants_keep_screen_on(void)
{
    if (s_active_app != NULL && s_active_app->wants_keep_screen_on != NULL) {
        return s_active_app->wants_keep_screen_on();
    }
    return false;
}

void app_manager_tick(uint32_t dt_ms)
{
    if (s_active_app != NULL && s_active_app->on_periodic_tick != NULL) {
        s_active_app->on_periodic_tick(dt_ms);
    }
}

bool app_manager_dispatch_hid(const hid_event_t *ev)
{
    if (ev == NULL || s_active_app == NULL || s_active_app->on_hid_event == NULL) {
        return false;
    }
    return s_active_app->on_hid_event(ev);
}

bool app_manager_register_trigger(const app_trigger_t *trigger)
{
    if (trigger == NULL || trigger->app_id == NULL || trigger->should_activate == NULL) {
        return false;
    }
    if (s_trigger_count >= APP_MAX_TRIGGERS) {
        ESP_LOGE(TAG, "Trigger registry full (%d)", APP_MAX_TRIGGERS);
        return false;
    }
    s_triggers[s_trigger_count] = *trigger;
    s_trigger_prev[s_trigger_count] = false;
    s_trigger_count++;
    ESP_LOGI(TAG, "Registered trigger '%s' -> '%s'",
             trigger->name != NULL ? trigger->name : "unnamed",
             trigger->app_id);
    return true;
}

void app_manager_poll_triggers(void)
{
    for (int i = 0; i < s_trigger_count; i++) {
        bool now_active = s_triggers[i].should_activate(s_triggers[i].ctx);
        bool rising = now_active && !s_trigger_prev[i];
        s_trigger_prev[i] = now_active;

        if (rising && s_triggers[i].auto_switch) {
            ESP_LOGI(TAG, "Trigger '%s' activated app '%s'",
                     s_triggers[i].name != NULL ? s_triggers[i].name : "unnamed",
                     s_triggers[i].app_id);
            (void)app_manager_launch(s_triggers[i].app_id);
            return;
        }
    }
}
