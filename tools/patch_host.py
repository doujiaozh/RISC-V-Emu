import io

path = "src/jit_host.c"
text = io.open(path, encoding="utf-8").read()

old = """static uint64_t host_mmio(void *opaque, uint32_t address, uint32_t size,
                          uint64_t is_store, uint64_t value)
{
    Rv32JitHost *host = (Rv32JitHost *)opaque;
    uint32_t result = 0u;

    if (host == NULL) {
        return 0u;
    }"""

new = """static uint64_t host_mmio(void *opaque, uint32_t address, uint32_t size,
                          uint64_t is_store, uint64_t value)
{
    Rv32JitHost *host = (Rv32JitHost *)opaque;
    uint32_t result = 0u;

    if (host == NULL) {
        return 0u;
    }
    if (is_store != 0u) {
        value = host->ctx.mmio_value;
    }"""

if old not in text:
    raise SystemExit("host_mmio pattern missing")
text = text.replace(old, new)

io.open(path, "w", encoding="utf-8", newline="\n").write(text)
print("host_mmio updated")
