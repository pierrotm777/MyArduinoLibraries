// Port: persistent printf adapter for any Arduino Print object.
// Serial itself is NOT modified. Use Debug for formatted output.
#include <SerialPrintfLite.h>
SerialPrintfLite::Port Debug(Serial);

void setup() {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000UL) {}
  Serial.println(F("Normal Arduino print"));
  Debug.printf(F("PWM=%u | SW16=%04X\r\n"), 1500U, 0xA5F0U);
}
void loop() {}
