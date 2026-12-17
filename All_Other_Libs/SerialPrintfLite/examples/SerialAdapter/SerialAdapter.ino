// onSerial(): explicit adapter with ordinary serial methods AND printf.
// Unlike SerialAlias, this sketch does NOT use the Serial macro in its code.
// SerialPrintfLiteSerial.h must be included after all other libraries.
#include <SerialPrintfLiteSerial.h>
#undef Serial // Keep the original Arduino Serial name in this sketch.

void setup() {
  auto Debug = SerialPrintfLite::onSerial(Serial);
  Debug.begin(115200);
  unsigned long start = millis();
  while (!Debug && millis() - start < 3000UL) {}
  Debug.println(F("Normal println via adapter"));
  Debug.printf(F("PWM=%u us\r\n"), 1500U);
  Debug.native().println(F("Direct native Serial"));
}
void loop() {}
