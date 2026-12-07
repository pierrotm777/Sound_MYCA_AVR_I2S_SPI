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
  AVR_FatLite::Wav w[4]; std::vector<uint8_t> expected[4];
  const char *names[]={"/ENGINES/VAPEUR/STA.WAV","/ENGINES/VAPEUR/IDL.WAV","/ENGINES/VAPEUR/STP.WAV","/AUXILIAR/TEST.WAV"};
  for(unsigned i=0;i<4;++i) {
    AVR_FatLite::File f; assert(fat.open(names[i],f)&&fat.wavIma8k(f,w[i]));
    uint32_t full=(w[i].samples-1)/w[i].samplesPerBlock;
    unsigned n=full*w[i].blockAlign+4+(w[i].samples-full*w[i].samplesPerBlock)/2;
    expected[i].resize(n); assert(fat.seek(f,w[i].dataOffset)); assert(fat.read(f,expected[i].data(),n)==n);
    assert(stream.prepare(fat,f,w[i],card,AVR_SD_Stream::Clip(i)));
  }
  for(unsigned trial=0;trial<3;++trial) {
    assert(stream.start()); stream.setMotorActive(trial!=1);
    struct Reader { unsigned clip,pos,left,block,high; } r[2]={{0,0,w[0].samples,0,0},{3,0,w[3].samples,0,0}};
    bool motor=trial!=1, aux=false, pending=false; unsigned plays=0, frame=0, frac=0, loops=0, rc=8; bool extraPending=false;
    auto advance=[&](unsigned i){
      Reader &d=r[i];
      if(!d.left) {
        assert(d.pos==expected[d.clip].size());
        if(i) { aux=false; stream.setAuxActive(false); ++plays; return; }
        if(d.clip==2) { motor=false; stream.setMotorActive(false); return; }
        if(d.clip==1) ++loops;
        d.clip=stream.nextClip(AVR_SD_Stream::Clip(d.clip)); d.pos=0; d.left=w[d.clip].samples; d.block=0;
      }
      auto pop=[&](){if(!stream.available(i)) {fprintf(stderr,"UNDERRUN frame=%u lane=%u m=%u a=%u plays=%u\n",frame,i,stream.available(),stream.available(true),plays);abort();} uint8_t b=stream.pop(i); assert(d.pos<expected[d.clip].size() && b==expected[d.clip][d.pos++]);return b;};
      if(!d.block) {pop();pop();assert(pop()<=88);pop();d.block=std::min<unsigned>(d.left,w[d.clip].samplesPerBlock);d.high=0;}
      else {if(!d.high) pop();d.high^=1;}
      --d.left; --d.block;
      stream.noteFill(i);
    };
    for(;frame<240000;++frame) {
      if(!aux&&!pending&&plays<8 && frame%(18000+trial*1137)==0) {pending=true;stream.setAuxActive(true);}
      if(pending&&stream.auxReady()) {r[1]={3,0,w[3].samples,0,0};pending=false;aux=true;}
      if(trial==1 && frame==3000) {motor=true;stream.setMotorActive(true);}
      if(loops>=3) stream.requestStop(true);
      // Diagnostic cap 256 Q8 in mixed mode; 393 motor only.
      unsigned phase=frac+(motor?(r[0].clip==1?(aux?256:393):(aux?256:262)):0);
      bool extra=motor&&phase>=512;
      // Like the AVR: left slot handles previous extra, callback, or SD.
      --rc;
      if(!rc && extraPending) rc=1;
      if(!rc) rc=8;
      // Also simulate a missed SPI slot every eighth mixed frame. This
      // is a synthetic stress pattern, not a model of measured AVR timing.
      else if(frame%73!=0 && !(motor && aux && frame%8==3)) { if(extraPending && motor) advance(0); else stream.pump(); }
      extraPending=false;
      if(motor) {advance(0);if(extra&&motor) {if(aux) extraPending=true; else advance(0);}frac=phase&255;}
      if(aux) advance(1);
      assert(stream.error()==AVR_SD_Stream::OK);
      if(!motor&&!aux&&!pending&&plays==8) break;
    }
    assert(plays==8&&!motor&&!aux); stream.stop();
    printf("MIX PASS trial %u: %u frames, %u aux plays, min motor=%u aux=%u\n",trial+1,frame,plays,stream.minFill(),stream.minFill(true));
  }
}
