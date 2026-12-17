#include <SbusSextetDirectTx.h>

SbusSextetDirectTx::SbusSextetDirectTx()
{
  _ser          = nullptr;
  _periodMs     = 14;
  _lastFrameMs  = 0;
  _chIndex      = 0;
  _repeatNb     = 2;
  _minUs        = DEFAULT_MINUS;
  _maxUs        = DEFAULT_MAXUS;
  _neutralUs    = DEFAULT_NEUT;
  _fifoSize     = 32;
  _head         = 0;
  _tail         = 0;
  _txInProgress = false;
  _sentCnt      = 0;
  _curSym       = SYM_I;
  _prevLogical  = SYM_NB;

  for(uint8_t i = 0; i < 16; i++) _channels[i] = DEFAULT_NEUT;
  for(uint8_t i = 0; i < 25; i++) _frame[i] = 0;

  buildSymbols();
}

bool SbusSextetDirectTx::begin(HardwareSerial& serial,
                               int8_t rxPin,
                               int8_t txPin,
                               bool invert,
                               uint8_t chIndex,
                               uint8_t periodMs,
                               uint8_t repeatNb,
                               uint8_t fifoSize)
{
  _ser = &serial;
  // passage en 1-based (1..16)
  if(chIndex < 1) chIndex = 1;
  if(chIndex > 16) chIndex = 16;
  _chIndex = chIndex;
  _periodMs = periodMs;
  _repeatNb = repeatNb;

  if(fifoSize < 4) fifoSize = 4;
  if(fifoSize > MAX_FIFO) fifoSize = MAX_FIFO;
  _fifoSize = fifoSize;

  flush();
  setOtherChannelsNeutral(_neutralUs);
  setChannelWidthUs(_chIndex, _neutralUs);

  if(_outputBegin)_outputBegin(serial,rxPin,txPin,invert);
  else {
#if defined(ARDUINO_ARCH_ESP32)
    _ser->begin(100000, SERIAL_8E2, rxPin, txPin, invert);
#else
    (void)rxPin;(void)txPin;(void)invert;_ser->begin(100000);
#endif
  }

  _lastFrameMs = millis();
  return true;
}

void SbusSextetDirectTx::setPulseRange(uint16_t minUs, uint16_t maxUs)
{
  if(minUs < maxUs)
  {
    _minUs = minUs;
    _maxUs = maxUs;
    buildSymbols();
  }
}

void SbusSextetDirectTx::setRepeatNb(uint8_t repeatNb)
{
  _repeatNb = repeatNb;
}

void SbusSextetDirectTx::setChannel(uint8_t chIndex)
{
  if(chIndex < 1) chIndex = 1;
  if(chIndex > 16) chIndex = 16;
  _chIndex = chIndex;
}

void SbusSextetDirectTx::setNeutralUs(uint16_t us)
{
  _neutralUs = constrain(us, 880, 2160);
}

void SbusSextetDirectTx::setOtherChannelsNeutral(uint16_t us)
{
  us = constrain(us, 880, 2160);
  for(uint8_t i = 0; i < 16; i++) _channels[i] = us;
}

void SbusSextetDirectTx::flush()
{
  _head = _tail = 0;
  _txInProgress = false;
  _sentCnt = 0;
  _curSym = SYM_I;
  _prevLogical = SYM_NB;
}

bool SbusSextetDirectTx::isReadyForTx() const
{
  return (_head == _tail) && !_txInProgress;
}

void SbusSextetDirectTx::buildSymbols()
{
  for(uint8_t i = 0; i < SYM_NB; i++)
  {
    _symRef[i] = (uint16_t)(_minUs + (((uint32_t)(_maxUs - _minUs) * i) + 32U) / 65U);
  }
}

uint16_t SbusSextetDirectTx::symbolToWidthUs(uint8_t sym) const
{
  if(sym >= SYM_NB) sym = SYM_I;
  return _symRef[sym];
}

uint8_t SbusSextetDirectTx::fifoFreeCount() const
{
  if(_tail >= _head) return (_fifoSize - 1) - (_tail - _head);
  return (_head - _tail - 1);
}

bool SbusSextetDirectTx::fifoPush(uint8_t sym)
{
  if(sym >= SYM_NB) return false;
  if(sym == SYM_R) return false;

  uint8_t next = (_tail + 1) % _fifoSize;
  if(next == _head) return false;

  _fifo[_tail] = sym;
  _tail = next;
  return true;
}

bool SbusSextetDirectTx::fifoPop(uint8_t& sym)
{
  if(_head == _tail) return false;
  sym = _fifo[_head];
  _head = (_head + 1) % _fifoSize;
  return true;
}

bool SbusSextetDirectTx::sendSextetMsg(const uint8_t* msg, uint8_t len)
{
  if(!msg || !len) return false;

  // +1 pour ajouter un SYM_I de fin de message
  if(fifoFreeCount() < (uint8_t)(len + 1)) return false;

  for(uint8_t i = 0; i < len; i++)
  {
    if(!fifoPush(msg[i])) return false;
  }

  // Délimiteur de fin de message
  if(!fifoPush(SYM_I)) return false;

  return true;
}

void SbusSextetDirectTx::setChannelWidthUs(uint8_t ch1to16, uint16_t us)
{
  if(ch1to16 < 1 || ch1to16 > 16) return;
  _channels[ch1to16 - 1] = constrain(us, 880, 2160);
}

void SbusSextetDirectTx::buildFrame()
{
  uint16_t raw[16];

  for(uint8_t i = 0; i < 16; i++)
  {
    raw[i] = map(_channels[i], 880, 2160, 0, 2047);
    raw[i] = constrain(raw[i], 0, 2047);
  }

  _frame[0] = 0x0F;
  for(uint8_t i = 1; i < 24; i++) _frame[i] = 0;
  _frame[24] = 0x00;

  uint32_t bitIndex = 0;
  for(uint8_t ch = 0; ch < 16; ch++)
  {
    for(uint8_t b = 0; b < 11; b++)
    {
      if(raw[ch] & (1U << b))
      {
        uint32_t absBit = bitIndex + b;
        uint8_t byteIdx = 1 + (absBit / 8);
        uint8_t bitPos  = absBit % 8;
        _frame[byteIdx] |= (1U << bitPos);
      }
    }
    bitIndex += 11;
  }
}

void SbusSextetDirectTx::sendFrame()
{
  if(!_ser) return;
  if(_frameHook) _frameHook(*this);
  if(_outputFrame){_outputFrame(_channels,16);return;}
  buildFrame();
  _ser->write(_frame, 25);
}

void SbusSextetDirectTx::tick()
{
  if(!_ser) return;

  uint32_t now = millis();
  if(_outputReady){if(!_outputReady())return;}
  else if((uint32_t)(now - _lastFrameMs) < _periodMs) return;
  _lastFrameMs = now;

  if(!_txInProgress)
  {
    uint8_t logical;
    if(fifoPop(logical))
    {
      if((logical != SYM_I) && (logical == _prevLogical))
      {
        // Alterne entre SYM_R et le symbole réel
        // pour éviter ... R R R ...
        if(_curSym == SYM_R)
          _curSym = logical;   // ex: 0 R 0
        else
          _curSym = SYM_R;     // ex: 0 -> R
      }
      else
      {
        _curSym = logical;
      }

      _prevLogical = logical;
      _txInProgress = true;
      _sentCnt = 0;
    }
    else
    {
      _curSym = SYM_I;
      _txInProgress = true;
      _sentCnt = 0;
      _prevLogical = SYM_I;
    }
  }

  setChannelWidthUs(_chIndex, symbolToWidthUs(_curSym));
  sendFrame();

  _sentCnt++;
  if(_sentCnt >= (_repeatNb + 1))
  {
    _sentCnt = 0;
    _txInProgress = false;
  }
}
