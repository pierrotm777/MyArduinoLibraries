// Enable individual conversions in src/SerialPrintfLiteConfig.h.
// A #define in the sketch alone does NOT reconfigure the compiled library.
// Each example below is compiled only if its option is enabled.
#include <SerialPrintfLite.h>

void setup() {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000UL) {}
  SerialPrintfLite::Port Debug(Serial);
#if SERIAL_PRINTF_LITE_BINARY
  Debug.printf(F("Binary=%016b\r\n"), 0xA5F0U);
#else
  Serial.println(F("Binary disabled: SERIAL_PRINTF_LITE_BINARY"));
#endif
#if SERIAL_PRINTF_LITE_OCTAL
  Debug.printf(F("Octal=%o\r\n"), 165U);
#else
  Serial.println(F("Octal disabled: SERIAL_PRINTF_LITE_OCTAL"));
#endif
#if SERIAL_PRINTF_LITE_POINTER
  Debug.printf(F("Port address=%p\r\n"), (void*)&Serial);
#else
  Serial.println(F("Pointer disabled: SERIAL_PRINTF_LITE_POINTER"));
#endif
#if SERIAL_PRINTF_LITE_FLOAT
  Debug.printf(F("Voltage=%.2f V\r\n"), 12.34);
#else
  Serial.println(F("Float disabled: SERIAL_PRINTF_LITE_FLOAT"));
#endif
#if SERIAL_PRINTF_LITE_LONG_LONG
  Debug.printf(F("64-bit=%llu / %lld\r\n"), 4294967296ULL, -4294967296LL);
#else
  Serial.println(F("64-bit disabled: SERIAL_PRINTF_LITE_LONG_LONG"));
#endif
#if !SERIAL_PRINTF_LITE_MINIMAL
  Debug.printf(F("Full profile: |%.3s|%*u|\r\n"), "VAPEUR", 5, 42U);
#endif
}
void loop() {}
