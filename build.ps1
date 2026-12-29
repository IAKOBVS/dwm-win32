[CmdletBinding()]
param(
    [switch]$Restart
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

$Root = $PSScriptRoot
Set-Location -LiteralPath $Root

$Out = Join-Path $Root 'dwm-win32.exe'
$Temp = Join-Path $Root 'dwm-win32.new.exe'
$Backup = Join-Path $Root 'dwm-win32.exe.bak'
$RestartScript = Join-Path $Root 'restart.ps1'

if (-not (Test-Path -LiteralPath (Join-Path $Root 'src\config.h'))) {
    Copy-Item -LiteralPath (Join-Path $Root 'config.h.in') -Destination (Join-Path $Root 'src\config.h')
}

function Resolve-Zig {
    $cmd = Get-Command zig -ErrorAction SilentlyContinue
    if ($cmd) { return $cmd.Source }
    $candidates = @(
        (Join-Path $env:USERPROFILE 'scoop\shims\zig.exe'),
        (Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Links\zig.exe')
    )
    foreach ($candidate in $candidates) {
        if ($candidate -and (Test-Path -LiteralPath $candidate)) { return $candidate }
    }
    throw 'zig not found in PATH (install Zig and retry)'
}

if (Test-Path -LiteralPath $Temp) {
    Remove-Item -LiteralPath $Temp -Force
}

$zig = Resolve-Zig
$sources = @(
    'src/dwm-win32.c',
    'src/win32_utf8.c',
    'src/mods/client.c',
    'src/mods/display.c',
    'src/mods/dwm.c',
    'src/mods/eventemitter.c',
    'src/mods/hotkey.c',
    '-Iextern/lua/src',
    'extern/lua/src/lapi.c',
    'extern/lua/src/lauxlib.c',
    'extern/lua/src/lbaselib.c',
    'extern/lua/src/lcode.c',
    'extern/lua/src/ldblib.c',
    'extern/lua/src/ldebug.c',
    'extern/lua/src/ldo.c',
    'extern/lua/src/ldump.c',
    'extern/lua/src/lfunc.c',
    'extern/lua/src/lgc.c',
    'extern/lua/src/linit.c',
    'extern/lua/src/liolib.c',
    'extern/lua/src/llex.c',
    'extern/lua/src/lmathlib.c',
    'extern/lua/src/lmem.c',
    'extern/lua/src/loadlib.c',
    'extern/lua/src/lobject.c',
    'extern/lua/src/lopcodes.c',
    'extern/lua/src/loslib.c',
    'extern/lua/src/lparser.c',
    'extern/lua/src/lstate.c',
    'extern/lua/src/lstring.c',
    'extern/lua/src/lstrlib.c',
    'extern/lua/src/ltable.c',
    'extern/lua/src/ltablib.c',
    'extern/lua/src/ltm.c',
    'extern/lua/src/lundump.c',
    'extern/lua/src/lvm.c',
    'extern/lua/src/lzio.c',
    '-Iextern/lua-compat-5.3',
    'extern/lua-compat-5.3/compat-5.3.c',
    '-DPROJECT_NAME="dwm-win32"',
    '-DPROJECT_VER="0.1.2"',
    '-DPROJECT_VER_MAJOR=0',
    '-DPROJECT_VER_MINOR=1',
    '-DPROJECT_VER_PATCH=2',
    '-DNDEBUG',
    '-O2',
    '-march=native',
    '-s',
    '-target',
    'x86_64-windows-msvc',
    '-std=c99',
    '-pedantic',
    '-Wall',
    '-luser32',
    '-lgdi32',
    '-lshell32',
    '-ldwmapi',
    '-ladvapi32'
)

& $zig cc -o $Temp @sources
if ($LASTEXITCODE -ne 0) {
    if (Test-Path -LiteralPath $Temp) { Remove-Item -LiteralPath $Temp -Force }
    throw "zig cc failed with exit code $LASTEXITCODE"
}
if (-not (Test-Path -LiteralPath $Temp)) {
    throw "zig cc did not produce $Temp"
}

$Legacy = Join-Path $Root 'dwm32.exe'
if (Test-Path -LiteralPath $Legacy) {
    Copy-Item -LiteralPath $Legacy -Destination (Join-Path $Root 'dwm32.exe.bak') -Force
}
if (Test-Path -LiteralPath $Out) {
    Copy-Item -LiteralPath $Out -Destination $Backup -Force
} elseif (Test-Path -LiteralPath $Legacy) {
    Copy-Item -LiteralPath $Legacy -Destination $Backup -Force
}

if ($Restart) {
    & $RestartScript -StopOnly
    if ($LASTEXITCODE -ne 0) { throw 'failed to stop running dwm' }
}

try {
    Move-Item -LiteralPath $Temp -Destination $Out -Force
} catch {
    if (Test-Path -LiteralPath $Temp) { Remove-Item -LiteralPath $Temp -Force }
    throw "Could not replace $Out : $_"
}

Write-Host "Built $Out"

if ($Restart) {
    & $RestartScript -NoBuild
    if ($LASTEXITCODE -ne 0) { throw 'failed to start new dwm' }
}
