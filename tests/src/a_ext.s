    .option norelax
    .section .text
    .globl _start
_start:
    sw zero, 0(sp)
    sw zero, 4(sp)

    li t0, 0x11223344
    sw t0, 0(sp)
    lr.w t1, (sp)
    bne t1, t0, fail

    li t2, 0xaabbccdd
    sc.w t3, t2, (sp)
    bne t3, zero, fail
    lw t1, 0(sp)
    bne t1, t2, fail

    lr.w t1, (sp)
    li t4, 0x55667788
    sw t4, 0(sp)
    li t2, 0x99aabbcc
    sc.w t3, t2, (sp)
    li t5, 1
    bne t3, t5, fail
    lw t1, 0(sp)
    bne t1, t4, fail

    li t2, 0xdeadbeef
    sc.w t3, t2, (sp)
    bne t3, t5, fail
    lw t1, 0(sp)
    bne t1, t4, fail

    lr.w t1, (sp)
    addi t6, sp, 4
    li t2, 0x01020304
    sc.w t3, t2, (t6)
    bne t3, t5, fail
    lw t1, 4(sp)
    bne t1, zero, fail
    lw t1, 0(sp)
    bne t1, t4, fail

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
    .asciz "A EXT PASS\n"
fail_message:
    .asciz "A EXT FAIL\n"
