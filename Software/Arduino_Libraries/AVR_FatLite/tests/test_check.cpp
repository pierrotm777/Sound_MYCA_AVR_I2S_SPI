#include "WavCheck.h"
#include <assert.h>
#include <cstdio>
#include <string>
#include <map>
#include <set>
static bool readSector(void *p,uint32_t lba,uint8_t *b) {
  FILE *f=static_cast<FILE*>(p);
  return !fseek(f,long(lba)*512,SEEK_SET)&&fread(b,1,512,f)==512;
}
static std::map<std::string,std::set<WavCheck::Reason>> results;
static void report(const char *p,WavCheck::Reason r,uint32_t d) {
  results[p].insert(r); printf("%s reason=%u detail=%lu\n",p,unsigned(r),static_cast<unsigned long>(d));
}
int main(int argc,char **argv) {
  assert(argc==2); FILE *f=fopen(argv[1],"rb"); assert(f);
  AVR_FatLite fat(readSector,f); assert(fat.mount()); WavCheck c(fat,report); c.run();
  #define EXPECT(path,r) assert(results[path].count(WavCheck::r))
  EXPECT("/ENGINES/VAPEUR/STA.WAV",PASS);
  EXPECT("/ENGINES/VAPEUR/IDL.WAV",FRAGMENTED);
  EXPECT("/ENGINES/VAPEUR/STP.WAV",MISSING);
  EXPECT("/AUXILIAR/9_TEST.WAV",PASS);
  EXPECT("/AUXILIAR/9_DUP.WAV",DUPLICATE);
  EXPECT("/AUXILIAR/10_RATE.WAV",RATE_ERROR);
  EXPECT("/AUXILIAR/11_PCM.WAV",CODEC_ERROR);
  EXPECT("/AUXILIAR/12_LONG.WAV",TOO_LONG);
  EXPECT("/AUXILIAR/13_BAD.WAV",RIFF_ERROR);
  EXPECT("/AUXILIAR/14_IDX.WAV",INDEX_ERROR);
  EXPECT("/AUXILIAR/1_TEST.WAV",AUX_NAME);
  EXPECT("/AUXILIAR/1_TEST.WAV",PASS);
  assert(c.good==4 && c.bad==9 && c.warnings==0);
  fclose(f); puts("WAV CHECK PASS");
}
