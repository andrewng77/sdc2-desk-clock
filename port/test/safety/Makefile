# Native tests for ../../main/safety_core.c. `make` = ASan/UBSan run; `make cov` = branch coverage (gcov); `make mutate` = mutation smoke.
CC ?= gcc
SRC := ../../main
CFLAGS := -std=c99 -Wall -Wextra -Werror -pedantic -g -O0 -I$(SRC)
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer

all: test

test: build/test_asan
	./build/test_asan

build/test_asan: test_safety.c $(SRC)/safety_core.c $(SRC)/safety_core.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SAN) test_safety.c $(SRC)/safety_core.c -o $@

cov: clean
	@mkdir -p build
	$(CC) $(CFLAGS) --coverage test_safety.c $(SRC)/safety_core.c -o build/test_cov
	./build/test_cov
	gcov -b -c -o build build/test_cov-safety_core.gcda > build/gcov.txt
	@grep -A4 "safety_core.c'" build/gcov.txt
	@grep -q "Lines executed:100.00%" build/gcov.txt && grep -q "Branches executed:100.00%" build/gcov.txt && grep -q "Taken at least once:100.00%" build/gcov.txt || { echo "COVERAGE < 100%"; exit 1; }
	@echo "coverage: every line and every branch taken both ways"

mutate:
	sh mutate.sh

clean:
	rm -rf build *.gcov
