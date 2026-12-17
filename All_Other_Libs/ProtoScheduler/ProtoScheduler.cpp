#include <ProtoScheduler.h>
#include <string.h>

// ============================================================
// DEBUG
// ============================================================

#define PROTO_TX_DEBUG 0

#if PROTO_TX_DEBUG
  #define TXDBG_BEGIN(x)   Serial.print(x)
  #define TXDBG(x)         Serial.print(x)
  #define TXDBGLN(x)       Serial.println(x)
#else
  #define TXDBG_BEGIN(x)   do {} while(0)
  #define TXDBG(x)         do {} while(0)
  #define TXDBGLN(x)       do {} while(0)
#endif

// ============================================================
// INTERNAL
// ============================================================

static int8_t swIdx(ProtoBlockId b)
{
  if (b >= PB_BANK0 && b <= PB_BANK3) return (int8_t)b;
  return -1;
}

static int8_t anaIdx(ProtoBlockId b)
{
  if (b >= PB_ANA0 && b <= PB_ANA3) return (int8_t)(b - PB_ANA0);
  return -1;
}

static bool qIsEmpty(const ProtoTxScheduler &s)
{
  return s.qHead == s.qTail;
}

static bool qFull(const ProtoTxScheduler &s)
{
  if (s.qSize < 2) return true;
  return ((uint8_t)(s.qHead + 1) % s.qSize) == s.qTail;
}

static TxEvent* qPeek(ProtoTxScheduler &s)
{
  if (qIsEmpty(s)) return nullptr;
  return &s.queue[s.qTail];
}

static void qPop(ProtoTxScheduler &s)
{
  s.qTail = (uint8_t)((s.qTail + 1) % s.qSize);
}

static bool ana10BlockHasMixedSnapshot(const ProtoTxScheduler &s, ProtoBlockId anaBlock)
{
  for (uint8_t i = 0; i < s.snapCount; i++)
  {
    const TxSnapshotDef &d = s.snaps[i];
    if (d.kind != TXMK_SW16_ANA10) continue;
    if (d.anaBlock == anaBlock) return true;
  }
  return false;
}

static bool ana8BlockHasMixedSnapshot(const ProtoTxScheduler &s, ProtoBlockId anaBlock)
{
  for (uint8_t i = 0; i < s.snapCount; i++)
  {
    const TxSnapshotDef &d = s.snaps[i];
    if (d.kind != TXMK_SW16_ID_ANA8) continue;
    if (d.anaBlock == anaBlock) return true;
  }
  return false;
}

static uint8_t bankFromAbsoluteSw64(uint8_t swIndex64)
{
  if (swIndex64 < 1 || swIndex64 > 64) return 0xFF;
  const uint8_t idx0 = (uint8_t)(swIndex64 - 1);
  return (uint8_t)(idx0 / 16);
}

static uint8_t bitFromAbsoluteSw64(uint8_t swIndex64)
{
  if (swIndex64 < 1 || swIndex64 > 64) return 0xFF;
  const uint8_t idx0 = (uint8_t)(swIndex64 - 1);
  return (uint8_t)(idx0 % 16);
}

static bool rtApplyAbsoluteSw64(ProtoRuntime &rt, uint8_t swIndex64, bool state)
{
  if (swIndex64 < 1 || swIndex64 > 64) return false;

  const uint8_t bank = bankFromAbsoluteSw64(swIndex64);
  const uint8_t bit  = bitFromAbsoluteSw64(swIndex64);

  if (bank > 3 || bit > 15) return false;

  uint16_t v = 0;
  if (rt.sw16Valid[bank]) v = rt.sw16[bank];

  if (state) v |=  (uint16_t)(1u << bit);
  else       v &= (uint16_t)~(1u << bit);

  rt.sw16[bank] = v;
  rt.sw16Valid[bank] = true;
  return true;
}

// ------------------------------------------------------------
// DEBUG HELPERS
// ------------------------------------------------------------

static const char* txDecisionToStr(TxDecisionKind k)
{
  switch (k)
  {
    case TXDEC_NONE:              return "NONE";
    case TXDEC_SEND_SW_EVENT:     return "SW_EVENT";
    case TXDEC_SEND_MULTI_NO_ANA: return "MULTI";
    case TXDEC_SEND_MULTI_ANA8:   return "MULTI_ANA8";
    case TXDEC_SEND_MULTI_ANA10:  return "MULTI_ANA10";
    case TXDEC_PREFER_SNAPSHOT:   return "SNAPSHOT";
    default:                      return "?";
  }
}

static const char* txKindToStr(TxMsgKind k)
{
  switch (k)
  {
    case TXMK_SW16_ID:           return "SW16_ID";
    case TXMK_SW16_ANA10:        return "SW16_ANA10";
    case TXMK_ANA10_ID:          return "ANA10_ID";
    case TXMK_ANA10X2_IDPAIR:    return "ANA10X2_IDPAIR";
    case TXMK_SW16_ID_ANA8:      return "SW16_ID_ANA8";
    case TXMK_ANA8_ID:           return "ANA8_ID";
    case TXMK_MULTI_SW_ANA8:     return "MULTI_SW_ANA8";
    case TXMK_MULTI_SW_ANA10:    return "MULTI_SW_ANA10";
    case TXMK_FLAG22_ID:         return "FLAG22_ID";
    default:                     return "?";
  }
}

static const char* txEventTypeToStr(uint8_t t)
{
  switch (t)
  {
    case TXEV_NONE:      return "NONE";
    case TXEV_SW:        return "SW";
    case TXEV_ANA10:     return "ANA10";
    case TXEV_ANA10PAIR: return "ANA10PAIR";
    case TXEV_ANA8:      return "ANA8";
    case TXEV_FLAG22:    return "FLAG22";
    default:             return "?";
  }
}

static void dbgPrintBatch(const char *prefix, const TxPendingBatch &b)
{
#if PROTO_TX_DEBUG
  Serial.print(prefix);
  Serial.print(F(" active="));
  Serial.print(b.active ? 1 : 0);
  Serial.print(F(" committed="));
  Serial.print(b.committed ? 1 : 0);
  Serial.print(F(" transmitting="));
  Serial.print(b.transmitting ? 1 : 0);
  Serial.print(F(" swCount="));
  Serial.print(b.swCount);
  Serial.print(F(" firstEventMs="));
  Serial.print(b.firstEventMs);
  Serial.print(F(" lastUpdateMs="));
  Serial.print(b.lastUpdateMs);
  Serial.print(F(" routeLocked="));
  Serial.print(b.routeLocked ? 1 : 0);

  if (b.routeLocked)
  {
    Serial.print(F(" routeKind="));
    Serial.print(txKindToStr(b.routeKind));
    Serial.print(F(" routeAnaBlock="));
    Serial.print((int)b.routeAnaBlock);
    Serial.print(F(" routeAnaId="));
    Serial.print(b.routeAnaId);
  }

  Serial.print(F(" sw=["));
  for (uint8_t i = 0; i < b.swCount; i++)
  {
    if (i) Serial.print(F(","));
    Serial.print(b.swIndex64[i]);
    Serial.print(F(":"));
    Serial.print(b.swState[i] ? 1 : 0);
  }
  Serial.print(F("]"));

  Serial.print(F(" ana8Present="));
  Serial.print(b.ana8Present ? 1 : 0);
  if (b.ana8Present)
  {
    Serial.print(F(" ana8Id="));
    Serial.print(b.ana8Id);
    Serial.print(F(" ana8="));
    Serial.print(b.ana8Value);
  }

  Serial.print(F(" ana10Present="));
  Serial.print(b.ana10Present ? 1 : 0);
  if (b.ana10Present)
  {
    Serial.print(F(" ana10Id="));
    Serial.print(b.ana10Id);
    Serial.print(F(" ana10="));
    Serial.print(b.ana10Value);
  }

  Serial.println();
#else
  (void)prefix;
  (void)b;
#endif
}

// ------------------------------------------------------------
// Queue helpers for ANA10_ID / ANA8_ID
// ------------------------------------------------------------

static uint8_t qCountPendingAna10EventsById(ProtoTxScheduler &s,
                                            uint8_t id,
                                            TxEvent** lastMatch)
{
  if (lastMatch) *lastMatch = nullptr;
  if (qIsEmpty(s)) return 0;

  uint8_t count = 0;
  uint8_t i = s.qTail;

  while (i != s.qHead)
  {
    TxEvent &e = s.queue[i];
    if (e.type == TXEV_ANA10 && e.id == id)
    {
      count++;
      if (lastMatch) *lastMatch = &e;
    }
    i = (uint8_t)((i + 1) % s.qSize);
  }

  return count;
}

static uint8_t qCountPendingAna8EventsById(ProtoTxScheduler &s,
                                           uint8_t id,
                                           TxEvent** lastMatch)
{
  if (lastMatch) *lastMatch = nullptr;
  if (qIsEmpty(s)) return 0;

  uint8_t count = 0;
  uint8_t i = s.qTail;

  while (i != s.qHead)
  {
    TxEvent &e = s.queue[i];
    if (e.type == TXEV_ANA8 && e.id == id)
    {
      count++;
      if (lastMatch) *lastMatch = &e;
    }
    i = (uint8_t)((i + 1) % s.qSize);
  }

  return count;
}

// ------------------------------------------------------------
// MULTI batch helpers
// ------------------------------------------------------------

static void batchClear(TxPendingBatch &b)
{
  b.active        = false;
  b.committed     = false;
  b.transmitting  = false;

  b.firstEventMs  = 0;
  b.lastUpdateMs  = 0;

  b.routeLocked   = false;
  b.routeKind     = TXMK_MULTI_SW_ANA8;
  b.routeAnaBlock = PB_NONE;
  b.routeAnaId    = 0;

  b.swCount = 0;
  for (uint8_t i = 0; i < MsgCodec::MULTI_SW_MAX; i++)
  {
    b.swIndex64[i] = 0;
    b.swState[i]   = false;
  }

  b.ana8Present  = false;
  b.ana8Id       = 0;
  b.ana8Value    = 0;

  b.ana10Present = false;
  b.ana10Id      = 0;
  b.ana10Value   = 0;
}

static void batchCopy(TxPendingBatch &dst, const TxPendingBatch &src)
{
  dst = src;
}

static bool batchContainsSw(const TxPendingBatch &b, uint8_t swIndex64, uint8_t *pos = nullptr)
{
  for (uint8_t i = 0; i < b.swCount; i++)
  {
    if (b.swIndex64[i] == swIndex64)
    {
      if (pos) *pos = i;
      return true;
    }
  }
  return false;
}

static bool batchContainsBank(const TxPendingBatch &b, uint8_t bank)
{
  for (uint8_t i = 0; i < b.swCount; i++)
  {
    if (bankFromAbsoluteSw64(b.swIndex64[i]) == bank) return true;
  }
  return false;
}

static bool batchHasAttachedAnaRoute(const TxPendingBatch &b)
{
  return b.routeAnaBlock != PB_NONE;
}

static bool batchAddOrUpdateSw(TxPendingBatch &b, uint8_t swIndex64, bool state)
{
  if (swIndex64 < 1 || swIndex64 > 64) return false;

  const uint32_t now = millis();

  uint8_t pos = 0;
  if (batchContainsSw(b, swIndex64, &pos))
  {
    b.swState[pos] = state;
    b.active = true;
    if (b.firstEventMs == 0) b.firstEventMs = now;
    b.lastUpdateMs = now;
    return true;
  }

  if (b.swCount >= MsgCodec::MULTI_SW_MAX) return false;

  b.swIndex64[b.swCount] = swIndex64;
  b.swState[b.swCount]   = state;
  b.swCount++;
  b.active = true;

  if (b.firstEventMs == 0) b.firstEventMs = now;
  b.lastUpdateMs = now;

  return true;
}

static bool batchLockRoute(TxPendingBatch &b, const TxMultiRoute &r)
{
  if (!b.routeLocked)
  {
    b.routeLocked   = true;
    b.routeKind     = r.kind;

    b.routeAnaBlock = PB_NONE;
    b.routeAnaId    = 0;
    return true;
  }

  if (b.routeKind != r.kind) return false;
  return true;
}

static bool batchAttachAnaRouteIdentity(TxPendingBatch &b, const TxMultiRoute &r)
{
  if (!batchLockRoute(b, r)) return false;
  if (r.anaBlock == PB_NONE) return false;

  if (!batchHasAttachedAnaRoute(b))
  {
    b.routeAnaBlock = r.anaBlock;
    b.routeAnaId    = r.anaId;
    return true;
  }

  return (b.routeAnaBlock == r.anaBlock) && (b.routeAnaId == r.anaId);
}

static bool batchCompatibleWithRoute(const TxPendingBatch &b, const TxMultiRoute &r)
{
  if (!b.active || b.swCount == 0) return true;
  if (!b.routeLocked) return true;

  if (b.routeKind != r.kind) return false;

  if (r.kind == TXMK_MULTI_SW_ANA8  && b.ana10Present) return false;
  if (r.kind == TXMK_MULTI_SW_ANA10 && b.ana8Present)  return false;

  return true;
}

static const TxMultiRoute* findMultiRouteForSwIndex(const ProtoTxScheduler &s, uint8_t swIndex64)
{
  const uint8_t bank = bankFromAbsoluteSw64(swIndex64);
  if (bank > 3) return nullptr;

  for (uint8_t i = 0; i < s.multiRouteCount; i++)
  {
    const TxMultiRoute &r = s.multiRoutes[i];
    if ((uint8_t)r.swBlock == bank)
      return &r;
  }

  return nullptr;
}

static const TxMultiRoute* findMultiRouteForAnaBlock(const ProtoTxScheduler &s,
                                                     ProtoBlockId anaBlock,
                                                     TxMsgKind kind)
{
  for (uint8_t i = 0; i < s.multiRouteCount; i++)
  {
    const TxMultiRoute &r = s.multiRoutes[i];
    if (r.anaBlock != anaBlock) continue;
    if (r.kind != kind) continue;
    return &r;
  }
  return nullptr;
}

static bool batchAttachAna10IfPossible(TxPendingBatch &b,
                                       const TxMultiRoute &r,
                                       const ProtoRuntime &rt)
{
  if (!b.active || b.swCount == 0) return false;
  if (!batchCompatibleWithRoute(b, r)) return false;
  if (r.kind != TXMK_MULTI_SW_ANA10) return false;
  if (r.anaBlock == PB_NONE) return false;
  if (!protoIsAnaValid(rt, r.anaBlock)) return false;
  if (b.ana8Present) return false;

  const int8_t bank = swIdx(r.swBlock);
  if (bank < 0) return false;
  if (!batchContainsBank(b, (uint8_t)bank)) return false;

  uint16_t v = 0;
  if (!protoGetAna10(rt, r.anaBlock, v)) return false;

  if (!b.ana10Present)
  {
    if (!batchAttachAnaRouteIdentity(b, r)) return false;
  }
  else
  {
    if (b.routeAnaBlock != r.anaBlock) return false;
    if (b.routeAnaId    != r.anaId)    return false;
  }

  b.ana10Present = true;
  b.ana10Id      = r.anaId;
  b.ana10Value   = v;
  b.active       = true;
  b.lastUpdateMs = millis();
  return true;
}

static bool batchAttachAna8IfPossible(TxPendingBatch &b,
                                      const TxMultiRoute &r,
                                      const ProtoRuntime &rt)
{
  if (!b.active || b.swCount == 0) return false;
  if (!batchCompatibleWithRoute(b, r)) return false;
  if (r.kind != TXMK_MULTI_SW_ANA8) return false;
  if (r.anaBlock == PB_NONE) return false;
  if (!protoIsAna8Valid(rt, r.anaBlock)) return false;
  if (b.ana10Present) return false;

  const int8_t bank = swIdx(r.swBlock);
  if (bank < 0) return false;
  if (!batchContainsBank(b, (uint8_t)bank)) return false;

  uint8_t v = 0;
  if (!protoGetAna8(rt, r.anaBlock, v)) return false;

  if (!b.ana8Present)
  {
    if (!batchAttachAnaRouteIdentity(b, r)) return false;
  }
  else
  {
    if (b.routeAnaBlock != r.anaBlock) return false;
    if (b.routeAnaId    != r.anaId)    return false;
  }

  b.ana8Present  = true;
  b.ana8Id       = r.anaId;
  b.ana8Value    = v;
  b.active       = true;
  b.lastUpdateMs = millis();
  return true;
}

static bool txCanSendPendingBatch(const TxPendingBatch &b)
{
  return b.active && (b.swCount >= 1);
}

static bool batchHoldExpired(const ProtoTxScheduler &s, const TxPendingBatch &b, uint32_t now)
{
  if (!b.active || b.swCount == 0) return false;

  if (b.swCount >= MsgCodec::MULTI_SW_MAX) return true;
  if (b.lastUpdateMs == 0) return false;

  return (uint32_t)(now - b.lastUpdateMs) >= s.multiHoldMs;
}

static void batchPromoteNextIfNeeded(ProtoTxScheduler &s)
{
  if (!s.pending.active && s.nextBatch.active)
  {
    batchCopy(s.pending, s.nextBatch);
    batchClear(s.nextBatch);
#if PROTO_TX_DEBUG
    Serial.println(F("[TXBATCH] promote nextBatch -> pending"));
    dbgPrintBatch("[TXBATCH] pending", s.pending);
#endif
  }
}

static void batchRemoveAt(TxPendingBatch &b, uint8_t pos)
{
  if (pos >= b.swCount) return;

  for (uint8_t i = pos; (uint8_t)(i + 1) < b.swCount; i++)
  {
    b.swIndex64[i] = b.swIndex64[i + 1];
    b.swState[i]   = b.swState[i + 1];
  }

  if (b.swCount > 0) b.swCount--;

  if (b.swCount < MsgCodec::MULTI_SW_MAX)
  {
    b.swIndex64[b.swCount] = 0;
    b.swState[b.swCount]   = false;
  }

  if (b.swCount == 0)
  {
    batchClear(b);
  }
  else
  {
    b.lastUpdateMs = millis();
  }
}

static bool batchPopOneSwAsEvent(TxPendingBatch &b,
                                 uint8_t &swIndex64,
                                 bool &swState)
{
  if (!b.active || b.swCount == 0) return false;

  swIndex64 = b.swIndex64[0];
  swState   = b.swState[0];

  batchRemoveAt(b, 0);
  return true;
}

static bool tryRouteSwIntoSpecificBatch(TxPendingBatch &b,
                                        const ProtoRuntime &rt,
                                        uint8_t swIndex64,
                                        bool state,
                                        const TxMultiRoute &r)
{
  if (b.committed) return false;
  if (!batchCompatibleWithRoute(b, r)) return false;
  if (!batchLockRoute(b, r)) return false;
  if (!batchAddOrUpdateSw(b, swIndex64, state)) return false;

  if (r.kind == TXMK_MULTI_SW_ANA10)
    batchAttachAna10IfPossible(b, r, rt);
  else if (r.kind == TXMK_MULTI_SW_ANA8)
    batchAttachAna8IfPossible(b, r, rt);

#if PROTO_TX_DEBUG
  Serial.print(F("[TXBATCH] add sw="));
  Serial.print(swIndex64);
  Serial.print(F(" state="));
  Serial.print(state ? 1 : 0);
  Serial.print(F(" via route="));
  Serial.println(txKindToStr(r.kind));
  dbgPrintBatch("[TXBATCH] batch", b);
#endif

  return true;
}

static bool tryRouteSwIntoBatch(ProtoTxScheduler &s,
                                const ProtoRuntime &rt,
                                uint8_t swIndex64,
                                bool state)
{
  const TxMultiRoute *r = findMultiRouteForSwIndex(s, swIndex64);
  if (!r) return false;

  if (tryRouteSwIntoSpecificBatch(s.pending, rt, swIndex64, state, *r))
    return true;

  if (tryRouteSwIntoSpecificBatch(s.nextBatch, rt, swIndex64, state, *r))
    return true;

  return false;
}

static bool batchMatchesAnaRoute(const TxPendingBatch &b, const TxMultiRoute &r)
{
  if (!b.active) return false;
  if (b.committed) return false;
  if (b.swCount == 0) return false;
  if (!b.routeLocked) return false;

  if (b.routeKind != r.kind) return false;

  const int8_t bank = swIdx(r.swBlock);
  if (bank < 0) return false;
  if (!batchContainsBank(b, (uint8_t)bank)) return false;

  if (r.kind == TXMK_MULTI_SW_ANA10 && b.ana8Present) return false;
  if (r.kind == TXMK_MULTI_SW_ANA8  && b.ana10Present) return false;

  if (!batchHasAttachedAnaRoute(b)) return true;

  return (b.routeAnaBlock == r.anaBlock) && (b.routeAnaId == r.anaId);
}

// ------------------------------------------------------------
// DECISION ENGINE HELPERS
// ------------------------------------------------------------

static uint8_t batchCountSwitches(const TxPendingBatch &b)
{
  return b.swCount;
}

static bool batchHasAna8(const TxPendingBatch &b)
{
  return b.ana8Present;
}

static bool batchHasAna10(const TxPendingBatch &b)
{
  return b.ana10Present;
}

static uint8_t batchFirstBank(const TxPendingBatch &b)
{
  if (b.swCount == 0) return 0xFF;
  return bankFromAbsoluteSw64(b.swIndex64[0]);
}

static uint8_t batchCountDistinctBanks(const TxPendingBatch &b)
{
  bool seen[4] = { false, false, false, false };
  uint8_t n = 0;

  for (uint8_t i = 0; i < b.swCount; i++)
  {
    const uint8_t bank = bankFromAbsoluteSw64(b.swIndex64[i]);
    if (bank > 3) continue;
    if (!seen[bank])
    {
      seen[bank] = true;
      n++;
    }
  }

  return n;
}

static bool batchAllSwitchesInSameBank(const TxPendingBatch &b)
{
  if (b.swCount <= 1) return true;

  const uint8_t b0 = bankFromAbsoluteSw64(b.swIndex64[0]);
  if (b0 > 3) return false;

  for (uint8_t i = 1; i < b.swCount; i++)
  {
    if (bankFromAbsoluteSw64(b.swIndex64[i]) != b0)
      return false;
  }

  return true;
}

static uint8_t costSwEventCount(uint8_t swCount)
{
  return (uint8_t)(3u * swCount);
}

static uint8_t costMultiNoAnaSextets(uint8_t swCount)
{
  switch (swCount)
  {
    case 1: return 3;
    case 2: return 4;
    case 3: return 5;
    case 4: return 6;
    default: return 0xFF;
  }
}

static uint8_t costMultiAna8Sextets(uint8_t swCount)
{
  switch (swCount)
  {
    case 1: return 4;
    case 2: return 6;
    case 3: return 7;
    case 4: return 8;
    default: return 0xFF;
  }
}

static uint8_t costMultiAna10Sextets(uint8_t swCount)
{
  switch (swCount)
  {
    case 1: return 5;
    case 2: return 6;
    case 3: return 7;
    case 4: return 8;
    default: return 0xFF;
  }
}

static uint8_t snapshotKindCost(TxMsgKind kind)
{
  switch (kind)
  {
    case TXMK_SW16_ID:           return 4;
    case TXMK_SW16_ANA10:        return 5;
    case TXMK_ANA10_ID:          return 3;
    case TXMK_ANA10X2_IDPAIR:    return 5;
    case TXMK_SW16_ID_ANA8:      return 5;
    case TXMK_ANA8_ID:           return 3;
    case TXMK_FLAG22_ID:         return 2;
    default:                     return 0xFF;
  }
}

static int8_t findSnapshotIndexForBankAndBatch(const ProtoTxScheduler &s,
                                               const TxPendingBatch &b,
                                               uint8_t bankWanted)
{
  if (bankWanted > 3) return -1;

  const ProtoBlockId swBlock = (ProtoBlockId)(PB_BANK0 + bankWanted);

  const bool wantAna10 = batchHasAna10(b);
  const bool wantAna8  = batchHasAna8(b);

  for (uint8_t i = 0; i < s.snapCount; i++)
  {
    const TxSnapshotDef &d = s.snaps[i];

    if (d.swBlock != swBlock) continue;

    if (wantAna10)
    {
      if (d.kind == TXMK_SW16_ANA10 && d.anaBlock == b.routeAnaBlock)
        return (int8_t)i;
      continue;
    }

    if (wantAna8)
    {
      if (d.kind == TXMK_SW16_ID_ANA8 && d.anaBlock == b.routeAnaBlock)
        return (int8_t)i;
      continue;
    }

    if (d.kind == TXMK_SW16_ID)
      return (int8_t)i;

    if (d.kind == TXMK_SW16_ANA10 || d.kind == TXMK_SW16_ID_ANA8)
      return (int8_t)i;
  }

  return -1;
}

static uint8_t costSnapshotSextetsForBatch(const ProtoTxScheduler &s,
                                           const TxPendingBatch &b,
                                           const ProtoRuntime &rt)
{
  (void)rt;

  if (!b.active || b.swCount == 0) return 0xFF;
  if (!batchAllSwitchesInSameBank(b)) return 0xFF;

  const uint8_t bank = batchFirstBank(b);
  const int8_t snapIdx = findSnapshotIndexForBankAndBatch(s, b, bank);
  if (snapIdx < 0) return 0xFF;

  return snapshotKindCost(s.snaps[snapIdx].kind);
}

static TxDecision chooseBestTxDecision(const ProtoTxScheduler &s,
                                       const TxPendingBatch &b,
                                       const ProtoRuntime &rt)
{
  (void)rt;

  TxDecision dec;
  dec.kind = TXDEC_NONE;
  dec.snapshotBank = 0xFF;

  const uint8_t swCount       = batchCountSwitches(b);
  const bool hasAna8          = batchHasAna8(b);
  const bool hasAna10         = batchHasAna10(b);
  const bool sameBank         = batchAllSwitchesInSameBank(b);
  const uint8_t distinctBanks = batchCountDistinctBanks(b);

  if (swCount == 0)
  {
#if PROTO_TX_DEBUG
    Serial.println(F("[TXDEC] empty batch -> NONE"));
#endif
    return dec;
  }

  if (!hasAna8 && !hasAna10 && swCount == 1)
  {
    dec.kind = TXDEC_SEND_SW_EVENT;
#if PROTO_TX_DEBUG
    Serial.println(F("[TXDEC] rule: 1 SW -> SW_EVENT"));
    dbgPrintBatch("[TXDEC] batch", b);
#endif
    return dec;
  }

  if (!hasAna8 && !hasAna10 && swCount == 2)
  {
    dec.kind = TXDEC_SEND_SW_EVENT;
#if PROTO_TX_DEBUG
    Serial.println(F("[TXDEC] rule: 2 SW -> SW_EVENT"));
    dbgPrintBatch("[TXDEC] batch", b);
#endif
    return dec;
  }

  if (hasAna10 && swCount == 1)
  {
    dec.kind = TXDEC_SEND_SW_EVENT;
#if PROTO_TX_DEBUG
    Serial.println(F("[TXDEC] rule: 1 SW + ANA10 -> SW_EVENT"));
    dbgPrintBatch("[TXDEC] batch", b);
#endif
    return dec;
  }

  const uint8_t costMono       = costSwEventCount(swCount);
  const uint8_t costMultiPlain = (!hasAna8 && !hasAna10) ? costMultiNoAnaSextets(swCount) : 0xFF;
  const uint8_t costMulti8     = hasAna8  ? costMultiAna8Sextets(swCount)  : 0xFF;
  const uint8_t costMulti10    = hasAna10 ? costMultiAna10Sextets(swCount) : 0xFF;
  const uint8_t costSnap       = costSnapshotSextetsForBatch(s, b, rt);

  uint8_t bestOther = costMono;
  TxDecisionKind bestKind = TXDEC_SEND_SW_EVENT;

  if (costMultiPlain < bestOther)
  {
    bestOther = costMultiPlain;
    bestKind  = TXDEC_SEND_MULTI_NO_ANA;
  }

  if (costMulti8 < bestOther)
  {
    bestOther = costMulti8;
    bestKind  = TXDEC_SEND_MULTI_ANA8;
  }

  if (costMulti10 < bestOther)
  {
    bestOther = costMulti10;
    bestKind  = TXDEC_SEND_MULTI_ANA10;
  }

  if (sameBank && costSnap != 0xFF && costSnap <= bestOther)
  {
    dec.kind = TXDEC_PREFER_SNAPSHOT;
    dec.snapshotBank = batchFirstBank(b);
#if PROTO_TX_DEBUG
    Serial.print(F("[TXDEC] swCount="));
    Serial.print(swCount);
    Serial.print(F(" sameBank="));
    Serial.print(sameBank ? 1 : 0);
    Serial.print(F(" banks="));
    Serial.print(distinctBanks);
    Serial.print(F(" ana8="));
    Serial.print(hasAna8 ? 1 : 0);
    Serial.print(F(" ana10="));
    Serial.print(hasAna10 ? 1 : 0);
    Serial.print(F(" mono="));
    Serial.print(costMono);
    Serial.print(F(" multi="));
    Serial.print(costMultiPlain);
    Serial.print(F(" multi8="));
    Serial.print(costMulti8);
    Serial.print(F(" multi10="));
    Serial.print(costMulti10);
    Serial.print(F(" snap="));
    Serial.print(costSnap);
    Serial.print(F(" => "));
    Serial.println(txDecisionToStr(dec.kind));
    dbgPrintBatch("[TXDEC] batch", b);
#endif
    return dec;
  }

  dec.kind = bestKind;

#if PROTO_TX_DEBUG
  Serial.print(F("[TXDEC] swCount="));
  Serial.print(swCount);
  Serial.print(F(" sameBank="));
  Serial.print(sameBank ? 1 : 0);
  Serial.print(F(" banks="));
  Serial.print(distinctBanks);
  Serial.print(F(" ana8="));
  Serial.print(hasAna8 ? 1 : 0);
  Serial.print(F(" ana10="));
  Serial.print(hasAna10 ? 1 : 0);
  Serial.print(F(" mono="));
  Serial.print(costMono);
  Serial.print(F(" multi="));
  Serial.print(costMultiPlain);
  Serial.print(F(" multi8="));
  Serial.print(costMulti8);
  Serial.print(F(" multi10="));
  Serial.print(costMulti10);
  Serial.print(F(" snap="));
  Serial.print(costSnap);
  Serial.print(F(" => "));
  Serial.println(txDecisionToStr(dec.kind));
  dbgPrintBatch("[TXDEC] batch", b);
#endif

  return dec;
}

// ============================================================
// RUNTIME
// ============================================================

void protoRuntimeInit(ProtoRuntime &rt)
{
  memset(&rt, 0, sizeof(rt));
}

bool protoSetSw16(ProtoRuntime &rt, ProtoBlockId b, uint16_t v)
{
  const int8_t i = swIdx(b);
  if (i < 0) return false;
  rt.sw16[i] = v;
  rt.sw16Valid[i] = true;
  return true;
}

bool protoGetSw16(const ProtoRuntime &rt, ProtoBlockId b, uint16_t &v)
{
  const int8_t i = swIdx(b);
  if (i < 0) return false;
  v = rt.sw16[i];
  return true;
}

bool protoIsSwValid(const ProtoRuntime &rt, ProtoBlockId b)
{
  const int8_t i = swIdx(b);
  return (i >= 0) ? rt.sw16Valid[i] : false;
}

bool protoSetAna10(ProtoRuntime &rt, ProtoBlockId b, uint16_t v)
{
  const int8_t i = anaIdx(b);
  if (i < 0) return false;
  rt.ana10[i] = v;
  rt.ana10Valid[i] = true;
  return true;
}

bool protoGetAna10(const ProtoRuntime &rt, ProtoBlockId b, uint16_t &v)
{
  const int8_t i = anaIdx(b);
  if (i < 0) return false;
  v = rt.ana10[i];
  return true;
}

bool protoIsAnaValid(const ProtoRuntime &rt, ProtoBlockId b)
{
  const int8_t i = anaIdx(b);
  return (i >= 0) ? rt.ana10Valid[i] : false;
}

bool protoSetAna8(ProtoRuntime &rt, ProtoBlockId b, uint8_t v)
{
  const int8_t i = anaIdx(b);
  if (i < 0) return false;
  rt.ana8[i] = v;
  rt.ana8Valid[i] = true;
  return true;
}

bool protoGetAna8(const ProtoRuntime &rt, ProtoBlockId b, uint8_t &v)
{
  const int8_t i = anaIdx(b);
  if (i < 0) return false;
  v = rt.ana8[i];
  return true;
}

bool protoIsAna8Valid(const ProtoRuntime &rt, ProtoBlockId b)
{
  const int8_t i = anaIdx(b);
  return (i >= 0) ? rt.ana8Valid[i] : false;
}

// ============================================================
// FLAG22 IN ProtoRuntime
// ============================================================

bool protoSetFlag22(ProtoRuntime &rt,
                    uint8_t id,
                    uint8_t flagA2,
                    uint8_t flagB2,
                    uint8_t mode2)
{
  if (id > 3) return false;
  if (flagA2 > 3) return false;
  if (flagB2 > 3) return false;
  if (mode2  > 3) return false;

  rt.flag22[id].flagA2 = flagA2;
  rt.flag22[id].flagB2 = flagB2;
  rt.flag22[id].mode2  = mode2;
  rt.flag22[id].valid  = true;
  return true;
}

bool protoGetFlag22(const ProtoRuntime &rt,
                    uint8_t id,
                    uint8_t &flagA2,
                    uint8_t &flagB2,
                    uint8_t &mode2)
{
  if (id > 3) return false;

  flagA2 = rt.flag22[id].flagA2;
  flagB2 = rt.flag22[id].flagB2;
  mode2  = rt.flag22[id].mode2;
  return true;
}

bool protoIsFlag22Valid(const ProtoRuntime &rt, uint8_t id)
{
  if (id > 3) return false;
  return rt.flag22[id].valid;
}

bool protoRxApplyFlag22(const MsgCodec::Msg &msg, ProtoRuntime &rt)
{
  if (!msg.valid) return false;
  if (msg.type != MsgCodec::MSG_FLAG22_EVENT_ID) return false;
  if (msg.id > 3) return false;
  if (msg.flagA2 > 3 || msg.flagB2 > 3 || msg.mode2 > 3) return false;

  return protoSetFlag22(rt, msg.id, msg.flagA2, msg.flagB2, msg.mode2);
}

// ============================================================
// TX
// ============================================================

void protoTxInit(ProtoTxScheduler &sch,
                 const TxSnapshotDef* snaps,
                 uint8_t snapCount,
                 const TxAnaEventRoute* anaRoutes,
                 uint8_t anaRouteCount,
                 const TxMultiRoute* multiRoutes,
                 uint8_t multiRouteCount,
                 TxSnapshotState* snapState,
                 TxEvent* queue,
                 uint8_t qSize,
                 uint8_t repeatCount,
                 uint8_t maxConsecutive,
                 uint8_t anaPendingMax,
                 uint16_t anaSmallDeltaUpdate)
{
  sch.snaps = snaps;
  sch.snapCount = snapCount;

  sch.anaRoutes = anaRoutes;
  sch.anaRouteCount = anaRouteCount;

  sch.multiRoutes = multiRoutes;
  sch.multiRouteCount = multiRouteCount;

  sch.snapState = snapState;

  sch.queue = queue;
  sch.qSize = qSize;
  sch.qHead = 0;
  sch.qTail = 0;

  sch.rr = 0;
  sch.consecutive = 0;
  sch.maxConsecutive = maxConsecutive;
  sch.repeatCount = repeatCount;

  sch.anaPendingMax = anaPendingMax;
  sch.anaSmallDeltaUpdate = anaSmallDeltaUpdate;

  sch.multiHoldMs = 10;

  if (sch.snapState)
  {
    for (uint8_t i = 0; i < snapCount; i++)
    {
      sch.snapState[i].lastMs     = 0;
      sch.snapState[i].lastSw     = 0;
      sch.snapState[i].lastAna10  = 0;
      sch.snapState[i].lastAna10B = 0;
      sch.snapState[i].lastAna8   = 0;
      sch.snapState[i].lastFlagA2 = 0;
      sch.snapState[i].lastFlagB2 = 0;
      sch.snapState[i].lastMode2  = 0;
      sch.snapState[i].init       = false;
    }
  }

  if (queue && qSize)
  {
    memset(queue, 0, sizeof(TxEvent) * qSize);
  }

  batchClear(sch.pending);
  batchClear(sch.nextBatch);

#if PROTO_TX_DEBUG
  Serial.println(F("[TXINIT] ProtoTxScheduler initialized"));
  Serial.print(F("[TXINIT] snaps="));
  Serial.print(snapCount);
  Serial.print(F(" anaRoutes="));
  Serial.print(anaRouteCount);
  Serial.print(F(" multiRoutes="));
  Serial.print(multiRouteCount);
  Serial.print(F(" qSize="));
  Serial.print(qSize);
  Serial.print(F(" repeatCount="));
  Serial.print(repeatCount);
  Serial.print(F(" maxConsecutive="));
  Serial.print(maxConsecutive);
  Serial.print(F(" anaPendingMax="));
  Serial.print(anaPendingMax);
  Serial.print(F(" anaSmallDeltaUpdate="));
  Serial.print(anaSmallDeltaUpdate);
  Serial.print(F(" multiHoldMs="));
  Serial.println(sch.multiHoldMs);
#endif
}

bool protoTxPushSwEvent(ProtoTxScheduler &s,
                        uint8_t swIndex,
                        bool state,
                        bool momentary)
{
  if (swIndex < 1 || swIndex > 64) return false;

  if (s.multiRoutes && s.multiRouteCount > 0)
  {
    ProtoRuntime dummyRt;
    protoRuntimeInit(dummyRt);
    if (tryRouteSwIntoBatch(s, dummyRt, swIndex, state))
    {
#if PROTO_TX_DEBUG
      Serial.print(F("[TXPUSH] SW"));
      Serial.print(swIndex);
      Serial.print(F(" state="));
      Serial.print(state ? 1 : 0);
      Serial.println(F(" -> batched"));
#endif
      return true;
    }
  }

  if (qFull(s)) return false;

  TxEvent &e = s.queue[s.qHead];
  memset(&e, 0, sizeof(e));

  e.type      = TXEV_SW;
  e.swIndex   = swIndex;
  e.swState   = state;
  e.momentary = momentary;
  e.repeat    = (s.repeatCount == 0) ? 1 : s.repeatCount;

  s.qHead = (uint8_t)((s.qHead + 1) % s.qSize);

#if PROTO_TX_DEBUG
  Serial.print(F("[TXPUSH] queue SW_EVENT sw="));
  Serial.print(swIndex);
  Serial.print(F(" state="));
  Serial.print(state ? 1 : 0);
  Serial.print(F(" momentary="));
  Serial.print(momentary ? 1 : 0);
  Serial.print(F(" repeat="));
  Serial.println(e.repeat);
#endif

  return true;
}

uint8_t protoTxPushAna10FromBlock(ProtoTxScheduler &s,
                                  const ProtoRuntime &rt,
                                  ProtoBlockId b)
{
  if (!protoIsAnaValid(rt, b)) return 0;

  uint16_t v = 0;
  if (!protoGetAna10(rt, b, v)) return 0;

  uint8_t n = 0;

  if (s.multiRoutes && s.multiRouteCount > 0)
  {
    const TxMultiRoute *mr = findMultiRouteForAnaBlock(s, b, TXMK_MULTI_SW_ANA10);
    if (mr)
    {
      if (batchAttachAna10IfPossible(s.pending, *mr, rt))
      {
#if PROTO_TX_DEBUG
        Serial.print(F("[TXPUSH] ANA10 block="));
        Serial.print((int)b);
        Serial.print(F(" value="));
        Serial.print(v);
        Serial.println(F(" -> attached to pending batch"));
        dbgPrintBatch("[TXPUSH] pending", s.pending);
#endif
        return 1;
      }

      if (batchAttachAna10IfPossible(s.nextBatch, *mr, rt))
      {
#if PROTO_TX_DEBUG
        Serial.print(F("[TXPUSH] ANA10 block="));
        Serial.print((int)b);
        Serial.print(F(" value="));
        Serial.print(v);
        Serial.println(F(" -> attached to nextBatch"));
        dbgPrintBatch("[TXPUSH] nextBatch", s.nextBatch);
#endif
        return 1;
      }
    }
  }

  for (uint8_t i = 0; i < s.anaRouteCount; i++)
  {
    if (s.anaRoutes[i].block != b) continue;

    const uint8_t id = s.anaRoutes[i].id;

    TxEvent *lastPending = nullptr;
    const uint8_t pendingCount = qCountPendingAna10EventsById(s, id, &lastPending);

    if (pendingCount > 0)
    {
      if (pendingCount >= s.anaPendingMax)
      {
        if (lastPending)
        {
          lastPending->ana10 = v;
          lastPending->repeat = (s.repeatCount == 0) ? 1 : s.repeatCount;
          n++;
#if PROTO_TX_DEBUG
          Serial.print(F("[TXPUSH] ANA10 block="));
          Serial.print((int)b);
          Serial.print(F(" value="));
          Serial.print(v);
          Serial.print(F(" -> coalesced max id="));
          Serial.println(id);
#endif
          continue;
        }
      }
      else
      {
        if (lastPending)
        {
          const uint16_t oldv = lastPending->ana10;
          const uint16_t delta = (oldv > v) ? (oldv - v) : (v - oldv);

          if (delta <= s.anaSmallDeltaUpdate)
          {
            lastPending->ana10 = v;
            lastPending->repeat = (s.repeatCount == 0) ? 1 : s.repeatCount;
            n++;
#if PROTO_TX_DEBUG
            Serial.print(F("[TXPUSH] ANA10 block="));
            Serial.print((int)b);
            Serial.print(F(" value="));
            Serial.print(v);
            Serial.print(F(" -> coalesced small delta id="));
            Serial.print(id);
            Serial.print(F(" delta="));
            Serial.println(delta);
#endif
            continue;
          }
        }
      }
    }

    if (qFull(s)) break;

    TxEvent &e = s.queue[s.qHead];
    memset(&e, 0, sizeof(e));
    e.type   = TXEV_ANA10;
    e.ana10  = v;
    e.id     = id;
    e.repeat = (s.repeatCount == 0) ? 1 : s.repeatCount;

    s.qHead = (uint8_t)((s.qHead + 1) % s.qSize);
    n++;

#if PROTO_TX_DEBUG
    Serial.print(F("[TXPUSH] queue ANA10 id="));
    Serial.print(id);
    Serial.print(F(" value="));
    Serial.print(v);
    Serial.print(F(" repeat="));
    Serial.println(e.repeat);
#endif
  }

  return n;
}
bool protoTxPushAna10Pair(ProtoTxScheduler &s,
                          uint8_t idA,
                          uint16_t anaA,
                          uint8_t idB,
                          uint16_t anaB)
{
  if (idA > 3) return false;
  if (idB > 3) return false;
  if (anaA > 1023) return false;
  if (anaB > 1023) return false;

  // ----------------------------------------------------------
  // Coalescing :
  // si une paire identique (mêmes IDs, même ordre) existe déjà
  // dans la queue, on met à jour la DERNIERE au lieu d'empiler.
  // ----------------------------------------------------------
  if (!qIsEmpty(s))
  {
    TxEvent* lastPair = nullptr;
    uint8_t i = s.qTail;

    while (i != s.qHead)
    {
      TxEvent &e = s.queue[i];

      if (e.type == TXEV_ANA10PAIR &&
          e.id   == idA &&
          e.id2  == idB)
      {
        lastPair = &e;
      }

      i = (uint8_t)((i + 1) % s.qSize);
    }

    if (lastPair)
    {
      lastPair->ana10   = anaA;
      lastPair->ana10_b = anaB;
      lastPair->repeat  = (s.repeatCount == 0) ? 1 : s.repeatCount;

#if PROTO_TX_DEBUG
      Serial.print(F("[TXPUSH] coalesced ANA10PAIR A:id="));
      Serial.print(idA);
      Serial.print(F(" v="));
      Serial.print(anaA);
      Serial.print(F(" | B:id="));
      Serial.print(idB);
      Serial.print(F(" v="));
      Serial.print(anaB);
      Serial.print(F(" repeat="));
      Serial.println(lastPair->repeat);
#endif

      return true;
    }
  }

  // ----------------------------------------------------------
  // Sinon, on queue normalement
  // ----------------------------------------------------------
  if (qFull(s)) return false;

  TxEvent &e = s.queue[s.qHead];
  memset(&e, 0, sizeof(e));

  e.type    = TXEV_ANA10PAIR;
  e.id      = idA;
  e.ana10   = anaA;
  e.id2     = idB;
  e.ana10_b = anaB;
  e.repeat  = (s.repeatCount == 0) ? 1 : s.repeatCount;

  s.qHead = (uint8_t)((s.qHead + 1) % s.qSize);

#if PROTO_TX_DEBUG
  Serial.print(F("[TXPUSH] queue ANA10PAIR A:id="));
  Serial.print(idA);
  Serial.print(F(" v="));
  Serial.print(anaA);
  Serial.print(F(" | B:id="));
  Serial.print(idB);
  Serial.print(F(" v="));
  Serial.print(anaB);
  Serial.print(F(" repeat="));
  Serial.println(e.repeat);
#endif

  return true;
}
uint8_t protoTxPushAna8FromBlock(ProtoTxScheduler &s,
                                 const ProtoRuntime &rt,
                                 ProtoBlockId b)
{
  if (!protoIsAna8Valid(rt, b)) return 0;

  uint8_t v = 0;
  if (!protoGetAna8(rt, b, v)) return 0;

  uint8_t n = 0;

  if (s.multiRoutes && s.multiRouteCount > 0)
  {
    const TxMultiRoute *mr = findMultiRouteForAnaBlock(s, b, TXMK_MULTI_SW_ANA8);
    if (mr)
    {
      if (batchAttachAna8IfPossible(s.pending, *mr, rt))
      {
#if PROTO_TX_DEBUG
        Serial.print(F("[TXPUSH] ANA8 block="));
        Serial.print((int)b);
        Serial.print(F(" value="));
        Serial.print(v);
        Serial.println(F(" -> attached to pending batch"));
        dbgPrintBatch("[TXPUSH] pending", s.pending);
#endif
        return 1;
      }

      if (batchAttachAna8IfPossible(s.nextBatch, *mr, rt))
      {
#if PROTO_TX_DEBUG
        Serial.print(F("[TXPUSH] ANA8 block="));
        Serial.print((int)b);
        Serial.print(F(" value="));
        Serial.print(v);
        Serial.println(F(" -> attached to nextBatch"));
        dbgPrintBatch("[TXPUSH] nextBatch", s.nextBatch);
#endif
        return 1;
      }
    }
  }

  for (uint8_t i = 0; i < s.anaRouteCount; i++)
  {
    if (s.anaRoutes[i].block != b) continue;

    const uint8_t id = s.anaRoutes[i].id;

    TxEvent *lastPending = nullptr;
    const uint8_t pendingCount = qCountPendingAna8EventsById(s, id, &lastPending);

    if (pendingCount > 0)
    {
      if (pendingCount >= s.anaPendingMax)
      {
        if (lastPending)
        {
          lastPending->ana8 = v;
          lastPending->repeat = (s.repeatCount == 0) ? 1 : s.repeatCount;
          n++;
#if PROTO_TX_DEBUG
          Serial.print(F("[TXPUSH] ANA8 block="));
          Serial.print((int)b);
          Serial.print(F(" value="));
          Serial.print(v);
          Serial.print(F(" -> coalesced max id="));
          Serial.println(id);
#endif
          continue;
        }
      }
      else
      {
        if (lastPending)
        {
          const uint8_t oldv = lastPending->ana8;
          const uint8_t delta = (oldv > v) ? (uint8_t)(oldv - v) : (uint8_t)(v - oldv);

          if (delta <= (uint8_t)((s.anaSmallDeltaUpdate > 255) ? 255 : s.anaSmallDeltaUpdate))
          {
            lastPending->ana8 = v;
            lastPending->repeat = (s.repeatCount == 0) ? 1 : s.repeatCount;
            n++;
#if PROTO_TX_DEBUG
            Serial.print(F("[TXPUSH] ANA8 block="));
            Serial.print((int)b);
            Serial.print(F(" value="));
            Serial.print(v);
            Serial.print(F(" -> coalesced small delta id="));
            Serial.print(id);
            Serial.print(F(" delta="));
            Serial.println(delta);
#endif
            continue;
          }
        }
      }
    }

    if (qFull(s)) break;

    TxEvent &e = s.queue[s.qHead];
    memset(&e, 0, sizeof(e));
    e.type   = TXEV_ANA8;
    e.ana8   = v;
    e.id     = id;
    e.repeat = (s.repeatCount == 0) ? 1 : s.repeatCount;

    s.qHead = (uint8_t)((s.qHead + 1) % s.qSize);
    n++;

#if PROTO_TX_DEBUG
    Serial.print(F("[TXPUSH] queue ANA8 id="));
    Serial.print(id);
    Serial.print(F(" value="));
    Serial.print(v);
    Serial.print(F(" repeat="));
    Serial.println(e.repeat);
#endif
  }

  return n;
}

bool protoTxPushFlag22Event(ProtoTxScheduler &s,
                            uint8_t id,
                            uint8_t flagA2,
                            uint8_t flagB2,
                            uint8_t mode2)
{
  if (id > 3) return false;
  if (flagA2 > 3) return false;
  if (flagB2 > 3) return false;
  if (mode2  > 3) return false;
  if (qFull(s)) return false;

  TxEvent &e = s.queue[s.qHead];
  memset(&e, 0, sizeof(e));

  e.type   = TXEV_FLAG22;
  e.id     = id;
  e.flagA2 = flagA2;
  e.flagB2 = flagB2;
  e.mode2  = mode2;
  e.repeat = (s.repeatCount == 0) ? 1 : s.repeatCount;

  s.qHead = (uint8_t)((s.qHead + 1) % s.qSize);

#if PROTO_TX_DEBUG
  Serial.print(F("[TXPUSH] queue FLAG22 id="));
  Serial.print(id);
  Serial.print(F(" A="));
  Serial.print(flagA2);
  Serial.print(F(" B="));
  Serial.print(flagB2);
  Serial.print(F(" M="));
  Serial.print(mode2);
  Serial.print(F(" repeat="));
  Serial.println(e.repeat);
#endif

  return true;
}

static bool snapNeeded(const ProtoTxScheduler &s,
                       const TxSnapshotDef &d,
                       TxSnapshotState &st,
                       const ProtoRuntime &rt,
                       uint32_t now)
{
  uint16_t sw = 0;
  uint16_t ana10 = 0;
  uint16_t ana10_b = 0;
  uint8_t  ana8 = 0;
  uint8_t  flagA2 = 0;
  uint8_t  flagB2 = 0;
  uint8_t  mode2 = 0;

  switch (d.kind)
  {
    case TXMK_SW16_ID:
      if (!protoIsSwValid(rt, d.swBlock)) return false;
      protoGetSw16(rt, d.swBlock, sw);

      if (!st.init || sw != st.lastSw) return true;
      return (uint32_t)(now - st.lastMs) >= d.periodMs;

    case TXMK_SW16_ANA10:
      if (!protoIsSwValid(rt, d.swBlock)) return false;
      if (!protoIsAnaValid(rt, d.anaBlock)) return false;

      protoGetSw16(rt, d.swBlock, sw);
      protoGetAna10(rt, d.anaBlock, ana10);

      if (!st.init || sw != st.lastSw || ana10 != st.lastAna10) return true;
      return (uint32_t)(now - st.lastMs) >= d.periodMs;

    case TXMK_ANA10_ID:
      if (!protoIsAnaValid(rt, d.anaBlock)) return false;
      if (ana10BlockHasMixedSnapshot(s, d.anaBlock)) return false;

      protoGetAna10(rt, d.anaBlock, ana10);

      if (!st.init || ana10 != st.lastAna10) return true;
      return (uint32_t)(now - st.lastMs) >= d.periodMs;

    case TXMK_ANA10X2_IDPAIR:
      if (!protoIsAnaValid(rt, d.anaBlock))  return false;
      if (!protoIsAnaValid(rt, d.anaBlock2)) return false;

      protoGetAna10(rt, d.anaBlock,  ana10);
      protoGetAna10(rt, d.anaBlock2, ana10_b);

      if (!st.init || ana10 != st.lastAna10 || ana10_b != st.lastAna10B) return true;
      return (uint32_t)(now - st.lastMs) >= d.periodMs;

    case TXMK_SW16_ID_ANA8:
      if (!protoIsSwValid(rt, d.swBlock)) return false;
      if (!protoIsAna8Valid(rt, d.anaBlock)) return false;

      protoGetSw16(rt, d.swBlock, sw);
      protoGetAna8(rt, d.anaBlock, ana8);

      if (!st.init || sw != st.lastSw || ana8 != st.lastAna8) return true;
      return (uint32_t)(now - st.lastMs) >= d.periodMs;

    case TXMK_ANA8_ID:
      if (!protoIsAna8Valid(rt, d.anaBlock)) return false;
      if (ana8BlockHasMixedSnapshot(s, d.anaBlock)) return false;

      protoGetAna8(rt, d.anaBlock, ana8);

      if (!st.init || ana8 != st.lastAna8) return true;
      return (uint32_t)(now - st.lastMs) >= d.periodMs;

    case TXMK_FLAG22_ID:
      if (!protoIsFlag22Valid(rt, d.id)) return false;
      if (!protoGetFlag22(rt, d.id, flagA2, flagB2, mode2)) return false;

      if (!st.init ||
          flagA2 != st.lastFlagA2 ||
          flagB2 != st.lastFlagB2 ||
          mode2  != st.lastMode2) return true;

      return (uint32_t)(now - st.lastMs) >= d.periodMs;

    case TXMK_MULTI_SW_ANA8:
    case TXMK_MULTI_SW_ANA10:
      return false;
  }

  return false;
}

static bool sendEvent(SbusSextetDirectTx &tx, ProtoTxScheduler &s)
{
  TxEvent *e = qPeek(s);
  if (!e) return false;

  uint8_t msg[MsgCodec::MSG_LEN_MAX];
  uint8_t len = 0;
  bool ok = false;

#if PROTO_TX_DEBUG
  Serial.print(F("[TXSEND] queue type="));
  Serial.print(txEventTypeToStr(e->type));
  if (e->type == TXEV_SW)
  {
    Serial.print(F(" sw="));
    Serial.print(e->swIndex);
    Serial.print(F(" state="));
    Serial.print(e->swState ? 1 : 0);
    Serial.print(F(" momentary="));
    Serial.print(e->momentary ? 1 : 0);
  }
  else if (e->type == TXEV_ANA10)
  {
    Serial.print(F(" id="));
    Serial.print(e->id);
    Serial.print(F(" ana10="));
    Serial.print(e->ana10);
  }
  else if (e->type == TXEV_ANA10PAIR)
  {
    Serial.print(F(" A:id="));
    Serial.print(e->id);
    Serial.print(F(" ana10="));
    Serial.print(e->ana10);
    Serial.print(F(" | B:id="));
    Serial.print(e->id2);
    Serial.print(F(" ana10_b="));
    Serial.print(e->ana10_b);
  }
  else if (e->type == TXEV_ANA8)
  {
    Serial.print(F(" id="));
    Serial.print(e->id);
    Serial.print(F(" ana8="));
    Serial.print(e->ana8);
  }
  else if (e->type == TXEV_FLAG22)
  {
    Serial.print(F(" id="));
    Serial.print(e->id);
    Serial.print(F(" A="));
    Serial.print(e->flagA2);
    Serial.print(F(" B="));
    Serial.print(e->flagB2);
    Serial.print(F(" M="));
    Serial.print(e->mode2);
  }
  Serial.print(F(" repeat="));
  Serial.println(e->repeat);
#endif

  if (e->type == TXEV_SW)
  {
    ok = MsgCodec::encodeSwEvent(e->swIndex, e->swState, e->momentary, msg, len);
  }
  else if (e->type == TXEV_ANA10)
  {
    ok = MsgCodec::encodeAna10Id(e->id, e->ana10, msg, len);
  }
  else if (e->type == TXEV_ANA10PAIR)
  {
    ok = MsgCodec::encodeAna10x2IdPair(e->id, e->ana10, e->id2, e->ana10_b, msg, len);
  }
  else if (e->type == TXEV_ANA8)
  {
    ok = MsgCodec::encodeAna8Id(e->id, e->ana8, msg, len);
  }
  else if (e->type == TXEV_FLAG22)
  {
    ok = MsgCodec::encodeFlag22EventId(e->id, e->flagA2, e->flagB2, e->mode2, msg, len);
  }

  if (ok) ok = tx.sendSextetMsg(msg, len);

  if (ok)
  {
    if (e->repeat > 1) e->repeat--;
    else qPop(s);
    return true;
  }

#if PROTO_TX_DEBUG
  Serial.println(F("[TXSEND] queue send failed"));
#endif

  return false;
}

static bool sendSpecificSnapshotByIndex(SbusSextetDirectTx &tx,
                                        ProtoTxScheduler &s,
                                        const ProtoRuntime &rt,
                                        uint8_t i)
{
  if (i >= s.snapCount) return false;

  const uint32_t now = millis();
  const TxSnapshotDef &d = s.snaps[i];
  TxSnapshotState &st = s.snapState[i];

  uint8_t msg[MsgCodec::MSG_LEN_MAX];
  uint8_t len = 0;
  bool ok = false;

  uint16_t sw = 0;
  uint16_t ana10 = 0;
  uint16_t ana10_b = 0;
  uint8_t  ana8 = 0;
  uint8_t  flagA2 = 0;
  uint8_t  flagB2 = 0;
  uint8_t  mode2 = 0;

#if PROTO_TX_DEBUG
  Serial.print(F("[TXSEND] snapshot idx="));
  Serial.print(i);
  Serial.print(F(" kind="));
  Serial.println(txKindToStr(d.kind));
#endif

  if (d.kind == TXMK_SW16_ID)
  {
    if (!protoIsSwValid(rt, d.swBlock)) return false;
    protoGetSw16(rt, d.swBlock, sw);
    ok = MsgCodec::encodeSw16Id(d.id, sw, msg, len);

    if (ok)
    {
      st.lastSw = sw;
    }
  }
  else if (d.kind == TXMK_SW16_ANA10)
  {
    if (!protoIsSwValid(rt, d.swBlock)) return false;
    if (!protoIsAnaValid(rt, d.anaBlock)) return false;

    protoGetSw16(rt, d.swBlock, sw);
    protoGetAna10(rt, d.anaBlock, ana10);
    ok = MsgCodec::encodeSw16Ana10(sw, ana10, msg, len);

    if (ok)
    {
      st.lastSw    = sw;
      st.lastAna10 = ana10;
    }
  }
  else if (d.kind == TXMK_ANA10_ID)
  {
    if (!protoIsAnaValid(rt, d.anaBlock)) return false;
    if (ana10BlockHasMixedSnapshot(s, d.anaBlock)) return false;

    protoGetAna10(rt, d.anaBlock, ana10);
    ok = MsgCodec::encodeAna10Id(d.id, ana10, msg, len);

    if (ok)
    {
      st.lastAna10 = ana10;
    }
  }
  else if (d.kind == TXMK_ANA10X2_IDPAIR)
  {
    if (!protoIsAnaValid(rt, d.anaBlock))  return false;
    if (!protoIsAnaValid(rt, d.anaBlock2)) return false;

    protoGetAna10(rt, d.anaBlock,  ana10);
    protoGetAna10(rt, d.anaBlock2, ana10_b);

    ok = MsgCodec::encodeAna10x2IdPair(d.id, ana10, d.id2, ana10_b, msg, len);

    if (ok)
    {
      st.lastAna10  = ana10;
      st.lastAna10B = ana10_b;
    }
  }
  else if (d.kind == TXMK_SW16_ID_ANA8)
  {
    if (!protoIsSwValid(rt, d.swBlock)) return false;
    if (!protoIsAna8Valid(rt, d.anaBlock)) return false;

    protoGetSw16(rt, d.swBlock, sw);
    protoGetAna8(rt, d.anaBlock, ana8);
    ok = MsgCodec::encodeSw16IdAna8(d.id, sw, ana8, msg, len);

    if (ok)
    {
      st.lastSw   = sw;
      st.lastAna8 = ana8;
    }
  }
  else if (d.kind == TXMK_ANA8_ID)
  {
    if (!protoIsAna8Valid(rt, d.anaBlock)) return false;
    if (ana8BlockHasMixedSnapshot(s, d.anaBlock)) return false;

    protoGetAna8(rt, d.anaBlock, ana8);
    ok = MsgCodec::encodeAna8Id(d.id, ana8, msg, len);

    if (ok)
    {
      st.lastAna8 = ana8;
    }
  }
  else if (d.kind == TXMK_FLAG22_ID)
  {
    if (!protoIsFlag22Valid(rt, d.id)) return false;
    if (!protoGetFlag22(rt, d.id, flagA2, flagB2, mode2)) return false;

    ok = MsgCodec::encodeFlag22EventId(d.id, flagA2, flagB2, mode2, msg, len);

    if (ok)
    {
      st.lastFlagA2 = flagA2;
      st.lastFlagB2 = flagB2;
      st.lastMode2  = mode2;
    }
  }
  else
  {
    return false;
  }

  if (ok) ok = tx.sendSextetMsg(msg, len);

  if (ok)
  {
    st.lastMs = now;
    st.init = true;
    s.rr = (uint8_t)((i + 1) % s.snapCount);
    return true;
  }

#if PROTO_TX_DEBUG
  Serial.println(F("[TXSEND] snapshot send failed"));
#endif

  return false;
}

static bool sendPreferredSnapshotForBatch(SbusSextetDirectTx &tx,
                                          ProtoTxScheduler &s,
                                          const ProtoRuntime &rt,
                                          const TxPendingBatch &b,
                                          uint8_t snapshotBank)
{
  const int8_t idx = findSnapshotIndexForBankAndBatch(s, b, snapshotBank);
  if (idx < 0) return false;

#if PROTO_TX_DEBUG
  Serial.print(F("[TXSEND] preferred snapshot bank="));
  Serial.print(snapshotBank);
  Serial.print(F(" idx="));
  Serial.println(idx);
#endif

  return sendSpecificSnapshotByIndex(tx, s, rt, (uint8_t)idx);
}

static bool sendSnapshot(SbusSextetDirectTx &tx,
                         ProtoTxScheduler &s,
                         const ProtoRuntime &rt)
{
  const uint32_t now = millis();

  for (uint8_t k = 0; k < s.snapCount; k++)
  {
    const uint8_t i = (uint8_t)((s.rr + k) % s.snapCount);
    const TxSnapshotDef &d = s.snaps[i];
    TxSnapshotState &st = s.snapState[i];

    if (!snapNeeded(s, d, st, rt, now)) continue;

#if PROTO_TX_DEBUG
    Serial.print(F("[TXSEND] rr snapshot candidate idx="));
    Serial.print(i);
    Serial.print(F(" kind="));
    Serial.println(txKindToStr(d.kind));
#endif

    if (sendSpecificSnapshotByIndex(tx, s, rt, i))
      return true;
  }

  return false;
}

static bool txSendPendingBatch(SbusSextetDirectTx &tx,
                               ProtoTxScheduler &s,
                               const ProtoRuntime &rt,
                               const TxDecision &dec)
{
  (void)rt;

  if (!txCanSendPendingBatch(s.pending)) return false;

  uint8_t msg[MsgCodec::MSG_LEN_MAX];
  uint8_t len = 0;
  bool ok = false;

#if PROTO_TX_DEBUG
  Serial.print(F("[TXSEND] decision="));
  Serial.print(txDecisionToStr(dec.kind));
  Serial.print(F(" swCount="));
  Serial.print(s.pending.swCount);

  if (s.pending.ana8Present)
  {
    Serial.print(F(" ana8Id="));
    Serial.print(s.pending.ana8Id);
    Serial.print(F(" ana8="));
    Serial.print(s.pending.ana8Value);
  }

  if (s.pending.ana10Present)
  {
    Serial.print(F(" ana10Id="));
    Serial.print(s.pending.ana10Id);
    Serial.print(F(" ana10="));
    Serial.print(s.pending.ana10Value);
  }

  Serial.print(F(" routeKind="));
  Serial.print(txKindToStr(s.pending.routeKind));

  Serial.println();
  dbgPrintBatch("[TXSEND] pending", s.pending);
#endif

  if (dec.kind == TXDEC_SEND_SW_EVENT)
  {
    uint8_t swIndex64 = 0;
    bool swState = false;

    if (!batchPopOneSwAsEvent(s.pending, swIndex64, swState))
      return false;

#if PROTO_TX_DEBUG
    Serial.print(F("[TXSEND] batch -> SW_EVENT sw="));
    Serial.print(swIndex64);
    Serial.print(F(" state="));
    Serial.println(swState ? 1 : 0);
#endif

    ok = MsgCodec::encodeSwEvent(swIndex64, swState, false, msg, len);
    if (ok) ok = tx.sendSextetMsg(msg, len);

    if (ok)
    {
      batchPromoteNextIfNeeded(s);
      return true;
    }

#if PROTO_TX_DEBUG
    Serial.println(F("[TXSEND] batch SW_EVENT send failed"));
#endif
    return false;
  }

  s.pending.committed    = true;
  s.pending.transmitting = true;

  if (dec.kind == TXDEC_SEND_MULTI_ANA10)
  {
    ok = MsgCodec::encodeMultiSwAna10(s.pending.swCount,
                                      s.pending.swIndex64,
                                      s.pending.swState,
                                      true,
                                      s.pending.ana10Id,
                                      s.pending.ana10Value,
                                      msg,
                                      len);
  }
  else if (dec.kind == TXDEC_SEND_MULTI_ANA8)
  {
    ok = MsgCodec::encodeMultiSwAna8(s.pending.swCount,
                                     s.pending.swIndex64,
                                     s.pending.swState,
                                     true,
                                     s.pending.ana8Id,
                                     s.pending.ana8Value,
                                     msg,
                                     len);
  }
  else if (dec.kind == TXDEC_SEND_MULTI_NO_ANA)
  {
    if (s.pending.routeKind == TXMK_MULTI_SW_ANA10)
    {
      ok = MsgCodec::encodeMultiSwAna10(s.pending.swCount,
                                        s.pending.swIndex64,
                                        s.pending.swState,
                                        false,
                                        0,
                                        0,
                                        msg,
                                        len);
    }
    else
    {
      ok = MsgCodec::encodeMultiSwAna8(s.pending.swCount,
                                       s.pending.swIndex64,
                                       s.pending.swState,
                                       false,
                                       0,
                                       0,
                                       msg,
                                       len);
    }
  }
  else
  {
    s.pending.transmitting = false;
    s.pending.committed    = false;
    return false;
  }

  if (ok) ok = tx.sendSextetMsg(msg, len);

  if (ok)
  {
    batchClear(s.pending);

    if (s.nextBatch.active)
    {
      batchCopy(s.pending, s.nextBatch);
      batchClear(s.nextBatch);
    }
    return true;
  }

  s.pending.transmitting = false;
  s.pending.committed    = false;

#if PROTO_TX_DEBUG
  Serial.println(F("[TXSEND] batch send failed"));
#endif

  return false;
}

void protoTxTick(SbusSextetDirectTx &tx,
                 ProtoTxScheduler &s,
                 const ProtoRuntime &rt)
{
  tx.tick();
  if (!tx.isReadyForTx()) return;

  const uint32_t now = millis();

  bool snapPending = false;
  for (uint8_t i = 0; i < s.snapCount; i++)
  {
    if (snapNeeded(s, s.snaps[i], s.snapState[i], rt, now))
    {
      snapPending = true;
      break;
    }
  }

  if (txCanSendPendingBatch(s.pending))
  {
    if (!batchHoldExpired(s, s.pending, now))
    {
#if PROTO_TX_DEBUG
      Serial.print(F("[TXBATCH] hold pending swCount="));
      Serial.print(s.pending.swCount);
      Serial.print(F(" firstAge="));
      Serial.print((s.pending.firstEventMs == 0) ? 0 : (now - s.pending.firstEventMs));
      Serial.print(F("ms lastAge="));
      Serial.print((s.pending.lastUpdateMs == 0) ? 0 : (now - s.pending.lastUpdateMs));
      Serial.print(F("ms / hold="));
      Serial.print(s.multiHoldMs);
      Serial.println(F("ms"));
#endif
      return;
    }

    const TxDecision dec = chooseBestTxDecision(s, s.pending, rt);

    if (dec.kind == TXDEC_PREFER_SNAPSHOT)
    {
      if (sendPreferredSnapshotForBatch(tx, s, rt, s.pending, dec.snapshotBank))
      {
        batchClear(s.pending);
        batchPromoteNextIfNeeded(s);
        s.consecutive = 0;
        return;
      }
    }

    if (snapPending && s.consecutive >= s.maxConsecutive)
    {
      if (sendSnapshot(tx, s, rt))
      {
        s.consecutive = 0;
        return;
      }
    }

    if (dec.kind != TXDEC_NONE && dec.kind != TXDEC_PREFER_SNAPSHOT)
    {
      if (txSendPendingBatch(tx, s, rt, dec))
      {
        s.consecutive++;
        return;
      }
    }
  }

  if (qPeek(s))
  {
    if (snapPending && s.consecutive >= s.maxConsecutive)
    {
      if (sendSnapshot(tx, s, rt))
      {
        s.consecutive = 0;
        return;
      }

      if (sendEvent(tx, s))
      {
        s.consecutive++;
      }
      return;
    }

    if (sendEvent(tx, s))
    {
      s.consecutive++;
      return;
    }

    if (snapPending && sendSnapshot(tx, s, rt))
    {
      s.consecutive = 0;
    }
    return;
  }

  if (sendSnapshot(tx, s, rt))
  {
    s.consecutive = 0;
  }
}

// ============================================================
// RX
// ============================================================

void protoRxInit(ProtoRxScheduler &sch,
                 const ProtoRxRoute* routes,
                 uint8_t routeCount,
                 bool enableSwEvent64Base01)
{
  sch.routes = routes;
  sch.routeCount = routeCount;
  sch.enableSwEvent64Base01 = enableSwEvent64Base01;
}

bool protoRxApplyRoute(const ProtoRxRoute &r,
                       const MsgCodec::Msg &msg,
                       ProtoRuntime &rt)
{
  switch (r.kind)
  {
    case RXRK_SW16_TO_SW_BLOCK:
      return protoSetSw16(rt, r.swBlock, msg.sw16);

    case RXRK_SW16_ANA10_TO_BLOCKS:
    {
      const bool ok1 = protoSetSw16(rt, r.swBlock, msg.sw16);
      const bool ok2 = protoSetAna10(rt, r.anaBlock, msg.ana10);
      return (ok1 && ok2);
    }

    case RXRK_ANA10_TO_ANA_BLOCK:
      return protoSetAna10(rt, r.anaBlock, msg.ana10);

    case RXRK_ANA10X2_TO_ANA_BLOCKS:
    {
      const bool ok1 = protoSetAna10(rt, r.anaBlock,  msg.ana10);
      const bool ok2 = protoSetAna10(rt, r.anaBlock2, msg.ana10_b);
      return (ok1 && ok2);
    }

    case RXRK_SW16_ANA8_TO_BLOCKS:
    {
      const bool ok1 = protoSetSw16(rt, r.swBlock, msg.sw16);
      const bool ok2 = protoSetAna8(rt, r.anaBlock, msg.ana8);
      return (ok1 && ok2);
    }

    case RXRK_ANA8_TO_ANA_BLOCK:
      return protoSetAna8(rt, r.anaBlock, msg.ana8);

    case RXRK_MULTI_SW_ANA8_TO_BLOCKS:
    {
      bool ok = true;

      for (uint8_t i = 0; i < msg.multiCount; i++)
      {
        ok &= rtApplyAbsoluteSw64(rt, msg.multiIndex[i], msg.multiState[i]);
      }

      if (msg.multiAnaPresent)
      {
        ok &= protoSetAna8(rt, r.anaBlock, msg.ana8);
      }

      return ok;
    }

    case RXRK_MULTI_SW_ANA10_TO_BLOCKS:
    {
      bool ok = true;

      for (uint8_t i = 0; i < msg.multiCount; i++)
      {
        ok &= rtApplyAbsoluteSw64(rt, msg.multiIndex[i], msg.multiState[i]);
      }

      if (msg.multiAnaPresent)
      {
        ok &= protoSetAna10(rt, r.anaBlock, msg.ana10);
      }

      return ok;
    }

    default:
      return false;
  }
}

static bool protoRxApplySwEvent64Base01(const MsgCodec::Msg &msg,
                                        ProtoRuntime &rt)
{
  if (msg.type != MsgCodec::MSG_SW_EVENT) return false;
  return rtApplyAbsoluteSw64(rt, msg.swIndex64, msg.swState);
}

static bool protoRxApplyMultiBase01(const MsgCodec::Msg &msg,
                                    ProtoRuntime &rt)
{
  if (!(msg.type == MsgCodec::MSG_MULTI_SW_ANA8 ||
        msg.type == MsgCodec::MSG_MULTI_SW_ANA10))
    return false;

  bool ok = true;

  for (uint8_t i = 0; i < msg.multiCount; i++)
  {
    ok &= rtApplyAbsoluteSw64(rt, msg.multiIndex[i], msg.multiState[i]);
  }

  if (msg.multiAnaPresent)
  {
    if (msg.type == MsgCodec::MSG_MULTI_SW_ANA8)
    {
      if (msg.id <= 3)
      {
        ok &= protoSetAna8(rt, (ProtoBlockId)(PB_ANA0 + msg.id), msg.ana8);
      }
      else
      {
        ok = false;
      }
    }
    else
    {
      if (msg.id <= 3)
      {
        ok &= protoSetAna10(rt, (ProtoBlockId)(PB_ANA0 + msg.id), msg.ana10);
      }
      else
      {
        ok = false;
      }
    }
  }

  return ok;
}

static bool protoRxMsgTypeUsesId(uint8_t msgType)
{
  switch (msgType)
  {
    case MsgCodec::MSG_SW16_ID:
    case MsgCodec::MSG_ANA10_ID:
    case MsgCodec::MSG_ANA10X2_IDPAIR:
    case MsgCodec::MSG_SW16_ID_ANA8:
    case MsgCodec::MSG_ANA8_ID:
    case MsgCodec::MSG_SW8_ID:
    case MsgCodec::MSG_FLAG22_EVENT_ID:
    case MsgCodec::MSG_MULTI_SW_ANA8:
    case MsgCodec::MSG_MULTI_SW_ANA10:
      return true;

    default:
      return false;
  }
}

bool protoRxDispatch(ProtoRxScheduler &sch,
                     const MsgCodec::Msg &msg,
                     ProtoRuntime &rt)
{
  if (!msg.valid) return false;

  if (msg.type == MsgCodec::MSG_FLAG22_EVENT_ID)
  {
    return protoRxApplyFlag22(msg, rt);
  }

  if (sch.enableSwEvent64Base01 && msg.type == MsgCodec::MSG_SW_EVENT)
  {
    return protoRxApplySwEvent64Base01(msg, rt);
  }

  if (sch.enableSwEvent64Base01 &&
      (msg.type == MsgCodec::MSG_MULTI_SW_ANA8 ||
       msg.type == MsgCodec::MSG_MULTI_SW_ANA10))
  {
    for (uint8_t i = 0; i < sch.routeCount; i++)
    {
      const ProtoRxRoute &r = sch.routes[i];

      if (r.msgType != msg.type) continue;

      if (protoRxMsgTypeUsesId(msg.type) && r.id >= 0)
      {
        if ((int8_t)msg.id != r.id) continue;
      }

      return protoRxApplyRoute(r, msg, rt);
    }

    return protoRxApplyMultiBase01(msg, rt);
  }

  for (uint8_t i = 0; i < sch.routeCount; i++)
  {
    const ProtoRxRoute &r = sch.routes[i];

    if (r.msgType != msg.type) continue;

    if (protoRxMsgTypeUsesId(msg.type) && r.id >= 0)
    {
      if ((int8_t)msg.id != r.id) continue;
    }

    return protoRxApplyRoute(r, msg, rt);
  }

  return protoRxDispatchDefault(msg, rt);
}

bool protoRxDispatchDefault(const MsgCodec::Msg &msg,
                            ProtoRuntime &rt)
{
  if (!msg.valid) return false;

  switch (msg.type)
  {
    case MsgCodec::MSG_SW16_ANA10:
    {
      const bool ok1 = protoSetSw16(rt, PB_BANK0, msg.sw16);
      const bool ok2 = protoSetAna10(rt, PB_ANA0, msg.ana10);
      return (ok1 && ok2);
    }

    case MsgCodec::MSG_SW16_ID:
      if (msg.id >= 1 && msg.id <= 3)
      {
        return protoSetSw16(rt, (ProtoBlockId)msg.id, msg.sw16);
      }
      return false;

    case MsgCodec::MSG_ANA10_ID:
      if (msg.id <= 3)
      {
        return protoSetAna10(rt, (ProtoBlockId)(PB_ANA0 + msg.id), msg.ana10);
      }
      return false;

    case MsgCodec::MSG_ANA10X2_IDPAIR:
    {
      if (msg.id > 3)  return false;
      if (msg.id2 > 3) return false;

      const bool ok1 = protoSetAna10(rt, (ProtoBlockId)(PB_ANA0 + msg.id),  msg.ana10);
      const bool ok2 = protoSetAna10(rt, (ProtoBlockId)(PB_ANA0 + msg.id2), msg.ana10_b);
      return (ok1 && ok2);
    }

    case MsgCodec::MSG_SW16_ID_ANA8:
      if (msg.id >= 1 && msg.id <= 3)
      {
        const bool ok1 = protoSetSw16(rt, (ProtoBlockId)msg.id, msg.sw16);
        const bool ok2 = protoSetAna8(rt, PB_ANA0, msg.ana8);
        return (ok1 && ok2);
      }
      return false;

    case MsgCodec::MSG_ANA8_ID:
      if (msg.id <= 3)
      {
        return protoSetAna8(rt, (ProtoBlockId)(PB_ANA0 + msg.id), msg.ana8);
      }
      return false;

    case MsgCodec::MSG_SW_EVENT:
      return protoRxApplySwEvent64Base01(msg, rt);

    case MsgCodec::MSG_MULTI_SW_ANA8:
    case MsgCodec::MSG_MULTI_SW_ANA10:
      return protoRxApplyMultiBase01(msg, rt);

    case MsgCodec::MSG_FLAG22_EVENT_ID:
      return protoRxApplyFlag22(msg, rt);

    default:
      return false;
  }
}