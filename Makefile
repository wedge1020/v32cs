# v32cs -- a C# to C translator for v32cc (Vircon32)
#
#   make              build bin/v32cs
#   make check        run the tests (tests/run.sh: needs v32cc, v32as and v32sim, from V32CC, V32AS
#                     and V32SIM or PATH, and python3); `make test` is the same
#   make mancheck     lint the man pages (English, man/es/man1, man/fr/man1)
#   make i18ncheck    check that the Spanish and French pages keep pace with the English ones (python3)
#   make install      install the translator, its run time, the man page and the documents
#                     (default: ~/bin, ~/share/v32cs/lib, ~/man and ~/share/doc/v32cs; with
#                     PREFIX=... the v32tools layout below; DESTDIR, BINDIR, LIBDIR, MANDIR and DOCDIR
#                     are honoured; DEST_LANG=es or DEST_LANG=fr installs the Spanish or French documents
#                     and manual page under the usual names, default en)
#   make uninstall    remove what install put there
#   make sysinstall   make install PREFIX=/usr/local (or the PREFIX you give; may need sudo):
#                         $(PREFIX)/bin/v32cs
#                         $(PREFIX)/Vircon32/v32tools/include/v32cs/   csrt.h, csrt.c, System.cs, Collections.cs, Vircon32.cs (the run time)
#                         $(PREFIX)/Vircon32/v32tools/docs/v32cs/      README.md, CHANGELOG.md, LICENSE, docs/USAGE.md, docs/SUBSET.md
#                         $(PREFIX)/share/man/man1/v32cs.1
#                     the same layout `cmake --install` uses (see CMakeLists.txt)
#   make sysuninstall the reverse
#   make version      stamp the version of inc/v32cs.h where it is repeated (the .TH line of the
#                     man pages and the Version line of the READMEs, in every language); VERSION=YYYYMMDD-status (or V=) writes that
#                     one first [MANDATE="Month d, yyyy"]
#   make dist         pack what is built (run make first) into v32cs-<version>-<os>-<arch>.zip, laid
#                     out for unpacking into <Program Files>/Vircon32/v32tools (DISTZIP=name, DIST_OS=,
#                     DIST_ARCH=; needs zip)
#   make archive      zip the sources to ../v32cs-project-YYYYMMDD.zip
#
# The version: the V32CS_VERSION line of inc/v32cs.h is the single source. No `sed -i`
# (BSD sed differs).

PROJ    = v32cs
VERSION := $(shell sed -n 's/^\#define[[:space:]]*V32CS_VERSION[[:space:]]*"\(.*\)".*/\1/p' inc/$(PROJ).h | head -n 1)
ifeq ($(origin V),command line)
  VERSION := $(V)
endif
MANDATE ?= $(shell LC_ALL=C date '+%B %-d, %Y')
# the date part (YYYYMMDD) of the version names the project archive
ARCHDATE = $(shell echo '$(VERSION)' | cut -c1-8)
ARCHIVE ?= ../$(PROJ)-project-$(ARCHDATE).zip
CC     ?= cc
CFLAGS ?= -O2 -g -Wall -Wextra -Wno-unused-parameter -Wno-sign-compare -Wno-missing-field-initializers -std=gnu99
BUILD  ?= build
ifneq ($(or $(filter Windows_NT,$(OS)),$(filter MINGW% MSYS% CLANG% UCRT%,$(shell uname -s))),)
  EXE = .exe
endif
BIN    ?= bin/$(PROJ)$(EXE)

# ---- where install puts things ------------------------------------------------------------------
# Without PREFIX: your own folders (a ~/bin in PATH, man-db's ~/man). With PREFIX (sysinstall:
# /usr/local) the Vircon32 tools layout the other v32 tools use, with the run time under
# v32tools/include. v32cs finds its run time relative to itself in either layout (see
# find_runtime in src/main.c); LIBDIR is also built into the binary as the last place to look.
ifdef PREFIX
  VROOT  ?= $(PREFIX)/Vircon32/v32tools
  BINDIR ?= $(PREFIX)/bin
  LIBDIR ?= $(VROOT)/include/$(PROJ)
  MANDIR ?= $(PREFIX)/share/man
  DOCDIR ?= $(VROOT)/docs/$(PROJ)
else
  BINDIR ?= $(HOME)/bin
  LIBDIR ?= $(HOME)/share/$(PROJ)/lib
  MANDIR ?= $(HOME)/man
  DOCDIR ?= $(HOME)/share/doc/$(PROJ)
endif
SYSPREFIX = $(if $(PREFIX),$(PREFIX),/usr/local)

SRCS = src/util.c src/lex.c src/parse.c src/sema.c src/expr.c src/emit.c src/scripts.c src/main.c
OBJS = $(SRCS:src/%.c=$(BUILD)/%.o)
RUNTIME = lib/$(PROJ)/csrt.h lib/$(PROJ)/csrt.c lib/$(PROJ)/System.cs lib/$(PROJ)/Collections.cs lib/$(PROJ)/Vircon32.cs
DOCS    = README.md CHANGELOG.md LICENSE docs/USAGE.md docs/SUBSET.md
MANPAGE = man/man1/$(PROJ).1
# the translations: the man page in man/es/man1 and man/fr/man1, and NAME.es.md and NAME.fr.md
# beside each document NAME.md (CHANGELOG.md is English only)
MANPAGES = $(MANPAGE) $(wildcard man/es/man1/$(PROJ).1 man/fr/man1/$(PROJ).1)
TRDOCS   = $(wildcard $(foreach d,$(filter %.md,$(DOCS)),$(d:.md=.es.md) $(d:.md=.fr.md)))
# DEST_LANG (en, es or fr; default en): the language install puts the documents and the manual
# page in, under the English names (a document with no translation goes in English)
DEST_LANG ?= en
ifeq ($(filter $(DEST_LANG),en es fr),)
  $(error DEST_LANG must be en, es or fr (got '$(DEST_LANG)'))
endif
PYTHON ?= python3

all: $(BIN)

$(BUILD)/%.o: src/%.c inc/$(PROJ).h inc/emit_int.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -Iinc -c $< -o $@

# the run-time folder is built into main.o: rebuild it when LIBDIR changes
$(BUILD)/main.o: override CFLAGS += -DV32CS_LIBDIR='"$(LIBDIR)"'
$(BUILD)/main.o: $(BUILD)/libdir.stamp
$(BUILD)/libdir.stamp: FORCE
	@mkdir -p $(BUILD)
	@echo '$(LIBDIR)' | cmp -s - $@ || echo '$(LIBDIR)' > $@

$(BIN): $(OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(LDFLAGS) $(OBJS) -o $@ -lm

# tests/run.sh needs v32cc, v32as, v32sim and python3 (V32CC, V32AS, V32SIM, PATH, or the builds in
# the sibling folders ../v32cc, ../v32as, ../v32sim, as v32tools has them under tools/).
# check: all of it, or fail; test: the same when they are there, else translation only and the man
# page lint (what `make test` in v32tools runs)
check: $(BIN) i18ncheck
	sh tests/run.sh $(BIN)
test: $(BIN) mancheck
	OPTIONAL=1 sh tests/run.sh $(BIN)
	@if command -v $(PYTHON) >/dev/null 2>&1; then $(PYTHON) -I tests/checki18n.py; \
	 else echo "checki18n: skipped (no $(PYTHON))"; fi

mancheck:
	@sh tests/mancheck.sh $(MANPAGES)

# the Spanish and French pages: language line, headings, code blocks and links (tests/checki18n.py)
i18ncheck:
	@$(PYTHON) -I tests/checki18n.py

version:
	@v='$(VERSION)'; \
	if [ -z "$$v" ]; then echo "make version: no V32CS_VERSION in inc/$(PROJ).h" >&2; exit 1; fi; \
	case "$$v" in *[!A-Za-z0-9._+-]*) echo "make version: '$$v' is not a valid version (letters, digits and . _ + - only)" >&2; exit 1 ;; esac
	@sed 's/^\(#define[[:space:]]*V32CS_VERSION[[:space:]]*\)"[^"]*"/\1"$(VERSION)"/' inc/$(PROJ).h > inc/$(PROJ).h.tmp && \
	    if cmp -s inc/$(PROJ).h inc/$(PROJ).h.tmp; then rm -f inc/$(PROJ).h.tmp; else mv inc/$(PROJ).h.tmp inc/$(PROJ).h; echo "stamped inc/$(PROJ).h"; fi
	@set -- $$(echo '$(MANDATE)' | tr -d ,); \
	n=$$(echo January February March April May June July August September October November December | tr ' ' '\n' | grep -n -x "$$1" | cut -d: -f1); \
	if [ -z "$$n" ] || [ -z "$$3" ]; then echo "make version: MANDATE='$(MANDATE)' is not \"Month d, yyyy\"" >&2; exit 1; fi; \
	es="$$2 de $$(echo enero febrero marzo abril mayo junio julio agosto septiembre octubre noviembre diciembre | cut -d' ' -f$$n) de $$3"; \
	fr="$$2 $$(echo janvier février mars avril mai juin juillet août septembre octobre novembre décembre | cut -d' ' -f$$n) $$3"; \
	if [ "$$2" = 1 ]; then fr="1er $${fr#1 }"; fi; \
	for f in $(MANPAGES); do \
	    case "$$f" in man/es/*) d=$$es ;; man/fr/*) d=$$fr ;; *) d='$(MANDATE)' ;; esac; \
	    sed "s/^\(\.TH [^ ]* [^ ]*\) \"[^\"]*\" \"$(PROJ) [^\"]*\"/\1 \"$$d\" \"$(PROJ) $(VERSION)\"/" "$$f" > "$$f.tmp" || exit 1; \
	    if cmp -s "$$f" "$$f.tmp"; then rm -f "$$f.tmp"; else mv "$$f.tmp" "$$f"; echo "stamped $$f"; fi; \
	done
	@for f in README.md README.es.md README.fr.md; do \
	    [ -f "$$f" ] || continue; \
	    sed -e 's/^Version: `[^`]*`/Version: `$(VERSION)`/' -e 's/^Versión: `[^`]*`/Versión: `$(VERSION)`/' \
	        -e 's/^Version : `[^`]*`/Version : `$(VERSION)`/' "$$f" > "$$f.tmp" || exit 1; \
	    if cmp -s "$$f" "$$f.tmp"; then rm -f "$$f.tmp"; else mv "$$f.tmp" "$$f"; echo "stamped $$f"; fi; \
	done
	@echo "v32cs $(VERSION)"
	@grep -H '^#define[[:space:]]*V32CS_VERSION' inc/$(PROJ).h
	@grep -H '^\.TH' $(MANPAGES)
	@grep -H -E '^(Version|Versión) ?:' $(wildcard README.md README.es.md README.fr.md)

# ---- installation -------------------------------------------------------------------------------
install: all
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(LIBDIR) $(DESTDIR)$(MANDIR)/man1 $(DESTDIR)$(DOCDIR)/docs
	install -m 755 $(BIN) $(DESTDIR)$(BINDIR)/
	install -m 644 $(RUNTIME) $(DESTDIR)$(LIBDIR)/
	@src=$(MANPAGE); \
	if [ "$(DEST_LANG)" != en ] && [ -f "man/$(DEST_LANG)/man1/$(PROJ).1" ]; then src="man/$(DEST_LANG)/man1/$(PROJ).1"; fi; \
	echo "install -m 644 $$src $(DESTDIR)$(MANDIR)/man1/$(PROJ).1"; \
	install -m 644 "$$src" "$(DESTDIR)$(MANDIR)/man1/$(PROJ).1"
	@# the documents in DEST_LANG, under the English names; their language line (and the blank line
	@# after it) is left out, since the other languages are not installed beside them
	@for f in $(DOCS); do \
	    src=$$f; \
	    case "$$f" in *.md) if [ "$(DEST_LANG)" != en ] && [ -f "$${f%.md}.$(DEST_LANG).md" ]; then src="$${f%.md}.$(DEST_LANG).md"; fi ;; esac; \
	    echo "install -m 644 $$src $(DESTDIR)$(DOCDIR)/$$f"; \
	    case "$$f" in \
	        *.md) sed -e '/<!-- langlinks -->/{' -e 'N' -e 'd' -e '}' -e 's/\.$(DEST_LANG)\.md/.md/g' "$$src" > "$(DESTDIR)$(DOCDIR)/$$f" || exit 1 ;; \
	        *) cp "$$src" "$(DESTDIR)$(DOCDIR)/$$f" || exit 1 ;; \
	    esac; \
	    chmod 644 "$(DESTDIR)$(DOCDIR)/$$f" || exit 1; \
	done
	@echo "installed: $(DESTDIR)$(BINDIR)/$(PROJ)$(EXE), its run time in $(DESTDIR)$(LIBDIR),"
	@echo "the man page in $(DESTDIR)$(MANDIR)/man1 and the documents in $(DESTDIR)$(DOCDIR) (language: $(DEST_LANG))"

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(PROJ)$(EXE)
	rm -f $(addprefix $(DESTDIR)$(LIBDIR)/,$(notdir $(RUNTIME)))
	rm -f $(DESTDIR)$(MANDIR)/man1/$(PROJ).1
	rm -f $(addprefix $(DESTDIR)$(DOCDIR)/,$(DOCS))
	-@rmdir $(DESTDIR)$(LIBDIR) $(DESTDIR)$(DOCDIR)/docs $(DESTDIR)$(DOCDIR) 2>/dev/null; true

# system-wide: PREFIX (default /usr/local) and DESTDIR are honoured
sysinstall: all
	$(MAKE) install PREFIX=$(SYSPREFIX)

sysuninstall:
	$(MAKE) uninstall PREFIX=$(SYSPREFIX)

clean:
	rm -rf $(BUILD) build-* bin bin-* dist tests/out
	rm -f tests/tone/v32synth_*.wav samples/*.c samples/*.asm samples/*.vbin samples/*.xml samples/Make.sh samples/Make.bat

# make dist [DIST_OS=linux DIST_ARCH=x86_64]: a release zip, laid out for unpacking into
# <Program Files>/Vircon32/v32tools (or /usr/local/Vircon32/v32tools), like the other v32 tools:
#     v32cs[.exe]              the translator (stripped by the release workflow)
#     include/v32cs/           csrt.h, csrt.c and the library's .cs files: the run time (v32cs finds it here)
#     LICENSE
#     docs/v32cs/              README.md, CHANGELOG.md, docs/USAGE.md, docs/SUBSET.md
#     docs/v32cs/*.es.md, *.fr.md and docs/*.es.md, docs/*.fr.md: the Spanish and French documents
#     docs/v32cs/man/man1/     v32cs.1 (man/es/man1, man/fr/man1: Spanish, French)
# DISTKEEP=1 leaves the staging folder dist/ in place. It packs what is built and builds nothing.
DIST_OS   ?= $(shell uname -s | tr 'A-Z' 'a-z' | sed -e 's/^darwin$$/macos/' -e 's/^mingw.*/windows/' -e 's/^msys.*/windows/' -e 's/^ucrt.*/windows/' -e 's/^clang.*/windows/')
DIST_ARCH ?= $(shell uname -m | sed 's/^aarch64$$/arm64/;s/^amd64$$/x86_64/')
DISTZIP   ?= $(PROJ)-$(VERSION)-$(DIST_OS)-$(DIST_ARCH).zip

dist:
	@test -f $(BIN) || { echo "make dist: $(BIN) is not built (run make first)" >&2; exit 1; }
	@test -n "$(VERSION)" || { echo "make dist: no version in inc/$(PROJ).h" >&2; exit 1; }
	rm -rf dist $(DISTZIP)
	mkdir -p dist/include/$(PROJ) dist/docs/$(PROJ)/docs dist/docs/$(PROJ)/man/man1
	cp $(BIN) dist/
	cp $(RUNTIME) dist/include/$(PROJ)/
	cp LICENSE dist/
	cp README.md CHANGELOG.md dist/docs/$(PROJ)/
	cp docs/USAGE.md docs/SUBSET.md dist/docs/$(PROJ)/docs/
	cp $(MANPAGE) dist/docs/$(PROJ)/man/man1/
	$(if $(filter-out docs/%,$(TRDOCS)),cp $(filter-out docs/%,$(TRDOCS)) dist/docs/$(PROJ)/)
	$(if $(filter docs/%,$(TRDOCS)),cp $(filter docs/%,$(TRDOCS)) dist/docs/$(PROJ)/docs/)
	@for l in es fr; do \
	    if [ -f man/$$l/man1/$(PROJ).1 ]; then mkdir -p dist/docs/$(PROJ)/man/$$l/man1 && cp man/$$l/man1/$(PROJ).1 dist/docs/$(PROJ)/man/$$l/man1/ || exit 1; fi; \
	done
	cd dist && zip -qry $(abspath $(DISTZIP)) .
	@if [ -z "$(DISTKEEP)" ]; then rm -rf dist; fi
	@echo "built $(DISTZIP)"

# archive: a zip of the project beside it, named by the version's date (../v32cs-project-YYYYMMDD.zip)
archive: clean
	@rm -f $(ARCHIVE)
	@zip -qr $(ARCHIVE) . -x '.git' '.git/*' 'build/*' 'build-*/*' 'bin/*' 'dist/*' 'tests/out/*' '*.zip' '*.patch' '*.vbin' '*.v32' '*.memc' \
	    '*.o' '*~' '.*.sw[op]' '*.DS_Store' '*.tmp'
	@echo "wrote $(ARCHIVE)"

FORCE:

.PHONY: all check test mancheck i18ncheck version install uninstall sysinstall sysuninstall clean dist archive FORCE
