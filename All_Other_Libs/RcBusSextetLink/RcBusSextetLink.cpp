#include "RcBusSextetLink.h"
#include <string.h>

#define RX_SEXTET_IDLE_AVAILABLE   (1 << 0)
#define RX_SEXTET_CHAR_AVAILABLE   (1 << 1)

// ============================================================
// RX
// ============================================================

RcBusSextetRx::RcBusSextetRx()
{
  _Rcul = NULL;
  _RcBus = NULL;
  _MinUs = RCBUS_SEXTET_DEFAULT_MIN_US;
  _MaxUs = RCBUS_SEXTET_DEFAULT_MAX_US;
  _MaxDist = 0xFFFF;
  buildSymbols();

  _Sym.Filter = RCBUS_SEXTET_FILTER1;
  reassignRculSrc(NULL, RCUL_NO_CH, RCUL_DEFAULT_CLIENT_IDX);
}

RcBusSextetRx::RcBusSextetRx(Rcul *RculSrc,
                             uint8_t Filter,
                             uint8_t Ch,
                             uint8_t ClientIdx)
{
  _Rcul = NULL;
  _RcBus = NULL;
  _MinUs = RCBUS_SEXTET_DEFAULT_MIN_US;
  _MaxUs = RCBUS_SEXTET_DEFAULT_MAX_US;
  _MaxDist = 0xFFFF;
  buildSymbols();

  _Sym.Filter = Filter;
  reassignRculSrc(RculSrc, Ch, ClientIdx);
}

void RcBusSextetRx::begin(Rcul *RculSrc,
                          uint8_t Ch,
                          uint8_t ClientIdx,
                          uint8_t Filter)
{
  _Sym.Filter = Filter;
  reassignRculSrc(RculSrc, Ch, ClientIdx);
}

void RcBusSextetRx::reassignRculSrc(Rcul *RculSrc,
                                    uint8_t Ch,
                                    uint8_t ClientIdx)
{
  _Rcul = RculSrc;
  _RcBus = (RcBusRxClass *)RculSrc;
  _rcSrc.Ch = Ch;
  _rcSrc.ClientIdx = ClientIdx;

  _available         = 0;
  _Char              = 0;
  _MsgLen            = 0;
  _LastWidth_us      = RCBUS_SEXTET_DEFAULT_NEUTRAL_US;

  _symbolAvailable   = 0;
  _LastSymbol        = SYM_I;

  _Sym.Available     = 0;
  _Sym.PrevIdx       = SYM_NB;
  _Sym.PrevValid     = SYM_I;
  _Sym.Itself        = SYM_I;
  _Sym.SameCnt       = 0;

  memset(&_Stats, 0, sizeof(_Stats));

  _MsgStartMs        = 0;
  _LastMsgEndMs      = 0;
  _LastMsgPeriodMs   = 0;
  _LastMsgDurationMs = 0;
  _MinMsgPeriodMs    = 0xFFFFFFFFUL;
  _MaxMsgPeriodMs    = 0;
  _MinMsgDurationMs  = 0xFFFFFFFFUL;
  _MaxMsgDurationMs  = 0;
}

void RcBusSextetRx::setPulseRange(uint16_t MinUs, uint16_t MaxUs)
{
  if(MinUs < MaxUs)
  {
    _MinUs = MinUs;
    _MaxUs = MaxUs;
    buildSymbols();
  }
}

void RcBusSextetRx::buildSymbols(void)
{
  for(uint8_t i = 0; i < SYM_NB; i++)
  {
    _SymRef[i] = (uint16_t)(_MinUs + (((uint32_t)(_MaxUs - _MinUs) * i) + 32U) / 65U);
  }
}

void RcBusSextetRx::setFilter(uint8_t Filter)
{
  if(Filter > RCBUS_SEXTET_FILTER3) Filter = RCBUS_SEXTET_FILTER3;
  _Sym.Filter = Filter;
}

void RcBusSextetRx::setMaxDist(uint16_t MaxDist)
{
  _MaxDist = MaxDist;
}

uint16_t RcBusSextetRx::maxDist(void) const
{
  return _MaxDist;
}

uint8_t RcBusSextetRx::nearestSymbol(uint16_t Raw, uint16_t &BestDist) const
{
  uint8_t Best = 0;
  BestDist = 0xFFFF;

  for(uint8_t i = 0; i < SYM_NB; i++)
  {
    uint16_t d = (Raw > _SymRef[i]) ? (Raw - _SymRef[i]) : (_SymRef[i] - Raw);
    if(d < BestDist)
    {
      BestDist = d;
      Best = i;
    }
  }
  return Best;
}

uint8_t RcBusSextetRx::somethingAvailable(void)
{
  uint8_t Ret = 0;

  _Sym.Available = 0;

  if(_Rcul)
  {
    if(_Rcul->RculIsSynchro(_rcSrc.ClientIdx))
    {
      uint16_t BestDist;
      uint8_t  SymIdx;

      _LastWidth_us = _Rcul->RculGetWidth_us(_rcSrc.Ch);

      _Sym.Available = 1;
      _Stats.sampleCount++;

      SymIdx = nearestSymbol(_LastWidth_us, BestDist);
      _Stats.symbolCandidateCount++;

      if(BestDist > _MaxDist)
      {
        _Stats.symbolRejectedByDistCount++;

        if((_Sym.SameCnt > 0) && (_Sym.SameCnt < (_Sym.Filter + 1)))
        {
          _Stats.symbolRejectedByFilterCount++;
        }

        _Sym.PrevIdx = SYM_NB;
        _Sym.SameCnt = 0;
        return 0;
      }

      if(SymIdx != _Sym.PrevIdx)
      {
        if((_Sym.SameCnt > 0) && (_Sym.SameCnt < (_Sym.Filter + 1)))
        {
          _Stats.symbolRejectedByFilterCount++;
        }

        _Sym.PrevIdx = SymIdx;
        _Sym.SameCnt = 0;
      }

      _Sym.SameCnt++;

      if(_Sym.SameCnt == (_Sym.Filter + 1))
      {
        if(SymIdx == SYM_R)
        {
          _Sym.Itself = _Sym.PrevValid;
        }
        else
        {
          _Sym.Itself = SymIdx;
        }

        _Sym.PrevValid = _Sym.Itself;
        _Stats.symbolValidatedCount++;

        _LastSymbol = _Sym.Itself;
        _symbolAvailable = 1;

        if(_Sym.Itself == SYM_I)
        {
          _available = 0;
          _Stats.idleValidatedCount++;
          Ret = RX_SEXTET_IDLE_AVAILABLE;
        }
        else
        {
          _Char = _Sym.Itself;
          _available = 1;
          Ret = RX_SEXTET_CHAR_AVAILABLE;
        }
      }
    }
  }

  return Ret;
}

uint8_t RcBusSextetRx::available(void)
{
  somethingAvailable();
  return _available;
}

uint8_t RcBusSextetRx::read(void)
{
  _available = 0;
  return _Char;
}

uint8_t RcBusSextetRx::msgAvailable(uint8_t *RxBuf, uint8_t RxBufMaxLen)
{
  uint8_t Ret = 0;

  switch(somethingAvailable())
  {
    case RX_SEXTET_IDLE_AVAILABLE:
      if(_MsgLen)
      {
        uint32_t Now = millis();

        Ret = _MsgLen;
        _Stats.msgCompletedCount++;

        if(_MsgStartMs != 0)
        {
          _LastMsgDurationMs = (uint32_t)(Now - _MsgStartMs);

          if(_LastMsgDurationMs < _MinMsgDurationMs) _MinMsgDurationMs = _LastMsgDurationMs;
          if(_LastMsgDurationMs > _MaxMsgDurationMs) _MaxMsgDurationMs = _LastMsgDurationMs;
        }

        if(_LastMsgEndMs != 0)
        {
          _LastMsgPeriodMs = (uint32_t)(Now - _LastMsgEndMs);

          if(_LastMsgPeriodMs < _MinMsgPeriodMs) _MinMsgPeriodMs = _LastMsgPeriodMs;
          if(_LastMsgPeriodMs > _MaxMsgPeriodMs) _MaxMsgPeriodMs = _LastMsgPeriodMs;
        }

        _LastMsgEndMs = Now;
        _MsgStartMs = 0;
        _MsgLen = 0;
      }
      break;

    case RX_SEXTET_CHAR_AVAILABLE:
      if(_MsgLen == 0)
      {
        _MsgStartMs = millis();
      }

      if(_MsgLen < RxBufMaxLen)
      {
        RxBuf[_MsgLen++] = _Char;
      }
      else
      {
        _Stats.msgOverflowCount++;
        Ret = 0;
        _MsgLen = 0;
        _MsgStartMs = 0;
      }
      break;
  }

  return Ret;
}

uint8_t RcBusSextetRx::sextetAvailable(void)
{
  uint8_t Ret = _Sym.Available;
  _Sym.Available = 0;
  return Ret;
}

uint16_t RcBusSextetRx::lastWidth_us(void)
{
  _Sym.Available = 0;
  return _LastWidth_us;
}

uint16_t RcBusSextetRx::lastRaw(void)
{
  return lastWidth_us();
}

uint8_t RcBusSextetRx::lastSym(void) const
{
  return _Sym.Itself;
}

uint8_t RcBusSextetRx::lastCandidateSym(void) const
{
  return (_Sym.PrevIdx < SYM_NB) ? _Sym.PrevIdx : SYM_NB;
}

uint16_t RcBusSextetRx::lastDist(void) const
{
  if(_Sym.PrevIdx < SYM_NB)
  {
    uint16_t Ref = _SymRef[_Sym.PrevIdx];
    return (_LastWidth_us > Ref) ? (_LastWidth_us - Ref) : (Ref - _LastWidth_us);
  }
  return 0;
}

uint8_t RcBusSextetRx::symbolAvailable(void)
{
  somethingAvailable();
  return _symbolAvailable;
}

uint8_t RcBusSextetRx::readSymbol(void)
{
  _symbolAvailable = 0;
  return _LastSymbol;
}

void RcBusSextetRx::resetStats(void)
{
  memset(&_Stats, 0, sizeof(_Stats));

  _MsgStartMs        = 0;
  _LastMsgEndMs      = 0;
  _LastMsgPeriodMs   = 0;
  _LastMsgDurationMs = 0;
  _MinMsgPeriodMs    = 0xFFFFFFFFUL;
  _MaxMsgPeriodMs    = 0;
  _MinMsgDurationMs  = 0xFFFFFFFFUL;
  _MaxMsgDurationMs  = 0;
}

RcBusSextetRx::RxStats RcBusSextetRx::stats(void) const
{
  return _Stats;
}

uint8_t RcBusSextetRx::receptionQualityPct(void) const
{
  uint32_t Bad   = _Stats.symbolRejectedByDistCount + _Stats.symbolRejectedByFilterCount;
  uint32_t Total = _Stats.symbolValidatedCount + Bad;

  if(Total == 0) return 100;
  return (uint8_t)((100UL * _Stats.symbolValidatedCount) / Total);
}

uint32_t RcBusSextetRx::lastMsgPeriodMs(void) const
{
  return _LastMsgPeriodMs;
}

uint32_t RcBusSextetRx::lastMsgDurationMs(void) const
{
  return _LastMsgDurationMs;
}

uint32_t RcBusSextetRx::minMsgPeriodMs(void) const
{
  return (_MinMsgPeriodMs == 0xFFFFFFFFUL) ? 0 : _MinMsgPeriodMs;
}

uint32_t RcBusSextetRx::maxMsgPeriodMs(void) const
{
  return _MaxMsgPeriodMs;
}

uint32_t RcBusSextetRx::minMsgDurationMs(void) const
{
  return (_MinMsgDurationMs == 0xFFFFFFFFUL) ? 0 : _MinMsgDurationMs;
}

uint32_t RcBusSextetRx::maxMsgDurationMs(void) const
{
  return _MaxMsgDurationMs;
}