# Нативный компактный OSD для Arch без Omarchy.
# Сборка: make -C deploy/native-osd
CC ?= cc
CFLAGS ?= -O2
CFLAGS += -Wall -Wextra -Werror -std=c11 -D_GNU_SOURCE
WAYLAND_SCANNER ?= wayland-scanner
PROTOCOL := protocol/wlr-layer-shell-unstable-v1.xml
PROTO_BASE := protocol/wlr-layer-shell-unstable-v1
XDG_XML := /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml
XDG_BASE := protocol/xdg-shell
GEN := $(PROTO_BASE)-client-protocol.h $(PROTO_BASE)-client-protocol.c \
       $(XDG_BASE)-client-protocol.h $(XDG_BASE)-client-protocol.c

PKGS := wayland-client cairo freetype2
CFLAGS += $(shell pkg-config --cflags $(PKGS))
LDLIBS += $(shell pkg-config --libs $(PKGS)) -lm

all: blood-overlay

$(PROTO_BASE)-client-protocol.h: $(PROTOCOL)
	$(WAYLAND_SCANNER) client-header $< $@

$(PROTO_BASE)-client-protocol.c: $(PROTOCOL)
	$(WAYLAND_SCANNER) private-code $< $@

$(XDG_BASE)-client-protocol.h: $(XDG_XML)
	$(WAYLAND_SCANNER) client-header $< $@

$(XDG_BASE)-client-protocol.c: $(XDG_XML)
	$(WAYLAND_SCANNER) private-code $< $@

blood-overlay: osd.c frames.c osd.h $(GEN)
	$(CC) $(CFLAGS) -o $@ osd.c frames.c \
	  $(PROTO_BASE)-client-protocol.c $(XDG_BASE)-client-protocol.c $(LDLIBS)

osd-test: tests.c frames.c osd.h
	$(CC) $(CFLAGS) -o $@ tests.c frames.c $(LDLIBS)

check: osd-test
	./osd-test

clean:
	rm -f blood-overlay osd-test $(GEN)

.PHONY: all check clean
