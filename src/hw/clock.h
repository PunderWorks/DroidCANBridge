// clock.h
// The board's clocks. SystemClock_Config() (clock.cpp) runs SYSCLK, HCLK and
// PCLK from HSI48 on every board revision. The HSE crystal, fitted from V1.1,
// clocks only FDCAN; which clock and bit timing the bus uses is decided in
// core/can_timing.h.
#pragma once

#include <stdint.h>

namespace dcb {

// Starts the HSE oscillator on PC14/PC15 and waits up to `timeoutMs` for it
// to be ready. True once it runs; then the clock security system watches it,
// and resets the chip if it stops, so the next boot falls back to HSI48.
// False (and the oscillator off again, pins back to analog) when it doesn't
// start: a V1.0 board, which has no crystal, or a faulty one. Safe to call
// again: true at once if it is already running (the bootloader started it).
bool hseStart(uint32_t timeoutMs);

}  // namespace dcb
