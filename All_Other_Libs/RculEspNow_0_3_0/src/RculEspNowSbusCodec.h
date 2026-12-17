#pragma once

#include <stdint.h>

#include "RculEspNowTypes.h"

namespace RculEspNow {

// Conversion commune utilisee par le maitre, quelle que soit la source RcBusRx.
uint16_t microsecondsToSbus(uint16_t microseconds);

// Construit une trame SBUS standard : 16 voies 11 bits, drapeaux et octet final.
void packSbus25(uint8_t output[SBUS_FRAME_SIZE], const uint16_t channels[16],
                bool frameLost = false, bool failsafe = false);

// Raccourci pour convertir directement les 16 voies RcBusRx exprimees en us.
void microsecondsToSbus25(uint8_t output[SBUS_FRAME_SIZE],
                          const uint16_t channelsUs[16], bool frameLost = false,
                          bool failsafe = false);

} // namespace RculEspNow
