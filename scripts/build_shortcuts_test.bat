@echo off
setlocal
cd /d "%~dp0.."
call tools\vsenv.bat || exit /b 1
if not exist scripts\results\shortcuts-native mkdir scripts\results\shortcuts-native
cl /nologo /O2 /W3 scripts\shortcuts_test.c /Fo:scripts\results\shortcuts-native\test.obj /Fe:scripts\results\shortcuts-native\test.exe /link user32.lib || exit /b 1
scripts\results\shortcuts-native\test.exe "%CD%\scripts\results\shortcuts-native\run-%RANDOM%-%RANDOM%"
exit /b %errorlevel%
