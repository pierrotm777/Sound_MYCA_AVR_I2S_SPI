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
  assert(argc==2); img.open(argv[1],std::ios::binary); assert(img);
  AVR_FatLite fat(readSector,nullptr); assert(fat.mount());
  AVR_SD_SPI card(9,8000000); card.begin(); AVR_SD_Stream stream;
  AVR_FatLite::Wav w[3]; std::vector<uint8_t> expected[3];
  const char *names[]={"/ENGINES/VAPEUR/STA.WAV","/ENGINES/VAPEUR/IDL.WAV","/ENGINES/VAPEUR/STP.WAV"};
  for(unsigned i=0;i<3;++i) {
    AVR_FatLite::File f; assert(fat.open(names[i],f)&&fat.wavIma8k(f,w[i]));
    assert(stream.prepare(fat,f,w[i],card,AVR_SD_Stream::Clip(i)));
    uint32_t full=(w[i].samples-1)/w[i].samplesPerBlock;
    unsigned n=full*w[i].blockAlign+4+(w[i].samples-full*w[i].samplesPerBlock)/2;
    expected[i].resize(n); assert(fat.seek(f,w[i].dataOffset)); assert(fat.read(f,expected[i].data(),n)==n);
  }
  for(unsigned trial=0;trial<2;++trial) {
    assert(stream.start()); assert(stream.firstClip()==AVR_SD_Stream::STA);
    auto clip=stream.firstClip(); unsigned pos=0, frame=0, fraction=0, blockLeft=0, samplesLeft=w[clip].samples, bytes=0, loops=0, high=0;
    auto pop=[&](){if(!stream.available()) { fprintf(stderr,"EMPTY frame=%u clip=%u pos=%u\n",frame,unsigned(clip),pos); abort(); } uint8_t b=stream.pop(); assert(pos<expected[clip].size()); assert(b==expected[clip][pos++]); ++bytes; return b;};
    auto advance=[&](){
      if(!samplesLeft) {
        assert(pos==expected[clip].size());
        if(clip==AVR_SD_Stream::STP) return;
        if(clip==AVR_SD_Stream::IDL) ++loops;
        clip=stream.nextClip(clip); pos=0; samplesLeft=w[clip].samples; blockLeft=0;
      }
      if(!blockLeft) {pop();pop();assert(pop()<=88);pop();blockLeft=std::min<unsigned>(samplesLeft,w[clip].samplesPerBlock);high=0;}
      else {if(!high) pop();high^=1;}
      --samplesLeft; --blockLeft;
    };
    advance();
    for(;frame<500000;++frame) {
      if(clip==AVR_SD_Stream::STP&&!samplesLeft) break;
      if(clip==AVR_SD_Stream::IDL && loops==0 && samplesLeft<=unsigned(w[clip].samples)-100 && samplesLeft>unsigned(w[clip].samples)-200) stream.requestStop(true);
      if(clip==AVR_SD_Stream::IDL && loops==0 && samplesLeft<=unsigned(w[clip].samples)-200) stream.requestStop(false);
      if(clip==AVR_SD_Stream::IDL && loops>=2) stream.requestStop(true);
      if(frame%8!=0 && frame%73!=0) stream.pump();
      fraction+=clip==AVR_SD_Stream::IDL?393:262; advance(); if(fraction>=512) advance(); fraction&=255;
      stream.noteFill(); assert(stream.error()==AVR_SD_Stream::OK);
    }
    assert(clip==AVR_SD_Stream::STP&&!samplesLeft&&pos==expected[clip].size()&&loops==3); assert(!stream.available());
    stream.stop(); printf("ENGINE PASS trial %u: %u frames, %u bytes, %u IDL loops, STA/STP once, canceled stop, restart OK\n",trial+1,frame,bytes,loops);
  }
}
