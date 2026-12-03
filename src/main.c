#include "rv32i.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <conio.h>
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

static void print_usage(const char *program)
{
    (void)fprintf(stderr,
                  "usage: %s [--trace] [--trace-log FILE] [--trace-skip N] "
                  "[--trace-count N] [--trace-regs] [--stats] [--boot ADDR] "
                  "[--disk FILE] [--input FILE] [--max-steps N] <program.bin>\n",
                  program);
}

static int parse_u64(const char *text, uint64_t *value)
{
    char *end = NULL;
    unsigned long long parsed;

    if (text == NULL || value == NULL || text[0] == '\0' || text[0] == '-') {
        return 0;
    }

    errno = 0;
    parsed = strtoull(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0') {
        return 0;
    }

    *value = (uint64_t)parsed;
    return 1;
}

static int parse_u32(const char *text, uint32_t *value)
{
    char *end = NULL;
    unsigned long parsed;

    if (text == NULL || value == NULL || text[0] == '\0') {
        return 0;
    }

    errno = 0;
    parsed = strtoul(text, &end, 0);
    if (errno != 0 || end == text || *end != '\0' || parsed > 0xfffffffful) {
        return 0;
    }

    *value = (uint32_t)parsed;
    return 1;
}

static uint8_t *read_binary(const char *path, size_t *length)
{
    FILE *file;
    long file_size;
    uint8_t *buffer;
    size_t read_count;
    int saved_errno;

    if (path == NULL || length == NULL) {
        return NULL;
    }

    file = fopen(path, "rb");
    if (file == NULL) {
        (void)fprintf(stderr, "rv32emu: cannot open '%s': %s\n", path, strerror(errno));
        return NULL;
    }

    if (fseek(file, 0L, SEEK_END) != 0) {
        saved_errno = errno;
        (void)fclose(file);
        (void)fprintf(stderr, "rv32emu: cannot seek '%s': %s\n", path,
                      strerror(saved_errno));
        return NULL;
    }

    file_size = ftell(file);
    if (file_size <= 0L) {
        (void)fclose(file);
        (void)fprintf(stderr, "rv32emu: '%s' is empty or has an invalid size\n", path);
        return NULL;
    }

    if (fseek(file, 0L, SEEK_SET) != 0) {
        saved_errno = errno;
        (void)fclose(file);
        (void)fprintf(stderr, "rv32emu: cannot rewind '%s': %s\n", path,
                      strerror(saved_errno));
        return NULL;
    }

    buffer = (uint8_t *)malloc((size_t)file_size);
    if (buffer == NULL) {
        (void)fclose(file);
        (void)fprintf(stderr, "rv32emu: cannot allocate %ld bytes\n", file_size);
        return NULL;
    }

    read_count = fread(buffer, sizeof(uint8_t), (size_t)file_size, file);
    if (read_count != (size_t)file_size) {
        saved_errno = ferror(file);
        (void)fclose(file);
        free(buffer);
        (void)fprintf(stderr, "rv32emu: cannot read '%s': %s\n", path,
                      saved_errno ? strerror(errno) : "unexpected end of file");
        return NULL;
    }

    if (fclose(file) != 0) {
        (void)fprintf(stderr, "rv32emu: cannot close '%s': %s\n", path, strerror(errno));
        free(buffer);
        return NULL;
    }

    *length = (size_t)file_size;
    return buffer;
}

static void poll_console_input(Rv32Cpu *cpu)
{
#ifdef _WIN32
    while (_kbhit()) {
        int key = _getch();

        if (key == 0 || key == 224) {
            (void)_getch();
            continue;
        }
        rv32_cpu_feed_uart(cpu, (uint8_t)(key & 0xff));
        if (key == '\r') {
            rv32_cpu_feed_uart(cpu, (uint8_t)'\n');
        }
    }
#else
    (void)cpu;
#endif
}

int main(int argc, char **argv)
{
    const char *path = NULL;
    const char *disk_path = NULL;
    const char *input_path = NULL;
    const char *trace_log_path = NULL;
    uint64_t max_steps = RV32I_MAX_STEPS_DEFAULT;
    uint64_t trace_skip = 0u;
    uint64_t trace_count = 0u;
    uint64_t trace_logged = 0u;
    FILE *trace_log = NULL;
    uint32_t boot_address = RV32I_PROGRAM_BASE;
    uint32_t watch_address = 0u;
    uint32_t probe_address = 0u;
    uint64_t probe_step = 0u;
    int boot_address_set = 0;
    int trace = 0;
    int trace_regs = 0;
    int stats = 0;
    int interactive = 0;
    int use_jit = 0;
    int index;
    uint8_t *image;
    size_t image_length = 0u;
    Rv32Cpu cpu;
    Rv32Status status = RV32_STATUS_OK;
    int result;

#ifdef _WIN32
    (void)_setmode(_fileno(stdout), _O_BINARY);
    (void)_setmode(_fileno(stderr), _O_BINARY);
#endif

    for (index = 1; index < argc; index += 1) {
        if (strcmp(argv[index], "--trace") == 0) {
            trace = 1;
        } else if (strcmp(argv[index], "--trace-log") == 0) {
            if (index + 1 >= argc) {
                print_usage(argv[0]);
                return 2;
            }
            trace_log_path = argv[index + 1];
            index += 1;
        } else if (strcmp(argv[index], "--trace-skip") == 0) {            if (index + 1 >= argc || !parse_u64(argv[index + 1], &trace_skip)) {
                print_usage(argv[0]);
                return 2;
            }
            index += 1;
        } else if (strcmp(argv[index], "--trace-count") == 0) {
            if (index + 1 >= argc || !parse_u64(argv[index + 1], &trace_count)) {
                print_usage(argv[0]);
                return 2;
            }
            index += 1;
        } else if (strcmp(argv[index], "--trace-regs") == 0) {
            trace_regs = 1;
        } else if (strcmp(argv[index], "--stats") == 0) {
            stats = 1;
        } else if (strcmp(argv[index], "--interactive") == 0) {
            interactive = 1;
        } else if (strcmp(argv[index], "--jit") == 0) {
            use_jit = 1;
        } else if (strcmp(argv[index], "--max-steps") == 0) {
            if (index + 1 >= argc || !parse_u64(argv[index + 1], &max_steps)) {
                print_usage(argv[0]);
                return 2;
            }
            index += 1;
        } else if (strcmp(argv[index], "--boot") == 0) {
            if (index + 1 >= argc || !parse_u32(argv[index + 1], &boot_address)) {
                print_usage(argv[0]);
                return 2;
            }
            boot_address_set = 1;
            index += 1;
        } else if (strcmp(argv[index], "--disk") == 0) {
            if (index + 1 >= argc) {
                print_usage(argv[0]);
                return 2;
            }
            disk_path = argv[index + 1];
            index += 1;
        } else if (strcmp(argv[index], "--input") == 0) {
            if (index + 1 >= argc) {
                print_usage(argv[0]);
                return 2;
            }
            input_path = argv[index + 1];
            index += 1;
        } else if (strcmp(argv[index], "--watch") == 0) {
            if (index + 1 >= argc || !parse_u32(argv[index + 1], &watch_address)) {
                print_usage(argv[0]);
                return 2;
            }
            watch_address = watch_address;
            index += 1;
        } else if (strcmp(argv[index], "--probe") == 0) {
            if (index + 2 >= argc || !parse_u32(argv[index + 1], &probe_address) ||
                !parse_u64(argv[index + 2], &probe_step)) {
                print_usage(argv[0]);
                return 2;
            }
            index += 2;
        } else if (strcmp(argv[index], "--help") == 0 || strcmp(argv[index], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (argv[index][0] == '-') {
            (void)fprintf(stderr, "rv32emu: unknown option '%s'\n", argv[index]);
            print_usage(argv[0]);
            return 2;
        } else if (path == NULL) {
            path = argv[index];
        } else {
            (void)fprintf(stderr, "rv32emu: multiple program paths supplied\n");
            print_usage(argv[0]);
            return 2;
        }
    }

    if (path == NULL) {
        print_usage(argv[0]);
        return 2;
    }

    image = read_binary(path, &image_length);
    if (image == NULL) {
        return 2;
    }

    if (rv32_cpu_init(&cpu, RV32I_MEM_SIZE) != 0) {
        (void)fprintf(stderr, "rv32emu: %s\n",
                      cpu.error[0] != '\0' ? cpu.error : "initialization failed");
        free(image);
        return 2;
    }

    if (rv32_cpu_map_devices(&cpu) != 0) {
        (void)fprintf(stderr, "rv32emu: %s\n", cpu.error);
        rv32_cpu_destroy(&cpu);
        free(image);
        return 2;
    }

    cpu.trace = trace;
    cpu.watch_address = watch_address;
    cpu.watch_end = watch_address;
    cpu.probe_address = probe_address;
    cpu.probe_step = probe_step;
    if (!boot_address_set && image_length >= 2u && image[0] == 0x7fu && image[1] == 'E') {
        boot_address = RV32_HIGH_BASE;
    }
    if (rv32_cpu_load(&cpu, boot_address, image, image_length) != 0) {
        (void)fprintf(stderr, "rv32emu: %s\n", cpu.error);
        rv32_cpu_destroy(&cpu);
        free(image);
        return 2;
    }
    free(image);

    if (boot_address_set) {
        rv32_cpu_set_pc(&cpu, boot_address);
    }

    if (disk_path != NULL) {
        size_t disk_length = 0u;
        uint8_t *disk_image = read_binary(disk_path, &disk_length);

        if (disk_image == NULL) {
            rv32_cpu_destroy(&cpu);
            return 2;
        }
        if (rv32_cpu_load_disk(&cpu, disk_image, disk_length) != 0) {
            (void)fprintf(stderr, "rv32emu: %s\n", cpu.error);
            free(disk_image);
            rv32_cpu_destroy(&cpu);
            return 2;
        }
        free(disk_image);
    }

    if (input_path != NULL) {
        size_t input_length = 0u;
        uint8_t *input_data = read_binary(input_path, &input_length);

        if (input_data == NULL) {
            rv32_cpu_destroy(&cpu);
            return 2;
        }
        cpu.uart_input = input_data;
        cpu.uart_input_length = input_length;
        cpu.uart_input_offset = 0u;
    }

    if (trace_log_path != NULL) {
        trace_log = fopen(trace_log_path, "wb");

        if (trace_log == NULL) {
            (void)fprintf(stderr, "rv32emu: cannot open trace log %s\n",
                          trace_log_path);
            rv32_cpu_destroy(&cpu);
            return 2;
        }
    }

    if (use_jit != 0) {
        if (rv32_cpu_enable_jit(&cpu) != 0) {
            (void)fprintf(stderr, "rv32emu: jit unavailable: %s\n",
                          cpu.error[0] != '\0' ? cpu.error : "code cache allocation failed");
            return 2;
        }
    }

    while (!cpu.halted) {
        uint32_t step_pc = cpu.pc;

        if (interactive) {
            poll_console_input(&cpu);
        }
        status = rv32_cpu_step(&cpu);
        if (status == RV32_STATUS_HALT || status == RV32_STATUS_FAULT) {
            if (use_jit != 0) {
                (void)fprintf(stderr, "rv32emu: jit halt trace pc=0x%08x status=%d "
                                      "insns=%llu\n", cpu.pc, (int)status,
                              (unsigned long long)cpu.instructions);
            }
            break;
        }
        if (cpu.instructions >= max_steps) {
            (void)fprintf(stderr, "rv32emu: step limit of %llu instructions exceeded\n",
                          (unsigned long long)max_steps);
            status = RV32_STATUS_FAULT;
            break;
        }
        if (trace_log != NULL && cpu.instructions > trace_skip) {
            unsigned reg;

            if (trace_count == 0u || trace_logged < trace_count) {
                (void)fprintf(trace_log, "%08" PRIx32, step_pc);
                if (trace_regs != 0) {
                    for (reg = 0u; reg < RV32I_REG_COUNT; reg += 1u) {
                        (void)fprintf(trace_log, " %08" PRIx32, cpu.x[reg]);
                    }
                }
                (void)fputc('\n', trace_log);
                trace_logged += 1u;
            }
            if (trace_count != 0u && trace_logged >= trace_count) {
                (void)fclose(trace_log);
                trace_log = NULL;
            }
        }
    }

    if (trace_log != NULL) {
        (void)fclose(trace_log);
        trace_log = NULL;
    }

    if (status == RV32_STATUS_HALT) {
        result = cpu.exit_code & 0xff;
    } else {
        (void)fprintf(stderr, "rv32emu: fault at pc 0x%08" PRIx32 ": %s\n", cpu.pc,
                      cpu.error[0] != '\0' ? cpu.error : "unknown fault");
        result = 1;
    }

    if (trace && cpu.trace_depth > 0u) {
        size_t position;

        (void)fprintf(stderr, "rv32emu: recent pcs:\n");
        for (position = 0u; position < cpu.trace_depth; position += 8u) {
            size_t index;
            size_t limit = position + 8u < cpu.trace_depth ? position + 8u
                                                          : cpu.trace_depth;
            (void)fprintf(stderr, "  ");
            for (index = position; index < limit; index += 1u) {
                (void)fprintf(stderr, "0x%08" PRIx32 ":%c ",
                              cpu.trace_pc[index],
                              cpu.trace_mode[index] == RV32_MODE_M ? 'M' :
                              (cpu.trace_mode[index] == RV32_MODE_S ? 'S' : 'U'));
            }
            (void)fprintf(stderr, "\n");
        }
    }

    if (stats) {
        (void)fprintf(stderr, "rv32emu: instructions=%llu pc=0x%08" PRIx32
                              " mode=%c traps=%llu exit=%d\n",
                      (unsigned long long)cpu.instructions, cpu.pc,
                      cpu.mode == RV32_MODE_M ? 'M' : (cpu.mode == RV32_MODE_S ? 'S' : 'U'),
                      (unsigned long long)cpu.traps, cpu.exit_code);
    }

    if (watch_address != 0u) {
        size_t position;

        (void)fprintf(stderr, "rv32emu: watch hits=%lu\n",
                      (unsigned long)cpu.watch_hits);
        for (position = 0u; position < cpu.watch_hits; position += 1u) {
            (void)fprintf(stderr, "  pc=0x%08" PRIx32 " a0=0x%08" PRIx32 "\n",
                          cpu.watch_pcs[position], cpu.watch_values[position]);
        }
    }

    if (probe_address != 0u) {
        (void)fprintf(stderr, "rv32emu: probe 0x%08" PRIx32 " at step %llu -> %s0x%08" PRIx32
                              "\n",
                      probe_address, (unsigned long long)probe_step,
                      cpu.probe_valid ? "" : "unavailable ", cpu.probe_value);
    }

    if (input_path != NULL && cpu.uart_input != NULL) {
        free((void *)cpu.uart_input);
        cpu.uart_input = NULL;
    }

    rv32_cpu_disable_jit(&cpu);
    rv32_cpu_destroy(&cpu);
    return result;
}
