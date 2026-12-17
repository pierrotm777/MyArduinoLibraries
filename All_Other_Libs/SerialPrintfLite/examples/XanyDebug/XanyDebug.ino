// RCUL/Xany-style debug with simulated values (no RC library required).
// A periodic report is printed only once per second, never inside an ISR.
#include <SerialPrintfLite.h>
#define PRINTF(fmt, ...) do { if (Serial) { SerialPrintfLite::print(Serial, F(fmt), ##__VA_ARGS__); } } while (0)

void setup() { Serial.begin(115200); }
void loop() {
  static unsigned long last = 0;
  unsigned long now = millis();
  if (now - last < 1000UL) return;
  last = now;
  if (!Serial) return;

  // Replace these simulated values with your decoded RCUL data.
  uint16_t pwm = 1500;
  uint16_t sw = 0xA5F0;
  uint8_t prop = 75;
  PRINTF("PWM=%u us | SW16=%04X | PROP=%u%%\r\n",
         (unsigned int)pwm, (unsigned int)sw, (unsigned int)prop);
#if SERIAL_PRINTF_LITE_BINARY
  PRINTF("SW16 bits=%016b\r\n", (unsigned int)sw);
#endif
  PRINTF("Link=%S\r\n", (const char*)F("OK"));
}
