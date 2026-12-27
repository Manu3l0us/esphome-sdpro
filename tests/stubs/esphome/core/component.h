#pragma once
#include <cstdint>
#include <functional>
namespace esphome {
namespace setup_priority { constexpr float AFTER_WIFI = 200; }
struct Component {
  virtual void setup() {} virtual void loop() {} virtual void dump_config() {} virtual void on_shutdown() {}
  virtual float get_setup_priority() const { return 0; }
  void mark_failed() {}
  void set_timeout(uint32_t, std::function<void()> f) { f(); }
};
}
