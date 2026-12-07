#!/usr/bin/env python3
'''Test production interpolation and phase/advance path; no hardware timing simulation.'''
from pathlib import Path
import subprocess, tempfile
r=Path(__file__).resolve().parents[2]
s=(r/'AVR_I2S_SPI/src/AVR_I2S_SPI.cpp').read_text()
helper=s[s.index('static inline __attribute__((always_inline)) int16_t interpolatePcm16'):s.index('#endif\n\nstatic uint16_t sdBlocksLeft')]
advance=s[s.index('static AVR_SD_Stream *sdSource;'):s.index('uint8_t AVR_I2S_SPI::motorClip()')]
pre=r'''#include <stdint.h>
#include <cassert>
#include <cstdio>
#include <vector>
#define AVR_I2S_SPI_PCM16 1
#ifndef AVR_I2S_SPI_INTERPOLATE
#define AVR_I2S_SPI_INTERPOLATE 1
#endif
struct AVR_SD_Stream {
  enum Clip {STA,IDL,STP,AUX}; enum Error {OK,EMPTY};
  std::vector<uint8_t> data; unsigned pos=0; Error err=OK;
  Clip nextClip(Clip c) { return c; }
  uint16_t blocks(Clip) { return 1; }
  uint16_t lastBlockSamples(Clip) { return 2041; }
  unsigned available() { return data.size()-pos; }
  uint8_t pop() { assert(available()); return data[pos++]; }
  void pump() {} Error error() { return err; } void underrun() { err=EMPTY; }
};
static int16_t imaPredictor; static uint8_t imaIndex,imaFraction;
static uint16_t avr_i2s_spi_rc_step;
static bool mixMotorRequested,mixMotorRunning; static uint8_t avr_i2s_spi_mix_exit;
static uint16_t avr_i2s_spi_ima_sample;
static void mixMotorOutput(int16_t p) { avr_i2s_spi_ima_sample=uint16_t(p); }
// Deliberately nonzero predictor steps to test adjacency independently of IMA math.
static void mixDecode(uint8_t c,int16_t& p,uint8_t&) { assert(c==1); p+=19; }
'''
code=pre+advance+r'''
static int16_t ref(int16_t a,int16_t b,unsigned f) {
  return int16_t(int32_t(a)+(int32_t(b)-a)*int32_t(f)/256);
}
#if AVR_I2S_SPI_INTERPOLATE
static uint16_t byteModel(uint16_t d,uint8_t f){
  uint16_t lo=uint16_t(uint8_t(d))*f,hi=uint16_t(d>>8)*f;
  return uint16_t(hi+(lo>>8));
}
#endif
static void run(uint16_t step, bool finite) {
  AVR_SD_Stream stream; stream.data={0,128,0,0}; stream.data.resize(1024,0x11);
  sdSource=&stream;sdClip=finite?AVR_SD_Stream::STP:AVR_SD_Stream::IDL;
  sdBlocksLeft=1;sdLastBlockSamples=2041;sdBlockLeft=0;sdHigh=0;
  imaFraction=0;avr_i2s_spi_rc_step=step;mixMotorRequested=mixMotorRunning=true;avr_i2s_spi_mix_exit=0;
  assert(sdAdvance()); assert(imaPredictor==-32768);
  uint32_t phase=0;unsigned n=0;
  while(n<1000 || finite) {
    if(finite && (phase>>8)>=2040) {avr_i2s_spi_sd_next();assert(avr_i2s_spi_mix_exit);break;}
    phase+=finite?262:step;++n;
    avr_i2s_spi_sd_next();assert(!avr_i2s_spi_mix_exit);
    unsigned idx=phase>>8;if(idx>2040)idx=2040;
    int16_t curr=-32768+19*int32_t(idx);
    assert(imaPredictor==curr);assert(sdBlockLeft==2040-idx);
    assert(stream.pos==4+(idx+1)/2);
    int16_t expected=curr;
#if AVR_I2S_SPI_INTERPOLATE
    if(!finite || idx<2040)expected=ref(curr-19,curr,phase&255);
#endif
    assert(int16_t(avr_i2s_spi_ima_sample)==expected);
  }
  assert(stream.error()==AVR_SD_Stream::OK);
}
int main(){
#if AVR_I2S_SPI_INTERPOLATE
  for(unsigned d=0;d<65536;++d)for(unsigned f=0;f<256;++f)
    assert(byteModel(d,f)==(uint32_t(d)*f>>8));
  const int16_t edge[]={-32768,-32767,-30000,-256,-1,0,1,255,256,30000,32766,32767};
  for(int16_t a:edge)for(int16_t b:edge)for(unsigned f=0;f<256;++f)
    assert(interpolatePcm16(a,b,f)==ref(a,b,f));
  uint32_t seed=12345678;
  for(unsigned i=0;i<1000000;++i){seed=1664525U*seed+1013904223U;int16_t a=seed>>16,b=seed;uint8_t f=seed>>24;assert(interpolatePcm16(a,b,f)==ref(a,b,f));}
#endif
  for(unsigned step=262;step<=393;++step)run(step,false);
  run(262,true); printf("PASS interpolation=%d: arithmetic, all motor steps, double advance, SD consumption and final sample\n",AVR_I2S_SPI_INTERPOLATE);
}
'''
with tempfile.TemporaryDirectory() as d:
 d=Path(d);p=d/'test.cpp';p.write_text(code)
 for mode in (0,1):
  exe=d/'test';subprocess.run(['g++','-std=c++11','-O2',f'-DAVR_I2S_SPI_INTERPOLATE={mode}',str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
 p=d/'avr.cpp';p.write_text('typedef unsigned char uint8_t; typedef unsigned short uint16_t; typedef short int16_t; typedef unsigned long uint32_t;\n'+helper+'\nint16_t test(int16_t a,int16_t b,uint8_t f){return interpolatePcm16(a,b,f);}\n')
 subprocess.run(['clang++','--target=avr','-mmcu=atmega32u4','-Os','-std=c++11','-c',str(p),'-o',str(d/'avr.o')],check=True)
 print('PASS: production interpolation assembly compiles in isolation for ATmega32U4')
