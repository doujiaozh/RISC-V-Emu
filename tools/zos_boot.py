import argparse
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ZOS_ROOT = Path(os.environ.get("ZOS_ROOT", ROOT.parent / "Z-OS")).resolve()
ZOS_BUILDER = ZOS_ROOT / "tools" / "build.py"
ZOS_KERNEL = ZOS_ROOT / "build" / "riscv" / "zos-riscv.bin"
BOOT_DIR = ROOT / "build" / "zos"
BOOT_IMAGE = BOOT_DIR / "z-os-riscv.bin"
EMULATOR = ROOT / "build" / ("rv32emu.exe" if os.name == "nt" else "rv32emu")
MAX_STEPS = "5000000"
EXPECTED_MARKERS = [
    "Z-OS",
    "HAL: riscv32",
    "SV32 paging enabled",
    "kernel self-test: uart transmit ready PASS",
    "kernel self-test: sv32 mode and root page table PASS",
    "kernel self-test: sv32 kernel identity mapping PASS",
    "kernel self-test: sv32 user code and data mapping PASS",
    "kernel self-test: ram read and write PASS",
    "kernel self-test: context switch preserves state PASS",
    "kernel self-test: machine timer interrupt PASS",
    "kernel self-test: no unexpected traps PASS",
    "z-os: boot banner OK",
    "z-os: kernel self-test complete",
]


def run(command, cwd):
    printable = " ".join(str(part) for part in command)
    result = subprocess.run(command, cwd=str(cwd), text=True, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT)
    if result.returncode != 0:
        print(printable)
        print(result.stdout)
        return False
    return True


def build_kernel():
    if not ZOS_BUILDER.exists():
        print("missing Z-OS builder: " + str(ZOS_BUILDER))
        print("set ZOS_ROOT to the Z-OS checkout when it is not a sibling directory")
        return False
    if not run([sys.executable, str(ZOS_BUILDER), "build", "--arch", "riscv"], ZOS_ROOT):
        return False
    if not ZOS_KERNEL.exists():
        print("missing Z-OS riscv kernel: " + str(ZOS_KERNEL))
        return False
    BOOT_DIR.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(ZOS_KERNEL, BOOT_IMAGE)
    return True


def ensure_emulator():
    if EMULATOR.exists():
        return True
    if os.name == "nt":
        script = ROOT / "build.ps1"
        return run(["powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", str(script)], ROOT)
    return run(["make"], ROOT)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--no-build", action="store_true")
    parser.add_argument("--trace", action="store_true")
    parser.add_argument("--max-steps", default=MAX_STEPS)
    parsed = parser.parse_args()

    if not ensure_emulator():
        print("failed to build the emulator")
        return 2
    if not parsed.no_build:
        if not build_kernel():
            print("failed to build the Z-OS riscv kernel")
            return 2
    if not BOOT_IMAGE.exists():
        print("missing boot image: " + str(BOOT_IMAGE))
        return 2

    command = [str(EMULATOR), "--max-steps", parsed.max_steps]
    if parsed.trace:
        command.append("--trace")
    command.append(str(BOOT_IMAGE))
    completed = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                               timeout=120)
    stdout = completed.stdout.decode(errors="replace")
    stderr = completed.stderr.decode(errors="replace")
    print(stdout, end="")
    if stderr.strip():
        print(stderr, end="")

    failures = 0
    for marker in EXPECTED_MARKERS:
        if marker not in stdout:
            print("FAIL marker missing: " + marker)
            failures += 1
    if "FAIL" in stdout:
        print("FAIL kernel self-test reported a failure")
        failures += 1
    if completed.returncode != 0:
        print("FAIL emulator exit code " + str(completed.returncode))
        failures += 1
    if failures != 0:
        print(str(failures) + " Z-OS boot check(s) failed")
        return 1
    print("Z-OS booted on rv32emu from " + str(BOOT_IMAGE))
    return 0


if __name__ == "__main__":
    sys.exit(main())
