CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -D__USE_MINGW_ANSI_STDIO=1 -Iinclude
LDFLAGS ?=
TARGET = build/rv32emu
SOURCES = src/main.c src/cpu.c src/memory.c src/jit_decode.c src/jit_emit.c \
          src/jit_host.c src/jit_runtime.c src/jit_translate.c
HEADERS = include/rv32i.h include/jit.h include/jit_internal.h

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	mkdir -p build
	$(CC) $(CFLAGS) $(SOURCES) -o $@ $(LDFLAGS)

test: $(TARGET)
	python3 tests/run_tests.py

clean:
	rm -rf build

.PHONY: all test clean
