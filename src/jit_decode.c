#include "jit_internal.h"

static uint32_t decode_sign_extend(uint32_t value, unsigned int bits)
{
    uint32_t mask = UINT32_C(1) << (bits - 1u);

    return (value ^ mask) - mask;
}

const Rv32DecodeInfo rv32_decode_table[128] = {
    [0x03] = { RV32_RK_LOAD, 0u, 0u, RV32_IMM_ITYPE },
    [0x0f] = { RV32_RK_FENCE, 0u, 0u, RV32_IMM_NONE },
    [0x13] = { RV32_RK_ALU, 0u, 0u, RV32_IMM_ITYPE },
    [0x17] = { RV32_RK_AUIPC, 0u, 0u, RV32_IMM_UTYPE },
    [0x23] = { RV32_RK_STORE, 0u, 0u, RV32_IMM_STYPE },
    [0x2f] = { RV32_RK_ATOMIC, 0u, 0u, RV32_IMM_NONE },
    [0x33] = { RV32_RK_ALU, 0u, 0u, RV32_IMM_NONE },
    [0x37] = { RV32_RK_LUI, 0u, 0u, RV32_IMM_UTYPE },
    [0x63] = { RV32_RK_BRANCH, 0u, 0u, RV32_IMM_BTYPE },
    [0x67] = { RV32_RK_JALR, 0u, 0u, RV32_IMM_ITYPE },
    [0x6f] = { RV32_RK_JAL, 0u, 0u, RV32_IMM_JTYPE },
    [0x73] = { RV32_RK_SYSTEM, 0u, 0u, RV32_IMM_ITYPE }
};

uint32_t rv32_decode_imm(uint32_t instruction, uint32_t imm_kind)
{
    switch (imm_kind) {
    case RV32_IMM_ITYPE:
        return decode_sign_extend(instruction >> 20, 12u);
    case RV32_IMM_STYPE:
        return decode_sign_extend(((instruction >> 25) << 5) |
                                  ((instruction >> 7) & UINT32_C(0x1f)), 12u);
    case RV32_IMM_BTYPE:
        return decode_sign_extend(((instruction >> 31) << 12) |
                                  (((instruction >> 7) & UINT32_C(0x1)) << 11) |
                                  (((instruction >> 25) & UINT32_C(0x3f)) << 5) |
                                  (((instruction >> 8) & UINT32_C(0xf)) << 1), 13u);
    case RV32_IMM_UTYPE:
        return instruction & UINT32_C(0xfffff000);
    case RV32_IMM_JTYPE:
        return decode_sign_extend(((instruction >> 31) << 20) |
                                  (((instruction >> 12) & UINT32_C(0xff)) << 12) |
                                  (((instruction >> 20) & UINT32_C(0x1)) << 11) |
                                  (((instruction >> 21) & UINT32_C(0x3ff)) << 1), 21u);
    case RV32_IMM_SHIFTIMM:
        return (instruction >> 20) & UINT32_C(0x1f);
    default:
        return 0u;
    }
}

int rv32_decode_classify(uint32_t instruction, Rv32DecodeInfo *info)
{
    uint32_t opcode;

    if (info == NULL) {
        return 0;
    }

    opcode = instruction & UINT32_C(0x7f);
    if (opcode >= 128u) {
        return 0;
    }

    *info = rv32_decode_table[opcode];
    info->funct3 = (instruction >> 12) & UINT32_C(0x7);
    info->funct7 = (instruction >> 25) & UINT32_C(0x7f);

    if (info->kind == RV32_RK_ALU && info->imm_kind == RV32_IMM_ITYPE) {
        if (info->funct3 == 1u || info->funct3 == 5u) {
            info->imm_kind = RV32_IMM_SHIFTIMM;
        }
    }

    return info->kind != RV32_RK_INVALID;
}

const char *rv32_decode_kind_name(uint32_t kind)
{
    switch (kind) {
    case RV32_RK_ALU:
        return "alu";
    case RV32_RK_LOAD:
        return "load";
    case RV32_RK_JALR:
        return "jalr";
    case RV32_RK_FENCE:
        return "fence";
    case RV32_RK_STORE:
        return "store";
    case RV32_RK_BRANCH:
        return "branch";
    case RV32_RK_LUI:
        return "lui";
    case RV32_RK_AUIPC:
        return "auipc";
    case RV32_RK_JAL:
        return "jal";
    case RV32_RK_SYSTEM:
        return "system";
    case RV32_RK_ATOMIC:
        return "atomic";
    default:
        return "invalid";
    }
}
