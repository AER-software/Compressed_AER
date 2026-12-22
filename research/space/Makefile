# Test-only spacecraft research code. `make -j6 check` runs every part in parallel.
B ?= build
W = -std=c17 -Wall -Wextra -Wpedantic -Werror
SAN = -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
RP = 0 1 2
.PHONY: check clean
check: $(RP:%=$(B)/rice.%.ok)
$(B)/%: %.c $(wildcard *.h)
	@mkdir -p $(B)
	$(CC) $(W) -O2 $< -o $@
$(B)/%.san: %.c $(wildcard *.h)
	@mkdir -p $(B)
	$(CC) $(W) $(SAN) $< -o $@
$(B)/rice.%.ok: $(B)/test_rice $(B)/test_rice.san vectors/rice.txt
	$(B)/test_rice vectors/rice.txt $*
	$(B)/test_rice.san vectors/rice.txt $*
	@touch $@
clean:
	rm -rf $(B)
