#include <AVR_I2S.h>
#include <AVR_FatLite.h>
#include <AVR_SD_SPI.h>
#include <AVR_SD_Stream.h>
#include <Rcul.h>
#include <RculRxSerialFast.h>
#include <RculPWMFastRead.h>
#include <avr/pgmspace.h>
#include <EEPROM.h>

#define PROJECT_NAME "Sound_MYCA_AVR_I2S"
#define PROJECT_VERSION "0.3.1-SD-IDL-test"
#if !AVR_I2S_SD_STREAM || !AVR_I2S_DATA_ON_D2
#error Enable AVR_I2S_SD_STREAM and AVR_I2S_DATA_ON_D2 in AVR_I2S.h
#endif
#define SD_CS 9
#define FRAM_CS 8
#define MOTOR_FILE "/ENGINES/VAPEUR/IDL.WAV"
static AVR_SD_SPI card(SD_CS,8000000UL);
static AVR_FatLite fat(AVR_SD_SPI::readCallback,&card);
static AVR_SD_Stream stream;
static bool sdReady=false, sdFault=false;
static uint8_t sdMinFill=0;
static uint16_t sdSectors=0;



// Fixed Pro Micro 5 V / 16 MHz pinout (ATmega32U4).
// I2S: BCLK D10, LRCLK D5, DATA D2 or D16 (AVR_I2S.h).
// D2 mode: disconnect I2C FRAM; IDL streamed from SD. Optional timing diagnostic D7.
#if !defined(__AVR_ATmega32U4__)
#error Sound_MYCA_AVR_I2S requires an ATmega32U4 Pro Micro
#endif
#define RC_MOTOR_PIN          0 // PD2 / INT2
#define RCUL_PIN              4 // PD4 / ICP1 (Timer1)
#define RC_LED_PIN            6 // PD7
#define RC_LED_TIMEOUT_MS     500U
// Optional progressive sound volume on D1 (PD3 / INT3).
// Proportional gain: 1500=half, 2000=full; OFF <=1100, ON >=1140 us.
#define ENABLE_RC_VOLUME      1
#define RC_VOLUME_PIN         1
#define RC_VOLUME_OFF_US      1100U // Stop I2S below the active volume range
#define RC_VOLUME_ON_US       1140U // 40 us hysteresis for restart
#define ENABLE_RCUL_DEBUG     0 // console x, counters and periodic print
#define ENABLE_FRAM_ERASE     0 // console fe / fe yes; loader is unaffected
#define ENABLE_VERBOSE_STATUS 0 // sample counts and deferred callback counter
#define ENABLE_CONSOLE_SOUND_TEST 0 // s 1 / s 2; normal RCUL playback unchanged

#define RCUL_MSG_MAX_BYTES    6
#define RCUL_SW16_NIBBLE_LEN  6

#define ENABLE_FRAM_AUX       AVR_I2S_HAS_I2C_FRAM
#define ENABLE_RCUL           1

#define CONSOLE_TIMEOUT_MS    3000UL
#define SERIAL_BAUDRATE       115200

#define MOTOR_START_THRESHOLD_US 1100
#define MOTOR_STOP_DELAY_MS 5000U
#define MOTOR_STA_ENABLED AVR_I2S_HAS_I2C_FRAM // Play start clip once
#define MOTOR_STP_ENABLED AVR_I2S_HAS_I2C_FRAM // Play stop clip once from FRAM

#define MOTOR_VOLUME      25
#define AUX_VOLUME        20

#if MOTOR_VOLUME > 100 || AUX_VOLUME > 100 || MOTOR_VOLUME < 0 || AUX_VOLUME < 0
#error Invalid volume
#endif

// Non-volatile application settings. EEPROM address 0, format version 2.
enum ModelMode : uint8_t { MODEL_PLANE = 0, MODEL_BOAT = 1 };
static const uint16_t NV_MAGIC = 0x534D;
static const uint8_t NV_VERSION = 2;
static struct {
  uint16_t Magic;
  uint8_t Version;
  struct {
    uint8_t MotorVolume;
    uint8_t AuxVolume;
    uint8_t model_mode;
  } Config;
} Nv;

static void nvDefaults() {
  Nv.Magic = NV_MAGIC;
  Nv.Version = NV_VERSION;
  Nv.Config.MotorVolume = MOTOR_VOLUME;
  Nv.Config.AuxVolume = AUX_VOLUME;
  Nv.Config.model_mode = MODEL_PLANE;
}

static void nvLoad() {
  EEPROM.get(0, Nv);
  if (Nv.Magic != NV_MAGIC || Nv.Config.MotorVolume > 100 ||
      Nv.Config.AuxVolume > 100) nvDefaults();
  else if (Nv.Version == 1) {
    // Preserve both existing volume settings when migrating the older EEPROM format.
    Nv.Config.model_mode = MODEL_PLANE;
    Nv.Version = NV_VERSION;
    EEPROM.put(0, Nv);
  } else if (Nv.Version != NV_VERSION || Nv.Config.model_mode > MODEL_BOAT) nvDefaults();
}

static void nvSave() {
  EEPROM.put(0, Nv); // Arduino EEPROM.put updates only changed bytes.
}

#include "FramSounds.h"
RculPWMFastRead RcPwmInputMotor;
RculPWMFastRead RcPwmInputRcul;
#if ENABLE_RC_VOLUME
RculPWMFastRead RcPwmInputVolume;
static uint8_t volumeScale = 0; // Q6: 0=OFF, 32=half, 64=full/default
#endif

RculRxSerialFast MyRcRxSerial(&RcPwmInputRcul, RC_RX_SERIAL_NO_FILTER, 0, 0);

/* Possible values to compute a shifting average in order to smooth the received pulse width */
#define AVG_WITH_4_VALUES      2
#define AVERAGE_LEVEL          AVG_WITH_4_VALUES
/* Macro for average */
#define AVERAGE(ValueToAverage,LastReceivedValue,AverageLevelInPowerOf2)  ValueToAverage=(((ValueToAverage)*((1<<(AverageLevelInPowerOf2))-1)+(LastReceivedValue))/(1<<(AverageLevelInPowerOf2)))

static uint16_t filteredPulse = 1000;
static uint16_t motorRequestPulse = 1000;
static bool rcLedPulseSeen = false;
static bool rcLedSignal = false;
static bool framOK = false, audioActive = false;
static bool motorFramOK = false;
static AVR_I2S::AdpcmClip Sta, Stp;
static uint8_t pendingAux = 0;
static bool consoleMode = false;
#if ENABLE_CONSOLE_SOUND_TEST
static bool consoleSoundTest = false;
#else
static const bool consoleSoundTest = false;
#endif
static bool inputsReady = false;
static uint8_t sw8State = 0;
#if ENABLE_RCUL_DEBUG
static uint16_t rculValid = 0, rculInvalid = 0;
static bool rculDebugEnabled = false;
static uint32_t lastRculDebugMs = 0;
#endif

// Normalize both model types to the original 1000..2000 motor scale.
// PLANE preserves the original raw request (including the existing clamp stage).
// BOAT: 1500 -> 1000; 1000 or 2000 -> 2000 (same pitch both directions).
static uint16_t modelMotorPulse(uint16_t pulse) {
  if (Nv.Config.model_mode == MODEL_PLANE) return pulse;
  if (pulse < 1000) pulse = 1000;
  if (pulse > 2000) pulse = 2000;
  return 1000U + 2U * (pulse >= 1500 ? pulse - 1500 : 1500 - pulse);
}

static void rcTick() {
  static uint8_t stage = 0, age = 125;
  static uint16_t pulse = 1000;
  // Timeout uses callback cadence (nominal ~2.048 ms), not wall time.
  if (age < 125 && ++age == 125) {
    I2S.setRcToneStep(262);
    stage = 0; filteredPulse = motorRequestPulse = 1000;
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
      rcLedPulseSeen = true;
      pulse = modelMotorPulse(pulse);
      motorRequestPulse = pulse;
      stage = 2;
      break;
    case 2:
      if (pulse < 1000) pulse = 1000;
      if (pulse > 2000) pulse = 2000;
      stage = 3;
      break;
    case 3:
      AVERAGE(filteredPulse, pulse, AVERAGE_LEVEL);
      stage = 4;
      break;
    default: {
      uint16_t d = filteredPulse > MOTOR_START_THRESHOLD_US ? filteredPulse - MOTOR_START_THRESHOLD_US : 0;
      uint16_t step = 256 + (d >> 3) + (d >> 6);
      if (filteredPulse >= 1997) step = 384; // integer average can settle 3 us below target
      if (step > 384) step = 384;
      // 8 kHz source at 7812.5 Hz I2S: Q8 ratio approximated by 131/128.
      I2S.setRcToneStep((uint16_t(step*131U)+64U)>>7);
      stage = 0;
      break;
    }
  }
}

// The mixed reader manages the optional STA/STP transitions.
enum MotorState : uint8_t { MOTOR_OFF, MOTOR_STA, MOTOR_IDL, MOTOR_STP };
static MotorState motorState = MOTOR_OFF;
// Read only once per dedicated callback slot. The gain update is in another
// slot, keeping RC reception and the mixed ADPCM decoder independent.
#if ENABLE_RC_VOLUME
static uint8_t requestedVolumeScale = 0;
static void volumeReadTick() {
  // No PWM (including an unconnected D1): use configured EEPROM volumes.
  static uint8_t age = 0, transitionCount = 0;
  if (!RcPwmInputVolume.available()) {
    if (age < 32 && ++age == 32) { requestedVolumeScale = 64; transitionCount = 0; }
    return;
  }
  const uint16_t us = RcPwmInputVolume.width_us();
  if (us < 800 || us > 2200) {
    if (age < 32 && ++age == 32) { requestedVolumeScale = 64; transitionCount = 0; }
    return;
  }
  age = 0;
  // Only validate transitions into/out of OFF, not three identical gain steps.
  // A changing PWM or ISR measurement jitter must not freeze the volume.
  if (requestedVolumeScale) {
    if (us <= RC_VOLUME_OFF_US) {
      if (++transitionCount >= 3) { requestedVolumeScale = 0; transitionCount = 0; }
      return;
    }
  } else {
    if (us < RC_VOLUME_ON_US) { transitionCount = 0; return; }
    if (++transitionCount < 3) return;
  }
  transitionCount = 0;
  // Map 1000..2000 us to 0..64 without division in the RC callback.
  // OFF/ON thresholds above gate playback independently of this linear gain.
  // Quantization is approximately 16 us; endpoints and midpoint are exact.
  uint8_t next;
  if (us <= 1000) next = 0;
  else if (us >= 2000) next = 64;
  else {
    const uint16_t d = us - 1000U;
    next = uint8_t((d + (d >> 5) + 8U) >> 4);
  }
  requestedVolumeScale = next;
}
#endif
static inline bool soundEnabled() {
#if ENABLE_RC_VOLUME
  return volumeScale != 0;
#else
  return true;
#endif
}
static inline uint8_t effectiveVolume(uint8_t volume) {
#if ENABLE_RC_VOLUME
  if (volumeScale != 64) {
    // Round to the nearest integer percent, with exact halves rounded down
    // (25% at half scale still gives the original 12%).
    const uint8_t scaled = uint8_t((uint16_t(volume) * volumeScale + 31U) >> 6);
    // Do not round a nonzero configured volume down to mute while enabled.
    return (!scaled && volume && volumeScale) ? 1 : scaled;
  }
#endif
  return volume;
}
#if ENABLE_RC_VOLUME
static void volumeApplyTick() {
  if (requestedVolumeScale == volumeScale) return;
  volumeScale = requestedVolumeScale;
  if (!volumeScale) {
    pendingAux = 0;
    motorState = MOTOR_OFF;
    if (audioActive) I2S.requestMixedExit(); // no STP: sound master OFF
  } else if (audioActive) {
    I2S.setAdpcmMixedVolumes(effectiveVolume(Nv.Config.MotorVolume),
                            effectiveVolume(Nv.Config.AuxVolume));
  }
}
#endif
static void motorTick() {
  static uint16_t lowSince = 0;
  static bool lowPending = false;
  const uint16_t now = (uint16_t)millis();

  // PWM presence indicator, independent of motor state and throttle.
  static uint16_t rcLedLastPulse = 0;
  if (rcLedPulseSeen) {
    rcLedPulseSeen = false;
    rcLedLastPulse = now;
    if (!rcLedSignal) {
      rcLedSignal = true;
      digitalWrite(RC_LED_PIN, LOW);
    }
  } else if (rcLedSignal && (uint16_t)(now - rcLedLastPulse) >= RC_LED_TIMEOUT_MS) {
    rcLedSignal = false;
    digitalWrite(RC_LED_PIN, HIGH);
  }

  if (!soundEnabled()) { lowPending = false; return; }
  if (motorRequestPulse >= MOTOR_START_THRESHOLD_US) {
    lowPending = false;
    if (motorState == MOTOR_OFF) {
      motorState = MOTOR_IDL;
      I2S.setAdpcmMotorEnabled(true);
    }
  } else if (motorState == MOTOR_IDL) {
    if (!lowPending) { lowSince = now; lowPending = true; }
    else if ((uint16_t)(now - lowSince) >= MOTOR_STOP_DELAY_MS) {
      motorState = MOTOR_OFF;
      lowPending = false;
      I2S.setAdpcmMotorEnabled(false);
    }
  }
}

// Independent RCUL receiver. Split reception and validation across windows.
static void rculTick() {
  static uint8_t RxMsg[RCUL_MSG_MAX_BYTES], RxMsgAttr = 0;
  if (!RxMsgAttr) {
    RxMsgAttr = MyRcRxSerial.msgAvailable((char *)RxMsg, sizeof(RxMsg));
    return;
  }
  const uint8_t rxBytes = RxMsgAttr & ~RC_RX_SERIAL_PENDING_NIBBLE_INDICATOR;
  const uint8_t rxNibbles = (rxBytes * 2) +
    ((RxMsgAttr & RC_RX_SERIAL_PENDING_NIBBLE_INDICATOR) ? 1 : 0);
  bool checksumOK = false;
  if (rxNibbles == RCUL_SW16_NIBBLE_LEN) {
    checksumOK = RculRxSerialFast::msgChecksumIsValid((char *)RxMsg, RxMsgAttr);
  }
  if (checksumOK) {
    const uint8_t RisingEdges = RxMsg[0] & ~sw8State;
    sw8State = RxMsg[0]; // SW9..SW16
#if ENABLE_RCUL_DEBUG
    if (consoleMode) ++rculValid;
#endif
    if (!consoleMode && soundEnabled() && framOK && !pendingAux && !I2S.adpcmAuxBusy()) {
      if (RisingEdges & 1) pendingAux = 1; // SW9
      else if (RisingEdges & 2) pendingAux = 2; // SW10
    }
  }
#if ENABLE_RCUL_DEBUG
  else if (consoleMode) ++rculInvalid;
#endif
  RxMsgAttr = 0;
}

void consoleBegin();
static bool initInputs();
static void refreshFramSignature();
void consolePoll();
#if ENABLE_RCUL_DEBUG
void updateRculDebug();
#endif
bool consoleWait();
void audioRun();
static void startPlayback();
#if ENABLE_CONSOLE_SOUND_TEST
void consoleTestSound(uint8_t sound);
#endif
void loop();

static bool prepareSd() {
  // Disable the future FRAM before initializing SD.
  digitalWrite(FRAM_CS,HIGH); pinMode(FRAM_CS,OUTPUT);
  AVR_FatLite::File f; AVR_FatLite::Wav w;
  if(!card.begin() || !fat.mount() || !fat.open(MOTOR_FILE,f) || !fat.wavInfo(f,w) || !stream.prepare(fat,f,w,card)) return false;
  return true;
}
void setup() {
#if !AVR_I2S_HAS_I2C_FRAM
  TWCR = 0; // Release the former SDA pin before any audio starts.
#endif
  nvLoad();
  I2S.initTimingDebug();
  pinMode(RC_LED_PIN, OUTPUT);
  digitalWrite(RC_LED_PIN, HIGH);
  Serial.begin(SERIAL_BAUDRATE);
  initInputs();
  sdReady=prepareSd();
  if (consoleWait()) { consoleBegin(); return; }
  audioRun();
}

// Initialize RC inputs once, including when starting in console mode.
static bool initInputs() {
  if (!inputsReady) {
    refreshFramSignature();
    if (RcPwmInputMotor.attach(RC_MOTOR_PIN) < 0) { Serial.println(F("RC attach ERR")); return false; }
#if ENABLE_RCUL
    if (RcPwmInputRcul.attach(RCUL_PIN) < 0) { Serial.println(F("RCUL attach ERR")); return false; }
#endif
#if ENABLE_RC_VOLUME
    if (RcPwmInputVolume.attach(RC_VOLUME_PIN, 800, 2200) < 0) { Serial.println(F("RC attach ERR")); return false; }
#endif
    inputsReady = true;
  }
  return inputsReady;
}

void audioRun() {
  if (!inputsReady) { consoleBegin(); return; }
#if AVR_I2S_HAS_I2C_FRAM
  Serial.println(framOK ? F("FRAM signature OK") : F("FRAM OFF/ERR"));
#else
  Serial.println(sdReady ? F("DATA D2 / SD IDL OK") : F("SD IDL ERR"));
#endif
  consoleMode = false;
  Serial.println(F("Standby: USB ON"));
}

// Shared trigger for normal RCUL playback and console sound tests.
static void triggerPendingAux() {
  const uint8_t volume = consoleSoundTest ? Nv.Config.AuxVolume : effectiveVolume(Nv.Config.AuxVolume);
  if (pendingAux == 1) I2S.triggerFramAux(BRUME_ADDR, BRUME_SAMPLES, BRUME_PRED, 0, volume);
  else if (pendingAux == 2) I2S.triggerFramAux(MOUETTE_ADDR, MOUETTE_SAMPLES, MOUETTE_PRED, 0, volume);
  pendingAux = 0;
}

#if ENABLE_CONSOLE_SOUND_TEST
// No RC processing or Serial access in this diagnostic callback.
static void consoleSoundTick() {
  if (pendingAux) triggerPendingAux();
  else if (!I2S.adpcmAuxBusy()) I2S.requestMixedExit();
}

void consoleTestSound(uint8_t sound) {
  if (!framOK) { Serial.println(F("FRAM unavailable")); return; }
  pendingAux = sound;
  consoleSoundTest = true;
  Serial.println(F("Playing; reopen USB monitor after sound"));
  Serial.flush();
  delay(100);
  startPlayback();
  consoleSoundTest = false;
  pendingAux = 0;
  consoleMode = true;
}

#endif

static void startPlayback() {
  if (!sdReady || sdFault) return;
  if (!stream.start()) { sdFault=true; motorState=MOTOR_OFF; return; }
  if (!I2S.begin(7812)) { stream.stop(); consoleBegin(); return; }
  if (I2S.serviceUSB()) Serial.flush();
  audioActive=true;
  I2S.suspendUSB();
  I2S.playAdpcmSd(stream, effectiveVolume(Nv.Config.MotorVolume), loop);
  I2S.end();
  stream.stop();
  sdMinFill=stream.minFill(); sdSectors=stream.sectorsRead();
  if(stream.error()!=AVR_SD_Stream::OK) { sdFault=true; motorState=MOTOR_OFF; }
  audioActive=false;
  I2S.resumeUSBAsync();
}

void loop() {
  if (consoleMode) {
#if ENABLE_RCUL
    if (inputsReady) rculTick();
#endif
    if (I2S.serviceUSB()) {
#if ENABLE_RCUL_DEBUG
      updateRculDebug();
#endif
      consolePoll();
    }
    return;
  }
  if (!audioActive) {
    if (!inputsReady) return;
    if (I2S.serviceUSB() && Serial.available()) {
      int c=Serial.read();
      if (c=='\r' || c=='\n') { consoleBegin(); return; }
    }
    // Approximate the audio callback cadence while the clocks are stopped.
    static uint32_t last=0;
    uint32_t now=micros();
    if (now-last<1024UL) return;
    last=now;
  }
  static uint8_t slot=0;
  if (!(slot & 1)) rcTick();
  else if (slot==1) {
    motorTick();
  } else if (slot==3 && audioActive) {
    // Check session completion separately from RCUL decoding.
    if (motorState==MOTOR_OFF && !I2S.adpcmMotorBusy() && !pendingAux && !I2S.adpcmAuxBusy()) I2S.requestMixedExit();
  }
#if ENABLE_RC_VOLUME
  else if (slot==5) volumeReadTick();
  else if (slot==7) volumeApplyTick();
#endif
#if ENABLE_RCUL
  else if (audioActive && pendingAux) {
    triggerPendingAux();
  } else {
    rculTick();
  }
#endif
  slot=(slot+1)&15;
  if (!audioActive && sdFault && motorRequestPulse<MOTOR_START_THRESHOLD_US) { sdFault=false; motorState=MOTOR_OFF; }
  if (!audioActive && sdReady && !sdFault && soundEnabled() && motorState==MOTOR_IDL) startPlayback();
}
