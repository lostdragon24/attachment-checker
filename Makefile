PLUGIN = attachment-checker
VERSION = 1.4
EVOLUTION_PC = evolution-mail-3.0

# Определяем пути установки. Каталог плагинов зависит от дистрибутива
# (Debian/Ubuntu: /usr/lib/evolution/plugins, Fedora: /usr/lib64/evolution/plugins),
# поэтому берём его из pkg-config Evolution.
prefix ?= /usr
sysconfdir ?= /etc
plugindir ?= $(shell pkg-config --variable=privlibdir $(EVOLUTION_PC))/plugins
eplugdir = $(plugindir)
configdir = $(sysconfdir)/evolution-attachment-checker
CONFIG_FILE ?= words.conf

# Флаги GTK/GLib и Evolution через pkg-config
GTK_CFLAGS := $(shell pkg-config --cflags gtk+-3.0)
GTK_LIBS := $(shell pkg-config --libs gtk+-3.0)

GLIB_CFLAGS := $(shell pkg-config --cflags glib-2.0 gio-2.0 gobject-2.0)
GLIB_LIBS := $(shell pkg-config --libs glib-2.0 gio-2.0 gobject-2.0)

EVOLUTION_CFLAGS := $(shell pkg-config --cflags $(EVOLUTION_PC))
EVOLUTION_LIBS := $(shell pkg-config --libs $(EVOLUTION_PC))

# Итоговые флаги
CFLAGS = -fPIC -Wall -Wextra -g -DVERSION=\"$(VERSION)\" -DGETTEXT_PACKAGE=\"$(PLUGIN)\" \
         $(GTK_CFLAGS) $(GLIB_CFLAGS) $(EVOLUTION_CFLAGS)
LIBS = $(GTK_LIBS) $(GLIB_LIBS) $(EVOLUTION_LIBS) $(LDFLAGS)

# Исходные файлы
SOURCES = $(PLUGIN).c
HEADERS = $(PLUGIN).h
OBJECTS = $(SOURCES:.c=.o)

# Цели
all: info $(PLUGIN).so

info:
	@echo "========================================="
	@echo "Building Attachment Checker plugin"
	@echo "========================================="
	@echo "GTK: $(shell pkg-config --modversion gtk+-3.0 2>/dev/null || echo 'not found')"
	@echo "GLib: $(shell pkg-config --modversion glib-2.0 2>/dev/null || echo 'not found')"
	@echo "Evolution: $(shell pkg-config --modversion $(EVOLUTION_PC) 2>/dev/null || echo 'not found')"
	@echo "Plugin dir: $(plugindir)"
	@echo "========================================="
	@echo ""

$(PLUGIN).so: $(OBJECTS)
	$(CC) -shared -o $@ $^ $(LIBS)
	@echo "Built $(PLUGIN).so"

%.o: %.c $(HEADERS)
	$(CC) $(CFLAGS) -c -o $@ $<

install: install-plugin install-eplug install-config

install-plugin:
	install -d $(DESTDIR)$(plugindir)
	install -m 755 $(PLUGIN).so $(DESTDIR)$(plugindir)/
	@echo "Plugin installed to $(DESTDIR)$(plugindir)"

install-config:
	install -d $(DESTDIR)$(configdir)
	@if [ ! -f $(DESTDIR)$(configdir)/$(CONFIG_FILE) ]; then \
		install -m 644 $(CONFIG_FILE) $(DESTDIR)$(configdir)/$(CONFIG_FILE); \
		echo "Configuration installed to $(DESTDIR)$(configdir)/$(CONFIG_FILE)"; \
	else \
		echo "Configuration already exists in $(DESTDIR)$(configdir), not overwriting"; \
	fi

install-eplug:
	install -d $(DESTDIR)$(eplugdir)
	sed 's|location="[^"]*"|location="$(plugindir)/$(PLUGIN).so"|' \
		$(PLUGIN).eplug > $(DESTDIR)$(eplugdir)/$(PLUGIN).eplug
	chmod 644 $(DESTDIR)$(eplugdir)/$(PLUGIN).eplug
	@echo "EPlug installed to $(DESTDIR)$(eplugdir)"

clean:
	rm -f $(OBJECTS) $(PLUGIN).so

lib-check:
	@echo "=== Library Search ==="
	@echo "Evolution libraries in $$(pkg-config --variable=privlibdir $(EVOLUTION_PC)):"
	@ls -la $$(pkg-config --variable=privlibdir $(EVOLUTION_PC))/libevolution* 2>/dev/null || echo "Not found"
	@echo ""
	@echo "Plugin directory:"
	@ls -la $(plugindir) 2>/dev/null || echo "Not found"
	@echo "=========================="

debug: lib-check
	@echo ""
	@echo "=== COMPILER FLAGS ==="
	@echo "CFLAGS: $(CFLAGS)"
	@echo ""
	@echo "LIBS: $(LIBS)"
	@echo "=========================="

.PHONY: all info install install-plugin install-config install-eplug clean lib-check debug
