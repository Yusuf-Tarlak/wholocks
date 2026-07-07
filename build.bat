@echo off
rem Build kilit with MinGW-w64 gcc (no external dependencies).
gcc -std=c11 -O2 -Wall -Wextra -municode -o kilit.exe src\kilit.c -lrstrtmgr
if errorlevel 1 exit /b 1
echo kilit.exe built.
