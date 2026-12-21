// frame_ring.h
// A fixed ring of received CAN frames between the FDCAN interrupt (the only
// producer) and the main loop (the only consumer). The controller's own RX
// FIFO holds 3 frames, about 400 us at 1 Mbit/s, which a loop busy with the
// UART or a status line could miss; the interrupt empties it into this ring
// at once.
//
// Single producer, single consumer, single core: the producer writes only
// fHead and the consumer only fTail, each after its slot is complete, so no
// lock is needed. Indices are 8-bit and wrap naturally; Capacity must be a
// power of two no larger than 128.
#pragma once

#include <stdint.h>

#include <canard.h>

namespace dcb {

template <uint8_t Capacity>
class FrameRing {
  static_assert(Capacity >= 2 && Capacity <= 128 && (Capacity & (Capacity - 1)) == 0,
                "Capacity must be a power of two, 2-128");

public:
  // Producer (interrupt). False, counting the frame as dropped, when full.
  bool push(const CanardCANFrame &f) {
    uint8_t head = fHead;
    if ((uint8_t)(head - fTail) >= Capacity) {
      fDropped = fDropped + 1;
      return false;
    }
    fFrames[head & (Capacity - 1)] = f;
    fHead = head + 1;
    return true;
  }

  // Consumer (loop). False when empty.
  bool pop(CanardCANFrame *out) {
    uint8_t tail = fTail;
    if (tail == fHead) return false;
    *out = fFrames[tail & (Capacity - 1)];
    fTail = tail + 1;
    return true;
  }

  uint8_t size() const { return (uint8_t)(fHead - fTail); }
  uint32_t dropped() const { return fDropped; }

private:
  CanardCANFrame fFrames[Capacity];
  volatile uint8_t fHead = 0;
  volatile uint8_t fTail = 0;
  volatile uint32_t fDropped = 0;
};

}  // namespace dcb
