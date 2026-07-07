CC      = gcc
CFLAGS  = -std=c11 -O2 -Wall -Wextra -municode
LDLIBS  = -lrstrtmgr

all: kilit.exe

kilit.exe: src/kilit.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

test/lockholder.exe: test/lockholder.c
	$(CC) $(CFLAGS) -o $@ $<

test: kilit.exe test/lockholder.exe
	powershell -ExecutionPolicy Bypass -File test/run_tests.ps1

clean:
	-cmd /c "del /q kilit.exe test\lockholder.exe 2>nul"

.PHONY: all test clean
