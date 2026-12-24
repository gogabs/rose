CC ?= cc
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter
CFLAGS += -Iinclude
SRC = $(wildcard src/*.c)

all: build/rose build/librose.so

build/rose: $(SRC) cli/rose_cli.c src/internal.h include/rose.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) cli/rose_cli.c -o $@ -lm

build/librose.so: $(SRC) src/internal.h include/rose.h
	@mkdir -p build
	$(CC) $(CFLAGS) -fPIC -shared $(SRC) -o $@ -lm

clean:
	rm -rf build

.PHONY: all clean

