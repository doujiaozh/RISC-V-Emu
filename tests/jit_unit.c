#include "jit_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TEST_RAM_SIZE 65536u

static uint8_t *make_ram(void)
{
    return (uint8_t *)calloc(TEST_RAM_SIZE, 1u);
}

static void put_word(uint8_t *ram, uint32_t address, uint32_t value)
{
    memcpy(ram + address, &value, 4u);
}

static uint32_t r_type(uint32_t opcode, uint32_t rd, uint32_t funct3, uint32_t rs1,
                       uint32_t rs2, uint32_t funct7)
{
    return (funct7 << 25) | (rs2 << 20) | (rs1 << 15) | (funct3 << 12) |
           (rd << 7) | opcode;
}

static uint32_t i_type(uint32_t opcode, uint32_t rd, uint32_t funct3, uint32_t rs1,
                       uint32_t immediate)
{
    return ((immediate & 0xfffu) << 20) | (rs1 << 15) | (funct3 << 12) |
           (rd << 7) | opcode;
}

static uint32_t s_type(uint32_t opcode, uint32_t funct3, uint32_t rs1, uint32_t rs2,
                       uint32_t immediate)
{
    uint32_t imm = immediate & 0xfffu;

    return ((imm >> 5) << 25) | (rs2 << 20) | (rs1 << 15) | (funct3 << 12) |
           ((imm & 0x1fu) << 7) | opcode;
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

static uint32_t u_type(uint32_t opcode, uint32_t rd, uint32_t immediate)
{
    return (immediate & 0xfffff000u) | (rd << 7) | opcode;
}

static int load_program(Rv32Jit *jit, Rv32JitContext *ctx, uint8_t *ram,
                        const uint32_t *words, size_t count)
{
    size_t index;

    memset(ram, 0, TEST_RAM_SIZE);
    for (index = 0u; index < count; index += 1u) {
        put_word(ram, (uint32_t)(index * 4u), words[index]);
    }
    rv32_jit_flush(jit);
    memset(ctx, 0, sizeof(*ctx));
    ctx->ram_base = (uint64_t)(uintptr_t)ram;
    ctx->ram_size = TEST_RAM_SIZE;
    ctx->pc = 0u;
    ctx->mode = 3u;
    ctx->exit_code = RV32_JIT_EXIT_NEXT;
    return 0;
}

static int run_program(Rv32Jit *jit, Rv32JitContext *ctx, uint32_t limit_pc,
                       uint64_t budget, uint32_t *exit_code)
{
    while (ctx->instructions < budget) {
        int status;

        if (ctx->pc >= limit_pc) {
            *exit_code = RV32_JIT_EXIT_HALT;
            return 0;
        }
        status = rv32_jit_execute_block(jit, ctx);
        if (status < 0) {
            return -1;
        }
        if (ctx->exit_code == RV32_JIT_EXIT_ECALL) {
            *exit_code = ctx->exit_code;
            return 0;
        }
        if (ctx->exit_code == RV32_JIT_EXIT_UNSUPPORTED) {
            return -1;
        }
        if (ctx->exit_code != RV32_JIT_EXIT_NEXT) {
            *exit_code = ctx->exit_code;
            return 0;
        }
    }
    return -1;
}

static int test_arithmetic(void)
{
    Rv32Jit jit;
    Rv32JitContext ctx;
    uint8_t *ram = make_ram();
    uint32_t program[16];
    uint32_t exit_code = 0u;
    int ok = 1;

    if (ram == NULL || rv32_jit_init(&jit) != 0) {
        free(ram);
        return 0;
    }
    (void)rv32_jit_context_init(&ctx, ram, TEST_RAM_SIZE);

    program[0] = i_type(0x13u, 1u, 0u, 0u, 10u);
    program[1] = i_type(0x13u, 2u, 0u, 0u, 32u);
    program[2] = r_type(0x33u, 3u, 0u, 1u, 2u, 0u);
    program[3] = i_type(0x13u, 4u, 7u, 3u, 0x0fu);
    program[4] = r_type(0x33u, 5u, 4u, 3u, 2u, 0u);
    program[5] = i_type(0x13u, 6u, 1u, 1u, 4u);
    program[6] = r_type(0x33u, 7u, 5u, 3u, 2u, 0u);
    program[7] = i_type(0x13u, 0u, 0u, 0u, 0u);

    load_program(&jit, &ctx, ram, program, 8u);
    if (run_program(&jit, &ctx, 32u, 100u, &exit_code) < 0) {
        (void)printf("arith run failed\n");
        ok = 0;
    }
    if (ctx.gpr[3] != 42u || ctx.gpr[4] != 10u || ctx.gpr[5] != 10u ||
        ctx.gpr[6] != 160u || ctx.gpr[7] != 42u) {
        (void)printf("arith mismatch: %u %u %u %u %u\n", ctx.gpr[3], ctx.gpr[4],
                     ctx.gpr[5], ctx.gpr[6], ctx.gpr[7]);
        ok = 0;
    }

    rv32_jit_destroy(&jit);
    free(ram);
    return ok;
}

static int test_memory(void)
{
    Rv32Jit jit;
    Rv32JitContext ctx;
    uint8_t *ram = make_ram();
    uint32_t program[16];
    uint32_t exit_code = 0u;
    int ok = 1;

    if (ram == NULL || rv32_jit_init(&jit) != 0) {
        free(ram);
        return 0;
    }
    (void)rv32_jit_context_init(&ctx, ram, TEST_RAM_SIZE);

    program[0] = i_type(0x13u, 1u, 0u, 0u, 0x200u);
    program[1] = i_type(0x13u, 2u, 0u, 0u, 0xffu);
    program[2] = s_type(0x23u, 0u, 1u, 2u, 0u);
    program[3] = i_type(0x03u, 3u, 0u, 1u, 0u);
    program[4] = i_type(0x03u, 4u, 4u, 1u, 0u);
    program[5] = i_type(0x13u, 5u, 0u, 0u, 0x34u);
    program[6] = s_type(0x23u, 0u, 1u, 5u, 1u);
    program[7] = i_type(0x13u, 6u, 0u, 0u, 0x56u);
    program[8] = s_type(0x23u, 0u, 1u, 6u, 2u);
    program[9] = i_type(0x03u, 7u, 1u, 1u, 1u);
    program[10] = i_type(0x03u, 8u, 5u, 1u, 1u);
    program[11] = i_type(0x03u, 9u, 2u, 1u, 0u);
    program[12] = i_type(0x13u, 0u, 0u, 0u, 0u);

    load_program(&jit, &ctx, ram, program, 13u);
    if (run_program(&jit, &ctx, 52u, 200u, &exit_code) < 0) {
        (void)printf("memory run failed\n");
        ok = 0;
    }
    if (ram[0x200] != 0xffu || ram[0x201] != 0x34u || ram[0x202] != 0x56u) {
        (void)printf("store bytes failed: %02x %02x %02x\n", ram[0x200],
                     ram[0x201], ram[0x202]);
        ok = 0;
    }
    if (ctx.gpr[3] != 0xffffffffu) {
        (void)printf("lb sign extend failed: %08x\n", ctx.gpr[3]);
        ok = 0;
    }
    if (ctx.gpr[4] != 0xffu) {
        (void)printf("lbu zero extend failed: %08x\n", ctx.gpr[4]);
        ok = 0;
    }
    if (ctx.gpr[7] != 0x5634u) {
        (void)printf("lh failed: %08x\n", ctx.gpr[7]);
        ok = 0;
    }
    if (ctx.gpr[8] != 0x5634u) {
        (void)printf("lhu failed: %08x\n", ctx.gpr[8]);
        ok = 0;
    }
    if (ctx.gpr[9] != 0x005634ffu) {
        (void)printf("lw failed: %08x\n", ctx.gpr[9]);
        ok = 0;
    }

    rv32_jit_destroy(&jit);
    free(ram);
    return ok;
}

static int test_wide_memory(void)
{
    Rv32Jit jit;
    Rv32JitContext ctx;
    uint8_t *ram = make_ram();
    uint32_t program[12];
    uint32_t exit_code = 0u;
    int ok = 1;

    if (ram == NULL || rv32_jit_init(&jit) != 0) {
        free(ram);
        return 0;
    }
    (void)rv32_jit_context_init(&ctx, ram, TEST_RAM_SIZE);

    program[0] = i_type(0x13u, 1u, 0u, 0u, 0x300u);
    program[1] = u_type(0x37u, 2u, 0xdeadb000u);
    program[2] = i_type(0x13u, 2u, 0u, 2u, 0x123u);
    program[3] = s_type(0x23u, 2u, 1u, 2u, 4u);
    program[4] = i_type(0x03u, 3u, 2u, 1u, 4u);
    program[5] = i_type(0x03u, 4u, 1u, 1u, 4u);
    program[6] = i_type(0x13u, 5u, 0u, 0u, 0u);

    load_program(&jit, &ctx, ram, program, 7u);
    if (run_program(&jit, &ctx, 28u, 200u, &exit_code) < 0) {
        (void)printf("wide memory run failed\n");
        ok = 0;
    }
    if (ctx.gpr[3] != 0xdeadb123u) {
        (void)printf("sw/lw failed: %08x\n", ctx.gpr[3]);
        ok = 0;
    }
    if (ctx.gpr[4] != 0xffffb123u) {
        (void)printf("lh signed failed: %08x\n", ctx.gpr[4]);
        ok = 0;
    }

    rv32_jit_destroy(&jit);
    free(ram);
    return ok;
}

static int test_jalr(void)
{
    Rv32Jit jit;
    Rv32JitContext ctx;
    uint8_t *ram = make_ram();
    uint32_t program[12];
    uint32_t exit_code = 0u;
    int ok = 1;

    if (ram == NULL || rv32_jit_init(&jit) != 0) {
        free(ram);
        return 0;
    }
    (void)rv32_jit_context_init(&ctx, ram, TEST_RAM_SIZE);

    program[0] = i_type(0x13u, 1u, 0u, 0u, 16u);
    program[1] = i_type(0x67u, 2u, 0u, 1u, 0u);
    program[2] = i_type(0x13u, 3u, 0u, 0u, 99u);
    program[3] = i_type(0x13u, 4u, 0u, 0u, 99u);
    program[4] = i_type(0x13u, 5u, 0u, 0u, 77u);
    program[5] = i_type(0x13u, 6u, 0u, 0u, 88u);

    ctx.gpr[1] = 0u;
    load_program(&jit, &ctx, ram, program, 6u);
    if (run_program(&jit, &ctx, 24u, 200u, &exit_code) < 0) {
        (void)printf("jalr run failed\n");
        ok = 0;
    }
    if (ctx.gpr[2] != 8u) {
        (void)printf("jalr link failed: %u\n", ctx.gpr[2]);
        ok = 0;
    }
    if (ctx.gpr[3] != 0u || ctx.gpr[4] != 0u) {
        (void)printf("jalr skip failed: %u %u\n", ctx.gpr[3], ctx.gpr[4]);
        ok = 0;
    }
    if (ctx.gpr[5] != 77u) {
        (void)printf("jalr target failed: %u\n", ctx.gpr[5]);
        ok = 0;
    }

    load_program(&jit, &ctx, ram, program, 6u);
    ctx.pc = 4u;
    if (run_program(&jit, &ctx, 24u, 200u, &exit_code) < 0) {
        (void)printf("jalr tail failed\n");
        ok = 0;
    }
    if (ctx.gpr[6] != 88u) {
        (void)printf("jalr tail value failed: %u\n", ctx.gpr[6]);
        ok = 0;
    }

    rv32_jit_destroy(&jit);
    free(ram);
    return ok;
}

static int test_m_extension(void)
{
    Rv32Jit jit;
    Rv32JitContext ctx;
    uint8_t *ram = make_ram();
    uint32_t program[16];
    uint32_t exit_code = 0u;
    int ok = 1;

    if (ram == NULL || rv32_jit_init(&jit) != 0) {
        free(ram);
        return 0;
    }
    (void)rv32_jit_context_init(&ctx, ram, TEST_RAM_SIZE);

    program[0] = i_type(0x13u, 1u, 0u, 0u, 7u);
    program[1] = i_type(0x13u, 2u, 0u, 0u, 6u);
    program[2] = r_type(0x33u, 3u, 0u, 1u, 2u, 1u);
    program[3] = r_type(0x33u, 4u, 4u, 1u, 2u, 1u);
    program[4] = r_type(0x33u, 5u, 6u, 1u, 2u, 1u);
    program[5] = i_type(0x13u, 0u, 0u, 0u, 0u);

    load_program(&jit, &ctx, ram, program, 6u);
    if (run_program(&jit, &ctx, 24u, 200u, &exit_code) < 0) {
        (void)printf("mul run failed\n");
        ok = 0;
    }
    if (ctx.gpr[3] != 42u) {
        (void)printf("mul failed: %u\n", ctx.gpr[3]);
        ok = 0;
    }
    if (ctx.gpr[4] != 1u) {
        (void)printf("div failed: %u\n", ctx.gpr[4]);
        ok = 0;
    }
    if (ctx.gpr[5] != 1u) {
        (void)printf("rem failed: %u\n", ctx.gpr[5]);
        ok = 0;
    }

    rv32_jit_destroy(&jit);
    free(ram);
    return ok;
}

static int test_m_extension_edge(void)
{
    Rv32Jit jit;
    Rv32JitContext ctx;
    uint8_t *ram = make_ram();
    uint32_t program[16];
    uint32_t exit_code = 0u;
    int ok = 1;

    if (ram == NULL || rv32_jit_init(&jit) != 0) {
        free(ram);
        return 0;
    }
    (void)rv32_jit_context_init(&ctx, ram, TEST_RAM_SIZE);

    program[0] = i_type(0x13u, 1u, 0u, 0u, 10u);
    program[1] = i_type(0x13u, 2u, 0u, 0u, 0u);
    program[2] = r_type(0x33u, 3u, 4u, 1u, 2u, 1u);
    program[3] = r_type(0x33u, 4u, 6u, 1u, 2u, 1u);
    program[4] = r_type(0x33u, 5u, 5u, 1u, 2u, 1u);
    program[5] = r_type(0x33u, 6u, 7u, 1u, 2u, 1u);
    program[6] = i_type(0x13u, 0u, 0u, 0u, 0u);

    load_program(&jit, &ctx, ram, program, 7u);
    if (run_program(&jit, &ctx, 28u, 200u, &exit_code) < 0) {
        (void)printf("divzero run failed\n");
        ok = 0;
    }
    if (ctx.gpr[3] != 0xffffffffu) {
        (void)printf("div by zero failed: %08x\n", ctx.gpr[3]);
        ok = 0;
    }
    if (ctx.gpr[4] != 10u) {
        (void)printf("rem by zero failed: %08x\n", ctx.gpr[4]);
        ok = 0;
    }
    if (ctx.gpr[5] != 0xffffffffu) {
        (void)printf("divu by zero failed: %08x\n", ctx.gpr[5]);
        ok = 0;
    }
    if (ctx.gpr[6] != 10u) {
        (void)printf("remu by zero failed: %08x\n", ctx.gpr[6]);
        ok = 0;
    }

    program[0] = u_type(0x37u, 1u, 0x80000000u);
    program[1] = i_type(0x13u, 2u, 0u, 0u, -1);
    program[2] = r_type(0x33u, 3u, 4u, 1u, 2u, 1u);
    program[3] = r_type(0x33u, 4u, 6u, 1u, 2u, 1u);
    program[4] = r_type(0x33u, 5u, 5u, 1u, 2u, 1u);
    program[5] = r_type(0x33u, 6u, 7u, 1u, 2u, 1u);
    program[6] = i_type(0x13u, 0u, 0u, 0u, 0u);
    load_program(&jit, &ctx, ram, program, 7u);
    if (run_program(&jit, &ctx, 28u, 200u, &exit_code) < 0) {
        (void)printf("overflow run failed\n");
        ok = 0;
    }
    if (ctx.gpr[3] != 0x80000000u) {
        (void)printf("div overflow failed: %08x\n", ctx.gpr[3]);
        ok = 0;
    }
    if (ctx.gpr[4] != 0u) {
        (void)printf("rem overflow failed: %08x\n", ctx.gpr[4]);
        ok = 0;
    }

    rv32_jit_destroy(&jit);
    free(ram);
    return ok;
}

static int test_mulh(void)
{
    Rv32Jit jit;
    Rv32JitContext ctx;
    uint8_t *ram = make_ram();
    uint32_t program[12];
    uint32_t exit_code = 0u;
    int ok = 1;

    if (ram == NULL || rv32_jit_init(&jit) != 0) {
        free(ram);
        return 0;
    }
    (void)rv32_jit_context_init(&ctx, ram, TEST_RAM_SIZE);

    program[0] = u_type(0x37u, 1u, 0x80000000u);
    program[1] = i_type(0x13u, 2u, 0u, 0u, 2u);
    program[2] = r_type(0x33u, 3u, 1u, 1u, 2u, 1u);
    program[3] = r_type(0x33u, 4u, 3u, 1u, 2u, 1u);
    program[4] = i_type(0x13u, 5u, 0u, 0u, 0u);

    load_program(&jit, &ctx, ram, program, 5u);
    if (run_program(&jit, &ctx, 20u, 200u, &exit_code) < 0) {
        (void)printf("mulh run failed\n");
        ok = 0;
    }
    if (ctx.gpr[3] != 0xffffffffu) {
        (void)printf("mulh failed: %08x\n", ctx.gpr[3]);
        ok = 0;
    }
    if (ctx.gpr[4] != 1u) {
        (void)printf("mulhu failed: %08x\n", ctx.gpr[4]);
        ok = 0;
    }

    rv32_jit_destroy(&jit);
    free(ram);
    return ok;
}

static int test_ecall(void)
{
    Rv32Jit jit;
    Rv32JitContext ctx;
    uint8_t *ram = make_ram();
    uint32_t program[8];
    uint32_t exit_code = 0u;
    int ok = 1;

    if (ram == NULL || rv32_jit_init(&jit) != 0) {
        free(ram);
        return 0;
    }
    (void)rv32_jit_context_init(&ctx, ram, TEST_RAM_SIZE);

    program[0] = i_type(0x13u, 1u, 0u, 0u, 5u);
    program[1] = i_type(0x13u, 2u, 0u, 0u, 6u);
    program[2] = 0x00000073u;
    program[3] = i_type(0x13u, 3u, 0u, 0u, 7u);

    load_program(&jit, &ctx, ram, program, 4u);
    if (run_program(&jit, &ctx, 16u, 200u, &exit_code) < 0) {
        (void)printf("ecall run failed\n");
        ok = 0;
    }
    if (exit_code != RV32_JIT_EXIT_ECALL) {
        (void)printf("ecall exit code failed: %u\n", exit_code);
        ok = 0;
    }
    if (ctx.pc != 8u) {
        (void)printf("ecall pc failed: %u\n", ctx.pc);
        ok = 0;
    }
    if (ctx.gpr[1] != 5u || ctx.gpr[2] != 6u || ctx.gpr[3] != 0u) {
        (void)printf("ecall state failed: %u %u %u\n", ctx.gpr[1], ctx.gpr[2],
                     ctx.gpr[3]);
        ok = 0;
    }
    if (ctx.instructions != 3u) {
        (void)printf("ecall instruction count failed: %llu\n",
                     (unsigned long long)ctx.instructions);
        ok = 0;
    }

    rv32_jit_destroy(&jit);
    free(ram);
    return ok;
}

static int test_loop(void)
{
    Rv32Jit jit;
    Rv32JitContext ctx;
    uint8_t *ram = make_ram();
    uint32_t program[8];
    uint32_t exit_code = 0u;
    int ok = 1;

    if (ram == NULL || rv32_jit_init(&jit) != 0) {
        free(ram);
        return 0;
    }
    (void)rv32_jit_context_init(&ctx, ram, TEST_RAM_SIZE);

    program[0] = i_type(0x13u, 10u, 0u, 0u, 0u);
    program[1] = i_type(0x13u, 11u, 0u, 0u, 10u);
    program[2] = i_type(0x13u, 10u, 0u, 10u, 3u);
    program[3] = b_type(5u, 11u, 10u, 0x1ffcu);
    program[4] = i_type(0x13u, 12u, 0u, 10u, 0u);
    program[5] = i_type(0x13u, 0u, 0u, 0u, 0u);

    load_program(&jit, &ctx, ram, program, 6u);
    if (run_program(&jit, &ctx, 24u, 200u, &exit_code) < 0) {
        (void)printf("loop run failed\n");
        ok = 0;
    }
    if (ctx.gpr[10] != 12u) {
        (void)printf("loop counter failed: %u\n", ctx.gpr[10]);
        ok = 0;
    }
    if (ctx.gpr[12] != 12u) {
        (void)printf("loop tail failed: %u\n", ctx.gpr[12]);
        ok = 0;
    }

    rv32_jit_destroy(&jit);
    free(ram);
    return ok;
}

int main(void)
{
    int ok = 1;

    (void)printf("case arithmetic\n");
    (void)fflush(stdout);

    if (!test_arithmetic()) {
        ok = 0;
    }
    (void)printf("case memory\n");
    (void)fflush(stdout);
    if (!test_memory()) {
        ok = 0;
    }
    (void)printf("case wide memory\n");
    (void)fflush(stdout);
    if (!test_wide_memory()) {
        ok = 0;
    }
    (void)printf("case jalr\n");
    (void)fflush(stdout);
    if (!test_jalr()) {
        ok = 0;
    }
    (void)printf("case m ext\n");
    (void)fflush(stdout);
    if (!test_m_extension()) {
        ok = 0;
    }
    (void)printf("case m edge\n");
    (void)fflush(stdout);
    if (!test_m_extension_edge()) {
        ok = 0;
    }
    (void)printf("case mulh\n");
    (void)fflush(stdout);
    if (!test_mulh()) {
        ok = 0;
    }
    (void)printf("case ecall\n");
    (void)fflush(stdout);
    if (!test_ecall()) {
        ok = 0;
    }
    (void)printf("case loop\n");
    (void)fflush(stdout);
    if (!test_loop()) {
        ok = 0;
    }
    if (ok) {
        (void)printf("JIT UNIT PASS (PART 3)\n");
        return 0;
    }
    (void)printf("JIT UNIT FAIL\n");
    return 1;
}
