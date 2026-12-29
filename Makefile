# Linux/macOS: compila o motor e a CLI com o cargo, o módulo do Speech
# Dispatcher (C) ligado à biblioteca estática do motor, e instala.
CARGO ?= cargo
CC ?= cc
CFLAGS ?= -std=c99 -O2 -Wall -Wextra -Wno-unused-parameter
REL = target/release

PREFIX ?= /usr/local
DATADIR ?= $(PREFIX)/share/rose/pt-BR
# o inglês fica ao lado: $(PREFIX)/share/rose/en-US
DATADIR_EN ?= $(dir $(DATADIR))en-US
# pasta dos módulos do Speech Dispatcher (Debian/Ubuntu: /usr/lib/<arq>/speech-dispatcher-modules)
SPD_MODDIR ?= $(shell pkg-config --variable=modulebindir speech-dispatcher 2>/dev/null || echo $(PREFIX)/libexec/speech-dispatcher-modules)
SPD_CONFDIR ?= /etc/speech-dispatcher/modules

all: build/rose build/librose.so build/sd_rose

cargo:
	$(CARGO) build --release -p rose -p rose-cli

$(REL)/rose $(REL)/librose.so $(REL)/librose.a: cargo

build/rose: $(REL)/rose
	@mkdir -p build
	cp $< $@

build/librose.so: $(REL)/librose.so
	@mkdir -p build
	cp $< $@

build/sd_rose: speechd/sd_rose.c include/rose.h $(REL)/librose.a
	@mkdir -p build
	$(CC) $(CFLAGS) -Iinclude -DROSE_DATADIR='"$(DATADIR)"' speechd/sd_rose.c $(REL)/librose.a -o $@ -lpthread -ldl -lm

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
	$(CARGO) clean

.PHONY: all cargo install test-speechd clean
