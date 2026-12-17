#pragma once
#include "MiniCliCodecs.h"
#include <type_traits>

// RCUL source grammar, independent of a firmware's persistent struct layout.
// Pair components in ParsedSource are zero based, except the second RCUL
// component (contact C), which stays one based for RCUL runtime consumers.
class MiniCliSources {
public:
  enum Kind : uint8_t { NONE, RCUL, SBUS, LIM, TRIG, CONST, EXPR, INVALID };
  enum Form : uint16_t {
    F_NONE=1u<<NONE, F_RCUL=1u<<RCUL, F_SBUS=1u<<SBUS,
    F_LIM=1u<<LIM, F_TRIG=1u<<TRIG, F_CONST=1u<<CONST,
    F_EXPR=1u<<EXPR
  };
  struct Value {
    Kind kind=INVALID;
    uint16_t a=0, b=0;
    char expression[120]{}; // Parsed input only; never stored in ConfigStore.
  };
  explicit MiniCliSources(uint16_t forms, uint8_t sbusMax=16,
                          uint8_t limMax=2, uint8_t trigMax=4,
                          uint8_t servoMax=4)
    : forms_(forms), sbusMax_(sbusMax), limMax_(limMax),
      trigMax_(trigMax), servoMax_(servoMax) {}
  // Same shorthand rules as the Mini L&S console: operators for servo SRC,
  // initial V for continuous-servo source. Both are opt-in.
  MiniCliSources& implicitOperators(bool enabled=true) { operators_=enabled; return *this; }
  MiniCliSources& implicitV(bool enabled=true) { vPrefix_=enabled; return *this; }
  MiniCliSources& offAlias(bool enabled=true) { offAlias_=enabled; return *this; }
  bool parse(MiniCli::StrView text, Value& result) const;
  void printHelp(Stream& out) const;
private:
  uint16_t forms_;
  uint8_t sbusMax_, limMax_, trigMax_, servoMax_;
  bool operators_=false, vPrefix_=false, offAlias_=false;
};

// Bind an existing compact RCUL pair (message zero based, contact one based,
// contact=0 meaning NONE) without changing its persisted representation.
template<typename T>
class MiniCliRculPairCodec : public MiniCliValueCodec {
public:
  MiniCliRculPairCodec(const PairNotation& notation, uint8_t T::* message0,
                       uint8_t T::* contact1)
    : notation_(notation), message0_(message0), contact1_(contact1) {
    static_assert(sizeof(T)<=64,"MiniCli2 atomic binding limit exceeded");
  }
  bool parse(MiniCli::StrView text,void* destination,Stream& out) const override {
    if(!destination||!text.p)return false;
    T next{};
    if(text.n==4 && up(text.p[0])=='N' && up(text.p[1])=='O' &&
       up(text.p[2])=='N' && up(text.p[3])=='E'){
      *static_cast<T*>(destination)=next;return true;
    }
    uint8_t a=0,b=0;
    if(!notation_.parse(text,a,b)){
      out.print("ERR SRC=");notation_.printSyntax(out);out.println(" | NONE");return false;
    }
    next.*message0_=(uint8_t)(a-notation_.firstMin());
    next.*contact1_=b;
    *static_cast<T*>(destination)=next;return true;
  }
  void print(const void* source,Stream& out) const override {
    const T& value=*static_cast<const T*>(source);
    if(!(value.*contact1_))out.print("NONE");
    else notation_.print((uint8_t)((value.*message0_)+notation_.firstMin()),value.*contact1_,out);
  }
  void printHelp(Stream& out) const override {notation_.printAllSyntax(out);out.print(" | NONE");}
  uint8_t valueSize() const override {return sizeof(T);}
private:
  static char up(char c){return c>='a'&&c<='z'?(char)(c-'a'+'A'):c;}
  const PairNotation& notation_;
  uint8_t T::* message0_;
  uint8_t T::* contact1_;
};

// Persistent value shared by servo sources, continuous servo sources and SX
// routes. Only relevant fields are set; other bytes are always zeroed.
struct MiniCliSourceValue {
  uint8_t kind=MiniCliSources::NONE;
  uint8_t b=0; // RCUL contact1; TRIG servo0
  uint16_t a=0; // RCUL message0; SBUS channel0; LIM index0; TRIG index0; CONST value
  char expression[60]{};
};
static_assert(sizeof(MiniCliSourceValue)==64,"MiniCli2 source layout changed");
static_assert(std::is_trivially_copyable<MiniCliSourceValue>::value,
              "MiniCli2 source must be safe for ConfigStore byte blocks");

class MiniCliSourceCodec : public MiniCliValueCodec {
public:
  explicit MiniCliSourceCodec(uint16_t forms,bool operators=false,bool initialV=false,
                              bool offAlias=true);
  bool parse(MiniCli::StrView text,void* destination,Stream& out) const override;
  void print(const void* value,Stream& out) const override;
  void printHelp(Stream& out) const override;
  uint8_t valueSize() const override {return sizeof(MiniCliSourceValue);}
private:
  MiniCliSources grammar_;
};

// Compact persisted source for output routing (NONE / RCUL / TRIG).
// RCUL: a=message0,b=contact1. TRIG: a=trigger0,b=servo0.
struct MiniCliRouteValue {
  uint8_t kind=MiniCliSources::NONE;
  uint8_t a=0;
  uint8_t b=0;
};
static_assert(sizeof(MiniCliRouteValue)==3,"MiniCli2 route must stay compact");
static_assert(std::is_trivially_copyable<MiniCliRouteValue>::value,
              "MiniCli2 route must be safe for ConfigStore byte blocks");

class MiniCliRouteCodec : public MiniCliValueCodec {
public:
  MiniCliRouteCodec()
    :grammar_(MiniCliSources::F_NONE|MiniCliSources::F_RCUL|MiniCliSources::F_TRIG){
    grammar_.offAlias();
  }
  bool parse(MiniCli::StrView text,void* destination,Stream& out) const override;
  void print(const void* value,Stream& out) const override;
  void printHelp(Stream& out) const override;
  uint8_t valueSize() const override {return sizeof(MiniCliRouteValue);}
private:
  MiniCliSources grammar_;
};
