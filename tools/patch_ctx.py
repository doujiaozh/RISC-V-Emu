import io

header = "include/jit.h"
text = io.open(header, encoding="utf-8").read()

old = """#define RV32_CTX_LOOP_BUDGET 280u
#define RV32_CTX_HIGH_BIAS 288u
#define RV32_CTX_TLB 296u"""
new = """#define RV32_CTX_LOOP_BUDGET 280u
#define RV32_CTX_HIGH_BIAS 288u
#define RV32_CTX_MMIO_VALUE 296u
#define RV32_CTX_MMIO_ADDR 304u
#define RV32_CTX_MMIO_SIZE 308u
#define RV32_CTX_MMIO_STORE 312u
#define RV32_CTX_TLB 320u"""
if old not in text:
    raise SystemExit("jit.h pattern missing")
text = text.replace(old, new)

old_struct = """    uint32_t loop_budget;
    uint32_t reserved_budget;
    uint64_t high_bias;
    uint8_t tlb_data[RV32_CTX_TLB_BYTES];"""
new_struct = """    uint32_t loop_budget;
    uint32_t reserved_budget;
    uint64_t high_bias;
    uint64_t mmio_value;
    uint32_t mmio_addr;
    uint32_t mmio_size;
    uint32_t mmio_store;
    uint32_t reserved_mmio;
    uint8_t tlb_data[RV32_CTX_TLB_BYTES];"""
if old_struct not in text:
    raise SystemExit("struct pattern missing")
text = text.replace(old_struct, new_struct)

io.open(header, "w", encoding="utf-8", newline="\n").write(text)
print("context extended")
