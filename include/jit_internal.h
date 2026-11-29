#ifndef RV32_JIT_INTERNAL_H
#define RV32_JIT_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#include "jit.h"

#define RV32_CTX_HOST 15
#if defined(_WIN32)
#define RV32_CTX_ARG 1
#define RV32_ABI_ARG0 1
#define RV32_ABI_ARG1 2
#define RV32_ABI_ARG2 8
#define RV32_ABI_ARG3 9
#define RV32_ABI_STACK_ARG 32
#define RV32_ABI_FRAME 56
#else
#define RV32_CTX_ARG 7
#define RV32_ABI_ARG0 7
#define RV32_ABI_ARG1 6
#define RV32_ABI_ARG2 2
#define RV32_ABI_ARG3 1
#define RV32_ABI_STACK_ARG 0
#define RV32_ABI_FRAME 48
#endif
#define RV32_CACHE_LINE 64u

#define RV32_TMP_A 0
#define RV32_TMP_B 2
#define RV32_TMP_C 1
#define RV32_TMP_D 8
#define RV32_TMP_E 9
#define RV32_TMP_F 10
#define RV32_TMP_G 11
#define RV32_MD_LHS 8
#define RV32_MD_RHS 9
#define RV32_MD_ACC 10
#define RV32_MD_TMP 11

#define RV32_HOST_RAX 0
#define RV32_HOST_RCX 1
#define RV32_HOST_RDX 2
#define RV32_HOST_RBX 3
#define RV32_HOST_RSP 4
#define RV32_HOST_RBP 5
#define RV32_HOST_RSI 6
#define RV32_HOST_RDI 7
#define RV32_HOST_R8 8
#define RV32_HOST_R9 9
#define RV32_HOST_R10 10
#define RV32_HOST_R11 11
#define RV32_HOST_R12 12
#define RV32_HOST_R13 13
#define RV32_HOST_R14 14
#define RV32_HOST_R15 15

#define RV32_CC_O 0u
#define RV32_CC_NO 1u
#define RV32_CC_B 2u
#define RV32_CC_AE 3u
#define RV32_CC_E 4u
#define RV32_CC_NE 5u
#define RV32_CC_BE 6u
#define RV32_CC_A 7u
#define RV32_CC_S 8u
#define RV32_CC_NS 9u
#define RV32_CC_L 12u
#define RV32_CC_GE 13u
#define RV32_CC_LE 14u
#define RV32_CC_G 15u

#define RV32_ALU_ADD 0
#define RV32_ALU_OR 1
#define RV32_ALU_AND 4
#define RV32_ALU_SUB 5
#define RV32_ALU_XOR 6
#define RV32_ALU_CMP 7

#define RV32_SHIFT_SHL 4
#define RV32_SHIFT_SHR 5
#define RV32_SHIFT_SAR 7

#define RV32_RK_ALU 1u
#define RV32_RK_LOAD 4u
#define RV32_RK_JALR 5u
#define RV32_RK_FENCE 6u
#define RV32_RK_STORE 7u
#define RV32_RK_BRANCH 8u
#define RV32_RK_LUI 9u
#define RV32_RK_AUIPC 10u
#define RV32_RK_JAL 11u
#define RV32_RK_SYSTEM 12u
#define RV32_RK_ATOMIC 13u
#define RV32_RK_INVALID 0u

#define RV32_IMM_NONE 0u
#define RV32_IMM_ITYPE 1u
#define RV32_IMM_STYPE 2u
#define RV32_IMM_BTYPE 3u
#define RV32_IMM_UTYPE 4u
#define RV32_IMM_JTYPE 5u
#define RV32_IMM_SHIFTIMM 6u

typedef struct {
    uint32_t kind;
    uint32_t funct3;
    uint32_t funct7;
    uint32_t imm_kind;
} Rv32DecodeInfo;

typedef struct {
    uint8_t *code;
    size_t capacity;
    size_t length;
    int overflow;
} Rv32XEmit;

#define RV32_MAX_LABELS 512
#define RV32_JIT_LOOP_BUDGET 2048u
#define RV32_MAX_FIXUPS 8

typedef struct {
    size_t bound;
    size_t fixups[RV32_MAX_FIXUPS];
    int fixup_count;
} Rv32Label;

typedef struct {
    uint32_t value;
    uint8_t known;
    uint8_t reserved[3];
} Rv32ConstReg;

typedef struct {
    Rv32ConstReg regs[32];
} Rv32ConstMap;

typedef struct {
    Rv32Jit *jit;
    Rv32XEmit emit;
    Rv32JitContext *ctx;
    uint32_t start_pc;
    uint32_t pc;
    uint32_t end_pc;
    uint32_t resume_pc;
    uint32_t count;
    uint32_t insn_offset[RV32_JIT_BLOCK_MAX_INSNS];
    int insn_label[RV32_JIT_BLOCK_MAX_INSNS];
    Rv32Label labels[RV32_MAX_LABELS];
    int label_count;
    int terminated;
    int failed;
    int stopped_early;
    int compressed;
    int abort_label;
    int uses_mmio_exit;
    Rv32ConstMap consts;
    int is_loop;
    int loop_head_label;
    int loop_exit_label;
    int loop_condition;
    uint32_t loop_insns;
    uint32_t loop_back_pc;
    int loop_budget_guard;
    int loop_allowed;
    int uses_system;
    int saw_store;
    int loop_self_spin;
} Rv32BlockState;

extern const Rv32DecodeInfo rv32_decode_table[128];

uint32_t rv32_decode_imm(uint32_t instruction, uint32_t imm_kind);
int rv32_decode_classify(uint32_t instruction, Rv32DecodeInfo *info);
const char *rv32_decode_kind_name(uint32_t kind);

void rv32_emit_init(Rv32XEmit *emit, uint8_t *code, size_t capacity);
void rv32_emit_u8(Rv32XEmit *emit, uint32_t value);
void rv32_emit_u32(Rv32XEmit *emit, uint32_t value);
void rv32_emit_u64(Rv32XEmit *emit, uint64_t value);
size_t rv32_emit_reserve(Rv32XEmit *emit);
void rv32_emit_patch_u32(Rv32XEmit *emit, size_t offset, uint32_t value);
void rv32_emit_rex(Rv32XEmit *emit, int w, int r, int x, int b);
void rv32_emit_modrm(Rv32XEmit *emit, int mod, int reg, int rm);
void rv32_emit_sib(Rv32XEmit *emit, int scale, int index, int base);
void rv32_emit_mov_r32_imm32(Rv32XEmit *emit, int reg, uint32_t value);
void rv32_emit_mov_r64_imm64(Rv32XEmit *emit, int reg, uint64_t value);
void rv32_emit_mov_r32_r32(Rv32XEmit *emit, int dst, int src);
void rv32_emit_mov_r64_r64(Rv32XEmit *emit, int dst, int src);
void rv32_emit_mov_r32_mem(Rv32XEmit *emit, int reg, int base, int32_t disp);
void rv32_emit_mov_r64_mem(Rv32XEmit *emit, int reg, int base, int32_t disp);
void rv32_emit_mov_mem_r32(Rv32XEmit *emit, int base, int32_t disp, int reg);
void rv32_emit_mov_mem_r64(Rv32XEmit *emit, int base, int32_t disp, int reg);
void rv32_emit_mov_mem_imm32(Rv32XEmit *emit, int base, int32_t disp, uint32_t value);
void rv32_emit_add_mem_imm32_64(Rv32XEmit *emit, int base, int32_t disp, uint32_t value);
void rv32_emit_lea_r64_mem(Rv32XEmit *emit, int reg, int base, int32_t disp);
void rv32_emit_lea_r64_mem_index(Rv32XEmit *emit, int reg, int base, int index,
                                 int scale, int32_t disp);
void rv32_emit_lea_r32_mem_index(Rv32XEmit *emit, int reg, int base, int index,
                                 int scale, int32_t disp);
void rv32_emit_alu_r32_r32(Rv32XEmit *emit, int opcode, int dst, int src);
void rv32_emit_alu_r32_imm32(Rv32XEmit *emit, int opcode, int dst, int32_t value);
void rv32_emit_cmp_r32_r32(Rv32XEmit *emit, int lhs, int rhs);
void rv32_emit_cmp_r32_imm32(Rv32XEmit *emit, int reg, int32_t value);
void rv32_emit_test_r32_r32(Rv32XEmit *emit, int lhs, int rhs);
void rv32_emit_test_r64_r64(Rv32XEmit *emit, int lhs, int rhs);
void rv32_emit_shift_r32_imm8(Rv32XEmit *emit, int opcode, int reg, uint32_t amount);
void rv32_emit_shift_r32_cl(Rv32XEmit *emit, int opcode, int reg);
void rv32_emit_imul_r32_r32(Rv32XEmit *emit, int dst, int src);
void rv32_emit_unary_r32(Rv32XEmit *emit, int group, int reg);
void rv32_emit_movzx_r32_r8(Rv32XEmit *emit, int dst, int src);
void rv32_emit_movzx_r32_r16(Rv32XEmit *emit, int dst, int src);
void rv32_emit_movsx_r32_r8(Rv32XEmit *emit, int dst, int src);
void rv32_emit_movsx_r32_r16(Rv32XEmit *emit, int dst, int src);
void rv32_emit_movsxd_r64_r32(Rv32XEmit *emit, int dst, int src);
void rv32_emit_imul_r64_r64(Rv32XEmit *emit, int dst, int src);
void rv32_emit_shift_r64_imm8(Rv32XEmit *emit, int opcode, int reg, uint32_t amount);
void rv32_emit_mov_load_extend(Rv32XEmit *emit, int dst, int base, int index,
                               int scale, int32_t disp, int size, int is_signed);
void rv32_emit_mov_store_size(Rv32XEmit *emit, int base, int index, int scale,
                              int32_t disp, int src, int size);
void rv32_emit_setcc(Rv32XEmit *emit, int condition, int reg);
void rv32_emit_cmovcc_r32(Rv32XEmit *emit, int condition, int dst, int src);
void rv32_emit_jcc(Rv32XEmit *emit, int condition, size_t *patch);
void rv32_emit_jmp(Rv32XEmit *emit, size_t *patch);
void rv32_emit_call(Rv32XEmit *emit, size_t *patch);
void rv32_emit_call_reg(Rv32XEmit *emit, int reg);
void rv32_emit_jmp_reg(Rv32XEmit *emit, int reg);
void rv32_emit_push_r64(Rv32XEmit *emit, int reg);
void rv32_emit_pop_r64(Rv32XEmit *emit, int reg);
void rv32_emit_ret(Rv32XEmit *emit);
void rv32_emit_cdq(Rv32XEmit *emit);
void rv32_emit_cqo(Rv32XEmit *emit);
void rv32_emit_div_r32(Rv32XEmit *emit, int reg);
void rv32_emit_idiv_r32(Rv32XEmit *emit, int reg);
void rv32_emit_mul_r32(Rv32XEmit *emit, int reg);
void rv32_emit_sub_rsp_imm32(Rv32XEmit *emit, uint32_t amount);
void rv32_emit_add_rsp_imm32(Rv32XEmit *emit, uint32_t amount);
void rv32_emit_ud2(Rv32XEmit *emit);
void rv32_emit_nop(Rv32XEmit *emit);

int rv32_jit_fetch32(Rv32JitContext *ctx, uint32_t address, uint32_t *value);
int32_t rv32_jit_lookup(const Rv32Jit *jit, uint32_t guest_pc);
int rv32_jit_compile_block(Rv32Jit *jit, Rv32JitContext *ctx, uint32_t guest_pc);
void *rv32_jit_code_pointer(const Rv32Jit *jit, int32_t block_index);
uint32_t rv32_jit_active_offset(const Rv32Jit *jit);
int32_t rv32_jit_alloc_block(Rv32Jit *jit, uint32_t start, uint32_t end,
                             uint32_t count, size_t code_size, uint8_t **code_out);
int rv32_jit_translate_block(Rv32Jit *jit, Rv32JitContext *ctx, uint32_t guest_pc,
                             uint8_t *code, size_t capacity, Rv32BlockState *state);
int rv32_jit_host_read(Rv32JitContext *ctx, uint32_t address, uint32_t size,
                       uint32_t *value);
int rv32_jit_host_write(Rv32JitContext *ctx, uint32_t address, uint32_t size,
                        uint32_t value);


typedef struct Rv32JitHost Rv32JitHost;

Rv32JitHost *rv32_jit_host_create(Rv32Cpu *cpu);
void rv32_jit_host_destroy(Rv32JitHost *host);
Rv32Jit *rv32_jit_host_jit(Rv32JitHost *host);
void rv32_jit_host_invalidate(Rv32JitHost *host);
int rv32_jit_host_step(Rv32JitHost *host, Rv32Status *status);
int rv32_jit_host_covers(Rv32JitHost *host, uint32_t address);
uint64_t rv32_jit_host_block_count(Rv32JitHost *host);
uint64_t rv32_jit_host_invalidations(Rv32JitHost *host);

#endif
