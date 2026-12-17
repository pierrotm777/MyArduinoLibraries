// Send formatted data to any Arduino Print object, not just Serial.
// This small example counts output bytes without storing a message buffer.
#include <SerialPrintfLite.h>

class ByteCounter : public Print {
public:
  size_t count = 0;
  size_t write(uint8_t) override { ++count; return 1; }
};

void setup() {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000UL) {}
  ByteCounter counter;
  int result = SerialPrintfLite::print(counter, F("PWM=%u"), 1500U);
  // result is the number of bytes accepted, or -1 on error.
  SerialPrintfLite::print(Serial, F("Count=%lu, result=%d\r\n"),
                         (unsigned long)counter.count, result);
}
void loop() {}
