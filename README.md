# RISC-V RV32IMA_Zicsr Emulator with SV32 and MMIO

一个用 C11 实现的 32 位 RISC-V 指令集模拟器。项目从指令编码层面完成取指、译码、执行、虚拟内存转换、MMIO 设备访问与异常及中断陷入，支持 RV32I、M 扩展、A 扩展基础原子指令、Zicsr、SV32 分页、UART 与 CLINT 定时器。

## 特性

- 完整的 32 个通用寄存器与 32 位程序计数器
- M 扩展：硬件乘除法与有符号、无符号高位乘法
- A 扩展：LR.W、SC.W 与保留集失效逻辑
- Zicsr：六种 CSR 读写指令
- M-mode 与 U-mode 特权级
- SV32 两级页表、4 KiB 页与 4 MiB 大页
- 取指、加载、存储全部经过虚拟地址转换
- 页表 A/D 位硬件更新与缺页异常
- MMIO UART：发送字符、线路状态寄存器
- CLINT：mtime、mtimecmp 与机器定时器中断
- mstatus、mtvec、mepc、mcause、mie、mip、satp 核心 CSR
- 直接与向量两种中断向量模式
- 4 MiB 平坦物理内存，小端字节序，边界检查与对齐检查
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

## 内存布局

| 区域 | 地址 | 说明 |
| --- | --- | --- |
| RAM | `0x00000000` - `0x003FFFFF` | 4 MiB 可读写物理内存 |
| CLINT | `0x02000000` | mtimecmp 与 mtime |
| UART | `0x10000000` | THR、RBR、LSR |
| 初始栈顶 | `0x003FFFF0` | 启动时写入 sp |

## CSR

| 地址 | 名称 | 说明 |
| --- | --- | --- |
| `0x180` | satp | SV32 MODE、ASID、根页表 PPN |
| `0x300` | mstatus | MIE、MPIE、MPP |
| `0x304` | mie | 机器中断使能，当前实现 MTIE |
| `0x305` | mtvec | 陷阱向量基址与直接/向量模式 |
| `0x341` | mepc | 异常或中断指令地址 |
| `0x342` | mcause | 异常原因或带最高位的中断原因 |
| `0x344` | mip | 挂起中断，当前实现 MTIP |

U-mode 访问机器级 CSR 或 satp 会触发非法指令异常。CSR 指令支持寄存器与 5 位立即数两种形式。

## 特权与异常

复位后进入 M-mode。软件通过设置 `mstatus.MPP`、`mepc` 并执行 MRET 切换到 U-mode。

陷入发生时：

1. `mepc` 写入触发异常的指令地址或中断前的下一条指令地址。
2. `mcause` 写入异常原因；中断原因最高位置 1。
3. `mstatus.MPP` 记录陷入前特权级，`MPIE` 保存原 `MIE`，随后关闭 `MIE`。
4. 特权级切换到 M-mode，`pc` 跳转到 `mtvec` 基址；向量模式中断使用基址加四倍中断号。

异常原因：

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
| 12 | 指令缺页 |
| 13 | 加载缺页 |
| 15 | 存储缺页 |

中断原因：

| mcause | 含义 |
| --- | --- |
| `0x80000007` | 机器定时器中断 |

M-mode 下的 ECALL 保留为主机环境调用，以兼容现有裸机程序与测试；U-mode 下的 ECALL 按架构规范触发 `mcause = 8` 的陷入。陷入处理程序运行于 M-mode，可使用主机 ECALL 完成输出和退出。

## SV32 虚拟内存

- `satp.MODE = 0` 为 Bare 模式，虚拟地址等于物理地址。
- `satp.MODE = 1` 为 SV32，使用两级页表。
- 根页表物理地址由 `satp.PPN` 左移 12 位得到。
- 支持 4 KiB 页与 4 MiB 大页。
- 检查 V、R、W、X、U 权限位。
- 首次访问自动置位 A 位，存储操作自动置位 D 位。
- 页表项非法、权限不足或 U 位不匹配触发缺页异常。
- 页表位于物理 RAM，页表遍历不经过 MMU。
- 当前模型没有 TLB，每次访问均遍历页表。
- 当前翻译在 U-mode 生效；M-mode 地址不翻译，未实现 MPRV。

## UART

UART 映射在 `0x10000000`：

| 偏移 | 名称 | 行为 |
| --- | --- | --- |
| 0 | THR / RBR | 写入字节输出到终端；读取返回 0，当前无输入源 |
| 5 | LSR | 读取返回 `0x60`，表示发送保持寄存器与发送器为空 |

程序使用 `SB` 向 `0x10000000` 写入字符，模拟器立即刷新终端输出。

## CLINT 与定时器中断

CLINT 映射在 `0x02000000`：

| 地址 | 名称 | 说明 |
| --- | --- | --- |
| `0x02004000` | mtimecmp 低 32 位 | 定时器比较值 |
| `0x02004004` | mtimecmp 高 32 位 | 定时器比较值 |
| `0x0200BFF8` | mtime 低 32 位 | 定时器计数 |
| `0x0200BFFC` | mtime 高 32 位 | 定时器计数 |

- mtime 每条成功提交的指令递增 1，行为确定且可复现。
- mtimecmp 复位值为全 1，避免启动时误触发。
- mtime 大于等于 mtimecmp 时置位 mip.MTIP。
- mie.MTIE 与 mip.MTIP 同时为 1 且全局中断允许时触发机器定时器中断。
- 在 U-mode 中，M-mode 中断不受 mstatus.MIE 限制；在 M-mode 中需要 mstatus.MIE 为 1。
- 中断处理程序通常写入更大的 mtimecmp 或清除 mie.MTIE 来消除挂起。

## ECALL 主机 ABI

| a7 | 功能 | 参数 | 返回值 |
| --- | --- | --- | --- |
| 1 | 打印单字节 | a0 = 字符 | a0 = 1 |
| 64 | 写文件描述符 | a0 = 1 或 2, a1 = 缓冲区, a2 = 长度 | a0 = 写入长度 |
| 93 | 退出模拟器 | a0 = 退出码 | 进程退出 |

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
.\build\rv32emu.exe tests\bin\sv32.bin
```

跟踪执行:

```powershell
.\build\rv32emu.exe --trace tests\bin\timer.bin
```

统计信息:

```powershell
.\build\rv32emu.exe --stats tests\bin\sv32.bin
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
- `priv.bin`: 验证六种 CSR 指令、机器 CSR、M 到 U 切换、ECALL 陷入、U-mode CSR 访问陷入与非法指令陷入
- `uart.bin`: 通过 MMIO UART 输出 `UART OK`
- `timer.bin`: 验证 mtime 递增、mtimecmp、mie、mip、定时器中断与 mcause
- `sv32.bin`: 验证两级页表、4 KiB 页、非恒等虚拟取指、虚拟地址读写、A/D 位更新与加载缺页异常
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
├── tools/zos_boot.py
├── build.ps1
└── Makefile
```

## 引导 Z-OS

本模拟器可作为 Z-OS riscv32 移植的启动目标。`tools/zos_boot.py` 会调用
Z-OS 仓库的构建脚本，把生成的 `build/riscv/zos-riscv.bin` 复制到本仓库的
`build/zos/z-os-riscv.bin`，然后加载到地址 `0x00000000` 运行并校验输出。

```powershell
$env:ZOS_ROOT = "D:\Code\zos-riscv-port"
python tools\zos_boot.py
```

`ZOS_ROOT` 缺省为本仓库的同级目录 `../Z-OS`。也可通过 Makefile 调用:

```bash
make zos
make zos-trace
```

校验的启动标记:

```text
Z-OS
HAL: riscv32 (rv32ima_zicsr)
Boot: SV32 paging enabled, machine mode
kernel self-test: uart transmit ready PASS
kernel self-test: sv32 mode and root page table PASS
kernel self-test: sv32 kernel identity mapping PASS
kernel self-test: sv32 user code and data mapping PASS
kernel self-test: ram read and write PASS
kernel self-test: context switch preserves state PASS
kernel self-test: machine timer interrupt PASS
kernel self-test: no unexpected traps PASS
z-os: boot banner OK
z-os: kernel self-test complete
```

Z-OS 内核通过 MMIO UART (`0x10000000`) 输出，通过 CLINT (`0x02000000`) 配置
定时器中断，通过 `ecall` 的 a7=93 退出模拟器。SV32 页表在 M-mode 下建立，
U-mode 下完成用户态代码与数据的虚拟地址访问。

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
PASS uart: UART OK
PASS timer: TIMER PASS
PASS sv32: SV32 PASS
PASS char: RV
PASS guard: step limit enforced
all tests passed
```

新增功能统计:

```text
uart: instructions=47 mode=M traps=0 exit=0
timer: instructions=100 mode=M traps=1 exit=0
sv32: instructions=90 mode=M traps=2 exit=0
```
