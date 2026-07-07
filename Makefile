CC      = gcc
CFLAGS  = -std=c11 -O2 -Wall -Wextra -municode
LDLIBS  = -lrstrtmgr

all: kilit.exe kilit-gui.exe

kilit.exe: src/kilit.c src/rm_core.c src/rm_core.h
	$(CC) $(CFLAGS) -o $@ src/kilit.c src/rm_core.c $(LDLIBS)

kilit-gui.exe: src/kilit_gui.c src/rm_core.c src/rm_core.h
	$(CC) $(CFLAGS) -mwindows -o $@ src/kilit_gui.c src/rm_core.c $(LDLIBS) -lcomctl32 -lcomdlg32 -lshell32

test/lockholder.exe: test/lockholder.c
	$(CC) $(CFLAGS) -o $@ $<

test: kilit.exe test/lockholder.exe
	powershell -ExecutionPolicy Bypass -File test/run_tests.ps1

clean:
	-cmd /c "del /q kilit.exe kilit-gui.exe test\lockholder.exe 2>nul"

.PHONY: all test clean
