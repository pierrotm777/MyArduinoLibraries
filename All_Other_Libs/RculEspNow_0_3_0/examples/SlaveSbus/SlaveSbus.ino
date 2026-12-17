#include <RculEspNow.h>
#include <string.h>

using namespace RculEspNow;

// Remplacer par la MAC STA de Light & Servo maître.
static const uint8_t MASTER_MAC[6] = {0x24, 0x6F, 0x28, 0x00, 0x00, 0x02};
static constexpr uint32_t MODEL_ID = 0x12345678;
static constexpr uint8_t LOCAL_NODE = 3;

Link link;
SbusBridge bridge;
uint32_t lastPrintMs = 0;

// Dans Light & Servo/Mini/Sound, remplacer le compteur par :
//   static void sbusSink(const uint8_t* frame, void*) {
//     gEsnUart.pushRx(frame, 25);
//   }
static void sbusSink(const uint8_t frame[SBUS_FRAME_SIZE], void*) {
  static uint32_t count = 0;
  ++count;
  if ((count % 50) == 0) {
    Serial.printf("SBUS frames=%lu start=%02X end=%02X\n",
                  static_cast<unsigned long>(count), frame[0], frame[24]);
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);

  Link::Config config{};
  config.role = Link::Role::Node;
  config.modelId = MODEL_ID;
  config.nodeId = LOCAL_NODE;
  config.channel = 1;
  config.hasMasterMac = true;
  memcpy(config.masterMac, MASTER_MAC, 6);

  if (!link.begin(config)) {
    Serial.println("RculEspNow SLAVE init failed");
    return;
  }
  bridge.begin(link, sbusSink);
  Serial.println("SLAVE ready");
}

void loop() {
  link.tick();
  const uint32_t now = millis();
  if (now - lastPrintMs >= 500) {
    lastPrintMs = now;
    Serial.printf("control=%s age=%lu valid=%lu invalid=%lu foreign=%lu\n",
                  link.controlTimedOut(150) ? "LOST" : "OK",
                  static_cast<unsigned long>(now - link.lastValidControlMs()),
                  static_cast<unsigned long>(link.counters().validRx),
                  static_cast<unsigned long>(link.counters().invalidRx),
                  static_cast<unsigned long>(link.counters().foreignModel));
  }
}
