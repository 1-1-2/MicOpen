$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'build'
New-Item -ItemType Directory -Force $out | Out-Null

$zig = $env:ZIG
if (-not $zig) {
    $candidates = @(
        (Join-Path $root '..\..\..\.toolcache\zig\ziglang\zig.exe'),
        (Join-Path $root '..\..\.toolcache\zig\ziglang\zig.exe'),
        (Join-Path $PSScriptRoot '..\.toolcache\zig\ziglang\zig.exe')
    )
    foreach ($c in $candidates) {
        if (Test-Path $c) { $zig = $c; break }
    }
}
if (-not $zig) {
    $found = Get-Command zig.exe -ErrorAction SilentlyContinue
    if ($found) { $zig = $found.Source }
}
if (-not $zig) { throw 'zig.exe not found; set $env:ZIG.' }

$src = @(
    (Join-Path $PSScriptRoot 'join_cli.c'),
    (Join-Path $root 'src\join.c')
)
$exe = Join-Path $out 'join_cli.exe'

& $zig cc -target x86_64-windows-gnu -std=c99 -O2 -Wall -Wextra `
    $src -o $exe -lwlanapi -liphlpapi -lole32 -loleaut32 -lws2_32
if ($LASTEXITCODE -ne 0) { throw "zig compile failed, exit=$LASTEXITCODE" }

Write-Output "JOIN_CLI=$exe"
Write-Output "ZIG=$zig"
