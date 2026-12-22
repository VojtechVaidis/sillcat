#include "boot.h"
#include <Arduino.h>
#include "logic.h"

// Bootloader update commands use the first 32 blocks of user RTC memory.
static const uint32_t RTC_BLOCK = 32;

static void save(BootRecord r) {
  ESP.rtcUserMemoryWrite(RTC_BLOCK, reinterpret_cast<uint32_t*>(&r), sizeof(r));
}

bool bootRegister() {
  BootRecord r{};
  ESP.rtcUserMemoryRead(RTC_BLOCK, reinterpret_cast<uint32_t*>(&r), sizeof(r));
  const bool recovery = registerBoot(r);
  save(r);
  return recovery;
}

void bootHealthy() { save(BootRecord{}); }

void restartAfterUpdate() {
  bootHealthy();
  ESP.restart();
}
