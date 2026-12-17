#pragma once

#include <stddef.h>
#include <stdint.h>

namespace RculEspNow {

constexpr uint16_t PROTOCOL_MAGIC = 0x5245; // "RE"
constexpr uint8_t PROTOCOL_VERSION = 1;
constexpr uint8_t NODE_BROADCAST = 0xFF;
constexpr size_t MAX_PACKET_SIZE = 250;
constexpr size_t SBUS_FRAME_SIZE = 25;

enum class PacketType : uint8_t {
  ControlSbus = 1,
  Status = 2,
  Action = 3,
  Ack = 4,
  RculDemo = 5,
  SoundOutputs = 6,
};

enum HeaderFlags : uint8_t {
  HeaderFlagNone = 0,
  HeaderFlagResponseRequired = 1u << 0,
};

enum ControlFlags : uint8_t {
  ControlFlagNone = 0,
  ControlFlagSourceFrameLost = 1u << 0,
  ControlFlagSourceFailsafe = 1u << 1,
};

enum class SourceProtocol : uint8_t {
  Unknown = 0,
  Pwm = 1,
  Cppm = 2,
  Sbus = 3,
  Ibus = 4,
  Sumd = 5,
  Jeti = 6,
  Srxl = 7,
  Srxl2 = 8,
  Crsf = 9,
  Fbus = 10,
};

enum class NodeType : uint8_t {
  Unknown = 0,
  LightServo = 1,
  MiniLightServo = 2,
  SoundSmoke = 3,
  Burc = 4,
  GenericOutput = 5,
};

enum class ControlState : uint8_t {
  Unknown = 0,
  Ok = 1,
  Degraded = 2,
  Lost = 3,
  Failsafe = 4,
};

enum class ActionDomain : uint8_t {
  RemoteSound = 1,
  Engine = 2,
  Smoke = 3,
};

enum class RemoteSoundAction : uint8_t {
  Play = 1,
  Stop = 2,
  Toggle = 3,
};

enum class AckResult : uint8_t {
  Ok = 0,
  InvalidAction = 1,
  InvalidResource = 2,
  QueueFull = 3,
  Busy = 4,
  MissingResource = 5,
  InternalError = 6,
};

enum class DecodeError : uint8_t {
  None = 0,
  NullArgument,
  TooShort,
  TooLong,
  BadMagic,
  BadVersion,
  BadType,
  BadLength,
  BadModel,
  BadDestination,
  BadCrc,
};

#pragma pack(push, 1)
struct PacketHeader {
  uint16_t magic;
  uint8_t version;
  uint8_t type;
  uint32_t modelId;
  uint8_t sourceNode;
  uint8_t destinationNode;
  uint16_t bootId;
  uint32_t sequence;
  uint8_t payloadLength;
  uint8_t flags;
  uint16_t crc;
};

struct ControlSbusPayload {
  uint8_t sbus[SBUS_FRAME_SIZE];
  uint8_t sourceProtocol;
  uint8_t sourceFlags;
  uint8_t sourceQuality;
};

struct StatusPayload {
  uint8_t nodeType;
  uint8_t firmwareMajor;
  uint8_t firmwareMinor;
  uint8_t firmwarePatch;
  uint8_t controlState;
  uint8_t sourceProtocol;
  uint16_t errorFlags;
  uint16_t controlAgeMs;
  uint16_t lostPackets;
  uint32_t uptimeSeconds;
  uint32_t freeHeap;
};

// Decoded RCUL only: channel identifies the existing receiver mapping.
struct RculDemoSlot {
  uint8_t channel;
  uint16_t contacts;
  uint16_t angle;
  uint8_t prop;
};
struct RculDemoPayload {
  uint8_t activeMask;
  RculDemoSlot slots[6];
};

// Live SoundSmoke output state, independent of radio command frames.
struct SoundOutputsPayload {
  uint8_t ledBits; // FOG,CANON,MG,ANCHOR,ALARM = bits 0..4
  uint8_t playingBits; // file bindings 1..8 = bits 0..7
};

struct ActionPayload {
  uint32_t transactionId;
  uint8_t domain;
  uint8_t action;
  uint16_t resource;
  int32_t value;
};

struct AckPayload {
  uint32_t transactionId;
  uint8_t result;
  uint8_t error;
};
#pragma pack(pop)

static_assert(sizeof(RculDemoPayload) == 37, "RculDemo layout changed");
static_assert(sizeof(PacketHeader) == 20, "PacketHeader layout changed");
static_assert(sizeof(ControlSbusPayload) == 28, "ControlSbusPayload layout changed");
static_assert(sizeof(SoundOutputsPayload) == 2, "SoundOutputsPayload layout changed");
static_assert(sizeof(StatusPayload) == 20, "StatusPayload layout changed");
static_assert(sizeof(ActionPayload) == 12, "ActionPayload layout changed");
static_assert(sizeof(AckPayload) == 6, "AckPayload layout changed");

struct PacketView {
  PacketHeader header{};
  const uint8_t* payload = nullptr;
  size_t payloadLength = 0;
};

struct DecodeOptions {
  uint32_t expectedModelId = 0;
  uint8_t localNode = NODE_BROADCAST;
  bool acceptBroadcast = true;
};

} // namespace RculEspNow

