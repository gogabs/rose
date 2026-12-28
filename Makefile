CC ?= cc
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter
CFLAGS += -Iinclude
SRC = $(wildcard src/*.c)

PREFIX ?= /usr/local
DATADIR ?= $(PREFIX)/share/rose/pt-BR
# o inglês fica ao lado: $(PREFIX)/share/rose/en-US
DATADIR_EN ?= $(dir $(DATADIR))en-US
# pasta dos módulos do Speech Dispatcher (Debian/Ubuntu: /usr/lib/<arq>/speech-dispatcher-modules)
SPD_MODDIR ?= $(shell pkg-config --variable=modulebindir speech-dispatcher 2>/dev/null || echo $(PREFIX)/libexec/speech-dispatcher-modules)
SPD_CONFDIR ?= /etc/speech-dispatcher/modules

all: build/rose build/librose.so build/sd_rose

build/rose: $(SRC) cli/rose_cli.c src/internal.h include/rose.h
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRC) cli/rose_cli.c -o $@ -lm

build/librose.so: $(SRC) src/internal.h include/rose.h
	@mkdir -p build
	$(CC) $(CFLAGS) -fPIC -shared $(SRC) -o $@ -lm

build/sd_rose: $(SRC) speechd/sd_rose.c src/internal.h include/rose.h
	@mkdir -p build
	$(CC) $(CFLAGS) -DROSE_DATADIR='"$(DATADIR)"' $(SRC) speechd/sd_rose.c -o $@ -lm -lpthread

install: all
	install -d $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(DATADIR)/voices $(DESTDIR)$(SPD_MODDIR) $(DESTDIR)$(SPD_CONFDIR)
	install -m 755 build/rose $(DESTDIR)$(PREFIX)/bin/rose
	install -m 644 data/pt-BR/*.txt $(DESTDIR)$(DATADIR)/
	install -m 644 data/pt-BR/voices/*.txt $(DESTDIR)$(DATADIR)/voices/
	install -d $(DESTDIR)$(DATADIR_EN)/voices
	install -m 644 data/en-US/*.txt $(DESTDIR)$(DATADIR_EN)/
	install -m 644 data/en-US/voices/*.txt $(DESTDIR)$(DATADIR_EN)/voices/
	install -m 755 build/sd_rose $(DESTDIR)$(SPD_MODDIR)/sd_rose
	install -m 644 speechd/rose.conf $(DESTDIR)$(SPD_CONFDIR)/rose.conf

test-speechd: build/sd_rose
	python3 speechd/test_module.py build/sd_rose data/pt-BR

clean:
	rm -rf build

.PHONY: all install test-speechd clean