// uart_config.h
// The device UART's settings: which baud rates and formats the bridge
// accepts, and the punder_can::UartControl that applies a host's Configure
// request through a thin hardware driver.
#pragma once

#include <stdint.h>

#include <punder_can/serial_bridge.h>

namespace dcb {

// USART1 at 48 MHz with 16x oversampling and no prescaler: BRR = 48 MHz /
// baud must fit 16 bits (>= 733 baud) and be at least 16 (<= 3 Mbaud). The
// range is narrower than that, to what droid devices use and the level
// shifter's edges carry (the TX pull-up is 1 kOhm, open drain).
constexpr uint32_t kMinBaud = 1200;
constexpr uint32_t kMaxBaud = 1000000;

bool baudOk(uint32_t baud);
bool formatOk(uint8_t format);
// "8N1", "8E1", "8O1", "8N2", or "?" for an unknown format.
const char *formatName(uint8_t format);

// The hardware side: reopens the UART with these (already checked) settings.
class UartDriver {
public:
  virtual ~UartDriver() {}
  virtual void open(uint32_t baud, uint8_t format) = 0;
};

// Applies a host's Configure request. Starts at the profile's settings
// (begin()), keeps the current baud rate for a request of 0, and refuses a
// baud rate outside [kMinBaud, kMaxBaud] without touching the UART.
class UartConfig : public punder_can::UartControl {
public:
  explicit UartConfig(UartDriver &driver) : fDriver(driver) {}

  // Opens the UART at its starting settings. False (and nothing opened) if
  // they are out of range.
  bool begin(uint32_t baud, uint8_t format);

  uint8_t apply(uint32_t baud, uint8_t format, uint32_t *actualBaud) override;

  uint32_t baud() const override { return fBaud; }
  uint8_t format() const override { return fFormat; }

private:
  UartDriver &fDriver;
  uint32_t fBaud = 0;
  uint8_t fFormat = punder_can::serial::kFormat8N1;
};

}  // namespace dcb
