#pragma once
#include <Arduino.h>
#include <SPI.h>
// Read-only SD SPI transport. Calls are blocking; never call in an I2S ISR/padding.
class AVR_SD_SPI {
public:
  enum Error : uint8_t { OK, RESET, CMD8_ERROR, INIT, OCR, BLOCKLEN, COMMAND, TOKEN, TIMEOUT, ADDRESS };
  explicit AVR_SD_SPI(uint8_t cs, uint32_t hz=4000000UL): cs_(cs), hz_(hz), ready_(false), highCapacity_(false), error_(OK) {}
  bool begin();
  bool readSector(uint32_t lba,uint8_t *dst);
  static bool readCallback(void *ctx,uint32_t lba,uint8_t *dst) { return static_cast<AVR_SD_SPI*>(ctx)->readSector(lba,dst); }
  Error error() const { return error_; }
  bool highCapacity() const { return highCapacity_; }
private:
  uint8_t cs_; uint32_t hz_; bool ready_, highCapacity_; Error error_;
  uint8_t command(uint8_t cmd,uint32_t arg);
  void release();
  bool fail(Error e) { error_=e; return false; }
};
