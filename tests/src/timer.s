    .option norelax
    .section .text
    .globl _start
_start:
    li s0, 0

    li t0, 0x0200bff8
    lw t1, 0(t0)
    addi t2, zero, 1
    lw t3, 0(t0)
    bgeu t3, t1, mtime_ok
    j fail

mtime_ok:
    la t0, trap_handler
    csrw mtvec, t0

    li t0, 0x02004000
    li t1, -1
    sw t1, 0(t0)
    sw t1, 4(t0)
    li t1, 0
    sw t1, 0(t0)
    sw t1, 4(t0)

    li t0, 0x80
    csrw mie, t0
    csrsi mstatus, 8

timer_wait:
    beq s0, zero, timer_wait

    li t0, 1
    bne s0, t0, fail
    j pass

trap_handler:
    csrr t0, mcause
    li t1, 0x80000007
    bne t0, t1, fail

    csrr t0, mip
    andi t0, t0, 0x80
    beq t0, zero, fail

    addi s0, s0, 1
    li t0, 0x02004000
    li t1, -1
    sw t1, 0(t0)
    sw t1, 4(t0)
    mret

pass:
    la t0, pass_message
    li t1, 0x10000000
    li t2, 11
    j print_result

fail:
    la t0, fail_message
    li t1, 0x10000000
    li t2, 11

print_result:
    lb t3, 0(t0)
    sb t3, 0(t1)
    addi t0, t0, 1
    addi t2, t2, -1
    bne t2, zero, print_result

    li a0, 0
    li a7, 93
    ecall

    .section .rodata
pass_message:
    .asciz "TIMER PASS\n"
fail_message:
    .asciz "TIMER FAIL\n"
