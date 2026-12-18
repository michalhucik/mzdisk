/**
 * @file test_panel_settings.c
 * @brief Testy logiky okna Settings (panel_settings.c) bez ImGui.
 *
 * Ověřuje editační cyklus okna (panel_settings_begin_edit(),
 * panel_settings_cancel(), panel_settings_commit()): Cancel vrací jen pět
 * polí, která okno edituje, a nesahá na stav změněný jinde během editace
 * (seznam posledních souborů, poslední adresář). Dále reset nastavení
 * z oddílu Settings Folder (panel_settings_reset_config(),
 * panel_settings_apply_reset()): seznam posledních souborů a adresáře
 * zůstanou, Cancel po resetu staré hodnoty nevrátí a uložený reset
 * zabrání převzetí starého mzdisk.ini z pracovního adresáře.
 *
 * Test převzetí pracuje jen v dočasném adresáři (test_make_tmpdir)
 * a po sobě uklidí.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "test_framework.h"
#include "config.h"
#include "config_paths.h"
#include "fs_utf8.h"
#include "dir_memory.h"
#include "panels/panel_settings.h"

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#endif


/**
 * @brief Cancel obnoví jen pět editovaných polí; recent a last_open_dir změněné za editace zůstanou.
 *
 * Regrese bugu 2026-12-10-003 (Cancel dřív kopíroval celou konfiguraci
 * ze zálohy a zahodil i soubor otevřený za otevřeného okna Settings).
 */
static int test_settings_cancel_keeps_recent ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    const st_MZDISK_CONFIG orig = cfg;

    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );
    panel_settings_begin_edit ( &data, &cfg );

    /* mimo okno: otevřený soubor a adresář dialogu */
    mzdisk_config_add_recent ( &cfg, "a.dsk" );
    strncpy ( cfg.last_open_dir, "X", sizeof ( cfg.last_open_dir ) - 1 );
    /* v okně: náhled všech pěti polí */
    strncpy ( cfg.language, "cs", sizeof ( cfg.language ) - 1 );
    cfg.ui_scale_percent = 125;
    cfg.export_dup_mode = 2;
    cfg.dnd_dup_mode = 1;
    cfg.open_in_new_window = !cfg.open_in_new_window;

    panel_settings_cancel ( &data, &cfg );

    TEST_ASSERT_EQ_INT ( cfg.recent_count, 1 );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "a.dsk" );
    TEST_ASSERT_EQ_STR ( cfg.last_open_dir, "X" );
    TEST_ASSERT_EQ_STR ( cfg.language, orig.language );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, orig.ui_scale_percent );
    TEST_ASSERT_EQ_INT ( cfg.export_dup_mode, orig.export_dup_mode );
    TEST_ASSERT_EQ_INT ( cfg.dnd_dup_mode, orig.dnd_dup_mode );
    TEST_ASSERT ( cfg.open_in_new_window == orig.open_in_new_window, "open_in_new_window obnoveno" );
    TEST_ASSERT ( !data.is_open, "okno zavřené" );
    TEST_ASSERT ( !data.snapshot_valid, "záloha zahozená" );
    return 0;
}


/**
 * @brief Cancel po náhledu jazyka a měřítka nastaví příznaky (vrácení se musí aplikovat); bez změn ne.
 */
static int test_settings_cancel_sets_preview_flags ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );

    panel_settings_begin_edit ( &data, &cfg );
    strncpy ( cfg.language, "cs", sizeof ( cfg.language ) - 1 );
    cfg.ui_scale_percent = ( cfg.ui_scale_percent == 125 ) ? 130 : 125;
    panel_settings_cancel ( &data, &cfg );
    TEST_ASSERT ( data.lang_changed, "lang_changed po vrácení jazyka" );
    TEST_ASSERT ( data.ui_scale_changed, "ui_scale_changed po vrácení měřítka" );

    data.lang_changed = false;
    data.ui_scale_changed = false;
    panel_settings_begin_edit ( &data, &cfg );
    panel_settings_cancel ( &data, &cfg );
    TEST_ASSERT ( !data.lang_changed, "bez změny jazyka žádný příznak" );
    TEST_ASSERT ( !data.ui_scale_changed, "bez změny měřítka žádný příznak" );
    return 0;
}


/**
 * @brief Commit požádá o uložení, zavře okno, zahodí zálohu a konfiguraci nechá beze změny.
 */
static int test_settings_commit ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );

    panel_settings_begin_edit ( &data, &cfg );
    TEST_ASSERT ( data.is_open, "begin_edit otevře okno" );
    TEST_ASSERT ( data.snapshot_valid, "begin_edit uloží zálohu" );
    cfg.ui_scale_percent = 125;
    cfg.dnd_dup_mode = 1;
    panel_settings_commit ( &data );

    TEST_ASSERT ( data.save_requested, "save_requested" );
    TEST_ASSERT ( !data.is_open, "okno zavřené" );
    TEST_ASSERT ( !data.snapshot_valid, "záloha zahozená" );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 125 );
    TEST_ASSERT_EQ_INT ( cfg.dnd_dup_mode, 1 );
    return 0;
}


/**
 * @brief Kopie configu pro zápis do INI: za otevřené editace pět polí okna ze zálohy, jinak náhled.
 *
 * Zápis configu za otevřeného okna Settings (přidání do recent, ukončení
 * aplikace) nesmí do mzdisk.ini dostat náhled, který uživatel neuložil;
 * ostatní pole (recent) se zapisují aktuální. Po commit se zapisuje náhled.
 */
static int test_settings_config_for_save ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    const st_MZDISK_CONFIG orig = cfg;
    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );

    static st_MZDISK_CONFIG out;
    /* bez editace: přesná kopie */
    cfg.export_dup_mode = 2;
    panel_settings_config_for_save ( &data, &cfg, &out );
    TEST_ASSERT_EQ_INT ( out.export_dup_mode, 2 );
    cfg.export_dup_mode = orig.export_dup_mode;

    panel_settings_begin_edit ( &data, &cfg );
    mzdisk_config_add_recent ( &cfg, "a.dsk" );
    strncpy ( cfg.language, "cs", sizeof ( cfg.language ) - 1 );
    cfg.ui_scale_percent = 125;
    cfg.export_dup_mode = 2;
    cfg.dnd_dup_mode = 1;
    cfg.open_in_new_window = !orig.open_in_new_window;

    panel_settings_config_for_save ( &data, &cfg, &out );
    TEST_ASSERT_EQ_STR ( out.language, orig.language );
    TEST_ASSERT_EQ_INT ( out.ui_scale_percent, orig.ui_scale_percent );
    TEST_ASSERT_EQ_INT ( out.export_dup_mode, orig.export_dup_mode );
    TEST_ASSERT_EQ_INT ( out.dnd_dup_mode, orig.dnd_dup_mode );
    TEST_ASSERT ( out.open_in_new_window == orig.open_in_new_window, "open_in_new_window ze zálohy" );
    TEST_ASSERT_EQ_INT ( out.recent_count, 1 );
    TEST_ASSERT_EQ_STR ( out.recent_files[0], "a.dsk" );
    /* náhled v paměti zůstává */
    TEST_ASSERT_EQ_STR ( cfg.language, "cs" );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 125 );

    panel_settings_commit ( &data );
    panel_settings_config_for_save ( &data, &cfg, &out );
    TEST_ASSERT_EQ_STR ( out.language, "cs" );
    TEST_ASSERT_EQ_INT ( out.ui_scale_percent, 125 );
    TEST_ASSERT_EQ_INT ( out.dnd_dup_mode, 1 );
    return 0;
}


/**
 * @brief Alias out == cfg je zakázaný: funkce nic neudělá a náhled v cfg zůstane.
 */
static int test_settings_config_for_save_alias ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );
    panel_settings_begin_edit ( &data, &cfg );
    strncpy ( cfg.language, "cs", sizeof ( cfg.language ) - 1 );
    cfg.ui_scale_percent = 125;

    panel_settings_config_for_save ( &data, &cfg, &cfg );
    TEST_ASSERT_EQ_STR ( cfg.language, "cs" );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 125 );
    return 0;
}


/**
 * @brief Filtr zápisu nad modelem okna: za editace pole okna ze zálohy, s NULL user přesná kopie.
 */
static int test_settings_save_filter ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    const st_MZDISK_CONFIG orig = cfg;
    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );
    panel_settings_begin_edit ( &data, &cfg );
    cfg.ui_scale_percent = 125;

    static st_MZDISK_CONFIG out;
    panel_settings_save_filter ( &cfg, &out, &data );
    TEST_ASSERT_EQ_INT ( out.ui_scale_percent, orig.ui_scale_percent );
    panel_settings_save_filter ( &cfg, &out, NULL );
    TEST_ASSERT_EQ_INT ( out.ui_scale_percent, 125 );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 125 );
    return 0;
}


/**
 * @brief M4: externí změna configu za otevřeného Settings nepřepíše náhled.
 *
 * Pole okna z externího configu jdou do zálohy (Cancel je pak vrátí),
 * náhled v cfg zůstává; ostatní pole (recent) se převezmou. Bez editace
 * je výsledek přesná kopie externího configu.
 */
static int test_settings_merge_external ( void )
{
    static st_MZDISK_CONFIG cfg, ext, out;
    mzdisk_config_init ( &cfg );

    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );

    /* bez editace: přesná kopie ext */
    ext = cfg;
    ext.ui_scale_percent = 140;
    mzdisk_config_add_recent ( &ext, "ext0.dsk" );
    panel_settings_merge_external ( &data, &cfg, &ext, &out );
    TEST_ASSERT_EQ_INT ( out.ui_scale_percent, 140 );
    TEST_ASSERT_EQ_STR ( out.recent_files[0], "ext0.dsk" );

    /* editace: náhled v cfg */
    panel_settings_begin_edit ( &data, &cfg );
    strncpy ( cfg.language, "cs", sizeof ( cfg.language ) - 1 );
    cfg.ui_scale_percent = 125;
    cfg.export_dup_mode = 2;

    /* jiná instance zapsala: jiný jazyk, měřítko, dnd režim, otevírání a recent */
    ext = cfg;
    memset ( ext.language, 0, sizeof ( ext.language ) );
    strncpy ( ext.language, "de", sizeof ( ext.language ) - 1 );
    ext.ui_scale_percent = 90;
    ext.export_dup_mode = 1;
    ext.dnd_dup_mode = 2;
    ext.open_in_new_window = !cfg.open_in_new_window;
    mzdisk_config_add_recent ( &ext, "ext.dsk" );

    panel_settings_merge_external ( &data, &cfg, &ext, &out );
    /* náhled zůstal */
    TEST_ASSERT_EQ_STR ( out.language, "cs" );
    TEST_ASSERT_EQ_INT ( out.ui_scale_percent, 125 );
    TEST_ASSERT_EQ_INT ( out.export_dup_mode, 2 );
    TEST_ASSERT_EQ_INT ( out.dnd_dup_mode, cfg.dnd_dup_mode );
    TEST_ASSERT ( out.open_in_new_window == cfg.open_in_new_window, "preview open_in_new_window" );
    /* ostatní pole z ext */
    TEST_ASSERT_EQ_STR ( out.recent_files[0], "ext.dsk" );
    /* záloha převzala pole okna z ext */
    TEST_ASSERT ( data.snapshot_valid, "edit continues" );
    TEST_ASSERT_EQ_STR ( data.snapshot.language, "de" );
    TEST_ASSERT_EQ_INT ( data.snapshot.ui_scale_percent, 90 );
    TEST_ASSERT_EQ_INT ( data.snapshot.export_dup_mode, 1 );
    TEST_ASSERT_EQ_INT ( data.snapshot.dnd_dup_mode, 2 );
    TEST_ASSERT ( data.snapshot.open_in_new_window == ext.open_in_new_window, "snapshot open_in_new_window" );

    /* Cancel pak vrátí hodnoty z ext a ohlásí změnu jazyka i měřítka */
    cfg = out;
    panel_settings_cancel ( &data, &cfg );
    TEST_ASSERT_EQ_STR ( cfg.language, "de" );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 90 );
    TEST_ASSERT ( data.lang_changed && data.ui_scale_changed, "preview flags" );

    /* alias out == cfg je povolený */
    panel_settings_init ( &data );
    panel_settings_begin_edit ( &data, &cfg );
    cfg.ui_scale_percent = 110;
    panel_settings_merge_external ( &data, &cfg, &ext, &cfg );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 110 );
    TEST_ASSERT_EQ_INT ( data.snapshot.ui_scale_percent, 90 );
    return 0;
}


/* ====================================================================
 *  Reset nastavení (oddíl Settings Folder)
 * ==================================================================== */


/** @brief Smaže prázdný adresář s cestou v UTF-8 (na Windows přes _wrmdir); 0 = OK. */
static int test_rmdir_utf8 ( const char *path )
{
#ifdef _WIN32
    wchar_t w[1024];
    if ( MultiByteToWideChar ( CP_UTF8, 0, path, -1, w, 1024 ) <= 0 ) return -1;
    return _wrmdir ( w );
#else
    return rmdir ( path );
#endif
}


/** @brief Zapíše řetězec do souboru @p dir/@p name přes fs_utf8; 0 = OK. */
static int put_text ( const char *dir, const char *name, const char *text )
{
    char path[1024];
    if ( mzdisk_fs_path_join ( dir, name, path, sizeof ( path ) ) != 0 ) return -1;
    FILE *f = mzdisk_fs_fopen ( path, "wb" );
    if ( !f ) return -1;
    size_t len = strlen ( text );
    size_t n = fwrite ( text, 1, len, f );
    if ( fclose ( f ) != 0 ) return -1;
    return ( n == len ) ? 0 : -1;
}


/** @brief Smaže soubor @p dir/@p name (chyba se ignoruje). */
static void rm_file ( const char *dir, const char *name )
{
    char path[1024];
    if ( mzdisk_fs_path_join ( dir, name, path, sizeof ( path ) ) == 0 ) mzdisk_fs_remove ( path );
}


/**
 * @brief Reset vrátí výchozí hodnoty, ale ponechá seznam posledních souborů a zapamatované adresáře.
 */
static int test_settings_reset_config_keeps_history ( void )
{
    static st_MZDISK_CONFIG cur, out;
    mzdisk_config_init ( &cur );
    strncpy ( cur.language, "cs", sizeof ( cur.language ) - 1 );
    cur.ui_scale_percent = 125;
    mzdisk_config_add_recent ( &cur, "c.dsk" );
    mzdisk_config_add_recent ( &cur, "b.dsk" );
    mzdisk_config_add_recent ( &cur, "a.dsk" );
    strncpy ( cur.last_get_dir, "D:/x", sizeof ( cur.last_get_dir ) - 1 );
    strncpy ( cur.last_open_dir, "D:/o", sizeof ( cur.last_open_dir ) - 1 );
    strncpy ( cur.last_put_dir, "D:/p", sizeof ( cur.last_put_dir ) - 1 );
    strncpy ( cur.last_create_dir, "D:/c", sizeof ( cur.last_create_dir ) - 1 );

    panel_settings_reset_config ( &cur, &out );

    TEST_ASSERT_EQ_STR ( out.language, "auto" );
    TEST_ASSERT_EQ_INT ( out.ui_scale_percent, MZDISK_CONFIG_UI_SCALE_DEFAULT );
    TEST_ASSERT_EQ_INT ( out.recent_count, 3 );
    for ( int i = 0; i < 3; i++ ) TEST_ASSERT_EQ_STR ( out.recent_files[i], cur.recent_files[i] );
    TEST_ASSERT_EQ_STR ( out.last_get_dir, "D:/x" );
    TEST_ASSERT_EQ_STR ( out.last_open_dir, "D:/o" );
    TEST_ASSERT_EQ_STR ( out.last_put_dir, "D:/p" );
    TEST_ASSERT_EQ_STR ( out.last_create_dir, "D:/c" );
    /* vstup se nemění */
    TEST_ASSERT_EQ_STR ( cur.language, "cs" );
    TEST_ASSERT_EQ_INT ( cur.ui_scale_percent, 125 );
    return 0;
}


/**
 * @brief Cancel po resetu za otevřeného Settings nevrátí staré hodnoty (R6) a příznaky jsou nastavené.
 */
static int test_settings_reset_cancel_keeps_defaults ( void )
{
    static st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    strncpy ( cfg.language, "cs", sizeof ( cfg.language ) - 1 );
    cfg.ui_scale_percent = 125;

    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );
    panel_settings_begin_edit ( &data, &cfg );
    panel_settings_apply_reset ( &data, &cfg );

    TEST_ASSERT ( data.lang_changed, "lang_changed po resetu" );
    TEST_ASSERT ( data.ui_scale_changed, "ui_scale_changed po resetu" );
    TEST_ASSERT ( data.reset_requested, "reset_requested po resetu" );
    TEST_ASSERT ( data.is_open, "okno zůstává otevřené" );

    panel_settings_cancel ( &data, &cfg );
    TEST_ASSERT_EQ_STR ( cfg.language, "auto" );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, MZDISK_CONFIG_UI_SCALE_DEFAULT );
    TEST_ASSERT ( data.lang_changed, "lang_changed trvá" );
    TEST_ASSERT ( data.ui_scale_changed, "ui_scale_changed trvá" );
    TEST_ASSERT ( data.reset_requested, "reset_requested trvá" );
    return 0;
}


/**
 * @brief Filtr zápisu za otevřeného Settings po resetu zapíše výchozí hodnoty (záloha je nová, R6).
 */
static int test_settings_reset_save_filter_writes_defaults ( void )
{
    static st_MZDISK_CONFIG cfg, out;
    mzdisk_config_init ( &cfg );
    strncpy ( cfg.language, "cs", sizeof ( cfg.language ) - 1 );
    cfg.ui_scale_percent = 125;

    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );
    panel_settings_begin_edit ( &data, &cfg );
    panel_settings_apply_reset ( &data, &cfg );

    panel_settings_save_filter ( &cfg, &out, &data );
    TEST_ASSERT_EQ_STR ( out.language, "auto" );
    TEST_ASSERT_EQ_INT ( out.ui_scale_percent, MZDISK_CONFIG_UI_SCALE_DEFAULT );
    return 0;
}


/**
 * @brief Uložený reset založí mzdisk.ini v adresáři nastavení, takže převzetí starého z pracovního adresáře neproběhne.
 *
 * Simuluje druhý start po resetu: v adresáři nastavení je jen uložený reset,
 * ve zdroji (pracovním adresáři) starý mzdisk.ini s jazykem "cs".
 */
static int test_settings_reset_then_no_migration ( void )
{
    char tmp[1024], cfgdir[1024], wd[1024];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "psrst" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    mzdisk_fs_path_join ( tmp, "cfg", cfgdir, sizeof ( cfgdir ) );
    mzdisk_fs_path_join ( tmp, "wd", wd, sizeof ( wd ) );
    int rc = 0;
    if ( mzdisk_fs_mkdir_p ( cfgdir ) != 0 || mzdisk_fs_mkdir_p ( wd ) != 0 ) rc = 1;
    if ( rc == 0 && put_text ( wd, MZDISK_CONFIG_FILENAME, "[settings]\nlanguage=cs\n" ) != 0 ) rc = 2;

    static st_MZDISK_CONFIG cur, reset, loaded;
    mzdisk_config_init ( &cur );
    strncpy ( cur.language, "cs", sizeof ( cur.language ) - 1 );
    panel_settings_reset_config ( &cur, &reset );

    if ( rc == 0 && !mzdisk_config_set_dir ( cfgdir ) ) rc = 3;
    if ( rc == 0 && !mzdisk_config_save ( &reset ) ) rc = 4;
    const char * const src[1] = { wd };
    const en_MZDISK_MIGRATE mig = mzdisk_paths_migrate_config ( cfgdir, src, 1, NULL );
    mzdisk_config_init ( &loaded );
    strncpy ( loaded.language, "xx", sizeof ( loaded.language ) - 1 );
    const bool load_ok = mzdisk_config_load ( &loaded );
    (void) mzdisk_config_set_dir ( "" );

    rm_file ( cfgdir, MZDISK_CONFIG_FILENAME );
    rm_file ( wd, MZDISK_CONFIG_FILENAME );
    test_rmdir_utf8 ( cfgdir );
    test_rmdir_utf8 ( wd );
    test_rmdir_utf8 ( tmp );

    TEST_ASSERT_EQ_INT ( rc, 0 );
    TEST_ASSERT_EQ_INT ( (int) mig, (int) MZDISK_MIGRATE_NOT_NEEDED );
    TEST_ASSERT ( load_ok, "načtení uloženého resetu" );
    TEST_ASSERT_EQ_STR ( loaded.language, "auto" );
    return 0;
}


/**
 * @brief Inicializace nuluje požadavky oddílu Settings Folder a otevření okna nuluje jeho hlášku.
 */
static int test_settings_begin_edit_clears_folder_msg ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    st_PANEL_SETTINGS_DATA data;
    memset ( &data, 0xA5, sizeof ( data ) );
    panel_settings_init ( &data );
    TEST_ASSERT_EQ_INT ( (int) data.folder_msg, (int) PANEL_SETTINGS_FOLDER_MSG_NONE );
    TEST_ASSERT ( !data.reset_requested && !data.open_folder_requested && !data.reset_confirm_open,
                  "init nuluje požadavky oddílu" );
    TEST_ASSERT_EQ_STR ( data.config_dir, "" );

    data.folder_msg = PANEL_SETTINGS_FOLDER_MSG_RESET_DONE;
    panel_settings_begin_edit ( &data, &cfg );
    TEST_ASSERT_EQ_INT ( (int) data.folder_msg, (int) PANEL_SETTINGS_FOLDER_MSG_NONE );
    return 0;
}

/**
 * @brief Hláška po resetu: SAVE_FAILED má přednost před LAYOUT_FAILED a ta před RESET_DONE.
 */
static int test_settings_reset_msg_precedence ( void )
{
    TEST_ASSERT_EQ_INT ( (int) panel_settings_reset_msg ( false, false ), (int) PANEL_SETTINGS_FOLDER_MSG_SAVE_FAILED );
    TEST_ASSERT_EQ_INT ( (int) panel_settings_reset_msg ( false, true ), (int) PANEL_SETTINGS_FOLDER_MSG_SAVE_FAILED );
    TEST_ASSERT_EQ_INT ( (int) panel_settings_reset_msg ( true, false ), (int) PANEL_SETTINGS_FOLDER_MSG_LAYOUT_FAILED );
    TEST_ASSERT_EQ_INT ( (int) panel_settings_reset_msg ( true, true ), (int) PANEL_SETTINGS_FOLDER_MSG_RESET_DONE );
    return 0;
}


/** @brief Naplní cfg pamětí dialogu: 2 Recent, 2 záložky, příznaky 1/1/0. */
static void fill_places ( st_MZDISK_CONFIG *cfg )
{
    mzdisk_dirs_recent_push ( cfg, "/r/a" );
    mzdisk_dirs_recent_push ( cfg, "/r/b" );
    const char *names[2] = { "Hry", "" };
    const char *paths[2] = { "/h/hry", "/h/ž" };
    mzdisk_dirs_bookmarks_assign ( cfg, names, paths, 2, NULL );
    cfg->places_bookmarks_open = true;
    cfg->places_recent_open = true;
    cfg->places_devices_open = false;
}


/** @brief Reset nastavení zachová Recent a záložky dialogu a vrátí výchozí rozbalení skupin Places. */
static int test_settings_reset_keeps_places_data ( void )
{
    static st_MZDISK_CONFIG cur, out;
    mzdisk_config_init ( &cur );
    fill_places ( &cur );

    panel_settings_reset_config ( &cur, &out );

    TEST_ASSERT_EQ_INT ( out.recent_dir_count, 2 );
    TEST_ASSERT_EQ_STR ( out.recent_dirs[0], "/r/b" );
    TEST_ASSERT_EQ_STR ( out.recent_dirs[1], "/r/a" );
    TEST_ASSERT_EQ_INT ( out.bookmark_count, 2 );
    TEST_ASSERT_EQ_STR ( out.bookmarks[0].name, "Hry" );
    TEST_ASSERT_EQ_STR ( out.bookmarks[1].name, "ž" );
    TEST_ASSERT_EQ_STR ( out.bookmarks[1].path, "/h/ž" );
    TEST_ASSERT ( !out.places_bookmarks_open && !out.places_recent_open && out.places_devices_open,
                  "příznaky výchozí" );
    return 0;
}


/** @brief Filtr zápisu za otevřeného Settings nese paměť dialogu z cfg, ne ze zálohy. */
static int test_settings_save_filter_keeps_places ( void )
{
    static st_MZDISK_CONFIG cfg, out;
    mzdisk_config_init ( &cfg );
    st_PANEL_SETTINGS_DATA data;
    panel_settings_init ( &data );
    panel_settings_begin_edit ( &data, &cfg );   /* záloha je bez paměti dialogu */
    fill_places ( &cfg );

    panel_settings_save_filter ( &cfg, &out, &data );

    TEST_ASSERT_EQ_INT ( out.recent_dir_count, 2 );
    TEST_ASSERT_EQ_STR ( out.recent_dirs[0], "/r/b" );
    TEST_ASSERT_EQ_INT ( out.bookmark_count, 2 );
    TEST_ASSERT_EQ_STR ( out.bookmarks[0].path, "/h/hry" );
    TEST_ASSERT ( out.places_bookmarks_open && out.places_recent_open && !out.places_devices_open,
                  "příznaky z cfg" );
    return 0;
}


int main ( void )
{
    TEST_INIT();

    RUN_TEST ( test_settings_cancel_keeps_recent );
    RUN_TEST ( test_settings_cancel_sets_preview_flags );
    RUN_TEST ( test_settings_commit );
    RUN_TEST ( test_settings_config_for_save );
    RUN_TEST ( test_settings_config_for_save_alias );
    RUN_TEST ( test_settings_save_filter );
    RUN_TEST ( test_settings_merge_external );
    RUN_TEST ( test_settings_reset_config_keeps_history );
    RUN_TEST ( test_settings_reset_cancel_keeps_defaults );
    RUN_TEST ( test_settings_reset_save_filter_writes_defaults );
    RUN_TEST ( test_settings_reset_then_no_migration );
    RUN_TEST ( test_settings_begin_edit_clears_folder_msg );
    RUN_TEST ( test_settings_reset_msg_precedence );
    RUN_TEST ( test_settings_reset_keeps_places_data );
    RUN_TEST ( test_settings_save_filter_keeps_places );

    TEST_SUMMARY();
}
