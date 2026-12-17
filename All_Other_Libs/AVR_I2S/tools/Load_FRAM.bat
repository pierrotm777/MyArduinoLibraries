@echo off
cd /d "%~dp0"
py -3 -c "import serial" >nul 2>&1
if errorlevel 1 py -3 -m pip install pyserial
if errorlevel 1 goto end
py -3 Load_FRAM.py
:end
pause
