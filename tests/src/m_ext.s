    .option norelax
    .section .text
    .globl _start
_start:
    li t0, 0x00010000
    li t1, 0x00010000
    mul t2, t0, t1
    bne t2, zero, fail
    mulhu t2, t0, t1
    li t3, 1
    bne t2, t3, fail

    li t0, -2
    li t1, 3
    mulh t2, t0, t1
    li t3, -1
    bne t2, t3, fail
    mul t2, t0, t1
    li t3, -6
    bne t2, t3, fail

    li t1, 0x80000000
    mulhsu t2, t0, t1
    li t3, -1
    bne t2, t3, fail

    li t0, -1
    li t1, -1
    mulhu t2, t0, t1
    li t3, 0xfffffffe
    bne t2, t3, fail
    mul t2, t0, t1
    li t3, 1
    bne t2, t3, fail

    li t0, -7
    li t1, 2
    div t2, t0, t1
    li t3, -3
    bne t2, t3, fail
    rem t2, t0, t1
    li t3, -1
    bne t2, t3, fail

    divu t2, t0, t1
    li t3, 0x7ffffffc
    bne t2, t3, fail
    remu t2, t0, t1
    li t3, 1
    bne t2, t3, fail

    div t2, t0, zero
    li t3, -1
    bne t2, t3, fail
    divu t2, t0, zero
    bne t2, t3, fail
    rem t2, t0, zero
    bne t2, t0, fail
    remu t2, t0, zero
    bne t2, t0, fail

    li t0, 0x80000000
    li t1, -1
    div t2, t0, t1
    li t3, 0x80000000
    bne t2, t3, fail
    rem t2, t0, t1
    bne t2, zero, fail

pass:
    li t6, 0
    la a1, pass_message
    j print_result

fail:
    li t6, 1
    la a1, fail_message

print_result:
    li a0, 1
    li a2, 11
    li a7, 64
    ecall
    mv a0, t6
    li a7, 93
    ecall

    .section .rodata
pass_message:
    .asciz "M EXT PASS\n"
fail_message:
    .asciz "M EXT FAIL\n"
