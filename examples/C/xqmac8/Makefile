RISCV_CC ?= riscv64-unknown-elf-gcc
OBJDUMP ?= riscv64-unknown-elf-objdump
TARGET = xqmac8
PROJECTION_TARGET = projection_cycles
COMMON = ../common
CFLAGS = -gdwarf-2 -O2 -march=rv64gc -mabi=lp64d -mcmodel=medany \
	-nostdlib -static -fno-tree-loop-distribute-patterns

.PHONY: all projection-cycles clean

all: $(TARGET) $(TARGET).objdump

projection-cycles: $(PROJECTION_TARGET)

$(PROJECTION_TARGET): projection_cycles.c $(COMMON)/crt.S \
		$(COMMON)/syscalls.c $(COMMON)/test.ld
	$(RISCV_CC) $(CFLAGS) -T$(COMMON)/test.ld -I$(COMMON) -o $@ \
		projection_cycles.c $(COMMON)/crt.S $(COMMON)/syscalls.c

$(TARGET): $(TARGET).c $(COMMON)/crt.S $(COMMON)/syscalls.c $(COMMON)/test.ld
	$(RISCV_CC) $(CFLAGS) -T$(COMMON)/test.ld -I$(COMMON) -o $@ \
		$(TARGET).c $(COMMON)/crt.S $(COMMON)/syscalls.c

$(TARGET).objdump: $(TARGET)
	$(OBJDUMP) -S -d $< > $@

clean:
	rm -f $(TARGET) $(TARGET).objdump $(PROJECTION_TARGET)
