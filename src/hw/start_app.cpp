// start_app.cpp -- see start_app.h.
#include "hw/start_app.h"

#include <Arduino.h>

#include "core/memory_map.h"

namespace dcb {

void startApp() {
  SysTick->CTRL = 0;
  SysTick->VAL = 0;
  NVIC->ICER[0] = 0xFFFFFFFFu;  // M0+: one register covers every IRQ
  NVIC->ICPR[0] = 0xFFFFFFFFu;
  const uint32_t *vectors = (const uint32_t *)kAppAddress;
  void (*reset)(void) = (void (*)(void))vectors[1];
  SCB->VTOR = kAppAddress;
  __set_MSP(vectors[0]);
  __DSB();
  __ISB();
  reset();
  for (;;) {
  }
}

}  // namespace dcb
