#pragma once
#include "freertos/FreeRTOS.h"
typedef void *SemaphoreHandle_t;
typedef struct { char opaque[64]; } StaticSemaphore_t;
static inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *b)
{ return (SemaphoreHandle_t)b; }
static inline int xSemaphoreTake(SemaphoreHandle_t s, TickType_t t)
{ (void)s; (void)t; return 1; }
static inline int xSemaphoreGive(SemaphoreHandle_t s) { (void)s; return 1; }
