#include "rv32i.h"

#include <stdlib.h>
#include <string.h>

static int range_valid(const Rv32Memory *memory, uint32_t address, size_t length)
{
    size_t start;

    if (memory == NULL || memory->data == NULL) {
        return 0;
    }

    start = (size_t)address;
    if (start > memory->size) {
        return 0;
    }
    if (length > memory->size - start) {
        return 0;
    }
    return 1;
}

int rv32_memory_init(Rv32Memory *memory, size_t size)
{
    if (memory == NULL || size == 0u) {
        return -1;
    }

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
    memory->data = NULL;
    memory->size = 0u;
}

int rv32_memory_load(Rv32Memory *memory, uint32_t address, const uint8_t *source, size_t length)
{
    size_t start;

    if (source == NULL || length == 0u || !range_valid(memory, address, length)) {
        return -1;
    }

    start = (size_t)address;
    memcpy(memory->data + start, source, length);
    return 0;
}

int rv32_memory_read8(const Rv32Memory *memory, uint32_t address, uint8_t *value)
{
    if (value == NULL || !range_valid(memory, address, 1u)) {
        return -1;
    }
    *value = memory->data[(size_t)address];
    return 0;
}

int rv32_memory_read16(const Rv32Memory *memory, uint32_t address, uint16_t *value)
{
    if (value == NULL || !range_valid(memory, address, 2u)) {
        return -1;
    }
    *value = (uint16_t)((uint16_t)memory->data[(size_t)address] |
                        ((uint16_t)memory->data[(size_t)address + 1u] << 8));
    return 0;
}

int rv32_memory_read32(const Rv32Memory *memory, uint32_t address, uint32_t *value)
{
    if (value == NULL || !range_valid(memory, address, 4u)) {
        return -1;
    }
    *value = (uint32_t)memory->data[(size_t)address] |
             ((uint32_t)memory->data[(size_t)address + 1u] << 8) |
             ((uint32_t)memory->data[(size_t)address + 2u] << 16) |
             ((uint32_t)memory->data[(size_t)address + 3u] << 24);
    return 0;
}

int rv32_memory_write8(Rv32Memory *memory, uint32_t address, uint8_t value)
{
    if (!range_valid(memory, address, 1u)) {
        return -1;
    }
    memory->data[(size_t)address] = value;
    return 0;
}

int rv32_memory_write16(Rv32Memory *memory, uint32_t address, uint16_t value)
{
    if (!range_valid(memory, address, 2u)) {
        return -1;
    }
    memory->data[(size_t)address] = (uint8_t)(value & 0xffu);
    memory->data[(size_t)address + 1u] = (uint8_t)((value >> 8) & 0xffu);
    return 0;
}

int rv32_memory_write32(Rv32Memory *memory, uint32_t address, uint32_t value)
{
    if (!range_valid(memory, address, 4u)) {
        return -1;
    }
    memory->data[(size_t)address] = (uint8_t)(value & 0xffu);
    memory->data[(size_t)address + 1u] = (uint8_t)((value >> 8) & 0xffu);
    memory->data[(size_t)address + 2u] = (uint8_t)((value >> 16) & 0xffu);
    memory->data[(size_t)address + 3u] = (uint8_t)((value >> 24) & 0xffu);
    return 0;
}
