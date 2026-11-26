#include "rv32i.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static uint32_t sign_extend(uint32_t value, unsigned int bits)
{
    uint32_t mask = UINT32_C(1) << (bits - 1u);
    return (value ^ mask) - mask;
}

static uint32_t shift_right_arithmetic(uint32_t value, uint32_t amount)
{
    if (amount == 0u) {
        return value;
    }
    if ((value & UINT32_C(0x80000000)) == 0u) {
        return value >> amount;
    }
    return (value >> amount) | (UINT32_MAX << (32u - amount));
}

static uint32_t get_register(const Rv32Cpu *cpu, uint32_t index)
{
    if (index == 0u) {
        return 0u;
    }
    return cpu->x[index];
}

static void set_register(Rv32Cpu *cpu, uint32_t index, uint32_t value)
{
    if (index != 0u) {
        cpu->x[index] = value;
    }
}

static Rv32Status set_fault(Rv32Cpu *cpu, const char *format, ...)
{
    va_list args;

    if (cpu == NULL) {
        return RV32_STATUS_FAULT;
    }

    va_start(args, format);
    (void)vsnprintf(cpu->error, sizeof(cpu->error), format, args);
    va_end(args);
    return RV32_STATUS_FAULT;
}

static Rv32Status do_ecall(Rv32Cpu *cpu)
{
    uint32_t number = get_register(cpu, 17u);

    switch (number) {
    case 1u: {
        uint32_t character = get_register(cpu, 10u) & UINT32_C(0xff);
        if (fputc((int)character, stdout) == EOF) {
            return set_fault(cpu, "failed to write character to stdout");
        }
        (void)fflush(stdout);
        set_register(cpu, 10u, 1u);
        return RV32_STATUS_OK;
    }
    case 64u: {
        uint32_t descriptor = get_register(cpu, 10u);
        uint32_t address = get_register(cpu, 11u);
        uint32_t length = get_register(cpu, 12u);
        uint32_t index;
        FILE *stream;

        if (descriptor == 1u) {
            stream = stdout;
        } else if (descriptor == 2u) {
            stream = stderr;
        } else {
            return set_fault(cpu, "unsupported write descriptor %" PRIu32, descriptor);
        }

        for (index = 0u; index < length; index += 1u) {
            uint8_t byte = 0u;
            if (rv32_memory_read8(&cpu->memory, address + index, &byte) != 0) {
                return set_fault(cpu, "write buffer fault at address 0x%08" PRIx32,
                                 address + index);
            }
            if (fputc((int)byte, stream) == EOF) {
                return set_fault(cpu, "failed to write to descriptor %" PRIu32, descriptor);
            }
        }
        (void)fflush(stream);
        set_register(cpu, 10u, length);
        return RV32_STATUS_OK;
    }
    case 93u:
        cpu->halted = 1;
        cpu->exit_code = (int)(get_register(cpu, 10u) & UINT32_C(0xff));
        return RV32_STATUS_HALT;
    default:
        return set_fault(cpu, "unsupported ecall number %" PRIu32, number);
    }
}

static Rv32Status execute_instruction(Rv32Cpu *cpu, uint32_t current_pc,
                                      uint32_t instruction)
{
    uint32_t opcode = instruction & UINT32_C(0x7f);
    uint32_t rd = (instruction >> 7) & UINT32_C(0x1f);
    uint32_t funct3 = (instruction >> 12) & UINT32_C(0x7);
    uint32_t rs1 = (instruction >> 15) & UINT32_C(0x1f);
    uint32_t rs2 = (instruction >> 20) & UINT32_C(0x1f);
    uint32_t funct7 = (instruction >> 25) & UINT32_C(0x7f);
    uint32_t imm_i = sign_extend(instruction >> 20, 12u);
    uint32_t imm_s = sign_extend(((instruction >> 25) << 5) |
                                 ((instruction >> 7) & UINT32_C(0x1f)), 12u);
    uint32_t imm_b = sign_extend(((instruction >> 31) << 12) |
                                 (((instruction >> 7) & UINT32_C(0x1)) << 11) |
                                 (((instruction >> 25) & UINT32_C(0x3f)) << 5) |
                                 (((instruction >> 8) & UINT32_C(0xf)) << 1), 13u);
    uint32_t imm_j = sign_extend(((instruction >> 31) << 20) |
                                 (((instruction >> 12) & UINT32_C(0xff)) << 12) |
                                 (((instruction >> 20) & UINT32_C(0x1)) << 11) |
                                 (((instruction >> 21) & UINT32_C(0x3ff)) << 1), 21u);
    uint32_t imm_u = instruction & UINT32_C(0xfffff000);

    switch (opcode) {
    case 0x37u:
        set_register(cpu, rd, imm_u);
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    case 0x17u:
        set_register(cpu, rd, current_pc + imm_u);
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    case 0x6fu: {
        uint32_t target = current_pc + imm_j;
        if ((target & UINT32_C(0x3)) != 0u) {
            return set_fault(cpu, "misaligned jal target 0x%08" PRIx32, target);
        }
        set_register(cpu, rd, current_pc + 4u);
        cpu->pc = target;
        return RV32_STATUS_OK;
    }
    case 0x67u: {
        uint32_t target;
        if (funct3 != 0u) {
            return set_fault(cpu, "illegal jalr encoding 0x%08" PRIx32, instruction);
        }
        target = (get_register(cpu, rs1) + imm_i) & ~UINT32_C(0x1);
        if ((target & UINT32_C(0x3)) != 0u) {
            return set_fault(cpu, "misaligned jalr target 0x%08" PRIx32, target);
        }
        set_register(cpu, rd, current_pc + 4u);
        cpu->pc = target;
        return RV32_STATUS_OK;
    }
    case 0x63u: {
        uint32_t lhs = get_register(cpu, rs1);
        uint32_t rhs = get_register(cpu, rs2);
        uint32_t target = current_pc + imm_b;
        int taken = 0;

        switch (funct3) {
        case 0u:
            taken = lhs == rhs;
            break;
        case 1u:
            taken = lhs != rhs;
            break;
        case 4u:
            taken = (int32_t)lhs < (int32_t)rhs;
            break;
        case 5u:
            taken = (int32_t)lhs >= (int32_t)rhs;
            break;
        case 6u:
            taken = lhs < rhs;
            break;
        case 7u:
            taken = lhs >= rhs;
            break;
        default:
            return set_fault(cpu, "illegal branch encoding 0x%08" PRIx32, instruction);
        }

        if (taken) {
            if ((target & UINT32_C(0x3)) != 0u) {
                return set_fault(cpu, "misaligned branch target 0x%08" PRIx32, target);
            }
            cpu->pc = target;
        } else {
            cpu->pc = current_pc + 4u;
        }
        return RV32_STATUS_OK;
    }
    case 0x03u: {
        uint32_t address = get_register(cpu, rs1) + imm_i;
        uint8_t byte = 0u;
        uint16_t half = 0u;
        uint32_t word = 0u;

        switch (funct3) {
        case 0u:
            if (rv32_memory_read8(&cpu->memory, address, &byte) != 0) {
                return set_fault(cpu, "load fault at address 0x%08" PRIx32, address);
            }
            set_register(cpu, rd, sign_extend((uint32_t)byte, 8u));
            break;
        case 1u:
            if ((address & UINT32_C(0x1)) != 0u) {
                return set_fault(cpu, "misaligned halfword load at address 0x%08" PRIx32,
                                 address);
            }
            if (rv32_memory_read16(&cpu->memory, address, &half) != 0) {
                return set_fault(cpu, "load fault at address 0x%08" PRIx32, address);
            }
            set_register(cpu, rd, sign_extend((uint32_t)half, 16u));
            break;
        case 2u:
            if ((address & UINT32_C(0x3)) != 0u) {
                return set_fault(cpu, "misaligned word load at address 0x%08" PRIx32,
                                 address);
            }
            if (rv32_memory_read32(&cpu->memory, address, &word) != 0) {
                return set_fault(cpu, "load fault at address 0x%08" PRIx32, address);
            }
            set_register(cpu, rd, word);
            break;
        case 4u:
            if (rv32_memory_read8(&cpu->memory, address, &byte) != 0) {
                return set_fault(cpu, "load fault at address 0x%08" PRIx32, address);
            }
            set_register(cpu, rd, (uint32_t)byte);
            break;
        case 5u:
            if ((address & UINT32_C(0x1)) != 0u) {
                return set_fault(cpu, "misaligned halfword load at address 0x%08" PRIx32,
                                 address);
            }
            if (rv32_memory_read16(&cpu->memory, address, &half) != 0) {
                return set_fault(cpu, "load fault at address 0x%08" PRIx32, address);
            }
            set_register(cpu, rd, (uint32_t)half);
            break;
        default:
            return set_fault(cpu, "illegal load encoding 0x%08" PRIx32, instruction);
        }
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }
    case 0x23u: {
        uint32_t address = get_register(cpu, rs1) + imm_s;
        uint32_t value = get_register(cpu, rs2);

        switch (funct3) {
        case 0u:
            if (rv32_memory_write8(&cpu->memory, address, (uint8_t)(value & UINT32_C(0xff))) != 0) {
                return set_fault(cpu, "store fault at address 0x%08" PRIx32, address);
            }
            break;
        case 1u:
            if ((address & UINT32_C(0x1)) != 0u) {
                return set_fault(cpu, "misaligned halfword store at address 0x%08" PRIx32,
                                 address);
            }
            if (rv32_memory_write16(&cpu->memory, address, (uint16_t)(value & UINT32_C(0xffff))) != 0) {
                return set_fault(cpu, "store fault at address 0x%08" PRIx32, address);
            }
            break;
        case 2u:
            if ((address & UINT32_C(0x3)) != 0u) {
                return set_fault(cpu, "misaligned word store at address 0x%08" PRIx32,
                                 address);
            }
            if (rv32_memory_write32(&cpu->memory, address, value) != 0) {
                return set_fault(cpu, "store fault at address 0x%08" PRIx32, address);
            }
            break;
        default:
            return set_fault(cpu, "illegal store encoding 0x%08" PRIx32, instruction);
        }
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }
    case 0x13u: {
        uint32_t lhs = get_register(cpu, rs1);
        uint32_t amount = (instruction >> 20) & UINT32_C(0x1f);
        uint32_t value = 0u;

        switch (funct3) {
        case 0u:
            value = lhs + imm_i;
            break;
        case 2u:
            value = ((int32_t)lhs < (int32_t)imm_i) ? 1u : 0u;
            break;
        case 3u:
            value = (lhs < imm_i) ? 1u : 0u;
            break;
        case 4u:
            value = lhs ^ imm_i;
            break;
        case 6u:
            value = lhs | imm_i;
            break;
        case 7u:
            value = lhs & imm_i;
            break;
        case 1u:
            if (funct7 != 0u) {
                return set_fault(cpu, "illegal slli encoding 0x%08" PRIx32, instruction);
            }
            value = lhs << amount;
            break;
        case 5u:
            if (funct7 == 0u) {
                value = lhs >> amount;
            } else if (funct7 == UINT32_C(0x20)) {
                value = shift_right_arithmetic(lhs, amount);
            } else {
                return set_fault(cpu, "illegal shift encoding 0x%08" PRIx32, instruction);
            }
            break;
        default:
            return set_fault(cpu, "illegal immediate encoding 0x%08" PRIx32, instruction);
        }

        set_register(cpu, rd, value);
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }
    case 0x33u: {
        uint32_t lhs = get_register(cpu, rs1);
        uint32_t rhs = get_register(cpu, rs2);
        uint32_t amount = rhs & UINT32_C(0x1f);
        uint32_t value = 0u;

        switch (funct3) {
        case 0u:
            if (funct7 == 0u) {
                value = lhs + rhs;
            } else if (funct7 == UINT32_C(0x20)) {
                value = lhs - rhs;
            } else {
                return set_fault(cpu, "illegal add encoding 0x%08" PRIx32, instruction);
            }
            break;
        case 1u:
            if (funct7 != 0u) {
                return set_fault(cpu, "illegal sll encoding 0x%08" PRIx32, instruction);
            }
            value = lhs << amount;
            break;
        case 2u:
            if (funct7 != 0u) {
                return set_fault(cpu, "illegal slt encoding 0x%08" PRIx32, instruction);
            }
            value = ((int32_t)lhs < (int32_t)rhs) ? 1u : 0u;
            break;
        case 3u:
            if (funct7 != 0u) {
                return set_fault(cpu, "illegal sltu encoding 0x%08" PRIx32, instruction);
            }
            value = (lhs < rhs) ? 1u : 0u;
            break;
        case 4u:
            if (funct7 != 0u) {
                return set_fault(cpu, "illegal xor encoding 0x%08" PRIx32, instruction);
            }
            value = lhs ^ rhs;
            break;
        case 5u:
            if (funct7 == 0u) {
                value = lhs >> amount;
            } else if (funct7 == UINT32_C(0x20)) {
                value = shift_right_arithmetic(lhs, amount);
            } else {
                return set_fault(cpu, "illegal shift encoding 0x%08" PRIx32, instruction);
            }
            break;
        case 6u:
            if (funct7 != 0u) {
                return set_fault(cpu, "illegal or encoding 0x%08" PRIx32, instruction);
            }
            value = lhs | rhs;
            break;
        case 7u:
            if (funct7 != 0u) {
                return set_fault(cpu, "illegal and encoding 0x%08" PRIx32, instruction);
            }
            value = lhs & rhs;
            break;
        default:
            return set_fault(cpu, "illegal register encoding 0x%08" PRIx32, instruction);
        }

        set_register(cpu, rd, value);
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }
    case 0x0fu:
        if (funct3 != 0u && funct3 != 1u) {
            return set_fault(cpu, "illegal fence encoding 0x%08" PRIx32, instruction);
        }
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    case 0x73u:
        if (funct3 != 0u) {
            return set_fault(cpu, "csr instructions are not supported");
        }
        if (instruction == UINT32_C(0x00000073)) {
            Rv32Status status = do_ecall(cpu);
            if (status == RV32_STATUS_OK) {
                cpu->pc = current_pc + 4u;
            }
            return status;
        }
        if (instruction == UINT32_C(0x00100073)) {
            return set_fault(cpu, "ebreak at pc 0x%08" PRIx32, current_pc);
        }
        return set_fault(cpu, "illegal system encoding 0x%08" PRIx32, instruction);
    default:
        return set_fault(cpu, "illegal opcode 0x%02" PRIx32 " at pc 0x%08" PRIx32,
                         opcode, current_pc);
    }
}

int rv32_cpu_init(Rv32Cpu *cpu, size_t memory_size)
{
    if (cpu == NULL) {
        return -1;
    }

    memset(cpu, 0, sizeof(*cpu));
    if (rv32_memory_init(&cpu->memory, memory_size) != 0) {
        (void)snprintf(cpu->error, sizeof(cpu->error), "unable to allocate %lu bytes of memory",
                       (unsigned long)memory_size);
        return -1;
    }

    rv32_cpu_reset(cpu);
    return 0;
}

void rv32_cpu_destroy(Rv32Cpu *cpu)
{
    if (cpu == NULL) {
        return;
    }
    rv32_memory_destroy(&cpu->memory);
    memset(cpu->x, 0, sizeof(cpu->x));
    cpu->pc = 0u;
}

void rv32_cpu_reset(Rv32Cpu *cpu)
{
    if (cpu == NULL) {
        return;
    }

    memset(cpu->x, 0, sizeof(cpu->x));
    cpu->x[2] = RV32I_STACK_TOP;
    cpu->pc = RV32I_PROGRAM_BASE;
    cpu->instructions = 0u;
    cpu->halted = 0;
    cpu->exit_code = 0;
    cpu->error[0] = '\0';
}

int rv32_cpu_load(Rv32Cpu *cpu, uint32_t address, const uint8_t *image, size_t length)
{
    if (cpu == NULL || image == NULL || length == 0u) {
        if (cpu != NULL) {
            (void)snprintf(cpu->error, sizeof(cpu->error), "empty program image");
        }
        return -1;
    }

    if (rv32_memory_load(&cpu->memory, address, image, length) != 0) {
        (void)snprintf(cpu->error, sizeof(cpu->error),
                       "program image of %lu bytes does not fit at address 0x%08" PRIx32,
                       (unsigned long)length, address);
        return -1;
    }

    return 0;
}

Rv32Status rv32_cpu_step(Rv32Cpu *cpu)
{
    uint32_t instruction = 0u;
    uint32_t current_pc;

    if (cpu == NULL) {
        return RV32_STATUS_FAULT;
    }
    if (cpu->halted) {
        return RV32_STATUS_HALT;
    }

    current_pc = cpu->pc;
    if ((current_pc & UINT32_C(0x3)) != 0u) {
        return set_fault(cpu, "misaligned pc 0x%08" PRIx32, current_pc);
    }
    if (rv32_memory_read32(&cpu->memory, current_pc, &instruction) != 0) {
        return set_fault(cpu, "instruction fetch fault at pc 0x%08" PRIx32, current_pc);
    }

    cpu->instructions += 1u;
    if (cpu->trace) {
        (void)fprintf(stderr, "pc=0x%08" PRIx32 " instruction=0x%08" PRIx32 "\n",
                      current_pc, instruction);
    }

    return execute_instruction(cpu, current_pc, instruction);
}

Rv32Status rv32_cpu_run(Rv32Cpu *cpu, uint64_t max_steps)
{
    uint64_t start;

    if (cpu == NULL) {
        return RV32_STATUS_FAULT;
    }

    start = cpu->instructions;
    while (!cpu->halted) {
        Rv32Status status;

        if (cpu->instructions - start >= max_steps) {
            return set_fault(cpu, "step limit of %llu instructions exceeded",
                             (unsigned long long)max_steps);
        }

        status = rv32_cpu_step(cpu);
        if (status == RV32_STATUS_FAULT || status == RV32_STATUS_HALT) {
            return status;
        }
    }

    return RV32_STATUS_HALT;
}
