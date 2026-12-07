#!/usr/bin/env python3
"""Exercise the actual sketch's rculTick with a mocked RCUL message receiver.
Does not simulate AVR interrupt timing or physical capture on D4.
"""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[2]
sketch=(root/'AVR_I2S_SPI/examples/Sound_MYCA_AVR_I2S_SPI/Sound_MYCA_AVR_I2S_SPI.ino').read_text()
fn=sketch.split('static void rculTick() {',1)[1].split('\n#else\nstatic inline void rculTick()',1)[0]
code=r'''
#define ENABLE_RCUL_DEBUG 1
#include <stdint.h>
#include <cassert>
#include <cstdio>
#include <cstring>
static bool consoleMode=false,audioActive=false,auxPlaying=false;
static uint8_t auxMask=0xff,auxPending=0,auxWanted=0;
static uint8_t sw8State=0,sw8Seen=0,rculMotorSeen=0,auxPreempt=0;
static uint16_t rculValid=0,rculMotorValid=0;
static struct { unsigned exits=0; void requestMixedExit(){++exits;} } I2S_SPI;
static struct { bool ready=false; bool isSynchro(uint8_t n){assert(n==7);bool r=ready;ready=false;return r;} } RcPwmInputRcul;
static struct {uint8_t bytes[3]={};uint8_t len=3;unsigned calls=0;
 uint8_t msgAvailable(char* b,unsigned n){assert(n>=3);memcpy(b,bytes,3);++calls;return len;}
} MyRcRxSerial;
static void rculTick() {'''+fn+r'''
static void send(uint8_t state,bool good=true) {
 MyRcRxSerial.bytes[0]=state;MyRcRxSerial.bytes[1]=0;MyRcRxSerial.bytes[2]=state^(good?0x55:0x54);
 RcPwmInputRcul.ready=true;rculTick();rculTick();
}
int main(){
 for(int i=0;i<200;++i) { rculTick(); }
 assert(!MyRcRxSerial.calls);
 consoleMode=true;send(1);assert(!auxPending&&!I2S_SPI.exits);send(0);consoleMode=false;
 send(1);assert(auxPending==1&&!I2S_SPI.exits);auxPending=0;send(0);
 audioActive=true;
 send(1,false);assert(!auxPending&&!I2S_SPI.exits);
 send(1);assert(auxPending==1&&I2S_SPI.exits==1&&auxPreempt==1&&rculMotorSeen==1);
 send(1);assert(I2S_SPI.exits==1); // no retrigger while held
 auxPending=0;auxPlaying=true;auxWanted=1;
 send(0);send(1);assert(!auxPending&&I2S_SPI.exits==2); // stop current aux
 send(0);send(2);assert(auxPending==2&&I2S_SPI.exits==2); // queue another aux
 auxPending=0;auxPlaying=false;send(0);send(128);assert(auxPending==128&&I2S_SPI.exits==3);
 auxPending=0;auxMask=1;send(0);send(2);assert(!auxPending&&I2S_SPI.exits==3);
 assert(rculMotorValid>0&&(rculMotorSeen&128));
 puts("RCUL PRIORITY PASS: empty slots, console, standby, motor preemption, held button, toggle stop, queue, SW16, missing file, bad checksum.");
}
'''
with tempfile.TemporaryDirectory() as d:
 p=Path(d)/'test.cpp';p.write_text(code);exe=Path(d)/'test'
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror',str(p),'-o',str(exe)],check=True)
 subprocess.run([str(exe)],check=True)
