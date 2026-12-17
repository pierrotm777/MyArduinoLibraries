// Integer formatting and argument types: all examples work in MINIMAL mode.
#include <SerialPrintfLite.h>

void setup() {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000UL) {}
  SerialPrintfLite::Port Debug(Serial);
  uint8_t volume = 75;
  uint16_t switches = 0xA5F0;
  int16_t delta = -42;
  uint32_t elapsed = 123456UL;
  // Cast to the type expected by the conversion (important for AVR varargs).
  Debug.printf(F("Volume=%u%%\r\n"), (unsigned int)volume);
  Debug.printf(F("SW16=%04X\r\n"), (unsigned int)switches);
  Debug.printf(F("Delta=%+d\r\n"), (int)delta);
  Debug.printf(F("Time=%lu ms\r\n"), (unsigned long)elapsed);
  Debug.printf(F("Signed long=%ld\r\n"), -123456L);
  Debug.printf(F("Padded: |%05u|%-8s|\r\n"), 42U, "BOAT");
  Debug.printf(F("Character=%c | Percent=%%\r\n"), 'A');
}
void loop() {}
