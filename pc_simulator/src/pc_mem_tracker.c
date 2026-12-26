#include "pc_mem_tracker.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lvgl.h"

#define PC_MEM_MAGIC 0x50434D45U

typedef struct {
    uint32_t magic;
    uint32_t is_psram;
    size_t size;
} pc_mem_hdr_t;

typedef char pc_mem_hdr_align_check[(sizeof(pc_mem_hdr_t) % 16U == 0U) ? 1 : -1];

static INIT_ONCE s_lock_once = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION s_lock;

static size_t s_internal_used = 0;
static size_t s_internal_peak = 0;
static size_t s_psram_used = 0;
static size_t s_psram_peak = 0;
static size_t s_internal_allocs = 0;
static size_t s_psram_allocs = 0;
static bool s_internal_warned = false;
static bool s_psram_warned = false;

static BOOL CALLBACK init_lock_cb(PINIT_ONCE once, PVOID param, PVOID *ctx)
{
    (void)once;
    (void)param;
    (void)ctx;
    InitializeCriticalSection(&s_lock);
    return TRUE;
}

static void mem_lock(void)
{
    (void)InitOnceExecuteOnce(&s_lock_once, init_lock_cb, NULL, NULL);
    EnterCriticalSection(&s_lock);
}

static void mem_unlock(void)
{
    LeaveCriticalSection(&s_lock);
}

static void check_soft_limits_locked(void)
{
    if (s_internal_used > PC_MEM_INTERNAL_TOTAL_BYTES) {
        if (!s_internal_warned) {
            s_internal_warned = true;
            fprintf(stderr,
                    "[W][pc_mem] Soft limit: RAM Interna excedida (used=%llu / total=%u B)\n",
                    (unsigned long long)s_internal_used,
                    (unsigned)PC_MEM_INTERNAL_TOTAL_BYTES);
            fflush(stderr);
        }
    } else {
        s_internal_warned = false;
    }

    if (s_psram_used > PC_MEM_PSRAM_TOTAL_BYTES) {
        if (!s_psram_warned) {
            s_psram_warned = true;
            fprintf(stderr,
                    "[W][pc_mem] Soft limit: PSRAM excedida (used=%llu / total=%u B)\n",
                    (unsigned long long)s_psram_used,
                    (unsigned)PC_MEM_PSRAM_TOTAL_BYTES);
            fflush(stderr);
        }
    } else {
        s_psram_warned = false;
    }
}

static void account_add_locked(bool is_psram, size_t size)
{
    if (is_psram) {
        s_psram_used += size;
        s_psram_allocs++;
        if (s_psram_used > s_psram_peak) {
            s_psram_peak = s_psram_used;
        }
    } else {
        s_internal_used += size;
        s_internal_allocs++;
        if (s_internal_used > s_internal_peak) {
            s_internal_peak = s_internal_used;
        }
    }
    check_soft_limits_locked();
}

static void account_sub_locked(bool is_psram, size_t size)
{
    if (is_psram) {
        s_psram_used = (s_psram_used >= size) ? (s_psram_used - size) : 0;
        if (s_psram_allocs > 0) {
            s_psram_allocs--;
        }
    } else {
        s_internal_used = (s_internal_used >= size) ? (s_internal_used - size) : 0;
        if (s_internal_allocs > 0) {
            s_internal_allocs--;
        }
    }
    check_soft_limits_locked();
}

void *pc_mem_malloc(size_t size)
{
    size_t alloc_payload = (size == 0) ? 1U : size;
    if (alloc_payload > SIZE_MAX - sizeof(pc_mem_hdr_t)) {
        return NULL;
    }

    pc_mem_hdr_t *hdr = (pc_mem_hdr_t *)malloc(sizeof(pc_mem_hdr_t) + alloc_payload);
    if (hdr == NULL) {
        return NULL;
    }

    bool is_psram = (size > PC_MEM_SPIRAM_THRESHOLD_BYTES);
    hdr->magic = PC_MEM_MAGIC;
    hdr->is_psram = is_psram ? 1U : 0U;
    hdr->size = size;

    mem_lock();
    account_add_locked(is_psram, size);
    mem_unlock();

    return (void *)(hdr + 1);
}

void *pc_mem_calloc(size_t nmemb, size_t size)
{
    if (nmemb != 0 && size > SIZE_MAX / nmemb) {
        return NULL;
    }
    size_t total = nmemb * size;
    void *ptr = pc_mem_malloc(total);
    if (ptr != NULL && total > 0) {
        memset(ptr, 0, total);
    }
    return ptr;
}

void *pc_mem_realloc(void *ptr, size_t new_size)
{
    if (ptr == NULL) {
        return pc_mem_malloc(new_size);
    }
    if (new_size == 0) {
        pc_mem_free(ptr);
        return NULL;
    }

    pc_mem_hdr_t *old_hdr = ((pc_mem_hdr_t *)ptr) - 1;
    if (old_hdr->magic != PC_MEM_MAGIC) {
        fprintf(stderr, "[E][pc_mem] realloc em ponteiro invalido (%p)\n", ptr);
        fflush(stderr);
        return NULL;
    }

    if (new_size > SIZE_MAX - sizeof(pc_mem_hdr_t)) {
        return NULL;
    }

    bool old_psram = (old_hdr->is_psram != 0U);
    size_t old_size = old_hdr->size;

    pc_mem_hdr_t *new_hdr = (pc_mem_hdr_t *)realloc(old_hdr, sizeof(pc_mem_hdr_t) + new_size);
    if (new_hdr == NULL) {
        return NULL;
    }

    bool new_psram = (new_size > PC_MEM_SPIRAM_THRESHOLD_BYTES);
    new_hdr->magic = PC_MEM_MAGIC;
    new_hdr->is_psram = new_psram ? 1U : 0U;
    new_hdr->size = new_size;

    mem_lock();
    account_sub_locked(old_psram, old_size);
    account_add_locked(new_psram, new_size);
    mem_unlock();

    return (void *)(new_hdr + 1);
}

void pc_mem_free(void *ptr)
{
    if (ptr == NULL) {
        return;
    }

    pc_mem_hdr_t *hdr = ((pc_mem_hdr_t *)ptr) - 1;
    if (hdr->magic != PC_MEM_MAGIC) {
        fprintf(stderr, "[E][pc_mem] free em ponteiro invalido ou double-free (%p)\n", ptr);
        fflush(stderr);
        return;
    }

    bool is_psram = (hdr->is_psram != 0U);
    size_t size = hdr->size;
    hdr->magic = 0U;

    mem_lock();
    account_sub_locked(is_psram, size);
    mem_unlock();

    free(hdr);
}

void pc_mem_get_stats(pc_mem_stats_t *out, bool ble_active, bool wifi_active)
{
    if (out == NULL) {
        return;
    }

    size_t radio_reserve = 0;
    if (ble_active) {
        radio_reserve += PC_MEM_BLE_RESERVE_BYTES;
    }
    if (wifi_active) {
        radio_reserve += PC_MEM_WIFI_RESERVE_BYTES;
    }

    mem_lock();
    out->internal_used_bytes = s_internal_used;
    out->internal_peak_bytes = s_internal_peak;
    out->psram_used_bytes = s_psram_used;
    out->psram_peak_bytes = s_psram_peak;
    out->radio_reserve_bytes = radio_reserve;
    out->internal_allocs = s_internal_allocs;
    out->psram_allocs = s_psram_allocs;
    out->active_allocs = s_internal_allocs + s_psram_allocs;
    mem_unlock();

    out->internal_total_bytes = PC_MEM_INTERNAL_TOTAL_BYTES;
    out->psram_total_bytes = PC_MEM_PSRAM_TOTAL_BYTES;

    size_t int_consumed = out->internal_used_bytes + out->radio_reserve_bytes;
    out->internal_free_bytes = (int_consumed < out->internal_total_bytes)
                                   ? (out->internal_total_bytes - int_consumed)
                                   : 0;
    out->psram_free_bytes = (out->psram_used_bytes < out->psram_total_bytes)
                                ? (out->psram_total_bytes - out->psram_used_bytes)
                                : 0;
}

void pc_mem_log_snapshot(const char *tag, bool ble_active, bool wifi_active)
{
    pc_mem_stats_t st;
    pc_mem_get_stats(&st, ble_active, wifi_active);
    printf("[I][pc_mem] [%s] RAM int free=%llu/%llu B (used=%llu + radio=%llu) | PSRAM free=%llu/%llu B (used=%llu) | allocs=%llu\n",
           (tag != NULL) ? tag : "snap",
           (unsigned long long)st.internal_free_bytes,
           (unsigned long long)st.internal_total_bytes,
           (unsigned long long)st.internal_used_bytes,
           (unsigned long long)st.radio_reserve_bytes,
           (unsigned long long)st.psram_free_bytes,
           (unsigned long long)st.psram_total_bytes,
           (unsigned long long)st.psram_used_bytes,
           (unsigned long long)st.active_allocs);
    fflush(stdout);
}

/* ===== Hooks oficiais LVGL 9.6 para LV_USE_STDLIB_MALLOC == LV_STDLIB_CUSTOM ===== */

void lv_mem_init(void)
{
}

void lv_mem_deinit(void)
{
}

lv_mem_pool_t lv_mem_add_pool(void *mem, size_t bytes)
{
    (void)mem;
    (void)bytes;
    return NULL;
}

void lv_mem_remove_pool(lv_mem_pool_t pool)
{
    (void)pool;
}

void *lv_malloc_core(size_t size)
{
    return pc_mem_malloc(size);
}

void *lv_realloc_core(void *p, size_t new_size)
{
    return pc_mem_realloc(p, new_size);
}

void lv_free_core(void *p)
{
    pc_mem_free(p);
}

void lv_mem_monitor_core(lv_mem_monitor_t *mon_p)
{
    if (mon_p == NULL) {
        return;
    }
    pc_mem_stats_t st;
    pc_mem_get_stats(&st, false, false);
    memset(mon_p, 0, sizeof(*mon_p));
    mon_p->total_size = st.internal_total_bytes;
    mon_p->free_size = st.internal_free_bytes;
    mon_p->free_biggest_size = st.internal_free_bytes;
    mon_p->used_cnt = st.active_allocs;
    mon_p->max_used = st.internal_peak_bytes;
    mon_p->used_pct = (uint8_t)((st.internal_total_bytes > 0)
                                    ? ((st.internal_used_bytes * 100U) / st.internal_total_bytes)
                                    : 0U);
    if (mon_p->used_pct > 100U) {
        mon_p->used_pct = 100U;
    }
}

lv_result_t lv_mem_test_core(void)
{
    return LV_RESULT_OK;
}
