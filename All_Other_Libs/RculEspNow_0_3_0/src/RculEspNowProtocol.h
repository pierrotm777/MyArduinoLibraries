#pragma once

#include "RculEspNowTypes.h"

namespace RculEspNow {

uint16_t crc16Modbus(const uint8_t* data, size_t size, uint16_t seed = 0xFFFF);

bool isValidRculDemoPayload(const RculDemoPayload& payload);

bool isKnownPacketType(uint8_t type);
size_t encodedSize(size_t payloadLength);

bool encodePacket(const PacketHeader& header,
                  const void* payload,
                  size_t payloadLength,
                  uint8_t* destination,
                  size_t capacity,
                  size_t& written);

DecodeError decodePacket(const uint8_t* packet,
                         size_t packetLength,
                         const DecodeOptions& options,
                         PacketView& view);

template <typename T>
bool payloadAs(const PacketView& view, PacketType expectedType, T& destination) {
  if (view.header.type != static_cast<uint8_t>(expectedType)) return false;
  if (view.payloadLength != sizeof(T) || !view.payload) return false;
  const uint8_t* source = view.payload;
  uint8_t* target = reinterpret_cast<uint8_t*>(&destination);
  for (size_t i = 0; i < sizeof(T); ++i) target[i] = source[i];
  return true;
}

bool isValidSbusFrame(const uint8_t sbus[SBUS_FRAME_SIZE]);

} // namespace RculEspNow

