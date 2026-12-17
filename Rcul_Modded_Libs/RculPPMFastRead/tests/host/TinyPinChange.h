#pragma once
#include <Arduino.h>
extern void (*pcCallback)();
extern bool rising, pcEnabled;
inline int8_t TinyPinChange_RegisterIsr(uint8_t, void(*f)()) { pcCallback=f; return 0; }
inline void TinyPinChange_UnregisterIsr(uint8_t, void(*f)()) { if(pcCallback==f)pcCallback=nullptr; }
inline void TinyPinChange_EnablePin(uint8_t) { pcEnabled=true; }
inline void TinyPinChange_DisablePin(uint8_t) { pcEnabled=false; }
inline void TinyPinChange_Init() {}
inline bool TinyPinChange_RisingEdge(int8_t,uint8_t) { return rising; }
