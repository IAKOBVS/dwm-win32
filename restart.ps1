[CmdletBinding()]
param(
    [switch]$StopOnly,
    [switch]$StartOnly,
    [switch]$NoBuild
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$Root = $PSScriptRoot
$Exe = Join-Path $Root 'dwm-win32.exe'
$Backup = Join-Path $Root 'dwm-win32.exe.bak'
$Marker = Join-Path $Root '.dwm-elevated'

if (-not ('DwmWin32Native' -as [type])) {
    Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class DwmWin32Native {
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern IntPtr FindWindowW(string lpClassName, string lpWindowName);
    [DllImport("user32.dll", SetLastError = true)]
    public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint lpdwProcessId);
    [DllImport("user32.dll", SetLastError = true)]
    public static extern bool PostThreadMessageW(uint idThread, uint Msg, IntPtr wParam, IntPtr lParam);
    public const uint WM_QUIT = 0x0012;

    public static uint FindDwmThread() {
        IntPtr bar = FindWindowW("dwm-bar", null);
        if (bar == IntPtr.Zero) return 0;
        uint pid;
        return GetWindowThreadProcessId(bar, out pid);
    }

    public static bool RequestDwmQuit() {
        uint tid = FindDwmThread();
        if (tid == 0) return false;
        return PostThreadMessageW(tid, WM_QUIT, IntPtr.Zero, IntPtr.Zero);
    }
}
"@
}

function Test-IsAdmin {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Get-DwmProcesses {
    $names = @('dwm-win32', 'dwm32')
    $procs = @()
    foreach ($name in $names) {
        $found = Get-Process -Name $name -ErrorAction SilentlyContinue
        if ($found) { $procs += $found }
    }
    return $procs
}

function Invoke-ElevatedSelf {
    param([string[]]$ExtraArgs)
    $ps = (Get-Process -Id $PID).Path
    if (-not $ps) { $ps = 'powershell.exe' }
    $argList = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', ('"' + $PSCommandPath + '"')) + $ExtraArgs
    $proc = Start-Process -FilePath $ps -Verb RunAs -ArgumentList $argList -PassThru -Wait
    return $proc.ExitCode
}

function Stop-DwmGracefully {
    if (-not (Get-DwmProcesses)) { return }

    Write-Host 'Stopping dwm gracefully...'
    [void][DwmWin32Native]::RequestDwmQuit()
    for ($i = 0; $i -lt 25; $i++) {
        if (-not (Get-DwmProcesses)) { return }
        Start-Sleep -Milliseconds 100
    }

    $left = Get-DwmProcesses
    if (-not $left) { return }

    if (Test-IsAdmin) {
        Write-Warning "Graceful quit timed out; force-stopping $($left.Id -join ', ')"
        $left | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 300
        if (Get-DwmProcesses) { throw 'could not stop running dwm' }
        return
    }

    try {
        $left | Stop-Process -Force -ErrorAction Stop
        Start-Sleep -Milliseconds 300
        if (-not (Get-DwmProcesses)) { return }
    } catch {
        # Access denied: the running dwm is elevated (as recommended by README).
    }

    Write-Host 'dwm is running elevated; requesting elevation to stop it...'
    $code = Invoke-ElevatedSelf @('-StopOnly')
    if ($code -ne 0 -or (Get-DwmProcesses)) {
        throw 'failed to stop elevated dwm'
    }
    Set-Content -LiteralPath $Marker -Value '1'
}

function Start-Dwm {
    $stdout = Join-Path $env:TEMP 'dwm-win32.stdout.log'
    $stderr = Join-Path $env:TEMP 'dwm-win32.stderr.log'
    $stdin = Join-Path $env:TEMP 'dwm-win32.stdin.log'
    if (-not (Test-Path -LiteralPath $stdin)) {
        Set-Content -LiteralPath $stdin -Value ''
    }
    $proc = Start-Process -FilePath $Exe -WorkingDirectory $Root -PassThru `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr -RedirectStandardInput $stdin
    Start-Sleep -Milliseconds 800
    $proc.Refresh()
    if ($proc.HasExited) {
        throw "dwm-win32 exited immediately with code $($proc.ExitCode)"
    }
    return $proc
}

if (-not ($StopOnly -or $StartOnly -or $NoBuild)) {
    try {
        & (Join-Path $Root 'build.ps1') -Restart
        exit 0
    } catch {
        Write-Error -ErrorAction Continue "$_"
        exit 1
    }
}

if ($StopOnly) {
    Stop-DwmGracefully
    exit 0
}

if ($StartOnly) {
    if (-not (Test-Path -LiteralPath $Exe)) {
        Write-Error "Missing $Exe (run build.ps1/build.cmd first)"
        exit 1
    }
    try {
        $proc = Start-Dwm
        Write-Host "Started elevated dwm-win32.exe (pid $($proc.Id))"
        exit 0
    } catch {
        Write-Error "$_"
        exit 1
    }
}

Stop-DwmGracefully

if (-not (Test-Path -LiteralPath $Exe)) {
    throw "Missing $Exe (run build.ps1/build.cmd first)"
}

$useElevation = Test-Path -LiteralPath $Marker
if ($useElevation -and -not (Test-IsAdmin)) {
    $code = Invoke-ElevatedSelf @('-StartOnly')
    if ($code -ne 0) {
        if (Test-Path -LiteralPath $Backup) {
            Write-Warning "New binary failed to start; restoring backup $Backup"
            Copy-Item -LiteralPath $Backup -Destination $Exe -Force
            [void](Invoke-ElevatedSelf @('-StartOnly'))
        }
        throw "failed to start elevated dwm-win32 (exit code $code)"
    }
    Remove-Item -LiteralPath $Marker -ErrorAction SilentlyContinue
    Write-Host 'Started elevated dwm-win32.exe'
    exit 0
}

try {
    $proc = Start-Dwm
    Remove-Item -LiteralPath $Marker -ErrorAction SilentlyContinue
    Write-Host "Started dwm-win32.exe (pid $($proc.Id))"
} catch {
    if (Test-Path -LiteralPath $Backup) {
        Write-Warning "New binary failed to start ($_); restoring backup $Backup"
        Copy-Item -LiteralPath $Backup -Destination $Exe -Force
        $proc = Start-Dwm
        Write-Host "Restarted backup dwm-win32.exe (pid $($proc.Id))"
    }
    throw
}
