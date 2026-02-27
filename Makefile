# ================================================================
#  Makefile - Interrupt & CPU Isolation Simulator
# ================================================================
#
#  Usage:
#    make          Build the simulator (release mode)
#    make debug    Build with debug symbols and sanitizers
#    make run      Build and run
#    make clean    Remove build artifacts
#

CC      = gcc
CFLAGS  = -Wall -Wextra -Wpedantic -std=c11 -D_GNU_SOURCE
LDFLAGS = -pthread -lm

# Source files
SRCS = main.c core.c vm.c interrupt.c scheduler.c stats.c
OBJS = $(SRCS:.c=.o)
TARGET = cpu_iso_sim

# Release build (default)
all: CFLAGS += -O2
all: $(TARGET)

# Debug build with address sanitizer
debug: CFLAGS += -g -O0 -fsanitize=address -fsanitize=undefined
debug: LDFLAGS += -fsanitize=address -fsanitize=undefined
debug: $(TARGET)

$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)

%.o: %.c sim_types.h
	$(CC) $(CFLAGS) -c -o $@ $<

# Explicit dependencies
core.o: core.c core.h sim_types.h
vm.o: vm.c vm.h sim_types.h
interrupt.o: interrupt.c interrupt.h core.h sim_types.h
scheduler.o: scheduler.c scheduler.h core.h vm.h sim_types.h
stats.o: stats.c stats.h vm.h sim_types.h
main.o: main.c sim_types.h core.h vm.h interrupt.h scheduler.h stats.h

run: all
	./$(TARGET)

clean:
	rm -f $(OBJS) $(TARGET)

.PHONY: all debug run clean
