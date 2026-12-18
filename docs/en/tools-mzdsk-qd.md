# mzdsk-qd - Quick Disk Images (QDF, MZQ)

Tool version: 1.3.2. Part of the [mzdisk](https://github.com/michalhucik/mzdisk/) project.

> **Disclaimer:** Always work on a copy of your image, never on the
> original. The author provides no warranty and accepts no liability for
> data loss or damage resulting from use of the mzdisk project tools.
> Distributed under the GPLv3 license, without warranty.

A tool for Quick Disk (QD) images of Sharp MZ computers: listing files, checking the image,
transferring files as MZF and MZT, creating a new image, formatting, converting between the QDF and
MZQ formats, recovering files from a damaged image and expert changes of image bytes. A Quick Disk has no FAT file system, only one track with a sequence of blocks (a block
with the block count, then a header + body pair for every file). The tool is a thin layer over the
`mzdsk_qd` model (shared with the GUI), which holds all the rules and verifies every edit.

> **Why is Quick Disk here, of all places?**
>
> I am well aware that a Quick Disk is more of a tape than a disk: the data sits on a single spiral
> track and is read strictly in order, just like from a cassette. Its images would therefore fit better
> in my other project, [TapeMZ](https://github.com/michalhucik/TapeMZ), than in a tool for images
> of block device media. In the end, what won was that it has "Disk" in its name and it really does
> look like a floppy :)

## Supported formats

| Format | Extension | Description | Standard length |
|--------|-----------|-------------|-----------------|
| QDF | `.qdf` | Byte-level record of the whole track: 16 B header `-QD format-` and a track of 81,920 B (real gaps, sync bytes and CRC-16) | 81,936 B |
| MZQ | `.mzq` | Stream of blocks, every block ends with the text `CRC`; more compact | a new formatted image 61,454 B, at most 82,958 B |

A DSK image is not a Quick Disk and this tool refuses it (`mzdsk-info` opens it as a DSK).
QDF is recognised by its header; MZQ only with evidence in its content (the first block is a count
block with a `CRC` end) or as all zeros under the `.mzq` extension (an unformatted disk).

A file that is not recognised this way is opened only by some commands, which print a note:

- `.mzq` (for example with a damaged count block) is opened by `recover`, `compact`, `patch`, `fix-crc`,
  `set-count` and `export-range`. They read it as a raw MZQ track.
- `.qdf` without the text `-QD format-` at its start is opened only by `patch` and `export-range`. The others
  refuse it and print the command that repairs the text, see [recover](#recover). If the file is in fact an MZQ
  image, do not repair it, just rename it to `.mzq`.

## Usage

```
mzdsk-qd [options] <image> <command> [args...]
mzdsk-qd --version
mzdsk-qd --lib-versions
```

Options may appear anywhere (before the image, between the image and the command, or after the command).

## Commands

| Command | Description |
|---------|-------------|
| `info` | Image summary: format, size, file count, free space, status |
| `dir` | List files (numbered from 1) |
| `blocks [--all]` | List the blocks of the track (numbered from 0); `--all` also lists blocks after the count range |
| `check` | List findings; exit status 1 when the image is not clean |
| `get <#\|NAME> [--out FILE] [--overwrite]` | Extract a file as MZF |
| `put <FILE.mzf> [--name NAME] [--rom-types] [--auto-rename]` | Add an MZF file after the last file |
| `rename <#\|NAME> <NAME>` | Rename a file |
| `delete <#\|NAME>...` | Delete one or more files |
| `create --format qdf\|mzq [--blank] [--overwrite]` | Create a new image |
| `format` | Format the image (erases everything) |
| `convert --to mzq\|qdf --out FILE [--dry-run] [--accept-loss] [--overwrite]` | Convert to the other format into a new file |
| `reorder <#\|NAME>...` | Put the files in the given order |
| `replace <#\|NAME> <FILE.mzf> [--rom-types]` | Replace the content of a file, keep its name and position |
| `compact [--out FILE] [--force-protected] [--dry-run] [--overwrite]` | Move the files together and drop everything between and after them |
| `recover --out FILE [--format qdf\|mzq] [--pick N,...] [--overwrite]`, `recover --dry-run` | Save the readable files into a new image, or only list them |
| `put-mzt <FILE.mzt> [--auto-rename] [--rom-types]` | Add all files of an MZT, or none of them |
| `get-mzt --out FILE [<#\|NAME>...] [--overwrite]` | Extract files (default all) into one MZT |
| `put-raw <FILE> --name NAME [--type T] [--start A] [--exec A] [--auto-rename]` | Add any file with a header given by the options |
| `patch --out FILE --offset A (--hex "A5 16" \| --from FILE) [--overwrite]` | Expert: overwrite bytes in a copy of the image |
| `fix-crc --out FILE <BLOCK> [--overwrite]` | Expert: recompute the CRC of a block in a copy of the image (QDF) |
| `set-count --out FILE <COUNT> [--overwrite]` | Expert: change the block count in a copy of the image |
| `export-range --out FILE --offset A --length N [--overwrite]` | Expert: copy a range of the image file into a file |

## Options

| Option | Values | Default | Description |
|--------|--------|---------|-------------|
| `-o`, `--output FMT` | text\|json\|csv | text | Output format; only for `info`, `dir`, `blocks`, `check`, `compact --dry-run` and `recover --dry-run` (an error otherwise) |
| `--charset MODE` | eu\|jp\|utf8-eu\|utf8-jp | eu | File name conversion, see below |
| `-y`, `--yes` | - | - | Skip the confirmation of `delete`, `replace`, `compact` and `format` |
| `--overwrite` | - | - | Allow replacing an existing output file, never the source image or the file of `--from` |
| `--out FILE` | path | - | Output file (`get`, `convert`, `compact`, `recover`, `get-mzt`, expert commands); an error for other commands |
| `--name NAME` | text | from the MZF | File name on the disk (`put`, `put-raw`; required by `put-raw`) |
| `--rom-types` | - | - | `put`, `replace` and `put-mzt` convert types 04h and 05h like the QX monitor (to 03h and 02h) |
| `--auto-rename` | - | - | `put`, `put-mzt` and `put-raw` append `~N` on a name collision |
| `--format qdf\|mzq` | qdf\|mzq | qdf; for `recover` the source format | Format of the new image (`create`, `recover`) |
| `--blank` | - | - | `create` makes an unformatted image (only zeros) |
| `--to mzq\|qdf` | mzq\|qdf | - | Target format of the conversion (`convert`) |
| `--dry-run` | - | - | `convert`, `compact` and `recover` print the report and write nothing; an error for other commands |
| `--accept-loss` | - | - | `convert` may lose data |
| `--all` | - | - | `blocks` lists all blocks |
| `--force-protected` | - | - | `compact --out` also carries over protected blocks after the count |
| `--pick N,...` | numbers from 1 | all | Which found files `recover` saves and in what order |
| `--type T` | 0-255 | 01h | File type (`put-raw`) |
| `--start A`, `--exec A` | 0-65535 | 1200h | Load and execution address (`put-raw`) |
| `--offset A` | number | - | Offset in the image file (`patch`, `export-range`) |
| `--length N` | number | - | Length of the range in bytes (`export-range`) |
| `--hex BYTES` | digit pairs | - | New bytes in hexadecimal, for example `"A5 16"` or `A516` (`patch`) |
| `--from FILE` | path | - | New bytes from a file (`patch`) |
| `--version`, `--lib-versions`, `-h`, `--help` | - | - | Tool version, library versions, help |

The options `--force-protected`, `--pick`, `--type`, `--start`, `--exec`, `--offset`, `--length`, `--hex` and
`--from` are an error for a command that does not know them, and nothing is written.

Numbers are entered in decimal (`4608`), as `0x1200`, or as `1200h`. Negative numbers, spaces and values
out of range are refused.

### Numbering and names

Files are numbered from **1** (like the rows of `dir`), blocks from **0** (like in `blocks`).

Offsets of `patch`, `export-range`, `recover` and `compact` are offsets **in the image file**. The `blocks` listing shows both:
`Offset` in the track and `File offset` in the image file (for QDF larger by the 16 B header, for MZQ the same).
Use `File offset` with `patch` and `export-range`.

An argument `<#|NAME>` made **only of decimal digits** is a file number; anything else is a name.
A file whose name is, say, `2024` can therefore be selected only by the number of its row.
The name is converted by `--charset` before the comparison (as when writing), so `get ALPHA` finds
a file whose Sharp MZ ASCII name is stored with different bytes than in ASCII.

**--charset MODE** controls how names are printed (`eu`, `jp`: single-byte conversion to ASCII,
`utf8-eu`, `utf8-jp`: UTF-8 including graphic characters) and chooses the Sharp MZ character set
variant (EU, JP) when names are entered (`<#|NAME>`, `--name`, the new name in `rename`). Entered names are
read as UTF-8 in every mode. A QD file name has at most 16 characters.

## The clean image rule

Edits (`put`, `put-mzt`, `put-raw`, `rename`, `replace`, `reorder`, `delete` and `compact` without `--out`) are performed only on a **clean image**: an image without any finding
in the check (`check`). Findings are, for example, an odd block count, blocks with a bad tail, protected
blocks after the count range, unknown data outside blocks or an unusual file length. Outside blocks
these bytes are known (not a finding): 00h and 16h, remnants of the format pattern (alternating 55h and
0AAh, the end of the pattern block, a lone 55h or 0AAh between 00h or 16h), in QDF the remnant of an old
count block right after a new count block (marker, count and a valid CRC, as left by the MZ-800 ROM
writing in the emulator) and in MZQ a run of 0FFh after the end of the pattern up to the end of the file.
Other non-zero bytes are unknown data. On an image that
is not clean the command prints the findings and fails (exit status 1) without touching the file.
Reading (`info`, `dir`, `blocks`, `check`, `get`, `get-mzt`) and the commands that write only a new file
(`convert`, `compact --out`, `recover`, expert commands) also work on an image with findings; `format`
repairs an image with findings. Use `recover` to save the files of a damaged image.

The output can never be the source image, not even with `--overwrite`. The tool recognises it also through
another spelling of the path (`..`), a hard link or a symbolic link.

Every edit runs on an in-memory copy of the image; the result is parsed again and verified (the same
files, unchanged bytes outside the edited area) and only then saved. Saving goes through a rescue copy:
`<name>.rescue-YYYYMMDD-HHMMSS.<extension>` is created next to the image, then the original is
overwritten and the copy is deleted on success. When saving fails, the tool prints the path of the copy
with the edited image.

## Commands in detail

### info, dir, blocks, check

`info` prints the format, file length, number of files, used and free space of the track, the largest
body of the next file, how many more files fit, and the status (`clean` or the number of finding kinds); for an image with findings also all findings, in the same lines as `check` (a `findings` array in JSON and CSV).
`dir` prints the number, name, type, size, start and exec address, and a `damaged` note for an entry
with a damaged header or body; for an image with findings it adds the line "Warning: N finding kind(s),
edits are refused (see 'check')" after the summary (on stderr with `-o json` and `-o csv`) and the exit
status stays 0. For each block `blocks` prints the kind (`count`, `header`, `body`,
`data`, `pattern`, `raw`), the offset in the track (for QDF without the 16 B header), the offset
in the image file, the data size, marker, flag, tail state and owner. JSON and CSV have them as `offset`
(in the track) and `file_offset` (in the image file, the last CSV column). Without `--all` it lists the blocks inside the count range (the
count block and the file blocks) and a line "N more blocks after the count (use --all)" when there are
more blocks after the count (protected or leftovers). `check` lists all findings with counts, for
unknown bytes also the offset of the first one in the track and in the file, and returns 1 when there is any finding.

`-o json` and `-o csv` are supported by these four commands and by `compact --dry-run` and
`recover --dry-run`. Elsewhere they are refused with an error.

### get

Extracts a file as MZF (128 B header + body). Bytes 12h and 13h of the QD header are lost, the MZF
comment has 38 B from the QD and zeros. The file is first written to a new temporary file `<output>.qdtmp` (when that name is taken, `<output>.qdtmp-1` and so on; an existing file of such a name is never overwritten or deleted) and renamed to the target only on success, so a failure leaves no partial file and an existing target (with `--overwrite`) stays unchanged; `--out` equal to the image is refused. Without `--out`, `<name>.mzf` is written to the current
directory (the name sanitised for the file system); an existing file is not replaced without
`--overwrite`. Works on images with findings too.

### put

Adds an MZF file after the last file. The name comes from the MZF header or from `--name`. On a name
collision the command without `--auto-rename` fails and the image is unchanged; with `--auto-rename`
`~N` is appended to the name (the first free N) and the name is shortened to 16 characters. The file
type is unchanged; `--rom-types` converts types 04h and 05h like the QX monitor. The file must fit
(for MZQ the image may grow to at most 82,958 B).

### rename, delete

`rename` changes only the name; the name must not belong to another file. `delete` removes one or more
files at once on a single copy and verifies the result once. Without `-y` it asks for confirmation on
an interactive terminal.

### create

Creates a new formatted image (QDF 81,936 B, MZQ 61,454 B); `--blank` makes an unformatted one (only
zeros, therefore not clean; only `format` works on it). An existing file is not replaced without `--overwrite`.

### format

Formats the image and erases everything. Before the operation it prints how many files and how much
data is lost: every file (number from 1, name per `--charset`, size), protected blocks and blocks with a bad CRC after the count, and unknown bytes outside blocks; the same list is printed with `-y`. When the image is
unusual (an MZQ longer than 82,958 B, a QDF of a length other than 81,936 B or with header reserve bytes
other than FFh), it is replaced by a new standard image of the same format and the tool says, before the
confirmation and after the operation, that **the file length or the header changes**.
Without `-y` it asks for confirmation on an interactive terminal.

### convert

Converts the image to the other format into a **new file**; the source is never changed. It always
prints a report (input and output blocks, losses, result length). A loss that needs consent is a dropped
truncated last block, a block with a bad tail, a raw block with an unknown marker or unknown data
outside blocks; the difference in CRCs, gaps and block positions follows from the format and needs no consent.

- without `--accept-loss` a lossy conversion fails (exit status 1), the report is printed and nothing is written;
- `--dry-run` prints the report and writes nothing (status 0, with a note when lossy that a real run would need `--accept-loss`);
- `--out` equal to the source file is refused; an existing `--out` only with `--overwrite`;
- converting to the same format is refused; a source with no block at all is refused.

QDF -> MZQ pads the result with zeros to 82,958 B, MZQ -> QDF gives a standard 81,936 B QDF with real
CRC-16 and canonical gaps.

### reorder

Changes the order of files. The arguments are the current numbers (or names) of **all** files in the new
order, each exactly once: `reorder 3 1 2` moves the current third file to the first place. The same order is
not an error and the file is then not rewritten.

### replace

Replaces the content of a file with the content of an MZF. The name and the position on the disk stay; the
type, addresses, comment and data come from the MZF. The new data may be shorter or longer as long as they fit.
Without `-y` it asks for confirmation on an interactive terminal and shows the number, the name, the old and the
new size.

### compact

Stores the files right after one another with canonical gaps and drops everything between and after them
(remnants of the format pattern, old blocks, unknown data). The files stay byte for byte the same and in the
same order.

- without `--out` it edits the image in place, and only a clean one; when that drops something, it asks for
  confirmation on an interactive terminal unless `-y` is given;
- with `--out` it writes a new image even from a source with findings; the source is not changed;
- protected blocks after the count range are carried over only with `--out` and `--force-protected`, after the
  last file;
- `--dry-run` prints the report and writes nothing, also with `-o json` or `-o csv`.

The report always shows the number of dropped non-zero bytes outside blocks (`dropped_outside`), dropped
blocks after the count (`dropped_blocks`), kept protected blocks (`kept_protected`) and their old and new
position in the image file. When the image cannot be compacted (a counted block with a bad CRC, missing
blocks, an invalid or missing count), the command prints the reason with the block number, writes nothing and
points to `recover`.

### recover

Finds the readable files even when the block count or the length of a block is damaged, and saves them into a
**new image**. The source is never changed. A file is recovered only when both its header and its body are
valid; the command does not repair damaged data.

The command always lists the files found (number from 1, name, type, size, addresses and the offset of the
header block) and the skipped blocks (block number, offset, length, tail state, reason and the file the block
belonged to). The name in the `File` column is always read from a header with a valid tail; `-` means that the file
cannot be told, `not certain` a body whose length does not match the header in front of it, and
`(same header as file N)` a header equal to the header of the found file N, so it may be only a second copy of it.
`(same header as another skipped block)` says the same about the header of a file that cannot be saved: that file counts
as lost only once. A row
with `-` instead of the block number and the reason `header inside other data` is a readable header of a lost file that
lies in the data of another block or in a gap.

The summary below the list tells how many files can be saved and how many cannot. It says that no file is lost only when
nothing suggests that another one is missing:

| Summary | Meaning |
|---------|---------|
| `Files that can be saved: 3, files that cannot: 1.` | The skipped blocks belong only to the files named. The header and the body of one file count once |
| `Files that can be saved: 3. Skipped blocks may contain other files.` | No lost file can be named, but it cannot be told what some skipped block belonged to |
| `Files that can be saved: 3. Other files may be missing; see Check.` | The track has fewer blocks than the block count says, or unknown bytes remain outside the files found. `check` gives the details |
| `Files that can be saved: 3. Other files may be missing or in skipped blocks; see Check.` | Both reasons above apply |
| `Files that can be saved: 3, files that cannot: at least 1. ...` | The files named are lost and others may be missing for the reason in the next sentence |

**The summary is not a guarantee.** A lost file may leave nothing on the track, for example when it is zeroed and the
count block is damaged or holds a lower count. Always compare the files found with what should have been on the disk.

The count is trusted only when its block has a valid tail and the value is at most 254; the count 255 of protected disks
is ignored. A header in data that belong to a lost file by their length may be the content of that file (for example a dump
of another Quick Disk): it is listed, but it does not count as a file that is certainly lost. The data of a file that can be
saved are not searched.

Notes on the files:

| Note | Meaning |
|------|---------|
| `after the count` | The file lies after the count range, the normal listing does not show it |
| `found by search` | The normal scan of the track does not know it, a search found it. It may also be data inside another damaged file, so check its content |
| `same name as N` | File N has the same name. Both are kept |

- `--dry-run` only prints the list (`-o json`: the arrays `files` and `skipped`; `-o csv`: one table whose first
  column `kind` is `file` or `skipped`) and does not need `--out`. A skipped block also has `file` (the name of the
  file, empty when it was not read from a header), `file_state` (`known`, `uncertain`, `unknown`, `repeated` = the
  same header as a found file or as an earlier skipped block), `same_header_as` (the number of the found file,
  otherwise 0) and `may_hold_file` (a file
  nothing can be said about may have been lost with the block). A header inside other data has the `reason`
  `hidden_header`, `block` -1 in JSON and an empty `number` in CSV. JSON ends with `missing_blocks` (how many blocks are
  missing according to the count) and `unknown_bytes` (unknown bytes outside the files found); in CSV a non-zero value has
  its own last row with the `kind` `missing_blocks` or `unknown_bytes` and the value in `number`;
- `--pick 3,1` saves only the selected files in the given order;
- `--format` chooses the format of the result, the default is the source format;
- when the selected files do not fit, it fails with "The selected files do not fit on one Quick Disk";
- when no file is found, it fails and writes nothing (exit status 0 with `--dry-run`).

All offsets in text, JSON and CSV are **in the image file** (for QDF including the 16 B header), so they can be
used directly in `patch` and `export-range`. The `File offset` column (`offset` in JSON and CSV) is the start of the
block including its sync bytes, for a file as well as for a skipped block, the same as in the `blocks` listing; for a
file it is the header block. `header_offset` and `body_offset` of a file in JSON and CSV point to the block marker
A5h; the body data start 4 B further.

A QDF with a damaged `-QD format-` text at its start is refused by `recover`. If it is in fact an MZQ image, just
rename it to `.mzq`. For a QDF, repair the text first and continue with the copy: `patch --offset 0 --hex "2D 51 44 20 66 6F 72 6D 61 74 2D" --out repaired.qdf`.

### put-mzt, get-mzt

An MZT is several MZF files one after another in a single file. `put-mzt` adds **all of them or none**: it
checks the whole input first and on any error the image is unchanged. A name collision is an error; the message
gives the number of the file in the MZT (from 1, `CMTSPEED` speed headers are not counted) and its name. With `--auto-rename` colliding files are renamed
to `~N`. Nothing may follow the last file, so zero padding (for example after a transfer through CP/M) is
refused. `CMTSPEED` speed headers are skipped and reported, as are files that lost the end of their MZF comment
(a Quick Disk keeps only 38 B of it).

`get-mzt` writes the given files, or all files without arguments. The order is always that of the disk, not of
the arguments. A damaged file in the selection is an error and nothing is written. Non-zero header bytes 12h or
13h, which MZF cannot store, are reported.

### put-raw

Adds the content of any file (at most 65,535 B) as a new last file. `--name` is required; the type is 01h
without `--type` and the addresses are 1200h without `--start` and `--exec`. Name collisions are handled like in
`put`.

### patch, fix-crc, set-count, export-range

Expert changes of image bytes. They always write a **new file** (`--out`); the source is never changed and may
have findings. After writing, the tool prints a warning when the new image has findings or is no longer
recognised as a Quick Disk; the exit status stays 0.

- `patch` overwrites bytes from an offset in the image file. The image length does not change and block CRCs are
  not recomputed. `--out` must not be the file of `--from`, not even with `--overwrite`.
- `fix-crc` recomputes the CRC of one QDF block (number from 0 as in `blocks`) and prints the stored and the
  computed CRC. MZQ has no CRC. A block with a wrong length is computed with that wrong length.
- `set-count` changes the block count in the count block, for QDF together with its CRC, and prints which blocks
  entered or left the count range. The count must be even (every file has two blocks) and at most the number of
  blocks on the track; otherwise the command prints the allowed maximum. When the track has no count block, use
  `recover`.
- `export-range` copies a range of the image file unchanged into a file.

## Exit status

| Code | Meaning |
|------|---------|
| 0 | Success (for `check`: a clean image) |
| 1 | Error (including `check` with findings, an edit of an unclean image refused, a lossy conversion without `--accept-loss`, output to the source image) |

## Examples

```bash
mzdsk-qd disk.qdf create --format qdf
mzdsk-qd disk.qdf put game.mzf
mzdsk-qd disk.qdf put game.mzf --auto-rename
mzdsk-qd disk.qdf dir
mzdsk-qd -o json disk.qdf dir
mzdsk-qd disk.qdf get 1 --out game.mzf
mzdsk-qd disk.qdf get GAME
mzdsk-qd disk.qdf rename 1 NEWNAME
mzdsk-qd -y disk.qdf delete 2 3
mzdsk-qd disk.qdf check
mzdsk-qd disk.qdf blocks --all
mzdsk-qd disk.qdf convert --to mzq --out disk.mzq --dry-run
mzdsk-qd disk.qdf convert --to mzq --out disk.mzq
mzdsk-qd -y disk.qdf format
mzdsk-qd disk.qdf reorder 3 1 2
mzdsk-qd disk.qdf replace GAME game-v2.mzf
mzdsk-qd disk.qdf compact --dry-run
mzdsk-qd disk.qdf compact
mzdsk-qd disk.qdf put-mzt tape.mzt --auto-rename
mzdsk-qd disk.qdf get-mzt --out tape.mzt
mzdsk-qd disk.qdf put-raw data.bin --name DATA --type 03h --start 0xC000 --exec 0xC000
mzdsk-qd damaged.qdf recover --dry-run
mzdsk-qd damaged.qdf recover --out rescued.qdf --pick 1,3
mzdsk-qd damaged.qdf export-range --offset 7998 --length 394 --out block.bin
mzdsk-qd damaged.qdf patch --offset 1F40h --hex "A5 05" --out patched.qdf
mzdsk-qd patched.qdf fix-crc 2 --out fixed.qdf
mzdsk-qd damaged.qdf set-count 4 --out counted.qdf
```

Example `dir` output:

```
  #   Name              Type  Size   Start  Exec   Note
  --- ----------------  ----  -----  -----  -----  ----
  1   BETA              01    500    1200   1200

  1 file(s), 73416 bytes free
```

## Files and limits

- Loading an image is limited to 4 MiB (real images are at most tens of KB).
- Paths and names may contain non-ASCII characters. On Windows the tool takes its arguments from the
  wide command line and opens, saves and renames files through the wide (UTF-16) API, so
  `mzdsk-qd "žluť.qdf" create` creates exactly `žluť.qdf`. Messages print paths and names as UTF-8;
  a console using another code page shows the non-ASCII characters incorrectly (only on screen).
- `mzdsk-info` recognises a Quick Disk image and prints a short summary; use `mzdsk-qd` to work with it.
  `mzdsk-create` does not create Quick Disks; that is what `mzdsk-qd create` is for.
