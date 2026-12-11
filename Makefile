CC = clang
AR = ar
BUILD = build
CFLAGS = -O2 -g
CPPFLAGS = -Iinclude
WARN = -std=c17 -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror
PREFIX = /usr/local
LDFLAGS =
LIBSRC = src/arena.c src/inspect.c
OBJECTS = $(BUILD)/arena.o $(BUILD)/inspect.o

.PHONY: all test sanitize fuzz install

all: $(BUILD)/libarenasift.a $(BUILD)/arenasift

$(BUILD):
	mkdir -p "$@"

$(BUILD)/arena.o: src/arena.c include/arenasift.h src/arena_internal.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -c "$<" -o "$@"

$(BUILD)/inspect.o: src/inspect.c include/arenasift.h src/arena_internal.h | $(BUILD)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) -c "$<" -o "$@"

$(BUILD)/libarenasift.a: $(OBJECTS)
	$(AR) rcs "$@" $(OBJECTS)

$(BUILD)/arenasift: src/cli.c $(BUILD)/libarenasift.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) src/cli.c $(BUILD)/libarenasift.a $(LDFLAGS) -o "$@"

$(BUILD)/allocator-test: tests/test.c $(BUILD)/libarenasift.a
	$(CC) $(CPPFLAGS) $(CFLAGS) $(WARN) tests/test.c $(BUILD)/libarenasift.a $(LDFLAGS) -o "$@"

test: all $(BUILD)/allocator-test
	$(BUILD)/allocator-test
	sh tests/cli.sh "$(BUILD)/arenasift"

sanitize:
	$(MAKE) BUILD="$(BUILD)/sanitized" CFLAGS="-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all" LDFLAGS="-fsanitize=address,undefined" test

fuzz: | $(BUILD)
	$(CC) $(CPPFLAGS) -O1 -g $(WARN) -fno-omit-frame-pointer -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all $(LIBSRC) tests/fuzz.c -o "$(BUILD)/allocator-fuzz"
	$(BUILD)/allocator-fuzz -seed=34 -runs=2500 -max_len=256 -rss_limit_mb=256 -timeout=2

install: all
	install -d "$(DESTDIR)$(PREFIX)/bin" "$(DESTDIR)$(PREFIX)/lib" "$(DESTDIR)$(PREFIX)/include"
	install -m 755 "$(BUILD)/arenasift" "$(DESTDIR)$(PREFIX)/bin/"
	install -m 644 "$(BUILD)/libarenasift.a" "$(DESTDIR)$(PREFIX)/lib/"
	install -m 644 include/arenasift.h "$(DESTDIR)$(PREFIX)/include/"
