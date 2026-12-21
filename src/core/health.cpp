// health.cpp -- see health.h.
#include "core/health.h"

namespace dcb {

uint8_t bridgeHealth(bool offBus, bool settingsOk, bool watchdogReset, uint32_t uptimeMs) {
  if (offBus) return 2;
  if (!settingsOk || (watchdogReset && uptimeMs < kWatchdogWarningMs)) return 1;
  return 0;
}

}  // namespace dcb
