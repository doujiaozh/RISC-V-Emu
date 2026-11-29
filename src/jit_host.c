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
    uint32_t active_code_offset;
    uint64_t tlb_faults;
    uint64_t tlb_hits;
    int pending_flush;
    uint32_t unsupported_pc;
    int unsupported_valid;
};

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


static uint64_t host_mmio(void *opaque, uint32_t address, uint32_t size,
                          uint64_t is_store, uint64_t value)
{
    Rv32JitHost *host = (Rv32JitHost *)opaque;
    uint32_t result = 0u;

    if (host == NULL) {
        return 0u;
    }
    if (is_store != 0u) {
        value = host->ctx.mmio_value;
    }
    if (getenv("RV32_JIT_MMIOTRACE") != NULL) {
        (void)fprintf(stderr, "MMIO addr=0x%08x size=%u store=%llu value=0x%llx\n",
                      address, size, (unsigned long long)is_store,
                      (unsigned long long)value);
        (void)fflush(stderr);
    }
    if (is_store != 0u) {
        (void)rv32_cpu_mmio_write(host->cpu, address, size,
                                  (uint32_t)(value & UINT32_C(0xffffffff)));
        return 0u;
    }
    if (rv32_cpu_mmio_read(host->cpu, address, size, &result) != 0) {
        return 0u;
    }
    if (size == 1u) {
        return result & UINT32_C(0xff);
    }
    if (size == 2u) {
        return result & UINT32_C(0xffff);
    }
    return result;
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
    host->ctx.opaque = (uint64_t)(uintptr_t)host;
    host->ctx.mmio_cb = (uint64_t)(uintptr_t)host_mmio;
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



int rv32_jit_host_covers(Rv32JitHost *host, uint32_t address)
{
    size_t block_index;

    if (host == NULL) {
        return 0;
    }
    for (block_index = 0u; block_index < host->jit.block_count; block_index += 1u) {
        const Rv32JitBlock *block = &host->jit.blocks[block_index];

        if (address >= block->guest_start && address < block->guest_end) {
            return 1;
        }
    }
    return 0;
}

int rv32_jit_host_step(Rv32JitHost *host, Rv32Status *status)
{
    Rv32Status local_status = RV32_STATUS_OK;
    uint64_t instructions_before;
    int result;

    if (host == NULL) {
        return -1;
    }
    if (status == NULL) {
        status = &local_status;
    }

    refresh_memory(host);
    sync_to_context(host);
    instructions_before = host->cpu->instructions;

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
    if (getenv("RV32_JIT_REGS") != NULL && host->ctx.pc >= 0x800011d0u &&
        host->ctx.pc <= 0x800011e8u) {
        (void)fprintf(stderr,
                      "REGS pc=0x%08x a0=0x%08x a1=0x%08x a2=0x%08x a3=0x%08x "
                      "a4=0x%08x a5=0x%08x\n",
                      host->ctx.pc, host->ctx.gpr[10], host->ctx.gpr[11],
                      host->ctx.gpr[12], host->ctx.gpr[13], host->ctx.gpr[14],
                      host->ctx.gpr[15]);
        (void)fflush(stderr);
    }
    result = rv32_jit_execute_block(&host->jit, &host->ctx);
    sync_from_context(host);

    if (host->cpu->instructions > instructions_before) {
        host->cpu->mtime += host->cpu->instructions - instructions_before;
        rv32_cpu_tick_devices(host->cpu);
    }

    if (host->pending_flush != 0) {
        host->pending_flush = 0;
        rv32_jit_flush(&host->jit);
        host->cpu->jit_invalidations += 1u;
    }
    if (host->ctx.flags != 0u) {
        uint32_t store_addr = host->ctx.store_addr;
        size_t block_index;
        int matched = 0;

        host->ctx.flags = 0u;
        rv32_cpu_invalidate_reservation(host->cpu, store_addr, 4u);
        for (block_index = 0u; block_index < host->jit.block_count;
             block_index += 1u) {
            const Rv32JitBlock *block = &host->jit.blocks[block_index];

            if (store_addr >= block->guest_start && store_addr < block->guest_end) {
                matched = 1;
                break;
            }
        }
        if (matched != 0) {
            rv32_jit_flush(&host->jit);
            host->cpu->jit_invalidations += 1u;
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
        uint64_t paddr = 0u;
        int is_store = 0;
        int translated;

        if (rv32_jit_fetch32(&host->ctx, guest_pc, &instruction) != 0) {
            *status = RV32_STATUS_FAULT;
            return 1;
        }
        if ((instruction & UINT32_C(0x7f)) == UINT32_C(0x03)) {
            uint32_t rs1 = (instruction >> 15) & UINT32_C(0x1f);
            uint32_t imm = (instruction >> 20);
            int32_t simm = (int32_t)(imm << 20) >> 20;

            vaddr = host->cpu->x[rs1] + (uint32_t)simm;
        } else if ((instruction & UINT32_C(0x7f)) == UINT32_C(0x23)) {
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

        translated = rv32_cpu_translate(host->cpu, vaddr, is_store, &paddr);
        if (translated == 0) {
            host_tlb_insert(host, vaddr, (uint32_t)paddr);
            *status = RV32_STATUS_OK;
            return 1;
        }

        host->tlb_faults += 1u;
        *status = rv32_cpu_interpret(host->cpu);
        if (getenv("RV32_JIT_PAGEFAULT") != NULL) {
            (void)fprintf(stderr,
                          "TLB MISS vaddr=0x%08x pte_fault status=%d scause=0x%08x "
                          "stval=0x%08x satp=0x%08x\n",
                          vaddr, (int)translated, host->cpu->scause,
                          host->cpu->stval, host->cpu->satp);
            (void)fflush(stderr);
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
