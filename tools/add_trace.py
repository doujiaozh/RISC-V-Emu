import io

path = "src/jit_host.c"
text = io.open(path, encoding="utf-8").read()

old = """    if (is_store != 0u) {
        (void)rv32_cpu_mmio_write(host->cpu, address, size,
                                  (uint32_t)(value & UINT32_C(0xffffffff)));
        return 0u;
    }"""

new = """    if (getenv("RV32_JIT_MMIOTRACE") != NULL) {
        (void)fprintf(stderr, "MMIO addr=0x%08x size=%u store=%llu value=0x%llx\\n",
                      address, size, (unsigned long long)is_store,
                      (unsigned long long)value);
        (void)fflush(stderr);
    }
    if (is_store != 0u) {
        (void)rv32_cpu_mmio_write(host->cpu, address, size,
                                  (uint32_t)(value & UINT32_C(0xffffffff)));
        return 0u;
    }"""

if old not in text:
    raise SystemExit("pattern missing")

text = text.replace(old, new)
io.open(path, "w", encoding="utf-8", newline="\n").write(text)
print("mmio trace added")
