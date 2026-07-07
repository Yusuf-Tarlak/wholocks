@echo off
rem Build kilit (CLI + GUI) with MinGW-w64 gcc (no external dependencies).
gcc -std=c11 -O2 -Wall -Wextra -municode -o kilit.exe src\kilit.c src\rm_core.c -lrstrtmgr
if errorlevel 1 exit /b 1
gcc -std=c11 -O2 -Wall -Wextra -municode -mwindows -o kilit-gui.exe src\kilit_gui.c src\rm_core.c -lrstrtmgr -lcomctl32 -lcomdlg32 -lshell32
if errorlevel 1 exit /b 1
echo kilit.exe and kilit-gui.exe built.
