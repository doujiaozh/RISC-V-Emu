import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = ROOT / "build" / ("rv32emu.exe" if os.name == "nt" else "rv32emu")
CASES = (
    ("hello", b"Hello RISC-V\n", 0),
    ("isa", b"ISA PASS\n", 0),
    ("full", b"RV32I FULL PASS\n", 0),
    ("m_ext", b"M EXT PASS\n", 0),
    ("a_ext", b"A EXT PASS\n", 0),
    ("priv", b"PRIV PASS\n", 0),
    ("uart", b"UART OK\n", 0),
    ("timer", b"TIMER PASS\n", 0),
    ("sv32", b"SV32 PASS\n", 0),
    ("char", b"RV\n", 0),
)


def run(binary, *extra):
    command = [str(EXE), *extra, str(binary)]
    return subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=10)


def main():
    if not EXE.exists():
        print(f"missing emulator: {EXE}")
        return 2

    failures = 0
    for name, expected_stdout, expected_code in CASES:
        binary = ROOT / "tests" / "bin" / f"{name}.bin"
        if not binary.exists():
            print(f"FAIL {name}: missing binary {binary}")
            failures += 1
            continue
        completed = run(binary)
        if completed.returncode != expected_code or completed.stdout != expected_stdout:
            print(f"FAIL {name}")
            print(f"  exit: {completed.returncode}")
            print(f"  stdout: {completed.stdout!r}")
            print(f"  stderr: {completed.stderr.decode(errors='replace')}")
            failures += 1
        else:
            print(f"PASS {name}: {completed.stdout.decode(errors='replace').strip()}")

    hello = ROOT / "tests" / "bin" / "hello.bin"
    guarded = run(hello, "--max-steps", "1")
    if guarded.returncode != 1 or b"step limit" not in guarded.stderr:
        print("FAIL guard: step limit was not enforced")
        failures += 1
    else:
        print("PASS guard: step limit enforced")

    if failures != 0:
        print(f"{failures} test(s) failed")
        return 1
    print("all tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
