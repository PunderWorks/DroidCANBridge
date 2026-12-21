// uart_pump.h
// Moves bytes between the device UART and a SerialBridgePort, every loop:
// what the device sent goes to the port (and on to the host over CAN), and
// the host's bytes go to the UART only as fast as its TX buffer takes them,
// so the bridge never blocks on a slow device.
#pragma once

#include <stdint.h>

#include <punder_can/serial_bridge.h>

namespace dcb {

// The UART as the pump sees it. Every call is non-blocking.
class UartIo {
public:
  virtual ~UartIo() {}
  // Up to `max` received bytes into `out`; returns the count.
  virtual uint16_t read(uint8_t *out, uint16_t max) = 0;
  // Bytes the TX buffer can take now without blocking.
  virtual uint16_t writable() = 0;
  // Queues `len` bytes (at most writable()) for sending.
  virtual void write(const uint8_t *data, uint16_t len) = 0;
};

class UartPump {
public:
  // Bytes moved per direction per call: small enough to keep the loop short.
  static constexpr uint16_t kChunk = 32;

  UartPump(UartIo &uart, punder_can::SerialBridgePort &port) : fUart(uart), fPort(port) {}

  // One pass each way. Call every loop.
  void service(uint32_t nowMs);

private:
  UartIo &fUart;
  punder_can::SerialBridgePort &fPort;
};

}  // namespace dcb
