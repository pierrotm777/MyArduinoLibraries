#include <RculEspNow.h>
#include <string.h>

using namespace RculEspNow;

static const uint8_t MASTER_MAC[6] = {0x24, 0x6F, 0x28, 0x00, 0x00, 0x02};
static constexpr uint32_t MODEL_ID = 0x12345678;
static constexpr uint8_t MASTER_NODE = 1;
static constexpr uint8_t SOUND_NODE = 2;

Link link;
uint32_t lastTransaction = 0;

// Adaptateur de démonstration. Dans Sound & Smoke, ces deux fonctions appellent
// SoundTask_remoteAction(), qui réutilise FX_ACTION_1..FX_ACTION_5.
static AckResult remoteSoundPlay(uint8_t action1, uint8_t repeatCount) {
  Serial.printf("RemoteSound PLAY action=%u repeat=%u\n", action1, repeatCount);
  return action1 >= 1 && action1 <= 5 ? AckResult::Ok : AckResult::InvalidResource;
}

static AckResult remoteSoundStop(uint8_t action1) {
  Serial.printf("RemoteSound STOP action=%u\n", action1);
  return action1 >= 1 && action1 <= 5 ? AckResult::Ok : AckResult::InvalidResource;
}

static void onAction(const PacketHeader& header, const ActionPayload& action,
                     const uint8_t sourceMac[6], int8_t, void*) {
  AckResult result = AckResult::InvalidAction;

  if (action.transactionId == lastTransaction) {
    result = AckResult::Ok; // doublon applicatif : ACK sans rejouer
  } else if (action.domain == static_cast<uint8_t>(ActionDomain::RemoteSound)) {
    if (action.action == static_cast<uint8_t>(RemoteSoundAction::Play)) {
      result = remoteSoundPlay(static_cast<uint8_t>(action.resource),
                               static_cast<uint8_t>(action.value));
    } else if (action.action == static_cast<uint8_t>(RemoteSoundAction::Stop)) {
      result = remoteSoundStop(static_cast<uint8_t>(action.resource));
    }
    if (result == AckResult::Ok) lastTransaction = action.transactionId;
  }

  if (header.flags & HeaderFlagResponseRequired) {
    AckPayload ack{};
    ack.transactionId = action.transactionId;
    ack.result = static_cast<uint8_t>(result);
    link.sendAckTo(sourceMac, header.sourceNode, ack);
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);

  Link::Config config{};
  config.role = Link::Role::Node;
  config.modelId = MODEL_ID;
  config.nodeId = SOUND_NODE;
  config.channel = 1;
  config.hasMasterMac = true;
  memcpy(config.masterMac, MASTER_MAC, 6);

  if (!link.begin(config)) {
    Serial.println("RemoteSound receiver init failed");
    return;
  }
  link.onAction(onAction);
  Serial.println("RemoteSound receiver ready");
}

void loop() {
  link.tick();
}
