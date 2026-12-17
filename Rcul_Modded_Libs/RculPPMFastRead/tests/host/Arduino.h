#pragma once
#include <stdint.h>
#include <stddef.h>
using boolean = bool;
#define NUM_DIGITAL_PINS 24
#define NOT_AN_INTERRUPT -1
#define INPUT_PULLUP 2
#define RISING 3
extern uint32_t clockUs;
extern void (*extCallback)();
extern uint8_t attachedIRQ;
inline uint32_t micros() { return clockUs; }
inline int digitalPinToInterrupt(uint8_t p) { return p == 2 ? 1 : p == 3 ? 0 : p == 7 ? 4 : p == 0 ? 2 : p == 1 ? 3 : NOT_AN_INTERRUPT; }
inline bool digitalPinToPCICR(uint8_t p) { return (p >= 8 && p <= 11) || (p >= 14 && p <= 17); }
inline void pinMode(uint8_t, uint8_t) {}
inline void attachInterrupt(int irq, void (*f)(), int) { attachedIRQ=irq; extCallback=f; }
inline void detachInterrupt(int irq) { if (attachedIRQ==irq) extCallback=nullptr; }
