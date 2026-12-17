#include "SerialPrintfLite.h"
#include <cassert>
#include <climits>
#include <cstdio>
#include <string>
#include <cmath>
using namespace SerialPrintfLite;
struct Sink : Print {
  std::string s; size_t limit = 100000;
  size_t write(uint8_t c) override { if (s.size() >= limit) return 0; s += (char)c; return 1; }
};
template<class... A> void same(const char *fmt,A... a) {
  Sink p; char b[512]; int n = snprintf(b,sizeof b,fmt,a...); int m = print(p,fmt,a...);
  if (m != n || p.s != b) { fprintf(stderr,"%s expected <%s> (%d), got <%s> (%d)\n",fmt,b,n,p.s.c_str(),m); abort(); }
}
int main() {
  for(int x=-1000;x<=1000;++x) {
    same("%d %i %+d % d %06d %-8d",x,x,x,x,x,x);
    unsigned u=(unsigned)x; same("%u %08x %04X %-8u",u,u,u,u);
  }
  same("%d %d %ld %ld %lu %lx %lX",INT_MIN,INT_MAX,LONG_MIN,LONG_MAX,ULONG_MAX,ULONG_MAX,ULONG_MAX);
  same("%s %-8s %8s %c %3c %-3c %%","BOAT","VAPEUR","ON",'A','B','C');
  same("%255u",12U); same("%255s","ABC"); same("%+06ld",-12345L);
  Sink f; assert(print(f,F("%S %u"),(const char*)F("OFF"),25U)==6 && f.s=="OFF 25");
  Sink p; assert(print_P(p,"%04X",0xA5U)==4 && p.s=="00A5");
  Sink ns; assert(print(ns,"%s",(const char*)0)==6 && ns.s=="(null)");
  Sink longmsg; std::string big(2000,'A'); assert(print(longmsg,"%s",big.c_str())==2000 && longmsg.s==big);
  Sink fail; fail.limit=3; assert(print(fail,"abcdef")==-1 && fail.s=="abc");
  const char *invalid[]={"%n","%.2d","%*d","%256d","%","%l","%#x","%zu",
#if !SERIAL_PRINTF_LITE_FLOAT
    "%f",
#endif
#if !SERIAL_PRINTF_LITE_LONG_LONG
    "%lld",
#endif
#if !SERIAL_PRINTF_LITE_OCTAL
    "%o",
#endif
#if !SERIAL_PRINTF_LITE_BINARY
    "%b",
#endif
#if !SERIAL_PRINTF_LITE_POINTER
    "%p",
#endif
  };
  for(auto fmt:invalid) { Sink bad; assert(print(bad,fmt)==-1 && bad.s.empty()); }
#if SERIAL_PRINTF_LITE_BINARY
  Sink bin; assert(print(bin,"%08b %016B %b %-5b",0xA5U,0xA5F0U,0U,3U)==8+1+16+1+1+1+5);
  assert(bin.s=="10100101 1010010111110000 0 11   ");
  Sink maxbin; assert(print(maxbin,"%lb",ULONG_MAX)==sizeof(unsigned long)*CHAR_BIT && maxbin.s==std::string(sizeof(unsigned long)*CHAR_BIT,'1'));
#endif
#if SERIAL_PRINTF_LITE_OCTAL
  same("%o %08o %-8o %lo",165U,165U,165U,ULONG_MAX);
#endif
#if SERIAL_PRINTF_LITE_POINTER
  Sink ptr; assert(print(ptr,"%08p %-8p",(void*)(uintptr_t)0xA5,(void*)0)==17 && ptr.s=="0x0000a5 0x0     ");
#endif
#if SERIAL_PRINTF_LITE_FLOAT
  Sink fl; assert(print(fl,"%.2f %08.2f %d",12.34,-1.5,8)==16 && fl.s=="12.34 -0001.50 8");
  Sink special; assert(print(special,"%f %F %f",INFINITY,NAN,1e50)==11 && special.s=="inf NAN ovf");
  Sink clamped; assert(print(clamped,"%.99f",1.25)==8 && clamped.s=="1.250000");
#endif
#if SERIAL_PRINTF_LITE_LONG_LONG
  same("%lld %llu %llX",LLONG_MIN,ULLONG_MAX,ULLONG_MAX);
#if SERIAL_PRINTF_LITE_BINARY
  Sink bin64; assert(print(bin64,"%llb",ULLONG_MAX)==sizeof(unsigned long long)*CHAR_BIT && bin64.s==std::string(sizeof(unsigned long long)*CHAR_BIT,'1'));
#endif
#if SERIAL_PRINTF_LITE_OCTAL
  same("%llo",ULLONG_MAX);
#endif
#endif
  Sink method; Port port(method);
  assert(port.printf("%d",42)==2 && method.s=="42");
  assert(port.printf(F("/%04X"),0xA5U)==5 && method.s=="42/00A5");
  assert(port.printf_P("/%S",(const char*)F("OK"))==3 && method.s=="42/00A5/OK");
  puts("PASS minimal");
}
