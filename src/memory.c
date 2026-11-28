#include "rv32i.h"

#include <stdlib.h>
#include <string.h>

static uint8_t *resolve(const Rv32Memory *memory, uint32_t address, size_t length)
{
    uint64_t start;
    uint64_t base;

    if (memory == NULL) {
        return NULL;
    }

    start = (uint64_t)address;
    if (memory->data != NULL && start < (uint64_t)memory->size &&
        (uint64_t)length <= (uint64_t)memory->size - start) {
        return memory->data + start;
    }

    if (memory->high != NULL) {
        base = (uint64_t)memory->high_base;
        if (start >= base && start - base < (uint64_t)memory->high_size &&
            (uint64_t)length <= (uint64_t)memory->high_size - (start - base)) {
            return memory->high + (start - base);
        }
    }

    if (memory->disk != NULL) {
        base = (uint64_t)memory->disk_base;
        if (start >= base && start - base < (uint64_t)memory->disk_size &&
            (uint64_t)length <= (uint64_t)memory->disk_size - (start - base)) {
            return memory->disk + (start - base);
        }
    }

    return NULL;
}

static int map_region(uint8_t **target, size_t *target_size, uint32_t *target_base,
                      uint32_t base, size_t size)
{
    if (target == NULL || target_size == NULL || target_base == NULL || size == 0u) {
        return -1;
    }
    if (*target != NULL) {
        free(*target);
    }
    *target = (uint8_t *)calloc(size, sizeof(uint8_t));
    if (*target == NULL) {
        *target_size = 0u;
        *target_base = 0u;
        return -1;
    }
    *target_size = size;
    *target_base = base;
    return 0;
}

int rv32_memory_init(Rv32Memory *memory, size_t size)
{
    if (memory == NULL || size == 0u) {
        return -1;
    }

    memset(memory, 0, sizeof(*memory));
    memory->data = (uint8_t *)calloc(size, sizeof(uint8_t));
    if (memory->data == NULL) {
        memory->size = 0u;
        return -1;
    }

    memory->size = size;
    return 0;
}

void rv32_memory_destroy(Rv32Memory *memory)
{
    if (memory == NULL) {
        return;
    }
    free(memory->data);
    free(memory->high);
    free(memory->disk);
    memset(memory, 0, sizeof(*memory));
}

int rv32_memory_map_high(Rv32Memory *memory, uint32_t base, size_t size)
{
    if (memory == NULL) {
        return -1;
    }
    return map_region(&memory->high, &memory->high_size, &memory->high_base, base, size);
}

int rv32_memory_map_disk(Rv32Memory *memory, uint32_t base, size_t size)
{
    if (memory == NULL) {
        return -1;
    }
    return map_region(&memory->disk, &memory->disk_size, &memory->disk_base, base, size);
}

int rv32_memory_load(Rv32Memory *memory, uint32_t address, const uint8_t *source, size_t length)
{
    uint8_t *destination;

    if (source == NULL || length == 0u) {
        return -1;
    }

    destination = resolve(memory, address, length);
    if (destination == NULL) {
        return -1;
    }

    memcpy(destination, source, length);
    return 0;
}

int rv32_memory_read8(const Rv32Memory *memory, uint32_t address, uint8_t *value)
{
    uint8_t *source;

    if (value == NULL) {
        return -1;
    }
    source = resolve(memory, address, 1u);
    if (source == NULL) {
        return -1;
    }
    *value = source[0];
    return 0;
}

int rv32_memory_read16(const Rv32Memory *memory, uint32_t address, uint16_t *value)
{
    uint8_t *source;

    if (value == NULL) {
        return -1;
    }
    source = resolve(memory, address, 2u);
    if (source == NULL) {
        return -1;
    }
    *value = (uint16_t)((uint16_t)source[0] | ((uint16_t)source[1] << 8));
    return 0;
}

int rv32_memory_read32(const Rv32Memory *memory, uint32_t address, uint32_t *value)
{
    uint8_t *source;

    if (value == NULL) {
        return -1;
    }
    source = resolve(memory, address, 4u);
    if (source == NULL) {
        return -1;
    }
    *value = (uint32_t)source[0] |
             ((uint32_t)source[1] << 8) |
             ((uint32_t)source[2] << 16) |
             ((uint32_t)source[3] << 24);
    return 0;
}

int rv32_memory_write8(Rv32Memory *memory, uint32_t address, uint8_t value)
{
    uint8_t *destination = resolve(memory, address, 1u);

    if (destination == NULL) {
        return -1;
    }
    destination[0] = value;
    return 0;
}

int rv32_memory_write16(Rv32Memory *memory, uint32_t address, uint16_t value)
{
    uint8_t *destination = resolve(memory, address, 2u);

    if (destination == NULL) {
        return -1;
    }
    destination[0] = (uint8_t)(value & 0xffu);
    destination[1] = (uint8_t)((value >> 8) & 0xffu);
    return 0;
}

int rv32_memory_write32(Rv32Memory *memory, uint32_t address, uint32_t value)
{
    uint8_t *destination = resolve(memory, address, 4u);

    if (destination == NULL) {
        return -1;
    }
    destination[0] = (uint8_t)(value & 0xffu);
    destination[1] = (uint8_t)((value >> 8) & 0xffu);
    destination[2] = (uint8_t)((value >> 16) & 0xffu);
    destination[3] = (uint8_t)((value >> 24) & 0xffu);
    return 0;
}
