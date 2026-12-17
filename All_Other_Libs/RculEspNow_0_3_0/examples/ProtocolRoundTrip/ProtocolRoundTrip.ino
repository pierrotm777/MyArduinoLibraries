#include <RculEspNow.h>

using namespace RculEspNow;

void setup() {
  Serial.begin(115200);
  delay(500);

  PacketHeader header{};
  header.type = static_cast<uint8_t>(PacketType::ControlSbus);
  header.modelId = 0x12345678;
  header.sourceNode = 1;
  header.destinationNode = NODE_BROADCAST;
  header.bootId = 12;
  header.sequence = 42;

  ControlSbusPayload payload{};
  payload.sbus[0] = 0x0F;
  payload.sbus[24] = 0x00;
  payload.sourceProtocol = static_cast<uint8_t>(SourceProtocol::Sbus);
  payload.sourceQuality = 100;

  uint8_t packet[MAX_PACKET_SIZE]{};
  size_t written = 0;
  if (!encodePacket(header, &payload, sizeof(payload), packet, sizeof(packet), written)) {
    Serial.println("ENCODE FAILED");
    return;
  }

  DecodeOptions options{};
  options.expectedModelId = 0x12345678;
  options.localNode = 2;

  PacketView view{};
  const DecodeError error = decodePacket(packet, written, options, view);
  Serial.printf("decode=%u bytes=%u\n", static_cast<unsigned>(error), static_cast<unsigned>(written));
  Serial.println(error == DecodeError::None ? "PASS" : "FAIL");
}

void loop() {}

