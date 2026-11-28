$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $MyInvocation.MyCommand.Path
$emu = Join-Path $root "..\build\rv32emu.exe"
$kernel = Join-Path $root "..\xv6\kernel.bin"
$disk = Join-Path $root "..\xv6\fs.img"
$inputFile = "-"
$steps = "1500000000"

$positional = @()
for ($i = 0; $i -lt $args.Count; $i += 1) {
    if ($args[$i] -eq "--steps") {
        $steps = $args[$i + 1]
        $i += 1
    } else {
        $positional += $args[$i]
    }
}

if ($positional.Count -ge 1) {
    $inputFile = $positional[0]
}

if (-not (Test-Path $emu)) {
    & (Join-Path $root "..\build.ps1")
}

$command = @("--boot", "0x80000000", "--disk", $disk, "--max-steps", $steps)
if ($inputFile -ne "-") {
    $command += @("--input", $inputFile)
}
$command += $kernel

& $emu @command
