@echo off
rem Builds everything that can be built from source: the loader (needs VS 2022 C compiler), the control panel.
setlocal
echo === loader ===
call "%~dp0loader\build.bat"
if errorlevel 1 exit /b 1
echo === control panel ===
call "%~dp0tools\UnhobbleX\build.bat"
if errorlevel 1 exit /b 1
rem the release is one file: the panel with the loader inside it
if not exist "%~dp0dist" mkdir "%~dp0dist"
copy /y "%~dp0tools\UnhobbleX\UnhobbleX.exe" "%~dp0dist\UnhobbleX.exe" >nul || exit /b 1
echo dist\UnhobbleX.exe updated
if /i not "%~1"=="--no-pause" pause
