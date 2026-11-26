    .option norelax
    .section .text
    .globl _start
_start:
    li a0, 1
    la a1, message
    li a2, 13
    li a7, 64
    ecall
    li a0, 0
    li a7, 93
    ecall
    .section .rodata
message:
    .asciz "Hello RISC-V\n"
