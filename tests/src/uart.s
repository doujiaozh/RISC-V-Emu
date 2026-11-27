    .option norelax
    .section .text
    .globl _start
_start:
    la t0, message
    li t1, 0x10000000
    li t2, 8

print_loop:
    lb t3, 0(t0)
    sb t3, 0(t1)
    addi t0, t0, 1
    addi t2, t2, -1
    bne t2, zero, print_loop

    li a0, 0
    li a7, 93
    ecall

    .section .rodata
message:
    .asciz "UART OK\n"
