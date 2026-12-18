#!/bin/bash
# CLI testy: mzdsk-raw - surový přístup k sektorům/blokům.

source "$(dirname "$0")/helpers.sh"

echo "=== $0 ==="


# === Sector dump ===

## mzdsk-raw dump: hexdump sektoru
test_raw_dump_sector() {
    local dsk="$TEST_TMPDIR/raw_dump.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    "$MZDSK_RAW" "$dsk" dump --track 0 --sector 1 2>/dev/null
    assert_eq "$?" "0" "dump sector should succeed" || return 1
}


# === Sektory různých velikostí na jedné stopě (bug 2026-12-17-013) ===

## get, put, dump a mzdsk-info --sector přenesou sektor v jeho vlastní velikosti a další stopa zůstane netknutá
test_raw_mixed_sector_sizes() {
    local dsk="$TEST_TMPDIR/raw_mixed.dsk"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 2>/dev/null || return 1

    # abs. stopa 5 (offset 24064, před ní stopa 1 se 16 x 256 B): 8 x 512 B a 2 x 256 B, stejně dlouhá jako 9 x 512 B
    local trk=$((256 + 4 * 4864 + 4352))
    assert_eq "$(dd if="$dsk" bs=1 skip=$trk count=10 2>/dev/null)" "Track-Info" "track 5 header" || return 1
    printf '\x0a' | dd of="$dsk" bs=1 seek=$((trk + 21)) conv=notrunc 2>/dev/null
    printf '\x02\x01\x09\x01\x00\x00\x00\x01\x02\x01\x0a\x01\x00\x00\x00\x01' \
        | dd of="$dsk" bs=1 seek=$((trk + 24 + 8 * 8)) conv=notrunc 2>/dev/null

    local data="$TEST_TMPDIR/mixed.bin"
    head -c 4096 /dev/zero | tr '\0' 'Z' > "$data"
    local expected="$TEST_TMPDIR/mixed_expected.dsk"
    cp "$dsk" "$expected"
    dd if="$data" of="$expected" bs=1 seek=$((trk + 4864 - 256)) count=256 conv=notrunc 2>/dev/null

    "$MZDSK_RAW" "$dsk" put "$data" --track 5 --sector 10 >/dev/null 2>&1
    assert_eq "$?" "0" "put into the 256 B sector" || return 1
    cmp -s "$dsk" "$expected"
    assert_eq "$?" "0" "only the 256 B sector changed" || return 1

    local out="$TEST_TMPDIR/mixed_out.bin"
    "$MZDSK_RAW" "$dsk" get "$out" --track 5 --sector 10 >/dev/null 2>&1
    assert_eq "$?" "0" "get the 256 B sector" || return 1
    assert_eq "$(wc -c < "$out" | tr -d ' ')" "256" "sector length" || return 1

    local text
    text="$("$MZDSK_RAW" "$dsk" dump --track 5 --sector 10 2>/dev/null)"
    assert_contains "$text" "Sector 10 (256 B" "dump size" || return 1
    text="$("$MZDSK_INFO" "$dsk" --sector 5 10 2>/dev/null)"
    assert_contains "$text" "Dump 256 bytes" "mzdsk-info size" || return 1
}


# === Sector get/put roundtrip ===

## mzdsk-raw get -> put roundtrip (sektorový režim)
test_raw_get_put_sector() {
    local dsk="$TEST_TMPDIR/raw_sector.dsk"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 2>/dev/null || return 1

    local sec_file="$TEST_TMPDIR/sector.bin"
    "$MZDSK_RAW" "$dsk" get "$sec_file" --track 2 --sector 1 2>/dev/null
    assert_eq "$?" "0" "get sector should succeed" || return 1
    assert_file_exists "$sec_file" "sector file" || return 1

    "$MZDSK_RAW" "$dsk" put "$sec_file" --track 2 --sector 1 2>/dev/null
    assert_eq "$?" "0" "put sector should succeed" || return 1
}


# === Block get/put roundtrip ===

## mzdsk-raw get -> put roundtrip (blokový režim)
test_raw_get_put_block() {
    local dsk="$TEST_TMPDIR/raw_block.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    local blk_file="$TEST_TMPDIR/block.bin"
    "$MZDSK_RAW" "$dsk" get "$blk_file" --block 16 2>/dev/null
    assert_eq "$?" "0" "get block should succeed" || return 1
    assert_file_exists "$blk_file" "block file" || return 1

    "$MZDSK_RAW" "$dsk" put "$blk_file" --block 16 2>/dev/null
    assert_eq "$?" "0" "put block should succeed" || return 1
}


# === BUG A2: file-offset za EOF ===

## mzdsk-raw put --file-offset za EOF musí selhat a sektor nezměnit
test_raw_put_file_offset_beyond_eof() {
    local dsk="$TEST_TMPDIR/raw_fo_eof.dsk"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 2>/dev/null || return 1

    # Vstupní soubor 256 B
    local src="$TEST_TMPDIR/raw_fo_src.bin"
    dd if=/dev/urandom of="$src" bs=256 count=1 2>/dev/null

    # Snapshot disku před pokusem o put
    local sha_before=$(sha1sum "$dsk" | awk '{print $1}')

    # file-offset 500 je za EOF (256 B) - musí selhat
    "$MZDSK_RAW" "$dsk" put "$src" --track 2 --sector 1 --sectors 1 --file-offset 500 >/dev/null 2>&1
    assert_neq "$?" "0" "put with --file-offset past EOF must fail" || return 1

    local sha_after=$(sha1sum "$dsk" | awk '{print $1}')
    assert_eq "$sha_after" "$sha_before" "disk must be unchanged" || return 1
}


## mzdsk-raw put --file-offset přesně na EOF také musí selhat (zero bytes available)
test_raw_put_file_offset_at_eof() {
    local dsk="$TEST_TMPDIR/raw_fo_at.dsk"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 2>/dev/null || return 1

    local src="$TEST_TMPDIR/raw_fo_src2.bin"
    dd if=/dev/urandom of="$src" bs=256 count=1 2>/dev/null

    local sha_before=$(sha1sum "$dsk" | awk '{print $1}')

    "$MZDSK_RAW" "$dsk" put "$src" --track 2 --sector 1 --sectors 1 --file-offset 256 >/dev/null 2>&1
    assert_neq "$?" "0" "put with --file-offset == file size must fail" || return 1

    local sha_after=$(sha1sum "$dsk" | awk '{print $1}')
    assert_eq "$sha_after" "$sha_before" "disk must be unchanged" || return 1
}


## mzdsk-raw put s platným --file-offset uvnitř souboru stále funguje
test_raw_put_file_offset_valid() {
    local dsk="$TEST_TMPDIR/raw_fo_ok.dsk"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 2>/dev/null || return 1

    local src="$TEST_TMPDIR/raw_fo_src3.bin"
    dd if=/dev/urandom of="$src" bs=1024 count=1 2>/dev/null

    "$MZDSK_RAW" "$dsk" put "$src" --track 2 --sector 1 --sectors 1 --file-offset 100 >/dev/null 2>&1
    assert_eq "$?" "0" "put with valid --file-offset must succeed" || return 1
}


# === BUG-RAW-001: out-of-range track musí vracet informativní hlášku ===

## mzdsk-raw T/S režim s tracem mimo rozsah musí vrátit exit 1
## a hlášku "Track N out of range (0..MAX)" místo matoucí "Track N has no sectors".
test_raw_track_out_of_range() {
    local dsk="$TEST_TMPDIR/raw_oor.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    local err
    err=$("$MZDSK_RAW" "$dsk" dump --track 200 --sector 1 --sectors 1 2>&1 >/dev/null)
    assert_eq "$?" "1" "dump with track 200 must fail" || return 1
    assert_contains "$err" "out of range" "error mentions out of range" || return 1
    assert_not_contains "$err" "has no sectors" \
        "old misleading 'has no sectors' message must not appear" || return 1
}

## Block mód s origin track mimo rozsah - stejná kategorie chyby
test_raw_block_origin_out_of_range() {
    local dsk="$TEST_TMPDIR/raw_blk_oor.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    local err
    err=$("$MZDSK_RAW" "$dsk" dump --block 0 --origin-track 200 2>&1 >/dev/null)
    assert_eq "$?" "1" "dump with origin-track 200 must fail" || return 1
    assert_contains "$err" "out of range" "error mentions out of range" || return 1
}

## Validní abstrakt track (80 na 160-track disku) musí dál fungovat
## - track 80 = logic track 40 side 0, je to platný abs track < 160.
test_raw_track_valid_high_abs() {
    local dsk="$TEST_TMPDIR/raw_valid_high.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    "$MZDSK_RAW" "$dsk" dump --track 80 --sector 1 --sectors 1 >/dev/null 2>&1
    assert_eq "$?" "0" "dump of valid abs track 80 (of 160 total) must succeed" || return 1
}


# === BUG B5: generic "Command failed: Unknown error" duplikát ===

## Chybová hláška z subpříkazu nesmí být následovaná redundantní
## generickou hláškou "Error: Command failed: Unknown error" z main.
test_raw_no_duplicate_error_message() {
    local dsk="$TEST_TMPDIR/raw_b5.dsk"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 2>/dev/null || return 1

    local src="$TEST_TMPDIR/raw_b5_src.bin"
    dd if=/dev/urandom of="$src" bs=16 count=1 2>/dev/null

    # Spustit příkaz, který selže v cmd_put s konkrétní chybou
    local err
    err=$("$MZDSK_RAW" "$dsk" put "$src" --track 2 --sector 1 --sectors 1 \
        --file-offset 500 2>&1 >/dev/null)
    assert_contains "$err" "is at or beyond end of file" \
        "specific error present" || return 1
    assert_not_contains "$err" "Command failed" \
        "no duplicate generic 'Command failed' message" || return 1
    assert_not_contains "$err" "Unknown error" \
        "no 'Unknown error' in stderr" || return 1

    # Druhý případ: append-tracks s odd count na 2-sided disk
    err=$("$MZDSK_RAW" "$dsk" append-tracks 5 16 256 0xE5 normal 2>&1 >/dev/null)
    assert_contains "$err" "must be divisible by 2" \
        "append-tracks specific error" || return 1
    assert_not_contains "$err" "Command failed" \
        "append-tracks: no duplicate generic message" || return 1
}


# === BUG E3: get musí odmítnout přepis existujícího souboru bez --overwrite ===

## BUG E3: `get` bez --overwrite tise přepisoval existující výstupní soubor,
## zatímco ostatní nástroje (fsmz, cpm, mrs) vyžadují --overwrite. Po fixu
## je chování konzistentní: refuse rc=1 + specifická hláška.
test_raw_get_refuses_existing_output_without_overwrite() {
    local dsk="$TEST_TMPDIR/raw_e3_refuse.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    local out="$TEST_TMPDIR/raw_e3_out.bin"
    echo "ORIGINAL CONTENT DO NOT OVERWRITE" > "$out"
    local orig_sha=$(sha1sum "$out" | awk '{print $1}')

    local err
    err=$("$MZDSK_RAW" "$dsk" get --block 0 "$out" 2>&1)
    local rc=$?

    assert_eq "$rc" "1" "get on existing output must rc=1" || return 1
    assert_contains "$err" "already exists" \
        "specific 'already exists' error present" || return 1
    assert_contains "$err" "Use --overwrite" \
        "hint about --overwrite flag present" || return 1

    local after_sha=$(sha1sum "$out" | awk '{print $1}')
    assert_eq "$after_sha" "$orig_sha" \
        "existing file content must be preserved" || return 1
}


## BUG E3: --overwrite povolí přepis existujícího souboru.
test_raw_get_overwrite_flag_allows_replace() {
    local dsk="$TEST_TMPDIR/raw_e3_allow.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    local out="$TEST_TMPDIR/raw_e3_allow.bin"
    # původní soubor je delší než export: nesmí z něj zůstat konec (bug 2026-12-17-022)
    head -c 1024 /dev/zero > "$out"

    "$MZDSK_RAW" --overwrite "$dsk" get --block 0 "$out" >/dev/null 2>&1
    assert_eq "$?" "0" "get --overwrite on existing must rc=0" || return 1

    # Soubor musí mít velikost 1 bloku (256 B na FSMZ)
    local sz=$(stat -c%s "$out")
    assert_eq "$sz" "256" "overwritten file has block size" || return 1
}


## BUG E3: --overwrite za subpříkazem (po `get`) se parsuje stejně jako globálně.
test_raw_get_overwrite_after_subcmd() {
    local dsk="$TEST_TMPDIR/raw_e3_after.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    local out="$TEST_TMPDIR/raw_e3_after.bin"
    echo "OLD" > "$out"

    "$MZDSK_RAW" "$dsk" get --block 0 "$out" --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "--overwrite after subcmd must work" || return 1
}


## BUG E3: --file-offset > 0 je embed mode - existence souboru je záměr,
## overwrite check se přeskočí (M-20 audit).
test_raw_get_file_offset_embed_mode() {
    local dsk="$TEST_TMPDIR/raw_e3_embed.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    local out="$TEST_TMPDIR/raw_e3_embed.bin"
    head -c 500 /dev/urandom > "$out"

    "$MZDSK_RAW" "$dsk" get --block 0 --file-offset 500 "$out" >/dev/null 2>&1
    assert_eq "$?" "0" "get --file-offset 500 (embed) must rc=0" || return 1

    local sz=$(stat -c%s "$out")
    assert_eq "$sz" "756" "embed appended block (500 + 256) to existing file" || return 1
}


## BUG E3: get na neexistující výstup funguje (default use case).
test_raw_get_new_file_succeeds() {
    local dsk="$TEST_TMPDIR/raw_e3_new.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    local out="$TEST_TMPDIR/raw_e3_new_out.bin"
    rm -f "$out"

    "$MZDSK_RAW" "$dsk" get --block 0 "$out" >/dev/null 2>&1
    assert_eq "$?" "0" "get to new file must rc=0" || return 1
    assert_file_exists "$out" "new output file created" || return 1
}


## BUG E3: `dump` na stdout nepostižen overwrite logikou (žádný file output).
test_raw_dump_unaffected_by_existing_file() {
    local dsk="$TEST_TMPDIR/raw_e3_dump.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 2>/dev/null || return 1

    "$MZDSK_RAW" "$dsk" dump --block 0 >/dev/null 2>&1
    assert_eq "$?" "0" "dump must always succeed (stdout output)" || return 1
}


## Inverze podle FS (bug 2026-12-14-006): mzdsk-raw čte surově, automatický režim invertuje stopy,
## které FS ukládá invertované (16x256 B, celý disk MRS), --inv vždy, --noinv nikdy (surová data).
_raw_first8() { od -An -tx1 -N8 "$1" | tr -d ' \n'; }

test_raw_inversion_by_fs() {
    local bin="$TEST_TMPDIR/raw_inv.bin"
    local fsmz="$TEST_TMPDIR/raw_inv_fsmz.dsk"
    "$MZDSK_CREATE" "$fsmz" --preset basic >/dev/null 2>&1 || return 1
    # volná stopa 0 sektor 16: na médiu FFh
    "$MZDSK_RAW" "$fsmz" get "$bin" --track 0 --sector 16 --overwrite >/dev/null 2>&1 || return 1
    assert_eq "$(_raw_first8 "$bin")" "0000000000000000" "FSMZ auto de-inverted" || return 1
    "$MZDSK_RAW" --noinv "$fsmz" get "$bin" --track 0 --sector 16 --overwrite >/dev/null 2>&1 || return 1
    assert_eq "$(_raw_first8 "$bin")" "ffffffffffffffff" "FSMZ --noinv raw" || return 1
    "$MZDSK_RAW" --inv "$fsmz" get "$bin" --track 0 --sector 16 --overwrite >/dev/null 2>&1 || return 1
    assert_eq "$(_raw_first8 "$bin")" "0000000000000000" "FSMZ --inv de-inverted" || return 1
    local out
    out=$("$MZDSK_RAW" --noinv "$fsmz" dump --track 0 --sector 16 2>&1)
    assert_contains "$out" "forced NOT inverted" "FSMZ --noinv label" || return 1

    local mrs="$TEST_TMPDIR/raw_inv_mrs.dsk"
    "$MZDSK_CREATE" "$mrs" --preset mrs >/dev/null 2>&1 || return 1
    "$MZDSK_MRS" -y "$mrs" init >/dev/null 2>&1 || return 1
    # FAT (abs. 4, sektor 1): systémové bloky FFh, na médiu 00h
    "$MZDSK_RAW" "$mrs" get "$bin" --track 4 --sector 1 --overwrite >/dev/null 2>&1 || return 1
    assert_eq "$(_raw_first8 "$bin")" "ffffffffffffffff" "MRS auto de-inverted" || return 1
    "$MZDSK_RAW" --noinv "$mrs" get "$bin" --track 4 --sector 1 --overwrite >/dev/null 2>&1 || return 1
    assert_eq "$(_raw_first8 "$bin")" "0000000000000000" "MRS --noinv raw" || return 1
    out=$("$MZDSK_RAW" "$mrs" dump --track 4 --sector 1 2>&1)
    assert_contains "$out" "512 B, inverted)" "MRS auto label" || return 1

    local cpm="$TEST_TMPDIR/raw_inv_cpm.dsk"
    "$MZDSK_CREATE" "$cpm" --preset cpm-sd >/dev/null 2>&1 || return 1
    out=$("$MZDSK_RAW" "$cpm" dump --track 4 --sector 1 2>&1)
    assert_contains "$out" "512 B, normal)" "CP/M SD data track normal" || return 1
    out=$("$MZDSK_RAW" --inv "$cpm" dump --track 4 --sector 1 2>&1)
    assert_contains "$out" "forced INVERTED" "CP/M SD --inv label" || return 1
}


## put v automatickém režimu zapíše na invertovanou stopu MRS invertovaně: --noinv get vrátí doplněk,
## automatický get původní bajty.
test_raw_put_inverted_roundtrip() {
    local mrs="$TEST_TMPDIR/raw_put_mrs.dsk"
    local src="$TEST_TMPDIR/raw_put_src.bin"
    local bin="$TEST_TMPDIR/raw_put_out.bin"
    "$MZDSK_CREATE" "$mrs" --preset mrs >/dev/null 2>&1 || return 1
    "$MZDSK_MRS" -y "$mrs" init >/dev/null 2>&1 || return 1
    head -c 512 /dev/zero | tr '\000' '\101' > "$src"
    "$MZDSK_RAW" "$mrs" put "$src" --track 20 --sector 1 >/dev/null 2>&1 || return 1
    "$MZDSK_RAW" --noinv "$mrs" get "$bin" --track 20 --sector 1 --overwrite >/dev/null 2>&1 || return 1
    assert_eq "$(_raw_first8 "$bin")" "bebebebebebebebe" "medium holds inverted bytes" || return 1
    "$MZDSK_RAW" "$mrs" get "$bin" --track 20 --sector 1 --overwrite >/dev/null 2>&1 || return 1
    cmp -s "$src" "$bin"
    assert_eq "$?" "0" "auto roundtrip" || return 1
}


## Useknutý obraz: append-tracks a změna velikosti stopy ho nezmění, po repair projdou
test_raw_truncated_image_refused() {
    local dsk="$TEST_TMPDIR/raw_cut.dsk" out sum
    "$MZDSK_CREATE" "$dsk" --format-cpm 40 --sides 2 --overwrite >/dev/null 2>&1 || return 1
    truncate -s -2304 "$dsk"
    sum=$(sha1sum < "$dsk")
    out=$("$MZDSK_RAW" "$dsk" append-tracks 2 9 512 0xE5 2>&1)
    assert_neq "$?" "0" "append must fail" || return 1
    assert_contains "$out" "truncated" "append says why" || return 1
    out=$("$MZDSK_RAW" "$dsk" change-track 5 10 512 0xE5 2>&1)
    assert_neq "$?" "0" "resize must fail" || return 1
    assert_contains "$out" "truncated" "resize says why" || return 1
    assert_eq "$(sha1sum < "$dsk")" "$sum" "file unchanged" || return 1
    "$MZDSK_DSK" "$dsk" repair >/dev/null 2>&1 || return 1
    "$MZDSK_RAW" "$dsk" append-tracks 2 9 512 0xE5 >/dev/null 2>&1
    assert_eq "$?" "0" "append after repair" || return 1
    "$MZDSK_DSK" "$dsk" check >/dev/null 2>&1
    assert_eq "$?" "0" "image is complete" || return 1
}


## get, který skončí chybou, existující soubor ani s --overwrite nezmění (bug 2026-12-17-022)
test_raw_failed_get_keeps_file() {
    local dsk="$TEST_TMPDIR/raw_keep.dsk" out="$TEST_TMPDIR/raw_keep.bin"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 --overwrite >/dev/null 2>&1 || return 1
    printf 'keep' > "$out"
    "$MZDSK_RAW" "$dsk" get "$out" --track 2 --sector 1 --sectors 100000 --overwrite >/dev/null 2>&1
    assert_neq "$?" "0" "reading past the end must fail" || return 1
    assert_eq "$(cat "$out")" "keep" "existing file unchanged" || return 1
}


## Byte offset se počítá od začátku prvního sektoru i přes další sektory, get i put stejně
test_raw_offset_across_sectors() {
    local dsk="$TEST_TMPDIR/raw_span.dsk" all="$TEST_TMPDIR/raw_span.all" out="$TEST_TMPDIR/raw_span.out"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 --overwrite >/dev/null 2>&1 || return 1
    head -c 512 /dev/urandom > "$all"
    "$MZDSK_RAW" "$dsk" put "$all" --track 2 --sector 1 --sectors 2 >/dev/null 2>&1 || return 1
    "$MZDSK_RAW" --overwrite "$dsk" get "$out" --track 2 --sector 1 --sectors 2 --byte-offset 300 >/dev/null 2>&1 || return 1
    assert_eq "$(sha1sum < "$out")" "$(tail -c 212 "$all" | sha1sum)" "get starts at byte 300" || return 1
    printf 'HELLO' > "$out"
    "$MZDSK_RAW" "$dsk" put "$out" --track 2 --sector 1 --sectors 2 --byte-offset 300 --byte-count 5 >/dev/null 2>&1 || return 1
    printf 'HELLO' | dd of="$all" bs=1 seek=300 conv=notrunc 2>/dev/null
    "$MZDSK_RAW" --overwrite "$dsk" get "$out" --track 2 --sector 1 --sectors 2 >/dev/null 2>&1 || return 1
    assert_eq "$(sha1sum < "$out")" "$(sha1sum < "$all")" "put changes only bytes 300 to 304" || return 1
}


## Byte offset za koncem sektoru není co číst ani zapsat a od 65536 nepřeteče na začátek sektoru; get nepřepíše vlastní zdroj
test_raw_offset_and_source_guard() {
    local dsk="$TEST_TMPDIR/raw_guard.dsk" out="$TEST_TMPDIR/raw_guard.bin" sum off rc
    "$MZDSK_CREATE" "$dsk" --format-basic 80 --overwrite >/dev/null 2>&1 || return 1
    printf 'payload' > "$out"
    sum=$(sha1sum < "$dsk")
    for off in 256 65536 65636; do
        "$MZDSK_RAW" --overwrite "$dsk" get "$out" --track 2 --sector 1 --byte-offset $off >/dev/null 2>&1; rc=$?
        assert_eq "$rc/$(cat "$out")" "1/payload" "get --byte-offset $off" || return 1
        "$MZDSK_RAW" "$dsk" put "$out" --track 2 --sector 1 --byte-offset $off >/dev/null 2>&1; rc=$?
        assert_eq "$rc" "1" "put --byte-offset $off" || return 1
    done
    "$MZDSK_RAW" --overwrite "$dsk" get "$TEST_TMPDIR/./raw_guard.dsk" --track 2 --sector 1 >/dev/null 2>&1; rc=$?
    assert_eq "$rc" "1" "raw get into its own image" || return 1
    "$MZDSK_FSMZ" --overwrite "$dsk" get-block 0 "$TEST_TMPDIR/./raw_guard.dsk" >/dev/null 2>&1; rc=$?
    assert_eq "$rc" "1" "fsmz get-block into its own image" || return 1
    "$MZDSK_CPM" --overwrite "$dsk" get-block 0 "$dsk" >/dev/null 2>&1; rc=$?
    assert_neq "$rc" "0" "cpm get-block into its own image" || return 1
    "$MZDSK_MRS" --overwrite "$dsk" get-block 0 "$dsk" >/dev/null 2>&1; rc=$?
    assert_neq "$rc" "0" "mrs get-block into its own image" || return 1
    assert_eq "$(sha1sum < "$dsk")" "$sum" "the image is unchanged" || return 1
}


## get-block a put-block FSMZ a MRS nad diskem s jinou velikostí sektoru skončí chybou a disk nezmění (bug 2026-12-17-013)
test_raw_block_other_sector_size() {
    local cpm="$TEST_TMPDIR/blk_cpm.dsk" bas="$TEST_TMPDIR/blk_bas.dsk" bin="$TEST_TMPDIR/blk.bin" sum rc
    "$MZDSK_CREATE" "$cpm" --format-cpm 80 --sides 2 --overwrite >/dev/null 2>&1 || return 1
    "$MZDSK_CREATE" "$bas" --format-basic 80 --overwrite >/dev/null 2>&1 || return 1
    head -c 512 /dev/zero > "$bin"
    sum=$(sha1sum < "$cpm")
    "$MZDSK_FSMZ" "$cpm" get-block 16 "$bin.out" --overwrite >/dev/null 2>&1; rc=$?
    assert_eq "$rc" "1" "fsmz get-block reports an error" || return 1
    [ ! -e "$bin.out" ] || { echo "    failed get-block created a file"; return 1; }
    echo "precious" > "$bin.out"
    "$MZDSK_FSMZ" --overwrite "$cpm" get-block 16 "$bin.out" >/dev/null 2>&1; rc=$?
    assert_eq "$rc/$(cat "$bin.out")" "1/precious" "failed fsmz get-block keeps the file" || return 1
    "$MZDSK_CPM" --overwrite "$cpm" get-block 60000 "$bin.out" >/dev/null 2>&1; rc=$?
    assert_eq "$rc/$(cat "$bin.out")" "1/precious" "failed cpm get-block keeps the file" || return 1
    ## byte offset za koncem sektoru: není co zapsat, soubor se nesmí vyprázdnit
    "$MZDSK_RAW" --overwrite "$cpm" get "$bin.out" --track 1 --sector 1 --byte-offset 400 >/dev/null 2>&1; rc=$?
    assert_eq "$rc/$(cat "$bin.out")" "1/precious" "empty raw get keeps the file" || return 1
    "$MZDSK_FSMZ" "$cpm" dump-block 16 >/dev/null 2>&1; rc=$?
    assert_eq "$rc" "1" "fsmz dump-block reports an error" || return 1
    "$MZDSK_FSMZ" -y "$cpm" put-block 16 "$bin" >/dev/null 2>&1; rc=$?
    assert_eq "$rc" "1" "fsmz put-block reports an error" || return 1
    assert_eq "$(sha1sum < "$cpm")" "$sum" "CP/M disk unchanged" || return 1
    sum=$(sha1sum < "$bas")
    "$MZDSK_MRS" -y "$bas" put-block 10 "$bin" >/dev/null 2>&1; rc=$?
    assert_neq "$rc" "0" "mrs put-block reports an error" || return 1
    assert_eq "$(sha1sum < "$bas")" "$sum" "BASIC disk unchanged" || return 1
}


# --- Spuštění ---
run_test test_raw_failed_get_keeps_file
run_test test_raw_offset_and_source_guard
run_test test_raw_block_other_sector_size
run_test test_raw_mixed_sector_sizes
run_test test_raw_dump_sector
run_test test_raw_get_put_sector
run_test test_raw_get_put_block
run_test test_raw_put_file_offset_beyond_eof
run_test test_raw_put_file_offset_at_eof
run_test test_raw_put_file_offset_valid
run_test test_raw_track_out_of_range
run_test test_raw_block_origin_out_of_range
run_test test_raw_track_valid_high_abs
run_test test_raw_no_duplicate_error_message
run_test test_raw_get_refuses_existing_output_without_overwrite
run_test test_raw_get_overwrite_flag_allows_replace
run_test test_raw_get_overwrite_after_subcmd
run_test test_raw_get_file_offset_embed_mode
run_test test_raw_get_new_file_succeeds
run_test test_raw_dump_unaffected_by_existing_file
run_test test_raw_inversion_by_fs
run_test test_raw_put_inverted_roundtrip
run_test test_raw_truncated_image_refused
run_test test_raw_offset_across_sectors

test_summary
