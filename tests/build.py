import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TESTS = ROOT / "tests"
BUILD = ROOT / "build" / "tests"
BIN = TESTS / "bin"
LINKER_SCRIPT = TESTS / "link.ld"
PREFIXES = ("riscv-none-elf", "riscv32-unknown-elf", "riscv64-unknown-elf")


def find_tool(name):
    override = os.environ.get(name.upper())
    if override:
        return override
    for prefix in PREFIXES:
        candidate = shutil.which(f"{prefix}-{name.lower()}")
        if candidate:
            return candidate
    return f"{PREFIXES[0]}-{name.lower()}"


ASSEMBLER = find_tool("as")
LINKER = find_tool("ld")
OBJCOPY = find_tool("objcopy")


def run(command):
    print(" ".join(str(part) for part in command))
    subprocess.run(command, check=True)


def main():
    BUILD.mkdir(parents=True, exist_ok=True)
    BIN.mkdir(parents=True, exist_ok=True)
    for source in sorted((TESTS / "src").glob("*.s")):
        name = source.stem
        obj = BUILD / f"{name}.o"
        elf = BUILD / f"{name}.elf"
        binary = BIN / f"{name}.bin"
        try:
            run([ASSEMBLER, "-march=rv32ima_zicsr", "-mabi=ilp32", "-o", str(obj),
                 str(source)])
            run([LINKER, "-m", "elf32lriscv", "--no-relax", "-T", str(LINKER_SCRIPT),
                 "-o", str(elf), str(obj)])
            run([OBJCOPY, "-O", "binary", str(elf), str(binary)])
        except FileNotFoundError as error:
            print(f"missing tool: {error.filename}")
            return 2
        except subprocess.CalledProcessError as error:
            print(f"build failed for {name}: exit {error.returncode}")
            return 1
        print(f"built: {binary}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
