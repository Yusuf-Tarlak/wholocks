/*
 * rm_core — shared Restart Manager plumbing for the kilit CLI and GUI.
 */
#ifndef RM_CORE_H
#define RM_CORE_H

#include <windows.h>
#include <restartmanager.h>

typedef enum {
    KILL_NOT_TRIED = 0,
    KILL_OK,
    KILL_SKIPPED_CRITICAL,
    KILL_SKIPPED_SELF,
    KILL_GONE,       /* already exited */
    KILL_FAILED
} KillResult;

/* Ask the Restart Manager which processes hold fullPath. Caller frees *outProcs. */
DWORD rm_get_lockers(const wchar_t *fullPath, RM_PROCESS_INFO **outProcs, UINT *outCount);

/* Terminate one locker; refuses critical system processes and ourselves. */
KillResult rm_kill_one(const RM_PROCESS_INFO *p);

/* Full executable path of the locking process; FALSE if access denied / gone. */
BOOL rm_get_process_image(const RM_UNIQUE_PROCESS *up, wchar_t *out, DWORD cch);

const wchar_t *rm_app_type_str(RM_APP_TYPE t);

/* "2026-07-07 14:02" (iso=FALSE) or "2026-07-07T14:02:11" (iso=TRUE) */
void rm_format_start_time(const FILETIME *ft, wchar_t *out, size_t cch, BOOL iso);

#endif
