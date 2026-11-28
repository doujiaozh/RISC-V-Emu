#include "jit.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t select_host_pointer(const Rv32JitContext *ctx, uint32_t vaddr,
                                    uint64_t *host_out)
{
    if ((uint64_t)vaddr >= ctx->high_guest && ctx->high_guest != 0u) {
        *host_out = ctx->high_bias + (uint64_t)vaddr;
    } else {
        *host_out = ctx->ram_base + (uint64_t)vaddr;
    }
    return 0u;
}

int main(void)
{
    Rv32JitContext ctx;
    uint8_t *ram;
    uint8_t *high;
    uint32_t high_base = UINT32_C(0x80000000);
    size_t high_size = 4096u;
    uint64_t host = 0u;
    int ok = 1;

    ram = (uint8_t *)calloc(65536u, 1u);
    high = (uint8_t *)calloc(high_size, 1u);
    if (ram == NULL || high == NULL) {
        free(ram);
        free(high);
        return 1;
    }

    memset(&ctx, 0, sizeof(ctx));
    ctx.ram_base = (uint64_t)(uintptr_t)ram;
    ctx.ram_size = 65536u;
    ctx.high_host = (uint64_t)(uintptr_t)high;
    ctx.high_size = (uint64_t)high_size;
    ctx.high_guest = (uint64_t)high_base;
    ctx.high_bias = ctx.high_host - ctx.high_guest;

    if (select_host_pointer(&ctx, 0x100u, &host) != 0u) {
        ok = 0;
    }
    if (host != (uint64_t)(uintptr_t)(ram + 0x100u)) {
        (void)printf("low mapping failed: 0x%llx\n", (unsigned long long)host);
        ok = 0;
    }

    if (select_host_pointer(&ctx, high_base + 0x40u, &host) != 0u) {
        ok = 0;
    }
    if (host != (uint64_t)(uintptr_t)(high + 0x40u)) {
        (void)printf("high mapping failed: 0x%llx\n", (unsigned long long)host);
        ok = 0;
    }

    if (select_host_pointer(&ctx, high_base, &host) != 0u) {
        ok = 0;
    }
    if (host != (uint64_t)(uintptr_t)high) {
        (void)printf("high base mapping failed: 0x%llx\n", (unsigned long long)host);
        ok = 0;
    }

    ram[0x100u] = 0x5au;
    if (select_host_pointer(&ctx, 0x100u, &host) != 0u) {
        ok = 0;
    }
    if (*(uint8_t *)(uintptr_t)host != 0x5au) {
        (void)printf("low readback failed\n");
        ok = 0;
    }

    high[0x40u] = 0xa5u;
    if (select_host_pointer(&ctx, high_base + 0x40u, &host) != 0u) {
        ok = 0;
    }
    if (*(uint8_t *)(uintptr_t)host != 0xa5u) {
        (void)printf("high readback failed\n");
        ok = 0;
    }

    {
        uint64_t delta = ctx.high_bias;

        if (delta != (uint64_t)(uintptr_t)high - (uint64_t)high_base) {
            (void)printf("bias computation failed\n");
            ok = 0;
        }
        if ((uint64_t)(uintptr_t)(high + 0x40u) !=
            (uint64_t)((uint64_t)high_base + 0x40u + ctx.high_bias)) {
            (void)printf("bias arithmetic failed\n");
            ok = 0;
        }
    }

    free(ram);
    free(high);

    if (ok != 0) {
        (void)printf("ADDRESS SELECT PASS\n");
        return 0;
    }
    (void)printf("ADDRESS SELECT FAIL\n");
    return 1;
}
