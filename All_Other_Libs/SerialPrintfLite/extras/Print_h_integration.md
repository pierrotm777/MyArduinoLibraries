# Optional native Serial.printf() on Arduino AVR

Only for a core whose Print class has no printf method (standard Arduino AVR).
Do not apply on ESP32 or other cores with native printf. No change required for normal library use.

1. Close Arduino IDE. Back up `Print.h` in the active AVR core, for example on Windows:
   `%LOCALAPPDATA%\Arduino15\packages\arduino\hardware\avr\1.8.8\cores\arduino\Print.h`.
   Use the version and path actually shown in your build log. A portable installation may use another directory.
2. Before `class Print {` (or its two-line declaration), insert:

```cpp
#include <stdarg.h>
class Print;
namespace SerialPrintfLite {
  int vprint(Print &out, const char *format, va_list args);
  int vprint_P(Print &out, const char *format, va_list args);
}
```

3. In the **public** section of `class Print`, insert:

```cpp
    int printf(const char *format, ...) {
      va_list a; va_start(a, format);
      int n = SerialPrintfLite::vprint(*this, format, a);
      va_end(a); return n;
    }
    int printf(const __FlashStringHelper *format, ...) {
      va_list a; va_start(a, format);
      int n = SerialPrintfLite::vprint_P(*this, reinterpret_cast<const char*>(format), a);
      va_end(a); return n;
    }
    int printf_P(const char *format, ...) {
      va_list a; va_start(a, format);
      int n = SerialPrintfLite::vprint_P(*this, format, a);
      va_end(a); return n;
    }
```

4. Restart Arduino IDE, ensure the core is rebuilt (delete its build cache if necessary). Install SerialPrintfLite and include its header in each sketch that uses the new methods so the Arduino builder links the library. Then:

```cpp
#include <SerialPrintfLite.h>
void setup() {
  Serial.begin(115200);
  Serial.printf("RAM: %u\r\n", 1500U);
  Serial.printf(F("Flash: %04X\r\n"), 0xA5U);
  Serial.printf_P(PSTR("Alarm: %S\r\n"), PSTR("ON"));
}
void loop() {}
```

No new virtual methods or data members: existing object layouts do not change. Only used inline methods require the formatter at link time. A core update can overwrite this modification; restore the backup to undo it. Not compiled on Arduino AVR here. The standalone adapter avoids any core modification and is the recommended first test.
