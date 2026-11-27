    .option norelax
    .section .text
    .globl _start
_start:
    li t0, 0x1000
    li t1, 0x801
    sw t1, 4(t0)
    li t2, 0x1400
    li t1, 0x1001
    sw t1, 0(t2)

    li t0, 0x2000
    li t1, 0xc17
    sw t1, 0(t0)

    li t0, 0x4000
    li t1, 0xdb
    sw t1, 0(t0)

    la t0, trap_handler
    csrw mtvec, t0
    li s1, 0x40000000
    la t0, user_entry
    add t0, t0, s1
    csrw mepc, t0
    li t0, 0x80000001
    csrw satp, t0
    csrr t1, satp
    bne t1, t0, fail
    csrw mstatus, zero
    mret

user_entry:
    li t0, 0x00400000
    li t1, 0xcafebabe
    sw t1, 0(t0)
    lw t2, 0(t0)
    beq t2, t1, virtual_ok
    j user_fail

virtual_ok:
    li t0, 0x00800000
user_fault:
    lw t2, 0(t0)
    j user_fail

user_fault_resume:
    li a0, 0x600d
user_final:
    ecall
    j user_fail

user_fail:
    li a0, 0xdead
    ecall
    j user_fail

trap_handler:
    csrr t0, mcause
    csrr t1, mepc
    li t2, 13
    beq t0, t2, handle_page_fault
    li t2, 8
    beq t0, t2, handle_ecall
    j fail

handle_page_fault:
    sub t1, t1, s1
    la t2, user_fault
    bne t1, t2, fail
    la t2, user_fault_resume
    add t2, t2, s1
    csrw mepc, t2
    mret

handle_ecall:
    sub t1, t1, s1
    la t2, user_final
    bne t1, t2, fail
    li t2, 0x600d
    bne a0, t2, fail

    li t0, 0x3000
    lw t1, 0(t0)
    li t2, 0xcafebabe
    bne t1, t2, fail

    li t0, 0x2000
    lw t1, 0(t0)
    andi t1, t1, 0xc0
    li t2, 0xc0
    bne t1, t2, fail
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
    .asciz "SV32 PASS\n"
fail_message:
    .asciz "SV32 FAIL\n"
