// Host stand-ins for the ESP8266 WiFi classes, over POSIX sockets.
#pragma once
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstdint>
#include <memory>
struct EspClass {
  uint32_t heap{40000};
  uint32_t getFreeHeap() { return heap; }
  uint32_t getMaxFreeBlockSize() { return heap; }
};
inline EspClass ESP;
struct IPAddress {
  uint32_t v; operator uint32_t() const { return v; }
  uint8_t operator[](int i) const { return v >> (8 * i); }
};
struct WiFiClass { IPAddress localIP() { return {0x0100007F}; } };
inline WiFiClass WiFi;
class WiFiClient {
  struct Fd { int fd; ~Fd() { close(fd); } };
  std::shared_ptr<Fd> s_;
 public:
  WiFiClient() = default;
  explicit WiFiClient(int fd) : s_(new Fd{fd}) {}
  explicit operator bool() const { return (bool) s_; }
  int available() { int n = 0; if (s_) ioctl(s_->fd, FIONREAD, &n); return n; }
  bool connected() {
    if (!s_) return false;
    char c; int r = recv(s_->fd, &c, 1, MSG_PEEK | MSG_DONTWAIT);
    return r > 0 || (r < 0 && (errno == EAGAIN || errno == EWOULDBLOCK));
  }
  int read() { uint8_t c; return read(&c, 1) == 1 ? c : -1; }
  int read(uint8_t *b, size_t n) { return recv(s_->fd, b, n, MSG_DONTWAIT); }
  size_t write(const uint8_t *b, size_t n) { return send(s_->fd, b, n, MSG_NOSIGNAL); }
  void flush() {}
  void stop() { s_.reset(); }
  void abort() { if (s_) { linger l{1, 0}; setsockopt(s_->fd, SOL_SOCKET, SO_LINGER, &l, sizeof(l)); } s_.reset(); }
};
class WiFiServer {
  int fd_{-1}; uint16_t port_;
 public:
  explicit WiFiServer(uint16_t p) : port_(p) {}
  void begin() {
    fd_ = socket(AF_INET, SOCK_STREAM, 0); int on = 1;
    setsockopt(fd_, SOL_SOCKET, SO_REUSEADDR, &on, sizeof(on));
    sockaddr_in a{}; a.sin_family = AF_INET; a.sin_port = htons(port_); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd_, (sockaddr *) &a, sizeof(a)) || listen(fd_, 5)) { perror("bind"); _exit(1); }
    fcntl(fd_, F_SETFL, O_NONBLOCK);
  }
  void setNoDelay(bool) {}
  void close() {}  // the queue stays readable, as on the ESP8266
  bool hasClient() { pollfd p{fd_, POLLIN, 0}; return poll(&p, 1, 0) > 0; }
  WiFiClient accept() { int c = ::accept(fd_, nullptr, nullptr); return c < 0 ? WiFiClient() : WiFiClient(c); }
};
