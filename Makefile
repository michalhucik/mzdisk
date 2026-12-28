# ===========================================================================
#  mzdisk build systém
#
#  make libs          -> build-libs/   (sdílené knihovny .a)
#  make cli           -> build-cli/    (CLI nástroje, závisí na libs)
#  make install-cli      -> nainstaluje CLI binárky do $(DESTDIR)$(BINDIR)
#                           (implicitně /usr/local/bin)
#  make install-cli-docs -> nainstaluje docs CLI do $(DESTDIR)$(DOCDIR)
#                           (implicitně /usr/local/share/doc/mzdisk;
#                            HTML verze se přibalí, pokud existuje docs-html/)
#  make uninstall-cli    -> odebere CLI binárky z $(DESTDIR)$(BINDIR)
#  make uninstall-cli-docs -> odebere docs CLI z $(DESTDIR)$(DOCDIR)
#  make install         -> install-cli + install-cli-docs
#  make uninstall       -> uninstall-cli + uninstall-cli-docs
#  Cíle install* a uninstall* lze přepsat proměnnými PREFIX=,
#  BINDIR=, DOCDIR=, DESTDIR=. GUI se neinstaluje - hledá zdroje
#  (ui_resources/, locale/) v pracovním adresáři nebo vedle programu, proto se
#  distribuuje jako samostatný adresář z `make portable-gui`.
#  make gui           -> build-gui/    (GUI aplikace, závisí na libs)
#  make test             -> build-tests/  (C unit testy + CLI shell testy)
#  make test-libs        -> jen C unit testy knihoven
#  make test-cli         -> jen integrační shell testy CLI nástrojů
#                           (syntetické fixture disky, nezávislé na refdata/)
#  make test-cli-refdata -> CLI testy, ale fixture disky brány z refdata/dsk/
#  make all           -> libs + cli
#  make portable      -> portable/ (GUI + CLI dohromady, vč. HTML docs)
#  make portable-gui  -> portable/mzdisk-gui-X.Y.Z/  (samostatně spustitelné GUI vč. DLL
#                        a příručky GUI docs/{cz,en}/gui-mzdisk.md + .html se snímky img/)
#  make portable-cli  -> portable/mzdisk-cli-X.Y.Z/  (CLI binárky + docs .md a .html)
#  make portable-full -> totéž co portable (zachováno kvůli kompatibilitě)
#  Všechny portable* a release* cíle vyrábějí HTML přes docs-html, takže
#  vyžadují python3 a Python modul 'markdown'; bez nich skončí chybou.
#  make release-gui   -> portable/mzdisk-gui-X.Y.Z.zip
#  make release-cli   -> portable/mzdisk-cli-X.Y.Z.zip
#  make release       -> oba release archivy
#  make docs-html     -> docs-html/  (HTML dokumentace z docs/*/*.md a kopie
#                        obrázků docs/*/img/*.png, vyžaduje python3
#                        a Python modul 'markdown')
#  make clean         -> vyčistí vše, co build vyrábí: build-*/, locale/, adresáře balíků
#                        v portable/ (všech verzí), docs-html/, build-samples/ a __pycache__/;
#                        zipy v portable/ nechá (maže je jen release-clean)
#  make help          -> seznam cílů (anglicky)
# ===========================================================================

# Detekce platformy: MSYS2/MinGW vs Linux/POSIX
ifneq ($(MSYSTEM),)
    export TEMP := $(shell cygpath -w /tmp)
    export TMP  := $(TEMP)
    EXE_SUFFIX := .exe
    CMAKE_GENERATOR := MSYS Makefiles
else
    CMAKE_GENERATOR := Unix Makefiles
endif

CMAKE_CONFIGURE_LIBS  := cmake -S src/libs -B build-libs -G "$(CMAKE_GENERATOR)"
CMAKE_CONFIGURE_CLI   := cmake -S src/tools -B build-cli -G "$(CMAKE_GENERATOR)"
CMAKE_CONFIGURE_GUI   := cmake -S src/mzdisk -B build-gui -G "$(CMAKE_GENERATOR)"
CMAKE_CONFIGURE_GUI_PROBE := cmake -S src/mzdisk -B build-gui-probe -G "$(CMAKE_GENERATOR)" -DMZDSK_UI_PROBE=ON
CMAKE_CONFIGURE_TESTS := cmake -S tests -B build-tests -G "$(CMAKE_GENERATOR)"

BUILD_LIBS_DIR    := build-libs
BUILD_CLI_DIR     := build-cli
BUILD_GUI_DIR     := build-gui
BUILD_GUI_PROBE_DIR := build-gui-probe
BUILD_TESTS_DIR   := build-tests

# Release verze GUI a CLI (nezávislé release cykly). Verze se načítají
# přímo z hlavičkových souborů, aby byly zdrojem pravdy C makra (nedochází
# k divergenci mezi Makefile a kódem).
MZDISK_GUI_VERSION := $(shell awk '/define[[:space:]]+MZDISK_VERSION[[:space:]]+"/ { gsub(/"/,"",$$3); print $$3 }' src/mzdisk/app.h)
MZDISK_CLI_VERSION := $(shell awk '/define[[:space:]]+MZDISK_CLI_RELEASE_VERSION[[:space:]]+"/ { gsub(/"/,"",$$3); print $$3 }' src/tools/common/mzdisk_cli_version.h)

PORTABLE_GUI_NAME := mzdisk-gui-$(MZDISK_GUI_VERSION)
PORTABLE_CLI_NAME := mzdisk-cli-$(MZDISK_CLI_VERSION)
PORTABLE_GUI_DIR  := portable/$(PORTABLE_GUI_NAME)
PORTABLE_CLI_DIR  := portable/$(PORTABLE_CLI_NAME)
PORTABLE_GUI_ZIP  := portable/$(PORTABLE_GUI_NAME).zip
PORTABLE_CLI_ZIP  := portable/$(PORTABLE_CLI_NAME).zip

# Počet paralelních úloh. `nproc` je z GNU coreutils; na macOS bez nich
# se použije sysctl, jinak konzervativní 2.
JOBS              := $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 2)

.PHONY: all libs cli gui clean libs-clean cli-clean gui-clean gui-probe gui-probe-clean \
        libs-rebuild cli-rebuild gui-rebuild rebuild \
        install uninstall \
        install-cli install-cli-docs uninstall-cli uninstall-cli-docs \
        test test-libs test-cli test-cli-refdata tests-clean \
        portable portable-full portable-gui portable-gui-clean \
        portable-mac portable-mac-clean \
        portable-cli portable-cli-clean \
        release release-gui release-cli release-clean \
        docs-html docs-html-deps docs-html-clean \
        portable-clean samples-clean pycache-clean help

# --- Implicitní target: knihovny + CLI ---

all: cli

# --- Nápověda: seznam cílů ---
#
# Výpis je anglicky jako ostatní výstup nástrojů. Při přidání nebo změně cíle
# uprav i tento seznam a úvodní komentář souboru.

help:
	@echo "mzdisk build targets (default: cli)"
	@echo ""
	@echo "Build:"
	@echo "  libs               shared libraries -> build-libs/"
	@echo "  cli                CLI tools -> build-cli/ (default target, same as 'all')"
	@echo "  gui                GUI application -> build-gui/ (also compiles translations)"
	@echo "  gui-probe          GUI with the UI probe for devtools/gui-harness/ -> build-gui-probe/"
	@echo "  locale             compile translations (.po -> locale/ and build-gui/locale/)"
	@echo "  docs-html          HTML documentation -> docs-html/ (python3 + markdown)"
	@echo "  libs-rebuild, cli-rebuild, gui-rebuild, rebuild"
	@echo "                     clean build of one part; rebuild = clean + libs + cli + gui"
	@echo ""
	@echo "Tests:"
	@echo "  test               all tests (test-libs + test-cli)"
	@echo "  test-libs          C unit tests of the libraries and the GUI logic"
	@echo "  test-cli           CLI integration tests on synthetic disks"
	@echo "  test-cli-refdata   CLI integration tests on refdata/dsk/ (not in the repository)"
	@echo ""
	@echo "Packages (portable/, X.Y.Z from the version headers):"
	@echo "  portable           portable-gui + portable-cli ('portable-full' is an alias)"
	@echo "  portable-gui       portable/mzdisk-gui-X.Y.Z/ (GUI, DLLs on MSYS2, manual)"
	@echo "  portable-cli       portable/mzdisk-cli-X.Y.Z/ (CLI tools and their docs)"
	@echo "  portable-mac       macOS only: mzdisk.app -> portable/mzdisk-gui-X.Y.Z-macos-<arch>.zip"
	@echo "  release            release-gui + release-cli"
	@echo "  release-gui        portable/mzdisk-gui-X.Y.Z.zip"
	@echo "  release-cli        portable/mzdisk-cli-X.Y.Z.zip"
	@echo ""
	@echo "Install (CLI only; PREFIX=, BINDIR=, DOCDIR=, DESTDIR=):"
	@echo "  install            install-cli + install-cli-docs"
	@echo "  uninstall          uninstall-cli + uninstall-cli-docs"
	@echo ""
	@echo "Cleaning:"
	@echo "  clean              everything the build makes; ZIP archives in portable/ stay"
	@echo "  libs-clean, cli-clean, gui-clean, gui-probe-clean, tests-clean"
	@echo "                     remove one build directory"
	@echo "  locale-clean       remove compiled translations"
	@echo "  docs-html-clean    remove docs-html/"
	@echo "  portable-clean     remove package directories of all versions in portable/"
	@echo "  portable-gui-clean, portable-cli-clean, portable-mac-clean"
	@echo "                     remove the package directory of the current version"
	@echo "  release-clean      remove the ZIP archives in portable/"
	@echo "  samples-clean      remove build-samples/ (devtools/sample-disks/)"
	@echo "  pycache-clean      remove Python __pycache__/ directories"

# --- Knihovny (build-libs/) ---

libs: $(BUILD_LIBS_DIR)/Makefile
	cmake --build $(BUILD_LIBS_DIR) -j$(JOBS)

$(BUILD_LIBS_DIR)/Makefile:
	$(CMAKE_CONFIGURE_LIBS)

libs-clean:
	@if [ -d $(BUILD_LIBS_DIR) ]; then rm -rf $(BUILD_LIBS_DIR); fi

libs-rebuild: libs-clean libs

# --- CLI nástroje (build-cli/, závisí na libs) ---

cli: libs $(BUILD_CLI_DIR)/Makefile
	cmake --build $(BUILD_CLI_DIR) -j$(JOBS)

$(BUILD_CLI_DIR)/Makefile:
	$(CMAKE_CONFIGURE_CLI)

cli-clean:
	@if [ -d $(BUILD_CLI_DIR) ]; then rm -rf $(BUILD_CLI_DIR); fi

cli-rebuild: cli-clean cli

# --- Instalace / odinstalace CLI nástrojů a dokumentace ---
#
# Standardní GNU konvence:
#   PREFIX  - kořen instalace, default /usr/local
#   BINDIR  - cílový adresář pro binárky, default $(PREFIX)/bin
#   DOCDIR  - cílový adresář pro dokumentaci, default
#             $(PREFIX)/share/doc/mzdisk
#   DESTDIR - staging prefix (např. pro tvorbu balíčků), default prázdný
#
# Příklady:
#   make install-cli                       # /usr/local/bin
#   make install-cli-docs                  # /usr/local/share/doc/mzdisk
#   make install-cli PREFIX=$$HOME/.local  # ~/.local/bin
#   make install-cli BINDIR=/opt/mzdisk/bin
#   make install-cli DESTDIR=/tmp/stage    # /tmp/stage/usr/local/bin
#
# install-cli-docs kopíruje:
#   docs/cz/tools-*.md  -> $(DOCDIR)/cz/
#   docs/en/tools-*.md  -> $(DOCDIR)/en/
#   docs-html/cz/tools-*.html (pokud existuje) -> $(DOCDIR)/cz/
#   docs-html/en/tools-*.html (pokud existuje) -> $(DOCDIR)/en/
#
# uninstall-* odeberou jen soubory, které install-* vytvořily (mzdsk-*
# binárky, tools-* docs). Adresáře se smažou jen pokud zůstanou prázdné.
#
# `install` a `uninstall` jsou souhrnné cíle pro CLI nástroje a jejich
# dokumentaci (install-cli + install-cli-docs, resp. uninstall-cli +
# uninstall-cli-docs). GUI aplikaci neinstalují: ta hledá ui_resources/
# a locale/ v pracovním adresáři nebo vedle programu (nastavení ukládá do
# uživatelského adresáře, viz MZDISK_CONFIG_DIR a SDL_GetPrefPath),
# takže se šíří jako samostatný adresář (`make portable-gui`), který si
# uživatel zkopíruje, kam chce.

PREFIX ?= /usr/local
BINDIR ?= $(PREFIX)/bin
DOCDIR ?= $(PREFIX)/share/doc/mzdisk
DESTDIR ?=

install: install-cli install-cli-docs

uninstall: uninstall-cli uninstall-cli-docs

install-cli: cli
	@echo ""
	@echo "=== Installing CLI binaries to $(DESTDIR)$(BINDIR)/ ==="
	@mkdir -p "$(DESTDIR)$(BINDIR)"
	@for f in $(BUILD_CLI_DIR)/mzdsk-*$(EXE_SUFFIX); do \
		install -m 0755 "$$f" "$(DESTDIR)$(BINDIR)/" && \
		echo "  $$(basename $$f)"; \
	done
	@echo "=== Done ==="

uninstall-cli:
	@echo ""
	@echo "=== Removing CLI binaries from $(DESTDIR)$(BINDIR)/ ==="
	@for f in $(BUILD_CLI_DIR)/mzdsk-*$(EXE_SUFFIX); do \
		base=$$(basename $$f); \
		target="$(DESTDIR)$(BINDIR)/$$base"; \
		if [ -e "$$target" ]; then \
			rm -f "$$target" && echo "  removed $$base"; \
		else \
			echo "  skip    $$base (not present)"; \
		fi; \
	done
	@rmdir "$(DESTDIR)$(BINDIR)" 2>/dev/null || true
	@echo "=== Done ==="

install-cli-docs:
	@echo ""
	@echo "=== Installing CLI docs to $(DESTDIR)$(DOCDIR)/ ==="
	@mkdir -p "$(DESTDIR)$(DOCDIR)/cz" "$(DESTDIR)$(DOCDIR)/en"
	@for f in docs/cz/tools-*.md; do \
		[ -f "$$f" ] || continue; \
		install -m 0644 "$$f" "$(DESTDIR)$(DOCDIR)/cz/" && \
		echo "  cz/$$(basename $$f)"; \
	done
	@for f in docs/en/tools-*.md; do \
		[ -f "$$f" ] || continue; \
		install -m 0644 "$$f" "$(DESTDIR)$(DOCDIR)/en/" && \
		echo "  en/$$(basename $$f)"; \
	done
	@if [ -d docs-html ]; then \
		echo "--- Including HTML docs from docs-html/ ---"; \
		for f in docs-html/cz/tools-*.html; do \
			[ -f "$$f" ] || continue; \
			install -m 0644 "$$f" "$(DESTDIR)$(DOCDIR)/cz/" && \
			echo "  cz/$$(basename $$f)"; \
		done; \
		for f in docs-html/en/tools-*.html; do \
			[ -f "$$f" ] || continue; \
			install -m 0644 "$$f" "$(DESTDIR)$(DOCDIR)/en/" && \
			echo "  en/$$(basename $$f)"; \
		done; \
	else \
		echo "--- HTML docs not present (run 'make docs-html' first to include them) ---"; \
	fi
	@echo "=== Done ==="

uninstall-cli-docs:
	@echo ""
	@echo "=== Removing CLI docs from $(DESTDIR)$(DOCDIR)/ ==="
	@for sub in cz en; do \
		dir="$(DESTDIR)$(DOCDIR)/$$sub"; \
		[ -d "$$dir" ] || continue; \
		for f in "$$dir"/tools-*.md "$$dir"/tools-*.html; do \
			[ -e "$$f" ] || continue; \
			rm -f "$$f" && echo "  removed $$sub/$$(basename $$f)"; \
		done; \
		rmdir "$$dir" 2>/dev/null || true; \
	done
	@rmdir "$(DESTDIR)$(DOCDIR)" 2>/dev/null || true
	@echo "=== Done ==="

# --- GUI aplikace (build-gui/, závisí na libs) ---

gui: libs $(BUILD_GUI_DIR)/Makefile locale
	cmake --build $(BUILD_GUI_DIR) -j$(JOBS)

# --- Lokalizace (.po -> .mo, kopie do build-gui/) ---

LOCALE_SRC  := src/locale
LOCALE_DIST := locale
LOCALE_GUI  := $(BUILD_GUI_DIR)/locale
PO_FILES    := $(wildcard $(LOCALE_SRC)/*/LC_MESSAGES/mzdisk.po)
MO_DIST     := $(patsubst $(LOCALE_SRC)/%/LC_MESSAGES/mzdisk.po,$(LOCALE_DIST)/%/LC_MESSAGES/mzdisk.mo,$(PO_FILES))
MO_GUI      := $(patsubst $(LOCALE_SRC)/%/LC_MESSAGES/mzdisk.po,$(LOCALE_GUI)/%/LC_MESSAGES/mzdisk.mo,$(PO_FILES))

.PHONY: locale locale-clean

locale: $(MO_DIST) $(MO_GUI)

$(LOCALE_DIST)/%/LC_MESSAGES/mzdisk.mo: $(LOCALE_SRC)/%/LC_MESSAGES/mzdisk.po
	@mkdir -p $(dir $@)
	msgfmt -o $@ $<

$(LOCALE_GUI)/%/LC_MESSAGES/mzdisk.mo: $(LOCALE_DIST)/%/LC_MESSAGES/mzdisk.mo
	@mkdir -p $(dir $@)
	cp $< $@

locale-clean:
	@rm -rf $(LOCALE_DIST) $(LOCALE_GUI)

$(BUILD_GUI_DIR)/Makefile:
	$(CMAKE_CONFIGURE_GUI)

gui-clean:
	@if [ -d $(BUILD_GUI_DIR) ]; then rm -rf $(BUILD_GUI_DIR); fi

gui-rebuild: gui-clean gui

# --- GUI se sondou UI pro harness devtools/gui-harness/ (build-gui-probe/) ---
# Stejné zdroje jako `gui` a navíc src/mzdisk/ui_probe.cpp (CMake MZDSK_UI_PROBE=ON);
# binárka zapisuje prvky UI do souboru z MZDISK_UI_PROBE_FILE. Nedistribuuje se.

gui-probe: libs $(BUILD_GUI_PROBE_DIR)/Makefile locale
	cmake --build $(BUILD_GUI_PROBE_DIR) -j$(JOBS)

$(BUILD_GUI_PROBE_DIR)/Makefile:
	$(CMAKE_CONFIGURE_GUI_PROBE)

gui-probe-clean:
	@if [ -d $(BUILD_GUI_PROBE_DIR) ]; then rm -rf $(BUILD_GUI_PROBE_DIR); fi

# --- Testy (build-tests/, závisí na libs) ---

test: test-libs test-cli

test-libs: libs $(BUILD_TESTS_DIR)/Makefile
	cmake --build $(BUILD_TESTS_DIR) -j$(JOBS)
	@echo ""
	@echo "=== Running C unit tests ==="
	@failed=0; \
	for t in $(BUILD_TESTS_DIR)/test_*$(EXE_SUFFIX); do \
		if [ -x "$$t" ]; then \
			echo ""; \
			$$t || failed=1; \
		fi; \
	done; \
	echo ""; \
	if [ $$failed -ne 0 ]; then \
		echo "*** SOME TESTS FAILED ***"; \
		exit 1; \
	else \
		echo "=== All tests passed ==="; \
	fi

test-cli: cli
	@echo ""
	@echo "=== Running CLI integration tests (synthetic fixtures) ==="
	@failed=0; \
	for t in tests/cli/test_*.sh; do \
		if [ -x "$$t" ] || [ -f "$$t" ]; then \
			echo ""; \
			bash "$$t" </dev/null || failed=1; \
		fi; \
	done; \
	echo ""; \
	if [ $$failed -ne 0 ]; then \
		echo "*** SOME CLI TESTS FAILED ***"; \
		exit 1; \
	else \
		echo "=== All CLI tests passed ==="; \
	fi

# CLI testy s referenčními disky z refdata/dsk/.
# Stejné testy jako `test-cli`, ale USE_REFDATA=1 přepne fixture funkce
# tak, aby místo syntetického disku vrátily cestu do refdata/dsk/.
# Předpokládá, že je adresář refdata/dsk/ dostupný (není součástí repa).
test-cli-refdata: cli
	@if [ ! -d refdata/dsk ]; then \
		echo "*** refdata/dsk/ not found - skipping refdata CLI tests ***"; \
		exit 1; \
	fi
	@echo ""
	@echo "=== Running CLI integration tests (refdata fixtures) ==="
	@failed=0; \
	for t in tests/cli/test_*.sh; do \
		if [ -x "$$t" ] || [ -f "$$t" ]; then \
			echo ""; \
			USE_REFDATA=1 bash "$$t" </dev/null || failed=1; \
		fi; \
	done; \
	echo ""; \
	if [ $$failed -ne 0 ]; then \
		echo "*** SOME CLI TESTS FAILED ***"; \
		exit 1; \
	else \
		echo "=== All CLI tests passed (refdata) ==="; \
	fi

$(BUILD_TESTS_DIR)/Makefile:
	$(CMAKE_CONFIGURE_TESTS)

tests-clean:
	@if [ -d $(BUILD_TESTS_DIR) ]; then rm -rf $(BUILD_TESTS_DIR); fi

# --- Portable distribuce (vše) ---
#
# `portable`      - GUI + CLI včetně HTML dokumentace. HTML se vyrábí cílem
#                   docs-html (aktuální vůči docs/*.md), balík bez HTML nevznikne:
#                   bez python3 nebo modulu `markdown` build skončí chybou.
# `portable-full` - alias `portable`, zachovaný kvůli starším postupům.

portable: portable-gui portable-cli

portable-full: portable

# --- Portable GUI bundle (portable/mzdisk-gui-X.Y.Z/) ---
#
# Sestaví samostatně spustitelnou kopii GUI:
#   - mzdisk binárka
#   - ui_resources/ (fonty, ikony, vlajky)
#   - locale/ (přeložené .mo soubory)
#   - docs/cz/, docs/en/ - příručka GUI (gui-mzdisk.md a gui-mzdisk.html,
#     HTML vždy z cíle docs-html) se snímky v img/; nabídka Help > User Manual
#     (F1) otevírá přednostně HTML
#   - na MSYS2 navíc všechny DLL knihovny z MSYS2 prefixu (SDL3, libintl, ...);
#     bez platné MSYSTEM_PREFIX se balík nesestaví, filtr DLL by s prázdnou
#     hodnotou přibalil i systémové knihovny Windows. Nenajde-li se žádná DLL
#     (ldd z Git Bash vypisuje jiné cesty než MSYS2), skončí sestavení chybou
#   - LICENSE projektu a licenses/ s licencemi vloženého kódu a soupisem README.txt
#     (tools/package_licenses.py); na MSYS2 i licence každé přibalené DLL podle jejího
#     balíku MSYS2 (pacman). Knihovna bez licence balík zastaví.
#
# Výsledek je přenosný adresář, který lze spustit i na stroji bez MSYS2.
# Dokumentace CLI nástrojů (tools-*.md) patří do portable-cli, ne sem.

portable-gui: gui docs-html
ifneq ($(MSYSTEM),)
	@case "$$MSYSTEM_PREFIX" in \
		/?*) ;; \
		*) echo "*** MSYSTEM_PREFIX is '$$MSYSTEM_PREFIX', expected a path like /ucrt64."; \
		   echo "*** Run make from an MSYS2 shell, or add MSYSTEM_PREFIX=/ucrt64 to the command."; \
		   exit 1 ;; \
	esac
endif
	@echo ""
	@echo "=== Building portable GUI in $(PORTABLE_GUI_DIR)/ ==="
	@rm -rf $(PORTABLE_GUI_DIR)
	@mkdir -p $(PORTABLE_GUI_DIR)
	cp $(BUILD_GUI_DIR)/mzdisk$(EXE_SUFFIX) $(PORTABLE_GUI_DIR)/
	cp -r ui_resources $(PORTABLE_GUI_DIR)/
	cp -r $(LOCALE_DIST) $(PORTABLE_GUI_DIR)/
	@mkdir -p $(PORTABLE_GUI_DIR)/docs/cz/img $(PORTABLE_GUI_DIR)/docs/en/img
	cp docs/cz/gui-mzdisk.md $(PORTABLE_GUI_DIR)/docs/cz/
	cp docs/en/gui-mzdisk.md $(PORTABLE_GUI_DIR)/docs/en/
	cp docs/cz/img/*.png $(PORTABLE_GUI_DIR)/docs/cz/img/
	cp docs/en/img/*.png $(PORTABLE_GUI_DIR)/docs/en/img/
	cp docs-html/cz/gui-mzdisk.html $(PORTABLE_GUI_DIR)/docs/cz/
	cp docs-html/en/gui-mzdisk.html $(PORTABLE_GUI_DIR)/docs/en/
ifneq ($(MSYSTEM),)
	@echo "--- Copying MSYS2 DLL libraries ($$MSYSTEM_PREFIX) ---"
	@ldd $(PORTABLE_GUI_DIR)/mzdisk$(EXE_SUFFIX) \
		| awk '{print $$3}' \
		| grep -i "^$$MSYSTEM_PREFIX/" \
		| sort -u \
		| while read dll; do \
			echo "  $$(basename $$dll)"; \
			cp "$$dll" $(PORTABLE_GUI_DIR)/ || exit 1; \
		done
	@ls $(PORTABLE_GUI_DIR)/*.dll >/dev/null 2>&1 || { \
		echo "*** No DLL found under $$MSYSTEM_PREFIX, the package would not start."; \
		echo "*** Git Bash uses its own ldd with different paths. Run make from an MSYS2 UCRT64 shell."; \
		exit 1; }
	python3 tools/package_licenses.py $(PORTABLE_GUI_DIR) --msys2-prefix "$$MSYSTEM_PREFIX"
else
	python3 tools/package_licenses.py $(PORTABLE_GUI_DIR)
endif
	@echo ""
	@echo "=== Done: $(PORTABLE_GUI_DIR)/ ==="

# --- Aplikace pro macOS (portable/mzdisk-gui-X.Y.Z-macos-<arch>.zip) ---
#
# mzdisk.app s přibalenými knihovnami, písmy, překlady a příručkou. Na rozdíl od
# portable-gui ji jde otevřít z Finderu, pustit na ni obraz a běží i bez Homebrew.
# Stavbu popisuje tools/macos_app.py. Jen na macOS.

portable-mac: gui docs-html
	python3 tools/macos_app.py $(BUILD_GUI_DIR)/mzdisk $(MZDISK_GUI_VERSION) screenshot/mzdisk-logo.png docs-html portable

portable-mac-clean:
	@rm -rf $(PORTABLE_GUI_DIR)-macos-*/
	@if [ -d portable ] && [ -z "$$(ls -A portable 2>/dev/null)" ]; then rmdir portable; fi

portable-gui-clean:
	@if [ -d $(PORTABLE_GUI_DIR) ]; then rm -rf $(PORTABLE_GUI_DIR); fi
	@if [ -d portable ] && [ -z "$$(ls -A portable 2>/dev/null)" ]; then rmdir portable; fi

# --- Portable CLI bundle (portable/mzdisk-cli-X.Y.Z/) ---
#
# Sestaví distribuční balík CLI nástrojů:
#   - bin/         - všechny mzdsk-* binárky
#   - LICENSE      - licence projektu (CLI nepřibaluje cizí knihovny)
#   - docs/cz/     - .md a .html dokumentace (česky)
#   - docs/en/     - .md a .html dokumentace (anglicky)
#
# HTML dokumentace je závislost (cíl docs-html), balík bez ní nevznikne.

portable-cli: cli docs-html
	@echo ""
	@echo "=== Building portable CLI in $(PORTABLE_CLI_DIR)/ ==="
	@rm -rf $(PORTABLE_CLI_DIR)
	@mkdir -p $(PORTABLE_CLI_DIR)/bin
	@mkdir -p $(PORTABLE_CLI_DIR)/docs/cz
	@mkdir -p $(PORTABLE_CLI_DIR)/docs/en
	cp $(BUILD_CLI_DIR)/mzdsk-*$(EXE_SUFFIX) $(PORTABLE_CLI_DIR)/bin/
	cp LICENSE $(PORTABLE_CLI_DIR)/
	cp docs/cz/tools-*.md $(PORTABLE_CLI_DIR)/docs/cz/
	cp docs/en/tools-*.md $(PORTABLE_CLI_DIR)/docs/en/
	cp docs-html/cz/tools-*.html $(PORTABLE_CLI_DIR)/docs/cz/
	cp docs-html/en/tools-*.html $(PORTABLE_CLI_DIR)/docs/en/
	@echo ""
	@echo "=== Done: $(PORTABLE_CLI_DIR)/ ==="

portable-cli-clean:
	@if [ -d $(PORTABLE_CLI_DIR) ]; then rm -rf $(PORTABLE_CLI_DIR); fi
	@if [ -d portable ] && [ -z "$$(ls -A portable 2>/dev/null)" ]; then rmdir portable; fi

# --- Release archivy (.zip) ---
#
# `release-gui` vytvoří portable/mzdisk-gui-X.Y.Z.zip z portable/mzdisk-gui-X.Y.Z/.
# `release-cli` vytvoří portable/mzdisk-cli-X.Y.Z.zip z portable/mzdisk-cli-X.Y.Z/.
# Archivy obsahují adresář s verzí v názvu (po unzipu nevytečou soubory).
# Závislost: `cd portable && zip -r ...` zajistí správnou vnitřní strukturu.

release: release-gui release-cli

release-gui: portable-gui
	@echo ""
	@echo "=== Creating $(PORTABLE_GUI_ZIP) ==="
	@rm -f $(PORTABLE_GUI_ZIP)
	@cd portable && zip -rq $(PORTABLE_GUI_NAME).zip $(PORTABLE_GUI_NAME)
	@echo "=== Done: $(PORTABLE_GUI_ZIP) ==="

release-cli: portable-cli
	@echo ""
	@echo "=== Creating $(PORTABLE_CLI_ZIP) ==="
	@rm -f $(PORTABLE_CLI_ZIP)
	@cd portable && zip -rq $(PORTABLE_CLI_NAME).zip $(PORTABLE_CLI_NAME)
	@echo "=== Done: $(PORTABLE_CLI_ZIP) ==="

release-clean:
	@rm -f portable/mzdisk-gui-*.zip portable/mzdisk-cli-*.zip
	@if [ -d portable ] && [ -z "$$(ls -A portable 2>/dev/null)" ]; then rmdir portable; fi

# --- HTML dokumentace (docs/*/*.md -> docs-html/*/*.html) ---

DOCS_MD   := $(wildcard docs/*/*.md)
DOCS_HTML := $(patsubst docs/%.md,docs-html/%.html,$(DOCS_MD))
# Obrázky dokumentace (snímky příručky GUI) se kopírují vedle HTML,
# aby relativní odkazy img/*.png fungovaly i v docs-html/.
DOCS_IMG      := $(wildcard docs/*/img/*.png)
DOCS_HTML_IMG := $(patsubst docs/%,docs-html/%,$(DOCS_IMG))

docs-html: $(DOCS_HTML) $(DOCS_HTML_IMG)

# Kontrola nástroje: srozumitelná chyba místo tracebacku. Volá se jen
# v receptu převodu, takže aktuální docs-html/ python nepotřebuje.
DOCS_HTML_CHECK = python3 -c "import markdown" 2>/dev/null || { \
		echo "Error: HTML docs need python3 with the 'markdown' module" >&2; \
		echo "       (MSYS2: pacman -S \$$MINGW_PACKAGE_PREFIX-python-markdown," >&2; \
		echo "        elsewhere: python3 -m pip install markdown)" >&2; \
		exit 1; }

docs-html-deps:
	@$(DOCS_HTML_CHECK)

docs-html/%.html: docs/%.md tools/md2html.py
	@$(DOCS_HTML_CHECK)
	@mkdir -p $(dir $@)
	python3 tools/md2html.py $< $@

docs-html/%.png: docs/%.png
	@mkdir -p $(dir $@)
	cp $< $@

docs-html-clean:
	@if [ -d docs-html ]; then rm -rf docs-html; fi

# --- Čištění ---
#
# `clean` maže jen to, co vyrábí build. Zipy v portable/ nechává: mohou to být
# kopie vydaných balíků; maže je jen `release-clean`. Mimo build zůstává také
# refdata/ a nastavení GUI (mzdisk.ini).

# Adresáře balíků všech verzí v portable/ (GUI, CLI i macOS), soubory ne.
portable-clean:
	@if [ -d portable ]; then \
		find portable -mindepth 1 -maxdepth 1 -type d -name 'mzdisk-*' -exec rm -rf {} +; \
		if [ -z "$$(ls -A portable 2>/dev/null)" ]; then rmdir portable; fi; \
	fi

# Ukázkové disky pro snímky dokumentace (devtools/sample-disks/make-sample-disks.sh).
samples-clean:
	@rm -rf build-samples

# Mezipaměť Pythonu ze skriptů v devtools/, tools/ a tests/.
pycache-clean:
	@find devtools tools tests -type d -name __pycache__ -prune -exec rm -rf {} + 2>/dev/null; true

clean: libs-clean cli-clean gui-clean gui-probe-clean tests-clean locale-clean portable-clean docs-html-clean samples-clean pycache-clean

rebuild: clean libs cli gui
