#include <SerialPrintfLite.h>

SerialPrintfLite::Port Debug(Serial);

void setup() {
  Serial.begin(115200);
  Debug.printf(F("PWM=%u | SW=%04X | PROP=%u%%\r\n"), 1500U, 0xA5U, 75U);
  Debug.printf(F("Alarm=%S\r\n"), (const char*)F("ON"));
  SerialPrintfLite::on(Serial).printf(F("Ready\r\n"));
}
void loop() {}
