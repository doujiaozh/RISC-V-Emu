import io

path = "src/jit_translate.c"
text = io.open(path, encoding="utf-8").read()

old = """    rv32_emit_sub_rsp_imm32(emit, 56u);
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
    rv32_emit_add_rsp_imm32(emit, 56u);"""

new = """    if (is_store != 0) {
        rv32_emit_mov_mem_r32(emit, RV32_CTX_HOST, (int32_t)RV32_CTX_MMIO_VALUE,
                              saved_value);
    }
    rv32_emit_sub_rsp_imm32(emit, RV32_ABI_FRAME);
    rv32_emit_mov_r64_mem(emit, RV32_ABI_ARG0, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_OPAQUE);
    rv32_emit_mov_r32_r32(emit, RV32_ABI_ARG1, saved_addr);
    rv32_emit_mov_r32_imm32(emit, RV32_ABI_ARG2, (uint32_t)size);
    rv32_emit_mov_r32_imm32(emit, RV32_ABI_ARG3, (uint32_t)is_store);
    rv32_emit_mov_r64_mem(emit, RV32_HOST_RAX, RV32_CTX_HOST,
                          (int32_t)RV32_CTX_MMIO_CB);
    rv32_emit_call_reg(emit, RV32_HOST_RAX);
    rv32_emit_add_rsp_imm32(emit, RV32_ABI_FRAME);"""

count = text.count(old)
if count != 2:
    raise SystemExit("expected 2 call sites, found %d" % count)
text = text.replace(old, new)

io.open(path, "w", encoding="utf-8", newline="\n").write(text)
print("rewrote %d mmio call sites" % count)
