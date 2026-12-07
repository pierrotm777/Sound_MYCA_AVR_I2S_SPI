#!/usr/bin/env python3
'''Exhaustive PCM16 arithmetic test and AVR byte-multiply model; not a timing test.'''
from pathlib import Path
import subprocess, tempfile
r=Path(__file__).resolve().parents[2]
s=(r/'AVR_I2S_SPI/src/AVR_I2S_SPI.cpp').read_text()
gain=s[s.index('static inline __attribute__((always_inline)) int16_t scalePcm16'):s.index('#else\n// Signed high byte times Q8 gain')]
code='''#include <stdint.h>
#include <cassert>
#include <cstdio>
'''+gain+'''
static int16_t modelAvr(int16_t p, uint16_t g) {
  if(g==256) return p;
  uint16_t lowProduct=uint16_t(uint8_t(p))*g;
  int16_t highProduct=int16_t(int8_t(uint16_t(p)>>8))*int16_t(g);
  uint16_t sumLow=uint8_t(highProduct)+(lowProduct>>8);
  uint8_t high=uint8_t(uint16_t(highProduct)>>8)+uint8_t(sumLow>>8);
  return int16_t((uint16_t(high)<<8)|uint8_t(sumLow));
}
int main(){
  for(int p=-32768;p<=32767;++p) for(unsigned g=0;g<=256;++g){
    int32_t product=int32_t(p)*g;
    int32_t expected=product/256;
    if(product<0 && product%256) --expected;
    assert(scalePcm16(int16_t(p),g)==expected);
    assert(modelAvr(int16_t(p),g)==expected);
  }
  puts("PASS: all 16,842,752 signed sample/gain pairs, zero/unity, AVR byte arithmetic");
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'pcm.cpp';p.write_text(code);exe=Path(d)/'pcm'
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror',str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
