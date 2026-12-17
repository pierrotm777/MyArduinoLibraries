#include <RculPPMFastRead.h>
RculPPMFastRead CppmReader;
#define CPPM_PIN 2
void setup() {
  Serial.begin(115200);
  CppmReader.trackChId(5); // Only needed in single-channel mode or RCUL_NO_CH.
  if (!CppmReader.attach(CPPM_PIN)) Serial.println(F("CPPM pin not supported"));
}
void loop() {
  if (CppmReader.isSynchro()) {
    static uint32_t last;
    if (millis() - last < 200) return;
    last = millis();
    Serial.print(F("Period=")); Serial.print(CppmReader.cppmPeriod_us());
    Serial.print(F(" us CH=")); Serial.print(CppmReader.detectedChannelNb());
    for (uint8_t ch=1; ch<=CppmReader.detectedChannelNb(); ++ch) {
#if RCUL_PPM_FAST_SINGLE_CHANNEL
      if (ch != 5) continue;
#endif
      Serial.print(' '); Serial.print(CppmReader.width_us(ch));
    }
    Serial.println();
  }
}
