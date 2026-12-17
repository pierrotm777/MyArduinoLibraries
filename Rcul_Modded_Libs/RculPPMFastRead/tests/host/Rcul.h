#pragma once
#include <Arduino.h>
#define RCUL_CLIENT_MASK(x) (1U << (x))
#define RCUL_DEFAULT_CLIENT_IDX 0
#define RCUL_NO_CH 31
class Rcul { public: virtual uint8_t RculIsSynchro(uint8_t=0)=0; virtual uint16_t RculGetWidth_us(uint8_t)=0; virtual void RculSetWidth_us(uint16_t,uint8_t)=0; };
