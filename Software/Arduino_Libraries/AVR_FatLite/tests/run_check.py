#!/usr/bin/env python3
from pathlib import Path
import subprocess,tempfile,struct
r=Path(__file__).resolve().parents[1]
# Reuse actual synthetic FAT builder. Build a deliberately bad card.
source=(r/'tests/run_host.py').read_text().split('with tempfile.TemporaryDirectory() as tmp:')[0]
old="writecluster(5,entry('VAPEUR',0x10,3));writecluster(3,file('IDL.WAV',motor,10,3 if fragmented else 1)+file('STA.WAV',sta,300,1)+file('STP.WAV',stp,500,1));writecluster(4,file('TEST.WAV',aux,100,3 if fragmented else 1))"
new="""writecluster(5,entry('VAPEUR',0x10,3))
        writecluster(3,file('IDL.WAV',motor,10,3)+file('STA.WAV',sta,300,1))
        rate=bytearray(aux); i=rate.index(b'fmt ');struct.pack_into('<I',rate,i+12,16000)
        long=bytearray(aux); i=long.index(b'fact');struct.pack_into('<I',long,i+8,2400001)
        idx=bytearray(aux); i=idx.index(b'data');idx[i+10]=89
        writecluster(4,file('9_TEST.WAV',aux,100,1)+file('9_DUP.WAV',aux,600,1)+file('10_RATE.WAV',rate,700,1)+file('11_PCM.WAV',pcm(8),800,1)+file('12_LONG.WAV',long,900,1)+file('13_BAD.WAV',b'NOT RIFF',1000,1)+file('14_IDX.WAV',idx,1100,1)+file('1_TEST.WAV',aux,1200,1))"""
assert old in source
ns={'__file__':str(r/'tests/run_host.py')};exec(source.replace(old,new),ns)
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'check';img=Path(d)/'card.img'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-pedantic','-I'+str(r/'src'),'-I'+str(r/'examples/SD_WAV_Check'),str(r/'src/AVR_FatLite.cpp'),str(r/'tests/test_check.cpp'),'-o',str(exe)],check=True)
    for part in (False,True):
        ns['image'](img,32,part,1)
        subprocess.run([str(exe),str(img)],check=True)
