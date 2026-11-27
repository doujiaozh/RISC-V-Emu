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

#define RV32_CSR_MSTATUS 0x300u
#define RV32_CSR_MTVEC 0x305u
#define RV32_CSR_MEPC 0x341u
#define RV32_CSR_MCAUSE 0x342u

#define RV32_MSTATUS_MIE 0x00000008u
#define RV32_MSTATUS_MPIE 0x00000080u
#define RV32_MSTATUS_MPP 0x00001800u
#define RV32_MSTATUS_MPP_SHIFT 11u
#define RV32_MSTATUS_WRITABLE (RV32_MSTATUS_MIE | RV32_MSTATUS_MPIE | RV32_MSTATUS_MPP)

#define RV32_CAUSE_INST_MISALIGNED 0u
#define RV32_CAUSE_INST_ACCESS 1u
#define RV32_CAUSE_ILLEGAL_INSTRUCTION 2u
#define RV32_CAUSE_BREAKPOINT 3u
#define RV32_CAUSE_LOAD_MISALIGNED 4u
#define RV32_CAUSE_LOAD_ACCESS 5u
#define RV32_CAUSE_STORE_MISALIGNED 6u
#define RV32_CAUSE_STORE_ACCESS 7u
#define RV32_CAUSE_ECALL_U 8u
#define RV32_CAUSE_ECALL_M 11u

typedef enum {
    RV32_STATUS_OK = 0,
    RV32_STATUS_HALT = 1,
    RV32_STATUS_FAULT = 2
} Rv32Status;

typedef enum {
    RV32_MODE_U = 0,
    RV32_MODE_M = 3
} Rv32Mode;

typedef struct {
    uint8_t *data;
    size_t size;
} Rv32Memory;

typedef struct {
    uint32_t x[RV32I_REG_COUNT];
    uint32_t pc;
    uint64_t instructions;
    uint64_t traps;
    int halted;
    int exit_code;
    int trace;
    Rv32Mode mode;
    uint32_t mstatus;
    uint32_t mtvec;
    uint32_t mepc;
    uint32_t mcause;
    int reservation_valid;
    uint32_t reservation_address;
    Rv32Memory memory;
    char error[RV32I_ERROR_SIZE];
} Rv32Cpu;

int rv32_memory_init(Rv32Memory *memory, size_t size);
void rv32_memory_destroy(Rv32Memory *memory);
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
int rv32_cpu_load(Rv32Cpu *cpu, uint32_t address, const uint8_t *image, size_t length);
Rv32Status rv32_cpu_step(Rv32Cpu *cpu);
Rv32Status rv32_cpu_run(Rv32Cpu *cpu, uint64_t max_steps);

#endif
