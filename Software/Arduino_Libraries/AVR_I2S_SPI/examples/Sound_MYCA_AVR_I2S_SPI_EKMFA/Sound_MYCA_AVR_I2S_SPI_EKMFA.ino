#include <AVR_I2S_SPI.h>
#include <AVR_FatLite.h>
#include <AVR_SD_SPI.h>
#include <AVR_SD_Stream.h>
#include <RculPWMFastRead.h>
#include <avr/pgmspace.h>
#include <EEPROM.h>
#include "AuxNames.h"

#define PROJECT_NAME "Sound_MYCA_AVR_I2S_SPI_EKMFA"
#define PROJECT_VERSION "0.4.2g-EKMFA-EXP"

// Compile-time options (0 = disabled, 1 = enabled).
// Keep callback slot cadence unchanged in all configurations.
#ifndef ENABLE_MOTOR
#define ENABLE_MOTOR 1 // 0: auxiliary only; no ENGINES folder required
#endif

#ifndef ENABLE_EKMFA
#define ENABLE_EKMFA 1 // 0: no EKMFA reception on D4
#endif

#ifndef ENABLE_EKMFA_DEBUG
#define ENABLE_EKMFA_DEBUG 0 // 1: EKMFA command count and last function in console d
#endif

#if ENABLE_EKMFA
#include <EkmfaRx.h>
#include <Misclib.h>
#ifndef EKMFA_DEFAULT_DURATIONS
#error Enable EKMFA_DEFAULT_DURATIONS in EkmfaRx.h: no EEPROM reads during I2S playback
#endif
#if defined(EKMFA_RX_DEBUG) && EKMFA_RX_DEBUG > 0
#error Disable EKMFA_RX_DEBUG in EkmfaRx.h: no Serial prints during I2S playback
#endif
#endif

#ifndef ENABLE_ALARMS
#define ENABLE_ALARMS 1 // 0: remove all alarm logic from the build
#endif

/*
#define AVR_I2S_SPI_BCLK 10
#define AVR_I2S_SPI_LRCLK 5
#define AVR_I2S_SPI_DATA 2
*/
#define SD_CS 9
#define MOTOR_DEFAULT "VAPEUR"
static AVR_SD_SPI card(SD_CS,8000000UL);
static AVR_FatLite fat(AVR_SD_SPI::readCallback,&card);
static AVR_SD_Stream stream;
static bool sdReady=false, sdFault=false;
static bool fragmentedFile=false; // latch until console d; FAT status can be overwritten by restore
static bool audioActive=false, consoleMode=false;
static bool auxPlaying=false, resumeMotor=false;
static uint8_t auxMask=0, auxPending=0, auxWanted=0;


// Fixed Pro Micro 5 V / 16 MHz pinout (ATmega32U4).
// I2S: BCLK D10, LRCLK D5, DATA D2.
// STA/IDL/STP or one priority auxiliary, sharing the same decoder.
#if !defined(__AVR_ATmega32U4__)
#error Sound_MYCA_AVR_I2S requires an ATmega32U4 Pro Micro
#endif
#define RC_MOTOR_PIN          0 // PD2 / INT2
#define EKMFA_PIN              4 // PD4 / ICP1 (Timer1)
#define RC_LED_PIN            6 // PD7
#define RC_LED_TIMEOUT_MS     500U
// Optional progressive sound volume on D1 (PD3 / INT3).
// Proportional gain: 1500=half, 2000=full; OFF <=1100, ON >=1140 us.
#define ENABLE_RC_VOLUME      1
#define RC_VOLUME_PIN         1
#define RC_VOLUME_OFF_US      1100U // Stop I2S below the active volume range
#define RC_VOLUME_ON_US       1140U // 40 us hysteresis for restart


#define CONSOLE_TIMEOUT_MS    3000UL
#define SERIAL_BAUDRATE       115200

#define MOTOR_START_THRESHOLD_US 1100
#define MOTOR_STOP_DELAY_MS 5000U

#define MOTOR_VOLUME      25
#define AUX_VOLUME        20

#if MOTOR_VOLUME > 100 || AUX_VOLUME > 100 || MOTOR_VOLUME < 0 || AUX_VOLUME < 0
#error Invalid volume
#endif

// EEPROM address 0, format v4: adds the alarm priority mask after the v3 fields.
enum ModelMode : uint8_t { MODEL_PLANE = 0, MODEL_BOAT = 1 };
static const uint16_t NV_MAGIC = 0x534D;
static const uint8_t NV_VERSION = 4;
static struct __attribute__((packed)) {
  uint16_t Magic;
  uint8_t Version;
  struct {
    uint8_t MotorVolume;
    uint8_t AuxVolume;
    uint8_t model_mode;
    char motor[9];
    uint8_t AlarmPriority;
  } Config;
} Nv;

#if ENABLE_ALARMS
// A0..A3 = PF7..PF4 = masks 8,4,2,1.
static uint8_t alarmActive=0, alarmPrevious=0;
static uint8_t alarmPending=0, alarmPlaying=0, alarmFailed=0;
static inline uint8_t priorityPending() { return alarmPending & Nv.Config.AlarmPriority; }
static void alarmInit() {
  DDRF &= 0x0F; PORTF |= 0xF0; // digital inputs with internal pull-ups
}
// One bounded port read, two matching samples for debounce. No FAT or ADC.
static void alarmTick() {
  const uint8_t raw=uint8_t(~PINF)>>4;
  if(raw==alarmPrevious && raw!=alarmActive) {
    alarmFailed &= raw;
    alarmPending &= ~(alarmActive & ~raw & Nv.Config.AlarmPriority); // cancel released priority repeats
    alarmPending |= raw & ~alarmActive;
    alarmActive=raw;
  }
  alarmPrevious=raw;
  if(priorityPending()) {
    auxPending=0; // discard EKMFA auxiliary requests while priority is waiting
    if(audioActive && !(alarmPlaying & Nv.Config.AlarmPriority)) {
      alarmPending |= alarmPlaying; // interrupted normal alarm may retry later
      I2S_SPI.requestMixedExit();
    }
  }
}
#endif

static bool motorNameValid(const char *name) {
  for (uint8_t i=0; i<9; ++i) {
    char c=name[i];
    if (!c) return i!=0;
    if (i==8 || !((c>='A' && c<='Z') || (c>='0' && c<='9') || c=='-' || c=='_')) return false;
  }
  return false;
}

static void nvDefaults() {
  Nv.Magic = NV_MAGIC;
  Nv.Version = NV_VERSION;
  Nv.Config.MotorVolume = MOTOR_VOLUME;
  Nv.Config.AuxVolume = AUX_VOLUME;
  Nv.Config.model_mode = MODEL_PLANE;
  Nv.Config.AlarmPriority = 0;
  strcpy_P(Nv.Config.motor, PSTR(MOTOR_DEFAULT));
}

static void nvLoad() {
  EEPROM.get(0, Nv);
  // Preserve v3 settings; the new priority mask defaults to zero.
  if (Nv.Magic != NV_MAGIC || (Nv.Version != 3 && Nv.Version != NV_VERSION) ||
      Nv.Config.MotorVolume > 100 || Nv.Config.AuxVolume > 100 ||
      Nv.Config.model_mode > MODEL_BOAT) nvDefaults();
  else if (!motorNameValid(Nv.Config.motor)) strcpy_P(Nv.Config.motor, PSTR(MOTOR_DEFAULT));
  if (Nv.Version == 3 || Nv.Config.AlarmPriority > 0x0F) Nv.Config.AlarmPriority = 0;
  Nv.Version = NV_VERSION;
}

static void nvSave() {
  EEPROM.put(0, Nv); // Arduino EEPROM.put updates only changed bytes.
}

RculPWMFastRead RcPwmInputMotor;
#if ENABLE_EKMFA
RculPWMFastRead RcPwmInputEkmfa;
// ============================================================================
//                              EKMFA mapping
// ============================================================================

EKMFA_FCT_MAP_TBL(MyEkmfaMap) = {
  EKMFA_FCT_POS( 1,  1, A_AREA),
  EKMFA_FCT_POS( 2,  1, D_AREA),
  EKMFA_FCT_POS( 3,  2, A_AREA),
  EKMFA_FCT_POS( 4,  2, D_AREA),
  EKMFA_FCT_POS( 5,  3, A_AREA),
  EKMFA_FCT_POS( 6,  3, D_AREA),
  EKMFA_FCT_POS( 7,  4, A_AREA),
  EKMFA_FCT_POS( 8,  4, D_AREA),
};

// Function 1..8 -> existing AUXILIAR/9_..16_ files.
static uint8_t ekmfaFunction = 0;
#if ENABLE_EKMFA_DEBUG
static uint16_t ekmfaValid = 0;
static uint8_t ekmfaLast = 0;
#endif

// Decode and dispatch in separate callback windows (I2S timing budget).
static void ekmfaTick() {
  if (!ekmfaFunction) {
    // process() consumes the normal RCUL client internally. Do not consume it here.
    ekmfaFunction = EkmfaRx.process();
    return;
  }
  const uint8_t function = ekmfaFunction;
  ekmfaFunction = 0;
  if (function > 8) return;
#if ENABLE_EKMFA_DEBUG
  ++ekmfaValid;
  ekmfaLast = function;
#endif
  uint8_t requested = uint8_t(1U << (function - 1)) & auxMask;
  if (!consoleMode && requested
#if ENABLE_ALARMS
      && !priorityPending() && !(alarmPlaying & Nv.Config.AlarmPriority)
#endif
     ) {
    // Repeating the current function stops its auxiliary (no replay).
    if (auxPlaying && (requested & auxWanted)
#if ENABLE_ALARMS
        && !alarmPlaying
#endif
       ) {
      requested &= ~auxWanted;
      I2S_SPI.requestMixedExit();
    }
    auxPending |= requested;
#if ENABLE_ALARMS
    if (alarmPlaying && requested) { // normal alarm yields to EKMFA auxiliary
      alarmPending |= alarmPlaying;
      I2S_SPI.requestMixedExit();
    }
#endif
    if (audioActive && !auxPlaying && requested) I2S_SPI.requestMixedExit();
  }
}
#else
static inline void ekmfaTick() {}
#endif // ENABLE_EKMFA
#if ENABLE_RC_VOLUME
RculPWMFastRead RcPwmInputVolume;
static uint8_t volumeScale = 0; // Q6: 0=OFF, 32=half, 64=full/default
#endif


/* Possible values to compute a shifting average in order to smooth the received pulse width */
#define AVG_WITH_4_VALUES      2
#define AVERAGE_LEVEL          AVG_WITH_4_VALUES
/* Macro for average */
#define AVERAGE(ValueToAverage,LastReceivedValue,AverageLevelInPowerOf2)  ValueToAverage=(((ValueToAverage)*((1<<(AverageLevelInPowerOf2))-1)+(LastReceivedValue))/(1<<(AverageLevelInPowerOf2)))

static uint16_t filteredPulse = 1000;
static uint16_t boatFilteredQ2 = 1500U * 4U; // raw PWM average, quarter-us units
static uint16_t motorRequestPulse = 1000;
static bool rcLedPulseSeen = false;
static bool rcLedSignal = false;
static bool inputsReady = false;

// Normalize both model types to the original 1000..2000 motor scale.
// PLANE preserves the original raw request (including the existing clamp stage).
// BOAT: 1500 -> 1000; 1000 or 2000 -> 2000 (same pitch both directions).
static uint16_t modelMotorPulse(uint16_t pulse) {
  if (Nv.Config.model_mode == MODEL_PLANE) return pulse;
  if (pulse < 1000) pulse = 1000;
  if (pulse > 2000) pulse = 2000;
  return 1000U + 2U * (pulse >= 1500 ? pulse - 1500 : 1500 - pulse);
}

static void rcTick() {
  static uint8_t stage = 0, age = 125;
  static uint16_t pulse = 1000;
  // Timeout uses callback cadence (nominal ~2.048 ms), not wall time.
  if (age < 125 && ++age == 125) {
    if (ENABLE_MOTOR) I2S_SPI.setRcToneStep(262);
    stage = 0; filteredPulse = motorRequestPulse = 1000;
    boatFilteredQ2 = 1500U * 4U;
    return;
  }
  switch (stage) {
    case 0:
      if (RcPwmInputMotor.available()) stage = 1;
      break;
    case 1:
      pulse = RcPwmInputMotor.width_us();
      if (pulse < 800 || pulse > 2200) { stage = 0; break; }
      age = 0;
      rcLedPulseSeen = true;
      if (ENABLE_MOTOR) {
        if (Nv.Config.model_mode == MODEL_PLANE) motorRequestPulse = pulse;
        stage = 2;
      } else stage = 0;
      break;
    case 2:
      if (pulse < 1000) pulse = 1000;
      if (pulse > 2000) pulse = 2000;
      // BOAT: average the raw PWM before taking its distance from neutral.
      if (Nv.Config.model_mode == MODEL_BOAT)
        AVERAGE(boatFilteredQ2, pulse * 4U, AVERAGE_LEVEL);
      stage = 3;
      break;
    case 3:
      if (Nv.Config.model_mode == MODEL_BOAT) {
        filteredPulse = modelMotorPulse((boatFilteredQ2 + 2U) >> 2);
        motorRequestPulse = filteredPulse;
      } else {
        AVERAGE(filteredPulse, pulse, AVERAGE_LEVEL);
      }
      stage = 4;
      break;
    default: {
      uint16_t d = filteredPulse > MOTOR_START_THRESHOLD_US ? filteredPulse - MOTOR_START_THRESHOLD_US : 0;
      uint16_t step = 256 + (d >> 3) + (d >> 6);
      if (filteredPulse >= 1997) step = 384; // integer average can settle 3 us below target
      if (step > 384) step = 384;
      // 8 kHz source at 7812.5 Hz I2S: Q8 ratio approximated by 131/128.
      I2S_SPI.setRcToneStep((uint16_t(step*131U)+64U)>>7);
      stage = 0;
      break;
    }
  }
}

// STA once, IDL in loop, STP once.
enum MotorState : uint8_t { MOTOR_OFF, MOTOR_STA, MOTOR_IDL, MOTOR_STP };
static MotorState motorState = MOTOR_OFF;
// Read only once per dedicated callback slot. The gain update is in another
// slot, keeping RC reception and the mixed ADPCM decoder independent.
#if ENABLE_RC_VOLUME
static uint8_t requestedVolumeScale = 0;
static void volumeReadTick() {
  // No PWM (including an unconnected D1): use configured EEPROM volumes.
  static uint8_t age = 0, transitionCount = 0;
  if (!RcPwmInputVolume.available()) {
    if (age < 32 && ++age == 32) { requestedVolumeScale = 64; transitionCount = 0; }
    return;
  }
  const uint16_t us = RcPwmInputVolume.width_us();
  if (us < 800 || us > 2200) {
    if (age < 32 && ++age == 32) { requestedVolumeScale = 64; transitionCount = 0; }
    return;
  }
  age = 0;
  // Only validate transitions into/out of OFF, not three identical gain steps.
  // A changing PWM or ISR measurement jitter must not freeze the volume.
  if (requestedVolumeScale) {
    if (us <= RC_VOLUME_OFF_US) {
      if (++transitionCount >= 3) { requestedVolumeScale = 0; transitionCount = 0; }
      return;
    }
  } else {
    if (us < RC_VOLUME_ON_US) { transitionCount = 0; return; }
    if (++transitionCount < 3) return;
  }
  transitionCount = 0;
  // Map 1000..2000 us to 0..64 without division in the RC callback.
  // OFF/ON thresholds above gate playback independently of this linear gain.
  // Quantization is approximately 16 us; endpoints and midpoint are exact.
  uint8_t next;
  if (us <= 1000) next = 0;
  else if (us >= 2000) next = 64;
  else {
    const uint16_t d = us - 1000U;
    next = uint8_t((d + (d >> 5) + 8U) >> 4);
  }
  requestedVolumeScale = next;
}
#endif
static inline bool soundEnabled() {
#if ENABLE_RC_VOLUME
  return volumeScale != 0;
#else
  return true;
#endif
}
static inline uint8_t effectiveVolume(uint8_t volume) {
#if ENABLE_RC_VOLUME
  if (volumeScale != 64) {
    // Round to the nearest integer percent, with exact halves rounded down
    // (25% at half scale still gives the original 12%).
    const uint8_t scaled = uint8_t((uint16_t(volume) * volumeScale + 31U) >> 6);
    // Do not round a nonzero configured volume down to mute while enabled.
    return (!scaled && volume && volumeScale) ? 1 : scaled;
  }
#endif
  return volume;
}
#if ENABLE_RC_VOLUME
static void volumeApplyTick() {
  if (requestedVolumeScale == volumeScale) return;
  volumeScale = requestedVolumeScale;
  if (!volumeScale) {
    motorState = MOTOR_OFF;
    if (audioActive) I2S_SPI.requestMixedExit(); // no STP: sound master OFF
  } else if (audioActive) {
    I2S_SPI.setAdpcmMixedVolumes(effectiveVolume(auxPlaying ? Nv.Config.AuxVolume : Nv.Config.MotorVolume), 0);
  }
}
#endif
static void motorTick() {
#if ENABLE_MOTOR
  static uint16_t lowSince = 0;
  static bool lowPending = false;
#endif
  const uint16_t now = (uint16_t)millis();

  // PWM presence indicator, independent of motor state and throttle.
  static uint16_t rcLedLastPulse = 0;
  if (rcLedPulseSeen) {
    rcLedPulseSeen = false;
    rcLedLastPulse = now;
    if (!rcLedSignal) {
      rcLedSignal = true;
      PORTD &= ~_BV(PD7);
    }
  } else if (rcLedSignal && (uint16_t)(now - rcLedLastPulse) >= RC_LED_TIMEOUT_MS) {
    rcLedSignal = false;
    PORTD |= _BV(PD7);
  }

#if ENABLE_MOTOR
#if ENABLE_ALARMS
  if(alarmPlaying && !(alarmPlaying & Nv.Config.AlarmPriority) && motorRequestPulse>=MOTOR_START_THRESHOLD_US) {
    alarmPending |= alarmPlaying;
    I2S_SPI.requestMixedExit();
  }
#endif
  if (!soundEnabled() || auxPlaying) { lowPending = false; return; }
  if (!audioActive) {
    lowPending=false;
    motorState=motorRequestPulse >= MOTOR_START_THRESHOLD_US ? MOTOR_STA : MOTOR_OFF;
    return;
  }
  motorState=I2S_SPI.adpcmMotorBusy()?MotorState(I2S_SPI.motorClip()+MOTOR_STA):MOTOR_OFF;
  if (motorRequestPulse >= MOTOR_START_THRESHOLD_US) {
    lowPending=false;
    if (motorState==MOTOR_IDL) stream.requestStop(false);
  } else {
    // Measure the continuous neutral interval, including during STA. Stop at
    // an IDL boundary once it reaches five seconds. Never rely on master volume.
    if (!lowPending) { lowSince=now; lowPending=true; }
    if (motorState==MOTOR_IDL && (uint16_t)(now-lowSince)>=MOTOR_STOP_DELAY_MS)
      stream.requestStop(true);
  }
#endif
}

static void printMotor();
static void printSdStatus();
void consoleBegin();
static bool initInputs();
void consolePoll();
bool consoleWait();
void audioRun();
static void startPlayback();
static void audioTick();
static void listAux();
static void scanAux();
void loop();

// Audio OFF only. Rebuild all physical sector maps before any playback.
static __attribute__((noinline,noclone)) bool prepareSd(const char *motor) {
#if ENABLE_MOTOR
  AVR_FatLite::File f; AVR_FatLite::Wav w;
  char path[26]; // /ENGINES/ + 8 + / + STA.WAV + NUL
  strcpy_P(path,PSTR("/ENGINES/"));
  char *end=path+9;
  while (*motor) *end++=*motor++;
  *end++='/';
  for (uint8_t i=0; i<3; ++i) {
    strcpy_P(end, i==0 ? PSTR("STA.WAV") : i==1 ? PSTR("IDL.WAV") : PSTR("STP.WAV"));
    if(!fat.open(path,f) || !fat.wavIma8k(f,w)) return false;
    if(!stream.prepare(fat,f,w,card,AVR_SD_Stream::Clip(i))) {
      if(stream.error()==AVR_SD_Stream::FRAGMENTED) fragmentedFile=true;
      return false;
    }
  }
#else
  (void)motor; // AUX-only: no engine files or motor map are required.
#endif
  return true;
}
void setup() {
  TWCR = 0; // Keep TWI disabled: D2 is I2S DATA.
  nvLoad();
#if ENABLE_ALARMS
  alarmInit();
#endif
  I2S_SPI.initTimingDebug();
  PORTD |= _BV(PD7); DDRD |= _BV(PD7);
  Serial.begin(SERIAL_BAUDRATE);
  initInputs();
#if ENABLE_EKMFA
  // Default nominal durations: 200 / 50 / 50 / 250 ms (RC Navy library).
  // MapSize counts three-byte entries, not bytes.
  EkmfaRx.begin(&RcPwmInputEkmfa, RCUL_NO_CH, TBL_AND_ITEM_NB(MyEkmfaMap));
#endif
  PORTB |= _BV(PB4); DDRB |= _BV(PB4);
  if(card.begin() && fat.mount()) { sdReady=prepareSd(Nv.Config.motor); scanAux(); }
  if (consoleWait()) { consoleBegin(); return; }
  audioRun();
}

// Initialize RC inputs once, including when starting in console mode.
static bool initInputs() {
  if (!inputsReady) {
    if (RcPwmInputMotor.attach(RC_MOTOR_PIN) < 0
#if ENABLE_EKMFA
        || RcPwmInputEkmfa.attach(EKMFA_PIN) < 0
#endif
       ) { Serial.println(F("RC attach ERR")); return false; }
#if ENABLE_RC_VOLUME
    if (RcPwmInputVolume.attach(RC_VOLUME_PIN, 800, 2200) < 0) { Serial.println(F("RC attach ERR")); return false; }
#endif
    inputsReady = true;
  }
  return inputsReady;
}

void audioRun() {
  if (!inputsReady) { consoleBegin(); return; }
  printMotor();
  printSdStatus();
#if ENABLE_EKMFA
  // Discard a partial or queued command from the console/boot wait.
  ekmfaFunction = 0;
  EkmfaRx.reassignRculSrc(&RcPwmInputEkmfa, RCUL_NO_CH);
#endif
  consoleMode = false;
  Serial.println(F("Standby"));
}

// Scan once with I2S stopped. No FAT traversal inside the audio callback.
static char auxName[13];
static bool auxListing=false, auxFirst=false;
static void auxEntry(const AVR_FatLite::Entry &e) {
  const uint8_t bit=auxFileBit(e.name,e.attr);
  if(!bit) return;
  if(auxListing && !(auxMask&bit)) {
    if(!auxFirst) Serial.print(F(", "));
    auxFirst=false; Serial.print(e.name);
  }
  auxMask|=bit;
  if(bit==auxWanted && !auxName[0]) strcpy(auxName,e.name);
}
static void scanAux() {
  auxMask=0; auxWanted=0;
  fat.list("/AUXILIAR",auxEntry);
}
static void listAux() {
  auxListing=true; auxFirst=true;
  Serial.print(F("[AUX] "));
  scanAux(); Serial.println(); auxListing=false;
}
static bool prepareOneShot(const char *path);
static bool prepareAux() {
  // Lowest numbered pending button first. One playback per EKMFA command.
  auxWanted=auxPending & uint8_t(-auxPending);
  auxPending &= ~auxWanted; auxName[0]=0;
  if(!fat.list("/AUXILIAR",auxEntry) || !auxName[0]) return false;
  char path[23]; strcpy_P(path,PSTR("/AUXILIAR/")); strcpy(path+10,auxName);
  return prepareOneShot(path);
}
static bool prepareOneShot(const char *path) {
  AVR_FatLite::File f; AVR_FatLite::Wav w;
  if(!fat.open(path,f) || !fat.wavIma8k(f,w)) return false;
  if(stream.prepare(fat,f,w,card,AVR_SD_Stream::AUX)) return true;
  if(stream.error()==AVR_SD_Stream::FRAGMENTED) fragmentedFile=true;
  return false;
}
#if ENABLE_ALARMS
// Priority always wins. Normal alarms wait for both motor and EKMFA auxiliaries.
static uint8_t alarmChoice() {
  uint8_t mask=priorityPending();
  if(!mask && !auxPending && (!ENABLE_MOTOR || motorRequestPulse<MOTOR_START_THRESHOLD_US)) mask=alarmPending;
  for(uint8_t bit=8;bit;bit>>=1) if(mask&bit) return bit;
  return 0;
}
// Refill only when the priority queue is empty, so all held alarms get a turn.
static void alarmRefill() {
  if(!priorityPending()) alarmPending |= alarmActive & Nv.Config.AlarmPriority & ~alarmFailed;
}
static bool prepareAlarm(uint8_t bit) {
  char path[15]; strcpy_P(path,PSTR("/ALARMS/A0.WAV"));
  while(bit!=8) { ++path[9]; bit<<=1; }
  return prepareOneShot(path);
}
#endif
static void startPlayback() {
  if (!sdReady || sdFault) return;
#if ENABLE_ALARMS
  alarmPlaying=alarmChoice();
  alarmPending &= ~alarmPlaying;
  if(alarmPlaying & Nv.Config.AlarmPriority) auxPending=0;
  const bool auxiliary=alarmPlaying || auxPending;
#else
  const bool auxiliary=auxPending!=0;
#endif
  if (!ENABLE_MOTOR && !auxiliary) return;
  if(auxiliary && !(
#if ENABLE_ALARMS
       alarmPlaying ? prepareAlarm(alarmPlaying) :
#endif
       prepareAux())) {
#if ENABLE_ALARMS
    alarmFailed |= alarmPlaying; alarmPlaying=0;
#endif
    sdReady=prepareSd(Nv.Config.motor); return;
  }
  auxPlaying=auxiliary;
  const bool resume=!auxiliary && resumeMotor;
  if(!auxiliary) resumeMotor=false;
  if (!stream.start(resume)) { sdFault=true; motorState=MOTOR_OFF; }
  else if (!I2S_SPI.begin(7812)) { stream.stop(); consoleBegin(); }
  else {
    if (I2S_SPI.serviceUSB()) Serial.flush();
    audioActive=true;
    I2S_SPI.suspendUSB();
    I2S_SPI.playAdpcmSd(stream, effectiveVolume(auxiliary?Nv.Config.AuxVolume:Nv.Config.MotorVolume), audioTick);
    I2S_SPI.end();
    stream.stop();
    if(stream.error()!=AVR_SD_Stream::OK) sdFault=true;
    if(ENABLE_MOTOR && !auxiliary && (auxPending
#if ENABLE_ALARMS
        || priorityPending()
#endif
       ) && soundEnabled() && motorRequestPulse>=MOTOR_START_THRESHOLD_US) resumeMotor=true;
    audioActive=false; motorState=MOTOR_OFF;
    I2S_SPI.resumeUSBAsync();
  }
#if ENABLE_ALARMS
  // Repeat a priority alarm while its contact remains grounded; no replay on
  // file/stream failure. Releasing it allows the current clip to finish.
  if(sdFault) { alarmFailed |= alarmPlaying; alarmPending &= ~alarmPlaying; }
  alarmPlaying=0;
#endif
  if(auxiliary) { sdReady=prepareSd(Nv.Config.motor); sdFault=!sdReady; }
  auxPlaying=false;
  if(!soundEnabled() || motorRequestPulse<MOTOR_START_THRESHOLD_US) resumeMotor=false;
}

// Same RC cadence in standby and in audio; only bounded RC work in callback.
static __attribute__((noinline,noclone)) void audioTick() {
  static uint8_t slot=0;
  if (!(slot & 1)) rcTick();
  else if (slot==1) {
    motorTick();
  }
#if ENABLE_RC_VOLUME
  else if (slot==5) volumeReadTick();
  else if (slot==7) volumeApplyTick();
#endif
#if ENABLE_ALARMS
  else if (slot==15) alarmTick(); // replace one EKMFA slot, not extra audio work
#endif
  else ekmfaTick();
  slot=(slot+1)&15;
}

void loop() {
  if (consoleMode) {
    if (inputsReady) ekmfaTick();
    if (I2S_SPI.serviceUSB()) consolePoll();
    return;
  }
  if (!audioActive) {
    if (!inputsReady) return;
    if (I2S_SPI.serviceUSB() && Serial.available()) {
      int c=Serial.read();
      if (c=='\r' || c=='\n') { consoleBegin(); return; }
    }
    // Approximate the audio callback cadence while the clocks are stopped.
    static uint32_t last=0;
    uint32_t now=micros();
    if (now-last<1024UL) return;
    last=now;
  }
  audioTick();
  if (!audioActive && sdFault && (!ENABLE_MOTOR || motorRequestPulse<MOTOR_START_THRESHOLD_US)) { sdFault=false; motorState=MOTOR_OFF; }
  if (!audioActive && !soundEnabled()) {
    auxPending=0;
#if ENABLE_ALARMS
    alarmPending=0;
#endif
  }
#if ENABLE_ALARMS
  // A priority contact already low when master sound is re-enabled is valid.
  if(!audioActive && soundEnabled()) alarmRefill();
#endif
  if (!audioActive && sdReady && !sdFault && soundEnabled() && (auxPending || (ENABLE_MOTOR && motorState==MOTOR_STA)
#if ENABLE_ALARMS
      || alarmChoice()
#endif
      )) startPlayback();
}
