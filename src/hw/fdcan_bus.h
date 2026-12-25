// fdcan_bus.h
// PunderCAN's CanBus over the STM32C092's FDCAN1, in classic CAN mode
// (PA11 RX, PA12 TX to the TCAN334). A thin adapter: the bit timing and the
// state mapping are in core/can_timing.h, bus statistics and bus-off
// recovery decisions in PunderCAN's BusMonitor, and the RX queue in
// core/frame_ring.h, all covered by native tests.
#pragma once

#include <canard.h>
#include <punder_can/bus_monitor.h>
#include <punder_can/types.h>

#include "core/can_timing.h"
#include "core/frame_ring.h"

namespace dcb {

class FdcanBus : public punder_can::CanBus {
public:
  // Starts the controller and its RX interrupt, clocked from the HSE crystal
  // when it starts and from HSI48 otherwise (core/can_timing.h). False if the
  // HAL refuses.
  bool begin();

  // The clock begin() chose. HSI48 until begin() runs.
  CanClock clock() const { return fClock; }

  // Non-blocking; false when the controller's 3-deep TX FIFO is full or the
  // bus is off (the node offers the frame again later).
  bool send(const CanardCANFrame &frame) override;

  // The next received DroneCAN frame, if any.
  bool receive(CanardCANFrame *frame);

  // Reads the controller's state into the BusMonitor and acts on it
  // (bus-off recovery). Call every loop.
  void service(uint32_t nowMs);

  bool offBus() const { return fMonitor.offBus(); }
  const punder_can::BusStats &stats() const { return fMonitor.stats(); }
  const char *stateName() const;
  uint32_t rxDropped() const { return fRx.dropped(); }

  // The FDCAN interrupt (line 0): empties RX FIFO 0 into the ring.
  void onInterrupt();

private:
  FrameRing<32> fRx;
  punder_can::BusMonitor fMonitor;
  punder_can::ControllerStatus::State fState = punder_can::ControllerStatus::State::kStopped;
  volatile uint32_t fFifoLost = 0;
  bool fStarted = false;
  CanClock fClock = CanClock::kHsi48;
};

}  // namespace dcb
