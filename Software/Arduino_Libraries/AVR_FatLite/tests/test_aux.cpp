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
#include "../../AVR_I2S_SPI/examples/Sound_MYCA_AVR_I2S_SPI/AuxNames.h"
int main(int argc,char **argv) {
  assert(argc==2); img.open(argv[1],std::ios::binary); assert(img);
  assert(auxFileBit("9_BRUME.WAV",32)==1); assert(auxFileBit("10_MOUET.WAV",32)==2);
  assert(auxFileBit("16_SON.WAV",32)==128); assert(!auxFileBit("1_SON.WAV",32));
  assert(!auxFileBit("17_SON.WAV",32)); assert(!auxFileBit("09_SON.WAV",32));
  assert(!auxFileBit("9_.WAV",32)); assert(!auxFileBit("9_SON.TXT",32)); assert(!auxFileBit("9_SON.WAV",16));
  AVR_FatLite fat(readSector,nullptr); assert(fat.mount());
  AVR_SD_SPI card(9,8000000); card.begin(); AVR_SD_Stream stream;
  AVR_FatLite::Wav w; AVR_FatLite::File f;
  auto mapMotor=[&](){ const char *names[]={"/ENGINES/VAPEUR/STA.WAV","/ENGINES/VAPEUR/IDL.WAV","/ENGINES/VAPEUR/STP.WAV"};
    for(unsigned i=0;i<3;i++){assert(fat.open(names[i],f)&&fat.wavIma8k(f,w)); assert(stream.prepare(fat,f,w,card,AVR_SD_Stream::Clip(i)));}};
  mapMotor(); assert(stream.start()); assert(stream.firstClip()==AVR_SD_Stream::STA);
  // Interrupt a partly read sector, then replace the map with the one-shot aux.
  for(int i=0;i<123;i++){stream.pop();stream.pump();} stream.stop();
  assert(fat.open("/AUXILIAR/TEST.WAV",f)&&fat.wavIma8k(f,w));
  unsigned full=(w.samples-1)/w.samplesPerBlock, length=full*w.blockAlign+4+(w.samples-full*w.samplesPerBlock)/2;
  std::vector<uint8_t> expected(length); assert(fat.seek(f,w.dataOffset)); assert(fat.read(f,expected.data(),length)==length);
  assert(stream.prepare(fat,f,w,card,AVR_SD_Stream::AUX)); assert(stream.start()); assert(stream.firstClip()==AVR_SD_Stream::STP);
  unsigned pos=0, frame=0, fraction=0, blockLeft=0, samplesLeft=w.samples, high=0;
  auto pop=[&](){assert(stream.available()); assert(pos<length); assert(stream.pop()==expected[pos++]);};
  auto advance=[&](){if(!samplesLeft) return; if(!blockLeft){pop();pop();pop();pop();blockLeft=std::min<unsigned>(samplesLeft,w.samplesPerBlock);high=0;} else {if(!high)pop();high^=1;} --samplesLeft; --blockLeft;};
  advance(); for(;samplesLeft&&frame<100000;++frame){if(frame%8!=0&&frame%73!=0)stream.pump();fraction+=262;advance();if(fraction>=512)advance();fraction&=255;assert(stream.error()==AVR_SD_Stream::OK);}
  assert(!samplesLeft&&pos==length&&!stream.available());stream.stop();
  mapMotor(); assert(stream.start(true)); assert(stream.firstClip()==AVR_SD_Stream::IDL); stream.stop();
  assert(stream.start()); assert(stream.firstClip()==AVR_SD_Stream::STA); stream.stop();
  printf("AUX PASS: prefix mapping, interrupted motor, %u aux bytes, IDL resume, normal STA restart\n",pos);
}
