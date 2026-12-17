#pragma once
#include "SerialPrintfLite.h"

// Optional method-style adapter for AVR HardwareSerial / Serial_ (USB).
// Does not inherit from or reinterpret the underlying serial object.
namespace SerialPrintfLite {
  template<class T> class SerialPort {
    T &port_;
  public:
    explicit SerialPort(T &port) : port_(port) {}
    operator T&() const { return port_; }
    explicit operator bool() const { return static_cast<bool>(port_); }
    T &native() const { return port_; }

    template<class... A> int printf(const char *fmt, A&&... args) const {
      return SerialPrintfLite::print(port_, fmt, static_cast<A&&>(args)...);
    }
    template<class... A> int printf(const __FlashStringHelper *fmt, A&&... args) const {
      return SerialPrintfLite::print(port_, fmt, static_cast<A&&>(args)...);
    }
    template<class... A> int printf_P(const char *fmt, A&&... args) const {
      return SerialPrintfLite::print_P(port_, fmt, static_cast<A&&>(args)...);
    }

    // Dependent forwarding: only the methods actually called are instantiated.
#define SPL_FORWARD_SERIAL_METHOD(method) \
    template<class U = T, class... A> auto method(A&&... args) const \
      -> decltype(static_cast<U&>(port_).method(static_cast<A&&>(args)...)) { \
      return port_.method(static_cast<A&&>(args)...); \
    }
    SPL_FORWARD_SERIAL_METHOD(begin)
    SPL_FORWARD_SERIAL_METHOD(end)
    SPL_FORWARD_SERIAL_METHOD(print)
    SPL_FORWARD_SERIAL_METHOD(println)
    SPL_FORWARD_SERIAL_METHOD(write)
    SPL_FORWARD_SERIAL_METHOD(available)
    SPL_FORWARD_SERIAL_METHOD(availableForWrite)
    SPL_FORWARD_SERIAL_METHOD(read)
    SPL_FORWARD_SERIAL_METHOD(peek)
    SPL_FORWARD_SERIAL_METHOD(flush)
    SPL_FORWARD_SERIAL_METHOD(setTimeout)
    SPL_FORWARD_SERIAL_METHOD(getTimeout)
    SPL_FORWARD_SERIAL_METHOD(readBytes)
    SPL_FORWARD_SERIAL_METHOD(readBytesUntil)
    SPL_FORWARD_SERIAL_METHOD(readString)
    SPL_FORWARD_SERIAL_METHOD(readStringUntil)
    SPL_FORWARD_SERIAL_METHOD(parseInt)
    SPL_FORWARD_SERIAL_METHOD(parseFloat)
    SPL_FORWARD_SERIAL_METHOD(find)
    SPL_FORWARD_SERIAL_METHOD(findUntil)
    SPL_FORWARD_SERIAL_METHOD(getWriteError)
    SPL_FORWARD_SERIAL_METHOD(clearWriteError)
    SPL_FORWARD_SERIAL_METHOD(dtr)
    SPL_FORWARD_SERIAL_METHOD(rts)
    SPL_FORWARD_SERIAL_METHOD(baud)
#undef SPL_FORWARD_SERIAL_METHOD
  };
  template<class T> inline SerialPort<T> onSerial(T &port) { return SerialPort<T>(port); }
}

// Include this optional header LAST (after all other libraries). Self-reference
// is not recursively expanded by the C++ preprocessor. Undefine Serial to
// recover the original name if a later header requires its exact type.
#ifdef Serial
#error Serial is already a macro on this board; use SerialPrintfLite::on instead
#endif
#define Serial (::SerialPrintfLite::onSerial(Serial))
