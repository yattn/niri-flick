CC ?= cc
CFLAGS := -std=c11 -O2 -Wall -Wextra -Wno-unused-function -Werror -ffreestanding -fno-builtin -fno-stack-protector -fno-pie -fno-asynchronous-unwind-tables -fno-unwind-tables -I.
LDFLAGS := -static -nostdlib -no-pie -Wl,-z,noexecstack -Wl,--build-id=none -s
ASSETS := data/connection.lz4 data/dictionary.lz4.0 data/dictionary.lz4.1 data/glyphs.lz4

niri-flick: src/main.c $(wildcard src/*.h) src/start.S assets.o stats.h
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ src/main.c src/start.S assets.o
assets.o: src/assets.S $(ASSETS) NOTICES.txt
	$(CC) -c -o assets.o src/assets.S

.PHONY: test check clean
check: niri-flick
	./niri-flick --self-test

test: check
	python3 -B tests/server.py
	python3 -B tests/session.py
	python3 -B tests/display.py
clean:
	rm -f niri-flick assets.o
