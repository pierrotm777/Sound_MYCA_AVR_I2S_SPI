#include "AVR_FatLite.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>
#include <algorithm>
#include <cstring>
static bool readSector(void *ctx,uint32_t lba,uint8_t *dst) {
  auto &f=*static_cast<std::ifstream*>(ctx);
  f.clear(); f.seekg(uint64_t(lba)*512); return bool(f.read((char*)dst,512));
}
static int dirs=0;
static void count(const AVR_FatLite::Entry &e) { if(e.attr&0x10) ++dirs; }
static std::vector<uint8_t> load(const char *p) {
  std::ifstream f(p,std::ios::binary); assert(f); return std::vector<uint8_t>(std::istreambuf_iterator<char>(f),{});
}
int main(int argc,char **argv) {
  assert(argc==7); std::ifstream img(argv[1],std::ios::binary); assert(img);
  AVR_FatLite fs(readSector,&img); if(atoi(argv[2])!=32) { assert(!fs.mount()); puts("FAT16 rejected OK"); return 0; }
  assert(fs.mount()); assert(fs.fatType()==32);
  assert(fs.list("/",count)&&dirs==2);
  AVR_FatLite::File m,a; AVR_FatLite::Wav wm,wa;
  assert(fs.open("/engines/vapeur/idl.wav",m)); assert(fs.open("/AUXILIAR/TEST.WAV",a));
  assert(fs.wavInfo(m,wm)&&fs.wavInfo(a,wa));
  assert(wm.format==17&&wm.rate==8000&&wm.channels==1&&wm.bits==4);
  assert(wa.format==17&&wa.rate==8000&&wa.channels==1&&wa.bits==4);
  printf("IMA metadata: motor %u bytes, %u samples; aux %u bytes, %u samples\n",wm.dataBytes,wm.samples,wa.dataBytes,wa.samples);
  auto mb=load(argv[3]), ab=load(argv[4]);
  assert(m.size==mb.size()&&a.size==ab.size());
  uint32_t first; const bool fragmented=atoi(argv[5]);
  assert(fs.contiguous(m,first)==!fragmented);
  if(fragmented) assert(fs.error()==AVR_FatLite::FRAGMENTED);
  assert(fs.contiguous(a,first)==!fragmented);
  assert(fs.seek(m,0)&&fs.seek(a,0));
  uint8_t b[113];
  while(m.pos<m.size||a.pos<a.size) {
    for(int i=0;i<2;++i) {
      auto &f=i?a:m; auto &v=i?ab:mb; auto pos=f.pos;
      uint16_t n=fs.read(f,b,sizeof(b)); assert(n==std::min<size_t>(sizeof(b),v.size()-pos)); assert(!memcmp(b,v.data()+pos,n)); assert(fs.error()==AVR_FatLite::OK);
    }
  }
  assert(fs.seek(m,507)&&fs.read(m,b,113)==113&&!memcmp(b,mb.data()+507,113));
  // Physical map must match the fragmented file byte-for-byte, without changing pos.
  for(uint32_t pos=0;pos<m.size;pos+=512) { uint32_t lba; uint8_t raw[512];
    const uint32_t old=m.pos; assert(fs.sectorAt(m,pos,lba)&&m.pos==old);
    assert(readSector(&img,lba,raw)); assert(!memcmp(raw,mb.data()+pos,std::min<size_t>(512,mb.size()-pos)));
  }
  assert(!fs.sectorAt(m,m.size,m.pos));
  assert(!fs.seek(m,m.size+1));
  assert(!fs.open("/NOTFOUND.WAV",m)&&fs.error()==AVR_FatLite::NOT_FOUND);
  assert(!fs.open("/ENGINES/VAPEUR",m)); assert(!fs.open("/TOOLONGNAME.WAV",m));
  assert(fs.open("/PCM8.WAV",m)&&fs.wavInfo(m,wm)&&wm.format==1&&wm.bits==8&&wm.samples==3);
  assert(fs.open("/PCM16.WAV",m)&&fs.wavInfo(m,wm)&&wm.format==1&&wm.bits==16&&wm.samples==3);
  assert(fs.open("/BROKEN.WAV",m)&&!fs.wavInfo(m,wm));
  assert(fs.open("/BADCHAIN.BIN",m)); uint8_t big[600]; if(atoi(argv[6])==1) assert(fs.read(m,big,600)==512&&fs.error()==AVR_FatLite::CHAIN);
  printf("FAT%d PASS: nested directories, two-file read byte-for-byte, contiguity check, seek, EOF, PCM8/16, IMA, missing/bad inputs\n",fs.fatType());
}
