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

typedef enum {
    RV32_STATUS_OK = 0,
    RV32_STATUS_HALT = 1,
    RV32_STATUS_FAULT = 2
} Rv32Status;

typedef struct {
    uint8_t *data;
    size_t size;
} Rv32Memory;

typedef struct {
    uint32_t x[RV32I_REG_COUNT];
    uint32_t pc;
    uint64_t instructions;
    int halted;
    int exit_code;
    int trace;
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
