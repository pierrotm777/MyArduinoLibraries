#pragma once
#include <Arduino.h>
// Optional timing marker on D7 (ATmega32U4): RC callback / ADPCM work.
// Disabled for normal operation. Two-cycle placeholders preserve I2S timing.
#define AVR_I2S_TIMING_DEBUG 0
#define AVR_I2S_VERSION "0.3.1"
// Independent experimental SD reader. 0 removes the FatLite dependency.
#define AVR_I2S_SD_STREAM 1
#if AVR_I2S_SD_STREAM
class AVR_SD_Stream;
#endif
// Experimental pin routing on Pro Micro only. 1 = D2/PD1 (no TWI),
// 0 = original D16/PB2 (I2C FRAM). Configure here for all translation units.
#define AVR_I2S_DATA_ON_D2 0 //0=> I2S DATA sur D16
#if defined(__AVR_ATmega32U4__) && !AVR_I2S_DATA_ON_D2
#define AVR_I2S_HAS_I2C_FRAM 1
#else
#define AVR_I2S_HAS_I2C_FRAM 0
#endif
// Experimental rounded motor gain, still 8-bit I2S. Set to 0 for A/B tests.
#define AVR_I2S_MOTOR_PRECISE_GAIN 1
// Optimized mixed ADPCM decoder and distribution of the extra motor decode.
#define AVR_I2S_MIX_FAST_DECODE 1
#define AVR_I2S_MIX_EXTRA_LEFT 1
#if F_CPU != 16000000UL
#error AVR_I2S requires a 16 MHz AVR
#endif
#if defined(__AVR_ATmega328P__) || defined(__AVR_ATmega328PB__)
#define AVR_I2S_BCLK 9
#define AVR_I2S_LRCLK 11
#define AVR_I2S_DATA 12
#elif defined(__AVR_ATmega32U4__)
// Timer4 OC4B releases Timer1 for ICP1.
#define AVR_I2S_BCLK 10
#define AVR_I2S_LRCLK 5
#if AVR_I2S_DATA_ON_D2
#define AVR_I2S_DATA 2
#else
#define AVR_I2S_DATA 16
#endif
#elif defined(__AVR_ATmega2560__)
#define AVR_I2S_BCLK 11
#define AVR_I2S_LRCLK 5
#define AVR_I2S_DATA 12
#else
#error Unsupported AVR
#endif
class AVR_I2S {
public:
  // 7812 selects 7812.5 Hz; 15625 selects 15625 Hz.
  bool begin(uint32_t rate = 15625, uint8_t bits = 16);
  void end();
  // D7 timing marker (only when enabled above).
  static inline __attribute__((always_inline)) void initTimingDebug() {
#if defined(__AVR_ATmega32U4__) && AVR_I2S_TIMING_DEBUG
    DDRE |= _BV(PE6); PORTE &= ~_BV(PE6);
#endif
  }
  // Native USB on ATmega32U4 only. Call outside the audio reader.
  static void suspendUSB();
  static void resumeUSB();
  // Deferred reconnect: service from the foreground only, never from audio.
  static void resumeUSBAsync();
  static bool serviceUSB();
  // Diagnostic: optional IRQs during playback; exits on D8 LOW. Table: 256 signed bytes in PROGMEM.
  void testToneContinuous(const int8_t *table, uint16_t step = 1845, bool enableInterrupts = false);
  // Experimental: short callback in a zero-padding window every 16 frames.
  // Callback executes with IRQs masked; no Serial, delay, or lengthy work.
  void testToneRcContinuous(const int8_t *table, uint16_t step, void (*tick)());
  // Read after playback stops; 16-bit counters wrap at 65536.
  uint16_t rcDeferredCount() const;
  uint16_t rcLateCount() const;
  // Fixed-rate PCM8 in near PROGMEM, one sample per stereo frame.
  void playPcmFixed(const int8_t *table, uint16_t length, bool timer0Windows = true);
  // Experimental fixed-rate IMA ADPCM, Audio2Header low-nibble-first format.
  void playAdpcmFixed(const uint8_t *table, uint16_t length, int16_t predictor, uint8_t index, uint8_t volume = 25, bool timer0Windows = true);
  // Experimental variable-rate ADPCM, Q8 step 256..512.
  void playAdpcmVariable(const uint8_t *table, uint16_t length, int16_t predictor, uint8_t index, uint8_t volume, void (*tick)());
  struct AdpcmClip {
    const uint8_t *data;
    uint16_t samples;
    int16_t predictor;
    uint8_t index;
    // Optional FRAM source (ATmega32U4): data == 0, I2C device + byte offset.
    uint16_t framOffset;
    uint8_t framDevice;
  };
#if defined(__AVR_ATmega32U4__)
  // Polled FRAM access: only while audio is stopped. 400 kHz at 16 MHz.
  static void framBegin();
  static void framEnd();
  static bool framProbe(uint8_t device);
  static bool framRead(uint8_t device, uint16_t addr, uint8_t *data, uint8_t n);
  static bool framWrite(uint8_t device, uint16_t addr, const uint8_t *data, uint8_t n);
  static bool framMatchesFlash(uint8_t device, uint16_t addr, const uint8_t *flash, uint16_t n);
  // M1 motor image, with optional STA/STP and mandatory matching Flash IDL.
  static bool readMotorFramHeader(uint8_t device, AdpcmClip &Sta, AdpcmClip &Stp,
                                  const AdpcmClip &IdlFlash, uint16_t idleBytes);
  static bool framErase(uint8_t device); // Erase to 0xFF and verify.
#endif
  // Mixed ADPCM; optional fixed-rate start/stop clips; variable-rate idle.
  void playAdpcmMixed(const uint8_t *table, uint16_t length, int16_t predictor, uint8_t index, uint8_t volume,
                      const uint8_t *aux, uint16_t auxSamples, int16_t auxPred, uint8_t auxIdx, uint8_t auxVolume, void (*tick)(), bool motorInitiallyOn = false, const AdpcmClip *start = 0, const AdpcmClip *stop = 0);
#if AVR_I2S_SD_STREAM
  // Source prepared and prefilled before begin(); returns on stop or SD fault.
  void playAdpcmSd(AVR_SD_Stream &source, uint8_t volume, void (*tick)());
#endif
  bool adpcmAuxBusy() const;
  bool adpcmMotorBusy() const;
  void requestMixedExit();
  void setAdpcmMotorEnabled(bool enabled);
  void triggerAdpcmAux();
#if defined(__AVR_ATmega32U4__)
  // Change both gains from a short foreground audio callback (0..100%).
  void setAdpcmMixedVolumes(uint8_t motor, uint8_t aux);
  void enableFramAux(uint8_t address = 0x50);
  void triggerFramAux(uint16_t offset, uint16_t samples, int16_t pred, uint8_t index, uint8_t volume);
#endif
  void playPcmVariable(const int8_t *table, uint16_t length, void (*tick)());
  void setRcToneStep(uint16_t step); // call only from the audio callback
  void setDuplicateMono(bool enable) { duplicateMono = enable; }
  // Experimental blocking mono output: upper 8 bits of a signed PCM16 sample.
  bool write(int16_t sample);
  // Counts observed late entries/retries, not an exact lost-frame count.
  uint32_t lateEntryCount() const { return lateEntries; }
  uint32_t getSampleRate() const { return running ? sampleRate : 0; }
  uint8_t getBclkPin() const { return AVR_I2S_BCLK; }
  uint8_t getLrclkPin() const { return AVR_I2S_LRCLK; }
  uint8_t getDataPin() const { return AVR_I2S_DATA; }
private:
  void testToneWindowed(const int8_t *table, uint16_t step);
  uint32_t sampleRate = 15625; // 7812 denotes 7812.5 Hz
  bool running = false;
  bool firstWrite = true;
  bool duplicateMono = false;
  uint32_t lateEntries = 0;
};
extern AVR_I2S I2S;
