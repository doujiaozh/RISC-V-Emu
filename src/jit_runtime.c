#if defined(__linux__) && !defined(_DEFAULT_SOURCE)
#define _DEFAULT_SOURCE 1
#endif

#include "jit_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <sys/mman.h>
#include <unistd.h>
#endif

typedef uintptr_t Rv32JitEntry;

static int hash_pc(uint32_t guest_pc)
{
    uint32_t mixed = guest_pc * UINT32_C(2654435761);

    return (int)((mixed >> 8) & (RV32_JIT_ENTRY_BUCKETS - 1u));
}

static int32_t lookup_exact(const Rv32Jit *jit, uint32_t guest_pc)
{
    int32_t index = jit->entry_table[hash_pc(guest_pc)];

    while (index >= 0) {
        if (jit->blocks[index].guest_start == guest_pc) {
            return index;
        }
        index = jit->blocks[index].hash_next;
    }
    return -1;
}

static size_t align_up(size_t value, size_t alignment)
{
    return (value + alignment - 1u) & ~(alignment - 1u);
}

int rv32_jit_init(Rv32Jit *jit)
{
    size_t index;

    if (jit == NULL) {
        return -1;
    }

    memset(jit, 0, sizeof(*jit));
#ifdef _WIN32
    jit->host_base = (uintptr_t)VirtualAlloc(NULL, RV32_JIT_CACHE_BYTES,
                                             MEM_COMMIT | MEM_RESERVE,
                                             PAGE_EXECUTE_READWRITE);
    if (jit->host_base == 0u) {
        (void)snprintf(jit->message, sizeof(jit->message),
                       "VirtualAlloc failed with error %lu",
                       (unsigned long)GetLastError());
        jit->failed = 1;
        return -1;
    }
#else
    {
        void *mapped = mmap(NULL, RV32_JIT_CACHE_BYTES,
                            PROT_READ | PROT_WRITE | PROT_EXEC,
                            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

        if (mapped == MAP_FAILED) {
            (void)snprintf(jit->message, sizeof(jit->message),
                           "mmap failed with errno %d", errno);
            jit->failed = 1;
            return -1;
        }
        jit->host_base = (uintptr_t)mapped;
    }
#endif
    jit->host_size = RV32_JIT_CACHE_BYTES;
    jit->used = 0u;
    jit->block_count = 0u;
    for (index = 0u; index < RV32_JIT_ENTRY_BUCKETS; index += 1u) {
        jit->entry_table[index] = -1;
    }
    jit->enabled = 1;
    return 0;
}

void rv32_jit_destroy(Rv32Jit *jit)
{
    if (jit == NULL) {
        return;
    }
    if (jit->host_base != 0u) {
#ifdef _WIN32
        (void)VirtualFree((void *)jit->host_base, 0u, MEM_RELEASE);
#else
        (void)munmap((void *)jit->host_base, jit->host_size);
#endif
    }
    memset(jit, 0, sizeof(*jit));
}

void rv32_jit_flush(Rv32Jit *jit)
{
    size_t index;

    if (jit == NULL) {
        return;
    }
    for (index = 0u; index < RV32_JIT_ENTRY_BUCKETS; index += 1u) {
        jit->entry_table[index] = -1;
    }
    jit->block_count = 0u;
    jit->used = 0u;
    jit->flushes += 1u;
}

int rv32_jit_enable(Rv32Jit *jit, int enabled)
{
    if (jit == NULL || jit->host_base == 0u) {
        return -1;
    }
    jit->enabled = enabled != 0 ? 1 : 0;
    return 0;
}

void rv32_jit_get_stats(const Rv32Jit *jit, Rv32JitStats *stats)
{
    if (jit == NULL || stats == NULL) {
        return;
    }
    memset(stats, 0, sizeof(*stats));
    stats->blocks = (uint64_t)jit->block_count;
    stats->executions = jit->executions;
    stats->failures = jit->compile_failures;
    stats->flushes = jit->flushes;
    stats->dispatches = jit->dispatches;
    stats->chains = jit->chains;
    stats->ecalls = jit->ecalls;
    stats->code_bytes = jit->used;
    stats->capacity = jit->host_size;
}

int32_t rv32_jit_lookup(const Rv32Jit *jit, uint32_t guest_pc)
{
    return lookup_exact(jit, guest_pc);
}

void *rv32_jit_code_pointer(const Rv32Jit *jit, int32_t block_index)
{
    if (jit == NULL || block_index < 0 || (size_t)block_index >= jit->block_count) {
        return NULL;
    }
    return (void *)(jit->host_base + jit->blocks[block_index].code_offset);
}

int32_t rv32_jit_alloc_block(Rv32Jit *jit, uint32_t start, uint32_t end,
                             uint32_t count, size_t code_size, uint8_t **code_out)
{
    int32_t index;
    int32_t bucket;
    size_t offset;
    size_t needed;
    Rv32JitBlock *block;

    if (jit == NULL || code_out == NULL) {
        return -1;
    }
    if (jit->block_count >= RV32_JIT_BLOCK_LIMIT) {
        return -1;
    }

    needed = align_up(code_size, (size_t)RV32_CACHE_LINE);
    if (jit->used + needed > jit->host_size) {
        rv32_jit_flush(jit);
    }
    if (jit->used + needed > jit->host_size) {
        return -1;
    }

    index = (int32_t)jit->block_count;
    offset = jit->used;
    jit->used += needed;
    jit->block_count += 1u;

    block = &jit->blocks[index];
    memset(block, 0, sizeof(*block));
    block->guest_start = start;
    block->guest_end = end;
    block->guest_count = count;
    block->code_offset = (uint32_t)offset;
    block->code_size = (uint32_t)code_size;
    block->hash_next = -1;
    block->link_next = -1;
    block->link_prev = -1;

    bucket = hash_pc(start);
    block->hash_next = jit->entry_table[bucket];
    jit->entry_table[bucket] = index;

    *code_out = (uint8_t *)(jit->host_base + offset);
    return index;
}

int rv32_jit_compile_block(Rv32Jit *jit, Rv32JitContext *ctx, uint32_t guest_pc)
{
    static uint8_t scratch[RV32_JIT_BLOCK_MAX_CODE];
    Rv32BlockState state;
    uint8_t *code = NULL;
    int32_t index;

    if (jit == NULL || ctx == NULL) {
        return -1;
    }
    if (lookup_exact(jit, guest_pc) >= 0) {
        return 0;
    }
    if (!rv32_jit_translate_block(jit, ctx, guest_pc, scratch, sizeof(scratch), &state)) {
        if (getenv("RV32_JIT_CFTRACE") != NULL) {
            (void)fprintf(stderr,
                          "COMPILE FAIL pc=0x%08x count=%u overflow=%d stopped=%d "
                          "compressed=%d length=%llu\n",
                          guest_pc, state.count, state.emit.overflow,
                          state.stopped_early, state.compressed,
                          (unsigned long long)state.emit.length);
            (void)fflush(stderr);
        }
        jit->compile_failures += 1u;
        return -1;
    }
    if (state.count == 0u) {
        if (getenv("RV32_JIT_CFTRACE") != NULL) {
            (void)fprintf(stderr,
                          "COMPILE EMPTY pc=0x%08x stopped=%d compressed=%d\n",
                          guest_pc, state.stopped_early, state.compressed);
            (void)fflush(stderr);
        }
        jit->compile_failures += 1u;
        return -1;
    }

    index = rv32_jit_alloc_block(jit, state.start_pc, state.end_pc, state.count,
                                 state.emit.length, &code);
    if (index < 0) {
        jit->compile_failures += 1u;
        return -1;
    }

    memcpy(code, scratch, state.emit.length);
    memcpy(jit->blocks[index].insn_offset, state.insn_offset,
           sizeof(jit->blocks[index].insn_offset));
#ifdef _WIN32
    (void)FlushInstructionCache(GetCurrentProcess(), code, state.emit.length);
#else
    __builtin___clear_cache((char *)code, (char *)code + state.emit.length);
#endif
    return index;
}

int rv32_jit_execute_block(Rv32Jit *jit, Rv32JitContext *ctx)
{
    uint32_t pc;
    int32_t index;
    Rv32JitEntry entry;
    int exited;

    if (jit == NULL || ctx == NULL) {
        return -1;
    }
    ctx->exit_code = RV32_JIT_EXIT_NEXT;
    pc = ctx->pc;

    index = lookup_exact(jit, pc);
    if (index < 0) {
        index = rv32_jit_compile_block(jit, ctx, pc);
        if (index < 0) {
            ctx->exit_code = RV32_JIT_EXIT_UNSUPPORTED;
            return 0;
        }
    }

    if (getenv("RV32_JIT_TRACE") != NULL) {
        (void)fprintf(stderr,
                      "JIT ENTER: pc=0x%08x index=%d base=0x%llx off=%u size=%u count=%u\n",
                      pc, (int)index, (unsigned long long)jit->host_base,
                      jit->blocks[index].code_offset, jit->blocks[index].code_size,
                      jit->blocks[index].guest_count);
    }

    entry = (Rv32JitEntry)(uintptr_t)rv32_jit_code_pointer(jit, index);
    if (entry == 0u) {
        ctx->exit_code = RV32_JIT_EXIT_FAULT;
        return -1;
    }

    jit->active_code_offset = jit->blocks[index].code_offset;
    jit->dispatches += 1u;
    jit->blocks[index].hit_count += 1u;
    {
        uint32_t enter_pc = ctx->pc;

        exited = ((int (*)(Rv32JitContext *))entry)(ctx);
        if (getenv("RV32_JIT_TRACE") != NULL) {
            (void)fprintf(stderr,
                          "JIT EXIT: enter_pc=0x%08x exit_pc=0x%08x block_pc=0x%08x "
                          "count=%u exit_code=%u insns=%llu\n",
                          enter_pc, ctx->pc, jit->blocks[index].guest_start,
                          jit->blocks[index].guest_count, ctx->exit_code,
                          (unsigned long long)ctx->instructions);
        }
    }
    jit->executions += jit->blocks[index].guest_count;

    if (ctx->exit_code == RV32_JIT_EXIT_ECALL) {
        jit->ecalls += 1u;
    }
    if (exited != 0) {
        return 1;
    }
    return 0;
}

int rv32_jit_context_init(Rv32JitContext *ctx, uint8_t *ram, size_t ram_size)
{
    if (ctx == NULL) {
        return -1;
    }
    memset(ctx, 0, sizeof(*ctx));
    ctx->ram_base = (uint64_t)(uintptr_t)ram;
    ctx->ram_size = (uint64_t)ram_size;
    return 0;
}

int rv32_jit_host_read(Rv32JitContext *ctx, uint32_t address, uint32_t size,
                       uint32_t *value)
{
    uint32_t result = 0u;
    uint32_t index;

    if (ctx == NULL || value == NULL || size == 0u || size > 4u) {
        return -1;
    }
    for (index = 0u; index < size; index += 1u) {
        uint32_t offset;
        uint8_t byte = 0u;
        uint64_t base;
        uint64_t limit;
        const uint8_t *region = NULL;

        if (address + index < UINT32_C(0x80000000)) {
            base = ctx->ram_base;
            limit = ctx->ram_size;
            offset = address + index;
            region = (const uint8_t *)(uintptr_t)base;
        } else {
            base = ctx->high_host;
            limit = ctx->high_size;
            if ((uint64_t)(address + index) < ctx->high_guest) {
                return -1;
            }
            offset = (uint32_t)((uint64_t)(address + index) - ctx->high_guest);
            region = (const uint8_t *)(uintptr_t)base;
        }
        if (region == NULL || (uint64_t)offset >= limit) {
            return -1;
        }
        byte = region[offset];
        result |= (uint32_t)byte << (8u * index);
    }
    *value = result;
    return 0;
}

int rv32_jit_host_write(Rv32JitContext *ctx, uint32_t address, uint32_t size,
                        uint32_t value)
{
    uint32_t index;

    if (ctx == NULL || size == 0u || size > 4u) {
        return -1;
    }
    for (index = 0u; index < size; index += 1u) {
        uint32_t offset;
        uint64_t limit;
        uint8_t *region = NULL;

        if (address + index < UINT32_C(0x80000000)) {
            limit = ctx->ram_size;
            offset = address + index;
            region = (uint8_t *)(uintptr_t)ctx->ram_base;
        } else {
            limit = ctx->high_size;
            if ((uint64_t)(address + index) < ctx->high_guest) {
                return -1;
            }
            offset = (uint32_t)((uint64_t)(address + index) - ctx->high_guest);
            region = (uint8_t *)(uintptr_t)ctx->high_host;
        }
        if (region == NULL || (uint64_t)offset >= limit) {
            return -1;
        }
        region[offset] = (uint8_t)((value >> (8u * index)) & 0xffu);
    }
    return 0;
}

uint32_t rv32_jit_active_offset(const Rv32Jit *jit)
{
    if (jit == NULL) {
        return 0u;
    }
    return jit->active_code_offset;
}
