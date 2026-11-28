CC ?= cc
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror -D__USE_MINGW_ANSI_STDIO=1 -Iinclude
LDFLAGS ?=
PYTHON ?= python
TARGET = build/rv32emu
SOURCES = src/main.c src/cpu.c src/memory.c
HEADERS = include/rv32i.h

all: $(TARGET)

$(TARGET): $(SOURCES) $(HEADERS)
	mkdir -p build
	$(CC) $(CFLAGS) $(SOURCES) -o $@ $(LDFLAGS)

test: $(TARGET)
	$(PYTHON) tests/run_tests.py

zos: $(TARGET)
	$(PYTHON) tools/zos_boot.py

zos-trace: $(TARGET)
	$(PYTHON) tools/zos_boot.py --trace

clean:
	rm -rf build

.PHONY: all test zos zos-trace clean
