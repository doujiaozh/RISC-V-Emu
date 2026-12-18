# RISC-V RV32IMA_Zicsr Emulator with SV32, MMIO and xv6

一个用 C11 实现的 32 位 RISC-V 指令集模拟器。项目从指令编码层面完成取指、译码、执行、虚拟内存转换、MMIO 设备访问与异常及中断陷入，支持 RV32I、M 扩展、A 扩展基础原子指令、Zicsr、SV32 分页、S-mode 特权级、PLIC、UART、CLINT 定时器与 virtio 块设备，并已成功引导 MIT xv6-riscv 的 RV32 移植版进入 shell。

## 特性

- 完整的 32 个通用寄存器与 32 位程序计数器
- M 扩展：硬件乘除法与有符号、无符号高位乘法
- A 扩展：LR.W、SC.W、AMOSWAP.W 与保留集失效逻辑
- Zicsr：六种 CSR 读写指令
- M-mode、S-mode 与 U-mode 三级特权
- SV32 两级页表、4 KiB 页与 4 MiB 大页
- 取指、加载、存储全部经过虚拟地址转换
- 页表 A/D 位硬件更新、缺页异常与 SUM 位
- 异常与中断委托：medeleg、mideleg
- MMIO UART：发送、接收、线路状态与中断
- PLIC：优先级、使能、阈值、claim 与 complete
- CLINT：mtime、mtimecmp 与机器定时器中断
- Sstc：stimecmp 与主管模式定时器中断
- virtio-mmio 块设备：描述符链、avail/used 环与中断
- 机器与主管 CSR 组
- 直接与向量两种中断向量模式
- 128 MiB 高地址内存区与磁盘镜像区
- 纯二进制加载器，支持 ELF 镜像自动定位到 0x80000000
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
| A 扩展 | LR.W, SC.W, AMOSWAP.W |
| CSR | CSRRW, CSRRS, CSRRC, CSRRWI, CSRRSI, CSRRCI |
| 特权 | ECALL, EBREAK, MRET, SRET, WFI, SFENCE.VMA |
| 内存序 | FENCE, FENCE.I |

## 内存布局

| 区域 | 地址 | 说明 |
| --- | --- | --- |
| RAM | `0x00000000` - `0x003FFFFF` | 4 MiB 低地址物理内存 |
| CLINT | `0x02000000` | mtimecmp 与 mtime |
| PLIC | `0x0C000000` | 优先级、使能、阈值、claim 与 complete |
| UART | `0x10000000` | THR、IER、ISR、LCR、LSR、RBR |
| virtio-mmio | `0x10001000` | 块设备寄存器 |
| 高地址 RAM | `0x80000000` - `0x87FFFFFF` | 128 MiB，xv6 内核与用户页 |
| 磁盘镜像 | `0x90000000` - `0x903FFFFF` | 4 MiB 块设备后端 |
| 初始栈顶 | `0x003FFFF0` | 低地址程序启动栈 |
| 高地址栈顶 | `0x87FFFFF0` | 0x80000000 引导时的栈 |

## CSR

| 地址 | 名称 | 说明 |
| --- | --- | --- |
| `0x100` | sstatus | mstatus 的 S 位视图 |
| `0x104` | sie | 主管中断使能 |
| `0x105` | stvec | 主管陷阱向量 |
| `0x140` | sscratch | 主管暂存 |
| `0x141` | sepc | 主管异常指令地址 |
| `0x142` | scause | 主管异常原因 |
| `0x143` | stval | 主管异常附加值 |
| `0x144` | sip | 主管挂起中断 |
| `0x14D` | stimecmp | Sstc 定时器比较值 |
| `0x180` | satp | SV32 MODE、ASID、根页表 PPN |
| `0x300` | mstatus | MIE、SIE、MPIE、SPIE、MPP、SPP、SUM |
| `0x301` | misa | 机器 ISA 描述 |
| `0x302` | medeleg | 机器异常委托 |
| `0x303` | mideleg | 机器中断委托 |
| `0x304` | mie | 机器中断使能 |
| `0x305` | mtvec | 机器陷阱向量与模式 |
| `0x306` | mcounteren | 计数器可访问控制 |
| `0x340` | mscratch | 机器暂存 |
| `0x341` | mepc | 机器异常指令地址 |
| `0x342` | mcause | 机器异常原因 |
| `0x343` | mtval | 机器异常附加值 |
| `0x344` | mip | 机器挂起中断 |
| `0x3A0` | pmpcfg0 | 物理内存保护配置 |
| `0x3B0` | pmpaddr0 | 物理内存保护地址 |
| `0xC01` | time | mtime 低 32 位 |
| `0xF14` | mhartid | 硬件线程号，固定为 0 |

低特权级访问高特权级 CSR 会触发非法指令异常。CSR 指令支持寄存器与 5 位立即数两种形式。

## 特权与异常

复位后进入 M-mode。M-mode 通过设置 `mstatus.MPP`、`mepc` 并执行 MRET 可切换到 S-mode 或 U-mode。S-mode 通过设置 `mstatus.SPP`、`sepc` 并执行 SRET 可切换到 U-mode。

异常与中断按 `medeleg`、`mideleg` 委托到 S-mode；未委托或来自 M-mode 的陷入进入 M-mode。

陷入发生时：

1. 目标特权级的 `epc` 写入触发异常的指令地址或中断前的指令地址。
2. `cause` 写入原因；中断原因最高位置 1。
3. `status` 记录陷入前特权级，保存并关闭对应的全局中断使能位。
4. `pc` 跳转到对应 `tvec` 基址；向量模式中断使用基址加四倍中断号。

异常原因：

| cause | 含义 |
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
| 9 | S-mode ECALL |
| 12 | 指令缺页 |
| 13 | 加载缺页 |
| 15 | 存储缺页 |

中断原因：

| cause | 含义 |
| --- | --- |
| `0x80000005` | 主管定时器中断 |
| `0x80000007` | 机器定时器中断 |
| `0x80000009` | 主管外部中断，经 PLIC |

M-mode 下的 ECALL 保留为主机环境调用，以兼容裸机测试程序；S-mode 与 U-mode 下的 ECALL 按架构规范触发对应陷入。xv6 的内核陷阱处理程序运行于 S-mode。

## SV32 虚拟内存

- `satp.MODE = 0` 为 Bare 模式，虚拟地址等于物理地址。
- `satp.MODE = 1` 为 SV32，使用两级页表。
- 根页表物理地址由 `satp.PPN` 左移 12 位得到。
- 支持 4 KiB 页与 4 MiB 大页。
- 检查 V、R、W、X、U 权限位。
- U-mode 只能访问 U 位为 1 的页；S-mode 访问 U 页需要 `mstatus.SUM`。
- 首次访问自动置位 A 位，存储操作自动置位 D 位。
- 页表项非法、权限不足或权限位组合错误触发缺页异常，`stval` 或 `mtval` 记录出错虚拟地址。
- 页表位于物理 RAM，页表遍历不经过 MMU。
- S-mode 与 U-mode 地址均经过翻译；M-mode 地址不翻译。
- 当前模型没有 TLB，每次访问均遍历页表，SFENCE.VMA 作为无操作。

## UART

UART 映射在 `0x10000000`：

| 偏移 | 名称 | 行为 |
| --- | --- | --- |
| 0 | THR / RBR | 写入字节输出到终端；读取返回输入队列的下一字节 |
| 1 | IER | 中断使能，bit1 控制发送空中断 |
| 2 | ISR / FCR | 读取返回中断状态，写入被忽略 |
| 3 | LCR | 线路控制，仅保存 |
| 5 | LSR | bit0 表示有输入，bit5 与 bit6 表示发送空闲 |

- 程序使用 `SB` 向 `0x10000000` 写入字符，模拟器立即刷新终端输出。
- 输入来自 `--input` 指定的脚本文件或 `--interactive` 的键盘轮询。
- 发送中断经 PLIC 上报 IRQ 10，供 xv6 的发送完成同步使用。

## PLIC

PLIC 映射在 `0x0C000000`：

| 区域 | 地址 | 说明 |
| --- | --- | --- |
| 优先级 | `0x0C000000` + irq*4 | 每个中断源的优先级 |
| 挂起 | `0x0C001000` | 挂起位图 |
| S-mode 使能 | `0x0C002000` | 主管中断使能位图 |
| S-mode 阈值 | `0x0C200000` | 优先级阈值 |
| S-mode claim | `0x0C200004` | 读取并清除最高优先级挂起中断 |

UART 使用 IRQ 10，virtio 块设备使用 IRQ 1。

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
- mtime 大于等于 stimecmp 时置位 mip.STIP，用于 Sstc 主管定时器中断。
- 中断是否进入由 mie、mip、mideleg 与当前特权级决定。
- WFI 会推进 mtime，避免无中断时永久挂起。

## virtio-mmio 块设备

块设备映射在 `0x10001000`，磁盘后端位于 `0x90000000`：

- 提供 magic、version、device id、vendor id，符合 virtio-mmio 规范。
- 支持特性协商与 queue 0 配置。
- 描述符为 16 字节布局：64 位 addr、32 位 len、16 位 flags、16 位 next。
- 支持三描述符链：请求头、数据块、状态字节。
- 处理 avail 环、填写 used 环，并置位 ISR 与 PLIC 中断。
- 支持 VIRTIO_BLK_T_IN 读盘与 VIRTIO_BLK_T_OUT 写盘。
- 磁盘内容在退出时不会写回宿主机文件，文件系统变更仅存在于本次运行。

## xv6 引导

内核镜像与文件系统位于 `xv6` 目录，均已纳入版本控制：

| 文件 | 说明 |
| --- | --- |
| `xv6/kernel.bin` | 由 xv6-riscv32 源码编译并按 RV32IMA_Zicsr 生成的平坦二进制 |
| `xv6/fs.img` | xv6 文件系统镜像，含 sh、ls、echo、cat 等用户程序 |
| `xv6/run.ps1` | 一键启动脚本 |
| `xv6/verify_xv6.py` | 自动验证启动、shell 提示符、ls 与 echo |
| `xv6/patches/xv6-rv32-boot.patch` | 使 xv6 以 RV32IMA 在 Windows 构建所需的改动 |
| `xv6/patches/mkfs_compat.c` | mkfs 在 Windows 下的二进制文件兼容层 |

启动方式：

```powershell
.\xv6\run.ps1
```

执行 shell 命令：

```powershell
.\xv6\run.ps1 tests\shell-input.txt
```

自动验证：

```powershell
python xv6\verify_xv6.py
```

xv6 启动输出：

```text
xv6 kernel is booting

init: starting sh
$
```

执行 ls 输出：

```text
$ .              1 1 1024
..             1 1 1024
README.md      2 2 1639
cat            2 3 40644
echo           2 4 35596
forktest       2 5 15176
grep           2 6 43436
init           2 7 40088
kill           2 8 35472
ln             2 9 35420
ls             2 10 42496
mkdir          2 11 35528
rm             2 12 35516
sh             2 13 55572
stressfs       2 14 40612
grind          2 15 50656
usertests      2 16 175176
wc             2 17 41352
zombie         2 18 35028
logstress      2 19 41396
forphan        2 20 40440
dorphan        2 21 39932
console        3 22 0
```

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

内置测试程序:

```powershell
.\build\rv32emu.exe tests\bin\sv32.bin
```

引导 xv6:

```powershell
.\xv6\run.ps1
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

命令行选项:

| 选项 | 说明 |
| --- | --- |
| `--trace` | 记录最近执行的 64 条指令地址与特权级 |
| `--trace-log FILE` | 把执行的指令地址逐条写入文件（`%08x` 一行） |
| `--trace-skip N` | 从第 N 条指令开始记录 |
| `--trace-count N` | 最多记录 N 条，0 表示不限 |
| `--trace-regs` | trace 每行追加 32 个通用寄存器（便于做执行流动画） |
| `--stats` | 输出指令数、PC、特权级、陷阱次数与退出码 |
| `--boot ADDR` | 指定加载地址与初始 PC |
| `--disk FILE` | 加载磁盘镜像到 0x90000000 |
| `--input FILE` | 从文件预置 UART 输入字节流 |
| `--interactive` | 轮询键盘输入并送入 UART |
| `--max-steps N` | 限制最大指令数 |
| `--watch ADDR` | 记录 PC 命中 ADDR 的次数与 a0 |
| `--probe ADDR STEP` | 在第 STEP 条指令后读取物理地址内容 |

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
- `pid_control.bin`: LithoSim 伺服固件（`..\LithoSim\embedded`）交叉编译出的裸机
  汇编用例，跑 10000 个 4 µs 伺服周期；解释器与 JIT 的输出都必须与
  `tests/expected/pid_control_stdout.txt`（宿主机构建的 C 版本输出）**逐字节**一致，
  其中 `PID_SUMMARY` 给最大误差、RMS 误差与整段轨迹的 FNV-1a 校验和。该用例
  由 `..\LithoSim\embedded\build.ps1` 自动安装
- 最大指令数保护

xv6 引导验证:

```powershell
python xv6\verify_xv6.py
```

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
├── xv6/kernel.bin
├── xv6/fs.img
├── xv6/run.ps1
├── xv6/verify_xv6.py
├── xv6/patches/xv6-rv32-boot.patch
├── xv6/patches/mkfs_compat.c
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
PASS uart: UART OK
PASS timer: TIMER PASS
PASS sv32: SV32 PASS
PASS char: RV
PASS guard: step limit enforced
all tests passed
```

xv6 验证结果:

```text
PASS boot: banner
PASS boot: shell prompt
PASS ls: filesystem listing
PASS echo: shell command
all xv6 checks passed
```

## Z Universe

- [Z-OS](https://github.com/doujiaozh/Z-OS) — from-scratch x86_64 64-bit OS
- [Z-Lang](https://github.com/doujiaozh/Z-Lang) — self-hosting compiler
- [GhostGPU](https://github.com/doujiaozh/GhostGPU) — pure Verilog RTL GPU
- [RISC-V-Emu](https://github.com/doujiaozh/RISC-V-Emu) — RV32 interpreter + JIT emulator
- [gpu-portability-kit](https://github.com/doujiaozh/gpu-portability-kit) — GPU portability scanner with SARIF
- [win-disk-reclaim](https://github.com/doujiaozh/win-disk-reclaim) — whitelist disk scanner

