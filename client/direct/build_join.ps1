$ErrorActionPreference = 'Stop'
# Build the hardware-independent native fixture for the Windows join path.
# The join path is plain C (wlanapi + iphlpapi), so it does NOT need VS2022 or
# C++/WinRT.  Any C compiler for x86_64 Windows works: zig cc (portable) or
# mingw-w64 gcc.  Override the compiler with the ZIG or CC environment variable.
$root = (Resolve-Path "$PSScriptRoot/../..").Path
$out = "$root/client/build"
New-Item -ItemType Directory -Force $out | Out-Null

$zig = $env:ZIG
if (-not $zig) {
    $candidates = @(
        "$root/../.toolcache/zig/ziglang/zig.exe",
        "$root/../../.toolcache/zig/ziglang/zig.exe"
    )
    foreach ($c in $candidates) { if (Test-Path $c) { $zig = (Resolve-Path $c).Path; break } }
}
if (-not $zig) {
    $cmd = Get-Command zig.exe -ErrorAction SilentlyContinue
    if ($cmd) { $zig = $cmd.Source }
}

$join = (Resolve-Path "$PSScriptRoot/../src/join.c").Path
$fixture = (Resolve-Path "$PSScriptRoot/join_test.c").Path
$target = "$out/test_join.dll"

if ($zig) {
    & $zig cc -target x86_64-windows-gnu -shared -std=c99 -O2 -DMICLINK_JOIN_TEST `
        $fixture $join -o $target -lwlanapi -liphlpapi -lole32 -loleaut32 -lws2_32
    if ($LASTEXITCODE -ne 0) { throw 'join test fixture build failed (zig cc)' }
} else {
    $cc = $env:CC
    if (-not $cc) { $g = Get-Command gcc.exe -ErrorAction SilentlyContinue; if ($g) { $cc = $g.Source } }
    if (-not $cc) {
        throw 'No C compiler found: install mingw-w64 gcc, or provide a portable zig (set ZIG) or gcc (set CC)'
    }
    & $cc -shared -std=c99 -O2 -DMICLINK_JOIN_TEST $fixture $join -o $target -lwlanapi -liphlpapi -lole32 -loleaut32 -lws2_32
    if ($LASTEXITCODE -ne 0) { throw 'join test fixture build failed (gcc)' }
}
Write-Host "built: $target"
