#pragma once
#include "freertos/FreeRTOS.h"
#include <unistd.h>
static inline void vTaskDelay(TickType_t ticks) { usleep((useconds_t)ticks * 1000); }
