@echo off
rem Registra as vozes do Rose no SAPI 5 (64 e 32 bits). Pede administrador.
net session >nul 2>&1
if errorlevel 1 (
    powershell -NoProfile -Command "Start-Process -FilePath '%~f0' -Verb RunAs"
    exit /b
)
regsvr32 /s "%~dp0x64\rose_sapi.dll" || goto erro
if exist "%windir%\SysWOW64\regsvr32.exe" "%windir%\SysWOW64\regsvr32.exe" /s "%~dp0x86\rose_sapi.dll" || goto erro
echo Vozes do Rose instaladas: Rose Ambar, Rose Jade, Rose Onix e Rose Quartzo.
echo Nao mova nem apague esta pasta: o Windows usa as DLLs daqui.
pause
exit /b 0
:erro
echo Falha ao registrar as DLLs.
pause
exit /b 1