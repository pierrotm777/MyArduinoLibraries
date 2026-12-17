// Temporary USB loader for MB85RC256V, Pro Micro 5V/16MHz.
// No I2S playback. Protocol: W + addr LE + count + data; R + addr LE + count.
#include <Wire.h>
#define FRAM_ADDR 0x50
static uint8_t data[28];
static bool seekFram(uint16_t addr) {
  Wire.beginTransmission(FRAM_ADDR);
  Wire.write(uint8_t(addr >> 8)); Wire.write(uint8_t(addr));
  return Wire.endTransmission(false) == 0;
}
static bool readFram(uint16_t addr, uint8_t n) {
  if (!seekFram(addr)) return false;
  if (Wire.requestFrom(uint8_t(FRAM_ADDR), n) != n) return false;
  for (uint8_t i=0;i<n;++i) data[i]=Wire.read();
  return true;
}
void setup() {
  Serial.begin(115200); Serial.setTimeout(2000);
  Wire.begin(); Wire.setClock(400000UL);
}
void loop() {
  if (!Serial.available()) return;
  int cmd=Serial.read();
  if (cmd=='?') { Serial.println(F("FRAM16")); return; }
  if (cmd!='W' && cmd!='R') return;
  uint8_t hdr[3];
  if (Serial.readBytes((char*)hdr,3)!=3) { Serial.write('E'); return; }
  uint16_t addr=uint16_t(hdr[0]) | (uint16_t(hdr[1])<<8);
  uint8_t n=hdr[2];
  if (!n || n>sizeof(data) || uint32_t(addr)+n>32768UL) { Serial.write('E'); return; }
  if (cmd=='W') {
    if (Serial.readBytes((char*)data,n)!=n) { Serial.write('E'); return; }
    Wire.beginTransmission(FRAM_ADDR);
    Wire.write(uint8_t(addr>>8)); Wire.write(uint8_t(addr)); Wire.write(data,n);
    Serial.write(Wire.endTransmission()==0?'K':'E');
  } else {
    if (!readFram(addr,n)) { Serial.write('E'); return; }
    Serial.write('K'); Serial.write(data,n);
  }
}
