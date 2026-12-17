// on(): temporary Port adapter, no global Debug object.
// Useful for occasional debug or different Print destinations.
#include <SerialPrintfLite.h>

void setup() {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000UL) {}
  SerialPrintfLite::on(Serial).printf(F("Time=%lu ms\r\n"), millis());
  Serial.println(F("Serial remains unchanged"));
}
void loop() {}
