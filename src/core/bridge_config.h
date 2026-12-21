// bridge_config.h
// Who this bridge is on the bus and how its UART starts: node ID, profile,
// the builder's label, and (for the Custom profile) baud rate and format.
// The web installer writes these into the settings page over the FTDI header;
// until it has, the bridge runs on defaultConfig().
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace dcb {

// Node IDs set aside for bridges (PunderCAN register: Amidala 10,
// DroidPowerSense 60 + circuit). Every bridge on a bus needs its own.
constexpr uint8_t kBridgeNodeIdMin = 70;
constexpr uint8_t kBridgeNodeIdMax = 99;
constexpr uint8_t kDefaultNodeId = kBridgeNodeIdMin;

// The builder's name for this bridge, e.g. "dome-front-psi": printable ASCII.
constexpr size_t kLabelMax = 32;

struct BridgeConfig {
  uint8_t nodeId = kDefaultNodeId;
  uint8_t profile = 0;        // ProfileId
  uint32_t baud = 9600;       // used only by the Custom profile
  uint8_t format = 0;         // punder_can::serial::kFormat*, Custom only
  char label[kLabelMax + 1] = {0};
};

bool nodeIdOk(uint8_t id);

// Copies `in` into `out` (kLabelMax + 1 bytes), keeping printable ASCII
// (0x20-0x7E) and stopping at the first NUL or kLabelMax characters.
// Anything else becomes '_', so a label can't break a log line.
void setLabel(char *out, const char *in);

// The UART's starting baud rate and format: the profile's, or the config's
// own for the Custom profile. An unknown profile starts as Custom.
void startingUart(const BridgeConfig &c, uint32_t *baud, uint8_t *format);

}  // namespace dcb
