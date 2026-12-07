#include "AVR_FatLite.h"
#include <string.h>
static uint16_t le16(const uint8_t *p) { return uint16_t(p[0]) | (uint16_t(p[1])<<8); }
static uint32_t le32(const uint8_t *p) { return uint32_t(le16(p)) | (uint32_t(le16(p+2))<<16); }
static bool tag(const uint8_t *p,const char *s) { return memcmp(p,s,4)==0; }
bool AVR_FatLite::sector(uint32_t lba) {
  if(cached_ && cacheLba_==lba) return true;
  cached_=false;
  if(!reader_(ctx_,lba,cache_)) return fail(IO);
  cacheLba_=lba; cached_=true; return true;
}
bool AVR_FatLite::boot(uint32_t base,uint32_t partitionSize) {
  if(!sector(base)) return false;
  const uint8_t *b=cache_;
  if(le16(b+510)!=0xaa55 || (b[0]!=0xeb && b[0]!=0xe9) || le16(b+11)!=512) return fail(FORMAT);
  const uint8_t spc=b[13], nf=b[16]; const uint16_t reserved=le16(b+14);
  // FAT32 only; reject FAT12/16 and exFAT, never interpret them as FAT32.
  if(le16(b+17) || le16(b+22) || le16(b+42)) return fail(FORMAT);
  uint32_t total=le16(b+19); if(!total) total=le32(b+32);
  const uint32_t fsz=le32(b+36);
  if(!spc || (spc&(spc-1)) || spc>128 || !reserved || !nf || nf>2 || !fsz || !total || total>UINT32_MAX-base || (partitionSize && total>partitionSize)) return fail(FORMAT);
  if(reserved>=total || fsz>((total-reserved)>>(nf-1))) return fail(FORMAT);
  const uint32_t off=reserved+fsz*nf;
  if(off>=total) return fail(FORMAT);
  uint8_t shift=0; for(uint8_t n=spc;n>1;n>>=1) ++shift;
  const uint32_t count=(total-off)>>shift;
  if(count<65525 || count>0x0fffffeeUL || fsz<((count+129)>>7)) return fail(FORMAT);
  const uint32_t root=le32(b+44)&0x0fffffffUL;
  uint8_t active=0;
  if(le16(b+40)&0x80) { active=b[40]&15; if(active>=nf) return fail(FORMAT); }
  spc_=spc; spcShift_=shift; clusters_=count; root_=root;
  fat_=base+reserved+fsz*active; data_=base+off; end_=base+total;
  if(!validCluster(root_)) return fail(FORMAT);
  mounted_=true; err_=OK; return true;
}
bool AVR_FatLite::mount() {
  mounted_=cached_=false; err_=OK;
  if(boot(0,0)) return true;
  if(err_==IO) return false;
  if(!sector(0)) return false;
  if(le16(cache_+510)!=0xaa55) return fail(FORMAT);
  uint32_t starts[4], sizes[4];
  for(uint8_t i=0;i<4;i++) { const uint8_t *p=cache_+446+16*i; uint8_t t=p[4]; starts[i]=(t==0x0b||t==0x0c)?le32(p+8):0; sizes[i]=le32(p+12); }
  for(uint8_t i=0;i<4;i++) if(starts[i]&&sizes[i]&&boot(starts[i],sizes[i])) return true;
  return fail(FORMAT);
}
bool AVR_FatLite::next(uint32_t c,uint32_t &n) {
  if(!validCluster(c)) return fail(CHAIN);
  uint32_t offset=c<<2;
  if(!sector(fat_+(offset>>9))) return false;
  const uint8_t *p=cache_+(offset&511);
  n=le32(p)&0x0fffffffUL;
  if(n>=0x0ffffff8UL) { n=0; return true; }
  if(!validCluster(n)||n==c) return fail(CHAIN);
  return true;
}
bool AVR_FatLite::makeKey(const char *s,uint8_t len,uint8_t *key) {
  memset(key,' ',11); uint8_t part=0, pos=0;
  for(uint8_t i=0;i<len;i++) { uint8_t c=s[i]; if(c=='.') { if(part||!pos) return false; part=1; pos=0; continue; }
    if(c>='a'&&c<='z') c-=32;
    if(c<=32 || c>=127 || strchr("\"*+,/:;<=>?[\\]|",c) || pos>=(part?3:8)) return false;
    key[(part?8:0)+pos++]=c;
  } return pos!=0;
}
#if defined(__AVR__)
__attribute__((noinline,noclone))
#endif
bool AVR_FatLite::scan(uint32_t dir,const uint8_t *key,Entry *out,Visitor visit) {
  uint32_t c=dir?dir:root_, remaining=clusters_;
  while(remaining--) {
    if(!validCluster(c)) return fail(CHAIN);
    uint32_t lba=clusterLba(c);
    for(uint8_t s=0;s<spc_;s++) {
      if(!sector(lba+s)) return false;
      for(uint16_t j=0;j<512;j+=32) {
        const uint8_t *p=cache_+j; uint8_t a=p[11];
        if(!p[0]) { if(key) return fail(NOT_FOUND); return true; }
        if(p[0]==0xe5 || p[0]=='.' || (a&8)) continue; // deleted, dot, label, LFN
        if(key && memcmp(key,p,11)) continue;
        Entry e; uint8_t k=0;
        for(uint8_t i=0;i<8&&p[i]!=' ';i++) e.name[k++]=p[i];
        if(p[8]!=' ') { e.name[k++]='.'; for(uint8_t i=8;i<11&&p[i]!=' ';i++) e.name[k++]=p[i]; }
        e.name[k]=0; e.attr=a; e.size=le32(p+28); e.first=le16(p+26);
        e.first|=uint32_t(le16(p+20)&0x0fff)<<16;
        if(key) { *out=e; return true; }
        if(visit) visit(e); // callback must not re-enter this filesystem
      }
    }
    if(!next(c,c)) return false;
    if(!c) { if(key) return fail(NOT_FOUND); return true; }
  }
  return fail(CHAIN);
}
#if defined(__AVR__)
__attribute__((noinline,noclone))
#endif
bool AVR_FatLite::resolve(const char *path,Entry &out) {
  if(!mounted_) return fail(FORMAT);
  uint32_t dir=0; if(*path=='/') ++path;
  if(!*path) { out.first=0; out.attr=0x10; out.size=0; out.name[0]=0; return true; }
  for(;;) { const char *s=path; uint8_t len=0; while(*path && *path!='/') { if(++len>12) return fail(BAD_PATH); ++path; }
    uint8_t key[11]; if(!makeKey(s,len,key)) return fail(BAD_PATH);
    if(!scan(dir,key,&out,0)) return false;
    if(!*path) return true;
    if(!(out.attr&0x10)||!validCluster(out.first)) return fail(BAD_PATH);
    dir=out.first; ++path; if(!*path) return true;
  }
}
bool AVR_FatLite::open(const char *path,File &f) {
  err_=OK; f=File(); Entry e;
  if(!resolve(path,e)) return false;
  if((e.attr&0x10)||(e.size&&!validCluster(e.first))) return fail(BAD_PATH);
  f.first=f.cluster=e.first; f.size=e.size; f.valid=true; return true;
}
bool AVR_FatLite::list(const char *path,Visitor visit) {
  err_=OK; Entry e; if(!resolve(path,e)) return false;
  if(!(e.attr&0x10)) return fail(BAD_PATH);
  return scan(e.first,0,0,visit);
}
bool AVR_FatLite::seek(File &f,uint32_t pos) {
  err_=OK; if(!mounted_||!f.valid||pos>f.size) return fail(RANGE);
  f.pos=pos; return true;
}
#if defined(__AVR__)
__attribute__((noinline,noclone))
#endif
bool AVR_FatLite::sectorAt(File &f,uint32_t pos,uint32_t &lba) {
  err_=OK;
  if(!mounted_ || !f.valid || pos>=f.size) return fail(RANGE);
  uint32_t s=pos>>9, ci=s>>spcShift_;
  if(ci>=clusters_) return fail(CHAIN);
  if(ci<f.clusterIndex) { f.cluster=f.first; f.clusterIndex=0; }
  while(f.clusterIndex<ci) { uint32_t n; if(!next(f.cluster,n)) return false; if(!n) return fail(CHAIN); f.cluster=n; ++f.clusterIndex; }
  if(!validCluster(f.cluster)) return fail(CHAIN);
  lba=clusterLba(f.cluster)+(s&(spc_-1));
  return lba<end_ ? true : fail(RANGE);
}
// Validate each link once, outside audio playback. No sector-by-sector FAT lookup.
bool AVR_FatLite::contiguous(File &f, uint32_t &firstLba) {
  err_=OK;
  if(!mounted_ || !f.valid || !f.size || !validCluster(f.first)) return fail(RANGE);
  const uint32_t links=((f.size-1)>>9)>>spcShift_;
  if(links>=clusters_ || links>=clusters_-(f.first-2)) return fail(CHAIN);
  uint32_t c=f.first;
  for(uint32_t i=0;i<links;++i) {
    uint32_t n;
    if(!next(c,n)) return false;
    if(!n) return fail(CHAIN);
    if(n!=c+1) return fail(FRAGMENTED);
    c=n;
  }
  firstLba=clusterLba(f.first);
  return true;
}
uint16_t AVR_FatLite::read(File &f,void *dst,uint16_t count) {
  err_=OK; if(!mounted_||!f.valid||f.pos>f.size) { fail(RANGE); return 0; }
  uint8_t *d=(uint8_t*)dst; uint16_t done=0; if(count>f.size-f.pos) count=uint16_t(f.size-f.pos);
  while(done<count) {
    uint32_t lba;
    const uint16_t offset=f.pos&511;
    if(!sectorAt(f,f.pos,lba)) break;
    if(!sector(lba)) break;
    uint16_t n=512-offset; if(n>count-done) n=count-done;
    memcpy(d+done,cache_+offset,n); done+=n; f.pos+=n;
  } return done;
}
bool AVR_FatLite::wavInfo(File &f,Wav &w) {
  memset(&w,0,sizeof(w)); uint8_t b[20];
  if(!seek(f,0)||read(f,b,12)!=12||!tag(b,"RIFF")||!tag(b+8,"WAVE")) return fail(WAV_FORMAT);
  uint32_t end=le32(b+4); if(end>f.size-8||end<4) return fail(WAV_FORMAT); end+=8;
  bool fmt=false, data=false; uint32_t fact=0;
  while(f.pos<=end && end-f.pos>=8) {
    if(read(f,b,8)!=8) return fail(WAV_FORMAT);
    uint32_t size=le32(b+4), off=f.pos; if(size>end-off || (size&1)>end-off-size) return fail(WAV_FORMAT);
    if(tag(b,"fmt ")) {
      if(size<16||read(f,b,16)!=16) return fail(WAV_FORMAT);
      w.format=le16(b); w.channels=le16(b+2); w.rate=le32(b+4); w.blockAlign=le16(b+12); w.bits=le16(b+14);
      if(w.format==0x11) { if(size<20||read(f,b,4)!=4||le16(b)<2) return fail(WAV_FORMAT); w.samplesPerBlock=le16(b+2); }
      fmt=true;
    } else if(tag(b,"data")) { w.dataOffset=off; w.dataBytes=size; data=true; }
    else if(tag(b,"fact")&&size>=4) { if(read(f,b,4)!=4) return fail(WAV_FORMAT); fact=le32(b); }
    if(!seek(f,off+size+(size&1))) return false;
    if(fmt&&data) break; // standard IMA fact precedes data
  }
  if(!fmt||!data||!w.rate||!w.channels||w.channels>2||!w.blockAlign||!w.dataBytes) return fail(WAV_FORMAT);
  if(w.format==1) {
    if((w.bits!=8&&w.bits!=16)||w.blockAlign!=w.channels*(w.bits/8)||w.dataBytes%w.blockAlign) return fail(WAV_FORMAT);
    w.samples=w.dataBytes/w.blockAlign;
  } else if(w.format==0x11) {
    if(w.bits!=4||w.blockAlign<4*w.channels||w.samplesPerBlock!=1+(uint32_t(w.blockAlign)-4*w.channels)*2/w.channels) return fail(WAV_FORMAT);
    uint32_t blocks=w.dataBytes/w.blockAlign, tail=w.dataBytes%w.blockAlign;
    if(blocks>UINT32_MAX/w.samplesPerBlock||(tail&&tail<4*w.channels)) return fail(WAV_FORMAT);
    w.samples=blocks*w.samplesPerBlock;
    uint32_t extra=tail?1+(tail-4*w.channels)*2/w.channels:0;
    if(extra>UINT32_MAX-w.samples) return fail(WAV_FORMAT);
    w.samples+=extra;
    if(fact && fact<=w.samples) w.samples=fact;
  } else return fail(WAV_FORMAT);
  return seek(f,w.dataOffset);
}

// Specialized WAV metadata reader. No PCM or general block-size arithmetic.
// RIFF chunks may have arbitrary ordering before data; skip padded unknown chunks.
#if defined(__AVR__)
__attribute__((noinline,noclone))
#endif
bool AVR_FatLite::wavIma8k(File &f, Wav &w) {
  uint8_t b[20];
  if(!seek(f,0) || read(f,b,12)!=12 || !tag(b,"RIFF") || !tag(b+8,"WAVE")) return fail(WAV_FORMAT);
  uint32_t end=le32(b+4);
  if(end<4 || end>f.size-8) return fail(WAV_FORMAT);
  end+=8;
  uint16_t samples=0;
  bool fmt=false;
  while(f.pos<=end && end-f.pos>=8) {
    if(read(f,b,8)!=8) return fail(WAV_FORMAT);
    uint32_t size=le32(b+4), off=f.pos;
    if(size>end-off || (size&1)>end-off-size) return fail(WAV_FORMAT);
    if(tag(b,"fmt ")) {
      if(size<20 || read(f,b,20)!=20 || le16(b)!=17 || le16(b+2)!=1 ||
         le32(b+4)!=8000 || le16(b+12)!=1024 || le16(b+14)!=4 ||
         le16(b+16)<2 || le16(b+18)!=2041) return fail(WAV_FORMAT);
      fmt=true;
    } else if(tag(b,"fact")) {
      if(size<4 || read(f,b,4)!=4 || le16(b+2) || !le16(b)) return fail(WAV_FORMAT);
      samples=le16(b);
    } else if(tag(b,"data")) {
      // All converted assets have complete blocks and a nonzero fact count.
      // 65535 samples need at most 33 blocks. Reject excess data and truncated clips.
      if(!fmt || !samples || !size || size>33792UL || (size&1023)) return fail(WAV_FORMAT);
      uint8_t blocks=uint8_t(size>>10);
      const uint16_t lower=uint16_t(blocks-1)*2041U; // <= 65312
      if(samples<=lower || uint16_t(samples-lower)>2041U) return fail(WAV_FORMAT);
      w.rate=8000; w.dataOffset=off; w.dataBytes=size; w.samples=samples;
      w.format=17; w.channels=1; w.bits=4; w.blockAlign=1024; w.samplesPerBlock=2041;
      return true;
    }
    if(!seek(f,off+size+(size&1))) return false;
  }
  return fail(WAV_FORMAT);
}
