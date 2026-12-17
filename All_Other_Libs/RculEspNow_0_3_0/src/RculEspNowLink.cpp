#include "RculEspNowLink.h"

#include <WiFi.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <string.h>

namespace RculEspNow {

Link* Link::active_ = nullptr;

static bool configureWifiChannel(uint8_t channel) {
  if (channel < 1 || channel > 13) return false;
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.disconnect(false, false);
  WiFi.setSleep(false);

  esp_wifi_set_promiscuous(true);
  const esp_err_t result = esp_wifi_set_channel(channel, WIFI_SECOND_CHAN_NONE);
  esp_wifi_set_promiscuous(false);
  return result == ESP_OK;
}

bool Link::begin(const Config& config) {
  if (config.modelId == 0 || config.nodeId == 0 || config.nodeId == NODE_BROADCAST) return false;
  if (config.channel < 1 || config.channel > 13) return false;
  if (active_ && active_ != this) return false;

  end();
  config_ = config;
  if (config_.bootId == 0) {
    config_.bootId = static_cast<uint16_t>(esp_random() & 0xFFFFu);
    if (config_.bootId == 0) config_.bootId = 1;
  }

  counters_ = Counters{};
  memset(txSequence_, 0, sizeof(txSequence_));
  lastValidPacketMs_ = 0;
  lastValidControlMs_ = 0;
  rxHead_ = rxTail_ = 0;
  peerCount_ = 0;
  for (auto& tracker : trackers_) tracker = SequenceTracker{};

  if (!configureWifiChannel(config_.channel)) return false;
  if (esp_now_init() != ESP_OK) return false;

  active_ = this;
  if (esp_now_register_recv_cb(receiveThunk) != ESP_OK) {
    end();
    return false;
  }
  if (esp_now_register_send_cb(sendThunk) != ESP_OK) {
    end();
    return false;
  }

  ready_ = true;
  // Le controle vers plusieurs destinataires utilise une seule trame radio.
  // Le pair broadcast est interne et ne figure pas dans la liste utilisateur.
  if (config_.role == Role::Master) {
    esp_now_peer_info_t broadcastPeer{};
    memset(broadcastPeer.peer_addr, 0xFF, sizeof(broadcastPeer.peer_addr));
    broadcastPeer.channel = config_.channel;
    broadcastPeer.ifidx = WIFI_IF_STA;
    const esp_err_t result = esp_now_add_peer(&broadcastPeer);
    if (result != ESP_OK && result != ESP_ERR_ESPNOW_EXIST) {
      end();
      return false;
    }
  }
  if (config_.hasMasterMac && !addPeer(config_.masterMac)) {
    end();
    return false;
  }
  return true;
}

void Link::end() {
  if (active_ == this) {
    esp_now_unregister_recv_cb();
    esp_now_unregister_send_cb();
    esp_now_deinit();
    active_ = nullptr;
  }
  ready_ = false;
  peerCount_ = 0;
}

bool Link::macEquals(const uint8_t a[6], const uint8_t b[6]) const {
  return a && b && memcmp(a, b, 6) == 0;
}

bool Link::addPeer(const uint8_t mac[6]) {
  if (!ready_ || !mac) return false;
  for (uint8_t i = 0; i < peerCount_; ++i) {
    if (macEquals(peers_[i], mac)) return true;
  }
  if (peerCount_ >= MAX_PEERS) return false;

  esp_now_peer_info_t peer{};
  memcpy(peer.peer_addr, mac, 6);
  peer.channel = config_.channel;
  peer.ifidx = WIFI_IF_STA;
  peer.encrypt = false;

  const esp_err_t result = esp_now_add_peer(&peer);
  if (result != ESP_OK && result != ESP_ERR_ESPNOW_EXIST) { counters_.txLastError=result;return false; }
  memcpy(peers_[peerCount_++], mac, 6);
  return true;
}

bool Link::removePeer(const uint8_t mac[6]) {
  if (!mac) return false;
  for (uint8_t i = 0; i < peerCount_; ++i) {
    if (!macEquals(peers_[i], mac)) continue;
    esp_now_del_peer(mac);
    for (uint8_t j = i + 1; j < peerCount_; ++j) memcpy(peers_[j - 1], peers_[j], 6);
    --peerCount_;
    return true;
  }
  return false;
}

void Link::clearPeers() {
  while (peerCount_ > 0) removePeer(peers_[peerCount_ - 1]);
}

bool Link::peerMac(uint8_t index, uint8_t destination[6]) const {
  if (!destination || index >= peerCount_) return false;
  memcpy(destination, peers_[index], 6);
  return true;
}

void Link::receiveThunk(const esp_now_recv_info_t* info, const uint8_t* data, int length) {
  if (active_) active_->enqueueFromRadio(info, data, length);
}

#if ESP_IDF_VERSION_MAJOR >= 5
void Link::sendThunk(const wifi_tx_info_t*, esp_now_send_status_t status) {
  if (active_) active_->noteSendResult(status);
}
#else
void Link::sendThunk(const uint8_t*, esp_now_send_status_t status) {
  if (active_) active_->noteSendResult(status);
}
#endif

void Link::enqueueFromRadio(const esp_now_recv_info_t* info, const uint8_t* data, int length) {
  counters_.radioRx++;
  if (!info || !data || length <= 0 || length > static_cast<int>(MAX_PACKET_SIZE)) {
    counters_.invalidRx++;
    return;
  }

  portENTER_CRITICAL(&queueMux_);
  const uint8_t next = static_cast<uint8_t>((rxHead_ + 1u) % RX_QUEUE_SIZE);
  if (next == rxTail_) {
    counters_.queueDrops++;
    portEXIT_CRITICAL(&queueMux_);
    return;
  }

  RawFrame& frame = rxQueue_[rxHead_];
  memcpy(frame.sourceMac, info->src_addr, 6);
  frame.rssi = info->rx_ctrl ? info->rx_ctrl->rssi : 0;
  frame.length = static_cast<uint8_t>(length);
  memcpy(frame.data, data, static_cast<size_t>(length));
  rxHead_ = next;
  portEXIT_CRITICAL(&queueMux_);
}

void Link::noteSendResult(esp_now_send_status_t status) {
  if (status == ESP_NOW_SEND_SUCCESS) counters_.txDelivered++;
  else counters_.txFailed++;
}

bool Link::popFrame(RawFrame& frame) {
  portENTER_CRITICAL(&queueMux_);
  if (rxTail_ == rxHead_) {
    portEXIT_CRITICAL(&queueMux_);
    return false;
  }
  frame = rxQueue_[rxTail_];
  rxTail_ = static_cast<uint8_t>((rxTail_ + 1u) % RX_QUEUE_SIZE);
  portEXIT_CRITICAL(&queueMux_);
  return true;
}

void Link::tick() {
  RawFrame frame{};
  while (popFrame(frame)) processFrame(frame);
}

bool Link::sourceAllowed(const RawFrame& frame, const PacketView& view) const {
  const PacketType type = static_cast<PacketType>(view.header.type);
  const bool masterOriginated = type == PacketType::ControlSbus || type == PacketType::Action || type == PacketType::RculDemo;
  if (!masterOriginated || !config_.requireMasterForControl || !config_.hasMasterMac) return true;
  return macEquals(frame.sourceMac, config_.masterMac);
}

Link::SequenceTracker* Link::trackerFor(uint8_t sourceNode, uint8_t packetType) {
  for (auto& tracker : trackers_) {
    if (tracker.used && tracker.sourceNode == sourceNode && tracker.packetType == packetType) return &tracker;
  }
  for (auto& tracker : trackers_) {
    if (!tracker.used) {
      tracker.used = true;
      tracker.sourceNode = sourceNode;
      tracker.packetType = packetType;
      return &tracker;
    }
  }
  return nullptr;
}

uint8_t Link::lossSourceCount() const {
  uint8_t count = 0;
  for (const auto& tracker : trackers_) if (tracker.used) ++count;
  return count;
}

bool Link::lossSource(uint8_t index, LossBySource& result) const {
  for (const auto& tracker : trackers_) {
    if (!tracker.used) continue;
    if (index-- != 0) continue;
    result.sourceNode = tracker.sourceNode;
    result.packetType = tracker.packetType;
    result.estimatedLost = tracker.estimatedLost;
    return true;
  }
  return false;
}

bool Link::acceptSequence(const PacketHeader& header) {
  SequenceTracker* tracker = trackerFor(header.sourceNode, header.type);
  if (!tracker) return true; // ne bloque pas le contrôle si la table de diagnostic est pleine

  if (tracker->bootId != header.bootId) {
    tracker->bootId = header.bootId;
    tracker->lastSequence = header.sequence;
    return true;
  }

  const int32_t delta = static_cast<int32_t>(header.sequence - tracker->lastSequence);
  if (delta == 0) {
    counters_.duplicates++;
    return false;
  }
  if (delta < 0) {
    counters_.outOfOrder++;
    return false;
  }
  if (delta > 1) {
    const uint32_t missing = static_cast<uint32_t>(delta - 1);
    counters_.estimatedLost += missing;
    tracker->estimatedLost += missing;
  }
  tracker->lastSequence = header.sequence;
  return true;
}

void Link::processFrame(const RawFrame& frame) {
  DecodeOptions options{};
  options.expectedModelId = config_.modelId;
  options.localNode = config_.nodeId;
  options.acceptBroadcast = config_.acceptBroadcast;

  PacketView view{};
  const DecodeError error = decodePacket(frame.data, frame.length, options, view);
  if (error != DecodeError::None) {
    counters_.invalidRx++;
    if (error == DecodeError::BadModel) counters_.foreignModel++;
    return;
  }
  if (!sourceAllowed(frame, view)) {
    counters_.wrongSource++;
    return;
  }
  if (!acceptSequence(view.header)) return;

  const PacketType type = static_cast<PacketType>(view.header.type);
  bool payloadValid = false;
  switch (type) {
    case PacketType::ControlSbus: {
      ControlSbusPayload payload{};
      payloadValid = payloadAs(view, type, payload) && isValidSbusFrame(payload.sbus);
      if (payloadValid && controlHandler_) {
        controlHandler_(view.header, payload, frame.sourceMac, frame.rssi, controlContext_);
      }
      if (payloadValid) lastValidControlMs_ = millis();
      break;
    }
    case PacketType::RculDemo: {
      RculDemoPayload payload{};
      payloadValid = payloadAs(view, type, payload) && isValidRculDemoPayload(payload);
      if (payloadValid && demoHandler_) demoHandler_(view.header,payload,frame.sourceMac,frame.rssi,demoContext_);
      break;
    }
    case PacketType::SoundOutputs: {
      SoundOutputsPayload payload{};
      payloadValid = payloadAs(view, type, payload) && !(payload.ledBits & 0xE0);
      if (payloadValid && soundOutputsHandler_)
        soundOutputsHandler_(view.header,payload,frame.sourceMac,frame.rssi,soundOutputsContext_);
      break;
    }
    case PacketType::Status: {
      StatusPayload payload{};
      payloadValid = payloadAs(view, type, payload);
      if (payloadValid && statusHandler_) {
        statusHandler_(view.header, payload, frame.sourceMac, frame.rssi, statusContext_);
      }
      break;
    }
    case PacketType::Action: {
      ActionPayload payload{};
      payloadValid = payloadAs(view, type, payload);
      if (payloadValid && actionHandler_) {
        actionHandler_(view.header, payload, frame.sourceMac, frame.rssi, actionContext_);
      }
      break;
    }
    case PacketType::Ack: {
      AckPayload payload{};
      payloadValid = payloadAs(view, type, payload);
      if (payloadValid && ackHandler_) {
        ackHandler_(view.header, payload, frame.sourceMac, frame.rssi, ackContext_);
      }
      break;
    }
  }

  if (!payloadValid) {
    counters_.invalidRx++;
    return;
  }
  counters_.validRx++;
  lastValidPacketMs_ = millis();
}

bool Link::sendPayload(const uint8_t mac[6], uint8_t destinationNode, PacketType type,
                       const void* payload, size_t payloadLength, uint8_t flags) {
  if (!ready_ || !mac) return false;
  PacketHeader header{};
  header.type = static_cast<uint8_t>(type);
  header.modelId = config_.modelId;
  header.sourceNode = config_.nodeId;
  header.destinationNode = destinationNode;
  header.bootId = config_.bootId;
  const uint8_t typeIndex = static_cast<uint8_t>(type) - 1u;
  header.sequence = txSequence_[typeIndex]++;
  header.flags = flags;

  uint8_t packet[MAX_PACKET_SIZE]{};
  size_t written = 0;
  if (!encodePacket(header, payload, payloadLength, packet, sizeof(packet), written)) return false;
  const esp_err_t result = esp_now_send(mac, packet, written);
  counters_.txLastError=result;
  if (result == ESP_OK) counters_.txQueued++;
  else counters_.txFailed++;
  return result == ESP_OK;
}

bool Link::sendPayloadAll(PacketType type, const void* payload, size_t payloadLength,
                          uint8_t flags) {
  if (peerCount_ == 0) return false;

  if (type == PacketType::ControlSbus) {
    const uint32_t nowUs=micros();
    if(counters_.controlAttempts) {
      const uint32_t gap=nowUs-counters_.controlLastAttemptUs;
      if(gap>counters_.controlGapMaxUs)counters_.controlGapMaxUs=gap;
      if(gap>=20000u)++counters_.controlGapGe20ms;
      if(gap>=70000u)++counters_.controlGapGe70ms;
    }
    counters_.controlLastAttemptUs=nowUs;
    ++counters_.controlAttempts;
  }
  PacketHeader header{};
  header.type = static_cast<uint8_t>(type);
  header.modelId = config_.modelId;
  header.sourceNode = config_.nodeId;
  header.destinationNode = NODE_BROADCAST;
  header.bootId = config_.bootId;
  const uint8_t typeIndex = static_cast<uint8_t>(type) - 1u;
  header.sequence = txSequence_[typeIndex]++;
  header.flags = flags;

  uint8_t packet[MAX_PACKET_SIZE]{};
  size_t written = 0;
  if (!encodePacket(header, payload, payloadLength, packet, sizeof(packet), written)) return false;

  if (peerCount_ > 1 && type == PacketType::ControlSbus && config_.role == Role::Master) {
    // Un seul envoi toutes les 10 ms, quel que soit le nombre de SLAVEs.
    // Un pair eteint ne peut plus saturer la file des autres destinataires.
    static const uint8_t broadcastMac[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
    const uint32_t sendStartUs=micros();
    const esp_err_t result = esp_now_send(broadcastMac, packet, written);
    if(type == PacketType::ControlSbus) {
      const uint32_t duration=micros()-sendStartUs;
      if(duration>counters_.controlSendMaxUs)counters_.controlSendMaxUs=duration;
      if(result==ESP_OK)++counters_.controlQueued;
      else {++counters_.controlRejected;counters_.controlLastError=(int32_t)result;}
    }
    if (result == ESP_OK) counters_.txQueued++;
    else counters_.txFailed++;
    return result == ESP_OK;
  }

  bool any = false;
  for (uint8_t i = 0; i < peerCount_; ++i) {
    const uint32_t sendStartUs=micros();
    const esp_err_t result = esp_now_send(peers_[i], packet, written);
    if(type == PacketType::ControlSbus) {
      const uint32_t duration=micros()-sendStartUs;
      if(duration>counters_.controlSendMaxUs)counters_.controlSendMaxUs=duration;
      if(result==ESP_OK)++counters_.controlQueued;
      else {++counters_.controlRejected;counters_.controlLastError=(int32_t)result;}
    }
    if (result == ESP_OK) {
      counters_.txQueued++;
      any = true;
    } else {
      counters_.txFailed++;
    }
  }
  return any;
}

bool Link::sendControlSbusAll(const uint8_t sbus[SBUS_FRAME_SIZE],
                              SourceProtocol sourceProtocol,
                              uint8_t sourceFlags,
                              uint8_t sourceQuality) {
  if (config_.role != Role::Master || !isValidSbusFrame(sbus)) return false;
  ControlSbusPayload payload{};
  memcpy(payload.sbus, sbus, SBUS_FRAME_SIZE);
  payload.sourceProtocol = static_cast<uint8_t>(sourceProtocol);
  payload.sourceFlags = sourceFlags;
  payload.sourceQuality = sourceQuality;
  return sendPayloadAll(PacketType::ControlSbus, &payload, sizeof(payload), HeaderFlagNone);
}

bool Link::sendStatusAll(const StatusPayload& status) {
  if (!ready_) return false;
  return sendPayloadAll(PacketType::Status, &status, sizeof(status), HeaderFlagNone);
}

bool Link::sendStatusTo(const uint8_t mac[6], uint8_t destinationNode,
                        const StatusPayload& status) {
  return sendPayload(mac, destinationNode, PacketType::Status, &status, sizeof(status), HeaderFlagNone);
}

bool Link::sendActionTo(const uint8_t mac[6], uint8_t destinationNode,
                        const ActionPayload& action, bool responseRequired) {
  const uint8_t flags = responseRequired ? HeaderFlagResponseRequired : HeaderFlagNone;
  return sendPayload(mac, destinationNode, PacketType::Action, &action, sizeof(action), flags);
}

bool Link::sendAckTo(const uint8_t mac[6], uint8_t destinationNode,
                     const AckPayload& ack) {
  return sendPayload(mac, destinationNode, PacketType::Ack, &ack, sizeof(ack), HeaderFlagNone);
}

void Link::onControl(ControlHandler handler, void* context) {
  controlHandler_ = handler;
  controlContext_ = context;
}
void Link::onStatus(StatusHandler handler, void* context) {
  statusHandler_ = handler;
  statusContext_ = context;
}
void Link::onAction(ActionHandler handler, void* context) {
  actionHandler_ = handler;
  actionContext_ = context;
}
void Link::onAck(AckHandler handler, void* context) {
  ackHandler_ = handler;
  ackContext_ = context;
}

bool Link::controlTimedOut(uint32_t timeoutMs, uint32_t nowMs) const {
  return lastValidControlMs_ == 0 || static_cast<uint32_t>(nowMs - lastValidControlMs_) > timeoutMs;
}

} // namespace RculEspNow

namespace RculEspNow {
bool Link::sendRculDemo(const RculDemoPayload& payload) {
  static const uint8_t broadcast[6]={255,255,255,255,255,255};
  if(!ready_) { counters_.txLastError=-1;return false; }
  if(!isValidRculDemoPayload(payload)) { counters_.txLastError=-2;return false; }
  return addPeer(broadcast) && sendPayload(broadcast,NODE_BROADCAST,PacketType::RculDemo,&payload,sizeof(payload),HeaderFlagNone);
}
void Link::onRculDemo(RculDemoHandler handler, void* context) { demoHandler_=handler; demoContext_=context; }
}

namespace RculEspNow {
bool Link::sendSoundOutputsAll(const SoundOutputsPayload& payload) {
  if(payload.ledBits & 0xE0)return false;
  return sendPayloadAll(PacketType::SoundOutputs,&payload,sizeof(payload),HeaderFlagNone);
}
void Link::onSoundOutputs(SoundOutputsHandler handler,void* context) {
  soundOutputsHandler_=handler;soundOutputsContext_=context;
}
}

namespace RculEspNow {
bool Link::sendSoundOutputsTo(const uint8_t mac[6],uint8_t node,const SoundOutputsPayload& payload) {
  if(payload.ledBits & 0xE0)return false;
  return sendPayload(mac,node,PacketType::SoundOutputs,&payload,sizeof(payload),HeaderFlagNone);
}
}
