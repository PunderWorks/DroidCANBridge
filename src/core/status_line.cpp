// status_line.cpp -- see status_line.h.
#include "core/status_line.h"

#include <inttypes.h>
#include <stdio.h>

#include "core/uart_config.h"

namespace dcb {

size_t formatStatus(char *out, size_t cap, const StatusSnapshot &s) {
  if (!cap) return 0;
  char host[8];
  if (s.host) {
    snprintf(host, sizeof(host), "%u", (unsigned)s.host);
  } else {
    snprintf(host, sizeof(host), "none");
  }
  int n = snprintf(out, cap,
                   "[%" PRIu32 "s] node %u \"%s\" %s %" PRIu32 " %s | host %s | bus %s clk %s tec %" PRIu32
                   " rec %" PRIu32 " off %" PRIu32 " | to host %" PRIu32 " to dev %" PRIu32 " lost %" PRIu32
                   " overrun %" PRIu32 " dropped %" PRIu32 " | rx drop %" PRIu32 " | pool %u/%u peak %u | settings %s%s",
                   s.uptimeS, (unsigned)s.nodeId, s.label, s.profile, s.baud, formatName(s.format), host,
                   s.busState, s.canClock, s.bus.tec, s.bus.rec, s.bus.busOff, s.port.fromDevice, s.port.toDevice,
                   s.port.lost, s.port.overrun, s.port.noHost + s.port.rxFull, s.rxDropped + s.bus.rxOverrun,
                   (unsigned)s.poolUsed, (unsigned)s.poolCapacity, (unsigned)s.poolPeak, s.settings,
                   s.watchdogReset ? " | reset by watchdog" : "");
  if (n < 0) {
    out[0] = 0;
    return 0;
  }
  return (size_t)n < cap ? (size_t)n : cap - 1;
}

}  // namespace dcb
