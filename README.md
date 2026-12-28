<div align="right">
<b>English</b> | <a href="README_cz.md">Čeština</a>
</div>

<p align="center">
  <img src="screenshot/mzdisk-logo.png" alt="mzdisk logo" width="320">
</p>

<h1 align="center">mzdisk</h1>

<p align="center">
  <b>Tools and GUI for managing disk images of Sharp MZ computers</b><br>
  <sub>MZ-700 &middot; MZ-800 &middot; MZ-1500</sub>
</p>

<p align="center">
  <a href="docs/en/Changelog.md"><img src="https://img.shields.io/badge/GUI%20ver.-0.9.0-brightgreen" alt="GUI 0.9.0"></a>
  <a href="docs/en/Changelog.md"><img src="https://img.shields.io/badge/CLI%20ver.-0.9.0-brightgreen" alt="CLI 0.9.0"></a>
  <a href="https://github.com/michalhucik/mzdisk/actions/workflows/ci.yml"><img src="https://github.com/michalhucik/mzdisk/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <img src="https://img.shields.io/badge/license-GPLv3-blue" alt="GPLv3">
  <img src="https://img.shields.io/badge/platforms-Linux%20%7C%20Windows%20%7C%20macOS-lightgrey" alt="platforms">
  <img src="https://img.shields.io/badge/Sharp%20MZ-700%20%7C%20800%20%7C%201500-orange" alt="Sharp MZ">
  <img src="https://img.shields.io/badge/language-C11%20%2F%20C%2B%2B17-purple" alt="C11 / C++17">
</p>

---

## What is mzdisk

**mzdisk** is a toolkit for working with floppy disk images (DSK) and Quick Disk images
(QDF, MZQ) of Sharp MZ computers.
The project provides:

- a **GUI application** (`mzdisk`) for convenient interactive disk management,
- a **set of eight CLI tools** (`mzdsk-*`) for scripting and batch operations,
- **shared C libraries** for integration into your own projects.

Supported file systems:

- **FSMZ** - the original MZ-BASIC format with inverted data and an IPLPRO bootstrap,
- **CP/M 2.x** - presets SD by Jiří Lamač - LEC (1988, 89), HD by LuckySoft (1993), SD2S, HD2S, custom DPB,
  and existing Sharp P-CP/M80 disks (8x512 and 10x512 B sectors),
- **MRS** - FAT-based file system by Vlastimil Veselý - TRIPS (1993).

Quick Disk images in the QDF and MZQ formats are supported too (the GUI and `mzdsk-qd`):
file listing, track view, import and export of MZF and MZT files, replacing and reordering
files, compacting, format and conversion between the two formats. Files are edited only on
images without findings; files of a damaged image can be recovered into a new image.

> **Why is Quick Disk here, of all places?**
>
> I am well aware that a Quick Disk is more of a tape than a disk: the data sits on a single spiral
> track and is read strictly in order, just like from a cassette. Its images would therefore fit better
> in my other project, [TapeMZ](https://github.com/michalhucik/TapeMZ), than in a tool for images
> of block device media. In the end, what won was that it has "Disk" in its name and it really does
> look like a floppy :)

> **Historical note**
>
> mzdisk is the continuation and full successor of my older project **FSTOOLS**,
> which has been dormant for more than ten years. If you have been using FSTOOLS,
> mzdisk replaces it in every aspect - it adds support for more file systems,
> a graphical interface, and a modern code base.

---

## GUI at a glance

<p align="center">
  <img src="screenshot/mzdisk-collage.png" alt="mzdisk: FSMZ directory, hexdump, CP/M block map and a Quick Disk track" width="100%">
</p>

Every image has its own window. Detailed screenshots of the panels are in
[mzdisk GUI application](#mzdisk-gui-application).

---

## Key features

### Supported formats and disks
- DSK container: Extended CPC DSK format
- File systems: FSMZ, CP/M 2.x (SD/HD/SD2S/HD2S + custom DPB), MRS
- Automatic FS detection from geometry and content
- Automatic detection and handling of data inversion (FSMZ, MRS)
- Quick Disk images: QDF and MZQ

### File operations
- Browsing the contents of all supported file systems
- Import and export of files, MZF containers
- Delete, rename, lock (attributes on CP/M)
- Drag &amp; drop of files **between windows** (including cross-FS conversion via MZF)
- Format, defragmentation and repair tools

### Low-level operations
- DSK container editing (tracks, sector IDs, gap, filler, FDC status)
- Disk geometry editing, bootstrap (IPLPRO) editing
- Raw access to sectors and blocks
- Hex editor with optional inversion and nine encodings (Raw, Sharp MZ EU/JP
  to UTF-8 and ASCII, CG-ROM glyphs CG1/CG2)

### Sharp MZ character sets
- Conversion between Sharp MZ ASCII and UTF-8 (EU and JP variants)
- Display of pixel-art glyphs from CG-ROM (font `mzglyphs.ttf`,
  four character sets EU1/EU2/JP1/JP2)
- Editing text in Sharp MZ encoding directly in the hex editor

### Multi-window features
- Multi-window: up to **16 disks open simultaneously** in a single instance
- Each window has its own menu bar, toolbar, and status bar
- A separate OS window per session (multi-viewport)
- Independent Open/Save/Close operations at window level
- Files can also be opened as program arguments, or by dropping them on the program icon or
  into a window; if mzdisk is already running, it opens them (`--new-process` starts
  a separate program)

---

## mzdisk GUI application

The screenshots show sample disks with neutral content generated by a script. A full
description is in the [GUI manual](docs/en/gui-mzdisk.md).

### Directory

Files on a CP/M disk with user areas, attributes and a detail column. FSMZ, MRS and
Quick Disk use the same panel.

<p align="center">
  <img src="screenshot/mzdisk-dir-cpm.png" alt="CP/M directory" width="100%">
</p>

### Block Map

Which disk blocks belong to which file.

<p align="center">
  <img src="screenshot/mzdisk-map-cpm.png" alt="CP/M Block Map" width="100%">
</p>

### Hexdump

Editor of sectors and blocks with automatic inversion and a cursor inspector.

<p align="center">
  <img src="screenshot/mzdisk-hexdump.png" alt="Hexdump in edit mode" width="100%">
</p>

### Quick Disk

File directory and a view of the track with blocks, checksums and owners.

<p align="center">
  <img src="screenshot/mzdisk-qd-dir.png" alt="Quick Disk Directory panel" width="100%">
</p>

<p align="center">
  <img src="screenshot/mzdisk-qd-track.png" alt="Quick Disk Track panel" width="100%">
</p>

<details>
<summary><b>More windows: floppy disks</b></summary>

Start screen with recent files:

<p align="center">
  <img src="screenshot/mzdisk-start.png" alt="Start screen" width="100%">
</p>

New disk (floppy disk or Quick Disk):

<p align="center">
  <img src="screenshot/mzdisk-new-disk.png" alt="Create New Disk window" width="100%">
</p>

FSMZ directory with file names in CG-ROM glyphs:

<p align="center">
  <img src="screenshot/mzdisk-dir-fsmz.png" alt="FSMZ directory with CG-ROM glyphs" width="100%">
</p>

MRS directory with the file header:

<p align="center">
  <img src="screenshot/mzdisk-dir-mrs.png" alt="MRS directory" width="100%">
</p>

Info - geometry, usage and bootstrap:

<p align="center">
  <img src="screenshot/mzdisk-info.png" alt="Info panel" width="100%">
</p>

Geometry - track table and editing of the selected track:

<p align="center">
  <img src="screenshot/mzdisk-geometry.png" alt="Geometry panel" width="100%">
</p>

Boot Sector with the IPLPRO bootstrap:

<p align="center">
  <img src="screenshot/mzdisk-boot.png" alt="Boot Sector panel" width="100%">
</p>

Maintenance - check, defragmentation and format:

<p align="center">
  <img src="screenshot/mzdisk-maint.png" alt="Maintenance panel" width="100%">
</p>

Raw I/O - export and import of sectors or blocks:

<p align="center">
  <img src="screenshot/mzdisk-raw-io.png" alt="Raw I/O window" width="100%">
</p>

Settings:

<p align="center">
  <img src="screenshot/mzdisk-settings.png" alt="Settings window" width="100%">
</p>

</details>

<details>
<summary><b>More windows: Quick Disk</b></summary>

Info - free space and findings:

<p align="center">
  <img src="screenshot/mzdisk-qd-info.png" alt="Quick Disk Info panel" width="100%">
</p>

Hexdump of the whole image:

<p align="center">
  <img src="screenshot/mzdisk-qd-hexdump.png" alt="Quick Disk Hexdump panel" width="100%">
</p>

Maintenance - check, conversion, compacting, expert repairs and recovery of files:

<p align="center">
  <img src="screenshot/mzdisk-qd-maint.png" alt="Quick Disk Maintenance panel with the Recover files dialog" width="100%">
</p>

</details>

### GUI technologies
- **SDL3** for windows and input
- **Dear ImGui** with the multi-viewport and docking branch
- **OpenGL** backend
- Fully localizable interface (locales)

---

## CLI tools

Eight specialized binaries, each focused on a single layer
or a single file system. All of them are part of the portable distribution.

| Tool | Description | Documentation |
|---|---|---|
| `mzdsk-info` | Read-only DSK inspection - geometry, map, boot sector, hexdump | [docs/en/tools-mzdsk-info.md](docs/en/tools-mzdsk-info.md) |
| `mzdsk-create` | Creation of new DSK images (presets basic / cpm-sd / cpm-hd / mrs / lemmings + custom geometry) | [docs/en/tools-mzdsk-create.md](docs/en/tools-mzdsk-create.md) |
| `mzdsk-dsk` | DSK container diagnostics and editing (info, tracks, check, repair, edit-header, edit-track) | [docs/en/tools-mzdsk-dsk.md](docs/en/tools-mzdsk-dsk.md) |
| `mzdsk-fsmz` | Complete FSMZ management (dir, get/put, bootstrap, format, repair, defrag) | [docs/en/tools-mzdsk-fsmz.md](docs/en/tools-mzdsk-fsmz.md) |
| `mzdsk-cpm` | Complete CP/M management (dir, get/put/era/ren, attr, map, dpb, format) | [docs/en/tools-mzdsk-cpm.md](docs/en/tools-mzdsk-cpm.md) |
| `mzdsk-mrs` | MRS operations (info, dir, fat, init, defrag) | [docs/en/tools-mzdsk-mrs.md](docs/en/tools-mzdsk-mrs.md) |
| `mzdsk-raw` | Raw access to sectors and blocks, geometry modification | [docs/en/tools-mzdsk-raw.md](docs/en/tools-mzdsk-raw.md) |
| `mzdsk-qd` | Quick Disk images (QDF, MZQ): info, dir, blocks, check, get/put (MZF, MZT, raw data), rename, replace, reorder, delete, create, format, compact, convert, recover, expert repairs (patch, fix-crc, set-count, export-range) | [docs/en/tools-mzdsk-qd.md](docs/en/tools-mzdsk-qd.md) |

Options supported across all tools:

- `--output json|csv` (`-o`) - machine-readable output (for scripting)
- `--charset eu|jp|utf8-eu|utf8-jp` - file name conversion
- `--dump-charset raw|eu|jp|utf8-eu|utf8-jp` - character mode in the hexdump

---

## Quick start

```bash
# Create a new CP/M SD disk
mzdsk-create --preset cpm-sd my.dsk

# Inspect the contents with automatic FS detection
mzdsk-info my.dsk --map

# Import an MZF file into an FSMZ disk
mzdsk-fsmz basic.dsk put program.mzf

# Launch the GUI (each additional file gets its own window)
mzdisk basic.dsk games.qdf
```

---

## Installation and build

### Binaries (Windows)

Pre-built portable ZIP archives for Windows are available
in [GitHub Releases](https://github.com/michalhucik/mzdisk/releases).

The portable distribution contains two separate folders:

- `mzdisk-gui-<version>/` - GUI application + all required DLLs and UI resources + GUI manual
  (`docs/cz`, `docs/en`, `gui-mzdisk.md` with screenshots)
- `mzdisk-cli-<version>/` - CLI tools + documentation (`.md`, optionally `.html`)

### Build from source

Prerequisites:

- CMake 3.16+
- C compiler with C11 support (GCC 10+ or Clang 12+)
- For the GUI additionally: SDL3 and OpenGL
- On Linux the GUI asks SDL for the `x11` video driver (separate windows work only with it), so
  in a Wayland session keep `xwayland` installed, and SDL3 built from source needs the X11
  development packages; see "Linux: separate windows and Wayland" in `docs/en/gui-mzdisk.md`
- Linux, Windows (MSYS2 / MinGW-w64) or macOS
- On macOS: install `sdl3`, `gettext` and GNU `coreutils` from Homebrew
  and set `CMAKE_PREFIX_PATH="$(brew --prefix gettext)"`. For `make test` also put
  `$(brew --prefix coreutils)/libexec/gnubin` first in `PATH`; some CLI tests fail with the system `stat`, `wc` and `od`. `make portable-mac` builds
  `mzdisk.app`, which starts from Finder and does not need Homebrew

```bash
# Shared libraries
make libs

# CLI tools
make cli

# GUI application
make gui

# Portable distribution (GUI + CLI, Markdown and HTML docs;
# requires python3 and the `markdown` Python module)
make portable

# The mzdisk.app application in a ZIP (macOS only)
make portable-mac

# HTML documentation only (generated from docs/*/*.md)
make docs-html

# Tests (1835 tests - libraries, GUI logic, CLI integration)
make test

# Install the CLI tools and their documentation (default /usr/local;
# override with PREFIX=, BINDIR=, DOCDIR=, DESTDIR=)
make install
make uninstall
```

> **Note:** `make install` installs only the CLI tools and their
> documentation. The GUI application is not installed - it is a
> self-contained folder (`make portable-gui`) that you copy wherever
> you like.

> **Note:** The portable and release targets always generate the HTML
> documentation (`docs-html`) and include it in the bundle, so they need
> python3 with the `markdown` module (MSYS2:
> `mingw-w64-ucrt-x86_64-python-markdown`); without it the build stops with
> an error. `make portable-full` is kept as an alias of `make portable`.

Build outputs:

- `build-libs/` - static libraries `.a`
- `build-cli/` - eight CLI binaries
- `build-gui/mzdisk` (Linux, macOS) or `build-gui/mzdisk.exe` (Windows)
- `build-tests/` - test binaries
- `portable/` - distribution folders

### Continuous integration (CI)

Every push and pull request to the `main` branch on GitHub runs the
[`.github/workflows/ci.yml`](.github/workflows/ci.yml) workflow (GitHub Actions):

- **Linux (Ubuntu)** - `make libs`, `make cli`, `make gui`, `make test`, then the GUI is started
  under a virtual X server and saves three screenshots (SDL3 is built from source and cached)
- **macOS** - `make libs`, `make cli`, `make gui`, `make test`, `make portable-mac`; `mzdisk.app` is then started,
  saves three screenshots and opens files the same way Finder passes them
- **Windows (MSYS2 UCRT64)** - `make libs`, `make cli`, `make gui`, `make test`,
  `make portable-gui` (checks that the package contains the GUI manual, HTML included, with screenshots)

CI uses the same Makefile targets as a local build. On macOS it takes
SDL3, `gettext` (libintl) and GNU `coreutils` from Homebrew. The current status is shown by the CI badge at the top
of this file; individual runs are listed on the
[Actions](https://github.com/michalhucik/mzdisk/actions) tab.

---

## Documentation

- [GUI manual (en)](docs/en/gui-mzdisk.md) &middot; [GUI manual (cz)](docs/cz/gui-mzdisk.md)
- [CLI tools documentation (en)](docs/en/) - `tools-mzdsk-*.md`
- [CLI tools documentation (cz)](docs/cz/)
- [Changelog (en)](docs/en/Changelog.md) &middot; [Changelog (cz)](docs/cz/Changelog.md)

---

## License and disclaimer

The project is distributed under the **GPLv3** license without any warranty.
The GUI packages also contain third-party code, libraries and fonts under their
own licenses; the list and the license texts are in `licenses/README.txt`
inside the package.

> ⚠️ **Always work on a copy of the DSK image, never on the original.**
> The author of the project provides no warranty and is not liable for any
> loss or damage of data caused by using the tools of the mzdisk project.

---

## Author

**Michal Hučík** - [github.com/michalhucik](https://github.com/michalhucik)

Thanks go to all the authors of the historical file system specifications
of the Sharp MZ computers and to the retro community that keeps these
machines alive.
