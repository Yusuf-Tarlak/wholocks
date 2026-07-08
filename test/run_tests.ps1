# Integration tests for kilit.
# Builds are expected to exist: ..\kilit.exe and .\lockholder.exe
$ErrorActionPreference = "Stop"

$root       = Split-Path -Parent $PSScriptRoot
$kilit      = Join-Path $root "kilit.exe"
$lockholder = Join-Path $PSScriptRoot "lockholder.exe"

if (-not (Test-Path $kilit))      { Write-Host "kilit.exe not found - build first" -ForegroundColor Red; exit 1 }
if (-not (Test-Path $lockholder)) { Write-Host "lockholder.exe not found - build first" -ForegroundColor Red; exit 1 }

$script:failed = 0
$script:passed = 0
function Assert($cond, $msg) {
    if ($cond) { Write-Host "  PASS  $msg" -ForegroundColor Green; $script:passed++ }
    else       { Write-Host "  FAIL  $msg" -ForegroundColor Red;   $script:failed++ }
}

Write-Host "== kilit integration tests =="

# --- 1. unlocked file -> exit 0 ---
$free = [System.IO.Path]::GetTempFileName()
& $kilit $free | Out-Null
Assert ($LASTEXITCODE -eq 0) "unlocked file exits 0"

# --- 2. nonexistent file -> exit 2 ---
# (run via cmd so stderr doesn't trip PowerShell 5.1's NativeCommandError)
cmd /c "`"$kilit`" C:\definitely\not\a\real\file.xyz 2>nul" | Out-Null
Assert ($LASTEXITCODE -eq 2) "nonexistent file exits 2"

# --- 3. locked file is detected with the right PID ---
$locked = [System.IO.Path]::GetTempFileName()
$marker = "$locked.ready"
Remove-Item $marker -Force -ErrorAction SilentlyContinue
$p = Start-Process -FilePath $lockholder -ArgumentList "`"$locked`"", "120" `
        -PassThru -WindowStyle Hidden

$deadline = (Get-Date).AddSeconds(10)
$ready = $false
while ((Get-Date) -lt $deadline) {
    if (Test-Path $marker) { $ready = $true; break }
    Start-Sleep -Milliseconds 100
}
Assert $ready "lockholder acquired the lock"

$out = (& $kilit $locked) -join "`n"
Assert ($LASTEXITCODE -eq 1) "locked file exits 1"
Assert ($out -match [regex]::Escape("[$($p.Id)]")) "output contains locker PID $($p.Id)"
Assert ($out -match "lockholder") "output contains locker name"

# --- 4. JSON output is valid and contains the locker ---
$json = ((& $kilit -j $locked) -join "`n") | ConvertFrom-Json
Assert ($LASTEXITCODE -eq 1) "json mode exits 1 on locked file"
$entry = @($json)[0]
Assert ($entry.locked -eq $true) "json: locked == true"
$match = @($entry.processes) | Where-Object { $_.pid -eq $p.Id }
Assert ($null -ne $match) "json: processes[] contains PID $($p.Id)"
Assert ($match.path -like "*lockholder.exe") "json: process path points at lockholder.exe"

# --- 5. -k -y terminates the locker ---
& $kilit -k -y $locked | Out-Null
Assert ($LASTEXITCODE -eq 1) "kill run exits 1 (locker was found)"
$p.WaitForExit(5000) | Out-Null
Assert ($p.HasExited) "lockholder was terminated"

& $kilit $locked | Out-Null
Assert ($LASTEXITCODE -eq 0) "file is unlocked after kill"

# --- 6. -k -j without -y is refused ---
cmd /c "`"$kilit`" -k -j `"$locked`" 2>nul" | Out-Null
Assert ($LASTEXITCODE -eq 2) "-k -j without -y exits 2"

# --- cleanup ---
if (-not $p.HasExited) { $p.Kill() }
Remove-Item $free, $locked, $marker -Force -ErrorAction SilentlyContinue

Write-Host ""
Write-Host "$script:passed passed, $script:failed failed"
exit $script:failed
