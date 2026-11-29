$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$build = Join-Path $root "build"
New-Item -ItemType Directory -Force -Path $build | Out-Null
$compiler = if ($env:CC) { $env:CC } else { "gcc" }
& $compiler -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -D__USE_MINGW_ANSI_STDIO=1 -I (Join-Path $root "include") `
    (Join-Path $root "src\main.c") `
    (Join-Path $root "src\cpu.c") `
    (Join-Path $root "src\memory.c") `
    (Join-Path $root "src\jit_decode.c") `
    (Join-Path $root "src\jit_emit.c") `
    (Join-Path $root "src\jit_host.c") `
    (Join-Path $root "src\jit_runtime.c") `
    (Join-Path $root "src\jit_translate.c") `
    -o (Join-Path $build "rv32emu.exe")
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
Write-Output "built: $build\rv32emu.exe"
