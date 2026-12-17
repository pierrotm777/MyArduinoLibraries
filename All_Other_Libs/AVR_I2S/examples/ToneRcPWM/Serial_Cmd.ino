// Serial console; never called during timing-critical playback.
void consoleBegin() {
  consoleMode = true;
  Serial.println();
  Serial.println(F(PROJECT_NAME " V" PROJECT_VERSION));
  Serial.println(F("AVR_I2S Library V0.2.5"));
  Serial.println(F("Console mode enabled. Type ? for help."));
  Serial.print(F("> "));
}

bool consoleWait() {
  const uint32_t started = millis();
  bool prompted = false;
  while ((uint32_t)(millis() - started) < CONSOLE_TIMEOUT_MS) {
    if (digitalRead(USB_MODE_PIN) == LOW) return true;
    if (!prompted && Serial) {
      Serial.println(F("Press ENTER within 3 seconds to enter console..."));
      prompted = true;
    }
    if (Serial.available()) {
      const int c = Serial.read();
      if (c == '\r' || c == '\n') return true;
    }
  }
  return false;
}

static void consoleStatus() {
  Serial.println(F("Audio OFF"));
  Serial.print(F("Volume (%): ")); Serial.println(AUDIO_VOLUME);
  Serial.print(F("Deferred callbacks: ")); Serial.println(I2S.rcDeferredCount());
  Serial.print(F("Late half-frames: ")); Serial.println(I2S.rcLateCount());
  Serial.print(F("RC valid samples (saturating): ")); Serial.println(rawCount);
  if (rawCount) {
    Serial.print(F("RC raw min us: ")); Serial.println(rawMin);
    Serial.print(F("RC raw max us: ")); Serial.println(rawMax);
    Serial.print(F("RC filtered us (0 = timeout): ")); Serial.println(filteredPulse);
  }
}

void consolePoll() {
  static char cmd[16];
  static uint8_t len = 0;
  static bool overflow = false;
  while (Serial.available()) {
    const char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (!len && !overflow) continue;
      cmd[len] = 0;
      len = 0;
      if (overflow) { overflow = false; Serial.println(F("Command too long")); }
      else if (!strcmp(cmd, "?")) Serial.println(F("?=help, d=status, q=quit console/start audio, run=start audio"));
      else if (!strcmp(cmd, "d")) consoleStatus();
      else if (!strcmp(cmd, "q") || !strcmp(cmd, "run")) {
        audioRun(); return;
      }
      else Serial.println(F("Unknown command"));
      Serial.print(F("> "));
    } else if (len < sizeof(cmd) - 1) cmd[len++] = c;
    else overflow = true;
  }
}
