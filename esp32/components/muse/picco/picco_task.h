/*
 * BOOX Picco: background jobs (sync, AI, Store, sources, updates).
 *
 * Once Wi-Fi and Bluetooth are up, internal RAM rarely has 8-10 KB in one
 * piece, so xTaskCreate() failed and jobs said "Out of memory". These start
 * the task with an internal stack when there's room, else with a PSRAM stack.
 *
 * A PSRAM-stack task must not touch flash at all, reads included (NVS gets,
 * partition lookups, OTA): the cache is off during any flash access and the
 * stack would vanish (ESP-IDF asserts). picco_on_internal_stack() runs such a
 * call on the esp_timer task instead and waits for it.
 */
#pragma once

#include <stdbool.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_memory_utils.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "sdkconfig.h"

/* A PSRAM stack is NEVER flash-safe, XIP or not: esp_ota_begin's erase
 * freezes caches and ESP-IDF asserts s_task_stack_is_sane_when_cache_frozen
 * for any task whose stack is external (device log 2026-12-17, OTA install
 * panic at "Preparing the spare slot"). Flash work must hop to an internal
 * stack via picco_on_internal_stack(). */
#define PICCO_PSRAM_STACK_FLASH_SAFE 0

static inline bool picco_task_spawn(TaskFunction_t fn, const char *name, uint32_t stack, void *arg,
                                    UBaseType_t prio)
{
#if PICCO_PSRAM_STACK_FLASH_SAFE
    if (xTaskCreateWithCaps(fn, name, stack + 2048, arg, prio, NULL, MALLOC_CAP_SPIRAM) == pdPASS) return true;
#endif
    if (xTaskCreate(fn, name, stack, arg, prio, NULL) == pdPASS) return true;
    if (xTaskCreateWithCaps(fn, name, stack + 2048, arg, prio, NULL, MALLOC_CAP_SPIRAM) == pdPASS) {
        ESP_LOGI("picco.task", "%s: PSRAM stack (internal free %u)", name,
                 (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
        return true;
    }
    ESP_LOGE("picco.task", "%s: no memory for a task", name);
    return false;
}

static inline bool picco_task_on_psram(void)
{
    return esp_ptr_external_ram(pxTaskGetStackStart(NULL));
}

/* True where this task may read or write flash (NVS, partitions, OTA) itself. */
static inline bool picco_flash_safe_here(void)
{
    return PICCO_PSRAM_STACK_FLASH_SAFE || !picco_task_on_psram();
}

/* End the calling task, however it was created. */
static inline void picco_task_exit(void)
{
    if (picco_task_on_psram()) vTaskDeleteWithCaps(NULL);
    else vTaskDelete(NULL);
}

typedef struct {
    void (*fn)(void *);
    void *arg;
    SemaphoreHandle_t done;
} picco_internal_call_t;

static inline void picco_internal_call_cb(void *p)
{
    picco_internal_call_t *c = (picco_internal_call_t *)p;
    c->fn(c->arg);
    xSemaphoreGive(c->done);
}

/* Run fn(arg) where flash writes are safe, and wait for it.
 * Returns true only if fn actually ran: callers whose state would
 * otherwise claim success (OTA, pin, trial) must check it. */
static inline bool picco_on_internal_stack(void (*fn)(void *), void *arg)
{
    if (picco_flash_safe_here()) {
        fn(arg);
        return true;
    }
    picco_internal_call_t c = {fn, arg, xSemaphoreCreateBinary()};
    esp_timer_handle_t t = NULL;
    esp_timer_create_args_t ta;   /* every field set: C++ builds treat a missing one as an error */
    memset(&ta, 0, sizeof(ta));
    ta.callback = picco_internal_call_cb;
    ta.arg = &c;
    ta.dispatch_method = ESP_TIMER_TASK;
    ta.name = "picco_flash";
    ta.skip_unhandled_events = false;
    bool ran = false;
    if (!c.done || esp_timer_create(&ta, &t) != ESP_OK || esp_timer_start_once(t, 0) != ESP_OK) {
        ESP_LOGE("picco.task", "couldn't hand a flash write to the timer task; skipped");
    } else {
        xSemaphoreTake(c.done, portMAX_DELAY);
        ran = true;
    }
    if (t) esp_timer_delete(t);
    if (c.done) vSemaphoreDelete(c.done);
    return ran;
}
