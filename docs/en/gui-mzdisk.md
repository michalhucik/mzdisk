# mzdisk - GUI Manual

Application version: 0.9.1. Part of the [mzdisk](https://github.com/michalhucik/mzdisk/) project.

> **Disclaimer:** Always work on a copy of your DSK image, never on the
> original. The author provides no warranty and accepts no liability for
> data loss or damage resulting from use of the mzdisk project tools.
> Distributed under the GPLv3 license, without warranty.

mzdisk is a graphical manager of Sharp MZ disk images (MZ-700, MZ-800, MZ-1500) in the
Extended CPC DSK format. It shows the disk geometry, the boot sector, a map of blocks and
a hexdump of sectors, and it manages files on three filesystems:

- **FSMZ** - the MZ-BASIC disk format (Sharp MZ ASCII names, MZF files),
- **CP/M** - Sharp LEC CP/M 2.2 (SD and HD formats) and existing Sharp P-CP/M80 disks
  (8x512B and 10x512B with inverted data),
- **MRS** - the MRS filesystem.

It also opens Quick Disk images (QDF and MZQ) and manages their files, see
[Quick Disk](#quick-disk).

The same operations are available on the command line in the `mzdsk-*` tools (see
[Where to go next](#7-where-to-go-next)).

The screenshots in this manual show small sample disks with neutral content, created for
this manual with the CLI tools (`mzdsk-create`, `mzdsk-fsmz`, `mzdsk-cpm`, `mzdsk-mrs`,
`mzdsk-qd`). The disk files (`sample-fsmz.dsk`, `sample-cpm.dsk`, `sample-mrs.dsk`,
`sample-lemmings.dsk`, `sample-qd.qdf`) are not part of the distribution.

## 1. Starting mzdisk

Run `mzdisk` (on Windows `mzdisk.exe`). The application looks for its fonts and icons
(`ui_resources/`) and translations (`locale/`) first in the program directory and,
if they are not there, in the current working directory. The portable package can therefore also be
started from a shortcut or from another directory. mzdisk is not installed system wide.

Disks are opened from the menu, from the start screen, by dropping a file on a window, or as
a parameter:

```
mzdisk [options] [file...]
```

The first file opens in the main window, every other one in a new window. Dropping images on
the icon of the program or of its shortcut and the system command Open with do the same.

**Second start.** If mzdisk is already running, another start hands the files over to it and
ends. The file opens in an empty window, otherwise in a new one; if it is already open, its
window is only raised. A start without a file opens a new empty window. The option
`--new-process` or File > Duplicate Process starts a separate program. If you add the option to
a shortcut, it also applies to files dropped on its icon. Programs with different settings
folders (`MZDISK_CONFIG_DIR`) do not know about each other.

**Dropping files on a window.** A disk image opens in the window you dropped it on if that
window is empty, otherwise in a new one. MZF files dropped on a window showing the Directory
panel are stored on the disk in that window; mzdisk asks if a name already exists. Elsewhere an
MZF file cannot be opened.

| Option | Description |
|--------|-------------|
| `--new-process` | Starts a separate program even if mzdisk is already running. |
| `--version` | Only prints the version (`mzdisk 0.9.1`) and exits without opening a window. Works only as the sole option. |
| `--` | End of options: everything after it is a file, even if it starts with a dash. |
| `--console` | Windows only: opens a console window for diagnostic output (errors and warnings go to stderr). |
| `--ui-dpi-scale X` | Sets the display scale from 0.5 to 4.0 instead of the value reported by the monitor. The UI scale from Settings is applied on top of it. |
| `--video-driver D` | SDL video driver. `auto` (default): on Linux and BSD `x11` (through XWayland) with `wayland` as a fallback; elsewhere the SDL default. Any other value is passed to SDL as is (one driver or a comma-separated list) and overrides the `SDL_VIDEO_DRIVER` environment variable; if the driver cannot be used, mzdisk exits with an error. See Linux: separate windows and Wayland. |

Other options starting with `--shot-` make screenshots for the documentation and are not
needed for normal work.

### macOS: the mzdisk.app application

`make portable-mac` builds a ZIP with the `mzdisk.app` application. It contains all libraries, fonts, translations and this
manual. Move it to the Applications folder and start it like any other program.

**First start.** The application is not signed with an Apple developer certificate, so macOS blocks it after download. Try to
open it, then go to System Settings > Privacy & Security, click Open Anyway next to mzdisk and confirm. This is needed only
once. In Terminal, `xattr -dr com.apple.quarantine /Applications/mzdisk.app` does the same.

**Files.** DSK, QDF and MZQ images can be dropped on the icon in Finder or the Dock, or opened with Open With. A running mzdisk
opens them in an empty window, otherwise in a new one; if a question is open, they wait until you answer it.

A program built only with `make gui` does not take files over from Finder this way and needs the libraries from Homebrew.

### Linux: separate windows and Wayland

Additional disk windows (File > New Window) and dialogs outside the main window are separate
system windows only with the SDL video driver `x11`. ImGui does not support separate windows
under Wayland, because Wayland does not let a program position its windows or read the mouse
position outside its own windows; they then stay inside the main window.

On Linux (and BSD) mzdisk therefore asks for `x11` itself; in a Wayland session it runs
through XWayland. When X11 is not available (no XWayland, `DISPLAY` not set), it uses
`wayland`. The chosen driver is printed to stderr at startup (`SDL video driver: x11`). The
`--video-driver` option or the `SDL_VIDEO_DRIVER` environment variable override this rule;
with `--video-driver wayland` the windows stay inside the main window. Under X11, while a
window is being dragged, mzdisk reads the mouse position and the button release from the
global mouse state, because SDL stops reporting them once the cursor leaves the window and
the window would get stuck.

mzdisk stores its settings in `mzdisk.ini` and the window layout in `mzdisk-imgui.ini`,
both in a per-user settings folder that does not depend on the working directory:

| System | Settings folder |
|--------|-----------------|
| Windows | `%APPDATA%\mzdisk\` |
| macOS | `~/Library/Application Support/mzdisk/` |
| Linux | typically `~/.local/share/mzdisk/` |

You can choose another folder with the `MZDISK_CONFIG_DIR` environment variable; it is used
as given and a missing folder is created. If it cannot be created or written to, mzdisk
prints a warning on stderr and uses the default folder. If even that cannot be used, the
working directory is used as a last resort (with a warning), so the application never
refuses to start because of its settings. The actual path is shown in Settings, section
**Settings Folder**.

When started from a command line, the mzdisk window is raised once above the console so that
it does not stay behind it. The `MZDISK_NO_WINDOW_RAISE` environment variable with any value
other than empty and `0` turns this off (the window then stays behind the application it was
started from).

On the first start, when the settings folder has no `mzdisk.ini` yet, mzdisk takes over the
existing `mzdisk.ini` (and `mzdisk-imgui.ini`) from the working directory, or else from the
program directory. The files are copied and the old ones are left unchanged; only mzdisk
0.8.3 and older still use them. Later starts take over nothing. When several mzdisk instances
share the same settings folder, a change of the language or UI scale in one of them is
applied in the others too.

**Changes are made in memory.** An opened disk is loaded into memory and every operation
(copying files, editing sectors, formatting) changes only that copy. The DSK file on disk
changes when you use **Save** or **Save As...**. Until then **Reload** returns the disk to
the last saved state.

## 2. The window

![Start screen](img/gui-empty.png)

A window without a disk shows the start screen: the **Open Disk...** and **New Disk...**
buttons, the **RECENT** list (up to 6 recently opened disks; Shift+click opens the disk in
a new window) and the disclaimer. The status line says "No disk loaded". In a low window the
start screen first moves up; if the RECENT list still does not fit, it gets a vertical
scrollbar (the mouse wheel over the list scrolls it). In an extremely low window the end of
the disclaimer may be cut off.

### Menu

| Menu | Item | Shortcut | Description |
|------|------|----------|-------------|
| File | New Window | Ctrl+N | Opens a new empty window in the same application (up to 16 windows). |
| File | New Disk... | | Opens the Create New Disk window. |
| File | Open Disk... | Ctrl+O | Opens a DSK image or a Quick Disk image (QDF, MZQ) in this window. |
| File | Open Recent | | Up to 10 recent disks; Shift+click opens in a new window; **Clear Recent** empties the list. |
| File | Save | Ctrl+S | Writes the changes into the DSK file. Enabled only when the disk has unsaved changes. When the file has changed in the meantime, it asks first, see below. |
| File | Save As... | Ctrl+Shift+S | Saves the disk into a new file; the window then works with the new file. It does not overwrite a file opened in another window ("The file is open in another window."). |
| File | Save Copy As... | | Saves a copy of the disk into another file; the window keeps working with its file and the unsaved changes stay. It does not overwrite a file opened in another window. |
| File | Close Disk | Ctrl+W | Closes the disk. The main window returns to the start screen, another window closes. |
| File | Settings... | | Opens the Settings window. |
| File | Duplicate Process | Ctrl+Shift+N | Starts another independent mzdisk process. |
| File | Exit | Ctrl+Q | Quits the application. |
| View | (panel list) | Ctrl+1 to Ctrl+7 | Switches the panel, see below. |
| Help | User Manual | F1 | Opens this manual in the web browser or the program associated with the file, see [User manual](#user-manual). |
| Help | Keyboard Shortcuts... | | Window with all keyboard shortcuts, see [Keyboard Shortcuts](#keyboard-shortcuts). |
| Help | Project Website | | Opens https://github.com/michalhucik/mzdisk in the web browser. |
| Help | Report a Bug | | Opens https://github.com/michalhucik/mzdisk/issues in the web browser. |
| Help | About mzdisk... | | Version, list of library versions and external dependencies. |

Every window has its own menu, so File > Open, Save or Close Disk work with the disk of that
window. The shortcuts work in the window that was focused last. They do not work while a
dialog is open or while you type into a text field (this applies to F1 too).

If the web browser cannot be started for Project Website or Report a Bug, an error window
shows the address so that you can open it by hand.

When the disk has unsaved changes, mzdisk asks first:

- Open, Open Recent and Close Disk offer **Save**, **Don't Save** or **Cancel**,
- Reload asks whether to reload the disk from the file; all unsaved changes are discarded
  (red **Reload** button),
- Exit lists all disks with unsaved changes and offers **Save All**, **Discard All** or
  **Cancel**.

If saving fails, the disk stays open with unsaved changes.

The same file can be open in several windows; each window has its own copy of the disk. When the file has
changed since this window loaded or last saved it (another window or another program saved it), mzdisk does
not overwrite it on saving and asks in the **File changed on disk** window:

- **Cancel** (also Enter and Esc) saves nothing. Closing, opening another disk or exiting that the saving
  was part of is not performed and the window stays open with unsaved changes,
- **Save As...** opens the selection of another file, the original file stays as it is. The waiting close,
  open or exit is cancelled,
- **Overwrite** saves the disk of this window over the changed file and the waiting action continues. The
  changes made to the file by someone else are discarded. The button is inactive for the first half
  second after the window opens, so that a double click cannot press it.

With **Save All** the unchanged files are saved at once and mzdisk asks about the changed ones in turn,
window by window. When saving a disk fails and the exit is then cancelled in the question, the window of
that disk shows the error including the path of the rescue copy. The content of the file is compared;
rewriting it with the same content does not matter. mzdisk does not merge the changes of two windows.

mzdisk can also ask about a changed file after its own failed save: when writing to the file fails
halfway, the file is no longer as it was loaded, even though nobody else changed it.

### Toolbar

| Button | Description |
|--------|-------------|
| **Open** | Same as File > Open Disk... (Ctrl+O). |
| **Save** | Same as File > Save (Ctrl+S). |
| Reload (circular arrow icon, tooltip "Reload DSK image", for a Quick Disk "Reload Quick Disk image") | Reloads the file and discards all changes in memory. |
| **New Disk** | Same as File > New Disk.... |
| New Window (window icon) | Same as File > New Window (Ctrl+N). |

### Disk card and navigation

On the left side there is a card with the file name, the detected filesystem (for example
`FSMZ`, `CP/M SD`, `Boot only`) and the disk size. Below it the navigation lists seven panels
in three groups:

| Group | Panel | Shortcut |
|-------|-------|----------|
| Disk | Info | Ctrl+1 |
| Disk | Geometry | Ctrl+2 |
| Disk | Boot Sector | Ctrl+3 |
| Data | Block Map | Ctrl+4 |
| Data | Hexdump | Ctrl+5 |
| Filesystem | Directory | Ctrl+6 |
| Filesystem | Maintenance | Ctrl+7 |

Directory and Maintenance exist only on a disk with a recognized filesystem (FSMZ, CP/M or
MRS). On other disks the Filesystem group says "No filesystem recognized". A Quick Disk has
other panels, see [Quick Disk](#quick-disk).

Switching to another panel closes a file dialog that a panel of this window has open (for
example the target of Get). The Open Disk, Save As and Raw I/O dialogs stay open.

### Status line

The left part shows the result of the last operation:

- green "*operation* - OK" - the operation finished,
- amber "*operation* - N files with errors" - the operation finished and found problems
  (for example Check Extents),
- red "*operation* - FAILED" - the operation did not finish; the reason is shown in an
  error window,
- amber "Defragmenting N / M" - a defragmentation is running.

The right part shows the number of tracks of the disk.

### Errors when opening a disk

When a disk cannot be opened, an error window shows the file and the reason. If the file
can be read but the DSK container is not valid, the window suggests checking the image with
`mzdsk-dsk check` and repairing it with `mzdsk-dsk repair` (see
`tools-mzdsk-dsk.md`). The disk that was open in the window before stays unchanged.

## 3. Panels

### Info

![Info](img/gui-info.png)

A summary of the disk: filesystem, number and size of blocks and a bar with used and free
space. The cards below show:

- **GEOMETRY** - total tracks, sides, total size and a table of track groups (sector count,
  sector size, normal or inverted data),
- **FILESYSTEM** - the space split by kind of block (for example system area, used, free), the
  layout of the disk (file area, directory) and directory slots; on CP/M also the Disk
  Parameter Block,
- **BOOTSTRAP** - the name, type and size of the bootstrap program, if the disk has one.
  **Show in Boot Sector** switches to the Boot Sector panel.

The numbers come from the same computation as the Block Map, so both panels agree. If the
FSMZ used-blocks counter in DINFO differs from the allocation bitmap, Info shows a warning;
**Repair** in Maintenance fixes it.

Some programs save images whose header lists more tracks than the file contains and marks
the extra tracks as unformatted. Such a disk opens with the tracks that are in the file. After
opening, the status line shows an amber "Open - 1 finding" and the GEOMETRY card shows
a warning with the track counts. The file is not changed; `mzdsk-dsk repair` aligns the
header (see `tools-mzdsk-dsk.md`).

### Geometry

![Geometry](img/gui-geometry.png)

The table lists all tracks with side, sector count and size and a sketch of the sector
layout (inverted tracks are highlighted, "inv"). Consecutive tracks with the same layout are
merged into a group that can be expanded (for example "2-15 x 14"). A track with sectors of
different sizes is shown as "N sectors, mixed".

The right column edits the selected track:

- **GEOMETRY** - Sectors, Sector size, Sector order (Normal, Interleaved (LEC),
  Interleaved (LEC HD), Custom) and Filler. **Change Track** rebuilds the track; existing data
  on the track is lost.
- **SECTOR IDS** - IDs of the sectors in track order. **Preset** with **Fill** fills them in,
  or you can type each ID. **Write Sector IDs** changes only the track header, sector data
  stay.

When **Change Track** or **Write Sector IDs** is disabled, the reason is right below the button
(for example that the values match the track header, or that the sector map does not list one ID
for each sector).

Above the table:

- **Append Tracks...** adds tracks at the end of the image with the chosen geometry,
- **Shrink Image...** removes tracks from the end. Data on removed tracks is lost. On a
  two-sided disk the track count must stay even.

### Boot Sector

![Boot Sector](img/gui-boot.png)

The panel shows the IPLPRO header in block 0 (name, file type, size, start and exec
address, start block, block count and range, bootstrap type) and, on FSMZ, the DINFO block
(volume Master or Slave, start of the file area, used blocks, last block). On a CP/M disk the
**SYSTEM TRACKS** card lists the reserved tracks with CCP, BDOS and BIOS. **Name encoding**
selects how the Sharp MZ ASCII name is shown (see [chapter 6](#6-sharp-mz-character-sets)).

Toolbar:

| Button | Description |
|--------|-------------|
| **Get** | Exports the bootstrap into an MZF file. Needs a valid IPLPRO header. |
| **Put** | Imports an MZF file as a bootstrap: **Bottom...** (the blocks after block 0, up to the limit shown in the BOTTOM BOOTSTRAP card, any filesystem), **Normal...** (in the file area) or **Over...** (behind the area of the DINFO bitmap). Normal and Over need a full FSMZ disk. Put works only when the disk has no valid bootstrap; use Clear first. |
| **Rename** | Changes the name of the bootstrap. |
| **Set** | Changes the start and exec address in the header. The type stays, the ROM boots only type 03. |
| **Clear** | Removes the bootstrap from the disk (red confirmation). |

Get, Rename, Set and Clear need a valid IPLPRO header.

The **BOTTOM BOOTSTRAP** card shows how many blocks a Bottom bootstrap may use. The
**Preserve FSMZ compatibility (Mini mode)** option applies to Put > Bottom; without it the
disk will no longer be FSMZ compatible.

### Block Map

![Block Map](img/gui-map.png)

A grid of all allocation blocks of the filesystem (CP/M, FSMZ and MRS look the same).
Colours mark system blocks, the directory, free blocks and files; every file has its own
colour from a palette of 8. The **BOOT TRACK** row shows the boot track of disks that have
one. **USAGE** lists the number of blocks of each kind, **FILES** lists the files with their
block counts.

Click a block or a file to select the file: its blocks are highlighted and **SELECTED** shows
the file name, CP/M user, block count, number of fragments, the block under the cursor and
its track and sector. Keys: Up and Down arrows move the selection in the file list, Enter
does **Show in Directory** (switches to Directory with the file selected), Esc clears the
selection. Hover over a block to see its number, track and sector.

### Hexdump

![Hexdump](img/gui-hexdump.png)

A view and editor of sector data, 16 bytes per row with an ASCII column.

**Position.** **Track / Sector** mode shows one sector chosen by the **Track** and **Sector**
fields (the sector field uses sector IDs). **Block** mode shows one block; how blocks map to
sectors is set in the **ORIGIN** section of the inspector (Origin track, Origin sector, First
block, Sectors per block, Sector order ID or Phys) or by the **Whole Disk** and **CP/M Blocks**
presets (CP/M Blocks only on CP/M disks). On a P-CP/M80 disk the CP/M Blocks preset places each
block in the P-CP/M80 track order (side 0, then side 1 backwards), and on a P-CP/M80 10x512B disk
by cylinder (side 1 sectors 1-10, then side 0 sectors 11-20, so a block can cross from one side to
the other); changing a field in the ORIGIN section by hand switches back to plain sequential
addressing from the origin.

| Key | Action |
|-----|--------|
| PgUp, PgDn | Previous or next sector (in Block mode block). |
| Ctrl+PgUp, Ctrl+PgDn | Previous or next track (Track / Sector mode). |
| Arrows, Home, End | Move the cursor; Ctrl+Home and Ctrl+End jump to the start and end of the data. |
| Tab | In edit mode switches between the hex and ASCII column. |
| Esc | Leaves edit mode. |
| Ctrl+Enter | Write (in edit mode with a change). |

**Inspector.** The column on the right (toggle button at the right end of the toolbar)
shows the **CURSOR** position, the **VALUE** of the byte under the cursor (hex, decimal,
binary, character, 16-bit little endian word, byte as stored on the disk), **DISPLAY** and
**ORIGIN**. In a narrow window the inspector is hidden. When
even the ASCII column does not fit, a horizontal scrollbar appears below the rows. Shift with the mouse
wheel scrolls it too, and the view follows the cursor, in edit mode the column you are typing into.
A mouse click does not move the view.

**Encoding and inversion.** The **DISPLAY** combo selects one of 9 encodings of the ASCII
column: Raw, SharpMZ-EU or SharpMZ-JP to UTF-8, to ASCII, to MZ-CG1 or MZ-CG2 (see
[chapter 6](#6-sharp-mz-character-sets)). FSMZ, MRS and P-CP/M80 10x512B store data on the
disk inverted (XOR 0xFF): FSMZ on 16x256B tracks (also the boot track of other disks), MRS and
P-CP/M80 10x512B on the whole disk.
**Invert (XOR 0xFF)** shows the data as the computer sees it. With **Auto** switched on,
inversion is set automatically for the inverted tracks of the recognized filesystem; clicking
Invert sets it by hand, clicking Auto returns to automatic mode. Info (DATA column) and
Geometry ("inv" mark) show which tracks are inverted by the same rule.

**Editing.** **Edit** starts edit mode. Type hex digits in the hex column or characters in
the ASCII column (in Raw mode only characters up to 0x7E). Changed bytes are highlighted and
"Modified" appears in the toolbar. **Write** (Ctrl+Enter) writes the changed bytes to the
disk in memory, **Revert** (circular arrow) returns the original data.

Unsaved edits are protected by the **Unsaved Changes** window:

- moving to another sector, track or mode, leaving edit mode and saving the disk (also Save Copy
  As) offer **Cancel** or **Discard**; to keep the edit, cancel and press Write first,
- **Open** or **Open Recent** of another disk, **Close Disk**, closing a window and **Exit** offer
  **Cancel**, **Discard** or **Write**; on Exit every window with an unsaved edit asks in turn,
- **Reload** offers only **Cancel** or **Discard**, because Reload discards all changes in
  memory anyway.

When the disk changes elsewhere during an edit (Geometry, drag and drop, end of a
defragmentation), the edit is kept and a bar says "The disk changed elsewhere. The view updates
after you write or revert the changes." Write then writes only the changed bytes into the
fresh data.

The two buttons with download and upload icons ("Export sectors to file", "Import sectors from
file") open the Raw I/O window for the current position (see [chapter 4](#raw-io)).

### Directory

![Directory](img/gui-dir-cpm.png)

The list of files of the filesystem. The toolbar differs by filesystem:

| Button | CP/M | FSMZ | MRS | Description |
|--------|------|------|-----|-------------|
| **Get** | yes | | yes | Exports the selected files as plain files. |
| **Put** | yes | | yes | Imports plain files onto the disk. |
| **Get MZF** | yes | yes | yes | Exports the selected files as MZF. |
| **Put MZF** | yes | yes | yes | Imports MZF files. |
| **Delete** | yes | yes | yes | Deletes the selected files (red confirmation with the list). |
| **Rename** | yes | yes | yes | Renames one selected file. |
| **Attributes...** | yes | yes | | Changes attributes of 2 or more selected files. |

On the right side of the toolbar:

- **User** (CP/M) - filters the list by user area 0 to 15 or **All**. The selected user is also
  the target user for Put, Put MZF and drag and drop; with All, imports go to user 0 and files
  dropped from a CP/M disk keep their user.
- **Encoding** (FSMZ) - how Sharp MZ ASCII names are shown, see
  [chapter 6](#6-sharp-mz-character-sets).
- **Filter** - shows only files whose name contains the text (ASCII letters ignore case).
  The counter shows visible / all files.
- **Details** - shows or hides the detail column.

In a narrow window the buttons shrink to icons; their tooltips keep the names. The table then hides
less important columns so that the file name stays visible; the hidden values are shown in Details.

**Selection.**

| Action | Result |
|--------|--------|
| Click | Selects one file. |
| Ctrl+click | Adds the file to the selection or removes it. |
| Shift+click | Selects a range of files. |
| Ctrl+A | Selects all visible files. |
| Checkbox column | Selects files; the header checkbox selects all. |
| Double click | Get (FSMZ: Get MZF, Quick Disk: Get as MZF) of the file. |
| Right click | Context menu with the same actions as the toolbar. |
| Delete | Delete. |
| F2 | Rename. |

Get of one file asks for the target file name, Get of more files asks for a target
directory. What happens when the target file exists is set in Settings (Export). Get never
overwrites a file opened in a window and reports it; the other selected files are written. The same
applies to Get in Boot Sector and in the Raw I/O window. Two files of the same name in one Get (CP/M
in different users) do not overwrite each other: the second one gets `~N`, with Skip it is left out.
Characters a file name on the computer cannot have (a colon, for example) become an underscore.

**Detail column.** With one file selected it shows the name and size and lets you change:

- CP/M: the **User** and the **R/O**, **SYS** and **ARC** attributes,
- FSMZ: **Type**, **Start** and **Exec** of the MZF header and **Locked**,
- MRS: **Start** and **Exec**.

A change is written to the disk in memory as soon as you leave the field. With more files
selected the column shows their number and total size; **Attributes...** then changes the user
and attributes (CP/M) or the lock (FSMZ) of all of them. Each attribute can be left as it is
(**Keep**), set (**Set**) or cleared (**Clear**).

**Drag and drop.** Drag files from the directory of one window into the directory of another
window to copy them. Hold Ctrl when dropping to move them (the files are deleted from the
source disk). Files can be moved between different filesystems; they are converted through
the MZF format. What happens when a file of the same name exists on the target disk is set in
Settings (Drag&Drop). Rename saves the copy under the first free name with ~1 to ~99; on CP/M
and MRS the suffix goes before the extension and the name is shortened to fit 8 characters
(HELLO.TXT becomes HELLO~1.TXT, LONGNAME.COM becomes LONGNA~1.COM). On MRS a file name may
exist only once regardless of the extension, so HELLO.TXT also conflicts with HELLO.BIN.
Overwrite replaces the old file only when the new one fits; otherwise the transfer fails and the
old file stays unchanged. Overwrite applies only to files that were on the target disk before the
transfer: when two transferred files get the same name on the target (for example LONGNAME1 and
LONGNAME2 on CP/M), the second one is saved with ~N. The same applies to Put of several files.
Dropping files back into the window they came from does nothing.

### Maintenance

![Maintenance](img/gui-maint.png)

Cards with operations over the whole filesystem:

| Card | Button | Filesystem | Description |
|------|--------|------------|-------------|
| Check Extents | **Check** | CP/M | Verifies extent consistency of all files. Read-only operation. |
| Repair DINFO | **Repair** | FSMZ | Recalculates the allocation bitmap from the directory and the bootstrap. |
| Defragmentation | **Defragment** | all | Reads all files into memory, formats the directory and writes the files one after another without gaps. |
| Format (File Area) | **Format File Area** | all | Erases the directory (CP/M), the directory and bitmap (FSMZ) or the FAT and directory (MRS). All files become inaccessible. |

The system tracks (CP/M), the bootstrap (FSMZ) and the system area with the MRS driver (MRS)
are preserved. Destructive operations ask for confirmation first.

The result is shown in the card and in the status line. When Check Extents finds problems, the
card and the status line are amber with "N files with errors"; "FAILED" means the operation did
not finish.

**Defragmentation** runs in the background. During it:

- the status line shows "Defragmenting N / M",
- Open, Save and Reload of this window are disabled, panels that read the disk show a bar
  instead of their content, the Directory allows only filtering and selection,
- the window cannot be closed; **Exit** offers **Exit When Done**, which quits mzdisk after the
  defragmentation finishes.

If a defragmentation fails, the disk image in memory may be partially modified; **Reload**
restores the last saved state.

### Quick Disk

mzdisk also opens Quick Disk images in the QDF and MZQ formats. The Open Disk dialog offers the
filters "Disk images (*.dsk *.mzq *.qdf)" (default), "DSK images (*.dsk)", "Quick Disk images
(*.mzq *.qdf)" and "All files". The format is recognized from the content: a QDF image by its
`-QD format-` header, an MZQ image by the block count at its start; an MZQ file that contains
only zero bytes opens as an unformatted disk. A DSK image is opened as DSK even with
a `.mzq` or `.qdf` extension. Files larger than 4 MiB are not opened. When a `.mzq` or `.qdf`
file is not a usable image, the error window adds "Check that the file exists and is a valid
Quick Disk image." The command line tool for Quick Disk images is `mzdsk-qd`
(`tools-mzdsk-qd.md`).

> **Why is Quick Disk here, of all places?**
>
> I am well aware that a Quick Disk is more of a tape than a disk: the data sits on a single spiral
> track and is read strictly in order, just like from a cassette. Its images would therefore fit better
> in my other project, [TapeMZ](https://github.com/michalhucik/TapeMZ), than in a tool for images
> of block device media. In the end, what won was that it has "Disk" in its name and it really does
> look like a floppy :)

All changes are made in memory, as with a DSK image. The disk card shows the chip
"Quick Disk QDF" or "Quick Disk MZQ" and the file size, the right part of the status line shows
the format and the file length (for example "QDF, 81936 B"), and the toolbar reload button has
the tooltip "Reload Quick Disk image". A Quick Disk has five panels:

| Group | Panel | Shortcut |
|-------|-------|----------|
| Disk | Info | Ctrl+1 |
| Data | Track | Ctrl+4 |
| Data | Hexdump | Ctrl+5 |
| Files | Directory | Ctrl+6 |
| Files | Maintenance | Ctrl+7 |

Geometry, Boot Sector, Raw I/O and Defragmentation do not exist for a Quick Disk, and Ctrl+2
and Ctrl+3 do nothing. After loading, the window shows the Directory when the file listing
can be read, otherwise the Track.

**Clean image.** mzdisk checks every Quick Disk image when it is loaded and after every
change. Findings are, for example, blocks with a bad CRC, a block count that does not match the
blocks on the track, valid blocks after the counted range (the protected blocks of some
programs) or unknown bytes outside blocks. Edits in the Directory (Put, Rename, Delete,
Properties, Replace, Change order, Put raw data and Import MZT) and Compact in place are allowed
only on an image without findings (a clean image). On an image with findings the Directory shows
"This image has findings; only reading and copies are allowed.", Info shows **Editing: Not
allowed (findings)** and the findings themselves. Format remains available, and so does everything
that writes to another file: Get and Export MZT of undamaged files, Export block, Edit copy and
Export range in the Hexdump, Save Copy As and, in Maintenance, Convert copy, Compact copy (when the
image can be compacted), Recover and the Expert card. mzdisk never repairs an image by itself.

**Info** has the cards **Image** (format, file size, usual size, header, files, blocks found,
editing allowed or not), **Free space** (free bytes, largest next file, how many more files
fit and what limits them) and **Findings**.

![Quick Disk track](img/gui-qd-track.png)

**Track** shows the whole track as a map and as a table of blocks (number, kind, track offset, body
size, tail and owner file). Blocks after the counted range are listed under a divider. The map
legend distinguishes gaps, sync bytes, the block count, file headers, file data, the format
pattern, the end of the track and, when present, other data and unknown bytes. **List gaps and
areas outside blocks** adds the areas between blocks to the table. Ctrl+mouse wheel zooms the
map around the mouse pointer, a zoomed map can be dragged, **Zoom to selection** and **Whole
track** set the zoom (icon-only buttons in a narrow window). All offsets in the panel, including the map axis and the
finding notice, are track offsets, for QDF 16 bytes less than the file offsets; Info, Maintenance and the output of
`mzdsk-qd` give file offsets, and so does the **Export block** window. A click on a block selects it; the **Selected block** detail shows its
marker, flag, the gap before it and (for QDF) the stored and computed CRC, with the buttons **View bytes** (opens the Hexdump at
the block), **Export block...** and **Show in Directory** (for a file block). In a narrow window the detail is
a row below the table with icon-only buttons; in a low window the legend and the table give way to it. Export block saves the bytes
of the block to a file: the **Whole block** (synchronization, marker, data and checksum) or **Data only**.
It works on an image with findings too. The Up and Down arrows, PgUp and PgDn (by
as many blocks as the table shows rows) and Home and End (first and last block) also change the
selection, Enter opens the Hexdump at the selected block and Esc clears the selection. An image without blocks shows "No
blocks found. Format the disk before adding files." with **Open Maintenance**.

**Hexdump** shows the bytes of the image and never changes the open image. **Offsets** switches between **File**
offsets (default, offsets in the image file) and **Track** offsets (for QDF the file offset
minus the 16 bytes of the QDF header). **Go to** accepts a decimal offset or a hexadecimal one
with `0x` or `h`. The inspector shows the cursor position as a file and a track offset (in the
QDF header "QDF header") and the value as hex, decimal and character. The characters use the
Sharp MZ ASCII variant selected by **Encoding** in the Directory. **View bytes** from the Track
switches to track offsets. In a narrow window the rows scroll sideways as in the Hexdump of a floppy disk.

- **Find** (Ctrl+F) opens the search row. The pattern is hex bytes (`A5 16`, `0xA5`) or text in quotation marks
  (`"HELLO"`), and both can be combined. Text is searched in Sharp MZ ASCII by the selected Encoding. Enter or F3
  finds the next match, Shift+F3 the previous one. At the end of the image the search continues from the other end
  and the row says so. Esc closes the row, the pattern stays for F3.
- **Export range...** saves a chosen range of bytes to a file. **From** is an offset in the currently selected
  Offsets, **Length** is in bytes. In edit mode the edited bytes are saved.
- **Edit copy** turns on editing of a copy of the image. Type hex digits or, after Tab or a click in the
  character column, characters. Changed bytes are highlighted and "Modified" appears in the toolbar. **Save copy...** (Ctrl+Enter) saves the copy to another
  file of the same format and ends editing. The copy is saved exactly as you edited it, the block checksums are not
  recalculated (see **Fix CRC** in Maintenance).
- File > **Save Copy As...** is something else: it saves the open image without the edit in progress. The edited bytes
  are saved only by **Save copy...** in the Hexdump toolbar (the dialog titled "Save edited copy as").
- With an unsaved copy mzdisk asks before switching the panel, opening another disk, New Disk, closing the disk or
  the window and Exit: **Save copy...**, **Discard** or **Cancel**. Reload offers only Discard and Cancel. When the
  copy is not saved, the action is not performed and the edit stays. Save, Save As and Save Copy As do
  not ask, because they save the open image, not the copy.
- When the open image changed after editing started, a bar below the toolbar warns that the copy contains its
  earlier state.

![Quick Disk directory](img/gui-qd-dir.png)

**Directory** lists the files with the columns #, Name, Type, Bytes, Start, Exec, Blocks and
Status. The toolbar has **Put**, **Get**, **Rename**, **Delete**, **Properties**, **More** (only
a three-dot icon when the toolbar is short of space), **Encoding** (the same 8 choices as the FSMZ Directory,
shared with it), the filter and **Details**. Click,
Ctrl+click, Shift+click, Ctrl+A, Delete and F2 work as in the Directory of a floppy disk,
a double click gets the file and a right click opens a context menu. Files are numbered from 1
as in `mzdsk-qd`.

- **Put** imports MZF files only. When a file with the same name exists, mzdisk asks **Skip**,
  **Auto rename**, **Replace** or **Cancel**. Auto rename appends `~N` to the name. Replace
  exchanges the contents, type, addresses and comment, the name and position of the file on the
  disk stay. When more files have that name, Replace is not offered. A file written by the same
  action is never replaced, it is stored with `~N`.
- **Get** saves a file as MZF; more files go into a chosen directory with the rule from Settings
  (Export).
- **Properties** edits the name, type, start and exec addresses and the comment of the header
  (the comment has at most 38 characters); **Apply** writes the change. When the write fails, the
  dialog stays open with the error.

The **More** menu (Replace... is also in the context menu):

- **Replace...** exchanges the contents of one selected file for an MZF file. The confirmation
  shows the number, name, old and new size; the name and position on the disk stay.
- **Change order...** shows all files of the disk (regardless of the filter) with their new and
  old number. **Move up** and **Move down** or Alt+arrows move the selected file, plain arrows
  change the selection. The ROM loader reads files in this order. **Apply** is enabled only when
  the order changed.
- **Put raw data...** adds any file (at most 65535 bytes) after the last one with a header from
  the form: name, type (default `01h`), start and exec (default `1200h`). Numbers are decimal, or
  hexadecimal with `0x` or `h`.
- **Import MZT...** adds all files from an MZT tape image as one change: either all, or none.
  mzdisk asks about name collisions beforehand, **Cancel** drops the whole import. The status line
  shows how many files were written. Skipped tape speed headers (CMTSPEED) and shortened comments
  are reported in a message.
- **Export MZT...** saves the selected files in the disk order to one MZT file. A message warns
  about files with non-zero header bytes 12h and 13h, which MZT cannot store.

The detail column shows the name (also as hex), type, header and body size, start, exec, extra
header bytes, comment, the header and body block numbers and the status. When the track does
not start with a block count, the Directory says "No directory count" and **Inspect Track**
opens the Track.

![Quick Disk convert copy](img/gui-qd-convert.png)

**Maintenance** has six cards:

| Card | Button | Description |
|------|--------|-------------|
| Check | **Check** | Counts the blocks and files and lists the findings. The image is not changed. With findings the status line is amber ("Check - N findings") and **Show on track** opens the Track. |
| Convert copy | **Convert copy...** | Saves a copy in the other format (QDF to MZQ, MZQ to QDF) into another file. The opened image does not change. |
| Compact | **Compact...** or **Compact copy...** | Moves the files together and drops everything between and after them. A clean image is changed in place, an image with findings is saved to another file. |
| Recover | **Recover...** | Finds readable files even when the block count or a block length is damaged and saves the selected ones to a new image. |
| Expert | **Fix CRC...**, **Set count...** | Direct repairs of the image structure. The result is always saved to another file. |
| Format | **Format...** | Erases everything and writes an empty directory. Works on any image, also one with findings. |

**Convert copy...** first shows a report: the conversion, blocks in and out, the result size,
what would be lost (for example dropped truncated blocks or unknown bytes) and **Data loss**.
When something would be lost, **Save As...** is enabled only after ticking **I accept that the
copy loses the data listed above**. The copy must have the extension of the target format and
cannot overwrite the file of this or another window; an existing file is overwritten only after
a confirmation. After saving, **Open in new window** opens the copy.

**Compact...** first shows what changes: the image size, the free space, the bytes outside blocks that
are dropped and the blocks after the count; when no free space is gained, the dialog says so. A clean image
changes in the window, the file only after Save. An image written by the program has thousands of non-zero
bytes outside blocks, in a clean image only the remains of formatting; **Unknown bytes among them** is the number that matters.
Unknown bytes may be a whole protected block that was not recognized, so check the Hexdump first. When
the image has protected blocks, **Compact copy...** copies them byte for byte behind the files, but only
after ticking **I accept that protected blocks may move**: their position can change and the software that uses them may stop
working. An image whose counted blocks are damaged cannot be compacted; the card gives the reason and a
link to Recover. When the track has no blocks, the card points to Format instead.

**Recover...** lists the files found. When there is none, the dialog says so, lists the skipped blocks if any and has only the **Close** button. Untick those you do not want, change the order with **Move up** and
**Move down** and choose the **Image format** (QDF or MZQ). The **Note** column marks files "found by
search" (outside the block chain), "after the count" and files with the same name as another one; files
with the same name are all saved and can be renamed in the new image. **Skipped blocks** lists the blocks
that were not used and why. Its **Name** column tells which file a block belonged to. The name is always read from
a header: "-" means that the header cannot be read or that the block belongs to no file, "not certain" marks data
whose length does not match the header in front of them. A row without a block number and with the reason "header
inside other data" is a readable header of a lost file covered by another block. "Same header as file N" equals the
header of the found file N, so it may be only a second copy of it. "Same header as another
skipped block" is a further copy of a header that is already in the list; the lost file counts once. The line above the buttons sums up how many files
can be saved and how many of those named cannot; the header and the data of one file count once. When it cannot be told
what some block belonged to, the summary does not say zero: it warns that skipped blocks may contain other files. When the
track has fewer blocks than the block count says, or unknown bytes remain outside the files found, it warns that other
files may be missing; Check and the Track give the details. The known number of lost files is then given as "at least".
The summary is not a guarantee: a lost file may leave nothing on the track, so compare the files found with what should
have been on the disk.
**Show in Hexdump** closes the window and opens the Hexdump at the selected
block; the selection of files stays until the image changes, so Recover... continues where you left off.
Offsets are positions in the image file and the Hexdump opens with file offsets too. The **File offset**
in both tables is the start of the block including the synchronization in front of it (for a file found, its
header block), the same as in Export block and in `mzdsk-qd blocks`. For a skipped block it spans the whole
block together with the Bytes column, for example for Export range. `mzdsk-qd recover` lists the same values.

**Expert** is for images you know well:

- **Fix CRC...** recomputes the CRC of the block selected in the Track panel; when none is selected, the
  link **Select in Track** opens it. Only the two CRC bytes
  change; damaged data stay damaged, only the block will be reported as CRC OK; the dialog warns about it. MZQ images have no CRC.
- **Set count...** changes how many blocks belong to the directory and shows which blocks are added or no
  longer counted, or that only the count or the CRC of its block changes. Saving is possible after the count
  changes or when the CRC of the count block is bad. The number must be even (a header and a body for each file); the highest allowed number is shown below the field. Blocks are not erased or
  added. When the track has no usable block count, use Recover; a track without blocks needs Format.

The copies made by Compact copy, Recover and Expert must have the extension of their format; after
saving, **Open in new window** opens the copy. The opened image does not change.

The confirmation of **Format** lists what will be lost: the files, protected blocks and
other blocks after the count, unknown bytes, and a change of the file length or of the QDF header.
An MZQ image longer than the standard size and a QDF image with a non-standard header become
a new standard image.

**Save As...** of a Quick Disk saves it in its own format only; another extension (also `.dsk`)
is refused with "The file extension does not match the image format. Use Convert copy to save in
another format." **Save Copy As...** saves a copy and the window keeps working with its file.
Save Copy As, Convert copy, Compact copy, Recover, Fix CRC, Set count, Get, Export MZT, Export block and, in the
Hexdump, Save copy and Export range on a Quick Disk never
overwrite a file opened in a window. For the file of another window they report "The file is open in another
window.", for the file of this window "Source and target are the same file".

## 4. Windows and dialogs

### Create New Disk

![Create New Disk](img/gui-create.png)

Opened by File > New Disk..., the **New Disk** toolbar button or **New Disk...** on the start
screen.

- **Preset** - Sharp MZ-BASIC, Sharp LEC CP/M SD, Sharp LEC CP/M HD, Sharp MRS,
  Sharp Lemmings or Custom format,
- **Sides** and **Tracks**,
- **GEOMETRY** - rules from a given track: Sectors, Sector size, Sector order (Normal, LEC,
  LEC HD, Custom with the **Map** button) and Filler; **+ Add rule** adds a rule for a later
  track,
- **Format filesystem (initialize directory structures)** - creates an empty filesystem of the
  preset,
- **Filename** (`.dsk` is added) and **Directory** with **Browse...**.

**Create** writes the new DSK file and opens it in the window from which Create New Disk was
opened. If the file exists, mzdisk asks before overwriting it. A file opened in another window is
refused ("The file is open in another window."); the file of the window that the new disk replaces
can be overwritten. When that window has unsaved changes or an unsaved Hexdump edit, its file is
refused too ("The file is open with unsaved changes. Save or discard them first, or choose another
file name.").

**Medium** switches between **Floppy disk** (default) and **Quick Disk**. For a Quick Disk the
window has instead of Preset, Sides, Tracks, the geometry and the filesystem option: **Image
format** QDF (default) or MZQ, **Contents** **Formatted** (default, an empty directory) or
**Blank** (no blocks; the window says "Format this disk before adding files.") and the resulting
**File size** for information (QDF 81936 bytes, MZQ 61454 bytes). The extension `.qdf` or `.mzq`
is added. A new formatted Quick Disk opens like any other image, a blank one opens on the Track
panel. If creating fails, the window keeps the image it had open.

### Raw I/O

![Raw I/O](img/gui-rawio.png)

Copies sectors between the disk and a file without any filesystem. It is opened from the
Hexdump buttons "Export sectors to file" (**Get**) and "Import sectors from file" (**Put**)
and starts at the Hexdump position.

- **Mode** Track / Sector (Start Track, Start Sector, Count) or Block,
- **Sector Order** ID or Phys (by sector ID, or by the physical order in the image),
- **Invert (XOR 0xFF)**, **Byte offset** and **Byte count** (0 = all);
  the offset counts from the start of the first sector or block and may reach into the next ones,
- **Path** with **Browse...** and **File offset**; Put also has **Whole file (auto count)**.

Put asks "This will overwrite disk sectors. Continue?" before writing. Get with File offset 0
replaces an existing file as a whole and asks first; with a larger offset it only inserts the data.

### File dialog

A dialog starts in the folder it remembers (separately for Open, Get, Put and Create). A dialog
you have not used yet starts in the folder of the last Open, and when there is none, in the working
directory, or in the Documents folder when that is the root of a disk (the application started from
the Finder on macOS).

The Open Disk, Save As and Raw I/O dialogs and the file pickers in the panels have a places
list on the left with three groups:

- **Bookmarks** - your own bookmarks of folders. The **+** button adds the current folder;
  a bookmark can be renamed and removed. Up to 32 bookmarks are saved and a name is truncated
  to 127 bytes. A bookmark that cannot be saved (empty path, path too long or more
  than 32 bookmarks) stays in the dialog only until restart or the next bookmark change from
  another running instance; a warning goes to the console (stderr).
- **Recent** - the last 10 folders from any dialog confirmed with OK (Open, Save As, Create,
  Get, Put, Raw I/O ...), newest first, without duplicates. It is independent of File > Open
  Recent (files) and of the four remembered folders.
- **Devices** - the drives (devices) of the system.

The expansion of the groups is remembered; by default Bookmarks and Recent are collapsed and
Devices is expanded. Changes are saved to `mzdisk.ini` at once and changes from another running
instance are taken over (bookmarks and Recent while the dialog is closed). The group names
Bookmarks and Devices are not translated, Recent is translated at program start.

### Settings

![Settings](img/gui-settings.png)

| Section | Setting | Description |
|---------|---------|-------------|
| | Language | Auto (system default) or one of 11 languages. |
| | UI scale | 75 to 150 %. |
| Export | If file exists | What Get does when the target file exists: Ask, Overwrite, Auto rename (~N), Skip. |
| Drag&Drop | If file exists | The same for files dropped from another window. |
| Windows | Open disks in new window | File > Open Disk and Recent open the disk in a new window instead of replacing the disk in the current window. |
| Settings Folder | Path | The folder that holds `mzdisk.ini` and `mzdisk-imgui.ini`. |
| | Open Folder | Opens the folder in the file manager. If that fails, the message "Could not open the folder." appears under the buttons. |
| | Reset Settings... | After confirmation, restores the default values (see below). |

Language and scale are previewed at once. **Save** keeps the changes, **Cancel**, Esc or the
close button return the previous values.

**Reset Settings...** restores all options to their defaults but keeps the recent files list,
the remembered folders (last folder for Open, Get, Put and Create), and the file dialog
bookmarks and Recent (the expansion of the Places groups returns to the default). The default
settings are saved immediately and `mzdisk-imgui.ini` is deleted. Open windows stay where they are;
the default window layout applies from the next start. Open disks and unsaved changes are not
affected. After a reset, the old settings from the working directory are not taken over again.

### About

Help > About mzdisk... shows the version, the license and expandable lists **Library
versions** and **External dependencies**. The window closes with **Close**, Esc or the cross
in its title bar.

### Keyboard Shortcuts

> **macOS:** shortcuts and clicks use Cmd instead of Ctrl (e.g. Cmd+S, Cmd+click). The menus, the list
> of shortcuts and the button tips show it as ⌘ (⌘+S, ⌘+click), this manual says Ctrl.

Help > Keyboard Shortcuts... lists the keyboard and mouse shortcuts by group: File and Windows,
Panels, Directory, Hexdump, Block Map, Geometry, Boot Sector, Quick Disk Track, Quick Disk
Hexdump, Dialogs and Help. The Panels group also says that Ctrl+2 and Ctrl+3 do nothing on a
Quick Disk image (Ctrl+4 opens the Track there). Panel keys work only when the panel has the
focus and no field is being edited. When the list does not fit into the window, it scrolls. The
window closes with **Close**, Esc or the cross in its title bar.

### User manual

Help > User Manual (F1) opens this manual in the language of the user interface: Czech for
Czech, English for every other language (other manuals do not exist). mzdisk looks for these
files, first in the program directory and then relative to the working directory:

1. `docs/cz/gui-mzdisk.html` or `docs/en/gui-mzdisk.html`,
2. `docs-html/cz/gui-mzdisk.html` or `docs-html/en/gui-mzdisk.html`,
3. `docs/cz/gui-mzdisk.md` or `docs/en/gui-mzdisk.md`.

The first file found is opened by the system (HTML in the web browser; a `.md` file is opened by the program the system associates with it; depending on the
system it may offer a choice of program, or opening may fail). When no file is found, or the
system cannot open it, an error window says so and shows the manual path so that you can open
it manually. The portable package contains the manual in the `docs`
folder, as HTML and as `.md`.

### Confirmation windows

Confirmations of destructive operations (Delete, Format, Clear, Discard) have the action
button in red. Enter does not confirm it: Enter and Esc both cancel, so a destructive action
needs a click on the red button.

## 5. More windows and drag and drop

One mzdisk process can show up to 16 disks at the same time. File > New Window (Ctrl+N)
opens a new separate window with its own menu, toolbar, panels and status line, as large as the main one. Each window works with
its own disk and remembers its own panel. With Settings > Windows > **Open disks in new
window** every opened disk gets its own window.

Files are copied between windows by dragging them from one Directory to another (see
[Directory](#directory)): a plain drop copies, Ctrl+drop moves. More selected files are dragged
together. Between different filesystems (for example FSMZ to CP/M) the files are converted
through the MZF format. A file longer than 65535 bytes does not fit into MZF: between CP/M and MRS
disks it is therefore copied and moved directly, with the name from the source, from MRS with its
start and exec address and from CP/M with its attributes. It cannot be stored on an MZ-BASIC disk or
a Quick Disk, and the error window says so. While a defragmentation is running in one of the two
windows, drag and drop is refused.

Drag and drop works with Quick Disk images too, in both directions:

- Between two Quick Disks the whole file header is copied; between a Quick Disk and a floppy
  disk the file goes through MZF (to CP/M and MRS with the converted 8.3 name, into a Quick Disk
  with the name from the MZF header).
- Ctrl+drop moves files with a Quick Disk too. Either everything is transferred or nothing: mzdisk
  asks all questions first, then writes the files, reads them back and compares them, and only then
  deletes them from the source. When one of them does not fit or anything else fails, both windows
  stay unchanged and an error window gives the reason. A skipped file stays in the source.
- CP/M and MRS do not store the exact file length: the body is extended to a multiple of 128 bytes
  on CP/M and of 512 bytes on MRS (an empty file takes 512 bytes on MRS). The file data stay, the
  original length is lost.
- A file that the target cannot store is refused and named before the question about lost details:
  an empty file on CP/M, and on an MZ-BASIC disk type 00h and type 04h with a length that is not
  a multiple of 32 bytes. Deselect such a file and move the others.
- A file over 65408 bytes on CP/M or over 65024 bytes on MRS cannot be moved, only copied (drop
  without Ctrl): with its rounded length mzdisk could not read it back through MZF and verify it.
- When the target cannot store some file details (bytes 12h and 13h and the comment of the Quick
  Disk header, the type, the start and exec address, the FSMZ lock, the CP/M attributes or user),
  mzdisk says before the move how many of the moved files lose details, lists them and offers **Cancel**, **Copy** (the
  files stay in the source) and **Move anyway**. A name shortened to 8.3 does not cause this
  question. A plain copy does not ask.
- Files cannot be moved from a source Quick Disk with findings or when one of them is a locked FSMZ
  file; the question then offers only **Copy** and **Cancel**.
- A move changes only the images open in the windows. Save both windows, the target first.
- A Quick Disk target with findings refuses the drop with an error window; nothing is changed.
- When the source changed after the drag started, the drop is refused with "The source changed
  after the drag started. Drag the files again." When the target changed during a question of
  a move, the message is "The target changed after the drag started. Drag the files again." and
  nothing is transferred.
- When a file with the same name exists on a Quick Disk target, mzdisk asks **Skip**, **Auto
  rename**, **Replace** or **Cancel**. The Overwrite setting replaces the contents of the file
  without asking, its name and position stay; when more files have that name, mzdisk asks without
  the Replace choice. Auto rename appends `~N` to the name.

File > Duplicate Process (Ctrl+Shift+N) starts a completely separate mzdisk process instead,
like the option `--new-process` (see [Starting mzdisk](#1-starting-mzdisk)).

## 6. Sharp MZ character sets

Sharp MZ computers use their own character set (Sharp MZ ASCII) in a European (EU) and
a Japanese (JP) variant. It matches standard ASCII only in the range 0x20 to 0x5D. FSMZ
names and bootstrap names use Sharp MZ ASCII; CP/M and MRS use standard ASCII.

mzdisk offers these conversions:

| Choice | Result |
|--------|--------|
| SharpMZ-EU -> UTF-8, SharpMZ-JP -> UTF-8 | Readable Unicode characters. |
| SharpMZ-EU -> ASCII, SharpMZ-JP -> ASCII | Plain ASCII only. |
| SharpMZ-EU -> MZ-CG1 / MZ-CG2, SharpMZ-JP -> MZ-CG1 / MZ-CG2 | The characters drawn as glyphs of the Sharp MZ character generator ROM (CG-ROM). |
| Raw (Hexdump only) | Bytes without conversion. |

Where they are used:

- FSMZ Directory: **Encoding** (8 choices, stored in the settings); corresponds to
  `--charset` of `mzdsk-fsmz` and `mzdsk-info`,
- Boot Sector: **Name encoding** of the bootstrap name (8 choices, stored in the settings),
- Hexdump: **DISPLAY** of the ASCII column (9 choices including Raw); corresponds to
  `--dump-charset` of the CLI tools.

The CG-ROM glyph modes (MZ-CG1, MZ-CG2) exist only in the GUI; the CLI options `--charset`
and `--dump-charset` do not have them.

Typing into the ASCII column of the Hexdump uses the reverse conversion of the selected
encoding.

## 7. Where to go next

- The command line tools are described in `tools-mzdsk-info.md`, `tools-mzdsk-create.md`,
  `tools-mzdsk-dsk.md`, `tools-mzdsk-fsmz.md`, `tools-mzdsk-cpm.md`, `tools-mzdsk-mrs.md`,
  `tools-mzdsk-raw.md` and `tools-mzdsk-qd.md` (Quick Disk images; package `mzdisk-cli`, directory `docs/en/`).
- A DSK image that mzdisk cannot open can be checked with `mzdsk-dsk check` and repaired with
  `mzdsk-dsk repair` (`tools-mzdsk-dsk.md`). Repair a copy, never the original.
