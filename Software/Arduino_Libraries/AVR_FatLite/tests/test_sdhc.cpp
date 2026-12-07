#include "AVR_SD_SPI.h"
#include <cassert>
#include <cstdio>
#include <vector>
#include <deque>
uint8_t PORTB=0xff; MockSPI SPI;
static uint32_t now=0;
uint32_t millis(){return ++now;}
void delay(uint32_t n){now+=n;}
static bool selected=false;
static uint8_t mode=0; // 0=SDHC, 1=SD v1, 2=SDSC v2, 3=bad echo
static std::vector<uint8_t> cmd;
static std::deque<uint8_t> reply;
static unsigned count16=0, count17=0;
void digitalWrite(uint8_t pin,uint8_t val){assert(pin==9);selected=!val;cmd.clear();reply.clear();}
void pinMode(uint8_t pin,uint8_t mode){assert(pin==9&&mode==OUTPUT);}
uint8_t MockSPI::transfer(uint8_t v){
  if(!selected)return 0xff;
  if(!reply.empty()){uint8_t a=reply.front();reply.pop_front();return a;}
  if(cmd.empty()&&v==0xff)return 0xff;
  cmd.push_back(v);
  if(cmd.size()==6){
    const uint8_t c=cmd[0]&63; const uint32_t a=(uint32_t(cmd[1])<<24)|(uint32_t(cmd[2])<<16)|(uint32_t(cmd[3])<<8)|cmd[4];
    switch(c){
      case 0:assert(a==0);reply={1};break;
      case 8:assert(a==0x1aa);if(mode==1)reply={5};else reply={1,0,0,1,uint8_t(mode==3?0xab:0xaa)};break;
      case 55:reply={1};break;
      case 41:assert(a==0x40000000UL);reply={0};break;
      case 58:reply={0,uint8_t(mode==2?0x80:0xc0),0x30,0,0};break;
      case 16:++count16;reply={0};break;
      case 17:assert(a==0x123456);++count17;reply={0,0xff,0xfe};for(unsigned i=0;i<512;++i)reply.push_back(uint8_t(i));reply.push_back(0);reply.push_back(0);break;
      default:assert(false);
    }
    cmd.clear();
  }
  return 0xff;
}
int main(){
 AVR_SD_SPI card(9,8000000); uint8_t buf[512];
 assert(card.begin()&&card.highCapacity());assert(card.readSector(0x123456,buf));for(unsigned i=0;i<512;++i)assert(buf[i]==uint8_t(i));
 mode=1;assert(!card.begin()&&!card.highCapacity()&&card.error()==AVR_SD_SPI::CMD8_ERROR);assert(!card.readSector(1,buf));
 mode=2;assert(!card.begin()&&!card.highCapacity()&&card.error()==AVR_SD_SPI::OCR);assert(!card.readSector(1,buf));
 mode=3;assert(!card.begin()&&!card.highCapacity()&&card.error()==AVR_SD_SPI::CMD8_ERROR);
 assert(count16==0&&count17==1);puts("SDHC PASS: CMD8, ACMD41 HCS, OCR CCS, block addressing CMD17, rejection of SDSC v1/v2 and invalid echo; no CMD16.");
}
