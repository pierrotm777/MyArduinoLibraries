#include "RculEspNowProtocol.h"

#include <string.h>

namespace RculEspNow {

uint16_t crc16Modbus(const uint8_t* data, size_t size, uint16_t seed) {
  if (!data && size != 0) return seed;
  uint16_t crc = seed;
  for (size_t i = 0; i < size; ++i) {
    crc ^= static_cast<uint16_t>(data[i]);
    for (uint8_t bit = 0; bit < 8; ++bit) {
      crc = (crc & 1u) ? static_cast<uint16_t>((crc >> 1) ^ 0xA001u)
                       : static_cast<uint16_t>(crc >> 1);
    }
  }
  return crc;
}

bool isValidRculDemoPayload(const RculDemoPayload& payload) {
  if(payload.activeMask & 0xC0) return false;
  for(uint8_t i=0;i<6;++i) {
    if(!(payload.activeMask & (1u<<i))) continue;
    const auto& slot=payload.slots[i];
    if(slot.channel<1 || slot.channel>16 || slot.angle>4095) return false;
    for(uint8_t j=0;j<i;++j)
      if((payload.activeMask & (1u<<j)) && payload.slots[j].channel==slot.channel) return false;
  }
  return true;
}

bool isKnownPacketType(uint8_t type) {
  return type >= static_cast<uint8_t>(PacketType::ControlSbus) &&
         type <= static_cast<uint8_t>(PacketType::SoundOutputs);
}

size_t encodedSize(size_t payloadLength) {
  return sizeof(PacketHeader) + payloadLength;
}

bool encodePacket(const PacketHeader& inputHeader,
                  const void* payload,
                  size_t payloadLength,
                  uint8_t* destination,
                  size_t capacity,
                  size_t& written) {
  written = 0;
  if (!destination) return false;
  if (payloadLength > 0xFFu || payloadLength > MAX_PACKET_SIZE - sizeof(PacketHeader)) return false;
  if (payloadLength && !payload) return false;

  const size_t total = encodedSize(payloadLength);
  if (capacity < total) return false;

  PacketHeader header = inputHeader;
  header.magic = PROTOCOL_MAGIC;
  header.version = PROTOCOL_VERSION;
  header.payloadLength = static_cast<uint8_t>(payloadLength);
  header.crc = 0;

  memcpy(destination, &header, sizeof(header));
  if (payloadLength) memcpy(destination + sizeof(header), payload, payloadLength);

  const uint16_t crc = crc16Modbus(destination, total);
  memcpy(destination + offsetof(PacketHeader, crc), &crc, sizeof(crc));
  written = total;
  return true;
}

DecodeError decodePacket(const uint8_t* packet,
                         size_t packetLength,
                         const DecodeOptions& options,
                         PacketView& view) {
  view = PacketView{};
  if (!packet) return DecodeError::NullArgument;
  if (packetLength < sizeof(PacketHeader)) return DecodeError::TooShort;
  if (packetLength > MAX_PACKET_SIZE) return DecodeError::TooLong;

  PacketHeader header{};
  memcpy(&header, packet, sizeof(header));
  if (header.magic != PROTOCOL_MAGIC) return DecodeError::BadMagic;
  if (header.version != PROTOCOL_VERSION) return DecodeError::BadVersion;
  if (!isKnownPacketType(header.type)) return DecodeError::BadType;
  if (encodedSize(header.payloadLength) != packetLength) return DecodeError::BadLength;
  if (options.expectedModelId && header.modelId != options.expectedModelId) return DecodeError::BadModel;

  if (options.localNode != NODE_BROADCAST) {
    const bool direct = header.destinationNode == options.localNode;
    const bool broadcast = options.acceptBroadcast && header.destinationNode == NODE_BROADCAST;
    if (!direct && !broadcast) return DecodeError::BadDestination;
  }

  uint8_t scratch[MAX_PACKET_SIZE];
  memcpy(scratch, packet, packetLength);
  const uint16_t receivedCrc = header.crc;
  scratch[offsetof(PacketHeader, crc)] = 0;
  scratch[offsetof(PacketHeader, crc) + 1] = 0;
  if (crc16Modbus(scratch, packetLength) != receivedCrc) return DecodeError::BadCrc;

  view.header = header;
  view.payload = packet + sizeof(PacketHeader);
  view.payloadLength = header.payloadLength;
  return DecodeError::None;
}

bool isValidSbusFrame(const uint8_t sbus[SBUS_FRAME_SIZE]) {
  return sbus && sbus[0] == 0x0F && sbus[24] == 0x00;
}

} // namespace RculEspNow

