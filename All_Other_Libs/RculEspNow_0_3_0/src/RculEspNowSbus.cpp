#include "RculEspNowSbus.h"

namespace RculEspNow {

void SbusBridge::begin(Link& link, Sink sink, void* context) {
  sink_ = sink;
  context_ = context;
  link.onControl(controlThunk, this);
}

void SbusBridge::controlThunk(const PacketHeader&, const ControlSbusPayload& payload,
                              const uint8_t[6], int8_t, void* context) {
  if (context) static_cast<SbusBridge*>(context)->receive(payload);
}

void SbusBridge::receive(const ControlSbusPayload& payload) {
  ++receivedFrames_;
  sourceProtocol_ = payload.sourceProtocol;
  sourceFlags_ = payload.sourceFlags;
  sourceQuality_ = payload.sourceQuality;
  if (sink_) sink_(payload.sbus, context_);
}

} // namespace RculEspNow
