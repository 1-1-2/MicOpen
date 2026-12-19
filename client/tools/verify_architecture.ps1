# verify_architecture.ps1 - reproducible local verification for the Windows
# architecture deepening (transport capability handoff + engine launch sheet).
#
# Steps (any failure exits non-zero):
#   1. locate the repository/workspace from this script's own path;
#   2. rebuild client/build/womic.exe with the portable zig toolchain;
#   3. compile and run tools/test_architecture.c (hardware independent, plus loopback
#      checks for engine thread cleanup, failure restart, and stop during handshake);
#   3b. compile and run tools/test_ui_model.c (04 main-state / Wi-Fi validation /
#       channel reading / output-state display projection);
#   3c. compile and run tools/test_drvbridge_job.c with tools/fake_drvinst.c
#       (real installer process lifecycle: RUNNING, exit code, reset/retry; no UAC/driver);
#   3d. compile and run tools/font_probe.c with ui_draw.c (real Windows system fonts:
#       Microsoft YaHei UI / Consolas / SimSun face, glyph coverage and 600 raster);
#   4. run tools/test_stream_transport.py (media/slowheader/legacy/oversize/closed);
#   5. run verify/media_port_check.py --no-wine.
#
# No CI workflow, network configuration, WLAN or Android files are touched.
# Interactive-desktop checks live under client/monitor/: test_ui.py, test_accessibility.py,
# test_layout.py (run separately with MICLINK_DPI=96 on an unlocked desktop).
param(
    [string]$Zig = '',
    [string]$Python = ''
)

$ErrorActionPreference = 'Stop'
try {
    [Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
} catch {
    # Non-interactive hosts may not expose a console; output still flows through.
}
$env:PYTHONIOENCODING = 'utf-8'
$env:PYTHONUTF8 = '1'

function Fail([string]$Message, [int]$Code = 1) {
    Write-Host "VERIFY FAILED: $Message"
    exit $Code
}

$scriptDir = $PSScriptRoot
if (-not $scriptDir) { $scriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path }
if (-not $scriptDir -or -not (Test-Path $scriptDir)) { Fail 'cannot locate script directory' 2 }
$repo = (Resolve-Path (Join-Path $scriptDir '..\..')).Path
$client = Join-Path $repo 'client'
$workspace = Split-Path -Parent $repo
Write-Host "workspace: $workspace"
Write-Host "repo:      $repo"

if (-not (Test-Path (Join-Path $client 'src\engine.c'))) { Fail "unexpected repository layout: $repo" 2 }

if (-not $Zig) {
    $parent = Split-Path -Parent $workspace
    $zigCandidates = @(
        (Join-Path $workspace '.toolcache\zig\ziglang\zig.exe'),
        (Join-Path $parent   '.toolcache\zig\ziglang\zig.exe')
    )
    foreach ($c in $zigCandidates) {
        if (Test-Path $c) { $Zig = $c; break }
    }
    if (-not $Zig) {
        foreach ($base in @((Join-Path $workspace '.toolcache'), (Join-Path $parent '.toolcache'))) {
            if (-not (Test-Path $base)) { continue }
            $found = Get-ChildItem $base -Filter zig.exe -Recurse -ErrorAction SilentlyContinue | Select-Object -First 1
            if ($found) { $Zig = $found.FullName; break }
        }
    }
}
if (-not (Test-Path $Zig)) { Fail "portable zig not found (expected $Zig; pass -Zig <path>)" 2 }
Write-Host "zig:       $Zig"

function Find-Python {
    $candidates = @()
    if ($env:PYTHON) { $candidates += $env:PYTHON }
    foreach ($name in @('python', 'python3')) {
        $cmd = Get-Command $name -ErrorAction SilentlyContinue
        if ($cmd -and $cmd.Source -and ($cmd.Source -notlike '*WindowsApps*')) { $candidates += $cmd.Source }
    }
    $candidates += @(
        (Join-Path $workspace '.toolcache\python\python.exe'),
        (Join-Path (Split-Path -Parent $workspace) '.toolcache\python\python.exe'),
        (Join-Path $env:USERPROFILE '.dsh\dsh-runtimes\dsh-primary-runtime\dependencies\python\python.exe')
    )
    $localPython = Join-Path $env:LOCALAPPDATA 'Programs\Python'
    if (Test-Path $localPython) {
        $candidates += Get-ChildItem $localPython -Filter 'python.exe' -Recurse -Depth 2 -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName }
    }
    foreach ($root in @('C:\Python313', 'C:\Python312', 'C:\Python311', 'C:\Python310')) {
        $candidates += Join-Path $root 'python.exe'
    }
    foreach ($base in @((Join-Path $workspace '.toolcache'), (Join-Path (Split-Path -Parent $workspace) '.toolcache'))) {
        if (Test-Path $base) {
            $candidates += Get-ChildItem $base -Filter 'python.exe' -Recurse -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName }
        }
    }
    foreach ($c in $candidates) {
        if ($c -and (Test-Path -LiteralPath $c)) { return $c }
    }
    return $null
}

if (-not $Python) { $Python = Find-Python }
if (-not $Python) {
    Fail 'python interpreter not found (put python on PATH, set PYTHON, or pass -Python <path>)' 2
}
if (-not (Test-Path $Python)) { Fail "python not found: $Python" 2 }
Write-Host "python:    $Python"

$exePath = Join-Path $client 'build\womic.exe'
$testExePath = Join-Path $client 'build\test_architecture.exe'
$uiTestExePath = Join-Path $client 'build\test_ui_model.exe'
$fakeDrvExePath = Join-Path $client 'build\fake_drvinst.exe'
$jobTestExePath = Join-Path $client 'build\test_drvbridge_job.exe'
$fontProbeExePath = Join-Path $client 'build\font_probe.exe'

function Invoke-Native([string]$Label, [string]$Exe, [string[]]$Arguments) {
    Write-Host ''
    Write-Host "==> $Label"
    Write-Host "    $Exe $($Arguments -join ' ')"
    & $Exe @Arguments
    $code = $LASTEXITCODE
    if ($code -ne 0) {
        Write-Host "FAILED: $Label (exit $code)"
        exit $code
    }
    Write-Host "OK: $Label (exit 0)"
}

$sources = @(
    'src/main.c', 'src/transport.c', 'src/engine.c', 'src/monitor_ui.c', 'src/devio.c',
    'src/opusdec.c', 'src/drvpkg.c', 'src/drvinst.c', 'src/singleinst.c', 'src/cli.c',
    'src/theme.c', 'src/ui_model.c', 'src/ui_diag.c', 'src/ui_draw.c', 'src/ui_switch.c', 'src/ui_layout.c',
    'src/ui_app_state.c', 'src/ui_app_diag.c',
    'src/ui_voicemeter.c', 'src/ui_help.c', 'src/ui_a11y.c', 'src/drvbridge.c',
    'src/join.c', 'src/join_session.c',
    'src/prefs.c', 'src/auto_reconnect.c', 'src/startup.c'
)
# Zig's cc ignores GCC's -mwindows (it warns "argument unused during
# compilation") and leaves the PE as a console binary. Use the linker flag so
# this verification rebuild keeps build\womic.exe a Windows GUI executable.
$buildArgs = @(
    'cc', '-Os', '-s', '-Wl,--subsystem,windows', '-std=c99', '-Wall', '-Wno-unused-function',
    '-DMICLINK_HAVE_OPUS=1', '-Ideps/opus/include', '-Wl,--gc-sections',
    '-o', 'build\womic.exe'
) + $sources + @(
    'build\monitor.o', 'build\app_res.o',
    '-Ldeps/opus/lib', '-lopus', '-lgdi32', '-luser32', '-lws2_32', '-lbthprops',
    '-luxtheme', '-ldwmapi', '-lshell32', '-lole32', '-lwinmm', '-lsetupapi',
    '-lcrypt32', '-lnewdev', '-ladvapi32', '-lcomctl32', '-luuid',
    '-lwlanapi', '-liphlpapi', '-loleaut32', '-loleacc'
)

$testCompileArgs = @(
    'cc', '-Os', '-std=c99', '-Wall', '-Wno-unused-function',
    '-DMICLINK_JOIN_TEST',
    '-o', 'build\test_architecture.exe',
    'tools\test_architecture.c', 'src\transport.c', 'src\engine.c',
    'src\join.c', 'src\join_session.c',
    '-lws2_32', '-lbthprops', '-lwinmm', '-lwlanapi', '-liphlpapi', '-lole32', '-loleaut32'
)

$uiTestCompileArgs = @(
    'cc', '-Os', '-std=c99', '-Wall', '-Wno-unused-function', '-Wno-macro-redefined',
    '-o', 'build\test_ui_model.exe',
    'tools\test_ui_model.c', 'src\ui_model.c', 'src\ui_diag.c',
    'src\prefs.c', 'src\auto_reconnect.c', 'src\startup.c'
)

foreach ($need in @('build\monitor.o', 'build\app_res.o', 'deps\opus\lib\libopus.a')) {
    if (-not (Test-Path (Join-Path $client $need))) {
        Fail "prerequisite missing: $need (see docs/BUILD.md: portable Windows toolchain)" 2
    }
}

Push-Location $client
try {
    Invoke-Native 'rebuild womic.exe (portable zig)' $Zig $buildArgs
    Invoke-Native 'check womic.exe PE contract' $Python @(
        (Join-Path $client 'tools\check_pe.py'), 'build\womic.exe', 'app'
    )
    Invoke-Native 'compile test_architecture.exe' $Zig $testCompileArgs
    Invoke-Native 'run test_architecture.exe' $testExePath @()
    Invoke-Native 'compile test_ui_model.exe' $Zig $uiTestCompileArgs
    Invoke-Native 'run test_ui_model.exe' $uiTestExePath @()
    Invoke-Native 'compile font_probe.exe' $Zig @(
        'cc', '-Os', '-std=c99', '-Wall', '-Wno-unused-function', '-Wno-macro-redefined',
        '-o', 'build\font_probe.exe',
        'tools\font_probe.c', 'src\ui_draw.c', 'src\ui_switch.c', 'src\theme.c',
        '-lgdi32', '-luser32'
    )
    Invoke-Native 'run font_probe.exe' $fontProbeExePath @()
    Invoke-Native 'compile fake driver installer (test only)' $Zig @(
        'cc', '-Os', '-std=c99', '-Wall', '-Wno-macro-redefined',
        '-o', 'build\fake_drvinst.exe', 'tools\fake_drvinst.c'
    )
    Invoke-Native 'compile test_drvbridge_job.exe' $Zig @(
        'cc', '-Os', '-std=c99', '-Wall', '-Wno-unused-function', '-Wno-macro-redefined',
        '-o', 'build\test_drvbridge_job.exe',
        'tools\test_drvbridge_job.c', 'src\drvbridge.c',
        '-lshell32', '-lole32'
    )
    Invoke-Native 'run test_drvbridge_job.exe' $jobTestExePath @($fakeDrvExePath)
    Invoke-Native 'window mode rejects --transport tcp (diagnostic is command-line only)' $Python @(
        '-c',
        "import subprocess,sys;p=subprocess.run([sys.argv[1],'--transport','tcp'],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=20);text=p.stdout.decode('utf-8','replace');print('rc=%d'%p.returncode);print(text.strip());sys.exit(0 if p.returncode==1 and '--connect --no-gui' in text else 1)",
        $exePath
    )
    Invoke-Native 'stream transport replay tests' $Python @(
        (Join-Path $client 'tools\test_stream_transport.py'), $exePath
    )
    Invoke-Native 'media port end-to-end check (--no-wine)' $Python @(
        (Join-Path $client 'verify\media_port_check.py'), '--exe', $exePath, '--no-wine'
    )
} finally {
    Pop-Location
}

Write-Host ''
Write-Host 'VERIFY PASSED: architecture + model + fonts + stream transport + media port'
exit 0
