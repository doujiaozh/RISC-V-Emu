#ifndef RV32_JIT_H
#define RV32_JIT_H

#include <stddef.h>
#include <stdint.h>

#include "rv32i.h"

#define RV32_JIT_CACHE_BYTES ((size_t)48u * 1024u * 1024u)
#define RV32_JIT_BLOCK_MAX_INSNS 48u
#define RV32_JIT_BLOCK_MAX_CODE 32768u
#define RV32_JIT_ENTRY_BUCKETS 32768u
#define RV32_JIT_BLOCK_LIMIT 4096u

#define RV32_JIT_EXIT_NEXT 0u
#define RV32_JIT_EXIT_HALT 1u
#define RV32_JIT_EXIT_FAULT 2u
#define RV32_JIT_EXIT_UNSUPPORTED 3u
#define RV32_JIT_EXIT_ECALL 4u
#define RV32_JIT_EXIT_SYSTEM 5u
#define RV32_JIT_EXIT_MMU 6u
#define RV32_JIT_EXIT_TLB_MISS 7u
#define RV32_JIT_EXIT_MMIO 8u

#define RV32_CTX_GPR 0u
#define RV32_CTX_PC 128u
#define RV32_CTX_MODE 132u
#define RV32_CTX_INSTRUCTIONS 136u
#define RV32_CTX_REVISION 144u
#define RV32_CTX_RAM_BASE 152u
#define RV32_CTX_RAM_SIZE 160u
#define RV32_CTX_HIGH_HOST 168u
#define RV32_CTX_HIGH_SIZE 176u
#define RV32_CTX_HIGH_GUEST 184u
#define RV32_CTX_DISK_HOST 192u
#define RV32_CTX_DISK_SIZE 200u
#define RV32_CTX_DISK_GUEST 208u
#define RV32_CTX_SATP 216u
#define RV32_CTX_TLB_GENERATION 220u
#define RV32_CTX_EXIT 224u
#define RV32_CTX_FLAGS 228u
#define RV32_CTX_READ_CB 232u
#define RV32_CTX_WRITE_CB 240u
#define RV32_CTX_STORE_CB 248u
#define RV32_CTX_OPAQUE 256u
#define RV32_CTX_MMIO_CB 264u
#define RV32_CTX_STORE_ADDR 272u
#define RV32_CTX_LOOP_BUDGET 280u
#define RV32_CTX_HIGH_BIAS 288u
#define RV32_CTX_MMIO_VALUE 296u
#define RV32_CTX_MMIO_ADDR 304u
#define RV32_CTX_MMIO_SIZE 308u
#define RV32_CTX_MMIO_STORE 312u
#define RV32_CTX_TLB 320u
#define RV32_CTX_TLB_ENTRIES 256u
#define RV32_CTX_TLB_MASK 255u
#define RV32_CTX_TLB_SHIFT 4u
#define RV32_CTX_TLB_BYTES (RV32_CTX_TLB_ENTRIES * 16u)
#define RV32_CTX_SIZE (RV32_CTX_TLB + RV32_CTX_TLB_BYTES)

typedef void (*Rv32JitStoreHook)(void *opaque, uint32_t address, uint32_t size);

typedef struct Rv32JitContext {
    uint32_t gpr[32];
    uint32_t pc;
    uint32_t mode;
    uint64_t instructions;
    uint64_t revision;
    uint64_t ram_base;
    uint64_t ram_size;
    uint64_t high_host;
    uint64_t high_size;
    uint64_t high_guest;
    uint64_t disk_host;
    uint64_t disk_size;
    uint64_t disk_guest;
    uint32_t satp;
    uint32_t tlb_generation;
    uint32_t exit_code;
    uint32_t flags;
    uint64_t read_cb;
    uint64_t write_cb;
    uint64_t store_cb;
    uint64_t opaque;
    uint64_t mmio_cb;
    uint32_t store_addr;
    uint32_t reserved_store;
    uint32_t loop_budget;
    uint32_t reserved_budget;
    uint64_t high_bias;
    uint64_t mmio_value;
    uint32_t mmio_addr;
    uint32_t mmio_size;
    uint32_t mmio_store;
    uint32_t reserved_mmio;
    uint8_t tlb_data[RV32_CTX_TLB_BYTES];
} Rv32JitContext;

typedef struct {
    uint32_t guest_start;
    uint32_t guest_end;
    uint32_t guest_count;
    uint32_t code_offset;
    uint32_t code_size;
    uint32_t hit_count;
    uint32_t insn_offset[RV32_JIT_BLOCK_MAX_INSNS];
    int32_t hash_next;
    int32_t link_next;
    int32_t link_prev;
    uint32_t chain_target;
    uint8_t chain_kind;
    uint8_t direct_exit;
    uint8_t reserved[2];
} Rv32JitBlock;

typedef struct Rv32Jit {
    uintptr_t host_base;
    size_t host_size;
    size_t used;
    Rv32JitBlock blocks[RV32_JIT_BLOCK_LIMIT];
    size_t block_count;
    int32_t entry_table[RV32_JIT_ENTRY_BUCKETS];
    uint64_t executions;
    uint64_t compile_failures;
    uint64_t flushes;
    uint64_t dispatches;
    uint64_t chains;
    uint64_t ecalls;
    uint32_t active_code_offset;
    int enabled;
    int failed;
    char message[128];
} Rv32Jit;

typedef struct {
    uint64_t blocks;
    uint64_t executions;
    uint64_t failures;
    uint64_t flushes;
    uint64_t dispatches;
    uint64_t chains;
    uint64_t ecalls;
    size_t code_bytes;
    size_t capacity;
} Rv32JitStats;

int rv32_jit_init(Rv32Jit *jit);
void rv32_jit_destroy(Rv32Jit *jit);
void rv32_jit_flush(Rv32Jit *jit);
int rv32_jit_enable(Rv32Jit *jit, int enabled);
int rv32_jit_context_init(Rv32JitContext *ctx, uint8_t *ram, size_t ram_size);
int rv32_jit_execute_block(Rv32Jit *jit, Rv32JitContext *ctx);
void rv32_jit_get_stats(const Rv32Jit *jit, Rv32JitStats *stats);

#endif
