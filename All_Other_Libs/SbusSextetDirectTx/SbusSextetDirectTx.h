#ifndef SBUS_SEXTET_DIRECT_TX_H
#define SBUS_SEXTET_DIRECT_TX_H

#include <Arduino.h>

class SbusSextetDirectTx
{
public:
  enum : uint8_t {
    SYM_0  = 0,
    SYM_1  = 1,
    SYM_2  = 2,
    SYM_3  = 3,
    SYM_4  = 4,
    SYM_5  = 5,
    SYM_6  = 6,
    SYM_7  = 7,
    SYM_8  = 8,
    SYM_9  = 9,
    SYM_10 = 10,
    SYM_11 = 11,
    SYM_12 = 12,
    SYM_13 = 13,
    SYM_14 = 14,
    SYM_15 = 15,
    SYM_16 = 16,
    SYM_17 = 17,
    SYM_18 = 18,
    SYM_19 = 19,
    SYM_20 = 20,
    SYM_21 = 21,
    SYM_22 = 22,
    SYM_23 = 23,
    SYM_24 = 24,
    SYM_25 = 25,
    SYM_26 = 26,
    SYM_27 = 27,
    SYM_28 = 28,
    SYM_29 = 29,
    SYM_30 = 30,
    SYM_31 = 31,
    SYM_32 = 32,
    SYM_33 = 33,
    SYM_34 = 34,
    SYM_35 = 35,
    SYM_36 = 36,
    SYM_37 = 37,
    SYM_38 = 38,
    SYM_39 = 39,
    SYM_40 = 40,
    SYM_41 = 41,
    SYM_42 = 42,
    SYM_43 = 43,
    SYM_44 = 44,
    SYM_45 = 45,
    SYM_46 = 46,
    SYM_47 = 47,
    SYM_48 = 48,
    SYM_49 = 49,
    SYM_50 = 50,
    SYM_51 = 51,
    SYM_52 = 52,
    SYM_53 = 53,
    SYM_54 = 54,
    SYM_55 = 55,
    SYM_56 = 56,
    SYM_57 = 57,
    SYM_58 = 58,
    SYM_59 = 59,
    SYM_60 = 60,
    SYM_61 = 61,
    SYM_62 = 62,
    SYM_63 = 63,
    SYM_R  = 64,
    SYM_I  = 65,
    SYM_NB = 66
  };

  static const uint8_t  MAX_FIFO      = 128;
  static const uint16_t DEFAULT_MINUS = 1000;
  static const uint16_t DEFAULT_MAXUS = 2000;
  static const uint16_t DEFAULT_NEUT  = 1500;

  SbusSextetDirectTx();

  bool begin(HardwareSerial& serial,
             int8_t rxPin,
             int8_t txPin,
             bool invert,
             uint8_t chIndex,
             uint8_t periodMs,
             uint8_t repeatNb,
             uint8_t fifoSize = 32);

  void setPulseRange(uint16_t minUs, uint16_t maxUs);
  void setRepeatNb(uint8_t repeatNb);
  void setChannel(uint8_t chIndex);
  void setNeutralUs(uint16_t us);
  void setOtherChannelsNeutral(uint16_t us);
  void flush();

  bool isReadyForTx() const;
  bool sendSextetMsg(const uint8_t* msg, uint8_t len);
  void tick();
  using OutputBeginHook=void (*)(HardwareSerial&,int8_t,int8_t,bool);
  using OutputFrameHook=void (*)(const uint16_t*,uint8_t);
  using OutputReadyHook=bool (*)();
  void setOutputHooks(OutputBeginHook beginHook,OutputFrameHook frameHook,OutputReadyHook readyHook) {
    _outputBegin=beginHook;_outputFrame=frameHook;_outputReady=readyHook;
  }
  using FrameHook=void (*)(SbusSextetDirectTx&);
  void setFrameHook(FrameHook hook) { _frameHook=hook; }
  void setParallelSymbol(uint8_t channel,uint8_t symbol) {
    if(channel!=_chIndex && symbol<SYM_NB)
      setChannelWidthUs(channel,symbolToWidthUs(symbol));
  }

private:
  FrameHook _frameHook=nullptr;
  OutputBeginHook _outputBegin=nullptr;
  OutputFrameHook _outputFrame=nullptr;
  OutputReadyHook _outputReady=nullptr;
  HardwareSerial* _ser;
  uint8_t  _periodMs;
  uint32_t _lastFrameMs;
  uint8_t  _chIndex;
  uint8_t  _repeatNb;
  uint16_t _minUs;
  uint16_t _maxUs;
  uint16_t _neutralUs;
  uint16_t _channels[16];
  uint8_t  _frame[25];

  uint8_t  _fifo[MAX_FIFO];
  uint8_t  _fifoSize;
  uint8_t  _head;
  uint8_t  _tail;

  bool     _txInProgress;
  uint8_t  _sentCnt;
  uint8_t  _curSym;
  uint8_t  _prevLogical;

  uint16_t _symRef[SYM_NB];

  void buildSymbols();
  uint16_t symbolToWidthUs(uint8_t sym) const;
  bool fifoPush(uint8_t sym);
  bool fifoPop(uint8_t& sym);
  uint8_t fifoFreeCount() const;

  void setChannelWidthUs(uint8_t ch1to16, uint16_t us);
  void buildFrame();
  void sendFrame();
};

#endif
