#pragma once

#include "RculEspNowLink.h"

namespace RculEspNow {

class SbusBridge {
public:
  using Sink = void (*)(const uint8_t sbus[SBUS_FRAME_SIZE], void* context);

  void begin(Link& link, Sink sink, void* context = nullptr);
  uint32_t receivedFrames() const { return receivedFrames_; }
  uint8_t sourceProtocol() const { return sourceProtocol_; }
  uint8_t sourceFlags() const { return sourceFlags_; }
  uint8_t sourceQuality() const { return sourceQuality_; }

private:
  static void controlThunk(const PacketHeader&, const ControlSbusPayload& payload,
                           const uint8_t[6], int8_t, void* context);
  void receive(const ControlSbusPayload& payload);

  Sink sink_ = nullptr;
  void* context_ = nullptr;
  uint32_t receivedFrames_ = 0;
  uint8_t sourceProtocol_ = 0;
  uint8_t sourceFlags_ = 0;
  uint8_t sourceQuality_ = 0;
};

} // namespace RculEspNow

