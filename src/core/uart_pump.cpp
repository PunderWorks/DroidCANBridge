// uart_pump.cpp -- see uart_pump.h.
#include "core/uart_pump.h"

namespace dcb {

void UartPump::service(uint32_t nowMs) {
  uint8_t buf[kChunk];

  // Device to host. The port counts bytes it can't keep (no host yet, or a
  // full buffer), so read them anyway: holding them in the UART would only
  // overrun it.
  uint16_t n = fUart.read(buf, sizeof(buf));
  if (n) fPort.onUartRx(buf, n, nowMs);

  // Host to device, never more than the UART can take now.
  uint16_t room = fUart.writable();
  if (room > sizeof(buf)) room = sizeof(buf);
  if (room) {
    n = fPort.nextUartTx(buf, room);
    if (n) fUart.write(buf, n);
  }
}

}  // namespace dcb
