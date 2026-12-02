RISCV_CC ?= riscv64-unknown-elf-gcc
OBJDUMP ?= riscv64-unknown-elf-objdump
TARGET = xqmac8
COMMON = ../common
CFLAGS = -gdwarf-2 -O2 -march=rv64gc -mabi=lp64d -mcmodel=medany \
	-nostdlib -static -fno-tree-loop-distribute-patterns

.PHONY: all clean

all: $(TARGET) $(TARGET).objdump

$(TARGET): $(TARGET).c $(COMMON)/crt.S $(COMMON)/syscalls.c $(COMMON)/test.ld
	$(RISCV_CC) $(CFLAGS) -T$(COMMON)/test.ld -I$(COMMON) -o $@ \
		$(TARGET).c $(COMMON)/crt.S $(COMMON)/syscalls.c

$(TARGET).objdump: $(TARGET)
	$(OBJDUMP) -S -d $< > $@

clean:
	rm -f $(TARGET) $(TARGET).objdump
