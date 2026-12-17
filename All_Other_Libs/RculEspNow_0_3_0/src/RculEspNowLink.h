#pragma once

#if !defined(ARDUINO_ARCH_ESP32)
#error "RculEspNowLink requires an ESP32 target"
#endif

#include <Arduino.h>
#include <esp_now.h>
#include <esp_idf_version.h>

#include "RculEspNowProtocol.h"

namespace RculEspNow {

class Link {
public:
  enum class Role : uint8_t { Master, Node, Monitor };

  struct Config {
    Role role = Role::Node;
    uint32_t modelId = 0;
    uint8_t nodeId = 0;
    uint8_t channel = 1;
    uint16_t bootId = 0;
    bool acceptBroadcast = true;
    bool requireMasterForControl = true;
    bool hasMasterMac = false;
    uint8_t masterMac[6]{};
  };

  struct Counters {
    uint32_t radioRx = 0;
    uint32_t queueDrops = 0;
    uint32_t validRx = 0;
    uint32_t invalidRx = 0;
    uint32_t foreignModel = 0;
    uint32_t wrongSource = 0;
    uint32_t duplicates = 0;
    uint32_t outOfOrder = 0;
    uint32_t estimatedLost = 0;
    uint32_t controlAttempts = 0;
    uint32_t controlQueued = 0;
    uint32_t controlRejected = 0;
    int32_t controlLastError = 0;
    uint32_t controlLastAttemptUs = 0;
    uint32_t controlGapMaxUs = 0;
    uint32_t controlGapGe20ms = 0;
    uint32_t controlGapGe70ms = 0;
    uint32_t controlSendMaxUs = 0;
    int32_t txLastError = 0;
    uint32_t txQueued = 0;
    uint32_t txDelivered = 0;
    uint32_t txFailed = 0;
  };

  struct LossBySource {
    uint8_t sourceNode = 0;
    uint8_t packetType = 0;
    uint32_t estimatedLost = 0;
  };

  using ControlHandler = void (*)(const PacketHeader&, const ControlSbusPayload&,
                                  const uint8_t sourceMac[6], int8_t rssi, void* context);
  using RculDemoHandler = void (*)(const PacketHeader&, const RculDemoPayload&,
                                  const uint8_t sourceMac[6], int8_t rssi, void* context);
  bool sendRculDemo(const RculDemoPayload& payload);
  void onRculDemo(RculDemoHandler handler, void* context = nullptr);
  using SoundOutputsHandler = void (*)(const PacketHeader&, const SoundOutputsPayload&,
                                      const uint8_t sourceMac[6], int8_t rssi, void* context);
  bool sendSoundOutputsAll(const SoundOutputsPayload& payload);
  bool sendSoundOutputsTo(const uint8_t mac[6],uint8_t node,const SoundOutputsPayload& payload);
  void onSoundOutputs(SoundOutputsHandler handler, void* context = nullptr);
  using StatusHandler = void (*)(const PacketHeader&, const StatusPayload&,
                                 const uint8_t sourceMac[6], int8_t rssi, void* context);
  using ActionHandler = void (*)(const PacketHeader&, const ActionPayload&,
                                 const uint8_t sourceMac[6], int8_t rssi, void* context);
  using AckHandler = void (*)(const PacketHeader&, const AckPayload&,
                              const uint8_t sourceMac[6], int8_t rssi, void* context);

  bool begin(const Config& config);
  void end();
  void tick();

  bool addPeer(const uint8_t mac[6]);
  bool removePeer(const uint8_t mac[6]);
  void clearPeers();
  uint8_t peerCount() const { return peerCount_; }
  bool peerMac(uint8_t index, uint8_t destination[6]) const;

  bool sendControlSbusAll(const uint8_t sbus[SBUS_FRAME_SIZE],
                          SourceProtocol sourceProtocol,
                          uint8_t sourceFlags,
                          uint8_t sourceQuality);
  // Un seul numero STATUS pour la meme annonce envoyee a tous les pairs.
  bool sendStatusAll(const StatusPayload& status);
  bool sendStatusTo(const uint8_t mac[6], uint8_t destinationNode,
                    const StatusPayload& status);
  bool sendActionTo(const uint8_t mac[6], uint8_t destinationNode,
                    const ActionPayload& action, bool responseRequired = true);
  bool sendAckTo(const uint8_t mac[6], uint8_t destinationNode,
                 const AckPayload& ack);

  void onControl(ControlHandler handler, void* context = nullptr);
  void onStatus(StatusHandler handler, void* context = nullptr);
  void onAction(ActionHandler handler, void* context = nullptr);
  void onAck(AckHandler handler, void* context = nullptr);

  const Config& config() const { return config_; }
  const Counters& counters() const { return counters_; }
  uint8_t lossSourceCount() const;
  bool lossSource(uint8_t index, LossBySource& result) const;
  uint32_t lastValidPacketMs() const { return lastValidPacketMs_; }
  uint32_t lastValidControlMs() const { return lastValidControlMs_; }
  bool controlTimedOut(uint32_t timeoutMs, uint32_t nowMs = millis()) const;
  bool ready() const { return ready_; }

private:
  static constexpr uint8_t MAX_PEERS = 12;
  static constexpr uint8_t RX_QUEUE_SIZE = 8;
  static constexpr uint8_t SOURCE_TRACKERS = 12;

  struct RawFrame {
    uint8_t sourceMac[6];
    int8_t rssi;
    uint8_t length;
    uint8_t data[MAX_PACKET_SIZE];
  };

  struct SequenceTracker {
    bool used = false;
    uint8_t sourceNode = 0;
    uint8_t packetType = 0;
    uint16_t bootId = 0;
    uint32_t lastSequence = 0;
    uint32_t estimatedLost = 0;
  };

  static Link* active_;
  static void receiveThunk(const esp_now_recv_info_t* info, const uint8_t* data, int length);
#if ESP_IDF_VERSION_MAJOR >= 5
  static void sendThunk(const wifi_tx_info_t* info, esp_now_send_status_t status);
#else
  static void sendThunk(const uint8_t* mac, esp_now_send_status_t status);
#endif

  void enqueueFromRadio(const esp_now_recv_info_t* info, const uint8_t* data, int length);
  void noteSendResult(esp_now_send_status_t status);
  bool popFrame(RawFrame& frame);
  void processFrame(const RawFrame& frame);
  bool sourceAllowed(const RawFrame& frame, const PacketView& view) const;
  bool acceptSequence(const PacketHeader& header);
  bool sendPayload(const uint8_t mac[6], uint8_t destinationNode, PacketType type,
                   const void* payload, size_t payloadLength, uint8_t flags);
  bool sendPayloadAll(PacketType type, const void* payload, size_t payloadLength,
                      uint8_t flags);
  SequenceTracker* trackerFor(uint8_t sourceNode, uint8_t packetType);
  bool macEquals(const uint8_t a[6], const uint8_t b[6]) const;

  Config config_{};
  Counters counters_{};
  bool ready_ = false;
  uint32_t txSequence_[6]{};
  uint32_t lastValidPacketMs_ = 0;
  uint32_t lastValidControlMs_ = 0;

  uint8_t peers_[MAX_PEERS][6]{};
  uint8_t peerCount_ = 0;
  SequenceTracker trackers_[SOURCE_TRACKERS]{};

  RawFrame rxQueue_[RX_QUEUE_SIZE]{};
  volatile uint8_t rxHead_ = 0;
  volatile uint8_t rxTail_ = 0;
  portMUX_TYPE queueMux_ = portMUX_INITIALIZER_UNLOCKED;

  SoundOutputsHandler soundOutputsHandler_ = nullptr;
  void* soundOutputsContext_ = nullptr;
  RculDemoHandler demoHandler_ = nullptr;
  void* demoContext_ = nullptr;
  ControlHandler controlHandler_ = nullptr;
  StatusHandler statusHandler_ = nullptr;
  ActionHandler actionHandler_ = nullptr;
  AckHandler ackHandler_ = nullptr;
  void* controlContext_ = nullptr;
  void* statusContext_ = nullptr;
  void* actionContext_ = nullptr;
  void* ackContext_ = nullptr;
};

} // namespace RculEspNow
