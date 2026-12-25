// status_line.h
// The one-line status the bridge prints on the FTDI header (the board has no
// LEDs): who it is, what it's bridging, its host, and the counters that say
// whether bytes are getting through.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <punder_can/bus_monitor.h>
#include <punder_can/serial_bridge.h>

namespace dcb {

struct StatusSnapshot {
  uint32_t uptimeS = 0;
  uint8_t nodeId = 0;
  const char *label = "";
  const char *profile = "";
  uint32_t baud = 0;
  uint8_t format = 0;
  uint8_t host = 0;                  // 0: none
  const char *busState = "";
  const char *canClock = "";         // canClockName(): "hse" or "hsi48"
  punder_can::BusStats bus;
  punder_can::SerialBridgePort::Stats port;
  uint32_t rxDropped = 0;            // frames lost between interrupt and loop
  uint16_t poolUsed = 0;
  uint16_t poolPeak = 0;
  uint16_t poolCapacity = 0;
  const char *settings = "";         // settingsStatusName()
  bool watchdogReset = false;        // the last reset was the watchdog
};

// Writes one line (no newline) into `out`; returns its length, truncated to
// cap - 1. Always NUL-terminates when cap > 0.
size_t formatStatus(char *out, size_t cap, const StatusSnapshot &s);

}  // namespace dcb
