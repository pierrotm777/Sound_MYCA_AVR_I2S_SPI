# -*- coding: utf-8 -*-
"""Générateur de moteurs SD, AVR_I2S_SPI V0.3.9."""
from pathlib import Path
import os, re, tempfile
import numpy as np
from ima_wav import RATE, MAX_SAMPLES, convert, make_wav
VERSION = '1.0.0'
PHASES = ('STA','IDL','STP')

def motor_name(name):
    n=name.strip().upper()
    if not re.fullmatch(r'[A-Z0-9_-]{1,8}',n):
        raise ValueError('Nom moteur : 1 à 8 caractères A-Z, 0-9, _ ou - (sans espace).')
    if n in {'CON','PRN','AUX','NUL',*(f'{p}{i}' for p in ('COM','LPT') for i in range(1,10))}:
        raise ValueError('Nom réservé sous Windows.')
    return n

def auto_stop(idl):
    # Use end of IDL, at most 0.5 s, and fade to exactly zero.
    a=np.asarray(idl['pcm'][-RATE//2:],dtype=float)
    a=np.rint(a*np.linspace(1,0,len(a))).astype(np.int32).tolist()
    wav,decoded=make_wav(a)
    return dict(samples=len(a),wav=wav,clipped=0,peak=max(map(abs,decoded))/32768,pcm=a)

def prepare(specs, generate_stop=False):
    clips={}
    for phase in PHASES:
        if phase=='STP' and generate_stop:
            if specs.get(phase): raise ValueError('Choisir STP source OU arrêt automatique.')
            clips[phase]=auto_stop(clips['IDL']); continue
        if not specs.get(phase): raise ValueError(f'{phase} : fichier source obligatoire.')
        try: clips[phase]=convert(*specs[phase])
        except Exception as e: raise ValueError(f'{phase} : {e}') from e
    return clips

def target_dir(dest,name):
    root=Path(dest)
    return (root if root.name.upper()=='ENGINES' else root/'ENGINES')/motor_name(name)

def export_motor(folder, clips, sources, overwrite=False):
    folder=Path(folder)
    targets={k:folder/(k+'.WAV') for k in PHASES}
    src={Path(p).resolve() for p in sources}
    if any(p.resolve() in src for p in targets.values()):
        raise ValueError('Un fichier source serait écrasé. Choisir un autre dossier ou nom moteur.')
    if any(p.exists() for p in targets.values()) and not overwrite:
        raise FileExistsError('Ce moteur existe déjà. Confirmer le remplacement.')
    folder.mkdir(parents=True,exist_ok=True)
    staged={}
    try:
        for k,p in targets.items():
            fd,tmp=tempfile.mkstemp(prefix='MOT_',suffix='.tmp',dir=folder)
            staged[k]=Path(tmp)
            with os.fdopen(fd,'wb') as f:f.write(clips[k]['wav'])
        for k,p in targets.items():os.replace(staged[k],p)
    finally:
        for p in staged.values():p.unlink(missing_ok=True)
    return folder

def start_gui():
    import tkinter as tk
    from tkinter import ttk,filedialog,messagebox
    class App:
        def __init__(self,r):
            self.r=r; r.title('Générateur moteurs SD V'+VERSION);r.geometry('990x530');r.minsize(890,510)
            f=ttk.Frame(r,padding=16);f.pack(fill='both',expand=True)
            ttk.Label(f,text='Sons moteur — Carte SD',font=('Segoe UI',16,'bold')).pack(anchor='w')
            ttk.Label(f,text='STA / IDL / STP   |   IMA ADPCM 4 bits • mono 8 kHz • 8,19 s max par fichier').pack(anchor='w',pady=(4,12))
            line=ttk.Frame(f);line.pack(fill='x',pady=4);self.name=tk.StringVar(value='MOTEUR')
            ttk.Label(line,text='Nom moteur (8 caractères max) :').pack(side='left');ttk.Entry(line,textvariable=self.name,width=12).pack(side='left',padx=8)
            ttk.Button(line,text='Choisir dossier source…',command=self.pick_source_folder).pack(side='right')
            table=ttk.Frame(f);table.pack(fill='x',pady=8);table.columnconfigure(1,weight=1);self.rows={}
            for i,t in enumerate(('Phase','Fichier source WAV','','Normaliser','Gain %','Début (s)','Fin (s)')):ttk.Label(table,text=t).grid(row=0,column=i,padx=3,sticky='w')
            for i,k in enumerate(PHASES,1):
                p=tk.StringVar();n=tk.BooleanVar(value=False);g=tk.StringVar(value='100');s=tk.StringVar(value='0');e=tk.StringVar(value='0')
                self.rows[k]=(p,n,g,s,e)
                ttk.Label(table,text=k).grid(row=i,column=0,padx=3,pady=5,sticky='w')
                ttk.Entry(table,textvariable=p).grid(row=i,column=1,sticky='ew',padx=3)
                ttk.Button(table,text='…',width=3,command=lambda p=p:self.pick(p)).grid(row=i,column=2)
                ttk.Checkbutton(table,variable=n).grid(row=i,column=3)
                for c,v in ((4,g),(5,s),(6,e)):ttk.Entry(table,textvariable=v,width=9).grid(row=i,column=c,padx=3)
            self.auto=tk.BooleanVar(value=False)
            ttk.Checkbutton(f,text='STP automatique : fondu de fin IDL (0,5 s max), laisser STP source vide.',variable=self.auto).pack(anchor='w')
            ttk.Label(f,text='Fin = 0 : fin du fichier. Normalisation facultative à 90 % avant le gain. Aucun fondu appliqué à IDL.').pack(anchor='w',pady=4)
            dest=ttk.Frame(f);dest.pack(fill='x',pady=8);self.dest=tk.StringVar()
            ttk.Label(dest,text='Racine SD / dossier de sortie :').pack(side='left');ttk.Entry(dest,textvariable=self.dest).pack(side='left',fill='x',expand=True,padx=6)
            ttk.Button(dest,text='Parcourir…',command=self.pick_dest).pack(side='left')
            line=ttk.Frame(f);line.pack(fill='x',pady=6)
            ttk.Button(line,text='Analyser',command=lambda:self.run(False)).pack(side='left')
            ttk.Button(line,text='Générer le moteur SD',command=lambda:self.run(True)).pack(side='left',padx=8)
            self.status=tk.Text(f,height=8,wrap='word',font=('Consolas',10),state='disabled');self.status.pack(fill='both',expand=True)
            self.report('Choisir STA, IDL et STP, ou un dossier contenant ces WAV. Les sources sont conservées.')
        def report(self,s):
            self.status.configure(state='normal');self.status.delete('1.0','end');self.status.insert('end',s);self.status.configure(state='disabled')
        def pick(self,p):
            v=filedialog.askopenfilename(filetypes=[('WAV','*.wav'),('Tous les fichiers','*.*')]);
            if v:p.set(v)
        def pick_source_folder(self):
            v=filedialog.askdirectory(title='Dossier source du moteur')
            if not v:return
            d=Path(v);files={p.name.upper():p for p in d.iterdir() if p.is_file()}
            for k,(p,*_) in self.rows.items():p.set(str(files[k+'.WAV']) if k+'.WAV' in files else '')
            try:self.name.set(motor_name(d.name))
            except ValueError:pass
            self.auto.set(False)
        def pick_dest(self):
            v=filedialog.askdirectory(title='Racine SD ou dossier de préparation')
            if v:self.dest.set(v)
        def run(self,export):
            try:
                name=motor_name(self.name.get());self.name.set(name);specs={}
                for k,(p,n,g,s,e) in self.rows.items():
                    if p.get().strip():
                        val=lambda v:float(v.get().replace(',','.'))
                        specs[k]=(Path(p.get().strip().strip('"')),val(g),n.get(),val(s),val(e))
                clips=prepare(specs,self.auto.get());lines=[]
                for k,a in clips.items():lines.append(f"{k}.WAV  {a['samples']/RATE:.3f} s  {len(a['wav']):5d} o  crête {100*a['peak']:.1f} %  écrêtés : {a['clipped']}")
                if self.auto.get():lines.append('STP : fondu automatique, pas un enregistrement réel.')
                lines.append(f'Destination : ENGINES/{name}/');self.report('\n'.join(lines))
                if not export:return
                if any(a['clipped'] for a in clips.values()) and not messagebox.askyesno('Écrêtage','Certains sons sont écrêtés. Exporter quand même ?'):return
                if not self.dest.get().strip():self.pick_dest()
                if not self.dest.get().strip():return
                d=target_dir(self.dest.get().strip().strip('"'),name)
                exists=any((d/(k+'.WAV')).exists() for k in PHASES)
                if exists and not messagebox.askyesno('Remplacement',f'Remplacer les trois sons de {name} ? Les autres moteurs restent inchangés.'):return
                export_motor(d,clips,[v[0] for v in specs.values()],overwrite=exists)
                self.report('\n'.join(lines)+f'\nExport terminé : {d}\nConsole Arduino : m {name}')
                messagebox.showinfo('Export terminé',f'Moteur créé dans {d}')
            except Exception as exc:self.report(str(exc));messagebox.showerror('Conversion',str(exc))
    r=tk.Tk();App(r);r.mainloop()
if __name__=='__main__':start_gui()
