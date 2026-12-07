# -*- coding: utf-8 -*-
"""Générateur auxiliaires SD V2.1 — AVR_I2S_SPI 0.4.0 / FatLite 0.1.11."""
from pathlib import Path
from math import gcd
import os
import re
import struct
import tempfile
import unicodedata
import wave
import numpy as np
import soundfile as sf
from scipy.signal import resample_poly

VERSION = '2.1.0'
RATE, BLOCK, SPB, MAX_SAMPLES = 8000, 1024, 2041, 65535
# Table IMA standard, identique au générateur FRAM d’origine.
STEP = [7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767]
IDX = [-1,-1,-1,-1,2,4,6,8]

def advance(p, i, c):
    s = STEP[i]
    d = (s>>3) + ((s>>2) if c&1 else 0) + ((s>>1) if c&2 else 0) + (s if c&4 else 0)
    return max(-32768,min(32767,p-d if c&8 else p+d)), max(0,min(88,i+IDX[c&7]))

def output_name(sw, label):
    if sw not in range(9,17): raise ValueError('Bouton hors plage SW9–SW16.')
    prefix = f'{sw}_'
    ascii_name = unicodedata.normalize('NFKD', str(label)).encode('ascii','ignore').decode().upper()
    name = re.sub(r'[^A-Z0-9_-]+','_',ascii_name).strip('_-')
    return prefix + (name or 'SON')[:8-len(prefix)] + '.WAV'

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

def convert(path, gain=100, normalize=True, start=0, end=0, speed=100):
    # Modifier la vitesse AVANT le rééchantillonnage et l’encodage ADPCM.
    # Un pourcentage entier évite les rapports de rééchantillonnage énormes.
    if not np.isfinite(speed) or not 50 <= speed <= 100 or speed != int(speed):
        raise ValueError('Vitesse : saisir un entier entre 50 et 100 %.')
    speed=int(speed)
    if not np.isfinite([gain,start,end]).all() or gain<0 or start<0 or end<0 or (end and end<=start):
        raise ValueError('Gain ou découpage invalide.')
    with sf.SoundFile(str(path)) as src:
        rate=src.samplerate
        first=min(len(src),round(start*rate)); last=min(len(src),round(end*rate)) if end else len(src)
        frames=max(0,last-first)
        if not frames: raise ValueError('Son vide : vérifier début et fin.')
        up=RATE*100; down=rate*speed
        if (frames*up+down-1)//down>MAX_SAMPLES:
            raise ValueError(f'Son trop long après correction à {speed} % ({frames*100/(rate*speed):.3f} s). Régler Fin ou la vitesse pour obtenir au plus {MAX_SAMPLES/RATE:.6f} s (65 535 échantillons).')
        src.seek(first); data=src.read(frames,dtype='float64',always_2d=True)
    if not np.isfinite(data).all(): raise ValueError('Le WAV contient des valeurs non finies.')
    g=gcd(up,down)
    mono=resample_poly(data.mean(axis=1),up//g,down//g,window=('kaiser',8.6))
    peak=float(np.max(np.abs(mono)))
    if normalize and peak>0: mono*=0.90/peak
    mono*=gain/100
    if not np.isfinite(mono).all(): raise ValueError('Gain trop élevé.')
    clipped=int(np.count_nonzero((mono>32767/32768)|(mono< -1)))
    a=np.clip(np.rint(mono*32768),-32768,32767).astype(np.int32).tolist()
    wav,decoded=make_wav(a)
    return dict(samples=len(a),wav=wav,clipped=clipped,peak=max(map(abs,decoded))/32768,
                pcm=np.asarray(decoded,dtype='<i2').tobytes())

def conflicts(folder, sw):
    if not folder.exists(): return []
    return sorted(p for p in folder.iterdir() if p.is_file() and p.suffix.upper()=='.WAV' and p.stem.upper().startswith(f'{sw}_'))

def export_one(folder, sw, name, data, source):
    """Write new file before removing previous aliases; never touch source."""
    target=folder/name; old=conflicts(folder,sw)
    source=Path(source).resolve()
    if any(p.resolve()==source for p in old+[target]):
        raise ValueError(f'SW{sw} : choisir une autre destination pour préserver le WAV source.')
    fd,temp=tempfile.mkstemp(prefix='AUX_',suffix='.tmp',dir=folder)
    try:
        with os.fdopen(fd,'wb') as f: f.write(data)
        os.replace(temp,target)
        for p in old:
            if p.resolve()!=target.resolve(): p.unlink()
    finally:
        if os.path.exists(temp): os.unlink(temp)
    return target

def start_gui():
    import tkinter as tk
    from tkinter import ttk, filedialog, messagebox
    class App:
        def __init__(self,r):
            self.r=r; r.title('Générateur auxiliaires SD V'+VERSION); r.geometry('1200x690'); r.minsize(1080,620)
            self.preview_dir=None
            r.protocol('WM_DELETE_WINDOW',self.close)
            f=ttk.Frame(r,padding=15); f.pack(fill='both',expand=True)
            ttk.Label(f,text='Sons auxiliaires — Carte SD',font=('Segoe UI',16,'bold')).pack(anchor='w')
            ttk.Label(f,text='SW9 à SW16  |  IMA ADPCM 4 bits • mono 8 kHz • blocs 1024 octets • 8,19 s max par son').pack(anchor='w',pady=(4,12))
            table=ttk.Frame(f); table.pack(fill='x'); table.columnconfigure(1,weight=1)
            for c,t in enumerate(('Bouton','Fichier source WAV','','Nom libre','Normaliser','Gain %','Début (s)','Fin (s)','Vitesse %','Écouter')):
                ttk.Label(table,text=t).grid(row=0,column=c,padx=3,sticky='w')
            self.rows=[]
            for row,sw in enumerate(range(9,17),1):
                p=tk.StringVar(); label=tk.StringVar(); gain=tk.StringVar(value='100'); norm=tk.BooleanVar(value=True); start=tk.StringVar(value='0'); end=tk.StringVar(value='0'); speed=tk.StringVar(value='100')
                ttk.Label(table,text=f'SW{sw}').grid(row=row,column=0,padx=3,pady=5,sticky='w')
                ttk.Entry(table,textvariable=p).grid(row=row,column=1,sticky='ew',padx=3)
                ttk.Button(table,text='…',width=3,command=lambda p=p,l=label:self.pick(p,l)).grid(row=row,column=2,padx=2)
                ttk.Entry(table,textvariable=label,width=13).grid(row=row,column=3,padx=3)
                ttk.Checkbutton(table,variable=norm).grid(row=row,column=4)
                for c,v in ((5,gain),(6,start),(7,end)): ttk.Entry(table,textvariable=v,width=8).grid(row=row,column=c,padx=3)
                ttk.Spinbox(table,from_=50,to=100,increment=1,textvariable=speed,width=8).grid(row=row,column=8,padx=3)
                item=(sw,p,label,gain,norm,start,end,speed)
                self.rows.append(item)
                ttk.Button(table,text='▶',width=4,command=lambda item=item:self.preview(item)).grid(row=row,column=9,padx=3)
            ttk.Label(f,text='Laisser les lignes inutilisées vides. Fin = 0 : fin du fichier. Normalisation à 90 % avant le gain.').pack(anchor='w',pady=(8,2))
            ttk.Label(f,text='Vitesse : 100 % = originale ; 80 % = plus grave et 25 % plus long. Écouter : préécoute ADPCM décodée (Windows).').pack(anchor='w',pady=(0,2))
            ttk.Label(f,text='Le nom est raccourci automatiquement au format FAT 8.3. Le numéro SW est conservé.').pack(anchor='w')
            dest=ttk.Frame(f); dest.pack(fill='x',pady=(12,3)); self.folder=tk.StringVar()
            ttk.Label(dest,text='Dossier de sortie / racine SD :').pack(side='left')
            ttk.Entry(dest,textvariable=self.folder).pack(side='left',fill='x',expand=True,padx=6)
            ttk.Button(dest,text='Parcourir…',command=self.pick_dest).pack(side='left')
            line=ttk.Frame(f); line.pack(fill='x',pady=8)
            ttk.Button(line,text='Analyser',command=lambda:self.run(False)).pack(side='left')
            ttk.Button(line,text='Générer les WAV SD',command=lambda:self.run(True)).pack(side='left',padx=8)
            ttk.Button(line,text='Arrêter écoute',command=self.stop_preview).pack(side='left',padx=8)
            ttk.Button(line,text='Vider toutes les lignes',command=self.clear).pack(side='right')
            self.status=tk.Text(f,height=12,wrap='word',font=('Consolas',10),state='disabled'); self.status.pack(fill='both',expand=True)
            self.report('Choisir un ou plusieurs WAV. Aucun fichier ne sera créé pendant Analyse.')
        def report(self,s):
            self.status.configure(state='normal'); self.status.delete('1.0','end'); self.status.insert('end',s); self.status.configure(state='disabled')
        def pick(self,p,l):
            v=filedialog.askopenfilename(filetypes=[('Fichiers WAV','*.wav'),('Tous les fichiers','*.*')]);
            if v: p.set(v); l.set(Path(v).stem)
        def pick_dest(self):
            v=filedialog.askdirectory(title='Choisir la racine SD ou un dossier de préparation');
            if v:self.folder.set(v)
        def clear(self):
            self.stop_preview()
            for _,p,l,g,n,s,e,v in self.rows:p.set('');l.set('');g.set('100');n.set(True);s.set('0');e.set('0');v.set('100')
            self.report('Lignes vidées. Aucun fichier supprimé.')
        @staticmethod
        def convert_row(item):
            sw,p,l,g,n,s,e,v=item
            path=Path(p.get().strip().strip('"'))
            val=lambda var:float(var.get().replace(',','.'))
            return convert(path,val(g),n.get(),val(s),val(e),val(v))
        def stop_preview(self):
            if self.preview_dir is not None:
                import winsound
                winsound.PlaySound(None,0)
                self.preview_dir.cleanup()
                self.preview_dir=None
        def close(self):
            self.stop_preview()
            self.r.destroy()
        def preview(self,item):
            try:
                import winsound
                self.stop_preview()
                sw,p,*_=item
                if not p.get().strip(): raise ValueError('Choisir un fichier WAV.')
                a=self.convert_row(item)
                self.preview_dir=tempfile.TemporaryDirectory(prefix='AUX_PREVIEW_')
                preview=Path(self.preview_dir.name)/'preview.wav'
                # PCM 16 bits issu du décodeur IMA, sans padding du dernier bloc.
                with wave.open(str(preview),'wb') as f:
                    f.setnchannels(1); f.setsampwidth(2); f.setframerate(RATE)
                    f.writeframes(a['pcm'])
                winsound.PlaySound(str(preview),winsound.SND_FILENAME|winsound.SND_ASYNC|winsound.SND_NODEFAULT)
                self.report(f"Préécoute ADPCM SW{sw} : {a['samples']/RATE:.3f} s, vitesse {item[-1].get()} %.")
            except ImportError: messagebox.showerror('Préécoute','La préécoute intégrée nécessite Windows.')
            except Exception as exc:
                self.stop_preview()
                messagebox.showerror('Préécoute',str(exc))
        def run(self,export):
            try:
                clips=[]; errors=[]; lines=[]
                for item in self.rows:
                    sw,p,l,g,n,s,e,v=item
                    if not p.get().strip():continue
                    path=Path(p.get().strip().strip('"')); name=output_name(sw,l.get() or path.stem)
                    try:
                        a=self.convert_row(item); clips.append((sw,path,name,a))
                        lines.append(f"SW{sw}  {name:12s}  {a['samples']/RATE:.3f} s  {len(a['wav']):5d} o  vitesse {v.get()} %  crête {100*a['peak']:.1f} %  écrêtés : {a['clipped']}")
                    except Exception as exc:errors.append(f'SW{sw}: {exc}')
                self.report('\n'.join(lines+errors) or 'Aucun fichier sélectionné.')
                if errors: raise ValueError('Corriger les erreurs indiquées dans le rapport. Aucun export effectué.')
                if not clips or not export:return
                if any(a['clipped'] for _,_,_,a in clips) and not messagebox.askyesno('Écrêtage','Certains sons sont écrêtés. Exporter quand même ?'):return
                if not self.folder.get().strip():self.pick_dest()
                if not self.folder.get().strip():return
                folder=Path(self.folder.get().strip().strip('"'))
                if folder.name.upper()!='AUXILIAR':folder=folder/'AUXILIAR'
                # Validate all sources and replacement conflicts before writing any file.
                sources={p.resolve() for _,p,_,_ in clips}; old=[]
                for sw,p,name,a in clips:
                    existing=conflicts(folder,sw); old.extend(existing)
                    if any(q.resolve() in sources for q in existing+[folder/name]):raise ValueError('Un fichier source serait remplacé. Choisir un autre dossier de sortie.')
                if old and not messagebox.askyesno('Remplacement','Remplacer les WAV existants des boutons sélectionnés ?\n\n'+'\n'.join(p.name for p in old)+'\n\nLes autres boutons sont conservés.'):return
                folder.mkdir(parents=True,exist_ok=True)
                for sw,p,name,a in clips:export_one(folder,sw,name,a['wav'],p)
                self.report('\n'.join(lines)+f'\n\n{len(clips)} WAV exportés dans {folder}')
                messagebox.showinfo('Export terminé',f'{len(clips)} fichiers WAV créés dans :\n{folder}')
            except Exception as exc:messagebox.showerror('Conversion',str(exc))
    r=tk.Tk(); App(r); r.mainloop()

if __name__=='__main__':
    start_gui()
