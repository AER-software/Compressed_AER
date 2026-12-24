# compressed-aer. Standalone C17 build: no dependencies beyond libc, libm and POSIX threads.
CC      ?= cc
CSTD    := -std=c17 -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wno-sign-conversion
OPT     ?= -O2
LIBS    := -lpthread -lm
FUZZ    ?= 4000
CPPFLAGS_ALL := -Iinclude -Isrc -isystem third_party/xxhash
B       := build
SAN     := -fsanitize=address,undefined -fno-sanitize-recover=all -g -O1

LIB_SRC := $(wildcard src/*.c src/lz/*.c src/entropy/*.c src/lza/*.c src/bwt/*.c)
LIB_SRC := $(filter-out src/cli.c,$(LIB_SRC))
HDRS    := $(wildcard include/*.h src/*.h src/*/*.h third_party/*/*.h)
TESTS   := $(patsubst tests/%.c,%,$(wildcard tests/*.c tests/lz/*.c tests/entropy/*.c))
MATH    := $(patsubst tests/math/%.c,%,$(wildcard tests/math/*.c))
REF     := $(wildcard reference/*.c)

.PHONY: all release test test-reference test-math sanitize bench-smoke clean
all: release
release: $(B)/aerc $(B)/libaer.a

$(B)/obj/%.o: %.c $(HDRS) Makefile
	@mkdir -p $(@D)
	$(CC) $(CSTD) $(OPT) $(CPPFLAGS_ALL) $(CFLAGS) -c $< -o $@
$(B)/libaer.a: $(LIB_SRC:%.c=$(B)/obj/%.o)
	@rm -f $@
	$(AR) rcs $@ $^
$(B)/aerc: $(B)/obj/src/cli.o $(B)/libaer.a
	$(CC) $(LDFLAGS) $^ $(LIBS) -o $@

$(B)/t/%: tests/%.c $(B)/libaer.a
	@mkdir -p $(@D)
	$(CC) $(CSTD) $(OPT) $(CPPFLAGS_ALL) $(CFLAGS) $< $(B)/libaer.a $(LIBS) -o $@
test: release $(TESTS:%=$(B)/t/%)
	@set -e; for t in $(TESTS); do echo "== $$t"; $(B)/t/$$t; done
	@sh tests/cli.sh $(B)/aerc
	$(CC) $(CSTD) $(OPT) $(CPPFLAGS_ALL) $(CFLAGS) examples/api.c $(B)/libaer.a $(LIBS) -o $(B)/t/api
	@$(B)/t/api < FORMAT.md; $(B)/t/api < /dev/null
	@$(MAKE) --no-print-directory B=$(B)/scalar CFLAGS="$(CFLAGS) -DAER_SCALAR" $(B)/scalar/aerc > /dev/null
	@sh tests/scalar.sh $(B)/aerc $(B)/scalar/aerc

# The reference decoder shares no code with src/.
$(B)/aer-ref: $(REF)
	@mkdir -p $(@D)
	$(CC) $(CSTD) $(OPT) $(CFLAGS) $^ -o $@
test-reference: release $(B)/aer-ref
	@sh tests/conformance/run.sh $(B)/aerc $(B)/aer-ref
	@$(MAKE) --no-print-directory $(B)/t/fuzz_diff
	@sh tests/conformance/fuzz_diff.sh $(B)/aerc $(B)/t/fuzz_diff $(FUZZ)
$(B)/t/fuzz_diff: tests/conformance/fuzz_diff.c $(REF) $(B)/libaer.a
	@mkdir -p $(@D)
	$(CC) $(CSTD) $(OPT) $(CPPFLAGS_ALL) $(CFLAGS) $< $(filter-out reference/aer_ref.c,$(REF)) $(B)/libaer.a $(LIBS) -o $@

$(B)/m/%: tests/math/%.c
	@mkdir -p $(@D)
	$(CC) $(CSTD) $(OPT) $(CFLAGS) $< -o $@
test-math: $(MATH:%=$(B)/m/%)
	@set -e; for t in $(MATH); do echo "== $$t"; $(B)/m/$$t; done

sanitize:
	$(MAKE) B=build/san OPT="$(SAN)" LDFLAGS="-fsanitize=address,undefined" test test-reference

bench-smoke: release
	@sh bench/smoke.sh $(B)/aerc

clean:
	rm -rf $(B)
