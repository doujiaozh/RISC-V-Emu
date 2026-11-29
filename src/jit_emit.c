#include "jit_internal.h"

#include <string.h>

void rv32_emit_init(Rv32XEmit *emit, uint8_t *code, size_t capacity)
{
    emit->code = code;
    emit->capacity = capacity;
    emit->length = 0u;
    emit->overflow = 0;
}

void rv32_emit_u8(Rv32XEmit *emit, uint32_t value)
{
    if (emit->overflow) {
        return;
    }
    if (emit->length + 1u > emit->capacity) {
        emit->overflow = 1;
        return;
    }
    emit->code[emit->length] = (uint8_t)(value & 0xffu);
    emit->length += 1u;
}

void rv32_emit_u32(Rv32XEmit *emit, uint32_t value)
{
    size_t index;

    if (emit->overflow) {
        return;
    }
    if (emit->length + 4u > emit->capacity) {
        emit->overflow = 1;
        return;
    }
    for (index = 0u; index < 4u; index += 1u) {
        emit->code[emit->length + index] = (uint8_t)((value >> (8u * index)) & 0xffu);
    }
    emit->length += 4u;
}

void rv32_emit_u64(Rv32XEmit *emit, uint64_t value)
{
    size_t index;

    if (emit->overflow) {
        return;
    }
    if (emit->length + 8u > emit->capacity) {
        emit->overflow = 1;
        return;
    }
    for (index = 0u; index < 8u; index += 1u) {
        emit->code[emit->length + index] = (uint8_t)((value >> (8u * index)) & 0xffu);
    }
    emit->length += 8u;
}

size_t rv32_emit_reserve(Rv32XEmit *emit)
{
    size_t offset = emit->length;
    size_t index;

    if (emit->overflow) {
        return offset;
    }
    if (emit->length + 4u > emit->capacity) {
        emit->overflow = 1;
        return offset;
    }
    for (index = 0u; index < 4u; index += 1u) {
        emit->code[emit->length + index] = 0u;
    }
    emit->length += 4u;
    return offset;
}

void rv32_emit_patch_u32(Rv32XEmit *emit, size_t offset, uint32_t value)
{
    size_t index;

    if (emit->overflow || offset + 4u > emit->capacity) {
        return;
    }
    for (index = 0u; index < 4u; index += 1u) {
        emit->code[offset + index] = (uint8_t)((value >> (8u * index)) & 0xffu);
    }
}

void rv32_emit_patch_u8(Rv32XEmit *emit, size_t offset, uint32_t value)
{
    if (emit->overflow || offset + 1u > emit->capacity) {
        return;
    }
    emit->code[offset] = (uint8_t)(value & 0xffu);
}

void rv32_emit_rex(Rv32XEmit *emit, int w, int r, int x, int b)
{
    uint32_t value = UINT32_C(0x40);

    if (w != 0) {
        value |= UINT32_C(0x08);
    }
    if (r != 0) {
        value |= UINT32_C(0x04);
    }
    if (x != 0) {
        value |= UINT32_C(0x02);
    }
    if (b != 0) {
        value |= UINT32_C(0x01);
    }
    rv32_emit_u8(emit, value);
}

void rv32_emit_modrm(Rv32XEmit *emit, int mod, int reg, int rm)
{
    rv32_emit_u8(emit, ((uint32_t)mod << 6) | ((uint32_t)(reg & 7) << 3) |
                           (uint32_t)(rm & 7));
}

void rv32_emit_sib(Rv32XEmit *emit, int scale, int index, int base)
{
    rv32_emit_u8(emit, ((uint32_t)scale << 6) | ((uint32_t)(index & 7) << 3) |
                           (uint32_t)(base & 7));
}

static void emit_rex_if_needed(Rv32XEmit *emit, int w, int reg, int index, int base)
{
    int r_bit = (reg >> 3) & 1;
    int x_bit = index >= 0 ? (index >> 3) & 1 : 0;
    int b_bit = (base >> 3) & 1;

    if (w != 0 || r_bit != 0 || x_bit != 0 || b_bit != 0) {
        rv32_emit_rex(emit, w, r_bit, x_bit, b_bit);
    }
}

static void emit_mem_operand(Rv32XEmit *emit, int reg, int base, int index,
                             int scale, int32_t disp)
{
    int need_sib = index >= 0 || (base & 7) == 4;

    if (need_sib) {
        rv32_emit_modrm(emit, 2, reg, 4);
        rv32_emit_sib(emit, scale, index >= 0 ? (index & 7) : 4, base & 7);
    } else {
        rv32_emit_modrm(emit, 2, reg, base & 7);
    }
    rv32_emit_u32(emit, (uint32_t)disp);
}

void rv32_emit_mov_r32_imm32(Rv32XEmit *emit, int reg, uint32_t value)
{
    if (reg >= 8) {
        rv32_emit_rex(emit, 0, 0, 0, 1);
    }
    rv32_emit_u8(emit, UINT32_C(0xb8) + (uint32_t)(reg & 7));
    rv32_emit_u32(emit, value);
}

void rv32_emit_mov_r64_imm64(Rv32XEmit *emit, int reg, uint64_t value)
{
    rv32_emit_rex(emit, 1, 0, 0, (reg >> 3) & 1);
    rv32_emit_u8(emit, UINT32_C(0xb8) + (uint32_t)(reg & 7));
    rv32_emit_u64(emit, value);
}

void rv32_emit_mov_r32_r32(Rv32XEmit *emit, int dst, int src)
{
    emit_rex_if_needed(emit, 0, src, -1, dst);
    rv32_emit_u8(emit, UINT32_C(0x89));
    rv32_emit_modrm(emit, 3, src, dst);
}

void rv32_emit_mov_r64_r64(Rv32XEmit *emit, int dst, int src)
{
    rv32_emit_rex(emit, 1, (src >> 3) & 1, 0, (dst >> 3) & 1);
    rv32_emit_u8(emit, UINT32_C(0x89));
    rv32_emit_modrm(emit, 3, src, dst);
}

static void emit_mov_load(Rv32XEmit *emit, int w, int reg, int base, int32_t disp)
{
    emit_rex_if_needed(emit, w, reg, -1, base);
    rv32_emit_u8(emit, UINT32_C(0x8b));
    emit_mem_operand(emit, reg, base, -1, 0, disp);
}

static void emit_mov_store(Rv32XEmit *emit, int w, int base, int32_t disp, int reg)
{
    emit_rex_if_needed(emit, w, reg, -1, base);
    rv32_emit_u8(emit, UINT32_C(0x89));
    emit_mem_operand(emit, reg, base, -1, 0, disp);
}

void rv32_emit_mov_r32_mem(Rv32XEmit *emit, int reg, int base, int32_t disp)
{
    emit_mov_load(emit, 0, reg, base, disp);
}

void rv32_emit_mov_r64_mem(Rv32XEmit *emit, int reg, int base, int32_t disp)
{
    emit_mov_load(emit, 1, reg, base, disp);
}

void rv32_emit_mov_mem_r32(Rv32XEmit *emit, int base, int32_t disp, int reg)
{
    emit_mov_store(emit, 0, base, disp, reg);
}

void rv32_emit_mov_mem_r64(Rv32XEmit *emit, int base, int32_t disp, int reg)
{
    emit_mov_store(emit, 1, base, disp, reg);
}

void rv32_emit_mov_r32_mem_index(Rv32XEmit *emit, int reg, int base, int index,
                                 int scale, int32_t disp)
{
    emit_rex_if_needed(emit, 0, reg, index, base == 5 ? -1 : base);
    rv32_emit_u8(emit, UINT32_C(0x8b));
    emit_mem_operand(emit, reg, base, index, scale, disp);
}

void rv32_emit_mov_r64_mem_index(Rv32XEmit *emit, int reg, int base, int index,
                                 int scale, int32_t disp)
{
    emit_rex_if_needed(emit, 1, reg, index, base == 5 ? -1 : base);
    rv32_emit_u8(emit, UINT32_C(0x8b));
    emit_mem_operand(emit, reg, base, index, scale, disp);
}

void rv32_emit_lea_r64_mem(Rv32XEmit *emit, int reg, int base, int32_t disp)
{
    rv32_emit_rex(emit, 1, (reg >> 3) & 1, 0, (base >> 3) & 1);
    rv32_emit_u8(emit, UINT32_C(0x8d));
    emit_mem_operand(emit, reg, base, -1, 0, disp);
}

void rv32_emit_lea_r64_mem_index(Rv32XEmit *emit, int reg, int base, int index,
                                 int scale, int32_t disp)
{
    emit_rex_if_needed(emit, 1, reg, index, base == 5 ? -1 : base);
    rv32_emit_u8(emit, UINT32_C(0x8d));
    emit_mem_operand(emit, reg, base, index, scale, disp);
}

static const uint8_t alu_reg_opcode[8] = { 0x01, 0x09, 0x00, 0x00,
                                           0x21, 0x29, 0x31, 0x39 };

void rv32_emit_alu_r32_r32(Rv32XEmit *emit, int opcode, int dst, int src)
{
    uint32_t byte;

    if (opcode < 0 || opcode > 7) {
        return;
    }
    byte = alu_reg_opcode[opcode];
    if (byte == 0u) {
        return;
    }
    emit_rex_if_needed(emit, 0, src, -1, dst);
    rv32_emit_u8(emit, byte);
    rv32_emit_modrm(emit, 3, src, dst);
}

void rv32_emit_alu_r32_imm32(Rv32XEmit *emit, int opcode, int dst, int32_t value)
{
    emit_rex_if_needed(emit, 0, 0, -1, dst);
    rv32_emit_u8(emit, UINT32_C(0x81));
    rv32_emit_modrm(emit, 3, opcode, dst);
    rv32_emit_u32(emit, (uint32_t)value);
}

static void emit_shift_reg(Rv32XEmit *emit, int extended, int group, int reg)
{
    if (extended != 0) {
        rv32_emit_u8(emit, UINT32_C(0x0f));
    }
    emit_rex_if_needed(emit, 0, 0, -1, reg);
    rv32_emit_u8(emit, UINT32_C(0xd3));
    rv32_emit_modrm(emit, 3, group, reg);
}

static void emit_shift_imm(Rv32XEmit *emit, int extended, int group, int reg,
                           uint32_t amount)
{
    if (extended != 0) {
        rv32_emit_u8(emit, UINT32_C(0x0f));
    }
    emit_rex_if_needed(emit, 0, 0, -1, reg);
    rv32_emit_u8(emit, UINT32_C(0xc1));
    rv32_emit_modrm(emit, 3, group, reg);
    rv32_emit_u8(emit, amount & 0x1fu);
}

void rv32_emit_cmp_r32_r32(Rv32XEmit *emit, int lhs, int rhs)
{
    rv32_emit_alu_r32_r32(emit, RV32_ALU_CMP, lhs, rhs);
}

void rv32_emit_cmp_r32_imm32(Rv32XEmit *emit, int reg, int32_t value)
{
    rv32_emit_alu_r32_imm32(emit, 7, reg, value);
}

void rv32_emit_test_r32_r32(Rv32XEmit *emit, int lhs, int rhs)
{
    emit_rex_if_needed(emit, 0, rhs, -1, lhs);
    rv32_emit_u8(emit, UINT32_C(0x85));
    rv32_emit_modrm(emit, 3, rhs, lhs);
}

void rv32_emit_test_r32_imm32(Rv32XEmit *emit, int reg, uint32_t value)
{
    emit_rex_if_needed(emit, 0, 0, -1, reg);
    rv32_emit_u8(emit, UINT32_C(0xf7));
    rv32_emit_modrm(emit, 3, 0, reg);
    rv32_emit_u32(emit, value);
}

void rv32_emit_shift_r32_imm8(Rv32XEmit *emit, int opcode, int reg, uint32_t amount)
{
    if (opcode >= 8) {
        emit_shift_imm(emit, 1, opcode - 8, reg, amount);
    } else {
        emit_shift_imm(emit, 0, opcode, reg, amount);
    }
}

void rv32_emit_shift_r32_cl(Rv32XEmit *emit, int opcode, int reg)
{
    if (opcode >= 8) {
        emit_shift_reg(emit, 1, opcode - 8, reg);
    } else {
        emit_shift_reg(emit, 0, opcode, reg);
    }
}

void rv32_emit_imul_r32_r32(Rv32XEmit *emit, int dst, int src)
{
    emit_rex_if_needed(emit, 0, dst, -1, src);
    rv32_emit_u8(emit, UINT32_C(0x0f));
    rv32_emit_u8(emit, UINT32_C(0xaf));
    rv32_emit_modrm(emit, 3, dst, src);
}

void rv32_emit_imul_r32_r32_imm32(Rv32XEmit *emit, int dst, int src, int32_t value)
{
    emit_rex_if_needed(emit, 0, dst, -1, src);
    rv32_emit_u8(emit, UINT32_C(0x69));
    rv32_emit_modrm(emit, 3, dst, src);
    rv32_emit_u32(emit, (uint32_t)value);
}

void rv32_emit_unary_r32(Rv32XEmit *emit, int group, int reg)
{
    emit_rex_if_needed(emit, 0, 0, -1, reg);
    rv32_emit_u8(emit, UINT32_C(0xf7));
    rv32_emit_modrm(emit, 3, group, reg);
}

static void emit_movx(Rv32XEmit *emit, int w, int opcode, int dst, int src)
{
    emit_rex_if_needed(emit, w, dst, -1, src);
    rv32_emit_u8(emit, UINT32_C(0x0f));
    rv32_emit_u8(emit, (uint32_t)opcode);
    rv32_emit_modrm(emit, 3, dst, src);
}

void rv32_emit_movzx_r32_r8(Rv32XEmit *emit, int dst, int src)
{
    emit_movx(emit, 0, 0xb6, dst, src);
}

void rv32_emit_movzx_r32_r16(Rv32XEmit *emit, int dst, int src)
{
    emit_movx(emit, 0, 0xb7, dst, src);
}

void rv32_emit_movsx_r32_r8(Rv32XEmit *emit, int dst, int src)
{
    emit_movx(emit, 0, 0xbe, dst, src);
}

void rv32_emit_movsx_r32_r16(Rv32XEmit *emit, int dst, int src)
{
    emit_movx(emit, 0, 0xbf, dst, src);
}

void rv32_emit_setcc(Rv32XEmit *emit, int condition, int reg)
{
    emit_rex_if_needed(emit, 0, 0, -1, reg);
    rv32_emit_u8(emit, UINT32_C(0x0f));
    rv32_emit_u8(emit, UINT32_C(0x90) + (uint32_t)(condition & 0xf));
    rv32_emit_modrm(emit, 3, 0, reg);
}

void rv32_emit_cmovcc_r32(Rv32XEmit *emit, int condition, int dst, int src)
{
    emit_rex_if_needed(emit, 0, dst, -1, src);
    rv32_emit_u8(emit, UINT32_C(0x0f));
    rv32_emit_u8(emit, UINT32_C(0x40) + (uint32_t)(condition & 0xf));
    rv32_emit_modrm(emit, 3, dst, src);
}

void rv32_emit_jcc(Rv32XEmit *emit, int condition, size_t *patch)
{
    rv32_emit_u8(emit, UINT32_C(0x0f));
    rv32_emit_u8(emit, UINT32_C(0x80) + (uint32_t)(condition & 0xf));
    if (patch != NULL) {
        *patch = rv32_emit_reserve(emit);
        rv32_emit_patch_u32(emit, *patch, 0u);
    } else {
        (void)rv32_emit_reserve(emit);
    }
}

void rv32_emit_jmp(Rv32XEmit *emit, size_t *patch)
{
    rv32_emit_u8(emit, UINT32_C(0xe9));
    if (patch != NULL) {
        *patch = rv32_emit_reserve(emit);
        rv32_emit_patch_u32(emit, *patch, 0u);
    } else {
        (void)rv32_emit_reserve(emit);
    }
}

void rv32_emit_call(Rv32XEmit *emit, size_t *patch)
{
    rv32_emit_u8(emit, UINT32_C(0xe8));
    if (patch != NULL) {
        *patch = rv32_emit_reserve(emit);
    } else {
        (void)rv32_emit_reserve(emit);
    }
}

void rv32_emit_jmp_reg(Rv32XEmit *emit, int reg)
{
    emit_rex_if_needed(emit, 0, 0, -1, reg);
    rv32_emit_u8(emit, UINT32_C(0xff));
    rv32_emit_modrm(emit, 3, 4, reg);
}

void rv32_emit_push_r64(Rv32XEmit *emit, int reg)
{
    if (reg >= 8) {
        rv32_emit_rex(emit, 0, 0, 0, 1);
    }
    rv32_emit_u8(emit, UINT32_C(0x50) + (uint32_t)(reg & 7));
}

void rv32_emit_pop_r64(Rv32XEmit *emit, int reg)
{
    if (reg >= 8) {
        rv32_emit_rex(emit, 0, 0, 0, 1);
    }
    rv32_emit_u8(emit, UINT32_C(0x58) + (uint32_t)(reg & 7));
}

void rv32_emit_ret(Rv32XEmit *emit)
{
    rv32_emit_u8(emit, UINT32_C(0xc3));
}

void rv32_emit_cdq(Rv32XEmit *emit)
{
    rv32_emit_u8(emit, UINT32_C(0x99));
}

void rv32_emit_div_r32(Rv32XEmit *emit, int reg)
{
    rv32_emit_unary_r32(emit, 6, reg);
}

void rv32_emit_idiv_r32(Rv32XEmit *emit, int reg)
{
    rv32_emit_unary_r32(emit, 7, reg);
}

void rv32_emit_mul_r32(Rv32XEmit *emit, int reg)
{
    rv32_emit_unary_r32(emit, 4, reg);
}

void rv32_emit_lock(Rv32XEmit *emit)
{
    rv32_emit_u8(emit, UINT32_C(0xf0));
}

void rv32_emit_cmpxchg_mem_r32(Rv32XEmit *emit, int base, int32_t disp, int reg)
{
    emit_rex_if_needed(emit, 0, reg, -1, base);
    rv32_emit_u8(emit, UINT32_C(0x0f));
    rv32_emit_u8(emit, UINT32_C(0xb1));
    emit_mem_operand(emit, reg, base, -1, 0, disp);
}

void rv32_emit_ud2(Rv32XEmit *emit)
{
    rv32_emit_u8(emit, UINT32_C(0x0f));
    rv32_emit_u8(emit, UINT32_C(0x0b));
}

void rv32_emit_nop(Rv32XEmit *emit)
{
    rv32_emit_u8(emit, UINT32_C(0x90));
}

void rv32_emit_mov_mem_imm32(Rv32XEmit *emit, int base, int32_t disp, uint32_t value)
{
    emit_rex_if_needed(emit, 0, 0, -1, base);
    rv32_emit_u8(emit, UINT32_C(0xc7));
    emit_mem_operand(emit, 0, base, -1, 0, disp);
    rv32_emit_u32(emit, value);
}

void rv32_emit_add_mem_imm32_64(Rv32XEmit *emit, int base, int32_t disp, uint32_t value)
{
    rv32_emit_rex(emit, 1, 0, 0, (base >> 3) & 1);
    rv32_emit_u8(emit, UINT32_C(0x81));
    emit_mem_operand(emit, 0, base, -1, 0, disp);
    rv32_emit_u32(emit, value);
}

void rv32_emit_cmp_r32_mem(Rv32XEmit *emit, int reg, int base, int32_t disp)
{
    emit_rex_if_needed(emit, 0, reg, -1, base);
    rv32_emit_u8(emit, UINT32_C(0x3b));
    emit_mem_operand(emit, reg, base, -1, 0, disp);
}

void rv32_emit_movsxd_r64_mem(Rv32XEmit *emit, int reg, int base, int32_t disp)
{
    emit_rex_if_needed(emit, 1, reg, -1, base);
    rv32_emit_u8(emit, UINT32_C(0x63));
    emit_mem_operand(emit, reg, base, -1, 0, disp);
}

void rv32_emit_shift_r64_imm8(Rv32XEmit *emit, int opcode, int reg, uint32_t amount)
{
    rv32_emit_rex(emit, 1, 0, 0, (reg >> 3) & 1);
    rv32_emit_u8(emit, UINT32_C(0xc1));
    rv32_emit_modrm(emit, 3, opcode, reg);
    rv32_emit_u8(emit, amount & 0x3fu);
}

void rv32_emit_imul_r64_r64(Rv32XEmit *emit, int dst, int src)
{
    rv32_emit_rex(emit, 1, (dst >> 3) & 1, 0, (src >> 3) & 1);
    rv32_emit_u8(emit, UINT32_C(0x0f));
    rv32_emit_u8(emit, UINT32_C(0xaf));
    rv32_emit_modrm(emit, 3, dst, src);
}

void rv32_emit_test_r64_r64(Rv32XEmit *emit, int lhs, int rhs)
{
    rv32_emit_rex(emit, 1, (rhs >> 3) & 1, 0, (lhs >> 3) & 1);
    rv32_emit_u8(emit, UINT32_C(0x85));
    rv32_emit_modrm(emit, 3, rhs, lhs);
}

void rv32_emit_lea_r32_mem_index(Rv32XEmit *emit, int reg, int base, int index,
                                 int scale, int32_t disp)
{
    emit_rex_if_needed(emit, 0, reg, index, base);
    rv32_emit_u8(emit, UINT32_C(0x8d));
    emit_mem_operand(emit, reg, base, index, scale, disp);
}

void rv32_emit_mov_load_extend(Rv32XEmit *emit, int dst, int base, int index,
                               int scale, int32_t disp, int size, int is_signed)
{
    int extended = base >= 8 || dst >= 8 || (index >= 0 && index >= 8);
    uint32_t opcode;

    if (size == 4) {
        emit_rex_if_needed(emit, 0, dst, index, base);
        rv32_emit_u8(emit, UINT32_C(0x8b));
        emit_mem_operand(emit, dst, base, index, scale, disp);
        return;
    }
    if (size == 1) {
        opcode = is_signed != 0 ? UINT32_C(0xbe) : UINT32_C(0xb6);
    } else {
        opcode = is_signed != 0 ? UINT32_C(0xbf) : UINT32_C(0xb7);
    }
    if (extended != 0) {
        rv32_emit_rex(emit, 0, (dst >> 3) & 1, index >= 0 ? (index >> 3) & 1 : 0,
                      (base >> 3) & 1);
    }
    rv32_emit_u8(emit, UINT32_C(0x0f));
    rv32_emit_u8(emit, opcode);
    emit_mem_operand(emit, dst, base, index, scale, disp);
}

void rv32_emit_mov_store_size(Rv32XEmit *emit, int base, int index, int scale,
                              int32_t disp, int src, int size)
{
    int needs_rex = 0;

    if (size == 2) {
        rv32_emit_u8(emit, UINT32_C(0x66));
    }
    if (size == 1) {
        needs_rex = ((src & 7) >= 4) || ((base & 7) >= 4) || src >= 8 || base >= 8 ||
                    (index >= 0 && (index >= 8 || (index & 7) >= 4));
    } else {
        needs_rex = 1;
    }
    if (needs_rex != 0) {
        rv32_emit_rex(emit, 0, (src >> 3) & 1, index >= 0 ? (index >> 3) & 1 : 0,
                      (base >> 3) & 1);
    }
    if (size == 1) {
        rv32_emit_u8(emit, UINT32_C(0x88));
    } else {
        rv32_emit_u8(emit, UINT32_C(0x89));
    }
    emit_mem_operand(emit, src, base, index, scale, disp);
}

void rv32_emit_cqo(Rv32XEmit *emit)
{
    rv32_emit_rex(emit, 1, 0, 0, 0);
    rv32_emit_u8(emit, UINT32_C(0x99));
}

void rv32_emit_sub_rsp_imm32(Rv32XEmit *emit, uint32_t amount)
{
    rv32_emit_rex(emit, 1, 0, 0, 0);
    rv32_emit_u8(emit, UINT32_C(0x81));
    rv32_emit_modrm(emit, 3, 5, RV32_HOST_RSP);
    rv32_emit_u32(emit, amount);
}

void rv32_emit_add_rsp_imm32(Rv32XEmit *emit, uint32_t amount)
{
    rv32_emit_rex(emit, 1, 0, 0, 0);
    rv32_emit_u8(emit, UINT32_C(0x81));
    rv32_emit_modrm(emit, 3, 0, RV32_HOST_RSP);
    rv32_emit_u32(emit, amount);
}

void rv32_emit_movsxd_r64_r32(Rv32XEmit *emit, int dst, int src)
{
    rv32_emit_rex(emit, 1, (dst >> 3) & 1, 0, (src >> 3) & 1);
    rv32_emit_u8(emit, UINT32_C(0x63));
    rv32_emit_modrm(emit, 3, dst, src);
}

void rv32_emit_call_reg(Rv32XEmit *emit, int reg)
{
    emit_rex_if_needed(emit, 0, 0, -1, reg);
    rv32_emit_u8(emit, UINT32_C(0xff));
    rv32_emit_modrm(emit, 3, 2, reg);
}
