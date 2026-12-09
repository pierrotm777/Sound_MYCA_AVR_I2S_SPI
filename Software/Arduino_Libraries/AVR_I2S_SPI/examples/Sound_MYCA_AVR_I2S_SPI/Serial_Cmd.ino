// Serial console; never called during timing-critical playback.
static void printMotor() {
#if ENABLE_MOTOR
  Serial.print(F("[MOTOR] ")); Serial.println(Nv.Config.motor);
#else
  Serial.println(F("MOTOR OFF (AUX ONLY)"));
#endif
}
static void printSdStatus() {
#if ENABLE_MOTOR
  Serial.println(sdReady ? F("SD MOTOR OK") : F("SD MOTOR ERR"));
#else
  Serial.println(sdReady ? F("SD AUX OK") : F("SD ERR"));
#endif
}
void consoleBegin() {
  consoleMode = true;
  auxPending=0; resumeMotor=false;
#if ENABLE_ALARMS
  alarmPending=0; alarmActive=alarmPrevious=0;
#endif
  Serial.println();
  Serial.println(F(PROJECT_NAME " V" PROJECT_VERSION " / SPI " AVR_I2S_SPI_VERSION));
  printMotor();
  Serial.print(F("> "));
}

bool consoleWait() {
  const uint32_t started = millis();
  bool prompted = false;
  while ((uint32_t)(millis() - started) < CONSOLE_TIMEOUT_MS) {
    if (!prompted && Serial) {
      printMotor();
      Serial.println(F("ENTER: console"));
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
static void printModel() {
  Serial.print(F("Model: ")); Serial.println(Nv.Config.model_mode == MODEL_BOAT ? F("boat") : F("plane"));
}
static void consoleStatus() {
  printSdStatus();
  Serial.print(F("SD/FAT/Stream: ")); Serial.print((uint8_t)card.error()); Serial.print('/'); Serial.print((uint8_t)fat.error()); Serial.print('/'); Serial.println((uint8_t)stream.error());
  if(fragmentedFile) { Serial.println(F("SD FRAGMENTED")); fragmentedFile=false; }
  Serial.print(F("Late: ")); Serial.println(I2S_SPI.rcLateCount());
#if ENABLE_RCUL
  // Current and latched rising edges; bit 0 = SW9, bit 7 = SW16.
#if ENABLE_RCUL_DEBUG
  Serial.print(F("RCUL total/motor: ")); Serial.print(rculValid); Serial.print('/'); Serial.println(rculMotorValid);
  Serial.print(F("Motor edges/aux: ")); Serial.print(rculMotorSeen, HEX); Serial.print('/'); Serial.println(auxPreempt);
  rculMotorSeen=0; auxPreempt=0; rculMotorValid=0;
#else
  Serial.print(F("RCUL: ")); Serial.println(rculValid);
#endif
  Serial.print(F("SW9-16 HEX: ")); Serial.print(sw8State, HEX); Serial.print('/'); Serial.println(sw8Seen, HEX);
  sw8Seen = 0; // clear only the diagnostic history after reporting
#else
  Serial.println(F("RCUL OFF"));
#endif
  printVolumes();
  printModel();
  printMotor();
#if ENABLE_MOTOR
  Serial.print(F("RC motor us: ")); Serial.println(motorRequestPulse);
#endif
}

static void printVolumes() {
  Serial.print(F("Vol M/A: ")); Serial.print(Nv.Config.MotorVolume); Serial.print('/'); Serial.println(Nv.Config.AuxVolume);
}

// Parse a decimal percentage without accepting signs, junk or overflow.
static bool parseVolume(const char *p, uint8_t &volume) {
  while (*p == ' ') ++p;
  if (*p < '0' || *p > '9') return false;
  uint8_t value = 0;
  do {
    if (value > 10) return false;
    value = value * 10U + (*p++ - '0');
    if (value > 100) return false;
  } while (*p >= '0' && *p <= '9');
  while (*p == ' ') ++p;
  if (*p) return false;
  volume = (uint8_t)value;
  return true;
}

static void consoleVolume(const char *cmd) {
  if (!cmd[1] || (cmd[1]=='a' && !cmd[2])) { printVolumes(); return; }
  const bool aux = cmd[1] == 'a';
  uint8_t volume;
  if (!parseVolume(cmd + (aux ? 2 : 1), volume)) {
    Serial.println(F("ERR")); return;
  }
  if (aux) Nv.Config.AuxVolume = volume;
  else Nv.Config.MotorVolume = volume;
  nvSave();
  printVolumes();
}

static void consoleModel(const char *cmd) {
  // Prefix "model" already checked by consolePoll.
  const char *arg = cmd + 5;
  if (*arg) {
    if (!strcmp_P(arg, PSTR(" plane"))) Nv.Config.model_mode = MODEL_PLANE;
    else if (!strcmp_P(arg, PSTR(" boat"))) Nv.Config.model_mode = MODEL_BOAT;
    else { Serial.println(F("ERR")); return; }
    filteredPulse = motorRequestPulse = 1000;
    boatFilteredQ2 = 1500U * 4U;
    nvSave();
  }
  printModel();
}

// No list or mapping while audio is active.
#if ENABLE_MOTOR
static bool motorListFirst;
static void motorListEntry(const AVR_FatLite::Entry &e) {
  if (!(e.attr & 0x10) || !motorNameValid(e.name)) return;
  if (!motorListFirst) Serial.print(F(", "));
  motorListFirst=false;
  Serial.print(e.name);
}
static __attribute__((noinline,noclone)) void consoleMotor(char *name) {
  while (*name==' ') ++name;
  if (!*name) {
    motorListFirst=true;
    Serial.print(F("[MOTORS] "));
    bool ok=fat.list("/ENGINES",motorListEntry);
    if (!ok) Serial.print(F("SD ERR"));
    Serial.println();
    return;
  }
  char *end=name;
  while (*end && *end!=' ') { if (*end>='a' && *end<='z') *end-=32; ++end; }
  char *rest=end;
  while (*rest==' ') ++rest;
  if (*rest) { Serial.println(F("ERR")); return; }
  *end=0;
  if (!motorNameValid(name)) { Serial.println(F("ERR")); return; }
  // Only commit the name after all three WAV files validate.
  if (prepareSd(name)) {
    strcpy(Nv.Config.motor,name);
    nvSave();
    sdReady=true; sdFault=false;
    Serial.print(F("[MOTOR] ")); Serial.print(Nv.Config.motor); Serial.println(F(" saved"));
  } else {
    // Candidate preparation may have overwritten the old map; rebuild it.
    sdReady=prepareSd(Nv.Config.motor); sdFault=false;
    Serial.println(F("ERR"));
  }
}
#endif

#if ENABLE_ALARMS
static void consoleAlarm(const char *arg) {
  // ap -> display A0..A3. ap 0 1 -> A0 priority; ap 0 0 -> normal.
  if(*arg) {
    if(arg[0]!=' ' || arg[1]<'0' || arg[1]>'3' || arg[2]!=' ' ||
       (arg[3]!='0' && arg[3]!='1') || arg[4]) { Serial.println(F("ERR")); return; }
    const uint8_t bit=8>>(arg[1]-'0');
    if(arg[3]=='1') Nv.Config.AlarmPriority |= bit; else Nv.Config.AlarmPriority &= ~bit;
    nvSave();
  }
  Serial.print(F("AP A0-A3: "));
  for(uint8_t bit=8;bit;bit>>=1) Serial.print(bool(Nv.Config.AlarmPriority&bit));
  Serial.println();
}
#endif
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
      if (overflow) { overflow = false; Serial.println(F("ERR")); }
      else if (cmd[0]=='?' && !cmd[1]) {
#if ENABLE_MOTOR
        Serial.println(F("d; m [NAME]; a; v/va N; model plane/boat; q"));
#else
        Serial.println(F("d; a; v/va N; model plane/boat; q"));
#endif
#if ENABLE_ALARMS
        Serial.println(F("ap [0-3 0/1]"));
#endif
      }
      else if (cmd[0]=='d' && !cmd[1]) consoleStatus();
#if ENABLE_ALARMS
      else if (cmd[0]=='a' && cmd[1]=='p') consoleAlarm(cmd+2);
#endif
      else if (cmd[0]=='a' && !cmd[1]) listAux();
      else if (cmd[0] == 'v') consoleVolume(cmd);
      else if (cmd[0] == 'm' && (!cmd[1] || cmd[1]==' ')) {
#if ENABLE_MOTOR
        consoleMotor(cmd+1);
#else
        printMotor();
#endif
      }
      else if (!strncmp_P(cmd, PSTR("model"), 5)) consoleModel(cmd);
      else if (cmd[0]=='q' && !cmd[1]) {
        while (Serial.available() && (Serial.peek() == '\r' || Serial.peek() == '\n')) Serial.read();
        audioRun(); return;
      }
      else Serial.println(F("?"));
      Serial.print(F("> "));
    } else if (len < sizeof(cmd) - 1) cmd[len++] = c;
    else overflow = true;
  }
}

