#pragma once
#include <chrono>
#include <cstdint>
#include <strings.h>
#include <thread>
#define PROGMEM
namespace esphome {
inline uint8_t progmem_read_byte(const uint8_t *p) { return *p; }
inline uint32_t millis() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
inline void delay(uint32_t ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }
struct GPIOPin { bool level{}; void setup() {} void digital_write(bool v) { level = v; } };
}
