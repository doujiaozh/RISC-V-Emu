#include "jit_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t i_type(uint32_t opcode, uint32_t rd, uint32_t funct3, uint32_t rs1,
                       uint32_t immediate)
{
    return ((immediate & 0xfffu) << 20) | (rs1 << 15) | (funct3 << 12) |
           (rd << 7) | opcode;
}

static uint32_t b_type(uint32_t funct3, uint32_t rs1, uint32_t rs2, uint32_t offset)
{
    uint32_t imm = offset & 0x1fffu;
    uint32_t bit12 = (imm >> 12) & 1u;
    uint32_t bit11 = (imm >> 11) & 1u;
    uint32_t bits10_5 = (imm >> 5) & 0x3fu;
    uint32_t bits4_1 = (imm >> 1) & 0xfu;

    return (bit12 << 31) | (bits10_5 << 25) | (rs2 << 20) | (rs1 << 15) |
           (funct3 << 12) | (bits4_1 << 8) | (bit11 << 7) | 0x63u;
}

static void put_word(uint8_t *ram, uint32_t address, uint32_t value)
{
    memcpy(ram + address, &value, 4u);
}

static int run_loop(Rv32Cpu *cpu, uint32_t limit_pc, uint64_t budget)
{
    uint64_t steps = 0u;

    while (cpu->halted == 0 && cpu->pc != limit_pc) {
        if (steps >= budget) {
            return -1;
        }
        if (rv32_cpu_step(cpu) == RV32_STATUS_FAULT) {
            return -1;
        }
        steps += 1u;
    }
    return 0;
}

static int test_countdown_loop(void)
{
    Rv32Cpu cpu;
    uint8_t *ram;
    int ok = 1;

    if (rv32_cpu_init(&cpu, 4u * 1024u * 1024u) != 0) {
        return 0;
    }
    if (rv32_cpu_map_devices(&cpu) != 0) {
        rv32_cpu_destroy(&cpu);
        return 0;
    }
    ram = cpu.memory.data;

    put_word(ram, 0x00u, i_type(0x13u, 1u, 0u, 0u, 8u));
    put_word(ram, 0x04u, i_type(0x13u, 2u, 0u, 0u, 0u));
    put_word(ram, 0x08u, i_type(0x13u, 2u, 0u, 2u, 1u));
    put_word(ram, 0x0cu, i_type(0x13u, 1u, 0u, 1u, -1));
    put_word(ram, 0x10u, b_type(1u, 1u, 0u, 0x1ff8u));
    put_word(ram, 0x14u, i_type(0x13u, 0u, 0u, 0u, 0u));

    if (getenv("JIT_LOOP_INTERP") == NULL) {
        if (rv32_cpu_enable_jit(&cpu) != 0) {
            rv32_cpu_destroy(&cpu);
            return 0;
        }
    }
    cpu.pc = 0x0u;
    cpu.x[17] = 93u;
    cpu.x[10] = 0u;

    if (run_loop(&cpu, 0x14u, 512u) != 0) {
        (void)printf("countdown loop did not finish pc=%08x\n", cpu.pc);
        ok = 0;
    }
    if (ok && cpu.x[2] != 8u) {
        (void)printf("countdown counter wrong: %u\n", cpu.x[2]);
        ok = 0;
    }
    if (ok && cpu.x[1] != 0u) {
        (void)printf("countdown tail wrong: %u\n", cpu.x[1]);
        ok = 0;
    }
    if (ok && cpu.instructions < 24u) {
        (void)printf("countdown instruction count wrong: %llu\n",
                     (unsigned long long)cpu.instructions);
        ok = 0;
    }

    rv32_cpu_disable_jit(&cpu);
    rv32_cpu_destroy(&cpu);
    return ok;
}

static int test_mmio_loop(void)
{
    Rv32Cpu cpu;
    uint8_t *ram;
    int ok = 1;

    if (rv32_cpu_init(&cpu, 4u * 1024u * 1024u) != 0) {
        return 0;
    }
    if (rv32_cpu_map_devices(&cpu) != 0) {
        rv32_cpu_destroy(&cpu);
        return 0;
    }
    ram = cpu.memory.data;

    put_word(ram, 0x00u, 0x100002b7u);
    put_word(ram, 0x04u, i_type(0x13u, 1u, 0u, 0u, 5u));
    put_word(ram, 0x08u, i_type(0x13u, 1u, 0u, 1u, -1));
    put_word(ram, 0x0cu, i_type(0x23u, 0u, 0u, 2u, 0u) | (1u << 20));
    put_word(ram, 0x10u, b_type(1u, 1u, 0u, 0x1ff8u));
    put_word(ram, 0x14u, i_type(0x13u, 0u, 0u, 0u, 0u));

    if (rv32_cpu_enable_jit(&cpu) != 0) {
        rv32_cpu_destroy(&cpu);
        return 0;
    }
    cpu.pc = 0x0u;
    cpu.x[17] = 93u;
    cpu.x[10] = 0u;

    if (run_loop(&cpu, 0x14u, 64u) != 0) {
        (void)printf("mmio loop did not finish\n");
        ok = 0;
    }
    if (ok && cpu.x[1] != 0u) {
        (void)printf("mmio loop counter wrong: %u\n", cpu.x[1]);
        ok = 0;
    }

    rv32_cpu_disable_jit(&cpu);
    rv32_cpu_destroy(&cpu);
    return ok;
}

int main(void)
{
    int ok = 1;

    if (!test_countdown_loop()) {
        ok = 0;
    }
    if (!test_mmio_loop()) {
        ok = 0;
    }
    if (ok != 0) {
        (void)printf("JIT LOOP PASS\n");
        return 0;
    }
    (void)printf("JIT LOOP FAIL\n");
    return 1;
}
