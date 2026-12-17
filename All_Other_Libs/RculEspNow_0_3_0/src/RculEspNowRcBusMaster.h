#pragma once

#if !defined(ARDUINO_ARCH_ESP32)
#error "RculEspNowRcBusMaster requires an ESP32 target"
#endif

#include <RcBusRx.h>

#include "RculEspNowLink.h"
#include "RculEspNowSbusCodec.h"

namespace RculEspNow {

// Pont maitre integre : RcBusRx (SBUS/iBUS/SRXL/SUMD/JETI/CRSF...)
// -> 16 voies normalisees -> SBUS25 -> CONTROL_SBUS ESP-NOW.
class RcBusMaster {
public:
  struct Config {
    SourceProtocol sourceProtocol = SourceProtocol::Unknown;
    uint16_t periodMs = 10;       // 100 Hz, comme l'implementation L&S existante.
    uint8_t sourceQuality = 100;
    bool callRcBusProcess = false; // true uniquement si personne d'autre ne fait process().
  };

  void begin(Link& link);
  void begin(Link& link, const Config& config);
  void setSourceProtocol(SourceProtocol protocol) { config_.sourceProtocol = protocol; }
  void setSourceQuality(uint8_t quality) { config_.sourceQuality = quality; }

  // Permet au firmware de transmettre les drapeaux d'un protocole que sa version
  // de RcBusRx ne rend pas accessible de facon uniforme.
  void setSourceState(bool frameLost, bool failsafe);
  void clearSourceStateOverride();

  bool tick(uint32_t nowMs = millis());
  uint32_t sentFrames() const { return sentFrames_; }
  const uint8_t* lastSbusFrame() const { return sbus_; }

private:
  void readSourceState(bool& frameLost, bool& failsafe) const;

  Link* link_ = nullptr;
  Config config_{};
  uint32_t lastSendMs_ = 0;
  uint32_t sentFrames_ = 0;
  bool stateOverride_ = false;
  bool overrideFrameLost_ = false;
  bool overrideFailsafe_ = false;
  uint8_t sbus_[SBUS_FRAME_SIZE]{};
};

} // namespace RculEspNow
