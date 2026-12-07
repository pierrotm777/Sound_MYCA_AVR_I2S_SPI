@echo off
cd /d "%~dp0"
setlocal
set "PY=py -3"
%PY% -c "import sys" >nul 2>&1
if errorlevel 1 set "PY=python"
%PY% -c "import sys; assert sys.version_info.major == 3" >nul 2>&1
if errorlevel 1 goto error
%PY% -c "import numpy, scipy, soundfile, tkinter" >nul 2>&1
if errorlevel 1 (
  %PY% -m pip install numpy scipy soundfile
  if errorlevel 1 goto error
)
%PY% -c "import numpy, scipy, soundfile, tkinter" >nul 2>&1
if errorlevel 1 goto error
%PY% Generateur_Auxiliaires_SD.py
if errorlevel 1 goto error
exit /b 0
:error
echo Erreur : verifier Python 3, Tcl/Tk et les dependances numpy scipy soundfile.
pause
exit /b 1
