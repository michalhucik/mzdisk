#!/bin/bash
# CLI testy: mzdsk-qd (obrazy Quick Disku QDF a MZQ) a rozpoznání v mzdsk-info.

source "$(dirname "$0")/helpers.sh"

echo "=== $0 ==="

## Velikost souboru v bajtech
fsize() {
    wc -c < "$1" | tr -d ' '
}

## Nový naformátovaný obraz QDF se dvěma soubory ALPHA (300 B) a BETA (500 B)
## qd_with_two <obraz> [qdf|mzq]
qd_with_two() {
    local img="$1"
    local fmt="${2:-qdf}"
    "$MZDSK_QD" "$img" create --format "$fmt" >/dev/null 2>&1 || return 1
    make_mzf "$TEST_TMPDIR/ALPHA.mzf" ALPHA 300
    make_mzf "$TEST_TMPDIR/BETA.mzf" BETA 500
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/ALPHA.mzf" >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/BETA.mzf" >/dev/null 2>&1 || return 1
}

## Počet souborů v adresáři podle JSON výstupu
qd_count() {
    "$MZDSK_QD" -o json "$1" dir 2>/dev/null | grep -c '"name"'
}

## Zkopíruje MZF a nastaví bajt 11h (zakončení jména) na 0Dh: tak ho vrací Get
## (QD ukládá jméno jako 17 B, MZF má na bajtu 11h vždy 0Dh)
mzf_with_terminator() {
    cp "$1" "$2"
    printf '\x0d' | dd of="$2" bs=1 seek=17 conv=notrunc 2>/dev/null
}

## Přepíše jeden bajt uvnitř volného místa (za posledním souborem) => nález
corrupt_image() {
    local img="$1"
    local size
    size=$(fsize "$img")
    printf '\x42' | dd of="$img" bs=1 seek=$((size - 100)) conv=notrunc 2>/dev/null
}

## CRC-16/ARC (jako qd_crc16()) nad bajty zadanými desítkově, výsledek desítkově
crc16_arc() {
    local crc=0 b i
    for b in "$@"; do
        crc=$(( crc ^ b ))
        for i in 1 2 3 4 5 6 7 8; do
            if (( crc & 1 )); then crc=$(( (crc >> 1) ^ 0xA001 )); else crc=$(( crc >> 1 )); fi
        done
    done
    echo "$crc"
}

## Přepíše blok počtu QDF od offsetu stopy 4807 tak, jak ho zapisuje ROM MZ-800 při QS
## v emulátoru (10 x 16h, A5h, počet, CRC, 15 x 16h); starý blok z create (od 4826)
## zůstane od 4836 jako zbytek A5h, počet, CRC a 6 x 16h (pravidlo R-K)
rom_count_rewrite() {
    local img="$1"
    local count
    count=$(od -An -tu1 -j $((16 + 4837)) -N1 "$img" | tr -d ' ')
    local crc
    crc=$(crc16_arc 165 "$count")
    local seq="" i
    for (( i = 0; i < 10; i++ )); do seq="$seq\\x16"; done
    seq="$seq\\xa5$(printf '\\x%02x\\x%02x\\x%02x' "$count" $(( crc & 255 )) $(( crc >> 8 )))"
    for (( i = 0; i < 15; i++ )); do seq="$seq\\x16"; done
    printf "$seq" | dd of="$img" bs=1 seek=$((16 + 4807)) conv=notrunc 2>/dev/null
}


test_qd_version() {
    local out
    out=$("$MZDSK_QD" --version 2>&1)
    assert_contains "$out" "mzdsk-qd" "version prints tool name" || return 1
    out=$("$MZDSK_QD" --lib-versions 2>&1)
    assert_contains "$out" "mzdsk_qd" "lib versions list mzdsk_qd" || return 1
}

test_qd_create_qdf() {
    local img="$TEST_TMPDIR/new.qdf"
    "$MZDSK_QD" "$img" create --format qdf >/dev/null 2>&1
    assert_eq "$?" "0" "create qdf succeeds" || return 1
    assert_eq "$(fsize "$img")" "81936" "qdf size" || return 1
}

test_qd_create_mzq() {
    local img="$TEST_TMPDIR/new.mzq"
    "$MZDSK_QD" "$img" create --format mzq >/dev/null 2>&1
    assert_eq "$?" "0" "create mzq succeeds" || return 1
    assert_eq "$(fsize "$img")" "61454" "mzq size" || return 1
}

test_qd_create_refuses_existing() {
    local img="$TEST_TMPDIR/exists.qdf"
    "$MZDSK_QD" "$img" create --format qdf >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" create --format qdf >/dev/null 2>&1
    assert_eq "$?" "1" "create refuses existing file" || return 1
    "$MZDSK_QD" "$img" create --format qdf --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "create --overwrite replaces" || return 1
}

test_qd_create_blank() {
    local img="$TEST_TMPDIR/blank.qdf"
    "$MZDSK_QD" "$img" create --format qdf --blank >/dev/null 2>&1
    assert_eq "$?" "0" "create --blank succeeds" || return 1
    "$MZDSK_QD" "$img" check >/dev/null 2>&1
    assert_eq "$?" "1" "blank image is not clean" || return 1
    "$MZDSK_QD" -y "$img" format >/dev/null 2>&1
    assert_eq "$?" "0" "format of blank image" || return 1
    "$MZDSK_QD" "$img" check >/dev/null 2>&1
    assert_eq "$?" "0" "formatted image is clean" || return 1
}

test_qd_put_and_dir() {
    local img="$TEST_TMPDIR/two.qdf"
    qd_with_two "$img" || return 1
    local out
    out=$("$MZDSK_QD" "$img" dir 2>&1)
    assert_contains "$out" "ALPHA" "dir lists ALPHA" || return 1
    assert_contains "$out" "BETA" "dir lists BETA" || return 1
    assert_eq "$(qd_count "$img")" "2" "two files" || return 1
    out=$("$MZDSK_QD" -o csv "$img" dir 2>&1)
    assert_contains "$out" "^1," "csv row for file 1" || return 1
    assert_contains "$out" "^2," "csv row for file 2" || return 1
}

test_qd_put_mzq() {
    local img="$TEST_TMPDIR/two.mzq"
    qd_with_two "$img" mzq || return 1
    assert_eq "$(qd_count "$img")" "2" "two files in MZQ" || return 1
    "$MZDSK_QD" "$img" check >/dev/null 2>&1
    assert_eq "$?" "0" "mzq clean" || return 1
}

test_qd_get_roundtrip() {
    local img="$TEST_TMPDIR/rt.qdf"
    qd_with_two "$img" || return 1
    local out="$TEST_TMPDIR/rt_out.mzf"
    "$MZDSK_QD" "$img" get 2 --out "$out" >/dev/null 2>&1
    assert_eq "$?" "0" "get by index" || return 1
    mzf_with_terminator "$TEST_TMPDIR/BETA.mzf" "$TEST_TMPDIR/BETA.exp"
    cmp -s "$out" "$TEST_TMPDIR/BETA.exp"
    assert_eq "$?" "0" "get returns the original MZF" || return 1
    local out2="$TEST_TMPDIR/rt_out2.mzf"
    "$MZDSK_QD" "$img" get ALPHA --out "$out2" >/dev/null 2>&1
    assert_eq "$?" "0" "get by name" || return 1
    mzf_with_terminator "$TEST_TMPDIR/ALPHA.mzf" "$TEST_TMPDIR/ALPHA.exp"
    cmp -s "$out2" "$TEST_TMPDIR/ALPHA.exp"
    assert_eq "$?" "0" "get by name returns the original" || return 1
    "$MZDSK_QD" "$img" get 1 --out "$out2" >/dev/null 2>&1
    assert_eq "$?" "1" "get refuses to overwrite" || return 1
    "$MZDSK_QD" "$img" get 1 --out "$out2" --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "get --overwrite" || return 1
}

test_qd_get_default_name() {
    local img="$TEST_TMPDIR/gd.qdf"
    qd_with_two "$img" || return 1
    local wd="$TEST_TMPDIR/gd_wd"
    mkdir -p "$wd"
    (cd "$wd" && "$MZDSK_QD" "$img" get 1 >/dev/null 2>&1)
    assert_eq "$?" "0" "get without --out" || return 1
    assert_file_exists "$wd/ALPHA.mzf" "default output name" || return 1
}

test_qd_get_bad_index() {
    local img="$TEST_TMPDIR/bi.qdf"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" "$img" get 3 --out "$TEST_TMPDIR/bi.mzf" >/dev/null 2>&1
    assert_eq "$?" "1" "index 3 out of range" || return 1
    "$MZDSK_QD" "$img" get 0 --out "$TEST_TMPDIR/bi.mzf" >/dev/null 2>&1
    assert_eq "$?" "1" "index 0 is invalid (1-based)" || return 1
    "$MZDSK_QD" "$img" get NOSUCH --out "$TEST_TMPDIR/bi.mzf" >/dev/null 2>&1
    assert_eq "$?" "1" "unknown name" || return 1
}

test_qd_put_collision() {
    local img="$TEST_TMPDIR/col.qdf"
    qd_with_two "$img" || return 1
    local before
    before=$(sha1sum < "$img")
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/ALPHA.mzf" >/dev/null 2>&1
    assert_eq "$?" "1" "put with colliding name fails" || return 1
    assert_eq "$(sha1sum < "$img")" "$before" "image unchanged after collision" || return 1
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/ALPHA.mzf" --auto-rename >/dev/null 2>&1
    assert_eq "$?" "0" "put --auto-rename" || return 1
    local out
    out=$("$MZDSK_QD" "$img" dir 2>&1)
    assert_contains "$out" "ALPHA~1" "renamed file present" || return 1
}

test_qd_put_name_option() {
    local img="$TEST_TMPDIR/pn.qdf"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/ALPHA.mzf" --name OTHER >/dev/null 2>&1
    assert_eq "$?" "0" "put --name" || return 1
    local out
    out=$("$MZDSK_QD" "$img" dir 2>&1)
    assert_contains "$out" "OTHER" "named file present" || return 1
}

test_qd_rename() {
    local img="$TEST_TMPDIR/ren.qdf"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" "$img" rename 1 GAMMA >/dev/null 2>&1
    assert_eq "$?" "0" "rename by index" || return 1
    local out
    out=$("$MZDSK_QD" "$img" dir 2>&1)
    assert_contains "$out" "GAMMA" "new name listed" || return 1
    assert_not_contains "$out" "ALPHA" "old name gone" || return 1
    "$MZDSK_QD" "$img" rename BETA GAMMA >/dev/null 2>&1
    assert_eq "$?" "1" "rename to existing name fails" || return 1
}

test_qd_delete() {
    local img="$TEST_TMPDIR/del.qdf"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" -y "$img" delete 1 >/dev/null 2>&1
    assert_eq "$?" "0" "delete first" || return 1
    assert_eq "$(qd_count "$img")" "1" "one file left" || return 1
    local out
    out=$("$MZDSK_QD" "$img" dir 2>&1)
    assert_contains "$out" "BETA" "BETA remains" || return 1
    "$MZDSK_QD" -y "$img" delete BETA >/dev/null 2>&1
    assert_eq "$?" "0" "delete by name" || return 1
    assert_eq "$(qd_count "$img")" "0" "empty" || return 1
}

test_qd_delete_many() {
    local img="$TEST_TMPDIR/delm.qdf"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" -y "$img" delete 1 2 >/dev/null 2>&1
    assert_eq "$?" "0" "delete two" || return 1
    assert_eq "$(qd_count "$img")" "0" "empty after delete 1 2" || return 1
}

test_qd_check_clean() {
    local img="$TEST_TMPDIR/chk.qdf"
    qd_with_two "$img" || return 1
    local out
    out=$("$MZDSK_QD" "$img" check 2>&1)
    assert_eq "$?" "0" "check of a clean image returns 0" || return 1
    assert_contains "$out" "clean" "check says clean" || return 1
}

test_qd_check_damaged_and_refused_edit() {
    local img="$TEST_TMPDIR/dmg.qdf"
    qd_with_two "$img" || return 1
    corrupt_image "$img"
    local out
    out=$("$MZDSK_QD" "$img" check 2>&1)
    assert_eq "$?" "1" "check of a damaged image returns 1" || return 1
    assert_contains "$out" "nknown" "check lists the finding" || return 1
    local before
    before=$(sha1sum < "$img")
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/ALPHA.mzf" --name NEWONE >/dev/null 2>&1
    assert_eq "$?" "1" "put into a damaged image fails" || return 1
    assert_eq "$(sha1sum < "$img")" "$before" "damaged image unchanged after put" || return 1
    "$MZDSK_QD" -y "$img" delete 1 >/dev/null 2>&1
    assert_eq "$?" "1" "delete in a damaged image fails" || return 1
    "$MZDSK_QD" "$img" rename 1 ZZZ >/dev/null 2>&1
    assert_eq "$?" "1" "rename in a damaged image fails" || return 1
    assert_eq "$(sha1sum < "$img")" "$before" "damaged image unchanged" || return 1
    # čtení funguje i nad poškozeným obrazem
    "$MZDSK_QD" "$img" get 1 --out "$TEST_TMPDIR/dmg.mzf" >/dev/null 2>&1
    assert_eq "$?" "0" "get works on a damaged image" || return 1
}

test_qd_format() {
    local img="$TEST_TMPDIR/fmt.qdf"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" -y "$img" format >/dev/null 2>&1
    assert_eq "$?" "0" "format -y" || return 1
    assert_eq "$(qd_count "$img")" "0" "no files after format" || return 1
    "$MZDSK_QD" "$img" check >/dev/null 2>&1
    assert_eq "$?" "0" "clean after format" || return 1
}

test_qd_format_repairs_damaged() {
    local img="$TEST_TMPDIR/fmtd.qdf"
    qd_with_two "$img" || return 1
    corrupt_image "$img"
    "$MZDSK_QD" -y "$img" format >/dev/null 2>&1
    assert_eq "$?" "0" "format of a damaged image" || return 1
    "$MZDSK_QD" "$img" check >/dev/null 2>&1
    assert_eq "$?" "0" "clean after format" || return 1
}

test_qd_convert_roundtrip() {
    local src="$TEST_TMPDIR/cv.qdf"
    qd_with_two "$src" || return 1
    local mzq="$TEST_TMPDIR/cv.mzq"
    local back="$TEST_TMPDIR/cv_back.qdf"
    "$MZDSK_QD" "$src" convert --to mzq --out "$mzq" >/dev/null 2>&1
    assert_eq "$?" "0" "convert qdf to mzq" || return 1
    assert_eq "$(qd_count "$mzq")" "2" "two files in mzq" || return 1
    "$MZDSK_QD" "$mzq" convert --to qdf --out "$back" >/dev/null 2>&1
    assert_eq "$?" "0" "convert mzq to qdf" || return 1
    local i
    for i in 1 2; do
        "$MZDSK_QD" "$src" get $i --out "$TEST_TMPDIR/cv_a$i.mzf" >/dev/null 2>&1 || return 1
        "$MZDSK_QD" "$back" get $i --out "$TEST_TMPDIR/cv_b$i.mzf" >/dev/null 2>&1 || return 1
        cmp -s "$TEST_TMPDIR/cv_a$i.mzf" "$TEST_TMPDIR/cv_b$i.mzf"
        assert_eq "$?" "0" "file $i equal after roundtrip" || return 1
    done
}

test_qd_convert_dry_run() {
    local src="$TEST_TMPDIR/dr.qdf"
    qd_with_two "$src" || return 1
    local out="$TEST_TMPDIR/dr.mzq"
    local text
    text=$("$MZDSK_QD" "$src" convert --to mzq --out "$out" --dry-run 2>&1)
    assert_eq "$?" "0" "dry-run succeeds" || return 1
    [ ! -e "$out" ]
    assert_eq "$?" "0" "dry-run writes nothing" || return 1
    assert_contains "$text" "Dry run" "dry-run is announced" || return 1
}

test_qd_convert_lossy_needs_accept() {
    local src="$TEST_TMPDIR/ls.qdf"
    qd_with_two "$src" || return 1
    corrupt_image "$src"
    local out="$TEST_TMPDIR/ls.mzq"
    "$MZDSK_QD" "$src" convert --to mzq --out "$out" >/dev/null 2>&1
    assert_eq "$?" "1" "lossy convert without --accept-loss fails" || return 1
    [ ! -e "$out" ]
    assert_eq "$?" "0" "no output after refused lossy convert" || return 1
    "$MZDSK_QD" "$src" convert --to mzq --out "$out" --accept-loss >/dev/null 2>&1
    assert_eq "$?" "0" "lossy convert with --accept-loss" || return 1
    assert_file_exists "$out" "output written" || return 1
}

test_qd_convert_refusals() {
    local src="$TEST_TMPDIR/rf.qdf"
    qd_with_two "$src" || return 1
    "$MZDSK_QD" "$src" convert --to mzq --out "$src" >/dev/null 2>&1
    assert_eq "$?" "1" "convert onto the source fails" || return 1
    "$MZDSK_QD" "$src" convert --to qdf --out "$TEST_TMPDIR/rf2.qdf" >/dev/null 2>&1
    assert_eq "$?" "1" "convert to the same format fails" || return 1
    local out="$TEST_TMPDIR/rf.mzq"
    "$MZDSK_QD" "$src" convert --to mzq --out "$out" >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$src" convert --to mzq --out "$out" >/dev/null 2>&1
    assert_eq "$?" "1" "convert onto an existing file fails" || return 1
    "$MZDSK_QD" "$src" convert --to mzq --out "$out" --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "convert --overwrite" || return 1
}

test_qd_info_blocks() {
    local img="$TEST_TMPDIR/ib.qdf"
    qd_with_two "$img" || return 1
    local out
    out=$("$MZDSK_QD" "$img" info 2>&1)
    assert_eq "$?" "0" "info" || return 1
    assert_contains "$out" "QDF" "info names the format" || return 1
    out=$("$MZDSK_QD" "$img" blocks 2>&1)
    assert_eq "$?" "0" "blocks" || return 1
    assert_contains "$out" "file 1 header" "blocks names the owner of a block" || return 1
    assert_contains "$out" "block(s) listed" "blocks prints the count" || return 1
    out=$("$MZDSK_QD" "$img" blocks --all 2>&1)
    assert_eq "$?" "0" "blocks --all" || return 1
}

## blocks: offset ve stopě (offset) i v souboru obrazu (file_offset; QDF o 16 B víc, MZQ stejně)
test_qd_blocks_file_offset() {
    local ext img out hdr row track file
    for ext in qdf mzq; do
        img="$TEST_TMPDIR/bfo.$ext"
        qd_with_two "$img" "$ext" || return 1
        out=$("$MZDSK_QD" -o csv "$img" blocks | tr -d '\r')
        hdr=$(printf '%s\n' "$out" | grep '^block,')
        assert_eq "$hdr" "block,kind,offset,size,marker,flag,tail,owner,file_offset" "$ext: CSV columns" || return 1
        row=$(printf '%s\n' "$out" | grep '^1,')
        track=$(printf '%s\n' "$row" | cut -d, -f3)
        file=$(printf '%s\n' "$row" | cut -d, -f9)
        assert_eq "$file" "$(( track + $(track_base "$img") ))" "$ext: file offset of block 1" || return 1
        out=$("$MZDSK_QD" -o json "$img" blocks --all | tr -d '\r')
        assert_contains "$out" "\"file_offset\": $file" "$ext: file_offset in JSON" || return 1
        out=$("$MZDSK_QD" "$img" blocks | tr -d '\r')
        assert_contains "$out" "Offset  File offset" "$ext: text names both offsets" || return 1
        assert_eq "$(printf '%s\n' "$out" | awk '$1 == "1" { print $3, $4 }')" "$track $file" \
                  "$ext: both offsets in the text row" || return 1
        ## offset souboru jde rovnou do export-range: na začátku bloku je synchronizace 16h
        "$MZDSK_QD" "$img" export-range --offset "$file" --length 1 --out "$TEST_TMPDIR/bfo.bin" --overwrite >/dev/null 2>&1
        assert_eq "$?" "0" "$ext: export-range at the file offset" || return 1
        assert_eq "$(od -An -tx1 "$TEST_TMPDIR/bfo.bin" | tr -d ' ')" "16" "$ext: sync byte" || return 1
    done
}

test_qd_json_parsable() {
    local img="$TEST_TMPDIR/js.qdf"
    qd_with_two "$img" || return 1
    local cmd
    for cmd in info dir blocks check; do
        "$MZDSK_QD" -o json "$img" $cmd > "$TEST_TMPDIR/js_$cmd.json" 2>/dev/null
        if command -v python3 >/dev/null 2>&1; then
            python3 -c "import json,sys; json.load(open(sys.argv[1]))" "$TEST_TMPDIR/js_$cmd.json"
            assert_eq "$?" "0" "json of $cmd parses" || return 1
        fi
    done
}

test_qd_option_after_command() {
    local img="$TEST_TMPDIR/oc.qdf"
    qd_with_two "$img" || return 1
    local out
    out=$("$MZDSK_QD" "$img" dir -o json 2>&1)
    assert_contains "$out" '"name"' "-o after the command" || return 1
}

test_qd_not_qd_image() {
    local f="$TEST_TMPDIR/notqd.bin"
    head -c 1000 /dev/urandom > "$f"
    "$MZDSK_QD" "$f" dir >/dev/null 2>&1
    assert_eq "$?" "1" "random file is not a QD image" || return 1
    "$MZDSK_QD" "$TEST_TMPDIR/does_not_exist.qdf" dir >/dev/null 2>&1
    assert_eq "$?" "1" "missing file" || return 1
}

test_qd_info_tool_recognises_qd() {
    local img="$TEST_TMPDIR/mi.qdf"
    qd_with_two "$img" || return 1
    local out
    out=$("$MZDSK_INFO" "$img" 2>&1)
    assert_eq "$?" "0" "mzdsk-info on QDF exits 0" || return 1
    assert_contains "$out" "Quick Disk" "mzdsk-info names Quick Disk" || return 1
    assert_contains "$out" "mzdsk-qd" "mzdsk-info points to mzdsk-qd" || return 1
    local mzq="$TEST_TMPDIR/mi.mzq"
    qd_with_two "$mzq" mzq || return 1
    out=$("$MZDSK_INFO" "$mzq" 2>&1)
    assert_eq "$?" "0" "mzdsk-info on MZQ exits 0" || return 1
    assert_contains "$out" "MZQ" "mzdsk-info names MZQ" || return 1
}

test_qd_info_tool_bad_mzq() {
    local f="$TEST_TMPDIR/bad.mzq"
    head -c 500 /dev/urandom > "$f"
    local out
    out=$("$MZDSK_INFO" "$f" 2>&1)
    assert_eq "$?" "1" "bad .mzq makes mzdsk-info fail" || return 1
    assert_contains "$out" "Quick Disk" "message mentions Quick Disk" || return 1
}


test_qd_info_lists_findings() {
    local img="$TEST_TMPDIR/inf.qdf"
    qd_with_two "$img" || return 1
    corrupt_image "$img"
    local out
    out=$("$MZDSK_QD" "$img" info 2>&1)
    assert_eq "$?" "0" "info of a damaged image still returns 0" || return 1
    assert_contains "$out" "nknown data" "info lists the finding" || return 1
    out=$("$MZDSK_QD" -o json "$img" info 2>&1)
    assert_contains "$out" '"unknown_data"' "json info carries the findings" || return 1
}

test_qd_format_names_lost_files() {
    local img="$TEST_TMPDIR/fnl.qdf"
    qd_with_two "$img" || return 1
    local out
    out=$("$MZDSK_QD" -y "$img" format 2>&1)
    assert_eq "$?" "0" "format -y" || return 1
    assert_contains "$out" "file 1: ALPHA" "first lost file is named" || return 1
    assert_contains "$out" "file 2: BETA" "second lost file is named" || return 1
}

## Závěrečný posudek, M2: format vypíše i blok za počtem s vadným CRC
test_qd_format_lists_bad_block_after_count() {
    local img="$TEST_TMPDIR/fxt.qdf" out
    qd_with_two "$img" || return 1
    "$MZDSK_QD" "$img" set-count 2 --out "$img.2" >/dev/null 2>&1 || return 1
    poke "$img.2" $(( $(marker_at "$img" 4) + 9 )) '\x00\x01\x02'
    out=$("$MZDSK_QD" -y "$img.2" format 2>&1)
    assert_contains "$out" "1 block(s) with a bad CRC after the count" "bad block after the count is listed" || return 1
    out=$("$MZDSK_QD" -y "$img" format 2>&1)
    assert_not_contains "$out" "bad CRC" "nothing to list" || return 1
}

## Závěrečný posudek, M1: check uvede u neznámých bajtů offset ve stopě i v souboru
test_qd_check_unknown_file_offset() {
    local fmt img out off
    for fmt in qdf mzq; do
        img="$TEST_TMPDIR/cuo.$fmt"
        qd_with_two "$img" "$fmt" || return 1
        corrupt_image "$img"
        off=$(( $(fsize "$img") - 100 ))
        out=$("$MZDSK_QD" "$img" check 2>&1)
        assert_contains "$out" "Unknown data outside blocks: 1 (first at track offset $((off - $(track_base "$img"))), file offset $off)" "$fmt" || return 1
    done
}

test_qd_format_short_mzq_announces_length() {
    local img="$TEST_TMPDIR/short.mzq"
    "$MZDSK_QD" "$img" create --format mzq >/dev/null 2>&1 || return 1
    head -c 30000 "$img" > "$img.cut"
    local out
    out=$("$MZDSK_QD" -y "$img.cut" format 2>&1)
    assert_contains "$out" "non-standard length" "growth is announced before the operation" || return 1
}

test_qd_get_refuses_image_as_output() {
    local img="$TEST_TMPDIR/gso.qdf"
    qd_with_two "$img" || return 1
    local before
    before=$(sha1sum < "$img")
    "$MZDSK_QD" "$img" get 1 --out "$img" --overwrite >/dev/null 2>&1
    assert_eq "$?" "1" "get onto the image fails" || return 1
    assert_eq "$(sha1sum < "$img")" "$before" "image unchanged" || return 1
}

test_qd_get_failure_leaves_nothing() {
    local img="$TEST_TMPDIR/gf.qdf"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" "$img" get 1 --out "$TEST_TMPDIR/no_such_dir/x.mzf" >/dev/null 2>&1
    assert_eq "$?" "1" "get into a missing directory fails" || return 1
    [ ! -e "$TEST_TMPDIR/no_such_dir" ]
    assert_eq "$?" "0" "nothing created" || return 1
    # existující cíl zůstane beze změny, když zápis selže (cíl je adresář)
    mkdir "$TEST_TMPDIR/dirtarget.mzf"
    "$MZDSK_QD" "$img" get 1 --out "$TEST_TMPDIR/dirtarget.mzf" --overwrite >/dev/null 2>&1
    assert_eq "$?" "1" "get onto a directory fails" || return 1
    [ -d "$TEST_TMPDIR/dirtarget.mzf" ] && [ ! -e "$TEST_TMPDIR/dirtarget.mzf.qdtmp" ]
    assert_eq "$?" "0" "target intact and no temporary file left" || return 1
}

test_qd_get_overwrite_replaces() {
    local img="$TEST_TMPDIR/gor.qdf"
    qd_with_two "$img" || return 1
    echo old > "$TEST_TMPDIR/gor.mzf"
    "$MZDSK_QD" "$img" get 1 --out "$TEST_TMPDIR/gor.mzf" --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "get --overwrite" || return 1
    assert_eq "$(fsize "$TEST_TMPDIR/gor.mzf")" "428" "target replaced with the full MZF" || return 1
}

test_qd_put_readonly_reports_rescue() {
    local img="$TEST_TMPDIR/ro.qdf"
    qd_with_two "$img" || return 1
    local before err rc
    before=$(sha1sum < "$img")
    chmod a-w "$img"
    err=$("$MZDSK_QD" "$img" put "$TEST_TMPDIR/ALPHA.mzf" --name THIRD 2>&1 >/dev/null)
    rc=$?
    chmod u+w "$img"
    if [ "$rc" = "0" ]; then
        echo "SKIP: write to a read-only file succeeded (running as superuser?)"
        return 0
    fi
    assert_eq "$rc" "1" "failed save returns 1" || return 1
    assert_contains "$err" "Could not save Quick Disk image" "error names the Quick Disk image" || return 1
    assert_not_contains "$err" "DSK" "error does not mention DSK" || return 1
    assert_contains "$err" "A complete copy of the modified image was saved to:" "rescue path is reported" || return 1
    assert_eq "$(sha1sum < "$img")" "$before" "original unchanged" || return 1
}


test_qd_dir_warns_on_findings() {
    local img="$TEST_TMPDIR/dirw.qdf"
    qd_with_two "$img" || return 1
    local out
    out=$("$MZDSK_QD" "$img" dir 2>&1)
    assert_not_contains "$out" "Warning" "dir of a clean image has no warning" || return 1
    corrupt_image "$img"
    out=$("$MZDSK_QD" "$img" dir 2>/dev/null)
    assert_eq "$?" "0" "dir of an image with findings still returns 0" || return 1
    assert_contains "$out" "2 file(s)" "dir still lists the files" || return 1
    assert_contains "$out" "Warning: 1 finding kind(s), edits are refused (see 'check')" "dir warns" || return 1
    out=$("$MZDSK_QD" -o json "$img" dir 2>/dev/null)
    assert_eq "$?" "0" "json dir of an image with findings returns 0" || return 1
    assert_not_contains "$out" "Warning" "json stdout stays clean" || return 1
    out=$("$MZDSK_QD" -o json "$img" dir 2>&1 >/dev/null)
    assert_contains "$out" "Warning: 1 finding kind(s)" "json dir warns on stderr" || return 1
    out=$("$MZDSK_QD" -o csv "$img" dir 2>/dev/null)
    assert_eq "$?" "0" "csv dir of an image with findings returns 0" || return 1
    assert_not_contains "$out" "Warning" "csv stdout stays clean" || return 1
    out=$("$MZDSK_QD" -o csv "$img" dir 2>&1 >/dev/null)
    assert_contains "$out" "Warning: 1 finding kind(s)" "csv dir warns on stderr" || return 1
}

## Sloupce za jménem stojí na místě i u jmen v UTF-8 (dir i recover): Ä má 2 bajty a 1 sloupec, katakana
## 3 bajty a 2 sloupce, delší jméno rozšíří sloupec i se záhlavím
test_qd_name_columns() {
    local img="$TEST_TMPDIR/cols.qdf" out cmd wide="アアアアアアアアアアアアアアアア"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" --charset utf8-eu "$img" rename 1 "XÄ" >/dev/null 2>&1 || return 1
    for cmd in "dir" "recover --dry-run"; do
        out=$("$MZDSK_QD" --charset utf8-eu "$img" $cmd 2>/dev/null)
        assert_contains "$out" "  #   Name              Type  Size " "$cmd: header" || return 1
        assert_contains "$out" "  1   XÄ                01    300  " "$cmd: 2-byte character" || return 1
        assert_contains "$out" "  2   BETA              01    500  " "$cmd: ASCII name" || return 1
    done
    "$MZDSK_QD" --charset utf8-jp "$img" rename 1 "アイ" >/dev/null 2>&1 || return 1
    out=$("$MZDSK_QD" --charset utf8-jp "$img" dir 2>/dev/null)
    assert_contains "$out" "  1   アイ              01    300  " "full-width characters" || return 1
    assert_contains "$out" "  2   BETA              01    500  " "ASCII name next to them" || return 1
    "$MZDSK_QD" --charset utf8-jp "$img" rename 1 "$wide" >/dev/null 2>&1 || return 1
    for cmd in "dir" "recover --dry-run"; do
        out=$("$MZDSK_QD" --charset utf8-jp "$img" $cmd 2>/dev/null)
        assert_contains "$out" "  #   Name                              Type " "$cmd: wider header" || return 1
        assert_contains "$out" "  --- --------------------------------  ---- " "$cmd: wider rule" || return 1
        assert_contains "$out" "  1   $wide  01 " "$cmd: longest name" || return 1
        assert_contains "$out" "  2   BETA                              01 " "$cmd: short name" || return 1
    done
}

## Get nesmí přepsat ani smazat cizí soubor <cíl>.qdtmp (úspěch i chyba zápisu)
test_qd_get_keeps_foreign_qdtmp() {
    local img="$TEST_TMPDIR/gft.qdf"
    qd_with_two "$img" || return 1
    printf 'FOREIGN' > "$TEST_TMPDIR/gft.mzf.qdtmp"
    "$MZDSK_QD" "$img" get 1 --out "$TEST_TMPDIR/gft.mzf" >/dev/null 2>&1
    assert_eq "$?" "0" "get next to a foreign .qdtmp succeeds" || return 1
    assert_eq "$(fsize "$TEST_TMPDIR/gft.mzf")" "428" "target written" || return 1
    assert_eq "$(cat "$TEST_TMPDIR/gft.mzf.qdtmp")" "FOREIGN" "foreign .qdtmp unchanged after success" || return 1
    [ ! -e "$TEST_TMPDIR/gft.mzf.qdtmp-1" ]
    assert_eq "$?" "0" "own temporary file renamed away" || return 1
    # chyba: cíl je adresář; cizí .qdtmp zůstane, vlastní dočasný soubor zmizí
    mkdir "$TEST_TMPDIR/gftdir.mzf"
    printf 'FOREIGN' > "$TEST_TMPDIR/gftdir.mzf.qdtmp"
    "$MZDSK_QD" "$img" get 1 --out "$TEST_TMPDIR/gftdir.mzf" --overwrite >/dev/null 2>&1
    assert_eq "$?" "1" "get onto a directory fails" || return 1
    assert_eq "$(cat "$TEST_TMPDIR/gftdir.mzf.qdtmp")" "FOREIGN" "foreign .qdtmp unchanged after failure" || return 1
    [ -d "$TEST_TMPDIR/gftdir.mzf" ] && [ ! -e "$TEST_TMPDIR/gftdir.mzf.qdtmp-1" ]
    assert_eq "$?" "0" "target intact and no own temporary file left" || return 1
}

## Cesty a jména mimo ASCII (UTF-8): obraz, MZF, výstup get a convert, jméno v rename a get podle jména.
## Na Windows ověřuje převod argumentů do UTF-8; kde shell neumí vytvořit soubor se jménem v UTF-8, přeskočí.
test_qd_non_ascii_paths_and_names() {
    local d="$TEST_TMPDIR/Jiří"
    mkdir -p "$d" 2>/dev/null
    if ! : > "$d/žluť.probe" 2>/dev/null || [ ! -e "$d/žluť.probe" ]; then
        echo "SKIP: the shell cannot create UTF-8 file names here"
        return 0
    fi
    rm -f "$d/žluť.probe"
    local img="$d/žluť kůň.qdf"
    "$MZDSK_QD" "$img" create >/dev/null 2>&1
    assert_eq "$?" "0" "create with a non-ASCII path" || return 1
    [ -f "$img" ]
    assert_eq "$?" "0" "image exists under the UTF-8 name" || return 1
    "$MZDSK_QD" "$img" info >/dev/null 2>&1
    assert_eq "$?" "0" "info opens a non-ASCII path" || return 1
    make_mzf "$d/hra ř.mzf" GAME 40
    "$MZDSK_QD" "$img" put "$d/hra ř.mzf" >/dev/null 2>&1
    assert_eq "$?" "0" "put from a non-ASCII MZF path" || return 1
    assert_eq "$(qd_count "$img")" "1" "one file after put" || return 1
    "$MZDSK_QD" "$img" rename 1 "XÄ" >/dev/null 2>&1
    assert_eq "$?" "0" "rename to a non-ASCII Sharp MZ name" || return 1
    local out
    out=$("$MZDSK_QD" --charset utf8-eu "$img" dir 2>&1)
    assert_contains "$out" "XÄ" "dir shows the non-ASCII name" || return 1
    "$MZDSK_QD" --charset utf8-eu "$img" get "XÄ" --out "$d/výstup č.mzf" >/dev/null 2>&1
    assert_eq "$?" "0" "get by a non-ASCII name into a non-ASCII path" || return 1
    assert_eq "$(fsize "$d/výstup č.mzf")" "168" "extracted MZF under the UTF-8 name" || return 1
    "$MZDSK_QD" "$img" convert --to mzq --out "$d/kůň.mzq" >/dev/null 2>&1
    assert_eq "$?" "0" "convert into a non-ASCII path" || return 1
    "$MZDSK_QD" "$d/kůň.mzq" check >/dev/null 2>&1
    assert_eq "$?" "0" "converted image opens and is clean" || return 1
    [ -z "$(find "$d" -name '*rescue*' -o -name '*.qdtmp*')" ]
    assert_eq "$?" "0" "no rescue or temporary file left" || return 1
}

test_qd_rom_count_rewrite_clean() {
    local img="$TEST_TMPDIR/rom.qdf"
    qd_with_two "$img" || return 1
    assert_eq "$(od -An -tx1 -j $((16 + 4836)) -N1 "$img" | tr -d ' ')" "a5" "count block marker from create" || return 1
    rom_count_rewrite "$img"
    assert_eq "$(od -An -tx1 -j $((16 + 4817)) -N1 "$img" | tr -d ' ')" "a5" "ROM count block marker" || return 1
    local out
    out=$("$MZDSK_QD" "$img" check 2>&1)
    assert_eq "$?" "0" "image with the old count remnant is clean" || return 1
    make_mzf "$TEST_TMPDIR/GAMMA.mzf" GAMMA 40
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/GAMMA.mzf" >/dev/null 2>&1
    assert_eq "$?" "0" "put into the image succeeds" || return 1
    assert_eq "$(qd_count "$img")" "3" "three files after put" || return 1
    # špatné CRC zbytku = neznámá data
    printf '\xff' | dd of="$img" bs=1 seek=$((16 + 4839)) conv=notrunc 2>/dev/null
    "$MZDSK_QD" "$img" check >/dev/null 2>&1
    assert_eq "$?" "1" "remnant with a wrong CRC is a finding" || return 1
}

## Otisk souboru
sha() {
    sha1sum < "$1"
}

## Přepíše bajty souboru od offsetu: poke <soubor> <offset> <bajty pro printf>
poke() {
    printf "$3" | dd of="$1" bs=1 seek="$2" conv=notrunc 2>/dev/null
}

## Začátek stopy v souboru obrazu (QDF má 16 B hlavičku)
track_base() {
    case "$1" in *.qdf) echo 16 ;; *) echo 0 ;; esac
}

## Offset synchronizace bloku v souboru obrazu: block_at <obraz> <blok>
block_at() {
    local off
    off=$("$MZDSK_QD" -o csv "$1" blocks --all | tr -d '\r' | awk -F, -v b="$2" '$1 == b { print $3 }')
    echo $(( off + $(track_base "$1") ))
}

## Offset značky bloku (před ní je synchronizace 16h: v QDF 10 B, v MZQ 2 B): marker_at <obraz> <blok>
marker_at() {
    local sync=2
    case "$1" in *.qdf) sync=10 ;; esac
    echo $(( $(block_at "$1" "$2") + sync ))
}

## Jména souborů na obrazu v pořadí, oddělená mezerou
names() {
    "$MZDSK_QD" -o json "$1" dir 2>/dev/null | grep -o '"name": "[^"]*"' | sed 's/.*: "//; s/"$//' | tr '\n' ' ' | sed 's/ $//'
}

## Nový obraz se soubory ALPHA, BETA a GAMMA: qd_with_three <obraz> [qdf|mzq]
qd_with_three() {
    qd_with_two "$1" "${2:-qdf}" || return 1
    make_mzf "$TEST_TMPDIR/GAMMA.mzf" GAMMA 700
    "$MZDSK_QD" "$1" put "$TEST_TMPDIR/GAMMA.mzf" >/dev/null 2>&1
}

## Ověří, že soubor <číslo> obrazu má obsah MZF <jméno>.mzf: assert_content <obraz> <číslo> <jméno>
assert_content() {
    "$MZDSK_QD" "$1" get "$2" --out "$TEST_TMPDIR/content.mzf" --overwrite >/dev/null 2>&1 || return 1
    mzf_with_terminator "$TEST_TMPDIR/$3.mzf" "$TEST_TMPDIR/content.exp"
    cmp -s "$TEST_TMPDIR/content.mzf" "$TEST_TMPDIR/content.exp"
    assert_eq "$?" "0" "file $2 has the content of $3"
}

## Ověří, že příkaz skončí kódem 1 a obraz se nezmění: assert_refused <obraz> <popis> <argumenty...>
assert_refused() {
    local img="$1" msg="$2" before
    shift 2
    before=$(sha "$img")
    "$MZDSK_QD" "$img" "$@" >/dev/null 2>&1
    assert_eq "$?" "1" "refused: $msg" || return 1
    assert_eq "$(sha "$img")" "$before" "image unchanged: $msg"
}

## Ověří, že soubor neexistuje
assert_absent() {
    [ ! -e "$1" ]
    assert_eq "$?" "0" "$2"
}

## Ověří, že soubor je platný JSON (bez python3 nic)
assert_json_file() {
    command -v python3 >/dev/null 2>&1 || return 0
    python3 -c "import json,sys; json.load(open(sys.argv[1]))" "$1"
    assert_eq "$?" "0" "$2"
}

test_qd_reorder() {
    local fmt img before
    for fmt in qdf mzq; do
        img="$TEST_TMPDIR/reo.$fmt"
        qd_with_three "$img" $fmt || return 1
        "$MZDSK_QD" "$img" reorder 3 1 2 >/dev/null 2>&1
        assert_eq "$?" "0" "reorder $fmt" || return 1
        assert_eq "$(names "$img")" "GAMMA ALPHA BETA" "new order" || return 1
        assert_content "$img" 1 GAMMA || return 1
        assert_content "$img" 3 BETA || return 1
        "$MZDSK_QD" "$img" check >/dev/null 2>&1
        assert_eq "$?" "0" "clean after reorder" || return 1
        before=$(sha "$img")
        "$MZDSK_QD" "$img" reorder 1 2 3 >/dev/null 2>&1
        assert_eq "$?" "0" "the same order is not an error" || return 1
        assert_eq "$(sha "$img")" "$before" "the same order changes nothing" || return 1
    done
    assert_refused "$img" "not all files" reorder 1 2 || return 1
    assert_refused "$img" "a file listed twice" reorder 1 2 2 || return 1
    assert_refused "$img" "file 4 of 3" reorder 1 2 4 || return 1
    assert_refused "$img" "file 0" reorder 0 1 2 || return 1
    assert_refused "$img" "no arguments" reorder || return 1
    corrupt_image "$img"
    assert_refused "$img" "image with findings" reorder 3 2 1 || return 1
}

test_qd_replace() {
    local fmt img len
    for fmt in qdf mzq; do
        img="$TEST_TMPDIR/rep.$fmt"
        qd_with_three "$img" $fmt || return 1
        # stejná délka i jiná délka; jméno zůstává, obsah je z nového MZF
        for len in 500 900 10; do
            make_mzf "$TEST_TMPDIR/NEW.mzf" OTHER $len 0x04
            "$MZDSK_QD" "$img" replace 2 "$TEST_TMPDIR/NEW.mzf" -y >/dev/null 2>&1
            assert_eq "$?" "0" "replace with $len bytes ($fmt)" || return 1
            assert_eq "$(names "$img")" "ALPHA BETA GAMMA" "names and order stay" || return 1
            "$MZDSK_QD" "$img" get BETA --out "$TEST_TMPDIR/rep.mzf" --overwrite >/dev/null 2>&1 || return 1
            tail -c +129 "$TEST_TMPDIR/rep.mzf" > "$TEST_TMPDIR/rep.body"
            tail -c +129 "$TEST_TMPDIR/NEW.mzf" | cmp -s - "$TEST_TMPDIR/rep.body"
            assert_eq "$?" "0" "new body" || return 1
            assert_eq "$(od -An -tx1 -N1 "$TEST_TMPDIR/rep.mzf" | tr -d ' ')" "04" "new type" || return 1
            assert_content "$img" 1 ALPHA || return 1
            assert_content "$img" 3 GAMMA || return 1
        done
    done
    assert_refused "$img" "file 4 of 3" replace 4 "$TEST_TMPDIR/NEW.mzf" -y || return 1
    assert_refused "$img" "missing MZF" replace 1 "$TEST_TMPDIR/none.mzf" -y || return 1
    printf 'short' > "$TEST_TMPDIR/short.mzf"
    assert_refused "$img" "not an MZF" replace 1 "$TEST_TMPDIR/short.mzf" -y || return 1
    make_mzf "$TEST_TMPDIR/HUGE.mzf" HUGE 65535
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/HUGE.mzf" >/dev/null 2>&1 || return 1
    assert_refused "$img" "no space" replace 1 "$TEST_TMPDIR/HUGE.mzf" -y || return 1
}

test_qd_compact_in_place() {
    local fmt img out before
    for fmt in qdf mzq; do
        img="$TEST_TMPDIR/cmp.$fmt"
        qd_with_three "$img" $fmt || return 1
        before=$(sha "$img")
        out=$("$MZDSK_QD" "$img" compact --dry-run 2>&1)
        assert_eq "$?" "0" "compact --dry-run" || return 1
        assert_contains "$out" "Dry run" "dry run is announced" || return 1
        assert_contains "$out" "outside blocks" "dropped bytes are reported" || return 1
        assert_eq "$(sha "$img")" "$before" "dry run changes nothing" || return 1
        "$MZDSK_QD" "$img" compact --dry-run -o json > "$TEST_TMPDIR/cmp.json" 2>/dev/null
        assert_eq "$?" "0" "json dry run" || return 1
        assert_json_file "$TEST_TMPDIR/cmp.json" "json parses" || return 1
        assert_contains "$(cat "$TEST_TMPDIR/cmp.json")" '"dropped_outside"' "json has the report" || return 1
        out=$("$MZDSK_QD" "$img" compact --dry-run -o csv 2>/dev/null)
        assert_contains "$out" 'old_size,' "csv has the report" || return 1
        "$MZDSK_QD" "$img" compact -y >/dev/null 2>&1
        assert_eq "$?" "0" "compact in place" || return 1
        assert_eq "$(names "$img")" "ALPHA BETA GAMMA" "files stay" || return 1
        assert_content "$img" 3 GAMMA || return 1
        "$MZDSK_QD" "$img" check >/dev/null 2>&1
        assert_eq "$?" "0" "clean after compact" || return 1
    done
    assert_refused "$img" "json without --dry-run" compact -o json || return 1
    corrupt_image "$img"
    out=$("$MZDSK_QD" "$img" compact -y 2>&1)
    assert_eq "$?" "1" "compact in place of an image with findings" || return 1
    assert_contains "$out" "compact --out" "message offers a copy" || return 1
    assert_refused "$img" "image with findings" compact -y || return 1
}

test_qd_compact_copy() {
    local img="$TEST_TMPDIR/cc.qdf" copy="$TEST_TMPDIR/cc_out.qdf" out before
    qd_with_two "$img" || return 1
    corrupt_image "$img"
    before=$(sha "$img")
    "$MZDSK_QD" "$img" compact --out "$copy" >/dev/null 2>&1
    assert_eq "$?" "0" "compact into a copy" || return 1
    assert_eq "$(sha "$img")" "$before" "source unchanged" || return 1
    "$MZDSK_QD" "$copy" check >/dev/null 2>&1
    assert_eq "$?" "0" "the copy is clean" || return 1
    assert_content "$copy" 2 BETA || return 1
    assert_refused "$img" "existing output" compact --out "$copy" || return 1
    assert_refused "$img" "output is the source" compact --out "$img" --overwrite || return 1

    # soubor 2 za rozsahem počtu = chráněné bloky
    local prot="$TEST_TMPDIR/cc_prot.qdf"
    rm -f "$img" "$copy"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" "$img" set-count 2 --out "$prot" >/dev/null 2>&1 || return 1
    out=$("$MZDSK_QD" "$prot" compact --out "$copy" 2>&1)
    assert_eq "$?" "1" "protected blocks without --force-protected" || return 1
    assert_contains "$out" "force-protected" "message names the option" || return 1
    assert_absent "$copy" "no output" || return 1
    out=$("$MZDSK_QD" "$prot" compact --out "$copy" --force-protected 2>&1)
    assert_eq "$?" "0" "compact --force-protected" || return 1
    assert_contains "$out" "Protected blocks kept" "kept blocks are reported" || return 1
    out=$("$MZDSK_QD" -o json "$copy" info 2>/dev/null)
    assert_contains "$out" '"protected_blocks": 2' "two protected blocks" || return 1
}

test_qd_compact_bad_crc() {
    local img="$TEST_TMPDIR/cb.qdf" out m
    qd_with_two "$img" || return 1
    m=$(marker_at "$img" 4)
    poke "$img" $((m + 4 + 500)) '\x00\x00'
    out=$("$MZDSK_QD" "$img" compact --out "$TEST_TMPDIR/cb_out.qdf" --force-protected 2>&1)
    assert_eq "$?" "1" "compact with a bad CRC" || return 1
    assert_contains "$out" "bad CRC" "reason is named" || return 1
    assert_contains "$out" "block 4" "block is named" || return 1
    assert_contains "$out" "recover" "recover is suggested" || return 1
    assert_absent "$TEST_TMPDIR/cb_out.qdf" "no output" || return 1
    out=$("$MZDSK_QD" "$img" compact -y 2>&1)
    assert_eq "$?" "1" "compact in place with a bad CRC" || return 1
    assert_contains "$out" "recover" "recover is suggested in place too" || return 1
}

test_qd_recover_damaged_count() {
    local fmt img new out m before
    for fmt in qdf mzq; do
        img="$TEST_TMPDIR/rd.$fmt"
        new="$TEST_TMPDIR/rd_new.$fmt"
        qd_with_three "$img" $fmt || return 1
        # počet 2 místo 6, konec bloku počtu v QDF přestane sedět
        m=$(marker_at "$img" 0)
        poke "$img" $((m + 1)) '\x02'
        before=$(sha "$img")
        out=$("$MZDSK_QD" "$img" recover --dry-run 2>&1)
        assert_eq "$?" "0" "recover --dry-run $fmt" || return 1
        assert_contains "$out" "GAMMA" "dry run lists the candidates" || return 1
        "$MZDSK_QD" "$img" recover --out "$new" >/dev/null 2>&1
        assert_eq "$?" "0" "recover $fmt" || return 1
        assert_eq "$(names "$new")" "ALPHA BETA GAMMA" "all files recovered" || return 1
        assert_content "$new" 1 ALPHA || return 1
        assert_content "$new" 3 GAMMA || return 1
        "$MZDSK_QD" "$new" check >/dev/null 2>&1
        assert_eq "$?" "0" "result is clean" || return 1
        "$MZDSK_QD" "$img" recover --out "$new" --overwrite --pick 3,1 >/dev/null 2>&1
        assert_eq "$?" "0" "recover --pick" || return 1
        assert_eq "$(names "$new")" "GAMMA ALPHA" "picked files in the given order" || return 1
        assert_eq "$(sha "$img")" "$before" "source unchanged" || return 1
    done
}

test_qd_recover_missing_count() {
    local fmt img new out a b
    new="$TEST_TMPDIR/rm_new.qdf"
    for fmt in qdf mzq; do
        img="$TEST_TMPDIR/rm.$fmt"
        qd_with_three "$img" $fmt || return 1
        # blok počtu celý vynulovaný
        a=$(block_at "$img" 0)
        b=$(block_at "$img" 1)
        dd if=/dev/zero of="$img" bs=1 seek="$a" count=$((b - a)) conv=notrunc 2>/dev/null
        "$MZDSK_QD" "$img" recover --out "$new" --format qdf --overwrite >/dev/null 2>&1
        assert_eq "$?" "0" "recover $fmt without a count block" || return 1
        assert_eq "$(names "$new")" "ALPHA BETA GAMMA" "all files recovered, the first one too" || return 1
        assert_eq "$(fsize "$new")" "81936" "result is QDF" || return 1
        out=$("$MZDSK_QD" "$img" set-count 6 --out "$TEST_TMPDIR/rm_sc.$fmt" 2>&1)
        assert_eq "$?" "1" "set-count without a count block" || return 1
        assert_contains "$out" "recover" "set-count points to recover" || return 1
        assert_absent "$TEST_TMPDIR/rm_sc.$fmt" "no output of set-count" || return 1
    done
    out=$("$MZDSK_QD" "$TEST_TMPDIR/rm.qdf" fix-crc 0 --out "$TEST_TMPDIR/rm_fc.qdf" 2>&1)
    assert_eq "$?" "1" "fix-crc 0 without a count block" || return 1
    assert_contains "$out" "recover" "fix-crc points to recover" || return 1
    "$MZDSK_QD" "$TEST_TMPDIR/rm.mzq" dir >/dev/null 2>&1
    assert_eq "$?" "1" "MZQ without a count block is still refused by dir" || return 1
}

test_qd_recover_listing() {
    local img="$TEST_TMPDIR/rl.qdf" out m off len
    qd_with_three "$img" || return 1
    # poškozené tělo druhého souboru
    m=$(marker_at "$img" 4)
    poke "$img" $((m + 4 + 5)) '\x00\x01\x02\x03'
    out=$("$MZDSK_QD" "$img" recover --dry-run 2>&1)
    assert_eq "$?" "0" "dry run" || return 1
    assert_contains "$out" "Skipped blocks" "skipped blocks are listed" || return 1
    assert_contains "$out" "bad tail" "reason of a skipped block" || return 1
    assert_contains "$out" "header without" "header without a body" || return 1
    "$MZDSK_QD" "$img" recover --dry-run -o json > "$TEST_TMPDIR/rl.json" 2>/dev/null
    assert_eq "$?" "0" "json dry run" || return 1
    assert_json_file "$TEST_TMPDIR/rl.json" "json parses" || return 1
    out=$(cat "$TEST_TMPDIR/rl.json")
    assert_contains "$out" '"header_offset"' "json has candidates" || return 1
    assert_contains "$out" '"reason": "bad_tail"' "json has skipped blocks" || return 1
    out=$("$MZDSK_QD" "$img" recover --dry-run -o csv 2>/dev/null | tr -d '\r')
    assert_eq "$(echo "$out" | awk -F, '{ print NF }' | sort -u | wc -l | tr -d ' ')" "1" "csv rows have the same number of columns" || return 1
    assert_eq "$(echo "$out" | grep -c '^file,')" "2" "csv lists two files" || return 1
    assert_eq "$(echo "$out" | grep -c '^skipped,')" "2" "csv lists two skipped blocks" || return 1
    # přeskočený blok jde vytáhnout exportem rozsahu: offset a délka jsou v souboru obrazu
    off=$(echo "$out" | grep '^skipped,4,' | awk -F, '{ print $3 }')
    len=$(echo "$out" | grep '^skipped,4,' | awk -F, '{ print $4 }')
    assert_eq "$off" "$(block_at "$img" 4)" "offset of the skipped block" || return 1
    assert_eq "$len" "516" "size of the skipped block" || return 1
    "$MZDSK_QD" "$img" export-range --offset "$off" --length "$len" --out "$TEST_TMPDIR/rl.bin" >/dev/null 2>&1
    assert_eq "$?" "0" "export of the skipped block" || return 1
}

## Recover řekne, které soubory zachránit nejdou: nové údaje za dosavadními sloupci a souhrn
test_qd_recover_lost_names() {
    local img="$TEST_TMPDIR/rln.qdf" out m
    qd_with_three "$img" || return 1
    m=$(marker_at "$img" 4)
    poke "$img" $((m + 4 + 5)) '\x00\x01\x02\x03'
    out=$("$MZDSK_QD" "$img" recover --dry-run 2>&1)
    assert_contains "$out" "Files that can be saved: 2, files that cannot: 1" "summary counts the file once" || return 1
    assert_eq "$(echo "$out" | grep -cE '^  [34] .* BETA$')" "2" "header and body name the lost file" || return 1
    assert_not_contains "$out" "may contain" "nothing without an owner" || return 1
    out=$("$MZDSK_QD" "$img" recover --dry-run -o json 2>/dev/null)
    assert_contains "$out" '"reason": "bad_tail", "file": "BETA", "file_state": "known"' "json" || return 1
    out=$("$MZDSK_QD" "$img" recover --dry-run -o csv 2>/dev/null | tr -d '\r')
    assert_eq "$(echo "$out" | head -1)" "kind,number,offset,size,body_offset,name,type,start,exec,in_count,resynced,same_name_as,tail,reason,file,file_state,header_offset,same_header_as,may_hold_file" "new csv columns are last" || return 1
    assert_eq "$(echo "$out" | grep '^skipped,4,' | cut -d, -f6,15,16)" ",BETA,known" "csv" || return 1
    # vadné CRC hlavičky: jméno se neuvede, tělo za ní nemá jistého vlastníka
    m=$(marker_at "$img" 1)
    poke "$img" $((m + 10)) '\x00'
    out=$("$MZDSK_QD" "$img" recover --dry-run 2>&1)
    assert_contains "$out" "Files that can be saved: 1, files that cannot: at least 1. Skipped blocks may contain other files." "unreadable header is an unknown loss" || return 1
    assert_eq "$(echo "$out" | grep -cE '^  [12] .* -$')" "2" "no name is guessed" || return 1
}

## Nový obraz se soubory ALPHA, BETA, GAMMA a DELTA: qd_with_four <obraz> [qdf|mzq]
qd_with_four() {
    qd_with_three "$1" "${2:-qdf}" || return 1
    make_mzf "$TEST_TMPDIR/DELTA.mzf" DELTA 200
    "$MZDSK_QD" "$1" put "$TEST_TMPDIR/DELTA.mzf" >/dev/null 2>&1
}

## Souhrn příkazu recover: summary_of <obraz>
summary_of() {
    "$MZDSK_QD" "$1" recover --dry-run 2>&1 | tr -d '\r' | grep "^Files that can be saved"
}

## Posudek etapy B, N01 a review úkolu 9, Minor 1: souhrn Recover nepopírá ztrátu ani ji nepočítá navíc
test_qd_recover_summary_not_denying() {
    local src="$TEST_TMPDIR/rs0.qdf" img="$TEST_TMPDIR/rs.qdf" out h off
    local may="Skipped blocks may contain other files."
    # delší blok spolkl další, podle počtu tedy bloky i chybějí
    local both="Other files may be missing or in skipped blocks; see Check."
    qd_with_four "$src" || return 1

    # N01 a): vadná délka hlavičky BETA, jméno z ní číst nejde
    cp "$src" "$img"
    poke "$img" $(( $(marker_at "$src" 3) + 2 )) '\xff\x0f'
    assert_eq "$(summary_of "$img")" "Files that can be saved: 3. $both" "damaged length of a header" || return 1

    # N01 b): porušená synchronizace BETA a vadné tělo GAMMA, jehož hlavička je uvnitř jiného bloku
    cp "$src" "$img"
    poke "$img" $(( $(block_at "$src" 3) + 4 )) '\x11'
    poke "$img" $(( $(marker_at "$src" 6) + 9 )) '\x00\x01\x02\x03'
    off=$(block_at "$src" 5)
    out=$("$MZDSK_QD" "$img" recover --dry-run 2>&1)
    assert_eq "$(summary_of "$img")" "Files that can be saved: 3, files that cannot: at least 1. $both" "readable header inside a skipped block" || return 1
    assert_eq "$(echo "$out" | tr -d '\r' | grep -cE "^  - +$off .*header inside other data +GAMMA$")" "1" "it has its name and file offset" || return 1
    out=$("$MZDSK_QD" "$img" recover --dry-run -o json 2>/dev/null)
    assert_contains "$out" "\"block\": -1, \"offset\": $off, " "json row" || return 1
    assert_contains "$out" '"reason": "hidden_header", "file": "GAMMA", "file_state": "known", "same_header_as": 0, "may_hold_file": false' "json state" || return 1
    out=$("$MZDSK_QD" "$img" recover --dry-run -o csv 2>/dev/null | tr -d '\r')
    assert_eq "$(echo "$out" | head -1 | cut -d, -f17-)" "header_offset,same_header_as,may_hold_file" "new csv columns are last" || return 1
    assert_eq "$(echo "$out" | awk -F, '{ print NF }' | sort -u)" "19" "csv rows have the same number of columns" || return 1
    assert_eq "$(echo "$out" | grep "^skipped,,$off," | cut -d, -f14-)" "hidden_header,GAMMA,known,,0,0" "csv row" || return 1

    # N01 c) a Minor 1: vadná délka těla BETA překryje GAMMA s vadným tělem, ztracené jsou oba
    cp "$src" "$img"
    poke "$img" $(( $(marker_at "$src" 4) + 3 )) '\x03'
    poke "$img" $(( $(marker_at "$src" 6) + 9 )) '\x00\x01\x02\x03'
    assert_eq "$(summary_of "$img")" "Files that can be saved: 2, files that cannot: at least 2. $both" "overlapped file is counted" || return 1

    # Minor 1: místo těla ALPHA druhý exemplář hlavičky BETA
    cp "$src" "$img"
    h=$(block_at "$src" 3)
    dd if=/dev/zero of="$img" bs=1 seek="$(block_at "$src" 2)" count=322 conv=notrunc 2>/dev/null
    dd if="$src" of="$img" bs=1 skip="$h" seek="$(block_at "$src" 2)" count=86 conv=notrunc 2>/dev/null
    out=$("$MZDSK_QD" "$img" recover --dry-run 2>&1)
    assert_eq "$(summary_of "$img")" "Files that can be saved: 3, files that cannot: at least 1. $may" "repeated header is not a lost file" || return 1
    assert_contains "$out" "BETA (same header as file 1)" "the file with the same header is named" || return 1
    out=$("$MZDSK_QD" "$img" recover --dry-run -o json 2>/dev/null)
    assert_contains "$out" '"file": "BETA", "file_state": "repeated", "same_header_as": 1, "may_hold_file": true' "json of a repeated header" || return 1

    # zachrání se vše: nula zůstává, i když má blok počtu jinou hodnotu nebo vadné CRC
    assert_eq "$(summary_of "$src")" "Files that can be saved: 4, files that cannot: 0." "undamaged image" || return 1
    for off in 1 2; do
        cp "$src" "$img"
        poke "$img" $(( $(marker_at "$src" 0) + off )) '\x55'
        assert_eq "$(summary_of "$img")" "Files that can be saved: 4, files that cannot: 0." "damaged count block, byte $off" || return 1
    done
}

## Hlavička uvnitř dat zachráněného souboru se za ztracený soubor nepočítá
test_qd_recover_header_in_saved_data() {
    local src="$TEST_TMPDIR/rhd0.qdf" img="$TEST_TMPDIR/rhd.qdf" mzf="$TEST_TMPDIR/DUMP.mzf"
    qd_with_two "$src" || return 1
    make_mzf "$mzf" DUMP 86
    dd if="$src" of="$mzf" bs=1 skip="$(block_at "$src" 1)" seek=128 count=86 conv=notrunc 2>/dev/null
    "$MZDSK_QD" "$img" create >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" put "$mzf" >/dev/null 2>&1 || return 1
    assert_eq "$(summary_of "$img")" "Files that can be saved: 1, files that cannot: 0." "data of a saved file are not searched" || return 1
}

## Závěrečný posudek etapy B, I1: soubor, po kterém nezůstal blok ani hlavička, souhrn nepopře
test_qd_recover_summary_missing_files() {
    local src img="$TEST_TMPDIR/rm.qdf" out h e fmt lost="Other files may be missing; see Check."
    for fmt in qdf mzq; do
        src="$TEST_TMPDIR/rm0.$fmt"; img="$TEST_TMPDIR/rm.$fmt"
        qd_with_four "$src" "$fmt" || return 1
        h=$(block_at "$src" 3)
        e=$(block_at "$src" 5)

        # BETA celá vynulovaná: chybějí dva bloky, neznámé bajty žádné
        cp "$src" "$img"
        dd if=/dev/zero of="$img" bs=1 seek="$h" count=$((e - h)) conv=notrunc 2>/dev/null
        assert_eq "$(summary_of "$img")" "Files that can be saved: 3. $lost" "$fmt: zeroed file" || return 1
        out=$("$MZDSK_QD" "$img" recover --dry-run -o json 2>/dev/null | tr -d '\r\n ')
        assert_contains "$out" '],"missing_blocks":2,"unknown_bytes":0}$' "$fmt: json, new keys are last" || return 1
        out=$("$MZDSK_QD" "$img" recover --dry-run -o csv 2>/dev/null | tr -d '\r')
        assert_eq "$(echo "$out" | tail -1 | cut -d, -f1-3)" "missing_blocks,2," "$fmt: csv row is last" || return 1
        assert_eq "$(echo "$out" | awk -F, '{ print NF }' | sort -u)" "19" "$fmt: csv columns" || return 1

        # soubor useknutý před GAMMA a v těle BETA
        head -c "$e" "$src" > "$img"
        assert_eq "$(summary_of "$img")" "Files that can be saved: 2. $lost" "$fmt: cut before a file" || return 1
        head -c $(( $(block_at "$src" 4) + 100 )) "$src" > "$img"
        assert_eq "$(summary_of "$img")" "Files that can be saved: 1, files that cannot: at least 1. $lost" "$fmt: cut in a body" || return 1

        # zbyl jen blok počtu: nezachrání se nic a souhrn to přizná
        head -c "$(block_at "$src" 1)" "$src" > "$img"
        assert_eq "$(summary_of "$img")" "Files that can be saved: 0. $lost" "$fmt: only the count is left" || return 1

        # přepsané synchronizace a značky BETA: zbyly neznámé bajty; s vadnou délkou hlavičky GAMMA platí oba důvody
        cp "$src" "$img"
        for h in 3 4; do
            e=$(block_at "$src" $h)
            dd if=/dev/zero of="$img" bs=1 seek="$e" count=$(( $(marker_at "$src" $h) + 1 - e )) conv=notrunc 2>/dev/null
        done
        assert_eq "$(summary_of "$img")" "Files that can be saved: 3. $lost" "$fmt: damaged sync" || return 1
        out=$("$MZDSK_QD" "$img" recover --dry-run -o csv 2>/dev/null | tr -d '\r')
        assert_eq "$(echo "$out" | tail -1 | cut -d, -f1)" "unknown_bytes" "$fmt: csv row of unknown bytes" || return 1
        poke "$img" $(( $(marker_at "$src" 5) + 2 )) '\xff\x0f'
        assert_eq "$(summary_of "$img")" "Files that can be saved: 2. Other files may be missing or in skipped blocks; see Check." "$fmt: both reasons" || return 1

        # nic nechybí: nepoškozený obraz, prázdný disk a chybějící blok počtu
        assert_eq "$(summary_of "$src")" "Files that can be saved: 4, files that cannot: 0." "$fmt: undamaged" || return 1
        cp "$src" "$img"
        h=$(block_at "$src" 0)
        dd if=/dev/zero of="$img" bs=1 seek="$h" count=$(( $(block_at "$src" 1) - h )) conv=notrunc 2>/dev/null
        assert_eq "$(summary_of "$img")" "Files that can be saved: 4, files that cannot: 0." "$fmt: no count block" || return 1
        "$MZDSK_QD" "$img" create --overwrite --format "$fmt" >/dev/null 2>&1 || return 1
        assert_eq "$(summary_of "$img")" "Files that can be saved: 0, files that cannot: 0." "$fmt: formatted disk" || return 1
        out=$("$MZDSK_QD" "$img" recover --dry-run -o csv 2>/dev/null | wc -l)
        assert_eq "$((out))" "1" "$fmt: nothing to report in csv" || return 1
    done
}

## Review úkolu 9, Minor 1: hlavička v datech ztraceného souboru není další ztracený soubor
test_qd_recover_header_in_lost_data() {
    local src="$TEST_TMPDIR/rhl0.qdf" img="$TEST_TMPDIR/rhl.qdf" mzf="$TEST_TMPDIR/DUMP2.mzf" out
    qd_with_two "$src" || return 1
    make_mzf "$mzf" DUMP 120
    dd if="$src" of="$mzf" bs=1 skip="$(block_at "$src" 1)" seek=138 count=86 conv=notrunc 2>/dev/null
    "$MZDSK_QD" "$img" create >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" put "$mzf" >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/BETA.mzf" >/dev/null 2>&1 || return 1
    poke "$img" $(( $(marker_at "$img" 2) + 5 )) '\x99'
    out=$("$MZDSK_QD" "$img" recover --dry-run 2>&1 | tr -d '\r')
    assert_contains "$out" "Files that can be saved: 1, files that cannot: at least 1. Skipped blocks may contain other files." "one lost file" || return 1
    assert_contains "$out" "header inside other data  *ALPHA$" "the header is listed" || return 1
    out=$("$MZDSK_QD" "$img" recover --dry-run -o json 2>/dev/null)
    assert_contains "$out" '"file": "ALPHA", "file_state": "known", "same_header_as": 0, "may_hold_file": true' "json" || return 1
}

## Dva exempláře hlavičky bez těla: ztracený soubor je jeden, ne dva
test_qd_recover_repeated_lost_header() {
    local src="$TEST_TMPDIR/rrh0.qdf" img="$TEST_TMPDIR/rrh.qdf" out
    qd_with_two "$src" || return 1
    cp "$src" "$img"
    # druhý exemplář hlavičky 1. souboru přepíše začátek jeho těla
    dd if="$src" of="$img" bs=1 skip="$(block_at "$src" 1)" seek="$(block_at "$src" 2)" count=86 conv=notrunc 2>/dev/null
    out=$("$MZDSK_QD" "$img" recover --dry-run 2>&1 | tr -d '\r')
    assert_contains "$out" "files that cannot: at least 1\. " "one lost file" || return 1
    assert_contains "$out" "(same header as another skipped block)" "the second copy is marked" || return 1
    out=$("$MZDSK_QD" "$img" recover --dry-run -o json 2>/dev/null)
    assert_contains "$out" '"file_state": "repeated", "same_header_as": 0, "may_hold_file": true' "json" || return 1
}

## Soubory stejného jména: Recover zachová oba a zpráva je uvede
test_qd_recover_duplicate_names() {
    local img="$TEST_TMPDIR/rdn.qdf" out m
    make_mzf "$TEST_TMPDIR/DUP.mzf" DUP 60
    make_mzf "$TEST_TMPDIR/DUQ.mzf" DUQ 70
    "$MZDSK_QD" "$img" create >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/DUP.mzf" >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/DUQ.mzf" >/dev/null 2>&1 || return 1
    # DUQ -> DUP přímo v hlavičce (3. znak jména) a oprava CRC hlavičky
    m=$(marker_at "$img" 3)
    "$MZDSK_QD" "$img" patch --offset $((m + 4 + 3)) --hex 50 --out "$TEST_TMPDIR/rdn1.qdf" >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$TEST_TMPDIR/rdn1.qdf" fix-crc 3 --out "$TEST_TMPDIR/rdn2.qdf" >/dev/null 2>&1 || return 1
    out=$("$MZDSK_QD" "$TEST_TMPDIR/rdn2.qdf" recover --out "$TEST_TMPDIR/rdn3.qdf" 2>&1)
    assert_eq "$?" "0" "recover" || return 1
    assert_contains "$out" "same name as 1" "duplicate name is reported" || return 1
    assert_eq "$(names "$TEST_TMPDIR/rdn3.qdf")" "DUP DUP" "both files kept" || return 1
    # změna pořadí souborů stejného jména podle čísel
    "$MZDSK_QD" "$TEST_TMPDIR/rdn3.qdf" reorder 2 1 >/dev/null 2>&1
    assert_eq "$?" "0" "reorder of files with the same name" || return 1
}

test_qd_recover_refusals() {
    local img="$TEST_TMPDIR/rr.mzq" x="$TEST_TMPDIR/rr_x.mzq" out pick
    qd_with_two "$img" mzq || return 1
    assert_refused "$img" "no --out" recover || return 1
    assert_refused "$img" "output is the source" recover --out "$img" --overwrite || return 1
    assert_refused "$img" "json without --dry-run" recover --out "$x" -o json || return 1
    for pick in 0 3 1,1 1, ,1 x -1 ""; do
        assert_refused "$img" "--pick '$pick'" recover --out "$x" --pick "$pick" || return 1
    done
    assert_refused "$img" "unknown format" recover --out "$x" --format dsk || return 1
    assert_absent "$x" "no output after refusals" || return 1
    # žádný soubor k obnově
    x="$TEST_TMPDIR/rr_x.qdf"
    "$MZDSK_QD" "$TEST_TMPDIR/rr_blank.qdf" create --blank >/dev/null 2>&1 || return 1
    out=$("$MZDSK_QD" "$TEST_TMPDIR/rr_blank.qdf" recover --out "$x" 2>&1)
    assert_eq "$?" "1" "nothing to recover" || return 1
    assert_contains "$out" "No files" "message" || return 1
    assert_absent "$x" "no empty output" || return 1
    # soubory z plného MZQ se do QDF s jeho mezerami nevejdou
    local full="$TEST_TMPDIR/rr_full.mzq"
    "$MZDSK_QD" "$full" create --format mzq >/dev/null 2>&1 || return 1
    make_mzf "$TEST_TMPDIR/BIG1.mzf" BIG1 65000
    make_mzf "$TEST_TMPDIR/BIG2.mzf" BIG2 10000
    "$MZDSK_QD" "$full" put "$TEST_TMPDIR/BIG1.mzf" >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$full" put "$TEST_TMPDIR/BIG2.mzf" >/dev/null 2>&1 || return 1
    out=$("$MZDSK_QD" "$full" recover --out "$x" --format qdf 2>&1)
    assert_eq "$?" "1" "files do not fit" || return 1
    assert_contains "$out" "The selected files do not fit on one Quick Disk" "own message" || return 1
    assert_absent "$x" "no output when files do not fit" || return 1
    "$MZDSK_QD" "$full" recover --dry-run --format qdf >/dev/null 2>&1
    assert_eq "$?" "0" "dry run still lists the files" || return 1
    "$MZDSK_QD" "$full" recover --out "$x" --format qdf --pick 2 >/dev/null 2>&1
    assert_eq "$?" "0" "one picked file fits" || return 1
}

test_qd_put_mzt() {
    local img="$TEST_TMPDIR/pt.qdf" mzt="$TEST_TMPDIR/pt.mzt" out
    "$MZDSK_QD" "$img" create >/dev/null 2>&1 || return 1
    make_mzf "$TEST_TMPDIR/ALPHA.mzf" ALPHA 300
    make_mzf "$TEST_TMPDIR/BETA.mzf" BETA 500
    make_mzf "$TEST_TMPDIR/SPEED.mzf" CMTSPEED 0 0x00
    cat "$TEST_TMPDIR/ALPHA.mzf" "$TEST_TMPDIR/SPEED.mzf" "$TEST_TMPDIR/BETA.mzf" > "$mzt"
    # komentář MZF za 38. bajtem (komentář začíná na 18h) se do QD nevejde
    poke "$mzt" $((0x18 + 38)) 'X'
    out=$("$MZDSK_QD" "$img" put-mzt "$mzt" 2>&1)
    assert_eq "$?" "0" "put-mzt" || return 1
    assert_eq "$(names "$img")" "ALPHA BETA" "both files added" || return 1
    assert_content "$img" 2 BETA || return 1
    assert_contains "$out" "CMTSPEED" "skipped speed header is reported" || return 1
    assert_contains "$out" "comment" "lost comment is reported" || return 1
    "$MZDSK_QD" "$img" check >/dev/null 2>&1
    assert_eq "$?" "0" "clean after put-mzt" || return 1
    # kolize: vše, nebo nic; zpráva uvádí číslo souboru v MZT od 1 a jeho jméno
    make_mzf "$TEST_TMPDIR/GAMMA.mzf" GAMMA 40
    cat "$TEST_TMPDIR/GAMMA.mzf" "$TEST_TMPDIR/BETA.mzf" > "$mzt"
    assert_refused "$img" "name collision" put-mzt "$mzt" || return 1
    out=$("$MZDSK_QD" "$img" put-mzt "$mzt" 2>&1)
    assert_contains "$out" "file 2 of the MZT ('BETA')" "colliding file is named" || return 1
    "$MZDSK_QD" "$img" put-mzt "$mzt" --auto-rename >/dev/null 2>&1
    assert_eq "$?" "0" "put-mzt --auto-rename" || return 1
    assert_eq "$(names "$img")" "ALPHA BETA GAMMA BETA~1" "colliding file renamed" || return 1
    # výplň za posledním záznamem, i dlouhá 128 B, useknutý a prázdný soubor
    cp "$TEST_TMPDIR/GAMMA.mzf" "$mzt"
    head -c 88 /dev/zero >> "$mzt"
    assert_refused "$img" "padding" put-mzt "$mzt" || return 1
    head -c 40 /dev/zero >> "$mzt"
    assert_refused "$img" "padding of 128 bytes" put-mzt "$mzt" || return 1
    head -c 150 "$TEST_TMPDIR/GAMMA.mzf" > "$mzt"
    assert_refused "$img" "truncated" put-mzt "$mzt" || return 1
    : > "$mzt"
    assert_refused "$img" "empty file" put-mzt "$mzt" || return 1
    assert_refused "$img" "only a speed header" put-mzt "$TEST_TMPDIR/SPEED.mzf" || return 1
    assert_refused "$img" "missing file" put-mzt "$TEST_TMPDIR/none.mzt" || return 1
    # druhý soubor se nevejde: nepřidá se ani první
    make_mzf "$TEST_TMPDIR/BIG1.mzf" BIG1 100
    make_mzf "$TEST_TMPDIR/BIG2.mzf" BIG2 65535
    make_mzf "$TEST_TMPDIR/BIG3.mzf" BIG3 65535
    cat "$TEST_TMPDIR/BIG1.mzf" "$TEST_TMPDIR/BIG2.mzf" "$TEST_TMPDIR/BIG3.mzf" > "$mzt"
    assert_refused "$img" "no space" put-mzt "$mzt" || return 1
}

## Obyčejný soubor jménem CMTSPEED bez dat (typ 01h) není hlavička rychlosti: projde get-mzt i put-mzt
test_qd_mzt_file_named_cmtspeed() {
    local img="$TEST_TMPDIR/cs.qdf" dst="$TEST_TMPDIR/cs2.qdf" mzt="$TEST_TMPDIR/cs.mzt" out
    "$MZDSK_QD" "$img" create >/dev/null 2>&1 || return 1
    make_mzf "$TEST_TMPDIR/ALPHA.mzf" ALPHA 300
    make_mzf "$TEST_TMPDIR/CS.mzf" CMTSPEED 0
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/ALPHA.mzf" >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" put "$TEST_TMPDIR/CS.mzf" >/dev/null 2>&1
    assert_eq "$?" "0" "put of an empty file" || return 1
    "$MZDSK_QD" "$img" get-mzt --out "$mzt" >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$dst" create >/dev/null 2>&1 || return 1
    out=$("$MZDSK_QD" "$dst" put-mzt "$mzt" 2>&1)
    assert_eq "$?" "0" "put-mzt" || return 1
    assert_eq "$(names "$dst")" "ALPHA CMTSPEED" "the empty file is kept" || return 1
    assert_not_contains "$out" "tape speed" "no speed header reported" || return 1
}

test_qd_get_mzt() {
    local img="$TEST_TMPDIR/gt.qdf" mzt="$TEST_TMPDIR/gt.mzt" x="$TEST_TMPDIR/gt_x.mzt" out i m
    qd_with_three "$img" || return 1
    "$MZDSK_QD" "$img" get-mzt --out "$mzt" >/dev/null 2>&1
    assert_eq "$?" "0" "get-mzt of all files" || return 1
    for i in ALPHA BETA GAMMA; do
        mzf_with_terminator "$TEST_TMPDIR/$i.mzf" "$TEST_TMPDIR/$i.exp"
    done
    cat "$TEST_TMPDIR/ALPHA.exp" "$TEST_TMPDIR/BETA.exp" "$TEST_TMPDIR/GAMMA.exp" | cmp -s - "$mzt"
    assert_eq "$?" "0" "MZT is the files one after another" || return 1
    "$MZDSK_QD" "$img" get-mzt --out "$mzt" --overwrite 3 ALPHA >/dev/null 2>&1
    assert_eq "$?" "0" "get-mzt of selected files" || return 1
    cat "$TEST_TMPDIR/ALPHA.exp" "$TEST_TMPDIR/GAMMA.exp" | cmp -s - "$mzt"
    assert_eq "$?" "0" "selected files in disk order" || return 1
    assert_refused "$img" "existing output" get-mzt --out "$mzt" || return 1
    assert_refused "$img" "no --out" get-mzt 1 || return 1
    assert_refused "$img" "the same file twice" get-mzt --out "$x" 1 1 || return 1
    assert_refused "$img" "file 4 of 3" get-mzt --out "$x" 4 || return 1
    assert_refused "$img" "output is the image" get-mzt --out "$img" --overwrite || return 1
    assert_absent "$x" "no output after refusals" || return 1
    # nenulové bajty 12h a 13h hlavičky QD se do MZF nevejdou
    m=$(marker_at "$img" 1)
    "$MZDSK_QD" "$img" patch --offset $((m + 4 + 0x12)) --hex "12 34" --out "$TEST_TMPDIR/gt_p.qdf" >/dev/null 2>&1 || return 1
    # poškozený soubor (CRC hlavičky nesedí) se odmítne, zdravé vybrané projdou
    out=$("$MZDSK_QD" "$TEST_TMPDIR/gt_p.qdf" get-mzt --out "$x" 2>&1)
    assert_eq "$?" "1" "damaged file refused" || return 1
    assert_contains "$out" "File 1" "damaged file is named" || return 1
    "$MZDSK_QD" "$TEST_TMPDIR/gt_p.qdf" get-mzt --out "$x" 2 3 >/dev/null 2>&1
    assert_eq "$?" "0" "healthy files of a damaged image" || return 1
    "$MZDSK_QD" "$TEST_TMPDIR/gt_p.qdf" fix-crc 1 --out "$TEST_TMPDIR/gt_f.qdf" >/dev/null 2>&1 || return 1
    out=$("$MZDSK_QD" "$TEST_TMPDIR/gt_f.qdf" get-mzt --out "$TEST_TMPDIR/gt_y.mzt" 2>&1)
    assert_eq "$?" "0" "get-mzt with bytes 12h and 13h" || return 1
    assert_contains "$out" "12h" "lost bytes 12h and 13h are reported" || return 1
    "$MZDSK_QD" "$TEST_TMPDIR/gt_e.qdf" create >/dev/null 2>&1 || return 1
    assert_refused "$TEST_TMPDIR/gt_e.qdf" "no files" get-mzt --out "$TEST_TMPDIR/gt_z.mzt" || return 1
    assert_absent "$TEST_TMPDIR/gt_z.mzt" "no empty MZT" || return 1
}

test_qd_put_raw() {
    local img="$TEST_TMPDIR/pr.qdf" raw="$TEST_TMPDIR/pr.bin" out bad
    "$MZDSK_QD" "$img" create >/dev/null 2>&1 || return 1
    head -c 777 /dev/urandom > "$raw"
    "$MZDSK_QD" "$img" put-raw "$raw" --name RAW1 >/dev/null 2>&1
    assert_eq "$?" "0" "put-raw with defaults" || return 1
    "$MZDSK_QD" "$img" put-raw "$raw" --name RAW2 --type 0x94 --start 8000h --exec 32770 >/dev/null 2>&1
    assert_eq "$?" "0" "put-raw with 0x, h and decimal numbers" || return 1
    out=$("$MZDSK_QD" -o csv "$img" dir 2>/dev/null)
    assert_contains "$out" '1,RAW1,0x01,777,0x1200,0x1200,0' "default header" || return 1
    assert_contains "$out" '2,RAW2,0x94,777,0x8000,0x8002,0' "header from the options" || return 1
    "$MZDSK_QD" "$img" get 2 --out "$TEST_TMPDIR/pr.mzf" >/dev/null 2>&1 || return 1
    tail -c +129 "$TEST_TMPDIR/pr.mzf" | cmp -s - "$raw"
    assert_eq "$?" "0" "body is the file" || return 1
    "$MZDSK_QD" "$img" put-raw "$raw" --name RAW1 --auto-rename >/dev/null 2>&1
    assert_eq "$?" "0" "put-raw --auto-rename" || return 1
    assert_eq "$(names "$img")" "RAW1 RAW2 RAW1~1" "renamed" || return 1
    assert_refused "$img" "no --name" put-raw "$raw" || return 1
    assert_refused "$img" "name collision" put-raw "$raw" --name RAW1 || return 1
    assert_refused "$img" "name too long" put-raw "$raw" --name 12345678901234567 || return 1
    for bad in -1 65536 0x10000 10000h 0x 12x h "" " 1" +1 4294967296 99999999999999999999 0x10h; do
        assert_refused "$img" "--start '$bad'" put-raw "$raw" --name BAD --start "$bad" || return 1
    done
    assert_refused "$img" "type 256" put-raw "$raw" --name BAD --type 256 || return 1
    head -c 65536 /dev/zero > "$raw"
    assert_refused "$img" "65536 bytes" put-raw "$raw" --name BAD || return 1
    head -c 65535 /dev/zero > "$raw"
    "$MZDSK_QD" "$TEST_TMPDIR/pr_big.qdf" create >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$TEST_TMPDIR/pr_big.qdf" put-raw "$raw" --name BIG >/dev/null 2>&1
    assert_eq "$?" "0" "65535 bytes" || return 1
}

test_qd_patch_and_fix_crc() {
    local img="$TEST_TMPDIR/pf.qdf" p="$TEST_TMPDIR/pf_p.qdf" f="$TEST_TMPDIR/pf_f.qdf" x="$TEST_TMPDIR/pf_x.qdf"
    local out m before bad
    qd_with_two "$img" || return 1
    before=$(sha "$img")
    m=$(marker_at "$img" 2)
    "$MZDSK_QD" "$img" patch --offset $((m + 4)) --hex "A5 16FF" --out "$p" >/dev/null 2>&1
    assert_eq "$?" "0" "patch --hex" || return 1
    assert_eq "$(sha "$img")" "$before" "source unchanged" || return 1
    cp "$img" "$TEST_TMPDIR/pf_exp.qdf"
    poke "$TEST_TMPDIR/pf_exp.qdf" $((m + 4)) '\xa5\x16\xff'
    cmp -s "$p" "$TEST_TMPDIR/pf_exp.qdf"
    assert_eq "$?" "0" "only the given bytes changed" || return 1
    "$MZDSK_QD" "$p" check >/dev/null 2>&1
    assert_eq "$?" "1" "CRC does not match after the patch" || return 1
    out=$("$MZDSK_QD" "$p" fix-crc 2 --out "$f" 2>&1)
    assert_eq "$?" "0" "fix-crc" || return 1
    assert_contains "$out" "stored" "both CRCs are reported" || return 1
    "$MZDSK_QD" "$f" check >/dev/null 2>&1
    assert_eq "$?" "0" "clean after fix-crc" || return 1
    cmp -s <(head -c $((m + 4 + 300)) "$p") <(head -c $((m + 4 + 300)) "$f") \
        && cmp -s <(tail -c +$((m + 4 + 300 + 3)) "$p") <(tail -c +$((m + 4 + 300 + 3)) "$f")
    assert_eq "$?" "0" "only the CRC changed" || return 1
    printf 'XYZ' > "$TEST_TMPDIR/pf.bin"
    "$MZDSK_QD" "$img" patch --offset "$(printf '0x%X' $((m + 4)))" --from "$TEST_TMPDIR/pf.bin" --out "$p" --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "patch --from with a hex offset" || return 1
    assert_eq "$(dd if="$p" bs=1 skip=$((m + 4)) count=3 2>/dev/null)" "XYZ" "bytes of the file written" || return 1
    out=$("$MZDSK_QD" "$img" patch --offset 0 --hex 00 --out "$p" --overwrite 2>&1)
    assert_eq "$?" "0" "patch of the QDF signature" || return 1
    assert_contains "$out" "Warning" "unrecognisable result is announced" || return 1
    "$MZDSK_QD" "$p" patch --offset 0 --hex 2D --out "$f" --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "QDF with a damaged signature can be patched" || return 1
    cmp -s "$img" "$f"
    assert_eq "$?" "0" "repaired signature gives the source" || return 1

    # závěrečný posudek, M3: --out stejné jako --from by přepsalo zdroj bajtů, ani --overwrite to nedovolí
    local bin="$TEST_TMPDIR/pf.bin" o
    for o in "$bin" "$TEST_TMPDIR/../$(basename "$TEST_TMPDIR")/pf.bin"; do
        out=$("$MZDSK_QD" "$img" patch --offset 0 --from "$bin" --out "$o" --overwrite 2>&1)
        assert_eq "$?" "1" "--out equal to --from is refused" || return 1
        assert_contains "$out" "\-\-out and --from are the same file" "reason" || return 1
    done
    if ln "$bin" "$TEST_TMPDIR/pf_link.bin" 2>/dev/null; then
        assert_refused "$img" "hard link to --from" patch --offset 0 --from "$bin" --out "$TEST_TMPDIR/pf_link.bin" --overwrite || return 1
    fi
    assert_eq "$(cat "$bin")" "XYZ" "file of --from unchanged" || return 1

    assert_refused "$img" "no --out" patch --offset 0 --hex 00 || return 1
    assert_refused "$img" "no --offset" patch --hex 00 --out "$x" || return 1
    assert_refused "$img" "no data" patch --offset 0 --out "$x" || return 1
    assert_refused "$img" "both --hex and --from" patch --offset 0 --hex 00 --from "$TEST_TMPDIR/pf.bin" --out "$x" || return 1
    : > "$TEST_TMPDIR/pf_empty.bin"
    assert_refused "$img" "empty --from" patch --offset 0 --from "$TEST_TMPDIR/pf_empty.bin" --out "$x" || return 1
    for bad in "" " " "A" "A5 1" "G0" "A5-16"; do
        assert_refused "$img" "--hex '$bad'" patch --offset 0 --hex "$bad" --out "$x" || return 1
    done
    for bad in -1 81936 4294967295 4294967296; do
        assert_refused "$img" "--offset $bad" patch --offset "$bad" --hex 00 --out "$x" || return 1
    done
    assert_refused "$img" "range past the end" patch --offset 81935 --hex "00 00" --out "$x" || return 1
    assert_refused "$img" "fix-crc without --out" fix-crc 1 || return 1
    assert_refused "$img" "fix-crc without a block" fix-crc --out "$x" || return 1
    for bad in 99 x 4294967296; do
        assert_refused "$img" "fix-crc block $bad" fix-crc "$bad" --out "$x" || return 1
    done
    local mzq="$TEST_TMPDIR/pf.mzq"
    qd_with_two "$mzq" mzq || return 1
    assert_refused "$mzq" "fix-crc of MZQ" fix-crc 1 --out "$x" || return 1
    assert_absent "$x" "no output after refusals" || return 1
    "$MZDSK_QD" "$img" patch --offset 81935 --hex "01" --out "$x" >/dev/null 2>&1
    assert_eq "$?" "0" "the last byte" || return 1
}

test_qd_set_count() {
    local fmt img new back out bad
    for fmt in qdf mzq; do
        img="$TEST_TMPDIR/sc.$fmt"
        new="$TEST_TMPDIR/sc_new.$fmt"
        back="$TEST_TMPDIR/sc_back.$fmt"
        qd_with_three "$img" $fmt || return 1
        out=$("$MZDSK_QD" "$img" set-count 4 --out "$new" 2>&1)
        assert_eq "$?" "0" "set-count 4 ($fmt)" || return 1
        assert_contains "$out" "6 -> 4" "change is reported" || return 1
        assert_eq "$(names "$new")" "ALPHA BETA" "two files left in the count" || return 1
        "$MZDSK_QD" "$new" set-count 0x6 --out "$back" >/dev/null 2>&1
        assert_eq "$?" "0" "set-count back" || return 1
        cmp -s "$img" "$back"
        assert_eq "$?" "0" "back to the same bytes" || return 1
        rm -f "$new"
        for bad in 5 200 255 256 4294967295; do
            out=$("$MZDSK_QD" "$img" set-count $bad --out "$new" 2>&1)
            assert_eq "$?" "1" "set-count $bad" || return 1
            assert_contains "$out" "must be even and at most 6" "own message for $bad" || return 1
        done
        assert_refused "$img" "no --out" set-count 4 || return 1
        assert_refused "$img" "not a number" set-count four --out "$new" || return 1
        assert_absent "$new" "no output after refusals" || return 1
    done
    # vadný text CRC bloku počtu v MZQ: běžné příkazy obraz nepoznají, příkazy pro záchranu ano
    poke "$img" $(( $(marker_at "$img" 0) + 2 )) 'X'
    "$MZDSK_QD" "$img" dir >/dev/null 2>&1
    assert_eq "$?" "1" "MZQ with a damaged count tail is refused by dir" || return 1
    "$MZDSK_QD" "$img" recover --out "$TEST_TMPDIR/sc_rec.mzq" >/dev/null 2>&1
    assert_eq "$?" "0" "recover opens it" || return 1
    assert_eq "$(names "$TEST_TMPDIR/sc_rec.mzq")" "ALPHA BETA GAMMA" "all files recovered" || return 1
    out=$("$MZDSK_QD" "$img" set-count 4 --out "$new" 2>&1)
    assert_eq "$?" "0" "set-count opens it" || return 1
    assert_contains "$out" "Warning" "the tail stays damaged, the result is not recognised" || return 1
}

test_qd_export_range() {
    local img="$TEST_TMPDIR/er.qdf" bin="$TEST_TMPDIR/er.bin" x="$TEST_TMPDIR/er_x.bin"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" "$img" export-range --offset 10h --length 0x1388 --out "$bin" >/dev/null 2>&1
    assert_eq "$?" "0" "export-range" || return 1
    dd if="$img" bs=1 skip=16 count=5000 2>/dev/null | cmp -s - "$bin"
    assert_eq "$?" "0" "exported bytes" || return 1
    assert_refused "$img" "existing output" export-range --offset 0 --length 1 --out "$bin" || return 1
    "$MZDSK_QD" "$img" export-range --offset 0 --length 81936 --out "$bin" --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "the whole image with --overwrite" || return 1
    cmp -s "$img" "$bin"
    assert_eq "$?" "0" "the whole image" || return 1
    assert_refused "$img" "no --offset" export-range --length 1 --out "$x" || return 1
    assert_refused "$img" "no --length" export-range --offset 0 --out "$x" || return 1
    assert_refused "$img" "no --out" export-range --offset 0 --length 1 || return 1
    assert_refused "$img" "length 0" export-range --offset 0 --length 0 --out "$x" || return 1
    assert_refused "$img" "past the end" export-range --offset 81930 --length 7 --out "$x" || return 1
    assert_refused "$img" "overflow" export-range --offset 1 --length 4294967295 --out "$x" || return 1
    assert_absent "$x" "no output after refusals" || return 1
}

## Žádný výstup nesmí přepsat zdroj ani s --overwrite: cesta přes "..", pevný odkaz, na Windows jiná velikost písmen (RB7)
test_qd_output_never_overwrites_source() {
    local d="$TEST_TMPDIR/src" img target
    mkdir -p "$d/sub" || return 1
    img="$d/disk.qdf"
    qd_with_two "$img" || return 1
    local targets=("$d/sub/../disk.qdf")
    if ln "$img" "$d/link.qdf" 2>/dev/null; then
        targets+=("$d/link.qdf")
    else
        echo "SKIP: cannot create a hard link here, the hard link target is not tested"
    fi
    case "$(uname -s)" in
        MSYS*|MINGW*|UCRT*|CLANG*|CYGWIN*) targets+=("$d/DISK.QDF") ;;
    esac
    for target in "${targets[@]}"; do
        assert_refused "$img" "get to $target" get 1 --out "$target" --overwrite || return 1
        assert_refused "$img" "convert to $target" convert --to mzq --out "$target" --overwrite || return 1
        assert_refused "$img" "compact to $target" compact --out "$target" --overwrite || return 1
        assert_refused "$img" "recover to $target" recover --out "$target" --overwrite || return 1
        assert_refused "$img" "get-mzt to $target" get-mzt --out "$target" --overwrite || return 1
        assert_refused "$img" "patch to $target" patch --offset 81935 --hex 00 --out "$target" --overwrite || return 1
        assert_refused "$img" "fix-crc to $target" fix-crc 1 --out "$target" --overwrite || return 1
        assert_refused "$img" "set-count to $target" set-count 2 --out "$target" --overwrite || return 1
        assert_refused "$img" "export-range to $target" export-range --offset 0 --length 1 --out "$target" --overwrite || return 1
    done
}

## --dry-run u příkazu, který ho nezná, se odmítne a nic se nezapíše
test_qd_dry_run_unsupported() {
    local img="$TEST_TMPDIR/du.qdf" out
    qd_with_two "$img" || return 1
    assert_refused "$img" "reorder --dry-run" reorder 2 1 --dry-run || return 1
    assert_refused "$img" "put --dry-run" put "$TEST_TMPDIR/ALPHA.mzf" --name NEW --dry-run || return 1
    assert_refused "$img" "delete --dry-run" delete 1 -y --dry-run || return 1
    "$MZDSK_QD" "$TEST_TMPDIR/du_new.qdf" create --dry-run >/dev/null 2>&1
    assert_eq "$?" "1" "create --dry-run" || return 1
    assert_absent "$TEST_TMPDIR/du_new.qdf" "create --dry-run writes nothing" || return 1
    out=$("$MZDSK_QD" "$img" reorder 2 1 --dry-run 2>&1)
    assert_contains "$out" "dry-run" "message names the option" || return 1
}

## Nové příkazy s cestami mimo ASCII
test_qd_new_commands_non_ascii() {
    local d="$TEST_TMPDIR/Žlutý kůň"
    mkdir -p "$d" 2>/dev/null
    if ! : > "$d/ř.probe" 2>/dev/null || [ ! -e "$d/ř.probe" ]; then
        echo "SKIP: the shell cannot create UTF-8 file names here"
        return 0
    fi
    rm -f "$d/ř.probe"
    local img="$d/disk č.qdf"
    qd_with_two "$img" || return 1
    "$MZDSK_QD" "$img" get-mzt --out "$d/páska.mzt" >/dev/null 2>&1
    assert_eq "$?" "0" "get-mzt" || return 1
    "$MZDSK_QD" "$img" put-mzt "$d/páska.mzt" --auto-rename >/dev/null 2>&1
    assert_eq "$?" "0" "put-mzt" || return 1
    "$MZDSK_QD" "$img" put-raw "$d/páska.mzt" --name RAW >/dev/null 2>&1
    assert_eq "$?" "0" "put-raw" || return 1
    "$MZDSK_QD" "$img" recover --out "$d/obnova ž.qdf" >/dev/null 2>&1
    assert_eq "$?" "0" "recover" || return 1
    assert_eq "$(names "$d/obnova ž.qdf")" "ALPHA BETA ALPHA~1 BETA~1 RAW" "recovered files" || return 1
    "$MZDSK_QD" "$img" export-range --offset 0 --length 16 --out "$d/hlavička.bin" >/dev/null 2>&1
    assert_eq "$?" "0" "export-range" || return 1
    "$MZDSK_QD" "$img" patch --offset 0 --from "$d/hlavička.bin" --out "$d/záplata.qdf" >/dev/null 2>&1
    assert_eq "$?" "0" "patch" || return 1
    cmp -s "$img" "$d/záplata.qdf"
    assert_eq "$?" "0" "the same bytes give the same image" || return 1
    "$MZDSK_QD" "$img" compact --out "$d/setřeseno.qdf" >/dev/null 2>&1
    assert_eq "$?" "0" "compact" || return 1
    [ -z "$(find "$d" -name '*rescue*' -o -name '*.qdtmp*')" ]
    assert_eq "$?" "0" "no rescue or temporary file left" || return 1
}

## JSON se jmény v UTF-8 (--charset utf8-eu): znak mimo ASCII projde beze změny, soubor je platný JSON
test_qd_json_utf8_names() {
    local img="$TEST_TMPDIR/ju.qdf" out
    qd_with_two "$img" || return 1
    "$MZDSK_QD" --charset utf8-eu "$img" rename 1 "Xä" >/dev/null 2>&1
    assert_eq "$?" "0" "rename to a non-ASCII name" || return 1
    "$MZDSK_QD" --charset utf8-eu -o json "$img" dir > "$TEST_TMPDIR/ju.json" 2>/dev/null
    assert_json_file "$TEST_TMPDIR/ju.json" "valid json" || return 1
    out=$(cat "$TEST_TMPDIR/ju.json")
    assert_contains "$out" '"name": "Xä"' "name in UTF-8" || return 1
}

## QDF s poškozeným podpisem: příkazy závislé na rozboru ho odmítnou s návodem, patch podpis opraví
test_qd_damaged_qdf_signature() {
    local img="$TEST_TMPDIR/sig.qdf" good="$TEST_TMPDIR/sig_good.qdf" x="$TEST_TMPDIR/sig_x.qdf"
    local fixed="$TEST_TMPDIR/sig_fixed.qdf" out cmd before
    qd_with_three "$good" || return 1
    cp "$good" "$img"
    poke "$img" 0 'X'
    before=$(sha "$img")
    for cmd in "recover --out $x" "recover --dry-run" "compact" "compact --out $x" "fix-crc 1 --out $x" "set-count 4 --out $x"; do
        # shellcheck disable=SC2086
        out=$("$MZDSK_QD" "$img" $cmd 2>&1)
        assert_eq "$?" "1" "refused: $cmd" || return 1
        assert_contains "$out" "signature" "$cmd names the signature" || return 1
        assert_contains "$out" "patch .*--offset 0" "$cmd tells how to repair it" || return 1
        assert_contains "$out" "MZQ image, just rename it to .mzq" "$cmd offers the rename first" || return 1
        assert_absent "$x" "no output of $cmd" || return 1
    done
    assert_eq "$(sha "$img")" "$before" "source unchanged" || return 1
    "$MZDSK_QD" "$img" export-range --offset 1 --length 81935 --out "$TEST_TMPDIR/sig.bin" >/dev/null 2>&1
    assert_eq "$?" "0" "export-range does not need the signature" || return 1
    out=$("$MZDSK_QD" "$img" patch --offset 0 --hex "2D 51 44 20 66 6F 72 6D 61 74 2D" --out "$fixed" 2>&1)
    assert_eq "$?" "0" "patch of the signature" || return 1
    assert_not_contains "$out" "Warning" "the repaired image is clean" || return 1
    cmp -s "$good" "$fixed"
    assert_eq "$?" "0" "repaired image is the original" || return 1
    "$MZDSK_QD" "$fixed" recover --out "$x" >/dev/null 2>&1
    assert_eq "$?" "0" "recover after the repair" || return 1
    assert_eq "$(names "$x")" "ALPHA BETA GAMMA" "all files found" || return 1

    # MZQ s poškozeným blokem počtu pod .qdf: stačí přejmenovat
    local mzq="$TEST_TMPDIR/sig_m.mzq" wrong="$TEST_TMPDIR/sig_m.qdf"
    qd_with_three "$mzq" mzq || return 1
    poke "$mzq" "$(block_at "$mzq" 0)" '\0\0\0\0\0\0\0\0'
    mv "$mzq" "$wrong"
    out=$("$MZDSK_QD" "$wrong" recover --dry-run 2>&1)
    assert_eq "$?" "1" "MZQ named .qdf refused" || return 1
    assert_contains "$out" "just rename it to .mzq" "rename is the advice" || return 1
    mv "$wrong" "$mzq"
    "$MZDSK_QD" "$mzq" recover --out "$x" --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "recover after the rename" || return 1
    assert_eq "$(names "$x")" "ALPHA BETA GAMMA" "all files found after the rename" || return 1
}

## Volby zavedené ve verzi 1.3.0 u příkazu, který je nezná
test_qd_new_options_unsupported() {
    local img="$TEST_TMPDIR/nu.qdf" opt out new="$TEST_TMPDIR/nu_new.qdf"
    qd_with_two "$img" || return 1
    make_mzf "$TEST_TMPDIR/GAMMA.mzf" GAMMA 40
    for opt in "--type 5" "--start 0xC000" "--exec zzz" "--offset 0" "--length 1" "--hex 00" "--from x" "--pick 1" "--force-protected"; do
        # shellcheck disable=SC2086
        assert_refused "$img" "put $opt" put "$TEST_TMPDIR/GAMMA.mzf" $opt || return 1
        # shellcheck disable=SC2086
        assert_refused "$img" "reorder $opt" reorder 2 1 $opt || return 1
        # shellcheck disable=SC2086
        assert_refused "$img" "info $opt" info $opt || return 1
        # shellcheck disable=SC2086
        out=$("$MZDSK_QD" "$img" put "$TEST_TMPDIR/GAMMA.mzf" $opt 2>&1)
        assert_contains "$out" "does not support ${opt%% *}" "message names ${opt%% *}" || return 1
    done
    assert_refused "$img" "patch --length" patch --offset 0 --hex 00 --length 1 --out "$new" || return 1
    assert_refused "$img" "export-range --hex" export-range --offset 0 --length 1 --hex 00 --out "$new" || return 1
    assert_refused "$img" "recover --force-protected" recover --force-protected --out "$new" || return 1
    "$MZDSK_QD" "$new" create --type 1 >/dev/null 2>&1
    assert_eq "$?" "1" "create --type" || return 1
    assert_absent "$new" "no output" || return 1
}

## replace a compact na místě se ptají jako delete: stejný výsledek při odpovědi "n" z roury i bez vstupu
test_qd_replace_and_compact_confirm() {
    local src="$TEST_TMPDIR/cf.qdf" img="$TEST_TMPDIR/cf_w.qdf" cmd input ref out before
    qd_with_two "$src" || return 1
    make_mzf "$TEST_TMPDIR/NEW.mzf" OTHER 900
    before=$(sha "$src")
    for input in null pipe; do
        ref=""
        for cmd in "delete 2" "replace 2 $TEST_TMPDIR/NEW.mzf" "compact"; do
            cp "$src" "$img"
            if [ "$input" = null ]; then
                # shellcheck disable=SC2086
                out=$("$MZDSK_QD" "$img" $cmd 2>&1 </dev/null)
            else
                # shellcheck disable=SC2086
                out=$(echo n | "$MZDSK_QD" "$img" $cmd 2>&1)
            fi
            local rc=$?
            [ -n "$ref" ] || ref=$rc
            assert_eq "$rc" "$ref" "$cmd behaves like delete ($input)" || return 1
            if [ "$rc" != 0 ]; then
                assert_contains "$out" "Are you sure" "$cmd asks" || return 1
                assert_eq "$(sha "$img")" "$before" "image unchanged without consent: $cmd" || return 1
            fi
            case "$cmd:$rc" in
                replace*:1) assert_contains "$out" "file 2 'BETA' (500 bytes -> 900 bytes)" "question names the file and sizes" || return 1 ;;
            esac
        done
    done
    # bez zahozených dat se compact neptá
    cp "$src" "$img"
    "$MZDSK_QD" "$img" compact -y >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" compact >/dev/null 2>&1 </dev/null
    assert_eq "$?" "0" "compact with nothing to drop does not ask" || return 1
}

## Offsety z recover jsou v souboru obrazu: "File offset" je začátek bloku jako v blocks, *_offset značka A5
test_qd_recover_file_offsets() {
    local fmt img out h b s new
    for fmt in qdf mzq; do
        img="$TEST_TMPDIR/ro_$fmt.$fmt"
        new="$TEST_TMPDIR/ro_new.$fmt"
        qd_with_two "$img" $fmt || return 1
        h=$(marker_at "$img" 3)
        b=$(marker_at "$img" 4)
        assert_eq "$(od -An -tx1 -j "$h" -N1 "$img" | tr -d ' ')" "a5" "marker at the offset ($fmt)" || return 1
        s=$("$MZDSK_QD" "$img" blocks --all -o csv 2>/dev/null | tr -d '\r' | grep '^3,' | cut -d, -f9)
        assert_eq "$(od -An -tx1 -j "$s" -N1 "$img" | tr -d ' ')" "16" "sync at the block start ($fmt)" || return 1
        out=$("$MZDSK_QD" "$img" recover --dry-run 2>/dev/null)
        assert_contains "$out" "File offset" "text column ($fmt)" || return 1
        assert_not_contains "$out" "Track offset" "no track offset in text ($fmt)" || return 1
        assert_contains "$out" " $s " "text: the block start as in blocks ($fmt)" || return 1
        assert_not_contains "$out" " $h " "no marker offset in text ($fmt)" || return 1
        out=$("$MZDSK_QD" "$img" recover --dry-run -o json 2>/dev/null)
        assert_contains "$out" "\"header_offset\": $h, \"body_offset\": $b," "json offsets ($fmt)" || return 1
        assert_contains "$out" "\"offset\": $s" "json block start ($fmt)" || return 1
        out=$("$MZDSK_QD" "$img" recover --dry-run -o csv 2>/dev/null | tr -d '\r' | grep '^file,2,')
        assert_eq "$(echo "$out" | cut -d, -f3)" "$s" "csv block start ($fmt)" || return 1
        assert_eq "$(echo "$out" | cut -d, -f17)" "$h" "csv header offset ($fmt)" || return 1
        assert_eq "$(echo "$out" | cut -d, -f5)" "$b" "csv body offset ($fmt)" || return 1
        # první bajt těla je 4 B za značkou (značka, příznak, délka)
        "$MZDSK_QD" "$img" export-range --offset $((b + 4)) --length 500 --out "$TEST_TMPDIR/ro.bin" --overwrite >/dev/null 2>&1 || return 1
        tail -c +129 "$TEST_TMPDIR/BETA.mzf" | cmp -s - "$TEST_TMPDIR/ro.bin"
        assert_eq "$?" "0" "export-range at the body offset gives the data ($fmt)" || return 1
    done
}

## --rom-types u replace a put-mzt: typ 04h -> 03h a 05h -> 02h, bez volby beze změny
test_qd_rom_types_replace_put_mzt() {
    local img="$TEST_TMPDIR/romt.qdf" out
    "$MZDSK_QD" "$img" create >/dev/null 2>&1 || return 1
    make_mzf "$TEST_TMPDIR/T4.mzf" T4 30 0x04
    make_mzf "$TEST_TMPDIR/T5.mzf" T5 40 0x05
    cat "$TEST_TMPDIR/T4.mzf" "$TEST_TMPDIR/T5.mzf" > "$TEST_TMPDIR/romt.mzt"
    "$MZDSK_QD" "$img" put-mzt "$TEST_TMPDIR/romt.mzt" >/dev/null 2>&1 || return 1
    out=$("$MZDSK_QD" -o csv "$img" dir 2>/dev/null)
    assert_contains "$out" "1,T4,0x04," "put-mzt keeps type 04h" || return 1
    "$MZDSK_QD" "$img" delete 1 2 -y >/dev/null 2>&1 || return 1
    "$MZDSK_QD" "$img" put-mzt "$TEST_TMPDIR/romt.mzt" --rom-types >/dev/null 2>&1
    assert_eq "$?" "0" "put-mzt --rom-types" || return 1
    out=$("$MZDSK_QD" -o csv "$img" dir 2>/dev/null)
    assert_contains "$out" "1,T4,0x03," "put-mzt converts 04h to 03h" || return 1
    assert_contains "$out" "2,T5,0x02," "put-mzt converts 05h to 02h" || return 1
    "$MZDSK_QD" "$img" replace 1 "$TEST_TMPDIR/T5.mzf" -y >/dev/null 2>&1 || return 1
    out=$("$MZDSK_QD" -o csv "$img" dir 2>/dev/null)
    assert_contains "$out" "1,T4,0x05," "replace keeps type 05h" || return 1
    "$MZDSK_QD" "$img" replace 1 "$TEST_TMPDIR/T4.mzf" --rom-types -y >/dev/null 2>&1
    assert_eq "$?" "0" "replace --rom-types" || return 1
    out=$("$MZDSK_QD" -o csv "$img" dir 2>/dev/null)
    assert_contains "$out" "1,T4,0x03," "replace converts 04h to 03h" || return 1
}

## Selhání zápisu do --out: kód 1, zdroj i existující cíl beze změny, žádný dočasný soubor
test_qd_out_write_failure() {
    local img="$TEST_TMPDIR/wf.qdf" d="$TEST_TMPDIR/wf" cmd before ro_before rc
    qd_with_two "$img" || return 1
    mkdir -p "$d/target.dir" || return 1
    echo keep > "$d/target.dir/keep.txt"
    for cmd in "get-mzt" "export-range --offset 0 --length 10" "recover" "compact" "patch --offset 81935 --hex 01" "fix-crc 1" "set-count 2"; do
        # shellcheck disable=SC2086
        assert_refused "$img" "$cmd into a missing directory" $cmd --out "$d/missing/x" || return 1
        assert_absent "$d/missing" "nothing created by $cmd" || return 1
        # shellcheck disable=SC2086
        assert_refused "$img" "$cmd onto a directory" $cmd --out "$d/target.dir" --overwrite || return 1
        assert_eq "$(cat "$d/target.dir/keep.txt")" "keep" "directory unchanged by $cmd" || return 1
    done
    [ -z "$(find "$d" -name '*.qdtmp*')" ]
    assert_eq "$?" "0" "no temporary file left" || return 1
    # cíl jen pro čtení: obraz se zapisuje na místě, get-mzt a export-range cíl nahrazují (v POSIX projde)
    echo old > "$d/ro.out"
    ro_before=$(sha "$d/ro.out")
    before=$(sha "$img")
    chmod a-w "$d/ro.out"
    for cmd in "recover" "compact" "patch --offset 81935 --hex 01" "fix-crc 1" "set-count 2"; do
        # shellcheck disable=SC2086
        "$MZDSK_QD" "$img" $cmd --out "$d/ro.out" --overwrite >/dev/null 2>&1
        rc=$?
        if [ "$rc" = 0 ]; then
            chmod u+w "$d/ro.out"
            echo "SKIP: write to a read-only file succeeded (running as superuser?)"
            return 0
        fi
        assert_eq "$rc" "1" "$cmd onto a read-only file" || { chmod u+w "$d/ro.out"; return 1; }
        assert_eq "$(sha "$d/ro.out")" "$ro_before" "read-only target unchanged by $cmd" || { chmod u+w "$d/ro.out"; return 1; }
    done
    chmod u+w "$d/ro.out"
    assert_eq "$(sha "$img")" "$before" "source unchanged" || return 1
}

run_test test_qd_version
run_test test_qd_create_qdf
run_test test_qd_create_mzq
run_test test_qd_create_refuses_existing
run_test test_qd_create_blank
run_test test_qd_put_and_dir
run_test test_qd_put_mzq
run_test test_qd_get_roundtrip
run_test test_qd_get_default_name
run_test test_qd_get_bad_index
run_test test_qd_put_collision
run_test test_qd_put_name_option
run_test test_qd_rename
run_test test_qd_delete
run_test test_qd_delete_many
run_test test_qd_check_clean
run_test test_qd_check_damaged_and_refused_edit
run_test test_qd_format
run_test test_qd_format_repairs_damaged
run_test test_qd_convert_roundtrip
run_test test_qd_convert_dry_run
run_test test_qd_convert_lossy_needs_accept
run_test test_qd_convert_refusals
run_test test_qd_info_blocks
run_test test_qd_blocks_file_offset
run_test test_qd_json_parsable
run_test test_qd_option_after_command
run_test test_qd_not_qd_image
run_test test_qd_info_tool_recognises_qd
run_test test_qd_info_tool_bad_mzq

run_test test_qd_info_lists_findings
run_test test_qd_dir_warns_on_findings
run_test test_qd_name_columns
run_test test_qd_rom_count_rewrite_clean
run_test test_qd_format_names_lost_files
run_test test_qd_format_lists_bad_block_after_count
run_test test_qd_check_unknown_file_offset
run_test test_qd_format_short_mzq_announces_length
run_test test_qd_get_refuses_image_as_output
run_test test_qd_get_failure_leaves_nothing
run_test test_qd_get_overwrite_replaces
run_test test_qd_put_readonly_reports_rescue
run_test test_qd_get_keeps_foreign_qdtmp
run_test test_qd_non_ascii_paths_and_names

run_test test_qd_reorder
run_test test_qd_replace
run_test test_qd_compact_in_place
run_test test_qd_compact_copy
run_test test_qd_compact_bad_crc
run_test test_qd_recover_damaged_count
run_test test_qd_recover_missing_count
run_test test_qd_recover_listing
run_test test_qd_recover_lost_names
run_test test_qd_recover_summary_not_denying
run_test test_qd_recover_header_in_saved_data
run_test test_qd_recover_summary_missing_files
run_test test_qd_recover_header_in_lost_data
run_test test_qd_recover_repeated_lost_header
run_test test_qd_recover_duplicate_names
run_test test_qd_recover_refusals
run_test test_qd_put_mzt
run_test test_qd_mzt_file_named_cmtspeed
run_test test_qd_get_mzt
run_test test_qd_put_raw
run_test test_qd_patch_and_fix_crc
run_test test_qd_set_count
run_test test_qd_export_range
run_test test_qd_output_never_overwrites_source
run_test test_qd_dry_run_unsupported
run_test test_qd_new_commands_non_ascii
run_test test_qd_damaged_qdf_signature
run_test test_qd_json_utf8_names
run_test test_qd_new_options_unsupported
run_test test_qd_replace_and_compact_confirm
run_test test_qd_recover_file_offsets
run_test test_qd_rom_types_replace_put_mzt
run_test test_qd_out_write_failure

test_summary
