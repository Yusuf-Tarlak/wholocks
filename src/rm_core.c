#define _WIN32_WINNT 0x0601
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include "rm_core.h"
#include <stdlib.h>
#include <stdio.h>
#include <wchar.h>

const wchar_t *rm_app_type_str(RM_APP_TYPE t)
{
    switch (t) {
    case RmMainWindow:
    case RmOtherWindow: return L"Application";
    case RmService:     return L"Service";
    case RmExplorer:    return L"Explorer";
    case RmConsole:     return L"Console";
    case RmCritical:    return L"Critical";
    default:            return L"Unknown";
    }
}

/*
 * PIDs get recycled; RM_UNIQUE_PROCESS pairs the PID with the process start
 * time so we can verify we are still looking at the same process.
 */
static BOOL same_process(HANDLE h, const RM_UNIQUE_PROCESS *up)
{
    FILETIME create, exit_, kernel, user;
    return GetProcessTimes(h, &create, &exit_, &kernel, &user)
        && CompareFileTime(&create, &up->ProcessStartTime) == 0;
}

BOOL rm_get_process_image(const RM_UNIQUE_PROCESS *up, wchar_t *out, DWORD cch)
{
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, up->dwProcessId);
    if (!h)
        return FALSE;

    BOOL ok = FALSE;
    if (same_process(h, up)) {
        DWORD len = cch;
        ok = QueryFullProcessImageNameW(h, 0, out, &len);
    }
    CloseHandle(h);
    return ok;
}

void rm_format_start_time(const FILETIME *ft, wchar_t *out, size_t cch, BOOL iso)
{
    FILETIME local;
    SYSTEMTIME st;
    FileTimeToLocalFileTime(ft, &local);
    FileTimeToSystemTime(&local, &st);
    if (iso)
        _snwprintf(out, cch, L"%04u-%02u-%02uT%02u:%02u:%02u",
                   st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    else
        _snwprintf(out, cch, L"%04u-%02u-%02u %02u:%02u",
                   st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute);
    out[cch - 1] = 0;
}

DWORD rm_get_lockers(const wchar_t *fullPath, RM_PROCESS_INFO **outProcs, UINT *outCount)
{
    *outProcs = NULL;
    *outCount = 0;

    DWORD session;
    WCHAR key[CCH_RM_SESSION_KEY + 1] = { 0 };
    DWORD rc = RmStartSession(&session, 0, key);
    if (rc != ERROR_SUCCESS)
        return rc;

    LPCWSTR files[1] = { fullPath };
    rc = RmRegisterResources(session, 1, files, 0, NULL, 0, NULL);
    if (rc == ERROR_SUCCESS) {
        UINT needed = 0, count = 0;
        DWORD reasons = RmRebootReasonNone;
        RM_PROCESS_INFO *procs = NULL;

        rc = RmGetList(session, &needed, &count, NULL, &reasons);
        /* Loop: a new locker may appear between the sizing call and the fetch. */
        while (rc == ERROR_MORE_DATA) {
            free(procs);
            count = needed;
            procs = malloc(sizeof(RM_PROCESS_INFO) * count);
            if (!procs) {
                rc = ERROR_NOT_ENOUGH_MEMORY;
                break;
            }
            rc = RmGetList(session, &needed, &count, procs, &reasons);
        }

        if (rc == ERROR_SUCCESS) {
            *outProcs = procs;
            *outCount = count;
        } else {
            free(procs);
        }
    }

    RmEndSession(session);
    return rc;
}

KillResult rm_kill_one(const RM_PROCESS_INFO *p)
{
    DWORD pid = p->Process.dwProcessId;

    if (p->ApplicationType == RmCritical || pid <= 4)
        return KILL_SKIPPED_CRITICAL;
    if (pid == GetCurrentProcessId())
        return KILL_SKIPPED_SELF;

    HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                           FALSE, pid);
    if (!h)
        return (GetLastError() == ERROR_INVALID_PARAMETER) ? KILL_GONE : KILL_FAILED;

    KillResult r;
    if (!same_process(h, &p->Process)) {
        r = KILL_GONE; /* PID was recycled by another process */
    } else if (TerminateProcess(h, 1)) {
        WaitForSingleObject(h, 3000);
        r = KILL_OK;
    } else {
        r = KILL_FAILED;
    }
    CloseHandle(h);
    return r;
}
