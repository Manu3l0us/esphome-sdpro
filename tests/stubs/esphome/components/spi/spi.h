// The SPI side of a simulated ST7789: windowed writes into a 240x240 screen of 18-bit colors.
#pragma once
#include <cstring>
#include "esphome/core/hal.h"
namespace esphome { namespace spi {
enum { BIT_ORDER_MSB_FIRST, CLOCK_POLARITY_LOW, CLOCK_PHASE_LEADING, DATA_RATE_40MHZ };
inline uint8_t screen[240 * 240 * 3];
struct Panel {
  uint8_t cmd{}; bool is_cmd{true}; int x0{}, x1{}, y0{}, y1{}; size_t pos{};
  void begin() { is_cmd = true; }
  void data(const uint8_t *d, size_t n) {
    if (cmd == 0x2A) { x0 = d[1]; x1 = d[3]; }
    if (cmd == 0x2B) { y0 = d[1]; y1 = d[3]; }
    if (cmd == 0x2C) for (size_t i = 0; i < n; i++, pos++) {
      int w = x1 - x0 + 1, p = pos / 3; screen[((y0 + p / w) * 240 + x0 + p % w) * 3 + pos % 3] = d[i];
    }
  }
};
template<int A, int B, int C, int D> struct SPIDevice {
  Panel p; void spi_setup() {}
  void enable() { p.begin(); } void disable() {}
  void write_byte(uint8_t c) { p.cmd = c; p.pos = 0; }
  void write_array(const uint8_t *d, size_t n) { p.data(d, n); }
};
} }
