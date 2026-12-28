# Changelog

## 2026-12-28

### GUI fixes from the first macOS feedback, licences in the packages

A bugfix release. Only the GUI changes. The CLI tools are the same as
in 0.9.0, only their package is new (it now contains the licence). Some
of the fixes were already in the replacement GUI 0.9.0 builds `-r2` and
`-r3`.

**GUI**

- **Dragging a file longer than 64 KB** between CP/M and MRS disks used
  to fail with "Invalid parameter". Such a file is now transferred
  directly, with its name, CP/M attributes and MRS addresses. It does
  not fit on FSMZ or Quick Disk, and the error window says so. Put from
  the computer to CP/M and MRS accepts files over 64 KB.
- **macOS:** menus, the shortcut overview and button tips show ⌘
  instead of Ctrl. File dialogs no longer start in "/" when the program
  is launched from Finder, but in Documents (or the last used folder).
- **macOS:** sharp text on Retina displays. A new disk window is a
  separate window of the same size as the main one right away, and the
  FSMZ and MRS directories in it show file names.
- Starting in the folder of another program with its own
  `ui_resources/` (such as the emulator) no longer shows a window
  without the logo and fonts: resources are looked up next to the
  program first.
- A minimised main window no longer stops the windows of other disks.
- File dialog: a folder with a file named with `%s` no longer crashes
  the program; Shift selection and Ctrl+A fixed.
- An incompletely written settings file (full disk) no longer replaces
  the existing one.
- Linux and macOS: a second launch hands over a long list of files even
  on a slow machine.
- New option `mzdisk --version` prints the version and exits without a
  window.

**Packages**

- The GUI package, `mzdisk.app` and the CLI package contain the
  project's `LICENSE`. The GUI also has a `licenses/` folder with the
  licences of the embedded code, fonts, images and every bundled
  library.
- `make help` lists the build targets, `make clean` removes everything
  the build produces (it keeps the zips in `portable/`).

**Release:**

- **mzdisk GUI v0.9.1**
- **mzdisk CLI v0.9.1** (tools unchanged from 0.9.0)

**Versions changed in this release:**

No tool or library versions changed.

## 2026-12-18

### Quick Disk, a new user interface and safer file handling

A major release. mzdisk now handles Quick Disk images, the GUI has been
redesigned, and many fixes protect your data when saving, exporting and
moving files between disks.

**What to watch for when upgrading from 0.8.3**

- **`mzdsk-raw get`, `put` and `dump`** in automatic mode now invert the
  data according to the filesystem (FSMZ, MRS, P-CP/M80 10x512).
  Previously they read and wrote it as stored on the medium. Use
  `--noinv` for raw data. On 16x256 B tracks `--inv` and `--noinv` used
  to work the other way round.
- **`mzdsk-fsmz boot get`** does not overwrite an existing file without
  `--overwrite`, same as `get`. `boot --ftype` accepts only type `03`;
  the ROM does not boot any other.
- **`mzdsk-dsk repair`** leaves the file untouched when the image
  contains an error that cannot be repaired.
- **`Free:` on FSMZ** in `mzdsk-fsmz` and `mzdsk-info` (and
  `free_blocks` in JSON and CSV) shows the same number as `DIR` in the
  disk BASIC, previously one block more.
- **GUI settings** are now stored in the user folder instead of the
  working directory. The first start takes over the old files and leaves
  them unchanged.

**Quick Disk (QDF and MZQ)**

- **New tool `mzdsk-qd`:** listing files and blocks, checking,
  transferring files as MZF, MZT and raw data, renaming, replacing,
  reordering and deleting files, creating and formatting images,
  compacting, converting between QDF and MZQ, recovering files from a
  damaged image (`recover`) and expert changes of image bytes.
- **The GUI** opens a Quick Disk image just like a floppy. It offers the
  panels Info, Track (a map of the track with blocks and gaps), Hexdump,
  Directory and Maintenance. New images are created in the New Disk
  window.
- **Drag and drop** also works between Quick Disks and floppies. A move
  (Ctrl) deletes the source only after all files have been written to
  the target and verified, and tells you beforehand what the conversion
  would lose.
- Files can be changed only in an image without findings. Conversion, recovery and
  expert changes always write to a new file, never to the source.
- `mzdsk-info` recognises a Quick Disk image and prints its summary.

**GUI - new interface**

- **New look:** a single dark theme, new fonts and icons. Settings offers
  only the scale 75-150 %; the theme and font options are gone.
- **Left navigation instead of tabs:** Info, Geometry, Boot Sector, Block
  Map, Hexdump, Directory and Maintenance, also with Ctrl+1 to Ctrl+7.
- **CP/M, FSMZ and MRS directories** share the same controls:
  file-manager selection, a name filter, a context menu, the Delete and
  F2 keys and a column with file details.
- **Block Map** replaces Alloc Map and FAT Map and colours blocks by
  file. **Geometry** combines the track overview with track editing.
- **Hexdump** has a cursor inspector and automatic inversion. Unsaved
  edits are not lost: the program asks before closing, saving or moving
  elsewhere.
- **Dialogs** are consistent. Enter never confirms an irreversible
  action, and errors show the file and the reason in the program
  language.
- **The manual** is part of the package and opens with F1. The Help menu
  also lists the keyboard shortcuts.

**GUI - files and windows**

- **Opening files from outside:** an image can be passed as a parameter,
  opened with "Open with" or dropped into a window. An MZF dropped on the
  directory is stored on the disk. A second start hands the file over to
  the running program; `--new-process` starts a separate one.
- **The file dialog** remembers recent folders and supports bookmarks.
- **Save asks** when another program or window has changed the file on
  disk in the meantime. Save As, New Disk and Get do not overwrite a file
  that is open in another window.
- **Put and Get ask when a name already exists** whether to skip, rename
  or overwrite. If the new file does not fit on the disk when
  overwriting, the old one stays there.
- **During defragmentation** the window cannot be closed or saved, and
  quitting the program can wait until it finishes.
- **Linux:** separate windows also work in a Wayland session (through
  XWayland).
- **macOS:** the GUI can now be built. The automated tests pass, but it
  has not been tried by hand yet. Shortcuts use Cmd instead of Ctrl
  there.

**CLI, formats and libraries**

- **Safe DSK saving** (CLI and GUI): before the original is overwritten,
  a complete copy `<name>.rescue-<date>-<time>.<ext>` is written next to
  it and deleted after success. On failure the tool prints where the copy
  was left. The volume therefore needs space for the copy as well.
- **BASIC files 03h (BSD) and 04h (BRD) on FSMZ:** `mzdsk-fsmz` and the
  GUI respect their actual layout on the disk. Previously `era` and
  `repair` could release blocks of other files and `defrag` damaged these
  files.
- **Sharp P-CP/M80:** existing 8x512 and 10x512 disks are recognised and
  can be read and written (`--format pcpm80` and `pcpm80-10`). New ones
  are not created.
- **Truncated and non-standard DSK:** `mzdsk-dsk check` detects a missing
  end of the image and `repair` fills it in. Images with sectors of
  different sizes are read and written correctly, and `repair` no longer
  shortens them.
- **Full volume:** exporting a file and creating a disk end with an
  error. Previously they reported success and left a truncated file.
- **Get into an existing longer file** replaces its whole content, and
  never overwrites the image it reads from.
- **Renaming on CP/M and MRS** rejects wildcards and control characters.
- **JSON** prints UTF-8 names correctly (`--charset utf8-*`).

**Build**

- The GUI and CLI packages always contain the HTML documentation, so the
  build needs Python 3 with the `markdown` module.
- CI builds and tests the GUI as well, on Linux, macOS and Windows.

**Release:**

- **mzdisk GUI v0.9.0**
- **mzdisk CLI v0.9.0**

**Versions changed in this release:**

| Component              | Version          |
|------------------------|------------------|
| `mzdsk-cpm`            | 1.19.1 -> 1.21.1 |
| `mzdsk-create`         | 1.2.5 -> 1.2.7   |
| `mzdsk-dsk`            | 1.6.0 -> 1.7.1   |
| `mzdsk-fsmz`           | 1.14.3 -> 1.15.3 |
| `mzdsk-info`           | 1.4.6 -> 1.6.1   |
| `mzdsk-mrs`            | 2.12.1 -> 2.12.3 |
| `mzdsk-qd`             | new, 1.3.2       |
| `mzdsk-raw`            | 2.2.10 -> 2.3.2  |
| `dsk` (lib)            | 2.1.0 -> 2.3.0   |
| `dsk_tools` (lib)      | 3.4.0 -> 3.7.0   |
| `generic_driver` (lib) | 2.1.5 -> 2.2.1   |
| `mzdsk_cpm` (lib)      | 2.6.0 -> 2.9.0   |
| `mzdsk_detect` (lib)   | 1.0.0 -> 1.3.0   |
| `mzdsk_global` (lib)   | 1.3.0 -> 2.1.0   |
| `mzdsk_ipldisk` (lib)  | 1.5.1 -> 1.7.3   |
| `mzdsk_mrs` (lib)      | 2.6.0 -> 2.7.0   |
| `mzdsk_qd` (lib)       | new, 1.13.2      |
| `mzdsk_tools` (lib)    | 1.2.0 -> 1.2.1   |
| `mzf` (lib)            | 2.0.2 -> 2.1.2   |
| `output_format` (lib)  | 1.1.1 -> 1.1.2   |
| `qd` (lib)             | new, 0.4.2       |

Other libraries unchanged.

## 2026-11-14

### Sector data length in DSK images, make install

Bugfix release.

- **DSK images now carry the sector data length.** The Extended CPC
  DSK format stores the actual data length of each sector in its
  Sector Info (offset 6-7). The mzdisk tools used to leave the field
  zero, so every image they created declared zero-length sectors. The
  mzdisk tools read such images fine, but programs that rely on the
  field may see the sectors as empty. The length is now written when
  an image is created and when its geometry is changed (CLI and GUI).
- **Fixing older images:** `mzdsk-dsk <image.dsk> repair` fills in the
  missing lengths. Sector data, sector IDs and FDC statuses are left
  untouched.
- **`mzdsk-dsk check`** reports a zero length as the repairable error
  `ZERO_DATALEN`. **Behaviour change:** `check` therefore returns 1 on
  an image created by an older version until `repair` is run.
- **`mzdsk-dsk tracks`** prints a new `DataLen` column for sectors.
- **`make install` and `make uninstall`:** umbrella targets that
  install the CLI tools and their documentation (`install-cli` +
  `install-cli-docs`). The GUI is not installed; it is distributed as
  the folder produced by `make portable-gui`.
- **Tests:** temporary directories are taken from the environment
  (`TMPDIR`, `TEMP`, `TMP`) instead of a hard-coded `/tmp`; on Windows
  the tests no longer need a `\tmp` directory on the current drive.

**Release:**

- **mzdisk GUI v0.8.3**
- **mzdisk CLI v0.8.3**

**Versions changed in this release:**

| Component         | Version        |
|-------------------|----------------|
| `mzdsk-dsk`       | 1.5.7 -> 1.6.0 |
| `dsk` (lib)       | 2.0.7 -> 2.1.0 |
| `dsk_tools` (lib) | 3.3.0 -> 3.4.0 |

Other CLI tools and libraries unchanged.

## 2026-11-10

### FSMZ file type fixes, macOS build and CI

Bugfix release.

- **`mzdsk-fsmz chtype`** rejects type `00`. It used to be accepted
  and marked the entry as deleted: the file disappeared from the
  directory while its blocks stayed allocated. The valid range is
  `01`-`FF`, same as for `set --ftype`.
- **GUI, FSMZ directory:** file type `05` was shown as "BRD" (same as
  `04`); the correct mnemonic is "RB".
- **CLI documentation:** fixed the file type mnemonics and the `dir`
  output example for `mzdsk-fsmz`, the sector ID in the Lemmings
  example for `mzdsk-raw` and the `--format-basic` example; added the
  `--overwrite` and `--yes` / `-y` options for `mzdsk-fsmz`,
  `mzdsk-cpm` and `mzdsk-mrs`. The README said `--format json|csv`
  instead of the correct `--output json|csv`.
- **macOS:** the libraries, CLI tools and tests now build on macOS.
  The GUI is not built there yet.
- **CI:** every push to `main` on GitHub builds the project and runs
  the tests on Linux, macOS and Windows (GitHub Actions).
- The `sharpmz_ascii` library was upgraded to 2.2.1 (new KOI8-CS and
  display code character sets; mzdisk does not use them yet, tool
  behaviour is unchanged).

**Release:**

- **mzdisk GUI v0.8.2**
- **mzdisk CLI v0.8.2**

**Versions changed in this release:**

| Component             | Version          |
|-----------------------|------------------|
| `mzdsk-fsmz`          | 1.14.2 -> 1.14.3 |
| `sharpmz_ascii` (lib) | 2.1.1 -> 2.2.1   |

Other CLI tools and libraries unchanged.

## 2026-05-27

### Fix reading MRS disks with original layout (Veselý 1993)

Bugfix release - fixes reading of disks formatted by the original
MRS driver (typically 720 KB DSK images with 54+ files). Before the
fix, the directory listing contained bogus entries assembled from
FAT bytes, and files with data blocks >= 1024 were unreadable
("Format error" in the GUI on export).

**Release:**

- **mzdisk GUI v0.8.1**
- **mzdisk CLI v0.8.1**

**Versions changed in this release:**

| Component          | Version          |
|--------------------|------------------|
| `mzdsk-mrs`        | 2.12.0 -> 2.12.1 |
| `mzdsk_mrs` (lib)  | 2.5.0 -> 2.6.0   |

Other CLI tools and libraries unchanged.

## 2026-04-22

### Public release on GitHub

First public release of the **mzdisk** project - a set of tools
and a GUI application for managing disk images of Sharp MZ-700,
Sharp MZ-800 and Sharp MZ-1500 computers. The project is the
successor of the older **FSTOOLS** and fully replaces it.

**Release:**

- **mzdisk GUI v0.8.0**
- **mzdisk CLI v0.8.0**

**Versions of the individual CLI tools in this release:**

| Tool           | Version |
|----------------|---------|
| `mzdsk-info`   | 1.4.6   |
| `mzdsk-create` | 1.2.5   |
| `mzdsk-dsk`    | 1.5.7   |
| `mzdsk-fsmz`   | 1.14.2  |
| `mzdsk-cpm`    | 1.19.1  |
| `mzdsk-mrs`    | 2.12.0  |
| `mzdsk-raw`    | 2.2.10  |
