# kilit

**English** | [Türkçe](README.tr.md)

[![CI](https://github.com/Yusuf-Tarlak/wholocks/actions/workflows/ci.yml/badge.svg)](https://github.com/Yusuf-Tarlak/wholocks/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/Yusuf-Tarlak/wholocks)](https://github.com/Yusuf-Tarlak/wholocks/releases/latest)
![Language](https://img.shields.io/badge/language-C11-blue)
![Platform](https://img.shields.io/badge/platform-Windows-0078D6)
[![License](https://img.shields.io/badge/license-MIT-green)](LICENSE)

Find out which process has a file locked on Windows, and optionally kill it.

Ever tried to delete a file and got *"The action can't be completed because the file is open in another program"*, without being told which program? `kilit` (Turkish for *lock*) answers that question from the command line.

```
> kilit report.xlsx

C:\Users\yusuf\Desktop\report.xlsx: locked by 1 process
  [17224] Microsoft Excel  (Application, started 2026-07-07 09:14)
         C:\Program Files\Microsoft Office\root\Office16\EXCEL.EXE
```

## Download

Grab the binaries from the
[latest release](https://github.com/Yusuf-Tarlak/wholocks/releases/latest):

- `kilit.exe`: the command-line tool
- `kilit-gui.exe`: the drag & drop window

Both are standalone executables for 64-bit Windows: nothing to install. Put
`kilit.exe` somewhere on your `PATH` to use it from any terminal. They are
not code-signed, so Windows SmartScreen may warn on first launch (More info,
then Run anyway).

## Features

- Lists every process holding a lock: PID, name, type, start time, executable path
- `-k` terminates the locking processes, with confirmation. Critical system processes are refused.
- `-j` prints JSON for scripting, `-q` gives you exit codes only
- `kilit-gui.exe`: drag a file onto the window, see the lockers in a list, end them with a click
- Small executables, zero dependencies, no installation
- Integration tests against a real exclusive lock, run in CI on every push

## Usage

```
kilit [options] <file> [<file> ...]

  -k, --kill     terminate the locking processes (asks first; see -y)
  -y, --yes      don't ask for confirmation before killing
  -j, --json     machine-readable JSON output
  -q, --quiet    no output, exit code only
  -h, --help     show this help
  -V, --version  show version
```

### Exit codes

| Code | Meaning |
|------|---------|
| 0    | file(s) not locked |
| 1    | at least one file is locked |
| 2    | error (file not found, bad usage, access denied) |

This makes `kilit` script-friendly:

```powershell
kilit -q build\app.dll
if ($LASTEXITCODE -eq 1) { Write-Host "someone is still using the DLL" }
```

### JSON output

```
> kilit -j report.xlsx
[
  {"file": "C:\\Users\\yusuf\\Desktop\\report.xlsx", "locked": true, "processes": [
    {"pid": 17224, "name": "Microsoft Excel", "type": "Application",
     "started": "2026-07-07T09:14:03",
     "path": "C:\\Program Files\\Microsoft Office\\root\\Office16\\EXCEL.EXE"}
  ]}
]
```

## GUI

Run `kilit-gui.exe` and drop a file onto the window, or pass a file as an argument (dragging a file onto the exe in Explorer works too). It shows the locking processes in a list; select one and click *End selected process*. The GUI is plain Win32 and shares the same [rm_core.c](src/rm_core.c) as the CLI.

![kilit-gui showing the process that locks a file](docs/kilit-gui.png)

## How it works

`kilit` uses the Windows Restart Manager API (`RmStartSession` / `RmRegisterResources` / `RmGetList`), the same mechanism Windows Installer uses to figure out which applications must be closed before it can replace a file. This is more reliable than scanning open handles: it maps handles to processes kernel-side, resolves application names, and pairs each PID with its process start time so recycled PIDs are never misidentified.

### Limitations

- Locks held by the kernel or the System process (PID 4) are not attributed. The file will show as not locked even though deletion may still fail.
- Some protected processes hide their executable path from non-elevated queries; kilit still shows their PID and name.
- Works on files, not directories.

## Building

Requires MinGW-w64 gcc (e.g. [WinLibs](https://winlibs.com/)):

```
gcc -std=c11 -O2 -Wall -Wextra -municode -o kilit.exe src/kilit.c src/rm_core.c -lrstrtmgr
gcc -std=c11 -O2 -Wall -Wextra -municode -mwindows -o kilit-gui.exe src/kilit_gui.c src/rm_core.c -lrstrtmgr -lcomctl32 -lcomdlg32 -lshell32
```

or just run `build.bat` / `make`. There are no other dependencies, only the Win32 API.

## Testing

```
make test
```

builds the `lockholder` helper (which opens a file with no sharing flags), then runs [test/run_tests.ps1](test/run_tests.ps1): detection, PID matching, JSON validity, kill behavior and exit codes are verified against a real exclusive lock. The same suite runs in CI on every push.

## License

[MIT](LICENSE)
