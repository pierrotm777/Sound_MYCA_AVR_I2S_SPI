# -*- coding: utf-8 -*-
import io, struct, tempfile
from pathlib import Path
import numpy as np
import soundfile as sf
import Generateur_Moteurs_SD as g
from ima_wav import make_wav, convert

def verify(wav,n):
    assert wav[:4]==b'RIFF' and wav[8:12]==b'WAVE'
    assert struct.unpack_from('<I',wav,4)[0]==len(wav)-8
    assert struct.unpack_from('<HHIIHHHH',wav,20)==(17,1,8000,4013,1024,4,2,2041)
    assert wav[40:44]==b'fact' and struct.unpack_from('<I',wav,48)[0]==n
    assert wav[52:56]==b'data'
    size=struct.unpack_from('<I',wav,56)[0]
    assert size==((n+2040)//2041)*1024 and len(wav)==60+size
    for off in range(60,len(wav),1024):assert wav[off+2]<=88 and wav[off+3]==0
    y,rate=sf.read(io.BytesIO(wav),dtype='int16');assert rate==8000 and len(y)>=n
    return y[:n]

def main():
    for n in (2,2040,2041,2042,16000,65312,65535):
        x=np.rint(20000*np.sin(np.arange(n)*.07)).astype('int16'); wav,ref=make_wav(x)
        assert np.array_equal(verify(wav,n),np.asarray(ref,dtype='int16'))
    print('PASS : en-têtes et décodage IMA indépendant, jusqu’à 65535 échantillons')
    assert g.motor_name(' scan-v12 ')=='SCAN-V12'
    for bad in ('TOO-LONG-1','AUX','A B','../X','é'):
        try:g.motor_name(bad);raise AssertionError(bad)
        except ValueError:pass
    with tempfile.TemporaryDirectory() as td:
        d=Path(td); p=d/'stereo.wav'; sf.write(p,np.column_stack([np.ones(44100)*.3,np.ones(44100)*.2]),44100)
        specs={'STA':(p,100,False,0,0),'IDL':(p,100,False,.1,.6)}
        clips=g.prepare(specs,True);assert clips['IDL']['samples']==4000 and clips['STP']['samples']==4000 and clips['STP']['pcm'][-1]==0
        for a in clips.values():verify(a['wav'],a['samples'])
        out=g.target_dir(d,'DIESEL'); assert out==d/'ENGINES/DIESEL'
        g.export_motor(out,clips,[p]);assert all((out/(k+'.WAV')).read_bytes()==a['wav'] for k,a in clips.items())
        try:g.export_motor(out,clips,[p]);raise AssertionError('unconfirmed overwrite')
        except FileExistsError:pass
        try:g.export_motor(out,clips,[out/'STA.WAV'],True);raise AssertionError('source overwrite')
        except ValueError:pass
        g.export_motor(out,clips,[p],True)
        long=d/'long.wav';sf.write(long,np.zeros(65536),8000)
        try:convert(long);raise AssertionError('too long')
        except ValueError:pass
        assert convert(long,end=1)['samples']==8000
        assert convert(p,200,True)['clipped']>0
    print('PASS : noms, resampling, découpage, STP automatique, écrêtage, limite, export protégé')
if __name__=='__main__':main()
