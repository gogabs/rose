@echo off
rem Remove as vozes do Rose do SAPI 5. Pede administrador.
net session >nul 2>&1
if errorlevel 1 (
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)
regsvr32 /s /u "%~dp0x64\rose_sapi.dll"
if exist "%windir%\SysWOW64\regsvr32.exe" "%windir%\SysWOW64\regsvr32.exe" /s /u "%~dp0x86\rose_sapi.dll"
echo Vozes do Rose removidas.
pause