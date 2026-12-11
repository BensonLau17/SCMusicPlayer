CC       ?= gcc
CXX      ?= g++
PKGS      = gtk+-3.0 gstreamer-1.0 sqlite3 libnotify

TAGLIB_CFLAGS := $(shell pkg-config --cflags taglib)
TAGLIB_LIBS   := $(shell pkg-config --libs taglib)

CFLAGS   += -O2 -g -Wall -Wextra -Wno-unused-parameter -std=gnu11 -fPIC \
            $(shell pkg-config --cflags $(PKGS)) $(TAGLIB_CFLAGS)
CXXFLAGS += -O2 -g -Wall -Wextra -Wno-unused-parameter -std=gnu++17 -fPIC \
            $(shell pkg-config --cflags glib-2.0 gio-2.0) $(TAGLIB_CFLAGS)
LDLIBS   += $(shell pkg-config --libs $(PKGS)) $(TAGLIB_LIBS) -lm

SRCS = src/util.c src/library.c src/playlist.c src/player.c \
       src/mpris.c src/notify.c src/ui.c src/main.c
CPPS = src/tags.cpp
OBJS = $(SRCS:.c=.o) $(CPPS:.cpp=.o)

PREFIX  ?= /usr
DESTDIR ?=

all: scmusic

scmusic: $(OBJS)
	$(CXX) -o $@ $(OBJS) $(LDLIBS)

src/%.o: src/%.c
	$(CC) $(CFLAGS) -c -o $@ $<

src/%.o: src/%.cpp
	$(CXX) $(CXXFLAGS) -c -o $@ $<

clean:
	rm -f $(OBJS) scmusic

install: scmusic
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 0755 scmusic $(DESTDIR)$(PREFIX)/bin/scmusic
	install -d $(DESTDIR)$(PREFIX)/share/applications
	install -m 0644 data/scmusic.desktop $(DESTDIR)$(PREFIX)/share/applications/scmusic.desktop
	install -d $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps
	install -m 0644 data/scmusic.svg $(DESTDIR)$(PREFIX)/share/icons/hicolor/scalable/apps/scmusic.svg
	install -d $(DESTDIR)$(PREFIX)/share/scmusic
	install -m 0644 data/scmusic.svg $(DESTDIR)$(PREFIX)/share/scmusic/scmusic.svg

.PHONY: all clean install
