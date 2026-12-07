#!/usr/bin/env python3
from pathlib import Path
import subprocess, tempfile
r=Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'sdhc'
    subprocess.run(['g++','-std=c++11','-Wall','-Wextra','-Werror','-pedantic','-I'+str(r/'tests/mock'),'-I'+str(r/'src'),str(r/'src/AVR_SD_SPI.cpp'),str(r/'tests/test_sdhc.cpp'),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
