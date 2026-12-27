#pragma once
#include <cstdio>
#define ESP_LOGW(t, f, ...) fprintf(stderr, "W " f "\n", ##__VA_ARGS__)
#define ESP_LOGD(t, f, ...) fprintf(stderr, "D " f "\n", ##__VA_ARGS__)
#define ESP_LOGCONFIG(t, f, ...)
#define LOG_PIN(a, b)
