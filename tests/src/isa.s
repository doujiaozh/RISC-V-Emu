    .option norelax
    .section .text
    .globl _start
_start:
    li t0, 40
    li t1, 2
    add t2, t0, t1
    li t3, 42
    bne t2, t3, fail

    li t0, 50
    li t1, 8
    sub t2, t0, t1
    li t3, 42
    bne t2, t3, fail

    li t0, 60
    li t1, 42
    and t2, t0, t1
    li t3, 40
    bne t2, t3, fail

    li t0, 48
    li t1, 10
    or t2, t0, t1
    li t3, 58
    bne t2, t3, fail

    li t0, 7
    li t1, 7
    beq t0, t1, beq_ok
    j fail

beq_ok:
    li t0, 7
    li t1, 8
    bne t0, t1, bne_ok
    j fail

bne_ok:
    li t0, 0x12345678
    sw t0, 0(sp)
    lw t1, 0(sp)
    bne t0, t1, fail

    li t0, 0x000000ff
    sw t0, 4(sp)
    lb t1, 4(sp)
    li t2, -1
    bne t1, t2, fail

    lbu t2, 4(sp)
    li t3, 255
    bne t2, t3, fail

    li t0, 0x00008001
    sh t0, 8(sp)
    lh t1, 8(sp)
    li t2, -32767
    bne t1, t2, fail

    lhu t2, 8(sp)
    li t3, 32769
    bne t2, t3, fail

pass:
    li t6, 0
    la a1, pass_message
    j print_result

fail:
    li t6, 1
    la a1, fail_message

print_result:
    li a0, 1
    li a2, 9
    li a7, 64
    ecall
    mv a0, t6
    li a7, 93
    ecall

    .section .rodata
pass_message:
    .asciz "ISA PASS\n"
fail_message:
    .asciz "ISA FAIL\n"
