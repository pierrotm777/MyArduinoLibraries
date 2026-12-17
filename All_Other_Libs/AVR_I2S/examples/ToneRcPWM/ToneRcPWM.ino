#include <AVR_I2S.h>
#include <Rcul.h>
#include <SoftRcPulseIn.h>
#include <TinyPinChange.h>
#include <RcRxSerial.h>
#include <avr/pgmspace.h>
#include <avr/interrupt.h>
// 0: original audio, 1: original audio + RC IRQ, 2: RC callback + D7 marker,
// 3: empty callback + D7 marker (measures callback overhead).
#define AUDIO_TEST_MODE 2
#if AUDIO_TEST_MODE < 0 || AUDIO_TEST_MODE > 3
#error Invalid AUDIO_TEST_MODE
#endif
#define RC_MOTOR_PIN 2
#define RCUL_PIN 3
#define ENABLE_RCUL_INPUT 0 // optional capture only; SW8 decoding disabled
SoftRcPulseIn RcPwmInputMotor;
SoftRcPulseIn RcPwmInputRcul;
RcRxSerial MyRcRxSerial(&RcPwmInputRcul, RC_RX_SERIAL_NO_FILTER, 0, 0);
#define USB_MODE_PIN 8
#define PROJECT_NAME "Sound_MYCA_AVR_I2S"
#define PROJECT_VERSION "0.2.5"
#define CONSOLE_TIMEOUT_MS 3000UL
#define SERIAL_BAUDRATE 115200

static bool consoleMode = false;
static bool audioStarted = false;
void consoleBegin();
void consolePoll();
bool consoleWait();
void audioRun();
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
// Each callback performs one short operation; no division or Serial here.
#define RC_AVERAGE_COUNT 8 // 1, 2, 4, 8 or 16
#define RC_DEADBAND_US 10
#define RC_SMOOTHING 1
#define RC_SLEW_US 24 // maximum change per new RC sample
#if RC_AVERAGE_COUNT != 1 && RC_AVERAGE_COUNT != 2 && RC_AVERAGE_COUNT != 4 && RC_AVERAGE_COUNT != 8 && RC_AVERAGE_COUNT != 16
#error RC_AVERAGE_COUNT must be a power of two between 1 and 16
#endif
static uint16_t rawMin = 65535, rawMax = 0, rawCount = 0;
static uint16_t filteredPulse = 0;
static uint16_t acceptedPulse = 0;
static uint16_t history[RC_AVERAGE_COUNT];
static uint16_t sum = 0;
static uint8_t filled = 0, pos = 0;
#if AUDIO_TEST_MODE == 2
static void rcTick() {
  static uint8_t stage = 0, age = 250;
  static uint16_t pulse = 1500, average = 1500;
  // Timeout uses callback cadence (nominal ~1.024 ms), not wall time.
  if (age < 250 && ++age == 250) {
    I2S.setRcToneStep(TEST_TONE_STEP);
    stage = 0; filled = 0; pos = 0; sum = 0;
    acceptedPulse = 0; filteredPulse = 0;
    return;
  }
  switch (stage) {
    case 0:
      if (RcPwmInputMotor.available()) stage = 1;
      break;
    case 1:
      pulse = RcPwmInputMotor.width_us();
      if (pulse < 800 || pulse > 2200) { stage = 0; break; }
      age = 0;
      stage = 2;
      break;
    case 2:
      if (pulse < rawMin) rawMin = pulse;
      if (pulse > rawMax) rawMax = pulse;
      if (rawCount != 65535) ++rawCount;
      if (pulse < 1000) pulse = 1000;
      if (pulse > 2000) pulse = 2000;
      stage = 3;
      break;
    case 3:
      if (filled < RC_AVERAGE_COUNT) {
        history[pos] = pulse; sum += pulse; ++filled;
      } else {
        sum -= history[pos]; history[pos] = pulse; sum += pulse;
      }
      pos = (pos + 1) & (RC_AVERAGE_COUNT - 1);
      stage = 4;
      break;
    case 4:
      // Until the ring fills, use the first accepted pulse as a reference.
      if (filled == RC_AVERAGE_COUNT) average = sum / RC_AVERAGE_COUNT;
      else if (filled == 1) average = pulse;
      if (!acceptedPulse || average > acceptedPulse + RC_DEADBAND_US ||
          acceptedPulse > average + RC_DEADBAND_US) acceptedPulse = average;
      stage = 5;
      break;
    case 5:
      if (!filteredPulse) filteredPulse = acceptedPulse;
#if RC_SMOOTHING
      else if (acceptedPulse > filteredPulse + RC_SLEW_US) filteredPulse += RC_SLEW_US;
      else if (filteredPulse > acceptedPulse + RC_SLEW_US) filteredPulse -= RC_SLEW_US;
#endif
      else filteredPulse = acceptedPulse;
      stage = 6;
      break;
    default: {
      uint16_t d = filteredPulse - 1000;
      uint16_t step = 923 + d + d + (d >> 1) + (d >> 2);
      I2S.setRcToneStep(TEST_LOW_RATE ? (step << 1) : step);
      stage = 0;
      break;
    }
  }
}
#endif
#if AUDIO_TEST_MODE == 3
static void emptyTick() { asm volatile("" ::: "memory"); }
#endif
void setup() {
  pinMode(USB_MODE_PIN, INPUT_PULLUP);
  Serial.begin(SERIAL_BAUDRATE);
  if (digitalRead(USB_MODE_PIN) == LOW) {
    // Upload safety: do not initialize audio, even if run is requested.
    consoleBegin();
    return;
  }
  if (consoleWait()) { consoleBegin(); return; }
  audioRun();
}
void audioRun() {
  if (digitalRead(USB_MODE_PIN) == LOW) {
    Serial.println(F("Release D8 before run."));
    consoleMode = true;
    return;
  }
  // A reset restores callback-local state; do not restart a used session.
  if (audioStarted) { Serial.println(F("Reset required to restart audio.")); return; }
  consoleMode = false;
  #if AUDIO_TEST_MODE == 1 || AUDIO_TEST_MODE == 2
  if (RcPwmInputMotor.attach(RC_MOTOR_PIN) < 0) { Serial.println(F("RC attach failed")); consoleBegin(); return; }
  #if ENABLE_RCUL_INPUT
  if (RcPwmInputRcul.attach(RCUL_PIN) < 0) {
    RcPwmInputMotor.detach(); Serial.println(F("RCUL attach failed")); consoleBegin(); return;
  }
  #endif
  #endif
  if (!I2S.begin(TEST_SAMPLE_RATE)) {
#if AUDIO_TEST_MODE == 1 || AUDIO_TEST_MODE == 2
#if ENABLE_RCUL_INPUT
    RcPwmInputRcul.detach();
#endif
    RcPwmInputMotor.detach();
#endif
    Serial.println(F("I2S init failed")); consoleBegin(); return;
  }
  audioStarted = true;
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
#if AUDIO_TEST_MODE == 2
  I2S.testToneRcContinuous(sine, TEST_TONE_STEP, rcTick);
#elif AUDIO_TEST_MODE == 3
  I2S.testToneRcContinuous(sine, TEST_TONE_STEP, emptyTick);
#else
  I2S.testToneContinuous(sine, TEST_TONE_STEP, true);
#endif
#if AUDIO_TEST_MODE == 1 || AUDIO_TEST_MODE == 2
  #if ENABLE_RCUL_INPUT
  RcPwmInputRcul.detach();
  #endif
  RcPwmInputMotor.detach();
#endif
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
  consoleMode = true;
}
void loop() {
  if (consoleMode) consolePoll();
}
