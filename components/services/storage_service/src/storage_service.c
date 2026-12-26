#include "storage_service.h"

#if !defined(HOST_TESTING) && !defined(PC_SIMULATOR)
#include "bsp_sdcard.h"

bool storage_service_sdcard_init(void)
{
    return (bsp_sdcard_init() == ESP_OK);
}

bool storage_service_sdcard_format(void)
{
    return (bsp_sdcard_format() == ESP_OK);
}

bool storage_service_sdcard_is_mounted(void)
{
    return bsp_sdcard_is_mounted();
}

uint64_t storage_service_sdcard_get_size(void)
{
    return bsp_sdcard_get_size();
}

uint64_t storage_service_sdcard_get_free_bytes(void)
{
    return bsp_sdcard_get_free_bytes();
}

const char *storage_service_sdcard_get_mount_point(void)
{
    return bsp_sdcard_get_mount_point();
}
#else
bool storage_service_sdcard_init(void) { return true; }
bool storage_service_sdcard_format(void) { return true; }
bool storage_service_sdcard_is_mounted(void) { return true; }
uint64_t storage_service_sdcard_get_size(void) { return 32ULL * 1024ULL * 1024ULL * 1024ULL; }
uint64_t storage_service_sdcard_get_free_bytes(void) { return 24ULL * 1024ULL * 1024ULL * 1024ULL; }
const char *storage_service_sdcard_get_mount_point(void) { return "/sdcard"; }
#endif
