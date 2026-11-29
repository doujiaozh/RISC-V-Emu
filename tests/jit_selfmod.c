#include "jit_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TARGET_PC 0x100u
#define GUARD_PC 0x110u

static uint32_t addi(uint32_t rd, uint32_t rs1, uint32_t imm)
{
    return ((imm & 0xfffu) << 20) | (rs1 << 15) | (rd << 7) | 0x13u;
}

static uint32_t lui(uint32_t rd, uint32_t imm20)
{
    return ((imm20 & 0xfffffu) << 12) | (rd << 7) | 0x37u;
}

static uint32_t sw(uint32_t rs1, uint32_t rs2, uint32_t imm)
{
    uint32_t value = imm & 0xfffu;

    return ((value >> 5) << 25) | (rs2 << 20) | (rs1 << 15) | (2u << 12) |
           ((value & 0x1fu) << 7) | 0x23u;
}

static uint32_t jal(uint32_t rd, uint32_t offset)
{
    uint32_t imm = offset & 0x1fffffu;
    uint32_t bit20 = (imm >> 20) & 1u;
    uint32_t bits10_1 = (imm >> 1) & 0x3ffu;
    uint32_t bit11 = (imm >> 11) & 1u;
    uint32_t bits19_12 = (imm >> 12) & 0xffu;

    return (bit20 << 31) | (bits19_12 << 12) | (bit11 << 20) |
           (bits10_1 << 21) | (rd << 7) | 0x6fu;
}

static void put_word(uint8_t *ram, uint32_t address, uint32_t value)
{
    memcpy(ram + address, &value, 4u);
}

static uint32_t get_word(const uint8_t *ram, uint32_t address)
{
    uint32_t value = 0u;

    memcpy(&value, ram + address, 4u);
    return value;
}

static void build_program(uint8_t *ram, uint32_t patch_a, uint32_t patch_b)
{
    put_word(ram, 0x00u, addi(1u, 0u, TARGET_PC));
    put_word(ram, 0x04u, lui(2u, patch_b >> 12));
    put_word(ram, 0x08u, addi(2u, 2u, patch_b & 0xfffu));
    put_word(ram, 0x0cu, sw(1u, 2u, 0u));
    put_word(ram, 0x10u, jal(0u, TARGET_PC - 0x10u));

    put_word(ram, TARGET_PC, patch_a);
    put_word(ram, TARGET_PC + 4u, addi(6u, 0u, 0x33u));
    put_word(ram, TARGET_PC + 8u, jal(0u, GUARD_PC - (TARGET_PC + 8u)));
    put_word(ram, GUARD_PC, 0x00000073u);
}

static int run_to_guard(Rv32Cpu *cpu, uint64_t budget)
{
    uint64_t steps = 0u;

    while (steps < budget) {
        Rv32Status status;

        if (cpu->halted != 0 || cpu->pc == GUARD_PC) {
            return 0;
        }
        status = rv32_cpu_step(cpu);
        steps += 1u;
        if (status == RV32_STATUS_FAULT) {
            (void)printf("fault at pc=%08x\n", cpu->pc);
            return -1;
        }
        if (status == RV32_STATUS_HALT) {
            return 0;
        }
    }
    (void)printf("step budget exhausted pc=%08x\n", cpu->pc);
    return -1;
}

int main(void)
{
    Rv32Cpu cpu;
    uint8_t *ram;
    uint32_t patch_a = addi(5u, 0u, 0x11u);
    uint32_t patch_b = addi(5u, 0u, 0x22u);
    int ok = 1;

    if (rv32_cpu_init(&cpu, 4u * 1024u * 1024u) != 0) {
        (void)printf("cpu init failed\n");
        return 1;
    }
    if (rv32_cpu_map_devices(&cpu) != 0) {
        (void)printf("device map failed\n");
        rv32_cpu_destroy(&cpu);
        return 1;
    }
    ram = cpu.memory.data;

    build_program(ram, patch_a, patch_b);
    cpu.pc = 0x0u;
    cpu.x[17] = 93u;
    cpu.x[10] = 0u;

    if (run_to_guard(&cpu, 64u) != 0) {
        (void)printf("interpreter run failed\n");
        ok = 0;
    }
    if (ok && cpu.x[5] != 0x22u) {
        (void)printf("interpreter x5=%08x\n", cpu.x[5]);
        ok = 0;
    }
    if (ok && cpu.x[6] != 0x33u) {
        (void)printf("interpreter x6=%08x\n", cpu.x[6]);
        ok = 0;
    }
    if (ok && get_word(ram, TARGET_PC) != patch_b) {
        (void)printf("interpreter patch=%08x\n", get_word(ram, TARGET_PC));
        ok = 0;
    }

    if (ok) {
        build_program(ram, patch_a, patch_b);
        if (rv32_cpu_enable_jit(&cpu) != 0) {
            (void)printf("jit enable failed\n");
            ok = 0;
        }
    }

    if (ok) {
        cpu.pc = 0x0u;
        cpu.x[5] = 0u;
        cpu.x[6] = 0u;
        cpu.x[17] = 93u;
        cpu.x[10] = 0u;
        cpu.instructions = 0u;
        cpu.halted = 0;

        if (run_to_guard(&cpu, 64u) != 0) {
            (void)printf("jit run failed\n");
            ok = 0;
        }
        if (ok && cpu.x[5] != 0x22u) {
            (void)printf("jit x5=%08x\n", cpu.x[5]);
            ok = 0;
        }
        if (ok && cpu.x[6] != 0x33u) {
            (void)printf("jit x6=%08x\n", cpu.x[6]);
            ok = 0;
        }
        if (ok && cpu.jit_invalidations == 0u) {
            (void)printf("jit invalidation missing target=%08x blocks=%llu\n",
                         TARGET_PC, (unsigned long long)cpu.jit_blocks);
            ok = 0;
        }
        if (ok && get_word(ram, TARGET_PC) != patch_b) {
            (void)printf("jit patch=%08x\n", get_word(ram, TARGET_PC));
            ok = 0;
        }
    }

    if (ok) {
        (void)printf("invalidations=%llu\n",
                     (unsigned long long)cpu.jit_invalidations);
    }
    rv32_cpu_disable_jit(&cpu);
    rv32_cpu_destroy(&cpu);

    if (ok) {
        (void)printf("SELF MODIFY PASS\n");
        return 0;
    }
    (void)printf("SELF MODIFY FAIL\n");
    return 1;
}
