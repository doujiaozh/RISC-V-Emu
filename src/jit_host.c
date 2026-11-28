#include "jit_internal.h"

#include <stdlib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct Rv32JitHost {
    Rv32Jit jit;
    Rv32JitContext ctx;
    Rv32Cpu *cpu;
    uint32_t last_satp;
    uint32_t jit_guest_limit;
    int pending_flush;
    uint32_t unsupported_pc;
    int unsupported_valid;
};

static void host_store(void *opaque, uint32_t address, uint32_t size)
{
    Rv32JitHost *host = (Rv32JitHost *)opaque;

    (void)address;
    (void)size;
    if (host == NULL) {
        return;
    }
    host->pending_flush = 1;
}

static void sync_to_context(Rv32JitHost *host)
{
    uint32_t index;

    for (index = 0u; index < 32u; index += 1u) {
        host->ctx.gpr[index] = host->cpu->x[index];
    }
    host->ctx.pc = host->cpu->pc;
    host->ctx.mode = (uint32_t)host->cpu->mode;
    host->ctx.instructions = host->cpu->instructions;
    host->ctx.satp = host->cpu->satp;
}

static void sync_from_context(Rv32JitHost *host)
{
    uint32_t index;

    for (index = 0u; index < 32u; index += 1u) {
        host->cpu->x[index] = host->ctx.gpr[index];
    }
    host->cpu->x[0] = 0u;
    host->cpu->pc = host->ctx.pc;
    host->cpu->mode = (Rv32Mode)host->ctx.mode;
    host->cpu->instructions = host->ctx.instructions;
    host->cpu->satp = host->ctx.satp;
}

static void host_tlb_flush(Rv32JitHost *host)
{
    memset(host->ctx.tlb_data, 0, sizeof(host->ctx.tlb_data));
}

static void host_tlb_insert(Rv32JitHost *host, uint32_t vaddr, uint32_t paddr)
{
    uint32_t vpn = (vaddr >> 12) & RV32_CTX_TLB_MASK;
    uint8_t *slot = host->ctx.tlb_data + (vpn * RV32_CTX_TLB_SHIFT);
    uint32_t tag = vaddr & UINT32_C(0xfffff000);
    uint32_t phys = paddr & UINT32_C(0xfffff000);

    memcpy(slot + 0, &tag, 4u);
    memcpy(slot + 4, &phys, 4u);
}

static void refresh_memory(Rv32JitHost *host)
{
    host->ctx.ram_base = (uint64_t)(uintptr_t)host->cpu->memory.data;
    host->ctx.ram_size = (uint64_t)host->cpu->memory.size;
    host->ctx.high_host = (uint64_t)(uintptr_t)host->cpu->memory.high;
    host->ctx.high_size = (uint64_t)host->cpu->memory.high_size;
    host->ctx.high_guest = (uint64_t)host->cpu->memory.high_base;
    host->ctx.disk_host = (uint64_t)(uintptr_t)host->cpu->memory.disk;
    host->ctx.disk_size = (uint64_t)host->cpu->memory.disk_size;
    host->ctx.disk_guest = (uint64_t)host->cpu->memory.disk_base;
    if (host->ctx.high_guest != 0u) {
        host->ctx.high_bias = host->ctx.high_host - host->ctx.high_guest;
    } else {
        host->ctx.high_bias = 0u;
    }
}

Rv32JitHost *rv32_jit_host_create(Rv32Cpu *cpu)
{
    Rv32JitHost *host;

    if (cpu == NULL) {
        return NULL;
    }
    host = (Rv32JitHost *)calloc(1u, sizeof(*host));
    if (host == NULL) {
        return NULL;
    }
    if (rv32_jit_init(&host->jit) != 0) {
        free(host);
        return NULL;
    }
    host->cpu = cpu;
    host->jit_guest_limit = 0u;
    (void)rv32_jit_context_init(&host->ctx, cpu->memory.data, cpu->memory.size);
    host->ctx.store_cb = (uint64_t)(uintptr_t)host_store;
    host->ctx.opaque = (uint64_t)(uintptr_t)host;
    refresh_memory(host);
    if (host->last_satp != host->cpu->satp) {
        host->last_satp = host->cpu->satp;
        host_tlb_flush(host);
    }
    sync_to_context(host);
    return host;
}

void rv32_jit_host_destroy(Rv32JitHost *host)
{
    if (host == NULL) {
        return;
    }
    rv32_jit_destroy(&host->jit);
    free(host);
}

Rv32Jit *rv32_jit_host_jit(Rv32JitHost *host)
{
    return host != NULL ? &host->jit : NULL;
}

void rv32_jit_host_invalidate(Rv32JitHost *host)
{
    if (host == NULL) {
        return;
    }
    host->pending_flush = 0;
    rv32_jit_flush(&host->jit);
    host->cpu->jit_invalidations += 1u;
}


int rv32_jit_host_step(Rv32JitHost *host, Rv32Status *status)
{
    Rv32Status local_status = RV32_STATUS_OK;
    int result;

    if (host == NULL) {
        return -1;
    }
    if (status == NULL) {
        status = &local_status;
    }

    refresh_memory(host);
    sync_to_context(host);

    if (host->unsupported_valid != 0 && host->unsupported_pc == host->ctx.pc) {
        uint32_t before = host->cpu->pc;

        *status = rv32_cpu_interpret(host->cpu);
        if (host->cpu->pc != before) {
            host->unsupported_valid = 0;
        }
        return 1;
    }

    if (getenv("RV32_JIT_PCTRACE") != NULL) {
        (void)fprintf(stderr,
                      "BLOCK pc=0x%08x blocks=%llu fail=%llu flush=%llu inval=%llu "
                      "satp=%08x\n",
                      host->ctx.pc, (unsigned long long)host->jit.block_count,
                      (unsigned long long)host->jit.compile_failures,
                      (unsigned long long)host->jit.flushes,
                      (unsigned long long)host->cpu->jit_invalidations,
                      host->ctx.satp);
        (void)fflush(stderr);
    }
    result = rv32_jit_execute_block(&host->jit, &host->ctx);
    sync_from_context(host);

    if (host->pending_flush != 0) {
        host->pending_flush = 0;
        rv32_jit_flush(&host->jit);
        host->cpu->jit_invalidations += 1u;
    }
    if (host->ctx.flags != 0u) {
        uint32_t store_addr = host->ctx.store_addr;
        size_t block_index;

        host->ctx.flags = 0u;
        for (block_index = 0u; block_index < host->jit.block_count;
             block_index += 1u) {
            const Rv32JitBlock *block = &host->jit.blocks[block_index];

            if (store_addr >= block->guest_start && store_addr < block->guest_end) {
                rv32_jit_flush(&host->jit);
                host->cpu->jit_invalidations += 1u;
                break;
            }
        }
    }

    if (host->ctx.exit_code == RV32_JIT_EXIT_UNSUPPORTED) {
        uint32_t before = host->cpu->pc;

        host->unsupported_pc = before;
        host->unsupported_valid = 1;
        *status = rv32_cpu_interpret(host->cpu);
        if (host->cpu->pc != before) {
            host->unsupported_valid = 0;
        }
        return 1;
    }

    if (result < 0) {
        return 0;
    }

    if (host->ctx.exit_code == RV32_JIT_EXIT_ECALL ||
        host->ctx.exit_code == RV32_JIT_EXIT_SYSTEM) {
        *status = rv32_cpu_interpret(host->cpu);
        return 1;
    }
    if (host->ctx.exit_code == RV32_JIT_EXIT_MMU) {
        *status = rv32_cpu_interpret(host->cpu);
        return 1;
    }
    if (host->ctx.exit_code == RV32_JIT_EXIT_MMIO) {
        *status = rv32_cpu_interpret(host->cpu);
        return 1;
    }
    if (host->ctx.exit_code == RV32_JIT_EXIT_TLB_MISS) {
        uint32_t guest_pc = host->cpu->pc;
        uint32_t instruction = 0u;
        uint32_t vaddr = 0u;
        uint32_t paddr = 0u;
        int is_load = 0;
        int is_store = 0;

        if (rv32_jit_fetch32(&host->ctx, guest_pc, &instruction) != 0) {
            *status = RV32_STATUS_FAULT;
            return 1;
        }
        if (((instruction & UINT32_C(0x7f)) == UINT32_C(0x03))) {
            uint32_t rs1 = (instruction >> 15) & UINT32_C(0x1f);
            uint32_t imm = (instruction >> 20);
            int32_t simm = (int32_t)(imm << 20) >> 20;

            vaddr = host->cpu->x[rs1] + (uint32_t)simm;
            is_load = 1;
        } else if (((instruction & UINT32_C(0x7f)) == UINT32_C(0x23))) {
            uint32_t rs1 = (instruction >> 15) & UINT32_C(0x1f);
            uint32_t imm = ((instruction >> 25) << 5) |
                           ((instruction >> 7) & UINT32_C(0x1f));
            int32_t simm = (int32_t)(imm << 20) >> 20;

            vaddr = host->cpu->x[rs1] + (uint32_t)simm;
            is_store = 1;
        } else {
            *status = rv32_cpu_interpret(host->cpu);
            return 1;
        }

        if (is_load != 0 || is_store != 0) {
            uint32_t saved_pc = host->cpu->pc;

            *status = rv32_cpu_interpret(host->cpu);
            if (*status == RV32_STATUS_OK || *status == RV32_STATUS_HALT) {
                paddr = vaddr;
                host_tlb_insert(host, vaddr, paddr);
            }
            (void)saved_pc;
        }
        return 1;
    }
    if (host->ctx.exit_code == RV32_JIT_EXIT_FAULT) {
        *status = RV32_STATUS_FAULT;
        return 1;
    }

    *status = RV32_STATUS_OK;
    return 1;
}

uint64_t rv32_jit_host_block_count(Rv32JitHost *host)
{
    if (host == NULL) {
        return 0u;
    }
    return (uint64_t)host->jit.block_count;
}

uint64_t rv32_jit_host_invalidations(Rv32JitHost *host)
{
    if (host == NULL) {
        return 0u;
    }
    return host->cpu->jit_invalidations;
}
