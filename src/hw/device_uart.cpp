// device_uart.cpp -- see device_uart.h.
#include "hw/device_uart.h"

#include <Arduino.h>

namespace dcb {

namespace {
Uart gUart(PB7, PB6);  // RX, TX: USART1 (AF0)
bool gOpen = false;

uint16_t arduinoConfig(uint8_t format) {
  switch (format) {
  case punder_can::serial::kFormat8E1: return SERIAL_8E1;
  case punder_can::serial::kFormat8O1: return SERIAL_8O1;
  case punder_can::serial::kFormat8N2: return SERIAL_8N2;
  default: return SERIAL_8N1;
  }
}
}  // namespace

void DeviceUart::open(uint32_t baud, uint8_t format) {
  if (gOpen) gUart.end();
  gUart.begin(baud, arduinoConfig(format));
  gOpen = true;

  // The variant's pin map gives both pins a pull-up. PB6 drives the device's
  // RX through R_TXPU to the J_VIO rail (3.3 or 5 V): it must be open-drain
  // with its internal pulls off to tolerate more than 4 V (DS14720 Table 21
  // note 2). PB7 has its own pull-up on the board (R_RXPU).
  GPIOB->OTYPER |= GPIO_OTYPER_OT6;
  GPIOB->PUPDR &= ~(GPIO_PUPDR_PUPD6 | GPIO_PUPDR_PUPD7);
}

uint16_t DeviceUart::read(uint8_t *out, uint16_t max) {
  uint16_t n = 0;
  while (n < max && gUart.available() > 0) out[n++] = (uint8_t)gUart.read();
  return n;
}

uint16_t DeviceUart::writable() {
  int n = gUart.availableForWrite();
  return n > 0 ? (uint16_t)n : 0;
}

void DeviceUart::write(const uint8_t *data, uint16_t len) { gUart.write(data, len); }

}  // namespace dcb
