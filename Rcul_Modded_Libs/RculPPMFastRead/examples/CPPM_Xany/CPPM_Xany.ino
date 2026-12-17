#include <RculPPMFastRead.h>
#include <RculRxSerialFast.h>
#define CPPM_PIN 2
#define XANY_CHANNEL 5
RculPPMFastRead TinyCppmReader;
RculRxSerialFast MyRcRxSerial(&TinyCppmReader, RC_RX_SERIAL_NO_FILTER, XANY_CHANNEL, 0);
static char RxMsg[6];
void setup() {
  Serial.begin(115200);
  TinyCppmReader.trackChId(XANY_CHANNEL);
  if (!TinyCppmReader.attach(CPPM_PIN)) Serial.println(F("CPPM attach failed"));
}
void loop() {
  // Client 0 belongs to Xany. Client 7 can independently monitor CPPM frames.
  uint8_t attr = MyRcRxSerial.msgAvailable(RxMsg, sizeof(RxMsg));
  if (attr && !(attr & RC_RX_SERIAL_PENDING_NIBBLE_INDICATOR) && attr == 4 &&
      RculRxSerialFast::msgChecksumIsValid(RxMsg, attr)) {
    Serial.print(F("SW16+PROP: "));
    for (uint8_t i=0; i<attr; ++i) {
      Serial.print((uint8_t)RxMsg[i], HEX); Serial.print(' ');
    }
    Serial.println();
  }
  // Actual failsafe is application-specific; use valid Xany messages as well.
}
