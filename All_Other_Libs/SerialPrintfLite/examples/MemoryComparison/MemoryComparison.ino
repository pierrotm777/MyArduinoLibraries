// Build each mode separately on the same board and compare IDE Flash/SRAM.
// This benchmark is for AVR (snprintf_P / PSTR / %S).
#define TEST_MODE 1 // 0: baseline; 1: SerialPrintfLite; 2: original snprintf_P; 3: native streaming fprintf_P
#include <Arduino.h>
#if TEST_MODE == 1
#include <SerialPrintfLite.h>
#define PRINTF(fmt, ...) do{if(Serial){SerialPrintfLite::print(Serial,F(fmt),##__VA_ARGS__);}}while(0)
#elif TEST_MODE == 2
#if !defined(__AVR__)
#error TEST_MODE 2 requires avr-libc
#endif
#include <stdio.h>
static char PrintBuf[101];
#define PRINTF(fmt, ...) do{if(Serial){snprintf_P(PrintBuf,sizeof(PrintBuf),PSTR(fmt),##__VA_ARGS__);Serial.print(PrintBuf);}}while(0)
#elif TEST_MODE == 3
#if !defined(__AVR__)
#error TEST_MODE 3 requires avr-libc
#endif
#include <stdio.h>
#include <stdarg.h>
static int serialPutChar(char c, FILE *) {
  return Serial.write((uint8_t)c) == 1 ? 0 : -1;
}
static int nativePrintf_P(const char *fmt, ...) {
  FILE stream = {};
  fdev_setup_stream(&stream, serialPutChar, NULL, _FDEV_SETUP_WRITE);
  va_list a; va_start(a,fmt);
  int n = vfprintf_P(&stream,fmt,a);
  va_end(a); return n;
}
#define PRINTF(fmt, ...) do{if(Serial){nativePrintf_P(PSTR(fmt),##__VA_ARGS__);}}while(0)
#else
#define PRINTF(fmt, ...) do{}while(0)
#endif
void setup() { Serial.begin(115200); }
void loop() {
  unsigned int pwm = analogRead(A0);
  unsigned long now = millis();
  if (Serial) {
    PRINTF("PWM=%u | HEX=%04X | Time=%lu\r\n", pwm, pwm, now);
    PRINTF("Alarm=%S | Mode=%s | Delta=%+d\r\n", (const char*)F("OFF"), "BOAT", (int)pwm-512);
  }
  delay(1000);
}
