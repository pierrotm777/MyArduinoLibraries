#include "Arduino.h"
#include <string>
#include <cassert>
#include <cstring>
struct FakeSerial : Print {
  std::string data;
  unsigned long baudRate = 0;
  bool active = false;
  void begin(unsigned long rate) { baudRate=rate; active=true; }
  void end() { active=false; }
  explicit operator bool() const { return active; }
  size_t write(uint8_t b) override { data += (char)b; return 1; }
  using Print::write;
  size_t print(const char *s) { return write((const uint8_t*)s,strlen(s)); }
  size_t println(const char *s) { return print(s)+print("\r\n"); }
  int available() { return 1; }
  int read() { return 65; }
  int peek() { return 65; }
  int availableForWrite() { return 64; }
  void flush() {}
};
FakeSerial Serial;
#include "SerialPrintfLiteSerial.h"
static void direct(Print &p) { p.write('!'); }
int main() {
  Serial.begin(115200);
  assert(Serial && Serial.native().baudRate==115200);
  Serial.println("start");
  assert(Serial.printf(F("PWM=%u %04X"),1500U,0xA5U)==13);
  assert(Serial.printf(" %d",-42)==4);
  assert(Serial.printf_P("/%S",(const char*)F("OK"))==3);
  assert(Serial.available() && Serial.availableForWrite()==64);
  assert(Serial.peek()==65);
  Serial.write((uint8_t)Serial.read());
  Serial.flush();
  direct(Serial);
  assert(Serial.native().data=="start\r\nPWM=1500 00A5 -42/OKA!");
  Serial.end();
  assert(!Serial);
}
