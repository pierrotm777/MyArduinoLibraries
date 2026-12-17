#pragma once
#include <stdint.h>

// Source-frame clock. Events are numbered 1..intervals; the final event
// belongs to the cycle that just ended. No allocation or wall clock here.
struct TdgClock {
  uint64_t phase = 0;
  uint64_t length = 0;
  uint8_t intervals = 8;
  bool wrapped = true;
  uint64_t boundaries[20] = {};
  void reset(uint32_t frames, uint8_t count) {
    wrapped = true; phase = 0; length = uint64_t(frames) << 16;
    intervals = count < 1 ? 1 : (count > 20 ? 20 : count);
    for (uint8_t n = 1; n <= intervals; ++n) boundaries[n-1] = length * n / intervals;
  }
  uint32_t advance(uint32_t step) {
    if (!length) return 0;
    wrapped = false;
    uint32_t events = 0;
    uint64_t left = step;
    while (left) {
      const uint64_t end = left < length - phase ? phase + left : length;
      for (uint8_t n = 1; n <= intervals; ++n) {
        const uint64_t boundary = boundaries[n-1];
        if (phase < boundary && end >= boundary) events |= uint32_t(1) << (n - 1);
      }
      left -= end - phase;
      if (end == length) wrapped = true;
      phase = end == length ? 0 : end;
    }
    return events;
  }
};
