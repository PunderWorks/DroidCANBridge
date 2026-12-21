// health.h
// The bridge's NodeStatus health, and the watchdog that resets it if the
// firmware stops running its loop.
#pragma once

#include <stdint.h>

namespace dcb {

// The independent watchdog (LSI-clocked, so it runs even if the main clock
// stops): the loop must feed it at least this often, or the chip resets. The
// longest stalls are a 2 KB page erase (40 ms max) and the bootloader's
// image check at reset (well under 1 s), so 2 s never trips in normal use.
// The LSI is 32 kHz nominal and varies a few percent, which this ignores.
constexpr uint32_t kWatchdogTimeoutMs = 2000;
constexpr uint32_t kLsiHz = 32000;

// The IWDG's prescaler code (divider 4 << code, 0-6) and reload value (at
// most 4095) for a timeout: the smallest divider that fits, so the timeout is
// as exact as the 12-bit counter allows. Longer than the IWDG can count
// (32.768 s at 32 kHz) gives the longest it can.
struct WatchdogSetting {
  uint8_t prescaler;
  uint16_t reload;
};

constexpr WatchdogSetting watchdogSetting(uint32_t timeoutMs, uint32_t lsiHz) {
  uint32_t ticks = 0;
  uint8_t code = 0;
  for (; code <= 6; code++) {
    ticks = timeoutMs * (lsiHz / 1000) / (4u << code);
    if (ticks <= 4096) break;
  }
  if (code > 6) return WatchdogSetting{6, 4095};
  return WatchdogSetting{code, (uint16_t)(ticks ? ticks - 1 : 0)};
}

// The timeout a setting gives, in ms.
constexpr uint32_t watchdogTimeoutMs(WatchdogSetting w, uint32_t lsiHz) {
  return (uint32_t)(w.reload + 1) * (4u << w.prescaler) / (lsiHz / 1000);
}

constexpr WatchdogSetting kWatchdogSetting = watchdogSetting(kWatchdogTimeoutMs, kLsiHz);
static_assert(watchdogTimeoutMs(kWatchdogSetting, kLsiHz) == kWatchdogTimeoutMs, "exact at 32 kHz");

// After a watchdog reset the bridge reports HEALTH_WARNING this long, so the
// restart shows in Amidala and not just in its uptime.
constexpr uint32_t kWatchdogWarningMs = 60000;

// uavcan.protocol.NodeStatus health: ERROR (2) off the bus; WARNING (1) on
// default settings or within kWatchdogWarningMs of a watchdog reset; OK (0).
uint8_t bridgeHealth(bool offBus, bool settingsOk, bool watchdogReset, uint32_t uptimeMs);

}  // namespace dcb
