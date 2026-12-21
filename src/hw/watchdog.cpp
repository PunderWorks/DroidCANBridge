// watchdog.cpp -- see watchdog.h.
#include "hw/watchdog.h"

#include <Arduino.h>

namespace dcb {

namespace {
constexpr uint32_t kKeyStart = 0xCCCC;
constexpr uint32_t kKeyFeed = 0xAAAA;
constexpr uint32_t kKeyUnlock = 0x5555;
}  // namespace

void watchdogStart(WatchdogSetting w) {
  IWDG->KR = kKeyStart;  // starts the LSI too
  IWDG->KR = kKeyUnlock;
  IWDG->PR = w.prescaler;
  IWDG->RLR = w.reload;
  while (IWDG->SR) {
  }  // the registers cross into the LSI domain
  IWDG->KR = kKeyFeed;
}

void watchdogFeed() { IWDG->KR = kKeyFeed; }

bool watchdogCausedReset(bool clear) {
  bool caused = (RCC->CSR2 & RCC_CSR2_IWDGRSTF) != 0;
  if (clear) RCC->CSR2 |= RCC_CSR2_RMVF;
  return caused;
}

}  // namespace dcb
