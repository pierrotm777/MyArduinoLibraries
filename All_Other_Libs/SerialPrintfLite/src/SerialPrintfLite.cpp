#include "SerialPrintfLite.h"
#include <stdint.h>
#include <stddef.h>
#include <limits.h>
#if defined(__AVR__)
#include <avr/pgmspace.h>
#elif defined(ESP8266)
#include <pgmspace.h>
#endif
#if SERIAL_PRINTF_LITE_FLOAT
#include <math.h>
#endif


#if SERIAL_PRINTF_LITE_MINIMAL
namespace {
#if SERIAL_PRINTF_LITE_LONG_LONG
  typedef unsigned long long Word;
  typedef long long SignedWord;
#else
  typedef unsigned long Word;
  typedef long SignedWord;
#endif
// No heap, no global buffer and no output chunk on the stack.
static char readChar(const char *p, bool flash) {
#if defined(__AVR__) || defined(ESP8266)
  return flash ? (char)pgm_read_byte(p) : *p;
#else
  (void)flash;
  return *p;
#endif
}

class Writer {
  Print &out;
public:
  int count;
  explicit Writer(Print &p) : out(p), count(0) {}
  void put(char c) {
    if (count < 0) return;
    if (count == INT_MAX || out.write((uint8_t)c) != 1) count = -1;
    else ++count;
  }
  void repeat(char c, uint8_t n) { while (n-- && count >= 0) put(c); }
};

// A decimal digit buffer also fits hexadecimal. 11 bytes on AVR.
static void number(Writer &w, Word value, char sign, char spec,
                   uint8_t width, bool left, bool zero
#if SERIAL_PRINTF_LITE_POINTER
                   , bool pointer = false
#endif
                   ) {
  char buf[sizeof(Word)*CHAR_BIT*30103UL/100000UL+2];
  uint8_t n = 0;
  const bool hex = spec == 'x' || spec == 'X';
  do {
    uint8_t d;
    if (hex) { d = value & 15; value >>= 4; }
    else { Word q = value / 10; d = (uint8_t)(value - q * 10); value = q; }
    buf[n++] = d < 10 ? '0' + d : (spec == 'X' ? 'A' : 'a') + d - 10;
  } while (value);
  const uint8_t len = n + (sign != 0)
#if SERIAL_PRINTF_LITE_POINTER
                    + (pointer ? 2 : 0)
#endif
                    ;
  const uint8_t pad = width > len ? width - len : 0;
  if (!left && !zero) w.repeat(' ', pad);
  if (sign) w.put(sign);
#if SERIAL_PRINTF_LITE_POINTER
  if (pointer) { w.put('0'); w.put('x'); }
#endif
  if (!left && zero) w.repeat('0', pad);
  while (n && w.count >= 0) w.put(buf[--n]);
  if (left) w.repeat(' ', pad);
}

#if SERIAL_PRINTF_LITE_BINARY || SERIAL_PRINTF_LITE_OCTAL
static void radix(Writer &w, Word v, uint8_t bits, uint8_t width, bool left, bool zero) {
  const uint8_t mask = (1U << bits) - 1;
  uint8_t n = 1;
  Word q = v;
  while ((q >>= bits) != 0) ++n;
  const uint8_t pad = width > n ? width - n : 0;
  if (!left) w.repeat(zero ? '0' : ' ', pad);
  while (n && w.count >= 0) {
    --n;
    w.put('0' + ((v >> (n * bits)) & mask));
  }
  if (left) w.repeat(' ', pad);
}
#endif

static void text(Writer &w, const char *s, bool flash, uint8_t width, bool left) {
  if (!s) { s = reinterpret_cast<const char*>(F("(null)")); flash = true; }
  uint8_t pad = width;
  if (pad) {
    const char *q = s;
    while (pad && readChar(q++, flash)) --pad;
  }
  if (!left) w.repeat(' ', pad);
  char c;
  while (w.count >= 0 && (c = readChar(s++, flash))) w.put(c);
  if (left) w.repeat(' ', pad);
}

#if SERIAL_PRINTF_LITE_FLOAT
static void fixed(Writer &w, double v, char sign, uint8_t width, bool left, bool zero, uint8_t places, bool upper) {
  if (isnan(v)) { text(w, (const char*)(upper ? F("NAN") : F("nan")), true, width, left); return; }
  if (signbit(v)) { sign = '-'; v = -v; }
  if (isinf(v) || v > 4294967040.0) {
    const uint8_t len = 3 + (sign != 0);
    const uint8_t pad = width > len ? width - len : 0;
    if (!left) w.repeat(' ', pad);
    if (sign) w.put(sign);
    text(w, (const char*)(isinf(v) ? (upper ? F("INF") : F("inf")) : (upper ? F("OVF") : F("ovf"))), true, 0, false);
    if (left) w.repeat(' ', pad);
    return;
  }
  double rounding = 0.5;
  for (uint8_t i=0; i<places; ++i) rounding /= 10.0;
  v += rounding;
  uint32_t whole = (uint32_t)v;
  double frac = v - whole;
  char buf[10]; uint8_t n = 0;
  do {
    uint32_t q = whole / 10U;
    buf[n++] = '0' + (uint8_t)(whole - q * 10U);
    whole = q;
  } while (whole);
  const uint8_t len = n + (sign != 0) + (places ? 1 + places : 0);
  const uint8_t pad = width > len ? width - len : 0;
  if (!left && !zero) w.repeat(' ', pad);
  if (sign) w.put(sign);
  if (!left && zero) w.repeat('0', pad);
  while (n && w.count >= 0) w.put(buf[--n]);
  if (places) w.put('.');
  while (places-- && w.count >= 0) {
    frac *= 10.0;
    uint8_t d = (uint8_t)frac;
    if (d > 9) d = 9;
    w.put('0' + d); frac -= d;
  }
  if (left) w.repeat(' ', pad);
}
#endif

static int formatTo(Print &out, const char *p, bool flash, va_list args) {
  if (!p) return -1;
  Writer w(out);
  while (w.count >= 0) {
    char c = readChar(p++, flash);
    if (!c) return w.count;
    if (c != '%') { w.put(c); continue; }
    bool left = false, zero = false;
    char sign = 0;
    c = readChar(p++, flash);
    // Only the inexpensive common flags. Plus takes precedence over space.
    for (;;) {
      if (c == '-') left = true;
      else if (c == '0') zero = true;
      else if (c == '+') sign = '+';
      else if (c == ' ') { if (!sign) sign = ' '; }
      else break;
      c = readChar(p++, flash);
    }
    uint8_t width = 0;
    while (c >= '0' && c <= '9') {
      const uint8_t d = c - '0';
      if (width > 25 || (width == 25 && d > 5)) return -1;
      width = width * 10 + d;
      c = readChar(p++, flash);
    }
#if SERIAL_PRINTF_LITE_FLOAT
    bool precision = c == '.';
    uint8_t places = 6;
    if (precision) {
      places = 0;
      c = readChar(p++, flash);
      while (c >= '0' && c <= '9') {
        if (places < 6) { unsigned v = places * 10U + c - '0'; places = v > 6 ? 6 : v; }
        c = readChar(p++, flash);
      }
    }
    if (precision && c != 'f' && c != 'F' && c != 'l') return -1;
#endif
    const bool wide = c == 'l';
    if (wide) c = readChar(p++, flash);
#if SERIAL_PRINTF_LITE_LONG_LONG
    const bool wider = wide && c == 'l';
    if (wider) c = readChar(p++, flash);
#endif
#if SERIAL_PRINTF_LITE_FLOAT
    if (precision && c != 'f' && c != 'F') return -1;
#endif
    switch (c) {
      case '%':
        if (wide || width || left || zero || sign) return -1;
        w.put('%'); break;
      case 's': case 'S':
        if (wide) return -1;
        text(w, va_arg(args, const char*), c == 'S', width, left); break;
      case 'c': {
        if (wide) return -1;
        uint8_t pad = width > 1 ? width - 1 : 0;
        if (!left) w.repeat(' ', pad);
        w.put((char)va_arg(args, int));
        if (left) w.repeat(' ', pad);
        break;
      }
      case 'd': case 'i': {
        SignedWord v =
#if SERIAL_PRINTF_LITE_LONG_LONG
          wider ? va_arg(args, long long) :
#endif
          wide ? va_arg(args, long) : va_arg(args, int);
        Word value = (Word)v;
        if (v < 0) { sign = '-'; value = Word(0) - value; }
        number(w, value, sign, c, width, left, zero);
        break;
      }
      case 'u': case 'x': case 'X':
#if SERIAL_PRINTF_LITE_BINARY
      case 'b': case 'B':
#endif
#if SERIAL_PRINTF_LITE_OCTAL
      case 'o':
#endif
      {
        Word v =
#if SERIAL_PRINTF_LITE_LONG_LONG
          wider ? va_arg(args, unsigned long long) :
#endif
          wide ? va_arg(args, unsigned long) : va_arg(args, unsigned int);
#if SERIAL_PRINTF_LITE_BINARY
        if (c == 'b' || c == 'B') radix(w, v, 1, width, left, zero);
        else
#endif
#if SERIAL_PRINTF_LITE_OCTAL
        if (c == 'o') radix(w, v, 3, width, left, zero);
        else
#endif
        number(w, v, 0, c, width, left, zero);
        break;
      }
#if SERIAL_PRINTF_LITE_POINTER
      case 'p':
        if (wide) return -1;
        number(w, (Word)(uintptr_t)va_arg(args, void*), 0, 'x', width, left, zero, true);
        break;
#endif
#if SERIAL_PRINTF_LITE_FLOAT
      case 'f': case 'F':
#if SERIAL_PRINTF_LITE_LONG_LONG
        if (wider) return -1;
#endif
        fixed(w, va_arg(args, double), sign, width, left, zero, places, c == 'F');
        break;
#endif
      default: return -1; // No argument consumed for an unsupported conversion.
    }
  }
  return -1;
}
} // namespace
#else // Complete formatter with independently selectable conversions.

namespace {
#if SERIAL_PRINTF_LITE_LONG_LONG
  typedef unsigned long long Word;
#else
  typedef unsigned long Word; // 32 bits on AVR, ESP32 and the usual Arduino MCUs
#endif

static char readChar(const char *p, bool flash) {
#if defined(__AVR__) || defined(ESP8266)
  return flash ? (char)pgm_read_byte(p) : *p;
#else
  (void)flash;
  return *p;
#endif
}

class Writer {
  Print &out;
  int count;
#if SERIAL_PRINTF_LITE_CHUNK
  uint8_t buf[SERIAL_PRINTF_LITE_CHUNK];
  uint8_t used;
#endif
public:
  explicit Writer(Print &p) : out(p), count(0)
#if SERIAL_PRINTF_LITE_CHUNK
  , used(0)
#endif
  {}
  bool flush() {
    if (count < 0) return false;
#if SERIAL_PRINTF_LITE_CHUNK
    if (used) {
      if (out.write(buf, used) != used) { count = -1; used = 0; return false; }
      used = 0;
    }
#endif
    return true;
  }
  void put(char c) {
    if (count < 0) return;
    if (count == INT_MAX) { flush(); count = -1; return; }
#if SERIAL_PRINTF_LITE_CHUNK
    buf[used++] = (uint8_t)c;
    if (used == sizeof(buf) && !flush()) return;
#else
    if (out.write((uint8_t)c) != 1) { count = -1; return; }
#endif
    ++count;
  }
  void repeat(char c, unsigned n) { while (n-- && count >= 0) put(c); }
  bool good() const { return count >= 0; }
  int finish(bool valid) { return flush() && valid ? count : -1; }
};

enum Flags { LEFT=1, PLUS=2, SPACE=4, ALT=8, ZERO=16 };
enum Length { NORMAL, HH, H, L, LL, Z, T, BIG_L };

static unsigned parseNumber(const char *&p, bool flash) {
  unsigned n = 0;
  char c;
  while ((c = readChar(p, flash)) >= '0' && c <= '9') {
    const unsigned d = c - '0';
    n = n > (unsigned(INT_MAX) - d) / 10 ? unsigned(INT_MAX) : n * 10 + d;
    ++p;
  }
  return n;
}

static void text(Writer &w, const char *s, bool flash, unsigned width, int precision, uint8_t flags) {
  if (!s) { s = reinterpret_cast<const char*>(F("(null)")); flash = true; }
  unsigned n = 0;
  const unsigned limit = precision < 0 ? unsigned(INT_MAX) : unsigned(precision);
  // Without a field width, stream directly: no preliminary strlen/scan.
  if (!width) {
    while (n < limit && w.good()) {
      char c = readChar(s++, flash);
      if (!c) return;
      w.put(c); ++n;
    }
    if (precision < 0 && n == limit && readChar(s, flash)) w.put(readChar(s, flash));
    return;
  }
  while (n < limit && readChar(s + n, flash)) ++n;
  unsigned pad = width > n ? width - n : 0;
  if (!(flags & LEFT)) w.repeat(' ', pad);
  for (unsigned i=0; i<n && w.good(); ++i) w.put(readChar(s + i, flash));
  if (flags & LEFT) w.repeat(' ', pad);
}

// Convert in reverse order. Power-of-two bases avoid software division on AVR.
static uint8_t digitsReverse(char *buf, Word value, uint8_t base, bool upper) {
  uint8_t n=0;
  do {
    uint8_t d;
    if (base == 16) { d = value & 15; value >>= 4; }
#if SERIAL_PRINTF_LITE_OCTAL
    else if (base == 8) { d = value & 7; value >>= 3; }
#endif
#if SERIAL_PRINTF_LITE_BINARY
    else if (base == 2) { d = value & 1; value >>= 1; }
#endif
    else { Word q = value / 10; d = (uint8_t)(value - q * 10); value = q; }
    buf[n++] = d < 10 ? '0' + d : (upper ? 'A' : 'a') + d - 10;
  } while (value);
  return n;
}

static void number(Writer &w, Word v, char sign, uint8_t base, bool upper,
                   bool pointer, unsigned width, int precision, uint8_t flags) {
  char buf[sizeof(Word)*CHAR_BIT];
  uint8_t n = (v == 0 && precision == 0 && !pointer) ? 0 : digitsReverse(buf, v, base, upper);
  unsigned zeros = precision >= 0 && unsigned(precision) > n ? unsigned(precision) - n : 0;
  char prefix = 0;
  if (pointer || ((flags & ALT) && v && (base == 16 || base == 2)))
    prefix = base == 2 ? (upper ? 'B' : 'b') : (upper ? 'X' : 'x');
  if ((flags & ALT) && base == 8 && (!n || (v && !zeros))) ++zeros;
  unsigned len = n + zeros + (sign != 0) + (prefix ? 2 : 0);
  unsigned pad = width > len ? width - len : 0;
  bool zeroPad = (flags & ZERO) && !(flags & LEFT) && precision < 0;
  if (!(flags & LEFT) && !zeroPad) w.repeat(' ', pad);
  if (sign) w.put(sign);
  if (prefix) { w.put('0'); w.put(prefix); }
  if (zeroPad) w.repeat('0', pad);
  w.repeat('0', zeros);
  while (n && w.good()) w.put(buf[--n]);
  if (flags & LEFT) w.repeat(' ', pad);
}

#if SERIAL_PRINTF_LITE_FLOAT
// Small fixed-point debug formatter, deliberately not a full floating printf.
// Similar range to Arduino Print::printFloat; precision clamped to 6.
static void fixed(Writer &w, double v, unsigned width, int precision, uint8_t flags, bool upper) {
  if (isnan(v)) { text(w, upper ? "NAN" : "nan", false, width, -1, flags); return; }
  char sign = signbit(v) ? '-' : (flags & PLUS) ? '+' : (flags & SPACE) ? ' ' : 0;
  if (signbit(v)) v = -v;
  if (isinf(v) || v > 4294967040.0) {
    const char *s = isinf(v) ? (upper ? "INF" : "inf") : (upper ? "OVF" : "ovf");
    unsigned pad = width > 3U + (sign != 0) ? width - 3U - (sign != 0) : 0;
    if (!(flags & LEFT)) w.repeat(' ', pad);
    if (sign) w.put(sign);
    text(w, s, false, 0, -1, 0);
    if (flags & LEFT) w.repeat(' ', pad);
    return;
  }
  uint8_t places = precision < 0 ? 6 : precision > 6 ? 6 : (uint8_t)precision;
  double rounding = 0.5;
  for (uint8_t i=0;i<places;++i) rounding /= 10.0;
  v += rounding;
  uint32_t whole = (uint32_t)v;
  double frac = v - whole;
  char buf[10];
  uint8_t n = digitsReverse(buf, whole, 10, false);
  bool dot = places || (flags & ALT);
  unsigned len = n + (sign != 0) + dot + places;
  unsigned pad = width > len ? width - len : 0;
  if (!(flags & LEFT) && !(flags & ZERO)) w.repeat(' ', pad);
  if (sign) w.put(sign);
  if (!(flags & LEFT) && (flags & ZERO)) w.repeat('0', pad);
  while(n && w.good()) w.put(buf[--n]);
  if (dot) w.put('.');
  while(places-- && w.good()) {
    frac *= 10.0;
    uint8_t d = (uint8_t)frac;
    if (d > 9) d = 9;
    w.put('0' + d); frac -= d;
  }
  if (flags & LEFT) w.repeat(' ', pad);
}
#endif

static int formatTo(Print &out, const char *p, bool flash, va_list args) {
  if (!p) return -1;
  Writer w(out);
  while (w.good()) {
    char c = readChar(p++, flash);
    if (!c) return w.finish(true);
    if (c != '%') { w.put(c); continue; }
    uint8_t flags=0;
    for (;;) {
      c = readChar(p, flash);
      uint8_t bit = c=='-'?LEFT:c=='+'?PLUS:c==' '?SPACE:c=='#'?ALT:c=='0'?ZERO:0;
      if (!bit) break;
      flags |= bit; ++p;
    }
    unsigned width;
    if (readChar(p, flash)=='*') {
      int v=va_arg(args,int); ++p;
      if (v<0) { flags |= LEFT; width = v==INT_MIN ? unsigned(INT_MAX) : unsigned(-v); }
      else width=unsigned(v);
    } else width=parseNumber(p, flash);
    int precision=-1;
    if (readChar(p,flash)=='.') {
      ++p;
      if(readChar(p,flash)=='*') { precision=va_arg(args,int); ++p; }
      else precision=(int)parseNumber(p,flash);
    }
    Length length=NORMAL;
    c=readChar(p,flash);
    if(c=='h') { ++p; length=H; if(readChar(p,flash)=='h') { ++p; length=HH; } }
    else if(c=='l') { ++p; length=L; if(readChar(p,flash)=='l') { ++p; length=LL; } }
    else if(c=='z') { ++p; length=Z; }
    else if(c=='t') { ++p; length=T; }
    else if(c=='L') { ++p; length=BIG_L; }
    c=readChar(p++,flash);
    if(c=='%') { w.put('%'); continue; }
    if(c=='s' || c=='S') {
      if(length!=NORMAL) return w.finish(false);
      text(w,va_arg(args,const char*),c=='S',width,precision,flags); continue;
    }
    if(c=='c') {
      if(length!=NORMAL) return w.finish(false);
      char ch=(char)va_arg(args,int);
      unsigned pad=width>1?width-1:0;
      if(!(flags&LEFT)) w.repeat(' ',pad);
      w.put(ch); if(flags&LEFT) w.repeat(' ',pad); continue;
    }
#if SERIAL_PRINTF_LITE_POINTER
    if(c=='p') {
      if(length!=NORMAL) return w.finish(false);
      number(w,(Word)(uintptr_t)va_arg(args,void*),0,16,false,true,width,precision,flags); continue;
    }
#endif
    if(c=='f'||c=='F'||c=='e'||c=='E'||c=='g'||c=='G'||c=='a'||c=='A') {
      if(length!=NORMAL && length!=L && length!=BIG_L) return w.finish(false);
      // Always consume the argument, so subsequent debug fields remain correct.
      double v=length==BIG_L?(double)va_arg(args,long double):va_arg(args,double);
#if SERIAL_PRINTF_LITE_FLOAT
      if(c=='f'||c=='F') fixed(w,v,width,precision,flags,c=='F');
      else text(w,reinterpret_cast<const char*>(F("<float>")),true,width,-1,flags);
#else
      (void)v; text(w,reinterpret_cast<const char*>(F("<float>")),true,width,-1,flags);
#endif
      continue;
    }
    bool signedValue=c=='d'||c=='i';
    uint8_t base= c=='x'||c=='X'?16:
#if SERIAL_PRINTF_LITE_OCTAL
                  c=='o'?8:
#endif
#if SERIAL_PRINTF_LITE_BINARY
                  c=='b'||c=='B'?2:
#endif
                  c=='u'||signedValue?10:0;
    if(!base || length==BIG_L) return w.finish(false); // %n and unknown: never dereference an argument.
#if !SERIAL_PRINTF_LITE_LONG_LONG
    if(length==LL) {
      if(signedValue) (void)va_arg(args,long long); else (void)va_arg(args,unsigned long long);
      text(w,reinterpret_cast<const char*>(F("<64bit>")),true,width,-1,flags); continue;
    }
#endif
    Word value; char sign=0;
    if(signedValue) {
#if SERIAL_PRINTF_LITE_LONG_LONG
      long long v;
#else
      long v;
#endif
      switch(length) {
        case HH: v=(signed char)va_arg(args,int); break;
        case H: v=(short)va_arg(args,int); break;
        case L: v=va_arg(args,long); break;
#if SERIAL_PRINTF_LITE_LONG_LONG
        case LL: v=va_arg(args,long long); break;
#endif
        case Z: case T: v=va_arg(args,ptrdiff_t); break;
        default: v=va_arg(args,int); break;
      }
      if(v<0) { sign='-'; value=Word(0)-Word(v); }
      else { value=Word(v); sign=(flags&PLUS)?'+':(flags&SPACE)?' ':0; }
    } else {
      switch(length) {
        case HH: value=(unsigned char)va_arg(args,int); break;
#if USHRT_MAX <= INT_MAX
        case H: value=(unsigned short)va_arg(args,int); break;
#else
        case H: value=(unsigned short)va_arg(args,unsigned int); break;
#endif
        case L: value=va_arg(args,unsigned long); break;
#if SERIAL_PRINTF_LITE_LONG_LONG
        case LL: value=va_arg(args,unsigned long long); break;
#endif
        case Z: case T: value=va_arg(args,size_t); break;
        default: value=va_arg(args,unsigned int); break;
      }
    }
    number(w,value,sign,base,c=='X'||c=='B',false,width,precision,flags);
  }
  return w.finish(false);
}
} // namespace
#endif // SERIAL_PRINTF_LITE_MINIMAL

namespace SerialPrintfLite {
int vprint(Print &out,const char *format,va_list args) {
  va_list copy; va_copy(copy,args); int n=formatTo(out,format,false,copy); va_end(copy); return n;
}
int vprint_P(Print &out,const char *format,va_list args) {
  va_list copy; va_copy(copy,args); int n=formatTo(out,format,true,copy); va_end(copy); return n;
}
int print(Print &out,const char *format,...) {
  va_list a; va_start(a,format); int n=formatTo(out,format,false,a); va_end(a); return n;
}
int print(Print &out,const __FlashStringHelper *format,...) {
  va_list a; va_start(a,format); int n=formatTo(out,reinterpret_cast<const char*>(format),true,a); va_end(a); return n;
}
int print_P(Print &out,const char *format,...) {
  va_list a; va_start(a,format); int n=formatTo(out,format,true,a); va_end(a); return n;
}
}
