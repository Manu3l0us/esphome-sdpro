#include "geekmagic_frame.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>

#include "esphome/core/application.h"
#include "esphome/core/helpers.h"
#include "esphome/core/log.h"

namespace esphome {
namespace geekmagic_frame {

static const char *const TAG = "geekmagic_frame";

// ------------------------------------------------------------------ component

void GeekMagicFrame::setup() {
  this->pool_ = malloc(POOL_SIZE);  // kept for good, so frames do not fragment the heap
  if (this->pool_ == nullptr) {
    this->mark_failed();
    return;
  }
  this->init_panel_();
  this->fill_(0x000000);
  this->draw_status_();
  this->server_.begin();
  this->server_.setNoDelay(true);
}

// Before a restart, drop the connections that are still open. While an OTA update blocks
// the main loop, lwIP keeps accepting them; the client would then wait for an answer that
// never comes (geekmagic-hacs: 5 minutes, with all its refreshes queued behind it).
void GeekMagicFrame::on_shutdown() {
  this->server_.close();
  if (this->client_)
    this->client_.abort();
  while (this->server_.hasClient())
    this->server_.accept().abort();
  delay(20);  // let the resets go out
}

void GeekMagicFrame::dump_config() {
  ESP_LOGCONFIG(TAG, "GeekMagic frame receiver (SmallTV Ultra API, no flash writes)");
  LOG_PIN("  DC pin: ", this->dc_);
  LOG_PIN("  Reset pin: ", this->reset_);
}

void GeekMagicFrame::loop() {
  // One connection at a time. It is only served once it has sent something, so a
  // browser that opens a spare connection does not hold up the main loop.
  if (!this->client_) {
    this->client_ = this->server_.accept();
    this->client_since_ = millis();
  }
  if (this->client_) {
    if (this->client_.available() > 0) {
      this->handle_client_();
      this->client_.stop();
      this->client_ = WiFiClient();
    } else if (!this->client_.connected() || millis() - this->client_since_ > IDLE_TIMEOUT) {
      this->client_.stop();
      this->client_ = WiFiClient();
    }
  }
  if (!this->showing_frame_ && (!this->status_drawn_ || this->shown_ip_ != (uint32_t) WiFi.localIP()))
    this->draw_status_();
}

// ----------------------------------------------------------------------- HTTP

bool GeekMagicFrame::read_line_(char *buf, size_t size) {
  size_t n = 0;
  uint32_t last = millis();
  while (millis() - last < READ_TIMEOUT) {
    if (this->client_.available() <= 0) {
      if (!this->client_.connected())
        return false;
      App.feed_wdt();
      delay(1);
      continue;
    }
    last = millis();
    int c = this->client_.read();
    if (c == '\n') {
      if (n > 0 && buf[n - 1] == '\r')
        n--;
      buf[n] = 0;
      return true;
    }
    if (n + 1 < size)  // the rest of a longer line is dropped
      buf[n++] = (char) c;
  }
  return false;
}

// Reads body bytes, never past Content-Length. A null buffer skips them.
size_t GeekMagicFrame::read_body_(uint8_t *buf, size_t len) {
  size_t done = 0;
  uint32_t last = millis();
  len = std::min(len, this->body_left_);
  while (done < len && millis() - last < READ_TIMEOUT) {
    int available = this->client_.available();
    if (available <= 0) {
      if (!this->client_.connected())
        break;
      App.feed_wdt();
      delay(1);
      continue;
    }
    uint8_t scratch[64];
    size_t want = std::min(len - done, (size_t) available);
    if (buf == nullptr)
      want = std::min(want, sizeof(scratch));
    int got = this->client_.read(buf == nullptr ? scratch : buf + done, want);
    if (got <= 0)
      continue;
    done += got;
    this->body_left_ -= got;
    last = millis();
  }
  return done;
}

void GeekMagicFrame::reply_(int status, const char *type, const char *body) {
  char head[128];
  const char *reason = status == 200 ? "OK" : "Error";
  int n = snprintf(head, sizeof(head),
                   "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nConnection: close\r\n\r\n", status,
                   reason, type, (unsigned) strlen(body));
  this->client_.write((const uint8_t *) head, n);
  this->client_.write((const uint8_t *) body, strlen(body));
  this->client_.flush();
}

void GeekMagicFrame::handle_client_() {
  char line[160];
  if (!this->read_line_(line, sizeof(line)))
    return;
  bool post = strncmp(line, "POST ", 5) == 0;
  char *path = strchr(line, ' ');
  if (path == nullptr || (!post && strncmp(line, "GET ", 4) != 0)) {
    this->reply_(400, "text/plain", "Bad request");
    return;
  }
  path++;
  if (char *end = strchr(path, ' '))
    *end = 0;
  char *query = strchr(path, '?');
  if (query != nullptr)
    *query++ = 0;

  this->body_left_ = 0;
  this->has_length_ = false;
  this->multipart_ = false;
  char header[128];
  while (true) {
    if (!this->read_line_(header, sizeof(header)))
      return;
    if (header[0] == 0)
      break;
    if (strncasecmp(header, "Content-Length:", 15) == 0) {
      this->body_left_ = strtoul(header + 15, nullptr, 10);
      this->has_length_ = true;
    } else if (strncasecmp(header, "Content-Type:", 13) == 0) {
      this->multipart_ = strstr(header, "multipart/form-data") != nullptr;
    }
  }

  char out[96];
  if (post) {
    if (strcmp(path, "/doUpload") == 0) {
      this->handle_upload_();
    } else {
      this->reply_(404, "text/plain", "Not found");
    }
  } else if (strcmp(path, "/v.json") == 0) {
    this->reply_(200, "application/json", "{\"m\":\"SD Clock ESPHome (Ultra API)\",\"v\":\"ESPHome\"}");
  } else if (strcmp(path, "/app.json") == 0) {
    if (this->theme_ == THEME_IMAGE && !this->showing_frame_) {
      // Nothing on screen (just booted, or a frame broke off). While the state cannot be
      // read, geekmagic-hacs sends its frame even if it equals the last one it sent.
      this->reply_(500, "text/plain", "No image yet");
      return;
    }
    snprintf(out, sizeof(out), "{\"theme\":%d}", this->theme_);
    this->reply_(200, "application/json", out);
  } else if (strcmp(path, "/brt.json") == 0) {
    const auto &values = this->light_->remote_values;
    int brt = values.is_on() ? (int) (values.get_brightness() * 255.0f + 0.5f) : 0;
    snprintf(out, sizeof(out), "{\"brt\":\"%d\"}", brt);
    this->reply_(200, "application/json", out);
  } else if (strcmp(path, "/space.json") == 0) {
    this->reply_(200, "application/json", "{\"total\":1048576,\"free\":1048576}");  // nothing is stored
  } else if (strcmp(path, "/album.json") == 0) {
    this->reply_(200, "application/json", "{\"autoplay\":0,\"i_i\":5}");
  } else if (strcmp(path, "/filelist") == 0) {
    this->reply_(200, "text/html", "<table></table>");
  } else if (strcmp(path, "/delete") == 0) {
    this->reply_(200, "text/plain", "OK");
  } else if (strcmp(path, "/set") == 0) {
    this->handle_set_(query == nullptr ? "" : query);
  } else {
    this->reply_(404, "text/plain", "Not found");
  }
}

// Finds "key=" at the start of a query parameter and returns its value.
static const char *query_arg(const char *query, const char *key) {
  size_t n = strlen(key);
  for (const char *p = query; p != nullptr && *p != 0;) {
    if (strncmp(p, key, n) == 0 && p[n] == '=')
      return p + n + 1;
    p = strchr(p, '&');
    if (p != nullptr)
      p++;
  }
  return nullptr;
}

void GeekMagicFrame::handle_set_(const char *query) {
  if (const char *v = query_arg(query, "brt")) {
    int brt = std::max(0, std::min(255, atoi(v)));
    if (brt == 0) {
      this->light_->turn_off().perform();
    } else {
      this->light_->turn_on().set_brightness(brt / 255.0f).perform();
    }
  }
  if (const char *v = query_arg(query, "theme")) {
    this->theme_ = atoi(v);
    if (this->theme_ != THEME_IMAGE) {
      // There are no built-in faces: leave the image and show the status page.
      this->showing_frame_ = false;
      this->status_drawn_ = false;
    }
  }
  bool ok = query_arg(query, "img") == nullptr || this->showing_frame_;
  this->reply_(200, "text/plain", ok ? "OK" : "FAIL");
  if (query_arg(query, "reboot") != nullptr)
    this->set_timeout(500, []() { App.safe_reboot(); });
}

// --------------------------------------------------------------------- upload

size_t GeekMagicFrame::jpeg_in(JDEC *jd, uint8_t *buf, size_t len) {
  auto *self = static_cast<GeekMagicFrame *>(jd->device);
  if (self->frame_ == nullptr)
    return self->read_body_(buf, len);
  len = std::min(len, self->frame_left_);
  if (buf != nullptr)
    memcpy(buf, self->frame_, len);
  self->frame_ += len;
  self->frame_left_ -= len;
  return len;
}

// The panel shows the top 6 bits of each color. A 4x4 ordered dither spreads the lost
// bits over neighboring pixels, or dark gradients would show as bands with a wrong hue.
static const uint8_t DITHER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

int GeekMagicFrame::jpeg_out(JDEC *jd, void *bitmap, JRECT *rect) {
  auto *p = static_cast<uint8_t *>(bitmap);
  for (int y = rect->top; y <= rect->bottom; y++) {
    const uint8_t *row = DITHER[y & 3];
    for (int x = rect->left; x <= rect->right; x++) {
      const uint32_t add = row[x & 3] * 64u + 32u;
      for (int i = 0; i < 3; i++, p++)
        *p = (*p * 253u + add) >> 8;  // 0-255 to 0-252, plus up to one 6-bit step
    }
  }
  static_cast<GeekMagicFrame *>(jd->device)
      ->draw_block_(rect->left, rect->top, rect->right - rect->left + 1, rect->bottom - rect->top + 1,
                    static_cast<const uint8_t *>(bitmap));
  App.feed_wdt();
  return 1;
}

// A buffer for the rest of the body, or null if that would leave too little memory.
uint8_t *GeekMagicFrame::allocate_frame_(size_t size) {
  if (size == 0 || ESP.getFreeHeap() < size + HEAP_RESERVE || ESP.getMaxFreeBlockSize() < size)
    return nullptr;
  return static_cast<uint8_t *>(malloc(size));
}

void GeekMagicFrame::handle_upload_() {
  if (!this->has_length_ || !this->multipart_) {
    this->reply_(411, "text/plain", "Multipart body with Content-Length needed");
    return;
  }
  // Part headers, up to the empty line. The JPEG follows and marks its own end, so
  // the closing boundary does not have to be looked for.
  char line[160];
  do {
    size_t n = 0;
    uint8_t c = 0;
    while (this->read_body_(&c, 1) == 1 && c != '\n') {
      if (c != '\r' && n + 1 < sizeof(line))
        line[n++] = (char) c;
    }
    line[n] = 0;
    if (c != '\n') {
      this->reply_(400, "text/plain", "Incomplete upload");
      return;
    }
  } while (line[0] != 0);

  // With enough free memory the whole JPEG is received first: it is then drawn in one
  // go, and a lost connection leaves the old frame on screen. Otherwise it is decoded
  // straight from the TCP stream.
  uint32_t start = millis();
  const size_t size = this->body_left_;
  std::unique_ptr<uint8_t, decltype(&free)> buffer(this->allocate_frame_(size), &free);
  if (buffer && this->read_body_(buffer.get(), size) != size) {
    ESP_LOGW(TAG, "Upload broke off, keeping the frame on screen");
    this->reply_(400, "text/plain", "Incomplete upload");
    return;
  }
  this->frame_ = buffer.get();
  this->frame_left_ = buffer ? size : 0;
  const uint32_t received = millis();
  JDEC jd{};
  // Decoding takes most of the time, so do it at 160 MHz. Only from the buffer: waiting
  // for the network would drop back to 80 MHz anyway.
  std::optional<CpuFrequencyBoost> boost;
  if (buffer)
    boost.emplace();
  JRESULT res = jd_prepare(&jd, jpeg_in, this->pool_, POOL_SIZE, this);
  if (res != JDR_OK || jd.width != SIZE || jd.height != SIZE) {
    // Nothing has been drawn: the frame on screen stays valid.
    boost.reset();
    ESP_LOGW(TAG, "Upload refused: not a 240x240 baseline JPEG (code %d)", (int) res);
    this->read_body_(nullptr, this->body_left_);
    this->reply_(422, "text/plain", "240x240 baseline JPEG only: turn off Animations");
    return;
  }
  res = jd_decomp(&jd, jpeg_out, 0);
  boost.reset();
  if (res != JDR_OK) {
    ESP_LOGW(TAG, "Frame broke off (code %d)", (int) res);
    this->showing_frame_ = false;  // /app.json now asks for a new frame
    this->status_drawn_ = true;    // keep what is on screen until it comes
    this->shown_ip_ = (uint32_t) WiFi.localIP();
    this->read_body_(nullptr, this->body_left_);
    this->reply_(400, "text/plain", "Broken JPEG");
    return;
  }
  this->read_body_(nullptr, this->body_left_);
  this->theme_ = THEME_IMAGE;
  this->showing_frame_ = true;
  this->frames_++;
  this->last_frame_ms_ = millis() - received;
  this->reply_(200, "text/plain", "OK");
  if (buffer) {
    ESP_LOGD(TAG, "Frame drawn in %u ms, received in %u ms (%u B buffered, %u B free)", (unsigned) this->last_frame_ms_,
             (unsigned) (received - start), (unsigned) size, (unsigned) ESP.getFreeHeap());
  } else {
    ESP_LOGD(TAG, "Frame received and drawn in %u ms (%u B streamed)", (unsigned) this->last_frame_ms_, (unsigned) size);
  }
}

// ---------------------------------------------------------------------- panel

// The init sequence of the stock SD Pro firmware, but with 18-bit color, plus 0xB6 and
// 0xB0 as TFT_eSPI sends them: command, length, data.
static const uint8_t INIT[] PROGMEM = {
    0xB6, 2,  0x0A, 0x82,                                //
    0xB0, 2,  0x00, 0xE0,                                // expand 5-bit red and blue with their top bit
    0x3A, 1,  0x66,                                      // 18 bits per pixel, sent as 3 bytes
    0xB2, 5,  0x0C, 0x0C, 0x00, 0x33, 0x33,              // porch
    0xB7, 1,  0x35,                                      // gate
    0xBB, 1,  0x28,                                      // VCOM
    0xC0, 1,  0x0C,                                      //
    0xC2, 2,  0x01, 0xFF,                                //
    0xC3, 1,  0x10,                                      //
    0xC4, 1,  0x20,                                      //
    0xC6, 1,  0x0F,                                      // 60 Hz
    0xD0, 2,  0xA4, 0xA1,                                // power
};

static const uint8_t STOCK_GAMMA[] PROGMEM = {
    0xE0, 14, 0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x32,  // gamma +
    0x44, 0x42, 0x06, 0x0E, 0x12, 0x14, 0x17,            //
    0xE1, 14, 0xD0, 0x00, 0x02, 0x07, 0x0A, 0x28, 0x31,  // gamma -
    0x54, 0x47, 0x0E, 0x1C, 0x17, 0x1B, 0x1E,            //
};

// Common for 240x240 IPS modules with this controller
static const uint8_t IPS_GAMMA[] PROGMEM = {
    0xE0, 14, 0xD0, 0x04, 0x0D, 0x11, 0x13, 0x2B, 0x3F,  // gamma +
    0x54, 0x4C, 0x18, 0x0D, 0x0B, 0x1F, 0x23,            //
    0xE1, 14, 0xD0, 0x04, 0x0C, 0x11, 0x13, 0x2C, 0x3F,  // gamma -
    0x44, 0x51, 0x2F, 0x1F, 0x1F, 0x20, 0x23,            //
};

void GeekMagicFrame::command_(uint8_t cmd, const uint8_t *data, size_t len) {
  this->enable();
  this->dc_->digital_write(false);
  this->write_byte(cmd);
  this->dc_->digital_write(true);
  if (len > 0)
    this->write_array(data, len);
  this->disable();
}

void GeekMagicFrame::send_table_(const uint8_t *table, size_t size) {
  for (size_t i = 0; i < size;) {
    uint8_t cmd = progmem_read_byte(&table[i++]);
    uint8_t len = progmem_read_byte(&table[i++]);
    uint8_t data[14];
    for (uint8_t j = 0; j < len; j++)
      data[j] = progmem_read_byte(&table[i++]);
    this->command_(cmd, data, len);
  }
}

void GeekMagicFrame::tune_panel(uint8_t vcom, uint8_t vrh, bool ips_gamma) {
  if (this->pool_ == nullptr)  // not set up yet
    return;
  this->command_(0xBB, &vcom, 1);
  this->command_(0xC3, &vrh, 1);
  if (ips_gamma) {
    this->send_table_(IPS_GAMMA, sizeof(IPS_GAMMA));
  } else {
    this->send_table_(STOCK_GAMMA, sizeof(STOCK_GAMMA));
  }
  ESP_LOGI(TAG, "Panel: VCOM 0x%02X, VRH 0x%02X, %s gamma", vcom, vrh, ips_gamma ? "IPS" : "stock");
}

void GeekMagicFrame::init_panel_() {
  this->dc_->setup();
  this->dc_->digital_write(true);
  this->reset_->setup();
  this->spi_setup();
  this->reset_->digital_write(true);
  delay(5);
  this->reset_->digital_write(false);
  delay(20);
  this->reset_->digital_write(true);
  delay(150);
  this->command_(0x11);  // sleep out
  delay(120);
  this->send_table_(INIT, sizeof(INIT));
  this->send_table_(STOCK_GAMMA, sizeof(STOCK_GAMMA));
  uint8_t madctl = this->bgr_ ? 0x08 : 0x00;
  this->command_(0x36, &madctl, 1);
  this->command_(this->invert_ ? 0x21 : 0x20);
  this->command_(0x13);  // normal mode
  this->command_(0x29);  // display on
}

void GeekMagicFrame::draw_block_(int x, int y, int w, int h, const uint8_t *pixels) {
  if (x < 0 || y < 0 || x + w > SIZE || y + h > SIZE)
    return;
  const uint8_t cols[4] = {0, (uint8_t) x, 0, (uint8_t) (x + w - 1)};
  const uint8_t rows[4] = {0, (uint8_t) y, 0, (uint8_t) (y + h - 1)};
  this->command_(0x2A, cols, 4);
  this->command_(0x2B, rows, 4);
  this->command_(0x2C, pixels, (size_t) w * h * 3);
}

void GeekMagicFrame::fill_(uint32_t color) {
  uint8_t row[SIZE * 3];
  for (int i = 0; i < SIZE; i++) {
    row[i * 3] = color >> 16;
    row[i * 3 + 1] = color >> 8;
    row[i * 3 + 2] = color;
  }
  for (int y = 0; y < SIZE; y++)
    this->draw_block_(0, y, SIZE, 1, row);
}

// 5x7 glyphs, one byte per column, lowest bit on top: only what the status page needs.
static const char GLYPH_CHARS[] = "0123456789.WiFHA-";
static const uint8_t GLYPHS[][5] PROGMEM = {
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, {0x00, 0x42, 0x7F, 0x40, 0x00}, {0x42, 0x61, 0x51, 0x49, 0x46},
    {0x21, 0x41, 0x45, 0x4B, 0x31}, {0x18, 0x14, 0x12, 0x7F, 0x10}, {0x27, 0x45, 0x45, 0x45, 0x39},
    {0x3C, 0x4A, 0x49, 0x49, 0x30}, {0x01, 0x71, 0x09, 0x05, 0x03}, {0x36, 0x49, 0x49, 0x49, 0x36},
    {0x06, 0x49, 0x49, 0x29, 0x1E}, {0x00, 0x60, 0x60, 0x00, 0x00}, {0x3F, 0x40, 0x38, 0x40, 0x3F},
    {0x00, 0x44, 0x7D, 0x40, 0x00}, {0x7F, 0x09, 0x09, 0x09, 0x01}, {0x7F, 0x08, 0x08, 0x08, 0x7F},
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, {0x08, 0x08, 0x08, 0x08, 0x08},
};

void GeekMagicFrame::draw_text_(int y, int scale, const char *text, uint32_t color) {
  uint8_t dot[4 * 4 * 3];
  scale = std::min(scale, 4);
  for (int i = 0; i < scale * scale; i++) {
    dot[i * 3] = color >> 16;
    dot[i * 3 + 1] = color >> 8;
    dot[i * 3 + 2] = color;
  }
  int x = (SIZE - (int) strlen(text) * 6 * scale) / 2;
  for (; *text != 0; text++, x += 6 * scale) {
    const char *found = strchr(GLYPH_CHARS, *text);
    if (found == nullptr)
      continue;
    for (int col = 0; col < 5; col++) {
      uint8_t bits = progmem_read_byte(&GLYPHS[found - GLYPH_CHARS][col]);
      for (int row = 0; row < 7; row++) {
        if (bits & (1 << row))
          this->draw_block_(x + col * scale, y + row * scale, scale, scale, dot);
      }
    }
  }
}

// Shown until the first frame: "WiFi -" while connecting, then the address to add in HA.
void GeekMagicFrame::draw_status_() {
  IPAddress ip = WiFi.localIP();
  this->shown_ip_ = (uint32_t) ip;
  this->status_drawn_ = true;
  this->fill_(0x000000);
  if (this->shown_ip_ == 0) {
    this->draw_text_(106, 4, "WiFi -", 0xFFA500);
    return;
  }
  char text[16];
  snprintf(text, sizeof(text), "%u.%u.%u.%u", ip[0], ip[1], ip[2], ip[3]);
  this->draw_text_(70, 4, "HA", 0x00FFFF);
  this->draw_text_(120, 2, text, 0xFFFFFF);
}

}  // namespace geekmagic_frame
}  // namespace esphome
