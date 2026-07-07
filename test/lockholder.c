/*
 * lockholder — test helper for kilit.
 * Opens a file with no sharing (exclusive lock), creates a "<file>.ready"
 * marker so the test suite knows the lock is held, then sleeps.
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

int wmain(int argc, wchar_t **argv)
{
    if (argc < 2) {
        fwprintf(stderr, L"usage: lockholder <file> [seconds]\n");
        return 2;
    }
    DWORD secs = (argc >= 3) ? (DWORD)_wtoi(argv[2]) : 60;

    HANDLE h = CreateFileW(argv[1], GENERIC_READ | GENERIC_WRITE,
                           0 /* no sharing: exclusive lock */,
                           NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        fwprintf(stderr, L"lockholder: cannot open file (error %lu)\n", GetLastError());
        return 1;
    }

    wchar_t marker[MAX_PATH + 16];
    _snwprintf(marker, MAX_PATH + 16, L"%s.ready", argv[1]);
    marker[MAX_PATH + 15] = 0;
    HANDLE m = CreateFileW(marker, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE,
                           NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (m != INVALID_HANDLE_VALUE)
        CloseHandle(m);

    Sleep(secs * 1000);
    CloseHandle(h);
    return 0;
}
