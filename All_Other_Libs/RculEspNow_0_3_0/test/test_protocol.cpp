#include "RculEspNowProtocol.h"
#include "RculEspNowSbusCodec.h"

#include <assert.h>
#include <string.h>

using namespace RculEspNow;

int main() {
  assert(microsecondsToSbus(1000) == 172);
  assert(microsecondsToSbus(1500) == 991);
  assert(microsecondsToSbus(2000) == 1811);
  assert(microsecondsToSbus(0) == 172);

  uint16_t sourceUs[16];
  for (uint8_t i = 0; i < 16; ++i) sourceUs[i] = 1000 + i * 50;
  uint8_t convertedSbus[SBUS_FRAME_SIZE]{};
  microsecondsToSbus25(convertedSbus, sourceUs, true, true);
  assert(convertedSbus[0] == 0x0F);
  assert((convertedSbus[23] & (1u << 2)) != 0);
  assert((convertedSbus[23] & (1u << 3)) != 0);
  assert(convertedSbus[24] == 0x00);
  assert(isValidSbusFrame(convertedSbus));

  PacketHeader header{};
  header.type = static_cast<uint8_t>(PacketType::ControlSbus);
  header.modelId = 0x12345678;
  header.sourceNode = 1;
  header.destinationNode = NODE_BROADCAST;
  header.bootId = 77;
  header.sequence = 1234;

  ControlSbusPayload control{};
  control.sbus[0] = 0x0F;
  control.sbus[24] = 0x00;
  control.sourceProtocol = static_cast<uint8_t>(SourceProtocol::Sbus);
  control.sourceQuality = 100;

  uint8_t packet[MAX_PACKET_SIZE]{};
  size_t written = 0;
  assert(encodePacket(header, &control, sizeof(control), packet, sizeof(packet), written));
  assert(written == sizeof(PacketHeader) + sizeof(ControlSbusPayload));

  DecodeOptions options{};
  options.expectedModelId = 0x12345678;
  options.localNode = 4;

  PacketView view{};
  assert(decodePacket(packet, written, options, view) == DecodeError::None);

  ControlSbusPayload decoded{};
  assert(payloadAs(view, PacketType::ControlSbus, decoded));
  assert(decoded.sourceQuality == 100);
  assert(isValidSbusFrame(decoded.sbus));

  options.expectedModelId = 0x99999999;
  assert(decodePacket(packet, written, options, view) == DecodeError::BadModel);

  options.expectedModelId = 0x12345678;
  packet[written - 1] ^= 0x01;
  assert(decodePacket(packet, written, options, view) == DecodeError::BadCrc);

  ActionPayload action{};
  action.transactionId = 99;
  action.domain = static_cast<uint8_t>(ActionDomain::RemoteSound);
  action.action = static_cast<uint8_t>(RemoteSoundAction::Play);
  action.resource = 3;
  action.value = 2;

  header.type = static_cast<uint8_t>(PacketType::Action);
  header.destinationNode = 4;
  assert(encodePacket(header, &action, sizeof(action), packet, sizeof(packet), written));
  assert(decodePacket(packet, written, options, view) == DecodeError::None);
  ActionPayload decodedAction{};
  assert(payloadAs(view, PacketType::Action, decodedAction));
  assert(decodedAction.transactionId == 99);
  assert(decodedAction.resource == 3);
  assert(decodedAction.value == 2);

  options.localNode = 5;
  assert(decodePacket(packet, written, options, view) == DecodeError::BadDestination);

  return 0;
}
