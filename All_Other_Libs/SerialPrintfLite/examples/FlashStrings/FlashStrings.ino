// Save AVR SRAM: F() for the format, %S for Flash string arguments.
// %s is for ordinary RAM strings; %S expects const char* in Flash.
#include <SerialPrintfLite.h>
#if defined(__AVR__)
#include <avr/pgmspace.h>
#endif

// Fixed-size rows avoid a separate pointer table in SRAM on AVR.
const char ModeNames[][5] PROGMEM = {"PWM", "SBUS"};

void setup() {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000UL) {}
  uint8_t mode = 1; // 0=PWM, 1=SBUS
  SerialPrintfLite::print(Serial, F("Mode=%u (%S)\r\n"),
                         (unsigned int)mode, ModeNames[mode]);
  char label[] = "BOAT";
  SerialPrintfLite::print(Serial, F("RAM=%s | Flash=%S\r\n"),
                         label, (const char*)F("ON"));
#if defined(__AVR__)
  // Alternative AVR API for a raw PROGMEM format pointer.
  SerialPrintfLite::print_P(Serial, PSTR("ADC=%u\r\n"), 512U);
#endif
}
void loop() {}
