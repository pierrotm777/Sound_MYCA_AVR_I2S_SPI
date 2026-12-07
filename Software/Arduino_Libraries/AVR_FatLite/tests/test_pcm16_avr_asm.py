#!/usr/bin/env python3
# Compile the production inline assembly in isolation, using fixed ATmega32U4 register addresses.
# No Arduino core, linking, execution or real-time measurements.
from pathlib import Path
import subprocess, tempfile
r=Path(__file__).resolve().parents[2];s=(r/'AVR_I2S_SPI/src/AVR_I2S_SPI.cpp').read_text(); gain=s[s.index('static inline __attribute__((always_inline)) int16_t scalePcm16'):s.index('#else\n// Signed high byte times Q8 gain')]; start=s.index('  asm volatile(\n    "1: sbis'); end=s.index('  mixMotorRequested=mixMotorRunning=false;',start); asm=s[start:end]; pre='''typedef unsigned char uint8_t; typedef signed char int8_t; typedef unsigned short uint16_t; typedef short int16_t; typedef long int32_t;
#define AVR_I2S_SPI_TIMING_DEBUG 0
#define USE_TIMER2 0
#define _SFR_IO_ADDR(x) (x)
#define _SFR_MEM_ADDR(x) (x)
#define TIFR0 0x15
#define TOV0 0
#define TIFR1 0x16
#define ICF1 5
#define EIFR 0x1c
#define EIMSK 0x1d
#define TCNT3 0x94
#define WS_REG 0x06
#define WS_BIT 6
#define PINB 3
#define CLK_BIT 6
#define DATA_PORT 0x0b
#define DATA_BIT 1
#define DATA_REFRESH "in %[shadow], %[port]\\n\\t"
#define MIX_WORK_HIGH "nop\\n\\t" "nop\\n\\t"
#define MIX_WORK_LOW "nop\\n\\t" "nop\\n\\t"
#if AVR_I2S_SPI_PCM16
using AudioSample=uint16_t;
#else
using AudioSample=uint8_t;
#endif
'''; code=pre+gain+'''\nint16_t testGain(int16_t p,uint16_t g){return scalePcm16(p,g);}\nvoid testSerializer(AudioSample sample, uint8_t shadow) {uint8_t work,stop;\n'''+asm+'}\n'
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'serializer.cpp';p.write_text(code)
 for mode in (0,1):
  subprocess.run(['clang++','--target=avr','-mmcu=atmega32u4','-Os','-std=c++11',f'-DAVR_I2S_SPI_PCM16={mode}','-c',str(p),'-o',str(Path(d)/f'serializer_{mode}.o')],check=True)
  print('PASS: isolated production serializer and gain compile to AVR object, mode',mode)
