    .option norelax
    .section .text
    .globl _start
_start:
    li a0, 82
    li a7, 1
    ecall
    li a0, 86
    li a7, 1
    ecall
    li a0, 10
    li a7, 1
    ecall
    li a0, 0
    li a7, 93
    ecall
