#include "MiniCliSources.h"
#include <string.h>
#include <stdlib.h>

namespace {
char upper(char c){return c>='a'&&c<='z'?(char)(c-'a'+'A'):c;}
bool eq(const char* a,const char* b){while(*a&&*b){if(upper(*a++)!=upper(*b++))return false;}return !*a&&!*b;}
bool prefix(const char* a,const char* b){while(*b){if(!*a||upper(*a++)!=upper(*b++))return false;}return true;}
bool whitespace(char c){return c==' '||c=='\t'||c=='\r'||c=='\n';}
bool number(const char* text, uint32_t max, uint16_t& result){
  if(!*text)return false;
  uint32_t value=0;
  while(*text){if(*text<'0'||*text>'9')return false;
    const uint8_t digit=(uint8_t)(*text++-'0');
    if(digit>max||value>(max-digit)/10)return false;
    value=value*10+digit;
  }
  result=(uint16_t)value;return true;
}
bool indexed(const char* text,const char* prefixText,uint16_t min,uint16_t max,uint16_t& result){
  if(!prefix(text,prefixText))return false;
  if(!number(text+strlen(prefixText),max,result))return false;
  return result>=min;
}
bool pair(const char* text,const char* first,const char* second,uint16_t firstMax,uint16_t secondMax,uint16_t& a,uint16_t& b){
  if(!prefix(text,first))return false;
  const char* begin=text+strlen(first);
  const char* colon=strchr(begin,':');
  if(!colon||colon==begin||colon-begin>=10)return false;
  char n[10];memcpy(n,begin,(size_t)(colon-begin));n[colon-begin]=0;
  if(!number(n,firstMax,a)||a<1)return false;
  return indexed(colon+1,second,1,secondMax,b);
}
}

bool MiniCliSources::parse(MiniCli::StrView view,Value& result) const {
  result=Value{};
  if(!view.p||!view.n||view.n>=120)return false;
  char text[120];memcpy(text,view.p,view.n);text[view.n]=0;
  char* start=text;while(whitespace(*start))++start;
  char* end=start+strlen(start);while(end>start&&whitespace(end[-1]))--end;
  *end=0;if(!*start)return false;
  Value next{};
  if((forms_&F_NONE)&&(eq(start,"NONE")||(offAlias_&&eq(start,"OFF"))))next.kind=NONE;
  else if((forms_&F_EXPR)&&prefix(start,"EXPR:")){
    next.kind=EXPR;strcpy(next.expression,start+5);
  }else if((forms_&F_EXPR)&&((operators_&&(start[0]=='!'||start[0]=='('||strpbrk(start,"&|^><"))) || (vPrefix_&&upper(start[0])=='V'))){
    next.kind=EXPR;strcpy(next.expression,start);
  }else{
    uint16_t a=0,b=0;
    if((forms_&F_RCUL)&&pair(start,"M","C",6,16,a,b)){
      next.kind=RCUL;next.a=a-1;next.b=b;
    }else if((forms_&F_SBUS)&&indexed(start,"SBUS:",1,sbusMax_,a)){
      next.kind=SBUS;next.a=a-1;
    }else if((forms_&F_LIM)&&indexed(start,"LIM:",1,limMax_,a)){
      next.kind=LIM;next.a=a-1;
    }else if((forms_&F_TRIG)&&pair(start,"TRIG","S",trigMax_,servoMax_,a,b)){
      next.kind=TRIG;next.a=a-1;next.b=b-1;
    }else if((forms_&F_CONST)&&indexed(start,"CONST:",0,65535,a)){
      next.kind=CONST;next.a=a;
    }else return false;
  }
  result=next;return true;
}

void MiniCliSources::printHelp(Stream& out) const {
  bool first=true;
  auto item=[&](const char* label){if(!first)out.print('|');out.print(label);first=false;};
  if(forms_&F_NONE)item("NONE");
  if(forms_&F_RCUL)item("M<1..6>:C<1..16>");
  if(forms_&F_SBUS){if(!first)out.print('|');out.print("SBUS:<1..");out.print(sbusMax_);out.print('>');first=false;}
  if(forms_&F_LIM){if(!first)out.print('|');out.print("LIM:<1..");out.print(limMax_);out.print('>');first=false;}
  if(forms_&F_TRIG){if(!first)out.print('|');out.print("TRIG<1..");out.print(trigMax_);out.print(">:S<1..");out.print(servoMax_);out.print('>');first=false;}
  if(forms_&F_CONST)item("CONST:<0..65535>");
  if(forms_&F_EXPR)item("EXPR:<expr>");
}

MiniCliSourceCodec::MiniCliSourceCodec(uint16_t forms,bool operators,bool initialV,bool offAlias)
  :grammar_(forms){grammar_.implicitOperators(operators).implicitV(initialV).offAlias(offAlias);}

bool MiniCliSourceCodec::parse(MiniCli::StrView text,void* destination,Stream& out) const {
  if(!destination)return false;
  MiniCliSources::Value decoded;
  if(!grammar_.parse(text,decoded)){out.print("ERR SOURCE expected ");grammar_.printHelp(out);out.println();return false;}
  MiniCliSourceValue next{};
  next.kind=decoded.kind;
  next.a=decoded.a;next.b=(uint8_t)decoded.b;
  if(decoded.kind==MiniCliSources::EXPR){
    if(strlen(decoded.expression)>=sizeof(next.expression)){out.println("ERR SOURCE expression too long");return false;}
    strcpy(next.expression,decoded.expression);
  }
  *static_cast<MiniCliSourceValue*>(destination)=next;
  return true;
}

void MiniCliSourceCodec::print(const void* source,Stream& out) const {
  const MiniCliSourceValue& v=*static_cast<const MiniCliSourceValue*>(source);
  switch(v.kind){
    case MiniCliSources::RCUL:
      if(v.b){out.print('M');out.print((unsigned)(v.a+1));out.print(":C");out.print((unsigned)v.b);break;}
      out.print("NONE");break;
    case MiniCliSources::SBUS:out.print("SBUS:");out.print((unsigned)(v.a+1));break;
    case MiniCliSources::LIM:out.print("LIM:");out.print((unsigned)(v.a+1));break;
    case MiniCliSources::TRIG:
      out.print("TRIG");out.print((unsigned)(v.a+1));out.print(":S");out.print((unsigned)(v.b+1));break;
    case MiniCliSources::CONST:out.print("CONST:");out.print((unsigned)v.a);break;
    case MiniCliSources::EXPR:
      if(v.expression[0]){out.print("EXPR:");out.print(v.expression);break;}
      out.print("NONE");break;
    default:out.print("NONE");break;
  }
}
void MiniCliSourceCodec::printHelp(Stream& out) const {grammar_.printHelp(out);}

bool MiniCliRouteCodec::parse(MiniCli::StrView text,void* destination,Stream& out) const {
  if(!destination)return false;
  MiniCliSources::Value decoded;
  if(!grammar_.parse(text,decoded)){
    out.print("ERR MAP expected ");grammar_.printHelp(out);out.println();return false;
  }
  MiniCliRouteValue next{};
  next.kind=decoded.kind;
  next.a=(uint8_t)decoded.a;next.b=(uint8_t)decoded.b;
  *static_cast<MiniCliRouteValue*>(destination)=next;
  return true;
}

void MiniCliRouteCodec::print(const void* source,Stream& out) const {
  const MiniCliRouteValue& route=*static_cast<const MiniCliRouteValue*>(source);
  if(route.kind==MiniCliSources::RCUL && route.b){
    out.print('M');out.print((unsigned)(route.a+1));out.print(":C");out.print((unsigned)route.b);
  }else if(route.kind==MiniCliSources::TRIG){
    out.print("TRIG");out.print((unsigned)(route.a+1));out.print(":S");out.print((unsigned)(route.b+1));
  }else out.print("NONE");
}
void MiniCliRouteCodec::printHelp(Stream& out) const {grammar_.printHelp(out);}
