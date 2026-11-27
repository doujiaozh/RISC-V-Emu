    .option norelax
    .section .text
    .globl _start
_start:
    csrr t0, mstatus
    bne t0, zero, fail

    li t0, 0x80
    csrrw t1, mstatus, t0
    bne t1, zero, fail
    csrr t1, mstatus
    li t2, 0x80
    bne t1, t2, fail

    li t0, 0x8
    csrrs t1, mstatus, t0
    bne t1, t2, fail
    csrr t1, mstatus
    li t3, 0x88
    bne t1, t3, fail

    csrrc t1, mstatus, t0
    bne t1, t3, fail
    csrr t1, mstatus
    bne t1, t2, fail

    csrrwi t1, mstatus, 0
    li t3, 0x80
    bne t1, t3, fail
    csrr t1, mstatus
    bne t1, zero, fail

    csrrsi t1, mstatus, 8
    bne t1, zero, fail
    csrr t1, mstatus
    li t3, 0x8
    bne t1, t3, fail

    csrrci t1, mstatus, 8
    li t3, 0x8
    bne t1, t3, fail
    csrr t1, mstatus
    bne t1, zero, fail

    li t0, 0x12345678
    csrw mcause, t0
    csrr t1, mcause
    bne t1, t0, fail

    la t0, trap_handler
    csrw mtvec, t0
    csrr t1, mtvec
    bne t1, t0, fail

    la t0, user_entry
    csrw mepc, t0
    csrr t1, mepc
    la t2, user_entry
    bne t1, t2, fail

    csrw mstatus, zero
    mret

user_entry:
user_ecall1:
    ecall
user_csr:
    csrr t0, mstatus
user_illegal:
    .word 0xffffffff
    li a0, 0xcafe
    li a7, 0
user_done:
    ecall
    j fail

trap_handler:
    csrr t0, mcause
    csrr t1, mepc
    csrr t3, mstatus
    bne t3, zero, fail

    li t2, 8
    beq t0, t2, handle_ecall
    li t2, 2
    beq t0, t2, handle_illegal
    j fail

handle_ecall:
    la t2, user_ecall1
    beq t1, t2, skip_trap
    la t2, user_done
    beq t1, t2, finish
    j fail

handle_illegal:
    la t2, user_csr
    beq t1, t2, skip_trap
    la t2, user_illegal
    beq t1, t2, skip_trap
    j fail

skip_trap:
    addi t1, t1, 4
    csrw mepc, t1
    mret

finish:
    li t2, 0xcafe
    bne a0, t2, fail
    j pass

pass:
    li t6, 0
    la a1, pass_message
    j print_result

fail:
    li t6, 1
    la a1, fail_message

print_result:
    li a0, 1
    li a2, 10
    li a7, 64
    ecall
    mv a0, t6
    li a7, 93
    ecall

    .section .rodata
pass_message:
    .asciz "PRIV PASS\n"
fail_message:
    .asciz "PRIV FAIL\n"
