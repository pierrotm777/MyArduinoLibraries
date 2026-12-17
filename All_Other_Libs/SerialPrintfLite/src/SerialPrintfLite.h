#pragma once
#include <Arduino.h>
#include <stdarg.h>
#include "SerialPrintfLiteConfig.h"

#define SERIAL_PRINTF_LITE_VERSION "1.2.0"

namespace SerialPrintfLite {
  // Return bytes written, or -1 on unsupported format, output failure or count overflow.
  int print(Print &out, const char *format, ...);
  int print(Print &out, const __FlashStringHelper *format, ...);
  int print_P(Print &out, const char *format, ...);
  int vprint(Print &out, const char *format, va_list args);
  int vprint_P(Print &out, const char *format, va_list args);
}

// Lightweight method-style adapter; does not replace or redefine Serial.
namespace SerialPrintfLite {
  class Port {
    Print &out_;
  public:
    explicit Port(Print &out) : out_(out) {}
    int printf(const char *format, ...) const {
      va_list a; va_start(a, format);
      int n = vprint(out_, format, a); va_end(a); return n;
    }
    int printf(const __FlashStringHelper *format, ...) const {
      va_list a; va_start(a, format);
      int n = vprint_P(out_, reinterpret_cast<const char*>(format), a);
      va_end(a); return n;
    }
    int printf_P(const char *format, ...) const {
      va_list a; va_start(a, format);
      int n = vprint_P(out_, format, a); va_end(a); return n;
    }
  };
  inline Port on(Print &out) { return Port(out); }
}

// No global Print object, no initialization and no macro named PRINTF imposed.
#define SPL_PRINT(out, fmt, ...) SerialPrintfLite::print((out), F(fmt), ##__VA_ARGS__)
#define SPL_DEBUG(fmt, ...) do { if (Serial) { SPL_PRINT(Serial, fmt, ##__VA_ARGS__); } } while (0)
