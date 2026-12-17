#include "RculEspNowRcBusMaster.h"

namespace RculEspNow {

void RcBusMaster::begin(Link& link) { begin(link, Config{}); }

void RcBusMaster::begin(Link& link, const Config& config) {
  link_ = &link;
  config_ = config;
  lastSendMs_ = 0;
  sentFrames_ = 0;
}

void RcBusMaster::setSourceState(bool frameLost, bool failsafe) {
  stateOverride_ = true;
  overrideFrameLost_ = frameLost;
  overrideFailsafe_ = failsafe;
}

void RcBusMaster::clearSourceStateOverride() { stateOverride_ = false; }

void RcBusMaster::readSourceState(bool& frameLost, bool& failsafe) const {
  if (stateOverride_) {
    frameLost = overrideFrameLost_;
    failsafe = overrideFailsafe_;
    return;
  }

  frameLost = false;
  failsafe = false;
  if (config_.sourceProtocol == SourceProtocol::Sbus) {
    frameLost = RcBusRx.flags(SBUS_RX_FRAME_LOST) != 0;
    failsafe = RcBusRx.flags(SBUS_RX_FAILSAFE) != 0;
  } else if (config_.sourceProtocol == SourceProtocol::Sumd) {
    failsafe = RcBusRx.flags(SUMD_RX_FAILSAFE) != 0;
  }
}

bool RcBusMaster::tick(uint32_t nowMs) {
  if (!link_ || !link_->ready()) return false;
  if (config_.callRcBusProcess) RcBusRx.process();
  if (sentFrames_ != 0 && static_cast<uint32_t>(nowMs - lastSendMs_) < config_.periodMs)
    return false;
  lastSendMs_ = nowMs;

  uint16_t channelsUs[16];
  for (uint8_t i = 0; i < 16; ++i)
    channelsUs[i] = static_cast<uint16_t>(RcBusRx.width_us(i + 1));

  bool frameLost = false;
  bool failsafe = false;
  readSourceState(frameLost, failsafe);
  microsecondsToSbus25(sbus_, channelsUs, frameLost, failsafe);

  uint8_t flags = ControlFlagNone;
  if (frameLost) flags |= ControlFlagSourceFrameLost;
  if (failsafe) flags |= ControlFlagSourceFailsafe;
  if (!link_->sendControlSbusAll(sbus_, config_.sourceProtocol, flags,
                                 config_.sourceQuality))
    return false;
  ++sentFrames_;
  return true;
}

} // namespace RculEspNow
