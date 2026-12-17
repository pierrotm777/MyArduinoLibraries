#include <MsgCodec.h>

bool    MsgCodec::s_debugSextetEnabled = false;
uint8_t MsgCodec::s_debugSeq6          = 0;

void MsgCodec::reset(Msg &msg)
{
  msg.type  = MSG_NONE;
  msg.valid = false;

  msg.id  = 0;
  msg.id2 = 0;

  msg.sw16 = 0;
  msg.sw8  = 0;

  msg.angle12 = 0;

  msg.ana8    = 0;
  msg.ana10   = 0;
  msg.ana10_b = 0;

  msg.flagA2 = 0;
  msg.flagB2 = 0;
  msg.mode2  = 0;

  msg.swIndex64 = 0;
  msg.swState   = false;
  msg.momentary = false;

  msg.multiCount      = 0;
  msg.multiAnaPresent = false;
  for (uint8_t i = 0; i < MULTI_SW_MAX; i++)
  {
    msg.multiIndex[i] = 0;
    msg.multiState[i] = false;
  }

  msg.dbgPresent = false;
  msg.dbgSeq6    = 0;
}

void MsgCodec::setDebugSextetEnabled(bool en)
{
  s_debugSextetEnabled = en;
}

bool MsgCodec::isDebugSextetEnabled()
{
  return s_debugSextetEnabled;
}

uint64_t MsgCodec::sextetsToU64(const uint8_t *in, uint8_t len)
{
  uint64_t v = 0;

  if (!in) return 0;

  for (uint8_t i = 0; i < len; i++)
  {
    v |= ((uint64_t)(in[i] & 0x3Fu) << (i * 6));
  }

  return v;
}

void MsgCodec::u64ToSextets(uint64_t v, uint8_t *out, uint8_t len)
{
  if (!out) return;

  for (uint8_t i = 0; i < len; i++)
  {
    out[i] = (uint8_t)((v >> (i * 6)) & 0x3Fu);
  }
}

void MsgCodec::appendDebugSextetIfEnabled(uint8_t out[MSG_LEN_MAX], uint8_t &outLen)
{
  if (!s_debugSextetEnabled) return;
  if (!out) return;
  if (outLen >= MSG_LEN_MAX) return;

  out[outLen++] = (uint8_t)(s_debugSeq6 & 0x3Fu);
  s_debugSeq6 = (uint8_t)((s_debugSeq6 + 1) & 0x3Fu);
}

void MsgCodec::extractDebugSextetIfPresent(const uint8_t *in, uint8_t len, uint8_t baseLen, Msg &out)
{
  out.dbgPresent = false;
  out.dbgSeq6    = 0;

  if (!in) return;

  if (len == (uint8_t)(baseLen + 1))
  {
    out.dbgPresent = true;
    out.dbgSeq6    = (uint8_t)(in[baseLen] & 0x3Fu);
  }
}

// ------------------------------------------------------------
// Encode
// ------------------------------------------------------------

// Format:
// [B B T T T T]
// [S S S S S S]
// [x x S S S S]
bool MsgCodec::encodeSw16Id(uint8_t id,
                            uint16_t sw16,
                            uint8_t out[MSG_LEN_MAX],
                            uint8_t &outLen)
{
  if (!out) return false;
  if (id > 3) return false;

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_SW16_ID & 0x0Fu) << 0);
  v |= ((uint64_t)(id          & 0x03u) << 4);
  v |= ((uint64_t)(sw16        & 0xFFFFu) << 6);

  outLen = 4;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [S S T T T T]
// [S S S S S S]
// [S S S S S S]
// [A A A A S S]
// [A A A A A A]
bool MsgCodec::encodeSw16Ana10(uint16_t sw16,
                               uint16_t ana10,
                               uint8_t out[MSG_LEN_MAX],
                               uint8_t &outLen)
{
  if (!out) return false;
  if (ana10 > 1023) return false;

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_SW16_ANA10 & 0x0Fu) << 0);
  v |= ((uint64_t)(sw16           & 0xFFFFu) << 4);
  v |= ((uint64_t)(ana10          & 0x03FFu) << 20);

  outLen = 5;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [B B T T T T]
// [A A A A A A]
// [x x A A A A]
bool MsgCodec::encodeAna10Id(uint8_t id,
                             uint16_t ana10,
                             uint8_t out[MSG_LEN_MAX],
                             uint8_t &outLen)
{
  if (!out) return false;
  if (id > 3) return false;
  if (ana10 > 1023) return false;

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_ANA10_ID & 0x0Fu) << 0);
  v |= ((uint64_t)(id           & 0x03u) << 4);
  v |= ((uint64_t)(ana10        & 0x03FFu) << 6);

  outLen = 3;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [type:4][idA:2][anaA:10][idB:2][anaB:10]
bool MsgCodec::encodeAna10x2IdPair(uint8_t idA,
                                   uint16_t anaA,
                                   uint8_t idB,
                                   uint16_t anaB,
                                   uint8_t out[MSG_LEN_MAX],
                                   uint8_t &outLen)
{
  if (!out) return false;
  if (idA > 3) return false;
  if (idB > 3) return false;
  if (anaA > 1023) return false;
  if (anaB > 1023) return false;

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_ANA10X2_IDPAIR & 0x0Fu) << 0);
  v |= ((uint64_t)(idA                & 0x03u) << 4);
  v |= ((uint64_t)(anaA               & 0x03FFu) << 6);
  v |= ((uint64_t)(idB                & 0x03u) << 16);
  v |= ((uint64_t)(anaB               & 0x03FFu) << 18);

  outLen = 5;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [I I T T T T]
// [M V I I I I]
//
// swIndex64 est un index absolu 1..64.
// Il n'est pas "par banque" dans le message.
// La projection vers BANK0/BANK1/BANK2/BANK3 se fait côté RX scheduler.
bool MsgCodec::encodeSwEvent(uint8_t swIndex64,
                             bool state,
                             bool momentary,
                             uint8_t out[MSG_LEN_MAX],
                             uint8_t &outLen)
{
  if (!out) return false;
  if (swIndex64 < 1 || swIndex64 > 64) return false;

  const uint8_t idx = (uint8_t)(swIndex64 - 1);

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_SW_EVENT & 0x0Fu) << 0);
  v |= ((uint64_t)(idx          & 0x3Fu) << 4);
  v |= ((uint64_t)((state ? 1u : 0u)     & 0x01u) << 10);
  v |= ((uint64_t)((momentary ? 1u : 0u) & 0x01u) << 11);

  outLen = 2;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [S S T T T T]
// [S S S S S S]
// [S S S S S S]
// [G G G G S S]
// [G G G G G G]
// [A A A A G G]
// [A A A A A A]
bool MsgCodec::encodeSw16Angle12Ana10(uint16_t sw16,
                                      uint16_t angle12,
                                      uint16_t ana10,
                                      uint8_t out[MSG_LEN_MAX],
                                      uint8_t &outLen)
{
  if (!out) return false;
  if (angle12 > 4095) return false;
  if (ana10 > 1023) return false;

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_SW16_ANGLE12_ANA10 & 0x0Fu) << 0);
  v |= ((uint64_t)(sw16                   & 0xFFFFu) << 4);
  v |= ((uint64_t)(angle12                & 0x0FFFu) << 20);
  v |= ((uint64_t)(ana10                  & 0x03FFu) << 32);

  outLen = 7;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [B B T T T T]
// [S S S S S S]
// [A A S S S S]
// [A A A A A A]
bool MsgCodec::encodeSw16IdAna8(uint8_t id,
                                uint16_t sw16,
                                uint8_t ana8,
                                uint8_t out[MSG_LEN_MAX],
                                uint8_t &outLen)
{
  if (!out) return false;
  if (id > 3) return false;

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_SW16_ID_ANA8 & 0x0Fu) << 0);
  v |= ((uint64_t)(id               & 0x03u) << 4);
  v |= ((uint64_t)(sw16             & 0xFFFFu) << 6);
  v |= ((uint64_t)(ana8             & 0x00FFu) << 22);

  outLen = 5;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [B B T T T T]
// [A A A A A A]
// [x x x x A A]
bool MsgCodec::encodeAna8Id(uint8_t id,
                            uint8_t ana8,
                            uint8_t out[MSG_LEN_MAX],
                            uint8_t &outLen)
{
  if (!out) return false;
  if (id > 3) return false;

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_ANA8_ID & 0x0Fu) << 0);
  v |= ((uint64_t)(id          & 0x03u) << 4);
  v |= ((uint64_t)(ana8        & 0x00FFu) << 6);

  outLen = 3;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [B B T T T T]
// [S S S S S S]
// [x x x x S S]
bool MsgCodec::encodeSw8Id(uint8_t id,
                           uint8_t sw8,
                           uint8_t out[MSG_LEN_MAX],
                           uint8_t &outLen)
{
  if (!out) return false;
  if (id > 3) return false;

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_SW8_ID & 0x0Fu) << 0);
  v |= ((uint64_t)(id         & 0x03u) << 4);
  v |= ((uint64_t)(sw8        & 0x00FFu) << 6);

  outLen = 3;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [B B T T T T]
// [M M B B A A]
bool MsgCodec::encodeFlag22EventId(uint8_t id,
                                   uint8_t flagA2,
                                   uint8_t flagB2,
                                   uint8_t mode2,
                                   uint8_t out[MSG_LEN_MAX],
                                   uint8_t &outLen)
{
  if (!out) return false;
  if (id > 3) return false;
  if (flagA2 > 3) return false;
  if (flagB2 > 3) return false;
  if (mode2 > 3) return false;

  uint64_t v = 0;
  v |= ((uint64_t)(MSG_FLAG22_EVENT_ID & 0x0Fu) << 0);
  v |= ((uint64_t)(id                  & 0x03u) << 4);
  v |= ((uint64_t)(flagA2              & 0x03u) << 6);
  v |= ((uint64_t)(flagB2              & 0x03u) << 8);
  v |= ((uint64_t)(mode2               & 0x03u) << 10);

  outLen = 2;
  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [type:4][swCountMinus1:2][anaPresent:1][(idx6+state1)xN][anaId:2 + ana8:8 si anaPresent=1]
bool MsgCodec::encodeMultiSwAna8(uint8_t swCount,
                                 const uint8_t *swIndex64,
                                 const bool *state,
                                 bool anaPresent,
                                 uint8_t anaId,
                                 uint8_t ana8,
                                 uint8_t out[MSG_LEN_MAX],
                                 uint8_t &outLen)
{
  if (!out) return false;
  if (!swIndex64 || !state) return false;
  if (swCount < 1 || swCount > 4) return false;
  if (anaPresent && anaId > 3) return false;

  uint64_t v = 0;
  uint8_t bitPos = 0;

  v |= ((uint64_t)(MSG_MULTI_SW_ANA8 & 0x0Fu) << bitPos); bitPos += 4;
  v |= ((uint64_t)((swCount - 1)     & 0x03u) << bitPos); bitPos += 2;
  v |= ((uint64_t)(anaPresent ? 1u : 0u)      << bitPos); bitPos += 1;

  for (uint8_t i = 0; i < swCount; i++)
  {
    const uint8_t idx = swIndex64[i];
    if (idx < 1 || idx > 64) return false;

    v |= ((uint64_t)((idx - 1) & 0x3Fu) << bitPos); bitPos += 6;
    v |= ((uint64_t)(state[i] ? 1u : 0u) << bitPos); bitPos += 1;
  }

  if (anaPresent)
  {
    v |= ((uint64_t)(anaId & 0x03u) << bitPos); bitPos += 2;
    v |= ((uint64_t)(ana8  & 0xFFu) << bitPos); bitPos += 8;
  }

  outLen = (uint8_t)((bitPos + 5) / 6);
  if (outLen > MSG_LEN_MAX) return false;

  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// Format:
// [type:4][swCountMinus1:2][anaPresent:1][(idx6+state1)xN][anaId:2 + ana10:10 si anaPresent=1]
bool MsgCodec::encodeMultiSwAna10(uint8_t swCount,
                                  const uint8_t *swIndex64,
                                  const bool *state,
                                  bool anaPresent,
                                  uint8_t anaId,
                                  uint16_t ana10,
                                  uint8_t out[MSG_LEN_MAX],
                                  uint8_t &outLen)
{
  if (!out) return false;
  if (!swIndex64 || !state) return false;
  if (swCount < 1 || swCount > 4) return false;
  if (anaPresent && anaId > 3) return false;
  if (ana10 > 1023) return false;

  uint64_t v = 0;
  uint8_t bitPos = 0;

  v |= ((uint64_t)(MSG_MULTI_SW_ANA10 & 0x0Fu) << bitPos); bitPos += 4;
  v |= ((uint64_t)((swCount - 1)      & 0x03u) << bitPos); bitPos += 2;
  v |= ((uint64_t)(anaPresent ? 1u : 0u)       << bitPos); bitPos += 1;

  for (uint8_t i = 0; i < swCount; i++)
  {
    const uint8_t idx = swIndex64[i];
    if (idx < 1 || idx > 64) return false;

    v |= ((uint64_t)((idx - 1) & 0x3Fu) << bitPos); bitPos += 6;
    v |= ((uint64_t)(state[i] ? 1u : 0u) << bitPos); bitPos += 1;
  }

  if (anaPresent)
  {
    v |= ((uint64_t)(anaId  & 0x03u)   << bitPos); bitPos += 2;
    v |= ((uint64_t)(ana10  & 0x03FFu) << bitPos); bitPos += 10;
  }

  outLen = (uint8_t)((bitPos + 5) / 6);
  if (outLen > MSG_LEN_MAX) return false;

  u64ToSextets(v, out, outLen);
  appendDebugSextetIfEnabled(out, outLen);
  return true;
}

// ------------------------------------------------------------
// Decode helpers
// ------------------------------------------------------------

uint8_t MsgCodec::getType(const uint8_t *in, uint8_t len)
{
  if (!in || len == 0) return MSG_NONE;
  return (uint8_t)(in[0] & 0x0Fu);
}

bool MsgCodec::decodeTypeSw16Id(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 4 || len > 5) return false;

  const uint8_t baseLen = 4;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_SW16_ID) return false;

  out.type      = MSG_SW16_ID;
  out.id        = (uint8_t)((v >> 4) & 0x03u);
  out.id2       = 0;
  out.sw16      = (uint16_t)((v >> 6) & 0xFFFFu);
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = 0;
  out.ana10     = 0;
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeSw16Ana10(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 5 || len > 6) return false;

  const uint8_t baseLen = 5;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_SW16_ANA10) return false;

  out.type      = MSG_SW16_ANA10;
  out.id        = 0;
  out.id2       = 0;
  out.sw16      = (uint16_t)((v >> 4) & 0xFFFFu);
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = 0;
  out.ana10     = (uint16_t)((v >> 20) & 0x03FFu);
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeAna10Id(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 3 || len > 4) return false;

  const uint8_t baseLen = 3;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_ANA10_ID) return false;

  out.type      = MSG_ANA10_ID;
  out.id        = (uint8_t)((v >> 4) & 0x03u);
  out.id2       = 0;
  out.sw16      = 0;
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = 0;
  out.ana10     = (uint16_t)((v >> 6) & 0x03FFu);
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeAna10x2IdPair(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 5 || len > 6) return false;

  const uint8_t baseLen = 5;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_ANA10X2_IDPAIR) return false;

  out.type      = MSG_ANA10X2_IDPAIR;
  out.id        = (uint8_t)((v >> 4) & 0x03u);
  out.id2       = (uint8_t)((v >> 16) & 0x03u);
  out.sw16      = 0;
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = 0;
  out.ana10     = (uint16_t)((v >> 6) & 0x03FFu);
  out.ana10_b   = (uint16_t)((v >> 18) & 0x03FFu);
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeSwEvent(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 2 || len > 3) return false;

  const uint8_t baseLen = 2;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_SW_EVENT) return false;

  const uint8_t idx = (uint8_t)((v >> 4) & 0x3Fu);
  if (idx >= 64) return false;

  out.type      = MSG_SW_EVENT;
  out.id        = 0;
  out.id2       = 0;
  out.sw16      = 0;
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = 0;
  out.ana10     = 0;
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = (uint8_t)(idx + 1);
  out.swState   = (((v >> 10) & 0x01u) != 0);
  out.momentary = (((v >> 11) & 0x01u) != 0);
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeSw16Angle12Ana10(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 7 || len > 8) return false;

  const uint8_t baseLen = 7;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_SW16_ANGLE12_ANA10) return false;

  out.type      = MSG_SW16_ANGLE12_ANA10;
  out.id        = 0;
  out.id2       = 0;
  out.sw16      = (uint16_t)((v >> 4) & 0xFFFFu);
  out.sw8       = 0;
  out.angle12   = (uint16_t)((v >> 20) & 0x0FFFu);
  out.ana8      = 0;
  out.ana10     = (uint16_t)((v >> 32) & 0x03FFu);
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeSw16IdAna8(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 5 || len > 6) return false;

  const uint8_t baseLen = 5;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_SW16_ID_ANA8) return false;

  out.type      = MSG_SW16_ID_ANA8;
  out.id        = (uint8_t)((v >> 4) & 0x03u);
  out.id2       = 0;
  out.sw16      = (uint16_t)((v >> 6) & 0xFFFFu);
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = (uint8_t)((v >> 22) & 0x00FFu);
  out.ana10     = 0;
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeAna8Id(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 3 || len > 4) return false;

  const uint8_t baseLen = 3;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_ANA8_ID) return false;

  out.type      = MSG_ANA8_ID;
  out.id        = (uint8_t)((v >> 4) & 0x03u);
  out.id2       = 0;
  out.sw16      = 0;
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = (uint8_t)((v >> 6) & 0x00FFu);
  out.ana10     = 0;
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeSw8Id(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 3 || len > 4) return false;

  const uint8_t baseLen = 3;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_SW8_ID) return false;

  out.type      = MSG_SW8_ID;
  out.id        = (uint8_t)((v >> 4) & 0x03u);
  out.id2       = 0;
  out.sw16      = 0;
  out.sw8       = (uint8_t)((v >> 6) & 0x00FFu);
  out.angle12   = 0;
  out.ana8      = 0;
  out.ana10     = 0;
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeFlag22EventId(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in || len < 2 || len > 3) return false;

  const uint8_t baseLen = 2;
  uint64_t v = sextetsToU64(in, baseLen);
  if (((v >> 0) & 0x0Fu) != MSG_FLAG22_EVENT_ID) return false;

  out.type      = MSG_FLAG22_EVENT_ID;
  out.id        = (uint8_t)((v >> 4) & 0x03u);
  out.id2       = 0;
  out.sw16      = 0;
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = 0;
  out.ana10     = 0;
  out.ana10_b   = 0;
  out.flagA2    = (uint8_t)((v >> 6) & 0x03u);
  out.flagB2    = (uint8_t)((v >> 8) & 0x03u);
  out.mode2     = (uint8_t)((v >> 10) & 0x03u);
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;
  out.valid     = true;

  extractDebugSextetIfPresent(in, len, baseLen, out);
  return true;
}

bool MsgCodec::decodeTypeMultiSwAna8(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in) return false;
  if (len < 3 || len > 8) return false;

  const uint8_t baseLenNoAna[4]   = {3, 4, 5, 6};
  const uint8_t baseLenWithAna[4] = {4, 6, 7, 8};

  bool matched = false;
  uint8_t matchedBaseLen = 0;
  uint8_t matchedSwCount = 0;
  bool matchedAnaPresent = false;

  for (uint8_t swCount = 1; swCount <= 4; swCount++)
  {
    for (uint8_t anaPresent = 0; anaPresent <= 1; anaPresent++)
    {
      const uint8_t baseLen = anaPresent ? baseLenWithAna[swCount - 1]
                                         : baseLenNoAna[swCount - 1];

      if (!(len == baseLen || len == (uint8_t)(baseLen + 1))) continue;
      if (baseLen > MSG_LEN_MAX) continue;

      const uint64_t v = sextetsToU64(in, baseLen);
      if (((v >> 0) & 0x0Fu) != MSG_MULTI_SW_ANA8) continue;

      uint8_t bitPos = 4;
      const uint8_t msgSwCount = (uint8_t)(((v >> bitPos) & 0x03u) + 1u);
      bitPos += 2;

      const bool msgAnaPresent = ((((v >> bitPos) & 0x01u) != 0));
      bitPos += 1;

      if (msgSwCount != swCount) continue;
      if (msgAnaPresent != (anaPresent != 0)) continue;

      matched = true;
      matchedBaseLen = baseLen;
      matchedSwCount = swCount;
      matchedAnaPresent = msgAnaPresent;
      break;
    }

    if (matched) break;
  }

  if (!matched) return false;

  const uint64_t v = sextetsToU64(in, matchedBaseLen);

  uint8_t bitPos = 4;
  const uint8_t swCount = (uint8_t)(((v >> bitPos) & 0x03u) + 1u);
  bitPos += 2;

  const bool anaPresent = ((((v >> bitPos) & 0x01u) != 0));
  bitPos += 1;

  if (swCount != matchedSwCount) return false;
  if (anaPresent != matchedAnaPresent) return false;

  out.type      = MSG_MULTI_SW_ANA8;
  out.valid     = true;
  out.id        = 0;
  out.id2       = 0;
  out.sw16      = 0;
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = 0;
  out.ana10     = 0;
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;

  out.multiCount      = swCount;
  out.multiAnaPresent = anaPresent;

  for (uint8_t i = 0; i < MULTI_SW_MAX; i++)
  {
    out.multiIndex[i] = 0;
    out.multiState[i] = false;
  }

  for (uint8_t i = 0; i < swCount; i++)
  {
    const uint8_t idx = (uint8_t)((v >> bitPos) & 0x3Fu);
    bitPos += 6;

    const bool st = (((v >> bitPos) & 0x01u) != 0);
    bitPos += 1;

    if (idx >= 64) return false;

    out.multiIndex[i] = (uint8_t)(idx + 1);
    out.multiState[i] = st;
  }

  if (anaPresent)
  {
    out.id = (uint8_t)((v >> bitPos) & 0x03u);
    bitPos += 2;

    out.ana8 = (uint8_t)((v >> bitPos) & 0xFFu);
    bitPos += 8;
  }

  extractDebugSextetIfPresent(in, len, matchedBaseLen, out);
  return true;
}

bool MsgCodec::decodeTypeMultiSwAna10(const uint8_t *in, uint8_t len, Msg &out)
{
  if (!in) return false;
  if (len < 3 || len > 8) return false;

  const uint8_t baseLenNoAna[4]   = {3, 4, 5, 6};
  const uint8_t baseLenWithAna[4] = {5, 6, 7, 8};

  bool matched = false;
  uint8_t matchedBaseLen = 0;
  uint8_t matchedSwCount = 0;
  bool matchedAnaPresent = false;

  for (uint8_t swCount = 1; swCount <= 4; swCount++)
  {
    for (uint8_t anaPresent = 0; anaPresent <= 1; anaPresent++)
    {
      const uint8_t baseLen = anaPresent ? baseLenWithAna[swCount - 1]
                                         : baseLenNoAna[swCount - 1];

      if (!(len == baseLen || len == (uint8_t)(baseLen + 1))) continue;
      if (baseLen > MSG_LEN_MAX) continue;

      const uint64_t v = sextetsToU64(in, baseLen);
      if (((v >> 0) & 0x0Fu) != MSG_MULTI_SW_ANA10) continue;

      uint8_t bitPos = 4;
      const uint8_t msgSwCount = (uint8_t)(((v >> bitPos) & 0x03u) + 1u);
      bitPos += 2;

      const bool msgAnaPresent = ((((v >> bitPos) & 0x01u) != 0));
      bitPos += 1;

      if (msgSwCount != swCount) continue;
      if (msgAnaPresent != (anaPresent != 0)) continue;

      matched = true;
      matchedBaseLen = baseLen;
      matchedSwCount = swCount;
      matchedAnaPresent = msgAnaPresent;
      break;
    }

    if (matched) break;
  }

  if (!matched) return false;

  const uint64_t v = sextetsToU64(in, matchedBaseLen);

  uint8_t bitPos = 4;
  const uint8_t swCount = (uint8_t)(((v >> bitPos) & 0x03u) + 1u);
  bitPos += 2;

  const bool anaPresent = ((((v >> bitPos) & 0x01u) != 0));
  bitPos += 1;

  if (swCount != matchedSwCount) return false;
  if (anaPresent != matchedAnaPresent) return false;

  out.type      = MSG_MULTI_SW_ANA10;
  out.valid     = true;
  out.id        = 0;
  out.id2       = 0;
  out.sw16      = 0;
  out.sw8       = 0;
  out.angle12   = 0;
  out.ana8      = 0;
  out.ana10     = 0;
  out.ana10_b   = 0;
  out.flagA2    = 0;
  out.flagB2    = 0;
  out.mode2     = 0;
  out.swIndex64 = 0;
  out.swState   = false;
  out.momentary = false;

  out.multiCount      = swCount;
  out.multiAnaPresent = anaPresent;

  for (uint8_t i = 0; i < MULTI_SW_MAX; i++)
  {
    out.multiIndex[i] = 0;
    out.multiState[i] = false;
  }

  for (uint8_t i = 0; i < swCount; i++)
  {
    const uint8_t idx = (uint8_t)((v >> bitPos) & 0x3Fu);
    bitPos += 6;

    const bool st = (((v >> bitPos) & 0x01u) != 0);
    bitPos += 1;

    if (idx >= 64) return false;

    out.multiIndex[i] = (uint8_t)(idx + 1);
    out.multiState[i] = st;
  }

  if (anaPresent)
  {
    out.id = (uint8_t)((v >> bitPos) & 0x03u);
    bitPos += 2;

    out.ana10 = (uint16_t)((v >> bitPos) & 0x03FFu);
    bitPos += 10;
  }

  extractDebugSextetIfPresent(in, len, matchedBaseLen, out);
  return true;
}

// ------------------------------------------------------------
// Global decode
// ------------------------------------------------------------

bool MsgCodec::decode(const uint8_t *in, uint8_t len, Msg &out)
{
  reset(out);

  if (!in || len == 0) return false;

  const uint8_t type = getType(in, len);

  switch (type)
  {
    case MSG_SW16_ID:
      return decodeTypeSw16Id(in, len, out);

    case MSG_SW16_ANA10:
      return decodeTypeSw16Ana10(in, len, out);

    case MSG_ANA10_ID:
      return decodeTypeAna10Id(in, len, out);

    case MSG_ANA10X2_IDPAIR:
      return decodeTypeAna10x2IdPair(in, len, out);

    case MSG_SW_EVENT:
      return decodeTypeSwEvent(in, len, out);

    case MSG_SW16_ANGLE12_ANA10:
      return decodeTypeSw16Angle12Ana10(in, len, out);

    case MSG_SW16_ID_ANA8:
      return decodeTypeSw16IdAna8(in, len, out);

    case MSG_ANA8_ID:
      return decodeTypeAna8Id(in, len, out);

    case MSG_SW8_ID:
      return decodeTypeSw8Id(in, len, out);

    case MSG_FLAG22_EVENT_ID:
      return decodeTypeFlag22EventId(in, len, out);

    case MSG_MULTI_SW_ANA8:
      return decodeTypeMultiSwAna8(in, len, out);

    case MSG_MULTI_SW_ANA10:
      return decodeTypeMultiSwAna10(in, len, out);

    default:
      out.type = type;
      return false;
  }
}

// ------------------------------------------------------------
// Utils
// ------------------------------------------------------------

const __FlashStringHelper* MsgCodec::typeToStr(uint8_t type)
{
  switch(type)
  {
    case MSG_NONE:                 return F("NONE");
    case MSG_SW16_ID:              return F("SW16_ID");
    case MSG_SW16_ANA10:           return F("SW16_ANA10");
    case MSG_ANA10_ID:             return F("ANA10_ID");
    case MSG_ANA10X2_IDPAIR:       return F("ANA10X2_IDPAIR");
    case MSG_SW_EVENT:             return F("SW_EVENT");
    case MSG_SW16_ANGLE12_ANA10:   return F("SW16_ANGLE12_ANA10");
    case MSG_SW16_ID_ANA8:         return F("SW16_ID_ANA8");
    case MSG_ANA8_ID:              return F("ANA8_ID");
    case MSG_SW8_ID:               return F("SW8_ID");
    case MSG_FLAG22_EVENT_ID:      return F("FLAG22_EVENT_ID");
    case MSG_MULTI_SW_ANA8:        return F("MULTI_SW_ANA8");
    case MSG_MULTI_SW_ANA10:       return F("MULTI_SW_ANA10");
    default:                       return F("UNKNOWN");
  }
}

const __FlashStringHelper* MsgCodec::flagEventModeToStr(uint8_t mode2)
{
  switch(mode2)
  {
    case FLAG_EVENT_SET:      return F("SET");
    case FLAG_EVENT_PULSE:    return F("PULSE");
    case FLAG_EVENT_TOGGLE:   return F("TOGGLE");
    case FLAG_EVENT_RESERVED: return F("RESERVED");
    default:                  return F("UNKNOWN");
  }
}