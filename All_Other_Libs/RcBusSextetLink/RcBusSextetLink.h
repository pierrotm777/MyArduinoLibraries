#ifndef RCBUS_SEXTET_LINK_H
#define RCBUS_SEXTET_LINK_H

#include <Arduino.h>
#include <Rcul.h>
#include <RcBusRx.h>

#define RCBUS_SEXTET_DEFAULT_MIN_US      1000
#define RCBUS_SEXTET_DEFAULT_MAX_US      2000
#define RCBUS_SEXTET_DEFAULT_NEUTRAL_US  1500

#define RCBUS_SEXTET_FILTER0             0
#define RCBUS_SEXTET_FILTER1             1
#define RCBUS_SEXTET_FILTER2             2
#define RCBUS_SEXTET_FILTER3             3

class RcBusSextetRx
{
public:
  enum : uint8_t {
    SYM_0  = 0,  SYM_1  = 1,  SYM_2  = 2,  SYM_3  = 3,
    SYM_4  = 4,  SYM_5  = 5,  SYM_6  = 6,  SYM_7  = 7,
    SYM_8  = 8,  SYM_9  = 9,  SYM_10 = 10, SYM_11 = 11,
    SYM_12 = 12, SYM_13 = 13, SYM_14 = 14, SYM_15 = 15,
    SYM_16 = 16, SYM_17 = 17, SYM_18 = 18, SYM_19 = 19,
    SYM_20 = 20, SYM_21 = 21, SYM_22 = 22, SYM_23 = 23,
    SYM_24 = 24, SYM_25 = 25, SYM_26 = 26, SYM_27 = 27,
    SYM_28 = 28, SYM_29 = 29, SYM_30 = 30, SYM_31 = 31,
    SYM_32 = 32, SYM_33 = 33, SYM_34 = 34, SYM_35 = 35,
    SYM_36 = 36, SYM_37 = 37, SYM_38 = 38, SYM_39 = 39,
    SYM_40 = 40, SYM_41 = 41, SYM_42 = 42, SYM_43 = 43,
    SYM_44 = 44, SYM_45 = 45, SYM_46 = 46, SYM_47 = 47,
    SYM_48 = 48, SYM_49 = 49, SYM_50 = 50, SYM_51 = 51,
    SYM_52 = 52, SYM_53 = 53, SYM_54 = 54, SYM_55 = 55,
    SYM_56 = 56, SYM_57 = 57, SYM_58 = 58, SYM_59 = 59,
    SYM_60 = 60, SYM_61 = 61, SYM_62 = 62, SYM_63 = 63,
    SYM_R  = 64,
    SYM_I  = 65,
    SYM_NB = 66
  };

  struct RxStats {
    uint32_t sampleCount;
    uint32_t symbolCandidateCount;
    uint32_t symbolValidatedCount;
    uint32_t symbolRejectedByDistCount;
    uint32_t symbolRejectedByFilterCount;
    uint32_t idleValidatedCount;
    uint32_t msgCompletedCount;
    uint32_t msgOverflowCount;
  };

  RcBusSextetRx();
  RcBusSextetRx(Rcul *RculSrc,
                uint8_t Filter,
                uint8_t Ch = RCUL_NO_CH,
                uint8_t ClientIdx = RCUL_DEFAULT_CLIENT_IDX);

  void     begin(Rcul *RculSrc,
                 uint8_t Ch,
                 uint8_t ClientIdx,
                 uint8_t Filter);

  void     reassignRculSrc(Rcul *RculSrc,
                           uint8_t Ch = RCUL_NO_CH,
                           uint8_t ClientIdx = RCUL_DEFAULT_CLIENT_IDX);

  void     setPulseRange(uint16_t MinUs, uint16_t MaxUs);
  void     setFilter(uint8_t Filter);
  void     setMaxDist(uint16_t MaxDist);
  uint16_t maxDist(void) const;

  uint8_t  available(void);
  uint8_t  read(void);
  uint8_t  msgAvailable(uint8_t *RxBuf, uint8_t RxBufMaxLen);

  uint8_t  sextetAvailable(void);
  uint16_t lastWidth_us(void);
  uint16_t lastRaw(void);
  uint8_t  lastSym(void) const;
  uint8_t  lastCandidateSym(void) const;
  uint16_t lastDist(void) const;

  uint8_t  symbolAvailable(void);
  uint8_t  readSymbol(void);

  void     resetStats(void);
  RxStats  stats(void) const;
  uint8_t  receptionQualityPct(void) const;

  uint32_t lastMsgPeriodMs(void) const;
  uint32_t lastMsgDurationMs(void) const;
  uint32_t minMsgPeriodMs(void) const;
  uint32_t maxMsgPeriodMs(void) const;
  uint32_t minMsgDurationMs(void) const;
  uint32_t maxMsgDurationMs(void) const;

private:
  struct {
    uint8_t Filter;
    uint8_t Available;
    uint8_t PrevIdx;
    uint8_t PrevValid;
    uint8_t Itself;
    uint8_t SameCnt;
  } _Sym;

  struct {
    uint8_t Ch;
    uint8_t ClientIdx;
  } _rcSrc;

  Rcul         *_Rcul;
  RcBusRxClass *_RcBus;

  uint16_t _MinUs;
  uint16_t _MaxUs;
  uint16_t _MaxDist;
  uint16_t _SymRef[SYM_NB];

  uint8_t  _available;
  uint8_t  _Char;
  uint8_t  _MsgLen;
  uint16_t _LastWidth_us;

  uint8_t  _symbolAvailable;
  uint8_t  _LastSymbol;

  RxStats  _Stats;

  uint32_t _MsgStartMs;
  uint32_t _LastMsgEndMs;
  uint32_t _LastMsgPeriodMs;
  uint32_t _LastMsgDurationMs;
  uint32_t _MinMsgPeriodMs;
  uint32_t _MaxMsgPeriodMs;
  uint32_t _MinMsgDurationMs;
  uint32_t _MaxMsgDurationMs;

  void     buildSymbols(void);
  uint8_t  nearestSymbol(uint16_t Raw, uint16_t &BestDist) const;
  uint8_t  somethingAvailable(void);
};

// Alias de compatibilité si ancien code utilise encore SbusSextetRx
typedef RcBusSextetRx SbusSextetRx;

#endif