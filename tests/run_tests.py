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
    ("zlang_m_ext", b"ZLANG M EXT PASS\n", 0),
    ("a_ext", b"A EXT PASS\n", 0),
    ("priv", b"PRIV PASS\n", 0),
    ("uart", b"UART OK\n", 0),
    ("timer", b"TIMER PASS\n", 0),
    ("sv32", b"SV32 PASS\n", 0),
    ("char", b"RV\n", 0),
)
MODES = (
    ("interp", ()),
    ("jit", ("--jit",)),
)

MODE_TIMEOUT = {
    "interp": 30,
    "jit": 20,
}

# The fixed-point servo firmware prints a ~4.7 KB CSV trace, so its reference
# output is kept in a file instead of a literal.  Interpreter and JIT must
# both reproduce it byte for byte; a passing run only echoes the PID summary.
PID_CASE = "pid_control"
PID_EXPECTED = ROOT / "tests" / "expected" / "pid_control_stdout.txt"
PID_MODE_TIMEOUT = {"interp": 120, "jit": 300}


def run(binary, *extra, timeout=30):
    command = [str(EXE), *extra, str(binary)]
    return subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                          timeout=timeout)


def summarize_pid_output(stdout):
    """Return the PID_SUMMARY line, or the tail of the trace when missing."""
    for line in stdout.splitlines():
        if line.startswith(b"PID_SUMMARY"):
            return line.decode()
    return stdout.splitlines()[-1].decode(errors="replace") if stdout else "<empty>"


def check_pid_case(failures):
    """Compare the servo firmware against the reference C build in both modes."""
    if not PID_EXPECTED.exists():
        print(f"FAIL pid_control: missing reference {PID_EXPECTED}")
        return failures + 1
    expected = PID_EXPECTED.read_bytes()
    binary = ROOT / "tests" / "bin" / f"{PID_CASE}.bin"
    for mode, flags in MODES:
        label = f"{mode}/{PID_CASE}"
        if not binary.exists():
            print(f"FAIL {label}: missing binary {binary}")
            failures += 1
            continue
        try:
            completed = run(binary, *flags, timeout=PID_MODE_TIMEOUT[mode])
        except subprocess.TimeoutExpired:
            print(f"FAIL {label}: timeout")
            failures += 1
            continue
        if completed.returncode != 0 or completed.stdout != expected:
            print(f"FAIL {label}")
            print(f"  exit: {completed.returncode}")
            print(f"  bytes: {len(completed.stdout)} of {len(expected)}")
            got = completed.stdout.splitlines()
            want = expected.splitlines()
            for index, line in enumerate(want):
                actual = got[index] if index < len(got) else b"<missing>"
                if actual != line:
                    print(f"  first mismatch line {index + 1}:")
                    print(f"    expected {line!r}")
                    print(f"    actual   {actual!r}")
                    break
            failures += 1
        else:
            print(f"PASS {label}: {len(completed.stdout)} bytes identical "
                  f"({summarize_pid_output(completed.stdout)})")
    return failures


def main():
    if not EXE.exists():
        print(f"missing emulator: {EXE}")
        return 2

    failures = 0
    for mode, flags in MODES:
        for name, expected_stdout, expected_code in CASES:
            binary = ROOT / "tests" / "bin" / f"{name}.bin"
            label = f"{mode}/{name}"
            if not binary.exists():
                print(f"FAIL {label}: missing binary {binary}")
                failures += 1
                continue
            try:
                completed = run(binary, *flags, timeout=MODE_TIMEOUT[mode])
            except subprocess.TimeoutExpired:
                print(f"FAIL {label}: timeout")
                failures += 1
                continue
            if completed.returncode != expected_code or completed.stdout != expected_stdout:
                print(f"FAIL {label}")
                print(f"  exit: {completed.returncode}")
                print(f"  stdout: {completed.stdout!r}")
                print(f"  stderr: {completed.stderr.decode(errors='replace')}")
                failures += 1
            else:
                print(f"PASS {label}: {completed.stdout.decode(errors='replace').strip()}")

    failures = check_pid_case(failures)

    hello = ROOT / "tests" / "bin" / "hello.bin"
    guarded = run(hello, "--max-steps", "1")
    if guarded.returncode != 1 or b"step limit" not in guarded.stderr:
        print("FAIL guard: step limit was not enforced")
        failures += 1
    else:
        print("PASS guard: step limit enforced")

    guarded_jit = run(hello, "--jit", "--max-steps", "1")
    if guarded_jit.returncode != 1 or b"step limit" not in guarded_jit.stderr:
        print("FAIL guard/jit: step limit was not enforced")
        failures += 1
    else:
        print("PASS guard/jit: step limit enforced")

    jit_stats = run(ROOT / "tests" / "bin" / "isa.bin", "--jit", "--stats")
    if jit_stats.returncode != 0 or b"instructions=" not in jit_stats.stderr:
        print("FAIL jit/stats: statistics were not reported")
        failures += 1
    else:
        print("PASS jit/stats: statistics reported")

    if failures != 0:
        print(f"{failures} test(s) failed")
        return 1
    print("all tests passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
