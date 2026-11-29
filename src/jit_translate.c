#include "jit_internal.h"

#include <string.h>

static void emit_load_gpr(Rv32XEmit *emit, int host_reg, uint32_t guest_reg)
{
    if (guest_reg == 0u) {
        rv32_emit_mov_r32_imm32(emit, host_reg, 0u);
        return;
    }
    rv32_emit_mov_r32_mem(emit, host_reg, RV32_CTX_HOST,
                          (int32_t)(RV32_CTX_GPR + guest_reg * 4u));
}

static void emit_store_gpr(Rv32XEmit *emit, uint32_t guest_reg, int host_reg)
{
    if (guest_reg == 0u) {
        return;
    }
    rv32_emit_mov_mem_r32(emit, RV32_CTX_HOST,
                          (int32_t)(RV32_CTX_GPR + guest_reg * 4u), host_reg);
}

static void emit_bail(Rv32BlockState *state)
{
    state->failed = 1;
    state->terminated = 1;
}

static void emit_block_epilogue(Rv32XEmit *emit)
{
    rv32_emit_pop_r64(emit, RV32_HOST_R15);
    rv32_emit_pop_r64(emit, RV32_HOST_R14);
    rv32_emit_pop_r64(emit, RV32_HOST_R13);
    rv32_emit_pop_r64(emit, RV32_HOST_R12);
    rv32_emit_pop_r64(emit, RV32_HOST_RBP);
    rv32_emit_pop_r64(emit, RV32_HOST_RBX);
}

static void emit_exit_trampoline(Rv32XEmit *emit, uint32_t exit_code)
{
    rv32_emit_mov_mem_imm32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_EXIT, exit_code);
    rv32_emit_mov_r32_imm32(emit, RV32_HOST_RAX, 1u);
    emit_block_epilogue(emit);
    rv32_emit_ret(emit);
}

static int label_new(Rv32BlockState *state)
{
    int index = state->label_count;

    if (index >= RV32_MAX_LABELS) {
        return -1;
    }
    state->labels[index].bound = 0u;
    state->labels[index].fixup_count = 0;
    state->label_count += 1;
    return index;
}

static void label_jump(Rv32BlockState *state, int label)
{
    size_t patch = 0u;

    if (label < 0 || label >= state->label_count) {
        return;
    }
    if (state->labels[label].fixup_count >= RV32_MAX_FIXUPS) {
        return;
    }
    rv32_emit_jmp(&state->emit, &patch);
    state->labels[label].fixups[state->labels[label].fixup_count] = patch;
    state->labels[label].fixup_count += 1;
}

static void label_jump_if(Rv32BlockState *state, int condition, int label)
{
    size_t patch = 0u;

    if (label < 0 || label >= state->label_count) {
        return;
    }
    if (state->labels[label].fixup_count >= RV32_MAX_FIXUPS) {
        return;
    }
    rv32_emit_jcc(&state->emit, condition, &patch);
    state->labels[label].fixups[state->labels[label].fixup_count] = patch;
    state->labels[label].fixup_count += 1;
}

static void label_bind(Rv32BlockState *state, int label)
{
    int index;

    if (label < 0 || label >= state->label_count) {
        return;
    }
    state->labels[label].bound = state->emit.length;
    for (index = 0; index < state->labels[label].fixup_count; index += 1u) {
        size_t patch = state->labels[label].fixups[index];

        rv32_emit_patch_u32(&state->emit, patch,
                            (uint32_t)(state->emit.length - (patch + 4u)));
    }
    state->labels[label].fixup_count = 0;
}

static void emit_system_exit(Rv32BlockState *state, uint32_t pc, uint32_t executed,
                             uint32_t exit_code)
{
    Rv32XEmit *emit = &state->emit;

    rv32_emit_mov_mem_imm32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_PC, pc);
    rv32_emit_add_mem_imm32_64(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_INSTRUCTIONS,
                               executed);
    emit_exit_trampoline(emit, exit_code);
    state->terminated = 1;
}

#define RV32_UART_LO 0x10000000u
#define RV32_UART_HI 0x10000100u
#define RV32_CLINT_LO 0x02000000u
#define RV32_CLINT_HI 0x02010000u

static int const_track_set(Rv32BlockState *state, uint32_t reg, uint32_t value)
{
    if (reg == 0u || reg >= 32u) {
        return 0;
    }
    state->consts.regs[reg].known = 1u;
    state->consts.regs[reg].value = value;
    return 1;
}

static void const_track_clear(Rv32BlockState *state, uint32_t reg)
{
    if (reg == 0u || reg >= 32u) {
        return;
    }
    state->consts.regs[reg].known = 0u;
    state->consts.regs[reg].value = 0u;
}

static int const_track_get(const Rv32BlockState *state, uint32_t reg,
                           uint32_t *value)
{
    if (reg == 0u) {
        *value = 0u;
        return 1;
    }
    if (reg >= 32u || state->consts.regs[reg].known == 0u) {
        return 0;
    }
    *value = state->consts.regs[reg].value;
    return 1;
}

static int mmio_region_of(uint32_t address)
{
    if (address >= RV32_UART_LO && address < RV32_UART_HI) {
        return 1;
    }
    if (address >= RV32_CLINT_LO && address < RV32_CLINT_HI) {
        return 1;
    }
    return 0;
}

static void emit_direct_mmio(Rv32BlockState *state, uint32_t address, int is_store,
                             int size, int value_reg, int dest_reg)
{
    Rv32XEmit *emit = &state->emit;
    int saved_addr = RV32_HOST_RBX;
    int saved_value = RV32_HOST_R14;

    rv32_emit_mov_r32_imm32(emit, saved_addr, address);
    if (is_store != 0) {
        rv32_emit_mov_r32_r32(emit, saved_value, value_reg);
    }
    rv32_emit_sub_rsp_imm32(emit, 56u);
    rv32_emit_mov_r64_mem(emit, RV32_ABI_ARG0, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_OPAQUE);
    rv32_emit_mov_r32_r32(emit, RV32_ABI_ARG1, saved_addr);
    rv32_emit_mov_r32_imm32(emit, RV32_ABI_ARG2, (uint32_t)size);
    rv32_emit_mov_r32_imm32(emit, RV32_ABI_ARG3, (uint32_t)is_store);
    if (is_store != 0) {
        rv32_emit_mov_mem_r32(emit, RV32_HOST_RSP, RV32_ABI_STACK_ARG, saved_value);
    } else {
        rv32_emit_mov_mem_imm32(emit, RV32_HOST_RSP, RV32_ABI_STACK_ARG, 0u);
    }
    rv32_emit_mov_r64_mem(emit, RV32_HOST_RAX, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_MMIO_CB);
    rv32_emit_call_reg(emit, RV32_HOST_RAX);
    rv32_emit_add_rsp_imm32(emit, 56u);
    if (dest_reg >= 0) {
        rv32_emit_mov_r32_r32(emit, dest_reg, RV32_HOST_RAX);
    }
}

static void emit_pc_advance(Rv32XEmit *emit, uint32_t guest_pc, uint32_t executed)
{
    rv32_emit_mov_mem_imm32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_PC, guest_pc);
    rv32_emit_add_mem_imm32_64(emit, RV32_CTX_HOST,
                               (int32_t)RV32_CTX_INSTRUCTIONS,
                               executed > 0u ? executed - 1u : 0u);
}

static void emit_mmio_fallback(Rv32XEmit *emit, uint32_t guest_pc,
                               uint32_t executed)
{
    rv32_emit_mov_mem_imm32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_EXIT,
                            RV32_JIT_EXIT_MMIO);
    emit_pc_advance(emit, guest_pc, executed);
    rv32_emit_mov_r32_imm32(emit, RV32_HOST_RAX, 1u);
    emit_block_epilogue(emit);
    rv32_emit_ret(emit);
}

static void emit_inline_mmio(Rv32BlockState *state, int vaddr_reg, int is_store,
                             int size, int dest_reg, uint32_t guest_pc,
                             uint32_t executed)
{
    Rv32XEmit *emit = &state->emit;
    int call_label = label_new(state);
    int done_label = label_new(state);
    int saved_addr = RV32_HOST_RBX;
    int saved_value = RV32_HOST_R14;

    rv32_emit_mov_r32_r32(emit, saved_addr, vaddr_reg);
    if (is_store != 0) {
        rv32_emit_mov_r32_r32(emit, saved_value, RV32_HOST_R13);
    }
    rv32_emit_mov_r64_mem(emit, RV32_HOST_RAX, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_MMIO_CB);
    rv32_emit_test_r64_r64(emit, RV32_HOST_RAX, RV32_HOST_RAX);
    label_jump_if(state, RV32_CC_NE, call_label);
    emit_mmio_fallback(emit, guest_pc, executed);
    label_jump(state, done_label);

    label_bind(state, call_label);
    rv32_emit_sub_rsp_imm32(emit, 56u);
    rv32_emit_mov_r64_mem(emit, RV32_ABI_ARG0, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_OPAQUE);
    rv32_emit_mov_r32_r32(emit, RV32_ABI_ARG1, saved_addr);
    rv32_emit_mov_r32_imm32(emit, RV32_ABI_ARG2, (uint32_t)size);
    rv32_emit_mov_r32_imm32(emit, RV32_ABI_ARG3, (uint32_t)is_store);
    if (is_store != 0) {
        rv32_emit_mov_mem_r32(emit, RV32_HOST_RSP, RV32_ABI_STACK_ARG, saved_value);
    } else {
        rv32_emit_mov_mem_imm32(emit, RV32_HOST_RSP, RV32_ABI_STACK_ARG, 0u);
    }
    rv32_emit_mov_r64_mem(emit, RV32_HOST_RAX, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_MMIO_CB);
    rv32_emit_call_reg(emit, RV32_HOST_RAX);
    rv32_emit_add_rsp_imm32(emit, 56u);
    rv32_emit_mov_r32_r32(emit, dest_reg, RV32_HOST_RAX);

    label_bind(state, done_label);
    (void)guest_pc;
    (void)executed;
}

static void emit_host_pointer(Rv32BlockState *state, int vaddr_reg, int is_store,
                             int size, int dest_reg, uint32_t guest_pc,
                             uint32_t executed, int after_label)
{
    Rv32XEmit *emit = &state->emit;
    int try_high = label_new(state);
    int check_low = label_new(state);
    int mmio_path = label_new(state);
    int do_access = label_new(state);

    rv32_emit_mov_r32_r32(emit, RV32_HOST_R10, vaddr_reg);
    rv32_emit_mov_r32_mem(emit, RV32_HOST_R11, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_HIGH_GUEST);
    rv32_emit_test_r32_r32(emit, RV32_HOST_R11, RV32_HOST_R11);
    label_jump_if(state, RV32_CC_NE, try_high);
    label_jump(state, check_low);

    label_bind(state, try_high);
    rv32_emit_cmp_r32_r32(emit, RV32_HOST_R10, RV32_HOST_R11);
    label_jump_if(state, RV32_CC_B, check_low);

    rv32_emit_mov_r32_mem(emit, RV32_HOST_RAX, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_HIGH_SIZE);
    rv32_emit_alu_r32_r32(emit, RV32_ALU_ADD, RV32_HOST_RAX, RV32_HOST_R11);
    rv32_emit_cmp_r32_r32(emit, RV32_HOST_R10, RV32_HOST_RAX);
    label_jump_if(state, RV32_CC_AE, mmio_path);

    rv32_emit_mov_r64_mem(emit, RV32_HOST_R11, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_HIGH_BIAS);
    rv32_emit_lea_r64_mem_index(emit, RV32_HOST_R10, RV32_HOST_R10, RV32_HOST_R11,
                                0, 0);
    label_jump(state, do_access);

    label_bind(state, check_low);
    rv32_emit_mov_r32_r32(emit, RV32_HOST_R10, vaddr_reg);
    rv32_emit_mov_r32_mem(emit, RV32_HOST_R11, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_RAM_SIZE);
    rv32_emit_cmp_r32_r32(emit, RV32_HOST_R10, RV32_HOST_R11);
    label_jump_if(state, RV32_CC_AE, mmio_path);

    rv32_emit_mov_r32_r32(emit, RV32_HOST_R10, vaddr_reg);
    rv32_emit_mov_r64_mem(emit, RV32_HOST_R11, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_RAM_BASE);
    rv32_emit_lea_r64_mem_index(emit, RV32_HOST_R10, RV32_HOST_R10, RV32_HOST_R11,
                                0, 0);
    label_jump(state, do_access);

    label_bind(state, mmio_path);
    state->uses_mmio_exit = 1;
    emit_inline_mmio(state, vaddr_reg, is_store, size, dest_reg, guest_pc, executed);
    label_jump(state, after_label);

    label_bind(state, do_access);
}

static int emit_tlb_probe(Rv32BlockState *state, int vaddr_reg, int phys_reg)
{
    Rv32XEmit *emit = &state->emit;
    int satp_label = label_new(state);
    int hit_label = label_new(state);
    int miss_label = label_new(state);
    int vpn_reg = RV32_HOST_R9;
    int slot_reg = RV32_HOST_R10;
    int offset_reg = RV32_HOST_R11;
    int entry_reg = RV32_HOST_R10;

    rv32_emit_mov_r32_mem(emit, entry_reg, RV32_CTX_HOST, (int32_t)RV32_CTX_SATP);
    rv32_emit_test_r32_r32(emit, entry_reg, entry_reg);
    label_jump_if(state, RV32_CC_E, satp_label);

    rv32_emit_mov_r32_r32(emit, slot_reg, vaddr_reg);
    rv32_emit_shift_r32_imm8(emit, RV32_SHIFT_SHR, slot_reg, 12u);
    rv32_emit_alu_r32_imm32(emit, RV32_ALU_AND, slot_reg,
                            (int32_t)RV32_CTX_TLB_MASK);
    rv32_emit_shift_r32_imm8(emit, RV32_SHIFT_SHL, slot_reg, RV32_CTX_TLB_SHIFT);
    rv32_emit_lea_r64_mem_index(emit, entry_reg, RV32_CTX_HOST, slot_reg, 0,
                                (int32_t)RV32_CTX_TLB);

    rv32_emit_mov_r32_mem(emit, vpn_reg, entry_reg, 0);
    rv32_emit_alu_r32_imm32(emit, RV32_ALU_AND, vpn_reg, -4096);
    rv32_emit_mov_r32_r32(emit, offset_reg, vaddr_reg);
    rv32_emit_alu_r32_imm32(emit, RV32_ALU_AND, offset_reg, -4096);
    rv32_emit_cmp_r32_r32(emit, vpn_reg, offset_reg);
    label_jump_if(state, RV32_CC_NE, miss_label);

    rv32_emit_mov_r32_mem(emit, phys_reg, entry_reg, 4);
    rv32_emit_mov_r32_r32(emit, offset_reg, vaddr_reg);
    rv32_emit_alu_r32_imm32(emit, RV32_ALU_AND, offset_reg, 4095);
    rv32_emit_alu_r32_r32(emit, RV32_ALU_ADD, phys_reg, offset_reg);
    label_jump(state, hit_label);

    label_bind(state, miss_label);
    rv32_emit_mov_r32_r32(emit, phys_reg, vaddr_reg);
    rv32_emit_mov_mem_imm32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_EXIT,
                            RV32_JIT_EXIT_TLB_MISS);
    label_jump(state, hit_label);

    label_bind(state, satp_label);
    rv32_emit_mov_r32_r32(emit, phys_reg, vaddr_reg);

    label_bind(state, hit_label);
    return 1;
}

static int emit_alu_rr(Rv32BlockState *state, uint32_t rd, uint32_t rs1,
                       uint32_t rs2, uint32_t funct3, uint32_t funct7)
{
    Rv32XEmit *emit = &state->emit;

    switch (funct3) {
    case 0u:
        if (funct7 == 0u) {
            emit_load_gpr(emit, RV32_TMP_A, rs1);
            emit_load_gpr(emit, RV32_TMP_B, rs2);
            rv32_emit_alu_r32_r32(emit, RV32_ALU_ADD, RV32_TMP_A, RV32_TMP_B);
            emit_store_gpr(emit, rd, RV32_TMP_A);
            return 1;
        }
        if (funct7 == UINT32_C(0x20)) {
            emit_load_gpr(emit, RV32_TMP_A, rs1);
            emit_load_gpr(emit, RV32_TMP_B, rs2);
            rv32_emit_alu_r32_r32(emit, RV32_ALU_SUB, RV32_TMP_A, RV32_TMP_B);
            emit_store_gpr(emit, rd, RV32_TMP_A);
            return 1;
        }
        return 0;
    case 1u:
        if (funct7 != 0u) {
            return 0;
        }
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        emit_load_gpr(emit, RV32_TMP_C, rs2);
        rv32_emit_shift_r32_cl(emit, RV32_SHIFT_SHL, RV32_TMP_A);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 2u:
        if (funct7 != 0u) {
            return 0;
        }
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        emit_load_gpr(emit, RV32_TMP_B, rs2);
        rv32_emit_cmp_r32_r32(emit, RV32_TMP_A, RV32_TMP_B);
        rv32_emit_setcc(emit, RV32_CC_L, RV32_TMP_A);
        rv32_emit_movzx_r32_r8(emit, RV32_TMP_A, RV32_TMP_A);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 3u:
        if (funct7 != 0u) {
            return 0;
        }
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        emit_load_gpr(emit, RV32_TMP_B, rs2);
        rv32_emit_cmp_r32_r32(emit, RV32_TMP_A, RV32_TMP_B);
        rv32_emit_setcc(emit, RV32_CC_B, RV32_TMP_A);
        rv32_emit_movzx_r32_r8(emit, RV32_TMP_A, RV32_TMP_A);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 4u:
        if (funct7 != 0u) {
            return 0;
        }
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        emit_load_gpr(emit, RV32_TMP_B, rs2);
        rv32_emit_alu_r32_r32(emit, RV32_ALU_XOR, RV32_TMP_A, RV32_TMP_B);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 5u:
        if (funct7 == 0u) {
            emit_load_gpr(emit, RV32_TMP_A, rs1);
            emit_load_gpr(emit, RV32_TMP_C, rs2);
            rv32_emit_shift_r32_cl(emit, RV32_SHIFT_SHR, RV32_TMP_A);
            emit_store_gpr(emit, rd, RV32_TMP_A);
            return 1;
        }
        if (funct7 == UINT32_C(0x20)) {
            emit_load_gpr(emit, RV32_TMP_A, rs1);
            emit_load_gpr(emit, RV32_TMP_C, rs2);
            rv32_emit_shift_r32_cl(emit, RV32_SHIFT_SAR, RV32_TMP_A);
            emit_store_gpr(emit, rd, RV32_TMP_A);
            return 1;
        }
        return 0;
    case 6u:
        if (funct7 != 0u) {
            return 0;
        }
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        emit_load_gpr(emit, RV32_TMP_B, rs2);
        rv32_emit_alu_r32_r32(emit, RV32_ALU_OR, RV32_TMP_A, RV32_TMP_B);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 7u:
        if (funct7 != 0u) {
            return 0;
        }
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        emit_load_gpr(emit, RV32_TMP_B, rs2);
        rv32_emit_alu_r32_r32(emit, RV32_ALU_AND, RV32_TMP_A, RV32_TMP_B);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    default:
        return 0;
    }
}

static int emit_alu_ri(Rv32BlockState *state, uint32_t rd, uint32_t rs1,
                       uint32_t funct3, uint32_t funct7, uint32_t immediate)
{
    Rv32XEmit *emit = &state->emit;
    uint32_t amount = immediate & UINT32_C(0x1f);

    switch (funct3) {
    case 0u:
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        rv32_emit_alu_r32_imm32(emit, RV32_ALU_ADD, RV32_TMP_A, (int32_t)immediate);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 2u:
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        rv32_emit_cmp_r32_imm32(emit, RV32_TMP_A, (int32_t)immediate);
        rv32_emit_setcc(emit, RV32_CC_L, RV32_TMP_A);
        rv32_emit_movzx_r32_r8(emit, RV32_TMP_A, RV32_TMP_A);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 3u:
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        rv32_emit_cmp_r32_imm32(emit, RV32_TMP_A, (int32_t)immediate);
        rv32_emit_setcc(emit, RV32_CC_B, RV32_TMP_A);
        rv32_emit_movzx_r32_r8(emit, RV32_TMP_A, RV32_TMP_A);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 4u:
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        rv32_emit_alu_r32_imm32(emit, RV32_ALU_XOR, RV32_TMP_A, (int32_t)immediate);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 6u:
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        rv32_emit_alu_r32_imm32(emit, RV32_ALU_OR, RV32_TMP_A, (int32_t)immediate);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 7u:
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        rv32_emit_alu_r32_imm32(emit, RV32_ALU_AND, RV32_TMP_A, (int32_t)immediate);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 1u:
        if (funct7 != 0u) {
            return 0;
        }
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        rv32_emit_shift_r32_imm8(emit, RV32_SHIFT_SHL, RV32_TMP_A, amount);
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    case 5u:
        if (funct7 == 0u) {
            emit_load_gpr(emit, RV32_TMP_A, rs1);
            rv32_emit_shift_r32_imm8(emit, RV32_SHIFT_SHR, RV32_TMP_A, amount);
        } else if (funct7 == UINT32_C(0x20)) {
            emit_load_gpr(emit, RV32_TMP_A, rs1);
            rv32_emit_shift_r32_imm8(emit, RV32_SHIFT_SAR, RV32_TMP_A, amount);
        } else {
            return 0;
        }
        emit_store_gpr(emit, rd, RV32_TMP_A);
        return 1;
    default:
        return 0;
    }
}

static int emit_load(Rv32BlockState *state, uint32_t rd, uint32_t rs1,
                     uint32_t funct3, uint32_t immediate, uint32_t guest_pc,
                     uint32_t executed)
{
    Rv32XEmit *emit = &state->emit;
    int size;
    int is_signed;
    int after_label;

    switch (funct3) {
    case 0u:
        size = 1;
        is_signed = 1;
        break;
    case 1u:
        size = 2;
        is_signed = 1;
        break;
    case 2u:
        size = 4;
        is_signed = 0;
        break;
    case 4u:
        size = 1;
        is_signed = 0;
        break;
    case 5u:
        size = 2;
        is_signed = 0;
        break;
    default:
        return 0;
    }

    emit_load_gpr(emit, RV32_TMP_A, rs1);
    rv32_emit_alu_r32_imm32(emit, RV32_ALU_ADD, RV32_TMP_A, (int32_t)immediate);
    (void)emit_tlb_probe(state, RV32_TMP_A, RV32_TMP_D);
    after_label = label_new(state);
    emit_host_pointer(state, RV32_TMP_D, 0, size, RV32_HOST_R12, guest_pc,
                      executed, after_label);
    rv32_emit_mov_load_extend(emit, RV32_HOST_R12, RV32_HOST_R10, -1, 0, 0,
                              size, is_signed);
    label_bind(state, after_label);
    emit_store_gpr(emit, rd, RV32_HOST_R12);
    return 1;
}

static int emit_store(Rv32BlockState *state, uint32_t rs1, uint32_t rs2,
                      uint32_t funct3, uint32_t immediate, uint32_t guest_pc,
                      uint32_t executed)
{
    Rv32XEmit *emit = &state->emit;
    int size;
    int after_label;

    switch (funct3) {
    case 0u:
        size = 1;
        break;
    case 1u:
        size = 2;
        break;
    case 2u:
        size = 4;
        break;
    default:
        return 0;
    }

    emit_load_gpr(emit, RV32_TMP_A, rs1);
    rv32_emit_alu_r32_imm32(emit, RV32_ALU_ADD, RV32_TMP_A, (int32_t)immediate);
    emit_load_gpr(emit, RV32_HOST_R13, rs2);
    rv32_emit_mov_r32_r32(emit, RV32_HOST_RBP, RV32_TMP_A);
    (void)emit_tlb_probe(state, RV32_TMP_A, RV32_TMP_D);
    after_label = label_new(state);
    emit_host_pointer(state, RV32_TMP_D, 1, size, RV32_HOST_R12, guest_pc,
                      executed, after_label);
    rv32_emit_mov_store_size(emit, RV32_HOST_R10, -1, 0, 0, RV32_HOST_R13, size);
    label_bind(state, after_label);
    rv32_emit_mov_mem_r32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_STORE_ADDR,
                          RV32_HOST_RBP);
    rv32_emit_mov_mem_imm32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_FLAGS, 1u);
    return 1;
}

static int emit_muldiv(Rv32BlockState *state, uint32_t rd, uint32_t rs1, uint32_t rs2,
                       uint32_t funct3)
{
    Rv32XEmit *emit = &state->emit;
    int signed_op;

    if (funct3 > 7u) {
        return 0;
    }

    emit_load_gpr(emit, RV32_MD_LHS, rs1);
    emit_load_gpr(emit, RV32_MD_RHS, rs2);

    if (funct3 == 0u) {
        rv32_emit_imul_r32_r32(emit, RV32_MD_LHS, RV32_MD_RHS);
        emit_store_gpr(emit, rd, RV32_MD_LHS);
        return 1;
    }

    if (funct3 >= 1u && funct3 <= 3u) {
        if (funct3 == 1u) {
            rv32_emit_movsxd_r64_r32(emit, RV32_MD_ACC, RV32_MD_LHS);
            rv32_emit_movsxd_r64_r32(emit, RV32_MD_TMP, RV32_MD_RHS);
        } else if (funct3 == 2u) {
            rv32_emit_movsxd_r64_r32(emit, RV32_MD_ACC, RV32_MD_LHS);
            rv32_emit_mov_r32_r32(emit, RV32_MD_TMP, RV32_MD_RHS);
        } else {
            rv32_emit_mov_r32_r32(emit, RV32_MD_ACC, RV32_MD_LHS);
            rv32_emit_mov_r32_r32(emit, RV32_MD_TMP, RV32_MD_RHS);
        }
        rv32_emit_imul_r64_r64(emit, RV32_MD_ACC, RV32_MD_TMP);
        rv32_emit_shift_r64_imm8(emit, RV32_SHIFT_SHR, RV32_MD_ACC, 32u);
        emit_store_gpr(emit, rd, RV32_MD_ACC);
        return 1;
    }

    signed_op = (funct3 == 4u || funct3 == 6u) ? 1 : 0;

    {
        int zero_label = label_new(state);
        int normal_label = label_new(state);
        int overflow_label = label_new(state);
        int end_label = label_new(state);

        rv32_emit_test_r32_r32(emit, RV32_MD_RHS, RV32_MD_RHS);
        label_jump_if(state, RV32_CC_E, zero_label);

        if (signed_op != 0) {
            rv32_emit_cmp_r32_imm32(emit, RV32_MD_LHS, (int32_t)UINT32_C(0x80000000));
            label_jump_if(state, RV32_CC_NE, normal_label);
            rv32_emit_cmp_r32_imm32(emit, RV32_MD_RHS, -1);
            label_jump_if(state, RV32_CC_E, overflow_label);
        }
        label_bind(state, normal_label);

        rv32_emit_mov_r32_r32(emit, RV32_HOST_RAX, RV32_MD_LHS);
        if (signed_op != 0) {
            rv32_emit_cdq(emit);
            rv32_emit_idiv_r32(emit, RV32_MD_RHS);
        } else {
            rv32_emit_mov_r32_imm32(emit, RV32_HOST_RDX, 0u);
            rv32_emit_div_r32(emit, RV32_MD_RHS);
        }
        if (funct3 == 4u || funct3 == 5u) {
            rv32_emit_mov_r32_r32(emit, RV32_MD_ACC, RV32_HOST_RAX);
        } else {
            rv32_emit_mov_r32_r32(emit, RV32_MD_ACC, RV32_HOST_RDX);
        }
        emit_store_gpr(emit, rd, RV32_MD_ACC);
        label_jump(state, end_label);

        label_bind(state, overflow_label);
        if (funct3 == 4u) {
            rv32_emit_mov_r32_imm32(emit, RV32_MD_ACC, UINT32_C(0x80000000));
        } else {
            rv32_emit_mov_r32_imm32(emit, RV32_MD_ACC, 0u);
        }
        emit_store_gpr(emit, rd, RV32_MD_ACC);
        label_jump(state, end_label);

        label_bind(state, zero_label);
        if (funct3 == 4u || funct3 == 5u) {
            rv32_emit_mov_r32_imm32(emit, RV32_MD_ACC, UINT32_MAX);
        } else {
            rv32_emit_mov_r32_r32(emit, RV32_MD_ACC, RV32_MD_LHS);
        }
        emit_store_gpr(emit, rd, RV32_MD_ACC);

        label_bind(state, end_label);
    }
    return 1;
}

static int emit_branch(Rv32BlockState *state, uint32_t pc, uint32_t executed,
                       uint32_t funct3, uint32_t rs1, uint32_t rs2,
                       uint32_t target, uint32_t fallthrough)
{
    Rv32XEmit *emit = &state->emit;
    int condition = -1;

    (void)pc;
    switch (funct3) {
    case 0u:
        condition = RV32_CC_E;
        break;
    case 1u:
        condition = RV32_CC_NE;
        break;
    case 4u:
        condition = RV32_CC_L;
        break;
    case 5u:
        condition = RV32_CC_GE;
        break;
    case 6u:
        condition = RV32_CC_B;
        break;
    case 7u:
        condition = RV32_CC_AE;
        break;
    default:
        return 0;
    }

    if (target == fallthrough) {
        return 0;
    }

    if (target == state->start_pc && rs1 == rs2 && condition == RV32_CC_E) {
        {
            emit_load_gpr(emit, RV32_TMP_A, rs1);
            emit_load_gpr(emit, RV32_TMP_B, rs2);
            rv32_emit_mov_r32_imm32(emit, RV32_HOST_R10, target);
            rv32_emit_mov_r32_imm32(emit, RV32_HOST_R11, fallthrough);
            rv32_emit_cmp_r32_r32(emit, RV32_TMP_A, RV32_TMP_B);
            rv32_emit_cmovcc_r32(emit, condition, RV32_HOST_R11, RV32_HOST_R10);
            rv32_emit_mov_mem_r32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_PC,
                                  RV32_HOST_R11);
            rv32_emit_add_mem_imm32_64(emit, RV32_CTX_HOST,
                                       (int32_t)RV32_CTX_INSTRUCTIONS, executed);
            state->terminated = 1;
            return 1;
        }
    }

    if (target == state->start_pc && state->loop_head_label >= 0 &&
        state->is_loop == 0 && state->loop_allowed != 0 && state->uses_system == 0) {
        {
            uint32_t unused_self_spin = 0u;

            (void)unused_self_spin;
            emit_load_gpr(emit, RV32_TMP_A, rs1);
            emit_load_gpr(emit, RV32_TMP_B, rs2);
            rv32_emit_mov_r32_imm32(emit, RV32_HOST_R10, target);
            rv32_emit_mov_r32_imm32(emit, RV32_HOST_R11, fallthrough);
            rv32_emit_cmp_r32_r32(emit, RV32_TMP_A, RV32_TMP_B);
            rv32_emit_cmovcc_r32(emit, condition, RV32_HOST_R11, RV32_HOST_R10);
            rv32_emit_mov_mem_r32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_PC,
                                  RV32_HOST_R11);
            rv32_emit_add_mem_imm32_64(emit, RV32_CTX_HOST,
                                       (int32_t)RV32_CTX_INSTRUCTIONS, executed);
            state->terminated = 1;
            return 1;
        }
    }

    if (target == state->start_pc && state->loop_head_label >= 0 &&
        state->is_loop == 0 && state->loop_allowed != 0 && state->uses_system == 0) {
        state->is_loop = 1;
        state->loop_condition = condition;
        state->loop_back_pc = pc;
        state->loop_insns = state->count + 1u;
        emit_load_gpr(emit, RV32_TMP_A, rs1);
        emit_load_gpr(emit, RV32_TMP_B, rs2);
        rv32_emit_cmp_r32_r32(emit, RV32_TMP_A, RV32_TMP_B);
        label_jump_if(state, condition, state->loop_head_label);
        emit_pc_advance(emit, fallthrough, executed);
        state->terminated = 1;
        return 1;
    }

    emit_load_gpr(emit, RV32_TMP_A, rs1);
    emit_load_gpr(emit, RV32_TMP_B, rs2);
    rv32_emit_mov_r32_imm32(emit, RV32_HOST_R10, target);
    rv32_emit_mov_r32_imm32(emit, RV32_HOST_R11, fallthrough);
    rv32_emit_cmp_r32_r32(emit, RV32_TMP_A, RV32_TMP_B);
    rv32_emit_cmovcc_r32(emit, condition, RV32_HOST_R11, RV32_HOST_R10);
    rv32_emit_mov_mem_r32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_PC,
                          RV32_HOST_R11);
    rv32_emit_add_mem_imm32_64(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_INSTRUCTIONS,
                               executed);
    state->terminated = 1;
    return 1;
}

static int emit_lui(Rv32BlockState *state, uint32_t rd, uint32_t immediate)
{
    Rv32XEmit *emit = &state->emit;

    rv32_emit_mov_r32_imm32(emit, RV32_TMP_A, immediate);
    emit_store_gpr(emit, rd, RV32_TMP_A);
    return 1;
}

static int emit_auipc(Rv32BlockState *state, uint32_t rd, uint32_t pc,
                      uint32_t immediate)
{
    Rv32XEmit *emit = &state->emit;

    rv32_emit_mov_r32_imm32(emit, RV32_TMP_A, pc + immediate);
    emit_store_gpr(emit, rd, RV32_TMP_A);
    return 1;
}

static int emit_jal(Rv32BlockState *state, uint32_t rd, uint32_t pc, uint32_t target,
                    uint32_t executed)
{
    Rv32XEmit *emit = &state->emit;

    if ((target & UINT32_C(0x3)) != 0u) {
        return 0;
    }
    if (rd != 0u) {
        rv32_emit_mov_r32_imm32(emit, RV32_TMP_A, pc + 4u);
        emit_store_gpr(emit, rd, RV32_TMP_A);
    }
    rv32_emit_mov_mem_imm32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_PC, target);
    rv32_emit_add_mem_imm32_64(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_INSTRUCTIONS,
                               executed);
    state->terminated = 1;
    return 1;
}

static int emit_jalr(Rv32BlockState *state, uint32_t rd, uint32_t rs1, uint32_t pc,
                     uint32_t immediate, uint32_t executed)
{
    Rv32XEmit *emit = &state->emit;

    emit_load_gpr(emit, RV32_TMP_A, rs1);
    rv32_emit_alu_r32_imm32(emit, RV32_ALU_ADD, RV32_TMP_A, (int32_t)immediate);
    rv32_emit_alu_r32_imm32(emit, RV32_ALU_AND, RV32_TMP_A, -2);
    if (rd != 0u) {
        rv32_emit_mov_r32_imm32(emit, RV32_TMP_B, pc + 4u);
        emit_store_gpr(emit, rd, RV32_TMP_B);
    }
    rv32_emit_mov_mem_r32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_PC, RV32_TMP_A);
    rv32_emit_add_mem_imm32_64(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_INSTRUCTIONS,
                               executed);
    state->terminated = 1;
    return 1;
}

static int emit_atomic(Rv32BlockState *state, uint32_t instruction, uint32_t rd,
                       uint32_t rs1, uint32_t rs2, uint32_t guest_pc,
                       uint32_t executed)
{
    Rv32XEmit *emit = &state->emit;
    uint32_t funct5 = (instruction >> 27) & UINT32_C(0x1f);

    (void)rs2;
    (void)rd;
    (void)rs1;
    (void)funct5;

    rv32_emit_mov_mem_imm32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_PC, guest_pc);
    rv32_emit_add_mem_imm32_64(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_INSTRUCTIONS,
                               executed);
    emit_exit_trampoline(emit, RV32_JIT_EXIT_SYSTEM);
    state->terminated = 1;
    return 1;
}

static int emit_ecall(Rv32BlockState *state, uint32_t pc, uint32_t executed)
{
    emit_system_exit(state, pc, executed, RV32_JIT_EXIT_ECALL);
    return 1;
}

static int emit_csr_or_mret(Rv32BlockState *state, uint32_t pc, uint32_t executed)
{
    emit_system_exit(state, pc, executed, RV32_JIT_EXIT_SYSTEM);
    return 1;
}

static int emit_fence(Rv32BlockState *state)
{
    rv32_emit_nop(&state->emit);
    return 1;
}

static int instruction_supported(const Rv32DecodeInfo *info)
{
    switch (info->kind) {
    case RV32_RK_ALU:
        if (info->imm_kind == RV32_IMM_ITYPE || info->imm_kind == RV32_IMM_SHIFTIMM) {
            if (info->funct3 == 0u || info->funct3 == 2u || info->funct3 == 3u ||
                info->funct3 == 4u || info->funct3 == 6u || info->funct3 == 7u) {
                return 1;
            }
            if (info->funct3 == 1u) {
                return info->funct7 == 0u;
            }
            if (info->funct3 == 5u) {
                return info->funct7 == 0u || info->funct7 == UINT32_C(0x20);
            }
            return 0;
        }
        if (info->funct7 == 1u) {
            return 1;
        }
        if (info->funct3 == 0u) {
            return info->funct7 == 0u || info->funct7 == UINT32_C(0x20);
        }
        if (info->funct3 == 1u || info->funct3 == 2u || info->funct3 == 3u ||
            info->funct3 == 4u || info->funct3 == 6u || info->funct3 == 7u) {
            return info->funct7 == 0u;
        }
        if (info->funct3 == 5u) {
            return info->funct7 == 0u || info->funct7 == UINT32_C(0x20);
        }
        return 0;
    case RV32_RK_LOAD:
        return info->funct3 == 0u || info->funct3 == 1u || info->funct3 == 2u ||
               info->funct3 == 4u || info->funct3 == 5u;
    case RV32_RK_STORE:
        return info->funct3 == 0u || info->funct3 == 1u || info->funct3 == 2u;
    case RV32_RK_LUI:
    case RV32_RK_AUIPC:
    case RV32_RK_JAL:
    case RV32_RK_FENCE:
        return 1;
    case RV32_RK_JALR:
        return info->funct3 == 0u;
    case RV32_RK_BRANCH:
        return info->funct3 <= 1u || info->funct3 >= 4u;
    case RV32_RK_ATOMIC:
        return info->funct3 == 2u;
    case RV32_RK_SYSTEM:
        return info->funct3 <= 7u;
    default:
        return 0;
    }
}

int rv32_jit_translate_block(Rv32Jit *jit, Rv32JitContext *ctx, uint32_t guest_pc,
                             uint8_t *code, size_t capacity, Rv32BlockState *state)
{
    uint32_t pc = guest_pc;
    uint32_t count = 0u;

    (void)jit;
    memset(state, 0, sizeof(*state));
    state->ctx = ctx;
    state->start_pc = guest_pc;
    state->pc = guest_pc;
    rv32_emit_init(&state->emit, code, capacity);

    rv32_emit_push_r64(&state->emit, RV32_HOST_RBX);
    rv32_emit_push_r64(&state->emit, RV32_HOST_RBP);
    rv32_emit_push_r64(&state->emit, RV32_HOST_R12);
    rv32_emit_push_r64(&state->emit, RV32_HOST_R13);
    rv32_emit_push_r64(&state->emit, RV32_HOST_R14);
    rv32_emit_push_r64(&state->emit, RV32_CTX_HOST);
    rv32_emit_mov_r64_r64(&state->emit, RV32_CTX_HOST, RV32_CTX_ARG);

    state->loop_head_label = label_new(state);
    state->loop_exit_label = -1;
    state->is_loop = 0;
    state->loop_condition = -1;
    state->loop_insns = 0u;
    state->loop_back_pc = 0u;
    state->loop_budget_guard = -1;
    state->loop_allowed = 1;
    rv32_emit_mov_mem_imm32(&state->emit, RV32_CTX_HOST,
                            (int32_t)RV32_CTX_LOOP_BUDGET,
                            RV32_JIT_LOOP_BUDGET);
    label_bind(state, state->loop_head_label);
    rv32_emit_mov_r32_mem(&state->emit, RV32_HOST_R9, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_LOOP_BUDGET);
    rv32_emit_cmp_r32_imm32(&state->emit, RV32_HOST_R9, 0);
    {
        int over_label = label_new(state);

        label_jump_if(state, RV32_CC_LE, over_label);
        rv32_emit_alu_r32_imm32(&state->emit, RV32_ALU_SUB, RV32_HOST_R9, 1);
        rv32_emit_mov_mem_r32(&state->emit, RV32_CTX_HOST,
                              (int32_t)RV32_CTX_LOOP_BUDGET, RV32_HOST_R9);
        state->loop_budget_guard = over_label;
    }

    while (count < RV32_JIT_BLOCK_MAX_INSNS) {
        uint32_t instruction = 0u;
        Rv32DecodeInfo info;
        uint32_t rd;
        uint32_t rs1;
        uint32_t rs2;
        uint32_t immediate;
        uint32_t next_pc = pc + 4u;
        int ok = 1;

        if (rv32_jit_fetch32(ctx, pc, &instruction) != 0) {
            break;
        }
        if ((instruction & UINT32_C(0x3)) != UINT32_C(0x3)) {
            state->compressed = 1;
            break;
        }
        if (!rv32_decode_classify(instruction, &info)) {
            break;
        }
        if (!instruction_supported(&info)) {
            state->stopped_early = 1;
            break;
        }
        if (count < RV32_JIT_BLOCK_MAX_INSNS) {
            state->insn_offset[count] = (uint32_t)state->emit.length;
        }

        rd = (instruction >> 7) & UINT32_C(0x1f);
        rs1 = (instruction >> 15) & UINT32_C(0x1f);
        rs2 = (instruction >> 20) & UINT32_C(0x1f);
        immediate = rv32_decode_imm(instruction, info.imm_kind);

        switch (info.kind) {
        case RV32_RK_ALU:
            if (info.funct7 == 1u && info.imm_kind == RV32_IMM_NONE) {
                ok = emit_muldiv(state, rd, rs1, rs2, info.funct3);
                const_track_clear(state, rd);
            } else if (info.imm_kind == RV32_IMM_ITYPE ||
                       info.imm_kind == RV32_IMM_SHIFTIMM) {
                uint32_t base = 0u;

                ok = emit_alu_ri(state, rd, rs1, info.funct3, info.funct7, immediate);
                if (ok != 0 && info.funct3 == 0u &&
                    const_track_get(state, rs1, &base) != 0) {
                    (void)const_track_set(state, rd, base + immediate);
                } else {
                    const_track_clear(state, rd);
                }
            } else {
                ok = emit_alu_rr(state, rd, rs1, rs2, info.funct3, info.funct7);
                const_track_clear(state, rd);
            }
            break;
        case RV32_RK_LOAD: {
            uint32_t base = 0u;
            int size = 0;
            int is_signed = 0;
            uint32_t address = 0u;

            switch (info.funct3) {
            case 0u:
                size = 1;
                is_signed = 1;
                break;
            case 1u:
                size = 2;
                is_signed = 1;
                break;
            case 2u:
                size = 4;
                break;
            case 4u:
                size = 1;
                break;
            case 5u:
                size = 2;
                break;
            default:
                size = 0;
                break;
            }
            (void)is_signed;
            if (size != 0 && const_track_get(state, rs1, &base) != 0) {
                address = base + immediate;
            }
            if (size != 0 && mmio_region_of(address) != 0) {
                emit_direct_mmio(state, address, 0, size, -1, RV32_HOST_R12);
                emit_store_gpr(&state->emit, rd, RV32_HOST_R12);
                const_track_clear(state, rd);
                ok = 1;
            } else {
                ok = emit_load(state, rd, rs1, info.funct3, immediate, pc,
                               count + 1u);
                const_track_clear(state, rd);
            }
            break;
        }
        case RV32_RK_STORE: {
            uint32_t base = 0u;
            int size = 0;
            uint32_t address = 0u;

            switch (info.funct3) {
            case 0u:
                size = 1;
                break;
            case 1u:
                size = 2;
                break;
            case 2u:
                size = 4;
                break;
            default:
                size = 0;
                break;
            }
            if (size != 0 && const_track_get(state, rs1, &base) != 0) {
                address = base + immediate;
            }
            if (size != 0 && mmio_region_of(address) != 0) {
                emit_load_gpr(&state->emit, RV32_HOST_R13, rs2);
                emit_direct_mmio(state, address, 1, size, RV32_HOST_R13, -1);
                ok = 1;
            } else {
                ok = emit_store(state, rs1, rs2, info.funct3, immediate, pc,
                                count + 1u);
            }
            break;
        }
        case RV32_RK_LUI:
            ok = emit_lui(state, rd, immediate);
            if (ok != 0) {
                (void)const_track_set(state, rd, immediate);
            }
            break;
        case RV32_RK_AUIPC:
            ok = emit_auipc(state, rd, pc, immediate);
            break;
        case RV32_RK_JAL:
            ok = emit_jal(state, rd, pc, pc + immediate, count + 1u);
            break;
        case RV32_RK_JALR:
            ok = emit_jalr(state, rd, rs1, pc, immediate, count + 1u);
            break;
        case RV32_RK_BRANCH:
            ok = emit_branch(state, pc, count + 1u, info.funct3, rs1, rs2,
                             pc + immediate, next_pc);
            break;
        case RV32_RK_SYSTEM:
            state->loop_allowed = 0;
            state->uses_system = 1;
            if (instruction == UINT32_C(0x00000073)) {
                ok = emit_ecall(state, pc, count + 1u);
            } else if (instruction == UINT32_C(0x30200073)) {
                ok = emit_csr_or_mret(state, pc, count + 1u);
            } else if (info.funct3 != 0u) {
                ok = emit_csr_or_mret(state, pc, count + 1u);
            } else {
                ok = 0;
            }
            break;
        case RV32_RK_FENCE:
            state->loop_allowed = 0;
            ok = emit_fence(state);
            break;
        case RV32_RK_ATOMIC:
            state->loop_allowed = 0;
            ok = emit_atomic(state, instruction, rd, rs1, rs2, pc, count + 1u);
            break;
        default:
            ok = 0;
            break;
        }

        count += 1u;
        if (!ok) {
            emit_bail(state);
            break;
        }
        if (state->terminated) {
            break;
        }
        pc = next_pc;
    }

    if (!state->terminated) {
        rv32_emit_mov_mem_imm32(&state->emit, RV32_CTX_HOST, (int32_t)RV32_CTX_PC, pc);
        rv32_emit_add_mem_imm32_64(&state->emit, RV32_CTX_HOST,
                                   (int32_t)RV32_CTX_INSTRUCTIONS, count);
        state->terminated = 1;
    }

    if (state->is_loop != 0 && state->loop_budget_guard >= 0) {
        int resume_label = label_new(state);

        label_bind(state, state->loop_budget_guard);
        rv32_emit_mov_mem_imm32(&state->emit, RV32_CTX_HOST,
                                (int32_t)RV32_CTX_PC, state->loop_back_pc);
        rv32_emit_mov_r32_imm32(&state->emit, RV32_HOST_RAX, 1u);
        label_jump(state, resume_label);
        label_bind(state, resume_label);
    }

    (void)state->stopped_early;

    emit_block_epilogue(&state->emit);
    rv32_emit_ret(&state->emit);

    state->count = count;
    state->pc = pc;
    state->end_pc = state->start_pc + (count * 4u);
    if (state->emit.overflow) {
        state->failed = 1;
    }
    return state->failed == 0 ? 1 : 0;
}

int rv32_jit_fetch32(Rv32JitContext *ctx, uint32_t address, uint32_t *value)
{
    uint32_t offset;

    if (ctx == NULL || value == NULL) {
        return -1;
    }
    if (address >= UINT32_C(0x80000000)) {
        uint64_t base = ctx->high_guest;

        if (base == 0u || (uint64_t)address < base) {
            return -1;
        }
        offset = address - (uint32_t)base;
        if ((uint64_t)offset + 4u > ctx->high_size) {
            return -1;
        }
        memcpy(value, (const uint8_t *)(uintptr_t)ctx->high_host + offset, 4u);
        return 0;
    }

    if ((uint64_t)address + 4u > ctx->ram_size) {
        return -1;
    }
    memcpy(value, (const uint8_t *)(uintptr_t)ctx->ram_base + address, 4u);
    return 0;
}
