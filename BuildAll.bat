@echo off
rem Builds everything that can be built from source: the loader (needs VS 2022 C compiler), the control panel.
setlocal
echo === loader ===
call "%~dp0loader\build.bat"
if errorlevel 1 exit /b 1
echo === control panel ===
call "%~dp0tools\UnhobbleX\build.bat"
if errorlevel 1 exit /b 1
rem a copy of the panel in dist for local use; it finds the loader and scene scripts in this checkout (AppFiles in DataFolder.cs)
if not exist "%~dp0dist" mkdir "%~dp0dist"
copy /y "%~dp0tools\UnhobbleX\UnhobbleX.exe" "%~dp0dist\UnhobbleX.exe" >nul || exit /b 1
echo dist\UnhobbleX.exe updated
if /i not "%~1"=="--no-pause" pause
