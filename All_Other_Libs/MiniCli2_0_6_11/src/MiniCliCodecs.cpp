#include "MiniCliCodecs.h"
#include <stdlib.h>
#include <string.h>

static bool equalI(const char* a,const char* b){
  if(!a||!b)return false;
  while(*a&&*b){char x=*a++,y=*b++;if(x>='a'&&x<='z')x-=32;if(y>='a'&&y<='z')y-=32;if(x!=y)return false;}return *a==0&&*b==0;
}
static bool startsI(const char* text,const char* prefix,const char*& after){
  if(!text||!prefix)return false;
  while(*prefix){char a=*text++,b=*prefix++;if(a>='a'&&a<='z')a-=32;if(b>='a'&&b<='z')b-=32;if(a!=b)return false;}after=text;return true;
}

PairNotation::PairNotation(const char* a,uint8_t amin,uint8_t amax,
                           const char* b,uint8_t bmin,uint8_t bmax,const char* sep)
  :firstMin_(amin),firstMax_(amax),secondMin_(bmin),secondMax_(bmax){forms_[0]={a,b,sep};}

PairNotation& PairNotation::alias(const char* a,const char* b,const char* sep){
  if(formCount_<=MAX_ALIASES)forms_[formCount_++]={a,b,sep};
  return *this;
}

bool PairNotation::parse(MiniCli::StrView view,uint8_t& first,uint8_t& second)const{
  if(!view.p||!view.n||view.n>=64)return false;
  char text[64];memcpy(text,view.p,view.n);text[view.n]=0;
  for(uint8_t i=0;i<formCount_;++i){const char* p=nullptr;if(!startsI(text,forms_[i].first,p))continue;
    char* end=nullptr;unsigned long a=strtoul(p,&end,10);if(end==p)continue;
    const char* afterSep=nullptr;if(!startsI(end,forms_[i].separator,afterSep))continue;
    const char* afterPrefix=nullptr;if(!startsI(afterSep,forms_[i].second,afterPrefix))continue;
    char* final=nullptr;unsigned long b=strtoul(afterPrefix,&final,10);if(final==afterPrefix||*final)continue;
    if(a<firstMin_||a>firstMax_||b<secondMin_||b>secondMax_)continue;
    first=(uint8_t)a;second=(uint8_t)b;return true;}
  return false;
}
void PairNotation::print(uint8_t a,uint8_t b,Stream& out)const{out.print(forms_[0].first);out.print(a);out.print(forms_[0].separator);out.print(forms_[0].second);out.print(b);}
void PairNotation::printSyntax(Stream& out)const{out.print(forms_[0].first);out.print('<');out.print(firstMin_);out.print("..");out.print(firstMax_);out.print('>');out.print(forms_[0].separator);out.print(forms_[0].second);out.print('<');out.print(secondMin_);out.print("..");out.print(secondMax_);out.print('>');}
void PairNotation::printAllSyntax(Stream& out)const{for(uint8_t i=0;i<formCount_;++i){if(i)out.print(" | ");out.print(forms_[i].first);out.print('<');out.print(firstMin_);out.print("..");out.print(firstMax_);out.print('>');out.print(forms_[i].separator);out.print(forms_[i].second);out.print('<');out.print(secondMin_);out.print("..");out.print(secondMax_);out.print('>');}}

bool RculSourceCodec::parse(MiniCli::StrView view,void* destination,Stream& out)const{
  if(!destination)return false;
  char text[64];if(view.n>=sizeof(text))return false;memcpy(text,view.p,view.n);text[view.n]=0;
  RculSource& target=*static_cast<RculSource*>(destination);if(noneName_&&equalI(text,noneName_)){target.enabled=false;target.message0=target.channel0=0;return true;}
  uint8_t message=0,channel=0;if(!notation_.parse(view,message,channel)){out.print("ERR SOURCE expected ");notation_.printSyntax(out);if(noneName_){out.print(" or ");out.print(noneName_);}out.println();return false;}
  target.enabled=true;target.message0=(uint8_t)(message-notation_.firstMin());target.channel0=(uint8_t)(channel-notation_.secondMin());return true;
}
void RculSourceCodec::print(const void* value,Stream& out)const{const RculSource& source=*static_cast<const RculSource*>(value);if(!source.enabled){out.print(noneName_?noneName_:"NONE");return;}notation_.print((uint8_t)(source.message0+notation_.firstMin()),(uint8_t)(source.channel0+notation_.secondMin()),out);}
void RculSourceCodec::printHelp(Stream& out)const{notation_.printAllSyntax(out);if(noneName_){out.print(" | ");out.print(noneName_);}}

bool PairSelectorCodec::parse(MiniCli::StrView text,uint8_t& index0)const{uint8_t a=0,b=0;if(!notation_.parse(text,a,b))return false;
  uint16_t width=(uint16_t)(notation_.secondMax()-notation_.secondMin()+1);uint16_t index=(uint16_t)(a-notation_.firstMin())*width+(b-notation_.secondMin());if(index>255)return false;index0=(uint8_t)index;return true;}
void PairSelectorCodec::print(uint8_t index0,Stream& out)const{uint8_t width=(uint8_t)(notation_.secondMax()-notation_.secondMin()+1);
  uint8_t a=(uint8_t)(index0/width+notation_.firstMin());uint8_t b=(uint8_t)(index0%width+notation_.secondMin());notation_.print(a,b,out);}

IndexSelectorCodec::IndexSelectorCodec(const char* prefix,uint8_t minimum,uint8_t maximum)
  :minimum_(minimum),maximum_(maximum){prefixes_[0]=prefix;}
IndexSelectorCodec& IndexSelectorCodec::alias(const char* prefix){if(prefixCount_<=MAX_ALIASES)prefixes_[prefixCount_++]=prefix;return *this;}
bool IndexSelectorCodec::parse(MiniCli::StrView view,uint8_t& index0)const{
  if(!view.p||!view.n||view.n>=32)return false;
  char text[32];memcpy(text,view.p,view.n);text[view.n]=0;
  for(uint8_t i=0;i<prefixCount_;++i){const char* after=nullptr;if(!startsI(text,prefixes_[i],after))continue;char* end=nullptr;unsigned long value=strtoul(after,&end,10);
    if(end!=after&&*end==0&&value>=minimum_&&value<=maximum_){index0=(uint8_t)(value-minimum_);return true;}}
  return false;
}
void IndexSelectorCodec::print(uint8_t index0,Stream& out)const{out.print(prefixes_[0]);out.print((uint8_t)(index0+minimum_));}
void IndexSelectorCodec::printSyntax(Stream& out)const{out.print(prefixes_[0]);out.print('<');out.print(minimum_);out.print("..");out.print(maximum_);out.print('>');}
void IndexSelectorCodec::printHelp(Stream& out)const{for(uint8_t i=0;i<prefixCount_;++i){if(i)out.print(" | ");out.print(prefixes_[i]);out.print('<');out.print(minimum_);out.print("..");out.print(maximum_);out.print('>');}}
