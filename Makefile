# CABI Lens - SPDX-License-Identifier: GPL-3.0-or-later
CC ?= cc
PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
MANDIR ?= $(PREFIX)/share/man/man1
CFLAGS ?= -O2 -g
CPPFLAGS ?=
LDFLAGS ?=
LDLIBS ?=

WARNINGS = -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wstrict-prototypes \
           -Wmissing-prototypes -Wpointer-arith -Wwrite-strings -Wformat=2
ALL_CFLAGS = -std=c11 -D_POSIX_C_SOURCE=200809L $(WARNINGS) $(CFLAGS) -Isrc

CORE_SRC = src/util.c src/json.c src/probe.c src/compare.c src/emit.c src/matrix.c
CORE_OBJ = $(patsubst src/%.c,build/%.o,$(CORE_SRC))
MAIN_OBJ = build/main.o
TEST_JSON_OBJ = build/test_json.o
TEST_COMPARE_OBJ = build/test_compare.o

.PHONY: all clean check test sanitize install uninstall

all: cabiscope

build:
	mkdir -p build

build/%.o: src/%.c | build
	$(CC) $(ALL_CFLAGS) $(CPPFLAGS) -MMD -MP -c $< -o $@

build/test_%.o: tests/test_%.c | build
	$(CC) $(ALL_CFLAGS) $(CPPFLAGS) -MMD -MP -c $< -o $@

cabiscope: $(CORE_OBJ) $(MAIN_OBJ)
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

build/test_json: $(TEST_JSON_OBJ) build/json.o build/util.o
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

build/test_compare: $(TEST_COMPARE_OBJ) build/compare.o build/json.o build/util.o
	$(CC) $(ALL_CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

check: cabiscope build/test_json build/test_compare
	./build/test_json
	./build/test_compare
	sh tests/run-tests.sh

test: check

sanitize:
	$(MAKE) clean
	$(MAKE) CFLAGS="-O1 -g -fsanitize=address,undefined,enum -fno-omit-frame-pointer" \
		LDFLAGS="-fsanitize=address,undefined,enum" check

install: cabiscope
	install -d "$(DESTDIR)$(BINDIR)" "$(DESTDIR)$(MANDIR)"
	install -m 0755 cabiscope "$(DESTDIR)$(BINDIR)/cabiscope"
	install -m 0644 docs/cabiscope.1 "$(DESTDIR)$(MANDIR)/cabiscope.1"

uninstall:
	rm -f "$(DESTDIR)$(BINDIR)/cabiscope" "$(DESTDIR)$(MANDIR)/cabiscope.1"

clean:
	rm -rf build cabiscope

-include $(wildcard build/*.d)
