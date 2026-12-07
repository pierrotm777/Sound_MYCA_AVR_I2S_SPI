@echo off
setlocal
cd /d "%~dp0"
set "APP=Generateur_Auxiliaires_SD"
set "PY=py -3.12"
%PY% -c "import sys" >nul 2>&1
if errorlevel 1 set "PY=py -3"
%PY% -c "import sys" >nul 2>&1
if errorlevel 1 set "PY=python"
%PY% -c "import sys, struct, tkinter; assert sys.version_info.major == 3 and struct.calcsize('P') == 8"
if errorlevel 1 goto error
if not exist ".venv-build\Scripts\python.exe" (
  %PY% -m venv .venv-build
  if errorlevel 1 goto error
)
set "VPY=.venv-build\Scripts\python.exe"
"%VPY%" -m pip install --upgrade pip
if errorlevel 1 goto error
"%VPY%" -m pip install numpy scipy soundfile pyinstaller
if errorlevel 1 goto error
"%VPY%" -c "import tkinter, numpy, scipy, soundfile, winsound"
if errorlevel 1 goto error
"%VPY%" -m pip freeze > versions-build.txt
if exist "dist\%APP%.exe" del /q "dist\%APP%.exe"
if exist "dist\%APP%.exe" goto error
"%VPY%" -m PyInstaller --clean --noconfirm --onefile --windowed --noupx --collect-all soundfile --collect-all _soundfile_data --name "%APP%" "%APP%.py"
if errorlevel 1 goto error
if not exist "dist\%APP%.exe" goto error
echo.
echo EXE cree : "%CD%\dist\%APP%.exe"
pause
exit /b 0
:error
echo.
echo ECHEC : verifier Python 64 bits, les dependances et le message ci-dessus.
pause
exit /b 1
