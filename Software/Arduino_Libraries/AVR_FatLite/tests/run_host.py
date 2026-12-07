#!/usr/bin/env python3
"""Synthetic FAT images; no actual SD device is accessed. Requires Python3 and g++."""
from pathlib import Path
import struct, subprocess, tempfile, wave, io
root=Path(__file__).resolve().parents[1]
motor=(root/'SD_TEST/ENGINES/VAPEUR/IDL.WAV').read_bytes()
aux=(root/'SD_TEST/AUXILIAR/TEST.WAV').read_bytes()
sta=(root/'SD_TEST/ENGINES/VAPEUR/STA.WAV').read_bytes()
stp=(root/'SD_TEST/ENGINES/VAPEUR/STP.WAV').read_bytes()
def pcm(bits):
    out=io.BytesIO()
    with wave.open(out,'wb') as f:
        f.setnchannels(1); f.setsampwidth(bits//8); f.setframerate(8000); f.writeframes(bytes(3*bits//8))
    b=out.getvalue(); return b+(b'\0' if len(b)%2 else b'') if len(b)%2==0 else b[:4]+struct.pack('<I',len(b)+1-8)+b[8:]+b'\0'
def image(path,typ,partition,spc=1,fragmented=False):
    count=5000 if typ==16 else 66000; reserved=1 if typ==16 else 32
    fsz=(count+2+(255 if typ==16 else 127))//(256 if typ==16 else 128)
    rootsecs=4 if typ==16 else 0; nf=2; data=reserved+nf*fsz+rootsecs; total=data+count*spc; base=2048 if partition else 0
    with open(path,'wb') as f:
        f.truncate((base+total)*512)
        def put(sec,b): f.seek(sec*512); f.write(b)
        if partition:
            m=bytearray(512); m[450]=0x06 if typ==16 else 0x0c; struct.pack_into('<II',m,454,base,total); m[510:]=b'\x55\xaa'; put(0,m)
        boot=bytearray(512);boot[:3]=b'\xeb\x3c\x90';boot[3:11]=b'MSDOS5.0'; struct.pack_into('<HBHBH',boot,11,512,spc,reserved,nf,64 if typ==16 else 0)
        struct.pack_into('<I',boot,32,total); boot[21]=0xf8
        if typ==16: struct.pack_into('<H',boot,22,fsz)
        else: struct.pack_into('<IHHI',boot,36,fsz,0x81,0,2) # nonmirrored, active FAT #1
        boot[510:]=b'\x55\xaa';put(base,boot)
        fat=bytearray(fsz*512);end=0xffff if typ==16 else 0x0fffffff
        def setfat(c,v):struct.pack_into('<H' if typ==16 else '<I',fat,c*(2 if typ==16 else 4),v)
        def writecluster(c,b):put(base+data+(c-2)*spc,b.ljust(512*spc,b'\0'))
        setfat(0,end-7);setfat(1,end);setfat(2,end);setfat(3,end);setfat(4,end);setfat(5,end)
        def entry(name,attr,c,size=0):
            parts=name.split('.'); e=bytearray(32);e[:11]=parts[0].ljust(8).encode()+ (parts[1] if len(parts)>1 else '').ljust(3).encode();e[11]=attr;struct.pack_into('<H',e,20,c>>16);struct.pack_into('<HI',e,26,c&65535,size);return e
        def file(name,b,first,step):
            chunk=512*spc
            chain=[first+i*step for i in range((len(b)+chunk-1)//chunk)]
            for i,c in enumerate(chain):setfat(c,chain[i+1] if i+1<len(chain) else end);writecluster(c,b[chunk*i:chunk*(i+1)])
            return entry(name,0x20,first,len(b))
        r=entry('ENGINES',0x10,5)+entry('AUXILIAR',0x10,4)
        r+=file('PCM8.WAV',pcm(8),200,1)+file('PCM16.WAV',pcm(16),201,1)+file('BROKEN.WAV',b'RIFF'+b'\xff'*12,202,1)
        writecluster(203,b'B'*512);setfat(203,end);r+=entry('BADCHAIN.BIN',0x20,203,600)
        if typ==16:put(base+reserved+nf*fsz,r.ljust(rootsecs*512,b'\0'))
        else:writecluster(2,r)
        writecluster(5,entry('VAPEUR',0x10,3));writecluster(3,file('IDL.WAV',motor,10,3 if fragmented else 1)+file('STA.WAV',sta,300,1)+file('STP.WAV',stp,500,1));writecluster(4,file('TEST.WAV',aux,100,3 if fragmented else 1))
        if typ==16:put(base+reserved,fat)
        put(base+reserved+fsz,fat)
with tempfile.TemporaryDirectory() as tmp:
    tmp=Path(tmp); exe=tmp/'test'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-pedantic','-I'+str(root/'src'),str(root/'src/AVR_FatLite.cpp'),str(root/'tests/test_host.cpp'),'-o',str(exe)],check=True)
    stream=tmp/'stream'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-pedantic','-DAVR_SD_STREAM_HOST_TEST','-I'+str(root/'tests/mock'),'-I'+str(root/'src'),str(root/'src/AVR_FatLite.cpp'),str(root/'src/AVR_SD_Stream.cpp'),str(root/'tests/test_stream.cpp'),'-o',str(stream)],check=True)
    engine=tmp/'engine'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-pedantic','-DAVR_SD_STREAM_HOST_TEST','-I'+str(root/'tests/mock'),'-I'+str(root/'src'),str(root/'src/AVR_FatLite.cpp'),str(root/'src/AVR_SD_Stream.cpp'),str(root/'tests/test_engine.cpp'),'-o',str(engine)],check=True)
    aux_test=tmp/'aux'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-pedantic','-DAVR_SD_STREAM_HOST_TEST','-I'+str(root/'tests/mock'),'-I'+str(root/'src'),str(root/'src/AVR_FatLite.cpp'),str(root/'src/AVR_SD_Stream.cpp'),str(root/'tests/test_aux.cpp'),'-o',str(aux_test)],check=True)
    for typ,part,spc,fragmented in [(16,False,1,False),(16,True,1,False),(32,False,1,True),(32,False,1,False),(32,True,1,False),(32,True,64,False)]:
        img=tmp/'card.img';image(img,typ,part,spc,fragmented); print(f'Testing FAT{typ}, MBR={part}, spc={spc}, fragmented={fragmented}',flush=True)
        subprocess.run([str(exe),str(img),str(typ),str(root/'SD_TEST/ENGINES/VAPEUR/IDL.WAV'),str(root/'SD_TEST/AUXILIAR/TEST.WAV'),str(int(fragmented)),str(spc)],check=True)
        if typ!=32: continue
        subprocess.run([str(stream),str(img),str(int(fragmented))],check=True)
        if fragmented: continue
        subprocess.run([str(engine),str(img)],check=True)
        subprocess.run([str(aux_test),str(img)],check=True)
