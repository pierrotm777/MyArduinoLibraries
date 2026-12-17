#pragma once
#include "MiniCli.h"
#include <string.h>

class MiniCliValueCodec {
public:
  virtual ~MiniCliValueCodec() {}
  virtual bool parse(MiniCli::StrView text, void* destination, Stream& out) const = 0;
  virtual void print(const void* value, Stream& out) const = 0;
  virtual void printHelp(Stream& out) const = 0;
  virtual uint8_t valueSize() const = 0;
  virtual bool apply(MiniCli::StrView text,void* destination,bool& changed,Stream& out) const {
    const uint8_t size=valueSize();if(!destination||!size||size>64)return false;
    uint8_t previous[64];memcpy(previous,destination,size);
    if(!parse(text,destination,out))return false;
    changed=memcmp(previous,destination,size)!=0;return true;
  }
};

// Fixed-capacity text value for declarative text parameters.
// No Arduino String and no dynamic allocation. N includes the trailing NUL.
template<size_t N>
struct MiniCliText {
  static_assert(N >= 2, "MiniCliText capacity must be at least 2");
  static_assert(N <= 64, "MiniCliText exceeds MiniCliValueCodec atomic apply limit");
  char value[N];
  MiniCliText(){ value[0]=0; }
};

template<size_t N>
class MiniCliTextCodec : public MiniCliValueCodec {
public:
  bool parse(MiniCli::StrView text,void* destination,Stream& out) const override {
    if(text.empty()){ out.println("ERR VALUE EMPTY"); return false; }
    if(text.n>=N){ out.println("ERR VALUE TOO_LONG"); return false; }
    MiniCliText<N>& dst=*static_cast<MiniCliText<N>*>(destination);
    for(uint16_t i=0;i<text.n;++i)dst.value[i]=text.p[i];
    dst.value[text.n]=0;return true;
  }
  void print(const void* value,Stream& out) const override {
    const MiniCliText<N>& src=*static_cast<const MiniCliText<N>*>(value);
    out.print(src.value[0]?src.value:"NONE");
  }
  void printHelp(Stream& out) const override { out.print("texte"); }
  uint8_t valueSize() const override { return (uint8_t)sizeof(MiniCliText<N>); }
};

template<size_t N>
const MiniCliTextCodec<N>& miniCliTextCodec(){ static const MiniCliTextCodec<N> codec; return codec; }

class MiniCliSelectorCodec {
public:
  virtual ~MiniCliSelectorCodec() {}
  virtual bool parse(MiniCli::StrView text, uint8_t& index0) const = 0;
  virtual void print(uint8_t index0, Stream& out) const = 0;
  virtual void printSyntax(Stream& out) const = 0;
  virtual void printHelp(Stream& out) const = 0;
};

class PairNotation {
public:
  static constexpr uint8_t MAX_ALIASES = 4;
  PairNotation(const char* firstPrefix, uint8_t firstMin, uint8_t firstMax,
               const char* secondPrefix, uint8_t secondMin, uint8_t secondMax,
               const char* separator = ":");
  PairNotation& alias(const char* firstPrefix, const char* secondPrefix,
                      const char* separator = ":");
  bool parse(MiniCli::StrView text, uint8_t& firstValue, uint8_t& secondValue) const;
  void print(uint8_t firstValue, uint8_t secondValue, Stream& out) const;
  void printSyntax(Stream& out) const;
  void printAllSyntax(Stream& out) const;
  uint8_t firstMin() const { return firstMin_; }
  uint8_t firstMax() const { return firstMax_; }
  uint8_t secondMin() const { return secondMin_; }
  uint8_t secondMax() const { return secondMax_; }

private:
  struct Form { const char* first; const char* second; const char* separator; };
  Form forms_[MAX_ALIASES + 1]{};
  uint8_t formCount_ = 1;
  uint8_t firstMin_, firstMax_, secondMin_, secondMax_;
};

struct RculSource {
  uint8_t message0 = 0;
  uint8_t channel0 = 0;
  bool enabled = false;
};

class RculSourceCodec : public MiniCliValueCodec {
public:
  explicit RculSourceCodec(const PairNotation& notation,
                           const char* noneName = "NONE")
    : notation_(notation), noneName_(noneName) {}
  bool parse(MiniCli::StrView text, void* destination, Stream& out) const override;
  void print(const void* value, Stream& out) const override;
  void printHelp(Stream& out) const override;
  uint8_t valueSize() const override { return sizeof(RculSource); }
private:
  const PairNotation& notation_;
  const char* noneName_;
};

class PairSelectorCodec : public MiniCliSelectorCodec {
public:
  explicit PairSelectorCodec(const PairNotation& notation) : notation_(notation) {}
  bool parse(MiniCli::StrView text, uint8_t& index0) const override;
  void print(uint8_t index0, Stream& out) const override;
  void printSyntax(Stream& out) const override { notation_.printSyntax(out); }
  void printHelp(Stream& out) const override { notation_.printAllSyntax(out); }
private:
  const PairNotation& notation_;
};

class IndexSelectorCodec : public MiniCliSelectorCodec {
public:
  static constexpr uint8_t MAX_ALIASES = 4;
  IndexSelectorCodec(const char* prefix,uint8_t minimum,uint8_t maximum);
  IndexSelectorCodec& alias(const char* prefix);
  bool parse(MiniCli::StrView text,uint8_t& index0) const override;
  void print(uint8_t index0,Stream& out) const override;
  void printSyntax(Stream& out) const override;
  void printHelp(Stream& out) const override;
private:
  const char* prefixes_[MAX_ALIASES+1]{};
  uint8_t prefixCount_=1,minimum_,maximum_;
};

template<typename T,uint8_t Capacity>
struct FixedList {
  uint8_t count=0;
  T values[Capacity]{};
};

template<uint8_t Capacity>
class SelectorListCodec : public MiniCliValueCodec {
public:
  explicit SelectorListCodec(const MiniCliSelectorCodec& itemCodec,
                             char separator=',',const char* emptyName="NONE")
    :itemCodec_(itemCodec),separator_(separator),emptyName_(emptyName){
    static_assert(sizeof(FixedList<uint8_t,Capacity>)<=64,"MiniCli2 list exceeds codec limit");
  }
  SelectorListCodec& allowDuplicates(bool enabled){allowDuplicates_=enabled;return *this;}
  SelectorListCodec& minimumItems(uint8_t count){minimumItems_=count;return *this;}

  bool parse(MiniCli::StrView text,void* destination,Stream& out)const override{
    if(!destination||!text.p||!text.n||text.n>=150)return false;
    char buffer[150];memcpy(buffer,text.p,text.n);buffer[text.n]=0;
    FixedList<uint8_t,Capacity> next{};
    if(emptyName_&&equalText(buffer,emptyName_)){
      if(minimumItems_){out.print("ERR LIST MIN_ITEMS=");out.println(minimumItems_);return false;}
      *static_cast<FixedList<uint8_t,Capacity>*>(destination)=next;return true;
    }
    char* item=buffer;
    while(item&&*item){
      char* delimiter=strchr(item,separator_);
      if(delimiter&&delimiter[1]==0){out.println("ERR LIST EMPTY_ITEM");return false;}
      if(delimiter)*delimiter=0;
      if(!*item){out.println("ERR LIST EMPTY_ITEM");return false;}
      if(next.count>=Capacity){out.print("ERR LIST MAX_ITEMS=");out.println(Capacity);return false;}
      uint8_t index=0;MiniCli::StrView view(item,(uint16_t)strlen(item));
      if(!itemCodec_.parse(view,index)){out.print("ERR LIST BAD_ITEM: ");out.println(item);return false;}
      if(!allowDuplicates_){for(uint8_t i=0;i<next.count;++i)if(next.values[i]==index){out.print("ERR LIST DUPLICATE: ");out.println(item);return false;}}
      next.values[next.count++]=index;item=delimiter?delimiter+1:nullptr;
    }
    if(next.count<minimumItems_){out.print("ERR LIST MIN_ITEMS=");out.println(minimumItems_);return false;}
    *static_cast<FixedList<uint8_t,Capacity>*>(destination)=next;return true;
  }
  void print(const void* value,Stream& out)const override{
    const FixedList<uint8_t,Capacity>& list=*static_cast<const FixedList<uint8_t,Capacity>*>(value);
    if(!list.count){out.print(emptyName_?emptyName_:"NONE");return;}
    for(uint8_t i=0;i<list.count;++i){if(i)out.print(separator_);itemCodec_.print(list.values[i],out);}
  }
  void printHelp(Stream& out)const override{
    itemCodec_.printHelp(out);out.print('[');out.print(separator_);out.print("...]");
    out.print(" max=");out.print(Capacity);if(emptyName_){out.print(" | ");out.print(emptyName_);}
  }
  uint8_t valueSize()const override{return sizeof(FixedList<uint8_t,Capacity>);}

private:
  static bool equalText(const char* a,const char* b){
    while(*a&&*b){char x=*a++,y=*b++;if(x>='a'&&x<='z')x-=32;if(y>='a'&&y<='z')y-=32;if(x!=y)return false;}return *a==0&&*b==0;
  }
  const MiniCliSelectorCodec& itemCodec_;char separator_;const char* emptyName_;
  bool allowDuplicates_=false;uint8_t minimumItems_=0;
};
