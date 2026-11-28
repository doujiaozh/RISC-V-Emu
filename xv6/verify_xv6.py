#!/usr/bin/env python3
"""xv6-riscv boot verification: boot kernel, reach shell, run ls and echo."""

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = ROOT / "build" / ("rv32emu.exe" if os.name == "nt" else "rv32emu")
KERNEL = ROOT / "xv6" / "kernel.bin"
DISK = ROOT / "xv6" / "fs.img"
BOOT = "0x80000000"
STEPS = "1500000000"


def run(input_text):
    command = [
        str(EXE),
        "--boot",
        BOOT,
        "--disk",
        str(DISK),
        "--max-steps",
        STEPS,
        str(KERNEL),
    ]
    if input_text:
        script_path = ROOT / "xv6" / "shell-input.txt"
        with open(script_path, "w", encoding="ascii") as handle:
            handle.write(input_text)
        command = [
            str(EXE),
            "--boot",
            BOOT,
            "--disk",
            str(DISK),
            "--input",
            str(script_path),
            "--max-steps",
            STEPS,
            str(KERNEL),
        ]
    return subprocess.run(
        command,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=900,
    )


def main():
    if not EXE.exists():
        print(f"missing emulator: {EXE}")
        return 2
    if not KERNEL.exists() or not DISK.exists():
        print("missing xv6 artifacts")
        return 2

    failures = 0

    boot = run(None)
    banner = boot.stdout.decode(errors="replace")
    if "xv6 kernel is booting" not in banner:
        print("FAIL boot: banner not found")
        failures += 1
    else:
        print("PASS boot: banner")

    if "init: starting sh" not in banner:
        print("FAIL boot: init did not start")
        failures += 1

    if "$" not in banner:
        print("FAIL boot: shell prompt not found")
        failures += 1
    else:
        print("PASS boot: shell prompt")

    listing = run("ls\n").stdout.decode(errors="replace")
    if "README.md" not in listing or "usertests" not in listing:
        print("FAIL ls: file listing missing")
        failures += 1
    else:
        print("PASS ls: filesystem listing")

    echoed = run("echo hello_xv6\n").stdout.decode(errors="replace")
    if "hello_xv6" not in echoed:
        print("FAIL echo: output missing")
        failures += 1
    else:
        print("PASS echo: shell command")

    if failures != 0:
        print(f"{failures} xv6 check(s) failed")
        return 1
    print("all xv6 checks passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
