#pragma once
#include <stdint.h>
#define MSBFIRST 1
#define SPI_MODE0 0
struct SPISettings { SPISettings(uint32_t,uint8_t,uint8_t) {} };
struct MockSPI { void begin() {} void beginTransaction(SPISettings) {} void endTransaction() {} uint8_t transfer(uint8_t); };
extern MockSPI SPI;
