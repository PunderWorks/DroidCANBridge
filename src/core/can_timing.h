// can_timing.h
// The bridge's classic CAN bit timing, and how the FDCAN controller's flags
// map onto PunderCAN's BusMonitor states.
//
// The PunderWorks bus is classic CAN 2.0B, 29-bit IDs, 1 Mbit/s, sample point
// 80 % (PunderCAN docs/design.md, "Bit timing"). The STM32C092's FDCAN runs
// in classic mode from a 48 MHz kernel clock; the nearest it gets to 80 % is
// 79.2 %: prescaler 2, 1 + 18 + 5 = 24 time quanta.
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

constexpr uint32_t kFdcanClockHz = 48000000;
constexpr BitTiming kNominalTiming = {2, 18, 5, 4};

constexpr uint32_t quantaPerBit(const BitTiming &t) { return 1u + t.tseg1 + t.tseg2; }
constexpr uint32_t bitRate(uint32_t clockHz, const BitTiming &t) {
  return clockHz / (t.prescaler * quantaPerBit(t));
}
// Sample point in tenths of a percent (792 = 79.2 %).
constexpr uint32_t samplePointPermille(const BitTiming &t) {
  return (1000u * (1u + t.tseg1) + quantaPerBit(t) / 2) / quantaPerBit(t);
}

// The controller's state from FDCAN_PSR.BO (bus-off) and FDCAN_CCCR.INIT.
// The FDCAN sets INIT itself on bus-off and waits for software to clear it;
// clearing INIT starts the 129 x 11 recessive-bit recovery, which ends with
// BO clearing. INIT set with no bus-off means stopped, which BusMonitor
// treats as "restart me" only after a bus-off.
punder_can::ControllerStatus::State fdcanState(bool busOff, bool init);

}  // namespace dcb
