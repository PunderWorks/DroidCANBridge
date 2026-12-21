// device_uart.h
// The device UART: USART1 on PB7 (RX, pad 1) and PB6 (TX, pad 20), behind
// J_UART's level shifting. Both the UartIo the pump reads and writes and the
// UartDriver that UartConfig reopens at a new baud rate or format.
#pragma once

#include "core/uart_config.h"
#include "core/uart_pump.h"

namespace dcb {

class DeviceUart : public UartIo, public UartDriver {
public:
  // UartDriver: (re)opens USART1, then makes TX open-drain with no pulls.
  void open(uint32_t baud, uint8_t format) override;

  // UartIo.
  uint16_t read(uint8_t *out, uint16_t max) override;
  uint16_t writable() override;
  void write(const uint8_t *data, uint16_t len) override;
};

}  // namespace dcb
