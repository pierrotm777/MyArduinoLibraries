#include "RculEspNowSbusCodec.h"

#include <string.h>

namespace RculEspNow {

uint16_t microsecondsToSbus(uint16_t microseconds) {
  // Les valeurs invalides de RcBusRx sont remplacees par une position sure.
  if (microseconds < 800) microseconds = 1000;
  if (microseconds > 2200) microseconds = 2000;

  int32_t value = 172 + ((static_cast<int32_t>(microseconds) - 1000) * 1639) / 1000;
  if (value < 0) value = 0;
  if (value > 2047) value = 2047;
  return static_cast<uint16_t>(value);
}

void packSbus25(uint8_t output[SBUS_FRAME_SIZE], const uint16_t channels[16],
                bool frameLost, bool failsafe) {
  if (!output || !channels) return;
  memset(output, 0, SBUS_FRAME_SIZE);
  output[0] = 0x0F;

  uint32_t bitPosition = 0;
  for (uint8_t channel = 0; channel < 16; ++channel) {
    const uint16_t value = channels[channel] & 0x07FF;
    for (uint8_t bit = 0; bit < 11; ++bit) {
      if (value & (1u << bit)) {
        const uint32_t position = bitPosition + bit;
        output[1 + (position >> 3)] |= static_cast<uint8_t>(1u << (position & 7));
      }
    }
    bitPosition += 11;
  }

  if (frameLost) output[23] |= 1u << 2;
  if (failsafe) output[23] |= 1u << 3;
  output[24] = 0x00;
}

void microsecondsToSbus25(uint8_t output[SBUS_FRAME_SIZE],
                          const uint16_t channelsUs[16], bool frameLost,
                          bool failsafe) {
  if (!output || !channelsUs) return;
  uint16_t channels[16];
  for (uint8_t i = 0; i < 16; ++i) channels[i] = microsecondsToSbus(channelsUs[i]);
  packSbus25(output, channels, frameLost, failsafe);
}

} // namespace RculEspNow
