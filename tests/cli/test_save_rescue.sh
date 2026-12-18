#!/bin/bash
# CLI testy: uložení DSK obrazu přes obnovovací kopii (bug 009).
#
# Úspěšná zápisová operace každého nástroje nesmí nechat vedle obrazu
# soubor *.rescue-*; mzdsk-dsk repair musí zkrátit delší soubor na délku
# obrazu; mzdsk-create musí projít do nového souboru i přepsat existující
# (obraz staví v paměti a ukládá přes obnovovací kopii).
#
# Pozn.: simulace selhání uložení (obnovovací kopie zůstane na disku)
# v CLI testech přes háček nejde - distribuční build nečte
# generic_driver_test_save_fault(). Skutečné selhání se proto vyvolá souborem
# bez práva zápisu (test_raw_put_readonly_reports_rescue); selhání v jednotlivých
# fázích pokrývají knihovní testy (tests/libs/test_mzdsk_global.c).

source "$(dirname "$0")/helpers.sh"

echo "=== $0 ==="

## Spočítá obnovovací kopie v adresáři testu.
count_rescue() {
    find "$TEST_TMPDIR" -maxdepth 1 -name '*.rescue-*' | wc -l | tr -d ' '
}

## Smaže všechny soubory z předchozího testu.
clean_tmp() {
    find "$TEST_TMPDIR" -maxdepth 1 -type f -delete
}


test_create_new_file_no_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/new.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 --sides 2 >/dev/null 2>&1
    assert_eq "$?" "0" "create into a new file should succeed" || return 1
    assert_file_exists "$dsk" "new image" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after create" || return 1
}

test_create_overwrite_no_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/over.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 --sides 2 >/dev/null 2>&1 || return 1
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 --sides 2 --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "create --overwrite should succeed" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after overwrite" || return 1
}

## --format-mrs ukládá přes mzdsk_disc_save() - nový soubor i přepis existujícího.
test_create_format_mrs_no_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/mrs.dsk"
    "$MZDSK_CREATE" "$dsk" --format-mrs 80 >/dev/null 2>&1
    assert_eq "$?" "0" "create --format-mrs into a new file should succeed" || return 1
    assert_file_exists "$dsk" "new MRS image" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after create --format-mrs" || return 1
    "$MZDSK_MRS" "$dsk" info >/dev/null 2>&1
    assert_eq "$?" "0" "created MRS image is readable" || return 1
}

test_create_format_mrs_overwrite_no_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/mrso.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 --sides 2 >/dev/null 2>&1 || return 1
    "$MZDSK_CREATE" "$dsk" --format-mrs 80 --overwrite >/dev/null 2>&1
    assert_eq "$?" "0" "create --format-mrs --overwrite should succeed" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after MRS overwrite" || return 1
    "$MZDSK_MRS" "$dsk" info >/dev/null 2>&1
    assert_eq "$?" "0" "overwritten MRS image is readable" || return 1
}

test_fsmz_put_no_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/f.dsk" mzf="$TEST_TMPDIR/a.mzf"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 --sides 2 >/dev/null 2>&1 || return 1
    make_mzf "$mzf" "A" 100
    "$MZDSK_FSMZ" "$dsk" put "$mzf" >/dev/null 2>&1
    assert_eq "$?" "0" "fsmz put should succeed" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after fsmz put" || return 1
}

test_cpm_put_no_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/c.dsk" data="$TEST_TMPDIR/A.COM"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 --sides 2 >/dev/null 2>&1 || return 1
    dd if=/dev/urandom of="$data" bs=256 count=1 2>/dev/null
    "$MZDSK_CPM" "$dsk" put "$data" "A.COM" >/dev/null 2>&1
    assert_eq "$?" "0" "cpm put should succeed" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after cpm put" || return 1
}

test_mrs_init_no_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/m.dsk"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 --sides 2 >/dev/null 2>&1 || return 1
    "$MZDSK_MRS" -y "$dsk" init >/dev/null 2>&1
    assert_eq "$?" "0" "mrs init should succeed" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after mrs init" || return 1
}

test_raw_put_no_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/r.dsk" sec="$TEST_TMPDIR/s.bin"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 --sides 2 >/dev/null 2>&1 || return 1
    "$MZDSK_RAW" "$dsk" get "$sec" --track 2 --sector 1 >/dev/null 2>&1 || return 1
    "$MZDSK_RAW" "$dsk" put "$sec" --track 2 --sector 1 >/dev/null 2>&1
    assert_eq "$?" "0" "raw put should succeed" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after raw put" || return 1
}

test_dsk_edit_header_no_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/d.dsk"
    "$MZDSK_CREATE" "$dsk" --format-basic 80 --sides 2 >/dev/null 2>&1 || return 1
    "$MZDSK_DSK" "$dsk" edit-header --creator "TEST" >/dev/null 2>&1
    assert_eq "$?" "0" "dsk edit-header should succeed" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after dsk edit-header" || return 1
}

test_dsk_repair_truncates_file() {
    clean_tmp
    local dsk="$TEST_TMPDIR/t.dsk" before after
    "$MZDSK_CREATE" "$dsk" --format-basic 80 --sides 2 >/dev/null 2>&1 || return 1
    before=$(stat -c%s "$dsk")
    dd if=/dev/urandom bs=1024 count=10 >> "$dsk" 2>/dev/null || return 1
    assert_eq "$(stat -c%s "$dsk")" "$((before + 10240))" "fixture has trailing data" || return 1
    "$MZDSK_DSK" "$dsk" repair >/dev/null 2>&1
    assert_eq "$?" "0" "dsk repair should succeed" || return 1
    after=$(stat -c%s "$dsk")
    assert_eq "$after" "$before" "repair must truncate the file to the image length" || return 1
    assert_eq "$(count_rescue)" "0" "no rescue copy after dsk repair" || return 1
}


## Uložení do souboru bez práva zápisu: nástroj skončí nenulovým kódem, vypíše
## detail i cestu obnovovací kopie a kopie na disku opravdu zůstane (úplná).
## Přeskočí se jen tehdy, když nástroj uspěl (zápis do souboru jen pro čtení
## prošel - běh jako superuživatel nebo souborový systém bez práv).
test_raw_put_readonly_reports_rescue() {
    clean_tmp
    local dsk="$TEST_TMPDIR/ro.dsk" sec="$TEST_TMPDIR/s.bin" err rc
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 --sides 2 >/dev/null 2>&1 || return 1
    "$MZDSK_RAW" "$dsk" get "$sec" --track 2 --sector 1 >/dev/null 2>&1 || return 1
    chmod a-w "$dsk"
    err=$("$MZDSK_RAW" "$dsk" put "$sec" --track 2 --sector 1 2>&1 >/dev/null)
    rc=$?
    chmod u+w "$dsk"
    if [ "$rc" = "0" ]; then
        echo "SKIP: write to a read-only file succeeded (running as superuser?)"
        return 0
    fi
    assert_contains "$err" "Could not save DSK file" "error text" || return 1
    assert_contains "$err" "A complete copy of the modified image was saved to:" "rescue line" || return 1
    assert_eq "$(count_rescue)" "1" "one rescue copy stays on disk" || return 1
    local resc
    resc=$(find "$TEST_TMPDIR" -maxdepth 1 -name "*.rescue-*")
    assert_eq "$(stat -c%s "$resc")" "$(stat -c%s "$dsk")" "rescue copy is complete" || return 1
}

## Cíl, do kterého nejde psát, odmítne mzdsk-create hned a nenechá vedle něj kopii nového disku
test_create_refused_target_no_rescue() {
    clean_tmp
    local ro="$TEST_TMPDIR/cro.dsk" rc
    mkdir -p "$TEST_TMPDIR/adir.dsk"
    "$MZDSK_CREATE" "$TEST_TMPDIR/adir.dsk" --format-basic 80 --overwrite >/dev/null 2>&1
    assert_eq "$?" "1" "a directory is refused" || return 1
    rmdir "$TEST_TMPDIR/adir.dsk" || return 1
    echo keep > "$ro"
    chmod a-w "$ro"
    "$MZDSK_CREATE" "$ro" --format-basic 80 --overwrite >/dev/null 2>&1; rc=$?
    chmod u+w "$ro"
    if [ "$rc" != "0" ]; then
        assert_eq "$(cat "$ro")" "keep" "read-only file unchanged" || return 1
    else
        echo "SKIP: write to a read-only file succeeded (running as superuser?)"
    fi
    assert_eq "$(count_rescue)" "0" "no rescue copy" || return 1
}

## get --all s přepisem ani boot get nepřepíšou obraz, ze kterého čtou; boot get nepřepíše cizí soubor bez --overwrite
test_export_keeps_source_image() {
    clean_tmp
    local d="$TEST_TMPDIR/src" body="$TEST_TMPDIR/body.bin" mzf="$TEST_TMPDIR/a.mzf" dsk sum
    rm -rf "$d"; mkdir "$d"
    head -c 512 /dev/zero > "$body"

    dsk="$d/DISK.DSK"
    "$MZDSK_CREATE" "$dsk" --format-cpm 80 >/dev/null 2>&1 || return 1
    "$MZDSK_CPM" "$dsk" put "$body" DISK.DSK >/dev/null 2>&1 || return 1
    sum=$(sha1sum < "$dsk")
    "$MZDSK_CPM" "$dsk" get --all "$d" --on-duplicate overwrite >/dev/null 2>&1
    assert_eq "$?" "1" "cpm get --all over its own image" || return 1
    assert_eq "$(sha1sum < "$dsk")" "$sum" "CP/M image unchanged" || return 1

    rm -f "$dsk"
    "$MZDSK_CREATE" "$dsk" --format-mrs 80 >/dev/null 2>&1 || return 1
    "$MZDSK_MRS" "$dsk" put "$body" DISK.DSK >/dev/null 2>&1 || return 1
    sum=$(sha1sum < "$dsk")
    "$MZDSK_MRS" "$dsk" get --all "$d" --on-duplicate overwrite >/dev/null 2>&1
    assert_eq "$?" "1" "mrs get --all over its own image" || return 1
    assert_eq "$(sha1sum < "$dsk")" "$sum" "MRS image unchanged" || return 1

    dsk="$d/A.mzf"
    make_mzf "$mzf" "A" 512
    "$MZDSK_CREATE" "$dsk" --format-basic 80 >/dev/null 2>&1 || return 1
    "$MZDSK_FSMZ" "$dsk" put "$mzf" >/dev/null 2>&1 || return 1
    printf '\x03' | dd of="$mzf" bs=1 conv=notrunc 2>/dev/null
    "$MZDSK_FSMZ" "$dsk" boot put "$mzf" >/dev/null 2>&1 || return 1
    sum=$(sha1sum < "$dsk")
    "$MZDSK_FSMZ" "$dsk" get --all "$d" --on-duplicate overwrite >/dev/null 2>&1
    assert_eq "$?" "1" "fsmz get --all over its own image" || return 1
    "$MZDSK_FSMZ" --overwrite "$dsk" boot get "$dsk" >/dev/null 2>&1
    assert_eq "$?" "1" "boot get over its own image" || return 1
    assert_eq "$(sha1sum < "$dsk")" "$sum" "FSMZ image unchanged" || return 1
    echo keep > "$d/b.mzf"
    "$MZDSK_FSMZ" "$dsk" boot get "$d/b.mzf" >/dev/null 2>&1
    assert_eq "$?/$(cat "$d/b.mzf")" "1/keep" "boot get needs --overwrite" || return 1
    "$MZDSK_FSMZ" --overwrite "$dsk" boot get "$d/b.mzf" >/dev/null 2>&1
    assert_eq "$?/$(stat -c %s "$d/b.mzf")" "0/640" "boot get --overwrite" || return 1
    rm -rf "$d"
}

## Plný svazek (Linux: /dev/full) se u malého souboru ohlásí až při zavření; nástroj nesmí tvrdit úspěch
## (bug 2026-12-17-028). Kde /dev/full není (Windows, macOS), test nemá co zkoušet.
test_full_device_is_an_error() {
    clean_tmp
    if [ "$(uname -s)" != "Linux" ]; then
        echo "SKIP: /dev/full is available on Linux only"
        return 0
    fi
    local src="$TEST_TMPDIR/small.bin" cpm="$TEST_TMPDIR/cpm.dsk" mrs="$TEST_TMPDIR/mrs.dsk" fsmz="$TEST_TMPDIR/fsmz.dsk"
    head -c 300 /dev/zero > "$src"
    "$MZDSK_CREATE" "$cpm" --format-cpm 80 --sides 2 >/dev/null 2>&1 || return 1
    "$MZDSK_CREATE" "$mrs" --format-mrs 80 >/dev/null 2>&1 || return 1
    "$MZDSK_CREATE" "$fsmz" --format-basic 80 --sides 2 >/dev/null 2>&1 || return 1
    "$MZDSK_CPM" "$cpm" put "$src" SMALL.BIN >/dev/null 2>&1 || return 1
    "$MZDSK_MRS" "$mrs" put "$src" SMALL.BIN >/dev/null 2>&1 || return 1

    ## Příkaz musí skončit chybou a větou o zápisu.
    full() {
        local what="$1" err rc
        shift
        err=$("$@" 2>&1 >/dev/null)
        rc=$?
        [ "$rc" != "0" ] || { echo "    $what: reported success"; return 1; }
        case "$err" in *rror*) ;; *) echo "    $what: no error message"; return 1 ;; esac
    }
    full "cpm get" "$MZDSK_CPM" --overwrite "$cpm" get SMALL.BIN /dev/full || return 1
    full "cpm get --mzf" "$MZDSK_CPM" --overwrite "$cpm" get --mzf SMALL.BIN /dev/full || return 1
    full "cpm get-block" "$MZDSK_CPM" --overwrite "$cpm" get-block 0 /dev/full 256 || return 1
    full "mrs get" "$MZDSK_MRS" --overwrite "$mrs" get SMALL.BIN /dev/full || return 1
    full "mrs get-block" "$MZDSK_MRS" --overwrite "$mrs" get-block 36 /dev/full 256 || return 1
    full "fsmz get-block" "$MZDSK_FSMZ" --overwrite "$fsmz" get-block 0 /dev/full 256 || return 1
    full "raw get" "$MZDSK_RAW" --overwrite "$fsmz" get /dev/full --track 0 --sector 1 || return 1
    full "create" "$MZDSK_CREATE" /dev/full --format-basic 80 --overwrite || return 1
}

run_test test_create_new_file_no_rescue
run_test test_full_device_is_an_error
run_test test_create_overwrite_no_rescue
run_test test_create_format_mrs_no_rescue
run_test test_create_format_mrs_overwrite_no_rescue
run_test test_fsmz_put_no_rescue
run_test test_cpm_put_no_rescue
run_test test_mrs_init_no_rescue
run_test test_raw_put_no_rescue
run_test test_dsk_edit_header_no_rescue
run_test test_dsk_repair_truncates_file
run_test test_raw_put_readonly_reports_rescue
run_test test_create_refused_target_no_rescue
run_test test_export_keeps_source_image

test_summary
