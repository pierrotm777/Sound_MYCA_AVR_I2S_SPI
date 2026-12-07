#pragma once
#include <Arduino.h>
#include "AVR_FatLite.h"
#include "AVR_SD_SPI.h"
// Read-only STA / IDL loop / STP sequence. Pro Micro, CS=D9/PB5, 8 MHz hardware SPI.
// FAT mapping and all blocking operations take place before I2S starts.
class AVR_SD_Stream {
public:
  enum Error : uint8_t { OK, BAD_WAV, TOO_LONG, MAP, CARD, RESPONSE, TOKEN, TIMEOUT, EMPTY, FRAGMENTED };
  enum Clip : uint8_t { STA, IDL, STP, AUX };
  bool prepare(AVR_FatLite &fat, AVR_FatLite::File &file, const AVR_FatLite::Wav &wav, AVR_SD_SPI &card, Clip clip=IDL);
  void requestStop(bool stop) { stopRequested_=stop; }
  Clip firstClip() const { return firstClip_; }
  Clip nextClip(Clip current) const {
    if(current==STA) return IDL;
    return stopQueued_ && tail_==stopAt_ ? STP : IDL;
  }
  bool start(bool resumeIdl=false); // prefill with audio stopped
  void stop(); // audio stopped; release SPI and finish outstanding data
  void pump(); // bounded work: at most two SPI byte transfers, no FAT, no millis
  inline uint8_t available() const { return uint8_t(head_-tail_); }
  inline uint8_t pop() { return ring_[tail_++]; }
  inline uint16_t blocks(Clip clip=IDL) const { return clips_[clip==AUX?STP:clip].blocks; }
  inline uint16_t lastBlockSamples(Clip clip=IDL) const { return clips_[clip==AUX?STP:clip].lastSamples; }
  // Metadata accessor only; no 32-bit sample arithmetic in the audio path.
  inline uint32_t samples(Clip clip=IDL) const {
    const uint16_t n=blocks(clip);
    return n ? (uint32_t(n)-1)*2041UL+lastBlockSamples(clip) : 0;
  }
  inline uint16_t samplesPerBlock(Clip =IDL) const { return 2041; }
  inline Error error() const { return error_; }
  inline void underrun() { error_=EMPTY; }
  // Instrumentation for host tests only; no counters in the production AVR build.
#if defined(AVR_SD_STREAM_HOST_TEST)
  uint8_t minFill() const { return minFill_; }
  inline void noteFill() { const uint8_t n=available(); if(n<minFill_) minFill_=n; }
  uint16_t sectorsRead() const { return sectorsRead_; }
#endif
private:
  enum State : uint8_t { SELECT, COMMAND, R1, WAIT_TOKEN, DATA, CRC1, CRC2, RELEASE, NEXT, DONE };
  struct ClipInfo { uint32_t firstLba; uint16_t sectorCount, blocks, lastSamples, firstOffset, lastLimit; };
  ClipInfo clips_[3] = {};
  uint32_t lba_=0;
  uint16_t remaining_=0;
  Clip producer_=IDL, nextProducer_=IDL, firstClip_=IDL;
  bool stopRequested_=false, stopQueued_=false;
  bool lastSector_=false;
  uint8_t stopAt_=0;
  uint8_t ring_[256];
  uint8_t head_=0, tail_=0, commandIndex_=0;
  uint16_t offset_=0, limit_=0, skip_=0, waits_=0;
#if defined(AVR_SD_STREAM_HOST_TEST)
  uint8_t minFill_=255;
  uint16_t sectorsRead_=0;
#endif
  uint8_t cmd_[6];
  State state_=SELECT;
  Error error_=BAD_WAV;
  bool active_=false, prepared_=false;
  void nextByte();
  void chooseNext();
  bool firstSector() const { return remaining_==clips_[producer_].sectorCount; }
  bool lastSector() const { return remaining_==1; }
  static inline uint8_t xfer(uint8_t v=0xff) {
    #if defined(__AVR_ATmega32U4__)
    SPDR=v;
    // At 8 MHz the hardware transfer itself is 16 CPU cycles.
    // No wait for the SD card's response here: one byte only.
    while(!(SPSR&_BV(SPIF))) {}
    return SPDR;
    #else
    return SPI.transfer(v);
    #endif
  }
};
