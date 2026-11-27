#include "rv32i.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

static void print_usage(const char *program)
{
    (void)fprintf(stderr,
                  "usage: %s [--trace] [--stats] [--max-steps N] <program.bin>\n",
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

    if ((unsigned long)file_size > (unsigned long)RV32I_MEM_SIZE) {
        (void)fclose(file);
        (void)fprintf(stderr, "rv32emu: '%s' exceeds the %lu byte memory limit\n", path,
                      (unsigned long)RV32I_MEM_SIZE);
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

int main(int argc, char **argv)
{
    const char *path = NULL;
    uint64_t max_steps = RV32I_MAX_STEPS_DEFAULT;
    int trace = 0;
    int stats = 0;
    int index;
    uint8_t *image;
    size_t image_length = 0u;
    Rv32Cpu cpu;
    Rv32Status status;
    int result;

#ifdef _WIN32
    (void)_setmode(_fileno(stdout), _O_BINARY);
    (void)_setmode(_fileno(stderr), _O_BINARY);
#endif

    for (index = 1; index < argc; index += 1) {
        if (strcmp(argv[index], "--trace") == 0) {
            trace = 1;
        } else if (strcmp(argv[index], "--stats") == 0) {
            stats = 1;
        } else if (strcmp(argv[index], "--max-steps") == 0) {
            if (index + 1 >= argc || !parse_u64(argv[index + 1], &max_steps)) {
                print_usage(argv[0]);
                return 2;
            }
            index += 1;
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
        (void)fprintf(stderr, "rv32emu: %s\n", cpu.error[0] != '\0' ? cpu.error : "initialization failed");
        free(image);
        return 2;
    }

    cpu.trace = trace;
    if (rv32_cpu_load(&cpu, RV32I_PROGRAM_BASE, image, image_length) != 0) {
        (void)fprintf(stderr, "rv32emu: %s\n", cpu.error);
        rv32_cpu_destroy(&cpu);
        free(image);
        return 2;
    }

    free(image);
    status = rv32_cpu_run(&cpu, max_steps);
    if (status == RV32_STATUS_HALT) {
        result = cpu.exit_code & 0xff;
    } else {
        (void)fprintf(stderr, "rv32emu: fault at pc 0x%08" PRIx32 ": %s\n", cpu.pc,
                      cpu.error[0] != '\0' ? cpu.error : "unknown fault");
        result = 1;
    }

    if (stats) {
        (void)fprintf(stderr, "rv32emu: instructions=%llu pc=0x%08" PRIx32
                              " mode=%c traps=%llu exit=%d\n",
                      (unsigned long long)cpu.instructions, cpu.pc,
                      cpu.mode == RV32_MODE_M ? 'M' : 'U',
                      (unsigned long long)cpu.traps, cpu.exit_code);
    }

    rv32_cpu_destroy(&cpu);
    return result;
}
