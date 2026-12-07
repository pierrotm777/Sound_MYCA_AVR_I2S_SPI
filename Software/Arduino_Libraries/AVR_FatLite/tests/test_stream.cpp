#include "AVR_SD_Stream.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>
#include <cstring>
#include <algorithm>
uint8_t PORTB=0xff; MockSPI SPI;
uint32_t millis() { static uint32_t t=0; return t++/100; }
static std::ifstream img;
static bool readSector(void *,uint32_t lba,uint8_t *dst) {
  img.clear(); img.seekg(uint64_t(lba)*512); return bool(img.read((char*)dst,512));
}
static unsigned commandPos=0, responsePos=0, payloadPos=0;
static uint8_t command[6], payload[512];
static bool commandReady=false;
uint8_t MockSPI::transfer(uint8_t v) {
  if(PORTB&_BV(PB5)) { commandPos=responsePos=payloadPos=0; commandReady=false; return 0xff; }
  if(!commandReady) {
    command[commandPos++]=v;
    if(commandPos==6) {
      assert(command[0]==0x51);
      uint32_t lba=(uint32_t(command[1])<<24)|(uint32_t(command[2])<<16)|(uint32_t(command[3])<<8)|command[4];
      assert(readSector(nullptr,lba,payload)); commandReady=true;
    } return 0xff;
  }
  // One wait byte before R1; then 10 bytes before data token.
  if(responsePos<13) { unsigned i=responsePos++; return i==1?0:i==12?0xfe:0xff; }
  if(payloadPos<512) return payload[payloadPos++];
  return 0xff;
}
bool AVR_SD_SPI::begin() { ready_=highCapacity_=true; return true; }
int main(int argc,char **argv) {
  assert(argc==3); img.open(argv[1],std::ios::binary); assert(img);
  AVR_FatLite fat(readSector,nullptr); assert(fat.mount());
  AVR_FatLite::File f; AVR_FatLite::Wav w;
  assert(fat.open("/ENGINES/VAPEUR/IDL.WAV",f)&&fat.wavInfo(f,w));
  AVR_SD_SPI card(9,8000000); card.begin(); AVR_SD_Stream stream;
  if(atoi(argv[2])) { assert(!stream.prepare(fat,f,w,card)); assert(stream.error()==AVR_SD_Stream::FRAGMENTED); assert(!stream.start()); puts("Fragmented audio rejected OK"); return 0; }
  assert(stream.prepare(fat,f,w,card));
  const uint32_t full=(w.samples-1)/w.samplesPerBlock;
  uint32_t rem=w.samples-full*w.samplesPerBlock;
  const unsigned length=full*w.blockAlign+4+rem/2;
  std::vector<uint8_t> expected(length); assert(fat.seek(f,w.dataOffset));
  assert(fat.read(f,expected.data(),length)==length);
  assert(stream.start()); assert(stream.available()>=240);
  unsigned pos=0, frame=0, fraction=0, blockLeft=0, samplesLeft=w.samples, bytes=0;
  unsigned low=0;
  auto pop=[&](){assert(stream.available()); uint8_t b=stream.pop(); assert(b==expected[pos]); pos=(pos+1)%length; ++bytes; return b;};
  auto advance=[&](){
    if(!samplesLeft) { assert(pos==0); samplesLeft=w.samples; blockLeft=0; }
    if(!blockLeft) { pop();pop();assert(pop()<=88);pop();blockLeft=std::min<unsigned>(samplesLeft,w.samplesPerBlock);low=0; }
    else { if(!low) pop(); low^=1; }
    --samplesLeft; --blockLeft;
  };
  advance();
  // Worst requested speed, skip one RC callback every 8 frames + periodic IRQ.
  for(;frame<100000;++frame) {
    if(frame%8!=0 && frame%73!=0) stream.pump();
    fraction+=393; advance(); if(fraction>=512) advance(); fraction&=255;
    stream.noteFill(); assert(stream.error()==AVR_SD_Stream::OK);
  }
  stream.stop(); printf("STREAM PASS: %u frames, %u bytes checked, min fill=%u, sectors=%u, loop trimming OK\n",frame,bytes,stream.minFill(),stream.sectorsRead());
}
