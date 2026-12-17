#ifndef RCUL_PPM_FAST_READ_H
#define RCUL_PPM_FAST_READ_H
#include <Arduino.h>
#include <Rcul.h>
#include "RculPPMFastReadConfig.h"
#if !defined(__AVR__) && !defined(RCUL_PPM_FAST_HOST_TEST)
#error RculPPMFastRead is intended for Arduino AVR boards.
#endif
static_assert(RCUL_PPM_FAST_MAX_CHANNELS >= 1 && RCUL_PPM_FAST_MAX_CHANNELS <= 16, "1..16 channels");
static_assert(RCUL_PPM_FAST_MIN_US > 0 && RCUL_PPM_FAST_MIN_US <= RCUL_PPM_FAST_MAX_US && RCUL_PPM_FAST_MAX_US < RCUL_PPM_FAST_SYNC_US && RCUL_PPM_FAST_SYNC_US < 60000UL, "Invalid CPPM timing limits");
#define RCUL_PPM_FAST_READ_VERSION 1
#define RCUL_PPM_FAST_READ_REVISION 0
#define RCUL_PPM_FAST_READ_PATCH 0

// One CPPM stream per MCU, like the source RculPPMRead library.
// Inspired by RC Navy Cppm / RculPPMRead; AVR implementation rewritten.
class RculPPMFastRead : public Rcul {
public:
  RculPPMFastRead() = default;
  static uint8_t attach(uint8_t pin);
  static void detach();
  static void trackChId(uint8_t ch); // 1..MAX; also RCUL_NO_CH fallback
  static uint8_t detectedChannelNb();
  static uint16_t width_us(uint8_t ch);
  static uint16_t cppmPeriod_us();
  static uint16_t ppmPeriod_us() { return cppmPeriod_us(); }
  static uint8_t isSynchro(uint8_t client = 7);
  static uint8_t available(uint8_t client = 7) { return isSynchro(client); }
  static bool signalPresent(uint16_t timeoutMs = 100);
  static void rcChannelCollectorIsr();
  uint8_t RculIsSynchro(uint8_t client = RCUL_DEFAULT_CLIENT_IDX) override;
  uint16_t RculGetWidth_us(uint8_t ch) override;
  void RculSetWidth_us(uint16_t width, uint8_t ch = RCUL_NO_CH) override;
};
#endif
