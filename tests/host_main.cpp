// Runs the real component on the PC. Port as argument; "SIGUSR1" dumps the screen, "SIGUSR2" makes memory short.
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include "geekmagic_frame.h"
using namespace esphome;
static volatile sig_atomic_t dump, update;
int main(int argc, char **argv) {
  signal(SIGUSR1, [](int) { dump = 1; });
  signal(SIGUSR2, [](int) { ESP.heap = 15000; });  // short of memory: frames are streamed
  signal(SIGHUP, [](int) { update = 1; });  // an OTA update: 1 s without loop(), then the shutdown hook
  light::LightState light; GPIOPin dc, rst;
  geekmagic_frame::GeekMagicFrame f(atoi(argv[1]));
  f.set_light(&light); f.set_dc_pin(&dc); f.set_reset_pin(&rst); f.set_image_tuning(1, 1);
  f.setup();
  while (true) {
    f.loop(); delay(1);
    if (update) { update = 0; delay(1000); f.on_shutdown(); }
    if (dump) { dump = 0; FILE *o = fopen(argv[2], "wb"); fwrite(spi::screen, 1, sizeof(spi::screen), o); fclose(o); rename(argv[2], argv[3]); }
  }
}
