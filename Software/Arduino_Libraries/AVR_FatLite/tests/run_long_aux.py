#!/usr/bin/env python3
'''Actual FAT/SD stream and extracted production sample advancement, no AVR timing simulation.'''
from pathlib import Path
import subprocess,tempfile,struct
r=Path(__file__).resolve().parents[1]
source=(r/'tests/run_host.py').read_text().split('with tempfile.TemporaryDirectory() as tmp:')[0]
old="writecluster(5,entry('VAPEUR',0x10,3));writecluster(3,file('IDL.WAV',motor,10,3 if fragmented else 1)+file('STA.WAV',sta,300,1)+file('STP.WAV',stp,500,1));writecluster(4,file('TEST.WAV',aux,100,3 if fragmented else 1))"
new='''writecluster(5,entry('VAPEUR',0x10,3))
        def make(n):
            b=bytes((n+2040)//2041*1024)
            fmt=struct.pack('<HHIIHHHH',17,1,8000,4013,1024,4,2,2041)
            body=b'WAVEfmt '+struct.pack('<I',20)+fmt+b'fact'+struct.pack('<II',4,n)+b'data'+struct.pack('<I',len(b))+b
            return b'RIFF'+struct.pack('<I',len(body))+body
        writecluster(3,file('STA.WAV',sta,300,1)+file('IDL.WAV',motor,10,1)+file('STP.WAV',stp,500,1)+file('LONG.WAV',make(65536),600,1))
        names=[('9_ONE.WAV',1,1000),('10_BLOCK.WAV',2041,1100),('11_EDGE.WAV',65535,1200),('12_OVER.WAV',65536,1400),('13_MUSIC.WAV',2400000,2000),('14_TOOL.WAV',2400001,5000),('15_FRAG.WAV',65536,8000)]
        writecluster(4,b''.join(file(name,make(n),first,3 if name=='15_FRAG.WAV' else 1) for name,n,first in names))'''
assert old in source
ns={'__file__':str(r/'tests/run_host.py')};exec(source.replace(old,new),ns)
# Keep the actual mock SPI card, then compile the exact production decoder fragment.
base=(r/'tests/test_aux.cpp').read_text().split('#include "../../AVR_I2S_SPI/')[0]
prod=(r.parent/'AVR_I2S_SPI/src/AVR_I2S_SPI.cpp').read_text()
advance=prod[prod.index('static AVR_SD_Stream *sdSource;'):prod.index('uint8_t AVR_I2S_SPI::motorClip()')]
# Header/data are all zero in synthetic WAVs. Count advancement, not audio amplitude.
code=base+'''\n#include "WavCheck.h"
static int16_t imaPredictor; static uint8_t imaIndex,imaFraction; static uint16_t avr_i2s_spi_rc_step=262;
static bool mixMotorRequested=true,mixMotorRunning=true; static uint8_t avr_i2s_spi_mix_exit; static uint16_t avr_i2s_spi_ima_sample;
static void mixDecode(uint8_t c,int16_t&,uint8_t&){assert(c==0);}
static void mixMotorOutput(){}\n'''+advance+'''
static void report(const char*,WavCheck::Reason,uint32_t){}
int main(int argc,char **argv){
 assert(argc==2);img.open(argv[1],std::ios::binary);assert(img);
 AVR_FatLite fat(readSector,nullptr);assert(fat.mount());AVR_SD_SPI card(9,8000000);card.begin();AVR_SD_Stream stream;
 WavCheck checker(fat,report); AVR_FatLite::Wav w; AVR_FatLite::File f;uint32_t detail;
 const char *names[]={"/AUXILIAR/9_ONE.WAV","/AUXILIAR/10_BLOCK.WAV","/AUXILIAR/11_EDGE.WAV","/AUXILIAR/12_OVER.WAV","/AUXILIAR/13_MUSIC.WAV"};
 const uint32_t counts[]={1,2041,65535,65536,2400000};
 for(unsigned k=0;k<5;++k){
  assert(checker.check(names[k],detail)==WavCheck::PASS && detail==counts[k]);
  assert(fat.open(names[k],f)&&fat.wavIma8k(f,w)&&w.samples==counts[k]);
  assert(stream.prepare(fat,f,w,card,AVR_SD_Stream::AUX));assert(stream.samples(AVR_SD_Stream::AUX)==counts[k]);
  assert(stream.start());sdSource=&stream;sdClip=stream.firstClip();sdBlocksLeft=stream.blocks(sdClip);sdLastBlockSamples=stream.lastBlockSamples(sdClip);sdBlockLeft=0;sdHigh=0;
  mixMotorRequested=mixMotorRunning=true;avr_i2s_spi_mix_exit=0;imaFraction=0;
  assert(sdAdvance());uint32_t frames=0;
  while(!avr_i2s_spi_mix_exit){if(frames%8!=0&&frames%73!=0)stream.pump();avr_i2s_spi_sd_next();++frames;assert(frames<=counts[k]+2);}
  assert(!sdBlockLeft&&!sdBlocksLeft&&!stream.available()&&stream.error()==AVR_SD_Stream::OK);
  assert(frames==((counts[k]-1)*256UL+261)/262+1);stream.stop();
  printf("LONG AUX PASS %lu samples, %lu output steps, %u blocks, %u final samples\\n",(unsigned long)counts[k],(unsigned long)frames,stream.blocks(sdClip),sdLastBlockSamples);
 }
 assert(checker.check("/AUXILIAR/14_TOOL.WAV",detail)==WavCheck::TOO_LONG);
 assert(checker.check("/AUXILIAR/15_FRAG.WAV",detail)==WavCheck::FRAGMENTED);
 assert(checker.check("/ENGINES/VAPEUR/LONG.WAV",detail)==WavCheck::TOO_LONG);
 assert(fat.open("/ENGINES/VAPEUR/LONG.WAV",f)&&fat.wavIma8k(f,w));assert(!stream.prepare(fat,f,w,card,AVR_SD_Stream::STA)&&stream.error()==AVR_SD_Stream::TOO_LONG);
 // Interrupt a long auxiliary after crossing the old 16-bit limit.
 assert(fat.open(names[4],f)&&fat.wavIma8k(f,w));assert(stream.prepare(fat,f,w,card,AVR_SD_Stream::AUX)&&stream.start());
 sdClip=stream.firstClip();sdBlocksLeft=stream.blocks(sdClip);sdLastBlockSamples=stream.lastBlockSamples(sdClip);sdBlockLeft=0;sdHigh=0;imaFraction=0;mixMotorRequested=mixMotorRunning=true;avr_i2s_spi_mix_exit=0;assert(sdAdvance());
 for(uint32_t t=0;t<100000;++t){if(t%8!=0&&t%73!=0)stream.pump();avr_i2s_spi_sd_next();assert(!avr_i2s_spi_mix_exit);}
 // requestMixedExit() sets this flag; the AVR assembly observes it and exits.
 avr_i2s_spi_mix_exit=1;assert(stream.error()==AVR_SD_Stream::OK);stream.stop();
 const char *motorNames[]={"/ENGINES/VAPEUR/STA.WAV","/ENGINES/VAPEUR/IDL.WAV","/ENGINES/VAPEUR/STP.WAV"};
 for(unsigned k=0;k<3;++k){assert(fat.open(motorNames[k],f)&&fat.wavIma8k(f,w));assert(stream.prepare(fat,f,w,card,AVR_SD_Stream::Clip(k)));}
 assert(stream.start(true)&&stream.firstClip()==AVR_SD_Stream::IDL);stream.stop();puts("PASS: long playback cancellation, IDL resume, duration limits and fragmentation");
}
'''
with tempfile.TemporaryDirectory() as d:
 d=Path(d);exe=d/'long';src=d/'long.cpp';src.write_text(code);img=d/'card.img'
 subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-DAVR_SD_STREAM_HOST_TEST','-I'+str(r/'tests/mock'),'-I'+str(r/'src'),'-I'+str(r/'examples/SD_WAV_Check'),str(r/'src/AVR_FatLite.cpp'),str(r/'src/AVR_SD_Stream.cpp'),str(src),'-o',str(exe)],check=True)
 for part,spc in [(False,1),(True,64)]:
  ns['image'](img,32,part,spc);print(f'FAT32 MBR={part} sectors/cluster={spc}',flush=True);subprocess.run([str(exe),str(img)],check=True)
