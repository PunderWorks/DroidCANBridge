// can_timing.cpp -- see can_timing.h.
#include "core/can_timing.h"

namespace dcb {

using State = punder_can::ControllerStatus::State;

static_assert(bitRate(kHsePlan.clockHz, kHsePlan.timing) == 1000000, "the bus runs at 1 Mbit/s");
static_assert(bitRate(kHsi48Plan.clockHz, kHsi48Plan.timing) == 1000000, "the bus runs at 1 Mbit/s");
static_assert(samplePointPermille(kHsePlan.timing) == 800, "the crystal gives the bus's 80 % exactly");

const char *canClockName(CanClock source) { return source == CanClock::kHse ? "hse" : "hsi48"; }

State fdcanState(bool busOff, bool init) {
  if (busOff) return init ? State::kBusOff : State::kRecovering;
  return init ? State::kStopped : State::kRunning;
}

}  // namespace dcb
