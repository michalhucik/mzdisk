/**
 * @file test_app_frame.c
 * @brief Testy čisté logiky rámu aplikace (app_frame.c) - navigace, rozlišení panelu,
 *        rozdělení cesty, počet řádků nedávných souborů, klíče souborových dialogů panelů (M7 D6).
 *
 * Kompiluje jen app_frame.c, bez ImGui a SDL3.
 */

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "test_framework.h"

#include "app_frame.h"
#include "config.h"
#include "disk_session.h"


/** @brief Navigace má 7 položek v pořadí, bez Geometry Edit (sloučená do Geometry, D4). */
static int test_frame_nav_without_geometry_edit ( void )
{
    const st_MZDISK_NAV_ITEM *items = NULL;
    static const int tabs[7] = { MZDISK_TAB_INFO, MZDISK_TAB_GEOMETRY, MZDISK_TAB_BOOT_SECTOR,
                                 MZDISK_TAB_BLOCK_MAP, MZDISK_TAB_HEXDUMP, MZDISK_TAB_FS_DIR,
                                 MZDISK_TAB_FS_MAINT };
    static const int groups[7] = { 0, 0, 0, 1, 1, 2, 2 };
    static const char *labels[7] = { "Info", "Geometry", "Boot Sector",
                                     "Block Map", "Hexdump", "Directory", "Maintenance" };
    TEST_ASSERT_EQ_INT ( mzdisk_frame_nav_items ( &items ), 7 );
    TEST_ASSERT_NOT_NULL ( items );
    for ( int i = 0; i < 7; i++ ) {
        TEST_ASSERT ( items[i].tab != MZDISK_TAB_GEOMETRY_EDIT, "no Geometry Edit item" );
        TEST_ASSERT_EQ_INT ( items[i].tab, tabs[i] );
        TEST_ASSERT_EQ_INT ( items[i].group, groups[i] );
        TEST_ASSERT_EQ_STR ( items[i].label, labels[i] );
        TEST_ASSERT_NOT_NULL ( items[i].icon );
    }
    return 0;
}


/** @brief Dostupnost záložek podle přítomnosti FS panelů. */
static int test_frame_tab_available ( void )
{
    for ( int t = 0; t < MZDISK_TAB_COUNT; t++ ) {
        if ( t == MZDISK_TAB_GEOMETRY_EDIT ) continue;
        bool fs = ( t == MZDISK_TAB_FS_DIR || t == MZDISK_TAB_FS_MAINT );
        TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available ( t, true ), 1 );
        TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available ( t, false ), fs ? 0 : 1 );
    }
    /* Geometry Edit už není samostatný panel (jen alias Geometry) */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available ( MZDISK_TAB_GEOMETRY_EDIT, true ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available ( MZDISK_TAB_GEOMETRY_EDIT, false ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available ( -1, true ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available ( MZDISK_TAB_COUNT, true ), 0 );
    return 0;
}


/** @brief Rozlišení požadované záložky na platnou. */
static int test_frame_resolve_tab ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab ( MZDISK_TAB_FS_DIR, false ), MZDISK_TAB_INFO );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab ( MZDISK_TAB_FS_DIR, true ), MZDISK_TAB_FS_DIR );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab ( MZDISK_TAB_HEXDUMP, false ), MZDISK_TAB_HEXDUMP );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab ( -1, true ), MZDISK_TAB_INFO );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab ( 99, true ), MZDISK_TAB_INFO );
    return 0;
}


/** @brief Geometry Edit (např. active_tab ze starší session) se rozliší na Geometry, s FS i bez. */
static int test_frame_resolve_geometry_edit_alias ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab ( MZDISK_TAB_GEOMETRY_EDIT, true ), MZDISK_TAB_GEOMETRY );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab ( MZDISK_TAB_GEOMETRY_EDIT, false ), MZDISK_TAB_GEOMETRY );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab ( MZDISK_TAB_GEOMETRY, false ), MZDISK_TAB_GEOMETRY );
    return 0;
}


/** @brief Číslice 1..7 podle pořadí navigace (Ctrl+5 Hexdump, Ctrl+6 Directory, Ctrl+7 Maintenance), 8 už nic. */
static int test_frame_digit_1_to_7 ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 1 ), MZDISK_TAB_INFO );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 2 ), MZDISK_TAB_GEOMETRY );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 3 ), MZDISK_TAB_BOOT_SECTOR );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 4 ), MZDISK_TAB_BLOCK_MAP );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 5 ), MZDISK_TAB_HEXDUMP );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 6 ), MZDISK_TAB_FS_DIR );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 7 ), MZDISK_TAB_FS_MAINT );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 8 ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 0 ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit ( 9 ), -1 );
    return 0;
}


/** @brief Šířka navigace: max(200, nejširší popisek + 60). */
static int test_frame_nav_width ( void )
{
    const float a[2] = { 120.0f, 145.0f };
    const float b[2] = { 80.0f, 100.0f };
    TEST_ASSERT ( mzdisk_frame_nav_width ( a, 2 ) == 205.0f, "width 205" );
    TEST_ASSERT ( mzdisk_frame_nav_width ( b, 2 ) == 200.0f, "width 200" );
    TEST_ASSERT ( mzdisk_frame_nav_width ( NULL, 0 ) == 200.0f, "width empty" );
    return 0;
}


/** @brief Rozdělení cesty s lomítky. */
static int test_frame_split_path_unix ( void )
{
    char dir[64];
    const char *base = mzdisk_frame_split_path ( "C:/mz800/disks/cpmsd.dsk", dir, sizeof ( dir ) );
    TEST_ASSERT_EQ_STR ( base, "cpmsd.dsk" );
    TEST_ASSERT_EQ_STR ( dir, "C:/mz800/disks" );
    return 0;
}


/** @brief Rozdělení cesty se zpětnými lomítky. */
static int test_frame_split_path_backslash ( void )
{
    char dir[64];
    const char *base = mzdisk_frame_split_path ( "D:\\a\\b.dsk", dir, sizeof ( dir ) );
    TEST_ASSERT_EQ_STR ( base, "b.dsk" );
    TEST_ASSERT_EQ_STR ( dir, "D:\\a" );
    return 0;
}


/** @brief Cesta bez adresáře. */
static int test_frame_split_path_no_dir ( void )
{
    char dir[64];
    strcpy ( dir, "xx" );
    const char *base = mzdisk_frame_split_path ( "b.dsk", dir, sizeof ( dir ) );
    TEST_ASSERT_EQ_STR ( base, "b.dsk" );
    TEST_ASSERT_EQ_STR ( dir, "" );
    return 0;
}


/** @brief Zkrácení adresáře na velikost bufferu. */
static int test_frame_split_path_truncates_dir ( void )
{
    char dir[8];
    const char *base = mzdisk_frame_split_path ( "C:/mz800/disks/cpmsd.dsk", dir, sizeof ( dir ) );
    TEST_ASSERT_EQ_STR ( base, "cpmsd.dsk" );
    TEST_ASSERT_EQ_INT ( (int) strlen ( dir ), 7 );
    TEST_ASSERT_EQ_STR ( dir, "C:/mz80" );
    return 0;
}


/** @brief NULL cesta a NULL dir. */
static int test_frame_split_path_null ( void )
{
    char dir[8] = "xx";
    const char *base = mzdisk_frame_split_path ( NULL, dir, sizeof ( dir ) );
    TEST_ASSERT_EQ_STR ( base, "" );
    TEST_ASSERT_EQ_STR ( dir, "" );
    base = mzdisk_frame_split_path ( "a/b.dsk", NULL, 0 );
    TEST_ASSERT_EQ_STR ( base, "b.dsk" );
    return 0;
}


/** @brief Počet řádků nedávných souborů (max 6). */
static int test_frame_recent_rows ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_frame_recent_rows ( 0 ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_recent_rows ( 3 ), 3 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_recent_rows ( 6 ), 6 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_recent_rows ( 10 ), 6 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_recent_rows ( -1 ), 0 );
    return 0;
}


/**
 * @brief Rozvržení prázdného stavu: vše se vejde, odsazení i seznam beze změny.
 *
 * Okno 800, výchozí odsazení 144, okraj 16, ostatní obsah 300, řádek 32, 6 řádků.
 */
static int test_empty_fit_all_fits ( void )
{
    float top = -1.0f, list = -1.0f;
    mzdisk_frame_empty_fit ( 800.0f, 144.0f, 16.0f, 300.0f, 32.0f, 6, &top, &list );
    TEST_ASSERT ( top == 144.0f, "top unchanged" );
    TEST_ASSERT ( list == 192.0f, "list = rows * row_h" );
    return 0;
}


/** @brief Místo stačí po zmenšení odsazení: seznam celý, odsazení mezi okrajem a výchozí hodnotou. */
static int test_empty_fit_top_shrinks ( void )
{
    float top = -1.0f, list = -1.0f;
    mzdisk_frame_empty_fit ( 600.0f, 144.0f, 16.0f, 300.0f, 32.0f, 6, &top, &list );
    TEST_ASSERT ( list == 192.0f, "list is full" );
    TEST_ASSERT ( top >= 16.0f && top < 144.0f, "top shrank but not below pad" );
    return 0;
}


/** @brief Ani s nejmenším odsazením se nevejde: odsazení = okraj, seznam = zbytek (posuvník). */
static int test_empty_fit_scrolls ( void )
{
    float top = -1.0f, list = -1.0f;
    mzdisk_frame_empty_fit ( 400.0f, 144.0f, 16.0f, 300.0f, 32.0f, 6, &top, &list );
    TEST_ASSERT ( top == 16.0f, "top = pad" );
    TEST_ASSERT ( list == 68.0f, "list = remainder" );
    TEST_ASSERT ( list < 192.0f, "list is smaller than all rows" );
    return 0;
}


/** @brief Zbytek je menší než dva řádky: seznam má aspoň 2 řádky. */
static int test_empty_fit_min_two_rows ( void )
{
    float top = -1.0f, list = -1.0f;
    mzdisk_frame_empty_fit ( 350.0f, 144.0f, 16.0f, 300.0f, 32.0f, 6, &top, &list );
    TEST_ASSERT ( top == 16.0f, "top = pad" );
    TEST_ASSERT ( list == 64.0f, "list = 2 rows" );
    return 0;
}


/** @brief Jeden řádek v malém okně: seznam má jen ten jeden řádek. */
static int test_empty_fit_one_row ( void )
{
    float top = -1.0f, list = -1.0f;
    mzdisk_frame_empty_fit ( 300.0f, 144.0f, 16.0f, 300.0f, 32.0f, 1, &top, &list );
    TEST_ASSERT ( list == 32.0f, "list = 1 row" );
    TEST_ASSERT ( top == 16.0f, "top = pad" );
    return 0;
}


/** @brief Bez řádků: seznam 0, odsazení podle místa. */
static int test_empty_fit_no_rows ( void )
{
    float top = -1.0f, list = -1.0f;
    mzdisk_frame_empty_fit ( 800.0f, 144.0f, 16.0f, 300.0f, 32.0f, 0, &top, &list );
    TEST_ASSERT ( list == 0.0f, "list 0" );
    TEST_ASSERT ( top == 144.0f, "top unchanged when it fits" );
    mzdisk_frame_empty_fit ( 330.0f, 144.0f, 16.0f, 300.0f, 32.0f, 0, &top, &list );
    TEST_ASSERT ( list == 0.0f, "list 0 in a small window" );
    TEST_ASSERT ( top == 16.0f, "top shrinks to pad" );
    return 0;
}


/** @brief Popisky skupin navigace. */
static int test_frame_group_label ( void )
{
    TEST_ASSERT_EQ_STR ( mzdisk_frame_group_label ( MZDISK_NAV_GROUP_DISK ), "Disk" );
    TEST_ASSERT_EQ_STR ( mzdisk_frame_group_label ( MZDISK_NAV_GROUP_DATA ), "Data" );
    TEST_ASSERT_EQ_STR ( mzdisk_frame_group_label ( MZDISK_NAV_GROUP_FS ), "Filesystem" );
    TEST_ASSERT_EQ_STR ( mzdisk_frame_group_label ( 99 ), "" );
    return 0;
}


/**
 * @brief Akord klávesové zkratky: Ctrl bez Alt; Ctrl+Alt (AltGr na Windows)
 *        ani samotný Alt zkratkou nejsou.
 */
static int test_frame_is_shortcut_chord ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_frame_is_shortcut_chord ( false, false ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_is_shortcut_chord ( true, false ), 1 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_is_shortcut_chord ( true, true ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_is_shortcut_chord ( false, true ), 0 );
    return 0;
}


/**
 * @brief Textový vstup SDL pro editaci Hexdumpu (bug 2026-12-10-002): zapnout na okně s fokusem,
 *        přestěhovat se s fokusem, vypnout po konci editace, ale ne pod aktivním InputText ImGui.
 */
static int test_frame_text_input_action ( void )
{
    /* chce, fokus bez textového vstupu -> zapnout */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_text_input_action ( true, true, false, false, false, false ),
                         MZDISK_FRAME_TEXT_INPUT_START );
    /* chce, už běží na okně s fokusem (naše nebo backendu) -> nic */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_text_input_action ( true, true, true, true, true, false ),
                         MZDISK_FRAME_TEXT_INPUT_KEEP );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_text_input_action ( true, true, true, false, false, true ),
                         MZDISK_FRAME_TEXT_INPUT_KEEP );
    /* chce, ale náš vstup běží na okně bez fokusu -> vypnout (příští snímek zapne na novém) */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_text_input_action ( true, true, false, true, false, false ),
                         MZDISK_FRAME_TEXT_INPUT_STOP );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_text_input_action ( true, false, false, true, false, false ),
                         MZDISK_FRAME_TEXT_INPUT_STOP );
    /* chce, žádné okno nemá fokus -> nic */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_text_input_action ( true, false, false, false, false, false ),
                         MZDISK_FRAME_TEXT_INPUT_KEEP );
    /* nechce: náš vstup vypnout, pokud ho nepotřebuje InputText ImGui */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_text_input_action ( false, true, true, true, true, false ),
                         MZDISK_FRAME_TEXT_INPUT_STOP );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_text_input_action ( false, true, true, true, true, true ),
                         MZDISK_FRAME_TEXT_INPUT_KEEP );
    /* nechce a vstup nezapnul rám (backend InputText) -> nesahat */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_text_input_action ( false, true, true, false, false, false ),
                         MZDISK_FRAME_TEXT_INPUT_KEEP );
    return 0;
}


/**
 * @brief Druh obsahu stavového řádku: bez disku jen selhání operace přebije
 *        "No disk loaded", s diskem výsledek poslední operace (nálezy
 *        LAST_OP_WARN jen s diskem jako MZDISK_FRAME_STATUS_OP_WARN).
 */
static int test_frame_status_kind ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( false, LAST_OP_NONE ), MZDISK_FRAME_STATUS_NO_DISK );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( false, LAST_OP_OK ), MZDISK_FRAME_STATUS_NO_DISK );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( false, LAST_OP_FAILED ), MZDISK_FRAME_STATUS_OP_FAILED );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( false, LAST_OP_WARN ), MZDISK_FRAME_STATUS_NO_DISK );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( false, 99 ), MZDISK_FRAME_STATUS_NO_DISK );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( true, LAST_OP_NONE ), MZDISK_FRAME_STATUS_IDLE );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( true, LAST_OP_OK ), MZDISK_FRAME_STATUS_OP_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( true, LAST_OP_FAILED ), MZDISK_FRAME_STATUS_OP_FAILED );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( true, LAST_OP_WARN ), MZDISK_FRAME_STATUS_OP_WARN );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_status_kind ( true, 99 ), MZDISK_FRAME_STATUS_IDLE );
    return 0;
}


/**
 * @brief Velikost v KB zaokrouhlená na nejbližší celé KB (K19, jedna funkce pro kartu, Info a Create).
 */
static int test_frame_size_kb ( void )
{
    TEST_ASSERT_EQ_UINT ( mzdisk_frame_size_kb ( 736768 ), 720 ); /* cpmsd: 719,5 KB */
    TEST_ASSERT_EQ_UINT ( mzdisk_frame_size_kb ( 512 ), 1 );
    TEST_ASSERT_EQ_UINT ( mzdisk_frame_size_kb ( 511 ), 0 );
    TEST_ASSERT_EQ_UINT ( mzdisk_frame_size_kb ( 0 ), 0 );
    TEST_ASSERT_EQ_UINT ( mzdisk_frame_size_kb ( 1024 ), 1 );
    return 0;
}


/** @brief Panely, které během úlohy session čtou disk (místo obsahu pruh upozornění). */
static int test_frame_tab_reads_disk ( void )
{
    TEST_ASSERT ( mzdisk_frame_tab_reads_disk ( MZDISK_TAB_HEXDUMP ), "hexdump" );
    TEST_ASSERT ( mzdisk_frame_tab_reads_disk ( MZDISK_TAB_BLOCK_MAP ), "block map" );
    TEST_ASSERT ( mzdisk_frame_tab_reads_disk ( MZDISK_TAB_BOOT_SECTOR ), "boot" );
    /* sloučená Geometry disk při kreslení nečte (data z načtení); Geometry Edit se kreslí jako Geometry */
    TEST_ASSERT ( !mzdisk_frame_tab_reads_disk ( MZDISK_TAB_GEOMETRY_EDIT ), "geometry edit" );
    TEST_ASSERT ( !mzdisk_frame_tab_reads_disk ( MZDISK_TAB_INFO ), "info" );
    TEST_ASSERT ( !mzdisk_frame_tab_reads_disk ( MZDISK_TAB_GEOMETRY ), "geometry" );
    TEST_ASSERT ( !mzdisk_frame_tab_reads_disk ( MZDISK_TAB_FS_DIR ), "dir" );
    TEST_ASSERT ( !mzdisk_frame_tab_reads_disk ( MZDISK_TAB_FS_MAINT ), "maint" );
    TEST_ASSERT ( !mzdisk_frame_tab_reads_disk ( -1 ), "out of range" );
    TEST_ASSERT ( !mzdisk_frame_tab_reads_disk ( MZDISK_TAB_COUNT ), "out of range" );
    return 0;
}



/** @brief Pohledy obnovované po zápisu (views_frame): Info, Block Map, Boot Sector, Hexdump. */
static int test_frame_tab_is_view ( void )
{
    TEST_ASSERT ( mzdisk_frame_tab_is_view ( MZDISK_TAB_INFO ), "info" );
    TEST_ASSERT ( mzdisk_frame_tab_is_view ( MZDISK_TAB_BLOCK_MAP ), "block map" );
    TEST_ASSERT ( mzdisk_frame_tab_is_view ( MZDISK_TAB_BOOT_SECTOR ), "boot" );
    TEST_ASSERT ( mzdisk_frame_tab_is_view ( MZDISK_TAB_HEXDUMP ), "hexdump" );
    TEST_ASSERT ( !mzdisk_frame_tab_is_view ( MZDISK_TAB_GEOMETRY ), "geometry" );
    TEST_ASSERT ( !mzdisk_frame_tab_is_view ( MZDISK_TAB_GEOMETRY_EDIT ), "geometry edit" );
    TEST_ASSERT ( !mzdisk_frame_tab_is_view ( MZDISK_TAB_FS_DIR ), "dir" );
    TEST_ASSERT ( !mzdisk_frame_tab_is_view ( MZDISK_TAB_FS_MAINT ), "maint" );
    TEST_ASSERT ( !mzdisk_frame_tab_is_view ( -1 ), "out of range" );
    TEST_ASSERT ( !mzdisk_frame_tab_is_view ( MZDISK_TAB_COUNT ), "out of range" );
    return 0;
}


/** @brief M7 D6: klíč souborového dialogu panelu "<P>Dlg-<id>" patří jen session se stejným id. */
static int test_frame_dialog_key_is_panel ( void )
{
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "BootGetDlg-7", 7 ), "BootGet" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "CpmPutMzfDlg-7", 7 ), "CpmPutMzf" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdGetDlg-7", 7 ), "QdGet" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdPutDlg-7", 7 ), "QdPut" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdConvDlg-7", 7 ), "QdConv" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdReplaceDlg-7", 7 ), "QdReplace" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdRawDlg-7", 7 ), "QdRaw" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdMztInDlg-7", 7 ), "QdMztIn" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdMztOutDlg-7", 7 ), "QdMztOut" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdMaintDlg-7", 7 ), "QdMaint" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdHexCopyDlg-7", 7 ), "QdHexCopy" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdHexRangeDlg-7", 7 ), "QdHexRange" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "QdBlockDlg-7", 7 ), "QdBlock" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "MrsGetRawDlg-12", 12 ), "MrsGetRaw" );
    TEST_ASSERT ( mzdisk_frame_dialog_key_is_panel ( "FsmzPutDlg-1", 1 ), "FsmzPut" );
    TEST_ASSERT ( !mzdisk_frame_dialog_key_is_panel ( "BootGetDlg-7", 8 ), "other session" );
    TEST_ASSERT ( !mzdisk_frame_dialog_key_is_panel ( "RawIOFileDlg-7", 7 ), "Raw I/O stays" );
    TEST_ASSERT ( !mzdisk_frame_dialog_key_is_panel ( "OpenDiskDlg", 7 ), "Open stays" );
    TEST_ASSERT ( !mzdisk_frame_dialog_key_is_panel ( "SaveAsDiskDlg", 7 ), "Save As stays" );
    TEST_ASSERT ( !mzdisk_frame_dialog_key_is_panel ( "BootGetDlg-", 7 ), "missing id" );
    TEST_ASSERT ( !mzdisk_frame_dialog_key_is_panel ( NULL, 7 ), "NULL" );
    TEST_ASSERT ( !mzdisk_frame_dialog_key_is_panel ( "BootGetDlg-7x", 7 ), "trailing garbage" );
    TEST_ASSERT ( !mzdisk_frame_dialog_key_is_panel ( "", 7 ), "empty" );
    TEST_ASSERT ( !mzdisk_frame_dialog_key_is_panel ( "BootGetDlg-99999999999999999999", 7 ), "overflow" );
    return 0;
}


/** @brief Pauza po snímku: s viditelným hlavním oknem žádná, jinak podle toho, zda je vidět jiné okno (bug 2026-12-19-005). */
static int test_frame_minimized_delay ( void )
{
    TEST_ASSERT ( mzdisk_frame_minimized_delay_ms ( false, false ) == 0, "visible main window is paced by the swap" );
    TEST_ASSERT ( mzdisk_frame_minimized_delay_ms ( false, true ) == 0, "visible main window with others too" );
    TEST_ASSERT ( mzdisk_frame_minimized_delay_ms ( true, true ) == 16, "another visible window keeps the usual pace" );
    TEST_ASSERT ( mzdisk_frame_minimized_delay_ms ( true, false ) == 100, "everything minimized runs slowly" );
    return 0;
}


/** @brief Vynesení okna nad konzoli: jen mimo režim snímků a bez MZDISK_NO_WINDOW_RAISE (neprázdné, ne "0"). */
static int test_frame_window_raise_wanted ( void )
{
    TEST_ASSERT ( mzdisk_frame_window_raise_wanted ( false, NULL ), "normal start raises" );
    TEST_ASSERT ( !mzdisk_frame_window_raise_wanted ( true, NULL ), "shot mode never raises" );
    TEST_ASSERT ( !mzdisk_frame_window_raise_wanted ( false, "1" ), "env 1 suppresses" );
    TEST_ASSERT ( !mzdisk_frame_window_raise_wanted ( false, "yes" ), "any non-zero value suppresses" );
    TEST_ASSERT ( mzdisk_frame_window_raise_wanted ( false, "0" ), "env 0 = raise" );
    TEST_ASSERT ( mzdisk_frame_window_raise_wanted ( false, "" ), "empty env = raise" );
    TEST_ASSERT ( !mzdisk_frame_window_raise_wanted ( true, "0" ), "shot mode wins over env 0" );
    return 0;
}


/** @brief Srovnání fokusu SDL po vynesení: jen když je okno v popředí systému a SDL o fokusu neví. */
static int test_frame_focus_resync_needed ( void )
{
    TEST_ASSERT ( mzdisk_frame_focus_resync_needed ( true, false ), "foreground, SDL missed it" );
    TEST_ASSERT ( !mzdisk_frame_focus_resync_needed ( true, true ), "SDL already has focus" );
    TEST_ASSERT ( !mzdisk_frame_focus_resync_needed ( false, false ), "not foreground: nothing to sync" );
    TEST_ASSERT ( !mzdisk_frame_focus_resync_needed ( false, true ), "not foreground" );
    return 0;
}


/**
 * @brief Ověří velikost hlavního okna pro měřítko a využitelnou plochu displeje.
 * @param scale Měřítko displeje.
 * @param uw Využitelná šířka (<= 0 = neznámá).
 * @param uh Využitelná výška (<= 0 = neznámá).
 * @param ew Očekávaná šířka.
 * @param eh Očekávaná výška.
 * @return 0 = shoda, 1 = neshoda (hláška na stderr).
 */
static int check_window_size ( float scale, int uw, int uh, int ew, int eh )
{
    int w = -1, h = -1;
    mzdisk_frame_initial_window_size ( 1280, 800, scale, uw, uh, &w, &h );
    TEST_ASSERT_EQ_INT ( w, ew );
    TEST_ASSERT_EQ_INT ( h, eh );
    return 0;
}


/** @brief Výchozí okno krát měřítko displeje, oříznuté na 90 % plochy; neplatné měřítko = 1,0. */
static int test_frame_initial_window_size ( void )
{
    if ( check_window_size ( 1.0f, 0, 0, 1280, 800 ) ) return 1;
    /* XWayland s Xft.dpi 192 (GNOME 125 % s nativním měřítkem pro starší aplikace) */
    if ( check_window_size ( 2.0f, 6144, 3416, 2560, 1600 ) ) return 1;
    if ( check_window_size ( 1.25f, 0, 0, 1600, 1000 ) ) return 1;
    /* neceločíselný součin (Xft.dpi 128) se zaokrouhlí */
    if ( check_window_size ( 1.3333333f, 0, 0, 1707, 1067 ) ) return 1;
    /* ořez každého rozměru zvlášť na 90 % plochy: Windows 1920 x 1080 při 125 % a 150 % */
    if ( check_window_size ( 1.25f, 1920, 1020, 1600, 918 ) ) return 1;
    if ( check_window_size ( 1.5f, 1920, 1008, 1728, 907 ) ) return 1;
    if ( check_window_size ( 1.0f, 1366, 728, 1229, 655 ) ) return 1;
    /* rovnost s 90 % plochy (1423 * 90 / 100 = 1280) projde beze změny */
    if ( check_window_size ( 1.0f, 1423, 0, 1280, 800 ) ) return 1;
    /* záporná plocha = neznámá, bez ořezu */
    if ( check_window_size ( 2.0f, -1, -1, 2560, 1600 ) ) return 1;
    /* meze měřítka jako ui_scale_set_monitor() */
    if ( check_window_size ( 0.5f, 0, 0, 640, 400 ) ) return 1;
    if ( check_window_size ( 4.0f, 0, 0, 5120, 3200 ) ) return 1;
    if ( check_window_size ( 0.0f, 0, 0, 1280, 800 ) ) return 1;
    if ( check_window_size ( -2.0f, 0, 0, 1280, 800 ) ) return 1;
    if ( check_window_size ( 4.5f, 0, 0, 1280, 800 ) ) return 1;
    if ( check_window_size ( NAN, 0, 0, 1280, 800 ) ) return 1;
    if ( check_window_size ( INFINITY, 0, 0, 1280, 800 ) ) return 1;
    return 0;
}


/** @brief Poloha a rozměr dalšího okna disku: jako hlavní, s posunem a celé na ploše. */
static int test_frame_new_window_axis ( void )
{
    int pos, len;
    /* stejně velké, posunuté */
    mzdisk_frame_new_window_axis ( 100, 1280, 1280, 0, 2560, 51, &pos, &len );
    TEST_ASSERT_EQ_INT ( len, 1280 );
    TEST_ASSERT_EQ_INT ( pos, 151 );
    /* hlavní u pravého okraje: nové zůstane na ploše */
    mzdisk_frame_new_window_axis ( 1270, 1280, 1280, 0, 2560, 51, &pos, &len );
    TEST_ASSERT_EQ_INT ( pos, 1280 );
    /* hlavní přes celou plochu druhého monitoru: 90 % a uvnitř */
    mzdisk_frame_new_window_axis ( 1920, 1920, 1280, 1920, 1920, 51, &pos, &len );
    TEST_ASSERT_EQ_INT ( len, 1728 );
    TEST_ASSERT_EQ_INT ( pos, 1971 );
    /* minimalizované hlavní okno: výchozí rozměr */
    mzdisk_frame_new_window_axis ( 0, 0, 800, 0, 1080, 34, &pos, &len );
    TEST_ASSERT_EQ_INT ( len, 800 );
    TEST_ASSERT_EQ_INT ( pos, 34 );
    /* neznámá plocha: bez omezení */
    mzdisk_frame_new_window_axis ( 5000, 900, 800, 0, 0, 34, &pos, &len );
    TEST_ASSERT_EQ_INT ( len, 900 );
    TEST_ASSERT_EQ_INT ( pos, 5034 );
    return 0;
}


/** @brief Poloha okna po posunu zůstane i s rámem ve využitelné ploše; titulek má přednost. */
static int test_frame_clamp_window_axis ( void )
{
    /* neznámá plocha: beze změny */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_clamp_window_axis ( 5000, 800, 30, 0, 0, 0 ), 5000 );
    /* vejde se: 30 (titulek) až 1020 - 800 = 220 */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_clamp_window_axis ( 100, 800, 30, 0, 0, 1020 ), 100 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_clamp_window_axis ( 300, 800, 30, 0, 0, 1020 ), 220 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_clamp_window_axis ( 10, 800, 30, 0, 0, 1020 ), 30 );
    /* nevejde se: začátek plochy plus titulek */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_clamp_window_axis ( 200, 1000, 40, 5, 0, 1020 ), 40 );
    /* plocha druhého monitoru: 1920 + 8 až 1920 + 1920 - 1600 - 8 */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_clamp_window_axis ( 2000, 1600, 8, 8, 1920, 1920 ), 2000 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_clamp_window_axis ( 2300, 1600, 8, 8, 1920, 1920 ), 2232 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_clamp_window_axis ( 1900, 1600, 8, 8, 1920, 1920 ), 1928 );
    /* záporný rám se bere jako 0 */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_clamp_window_axis ( -5, 100, -3, -3, 0, 1000 ), 0 );
    return 0;
}


/** @brief Panely QD: jen Info, Track (slot BLOCK_MAP), Hexdump, Directory a Maintenance; Ctrl+2 a 3 nic; DSK beze změny. */
static int test_frame_qd_tabs ( void )
{
    static const int qd_tabs[5] = { MZDISK_TAB_INFO, MZDISK_TAB_BLOCK_MAP, MZDISK_TAB_HEXDUMP,
                                    MZDISK_TAB_FS_DIR, MZDISK_TAB_FS_MAINT };
    for ( int tab = -1; tab <= MZDISK_TAB_COUNT; tab++ ) {
        bool expect = false;
        for ( int i = 0; i < 5; i++ ) if ( qd_tabs[i] == tab ) expect = true;
        /* QD: FS panely nezávisí na fs_panels (adresář QD má každý obraz) */
        TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available_media ( tab, MZDISK_MEDIA_QD, false ), expect );
        TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available_media ( tab, MZDISK_MEDIA_QD, true ), expect );
        /* DSK: stejné jako dosavadní mzdisk_frame_tab_available() */
        TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available_media ( tab, MZDISK_MEDIA_DSK, false ),
                             mzdisk_frame_tab_available ( tab, false ) );
        TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available_media ( tab, MZDISK_MEDIA_DSK, true ),
                             mzdisk_frame_tab_available ( tab, true ) );
        /* bez média žádný panel */
        TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_available_media ( tab, MZDISK_MEDIA_EMPTY, true ), false );
    }

    /* zkratky: číslo = pořadí položky jako u DSK, nedostupné panely QD dají -1 */
    static const int qd_digits[8] = { -1, MZDISK_TAB_INFO, -1, -1, MZDISK_TAB_BLOCK_MAP, MZDISK_TAB_HEXDUMP,
                                      MZDISK_TAB_FS_DIR, MZDISK_TAB_FS_MAINT };
    for ( int d = 0; d <= 8; d++ ) {
        const int want = ( d < 8 ) ? qd_digits[d] : -1;
        TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit_media ( d, MZDISK_MEDIA_QD, false ), want );
        const int dsk = mzdisk_frame_tab_for_digit ( d );
        const int dsk_want = ( dsk >= 0 && mzdisk_frame_tab_available ( dsk, true ) ) ? dsk : -1;
        TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit_media ( d, MZDISK_MEDIA_DSK, true ), dsk_want );
    }
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit_media ( 6, MZDISK_MEDIA_DSK, false ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_tab_for_digit_media ( 1, MZDISK_MEDIA_EMPTY, true ), -1 );

    /* rozlišení aktivního panelu: QD bez Geometry a Boot Sector -> Info */
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab_media ( MZDISK_TAB_GEOMETRY, MZDISK_MEDIA_QD, false ), MZDISK_TAB_INFO );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab_media ( MZDISK_TAB_GEOMETRY_EDIT, MZDISK_MEDIA_QD, false ),
                         MZDISK_TAB_INFO );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab_media ( MZDISK_TAB_BOOT_SECTOR, MZDISK_MEDIA_QD, false ), MZDISK_TAB_INFO );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab_media ( MZDISK_TAB_FS_DIR, MZDISK_MEDIA_QD, false ), MZDISK_TAB_FS_DIR );
    TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab_media ( MZDISK_TAB_BLOCK_MAP, MZDISK_MEDIA_QD, false ),
                         MZDISK_TAB_BLOCK_MAP );
    /* DSK beze změny */
    for ( int tab = -1; tab <= MZDISK_TAB_COUNT; tab++ ) {
        TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab_media ( tab, MZDISK_MEDIA_DSK, true ),
                             mzdisk_frame_resolve_tab ( tab, true ) );
        TEST_ASSERT_EQ_INT ( mzdisk_frame_resolve_tab_media ( tab, MZDISK_MEDIA_DSK, false ),
                             mzdisk_frame_resolve_tab ( tab, false ) );
    }

    /* popisky: BLOCK_MAP u QD = Track, ostatní jako položky navigace; skupina FS u QD = Files */
    const st_MZDISK_NAV_ITEM *items = NULL;
    const int n = mzdisk_frame_nav_items ( &items );
    for ( int i = 0; i < n; i++ ) {
        TEST_ASSERT_EQ_STR ( mzdisk_frame_nav_label ( items[i].tab, MZDISK_MEDIA_DSK ), items[i].label );
        const char *want = ( items[i].tab == MZDISK_TAB_BLOCK_MAP ) ? "Track" : items[i].label;
        TEST_ASSERT_EQ_STR ( mzdisk_frame_nav_label ( items[i].tab, MZDISK_MEDIA_QD ), want );
    }
    /* ikony: Track u QD "activity" (U+E038, vodorovná osa), jiná než mřížka Block Map; ostatní jako položky */
    for ( int i = 0; i < n; i++ ) {
        TEST_ASSERT_EQ_STR ( mzdisk_frame_nav_icon ( items[i].tab, MZDISK_MEDIA_DSK ), items[i].icon );
        const char *want = ( items[i].tab == MZDISK_TAB_BLOCK_MAP ) ? "\xee\x80\xb8" : items[i].icon;
        TEST_ASSERT_EQ_STR ( mzdisk_frame_nav_icon ( items[i].tab, MZDISK_MEDIA_QD ), want );
    }
    TEST_ASSERT_EQ_STR ( mzdisk_frame_nav_icon ( -1, MZDISK_MEDIA_QD ), "" );
    TEST_ASSERT_EQ_STR ( mzdisk_frame_nav_label ( MZDISK_TAB_GEOMETRY_EDIT, MZDISK_MEDIA_DSK ), "" );
    TEST_ASSERT_EQ_STR ( mzdisk_frame_nav_label ( -1, MZDISK_MEDIA_QD ), "" );
    TEST_ASSERT_EQ_STR ( mzdisk_frame_group_label_media ( MZDISK_NAV_GROUP_FS, MZDISK_MEDIA_QD ), "Files" );
    TEST_ASSERT_EQ_STR ( mzdisk_frame_group_label_media ( MZDISK_NAV_GROUP_FS, MZDISK_MEDIA_DSK ), "Filesystem" );
    TEST_ASSERT_EQ_STR ( mzdisk_frame_group_label_media ( MZDISK_NAV_GROUP_DISK, MZDISK_MEDIA_QD ), "Disk" );
    TEST_ASSERT_EQ_STR ( mzdisk_frame_group_label_media ( MZDISK_NAV_GROUP_DATA, MZDISK_MEDIA_QD ), "Data" );
    return 0;
}


int main ( void )
{
    RUN_TEST ( test_frame_nav_without_geometry_edit );
    RUN_TEST ( test_frame_tab_available );
    RUN_TEST ( test_frame_resolve_tab );
    RUN_TEST ( test_frame_resolve_geometry_edit_alias );
    RUN_TEST ( test_frame_digit_1_to_7 );
    RUN_TEST ( test_frame_nav_width );
    RUN_TEST ( test_frame_split_path_unix );
    RUN_TEST ( test_frame_split_path_backslash );
    RUN_TEST ( test_frame_split_path_no_dir );
    RUN_TEST ( test_frame_split_path_truncates_dir );
    RUN_TEST ( test_frame_split_path_null );
    RUN_TEST ( test_frame_recent_rows );
    RUN_TEST ( test_empty_fit_all_fits );
    RUN_TEST ( test_empty_fit_top_shrinks );
    RUN_TEST ( test_empty_fit_scrolls );
    RUN_TEST ( test_empty_fit_min_two_rows );
    RUN_TEST ( test_empty_fit_one_row );
    RUN_TEST ( test_empty_fit_no_rows );
    RUN_TEST ( test_frame_group_label );
    RUN_TEST ( test_frame_is_shortcut_chord );
    RUN_TEST ( test_frame_status_kind );
    RUN_TEST ( test_frame_size_kb );
    RUN_TEST ( test_frame_tab_reads_disk );
    RUN_TEST ( test_frame_tab_is_view );
    RUN_TEST ( test_frame_dialog_key_is_panel );
    RUN_TEST ( test_frame_window_raise_wanted );
    RUN_TEST ( test_frame_minimized_delay );
    RUN_TEST ( test_frame_focus_resync_needed );
    RUN_TEST ( test_frame_initial_window_size );
    RUN_TEST ( test_frame_clamp_window_axis );
    RUN_TEST ( test_frame_new_window_axis );
    RUN_TEST ( test_frame_text_input_action );
    RUN_TEST ( test_frame_qd_tabs );
    TEST_SUMMARY();
}
