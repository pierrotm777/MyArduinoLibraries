#include <RculEspNow.h>
#include <RcBusRx.h>

using namespace RculEspNow;

// Remplacer par la MAC STA de la carte esclave.
static const uint8_t SLAVE_MAC[6] = {0x24, 0x6F, 0x28, 0x00, 0x00, 0x01};
static constexpr uint32_t MODEL_ID = 0x12345678;
static constexpr uint8_t MASTER_NODE = 1;
static constexpr uint8_t SOUND_NODE = 2;

Link link;
RcBusMaster rcMaster;
uint32_t nextTransaction = 1;

static void onAck(const PacketHeader&, const AckPayload& ack,
                  const uint8_t[6], int8_t, void*) {
  Serial.printf("ACK transaction=%lu result=%u error=%u\n",
                static_cast<unsigned long>(ack.transactionId), ack.result, ack.error);
}

void setup() {
  Serial.begin(115200);
  delay(500);

  Link::Config config{};
  config.role = Link::Role::Master;
  config.modelId = MODEL_ID;
  config.nodeId = MASTER_NODE;
  config.channel = 1;

  if (!link.begin(config) || !link.addPeer(SLAVE_MAC)) {
    Serial.println("RculEspNow MASTER init failed");
    return;
  }
  link.onAck(onAck);

  // RcBusRx doit avoir ete configure auparavant avec le protocole et l'UART
  // physiques. Exemple L&S : RcBusRx.setProto(...), puis serialAttach(&Serial2).
  RcBusMaster::Config input{};
  input.sourceProtocol = SourceProtocol::Ibus;
  input.periodMs = 10;
  input.callRcBusProcess = false; // L&S appelle deja process() dans sa tache RC.
  rcMaster.begin(link, input);
  Serial.println("MASTER ready. Envoyer 1..5 dans le moniteur pour tester RemoteSound.");
}

void loop() {
  link.tick();
  rcMaster.tick(); // RcBusRx -> 16 voies -> SBUS25 -> ESP-NOW.

  if (Serial.available()) {
    const char c = static_cast<char>(Serial.read());
    if (c >= '1' && c <= '5') {
      ActionPayload action{};
      action.transactionId = nextTransaction++;
      action.domain = static_cast<uint8_t>(ActionDomain::RemoteSound);
      action.action = static_cast<uint8_t>(RemoteSoundAction::Play);
      action.resource = static_cast<uint16_t>(c - '0');
      action.value = 1; // répétitions ; 0 = boucle selon l'adaptateur Sound
      link.sendActionTo(SLAVE_MAC, SOUND_NODE, action, true);
    }
  }
}
