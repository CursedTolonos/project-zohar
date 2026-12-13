@echo off
setlocal
cd /d "%~dp0"
echo Episode I - Albedo Visual Restoration
echo This installs PyAV, OpenCV and NumPy locally with pip on first use.
if exist ".venv\Scripts\python.exe" goto deps
where py >nul 2>nul
if errorlevel 1 goto fallback
py -3.14 -m venv .venv
if errorlevel 1 goto fallback
goto deps
:fallback
python -m venv .venv
if errorlevel 1 goto fail
:deps
".venv\Scripts\python.exe" -m pip install --disable-pip-version-check --only-binary=:all: -r requirements.txt
if errorlevel 1 goto fail
choice /C YN /M "Include the experimental restored effects with English voices"
if errorlevel 3 goto fail
if errorlevel 2 goto original
".venv\Scripts\python.exe" -B build.py
goto done
:original
".venv\Scripts\python.exe" -B build.py --original-audio
:done
if errorlevel 1 goto fail
pause
exit /b 0
:fail
echo Build failed. See the message above and README.md.
pause
exit /b 1
