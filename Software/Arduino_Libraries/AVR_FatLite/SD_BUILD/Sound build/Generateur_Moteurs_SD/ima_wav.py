# -*- coding: utf-8 -*-
"""Encodeur IMA WAV — repris du générateur auxiliaires SD V2.0."""
from pathlib import Path
from math import gcd
import os
import re
import struct
import tempfile
import unicodedata
import numpy as np
import soundfile as sf
from scipy.signal import resample_poly

RATE, BLOCK, SPB, MAX_SAMPLES = 8000, 1024, 2041, 65535
# Table IMA standard, identique au générateur FRAM d’origine.
STEP = [7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767]
IDX = [-1,-1,-1,-1,2,4,6,8]

def advance(p, i, c):
    s = STEP[i]
    d = (s>>3) + ((s>>2) if c&1 else 0) + ((s>>1) if c&2 else 0) + (s if c&4 else 0)
    return max(-32768,min(32767,p-d if c&8 else p+d)), max(0,min(88,i+IDX[c&7]))

def encode_blocks(samples):
    """IMA WAV mono: header per block, low nibble first, full final block."""
    n = len(samples)
    if not 2 <= n <= MAX_SAMPLES: raise ValueError('Durée hors limite (2 à 65 535 échantillons).')
    data = bytearray(); decoded = []; i = 0
    for off in range(0,n,SPB):
        block = samples[off:off+SPB]
        real = len(block); p = int(block[0])
        data += struct.pack('<hBB',p,i,0); decoded.append(p)
        codes = bytearray(BLOCK-4)
        for j in range(SPB-1):
            x = int(block[min(j+1,real-1)])
            d = x-p; c = 8 if d<0 else 0; d = abs(d); s = STEP[i]
            for bit,t in ((4,s),(2,s>>1),(1,s>>2)):
                if d>=t: c |= bit; d -= t
            p,i = advance(p,i,c)
            if j+1<real: decoded.append(p)
            codes[j//2] |= c << (4 if j&1 else 0)
        data += codes
    return bytes(data), decoded

def make_wav(samples):
    data,decoded = encode_blocks(samples)
    def chunk(tag, payload):
        return tag+struct.pack('<I',len(payload))+payload+(b'\0' if len(payload)&1 else b'')
    fmt = struct.pack('<HHIIHHHH',0x11,1,RATE,(RATE*BLOCK)//SPB,BLOCK,4,2,SPB)
    body = b'WAVE'+chunk(b'fmt ',fmt)+chunk(b'fact',struct.pack('<I',len(samples)))+chunk(b'data',data)
    return b'RIFF'+struct.pack('<I',len(body))+body,decoded

def convert(path, gain=100, normalize=True, start=0, end=0):
    if not np.isfinite([gain,start,end]).all() or gain<0 or start<0 or end<0 or (end and end<=start):
        raise ValueError('Gain ou découpage invalide.')
    with sf.SoundFile(str(path)) as src:
        rate=src.samplerate
        first=min(len(src),round(start*rate)); last=min(len(src),round(end*rate)) if end else len(src)
        frames=max(0,last-first)
        if not frames: raise ValueError('Son vide : vérifier début et fin.')
        if (frames*RATE+rate-1)//rate>MAX_SAMPLES:
            raise ValueError(f'Son trop long ({frames/rate:.3f} s). Régler Fin pour obtenir au plus {MAX_SAMPLES/RATE:.6f} s (65 535 échantillons).')
        src.seek(first); data=src.read(frames,dtype='float64',always_2d=True)
    if not np.isfinite(data).all(): raise ValueError('Le WAV contient des valeurs non finies.')
    g=gcd(RATE,rate)
    mono=resample_poly(data.mean(axis=1),RATE//g,rate//g,window=('kaiser',8.6))
    peak=float(np.max(np.abs(mono)))
    if normalize and peak>0: mono*=0.90/peak
    mono*=gain/100
    if not np.isfinite(mono).all(): raise ValueError('Gain trop élevé.')
    clipped=int(np.count_nonzero((mono>32767/32768)|(mono< -1)))
    a=np.clip(np.rint(mono*32768),-32768,32767).astype(np.int32).tolist()
    wav,decoded=make_wav(a)
    return dict(samples=len(a),wav=wav,clipped=clipped,peak=max(map(abs,decoded))/32768, pcm=a)

