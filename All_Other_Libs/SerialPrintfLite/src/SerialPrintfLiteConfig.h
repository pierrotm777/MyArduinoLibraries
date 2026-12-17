#pragma once

// Change these defaults here (library translation units are compiled separately).
#ifndef SERIAL_PRINTF_LITE_FLOAT
#define SERIAL_PRINTF_LITE_FLOAT 0 // 1: fixed-point %f / %F (0..6 decimals)
#endif
#ifndef SERIAL_PRINTF_LITE_LONG_LONG
#define SERIAL_PRINTF_LITE_LONG_LONG 0 // 1: 64-bit integer conversions
#endif
#ifndef SERIAL_PRINTF_LITE_CHUNK
#define SERIAL_PRINTF_LITE_CHUNK 16 // stack only; 0 = direct byte writes
#endif
#if SERIAL_PRINTF_LITE_CHUNK < 0 || SERIAL_PRINTF_LITE_CHUNK > 128
#error SERIAL_PRINTF_LITE_CHUNK must be between 0 and 128
#endif

// 1: small debug formatter; 0: complete formatter (width, precision, flags, lengths).
// Optional conversions can be enabled in either profile, independently.
#ifndef SERIAL_PRINTF_LITE_MINIMAL
#if defined(__AVR__)
#define SERIAL_PRINTF_LITE_MINIMAL 1
#else
#define SERIAL_PRINTF_LITE_MINIMAL 0
#endif
#endif

// Default minimal AVR build keeps the V1.1.0 footprint.
// Set any of these to 1 to include the corresponding conversion.
#ifndef SERIAL_PRINTF_LITE_BINARY
#define SERIAL_PRINTF_LITE_BINARY (!SERIAL_PRINTF_LITE_MINIMAL) // %b / %B
#endif
#ifndef SERIAL_PRINTF_LITE_OCTAL
#define SERIAL_PRINTF_LITE_OCTAL (!SERIAL_PRINTF_LITE_MINIMAL)  // %o
#endif
#ifndef SERIAL_PRINTF_LITE_POINTER
#define SERIAL_PRINTF_LITE_POINTER (!SERIAL_PRINTF_LITE_MINIMAL) // %p
#endif
