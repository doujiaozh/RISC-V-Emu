    .option norelax
    .section .text
    .globl _start
_start:
    lui t0, 0x12345
    li t1, 0x12345000
    bne t0, t1, fail

auipc_site:
    auipc t1, 0
    la t2, auipc_site
    bne t1, t2, fail

    jal ra, jal_func
jal_return:
    li t0, 40
    addi t1, t0, 2
    li t2, 42
    bne t1, t2, fail

    li t0, 0xf0
    xori t1, t0, 0x0f
    li t2, 0xff
    bne t1, t2, fail

    ori t1, t0, 0x0f
    bne t1, t2, fail

    andi t1, t0, 0x3c
    li t2, 0x30
    bne t1, t2, fail

    li t0, -1
    li t1, 1
    slt t2, t0, t1
    li t3, 1
    bne t2, t3, fail

    sltu t2, t0, t1
    bne t2, x0, fail

    slt t2, t1, t0
    bne t2, x0, fail

    sltu t2, t1, t0
    bne t2, t3, fail

    slti t2, t0, 1
    bne t2, t3, fail

    sltiu t2, t0, 1
    bne t2, x0, fail

    li t0, 1
    slli t1, t0, 31
    li t2, 0x80000000
    bne t1, t2, fail

    srli t1, t2, 4
    li t3, 0x08000000
    bne t1, t3, fail

    srai t1, t2, 4
    li t3, 0xf8000000
    bne t1, t3, fail

    li t4, 4
    sll t1, t0, t4
    li t3, 16
    bne t1, t3, fail

    srl t1, t2, t4
    li t3, 0x08000000
    bne t1, t3, fail

    sra t1, t2, t4
    li t3, 0xf8000000
    bne t1, t3, fail

    li t0, 0x0f0f0f0f
    li t1, 0x00ff00ff
    xor t2, t0, t1
    li t3, 0x0ff00ff0
    bne t2, t3, fail

    and t2, t0, t1
    li t3, 0x000f000f
    bne t2, t3, fail

    or t2, t0, t1
    li t3, 0x0fff0fff
    bne t2, t3, fail

    li t0, -1
    li t1, 1
    blt t0, t1, signed_blt_ok
    j fail

signed_blt_ok:
    bge t1, t0, signed_bge_ok
    j fail

signed_bge_ok:
    bltu t1, t0, unsigned_bltu_ok
    j fail

unsigned_bltu_ok:
    bgeu t0, t1, unsigned_bgeu_ok
    j fail

unsigned_bgeu_ok:
    bltu t0, t1, fail
    bgeu t1, t0, fail
    blt t1, t0, fail
    bge t0, t1, fail

    beq t0, t0, beq_ok
    j fail

beq_ok:
    bne t0, t1, bne_ok
    j fail

bne_ok:
    li t0, 0x89abcdef
    sw t0, 0(sp)
    lw t1, 0(sp)
    bne t0, t1, fail

    li t0, 0x000000ab
    sb t0, 4(sp)
    lb t1, 4(sp)
    li t2, -85
    bne t1, t2, fail

    lbu t1, 4(sp)
    li t2, 0xab
    bne t1, t2, fail

    li t0, 0x00008001
    sh t0, 8(sp)
    lh t1, 8(sp)
    li t2, -32767
    bne t1, t2, fail

    lhu t1, 8(sp)
    li t2, 32769
    bne t1, t2, fail

    fence

pass:
    li t6, 0
    la a1, pass_message
    j print_result

fail:
    li t6, 1
    la a1, fail_message

print_result:
    li a0, 1
    li a2, 16
    li a7, 64
    ecall
    mv a0, t6
    li a7, 93
    ecall

jal_func:
    la t0, jal_return
    bne ra, t0, fail
    jalr zero, ra, 0

    .section .rodata
pass_message:
    .asciz "RV32I FULL PASS\n"
fail_message:
    .asciz "RV32I FULL FAIL\n"
