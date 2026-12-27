#pragma once

#include <ESP8266WiFi.h>

#include "esphome/components/light/light_state.h"
#include "esphome/components/spi/spi.h"
#include "esphome/core/component.h"
#include "esphome/core/hal.h"
#include "tjpgd.h"

namespace esphome {
namespace geekmagic_frame {

class GeekMagicFrame : public Component,
                       public spi::SPIDevice<spi::BIT_ORDER_MSB_FIRST, spi::CLOCK_POLARITY_LOW,
                                             spi::CLOCK_PHASE_LEADING, spi::DATA_RATE_40MHZ> {
 public:
  explicit GeekMagicFrame(uint16_t port) : server_(port) {}

  void set_dc_pin(GPIOPin *pin) { this->dc_ = pin; }
  void set_reset_pin(GPIOPin *pin) { this->reset_ = pin; }
  void set_light(light::LightState *light) { this->light_ = light; }
  void set_bgr(bool bgr) { this->bgr_ = bgr; }
  void set_invert(bool invert) { this->invert_ = invert; }
  // Also at runtime: the next frame uses it, and geekmagic-hacs is made to send one
  void set_image_tuning(float gamma, float saturation);

  void setup() override;
  void loop() override;
  void dump_config() override;
  void on_shutdown() override;
  float get_setup_priority() const override { return setup_priority::AFTER_WIFI; }

  // For template sensors in YAML
  uint32_t frames() const { return this->frames_; }
  uint32_t last_frame_ms() const { return this->last_frame_ms_; }
  bool showing_frame() const { return this->showing_frame_; }

 protected:
  static constexpr int SIZE = 240;
  static constexpr int THEME_IMAGE = 3;            // "show the uploaded image" on a SmallTV Ultra
  static constexpr size_t POOL_SIZE = 3600;        // tjpgd workspace
  static constexpr size_t HEAP_RESERVE = 10000;    // left free for WiFi, API and OTA while a frame is buffered
  static constexpr uint32_t READ_TIMEOUT = 3000;   // ms without a byte
  static constexpr uint32_t IDLE_TIMEOUT = 2000;   // ms from connect to the first byte

  // HTTP
  void handle_client_();
  bool read_line_(char *buf, size_t size);
  size_t read_body_(uint8_t *buf, size_t len);
  void reply_(int status, const char *type, const char *body);
  void handle_set_(const char *query);
  void handle_upload_();

  // JPEG
  uint8_t *allocate_frame_(size_t size);
  static size_t jpeg_in(JDEC *jd, uint8_t *buf, size_t len);
  static int jpeg_out(JDEC *jd, void *bitmap, JRECT *rect);

  // Panel
  void command_(uint8_t cmd, const uint8_t *data = nullptr, size_t len = 0);
  void init_panel_();
  void draw_block_(int x, int y, int w, int h, const uint8_t *pixels);
  void fill_(uint32_t color);
  void draw_text_(int y, int scale, const char *text, uint32_t color);
  void draw_status_();

  WiFiServer server_;
  WiFiClient client_;
  uint32_t client_since_{0};
  size_t body_left_{0};
  bool has_length_{false};
  bool multipart_{false};

  GPIOPin *dc_{nullptr};
  GPIOPin *reset_{nullptr};
  light::LightState *light_{nullptr};
  bool bgr_{false};
  bool invert_{true};

  void *pool_{nullptr};
  const uint8_t *frame_{nullptr};  // JPEG in RAM while it is drawn; null when it is streamed
  size_t frame_left_{0};
  uint16_t tone_[256];         // 8-bit value to panel range (0-252) times 256, with gamma
  int32_t saturation_{256};    // times 256
  int theme_{THEME_IMAGE};
  bool showing_frame_{false};
  uint32_t shown_ip_{0};
  bool status_drawn_{false};
  uint32_t frames_{0};
  uint32_t last_frame_ms_{0};
};

}  // namespace geekmagic_frame
}  // namespace esphome
