#pragma once
#include <stddef.h>
#include <stdint.h>
class __FlashStringHelper;
#define F(s) (reinterpret_cast<const __FlashStringHelper *>(s))
class Print {
public:
 virtual ~Print() {}
 virtual size_t write(uint8_t b)=0;
 virtual size_t write(const uint8_t *p,size_t n) { size_t k=0; while(k<n && write(p[k])==1) ++k; return k; }
};
