/*
 * kilit — find out which process has a file locked on Windows.
 *
 * Single-file, dependency-free C11. Uses the Restart Manager API
 * (the same mechanism Windows Installer uses to detect files in use).
 *
 * https://github.com/Yusuf-Tarlak/kilit
 */
#define _WIN32_WINNT 0x0601
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <restartmanager.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <wchar.h>

#define KILIT_VERSION L"1.0.0"
#define MAX_FULL_PATH 4096

typedef struct {
    BOOL kill;   /* -k: terminate locking processes   */
    BOOL yes;    /* -y: skip confirmation             */
    BOOL json;   /* -j: machine-readable output       */
    BOOL quiet;  /* -q: exit code only                */
} Options;

static BOOL g_color = FALSE;

/* ---------- output helpers (UTF-8, optional ANSI colors) ---------- */

/* Adjacent wide literals concatenate: CLR(L"33") -> L"\x1b[33m" */
#define CLR(code) (g_color ? L"\x1b[" code L"m" : L"")

static void u8vprint(FILE *f, const wchar_t *fmt, va_list ap)
{
    wchar_t wbuf[8192];
    int wn = _vsnwprintf(wbuf, 8191, fmt, ap);
    if (wn < 0) wn = 8191;
    wbuf[wn] = 0;

    char buf[24576];
    int n = WideCharToMultiByte(CP_UTF8, 0, wbuf, wn, buf, sizeof buf, NULL, NULL);
    if (n > 0) fwrite(buf, 1, (size_t)n, f);
}

static void u8print(const wchar_t *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    u8vprint(stdout, fmt, ap);
    va_end(ap);
}

static void u8err(const wchar_t *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    u8vprint(stderr, fmt, ap);
    va_end(ap);
}

/*
 * If we are the only process attached to this console, the user launched us
 * by double-clicking — the window would vanish before they can read anything.
 */
static void pause_if_own_console(void)
{
    DWORD pids[2];
    if (GetConsoleProcessList(pids, 2) == 1) {
        u8print(L"\n(this is a command-line tool — run it from a terminal; press Enter to close)");
        fflush(stdout);
        wchar_t line[8];
        fgetws(line, 8, stdin);
    }
}

static void init_console(void)
{
    SetConsoleOutputCP(CP_UTF8);
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode;
    if (GetFileType(h) == FILE_TYPE_CHAR && GetConsoleMode(h, &mode)) {
        if (SetConsoleMode(h, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING))
            g_color = TRUE;
    }
}

/* ---------- process info helpers ---------- */

static const wchar_t *app_type_str(RM_APP_TYPE t)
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

static BOOL get_process_image(const RM_UNIQUE_PROCESS *up, wchar_t *out, DWORD cch)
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

static void format_start_time(const FILETIME *ft, wchar_t *out, size_t cch, BOOL iso)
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

/* ---------- core: ask the Restart Manager who holds the file ---------- */

static DWORD get_lockers(const wchar_t *fullPath, RM_PROCESS_INFO **outProcs, UINT *outCount)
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

/* ---------- kill ---------- */

typedef enum {
    KILL_NOT_TRIED = 0,
    KILL_OK,
    KILL_SKIPPED_CRITICAL,
    KILL_SKIPPED_SELF,
    KILL_GONE,       /* already exited */
    KILL_FAILED
} KillResult;

static KillResult kill_one(const RM_PROCESS_INFO *p)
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

static BOOL confirm_kill(UINT count)
{
    u8print(L"%sTerminate %u process(es)? [y/N]%s ", CLR(L"33"), count, CLR(L"0"));
    fflush(stdout);
    wchar_t line[16];
    if (!fgetws(line, 16, stdin))
        return FALSE;
    return line[0] == L'y' || line[0] == L'Y';
}

/* ---------- human-readable output ---------- */

static void print_human(const wchar_t *path, const RM_PROCESS_INFO *procs, UINT n)
{
    if (n == 0) {
        u8print(L"%s: %snot locked%s\n", path, CLR(L"32"), CLR(L"0"));
        return;
    }

    u8print(L"%s: %slocked by %u process%s%s\n",
            path, CLR(L"31;1"), n, n == 1 ? L"" : L"es", CLR(L"0"));

    for (UINT i = 0; i < n; i++) {
        wchar_t image[MAX_FULL_PATH];
        wchar_t started[32];
        BOOL have_image = get_process_image(&procs[i].Process, image, MAX_FULL_PATH);
        format_start_time(&procs[i].Process.ProcessStartTime, started, 32, FALSE);

        u8print(L"  %s[%lu]%s %s  %s(%s, started %s)%s\n",
                CLR(L"33;1"), procs[i].Process.dwProcessId, CLR(L"0"),
                procs[i].strAppName,
                CLR(L"90"), app_type_str(procs[i].ApplicationType), started, CLR(L"0"));
        u8print(L"         %s%s%s\n",
                CLR(L"90"), have_image ? image : L"(path unavailable — access denied)", CLR(L"0"));
    }
}

static void print_kill_result(const RM_PROCESS_INFO *p, KillResult r)
{
    DWORD pid = p->Process.dwProcessId;
    switch (r) {
    case KILL_OK:
        u8print(L"  [%lu] %sterminated%s\n", pid, CLR(L"32"), CLR(L"0"));
        break;
    case KILL_SKIPPED_CRITICAL:
        u8print(L"  [%lu] %sskipped%s — critical system process\n", pid, CLR(L"33"), CLR(L"0"));
        break;
    case KILL_SKIPPED_SELF:
        u8print(L"  [%lu] %sskipped%s — that's me\n", pid, CLR(L"33"), CLR(L"0"));
        break;
    case KILL_GONE:
        u8print(L"  [%lu] already exited\n", pid);
        break;
    default:
        u8print(L"  [%lu] %sfailed%s — access denied (try an elevated prompt)\n",
                pid, CLR(L"31"), CLR(L"0"));
        break;
    }
}

/* ---------- JSON output ---------- */

static void json_escape(const wchar_t *s, wchar_t *out, size_t cch)
{
    size_t j = 0;
    for (size_t i = 0; s[i] && j + 8 < cch; i++) {
        wchar_t c = s[i];
        if (c == L'"' || c == L'\\') {
            out[j++] = L'\\';
            out[j++] = c;
        } else if (c < 0x20) {
            j += (size_t)_snwprintf(out + j, cch - j, L"\\u%04x", (unsigned)c);
        } else {
            out[j++] = c;
        }
    }
    out[j] = 0;
}

static void print_json_file(const wchar_t *path, const RM_PROCESS_INFO *procs, UINT n,
                            const KillResult *kills, BOOL first, const wchar_t *error)
{
    wchar_t esc[MAX_FULL_PATH * 2];

    if (!first)
        u8print(L",");
    json_escape(path, esc, MAX_FULL_PATH * 2);

    if (error) {
        wchar_t eesc[512];
        json_escape(error, eesc, 512);
        u8print(L"\n  {\"file\": \"%s\", \"error\": \"%s\"}", esc, eesc);
        return;
    }

    u8print(L"\n  {\"file\": \"%s\", \"locked\": %s, \"processes\": [",
            esc, n > 0 ? L"true" : L"false");

    for (UINT i = 0; i < n; i++) {
        wchar_t image[MAX_FULL_PATH];
        wchar_t started[32];
        wchar_t name_esc[CCH_RM_MAX_APP_NAME * 2 + 2];

        BOOL have_image = get_process_image(&procs[i].Process, image, MAX_FULL_PATH);
        format_start_time(&procs[i].Process.ProcessStartTime, started, 32, TRUE);
        json_escape(procs[i].strAppName, name_esc, CCH_RM_MAX_APP_NAME * 2 + 2);

        u8print(L"%s\n    {\"pid\": %lu, \"name\": \"%s\", \"type\": \"%s\", \"started\": \"%s\"",
                i ? L"," : L"",
                procs[i].Process.dwProcessId, name_esc,
                app_type_str(procs[i].ApplicationType), started);

        if (have_image) {
            json_escape(image, esc, MAX_FULL_PATH * 2);
            u8print(L", \"path\": \"%s\"", esc);
        } else {
            u8print(L", \"path\": null");
        }
        if (kills)
            u8print(L", \"terminated\": %s", kills[i] == KILL_OK ? L"true" : L"false");
        u8print(L"}");
    }
    u8print(L"%s]}", n ? L"\n  " : L"");
}

/* ---------- CLI ---------- */

static void print_help(void)
{
    u8print(
        L"kilit %s — find out which process has a file locked\n"
        L"\n"
        L"usage: kilit [options] <file> [<file> ...]\n"
        L"\n"
        L"options:\n"
        L"  -k, --kill     terminate the locking processes (asks first; see -y)\n"
        L"  -y, --yes      don't ask for confirmation before killing\n"
        L"  -j, --json     machine-readable JSON output\n"
        L"  -q, --quiet    no output, exit code only\n"
        L"  -h, --help     show this help\n"
        L"  -V, --version  show version\n"
        L"\n"
        L"exit codes:\n"
        L"  0  file(s) not locked\n"
        L"  1  at least one file is locked\n"
        L"  2  error (file not found, bad usage, ...)\n",
        KILIT_VERSION);
}

static BOOL parse_flag(const wchar_t *arg, Options *opt, BOOL *help, BOOL *version)
{
    if (wcscmp(arg, L"--kill") == 0)    { opt->kill  = TRUE; return TRUE; }
    if (wcscmp(arg, L"--yes") == 0)     { opt->yes   = TRUE; return TRUE; }
    if (wcscmp(arg, L"--json") == 0)    { opt->json  = TRUE; return TRUE; }
    if (wcscmp(arg, L"--quiet") == 0)   { opt->quiet = TRUE; return TRUE; }
    if (wcscmp(arg, L"--help") == 0)    { *help      = TRUE; return TRUE; }
    if (wcscmp(arg, L"--version") == 0) { *version   = TRUE; return TRUE; }
    if (arg[0] == L'-' && arg[1] != L'-') {
        for (const wchar_t *p = arg + 1; *p; p++) {
            switch (*p) {
            case L'k': opt->kill  = TRUE; break;
            case L'y': opt->yes   = TRUE; break;
            case L'j': opt->json  = TRUE; break;
            case L'q': opt->quiet = TRUE; break;
            case L'h': *help      = TRUE; break;
            case L'V': *version   = TRUE; break;
            default:   return FALSE;
            }
        }
        return TRUE;
    }
    return FALSE;
}

int wmain(int argc, wchar_t **argv)
{
    Options opt = { 0 };
    BOOL help = FALSE, version = FALSE;
    const wchar_t **files = malloc(sizeof(wchar_t *) * (size_t)(argc > 1 ? argc : 1));
    int nfiles = 0;

    init_console();
    atexit(pause_if_own_console);

    for (int i = 1; i < argc; i++) {
        if (argv[i][0] == L'-' && argv[i][1] != 0) {
            if (!parse_flag(argv[i], &opt, &help, &version)) {
                u8err(L"kilit: unknown option '%s' (try --help)\n", argv[i]);
                return 2;
            }
        } else {
            files[nfiles++] = argv[i];
        }
    }

    if (help)    { print_help(); return 0; }
    if (version) { u8print(L"kilit %s\n", KILIT_VERSION); return 0; }
    if (nfiles == 0) {
        print_help();
        return 2;
    }
    if (opt.json) {
        g_color = FALSE;
        if (opt.kill && !opt.yes) {
            u8err(L"kilit: -k with -j requires -y (no interactive prompt in JSON mode)\n");
            return 2;
        }
    }

    int any_locked = 0, any_error = 0;

    if (opt.json && !opt.quiet)
        u8print(L"[");

    for (int i = 0; i < nfiles; i++) {
        wchar_t full[MAX_FULL_PATH];
        const wchar_t *err = NULL;

        DWORD fl = GetFullPathNameW(files[i], MAX_FULL_PATH, full, NULL);
        if (fl == 0 || fl >= MAX_FULL_PATH) {
            wcsncpy(full, files[i], MAX_FULL_PATH - 1);
            full[MAX_FULL_PATH - 1] = 0;
            err = L"invalid path";
        } else {
            DWORD attrs = GetFileAttributesW(full);
            if (attrs == INVALID_FILE_ATTRIBUTES)
                err = L"cannot access file (does it exist?)";
            else if (attrs & FILE_ATTRIBUTE_DIRECTORY)
                err = L"is a directory — kilit works on files";
        }

        RM_PROCESS_INFO *procs = NULL;
        UINT n = 0;

        if (!err) {
            DWORD rc = get_lockers(full, &procs, &n);
            if (rc == ERROR_ACCESS_DENIED)
                err = L"access denied (try an elevated prompt)";
            else if (rc != ERROR_SUCCESS)
                err = L"Restart Manager query failed";
        }

        if (err) {
            any_error = 1;
            if (opt.json && !opt.quiet)
                print_json_file(full, NULL, 0, NULL, i == 0, err);
            else if (!opt.quiet)
                u8err(L"%skilit: %s: %s%s\n", CLR(L"31"), full, err, CLR(L"0"));
            continue;
        }

        if (n > 0)
            any_locked = 1;

        KillResult *kills = NULL;
        if (opt.kill && n > 0) {
            kills = calloc(n, sizeof(KillResult));
            BOOL go = opt.yes;
            if (!go) {
                print_human(full, procs, n);
                go = confirm_kill(n);
            }
            if (go) {
                for (UINT k = 0; k < n; k++) {
                    kills[k] = kill_one(&procs[k]);
                    if (kills[k] == KILL_FAILED)
                        any_error = 1;
                }
            }
            if (!opt.quiet && !opt.json) {
                if (opt.yes)
                    print_human(full, procs, n);
                if (go)
                    for (UINT k = 0; k < n; k++)
                        print_kill_result(&procs[k], kills[k]);
                else
                    u8print(L"aborted.\n");
            }
        } else if (!opt.quiet && !opt.json) {
            print_human(full, procs, n);
        }

        if (opt.json && !opt.quiet)
            print_json_file(full, procs, n, kills, i == 0, NULL);

        free(kills);
        free(procs);
    }

    if (opt.json && !opt.quiet)
        u8print(L"\n]\n");

    free(files);
    return any_error ? 2 : (any_locked ? 1 : 0);
}
