#include "storage_service.h"

#include <string.h>

static storage_service_ops_t s_custom_ops = {0};
static bool s_has_custom_ops = false;

void storage_service_set_ops(const storage_service_ops_t *ops)
{
    if (ops != NULL) {
        s_custom_ops = *ops;
        s_has_custom_ops = true;
    } else {
        memset(&s_custom_ops, 0, sizeof(s_custom_ops));
        s_has_custom_ops = false;
    }
}

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "bsp_sdcard.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static SemaphoreHandle_t s_sd_mutex = NULL;

static void ensure_sd_mutex(void)
{
    if (s_sd_mutex == NULL) {
        s_sd_mutex = xSemaphoreCreateRecursiveMutex();
    }
}

bool storage_service_sdcard_lock(uint32_t timeout_ms)
{
    ensure_sd_mutex();
    if (s_sd_mutex == NULL) {
        return false;
    }
    TickType_t ticks = (timeout_ms == UINT32_MAX) ? portMAX_DELAY : pdMS_TO_TICKS(timeout_ms);
    return (xSemaphoreTakeRecursive(s_sd_mutex, ticks) == pdTRUE);
}

void storage_service_sdcard_unlock(void)
{
    if (s_sd_mutex != NULL) {
        (void)xSemaphoreGiveRecursive(s_sd_mutex);
    }
}

bool storage_service_sdcard_init(void)
{
    ensure_sd_mutex();
    return (bsp_sdcard_init() == ESP_OK);
}

bool storage_service_sdcard_format(void)
{
    bool locked = storage_service_sdcard_lock(5000);
    bool ok = (bsp_sdcard_format() == ESP_OK);
    if (locked) {
        storage_service_sdcard_unlock();
    }
    return ok;
}

bool storage_service_sdcard_is_mounted(void)
{
    if (s_has_custom_ops && s_custom_ops.is_mounted != NULL) {
        return s_custom_ops.is_mounted();
    }
    return bsp_sdcard_is_mounted();
}

uint64_t storage_service_sdcard_get_size(void)
{
    if (s_has_custom_ops && s_custom_ops.get_size != NULL) {
        return s_custom_ops.get_size();
    }
    return bsp_sdcard_get_size();
}

uint64_t storage_service_sdcard_get_free_bytes(void)
{
    if (s_has_custom_ops && s_custom_ops.get_free_bytes != NULL) {
        return s_custom_ops.get_free_bytes();
    }
    return bsp_sdcard_get_free_bytes();
}

const char *storage_service_sdcard_get_mount_point(void)
{
    if (s_has_custom_ops && s_custom_ops.get_mount_point != NULL) {
        return s_custom_ops.get_mount_point();
    }
    return bsp_sdcard_get_mount_point();
}
#else
bool storage_service_sdcard_lock(uint32_t timeout_ms)
{
    (void)timeout_ms;
    return true;
}
void storage_service_sdcard_unlock(void) {}
bool storage_service_sdcard_init(void) { return true; }
bool storage_service_sdcard_format(void) { return true; }
bool storage_service_sdcard_is_mounted(void)
{
    if (s_has_custom_ops && s_custom_ops.is_mounted != NULL) {
        return s_custom_ops.is_mounted();
    }
    return true;
}
uint64_t storage_service_sdcard_get_size(void)
{
    if (s_has_custom_ops && s_custom_ops.get_size != NULL) {
        return s_custom_ops.get_size();
    }
    return 32ULL * 1024ULL * 1024ULL * 1024ULL;
}
uint64_t storage_service_sdcard_get_free_bytes(void)
{
    if (s_has_custom_ops && s_custom_ops.get_free_bytes != NULL) {
        return s_custom_ops.get_free_bytes();
    }
    return 24ULL * 1024ULL * 1024ULL * 1024ULL;
}
const char *storage_service_sdcard_get_mount_point(void)
{
    if (s_has_custom_ops && s_custom_ops.get_mount_point != NULL) {
        return s_custom_ops.get_mount_point();
    }
    return "/sdcard";
}
#endif
