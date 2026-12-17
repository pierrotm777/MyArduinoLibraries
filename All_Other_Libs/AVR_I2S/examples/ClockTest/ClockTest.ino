#include <AVR_I2S.h>
#define USB_MODE_PIN 8
#define TEST_LOW_RATE 1
#define TEST_SAMPLE_RATE (TEST_LOW_RATE ? 7812UL : 15625UL)
#define TEST_TONE_STEP (TEST_LOW_RATE ? 3691U : 1845U)
void setup() {
  pinMode(USB_MODE_PIN, INPUT_PULLUP);
  Serial.begin(115200);
  delay(5000);
  if (digitalRead(USB_MODE_PIN) == LOW) { Serial.println(F("Safe mode: clocks OFF")); return; }
  Serial.println(I2S.begin(TEST_SAMPLE_RATE) ? F("Clocks ON") : F("I2S init failed"));
}
void loop() {
  static uint32_t last = 0;
  if (millis() - last >= 1000) {
    last = millis();
    if (Serial) { Serial.print(F("millis=")); Serial.println(last); }
  }
}
