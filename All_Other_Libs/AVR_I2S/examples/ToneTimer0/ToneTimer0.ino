#include <AVR_I2S.h>
#include <avr/pgmspace.h>
#define USB_MODE_PIN 8
#define TEST_TIMER0_IRQ 1 // 0: diagnostic only, millis/micros unreliable
#define TEST_DUPLICATE_MONO 0 // 0: left only, 1: both channels
#define TEST_SILENCE 0    // 1: transmit zero PCM instead of tone
static uint8_t savedTimsk0;
static bool audio = false;
static uint16_t phase = 0;
#define AUDIO_VOLUME 25 // Linear amplitude, 0..100 percent
#if AUDIO_VOLUME < 0 || AUDIO_VOLUME > 100
#error Invalid AUDIO_VOLUME
#endif
#define VOL(x) ((int8_t)(((int16_t)(x) * AUDIO_VOLUME) / 100))
static const int8_t sine[256] PROGMEM = {
  VOL(0), VOL(2), VOL(5), VOL(7), VOL(9), VOL(12), VOL(14), VOL(16), VOL(19), VOL(21), VOL(23), VOL(25), VOL(28), VOL(30), VOL(32), VOL(34),
  VOL(36), VOL(38), VOL(41), VOL(43), VOL(45), VOL(47), VOL(49), VOL(51), VOL(53), VOL(55), VOL(57), VOL(58), VOL(60), VOL(62), VOL(64), VOL(66),
  VOL(67), VOL(69), VOL(70), VOL(72), VOL(73), VOL(75), VOL(76), VOL(78), VOL(79), VOL(80), VOL(81), VOL(83), VOL(84), VOL(85), VOL(86), VOL(87),
  VOL(88), VOL(89), VOL(89), VOL(90), VOL(91), VOL(92), VOL(92), VOL(93), VOL(93), VOL(94), VOL(94), VOL(94), VOL(95), VOL(95), VOL(95), VOL(95),
  VOL(95), VOL(95), VOL(95), VOL(95), VOL(95), VOL(94), VOL(94), VOL(94), VOL(93), VOL(93), VOL(92), VOL(92), VOL(91), VOL(90), VOL(89), VOL(89),
  VOL(88), VOL(87), VOL(86), VOL(85), VOL(84), VOL(83), VOL(81), VOL(80), VOL(79), VOL(78), VOL(76), VOL(75), VOL(73), VOL(72), VOL(70), VOL(69),
  VOL(67), VOL(66), VOL(64), VOL(62), VOL(60), VOL(58), VOL(57), VOL(55), VOL(53), VOL(51), VOL(49), VOL(47), VOL(45), VOL(43), VOL(41), VOL(38),
  VOL(36), VOL(34), VOL(32), VOL(30), VOL(28), VOL(25), VOL(23), VOL(21), VOL(19), VOL(16), VOL(14), VOL(12), VOL(9), VOL(7), VOL(5), VOL(2),
  VOL(0), VOL(-2), VOL(-5), VOL(-7), VOL(-9), VOL(-12), VOL(-14), VOL(-16), VOL(-19), VOL(-21), VOL(-23), VOL(-25), VOL(-28), VOL(-30), VOL(-32), VOL(-34),
  VOL(-36), VOL(-38), VOL(-41), VOL(-43), VOL(-45), VOL(-47), VOL(-49), VOL(-51), VOL(-53), VOL(-55), VOL(-57), VOL(-58), VOL(-60), VOL(-62), VOL(-64), VOL(-66),
  VOL(-67), VOL(-69), VOL(-70), VOL(-72), VOL(-73), VOL(-75), VOL(-76), VOL(-78), VOL(-79), VOL(-80), VOL(-81), VOL(-83), VOL(-84), VOL(-85), VOL(-86), VOL(-87),
  VOL(-88), VOL(-89), VOL(-89), VOL(-90), VOL(-91), VOL(-92), VOL(-92), VOL(-93), VOL(-93), VOL(-94), VOL(-94), VOL(-94), VOL(-95), VOL(-95), VOL(-95), VOL(-95),
  VOL(-95), VOL(-95), VOL(-95), VOL(-95), VOL(-95), VOL(-94), VOL(-94), VOL(-94), VOL(-93), VOL(-93), VOL(-92), VOL(-92), VOL(-91), VOL(-90), VOL(-89), VOL(-89),
  VOL(-88), VOL(-87), VOL(-86), VOL(-85), VOL(-84), VOL(-83), VOL(-81), VOL(-80), VOL(-79), VOL(-78), VOL(-76), VOL(-75), VOL(-73), VOL(-72), VOL(-70), VOL(-69),
  VOL(-67), VOL(-66), VOL(-64), VOL(-62), VOL(-60), VOL(-58), VOL(-57), VOL(-55), VOL(-53), VOL(-51), VOL(-49), VOL(-47), VOL(-45), VOL(-43), VOL(-41), VOL(-38),
  VOL(-36), VOL(-34), VOL(-32), VOL(-30), VOL(-28), VOL(-25), VOL(-23), VOL(-21), VOL(-19), VOL(-16), VOL(-14), VOL(-12), VOL(-9), VOL(-7), VOL(-5), VOL(-2),
};
void setup() {
  pinMode(USB_MODE_PIN, INPUT_PULLUP);
  Serial.begin(115200);
  delay(5000);
  if (digitalRead(USB_MODE_PIN) == LOW) { Serial.println(F("Safe mode: audio OFF")); return; }
#if defined(__AVR_ATmega32U4__)
  USBDevice.detach();
#endif
  I2S.setDuplicateMono(TEST_DUPLICATE_MONO);
  audio = I2S.begin();
  savedTimsk0 = TIMSK0;
#if !TEST_TIMER0_IRQ
  if (audio) TIMSK0 &= ~_BV(TOIE0);
#endif
}
void loop() {
  if (!audio) { if (Serial.available() && Serial.read() == 'd') { Serial.println(F("AVR_I2S 0.1.6 safe mode")); Serial.print(F("Late entries=")); Serial.println(I2S.lateEntryCount()); } return; }
  if (digitalRead(USB_MODE_PIN) == LOW) { I2S.end(); audio = false; TIMSK0 = savedTimsk0;
#if defined(__AVR_ATmega32U4__)
    USBDevice.attach();
#endif
    return;
  }
  int8_t s = (int8_t)pgm_read_byte(&sine[phase >> 8]);
  I2S.write(TEST_SILENCE ? 0 : (int16_t)s * 256);
  phase += 1845; // 440 Hz nominal at 15625 frames/s, if no missed frames
}
