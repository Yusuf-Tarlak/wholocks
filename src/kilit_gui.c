/*
 * kilit-gui - drag & drop GUI for kilit.
 *
 * Native Win32, no frameworks. Drop a file onto the window (or browse to it)
 * to see which processes hold it locked; select one and end it.
 */
#define _WIN32_WINNT 0x0601
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include "rm_core.h"
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>

#define MAX_FULL_PATH 4096

#define IDC_PATH    100
#define IDC_BROWSE  101
#define IDC_REFRESH 102
#define IDC_LIST    103
#define IDC_KILL    104
#define IDC_STATUS  105

#define MARGIN 10
#define ROW_H  26
#define BTN_W  90

static HWND g_hPath, g_hBrowse, g_hRefresh, g_hList, g_hKill, g_hStatus;
static HFONT g_font;
static RM_PROCESS_INFO *g_procs = NULL;
static UINT g_nprocs = 0;

static void set_status(const wchar_t *text)
{
    SetWindowTextW(g_hStatus, text);
}

static void clear_results(void)
{
    ListView_DeleteAllItems(g_hList);
    free(g_procs);
    g_procs = NULL;
    g_nprocs = 0;
    EnableWindow(g_hKill, FALSE);
}

static void refresh(HWND hwnd)
{
    wchar_t input[MAX_FULL_PATH], full[MAX_FULL_PATH];

    clear_results();
    GetWindowTextW(g_hPath, input, MAX_FULL_PATH);
    if (input[0] == 0) {
        set_status(L"Drop a file onto this window, or click Browse...");
        return;
    }

    DWORD fl = GetFullPathNameW(input, MAX_FULL_PATH, full, NULL);
    if (fl == 0 || fl >= MAX_FULL_PATH) {
        set_status(L"Invalid path.");
        return;
    }
    DWORD attrs = GetFileAttributesW(full);
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        set_status(L"Cannot access that file - does it exist?");
        return;
    }
    if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
        set_status(L"That is a directory - kilit works on files.");
        return;
    }

    DWORD rc = rm_get_lockers(full, &g_procs, &g_nprocs);
    if (rc != ERROR_SUCCESS) {
        set_status(rc == ERROR_ACCESS_DENIED
                   ? L"Access denied - try running kilit-gui as administrator."
                   : L"Restart Manager query failed.");
        return;
    }

    if (g_nprocs == 0) {
        set_status(L"Not locked. (Kernel/System locks cannot be detected.)");
        return;
    }

    for (UINT i = 0; i < g_nprocs; i++) {
        wchar_t buf[MAX_FULL_PATH];
        LVITEMW item = { 0 };
        item.mask = LVIF_TEXT;
        item.iItem = (int)i;

        _snwprintf(buf, 32, L"%lu", g_procs[i].Process.dwProcessId);
        buf[31] = 0;
        item.pszText = buf;
        ListView_InsertItem(g_hList, &item);

        ListView_SetItemText(g_hList, (int)i, 1, g_procs[i].strAppName);
        ListView_SetItemText(g_hList, (int)i, 2,
                             (LPWSTR)rm_app_type_str(g_procs[i].ApplicationType));

        rm_format_start_time(&g_procs[i].Process.ProcessStartTime, buf, 32, FALSE);
        ListView_SetItemText(g_hList, (int)i, 3, buf);

        if (!rm_get_process_image(&g_procs[i].Process, buf, MAX_FULL_PATH))
            wcscpy(buf, L"(path unavailable - access denied)");
        ListView_SetItemText(g_hList, (int)i, 4, buf);
    }

    wchar_t status[128];
    _snwprintf(status, 128, L"Locked by %u process%s.", g_nprocs, g_nprocs == 1 ? L"" : L"es");
    status[127] = 0;
    set_status(status);

    UNREFERENCED_PARAMETER(hwnd);
}

static void kill_selected(HWND hwnd)
{
    int idx = ListView_GetNextItem(g_hList, -1, LVNI_SELECTED);
    if (idx < 0 || (UINT)idx >= g_nprocs)
        return;

    const RM_PROCESS_INFO *p = &g_procs[idx];
    wchar_t msg[512];
    _snwprintf(msg, 512,
               L"End process?\n\n%s (PID %lu)\n\nUnsaved data in it will be lost.",
               p->strAppName, p->Process.dwProcessId);
    msg[511] = 0;

    if (MessageBoxW(hwnd, msg, L"kilit", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return;

    switch (rm_kill_one(p)) {
    case KILL_OK:
        break;
    case KILL_SKIPPED_CRITICAL:
        MessageBoxW(hwnd, L"That is a critical system process - refusing to end it.",
                    L"kilit", MB_OK | MB_ICONERROR);
        break;
    case KILL_SKIPPED_SELF:
        MessageBoxW(hwnd, L"That process is kilit itself.", L"kilit", MB_OK | MB_ICONINFORMATION);
        break;
    case KILL_GONE:
        break; /* already exited; the refresh below updates the list */
    default:
        MessageBoxW(hwnd, L"Could not end the process - access denied.\n"
                          L"Try running kilit-gui as administrator.",
                    L"kilit", MB_OK | MB_ICONERROR);
        break;
    }
    refresh(hwnd);
}

static void browse(HWND hwnd)
{
    wchar_t file[MAX_FULL_PATH] = L"";
    OPENFILENAMEW ofn = { 0 };
    ofn.lStructSize = sizeof ofn;
    ofn.hwndOwner = hwnd;
    ofn.lpstrFile = file;
    ofn.nMaxFile = MAX_FULL_PATH;
    ofn.lpstrFilter = L"All files (*.*)\0*.*\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;

    if (GetOpenFileNameW(&ofn)) {
        SetWindowTextW(g_hPath, file);
        refresh(hwnd);
    }
}

static HWND make_ctl(HWND parent, const wchar_t *cls, const wchar_t *text,
                     DWORD style, int id)
{
    HWND h = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                             0, 0, 0, 0, parent, (HMENU)(INT_PTR)id,
                             GetModuleHandleW(NULL), NULL);
    SendMessageW(h, WM_SETFONT, (WPARAM)g_font, TRUE);
    return h;
}

static void layout(HWND hwnd)
{
    RECT rc;
    GetClientRect(hwnd, &rc);
    int w = rc.right, h = rc.bottom;
    int y = MARGIN;

    MoveWindow(g_hPath, MARGIN, y, w - 2 * MARGIN - 2 * (BTN_W + 6), ROW_H - 2, TRUE);
    MoveWindow(g_hBrowse, w - MARGIN - 2 * BTN_W - 6, y - 1, BTN_W, ROW_H, TRUE);
    MoveWindow(g_hRefresh, w - MARGIN - BTN_W, y - 1, BTN_W, ROW_H, TRUE);
    y += ROW_H + 8;

    int bottom_h = ROW_H + MARGIN;
    MoveWindow(g_hList, MARGIN, y, w - 2 * MARGIN, h - y - bottom_h - 8, TRUE);

    MoveWindow(g_hStatus, MARGIN, h - bottom_h + 4, w - 2 * MARGIN - 170, ROW_H - 4, TRUE);
    MoveWindow(g_hKill, w - MARGIN - 160, h - bottom_h, 160, ROW_H, TRUE);
}

static void on_create(HWND hwnd)
{
    NONCLIENTMETRICSW ncm = { 0 };
    ncm.cbSize = sizeof ncm;
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    g_font = CreateFontIndirectW(&ncm.lfMessageFont);

    g_hPath    = make_ctl(hwnd, L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, IDC_PATH);
    g_hBrowse  = make_ctl(hwnd, L"BUTTON", L"Browse...", BS_PUSHBUTTON, IDC_BROWSE);
    g_hRefresh = make_ctl(hwnd, L"BUTTON", L"Refresh", BS_PUSHBUTTON, IDC_REFRESH);
    g_hList    = make_ctl(hwnd, WC_LISTVIEWW, L"",
                          LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_BORDER,
                          IDC_LIST);
    g_hKill    = make_ctl(hwnd, L"BUTTON", L"End selected process", BS_PUSHBUTTON, IDC_KILL);
    g_hStatus  = make_ctl(hwnd, L"STATIC", L"", SS_LEFTNOWORDWRAP | SS_CENTERIMAGE, IDC_STATUS);

    ListView_SetExtendedListViewStyle(g_hList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);

    static const struct { const wchar_t *name; int width; } cols[] = {
        { L"PID", 70 }, { L"Name", 190 }, { L"Type", 90 },
        { L"Started", 120 }, { L"Path", 380 },
    };
    for (int i = 0; i < 5; i++) {
        LVCOLUMNW col = { 0 };
        col.mask = LVCF_TEXT | LVCF_WIDTH;
        col.pszText = (LPWSTR)cols[i].name;
        col.cx = cols[i].width;
        ListView_InsertColumn(g_hList, i, &col);
    }

    EnableWindow(g_hKill, FALSE);
    DragAcceptFiles(hwnd, TRUE);
    set_status(L"Drop a file onto this window, or click Browse...");
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        on_create(hwnd);
        return 0;

    case WM_SIZE:
        layout(hwnd);
        return 0;

    case WM_GETMINMAXINFO: {
        MINMAXINFO *mmi = (MINMAXINFO *)lp;
        mmi->ptMinTrackSize.x = 560;
        mmi->ptMinTrackSize.y = 300;
        return 0;
    }

    case WM_DROPFILES: {
        wchar_t file[MAX_FULL_PATH];
        HDROP drop = (HDROP)wp;
        if (DragQueryFileW(drop, 0, file, MAX_FULL_PATH)) {
            SetWindowTextW(g_hPath, file);
            refresh(hwnd);
        }
        DragFinish(drop);
        return 0;
    }

    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_BROWSE:  browse(hwnd);        return 0;
        case IDC_REFRESH: refresh(hwnd);       return 0;
        case IDC_KILL:    kill_selected(hwnd); return 0;
        }
        break;

    case WM_NOTIFY: {
        NMHDR *nm = (NMHDR *)lp;
        if (nm->idFrom == IDC_LIST && nm->code == LVN_ITEMCHANGED)
            EnableWindow(g_hKill, ListView_GetNextItem(g_hList, -1, LVNI_SELECTED) >= 0);
        break;
    }

    case WM_DESTROY:
        free(g_procs);
        DeleteObject(g_font);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmdLine, int nShow)
{
    UNREFERENCED_PARAMETER(hPrev);
    UNREFERENCED_PARAMETER(cmdLine);

    SetProcessDPIAware();

    INITCOMMONCONTROLSEX icc = { sizeof icc, ICC_LISTVIEW_CLASSES };
    InitCommonControlsEx(&icc);

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"KilitWnd";
    wc.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW);
    wc.hIcon = LoadIconW(NULL, (LPCWSTR)IDI_APPLICATION);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, L"KilitWnd",
                                L"kilit - who is locking this file?",
                                WS_OVERLAPPEDWINDOW,
                                CW_USEDEFAULT, CW_USEDEFAULT, 900, 420,
                                NULL, NULL, hInst, NULL);
    ShowWindow(hwnd, nShow);

    /* Allow "kilit-gui.exe <file>" and dragging a file onto the exe itself. */
    int argc = 0;
    wchar_t **argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc > 1) {
        SetWindowTextW(g_hPath, argv[1]);
        refresh(hwnd);
    }
    if (argv)
        LocalFree(argv);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
