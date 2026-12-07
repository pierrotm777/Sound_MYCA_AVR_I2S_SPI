#!/usr/bin/env python3
"""Compile the two actual sketch tabs against mocked hardware, then test all build modes.
No AVR timing or binary-size measurement; no physical SD or I2S output.
"""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[2]
sk=root/'AVR_I2S_SPI/examples/Sound_MYCA_AVR_I2S_SPI'
headers={
'Arduino.h':r'''#pragma once
#include <stdint.h>
#include <string.h>
#define F(x) x
#define _BV(n) (1U<<(n))
#define PD7 7
#define PB4 4
#define SPIF 7
#define HEX 16
extern uint8_t TWCR,PORTD,DDRD,PORTB,DDRB,SPDR,SPSR;
uint32_t millis(); uint32_t micros();
struct SerialMock { void begin(unsigned long) {} operator bool() const {return true;} int available(){return 0;} int read(){return -1;} int peek(){return -1;} void flush(){} template<typename... T> void print(T...){} template<typename... T> void println(T...){} }; extern SerialMock Serial;
''',
'SPI.h':'#pragma once\n',
'avr/pgmspace.h':r'''#pragma once
#include <string.h>
#define PSTR(x) x
#define strcpy_P strcpy
#define strcmp_P strcmp
#define strncmp_P strncmp
''',
'EEPROM.h':r'''#pragma once
#include <string.h>
struct EEPROMMock { template<class T> void get(int,T &v){memset(&v,0,sizeof v);} template<class T> void put(int,const T&){} }; extern EEPROMMock EEPROM;
''',
'RculPWMFastRead.h':r'''#pragma once
#include <stdint.h>
extern uint8_t attachedMask;
class RculPWMFastRead { public: bool ready=false; uint16_t width=1500; int attach(uint8_t pin,uint16_t=0,uint16_t=0){attachedMask|=1U<<pin;return 0;} bool available(){bool r=ready;ready=false;return r;} bool isSynchro(uint8_t){return available();} uint16_t width_us(){return width;} };
''',
'RculRxSerialFast.h':r'''#pragma once
#include <stdint.h>
#include <string.h>
#define RC_RX_SERIAL_NO_FILTER 0
class RculRxSerialFast { public: uint8_t data[3]={}; RculRxSerialFast(RculPWMFastRead*,int,int,int){} uint8_t msgAvailable(char *p,unsigned n){if(n<3)return 0;memcpy(p,data,3);return 3;} };
'''}
mock=r'''
#include <cassert>
#include <cstdio>
uint8_t TWCR,PORTD,DDRD,PORTB,DDRB,SPDR,SPSR,attachedMask;
SerialMock Serial; EEPROMMock EEPROM; AVR_I2S_SPI I2S_SPI;
uint32_t millis(){static uint32_t t=0;return ++t;} uint32_t micros(){return millis()*1024UL;}
static bool enginesPresent=true,auxValid=true,playingAux=false;
static unsigned engineOpens=0,auxOpens=0,plays=0,exits=0;
static bool lastResume=false;
bool AVR_SD_SPI::begin(){return true;} bool AVR_SD_SPI::readSector(uint32_t,uint8_t*){return true;}
bool AVR_FatLite::mount(){return true;}
bool AVR_FatLite::open(const char* p,File&){if(!strncmp(p,"/ENGINES/",9)){++engineOpens;return enginesPresent;} ++auxOpens;return auxValid;}
bool AVR_FatLite::wavIma8k(File&,Wav&){return true;}
bool AVR_FatLite::list(const char* p,Visitor v){if(strcmp(p,"/AUXILIAR"))return false;Entry e={"9_TEST.WAV",0,0,0};v(e);return true;}
bool AVR_SD_Stream::prepare(AVR_FatLite&,AVR_FatLite::File&,const AVR_FatLite::Wav&,AVR_SD_SPI&,Clip c){playingAux=c==AUX;error_=OK;return true;}
bool AVR_SD_Stream::start(bool resume){lastResume=resume;error_=OK;return true;} void AVR_SD_Stream::stop(){}
bool AVR_I2S_SPI::begin(uint32_t,uint8_t){return true;} void AVR_I2S_SPI::end(){} bool AVR_I2S_SPI::serviceUSB(){return true;} void AVR_I2S_SPI::suspendUSB(){} void AVR_I2S_SPI::resumeUSBAsync(){} uint16_t AVR_I2S_SPI::rcLateCount()const{return 0;} bool AVR_I2S_SPI::adpcmMotorBusy()const{return true;} uint8_t AVR_I2S_SPI::motorClip()const{return 1;} void AVR_I2S_SPI::requestMixedExit(){++exits;} void AVR_I2S_SPI::setAdpcmMixedVolumes(uint8_t,uint8_t){} void AVR_I2S_SPI::setRcToneStep(uint16_t){}
static bool injectPreempt=false;
#if ENABLE_RCUL
static void send(uint8_t state){MyRcRxSerial.data[0]=state;MyRcRxSerial.data[1]=0;MyRcRxSerial.data[2]=state^0x55;RcPwmInputRcul.ready=true;rculTick();rculTick();}
#endif
void AVR_I2S_SPI::playAdpcmSd(AVR_SD_Stream&,uint8_t,void(*)()){
 ++plays;
#if ENABLE_RCUL
 if(injectPreempt){send(0);send(1);}
#endif
}
int main(){
 enginesPresent=ENABLE_MOTOR; setup(); assert(sdReady&&inputsReady); assert(engineOpens==(ENABLE_MOTOR?3:0)); assert(bool(attachedMask&16)==bool(ENABLE_RCUL)); assert(attachedMask&2);
 volumeScale=64; motorRequestPulse=1600; motorTick(); assert(motorState==(ENABLE_MOTOR?MOTOR_STA:MOTOR_OFF));
 if(ENABLE_MOTOR){startPlayback();assert(plays==1&&!playingAux);}else{startPlayback();assert(!plays);}
#if ENABLE_RCUL
 send(1); assert(auxPending==1); send(1);assert(auxPending==1);
 unsigned before=plays;startPlayback(); assert(plays==before+1);assert(!auxPending&&!auxPlaying&&sdReady&&!sdFault);assert(auxOpens==1);assert(!resumeMotor);
 // No engine files required, including after auxiliary failure and a subsequent retry.
 if(!ENABLE_MOTOR){assert(!engineOpens);auxValid=false;send(0);send(1);startPlayback();assert(sdReady&&!auxPlaying&&!engineOpens);auxValid=true;send(0);send(1);startPlayback();assert(plays==before+2&&!engineOpens);}
 // Real RCUL logic: second rising edge stops the current auxiliary, not replay.
 send(0);auxPlaying=audioActive=true;auxWanted=1;unsigned old=exits;send(1);assert(!auxPending&&exits==old+1);auxPlaying=audioActive=false;
 if(ENABLE_MOTOR){send(0);injectPreempt=true;startPlayback();injectPreempt=false;assert(auxPending==1&&resumeMotor);startPlayback();assert(resumeMotor&&!auxPending);startPlayback();assert(lastResume&&!resumeMotor);}
#else
 assert(!auxPending&&!auxOpens);
#endif
 // The master volume still stops audio in all modes.
 audioActive=true;requestedVolumeScale=0;unsigned old2=exits;volumeApplyTick();assert(!soundEnabled()&&exits==old2+1);audioActive=false;
 printf("PASS motor=%d RCUL=%d debug=%d\n",ENABLE_MOTOR,ENABLE_RCUL,ENABLE_RCUL_DEBUG);
}
'''
with tempfile.TemporaryDirectory() as d:
 d=Path(d)
 for name,content in headers.items():
  p=d/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(content)
 p=d/'test.cpp';p.write_text((sk/'Sound_MYCA_AVR_I2S_SPI.ino').read_text()+'\n'+(sk/'Serial_Cmd.ino').read_text()+'\n'+mock)
 for m in (0,1):
  for r in (0,1):
   for dbg in (0,1):
    exe=d/'test';subprocess.run(['g++','-std=c++11','-Os','-D__AVR_ATmega32U4__','-DF_CPU=16000000UL',f'-DENABLE_MOTOR={m}',f'-DENABLE_RCUL={r}',f'-DENABLE_RCUL_DEBUG={dbg}', '-I'+str(d),'-I'+str(sk),'-I'+str(root/'AVR_I2S_SPI/src'),'-I'+str(root/'AVR_FatLite/src'),str(p),'-o',str(exe)],check=True);subprocess.run([str(exe)],check=True)
