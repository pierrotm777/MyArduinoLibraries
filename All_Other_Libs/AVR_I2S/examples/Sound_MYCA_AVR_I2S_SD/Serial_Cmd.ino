#if AVR_I2S_HAS_I2C_FRAM
// Binary transfer mode; audio is stopped and USB remains attached.
static bool framTransfer = false;
static bool framReadOnly = false;
static uint8_t data[28];
static bool readFram(uint16_t addr, uint8_t n) {
  return I2S.framRead(FRAM_I2C_ADDR, addr, data, n);
}
static bool writeFram(uint16_t addr, uint8_t n) {
  return I2S.framWrite(FRAM_I2C_ADDR, addr, data, n);
}
static void refreshFramSignature() {
  framOK = false;
#if ENABLE_FRAM_AUX
  I2S.framBegin();
  framOK = I2S.framMatchesFlash(FRAM_I2C_ADDR, 0, FramSignature, sizeof(FramSignature));
  I2S.framEnd();
#endif
  I2S.framBegin();
  const AVR_I2S::AdpcmClip Idl = {Motor_IDL, Motor_IDL_SAMPLES, Motor_IDL_PREDICTOR, Motor_IDL_INDEX, 0, 0};
  motorFramOK = I2S.readMotorFramHeader(MOTOR_FRAM_I2C_ADDR, Sta, Stp, Idl, sizeof(Motor_IDL));
  I2S.framEnd();
}
static void framTransferPoll() {
  if (!Serial.available()) return;
  int cmd=Serial.read();
  if (cmd=='X') { I2S.framEnd(); framTransfer = false; refreshFramSignature(); Serial.write('K'); return; }
  if (cmd=='?') { Serial.println(F("FRAM16")); return; }
  if (cmd!='W' && cmd!='R') return;
  uint8_t hdr[3];
  if (Serial.readBytes((char*)hdr,3)!=3) { Serial.write('E'); return; }
  uint16_t addr=uint16_t(hdr[0]) | (uint16_t(hdr[1])<<8);
  uint8_t n=hdr[2];
  if (!n || n>sizeof(data) || uint32_t(addr)+n>32768UL) { Serial.write('E'); return; }
  if (cmd=='W') {
    if (Serial.readBytes((char*)data,n)!=n) { Serial.write('E'); return; }
    if (framReadOnly) { Serial.write('E'); return; }
    Serial.write(writeFram(addr,n)?'K':'E');
  } else {
    if (!readFram(addr,n)) { Serial.write('E'); return; }
    Serial.write('K'); Serial.write(data,n);
  }
}

static void framInfo() {
  I2S.framBegin();
  bool ok = I2S.framProbe(FRAM_I2C_ADDR);
  Serial.println(ok ? F("0x50: 32768 B") : F("0x50 absent"));
  I2S.framEnd();
  refreshFramSignature();
  Serial.println(framOK ? F("0x50 signature OK") : F("0x50 invalid/OFF"));
  Serial.println(motorFramOK ? F("0x51 M1/IDL OK") : F("0x51/IDL error"));
  if (motorFramOK) {
    Serial.print(F("STA samples: ")); Serial.println(Sta.samples);
    Serial.print(F("STP samples: ")); Serial.println(Stp.samples);
  }
}
#if ENABLE_FRAM_ERASE
static void eraseFram() {
  framOK = false;
  I2S.framBegin();
  bool ok = I2S.framErase(FRAM_I2C_ADDR);
  I2S.framEnd();
  Serial.println(ok ? F("FRAM erase OK") : F("Erase error"));
  refreshFramSignature();
}

#endif

#else
static void refreshFramSignature() {
  framOK = motorFramOK = false;
}
#endif

// Serial console; never called during timing-critical playback.
void consoleBegin() {
  consoleMode = true;
  pendingAux = 0;
#if ENABLE_RCUL_DEBUG
  rculDebugEnabled = false;
#endif
  Serial.println();
  Serial.println(F(PROJECT_NAME " V" PROJECT_VERSION));
  Serial.println(F("AVR_I2S Library V" AVR_I2S_VERSION));
  Serial.println(F("Console: ?=help"));
  Serial.print(F("> "));
}

bool consoleWait() {
  const uint32_t started = millis();
  bool prompted = false;
  while ((uint32_t)(millis() - started) < CONSOLE_TIMEOUT_MS) {
    if (!prompted && Serial) {
      Serial.println(F("ENTER (3s): console"));
      prompted = true;
    }
    if (Serial.available()) {
      const int c = Serial.read();
      if (c == '\r' || c == '\n') return true;
    }
  }
  return false;
}

static void printVolumes();
static void consoleStatus() {
  Serial.println(F("Audio OFF"));
#if AVR_I2S_HAS_I2C_FRAM
  Serial.println(framOK ? F("FRAM signature OK") : F("FRAM OFF/ERR"));
#else
  Serial.println(sdReady ? F("DATA D2 / SD IDL OK") : F("SD IDL ERR"));
  Serial.print(F("SD error: ")); Serial.println((int)card.error());
  Serial.print(F("FAT error: ")); Serial.println((int)fat.error());
  Serial.print(F("Stream error: ")); Serial.println((int)stream.error());
  Serial.print(F("SD sectors: ")); Serial.println(sdSectors);
  Serial.print(F("SD min fill: ")); Serial.println(sdMinFill);
  Serial.print(F("Late halves: ")); Serial.println(I2S.rcLateCount());
  Serial.print(F("Deferred RC: ")); Serial.println(I2S.rcDeferredCount());
#endif
  Serial.print(F("RC ready: ")); Serial.println(inputsReady);
  printVolumes();
  Serial.print(F("Model mode: ")); Serial.println(Nv.Config.model_mode == MODEL_BOAT ? F("boat") : F("plane"));
  Serial.print(F("RC motor us: ")); Serial.println(filteredPulse);
#if ENABLE_VERBOSE_STATUS
  Serial.print(F("Deferred callbacks: ")); Serial.println(I2S.rcDeferredCount());
  Serial.println(F("Format: ADPCM mixed"));
  Serial.print(F("Audio samples: ")); Serial.println(stream.samples());
  Serial.print(F("Aux samples: ")); Serial.println(BRUME_SAMPLES);
  Serial.print(F("Mouette samples: ")); Serial.println(MOUETTE_SAMPLES);
#endif
}

static void printVolumes() {
  Serial.print(F("Motor volume (%): ")); Serial.println(Nv.Config.MotorVolume);
  Serial.print(F("Aux volume (%): ")); Serial.println(Nv.Config.AuxVolume);
}

// Parse a decimal percentage without accepting signs, junk or overflow.
static bool parseVolume(const char *p, uint8_t &volume) {
  while (*p == ' ') ++p;
  if (*p < '0' || *p > '9') return false;
  uint16_t value = 0;
  do {
    value = value * 10U + (*p++ - '0');
    if (value > 100) return false;
  } while (*p >= '0' && *p <= '9');
  while (*p == ' ') ++p;
  if (*p) return false;
  volume = (uint8_t)value;
  return true;
}

static void consoleVolume(const char *cmd) {
  if (!strcmp(cmd, "v") || !strcmp(cmd, "va")) { printVolumes(); return; }
  if (!strcmp(cmd, "v reset")) {
    // v reset resets volumes only, not the selected model type.
    Nv.Config.MotorVolume = MOTOR_VOLUME;
    Nv.Config.AuxVolume = AUX_VOLUME;
  } else {
    const bool aux = cmd[1] == 'a';
    uint8_t volume;
    if (!parseVolume(cmd + (aux ? 2 : 1), volume)) {
      Serial.println(F("vN/vaN (0..100), v reset")); return;
    }
    if (aux) Nv.Config.AuxVolume = volume;
    else Nv.Config.MotorVolume = volume;
  }
  nvSave();
  printVolumes();
}

static void consoleModel(const char *cmd) {
  if (!strcmp(cmd, "model plane")) Nv.Config.model_mode = MODEL_PLANE;
  else if (!strcmp(cmd, "model boat")) Nv.Config.model_mode = MODEL_BOAT;
  else if (strcmp(cmd, "model")) { Serial.println(F("model plane/boat")); return; }
  if (strcmp(cmd, "model")) {
    filteredPulse = motorRequestPulse = 1000;
    nvSave();
  }
  Serial.print(F("Model mode: "));
  Serial.println(Nv.Config.model_mode == MODEL_BOAT ? F("boat") : F("plane"));
}

void consolePoll() {
#if AVR_I2S_HAS_I2C_FRAM
  if (framTransfer) { framTransferPoll(); return; }
#endif
  static char cmd[16];
  static uint8_t len = 0;
  static bool overflow = false;
  while (Serial.available()) {
    const char c = (char)Serial.read();
    if (c == '\r' || c == '\n') {
      if (!len && !overflow) continue;
      cmd[len] = 0;
      len = 0;
      if (overflow) { overflow = false; Serial.println(F("Too long")); }
      else if (!strcmp(cmd, "?")) {
#if AVR_I2S_HAS_I2C_FRAM
        Serial.println(F("d; v[N]; va[N]; v reset; model [plane/boat]; f; fw/fr/fv; q/run"));
#else
        Serial.println(F("d; v[N]; va[N]; v reset; model [plane/boat]; q/run"));
#endif
#if ENABLE_CONSOLE_SOUND_TEST
        Serial.println(F("s 1/2=test"));
#endif
#if ENABLE_RCUL_DEBUG
        Serial.println(F("x=RCUL"));
#endif
#if ENABLE_FRAM_ERASE
        Serial.println(F("fe=erase"));
#endif
      }
      else if (!strcmp(cmd, "d")) consoleStatus();
      else if (cmd[0] == 'v') consoleVolume(cmd);
      else if (!strncmp(cmd, "model", 5)) consoleModel(cmd);
#if AVR_I2S_HAS_I2C_FRAM
      else if (!strcmp(cmd, "f")) framInfo();
      else if (!strcmp(cmd, "fw") || !strcmp(cmd, "fr") || !strcmp(cmd, "fv")) {
 #if ENABLE_RCUL_DEBUG
        rculDebugEnabled = false;
#endif
        framReadOnly = strcmp(cmd, "fw") != 0;
        I2S.framBegin(); Serial.setTimeout(2000);
        framOK = false; framTransfer = true;
        Serial.println(F("FRAM16")); return;
      }
#if ENABLE_FRAM_ERASE
      else if (!strcmp(cmd, "fe")) Serial.println(F("fe yes: erase ALL 0x50"));
      else if (!strcmp(cmd, "fe yes")) eraseFram();
#endif
#else
      else if (!strcmp(cmd, "f") || !strcmp(cmd, "fw") || !strcmp(cmd, "fr") || !strcmp(cmd, "fv") || !strncmp(cmd, "fe", 2)) {
        Serial.println(F("I2C OFF: DATA on D2"));
      }
#endif
#if ENABLE_RCUL_DEBUG
      else if (!strcmp(cmd, "x")) {
        rculDebugEnabled = !rculDebugEnabled;
        rculValid = rculInvalid = 0;
        lastRculDebugMs = millis();
        Serial.println(rculDebugEnabled ? F("RCUL debug ON") : F("RCUL debug OFF"));
      }
#endif
#if ENABLE_CONSOLE_SOUND_TEST
      else if (!strcmp(cmd, "s 1") || !strcmp(cmd, "s 2")) {
        consoleTestSound(cmd[2] - '0');
        return;
      }
#endif
      else if (!strcmp(cmd, "q") || !strcmp(cmd, "run")) {
        while (Serial.available() && (Serial.peek() == '\r' || Serial.peek() == '\n')) Serial.read();
        audioRun(); return;
      }
      else Serial.println(F("Unknown cmd"));
      Serial.print(F("> "));
    } else if (len < sizeof(cmd) - 1) cmd[len++] = c;
    else overflow = true;
  }
}

#if ENABLE_RCUL_DEBUG
void updateRculDebug() {
  if (!rculDebugEnabled) return;
  const uint32_t now = millis();
  if (now - lastRculDebugMs < 1000UL) return;
  lastRculDebugMs = now;

  Serial.print(F("[RCUL] SW16 (16..9): "));
  for (int8_t bit = 7; bit >= 0; --bit) {
    Serial.print((sw8State & (1U << bit)) ? '1' : '0');
    if (bit == 4) Serial.print('.');
  }
  Serial.print(F(" OK=")); Serial.print(rculValid);
  Serial.print(F(" ERR=")); Serial.print(rculInvalid);
  Serial.println(framOK ? F(" FRAM=OK") : F(" FRAM=OFF/ERR"));
  rculValid = rculInvalid = 0;
}

#endif
