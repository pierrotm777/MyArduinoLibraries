#include "RculPPMFastRead.h"
#include <util/atomic.h>
#if RCUL_PPM_FAST_PCINT
#include <TinyPinChange.h>
#endif

namespace {
constexpr uint8_t NO_PIN = 255;
constexpr uint8_t MAX_CH = RCUL_PPM_FAST_MAX_CHANNELS;
constexpr uint8_t STORED_CH = RCUL_PPM_FAST_SINGLE_CHANNEL ? 1 : MAX_CH;
constexpr uint8_t BAD_FRAME = 255;
constexpr uint32_t MAX_PERIOD_US = 60000UL;
// Double-buffer: the foreground only sees complete, valid frames.
volatile uint16_t samples[2][STORED_CH];
volatile uint32_t prevEdge, lastSync, lastGood;
volatile uint16_t period;
volatile uint8_t publishedBank, count, pendingCount, flags;
volatile uint8_t haveEdge, haveSync, selectedCh = 1;
volatile uint8_t inputPin = NO_PIN;
#if RCUL_PPM_FAST_PCINT
volatile int8_t virtualPort = -1;
void pcintCallback() {
  if (virtualPort >= 0 && TinyPinChange_RisingEdge(virtualPort, inputPin))
    RculPPMFastRead::rcChannelCollectorIsr();
}
#endif
void resetState() {
  haveEdge = haveSync = count = pendingCount = flags = publishedBank = 0;
  period = 0;
}
}

uint8_t RculPPMFastRead::attach(uint8_t pin) {
  if (pin >= NUM_DIGITAL_PINS) return 0;
  const int irq = digitalPinToInterrupt(pin);
  const bool external = (irq != NOT_AN_INTERRUPT && irq >= 0 && irq != 255);
#if RCUL_PPM_FAST_PCINT
  if (!external && !digitalPinToPCICR(pin)) return 0;
#else
  if (!external) return 0;
#endif
  detach();
  pinMode(pin, INPUT_PULLUP);
  uint8_t ok = 0;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    resetState();
    inputPin = pin;
    if (external) {
      attachInterrupt(irq, rcChannelCollectorIsr, RISING);
      ok = 1;
    }
#if RCUL_PPM_FAST_PCINT
    else {
      virtualPort = TinyPinChange_RegisterIsr(pin, pcintCallback);
      if (virtualPort >= 0) {
        TinyPinChange_EnablePin(pin);
        TinyPinChange_Init();
        ok = 1;
      }
    }
#endif
    if (!ok) inputPin = NO_PIN;
  }
  return ok;
}

void RculPPMFastRead::detach() {
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    if (inputPin != NO_PIN) {
#if RCUL_PPM_FAST_PCINT
      if (virtualPort >= 0) {
        TinyPinChange_DisablePin(inputPin);
        TinyPinChange_UnregisterIsr(inputPin, pcintCallback);
        virtualPort = -1;
      } else
#endif
      detachInterrupt(digitalPinToInterrupt(inputPin));
      inputPin = NO_PIN;
    }
    resetState();
  }
}

void RculPPMFastRead::trackChId(uint8_t ch) {
  if (!ch || ch > MAX_CH) return;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
#if RCUL_PPM_FAST_SINGLE_CHANNEL
    if (selectedCh != ch) resetState(); // discard data from old channel
#endif
    selectedCh = ch;
  }
}

uint8_t RculPPMFastRead::detectedChannelNb() { return count; }

uint16_t RculPPMFastRead::width_us(uint8_t ch) {
  uint16_t result = 1500;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    if (ch >= 1 && ch <= count) {
#if RCUL_PPM_FAST_SINGLE_CHANNEL
      if (ch == selectedCh) result = samples[publishedBank][0];
#else
      result = samples[publishedBank][ch - 1];
#endif
    }
  }
  return result;
}

uint16_t RculPPMFastRead::cppmPeriod_us() {
  uint16_t result;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { result = period; }
  return result;
}

uint8_t RculPPMFastRead::isSynchro(uint8_t client) {
  if (client > 7) return 0;
  const uint8_t mask = RCUL_CLIENT_MASK(client);
  uint8_t ready;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) {
    ready = flags & mask;
    flags &= ~mask;
  }
  return !!ready;
}

bool RculPPMFastRead::signalPresent(uint16_t timeoutMs) {
  uint32_t now, last;
  uint8_t n;
  ATOMIC_BLOCK(ATOMIC_RESTORESTATE) { now = micros(); last = lastGood; n = count; }
  return n && (uint32_t)(now - last) < (uint32_t)timeoutMs * 1000UL;
}

uint8_t RculPPMFastRead::RculIsSynchro(uint8_t client) { return isSynchro(client); }
uint16_t RculPPMFastRead::RculGetWidth_us(uint8_t ch) {
  return width_us(ch == RCUL_NO_CH ? selectedCh : ch);
}
void RculPPMFastRead::RculSetWidth_us(uint16_t width, uint8_t ch) { (void)width; (void)ch; }

void RculPPMFastRead::rcChannelCollectorIsr() {
  const uint32_t now = micros();
  if (!haveEdge) { prevEdge = now; haveEdge = 1; return; }
  const uint32_t delta = now - prevEdge;
  prevEdge = now;
  // Long outages cannot be mistaken for a channel due to 16-bit wrap.
  if (delta > MAX_PERIOD_US) {
    haveSync = count = flags = 0;
    period = 0;
    pendingCount = 0;
    return;
  }
  if (delta >= RCUL_PPM_FAST_SYNC_US) {
    const uint32_t framePeriod = now - lastSync;
    if (haveSync && pendingCount && pendingCount <= MAX_CH && framePeriod <= MAX_PERIOD_US
#if RCUL_PPM_FAST_SINGLE_CHANNEL
        && pendingCount >= selectedCh
#endif
       ) {
      publishedBank ^= 1;
      count = pendingCount;
      period = (uint16_t)framePeriod;
      lastGood = now;
      flags = 0xFF;
    }
    lastSync = now;
    haveSync = 1;
    pendingCount = 0;
    return;
  }
  if (!haveSync || pendingCount == BAD_FRAME) return;
  if (delta < RCUL_PPM_FAST_MIN_US || delta > RCUL_PPM_FAST_MAX_US || pendingCount >= MAX_CH) {
    pendingCount = BAD_FRAME;
    return;
  }
#if RCUL_PPM_FAST_SINGLE_CHANNEL
  if (pendingCount + 1 == selectedCh) samples[publishedBank ^ 1][0] = (uint16_t)delta;
#else
  samples[publishedBank ^ 1][pendingCount] = (uint16_t)delta;
#endif
  ++pendingCount;
}
