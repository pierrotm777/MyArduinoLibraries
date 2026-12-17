// Include any other libraries first; this optional header defines Serial.
#include <SerialPrintfLiteSerial.h>

void setup() {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000UL) {}
  Serial.println(F("Serial.printf demo"));
  Serial.printf(F("PWM=%u | SW16=%04X\r\n"), 1500U, 0xA5F0U);
  Serial.printf("RAM format: %d\r\n", 42);
}
void loop() {
  if (Serial.available()) Serial.write((uint8_t)Serial.read());
}
