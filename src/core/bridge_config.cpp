// bridge_config.cpp -- see bridge_config.h.
#include "core/bridge_config.h"

#include "core/profiles.h"

namespace dcb {

bool nodeIdOk(uint8_t id) { return id >= kBridgeNodeIdMin && id <= kBridgeNodeIdMax; }

void setLabel(char *out, const char *in) {
  size_t i = 0;
  if (in) {
    for (; i < kLabelMax && in[i]; i++) {
      char c = in[i];
      out[i] = (c >= 0x20 && c <= 0x7E) ? c : '_';
    }
  }
  out[i] = 0;
}

void startingUart(const BridgeConfig &c, uint32_t *baud, uint8_t *format) {
  const Profile *p = findProfile(c.profile);
  if (p && p->id != ProfileId::kCustom) {
    *baud = p->baud;
    *format = p->format;
  } else {
    *baud = c.baud;
    *format = c.format;
  }
}

}  // namespace dcb
