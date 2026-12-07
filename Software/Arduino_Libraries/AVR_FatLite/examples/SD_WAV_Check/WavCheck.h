#pragma once
#include <AVR_FatLite.h>
#include <string.h>

// Stand-alone card audit. Never called during audio playback. Reports FAT short names.
class WavCheck {
public:
  enum Reason : uint8_t { PASS, OPEN_ERROR, READ_ERROR, RIFF_ERROR, CHUNK_ERROR,
    CODEC_ERROR, CHANNEL_ERROR, RATE_ERROR, BITS_ERROR, BLOCK_ERROR, FACT_ERROR,
    TOO_LONG, DATA_ERROR, FRAGMENTED, FAT_ERROR, INDEX_ERROR, AUX_NAME, DUPLICATE,
    MOTOR_NAME, MISSING, DIRECTORY_ERROR, UNUSED };
  typedef void (*Report)(const char*,Reason,uint32_t);
  WavCheck(AVR_FatLite &f, Report r): fat(f), report(r) {}
  uint16_t good=0,bad=0,warnings=0;
  void run() {
    good=bad=warnings=0;
    if(!enumerate("/ENGINES", true)) emit("/ENGINES", DIRECTORY_ERROR, fat.error());
    if(!enumerate("/AUXILIAR", false)) emit("/AUXILIAR", DIRECTORY_ERROR, fat.error());
  }
  Reason check(const char *path,uint32_t &detail) {
    AVR_FatLite::File f; AVR_FatLite::Wav w;
    detail=0;
    if(!fat.open(path,f)) { detail=fat.error(); return OPEN_ERROR; }
    if(!fat.wavIma8k(f,w)) {
      // Explain the refusal by the exact production parser using the same profile.
      Reason r=explain(f,detail);
      return r==PASS ? DATA_ERROR : r;
    }
    if(!strncmp(path,"/ENGINES/",9) && w.samples>AVR_FatLite::MAX_MOTOR_SAMPLES) { detail=w.samples; return TOO_LONG; }
    uint32_t first;
    if(!fat.contiguous(f,first)) { detail=fat.error(); return fat.error()==AVR_FatLite::FRAGMENTED?FRAGMENTED:FAT_ERROR; }
    // Read every data byte and check the IMA block index, without decoding/playing.
    if(!fat.seek(f,w.dataOffset)) { detail=fat.error(); return READ_ERROR; }
    uint8_t b[32];
    for(uint32_t off=0;off<w.dataBytes;off+=sizeof(b)) {
      if(fat.read(f,b,sizeof(b))!=sizeof(b)) { detail=off; return READ_ERROR; }
      if(!(off&1023) && b[2]>88) { detail=off>>10; return INDEX_ERROR; }
    }
    detail=w.samples;
    return PASS;
  }
private:
  AVR_FatLite &fat; Report report;
  uint16_t target=0,seen=0; bool found=false; AVR_FatLite::Entry selected;
  static WavCheck*& active() { static WavCheck *p=0; return p; }
  static void visit(const AVR_FatLite::Entry &e) {
    WavCheck &s=*active();
    if(s.seen==s.target) { s.selected=e; s.found=true; }
    if(s.seen!=65535) ++s.seen;
  }
  // scan() uses one sector cache: never open another file from inside its visitor.
  // Re-enumerate to get one entry at a time; the audit is off-line, no audio deadlines.
  bool nth(const char *dir,uint16_t i,AVR_FatLite::Entry &e,bool &has) {
    target=i; seen=0; found=false; active()=this;
    bool ok=fat.list(dir,visit); active()=0;
    has=found; if(found) e=selected; return ok;
  }
  static bool wavName(const char *s) { const char *p=strrchr(s,'.'); return p && !strcmp(p,".WAV"); }
  static bool motorName(const char *s) {
    uint8_t n=0; for(;*s;++s,++n) if(n==8||!((*s>='A'&&*s<='Z')||(*s>='0'&&*s<='9')||*s=='-'||*s=='_')) return false;
    return n!=0;
  }
  static uint8_t button(const char *s) {
    uint8_t n=0;
    if(s[0]=='9'&&s[1]=='_') { n=9;s+=2; }
    else if(s[0]=='1'&&s[1]>='0'&&s[1]<='6'&&s[2]=='_') { n=10+s[1]-'0';s+=3; }
    return n&&s[0]&&s[0]!='.'&&wavName(s)?n:0;
  }
  void emit(const char *p,Reason r,uint32_t detail=0) {
    if(r==PASS) ++good; else if(r==UNUSED) ++warnings; else ++bad;
    report(p,r,detail);
  }
  void audit(const char *path) { uint32_t detail; Reason r=check(path,detail); emit(path,r,detail); }
  bool enumerate(const char *dir,bool engines) {
    uint8_t mask=0; AVR_FatLite::Entry e; bool has;
    for(uint16_t i=0;i<65535;++i) {
      if(!nth(dir,i,e,has)) return false;
      if(!has) return true;
      char path[40]; strcpy(path,dir); strcat(path,"/"); strcat(path,e.name);
      if(engines && (e.attr&16)) {
        if(!motorName(e.name)) emit(path,MOTOR_NAME);
        if(!motor(path)) emit(path,DIRECTORY_ERROR,fat.error());
      } else if(!(e.attr&16)&&wavName(e.name)) {
        if(engines) emit(path,UNUSED);
        else {
          uint8_t n=button(e.name);
          if(!n) emit(path,AUX_NAME);
          else { uint8_t bit=uint8_t(1U<<(n-9)); if(mask&bit) emit(path,DUPLICATE,n); mask|=bit; }
        }
        audit(path);
      }
    }
    return false;
  }
  bool motor(const char *dir) {
    AVR_FatLite::Entry e; bool has; uint8_t mask=0;
    const char *phases[]={"STA.WAV","IDL.WAV","STP.WAV"};
    for(uint16_t i=0;i<65535;++i) {
      if(!nth(dir,i,e,has)) return false;
      if(!has) break;
      if((e.attr&16)||!wavName(e.name)) continue;
      char path[40]; strcpy(path,dir); strcat(path,"/"); strcat(path,e.name);
      uint8_t bit=0;
      for(uint8_t j=0;j<3;++j) if(!strcmp(e.name,phases[j])) bit=1U<<j;
      if(!bit) emit(path,UNUSED);
      mask|=bit; audit(path);
    }
    for(uint8_t j=0;j<3;++j) if(!(mask&(1U<<j))) {
      char path[40]; strcpy(path,dir); strcat(path,"/"); strcat(path,phases[j]); emit(path,MISSING);
    }
    return true;
  }
  static uint16_t le16(const uint8_t *p) {return uint16_t(p[0])|(uint16_t(p[1])<<8);}
  static uint32_t le32(const uint8_t *p) {return uint32_t(le16(p))|(uint32_t(le16(p+2))<<16);}
  Reason explain(AVR_FatLite::File &f,uint32_t &detail) {
    uint8_t b[20];
    if(f.size<12) return RIFF_ERROR;
    if(!fat.seek(f,0)||fat.read(f,b,12)!=12) return READ_ERROR;
    if(memcmp(b,"RIFF",4)||memcmp(b+8,"WAVE",4)) return RIFF_ERROR;
    uint32_t end=le32(b+4); if(end<4||end>f.size-8) return RIFF_ERROR; end+=8;
    bool fmt=false; uint32_t samples=0;
    while(f.pos<=end && end-f.pos>=8) {
      if(fat.read(f,b,8)!=8) return READ_ERROR;
      uint32_t size=le32(b+4),off=f.pos;
      if(size>end-off || (size&1)>end-off-size) return CHUNK_ERROR;
      if(!memcmp(b,"fmt ",4)) {
        if(size<16) return CHUNK_ERROR;
        if(fat.read(f,b,16)!=16) return READ_ERROR;
        if(le16(b)!=17) {detail=le16(b);return CODEC_ERROR;}
        if(le16(b+2)!=1) {detail=le16(b+2);return CHANNEL_ERROR;}
        if(le32(b+4)!=8000) {detail=le32(b+4);return RATE_ERROR;}
        if(le16(b+14)!=4) {detail=le16(b+14);return BITS_ERROR;}
        if(le16(b+12)!=1024) {detail=le16(b+12);return BLOCK_ERROR;}
        if(size<20) return BLOCK_ERROR;
        if(fat.read(f,b,4)!=4) return READ_ERROR;
        if(le16(b)<2||le16(b+2)!=2041) {detail=le16(b+2);return BLOCK_ERROR;}
        fmt=true;
      } else if(!memcmp(b,"fact",4)) {
        if(size<4) return FACT_ERROR;
        if(fat.read(f,b,4)!=4) return READ_ERROR;
        samples=le32(b); if(!samples) return FACT_ERROR;
        if(samples>AVR_FatLite::MAX_AUX_SAMPLES) {detail=samples;return TOO_LONG;}
      } else if(!memcmp(b,"data",4)) {
        if(!fmt) return CHUNK_ERROR;
        if(!samples) return FACT_ERROR;
        if(size>AVR_FatLite::MAX_ADPCM_BYTES) {detail=size;return TOO_LONG;}
        if(!size||(size&1023)) {detail=size;return DATA_ERROR;}
        uint32_t lower=((size>>10)-1)*2041UL;
        if(samples<=lower||samples-lower>2041) return DATA_ERROR;
        return PASS;
      }
      if(!fat.seek(f,off+size+(size&1))) return READ_ERROR;
    }
    return CHUNK_ERROR;
  }
};
