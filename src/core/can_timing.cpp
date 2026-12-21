// can_timing.cpp -- see can_timing.h.
#include "core/can_timing.h"

namespace dcb {

using State = punder_can::ControllerStatus::State;

static_assert(bitRate(kFdcanClockHz, kNominalTiming) == 1000000, "the bus runs at 1 Mbit/s");

State fdcanState(bool busOff, bool init) {
  if (busOff) return init ? State::kBusOff : State::kRecovering;
  return init ? State::kStopped : State::kRunning;
}

}  // namespace dcb
