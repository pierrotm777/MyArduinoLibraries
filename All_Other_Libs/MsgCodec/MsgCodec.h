#ifndef MSG_CODEC_H
#define MSG_CODEC_H

#include <Arduino.h>

class MsgCodec
{
public:

  static const uint8_t MSG_LEN_MAX  = 8;
  static const uint8_t MULTI_SW_MAX = 4;

  enum MsgType : uint8_t
  {
    MSG_NONE                 = 0,

    MSG_SW16_ID              = 1,
    MSG_SW16_ANA10           = 2,
    MSG_ANA10_ID             = 3,
    MSG_SW_EVENT             = 4,
    MSG_SW16_ANGLE12_ANA10   = 5,

    MSG_SW16_ID_ANA8         = 6,
    MSG_ANA8_ID              = 7,

    MSG_SW8_ID               = 8,
    MSG_FLAG22_EVENT_ID      = 9,

    MSG_MULTI_SW_ANA8        = 10,
    MSG_MULTI_SW_ANA10       = 11,

    // Nouveau :
    // [type:4][idA:2][anaA:10][idB:2][anaB:10]
    MSG_ANA10X2_IDPAIR       = 12
  };

  enum FlagEventMode : uint8_t
  {
    FLAG_EVENT_SET      = 0,
    FLAG_EVENT_PULSE    = 1,
    FLAG_EVENT_TOGGLE   = 2,
    FLAG_EVENT_RESERVED = 3
  };

  struct Msg
  {
    uint8_t  type;
    bool     valid;

    uint8_t  id;          // premier ID / groupe 0..3
    uint8_t  id2;         // second ID pour ANA10X2_IDPAIR

    uint16_t sw16;
    uint8_t  sw8;

    uint16_t angle12;

    uint8_t  ana8;
    uint16_t ana10;       // première valeur ANA10
    uint16_t ana10_b;     // seconde valeur ANA10 pour ANA10X2_IDPAIR

    uint8_t  flagA2;
    uint8_t  flagB2;
    uint8_t  mode2;

    uint8_t  swIndex64;   // index absolu 1..64
    bool     swState;
    bool     momentary;

    // Messages multi
    uint8_t  multiCount;                     // 1..4
    uint8_t  multiIndex[MULTI_SW_MAX];       // chaque index en 1..64
    bool     multiState[MULTI_SW_MAX];
    bool     multiAnaPresent;

    bool     dbgPresent;
    uint8_t  dbgSeq6;
  };

  static void reset(Msg &msg);

  static void setDebugSextetEnabled(bool en);
  static bool isDebugSextetEnabled();

  static uint64_t sextetsToU64(const uint8_t *in, uint8_t len);
  static void u64ToSextets(uint64_t v, uint8_t *out, uint8_t len);

  // ------------------------------------------------------------
  // Encode
  // ------------------------------------------------------------

  static bool encodeSw16Id(uint8_t id,
                           uint16_t sw16,
                           uint8_t out[MSG_LEN_MAX],
                           uint8_t &outLen);

  static bool encodeSw16Ana10(uint16_t sw16,
                              uint16_t ana10,
                              uint8_t out[MSG_LEN_MAX],
                              uint8_t &outLen);

  static bool encodeAna10Id(uint8_t id,
                            uint16_t ana10,
                            uint8_t out[MSG_LEN_MAX],
                            uint8_t &outLen);

  // Nouveau :
  // [type:4][idA:2][anaA:10][idB:2][anaB:10]
  static bool encodeAna10x2IdPair(uint8_t idA,
                                  uint16_t anaA,
                                  uint8_t idB,
                                  uint16_t anaB,
                                  uint8_t out[MSG_LEN_MAX],
                                  uint8_t &outLen);

  static bool encodeSwEvent(uint8_t swIndex64,
                            bool state,
                            bool momentary,
                            uint8_t out[MSG_LEN_MAX],
                            uint8_t &outLen);

  static bool encodeSw16Angle12Ana10(uint16_t sw16,
                                     uint16_t angle12,
                                     uint16_t ana10,
                                     uint8_t out[MSG_LEN_MAX],
                                     uint8_t &outLen);

  static bool encodeSw16IdAna8(uint8_t id,
                               uint16_t sw16,
                               uint8_t ana8,
                               uint8_t out[MSG_LEN_MAX],
                               uint8_t &outLen);

  static bool encodeAna8Id(uint8_t id,
                           uint8_t ana8,
                           uint8_t out[MSG_LEN_MAX],
                           uint8_t &outLen);

  static bool encodeSw8Id(uint8_t id,
                          uint8_t sw8,
                          uint8_t out[MSG_LEN_MAX],
                          uint8_t &outLen);

  static bool encodeFlag22EventId(uint8_t id,
                                  uint8_t flagA2,
                                  uint8_t flagB2,
                                  uint8_t mode2,
                                  uint8_t out[MSG_LEN_MAX],
                                  uint8_t &outLen);

  static bool encodeMultiSwAna8(uint8_t swCount,
                                const uint8_t *swIndex64,
                                const bool *state,
                                bool anaPresent,
                                uint8_t anaId,
                                uint8_t ana8,
                                uint8_t out[MSG_LEN_MAX],
                                uint8_t &outLen);

  static bool encodeMultiSwAna10(uint8_t swCount,
                                 const uint8_t *swIndex64,
                                 const bool *state,
                                 bool anaPresent,
                                 uint8_t anaId,
                                 uint16_t ana10,
                                 uint8_t out[MSG_LEN_MAX],
                                 uint8_t &outLen);

  // ------------------------------------------------------------
  // Decode helpers
  // ------------------------------------------------------------

  static uint8_t getType(const uint8_t *in, uint8_t len);

  static bool decodeTypeSw16Id(const uint8_t *in, uint8_t len, Msg &out);
  static bool decodeTypeSw16Ana10(const uint8_t *in, uint8_t len, Msg &out);
  static bool decodeTypeAna10Id(const uint8_t *in, uint8_t len, Msg &out);

  // Nouveau :
  static bool decodeTypeAna10x2IdPair(const uint8_t *in, uint8_t len, Msg &out);

  static bool decodeTypeSwEvent(const uint8_t *in, uint8_t len, Msg &out);
  static bool decodeTypeSw16Angle12Ana10(const uint8_t *in, uint8_t len, Msg &out);

  static bool decodeTypeSw16IdAna8(const uint8_t *in, uint8_t len, Msg &out);
  static bool decodeTypeAna8Id(const uint8_t *in, uint8_t len, Msg &out);

  static bool decodeTypeSw8Id(const uint8_t *in, uint8_t len, Msg &out);
  static bool decodeTypeFlag22EventId(const uint8_t *in, uint8_t len, Msg &out);

  static bool decodeTypeMultiSwAna8(const uint8_t *in, uint8_t len, Msg &out);
  static bool decodeTypeMultiSwAna10(const uint8_t *in, uint8_t len, Msg &out);

  // ------------------------------------------------------------
  // Global decode
  // ------------------------------------------------------------

  static bool decode(const uint8_t *in, uint8_t len, Msg &out);

  // ------------------------------------------------------------
  // Utils
  // ------------------------------------------------------------

  static const __FlashStringHelper* typeToStr(uint8_t type);
  static const __FlashStringHelper* flagEventModeToStr(uint8_t mode2);

private:

  static void appendDebugSextetIfEnabled(uint8_t out[MSG_LEN_MAX], uint8_t &outLen);
  static void extractDebugSextetIfPresent(const uint8_t *in, uint8_t len, uint8_t baseLen, Msg &out);

  static bool    s_debugSextetEnabled;
  static uint8_t s_debugSeq6;
};

#endif