# RISC-V RV32I Emulator

一个用 C11 实现的 32 位 RISC-V 指令集模拟器。项目从指令编码层面完成取指、译码、执行、访存和系统调用，可直接运行纯二进制 RV32I 程序。

## 特性

- 完整的 32 个通用寄存器与 32 位程序计数器
- 4 MiB 平坦内存，小端字节序，边界检查与对齐检查
- 纯二进制加载器，程序默认加载到 `0x00000000`
- RV32I 算术、逻辑、移位、比较、分支、跳转、加载、存储指令
- ECALL 系统调用：打印字符、写标准输出、退出模拟器
- 单步跟踪、指令统计、最大指令数保护
- 无运行时依赖，Windows 与 Linux 均可编译

## 支持的指令

| 类别 | 指令 |
| --- | --- |
| 上层立即数 | LUI, AUIPC |
| 跳转 | JAL, JALR |
| 分支 | BEQ, BNE, BLT, BGE, BLTU, BGEU |
| 加载 | LB, LH, LW, LBU, LHU |
| 存储 | SB, SH, SW |
| 立即数运算 | ADDI, SLTI, SLTIU, XORI, ORI, ANDI, SLLI, SRLI, SRAI |
| 寄存器运算 | ADD, SUB, SLL, SLT, SLTU, XOR, SRL, SRA, OR, AND |
| 环境 | FENCE, FENCE.I, ECALL, EBREAK |

## 内存布局

| 区域 | 起始地址 | 说明 |
| --- | --- | --- |
| 程序 | `0x00000000` | 二进制镜像加载位置 |
| RAM | `0x00000000` - `0x003FFFFF` | 4 MiB 可读写内存 |
| 初始栈顶 | `0x003FFFF0` | 启动时写入 `sp` |

## ECALL ABI

| `a7` | 功能 | 参数 | 返回值 |
| --- | --- | --- | --- |
| `1` | 打印单字节 | `a0` = 字符 | `a0` = 1 |
| `64` | 写文件描述符 | `a0` = 1 或 2, `a1` = 缓冲区, `a2` = 长度 | `a0` = 写入长度 |
| `93` | 退出模拟器 | `a0` = 退出码 | 进程退出 |

## 构建

Windows:

```powershell
.\build.ps1
```

Linux:

```bash
make
```

生成的可执行文件位于 `build/rv32emu`，Windows 下为 `build/rv32emu.exe`。

## 运行

```powershell
.\build\rv32emu.exe tests\bin\hello.bin
```

输出:

```text
Hello RISC-V
```

跟踪执行:

```powershell
.\build\rv32emu.exe --trace tests\bin\hello.bin
```

统计信息:

```powershell
.\build\rv32emu.exe --stats tests\bin\hello.bin
```

限制最大指令数:

```powershell
.\build\rv32emu.exe --max-steps 1000 tests\bin\hello.bin
```

## 测试

预编译的 RV32I 测试二进制位于 `tests/bin`。运行验证:

```powershell
python tests\run_tests.py
```

测试覆盖:

- `hello.bin`: 使用 `SYS_write` 输出 `Hello RISC-V`
- `isa.bin`: 验证 ADD, SUB, AND, OR, BEQ, BNE, LW, SW 及符号扩展加载
- `full.bin`: 覆盖 RV32I 的算术、逻辑、移位、比较、全部六种分支、JAL/JALR、LUI/AUIPC、字节/半字/字访存
- `char.bin`: 使用单字符系统调用输出 `RV`
- 最大指令数保护

从源码重建测试二进制需要 RISC-V 汇编器、链接器和 `objcopy`。默认工具名为 `riscv-none-elf-as`、`riscv-none-elf-ld`、`riscv-none-elf-objcopy`，也可通过环境变量指定:

```powershell
$env:RISCV_AS = "C:\toolchain\bin\riscv-none-elf-as.exe"
$env:RISCV_LD = "C:\toolchain\bin\riscv-none-elf-ld.exe"
$env:RISCV_OBJCOPY = "C:\toolchain\bin\riscv-none-elf-objcopy.exe"
python tests\build.py
```

## 项目结构

```text
RISC-V-Emu/
├── include/rv32i.h
├── src/main.c
├── src/cpu.c
├── src/memory.c
├── tests/src/*.s
├── tests/bin/*.bin
├── tests/build.py
├── tests/link.ld
├── tests/run_tests.py
├── build.ps1
└── Makefile
```

## 验证结果

验证命令:

```powershell
python tests\run_tests.py
```

结果:

```text
PASS hello: Hello RISC-V
PASS isa: ISA PASS
PASS full: RV32I FULL PASS
PASS char: RV
PASS guard: step limit enforced
all tests passed
```
