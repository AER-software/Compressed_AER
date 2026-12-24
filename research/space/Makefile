# Test-only spacecraft research code. `make -j6 check` runs every part in parallel.
B ?= build
W = -std=c17 -Wall -Wextra -Wpedantic -Werror
SAN = -O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all
RP = 0 1 2
IP = 0 1 2 3
.PHONY: check clean
.SECONDARY:
check: $(RP:%=$(B)/rice.%.ok) $(IP:%=$(B)/image.%.ok) $(B)/imagevec.ok $(B)/lanes.ok $(B)/cm.ok $(B)/stress.ok $(B)/space $(B)/measure $(B)/report.ok $(B)/digits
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
$(B)/image.%.ok: $(B)/test_image $(B)/test_image.san
	$(B)/test_image $*
	$(B)/test_image.san $*
	@touch $@
$(B)/imagevec.ok: $(B)/test_image $(B)/test_image.san vectors/image.txt
	$(B)/test_image --emit | cmp - vectors/image.txt
	$(B)/test_image.san --emit | cmp - vectors/image.txt
	@touch $@
$(B)/lanes.ok: $(B)/lanes $(B)/lanes.san vectors/lanes.txt
	$(B)/lanes selftest
	$(B)/lanes.san selftest
	bash vectors/lanes.sh $(B)/lanes vectors/lanes.txt
	bash vectors/lanes.sh $(B)/lanes.san vectors/lanes.txt
	@touch $@
$(B)/stress.ok: $(B)/stress $(B)/stress.san $(B)/lanes $(B)/lanes.san
	$(B)/stress test
	$(B)/stress.san test
	bash vectors/interrupted.sh $(B)/lanes
	bash vectors/interrupted.sh $(B)/lanes.san
	@touch $@
$(B)/measure: space.c
$(B)/report.ok: $(B)/report $(B)/report.san
	$(B)/report.san gate results/transfer-train.csv results/transfer-val.csv | cmp - results/gate.csv
	$(B)/report.san ledger | cmp - spacecraft-experiments.csv
	@touch $@
$(B)/cm.ok: $(B)/cm $(B)/cm.san
	printf '' > $(B)/e0; printf a > $(B)/e1
	$(B)/cm -d 0,16,2098,1792 PROOFS.md $(B)/e0 $(B)/e1
	$(B)/cm.san -d -n 16384 0,192,2111,1792 PROOFS.md $(B)/e0 $(B)/e1
	@touch $@
clean:
	rm -rf $(B)
