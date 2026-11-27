# RISC-V RV32IMA Emulator with Privileged Mode

一个用 C11 实现的 32 位 RISC-V 指令集模拟器。项目从指令编码层面完成取指、译码、执行、访存、CSR 访问与异常陷入，支持 RV32I、M 扩展、A 扩展基础原子指令以及 Zicsr，可在机器模式与用户模式之间切换。

## 特性

- 完整的 32 个通用寄存器与 32 位程序计数器
- M 扩展：硬件乘除法与有符号、无符号高位乘法
- A 扩展：LR.W、SC.W 与保留集失效逻辑
- Zicsr：六种 CSR 读写指令
- M-mode 与 U-mode 特权级
- mstatus、mtvec、mepc、mcause 四个核心特权 CSR
- MRET 返回与 MPP、MIE、MPIE 状态维护
- 基于 mtvec 和 mepc 的同步异常陷入
- 4 MiB 平坦内存，小端字节序，边界检查与对齐检查
- 纯二进制加载器，程序默认加载到 `0x00000000`
- ECALL 主机调用：打印字符、写标准输出、退出模拟器
- 单步跟踪、指令统计、陷阱统计、最大指令数保护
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
| M 扩展 | MUL, MULH, MULHSU, MULHU, DIV, DIVU, REM, REMU |
| A 扩展 | LR.W, SC.W |
| CSR | CSRRW, CSRRS, CSRRC, CSRRWI, CSRRSI, CSRRCI |
| 特权 | ECALL, EBREAK, MRET |
| 内存序 | FENCE, FENCE.I |

## 特权与异常

复位后进入 M-mode。软件通过设置 `mstatus.MPP`、`mepc` 并执行 MRET 切换到 U-mode。

陷入发生时：

1. `mepc` 写入触发异常的指令地址。
2. `mcause` 写入异常原因。
3. `mstatus.MPP` 记录陷入前特权级，`MPIE` 保存原 `MIE`，随后关闭 `MIE`。
4. 特权级切换到 M-mode，`pc` 跳转到 `mtvec` 基址。

当前实现的异常原因：

| mcause | 含义 |
| --- | --- |
| 0 | 指令地址未对齐 |
| 1 | 指令访问错误 |
| 2 | 非法指令 |
| 3 | 断点 |
| 4 | 加载地址未对齐 |
| 5 | 加载访问错误 |
| 6 | 存储地址未对齐 |
| 7 | 存储访问错误 |
| 8 | U-mode ECALL |

M-mode 下的 ECALL 保留为主机环境调用，以兼容现有裸机程序与测试；U-mode 下的 ECALL 按架构规范触发 `mcause = 8` 的陷入。陷入处理程序运行于 M-mode，可使用主机 ECALL 完成输出和退出。

## CSR

| 地址 | 名称 | 说明 |
| --- | --- | --- |
| `0x300` | mstatus | MIE、MPIE、MPP |
| `0x305` | mtvec | 陷阱向量基址，支持直接模式与向量模式编码 |
| `0x341` | mepc | 异常指令地址 |
| `0x342` | mcause | 异常原因 |

U-mode 访问机器级 CSR 会触发非法指令异常。CSR 指令支持寄存器与 5 位立即数两种形式。

## A 扩展语义

- `LR.W` 读取字并建立保留集。
- `SC.W` 仅在保留地址匹配时写入，成功写入 `rd = 0`，失败写入 `rd = 1`。
- 对保留字的普通 SB、SH、SW 会使保留集失效。
- SC.W 地址不匹配、未建立保留集或发生陷入时，写入失败。
- 当前模型为单核，不模拟多 hart 的总线监听，但保留集失效路径完整。

## ECALL 主机 ABI

| a7 | 功能 | 参数 | 返回值 |
| --- | --- | --- | --- |
| 1 | 打印单字节 | a0 = 字符 | a0 = 1 |
| 64 | 写文件描述符 | a0 = 1 或 2, a1 = 缓冲区, a2 = 长度 | a0 = 写入长度 |
| 93 | 退出模拟器 | a0 = 退出码 | 进程退出 |

## 内存布局

| 区域 | 起始地址 | 说明 |
| --- | --- | --- |
| 程序 | `0x00000000` | 二进制镜像加载位置 |
| RAM | `0x00000000` - `0x003FFFFF` | 4 MiB 可读写内存 |
| 初始栈顶 | `0x003FFFF0` | 启动时写入 sp |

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
.\build\rv32emu.exe tests\bin\priv.bin
```

跟踪执行:

```powershell
.\build\rv32emu.exe --trace tests\bin\priv.bin
```

统计信息:

```powershell
.\build\rv32emu.exe --stats tests\bin\priv.bin
```

限制最大指令数:

```powershell
.\build\rv32emu.exe --max-steps 1000 tests\bin\hello.bin
```

## 测试

预编译的 RV32IMA_Zicsr 测试二进制位于 `tests/bin`。运行验证:

```powershell
python tests\run_tests.py
```

测试覆盖:

- `hello.bin`: 使用 SYS_write 输出 `Hello RISC-V`
- `isa.bin`: 验证基础算术、分支与访存
- `full.bin`: 覆盖 RV32I 全部主要指令类别
- `m_ext.bin`: 验证八条 M 扩展指令、除零与有符号溢出
- `a_ext.bin`: 验证 LR.W、SC.W 成功路径、保留集失效与地址不匹配失败
- `priv.bin`: 验证六种 CSR 指令、四个机器 CSR、M 到 U 切换、ECALL 陷入、U-mode CSR 访问陷入与非法指令陷入
- `char.bin`: 使用单字符系统调用输出 `RV`
- 最大指令数保护

从源码重建测试二进制需要 RISC-V 汇编器、链接器和 objcopy。默认工具名为 `riscv-none-elf-as`、`riscv-none-elf-ld`、`riscv-none-elf-objcopy`，也可通过环境变量指定:

```powershell
$env:RISCV_AS = "C:\toolchain\bin\riscv-none-elf-as.exe"
$env:RISCV_LD = "C:\toolchain\bin\riscv-none-elf-ld.exe"
$env:RISCV_OBJCOPY = "C:\toolchain\bin\riscv-none-elf-objcopy.exe"
python tests\build.py
```

测试源码统一使用 `-march=rv32ima_zicsr -mabi=ilp32` 汇编与链接。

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
PASS m_ext: M EXT PASS
PASS a_ext: A EXT PASS
PASS priv: PRIV PASS
PASS char: RV
PASS guard: step limit enforced
all tests passed
```

priv.bin 调试统计:

```text
PRIV PASS
rv32emu: instructions=129 pc=0x0000019c mode=M traps=4 exit=0
```
