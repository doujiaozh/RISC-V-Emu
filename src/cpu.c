#include "rv32i.h"
#include "jit_internal.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t sign_extend(uint32_t value, unsigned int bits)
{
    uint32_t mask = UINT32_C(1) << (bits - 1u);
    return (value ^ mask) - mask;
}

static uint32_t shift_right_arithmetic(uint32_t value, uint32_t amount)
{
    if (amount == 0u) {
        return value;
    }
    if ((value & UINT32_C(0x80000000)) == 0u) {
        return value >> amount;
    }
    return (value >> amount) | (UINT32_MAX << (32u - amount));
}

static uint32_t get_register(const Rv32Cpu *cpu, uint32_t index)
{
    if (index == 0u) {
        return 0u;
    }
    return cpu->x[index];
}

static void set_register(Rv32Cpu *cpu, uint32_t index, uint32_t value)
{
    if (index != 0u) {
        cpu->x[index] = value;
    }
}

static Rv32Status set_fault(Rv32Cpu *cpu, const char *format, ...)
{
    va_list args;

    if (cpu == NULL) {
        return RV32_STATUS_FAULT;
    }

    va_start(args, format);
    (void)vsnprintf(cpu->error, sizeof(cpu->error), format, args);
    va_end(args);
    return RV32_STATUS_FAULT;
}

static Rv32Status trap_to_machine(Rv32Cpu *cpu, uint32_t cause, uint32_t epc,
                                  uint32_t tval, int interrupt)
{
    uint32_t status = cpu->mstatus;
    uint32_t previous_mode = (uint32_t)cpu->mode;
    uint32_t target = cpu->mtvec & ~UINT32_C(0x3);

    status = (status & ~RV32_MSTATUS_MPP) | (previous_mode << RV32_MSTATUS_MPP_SHIFT);
    if ((status & RV32_MSTATUS_MIE) != 0u) {
        status |= RV32_MSTATUS_MPIE;
    } else {
        status &= ~RV32_MSTATUS_MPIE;
    }
    status &= ~RV32_MSTATUS_MIE;
    cpu->mstatus = status & RV32_MSTATUS_WRITABLE;
    cpu->mepc = epc & ~UINT32_C(0x3);
    cpu->mcause = cause | (interrupt ? RV32_MCAUSE_INTERRUPT : 0u);
    cpu->mtval = tval;
    cpu->mode = RV32_MODE_M;
    if (interrupt && (cpu->mtvec & UINT32_C(0x3)) == 1u) {
        target += 4u * (cause & UINT32_C(0x1f));
    }
    cpu->pc = target;
    cpu->reservation_valid = 0;
    cpu->traps += 1u;

    if (cpu->trace) {
        (void)fprintf(stderr, "trap M cause=0x%08" PRIx32 " epc=0x%08" PRIx32
                              " tval=0x%08" PRIx32 "\n",
                      cpu->mcause, epc, tval);
    }

    return RV32_STATUS_OK;
}

static Rv32Status trap_to_supervisor(Rv32Cpu *cpu, uint32_t cause, uint32_t epc,
                                     uint32_t tval, int interrupt)
{
    uint32_t status = cpu->mstatus;
    uint32_t target = cpu->stvec & ~UINT32_C(0x3);

    if (cpu->mode == RV32_MODE_S) {
        status |= RV32_MSTATUS_SPP;
    } else {
        status &= ~RV32_MSTATUS_SPP;
    }
    if ((status & RV32_MSTATUS_SIE) != 0u) {
        status |= RV32_MSTATUS_SPIE;
    } else {
        status &= ~RV32_MSTATUS_SPIE;
    }
    status &= ~RV32_MSTATUS_SIE;
    cpu->mstatus = status & RV32_MSTATUS_WRITABLE;
    cpu->sepc = epc & ~UINT32_C(0x3);
    cpu->scause = cause | (interrupt ? RV32_MCAUSE_INTERRUPT : 0u);
    cpu->stval = tval;
    cpu->mode = RV32_MODE_S;
    if (interrupt && (cpu->stvec & UINT32_C(0x3)) == 1u) {
        target += 4u * (cause & UINT32_C(0x1f));
    }
    cpu->pc = target;
    cpu->reservation_valid = 0;
    cpu->traps += 1u;

    if (cpu->trace) {
        (void)fprintf(stderr, "trap S cause=0x%08" PRIx32 " epc=0x%08" PRIx32
                              " tval=0x%08" PRIx32 "\n",
                      cpu->scause, epc, tval);
    }

    return RV32_STATUS_OK;
}

static Rv32Status raise_trap_full(Rv32Cpu *cpu, uint32_t cause, uint32_t epc,
                                  uint32_t tval, int interrupt)
{
    uint32_t delegation = interrupt ? cpu->mideleg : cpu->medeleg;

    if (cpu->mode != RV32_MODE_M &&
        (delegation & (UINT32_C(1) << (cause & UINT32_C(0x1f)))) != 0u) {
        return trap_to_supervisor(cpu, cause, epc, tval, interrupt);
    }
    return trap_to_machine(cpu, cause, epc, tval, interrupt);
}

static Rv32Status raise_trap_tval(Rv32Cpu *cpu, uint32_t cause, uint32_t epc,
                                  uint32_t tval)
{
    return raise_trap_full(cpu, cause, epc, tval, 0);
}

static Rv32Status raise_trap(Rv32Cpu *cpu, uint32_t cause, uint32_t epc)
{
    return raise_trap_full(cpu, cause, epc, 0u, 0);
}

static Rv32Status raise_interrupt(Rv32Cpu *cpu, uint32_t cause)
{
    return raise_trap_full(cpu, cause, cpu->pc, 0u, 1);
}

static Rv32Status illegal_instruction(Rv32Cpu *cpu, uint32_t current_pc)
{
    return raise_trap(cpu, RV32_CAUSE_ILLEGAL_INSTRUCTION, current_pc);
}

static void invalidate_reservation(Rv32Cpu *cpu, uint64_t address, uint32_t size)
{
    uint64_t store_start;
    uint64_t store_end;
    uint64_t reserved_start;
    uint64_t reserved_end;

    if (!cpu->reservation_valid) {
        return;
    }

    store_start = address;
    store_end = store_start + (uint64_t)size;
    reserved_start = cpu->reservation_address;
    reserved_end = reserved_start + UINT64_C(4);

    if (store_start < reserved_end && reserved_start < store_end) {
        cpu->reservation_valid = 0;
    }
}

typedef enum {
    RV32_ACCESS_FETCH = 0,
    RV32_ACCESS_LOAD = 1,
    RV32_ACCESS_STORE = 2
} Rv32AccessType;

typedef enum {
    RV32_TRANSLATE_OK = 0,
    RV32_TRANSLATE_PAGE_FAULT = 1,
    RV32_TRANSLATE_ACCESS_FAULT = 2
} Rv32TranslateStatus;

#define RV32_PTE_V 0x001u
#define RV32_PTE_R 0x002u
#define RV32_PTE_W 0x004u
#define RV32_PTE_X 0x008u
#define RV32_PTE_U 0x010u
#define RV32_PTE_G 0x020u
#define RV32_PTE_A 0x040u
#define RV32_PTE_D 0x080u

static int address_in_range(uint64_t address, uint64_t base, uint64_t size)
{
    return address >= base && address - base < size;
}

static int ram_read8(Rv32Cpu *cpu, uint64_t address, uint8_t *value)
{
    if (address > (uint64_t)UINT32_MAX) {
        return -1;
    }
    return rv32_memory_read8(&cpu->memory, (uint32_t)address, value);
}

static int ram_read16(Rv32Cpu *cpu, uint64_t address, uint16_t *value)
{
    if (address > (uint64_t)UINT32_MAX) {
        return -1;
    }
    return rv32_memory_read16(&cpu->memory, (uint32_t)address, value);
}

static int ram_read32(Rv32Cpu *cpu, uint64_t address, uint32_t *value)
{
    if (address > (uint64_t)UINT32_MAX) {
        return -1;
    }
    return rv32_memory_read32(&cpu->memory, (uint32_t)address, value);
}

static int ram_write8(Rv32Cpu *cpu, uint64_t address, uint8_t value)
{
    if (address > (uint64_t)UINT32_MAX) {
        return -1;
    }
    if (rv32_cpu_address_is_code(cpu, (uint32_t)address) != 0) {
        rv32_cpu_invalidate_jit(cpu);
    }
    return rv32_memory_write8(&cpu->memory, (uint32_t)address, value);
}

static int ram_write16(Rv32Cpu *cpu, uint64_t address, uint16_t value)
{
    if (address > (uint64_t)UINT32_MAX) {
        return -1;
    }
    if (rv32_cpu_address_is_code(cpu, (uint32_t)address) != 0) {
        rv32_cpu_invalidate_jit(cpu);
    }
    return rv32_memory_write16(&cpu->memory, (uint32_t)address, value);
}

static int ram_write32(Rv32Cpu *cpu, uint64_t address, uint32_t value)
{
    if (address > (uint64_t)UINT32_MAX) {
        return -1;
    }
    if (rv32_cpu_address_is_code(cpu, (uint32_t)address) != 0) {
        rv32_cpu_invalidate_jit(cpu);
    }
    return rv32_memory_write32(&cpu->memory, (uint32_t)address, value);
}

static int uart_has_input(const Rv32Cpu *cpu)
{
    return cpu->uart_input_offset < cpu->uart_input_length;
}

static int uart_read(Rv32Cpu *cpu, uint64_t address, uint32_t size, uint32_t *value)
{
    uint64_t offset = address - RV32_UART_BASE;

    if (size != 1u) {
        *value = 0u;
        return 0;
    }

    switch (offset) {
    case 0u:
        if (uart_has_input(cpu)) {
            *value = cpu->uart_input[cpu->uart_input_offset];
            cpu->uart_input_offset += 1u;
        } else {
            *value = 0u;
        }
        return 0;
    case 2u:
        if (uart_has_input(cpu) || cpu->uart_tx_pending != 0) {
            *value = UINT32_C(0x01);
        } else {
            *value = UINT32_C(0x00);
        }
        cpu->uart_tx_pending = 0;
        return 0;
    case 5u:
        *value = uart_has_input(cpu) ? UINT32_C(0x61) : UINT32_C(0x60);
        return 0;
    default:
        *value = 0u;
        return 0;
    }
}

static int uart_write(Rv32Cpu *cpu, uint64_t address, uint32_t size, uint32_t value)
{
    uint64_t offset = address - RV32_UART_BASE;

    if (size != 1u) {
        return 0;
    }

    switch (offset) {
    case 0u:
        if (fputc((int)(value & UINT32_C(0xff)), stdout) == EOF) {
            return -1;
        }
        (void)fflush(stdout);
        if ((cpu->uart_ier & UINT32_C(0x02)) != 0u) {
            cpu->uart_tx_pending = 1;
        }
        return 0;
    case 1u:
        cpu->uart_ier = (uint8_t)(value & UINT32_C(0xff));
        if ((cpu->uart_ier & UINT32_C(0x02)) == 0u) {
            cpu->uart_tx_pending = 0;
        }
        return 0;
    case 2u:
        return 0;
    case 3u:
        cpu->uart_lcr = (uint8_t)(value & UINT32_C(0xff));
        return 0;
    default:
        return 0;
    }
}

static int clint_read32(const Rv32Cpu *cpu, uint64_t address, uint32_t *value)
{
    uint64_t offset = address - RV32_CLINT_BASE;

    switch (offset) {
    case 0x4000u:
        *value = (uint32_t)(cpu->mtimecmp & UINT64_C(0xffffffff));
        return 0;
    case 0x4004u:
        *value = (uint32_t)(cpu->mtimecmp >> 32);
        return 0;
    case 0xbff8u:
        *value = (uint32_t)(cpu->mtime & UINT64_C(0xffffffff));
        return 0;
    case 0xbffcu:
        *value = (uint32_t)(cpu->mtime >> 32);
        return 0;
    default:
        *value = 0u;
        return 0;
    }
}

static int clint_write32(Rv32Cpu *cpu, uint64_t address, uint32_t value)
{
    uint64_t offset = address - RV32_CLINT_BASE;

    switch (offset) {
    case 0x4000u:
        cpu->mtimecmp = (cpu->mtimecmp & UINT64_C(0xffffffff00000000)) | (uint64_t)value;
        return 0;
    case 0x4004u:
        cpu->mtimecmp = (cpu->mtimecmp & UINT64_C(0x00000000ffffffff)) |
                        ((uint64_t)value << 32);
        return 0;
    case 0xbff8u:
        cpu->mtime = (cpu->mtime & UINT64_C(0xffffffff00000000)) | (uint64_t)value;
        return 0;
    case 0xbffcu:
        cpu->mtime = (cpu->mtime & UINT64_C(0x00000000ffffffff)) |
                     ((uint64_t)value << 32);
        return 0;
    default:
        return 0;
    }
}

static uint32_t plic_claim_irq(Rv32Cpu *cpu)
{
    uint32_t bits = cpu->plic_pending & cpu->plic_enable;
    uint32_t best = 0u;
    uint32_t best_priority = 0u;
    int index;

    for (index = 1; index < 32; index += 1) {
        uint32_t candidate = UINT32_C(1) << index;

        if ((bits & candidate) == 0u) {
            continue;
        }
        if (cpu->plic_priority[index] > best_priority) {
            best_priority = cpu->plic_priority[index];
            best = (uint32_t)index;
        }
    }
    if (best != 0u && best_priority > cpu->plic_threshold) {
        cpu->plic_pending &= ~(UINT32_C(1) << best);
        return best;
    }
    return 0u;
}

static int plic_read32(Rv32Cpu *cpu, uint64_t address, uint32_t *value)
{
    uint64_t offset = address - RV32_PLIC_BASE;

    if (offset < 0x1000u) {
        uint32_t index = (uint32_t)(offset / 4u);
        *value = index < 32u ? cpu->plic_priority[index] : 0u;
        return 0;
    }
    if (offset < 0x2000u) {
        uint32_t word = (uint32_t)((offset - 0x1000u) / 4u);
        *value = word == 0u ? cpu->plic_pending : 0u;
        return 0;
    }
    if (offset < 0x200000u) {
        uint64_t sub = (offset - 0x2000u) % UINT64_C(0x80);
        *value = sub == 0u ? cpu->plic_enable : 0u;
        return 0;
    }
    if (offset < 0x400000u) {
        uint64_t sub = (offset - 0x200000u) % UINT64_C(0x1000);
        if (sub == 0u) {
            *value = cpu->plic_threshold;
            return 0;
        }
        if (sub == 4u) {
            *value = plic_claim_irq(cpu);
            return 0;
        }
        *value = 0u;
        return 0;
    }
    *value = 0u;
    return 0;
}

static int plic_write32(Rv32Cpu *cpu, uint64_t address, uint32_t value)
{
    uint64_t offset = address - RV32_PLIC_BASE;

    if (offset < 0x1000u) {
        uint32_t index = (uint32_t)(offset / 4u);
        if (index < 32u) {
            cpu->plic_priority[index] = value & UINT32_C(0x7);
        }
        return 0;
    }
    if (offset >= 0x2000u && offset < 0x200000u) {
        if ((offset - 0x2000u) % UINT64_C(0x80) == 0u) {
            cpu->plic_enable = value;
        }
        return 0;
    }
    if (offset >= 0x200000u && offset < 0x400000u) {
        if ((offset - 0x200000u) % UINT64_C(0x1000) == 0u) {
            cpu->plic_threshold = value & UINT32_C(0x7);
        }
        return 0;
    }
    return 0;
}

static int virtio_read32(Rv32Cpu *cpu, uint64_t address, uint32_t *value)
{
    uint64_t offset = address - RV32_VIRTIO_BASE;

    switch (offset) {
    case 0x000u:
        *value = UINT32_C(0x74726976);
        return 0;
    case 0x004u:
        *value = 2u;
        return 0;
    case 0x008u:
        *value = 2u;
        return 0;
    case 0x00cu:
        *value = UINT32_C(0x554d4551);
        return 0;
    case 0x010u:
        *value = UINT32_C(1) << 9;
        return 0;
    case 0x034u:
        *value = 8u;
        return 0;
    case 0x044u:
        *value = cpu->virtio_queue_ready;
        return 0;
    case 0x060u:
        *value = cpu->virtio_isr;
        return 0;
    case 0x070u:
        *value = cpu->virtio_status;
        return 0;
    case 0x080u:
        *value = cpu->virtio_desc;
        return 0;
    case 0x090u:
        *value = cpu->virtio_avail;
        return 0;
    case 0x0a0u:
        *value = cpu->virtio_used;
        return 0;
    default:
        *value = 0u;
        return 0;
    }
}

static int virtio_read_desc(Rv32Cpu *cpu, uint32_t index, uint32_t *address,
                            uint32_t *length, uint32_t *flags, uint32_t *next)
{
    uint64_t base = (uint64_t)cpu->virtio_desc + (uint64_t)index * 16u;
    uint32_t address_low = 0u;
    uint32_t address_high = 0u;
    uint16_t short_flags = 0u;
    uint16_t short_next = 0u;

    if (ram_read32(cpu, base, &address_low) != 0 ||
        ram_read32(cpu, base + 4u, &address_high) != 0 ||
        ram_read32(cpu, base + 8u, length) != 0 ||
        ram_read16(cpu, base + 12u, &short_flags) != 0 ||
        ram_read16(cpu, base + 14u, &short_next) != 0) {
        return -1;
    }

    (void)address_high;
    *address = address_low;
    *flags = short_flags;
    *next = short_next;
    return 0;
}

static void virtio_complete_requests(Rv32Cpu *cpu)
{
    uint16_t avail_idx = 0u;
    uint16_t used_idx = 0u;
    int guard = 0;

    if (cpu->virtio_queue_ready == 0u || cpu->virtio_avail == 0u ||
        cpu->virtio_used == 0u || cpu->virtio_desc == 0u) {
        return;
    }
    if (ram_read16(cpu, (uint64_t)cpu->virtio_avail + 2u, &avail_idx) != 0) {
        return;
    }
    if (ram_read16(cpu, (uint64_t)cpu->virtio_used + 2u, &used_idx) != 0) {
        return;
    }

    while (cpu->virtio_last_avail != (uint32_t)avail_idx && guard < 16) {
        uint32_t ring_slot = cpu->virtio_last_avail % 8u;
        uint16_t head_index = 0u;
        uint32_t head;
        uint32_t desc_address = 0u;
        uint32_t desc_length = 0u;
        uint32_t desc_flags = 0u;
        uint32_t desc_next = 0u;
        uint32_t request_address;
        uint32_t request_type = 0u;
        uint32_t request_sector = 0u;
        uint32_t data_address = 0u;
        uint32_t data_length = 0u;
        uint32_t status_address = 0u;
        uint32_t used_slot;
        uint32_t byte_index;

        if (ram_read16(cpu, (uint64_t)cpu->virtio_avail + 4u + (uint64_t)ring_slot * 2u,
                       &head_index) != 0) {
            return;
        }
        head = head_index;

        if (virtio_read_desc(cpu, head, &desc_address, &desc_length, &desc_flags,
                             &desc_next) != 0) {
            return;
        }
        request_address = desc_address;

        if (virtio_read_desc(cpu, desc_next & UINT32_C(0xffff), &data_address, &data_length,
                             &desc_flags, &desc_next) != 0) {
            return;
        }
        if (virtio_read_desc(cpu, desc_next & UINT32_C(0xffff), &status_address,
                             &desc_length, &desc_flags, &desc_next) != 0) {
            return;
        }

        if (ram_read32(cpu, request_address, &request_type) == 0 &&
            ram_read32(cpu, request_address + 8u, &request_sector) == 0) {
            if (request_type == 0u) {
                uint64_t source = (uint64_t)request_sector * 512u;

                for (byte_index = 0u; byte_index < data_length; byte_index += 1u) {
                    uint8_t byte = 0u;

                    if (source + byte_index >= RV32_DISK_SIZE) {
                        break;
                    }
                    if (rv32_memory_read8(&cpu->memory,
                                          (uint32_t)(RV32_DISK_BASE + source + byte_index),
                                          &byte) != 0) {
                        break;
                    }
                    if (ram_write8(cpu, (uint64_t)data_address + byte_index, byte) != 0) {
                        break;
                    }
                }
            } else if (request_type == 1u) {
                uint64_t target = (uint64_t)request_sector * 512u;

                for (byte_index = 0u; byte_index < data_length; byte_index += 1u) {
                    uint8_t byte = 0u;

                    if (target + byte_index >= RV32_DISK_SIZE) {
                        break;
                    }
                    if (ram_read8(cpu, (uint64_t)data_address + byte_index, &byte) != 0) {
                        break;
                    }
                    (void)rv32_memory_write8(&cpu->memory,
                                             (uint32_t)(RV32_DISK_BASE + target + byte_index),
                                             byte);
                }
            }
        }

        (void)ram_write8(cpu, status_address, 0u);

        used_slot = (uint32_t)used_idx % 8u;
        (void)ram_write32(cpu, (uint64_t)cpu->virtio_used + 4u + (uint64_t)used_slot * 8u,
                          head);
        (void)ram_write32(cpu,
                          (uint64_t)cpu->virtio_used + 4u + (uint64_t)used_slot * 8u + 4u,
                          data_length);
        used_idx = (uint16_t)(used_idx + 1u);
        (void)ram_write16(cpu, (uint64_t)cpu->virtio_used + 2u, used_idx);

        cpu->virtio_last_avail += 1u;
        cpu->virtio_isr |= 1u;
        cpu->uart_tx_pending = 0;
        cpu->plic_pending |= UINT32_C(1) << RV32_VIRTIO_IRQ;
        guard += 1;
    }
}

static int virtio_write32(Rv32Cpu *cpu, uint64_t address, uint32_t value)
{
    uint64_t offset = address - RV32_VIRTIO_BASE;

    switch (offset) {
    case 0x030u:
        cpu->virtio_queue_sel = value;
        return 0;
    case 0x038u:
        cpu->virtio_queue_num = value;
        return 0;
    case 0x044u:
        cpu->virtio_queue_ready = value & 1u;
        return 0;
    case 0x050u:
        virtio_complete_requests(cpu);
        return 0;
    case 0x064u:
        cpu->virtio_isr &= ~value;
        return 0;
    case 0x070u:
        cpu->virtio_status = value;
        if ((value & UINT32_C(0x40)) != 0u) {
            cpu->virtio_last_avail = 0u;
        }
        return 0;
    case 0x080u:
        cpu->virtio_desc = value;
        return 0;
    case 0x090u:
        cpu->virtio_avail = value;
        return 0;
    case 0x0a0u:
        cpu->virtio_used = value;
        return 0;
    default:
        return 0;
    }
}

static int read_physical8(Rv32Cpu *cpu, uint64_t address, uint8_t *value)
{
    uint32_t word = 0u;

    if (address_in_range(address, RV32_UART_BASE, RV32_UART_SIZE)) {
        if (uart_read(cpu, address, 1u, &word) != 0) {
            return -1;
        }
        *value = (uint8_t)word;
        return 0;
    }
    if (address_in_range(address, RV32_CLINT_BASE, UINT64_C(0x10000))) {
        uint64_t aligned = address & ~UINT64_C(0x3);
        uint32_t shift = (uint32_t)(address & UINT64_C(0x3)) * 8u;
        if (clint_read32(cpu, aligned, &word) != 0) {
            return -1;
        }
        *value = (uint8_t)(word >> shift);
        return 0;
    }
    if (address_in_range(address, RV32_PLIC_BASE, RV32_PLIC_SIZE)) {
        if (plic_read32(cpu, address & ~UINT64_C(0x3), &word) != 0) {
            return -1;
        }
        *value = (uint8_t)word;
        return 0;
    }
    if (address_in_range(address, RV32_VIRTIO_BASE, RV32_VIRTIO_SIZE)) {
        if (virtio_read32(cpu, address & ~UINT64_C(0x3), &word) != 0) {
            return -1;
        }
        *value = (uint8_t)word;
        return 0;
    }
    return ram_read8(cpu, address, value);
}

static int read_physical16(Rv32Cpu *cpu, uint64_t address, uint16_t *value)
{
    uint32_t word = 0u;

    if (address_in_range(address, RV32_UART_BASE, RV32_UART_SIZE)) {
        if (uart_read(cpu, address, 2u, &word) != 0) {
            return -1;
        }
        *value = (uint16_t)word;
        return 0;
    }
    if (address_in_range(address, RV32_CLINT_BASE, UINT64_C(0x10000))) {
        uint64_t aligned = address & ~UINT64_C(0x3);
        uint32_t shift = (uint32_t)(address & UINT64_C(0x3)) * 8u;
        if (clint_read32(cpu, aligned, &word) != 0) {
            return -1;
        }
        *value = (uint16_t)(word >> shift);
        return 0;
    }
    if (address_in_range(address, RV32_PLIC_BASE, RV32_PLIC_SIZE)) {
        if (plic_read32(cpu, address & ~UINT64_C(0x3), &word) != 0) {
            return -1;
        }
        *value = (uint16_t)word;
        return 0;
    }
    if (address_in_range(address, RV32_VIRTIO_BASE, RV32_VIRTIO_SIZE)) {
        if (virtio_read32(cpu, address & ~UINT64_C(0x3), &word) != 0) {
            return -1;
        }
        *value = (uint16_t)word;
        return 0;
    }
    return ram_read16(cpu, address, value);
}

static int read_physical32(Rv32Cpu *cpu, uint64_t address, uint32_t *value)
{
    if (address_in_range(address, RV32_UART_BASE, RV32_UART_SIZE)) {
        return uart_read(cpu, address, 4u, value);
    }
    if (address_in_range(address, RV32_CLINT_BASE, UINT64_C(0x10000))) {
        return clint_read32(cpu, address, value);
    }
    if (address_in_range(address, RV32_PLIC_BASE, RV32_PLIC_SIZE)) {
        return plic_read32(cpu, address, value);
    }
    if (address_in_range(address, RV32_VIRTIO_BASE, RV32_VIRTIO_SIZE)) {
        return virtio_read32(cpu, address, value);
    }
    return ram_read32(cpu, address, value);
}

static int write_physical8(Rv32Cpu *cpu, uint64_t address, uint8_t value)
{
    uint32_t word = 0u;

    if (address_in_range(address, RV32_UART_BASE, RV32_UART_SIZE)) {
        return uart_write(cpu, address, 1u, (uint32_t)value);
    }
    if (address_in_range(address, RV32_CLINT_BASE, UINT64_C(0x10000))) {
        uint64_t aligned = address & ~UINT64_C(0x3);
        uint32_t shift = (uint32_t)(address & UINT64_C(0x3)) * 8u;
        uint32_t mask = UINT32_C(0xff) << shift;
        if (clint_read32(cpu, aligned, &word) != 0) {
            return -1;
        }
        word = (word & ~mask) | ((uint32_t)value << shift);
        return clint_write32(cpu, aligned, word);
    }
    if (address_in_range(address, RV32_PLIC_BASE, RV32_PLIC_SIZE)) {
        return plic_write32(cpu, address, (uint32_t)value);
    }
    if (address_in_range(address, RV32_VIRTIO_BASE, RV32_VIRTIO_SIZE)) {
        return virtio_write32(cpu, address, (uint32_t)value);
    }
    return ram_write8(cpu, address, value);
}

static int write_physical16(Rv32Cpu *cpu, uint64_t address, uint16_t value)
{
    uint32_t word = 0u;

    if (address_in_range(address, RV32_UART_BASE, RV32_UART_SIZE)) {
        return 0;
    }
    if (address_in_range(address, RV32_CLINT_BASE, UINT64_C(0x10000))) {
        uint64_t aligned = address & ~UINT64_C(0x3);
        uint32_t shift = (uint32_t)(address & UINT64_C(0x3)) * 8u;
        uint32_t mask = UINT32_C(0xffff) << shift;
        if (clint_read32(cpu, aligned, &word) != 0) {
            return -1;
        }
        word = (word & ~mask) | ((uint32_t)value << shift);
        return clint_write32(cpu, aligned, word);
    }
    if (address_in_range(address, RV32_PLIC_BASE, RV32_PLIC_SIZE)) {
        return plic_write32(cpu, address, (uint32_t)value);
    }
    if (address_in_range(address, RV32_VIRTIO_BASE, RV32_VIRTIO_SIZE)) {
        return virtio_write32(cpu, address, (uint32_t)value);
    }
    return ram_write16(cpu, address, value);
}

static int write_physical32(Rv32Cpu *cpu, uint64_t address, uint32_t value)
{
    if (address_in_range(address, RV32_UART_BASE, RV32_UART_SIZE)) {
        return uart_write(cpu, address, 4u, value);
    }
    if (address_in_range(address, RV32_CLINT_BASE, UINT64_C(0x10000))) {
        return clint_write32(cpu, address, value);
    }
    if (address_in_range(address, RV32_PLIC_BASE, RV32_PLIC_SIZE)) {
        return plic_write32(cpu, address, value);
    }
    if (address_in_range(address, RV32_VIRTIO_BASE, RV32_VIRTIO_SIZE)) {
        return virtio_write32(cpu, address, value);
    }
    return ram_write32(cpu, address, value);
}

static void update_timer_interrupt(Rv32Cpu *cpu)
{
    if (cpu->mtime >= cpu->mtimecmp) {
        cpu->mip |= RV32_MIP_MTIP;
    } else {
        cpu->mip &= ~RV32_MIP_MTIP;
    }
    if (cpu->mtime >= (uint64_t)cpu->stimecmp) {
        cpu->mip |= RV32_MIP_STIP;
    } else {
        cpu->mip &= ~RV32_MIP_STIP;
    }

    if (uart_has_input(cpu) || cpu->uart_tx_pending != 0) {
        cpu->plic_pending |= UINT32_C(1) << RV32_UART_IRQ;
    } else {
        cpu->plic_pending &= ~(UINT32_C(1) << RV32_UART_IRQ);
    }

    if ((cpu->plic_pending & cpu->plic_enable) != 0u) {
        cpu->mip |= RV32_MIP_SEIP;
        cpu->sip |= RV32_MIP_SEIP;
    } else {
        cpu->mip &= ~RV32_MIP_SEIP;
        cpu->sip &= ~RV32_MIP_SEIP;
    }
}

static int interrupt_pending(const Rv32Cpu *cpu);

void rv32_cpu_tick_devices(Rv32Cpu *cpu)
{
    if (cpu == NULL) {
        return;
    }
    update_timer_interrupt(cpu);
}

void rv32_cpu_invalidate_reservation(Rv32Cpu *cpu, uint64_t address, uint32_t size)
{
    if (cpu == NULL) {
        return;
    }
    invalidate_reservation(cpu, address, size);
}

int rv32_cpu_pending_interrupt(const Rv32Cpu *cpu)
{
    if (cpu == NULL) {
        return -1;
    }
    return interrupt_pending(cpu);
}

int rv32_cpu_raise_interrupt(Rv32Cpu *cpu, uint32_t cause)
{
    if (cpu == NULL) {
        return (int)RV32_STATUS_FAULT;
    }
    return (int)raise_interrupt(cpu, cause);
}

static int interrupt_pending(const Rv32Cpu *cpu){
    uint32_t pending = cpu->mie & cpu->mip;

    if ((pending & RV32_MIE_MTIE) != 0u) {
        if (cpu->mode != RV32_MODE_M || (cpu->mstatus & RV32_MSTATUS_MIE) != 0u) {
            return RV32_IRQ_M_TIMER;
        }
    }

    if ((pending & RV32_MIE_STIE) != 0u && (cpu->mideleg & RV32_MIE_STIE) != 0u) {
        if (cpu->mode == RV32_MODE_U ||
            (cpu->mode == RV32_MODE_S && (cpu->mstatus & RV32_MSTATUS_SIE) != 0u)) {
            return RV32_IRQ_S_TIMER;
        }
    }

    if ((pending & RV32_MIE_SEIE) != 0u && (cpu->mideleg & RV32_MIE_SEIE) != 0u) {
        if (cpu->mode == RV32_MODE_U ||
            (cpu->mode == RV32_MODE_S && (cpu->mstatus & RV32_MSTATUS_SIE) != 0u)) {
            return RV32_IRQ_S_EXT;
        }
    }

    return -1;
}

static int sv32_leaf_permitted(const Rv32Cpu *cpu, uint32_t pte, Rv32AccessType access)
{
    int user_page = (pte & RV32_PTE_U) != 0u;

    if (cpu->mode == RV32_MODE_U) {
        if (!user_page) {
            return 0;
        }
    } else if (user_page && access != RV32_ACCESS_FETCH &&
               (cpu->mstatus & RV32_MSTATUS_SUM) == 0u) {
        return 0;
    }

    switch (access) {
    case RV32_ACCESS_FETCH:
        return (pte & RV32_PTE_X) != 0u;
    case RV32_ACCESS_LOAD:
        return (pte & RV32_PTE_R) != 0u;
    default:
        return (pte & RV32_PTE_W) != 0u;
    }
}

static Rv32TranslateStatus sv32_update_flags(Rv32Cpu *cpu, uint64_t pte_address,
                                             uint32_t pte, Rv32AccessType access)
{
    uint32_t updated = pte;

    if ((updated & RV32_PTE_A) == 0u) {
        updated |= RV32_PTE_A;
    }
    if (access == RV32_ACCESS_STORE && (updated & RV32_PTE_D) == 0u) {
        updated |= RV32_PTE_D;
    }
    if (updated != pte && ram_write32(cpu, pte_address, updated) != 0) {
        return RV32_TRANSLATE_ACCESS_FAULT;
    }
    return RV32_TRANSLATE_OK;
}

static Rv32TranslateStatus translate_address(Rv32Cpu *cpu, uint32_t virtual_address,
                                              Rv32AccessType access,
                                              uint64_t *physical_address)
{
    uint32_t vpn1;
    uint32_t vpn0;
    uint32_t offset;
    uint64_t table;
    uint64_t pte_address;
    uint32_t pte;
    uint32_t ppn;
    int step;

    if ((cpu->satp & RV32_SATP_MODE) == 0u || cpu->mode == RV32_MODE_M) {
        *physical_address = (uint64_t)virtual_address;
        return RV32_TRANSLATE_OK;
    }

    vpn1 = (virtual_address >> 22) & UINT32_C(0x3ff);
    vpn0 = (virtual_address >> 12) & UINT32_C(0x3ff);
    offset = virtual_address & UINT32_C(0xfff);
    table = ((uint64_t)(cpu->satp & UINT32_C(0x3fffff))) << 12;

    for (step = 1; step >= 0; step -= 1) {
        uint32_t index = step == 1 ? vpn1 : vpn0;

        pte_address = table + (uint64_t)index * 4u;
        if (ram_read32(cpu, pte_address, &pte) != 0) {
            return RV32_TRANSLATE_ACCESS_FAULT;
        }
        if ((pte & RV32_PTE_V) == 0u) {
            return RV32_TRANSLATE_PAGE_FAULT;
        }
        if ((pte & RV32_PTE_R) == 0u && (pte & RV32_PTE_W) != 0u) {
            return RV32_TRANSLATE_PAGE_FAULT;
        }

        if ((pte & (RV32_PTE_R | RV32_PTE_X)) != 0u) {
            Rv32TranslateStatus status;

            if (!sv32_leaf_permitted(cpu, pte, access)) {
                return RV32_TRANSLATE_PAGE_FAULT;
            }
            status = sv32_update_flags(cpu, pte_address, pte, access);
            if (status != RV32_TRANSLATE_OK) {
                return status;
            }

            ppn = (pte >> 10) & UINT32_C(0x3fffff);
            if (step == 1) {
                if ((ppn & UINT32_C(0x3ff)) != 0u) {
                    return RV32_TRANSLATE_PAGE_FAULT;
                }
                *physical_address = ((uint64_t)ppn << 12) |
                                    ((uint64_t)vpn0 << 12) | (uint64_t)offset;
            } else {
                *physical_address = ((uint64_t)ppn << 12) | (uint64_t)offset;
            }
            return RV32_TRANSLATE_OK;
        }

        if (step == 0) {
            return RV32_TRANSLATE_PAGE_FAULT;
        }
        table = ((uint64_t)((pte >> 10) & UINT32_C(0x3fffff))) << 12;
    }

    return RV32_TRANSLATE_PAGE_FAULT;
}

static int translate_or_trap(Rv32Cpu *cpu, uint32_t current_pc,
                             uint32_t virtual_address, Rv32AccessType access,
                             uint64_t *physical_address)
{
    Rv32TranslateStatus status = translate_address(cpu, virtual_address, access,
                                                   physical_address);
    uint32_t page_cause;
    uint32_t access_cause;

    if (status == RV32_TRANSLATE_OK) {
        return 0;
    }

    if (access == RV32_ACCESS_FETCH) {
        page_cause = RV32_CAUSE_INST_PAGE_FAULT;
        access_cause = RV32_CAUSE_INST_ACCESS;
    } else if (access == RV32_ACCESS_LOAD) {
        page_cause = RV32_CAUSE_LOAD_PAGE_FAULT;
        access_cause = RV32_CAUSE_LOAD_ACCESS;
    } else {
        page_cause = RV32_CAUSE_STORE_PAGE_FAULT;
        access_cause = RV32_CAUSE_STORE_ACCESS;
    }

    (void)raise_trap_tval(cpu,
                          status == RV32_TRANSLATE_PAGE_FAULT ? page_cause : access_cause,
                          current_pc, virtual_address);
    return 1;
}

static int csr_supported(uint32_t address)
{
    switch (address) {
    case RV32_CSR_SSTATUS:
    case RV32_CSR_SIE:
    case RV32_CSR_STVEC:
    case RV32_CSR_SSCRATCH:
    case RV32_CSR_SEPC:
    case RV32_CSR_SCAUSE:
    case RV32_CSR_STVAL:
    case RV32_CSR_SIP:
    case RV32_CSR_STIMECMP:
    case RV32_CSR_SATP:
    case RV32_CSR_MSTATUS:
    case RV32_CSR_MISA:
    case RV32_CSR_MEDELEG:
    case RV32_CSR_MIDELEG:
    case RV32_CSR_MIE:
    case RV32_CSR_MTVEC:
    case RV32_CSR_MCOUNTEREN:
    case RV32_CSR_MSCRATCH:
    case RV32_CSR_MEPC:
    case RV32_CSR_MCAUSE:
    case RV32_CSR_MTVAL:
    case RV32_CSR_MIP:
    case RV32_CSR_PMPCFG0:
    case RV32_CSR_PMPADDR0:
    case RV32_CSR_TIME:
    case RV32_CSR_MHARTID:
        return 1;
    default:
        return 0;
    }
}

static int csr_read(Rv32Cpu *cpu, uint32_t address, uint32_t *value)
{
    switch (address) {
    case RV32_CSR_SSTATUS:
        *value = cpu->mstatus & RV32_SSTATUS_MASK;
        return 0;
    case RV32_CSR_SIE:
        *value = cpu->sie;
        return 0;
    case RV32_CSR_STVEC:
        *value = cpu->stvec;
        return 0;
    case RV32_CSR_SSCRATCH:
        *value = cpu->sscratch;
        return 0;
    case RV32_CSR_SEPC:
        *value = cpu->sepc;
        return 0;
    case RV32_CSR_SCAUSE:
        *value = cpu->scause;
        return 0;
    case RV32_CSR_STVAL:
        *value = cpu->stval;
        return 0;
    case RV32_CSR_SIP:
        *value = cpu->sip;
        return 0;
    case RV32_CSR_STIMECMP:
        *value = cpu->stimecmp;
        return 0;
    case RV32_CSR_SATP:
        *value = cpu->satp;
        return 0;
    case RV32_CSR_MSTATUS:
        *value = cpu->mstatus;
        return 0;
    case RV32_CSR_MISA:
        *value = UINT32_C(0x40141103);
        return 0;
    case RV32_CSR_MEDELEG:
        *value = cpu->medeleg;
        return 0;
    case RV32_CSR_MIDELEG:
        *value = cpu->mideleg;
        return 0;
    case RV32_CSR_MIE:
        *value = cpu->mie;
        return 0;
    case RV32_CSR_MTVEC:
        *value = cpu->mtvec;
        return 0;
    case RV32_CSR_MCOUNTEREN:
        *value = cpu->mcounteren;
        return 0;
    case RV32_CSR_MSCRATCH:
        *value = cpu->mscratch;
        return 0;
    case RV32_CSR_MEPC:
        *value = cpu->mepc;
        return 0;
    case RV32_CSR_MCAUSE:
        *value = cpu->mcause;
        return 0;
    case RV32_CSR_MTVAL:
        *value = cpu->mtval;
        return 0;
    case RV32_CSR_MIP:
        *value = cpu->mip;
        return 0;
    case RV32_CSR_PMPCFG0:
        *value = cpu->pmpcfg0;
        return 0;
    case RV32_CSR_PMPADDR0:
        *value = cpu->pmpaddr0;
        return 0;
    case RV32_CSR_TIME:
        *value = (uint32_t)cpu->mtime;
        return 0;
    case RV32_CSR_MHARTID:
        *value = 0u;
        return 0;
    default:
        return -1;
    }
}

static int csr_write(Rv32Cpu *cpu, uint32_t address, uint32_t value)
{
    switch (address) {
    case RV32_CSR_SSTATUS:
        cpu->mstatus = (cpu->mstatus & ~RV32_SSTATUS_MASK) |
                       (value & RV32_SSTATUS_MASK);
        return 0;
    case RV32_CSR_SIE:
        cpu->sie = value;
        cpu->mie = (cpu->mie & ~cpu->mideleg) | (value & cpu->mideleg);
        return 0;
    case RV32_CSR_STVEC: {
        uint32_t base = value & ~UINT32_C(0x3);
        uint32_t mode = value & UINT32_C(0x3);
        if (mode > 1u) {
            mode = 0u;
        }
        cpu->stvec = base | mode;
        return 0;
    }
    case RV32_CSR_SSCRATCH:
        cpu->sscratch = value;
        return 0;
    case RV32_CSR_SEPC:
        cpu->sepc = value & ~UINT32_C(0x1);
        return 0;
    case RV32_CSR_SCAUSE:
        cpu->scause = value;
        return 0;
    case RV32_CSR_STVAL:
        cpu->stval = value;
        return 0;
    case RV32_CSR_SIP:
        cpu->sip = value & ~(RV32_MIP_STIP | RV32_MIP_SEIP);
        return 0;
    case RV32_CSR_STIMECMP:
        cpu->stimecmp = value;
        update_timer_interrupt(cpu);
        return 0;
    case RV32_CSR_SATP:
        cpu->satp = value & UINT32_C(0x803fffff);
        return 0;
    case RV32_CSR_MSTATUS: {
        uint32_t mpp = value & RV32_MSTATUS_MPP;
        if (mpp == (UINT32_C(2) << RV32_MSTATUS_MPP_SHIFT)) {
            value &= ~RV32_MSTATUS_MPP;
        }
        cpu->mstatus = value & RV32_MSTATUS_WRITABLE;
        return 0;
    }
    case RV32_CSR_MEDELEG:
        cpu->medeleg = value;
        return 0;
    case RV32_CSR_MIDELEG:
        cpu->mideleg = value;
        return 0;
    case RV32_CSR_MIE:
        cpu->mie = value;
        return 0;
    case RV32_CSR_MTVEC: {
        uint32_t base = value & ~UINT32_C(0x3);
        uint32_t mode = value & UINT32_C(0x3);
        if (mode > 1u) {
            mode = 0u;
        }
        cpu->mtvec = base | mode;
        return 0;
    }
    case RV32_CSR_MCOUNTEREN:
        cpu->mcounteren = value;
        return 0;
    case RV32_CSR_MSCRATCH:
        cpu->mscratch = value;
        return 0;
    case RV32_CSR_MEPC:
        cpu->mepc = value & ~UINT32_C(0x1);
        return 0;
    case RV32_CSR_MCAUSE:
        cpu->mcause = value;
        return 0;
    case RV32_CSR_MTVAL:
        cpu->mtval = value;
        return 0;
    case RV32_CSR_MIP:
        cpu->mip = value & ~(RV32_MIP_MTIP | RV32_MIP_STIP | RV32_MIP_SEIP);
        update_timer_interrupt(cpu);
        return 0;
    case RV32_CSR_PMPCFG0:
        cpu->pmpcfg0 = value;
        return 0;
    case RV32_CSR_PMPADDR0:
        cpu->pmpaddr0 = value;
        return 0;
    case RV32_CSR_TIME:
    case RV32_CSR_MHARTID:
    case RV32_CSR_MISA:
        return 0;
    default:
        return -1;
    }
}

static Rv32Status execute_csr(Rv32Cpu *cpu, uint32_t current_pc, uint32_t instruction)
{
    uint32_t csr = instruction >> 20;
    uint32_t rd = (instruction >> 7) & UINT32_C(0x1f);
    uint32_t funct3 = (instruction >> 12) & UINT32_C(0x7);
    uint32_t rs1 = (instruction >> 15) & UINT32_C(0x1f);
    uint32_t source;
    uint32_t old_value = 0u;
    uint32_t new_value;
    int write;

    if (((csr >> 8) & UINT32_C(0x3)) > (uint32_t)cpu->mode) {
        return illegal_instruction(cpu, current_pc);
    }
    if (!csr_supported(csr)) {
        return illegal_instruction(cpu, current_pc);
    }

    if ((funct3 & UINT32_C(0x4)) != 0u) {
        source = rs1;
    } else {
        source = get_register(cpu, rs1);
    }

    switch (funct3 & UINT32_C(0x3)) {
    case 1u:
        write = 1;
        break;
    case 2u:
    case 3u:
        write = source != 0u;
        break;
    default:
        return illegal_instruction(cpu, current_pc);
    }

    if (write && (((csr >> 10) & UINT32_C(0x3)) == UINT32_C(0x3))) {
        return illegal_instruction(cpu, current_pc);
    }
    if (csr_read(cpu, csr, &old_value) != 0) {
        return illegal_instruction(cpu, current_pc);
    }

    if (write) {
        switch (funct3 & UINT32_C(0x3)) {
        case 1u:
            new_value = source;
            break;
        case 2u:
            new_value = old_value | source;
            break;
        default:
            new_value = old_value & ~source;
            break;
        }
        if (csr_write(cpu, csr, new_value) != 0) {
            return illegal_instruction(cpu, current_pc);
        }
    }

    set_register(cpu, rd, old_value);
    cpu->pc = current_pc + 4u;
    return RV32_STATUS_OK;
}

static Rv32Status do_mret(Rv32Cpu *cpu, uint32_t current_pc)
{
    uint32_t status;
    uint32_t next_mode;

    if (cpu->mode != RV32_MODE_M) {
        return illegal_instruction(cpu, current_pc);
    }
    if ((cpu->mepc & UINT32_C(0x3)) != 0u) {
        return raise_trap(cpu, RV32_CAUSE_INST_MISALIGNED, cpu->mepc);
    }

    status = cpu->mstatus;
    next_mode = (status & RV32_MSTATUS_MPP) >> RV32_MSTATUS_MPP_SHIFT;
    if ((status & RV32_MSTATUS_MPIE) != 0u) {
        status |= RV32_MSTATUS_MIE;
    } else {
        status &= ~RV32_MSTATUS_MIE;
    }
    status |= RV32_MSTATUS_MPIE;
    status &= ~RV32_MSTATUS_MPP;
    cpu->mstatus = status & RV32_MSTATUS_WRITABLE;
    if (next_mode == (uint32_t)RV32_MODE_M) {
        cpu->mode = RV32_MODE_M;
    } else if (next_mode == (uint32_t)RV32_MODE_S) {
        cpu->mode = RV32_MODE_S;
    } else {
        cpu->mode = RV32_MODE_U;
    }
    cpu->pc = cpu->mepc;
    cpu->reservation_valid = 0;
    return RV32_STATUS_OK;
}

static Rv32Status do_sret(Rv32Cpu *cpu, uint32_t current_pc)
{
    uint32_t status;
    int to_user;

    if (cpu->mode == RV32_MODE_U) {
        return illegal_instruction(cpu, current_pc);
    }
    if ((cpu->sepc & UINT32_C(0x3)) != 0u) {
        return raise_trap(cpu, RV32_CAUSE_INST_MISALIGNED, cpu->sepc);
    }

    status = cpu->mstatus;
    to_user = (status & RV32_MSTATUS_SPP) == 0u;
    if ((status & RV32_MSTATUS_SPIE) != 0u) {
        status |= RV32_MSTATUS_SIE;
    } else {
        status &= ~RV32_MSTATUS_SIE;
    }
    status |= RV32_MSTATUS_SPIE;
    status &= ~RV32_MSTATUS_SPP;
    cpu->mstatus = status & RV32_MSTATUS_WRITABLE;
    cpu->mode = to_user ? RV32_MODE_U : RV32_MODE_S;
    cpu->pc = cpu->sepc;
    cpu->reservation_valid = 0;
    return RV32_STATUS_OK;
}

static Rv32Status do_wfi(Rv32Cpu *cpu)
{
    cpu->mtime += 8u;
    update_timer_interrupt(cpu);
    return RV32_STATUS_OK;
}

static Rv32Status do_ecall(Rv32Cpu *cpu)
{
    uint32_t number = get_register(cpu, 17u);

    switch (number) {
    case 1u: {
        uint32_t character = get_register(cpu, 10u) & UINT32_C(0xff);
        if (fputc((int)character, stdout) == EOF) {
            return set_fault(cpu, "failed to write character to stdout");
        }
        (void)fflush(stdout);
        set_register(cpu, 10u, 1u);
        return RV32_STATUS_OK;
    }
    case 64u: {
        uint32_t descriptor = get_register(cpu, 10u);
        uint32_t address = get_register(cpu, 11u);
        uint32_t length = get_register(cpu, 12u);
        uint32_t index;
        FILE *stream;

        if (descriptor == 1u) {
            stream = stdout;
        } else if (descriptor == 2u) {
            stream = stderr;
        } else {
            return set_fault(cpu, "unsupported write descriptor %" PRIu32, descriptor);
        }

        for (index = 0u; index < length; index += 1u) {
            uint8_t byte = 0u;
            if (rv32_memory_read8(&cpu->memory, address + index, &byte) != 0) {
                return set_fault(cpu, "write buffer fault at address 0x%08" PRIx32,
                                 address + index);
            }
            if (fputc((int)byte, stream) == EOF) {
                return set_fault(cpu, "failed to write to descriptor %" PRIu32, descriptor);
            }
        }
        (void)fflush(stream);
        set_register(cpu, 10u, length);
        return RV32_STATUS_OK;
    }
    case 93u:
        cpu->halted = 1;
        cpu->exit_code = (int)(get_register(cpu, 10u) & UINT32_C(0xff));
        return RV32_STATUS_HALT;
    default:
        return set_fault(cpu, "unsupported ecall number %" PRIu32, number);
    }
}

static uint32_t execute_m_operation(uint32_t funct3, uint32_t lhs, uint32_t rhs)
{
    switch (funct3) {
    case 0u:
        return lhs * rhs;
    case 1u: {
        uint64_t product = (uint64_t)(int64_t)(int32_t)lhs *
                           (uint64_t)(int64_t)(int32_t)rhs;
        return (uint32_t)(product >> 32);
    }
    case 2u: {
        uint64_t product = (uint64_t)(int64_t)(int32_t)lhs * (uint64_t)rhs;
        return (uint32_t)(product >> 32);
    }
    case 3u: {
        uint64_t product = (uint64_t)lhs * (uint64_t)rhs;
        return (uint32_t)(product >> 32);
    }
    case 4u:
        if (rhs == 0u) {
            return UINT32_MAX;
        }
        if (lhs == UINT32_C(0x80000000) && rhs == UINT32_MAX) {
            return UINT32_C(0x80000000);
        }
        return (uint32_t)((int32_t)lhs / (int32_t)rhs);
    case 5u:
        if (rhs == 0u) {
            return UINT32_MAX;
        }
        return lhs / rhs;
    case 6u:
        if (rhs == 0u) {
            return lhs;
        }
        if (lhs == UINT32_C(0x80000000) && rhs == UINT32_MAX) {
            return 0u;
        }
        return (uint32_t)((int32_t)lhs % (int32_t)rhs);
    default:
        if (rhs == 0u) {
            return lhs;
        }
        return lhs % rhs;
    }
}

static Rv32Status execute_atomic(Rv32Cpu *cpu, uint32_t current_pc,
                                 uint32_t instruction, uint32_t funct3,
                                 uint32_t rd, uint32_t rs1, uint32_t rs2)
{
    uint32_t funct5 = (instruction >> 27) & UINT32_C(0x1f);
    uint32_t address = get_register(cpu, rs1);
    uint64_t physical = 0u;

    if (funct3 != 2u) {
        return illegal_instruction(cpu, current_pc);
    }

    if (funct5 == 2u) {
        uint32_t value = 0u;

        if (rs2 != 0u) {
            return illegal_instruction(cpu, current_pc);
        }
        if ((address & UINT32_C(0x3)) != 0u) {
            return raise_trap(cpu, RV32_CAUSE_LOAD_MISALIGNED, current_pc);
        }
        if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_LOAD,
                              &physical) != 0) {
            return RV32_STATUS_OK;
        }
        if (read_physical32(cpu, physical, &value) != 0) {
            return raise_trap(cpu, RV32_CAUSE_LOAD_ACCESS, current_pc);
        }
        set_register(cpu, rd, value);
        cpu->reservation_valid = 1;
        cpu->reservation_address = physical;
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }

    if (funct5 == 3u) {
        int success;

        if ((address & UINT32_C(0x3)) != 0u) {
            return raise_trap(cpu, RV32_CAUSE_STORE_MISALIGNED, current_pc);
        }
        if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_STORE,
                              &physical) != 0) {
            return RV32_STATUS_OK;
        }
        success = cpu->reservation_valid && physical == cpu->reservation_address;
        cpu->reservation_valid = 0;
        if (success) {
            if (write_physical32(cpu, physical, get_register(cpu, rs2)) != 0) {
                return raise_trap(cpu, RV32_CAUSE_STORE_ACCESS, current_pc);
            }
            set_register(cpu, rd, 0u);
        } else {
            set_register(cpu, rd, 1u);
        }
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }

    if (funct5 == 1u) {
        uint32_t old_value = 0u;

        if ((address & UINT32_C(0x3)) != 0u) {
            return raise_trap(cpu, RV32_CAUSE_STORE_MISALIGNED, current_pc);
        }
        if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_STORE,
                              &physical) != 0) {
            return RV32_STATUS_OK;
        }
        if (read_physical32(cpu, physical, &old_value) != 0) {
            return raise_trap(cpu, RV32_CAUSE_LOAD_ACCESS, current_pc);
        }
        if (write_physical32(cpu, physical, get_register(cpu, rs2)) != 0) {
            return raise_trap(cpu, RV32_CAUSE_STORE_ACCESS, current_pc);
        }
        invalidate_reservation(cpu, physical, 4u);
        set_register(cpu, rd, old_value);
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }

    return illegal_instruction(cpu, current_pc);
}

static Rv32Status execute_instruction(Rv32Cpu *cpu, uint32_t current_pc,
                                      uint32_t instruction)
{
    uint32_t opcode = instruction & UINT32_C(0x7f);
    uint32_t rd = (instruction >> 7) & UINT32_C(0x1f);
    uint32_t funct3 = (instruction >> 12) & UINT32_C(0x7);
    uint32_t rs1 = (instruction >> 15) & UINT32_C(0x1f);
    uint32_t rs2 = (instruction >> 20) & UINT32_C(0x1f);
    uint32_t funct7 = (instruction >> 25) & UINT32_C(0x7f);
    uint32_t imm_i = sign_extend(instruction >> 20, 12u);
    uint32_t imm_s = sign_extend(((instruction >> 25) << 5) |
                                 ((instruction >> 7) & UINT32_C(0x1f)), 12u);
    uint32_t imm_b = sign_extend(((instruction >> 31) << 12) |
                                 (((instruction >> 7) & UINT32_C(0x1)) << 11) |
                                 (((instruction >> 25) & UINT32_C(0x3f)) << 5) |
                                 (((instruction >> 8) & UINT32_C(0xf)) << 1), 13u);
    uint32_t imm_j = sign_extend(((instruction >> 31) << 20) |
                                 (((instruction >> 12) & UINT32_C(0xff)) << 12) |
                                 (((instruction >> 20) & UINT32_C(0x1)) << 11) |
                                 (((instruction >> 21) & UINT32_C(0x3ff)) << 1), 21u);
    uint32_t imm_u = instruction & UINT32_C(0xfffff000);

    switch (opcode) {
    case 0x37u:
        set_register(cpu, rd, imm_u);
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    case 0x17u:
        set_register(cpu, rd, current_pc + imm_u);
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    case 0x6fu: {
        uint32_t target = current_pc + imm_j;

        if ((target & UINT32_C(0x3)) != 0u) {
            return raise_trap(cpu, RV32_CAUSE_INST_MISALIGNED, current_pc);
        }
        set_register(cpu, rd, current_pc + 4u);
        cpu->pc = target;
        return RV32_STATUS_OK;
    }
    case 0x67u: {
        uint32_t target;

        if (funct3 != 0u) {
            return illegal_instruction(cpu, current_pc);
        }
        target = (get_register(cpu, rs1) + imm_i) & ~UINT32_C(0x1);
        if ((target & UINT32_C(0x3)) != 0u) {
            return raise_trap(cpu, RV32_CAUSE_INST_MISALIGNED, current_pc);
        }
        set_register(cpu, rd, current_pc + 4u);
        cpu->pc = target;
        return RV32_STATUS_OK;
    }
    case 0x63u: {
        uint32_t lhs = get_register(cpu, rs1);
        uint32_t rhs = get_register(cpu, rs2);
        uint32_t target = current_pc + imm_b;
        int taken = 0;

        switch (funct3) {
        case 0u:
            taken = lhs == rhs;
            break;
        case 1u:
            taken = lhs != rhs;
            break;
        case 4u:
            taken = (int32_t)lhs < (int32_t)rhs;
            break;
        case 5u:
            taken = (int32_t)lhs >= (int32_t)rhs;
            break;
        case 6u:
            taken = lhs < rhs;
            break;
        case 7u:
            taken = lhs >= rhs;
            break;
        default:
            return illegal_instruction(cpu, current_pc);
        }

        if (taken) {
            if ((target & UINT32_C(0x3)) != 0u) {
                return raise_trap(cpu, RV32_CAUSE_INST_MISALIGNED, current_pc);
            }
            cpu->pc = target;
        } else {
            cpu->pc = current_pc + 4u;
        }
        return RV32_STATUS_OK;
    }
    case 0x03u: {
        uint32_t address = get_register(cpu, rs1) + imm_i;
        uint64_t physical = 0u;
        uint8_t byte = 0u;
        uint16_t half = 0u;
        uint32_t word = 0u;

        switch (funct3) {
        case 0u:
            if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_LOAD,
                                  &physical) != 0) {
                return RV32_STATUS_OK;
            }
            if (read_physical8(cpu, physical, &byte) != 0) {
                return raise_trap(cpu, RV32_CAUSE_LOAD_ACCESS, current_pc);
            }
            set_register(cpu, rd, sign_extend((uint32_t)byte, 8u));
            break;
        case 1u:
            if ((address & UINT32_C(0x1)) != 0u) {
                return raise_trap(cpu, RV32_CAUSE_LOAD_MISALIGNED, current_pc);
            }
            if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_LOAD,
                                  &physical) != 0) {
                return RV32_STATUS_OK;
            }
            if (read_physical16(cpu, physical, &half) != 0) {
                return raise_trap(cpu, RV32_CAUSE_LOAD_ACCESS, current_pc);
            }
            set_register(cpu, rd, sign_extend((uint32_t)half, 16u));
            break;
        case 2u:
            if ((address & UINT32_C(0x3)) != 0u) {
                return raise_trap(cpu, RV32_CAUSE_LOAD_MISALIGNED, current_pc);
            }
            if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_LOAD,
                                  &physical) != 0) {
                return RV32_STATUS_OK;
            }
            if (read_physical32(cpu, physical, &word) != 0) {
                return raise_trap(cpu, RV32_CAUSE_LOAD_ACCESS, current_pc);
            }
            set_register(cpu, rd, word);
            break;
        case 4u:
            if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_LOAD,
                                  &physical) != 0) {
                return RV32_STATUS_OK;
            }
            if (read_physical8(cpu, physical, &byte) != 0) {
                return raise_trap(cpu, RV32_CAUSE_LOAD_ACCESS, current_pc);
            }
            set_register(cpu, rd, (uint32_t)byte);
            break;
        case 5u:
            if ((address & UINT32_C(0x1)) != 0u) {
                return raise_trap(cpu, RV32_CAUSE_LOAD_MISALIGNED, current_pc);
            }
            if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_LOAD,
                                  &physical) != 0) {
                return RV32_STATUS_OK;
            }
            if (read_physical16(cpu, physical, &half) != 0) {
                return raise_trap(cpu, RV32_CAUSE_LOAD_ACCESS, current_pc);
            }
            set_register(cpu, rd, (uint32_t)half);
            break;
        default:
            return illegal_instruction(cpu, current_pc);
        }
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }
    case 0x23u: {
        uint32_t address = get_register(cpu, rs1) + imm_s;
        uint64_t physical = 0u;
        uint32_t value = get_register(cpu, rs2);

        switch (funct3) {
        case 0u:
            if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_STORE,
                                  &physical) != 0) {
                return RV32_STATUS_OK;
            }
            if (write_physical8(cpu, physical, (uint8_t)(value & UINT32_C(0xff))) != 0) {
                return raise_trap(cpu, RV32_CAUSE_STORE_ACCESS, current_pc);
            }
            invalidate_reservation(cpu, physical, 1u);
            break;
        case 1u:
            if ((address & UINT32_C(0x1)) != 0u) {
                return raise_trap(cpu, RV32_CAUSE_STORE_MISALIGNED, current_pc);
            }
            if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_STORE,
                                  &physical) != 0) {
                return RV32_STATUS_OK;
            }
            if (write_physical16(cpu, physical,
                                 (uint16_t)(value & UINT32_C(0xffff))) != 0) {
                return raise_trap(cpu, RV32_CAUSE_STORE_ACCESS, current_pc);
            }
            invalidate_reservation(cpu, physical, 2u);
            break;
        case 2u:
            if ((address & UINT32_C(0x3)) != 0u) {
                return raise_trap(cpu, RV32_CAUSE_STORE_MISALIGNED, current_pc);
            }
            if (translate_or_trap(cpu, current_pc, address, RV32_ACCESS_STORE,
                                  &physical) != 0) {
                return RV32_STATUS_OK;
            }
            if (write_physical32(cpu, physical, value) != 0) {
                return raise_trap(cpu, RV32_CAUSE_STORE_ACCESS, current_pc);
            }
            invalidate_reservation(cpu, physical, 4u);
            break;
        default:
            return illegal_instruction(cpu, current_pc);
        }
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }
    case 0x2fu:
        return execute_atomic(cpu, current_pc, instruction, funct3, rd, rs1, rs2);
    case 0x13u: {
        uint32_t lhs = get_register(cpu, rs1);
        uint32_t amount = (instruction >> 20) & UINT32_C(0x1f);
        uint32_t value = 0u;

        switch (funct3) {
        case 0u:
            value = lhs + imm_i;
            break;
        case 2u:
            value = ((int32_t)lhs < (int32_t)imm_i) ? 1u : 0u;
            break;
        case 3u:
            value = (lhs < imm_i) ? 1u : 0u;
            break;
        case 4u:
            value = lhs ^ imm_i;
            break;
        case 6u:
            value = lhs | imm_i;
            break;
        case 7u:
            value = lhs & imm_i;
            break;
        case 1u:
            if (funct7 != 0u) {
                return illegal_instruction(cpu, current_pc);
            }
            value = lhs << amount;
            break;
        case 5u:
            if (funct7 == 0u) {
                value = lhs >> amount;
            } else if (funct7 == UINT32_C(0x20)) {
                value = shift_right_arithmetic(lhs, amount);
            } else {
                return illegal_instruction(cpu, current_pc);
            }
            break;
        default:
            return illegal_instruction(cpu, current_pc);
        }

        set_register(cpu, rd, value);
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }
    case 0x33u: {
        uint32_t lhs = get_register(cpu, rs1);
        uint32_t rhs = get_register(cpu, rs2);
        uint32_t amount = rhs & UINT32_C(0x1f);
        uint32_t value = 0u;

        if (funct7 == 1u) {
            value = execute_m_operation(funct3, lhs, rhs);
            set_register(cpu, rd, value);
            cpu->pc = current_pc + 4u;
            return RV32_STATUS_OK;
        }

        switch (funct3) {
        case 0u:
            if (funct7 == 0u) {
                value = lhs + rhs;
            } else if (funct7 == UINT32_C(0x20)) {
                value = lhs - rhs;
            } else {
                return illegal_instruction(cpu, current_pc);
            }
            break;
        case 1u:
            if (funct7 != 0u) {
                return illegal_instruction(cpu, current_pc);
            }
            value = lhs << amount;
            break;
        case 2u:
            if (funct7 != 0u) {
                return illegal_instruction(cpu, current_pc);
            }
            value = ((int32_t)lhs < (int32_t)rhs) ? 1u : 0u;
            break;
        case 3u:
            if (funct7 != 0u) {
                return illegal_instruction(cpu, current_pc);
            }
            value = (lhs < rhs) ? 1u : 0u;
            break;
        case 4u:
            if (funct7 != 0u) {
                return illegal_instruction(cpu, current_pc);
            }
            value = lhs ^ rhs;
            break;
        case 5u:
            if (funct7 == 0u) {
                value = lhs >> amount;
            } else if (funct7 == UINT32_C(0x20)) {
                value = shift_right_arithmetic(lhs, amount);
            } else {
                return illegal_instruction(cpu, current_pc);
            }
            break;
        case 6u:
            if (funct7 != 0u) {
                return illegal_instruction(cpu, current_pc);
            }
            value = lhs | rhs;
            break;
        case 7u:
            if (funct7 != 0u) {
                return illegal_instruction(cpu, current_pc);
            }
            value = lhs & rhs;
            break;
        default:
            return illegal_instruction(cpu, current_pc);
        }

        set_register(cpu, rd, value);
        cpu->pc = current_pc + 4u;
        return RV32_STATUS_OK;
    }
    case 0x0fu:
        if (funct3 == 0u || funct3 == 1u) {
            cpu->pc = current_pc + 4u;
            return RV32_STATUS_OK;
        }
        return illegal_instruction(cpu, current_pc);
    case 0x73u:
        if (funct3 != 0u) {
            return execute_csr(cpu, current_pc, instruction);
        }
        if (instruction == UINT32_C(0x00000073)) {
            Rv32Status status;

            if (cpu->mode == RV32_MODE_U) {
                return raise_trap(cpu, RV32_CAUSE_ECALL_U, current_pc);
            }
            if (cpu->mode == RV32_MODE_S) {
                return raise_trap(cpu, RV32_CAUSE_ECALL_S, current_pc);
            }
            status = do_ecall(cpu);
            if (status == RV32_STATUS_OK) {
                cpu->pc = current_pc + 4u;
            }
            return status;
        }
        if (instruction == UINT32_C(0x00100073)) {
            return raise_trap(cpu, RV32_CAUSE_BREAKPOINT, current_pc);
        }
        if (instruction == UINT32_C(0x30200073)) {
            return do_mret(cpu, current_pc);
        }
        if (instruction == UINT32_C(0x10200073)) {
            return do_sret(cpu, current_pc);
        }
        if (instruction == UINT32_C(0x10500073)) {
            return do_wfi(cpu);
        }
        if ((instruction & UINT32_C(0xfe007fff)) == UINT32_C(0x12000073)) {
            if (cpu->mode == RV32_MODE_U) {
                return illegal_instruction(cpu, current_pc);
            }
            cpu->pc = current_pc + 4u;
            return RV32_STATUS_OK;
        }
        return illegal_instruction(cpu, current_pc);
    default:
        return illegal_instruction(cpu, current_pc);
    }
}

int rv32_cpu_init(Rv32Cpu *cpu, size_t memory_size)
{
    if (cpu == NULL) {
        return -1;
    }

    memset(cpu, 0, sizeof(*cpu));
    if (rv32_memory_init(&cpu->memory, memory_size) != 0) {
        (void)snprintf(cpu->error, sizeof(cpu->error), "unable to allocate %lu bytes of memory",
                       (unsigned long)memory_size);
        return -1;
    }

    rv32_cpu_reset(cpu);
    return 0;
}

void rv32_cpu_destroy(Rv32Cpu *cpu)
{
    if (cpu == NULL) {
        return;
    }
    rv32_memory_destroy(&cpu->memory);
    memset(cpu->x, 0, sizeof(cpu->x));
    cpu->pc = 0u;
}

void rv32_cpu_reset(Rv32Cpu *cpu)
{
    if (cpu == NULL) {
        return;
    }

    memset(cpu->x, 0, sizeof(cpu->x));
    cpu->x[2] = RV32I_STACK_TOP;
    cpu->pc = RV32I_PROGRAM_BASE;
    cpu->instructions = 0u;
    cpu->traps = 0u;
    cpu->halted = 0;
    cpu->exit_code = 0;
    cpu->mode = RV32_MODE_M;
    cpu->mstatus = 0u;
    cpu->mtvec = 0u;
    cpu->mepc = 0u;
    cpu->mcause = 0u;
    cpu->mtval = 0u;
    cpu->medeleg = 0u;
    cpu->mideleg = 0u;
    cpu->mscratch = 0u;
    cpu->mcounteren = 0u;
    cpu->pmpcfg0 = 0u;
    cpu->pmpaddr0 = 0u;
    cpu->satp = 0u;
    cpu->sie = 0u;
    cpu->sip = 0u;
    cpu->stvec = 0u;
    cpu->sscratch = 0u;
    cpu->sepc = 0u;
    cpu->scause = 0u;
    cpu->stval = 0u;
    cpu->stimecmp = 0u;
    cpu->mie = 0u;
    cpu->mip = 0u;
    cpu->mtime = 0u;
    cpu->mtimecmp = UINT64_MAX;
    cpu->uart_lcr = 0u;
    cpu->uart_input = NULL;
    cpu->uart_input_length = 0u;
    cpu->uart_input_offset = 0u;
    cpu->plic_pending = 0u;
    cpu->plic_enable = 0u;
    cpu->plic_threshold = 0u;
    memset(cpu->plic_priority, 0, sizeof(cpu->plic_priority));
    cpu->virtio_status = 0u;
    cpu->virtio_isr = 0u;
    cpu->virtio_queue_sel = 0u;
    cpu->virtio_queue_num = 0u;
    cpu->virtio_queue_ready = 0u;
    cpu->virtio_desc = 0u;
    cpu->virtio_avail = 0u;
    cpu->virtio_used = 0u;
    cpu->virtio_last_avail = 0u;
    cpu->reservation_valid = 0;
    cpu->reservation_address = 0u;
    cpu->trace_depth = 0u;
    cpu->watch_hits = 0u;
    cpu->error[0] = '\0';
}

int rv32_cpu_map_devices(Rv32Cpu *cpu)
{
    if (cpu == NULL) {
        return -1;
    }

    if (rv32_memory_map_high(&cpu->memory, RV32_HIGH_BASE, RV32_HIGH_SIZE) != 0) {
        (void)snprintf(cpu->error, sizeof(cpu->error),
                       "unable to allocate high memory at 0x%08" PRIx32,
                       (uint32_t)RV32_HIGH_BASE);
        return -1;
    }
    if (rv32_memory_map_disk(&cpu->memory, RV32_DISK_BASE, RV32_DISK_SIZE) != 0) {
        (void)snprintf(cpu->error, sizeof(cpu->error),
                       "unable to allocate disk memory at 0x%08" PRIx32,
                       (uint32_t)RV32_DISK_BASE);
        return -1;
    }
    return 0;
}

int rv32_cpu_load_disk(Rv32Cpu *cpu, const uint8_t *image, size_t length)
{
    if (cpu == NULL || image == NULL || length == 0u) {
        return -1;
    }
    if (length > RV32_DISK_SIZE) {
        (void)snprintf(cpu->error, sizeof(cpu->error),
                       "disk image of %lu bytes exceeds %lu bytes",
                       (unsigned long)length, (unsigned long)RV32_DISK_SIZE);
        return -1;
    }
    if (rv32_memory_load(&cpu->memory, RV32_DISK_BASE, image, length) != 0) {
        (void)snprintf(cpu->error, sizeof(cpu->error), "unable to load disk image");
        return -1;
    }
    return 0;
}

void rv32_cpu_set_pc(Rv32Cpu *cpu, uint32_t pc)
{
    if (cpu != NULL) {
        cpu->pc = pc;
    }
}

void rv32_cpu_feed_uart(Rv32Cpu *cpu, uint8_t byte)
{
    uint8_t *buffer;

    if (cpu == NULL) {
        return;
    }

    buffer = (uint8_t *)realloc((void *)cpu->uart_input, cpu->uart_input_length + 1u);
    if (buffer == NULL) {
        return;
    }
    buffer[cpu->uart_input_length] = byte;
    cpu->uart_input = buffer;
    cpu->uart_input_length += 1u;
}

int rv32_cpu_load(Rv32Cpu *cpu, uint32_t address, const uint8_t *image, size_t length)
{
    if (cpu == NULL || image == NULL || length == 0u) {
        if (cpu != NULL) {
            (void)snprintf(cpu->error, sizeof(cpu->error), "empty program image");
        }
        return -1;
    }

    if (rv32_memory_load(&cpu->memory, address, image, length) != 0) {
        (void)snprintf(cpu->error, sizeof(cpu->error),
                       "program image of %lu bytes does not fit at address 0x%08" PRIx32,
                       (unsigned long)length, address);
        return -1;
    }

    if (address == RV32_HIGH_BASE) {
        cpu->x[2] = RV32_HIGH_STACK_TOP;
    }

    return 0;
}

Rv32Status rv32_cpu_interpret(Rv32Cpu *cpu)
{
    uint32_t instruction = 0u;
    uint32_t current_pc;
    uint64_t physical_pc = 0u;

    if (cpu == NULL) {
        return RV32_STATUS_FAULT;
    }
    if (cpu->halted) {
        return RV32_STATUS_HALT;
    }

    update_timer_interrupt(cpu);
    {
        int pending = interrupt_pending(cpu);

        if (pending >= 0) {
            return raise_interrupt(cpu, (uint32_t)pending);
        }
    }

    current_pc = cpu->pc;
    if ((current_pc & UINT32_C(0x3)) != 0u) {
        return raise_trap(cpu, RV32_CAUSE_INST_MISALIGNED, current_pc);
    }
    if (translate_or_trap(cpu, current_pc, current_pc, RV32_ACCESS_FETCH,
                          &physical_pc) != 0) {
        return RV32_STATUS_OK;
    }
    if (read_physical32(cpu, physical_pc, &instruction) != 0) {
        return raise_trap(cpu, RV32_CAUSE_INST_ACCESS, current_pc);
    }

    cpu->instructions += 1u;
    cpu->mtime += 1u;

    if (cpu->trace) {
        if (cpu->trace_depth < RV32_TRACE_RING) {
            cpu->trace_pc[cpu->trace_depth] = current_pc;
            cpu->trace_mode[cpu->trace_depth] = (uint8_t)cpu->mode;
            cpu->trace_depth += 1u;
        } else {
            memmove(cpu->trace_pc, cpu->trace_pc + 1,
                    (RV32_TRACE_RING - 1u) * sizeof(uint32_t));
            memmove(cpu->trace_mode, cpu->trace_mode + 1,
                    (RV32_TRACE_RING - 1u) * sizeof(uint8_t));
            cpu->trace_pc[RV32_TRACE_RING - 1u] = current_pc;
            cpu->trace_mode[RV32_TRACE_RING - 1u] = (uint8_t)cpu->mode;
        }
    }

    if (cpu->watch_address != 0u && cpu->watch_hits < RV32_WATCH_RING &&
        current_pc == cpu->watch_address) {
        cpu->watch_pcs[cpu->watch_hits] = current_pc;
        cpu->watch_values[cpu->watch_hits] = cpu->x[10];
        cpu->watch_hits += 1u;
    }

    if (cpu->probe_address != 0u && cpu->instructions == cpu->probe_step) {
        uint32_t probe_value = 0u;

        if (ram_read32(cpu, cpu->probe_address, &probe_value) == 0) {
            cpu->probe_value = probe_value;
            cpu->probe_valid = 1;
        }
    }

    return execute_instruction(cpu, current_pc, instruction);
}

Rv32Status rv32_cpu_run(Rv32Cpu *cpu, uint64_t max_steps)
{
    uint64_t start;

    if (cpu == NULL) {
        return RV32_STATUS_FAULT;
    }

    start = cpu->instructions;
    while (!cpu->halted) {
        Rv32Status status;

        if (cpu->instructions - start >= max_steps) {
            return set_fault(cpu, "step limit of %llu instructions exceeded",
                             (unsigned long long)max_steps);
        }

        status = rv32_cpu_step(cpu);
        if (status == RV32_STATUS_FAULT || status == RV32_STATUS_HALT) {
            return status;
        }
    }

    return RV32_STATUS_HALT;
}

int rv32_cpu_enable_jit(Rv32Cpu *cpu)
{
    Rv32JitHost *host;

    if (cpu == NULL) {
        return -1;
    }
    if (cpu->jit_state != NULL) {
        cpu->jit_active = 1;
        return 0;
    }

    host = rv32_jit_host_create(cpu);
    if (host == NULL) {
        cpu->jit_active = 0;
        return -1;
    }
    cpu->jit_state = host;
    cpu->jit_active = 1;
    return 0;
}

void rv32_cpu_disable_jit(Rv32Cpu *cpu)
{
    Rv32JitHost *host;

    if (cpu == NULL) {
        return;
    }
    host = (Rv32JitHost *)cpu->jit_state;
    if (host != NULL) {
        rv32_jit_host_destroy(host);
    }
    cpu->jit_state = NULL;
    cpu->jit_active = 0;
}

int rv32_cpu_address_is_code(Rv32Cpu *cpu, uint32_t address)
{
    Rv32JitHost *host;

    if (cpu == NULL || cpu->jit_state == NULL) {
        return 0;
    }
    host = (Rv32JitHost *)cpu->jit_state;
    return rv32_jit_host_covers(host, address);
}

void rv32_cpu_invalidate_jit(Rv32Cpu *cpu)
{
    Rv32JitHost *host;

    if (cpu == NULL || cpu->jit_state == NULL) {
        return;
    }
    host = (Rv32JitHost *)cpu->jit_state;
    rv32_jit_host_invalidate(host);
}

Rv32Status rv32_cpu_run_jit(Rv32Cpu *cpu, uint64_t max_steps)
{
    Rv32JitHost *host;
    uint64_t start;

    if (cpu == NULL) {
        return RV32_STATUS_FAULT;
    }
    if (cpu->jit_state == NULL && rv32_cpu_enable_jit(cpu) != 0) {
        return rv32_cpu_run(cpu, max_steps);
    }

    host = (Rv32JitHost *)cpu->jit_state;
    if (host == NULL) {
        return rv32_cpu_run(cpu, max_steps);
    }

    start = cpu->instructions;
    while (!cpu->halted) {
        Rv32Status status = RV32_STATUS_OK;
        int pending;

        if (cpu->instructions - start >= max_steps) {
            return set_fault(cpu, "step limit of %llu instructions exceeded",
                             (unsigned long long)max_steps);
        }
        pending = rv32_cpu_pending_interrupt(cpu);
        if (pending >= 0) {
            status = raise_interrupt(cpu, (uint32_t)pending);
            if (status == RV32_STATUS_HALT || status == RV32_STATUS_FAULT) {
                return status;
            }
            continue;
        }
        if (rv32_jit_host_step(host, &status) <= 0) {
            return rv32_cpu_step(cpu);
        }
        if (status == RV32_STATUS_FAULT || status == RV32_STATUS_HALT) {
            return status;
        }
    }

    return RV32_STATUS_HALT;
}

Rv32Status rv32_cpu_step(Rv32Cpu *cpu)
{
    if (cpu == NULL) {
        return RV32_STATUS_FAULT;
    }
    if (cpu->jit_active != 0 && cpu->jit_state != NULL) {
        Rv32JitHost *host = (Rv32JitHost *)cpu->jit_state;
        Rv32Status status = RV32_STATUS_OK;
        int pending = rv32_cpu_pending_interrupt(cpu);
        int stepped;

        if (pending >= 0) {
            return raise_interrupt(cpu, (uint32_t)pending);
        }
        stepped = rv32_jit_host_step(host, &status);
        if (stepped > 0) {
            return status;
        }
    }
    return rv32_cpu_interpret(cpu);
}

int rv32_cpu_translate(Rv32Cpu *cpu, uint32_t vaddr, int is_store, uint64_t *paddr)
{
    if (cpu == NULL || paddr == NULL) {
        return -1;
    }
    return (int)translate_address(cpu, vaddr,
                                  is_store != 0 ? RV32_ACCESS_STORE
                                                : RV32_ACCESS_LOAD,
                                  paddr);
}

int rv32_cpu_fetch_fault(const Rv32Cpu *cpu)
{
    if (cpu == NULL) {
        return -1;
    }
    return 0;
}

int rv32_cpu_mmio_read(Rv32Cpu *cpu, uint32_t address, uint32_t size,
                       uint32_t *value)
{
    if (cpu == NULL || value == NULL) {
        return -1;
    }
    if (size == 1u) {
        uint8_t byte = 0u;

        if (read_physical8(cpu, (uint64_t)address, &byte) != 0) {
            return -1;
        }
        *value = (uint32_t)byte;
        return 0;
    }
    if (size == 2u) {
        uint16_t half = 0u;

        if (read_physical16(cpu, (uint64_t)address, &half) != 0) {
            return -1;
        }
        *value = (uint32_t)half;
        return 0;
    }
    return read_physical32(cpu, (uint64_t)address, value);
}

int rv32_cpu_mmio_write(Rv32Cpu *cpu, uint32_t address, uint32_t size,
                        uint32_t value)
{
    if (cpu == NULL) {
        return -1;
    }
    if (size == 1u) {
        return write_physical8(cpu, (uint64_t)address, (uint8_t)(value & 0xffu));
    }
    if (size == 2u) {
        return write_physical16(cpu, (uint64_t)address, (uint16_t)(value & 0xffffu));
    }
    return write_physical32(cpu, (uint64_t)address, value);
}
