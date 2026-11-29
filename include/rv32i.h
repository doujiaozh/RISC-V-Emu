#ifndef RV32I_H
#define RV32I_H

#include <stddef.h>
#include <stdint.h>

#define RV32I_XLEN 32u
#define RV32I_REG_COUNT 32u
#define RV32I_MEM_SIZE ((size_t)4u * 1024u * 1024u)
#define RV32I_PROGRAM_BASE 0u
#define RV32I_STACK_TOP ((uint32_t)(RV32I_MEM_SIZE - 16u))
#define RV32I_MAX_STEPS_DEFAULT UINT64_C(100000000)
#define RV32I_ERROR_SIZE 192u

#define RV32_HIGH_BASE UINT32_C(0x80000000)
#define RV32_HIGH_SIZE ((size_t)128u * 1024u * 1024u)
#define RV32_HIGH_STACK_TOP ((uint32_t)(RV32_HIGH_BASE + RV32_HIGH_SIZE - 16u))
#define RV32_DISK_BASE UINT32_C(0x90000000)
#define RV32_DISK_SIZE ((size_t)4u * 1024u * 1024u)
#define RV32_TRACE_RING 64u
#define RV32_WATCH_RING 32u

#define RV32_CSR_SSTATUS 0x100u
#define RV32_CSR_SIE 0x104u
#define RV32_CSR_STVEC 0x105u
#define RV32_CSR_SSCRATCH 0x140u
#define RV32_CSR_SEPC 0x141u
#define RV32_CSR_SCAUSE 0x142u
#define RV32_CSR_STVAL 0x143u
#define RV32_CSR_SIP 0x144u
#define RV32_CSR_STIMECMP 0x14du
#define RV32_CSR_SATP 0x180u
#define RV32_CSR_MSTATUS 0x300u
#define RV32_CSR_MISA 0x301u
#define RV32_CSR_MEDELEG 0x302u
#define RV32_CSR_MIDELEG 0x303u
#define RV32_CSR_MIE 0x304u
#define RV32_CSR_MTVEC 0x305u
#define RV32_CSR_MCOUNTEREN 0x306u
#define RV32_CSR_MSCRATCH 0x340u
#define RV32_CSR_MEPC 0x341u
#define RV32_CSR_MCAUSE 0x342u
#define RV32_CSR_MTVAL 0x343u
#define RV32_CSR_MIP 0x344u
#define RV32_CSR_PMPCFG0 0x3a0u
#define RV32_CSR_PMPADDR0 0x3b0u
#define RV32_CSR_TIME 0xc01u
#define RV32_CSR_MHARTID 0xf14u

#define RV32_MSTATUS_UIE 0x00000001u
#define RV32_MSTATUS_SIE 0x00000002u
#define RV32_MSTATUS_MIE 0x00000008u
#define RV32_MSTATUS_UPIE 0x00000010u
#define RV32_MSTATUS_SPIE 0x00000020u
#define RV32_MSTATUS_MPIE 0x00000080u
#define RV32_MSTATUS_SPP 0x00000100u
#define RV32_MSTATUS_MPP 0x00001800u
#define RV32_MSTATUS_MPP_SHIFT 11u
#define RV32_MSTATUS_MPP_M 0x00001800u
#define RV32_MSTATUS_MPP_S 0x00000800u
#define RV32_MSTATUS_MPP_U 0x00000000u
#define RV32_MSTATUS_SUM 0x00040000u
#define RV32_MSTATUS_WRITABLE (RV32_MSTATUS_UIE | RV32_MSTATUS_SIE | \
                               RV32_MSTATUS_MIE | RV32_MSTATUS_UPIE | \
                               RV32_MSTATUS_SPIE | RV32_MSTATUS_MPIE | \
                               RV32_MSTATUS_SPP | RV32_MSTATUS_MPP | \
                               RV32_MSTATUS_SUM)
#define RV32_SSTATUS_MASK (RV32_MSTATUS_UIE | RV32_MSTATUS_SIE | \
                           RV32_MSTATUS_UPIE | RV32_MSTATUS_SPIE | \
                           RV32_MSTATUS_SPP | RV32_MSTATUS_SUM)

#define RV32_CAUSE_INST_MISALIGNED 0u
#define RV32_CAUSE_INST_ACCESS 1u
#define RV32_CAUSE_ILLEGAL_INSTRUCTION 2u
#define RV32_CAUSE_BREAKPOINT 3u
#define RV32_CAUSE_LOAD_MISALIGNED 4u
#define RV32_CAUSE_LOAD_ACCESS 5u
#define RV32_CAUSE_STORE_MISALIGNED 6u
#define RV32_CAUSE_STORE_ACCESS 7u
#define RV32_CAUSE_ECALL_U 8u
#define RV32_CAUSE_ECALL_S 9u
#define RV32_CAUSE_ECALL_M 11u
#define RV32_CAUSE_INST_PAGE_FAULT 12u
#define RV32_CAUSE_LOAD_PAGE_FAULT 13u
#define RV32_CAUSE_STORE_PAGE_FAULT 15u

#define RV32_MIE_STIE 0x00000020u
#define RV32_MIE_MTIE 0x00000080u
#define RV32_MIE_SEIE 0x00000200u
#define RV32_MIP_STIP 0x00000020u
#define RV32_MIP_MTIP 0x00000080u
#define RV32_MIP_SEIP 0x00000200u
#define RV32_IRQ_S_TIMER 5u
#define RV32_IRQ_M_TIMER 7u
#define RV32_IRQ_S_EXT 9u
#define RV32_MCAUSE_INTERRUPT 0x80000000u
#define RV32_SATP_MODE 0x80000000u

#define RV32_UART_BASE UINT64_C(0x10000000)
#define RV32_UART_SIZE UINT64_C(0x100)
#define RV32_CLINT_BASE UINT64_C(0x02000000)
#define RV32_CLINT_MTIMECMP UINT64_C(0x02004000)
#define RV32_CLINT_MTIME UINT64_C(0x0200BFF8)
#define RV32_PLIC_BASE UINT64_C(0x0c000000)
#define RV32_PLIC_SIZE UINT64_C(0x400000)
#define RV32_VIRTIO_BASE UINT64_C(0x10001000)
#define RV32_VIRTIO_SIZE UINT64_C(0x1000)
#define RV32_UART_IRQ 10u
#define RV32_VIRTIO_IRQ 1u
#define RV32_BOOTROM_BASE UINT64_C(0x00001000)
#define RV32_BOOTROM_SIZE UINT64_C(0x1000)

typedef enum {
    RV32_STATUS_OK = 0,
    RV32_STATUS_HALT = 1,
    RV32_STATUS_FAULT = 2
} Rv32Status;

typedef enum {
    RV32_MODE_U = 0,
    RV32_MODE_S = 1,
    RV32_MODE_M = 3
} Rv32Mode;

typedef struct {
    uint8_t *data;
    size_t size;
    uint8_t *high;
    size_t high_size;
    uint32_t high_base;
    uint8_t *disk;
    size_t disk_size;
    uint32_t disk_base;
} Rv32Memory;

typedef struct {
    uint32_t x[RV32I_REG_COUNT];
    uint32_t pc;
    uint64_t instructions;
    uint64_t traps;
    int halted;
    int exit_code;
    int trace;
    uint32_t trace_pc[RV32_TRACE_RING];
    uint8_t trace_mode[RV32_TRACE_RING];
    size_t trace_depth;
    uint32_t watch_address;
    uint32_t watch_end;
    int watch_pc;
    uint32_t watch_pcs[RV32_WATCH_RING];
    uint32_t watch_values[RV32_WATCH_RING];
    size_t watch_hits;
    uint32_t probe_address;
    uint64_t probe_step;
    uint32_t probe_value;
    int probe_valid;
    Rv32Mode mode;
    uint32_t mstatus;
    uint32_t mtvec;
    uint32_t mepc;
    uint32_t mcause;
    uint32_t mtval;
    uint32_t medeleg;
    uint32_t mideleg;
    uint32_t mscratch;
    uint32_t mcounteren;
    uint32_t pmpcfg0;
    uint32_t pmpaddr0;
    uint32_t satp;
    uint32_t sie;
    uint32_t sip;
    uint32_t stvec;
    uint32_t sscratch;
    uint32_t sepc;
    uint32_t scause;
    uint32_t stval;
    uint32_t stimecmp;
    uint32_t mie;
    uint32_t mip;
    uint64_t mtime;
    uint64_t mtimecmp;
    uint8_t uart_lcr;
    uint8_t uart_ier;
    int uart_tx_pending;
    const uint8_t *uart_input;
    size_t uart_input_length;
    size_t uart_input_offset;
    uint32_t plic_pending;
    uint32_t plic_enable;
    uint32_t plic_threshold;
    uint32_t plic_priority[32];
    uint32_t virtio_status;
    uint32_t virtio_isr;
    uint32_t virtio_queue_sel;
    uint32_t virtio_queue_num;
    uint32_t virtio_queue_ready;
    uint32_t virtio_desc;
    uint32_t virtio_avail;
    uint32_t virtio_used;
    uint32_t virtio_last_avail;
    int reservation_valid;
    uint64_t reservation_address;
    uint32_t disklabel_seen;
    Rv32Memory memory;
    void *jit_state;
    int jit_active;
    uint64_t jit_blocks;
    uint64_t jit_executions;
    uint64_t jit_invalidations;
    char error[RV32I_ERROR_SIZE];
} Rv32Cpu;

int rv32_memory_init(Rv32Memory *memory, size_t size);
void rv32_memory_destroy(Rv32Memory *memory);
int rv32_memory_map_high(Rv32Memory *memory, uint32_t base, size_t size);
int rv32_memory_map_disk(Rv32Memory *memory, uint32_t base, size_t size);
int rv32_memory_load(Rv32Memory *memory, uint32_t address, const uint8_t *source, size_t length);
int rv32_memory_read8(const Rv32Memory *memory, uint32_t address, uint8_t *value);
int rv32_memory_read16(const Rv32Memory *memory, uint32_t address, uint16_t *value);
int rv32_memory_read32(const Rv32Memory *memory, uint32_t address, uint32_t *value);
int rv32_memory_write8(Rv32Memory *memory, uint32_t address, uint8_t value);
int rv32_memory_write16(Rv32Memory *memory, uint32_t address, uint16_t value);
int rv32_memory_write32(Rv32Memory *memory, uint32_t address, uint32_t value);

int rv32_cpu_init(Rv32Cpu *cpu, size_t memory_size);
void rv32_cpu_destroy(Rv32Cpu *cpu);
void rv32_cpu_reset(Rv32Cpu *cpu);
int rv32_cpu_map_devices(Rv32Cpu *cpu);
int rv32_cpu_load_disk(Rv32Cpu *cpu, const uint8_t *image, size_t length);
void rv32_cpu_set_pc(Rv32Cpu *cpu, uint32_t pc);
void rv32_cpu_tick_devices(Rv32Cpu *cpu);
void rv32_cpu_invalidate_reservation(Rv32Cpu *cpu, uint64_t address, uint32_t size);
int rv32_cpu_pending_interrupt(const Rv32Cpu *cpu);
int rv32_cpu_raise_interrupt(Rv32Cpu *cpu, uint32_t cause);
void rv32_cpu_feed_uart(Rv32Cpu *cpu, uint8_t byte);
int rv32_cpu_load(Rv32Cpu *cpu, uint32_t address, const uint8_t *image, size_t length);
Rv32Status rv32_cpu_step(Rv32Cpu *cpu);
Rv32Status rv32_cpu_interpret(Rv32Cpu *cpu);
Rv32Status rv32_cpu_run(Rv32Cpu *cpu, uint64_t max_steps);
int rv32_cpu_enable_jit(Rv32Cpu *cpu);
void rv32_cpu_disable_jit(Rv32Cpu *cpu);
void rv32_cpu_invalidate_jit(Rv32Cpu *cpu);
int rv32_cpu_address_is_code(Rv32Cpu *cpu, uint32_t address);
int rv32_cpu_translate(Rv32Cpu *cpu, uint32_t vaddr, int is_store, uint64_t *paddr);
int rv32_cpu_fetch_fault(const Rv32Cpu *cpu);
int rv32_cpu_mmio_read(Rv32Cpu *cpu, uint32_t address, uint32_t size, uint32_t *value);
int rv32_cpu_mmio_write(Rv32Cpu *cpu, uint32_t address, uint32_t size, uint32_t value);
Rv32Status rv32_cpu_run_jit(Rv32Cpu *cpu, uint64_t max_steps);

#endif
