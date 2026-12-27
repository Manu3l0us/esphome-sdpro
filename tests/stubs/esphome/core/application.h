#pragma once
#include <cstdio>
namespace esphome { struct Application { void feed_wdt() {} void safe_reboot() { puts("REBOOT"); fflush(stdout); } }; inline Application App; }
