#pragma once
#include <Arduino.h>
// Optional timing marker on D7 (ATmega32U4): RC callback / ADPCM work.
// Disabled for normal operation. Two-cycle placeholders preserve I2S timing.
#define AVR_I2S_SPI_TIMING_DEBUG 0
#define AVR_I2S_SPI_VERSION "0.4.2"
class AVR_SD_Stream;
// Experimental 16 useful PCM bits in 32-bit I2S slots. Set to 0 to
// restore the V0.4.1 serializer, clock and 8-bit gain for A/B tests.
#ifndef AVR_I2S_SPI_PCM16
#define AVR_I2S_SPI_PCM16 1
#endif
// Legacy 8-bit rounded gain (only used when PCM16 is disabled).
#define AVR_I2S_SPI_MOTOR_PRECISE_GAIN 1
// Optimized ADPCM decoder (preserve the validated lookup).
#define AVR_I2S_SPI_MIX_FAST_DECODE 1
#if F_CPU != 16000000UL
#error AVR_I2S_SPI requires a 16 MHz AVR
#endif
#if !defined(__AVR_ATmega32U4__)
#error AVR_I2S_SPI SD playback requires ATmega32U4
#endif
#define AVR_I2S_SPI_BCLK 10
#define AVR_I2S_SPI_LRCLK 5
#define AVR_I2S_SPI_DATA 2
class AVR_I2S_SPI {
public:
  // 7812 selects 7812.5 Hz; 15625 selects 15625 Hz.
  bool begin(uint32_t rate = 15625, uint8_t bits = 16);
  void end();
  // D7 timing marker (only when enabled above).
  static inline __attribute__((always_inline)) void initTimingDebug() {
#if defined(__AVR_ATmega32U4__) && AVR_I2S_SPI_TIMING_DEBUG
    DDRE |= _BV(PE6); PORTE &= ~_BV(PE6);
#endif
  }
  // Native USB on ATmega32U4 only. Call outside the audio reader.
  static void suspendUSB();
  static void resumeUSB();
  // Deferred reconnect: service from the foreground only, never from audio.
  static void resumeUSBAsync();
  static bool serviceUSB();
  // Read after playback stops; 16-bit counters wrap at 65536.
  uint16_t rcLateCount() const;
  // Source prepared and prefilled before begin(); returns on stop or SD fault.
  void playAdpcmSd(AVR_SD_Stream &source, uint8_t volume, void (*tick)());
  bool adpcmAuxBusy() const; // false until SD auxiliary playback is implemented
  bool adpcmMotorBusy() const;
  uint8_t motorClip() const; // 0=STA, 1=IDL, 2=STP
  void requestMixedExit();
  void setAdpcmMotorEnabled(bool enabled);
#if defined(__AVR_ATmega32U4__)
  // Update motor gain in the audio callback (0..100%); aux reserved.
  void setAdpcmMixedVolumes(uint8_t motor, uint8_t aux);
#endif
  void setRcToneStep(uint16_t step); // call only from the audio callback
  uint32_t getSampleRate() const { return running ? sampleRate : 0; }
  uint8_t getBclkPin() const { return AVR_I2S_SPI_BCLK; }
  uint8_t getLrclkPin() const { return AVR_I2S_SPI_LRCLK; }
  uint8_t getDataPin() const { return AVR_I2S_SPI_DATA; }
private:
  uint32_t sampleRate = 15625; // 7812 denotes 7812.5 Hz
  bool running = false;
};
extern AVR_I2S_SPI I2S_SPI;
