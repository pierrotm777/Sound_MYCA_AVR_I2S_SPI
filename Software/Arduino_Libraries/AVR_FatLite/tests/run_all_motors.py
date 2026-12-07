#!/usr/bin/env python3
'''Test all 16 converted motors using synthetic FAT32 volumes. No AVR timing simulation. Pass the ZIP with ENGINES at its root.'''
from pathlib import Path
import sys, tempfile, subprocess, zipfile
root=Path(__file__).resolve().parents[1]
# Import image builder without running its test suite.
ns={'__file__':str(root/'tests/run_host.py')}
exec((root/'tests/run_host.py').read_text().split('with tempfile.TemporaryDirectory() as tmp:')[0],ns)
with tempfile.TemporaryDirectory() as tmp, zipfile.ZipFile(sys.argv[1]) as z:
    tmp=Path(tmp); exe=tmp/'engine'; img=tmp/'card.img'
    subprocess.run(['g++','-std=c++11','-O2','-Wall','-Wextra','-Werror','-pedantic','-DAVR_SD_STREAM_HOST_TEST','-I'+str(root/'tests/mock'),'-I'+str(root/'src'),str(root/'src/AVR_FatLite.cpp'),str(root/'src/AVR_SD_Stream.cpp'),str(root/'tests/test_all_engine.cpp'),'-o',str(exe)],check=True)
    names=sorted({n.split('/')[1] for n in z.namelist() if n.startswith('ENGINES/') and n.endswith('/IDL.WAV')})
    for name in names:
        for k,f in [('sta','STA'),('motor','IDL'),('stp','STP')]:ns[k]=z.read(f'ENGINES/{name}/{f}.WAV')
        for typ,part,spc in [(32,False,1),(32,True,64)]:
            ns['image'](img,typ,part,spc)
            print(f'{name} FAT{typ} MBR={part} spc={spc}',flush=True)
            subprocess.run([str(exe),str(img)],check=True)
