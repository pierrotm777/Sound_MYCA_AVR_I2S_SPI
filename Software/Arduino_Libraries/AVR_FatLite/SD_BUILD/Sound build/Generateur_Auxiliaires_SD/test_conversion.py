# -*- coding: utf-8 -*-
"""Tests sans interface graphique, carte SD ni Arduino."""
import tempfile, struct, io
from pathlib import Path
import numpy as np
import soundfile as sf
import Generateur_Auxiliaires_SD as g

def verify(wav,n):
    assert wav[:4]==b'RIFF' and wav[8:12]==b'WAVE'
    assert struct.unpack_from('<I',wav,4)[0]==len(wav)-8
    assert struct.unpack_from('<HHIIHHHH',wav,20)==(17,1,8000,4013,1024,4,2,2041)
    assert wav[40:44]==b'fact' and struct.unpack_from('<I',wav,48)[0]==n
    assert wav[52:56]==b'data'
    size=struct.unpack_from('<I',wav,56)[0]
    assert size==((n+2040)//2041)*1024 and len(wav)==60+size
    for off in range(60,len(wav),1024): assert wav[off+2]<=88 and wav[off+3]==0
    decoded,rate=sf.read(io.BytesIO(wav),dtype='int16')
    assert rate==8000 and len(decoded)>=n and len(decoded)<=((n+2040)//2041)*2041
    return decoded[:n]

def main():
    assert len(g.STEP)==89
    assert g.output_name(9,'Brume')=='9_BRUME.WAV'
    assert g.output_name(10,'Mouettes')=='10_MOUET.WAV'
    assert g.output_name(16,'Écho / sirène')=='16_ECHO_.WAV'
    for n in (2,2040,2041,2042,16000,65312,65535):
        x=np.rint(20000*np.sin(np.arange(n)*0.07)).astype('int16')
        wav,ref=g.make_wav(x); y=verify(wav,n)
        assert np.array_equal(y,np.asarray(ref,dtype='int16')),f'decoder mismatch {n}'
        print(f'PASS : {n} samples, {len(wav)} bytes')
    with tempfile.TemporaryDirectory() as td:
        d=Path(td); p=d/'stereo.wav'; sf.write(p,np.column_stack([np.ones(44100)*.3,np.ones(44100)*.2]),44100)
        a=g.convert(p,100,True,.1,.6); assert a['samples']==4000 and a['clipped']==0; verify(a['wav'],4000)
        b=g.convert(p,200,True); assert b['clipped']>0
        # V2.1 : ralentissement avant ADPCM ; durée, hauteur, PCM de préécoute.
        t=d/'tone.wav'; sf.write(t,.7*np.sin(2*np.pi*2500*np.arange(16000)/16000),16000)
        for speed in (100,90,80,50):
            c=g.convert(t,speed=speed)
            n=(8000*100+speed-1)//speed
            assert c['samples']==n
            y=verify(c['wav'],n)
            assert c['pcm']==y.astype('<i2').tobytes()
            freq=np.argmax(np.abs(np.fft.rfft(y*np.hanning(n))))*8000/n
            assert abs(freq-2500*speed/100)<2, (speed,freq)
            print(f'PASS : vitesse {speed} %, {n} samples, fréquence {freq:.1f} Hz, PCM de préécoute identique')
        for speed in (0,49,101,80.5,float('nan'),float('inf')):
            try:g.convert(t,speed=speed); raise AssertionError('invalid speed accepted')
            except ValueError:pass
        limit=d/'limit.wav'; sf.write(limit,np.zeros(52429),8000)
        assert g.convert(limit)['samples']==52429
        try:g.convert(limit,speed=80); raise AssertionError('slowed overflow accepted')
        except ValueError as exc:assert 'trop long' in str(exc)
        assert g.convert(limit,end=52428/8000,speed=80)['samples']==65535
        print('PASS : vitesses invalides, limite après ralentissement, découpage avant ralentissement')
        long=d/'long.wav'; sf.write(long,np.zeros(65536),8000)
        try:g.convert(long); raise AssertionError('long accepted')
        except ValueError:pass
        assert g.convert(long,end=1)['samples']==8000
        out=d/'AUXILIAR';out.mkdir();(out/'9_OLD.WAV').write_bytes(b'old');(out/'10_KEEP.WAV').write_bytes(b'keep')
        g.export_one(out,9,'9_TEST.WAV',a['wav'],p)
        assert not (out/'9_OLD.WAV').exists() and (out/'10_KEEP.WAV').read_bytes()==b'keep'
        assert (out/'9_TEST.WAV').read_bytes()==a['wav']
        try:g.export_one(out,9,'9_TEST.WAV',a['wav'],out/'9_TEST.WAV'); raise AssertionError('overwrite source')
        except ValueError:pass
    print('PASS : resampling, trim, gain, clipping, duration limit, selective export')
if __name__=='__main__':main()
