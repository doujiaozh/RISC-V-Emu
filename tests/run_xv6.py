import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = ROOT / "build" / ("rv32emu.exe" if os.name == "nt" else "rv32emu")
KERNEL = ROOT / "xv6" / "kernel.bin"
DISK = ROOT / "xv6" / "fs.img"
BOOT = "0x80000000"
STEPS = "400000000"


def main():
    if not EXE.exists():
        print("missing emulator: " + str(EXE))
        return 2
    if not KERNEL.exists():
        print("missing kernel: " + str(KERNEL))
        return 2

    command = [
        str(EXE),
        "--jit",
        "--boot",
        BOOT,
        "--max-steps",
        STEPS,
        str(KERNEL),
    ]
    if DISK.exists():
        command = [
            str(EXE),
            "--jit",
            "--boot",
            BOOT,
            "--disk",
            str(DISK),
            "--max-steps",
            STEPS,
            str(KERNEL),
        ]

    completed = subprocess.run(
        command,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        timeout=900,
    )
    banner = completed.stdout.decode(errors="replace")

    print("--- stdout ---")
    print(banner)
    print("--- stderr ---")
    print(completed.stderr.decode(errors="replace"))

    if "xv6 kernel is booting" in banner:
        print("XV6 BANNER PASS")
        return 0

    print("XV6 BANNER FAIL")
    return 1


if __name__ == "__main__":
    sys.exit(main())
