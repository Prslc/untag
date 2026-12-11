# Default to clang; environment or command line can still override: make CC=gcc
ifeq ($(origin CC),default)
CC := clang
endif

CFLAGS ?= -O2 -Wall -Wextra
SANITIZE_CFLAGS ?= -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer
LDFLAGS ?=
LDLIBS ?=

SRC_DIR := src
BUILD_DIR := build
OBJ_DIR := $(BUILD_DIR)/obj
TARGET := $(BUILD_DIR)/untag

SRCS := $(addprefix $(SRC_DIR)/, cli.c mem.c package.c parse.c probe.c session.c snapshot.c view.c)
OBJS := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(SRCS))
HDRS := $(SRC_DIR)/probe.h $(SRC_DIR)/parse.h $(SRC_DIR)/session.h $(SRC_DIR)/view.h

.PHONY: all clean format rebuild test test-asan test-proc-mem
.DELETE_ON_ERROR:

all: $(TARGET)

$(TARGET): $(OBJS) | $(BUILD_DIR)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	$(CC) $(CFLAGS) -c -o $@ $<

$(OBJS): $(SRC_DIR)/probe.h
$(OBJ_DIR)/cli.o $(OBJ_DIR)/parse.o: $(SRC_DIR)/parse.h
$(OBJ_DIR)/cli.o $(OBJ_DIR)/session.o: $(SRC_DIR)/session.h
$(OBJ_DIR)/cli.o $(OBJ_DIR)/view.o: $(SRC_DIR)/view.h

$(BUILD_DIR) $(OBJ_DIR):
	mkdir -p $@

format:
	clang-format -i $(SRCS) $(HDRS) tests/target.c

clean:
	$(RM) -r $(BUILD_DIR)

rebuild: clean all

test: all
	./tests/regress.sh

# Leaves build/ instrumented; run "make clean && make" to restore a normal build.
test-asan: clean
	ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 \
	UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
	$(MAKE) CFLAGS='$(SANITIZE_CFLAGS)' test

# Leaves build/ using /proc/<pid>/mem; run "make clean && make" afterwards.
test-proc-mem: clean
	$(MAKE) CFLAGS='$(CFLAGS) -DUNTAG_FORCE_PROC_MEM' test
