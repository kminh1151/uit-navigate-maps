// Cap phat vung nho lon (bo dem trang ban do, bang bam tim duong, khung hinh): uu tien PSRAM 8 MB cua ESP32-S3.
#pragma once
#include <stdlib.h>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
static inline void* big_alloc(size_t n) { void* p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM); return p ? p : malloc(n); }
#else
static inline void* big_alloc(size_t n) { return malloc(n); }
#endif
