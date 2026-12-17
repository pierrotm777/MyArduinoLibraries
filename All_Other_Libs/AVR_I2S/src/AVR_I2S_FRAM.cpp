#include "AVR_I2S.h"
#include <avr/pgmspace.h>
#include <string.h>

#if AVR_I2S_HAS_I2C_FRAM

// Polled hardware TWI, used only while audio is stopped.
void AVR_I2S::framBegin() {
  TWSR = 0; TWBR = 12; TWCR = _BV(TWEN); // 400 kHz, 16 MHz
}
static bool framTwiWait(uint8_t status) {
  uint16_t timeout = 60000;
  while (!(TWCR & _BV(TWINT))) if (!--timeout) return false;
  return (TWSR & 0xF8) == status;
}
static bool framTwiStart(uint8_t addr, bool read, bool repeated) {
  TWCR = _BV(TWINT) | _BV(TWEN) | _BV(TWSTA);
  if (!framTwiWait(repeated ? 0x10 : 0x08)) return false;
  TWDR = (addr << 1) | read;
  TWCR = _BV(TWINT) | _BV(TWEN);
  return framTwiWait(read ? 0x40 : 0x18);
}
static bool framTwiWrite(uint8_t value) {
  TWDR = value; TWCR = _BV(TWINT) | _BV(TWEN);
  return framTwiWait(0x28);
}
static bool framTwiStop(bool ok) {
  TWCR = _BV(TWINT) | _BV(TWEN) | _BV(TWSTO);
  uint16_t timeout = 60000;
  while (TWCR & _BV(TWSTO)) {
    if (!--timeout) { TWCR = 0; AVR_I2S::framBegin(); return false; }
  }
  return ok;
}
static bool seekFram(uint8_t device, uint16_t addr) {
  return framTwiStart(device, false, false) &&
    framTwiWrite(uint8_t(addr >> 8)) && framTwiWrite(uint8_t(addr));
}
bool AVR_I2S::framRead(uint8_t device, uint16_t addr, uint8_t *data, uint8_t n) {
  if (!data || !n || device < 0x50 || device > 0x57 || uint32_t(addr)+n > 32768UL) return false;
  bool ok = framTwiStart(device, false, false) &&
    framTwiWrite(uint8_t(addr >> 8)) && framTwiWrite(uint8_t(addr)) &&
    framTwiStart(device, true, true);
  for (uint8_t i=0;i<n && ok;++i) {
    bool ack = i+1 < n;
    TWCR = _BV(TWINT) | _BV(TWEN) | (ack ? _BV(TWEA) : 0);
    ok = framTwiWait(ack ? 0x50 : 0x58);
    if (ok) data[i] = TWDR;
  }
  return framTwiStop(ok);
}
bool AVR_I2S::framWrite(uint8_t device, uint16_t addr, const uint8_t *data, uint8_t n) {
  if (!data || !n || device < 0x50 || device > 0x57 || uint32_t(addr)+n > 32768UL) return false;
  bool ok = seekFram(device, addr);
  for (uint8_t i=0;i<n && ok;++i) ok = framTwiWrite(data[i]);
  return framTwiStop(ok);
}
void AVR_I2S::framEnd() { TWCR = 0; }
bool AVR_I2S::framProbe(uint8_t device) {
  if (device < 0x50 || device > 0x57) return false;
  return framTwiStop(framTwiStart(device, false, false));
}

bool AVR_I2S::framMatchesFlash(uint8_t device, uint16_t addr, const uint8_t *flash, uint16_t n) {
  if (!flash || uint32_t(addr)+n > 32768UL) return false;
  uint8_t data[28];
  for (uint16_t pos = 0; pos < n;) {
    uint8_t count = (n - pos < sizeof(data)) ? n - pos : sizeof(data);
    if (!framRead(device, addr + pos, data, count)) return false;
    for (uint8_t i = 0; i < count; ++i)
      if (data[i] != pgm_read_byte(flash + pos + i)) return false;
    pos += count;
  }
  return true;
}

// M1 motor image: 16-byte digest, M1 marker, 3 little-endian descriptors.
// The PC manager verifies the complete SHA-256; here validate the header and bounds.
static bool readMotorFramClip(uint8_t device, uint16_t addr, AVR_I2S::AdpcmClip &clip) {
  uint8_t data[10];
  clip.samples = 0;
  if (!AVR_I2S::framRead(device, addr, data, sizeof(data))) return false;
  if (!data[9]) return true; // Optional absent clip.
  if (data[9] != 1 || data[4] || data[5] || data[8] > 88) return false;
  uint16_t offset = uint16_t(data[0]) | (uint16_t(data[1]) << 8);
  uint16_t samples = uint16_t(data[2]) | (uint16_t(data[3]) << 8);
  if (samples < 2 || offset < 48 || uint32_t(offset) + samples / 2U > 32768UL) return false;
  clip.data = 0; clip.samples = samples;
  clip.predictor = int16_t(uint16_t(data[6]) | (uint16_t(data[7]) << 8));
  clip.index = data[8]; clip.framOffset = offset; clip.framDevice = device;
  return true;
}
bool AVR_I2S::readMotorFramHeader(uint8_t device, AdpcmClip &Sta, AdpcmClip &Stp,
                                  const AdpcmClip &IdlFlash, uint16_t idleBytes) {
  uint8_t data[2];
  if (!framRead(device, 16, data, sizeof(data)) || data[0] != 'M' || data[1] != '1') return false;
  AVR_I2S::AdpcmClip Idl;
  if (!readMotorFramClip(device, 18, Sta) || !readMotorFramClip(device, 28, Idl) || !readMotorFramClip(device, 38, Stp)) return false;
  // M1 payload is contiguous in STA, IDL, STP order; absent clips use no bytes.
  uint16_t offset = 48;
  if (Sta.samples) {
    if (Sta.framOffset != offset) return false;
    offset += Sta.samples / 2U;
  }
  // IDL is still compiled in Flash: require the matching motor image.
  if (!Idl.samples || Idl.samples != IdlFlash.samples || Idl.predictor != IdlFlash.predictor || Idl.index != IdlFlash.index || Idl.framOffset != offset) return false;
  offset += Idl.samples / 2U;
  if (Stp.samples && Stp.framOffset != offset) return false;
  // Compare IDL bytes too, so another motor cannot accidentally be mixed in.
  return idleBytes == Idl.samples / 2U && framMatchesFlash(device, Idl.framOffset, IdlFlash.data, idleBytes);
}

bool AVR_I2S::framErase(uint8_t device) {
  uint8_t data[28];
  memset(data, 0xFF, sizeof(data));
  bool ok = true;
  for (uint16_t addr = 0; addr < 32768U && ok;) {
    uint8_t n = (32768U - addr < sizeof(data)) ? 32768U - addr : sizeof(data);
    ok = framWrite(device, addr, data, n);
    addr += n;
  }
  for (uint16_t addr = 0; addr < 32768U && ok;) {
    uint8_t n = (32768U - addr < sizeof(data)) ? 32768U - addr : sizeof(data);
    ok = framRead(device, addr, data, n);
    for (uint8_t i = 0; i < n && ok; ++i) ok = data[i] == 0xFF;
    addr += n;
  }
  return ok;
}
#elif defined(__AVR_ATmega32U4__)
// Keep the public API linkable, but never activate TWI in DATA-D2 mode.
void AVR_I2S::framBegin() {}
void AVR_I2S::framEnd() {}
bool AVR_I2S::framProbe(uint8_t) { return false; }
bool AVR_I2S::framRead(uint8_t, uint16_t, uint8_t *, uint8_t) { return false; }
bool AVR_I2S::framWrite(uint8_t, uint16_t, const uint8_t *, uint8_t) { return false; }
bool AVR_I2S::framMatchesFlash(uint8_t, uint16_t, const uint8_t *, uint16_t) { return false; }
bool AVR_I2S::readMotorFramHeader(uint8_t, AdpcmClip &sta, AdpcmClip &stp, const AdpcmClip &, uint16_t) {
  sta.samples = stp.samples = 0;
  return false;
}
bool AVR_I2S::framErase(uint8_t) { return false; }
#endif
