#ifndef PROTO_SCHEDULER_H
#define PROTO_SCHEDULER_H

#include <Arduino.h>
#include <MsgCodec.h>
#include <SbusSextetDirectTx.h>

// ============================================================
// BLOCS LOGIQUES
// ============================================================

enum ProtoBlockId : uint8_t
{
  PB_NONE  = 0xFF,

  PB_BANK0 = 0,
  PB_BANK1 = 1,
  PB_BANK2 = 2,
  PB_BANK3 = 3,

  PB_ANA0  = 10,
  PB_ANA1  = 11,
  PB_ANA2  = 12,
  PB_ANA3  = 13
};

// ============================================================
// RUNTIME COMMUN TX/RX
// ============================================================

struct ProtoFlag22Entry
{
  uint8_t flagA2;
  uint8_t flagB2;
  uint8_t mode2;
  bool    valid;
};

struct ProtoRuntime
{
  uint16_t sw16[4];
  bool     sw16Valid[4];

  uint16_t ana10[4];
  bool     ana10Valid[4];

  uint8_t  ana8[4];
  bool     ana8Valid[4];

  ProtoFlag22Entry flag22[4];
};

void protoRuntimeInit(ProtoRuntime &rt);

bool protoSetSw16(ProtoRuntime &rt, ProtoBlockId b, uint16_t v);
bool protoGetSw16(const ProtoRuntime &rt, ProtoBlockId b, uint16_t &v);
bool protoIsSwValid(const ProtoRuntime &rt, ProtoBlockId b);

bool protoSetAna10(ProtoRuntime &rt, ProtoBlockId b, uint16_t v);
bool protoGetAna10(const ProtoRuntime &rt, ProtoBlockId b, uint16_t &v);
bool protoIsAnaValid(const ProtoRuntime &rt, ProtoBlockId b);

bool protoSetAna8(ProtoRuntime &rt, ProtoBlockId b, uint8_t v);
bool protoGetAna8(const ProtoRuntime &rt, ProtoBlockId b, uint8_t &v);
bool protoIsAna8Valid(const ProtoRuntime &rt, ProtoBlockId b);

bool protoSetFlag22(ProtoRuntime &rt,
                    uint8_t id,
                    uint8_t flagA2,
                    uint8_t flagB2,
                    uint8_t mode2);

bool protoGetFlag22(const ProtoRuntime &rt,
                    uint8_t id,
                    uint8_t &flagA2,
                    uint8_t &flagB2,
                    uint8_t &mode2);

bool protoIsFlag22Valid(const ProtoRuntime &rt, uint8_t id);

bool protoRxApplyFlag22(const MsgCodec::Msg &msg, ProtoRuntime &rt);

// ============================================================
// TX CONFIG
// ============================================================

enum TxMsgKind : uint8_t
{
  TXMK_SW16_ID = 0,
  TXMK_SW16_ANA10,
  TXMK_ANA10_ID,
  TXMK_ANA10X2_IDPAIR,

  TXMK_SW16_ID_ANA8,
  TXMK_ANA8_ID,

  TXMK_MULTI_SW_ANA8,
  TXMK_MULTI_SW_ANA10,

  TXMK_FLAG22_ID
};

struct TxSnapshotDef
{
  TxMsgKind    kind;
  ProtoBlockId swBlock;
  ProtoBlockId anaBlock;
  ProtoBlockId anaBlock2;
  uint8_t      id;
  uint8_t      id2;
  uint32_t     periodMs;
};

struct TxAnaEventRoute
{
  ProtoBlockId block;
  uint8_t      id;
};

struct TxSnapshotState
{
  uint32_t lastMs;
  uint16_t lastSw;
  uint16_t lastAna10;
  uint16_t lastAna10B;
  uint8_t  lastAna8;

  uint8_t  lastFlagA2;
  uint8_t  lastFlagB2;
  uint8_t  lastMode2;

  bool     init;
};

// ============================================================
// TX EVENT / BATCH
// ============================================================

enum TxEventType : uint8_t
{
  TXEV_NONE = 0,
  TXEV_SW,
  TXEV_ANA10,
  TXEV_ANA10PAIR,
  TXEV_ANA8,
  TXEV_FLAG22
};

struct TxEvent
{
  uint8_t  type;

  uint8_t  swIndex;     // 1..64
  bool     swState;
  bool     momentary;   // utilisé seulement par SW_EVENT classique

  uint16_t ana10;
  uint16_t ana10_b;
  uint8_t  ana8;

  uint8_t  id;
  uint8_t  id2;

  uint8_t  flagA2;
  uint8_t  flagB2;
  uint8_t  mode2;

  uint8_t  repeat;
};

struct TxMultiRoute
{
  ProtoBlockId swBlock;    // BANK0..BANK3
  ProtoBlockId anaBlock;   // PB_NONE ou ANA0..ANA3
  uint8_t      anaId;      // 0..3 si ANA présent
  TxMsgKind    kind;       // TXMK_MULTI_SW_ANA8 ou TXMK_MULTI_SW_ANA10
};

struct TxPendingBatch
{
  bool         active;
  bool         committed;
  bool         transmitting;

  // Fenêtre de regroupement :
  // - firstEventMs  : timestamp du 1er événement du batch
  // - lastUpdateMs  : timestamp de la DERNIÈRE mise à jour du batch
  //
  // La décision d'envoi doit être basée sur lastUpdateMs
  // (fenêtre de silence / debounce), pas sur firstEventMs.
  uint32_t     firstEventMs;
  uint32_t     lastUpdateMs;

  // verrou logique de la route multi qui a créé ce batch
  bool         routeLocked;
  TxMsgKind    routeKind;
  ProtoBlockId routeAnaBlock;
  uint8_t      routeAnaId;

  uint8_t      swCount;
  uint8_t      swIndex64[MsgCodec::MULTI_SW_MAX];
  bool         swState[MsgCodec::MULTI_SW_MAX];

  bool         ana8Present;
  uint8_t      ana8Id;
  uint8_t      ana8Value;

  bool         ana10Present;
  uint8_t      ana10Id;
  uint16_t     ana10Value;
};

// ============================================================
// TX DECISION ENGINE
// ============================================================

enum TxDecisionKind : uint8_t
{
  TXDEC_NONE = 0,
  TXDEC_SEND_SW_EVENT,
  TXDEC_SEND_MULTI_NO_ANA,
  TXDEC_SEND_MULTI_ANA8,
  TXDEC_SEND_MULTI_ANA10,
  TXDEC_PREFER_SNAPSHOT
};

struct TxDecision
{
  TxDecisionKind kind;
  uint8_t        snapshotBank;   // 0..3 ou 0xFF
};

struct ProtoTxScheduler
{
  const TxSnapshotDef*    snaps;
  uint8_t                 snapCount;

  const TxAnaEventRoute*  anaRoutes;
  uint8_t                 anaRouteCount;

  const TxMultiRoute*     multiRoutes;
  uint8_t                 multiRouteCount;

  TxSnapshotState*        snapState;

  TxEvent*                queue;
  uint8_t                 qSize;
  uint8_t                 qHead;
  uint8_t                 qTail;

  uint8_t                 rr;
  uint8_t                 consecutive;
  uint8_t                 maxConsecutive;
  uint8_t                 repeatCount;

  // ==========================================================
  // ANA coalescing limité
  // ==========================================================
  uint8_t                 anaPendingMax;
  uint16_t                anaSmallDeltaUpdate;

  // ==========================================================
  // MULTI batching
  // ==========================================================
  uint16_t                multiHoldMs;   // fenêtre de silence, ex: 10 ms

  TxPendingBatch          pending;
  TxPendingBatch          nextBatch;
};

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
                 uint8_t anaPendingMax = 3,
                 uint16_t anaSmallDeltaUpdate = 24);

bool protoTxPushSwEvent(ProtoTxScheduler &sch,
                        uint8_t swIndex,
                        bool state,
                        bool momentary);

uint8_t protoTxPushAna10FromBlock(ProtoTxScheduler &sch,
                                  const ProtoRuntime &rt,
                                  ProtoBlockId b);

bool protoTxPushAna10Pair(ProtoTxScheduler &sch,
                          uint8_t idA,
                          uint16_t anaA,
                          uint8_t idB,
                          uint16_t anaB);

uint8_t protoTxPushAna8FromBlock(ProtoTxScheduler &sch,
                                 const ProtoRuntime &rt,
                                 ProtoBlockId b);

bool protoTxPushFlag22Event(ProtoTxScheduler &sch,
                            uint8_t id,
                            uint8_t flagA2,
                            uint8_t flagB2,
                            uint8_t mode2);

void protoTxTick(SbusSextetDirectTx &tx,
                 ProtoTxScheduler &sch,
                 const ProtoRuntime &rt);

// ============================================================
// RX SCHEDULER / DISPATCHER
// ============================================================

enum ProtoRxRouteKind : uint8_t
{
  RXRK_SW16_TO_SW_BLOCK = 0,
  RXRK_SW16_ANA10_TO_BLOCKS,
  RXRK_ANA10_TO_ANA_BLOCK,
  RXRK_ANA10X2_TO_ANA_BLOCKS,

  RXRK_SW16_ANA8_TO_BLOCKS,
  RXRK_ANA8_TO_ANA_BLOCK,

  RXRK_MULTI_SW_ANA8_TO_BLOCKS,
  RXRK_MULTI_SW_ANA10_TO_BLOCKS
};

struct ProtoRxRoute
{
  uint8_t           msgType;   // MsgCodec::MSG_...
  int8_t            id;        // -1 = ignore id / no-id
  ProtoRxRouteKind  kind;
  ProtoBlockId      swBlock;
  ProtoBlockId      anaBlock;
  ProtoBlockId      anaBlock2;
};

struct ProtoRxScheduler
{
  const ProtoRxRoute* routes;
  uint8_t             routeCount;

  bool                enableSwEvent64Base01;
};

void protoRxInit(ProtoRxScheduler &sch,
                 const ProtoRxRoute* routes,
                 uint8_t routeCount,
                 bool enableSwEvent64Base01);

bool protoRxApplyRoute(const ProtoRxRoute &r,
                       const MsgCodec::Msg &msg,
                       ProtoRuntime &rt);

bool protoRxDispatch(ProtoRxScheduler &sch,
                     const MsgCodec::Msg &msg,
                     ProtoRuntime &rt);

bool protoRxDispatchDefault(const MsgCodec::Msg &msg,
                            ProtoRuntime &rt);

#endif