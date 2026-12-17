// Simple function-style API: no adapter and no Serial macro.
// Open the serial monitor at 115200 baud.
#include <SerialPrintfLite.h>

void setup() {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000UL) {}

  // RAM format (ordinary C string).
  SerialPrintfLite::print(Serial, "Value=%d\r\n", -42);
  // Flash format: recommended on AVR to save SRAM.
  SerialPrintfLite::print(Serial, F("PWM=%u us\r\n"), 1500U);
  // Built-in shortcut: SPL_PRINT places the format in Flash.
  SPL_PRINT(Serial, "Volume=%u%%\r\n", 75U);
  // SPL_DEBUG also checks whether Serial is ready.
  SPL_DEBUG("Ready\r\n");
}
void loop() {}
