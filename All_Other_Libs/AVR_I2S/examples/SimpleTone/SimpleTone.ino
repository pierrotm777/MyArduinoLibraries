#include <AVR_I2S.h>
#include <avr/pgmspace.h>
#include <avr/interrupt.h>
#define TEST_TIMER0_IRQ 1  // 0 = reference without IRQs; 1 = IRQ windows during zero padding
#define USB_MODE_PIN 8
#define TEST_LOW_RATE 1
#define TEST_SAMPLE_RATE (TEST_LOW_RATE ? 7812UL : 15625UL)
#define TEST_TONE_STEP (TEST_LOW_RATE ? 3691U : 1845U)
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
  if (digitalRead(USB_MODE_PIN) == LOW) return;
  if (!I2S.begin(TEST_SAMPLE_RATE)) { Serial.println(F("I2S init failed")); return; }
#if defined(__AVR_ATmega32U4__)
  USBDevice.detach();
  // Mask USB interrupt sources during the experiment; restore before attach.
  uint8_t irqState = SREG; cli();
  uint8_t usbDeviceMask = UDIEN;
  uint8_t usbControl = USBCON;
  uint8_t endpoint = UENUM;
  uint8_t endpointMasks[7];
  UDIEN = 0;
  USBCON &= ~_BV(VBUSTE);
  for (uint8_t i = 0; i < 7; ++i) {
    UENUM = i;
    endpointMasks[i] = UEIENX;
    UEIENX = 0;
  }
  UENUM = endpoint;
  SREG = irqState;
#endif
  I2S.testToneContinuous(sine, TEST_TONE_STEP, TEST_TIMER0_IRQ != 0);
  I2S.end();
#if defined(__AVR_ATmega32U4__)
  irqState = SREG; cli();
  for (uint8_t i = 0; i < 7; ++i) {
    UENUM = i;
    UEIENX = endpointMasks[i];
  }
  UENUM = endpoint;
  USBCON = (USBCON & ~_BV(VBUSTE)) | (usbControl & _BV(VBUSTE));
  UDIEN = usbDeviceMask;
  SREG = irqState;
  USBDevice.attach();
#endif
}
void loop() {
  if (Serial.available() && Serial.read() == 'd')
    Serial.println(F("AVR_I2S 0.2.4 safe mode; audio OFF"));
}
