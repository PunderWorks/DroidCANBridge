// can_timing.h
// The bridge's classic CAN bit timing, the clock it runs from, and how the
// FDCAN controller's flags map onto PunderCAN's BusMonitor states.
//
// The PunderWorks bus is classic CAN 2.0B, 29-bit IDs, 1 Mbit/s, sample point
// 80 % (PunderCAN docs/design.md, "Bit timing"). The FDCAN's kernel clock is
// one of two:
//  - the 20 MHz HSE crystal (V1.1 boards): prescaler 1, 1 + 15 + 4 = 20 time
//    quanta, exactly 80 %, the same as Amidala's ESP32 timing;
//  - the internal HSI48 RC oscillator (V1.0 boards, or a V1.1 whose crystal
//    doesn't start): prescaler 2, 1 + 18 + 5 = 24 quanta, 79.2 %, the nearest
//    48 MHz gets. HSI48's trim and temperature drift leave little margin when
//    warm (PCB/README.md, Decisions), which is why V1.1 has the crystal.
#pragma once

#include <stdint.h>

#include <punder_can/bus_monitor.h>

namespace dcb {

struct BitTiming {
  uint16_t prescaler;  // kernel clock periods per time quantum
  uint8_t tseg1;       // time quanta before the sample point (after sync)
  uint8_t tseg2;       // time quanta after it
  uint8_t sjw;         // resynchronization jump width
};

constexpr uint32_t quantaPerBit(const BitTiming &t) { return 1u + t.tseg1 + t.tseg2; }
constexpr uint32_t bitRate(uint32_t clockHz, const BitTiming &t) {
  return clockHz / (t.prescaler * quantaPerBit(t));
}
// Sample point in tenths of a percent (792 = 79.2 %).
constexpr uint32_t samplePointPermille(const BitTiming &t) {
  return (1000u * (1u + t.tseg1) + quantaPerBit(t) / 2) / quantaPerBit(t);
}

enum class CanClock : uint8_t { kHsi48, kHse };

struct CanClockPlan {
  CanClock source;
  uint32_t clockHz;
  BitTiming timing;
};

constexpr uint32_t kHseHz = 20000000;  // Y1, ECS-200-12-33-AGN-TR
constexpr uint32_t kHsi48Hz = 48000000;
constexpr CanClockPlan kHsePlan = {CanClock::kHse, kHseHz, {1, 15, 4, 3}};
constexpr CanClockPlan kHsi48Plan = {CanClock::kHsi48, kHsi48Hz, {2, 18, 5, 4}};

// How long to wait for the crystal before falling back to HSI48. DS14720
// Table 39 gives 2 ms typical start-up (8 MHz); this allows for a slow part
// and costs a V1.0 board, which has no crystal, this much at every boot.
constexpr uint32_t kHseStartTimeoutMs = 50;

// The clock and timing to run the bus from: the crystal when it started.
constexpr const CanClockPlan &canClockPlan(bool hseRunning) { return hseRunning ? kHsePlan : kHsi48Plan; }

// The board's hardware minor version, inferred from the clock: only V1.1 has
// a crystal. A V1.1 whose crystal fails reports itself as 1.0, which is how
// it behaves.
constexpr uint8_t boardHwMinor(CanClock source) { return source == CanClock::kHse ? 1 : 0; }

// For the status line: "hse" or "hsi48".
const char *canClockName(CanClock source);

// The controller's state from FDCAN_PSR.BO (bus-off) and FDCAN_CCCR.INIT.
// The FDCAN sets INIT itself on bus-off and waits for software to clear it;
// clearing INIT starts the 129 x 11 recessive-bit recovery, which ends with
// BO clearing. INIT set with no bus-off means stopped, which BusMonitor
// treats as "restart me" only after a bus-off.
punder_can::ControllerStatus::State fdcanState(bool busOff, bool init);

}  // namespace dcb
