// uart_config.cpp -- see uart_config.h.
#include "core/uart_config.h"

namespace dcb {

using namespace punder_can::serial;

bool baudOk(uint32_t baud) { return baud >= kMinBaud && baud <= kMaxBaud; }

bool formatOk(uint8_t format) { return format <= kFormat8N2; }

const char *formatName(uint8_t format) {
  switch (format) {
  case kFormat8N1: return "8N1";
  case kFormat8E1: return "8E1";
  case kFormat8O1: return "8O1";
  case kFormat8N2: return "8N2";
  default: return "?";
  }
}

bool UartConfig::begin(uint32_t baud, uint8_t format) {
  if (!baudOk(baud) || !formatOk(format)) return false;
  fDriver.open(baud, format);
  fBaud = baud;
  fFormat = format;
  return true;
}

uint8_t UartConfig::apply(uint32_t baud, uint8_t format, uint32_t *actualBaud) {
  uint32_t want = baud ? baud : fBaud;
  if (!baudOk(want)) {
    *actualBaud = fBaud;
    return kResultBadBaud;
  }
  if (want != fBaud || format != fFormat) fDriver.open(want, format);
  fBaud = want;
  fFormat = format;
  *actualBaud = fBaud;
  return kResultOk;
}

}  // namespace dcb
