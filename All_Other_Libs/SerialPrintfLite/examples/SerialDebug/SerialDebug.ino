#include <SerialPrintfLite.h>

// Same syntax as the original Sound_MYCA debug macro.
#define PRINTF(fmt, ...) do{if(Serial){SerialPrintfLite::print(Serial, F(fmt), ##__VA_ARGS__);}}while(0)

void setup() {
  Serial.begin(115200);
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000UL) {}
  PRINTF("SerialPrintfLite V%s\r\n", SERIAL_PRINTF_LITE_VERSION);
  PRINTF("PWM: %u us | SW16: 0x%04X | PROP: %u%%\r\n", 1500U, 0x00A5U, 75U);
  PRINTF("Alarm: %S | Volume: %u\r\n", (const char *)F("ON"), 25U);
#if SERIAL_PRINTF_LITE_MINIMAL
  PRINTF("Signed: %+d | Long: %ld | Hex: %02X\r\n", -42, -123456L, 0xA5U);
  PRINTF("%-8s | %5u\r\n", "BOAT", 42U);
#else
  PRINTF("Signed: %+d | Long: %ld\r\n", -42, -123456L);
  PRINTF("%-8s | %.3s | %*u\r\n", "BOAT", "VAPEUR", 5, 42U);
#endif
#if SERIAL_PRINTF_LITE_BINARY
  PRINTF("SW16: %016b\r\n", 0xA5F0U);
#endif
#if SERIAL_PRINTF_LITE_OCTAL
  PRINTF("Octal: %o\r\n", 165U);
#endif
#if SERIAL_PRINTF_LITE_POINTER
  PRINTF("Serial address: %p\r\n", (void*)&Serial);
#endif
#if SERIAL_PRINTF_LITE_LONG_LONG
  PRINTF("64-bit: %llu\r\n", 4294967296ULL);
#endif
#if SERIAL_PRINTF_LITE_FLOAT
  PRINTF("Voltage: %.2f V\r\n", 12.34);
#endif
  SerialPrintfLite::print(Serial, "Format in RAM: %u\r\n", 42U);
}
void loop() {}
