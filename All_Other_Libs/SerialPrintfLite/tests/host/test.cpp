#include "SerialPrintfLite.h"
#include <string>
#include <cassert>
#include <climits>
#include <cstdio>
#include <cstring>
#include <cstddef>
#include <cmath>
using namespace SerialPrintfLite;
struct Sink: Print { std::string s; size_t limit=100000; size_t write(uint8_t c) override { if(s.size()>=limit)return 0; s+=(char)c; return 1; } };
template<class... A> void same(const char *fmt,A... a) { Sink p; char b[512]; int n=snprintf(b,sizeof b,fmt,a...); int m=print(p,fmt,a...); if(m!=n||p.s!=b){fprintf(stderr,"%s expected <%s> (%d), got <%s> (%d)\n",fmt,b,n,p.s.c_str(),m);abort();} }
template<class... A> void expect(const char *expected,const char *fmt,A... a) { Sink p; int n=print(p,fmt,a...); assert(p.s==expected && n==(int)p.s.size()); }
int helper(Print &p,const char* f,...) { va_list a; va_start(a,f); int n=vprint(p,f,a); va_end(a); return n; }
int main(){
 for(int x=-1000;x<=1000;++x) {same("%d %+d % d %06d %-8d %.5d",x,x,x,x,x,x);unsigned u=(unsigned)x;same("%u %#08x %#X %.5u",u,u,u,u);
#if SERIAL_PRINTF_LITE_OCTAL
 same("%#o",u);
#endif
}
 same("%d %d %ld %ld %lu",INT_MIN,INT_MAX,LONG_MIN,LONG_MAX,ULONG_MAX);
 same("%hhd %hd %hhu %hu",(int)-128,(int)-32768,(int)255,(int)65535);
 same("%zu %td",(size_t)123,(ptrdiff_t)-123);
 same("%*.*d",-12,5,42);same("%.*d",-3,42);same("%+.0d %.0x",0,0U);
 same("%-8.3s %8s %c %%","VAPEUR","BOAT",'X');same("%#08x %-#8x",42U,42U);
#if SERIAL_PRINTF_LITE_OCTAL
 same("%#.0o %#.6o",0U,42U);
#else
 Sink noOct; assert(print(noOct,"%o",1U)==-1 && noOct.s.empty());
#endif
#if SERIAL_PRINTF_LITE_BINARY
 expect("00001010 0B1010","%08b %#B",10U,10U);
#else
 Sink noBin; assert(print(noBin,"%b",1U)==-1 && noBin.s.empty());
#endif
#if SERIAL_PRINTF_LITE_POINTER
 expect("0x0","%p",(void*)0);
#else
 Sink noPtr; assert(print(noPtr,"%p",(void*)0)==-1 && noPtr.s.empty());
#endif
 expect("(null)","%s",(const char*)0);
 expect("Alarm ON", "Alarm %S",(const char*)F("ON"));
 Sink f; assert(print(f,F("%S %u"),(const char*)F("OFF"),25U)==6 && f.s=="OFF 25");
 Sink p;assert(print_P(p,"%04X",0xA5U)==4 && p.s=="00A5");
 Sink q;assert(helper(q,"%d",42)==2 && q.s=="42");
 Sink longmsg; std::string big(2000,'A'); assert(print(longmsg,"%s",big.c_str())==2000 && longmsg.s==big);
 Sink fail;fail.limit=3;assert(print(fail,"abcdef")==-1 && fail.s=="abc");
 Sink invalid;int guard=17;assert(print(invalid,"hi%n",&guard)==-1 && guard==17 && invalid.s=="hi");
#if SERIAL_PRINTF_LITE_LONG_LONG
 same("%lld %llu %llX",LLONG_MIN,ULLONG_MAX,ULLONG_MAX);
#else
 expect("<64bit> 7","%llu %d",123ULL,7);
#endif
#if SERIAL_PRINTF_LITE_FLOAT
 expect("12.34 -0001.50 8","%.2f %08.2f %d",12.34,-1.5,8);
 expect("inf nan ovf","%f %f %f",INFINITY,NAN,1e50);
#else
 expect("<float> 8","%.2f %d",12.34,8);
#endif
 expect("<float> 9","%e %d",12.34,9);
 Sink method; Port port(method);
 assert(port.printf("%d",42)==2 && method.s=="42");
 assert(port.printf(F("/%04X"),0xA5U)==5 && method.s=="42/00A5");
 assert(on(method).printf_P("/%S",(const char*)F("OK"))==3 && method.s=="42/00A5/OK");
 puts("PASS");
}
