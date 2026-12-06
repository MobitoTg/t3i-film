# Host (PC) unit tests, built with the system gcc. Every test_*.c is one program.
#   make -C tests/host run
HOST_CC ?= gcc
CFLAGS := -std=gnu99 -O1 -g -Wall -Wextra -Werror -fsanitize=address,undefined -I. -I../../src/app -I../../src/plat
BUILD  := ../../build/host

TESTS := $(patsubst %.c,$(BUILD)/%,$(wildcard test_*.c))

.PHONY: run clean
run: $(TESTS)
	@set -e; for t in $(TESTS); do echo "$$(basename $$t):"; $$t; done; \
	for s in $(wildcard test_*.sh); do echo "$$s:"; bash ./$$s; done; \
	echo "host tests: $(words $(TESTS)) programs + $(words $(wildcard test_*.sh)) scripts passed"

$(BUILD)/%: %.c t3i_test.h
	@mkdir -p $(BUILD)
	$(HOST_CC) $(CFLAGS) -o $@ $<

clean:
	rm -rf -- $(BUILD)
