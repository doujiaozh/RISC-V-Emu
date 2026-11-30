    .option norelax
    .section .text
    .globl _start
_start:
    li s0, 7
    li s1, 1
factorial_loop:
    beq s0, zero, factorial_done
    mul s1, s1, s0
    addi s0, s0, -1
    j factorial_loop
factorial_done:
    li t0, 5040
    bne s1, t0, fail

    li t0, 100
    li t1, 7
    div t2, t0, t1
    li t3, 14
    bne t2, t3, fail
    rem t2, t0, t1
    li t3, 2
    bne t2, t3, fail

    li t0, -12
    li t1, 5
    div t2, t0, t1
    li t3, -2
    bne t2, t3, fail

    li t0, 12345
    li t1, 0
    div t2, t0, t1
    li t3, -1
    bne t2, t3, fail
    rem t2, t0, t1
    bne t2, t0, fail

    li t0, 6
    li t1, 7
    mul t2, t0, t1
    li t3, 42
    bne t2, t3, fail
    li t0, 0x7fffffff
    li t1, 2
    mul t2, t0, t1
    li t3, -2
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
    li a2, 17
    li a7, 64
    ecall
    mv a0, t6
    li a7, 93
    ecall

    .section .rodata
pass_message:
    .asciz "ZLANG M EXT PASS\n"
fail_message:
    .asciz "ZLANG M EXT FAIL\n"
