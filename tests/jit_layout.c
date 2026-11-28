#include "jit.h"

#include <stddef.h>
#include <stdio.h>

int main(void)
{
    int failures = 0;

    if ((unsigned long long)offsetof(Rv32JitContext, gpr) != RV32_CTX_GPR) {
        (void)printf("MISMATCH gpr\n");
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, pc) != RV32_CTX_PC) {
        (void)printf("MISMATCH pc\n");
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, instructions) !=
        RV32_CTX_INSTRUCTIONS) {
        (void)printf("MISMATCH instructions\n");
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, ram_base) != RV32_CTX_RAM_BASE) {
        (void)printf("MISMATCH ram_base\n");
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, high_host) != RV32_CTX_HIGH_HOST) {
        (void)printf("MISMATCH high_host\n");
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, high_guest) != RV32_CTX_HIGH_GUEST) {
        (void)printf("MISMATCH high_guest\n");
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, exit_code) != RV32_CTX_EXIT) {
        (void)printf("MISMATCH exit_code\n");
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, flags) != RV32_CTX_FLAGS) {
        (void)printf("MISMATCH flags\n");
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, opaque) != RV32_CTX_OPAQUE) {
        (void)printf("MISMATCH opaque\n");
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, high_bias) !=
        RV32_CTX_HIGH_BIAS) {
        (void)printf("MISMATCH high_bias actual=%llu expected=%llu\n",
                     (unsigned long long)offsetof(Rv32JitContext, high_bias),
                     (unsigned long long)RV32_CTX_HIGH_BIAS);
        failures += 1;
    }
    if ((unsigned long long)offsetof(Rv32JitContext, tlb_data) != RV32_CTX_TLB) {
        (void)printf("MISMATCH tlb_data actual=%llu expected=%llu\n",
                     (unsigned long long)offsetof(Rv32JitContext, tlb_data),
                     (unsigned long long)RV32_CTX_TLB);
        failures += 1;
    }

    if (failures == 0) {
        (void)printf("LAYOUT PASS\n");
        return 0;
    }
    (void)printf("LAYOUT FAIL %d\n", failures);
    return 1;
}
