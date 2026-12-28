/**
 * @file test_config.c
 * @brief Testy konfiguračního systému mzdisk GUI.
 *
 * Testuje inicializaci, MRU seznam (přidávání, deduplikaci, přetečení)
 * a save/load roundtrip přes INI soubor.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include "test_framework.h"
#include "config.h"
#include "fs_utf8.h"
#include "dir_memory.h"

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#endif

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



/** @brief Testovací filtr zápisu: kopie cfg s jazykem z @p user (řetězec). */
static void test_save_filter_lang ( const st_MZDISK_CONFIG *cfg, st_MZDISK_CONFIG *out, void *user )
{
    *out = *cfg;
    strncpy ( out->language, (const char *) user, sizeof ( out->language ) - 1 );
    out->language[sizeof ( out->language ) - 1] = '\0';
}


/**
 * @brief Registrovaný filtr zápisu: mzdisk_config_save() zapíše jeho kopii a cfg nechá beze změny.
 *
 * Jistí, že i panely, které volají mzdisk_config_save() přímo, zapíší
 * za otevřeného okna Settings zálohu místo náhledu (bug 2026-12-10-003).
 * Po odregistrování (NULL) se zapisuje cfg.
 */
static int test_config_save_filter ( void )
{
    char orig_dir[1024];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) TEST_FAIL ( "getcwd failed" );
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgflt" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    if ( chdir ( tmpdir ) != 0 ) {
        chdir ( orig_dir );
        TEST_FAIL ( "chdir to tmpdir failed" );
    }

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    strncpy ( cfg.language, "cs", sizeof ( cfg.language ) - 1 );

    static char filter_lang[] = "de";
    mzdisk_config_set_save_filter ( test_save_filter_lang, filter_lang );
    const bool ok1 = mzdisk_config_save ( &cfg );
    st_MZDISK_CONFIG l1;
    mzdisk_config_init ( &l1 );
    mzdisk_config_load ( &l1 );

    mzdisk_config_set_save_filter ( NULL, NULL );
    const bool ok2 = mzdisk_config_save ( &cfg );
    st_MZDISK_CONFIG l2;
    mzdisk_config_init ( &l2 );
    mzdisk_config_load ( &l2 );

    remove ( MZDISK_CONFIG_FILENAME );
    chdir ( orig_dir );
    rmdir ( tmpdir );

    TEST_ASSERT ( ok1 && ok2, "save ok" );
    TEST_ASSERT_EQ_STR ( l1.language, "de" );
    TEST_ASSERT_EQ_STR ( cfg.language, "cs" );
    TEST_ASSERT_EQ_STR ( l2.language, "cs" );
    return 0;
}


/**
 * @brief Registrovaný watch: vlastní zápis přes mzdisk_config_save() posune baseline, poll změnu nehlásí.
 *
 * Panely volají mzdisk_config_save() přímo, bez mzdisk_config_watch_mark_saved();
 * jejich zápis se dřív vyhodnotil jako externí změna.
 */
static int test_config_save_marks_watch ( void )
{
    char orig_dir[1024];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) TEST_FAIL ( "getcwd failed" );
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgwm" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    if ( chdir ( tmpdir ) != 0 ) {
        chdir ( orig_dir );
        TEST_FAIL ( "chdir to tmpdir failed" );
    }

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    const bool ok1 = mzdisk_config_save ( &cfg );
    st_MZDISK_CONFIG_WATCH w;
    mzdisk_config_watch_init ( &w, MZDISK_CONFIG_FILENAME );
    mzdisk_config_watch_mark_saved ( &w );

    /* jiná délka souboru: změna je vidět i bez nanosekund mtime */
    mzdisk_config_add_recent ( &cfg, "some/longer/path/disk.dsk" );
    mzdisk_config_set_save_watch ( &w );
    const bool ok2 = mzdisk_config_save ( &cfg );
    mzdisk_config_set_save_watch ( NULL );
    const bool changed = mzdisk_config_watch_poll ( &w, 1000 );

    remove ( MZDISK_CONFIG_FILENAME );
    chdir ( orig_dir );
    rmdir ( tmpdir );

    TEST_ASSERT ( ok1 && ok2, "save ok" );
    TEST_ASSERT ( !changed, "vlastní zápis se nehlásí jako externí změna" );
    return 0;
}


/** @brief Potlačený zápis nevytvoří soubor; po vypnutí potlačení se zapisuje. */
static int test_config_save_suppressed ( void )
{
    char orig_dir[1024];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) {
        TEST_FAIL ( "getcwd failed" );
    }
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgsup" ) == NULL ) {
        TEST_FAIL ( "mkdtemp failed" );
    }
    if ( chdir ( tmpdir ) != 0 ) {
        chdir ( orig_dir );
        TEST_FAIL ( "chdir to tmpdir failed" );
    }

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    mzdisk_config_set_save_suppressed ( true );
    bool ok_sup = mzdisk_config_save ( &cfg );
    FILE *f1 = fopen ( "mzdisk.ini", "rb" );
    bool exists_sup = ( f1 != NULL );
    if ( f1 ) fclose ( f1 );

    mzdisk_config_set_save_suppressed ( false );
    bool ok_on = mzdisk_config_save ( &cfg );
    FILE *f2 = fopen ( "mzdisk.ini", "rb" );
    bool exists_on = ( f2 != NULL );
    if ( f2 ) fclose ( f2 );

    remove ( "mzdisk.ini" );
    chdir ( orig_dir );
    rmdir ( tmpdir );

    TEST_ASSERT ( ok_sup, "suppressed save returns true" );
    TEST_ASSERT ( !exists_sup, "suppressed save must not create the file" );
    TEST_ASSERT ( ok_on, "normal save ok" );
    TEST_ASSERT ( exists_on, "normal save writes the file" );
    return 0;
}


/* ===================================================================
 *  Inicializace
 * =================================================================== */


/** @brief Ověří výchozí hodnoty po mzdisk_config_init(). */
static int test_config_init_defaults ( void )
{
    st_MZDISK_CONFIG cfg;
    memset ( &cfg, 0xAA, sizeof ( cfg ) );
    mzdisk_config_init ( &cfg );

    TEST_ASSERT_EQ_STR ( cfg.last_open_dir, "." );
    TEST_ASSERT_EQ_STR ( cfg.last_get_dir, "." );
    TEST_ASSERT_EQ_STR ( cfg.last_put_dir, "." );
    TEST_ASSERT_EQ_STR ( cfg.last_create_dir, "." );
    TEST_ASSERT_EQ_INT ( cfg.recent_count, 0 );
    TEST_ASSERT_EQ_STR ( cfg.language, "auto" );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, MZDISK_CONFIG_UI_SCALE_DEFAULT );
    TEST_ASSERT_EQ_INT ( cfg.boot_name_charset, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT_EQ_INT ( cfg.fsmz_name_charset, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT_EQ_INT ( cfg.export_dup_mode, MZDSK_EXPORT_DUP_ASK );
    TEST_ASSERT_EQ_INT ( cfg.dnd_dup_mode, MZDSK_EXPORT_DUP_ASK );
    TEST_ASSERT_EQ_INT ( cfg.open_in_new_window, 0 );

    for ( int i = 0; i < MZDISK_TAB_COUNT; i++ ) {
        TEST_ASSERT_EQ_INT ( cfg.tab_visible[i], 1 );
    }
    return 0;
}


/* ===================================================================
 *  MRU seznam
 * =================================================================== */


/** @brief Přidání jednoho souboru do MRU. */
static int test_config_add_recent_basic ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    mzdisk_config_add_recent ( &cfg, "/path/to/disk.dsk" );

    TEST_ASSERT_EQ_INT ( cfg.recent_count, 1 );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "/path/to/disk.dsk" );
    return 0;
}


/** @brief Nový soubor se přidá na první pozici, starší se posunou. */
static int test_config_add_recent_pushes_front ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    mzdisk_config_add_recent ( &cfg, "first.dsk" );
    mzdisk_config_add_recent ( &cfg, "second.dsk" );
    mzdisk_config_add_recent ( &cfg, "third.dsk" );

    TEST_ASSERT_EQ_INT ( cfg.recent_count, 3 );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "third.dsk" );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[1], "second.dsk" );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[2], "first.dsk" );
    return 0;
}


/** @brief Duplicitní cesta se přesune na začátek (deduplikace). */
static int test_config_add_recent_dedup ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    mzdisk_config_add_recent ( &cfg, "a.dsk" );
    mzdisk_config_add_recent ( &cfg, "b.dsk" );
    mzdisk_config_add_recent ( &cfg, "c.dsk" );

    mzdisk_config_add_recent ( &cfg, "a.dsk" );

    TEST_ASSERT_EQ_INT ( cfg.recent_count, 3 );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "a.dsk" );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[1], "c.dsk" );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[2], "b.dsk" );
    return 0;
}


/** @brief Soubor zapsaný s jinými oddělovači je týž soubor: v seznamu je jednou, s novým zápisem cesty. */
static int test_config_add_recent_same_file ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    mzdisk_config_add_recent ( &cfg, "/d/a.dsk" );
    mzdisk_config_add_recent ( &cfg, "/d/b.dsk" );
    /* zápisy ze starého mzdisk.ini */
    snprintf ( cfg.recent_files[2], MZDISK_CONFIG_PATH_MAX, "%s", "/d//a.dsk" );
    cfg.recent_count = 3;
    mzdisk_config_add_recent ( &cfg, cfg.recent_files[2] );
    TEST_ASSERT_EQ_INT ( cfg.recent_count, 2 );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "/d//a.dsk" );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[1], "/d/b.dsk" );

    /* i na prvním místě platí nový zápis */
    mzdisk_config_add_recent ( &cfg, "/d/a.dsk" );
    TEST_ASSERT_EQ_INT ( cfg.recent_count, 2 );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "/d/a.dsk" );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[2], "" );
    return 0;
}


/** @brief Přidání souboru, který už je první, seznam nezmění. */
static int test_config_add_recent_already_first ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    mzdisk_config_add_recent ( &cfg, "only.dsk" );
    mzdisk_config_add_recent ( &cfg, "only.dsk" );

    TEST_ASSERT_EQ_INT ( cfg.recent_count, 1 );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "only.dsk" );
    return 0;
}


/** @brief Přetečení MRU seznamu - nejstarší se zahodí. */
static int test_config_add_recent_overflow ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    char name[32];
    for ( int i = 0; i < MZDISK_CONFIG_RECENT_MAX; i++ ) {
        snprintf ( name, sizeof ( name ), "file%d.dsk", i );
        mzdisk_config_add_recent ( &cfg, name );
    }

    TEST_ASSERT_EQ_INT ( cfg.recent_count, MZDISK_CONFIG_RECENT_MAX );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "file9.dsk" );

    mzdisk_config_add_recent ( &cfg, "overflow.dsk" );

    TEST_ASSERT_EQ_INT ( cfg.recent_count, MZDISK_CONFIG_RECENT_MAX );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "overflow.dsk" );

    for ( int i = 0; i < cfg.recent_count; i++ ) {
        TEST_ASSERT_NEQ_STR ( cfg.recent_files[i], "file0.dsk" );
    }
    return 0;
}


/** @brief Vymazání MRU seznamu. */
static int test_config_clear_recent ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    mzdisk_config_add_recent ( &cfg, "a.dsk" );
    mzdisk_config_add_recent ( &cfg, "b.dsk" );
    TEST_ASSERT_EQ_INT ( cfg.recent_count, 2 );

    mzdisk_config_clear_recent ( &cfg );
    TEST_ASSERT_EQ_INT ( cfg.recent_count, 0 );
    return 0;
}


/* ===================================================================
 *  Save/Load roundtrip
 * =================================================================== */


/** @brief Uložení a načtení konfigurace přes INI soubor. */
static int test_config_save_load_roundtrip ( void )
{
    char orig_dir[1024];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) {
        TEST_FAIL ( "getcwd failed" );
    }

    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfg" ) == NULL ) {
        TEST_FAIL ( "mkdtemp failed" );
    }

    if ( chdir ( tmpdir ) != 0 ) {
        chdir ( orig_dir );
        TEST_FAIL ( "chdir to tmpdir failed" );
    }

    st_MZDISK_CONFIG cfg_out;
    mzdisk_config_init ( &cfg_out );
    strncpy ( cfg_out.last_open_dir, "/my/open/dir", MZDISK_CONFIG_PATH_MAX );
    strncpy ( cfg_out.last_get_dir, "/my/get/dir", MZDISK_CONFIG_PATH_MAX );
    strncpy ( cfg_out.language, "cs", MZDISK_CONFIG_LANG_MAX );
    cfg_out.ui_scale_percent = 125;
    cfg_out.tab_visible[MZDISK_TAB_HEXDUMP] = false;
    cfg_out.boot_name_charset = MZDSK_NAME_CHARSET_JP_UTF8;
    cfg_out.export_dup_mode = MZDSK_EXPORT_DUP_RENAME;
    cfg_out.dnd_dup_mode = MZDSK_EXPORT_DUP_OVERWRITE;
    cfg_out.open_in_new_window = true;

    mzdisk_config_add_recent ( &cfg_out, "recent1.dsk" );
    mzdisk_config_add_recent ( &cfg_out, "recent2.dsk" );

    bool saved = mzdisk_config_save ( &cfg_out );
    if ( !saved ) {
        remove ( "mzdisk.ini" );
        chdir ( orig_dir );
        rmdir ( tmpdir );
        TEST_FAIL ( "config save failed" );
    }

    st_MZDISK_CONFIG cfg_in;
    mzdisk_config_init ( &cfg_in );
    bool loaded = mzdisk_config_load ( &cfg_in );

    /* úklid před asserty, aby se vždy vrátili */
    remove ( "mzdisk.ini" );
    chdir ( orig_dir );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( loaded, 1 );
    TEST_ASSERT_EQ_STR ( cfg_in.last_open_dir, "/my/open/dir" );
    TEST_ASSERT_EQ_STR ( cfg_in.last_get_dir, "/my/get/dir" );
    TEST_ASSERT_EQ_STR ( cfg_in.language, "cs" );
    TEST_ASSERT_EQ_INT ( cfg_in.ui_scale_percent, 125 );
    TEST_ASSERT_EQ_INT ( cfg_in.tab_visible[MZDISK_TAB_HEXDUMP], 0 );
    TEST_ASSERT_EQ_INT ( cfg_in.boot_name_charset, MZDSK_NAME_CHARSET_JP_UTF8 );
    TEST_ASSERT_EQ_INT ( cfg_in.export_dup_mode, MZDSK_EXPORT_DUP_RENAME );
    TEST_ASSERT_EQ_INT ( cfg_in.dnd_dup_mode, MZDSK_EXPORT_DUP_OVERWRITE );
    TEST_ASSERT_EQ_INT ( cfg_in.open_in_new_window, 1 );
    TEST_ASSERT_EQ_INT ( cfg_in.recent_count, 2 );
    TEST_ASSERT_EQ_STR ( cfg_in.recent_files[0], "recent2.dsk" );
    TEST_ASSERT_EQ_STR ( cfg_in.recent_files[1], "recent1.dsk" );
    return 0;
}


/**
 * @brief Klíč tab_geometry_edit v mzdisk.ini se dál zapisuje i čte, i když panel Geometry Edit zanikl (D4).
 *
 * Starší mzdisk.ini s tímto klíčem musí jít načíst a nový zápis ho musí
 * zachovat, aby starší verze mzdisku nevzaly chybějící klíč jako změnu.
 */
static int test_config_tab_visible_geometry_edit_kept ( void )
{
    char orig_dir[1024];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) TEST_FAIL ( "getcwd failed" );
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfggeo" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    if ( chdir ( tmpdir ) != 0 ) {
        rmdir ( tmpdir );
        TEST_FAIL ( "chdir to tmpdir failed" );
    }

    st_MZDISK_CONFIG cfg_out;
    mzdisk_config_init ( &cfg_out );
    cfg_out.tab_visible[MZDISK_TAB_GEOMETRY_EDIT] = false;
    bool saved = mzdisk_config_save ( &cfg_out );

    /* zapsaný klíč v souboru */
    char text[4096] = "";
    FILE *f = fopen ( "mzdisk.ini", "r" );
    if ( f ) {
        size_t n = fread ( text, 1, sizeof ( text ) - 1, f );
        text[n] = '\0';
        fclose ( f );
    }

    st_MZDISK_CONFIG cfg_in;
    mzdisk_config_init ( &cfg_in );
    bool loaded = mzdisk_config_load ( &cfg_in );

    remove ( "mzdisk.ini" );
    chdir ( orig_dir );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( saved, 1 );
    TEST_ASSERT_EQ_INT ( loaded, 1 );
    TEST_ASSERT ( strstr ( text, "tab_geometry_edit=0" ) != NULL, "key written" );
    TEST_ASSERT_EQ_INT ( cfg_in.tab_visible[MZDISK_TAB_GEOMETRY_EDIT], 0 );
    TEST_ASSERT_EQ_INT ( cfg_in.tab_visible[MZDISK_TAB_GEOMETRY], 1 );
    return 0;
}


/* ===================================================================
 *  Watch (detekce externí změny mzdisk.ini)
 * =================================================================== */


/** @brief Vrátí směr pro práci - přepne CWD do tmpdir. */
static int watch_tmpdir_enter ( char *tmpdir, size_t size, char *orig_dir, size_t orig_size )
{
    if ( getcwd ( orig_dir, orig_size ) == NULL ) return -1;
    if ( test_make_tmpdir ( tmpdir, size, "watch" ) == NULL ) return -1;
    if ( chdir ( tmpdir ) != 0 ) { rmdir ( tmpdir ); return -1; }
    return 0;
}


/** @brief Úklid tmpdir - CWD zpět + smazání obsahu. */
static void watch_tmpdir_leave ( const char *tmpdir, const char *orig_dir )
{
    remove ( "mzdisk.ini" );
    chdir ( orig_dir );
    rmdir ( tmpdir );
}


/** @brief Watch init nad neexistujícím souborem - poll vrátí false bez pádu. */
static int test_watch_init_on_missing_file ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX], orig_dir[1024];
    if ( watch_tmpdir_enter ( tmpdir, sizeof ( tmpdir ), orig_dir, sizeof ( orig_dir ) ) != 0 ) {
        TEST_FAIL ( "tmpdir setup failed" );
    }

    st_MZDISK_CONFIG_WATCH w;
    mzdisk_config_watch_init ( &w, "mzdisk.ini" );
    mzdisk_config_watch_mark_saved ( &w );  /* soubor neexistuje */

    /* první poll nic nedetekuje (neexistuje) */
    bool changed = mzdisk_config_watch_poll ( &w, 10000 );

    watch_tmpdir_leave ( tmpdir, orig_dir );

    TEST_ASSERT_EQ_INT ( changed, 0 );
    TEST_ASSERT ( w.last_size == -1, "baseline zůstává neznámá" );
    return 0;
}


/** @brief Watch detekuje externí změnu (simulováno druhým save s jiným obsahem). */
static int test_watch_detects_external_change ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX], orig_dir[1024];
    if ( watch_tmpdir_enter ( tmpdir, sizeof ( tmpdir ), orig_dir, sizeof ( orig_dir ) ) != 0 ) {
        TEST_FAIL ( "tmpdir setup failed" );
    }

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    cfg.ui_scale_percent = 110;
    bool ok = mzdisk_config_save ( &cfg );

    st_MZDISK_CONFIG_WATCH w;
    mzdisk_config_watch_init ( &w, "mzdisk.ini" );
    mzdisk_config_watch_mark_saved ( &w );

    /* poll hned po save - žádná změna */
    bool ch1 = mzdisk_config_watch_poll ( &w, 10000 );

    /* externí zápis - jiná instance přepíše INI jinými hodnotami.
     * Sleep(1) zajistí rozdíl v mtime na FS s rozlišením 1s. */
    sleep ( 1 );
    cfg.ui_scale_percent = 130;
    strncpy ( cfg.language, "cs", MZDISK_CONFIG_LANG_MAX );
    bool ok2 = mzdisk_config_save ( &cfg );

    /* posuneme čas přes throttling okno (500 ms) */
    bool ch2 = mzdisk_config_watch_poll ( &w, 10700 );

    /* ověření, že reload dostane novou hodnotu */
    st_MZDISK_CONFIG cfg_in;
    mzdisk_config_init ( &cfg_in );
    bool loaded = mzdisk_config_load ( &cfg_in );

    watch_tmpdir_leave ( tmpdir, orig_dir );

    TEST_ASSERT_EQ_INT ( ok, 1 );
    TEST_ASSERT_EQ_INT ( ok2, 1 );
    TEST_ASSERT_EQ_INT ( ch1, 0 );
    TEST_ASSERT_EQ_INT ( ch2, 1 );
    TEST_ASSERT_EQ_INT ( loaded, 1 );
    TEST_ASSERT_EQ_INT ( cfg_in.ui_scale_percent, 130 );
    TEST_ASSERT_EQ_STR ( cfg_in.language, "cs" );
    return 0;
}


/** @brief Po vlastním save + mark_saved watch nedetekuje false-positive. */
static int test_watch_ignores_own_save ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX], orig_dir[1024];
    if ( watch_tmpdir_enter ( tmpdir, sizeof ( tmpdir ), orig_dir, sizeof ( orig_dir ) ) != 0 ) {
        TEST_FAIL ( "tmpdir setup failed" );
    }

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    mzdisk_config_save ( &cfg );

    st_MZDISK_CONFIG_WATCH w;
    mzdisk_config_watch_init ( &w, "mzdisk.ini" );
    mzdisk_config_watch_mark_saved ( &w );

    /* vlastní save + mark_saved - poll nesmí hlásit změnu */
    sleep ( 1 );
    cfg.ui_scale_percent = 120;
    mzdisk_config_save ( &cfg );
    mzdisk_config_watch_mark_saved ( &w );

    bool changed = mzdisk_config_watch_poll ( &w, 10000 );

    watch_tmpdir_leave ( tmpdir, orig_dir );

    TEST_ASSERT_EQ_INT ( changed, 0 );
    return 0;
}


/** @brief Throttling: poll v intervalu < poll_interval_ms vrátí false bez stat(). */
static int test_watch_throttle ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX], orig_dir[1024];
    if ( watch_tmpdir_enter ( tmpdir, sizeof ( tmpdir ), orig_dir, sizeof ( orig_dir ) ) != 0 ) {
        TEST_FAIL ( "tmpdir setup failed" );
    }

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    mzdisk_config_save ( &cfg );

    st_MZDISK_CONFIG_WATCH w;
    mzdisk_config_watch_init ( &w, "mzdisk.ini" );
    mzdisk_config_watch_mark_saved ( &w );

    /* první poll - provede skutečný stat(), aktualizuje last_check_ms */
    mzdisk_config_watch_poll ( &w, 10000 );

    /* následující poll v rámci throttle okna (< 500 ms) */
    bool ch = mzdisk_config_watch_poll ( &w, 10300 );

    watch_tmpdir_leave ( tmpdir, orig_dir );

    TEST_ASSERT_EQ_INT ( ch, 0 );
    return 0;
}


/** @brief Atomický save nenechá za sebou *.tmp.* soubory v úspěšném scénáři. */
static int test_atomic_save_no_partial ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX], orig_dir[1024];
    if ( watch_tmpdir_enter ( tmpdir, sizeof ( tmpdir ), orig_dir, sizeof ( orig_dir ) ) != 0 ) {
        TEST_FAIL ( "tmpdir setup failed" );
    }

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    bool ok = mzdisk_config_save ( &cfg );

    /* ověřit, že mzdisk.ini existuje a žádné *.tmp.* zbytky nejsou.
     * Použijeme fopen test na předpokládaný název. */
    char expected_tmp[128];
    snprintf ( expected_tmp, sizeof ( expected_tmp ), "mzdisk.ini.tmp.%d", (int) getpid () );
    FILE *ftmp = fopen ( expected_tmp, "rb" );
    bool tmp_present = ( ftmp != NULL );
    if ( ftmp ) fclose ( ftmp );

    FILE *fini = fopen ( "mzdisk.ini", "rb" );
    bool ini_present = ( fini != NULL );
    if ( fini ) fclose ( fini );

    if ( tmp_present ) remove ( expected_tmp );
    watch_tmpdir_leave ( tmpdir, orig_dir );

    TEST_ASSERT_EQ_INT ( ok, 1 );
    TEST_ASSERT_EQ_INT ( ini_present, 1 );
    TEST_ASSERT_EQ_INT ( tmp_present, 0 );
    return 0;
}


/* ===================================================================
 *  Edge cases
 * =================================================================== */


/** @brief NULL a prázdný řetězec se ignorují bez pádu. */
static int test_config_add_recent_null_empty ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    mzdisk_config_add_recent ( &cfg, "valid.dsk" );
    mzdisk_config_add_recent ( &cfg, NULL );
    mzdisk_config_add_recent ( &cfg, "" );
    mzdisk_config_add_recent ( NULL, "crash.dsk" );

    /* žádný pád, stav nezměněn */
    TEST_ASSERT_EQ_INT ( cfg.recent_count, 1 );
    TEST_ASSERT_EQ_STR ( cfg.recent_files[0], "valid.dsk" );
    return 0;
}


/** @brief Cesta blížící se MZDISK_CONFIG_PATH_MAX se ořízne. */
static int test_config_add_recent_long_path ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    /* cesta o délce MZDISK_CONFIG_PATH_MAX + 100 */
    char long_path[MZDISK_CONFIG_PATH_MAX + 100];
    memset ( long_path, 'A', sizeof ( long_path ) - 1 );
    long_path[sizeof ( long_path ) - 1] = '\0';

    mzdisk_config_add_recent ( &cfg, long_path );

    TEST_ASSERT_EQ_INT ( cfg.recent_count, 1 );
    /* cesta musí být oříznutá - nesmí přetéct buffer */
    TEST_ASSERT ( strlen ( cfg.recent_files[0] ) < MZDISK_CONFIG_PATH_MAX,
                  "path truncated to fit buffer" );
    return 0;
}


/** @brief clear_recent s NULL nespadne. */
static int test_config_clear_recent_null ( void )
{
    mzdisk_config_clear_recent ( NULL );
    /* žádný pád = OK */
    return 0;
}


/* ===================================================================
 *  Měřítko UI (ui_scale_percent)
 * =================================================================== */


/**
 * @brief Vytvoří dočasný adresář, zapíše do něj mzdisk.ini s daným obsahem
 *        a načte konfiguraci. Volitelně ji uloží zpět a vrátí obsah souboru.
 *
 * @param text Obsah mzdisk.ini.
 * @param cfg Výstupní konfigurace (init + load).
 * @param saved Výstupní buffer s obsahem souboru po uložení (nebo NULL).
 * @param saved_size Velikost bufferu saved.
 * @return 0 při úspěchu, -1 při chybě přípravy.
 */
static int load_ini_in_tmpdir ( const char *text, st_MZDISK_CONFIG *cfg,
                                char *saved, size_t saved_size )
{
    char orig_dir[1024];
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) return -1;
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgui" ) == NULL ) return -1;
    if ( chdir ( tmpdir ) != 0 ) return -1;

    FILE *w = fopen ( "mzdisk.ini", "wb" );
    if ( w ) {
        fputs ( text, w );
        fclose ( w );
    }
    mzdisk_config_init ( cfg );
    mzdisk_config_load ( cfg );
    if ( saved != NULL ) {
        mzdisk_config_save ( cfg );
        FILE *f = fopen ( "mzdisk.ini", "rb" );
        size_t n = 0;
        if ( f ) {
            n = fread ( saved, 1, saved_size - 1, f );
            fclose ( f );
        }
        saved[n] = '\0';
    }
    remove ( "mzdisk.ini" );
    chdir ( orig_dir );
    rmdir ( tmpdir );
    return 0;
}


/** @brief Výchozí měřítko UI je 100 %. */
static int test_config_ui_scale_default ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 100 );
    return 0;
}


/** @brief Hodnota 125 se uloží a znovu načte. */
static int test_config_ui_scale_roundtrip ( void )
{
    char orig_dir[1024];
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) TEST_FAIL ( "getcwd failed" );
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgui" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    if ( chdir ( tmpdir ) != 0 ) TEST_FAIL ( "chdir failed" );

    st_MZDISK_CONFIG out, in;
    mzdisk_config_init ( &out );
    out.ui_scale_percent = 125;
    bool saved = mzdisk_config_save ( &out );
    mzdisk_config_init ( &in );
    bool loaded = mzdisk_config_load ( &in );

    remove ( "mzdisk.ini" );
    chdir ( orig_dir );
    rmdir ( tmpdir );

    TEST_ASSERT ( saved && loaded, "save and load ok" );
    TEST_ASSERT_EQ_INT ( in.ui_scale_percent, 125 );
    return 0;
}


/** @brief Výchozí viditelnost detailu adresáře je zapnutá. */
static int test_config_dir_detail_default ( void )
{
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    TEST_ASSERT_EQ_INT ( cfg.dir_detail_visible, 1 );
    return 0;
}


/** @brief Vypnutý detail adresáře se uloží a znovu načte. */
static int test_config_dir_detail_roundtrip ( void )
{
    char orig_dir[1024];
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) TEST_FAIL ( "getcwd failed" );
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgdet" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    if ( chdir ( tmpdir ) != 0 ) TEST_FAIL ( "chdir failed" );

    st_MZDISK_CONFIG out, in;
    mzdisk_config_init ( &out );
    out.dir_detail_visible = false;
    bool saved = mzdisk_config_save ( &out );
    mzdisk_config_init ( &in );
    bool loaded = mzdisk_config_load ( &in );

    remove ( "mzdisk.ini" );
    chdir ( orig_dir );
    rmdir ( tmpdir );

    TEST_ASSERT ( saved && loaded, "save and load ok" );
    TEST_ASSERT_EQ_INT ( in.dir_detail_visible, 0 );
    return 0;
}


/** @brief Hodnoty mimo 75..150 se ořežou, nečíselná hodnota dá výchozí 100. */
static int test_config_ui_scale_clamped ( void )
{
    st_MZDISK_CONFIG cfg;

    TEST_ASSERT_EQ_INT ( load_ini_in_tmpdir ( "[settings]\nui_scale_percent=300\n", &cfg, NULL, 0 ), 0 );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 150 );
    TEST_ASSERT_EQ_INT ( load_ini_in_tmpdir ( "[settings]\nui_scale_percent=10\n", &cfg, NULL, 0 ), 0 );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 75 );
    TEST_ASSERT_EQ_INT ( load_ini_in_tmpdir ( "[settings]\nui_scale_percent=abc\n", &cfg, NULL, 0 ), 0 );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 100 );
    return 0;
}


/** @brief Staré klíče theme/font_family/font_size se ignorují a neukládají. */
static int test_config_legacy_keys_ignored ( void )
{
    st_MZDISK_CONFIG cfg;
    char buf[4096];
    TEST_ASSERT_EQ_INT ( load_ini_in_tmpdir ( "[settings]\nlanguage=cs\ntheme=2\nfont_family=1\nfont_size=40\n",
                                              &cfg, buf, sizeof ( buf ) ), 0 );
    TEST_ASSERT_EQ_STR ( cfg.language, "cs" );
    TEST_ASSERT_EQ_INT ( cfg.ui_scale_percent, 100 );
    TEST_ASSERT ( strstr ( buf, "theme=" ) == NULL, "theme key not saved" );
    TEST_ASSERT ( strstr ( buf, "font_family=" ) == NULL, "font_family key not saved" );
    TEST_ASSERT ( strstr ( buf, "font_size=" ) == NULL, "font_size key not saved" );
    TEST_ASSERT ( strstr ( buf, "ui_scale_percent=100" ) != NULL, "ui_scale_percent saved" );
    return 0;
}


/* ===================================================================
 *  Resolve export duplicate (P1.2)
 *
 *  Pracuje s hostitelským FS - každý test si vytvoří unikátní tmpdir.
 * =================================================================== */


/** @brief Vytvoří prázdný soubor na zadané cestě (pro detekci kolize). */
static void touch_file ( const char *path )
{
    FILE *f = fopen ( path, "wb" );
    if ( f ) fclose ( f );
}


/** @brief Připraví unikátní tmpdir pro test, vrátí jeho cestu (statický buf). */
static const char *make_tmpdir ( void )
{
    static char tmpdir[TEST_TMP_PATH_MAX];
    return test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "dup" );
}


/** @brief Neexistující soubor - funkce vrátí 0 a path se nezmění. */
static int test_resolve_dup_nonexistent ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/nope.txt", tmpdir );

    int r = mzdisk_config_resolve_export_dup ( path, sizeof ( path ), MZDSK_EXPORT_DUP_RENAME );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    /* path končí na "nope.txt" - nezměněno */
    TEST_ASSERT ( strstr ( path, "/nope.txt" ) != NULL, "path not changed for nonexistent file" );
    return 0;
}


/** @brief Existující soubor + OVERWRITE → 0, path se nezmění. */
static int test_resolve_dup_overwrite ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/exists.txt", tmpdir );
    touch_file ( path );

    char saved[512];
    strncpy ( saved, path, sizeof ( saved ) );

    int r = mzdisk_config_resolve_export_dup ( path, sizeof ( path ), MZDSK_EXPORT_DUP_OVERWRITE );

    remove ( saved );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( path, saved );
    return 0;
}


/** @brief Existující soubor + SKIP → 1. */
static int test_resolve_dup_skip ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/exists.txt", tmpdir );
    touch_file ( path );

    int r = mzdisk_config_resolve_export_dup ( path, sizeof ( path ), MZDSK_EXPORT_DUP_SKIP );

    remove ( path );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 1 );
    return 0;
}


/** @brief RENAME: NAME.EXT existuje → NAME~2.EXT. */
static int test_resolve_dup_rename_basic ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/FILE.EXT", tmpdir );
    touch_file ( path );

    char expected[512];
    snprintf ( expected, sizeof ( expected ), "%s/FILE~2.EXT", tmpdir );

    char orig[512];
    snprintf ( orig, sizeof ( orig ), "%s/FILE.EXT", tmpdir );

    int r = mzdisk_config_resolve_export_dup ( path, sizeof ( path ), MZDSK_EXPORT_DUP_RENAME );

    remove ( orig );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( path, expected );
    return 0;
}


/** @brief RENAME: NAME.EXT i NAME~2.EXT existují → NAME~3.EXT. */
static int test_resolve_dup_rename_multiple ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char p1[512], p2[512];
    snprintf ( p1, sizeof ( p1 ), "%s/FILE.EXT", tmpdir );
    snprintf ( p2, sizeof ( p2 ), "%s/FILE~2.EXT", tmpdir );
    touch_file ( p1 );
    touch_file ( p2 );

    char path[512];
    strncpy ( path, p1, sizeof ( path ) );

    char expected[512];
    snprintf ( expected, sizeof ( expected ), "%s/FILE~3.EXT", tmpdir );

    int r = mzdisk_config_resolve_export_dup ( path, sizeof ( path ), MZDSK_EXPORT_DUP_RENAME );

    remove ( p1 );
    remove ( p2 );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( path, expected );
    return 0;
}


/** @brief RENAME: jméno bez přípony (README → README~2). */
static int test_resolve_dup_rename_no_ext ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/README", tmpdir );
    touch_file ( path );

    char orig[512];
    strncpy ( orig, path, sizeof ( orig ) );

    char expected[512];
    snprintf ( expected, sizeof ( expected ), "%s/README~2", tmpdir );

    int r = mzdisk_config_resolve_export_dup ( path, sizeof ( path ), MZDSK_EXPORT_DUP_RENAME );

    remove ( orig );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( path, expected );
    return 0;
}


/**
 * @brief RENAME: tečka je v adresářové cestě, ne v názvu souboru.
 *
 * Např. `<tmp>/mzdsk_test_dup_XXXXXX.dir/FILE` - funkce nesmí
 * považovat tečku v adresářové cestě za oddělovač přípony.
 */
static int test_resolve_dup_rename_dot_in_dir ( void )
{
    char dirpath[256];
    if ( test_make_tmpdir ( dirpath, sizeof ( dirpath ), "dup" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );

    /* přejmenovat tmpdir na "<puvodni>.dir" */
    char dirdot[320];
    snprintf ( dirdot, sizeof ( dirdot ), "%s.dir", dirpath );
    if ( rename ( dirpath, dirdot ) != 0 ) {
        rmdir ( dirpath );
        TEST_FAIL ( "rename tmpdir failed" );
    }

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/FILE", dirdot );
    touch_file ( path );

    char orig[512];
    strncpy ( orig, path, sizeof ( orig ) );

    char expected[512];
    snprintf ( expected, sizeof ( expected ), "%s/FILE~2", dirdot );

    int r = mzdisk_config_resolve_export_dup ( path, sizeof ( path ), MZDSK_EXPORT_DUP_RENAME );

    remove ( orig );
    rmdir ( dirdot );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( path, expected );
    return 0;
}


/** @brief RENAME: malý buffer nepobere ~N suffix → -1. */
static int test_resolve_dup_rename_buffer_overflow ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char real_path[512];
    snprintf ( real_path, sizeof ( real_path ), "%s/F.X", tmpdir );
    touch_file ( real_path );

    /* buffer je o jeden znak větší než původní cesta - "F.X" má délku
     * (tmpdir + "/F.X"), takže buffer by musel být o ~3 znaky větší,
     * aby se vešlo "F~2.X". Použijeme buffer přesně delku original+2. */
    int orig_len = (int) strlen ( real_path );
    int buf_size = orig_len + 2;    /* max "F~2.X" bez '\0' se nevejde */

    char path[512];
    strncpy ( path, real_path, sizeof ( path ) );

    int r = mzdisk_config_resolve_export_dup ( path, buf_size, MZDSK_EXPORT_DUP_RENAME );

    remove ( real_path );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, -1 );
    return 0;
}


/** @brief RENAME pro neexistující soubor: funkce vrátí 0 i bez kolize. */
static int test_resolve_dup_rename_nonexistent ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/nope.txt", tmpdir );

    char saved[512];
    strncpy ( saved, path, sizeof ( saved ) );

    int r = mzdisk_config_resolve_export_dup ( path, sizeof ( path ), MZDSK_EXPORT_DUP_RENAME );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( path, saved );
    return 0;
}


/* ===================================================================
 *  Kandidát přejmenování mzdisk_config_export_rename_candidate()
 *
 *  Pracuje s hostitelským FS jako testy resolve_dup - každý test si
 *  vytvoří unikátní tmpdir.
 * =================================================================== */


/** @brief "x.com" existuje -> kandidát "x~2.com", zdroj zůstane beze změny. */
static int test_rename_candidate_basic ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/x.com", tmpdir );
    touch_file ( path );

    char saved[512];
    snprintf ( saved, sizeof ( saved ), "%s", path );

    char expected[512];
    snprintf ( expected, sizeof ( expected ), "%s/x~2.com", tmpdir );

    char out[512];
    int r = mzdisk_config_export_rename_candidate ( path, out, (int) sizeof ( out ) );

    /* kandidát se jen spočítá, soubor se nevytváří a zdroj zůstává */
    FILE *f = fopen ( path, "rb" );
    bool src_exists = ( f != NULL );
    if ( f ) fclose ( f );
    FILE *fc = fopen ( expected, "rb" );
    bool cand_exists = ( fc != NULL );
    if ( fc ) fclose ( fc );

    remove ( path );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( out, expected );
    TEST_ASSERT_EQ_STR ( path, saved );
    TEST_ASSERT ( src_exists, "source file must stay" );
    TEST_ASSERT ( !cand_exists, "candidate must not be created" );
    return 0;
}


/** @brief x.com i x~2.com existují -> kandidát "x~3.com". */
static int test_rename_candidate_skips_taken ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char p1[512], p2[512];
    snprintf ( p1, sizeof ( p1 ), "%s/x.com", tmpdir );
    snprintf ( p2, sizeof ( p2 ), "%s/x~2.com", tmpdir );
    touch_file ( p1 );
    touch_file ( p2 );

    char expected[512];
    snprintf ( expected, sizeof ( expected ), "%s/x~3.com", tmpdir );

    char out[512];
    int r = mzdisk_config_export_rename_candidate ( p1, out, (int) sizeof ( out ) );

    remove ( p1 );
    remove ( p2 );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( out, expected );
    return 0;
}


/** @brief Jméno bez přípony: "name" -> "name~2". */
static int test_rename_candidate_no_ext ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/name", tmpdir );
    touch_file ( path );

    char expected[512];
    snprintf ( expected, sizeof ( expected ), "%s/name~2", tmpdir );

    char out[512];
    int r = mzdisk_config_export_rename_candidate ( path, out, (int) sizeof ( out ) );

    remove ( path );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( out, expected );
    return 0;
}


/** @brief Tečka v adresáři není přípona: "d.d/name" -> "d.d/name~2". */
static int test_rename_candidate_dot_in_dir ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char dirdot[TEST_TMP_PATH_MAX + 16];
    snprintf ( dirdot, sizeof ( dirdot ), "%s/d.d", tmpdir );
#ifdef _WIN32
    int mk = mkdir ( dirdot );
#else
    int mk = mkdir ( dirdot, 0755 );
#endif
    if ( mk != 0 ) {
        rmdir ( tmpdir );
        TEST_FAIL ( "mkdir d.d failed" );
    }

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/name", dirdot );
    touch_file ( path );

    char expected[512];
    snprintf ( expected, sizeof ( expected ), "%s/name~2", dirdot );

    char out[512];
    int r = mzdisk_config_export_rename_candidate ( path, out, (int) sizeof ( out ) );

    remove ( path );
    rmdir ( dirdot );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, 0 );
    TEST_ASSERT_EQ_STR ( out, expected );
    return 0;
}


/** @brief Výstupní buffer o velikosti 4 nepobere kandidáta -> -1. */
static int test_rename_candidate_overflow ( void )
{
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    char path[512];
    snprintf ( path, sizeof ( path ), "%s/x.com", tmpdir );
    touch_file ( path );

    char out[4];
    int r = mzdisk_config_export_rename_candidate ( path, out, (int) sizeof ( out ) );

    remove ( path );
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( r, -1 );
    TEST_ASSERT_EQ_STR ( out, "" );
    return 0;
}


/** @brief Počet vnořených adresářů dlouhé cesty v test_resolve_dup_long_path. */
#define TEST_LONG_PATH_DEPTH 5

/** @brief Délka jména jednoho vnořeného adresáře dlouhé cesty (pod NAME_MAX 255). */
#define TEST_LONG_PATH_SEG 200


/**
 * @brief Existující soubor s cestou delší než MZDISK_CONFIG_PATH_MAX - 1, RENAME -> -1 a prázdná cesta.
 *
 * Cesta se nesmí oříznout na pracovní kopii (kandidát by patřil jinému
 * souboru). Soubor leží v TEST_LONG_PATH_DEPTH vnořených adresářích
 * se jmény o TEST_LONG_PATH_SEG znacích; na Windows se cesta zadává
 * s předponou "\\?\" (bez ní fopen() cestu nad MAX_PATH neotevře).
 * Na macOS se přeskočí: PATH_MAX je tam 1024, takový soubor vzniknout nemůže.
 */
static int test_resolve_dup_long_path ( void )
{
#ifdef __APPLE__
    printf ( "SKIP: macOS does not allow paths this long\n" );
    return 0;
#endif
    const char *tmpdir = make_tmpdir();
    if ( !tmpdir ) TEST_FAIL ( "mkdtemp failed" );

    static char path[2 * MZDISK_CONFIG_PATH_MAX];
#ifdef _WIN32
    char full[TEST_TMP_PATH_MAX];
    if ( _fullpath ( full, tmpdir, sizeof ( full ) ) == NULL ) {
        rmdir ( tmpdir );
        TEST_FAIL ( "_fullpath failed" );
    }
    snprintf ( path, sizeof ( path ), "\\\\?\\%s", full );
    const char sep = '\\';
#else
    snprintf ( path, sizeof ( path ), "%s", tmpdir );
    const char sep = '/';
#endif
    for ( char *p = path; *p != '\0'; p++ ) {
        if ( *p == '/' || *p == '\\' ) *p = sep;
    }

    char seg[TEST_LONG_PATH_SEG + 1];
    memset ( seg, 'a', TEST_LONG_PATH_SEG );
    seg[TEST_LONG_PATH_SEG] = '\0';
    size_t dir_len[TEST_LONG_PATH_DEPTH];
    int made = 0;
    for ( int i = 0; i < TEST_LONG_PATH_DEPTH; i++ ) {
        size_t len = strlen ( path );
        snprintf ( path + len, sizeof ( path ) - len, "%c%s", sep, seg );
#ifdef _WIN32
        if ( mkdir ( path ) != 0 ) break;
#else
        if ( mkdir ( path, 0755 ) != 0 ) break;
#endif
        dir_len[made++] = strlen ( path );
    }
    static char file[sizeof ( path ) + 16];
    snprintf ( file, sizeof ( file ), "%s%cx.com", path, sep );
    bool created = ( made == TEST_LONG_PATH_DEPTH );
    if ( created ) {
        FILE *f = fopen ( file, "wb" );
        created = ( f != NULL );
        if ( f ) fclose ( f );
    }

    static char work[sizeof ( file )];
    snprintf ( work, sizeof ( work ), "%s", file );
    const size_t len = strlen ( work );
    int r = created ? mzdisk_config_resolve_export_dup ( work, (int) sizeof ( work ), MZDSK_EXPORT_DUP_RENAME ) : -2;

    /* úklid od souboru přes vnořené adresáře k tmpdir */
    remove ( file );
    for ( int i = made - 1; i >= 0; i-- ) {
        path[dir_len[i]] = '\0';
        rmdir ( path );
    }
    rmdir ( tmpdir );

    TEST_ASSERT ( created, "long path file must be created" );
    TEST_ASSERT ( len >= MZDISK_CONFIG_PATH_MAX, "path must exceed MZDISK_CONFIG_PATH_MAX - 1" );
    TEST_ASSERT_EQ_INT ( r, -1 );
    TEST_ASSERT_EQ_STR ( work, "" );
    return 0;
}


/* === Spuštění === */


/* ===================================================================
 *  Adresář nastavení (mzdisk_config_set_dir)
 * =================================================================== */


/** @brief set_dir: NULL a "" = pracovní adresář, jinak "<dir>/mzdisk.ini"; příliš dlouhá cesta se odmítne. */
static int test_config_set_dir_paths ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgdir" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );

    int ok = 1;
    ok &= mzdisk_config_set_dir ( NULL );
    ok &= ( strcmp ( mzdisk_config_file_path (), "mzdisk.ini" ) == 0 );
    ok &= mzdisk_config_set_dir ( "" );
    ok &= ( strcmp ( mzdisk_config_file_path (), "mzdisk.ini" ) == 0 );

    char expected[512];
    snprintf ( expected, sizeof ( expected ), "%s/mzdisk.ini", tmpdir );
    ok &= mzdisk_config_set_dir ( tmpdir );
    ok &= ( strcmp ( mzdisk_config_file_path (), expected ) == 0 );

    char longdir[1101];
    memset ( longdir, 'a', sizeof ( longdir ) - 1 );
    longdir[sizeof ( longdir ) - 1] = '\0';
    ok &= !mzdisk_config_set_dir ( longdir );
    ok &= ( strcmp ( mzdisk_config_file_path (), expected ) == 0 );

    mzdisk_config_set_dir ( NULL );
    rmdir ( tmpdir );
    TEST_ASSERT ( ok, "set_dir paths" );
    return 0;
}


/**
 * @brief set_dir na hranici: "<dir>/mzdisk.ini" se ještě vejde do MZDISK_CONFIG_PATH_MAX,
 *        "<dir>/mzdisk.ini.tmp.<pid>" už ne. set_dir vrátí false a cesta se nezmění.
 */
static int test_config_set_dir_tmp_boundary ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgbnd" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );

    int ok = mzdisk_config_set_dir ( tmpdir );
    char expected[MZDISK_CONFIG_PATH_MAX];
    snprintf ( expected, sizeof ( expected ), "%s", mzdisk_config_file_path () );

    /* nejdelší adresář, pro který se ještě vejde "<dir>/mzdisk.ini" + koncová nula */
    const size_t dir_len = MZDISK_CONFIG_PATH_MAX - 1 - 1 - strlen ( MZDISK_CONFIG_FILENAME );
    char edge[MZDISK_CONFIG_PATH_MAX + 64];
    memset ( edge, 'a', dir_len );
    edge[dir_len] = '\0';

    ok &= !mzdisk_config_set_dir ( edge );
    ok &= ( strcmp ( mzdisk_config_file_path (), expected ) == 0 );

    mzdisk_config_set_dir ( NULL );
    rmdir ( tmpdir );
    TEST_ASSERT ( ok, "set_dir tmp boundary" );
    return 0;
}


/** @brief Uložení a načtení v adresáři s diakritikou; pracovní adresář zůstane čistý. */
static int test_config_save_load_in_utf8_dir ( void )
{
    char orig_dir[1024];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) TEST_FAIL ( "getcwd failed" );
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgu8" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char cfgdir[512], work[512];
    snprintf ( cfgdir, sizeof ( cfgdir ), "%s/Jiří", tmpdir );
    snprintf ( work, sizeof ( work ), "%s/work", tmpdir );
    int ok = ( mzdisk_fs_mkdir_p ( cfgdir ) == 0 ) && ( mzdisk_fs_mkdir_p ( work ) == 0 );
    if ( !ok || chdir ( work ) != 0 ) TEST_FAIL ( "setup failed" );

    ok &= mzdisk_config_set_dir ( cfgdir );
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    strncpy ( cfg.language, "cs", sizeof ( cfg.language ) - 1 );
    mzdisk_config_add_recent ( &cfg, "C:/a.dsk" );
    ok &= mzdisk_config_save ( &cfg );

    st_MZDISK_CONFIG l;
    mzdisk_config_init ( &l );
    ok &= mzdisk_config_load ( &l );
    ok &= ( strcmp ( l.language, "cs" ) == 0 );
    ok &= ( l.recent_count == 1 && strcmp ( l.recent_files[0], "C:/a.dsk" ) == 0 );

    ok &= !mzdisk_fs_is_file ( "mzdisk.ini" );
    ok &= mzdisk_fs_is_file ( mzdisk_config_file_path () );
    /* v adresáři nastavení nesmí zůstat dočasný soubor: smazat ini a rmdir musí projít */
    char ini[600];
    snprintf ( ini, sizeof ( ini ), "%s", mzdisk_config_file_path () );

    mzdisk_config_set_dir ( NULL );
    chdir ( orig_dir );
    mzdisk_fs_remove ( ini );
    ok &= ( test_rmdir_utf8 ( cfgdir ) == 0 );
    ok &= ( rmdir ( work ) == 0 );
    rmdir ( tmpdir );
    TEST_ASSERT ( ok, "save/load in UTF-8 dir" );
    return 0;
}


/** @brief Watch nad plnou cestou v adresáři s diakritikou zachytí cizí zápis. */
static int test_config_watch_in_dir_detects_external ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "cfgwt" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char cfgdir[512];
    snprintf ( cfgdir, sizeof ( cfgdir ), "%s/Jiří", tmpdir );
    int ok = ( mzdisk_fs_mkdir_p ( cfgdir ) == 0 );
    ok &= mzdisk_config_set_dir ( cfgdir );

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    ok &= mzdisk_config_save ( &cfg );

    st_MZDISK_CONFIG_WATCH w;
    mzdisk_config_watch_init ( &w, mzdisk_config_file_path () );
    mzdisk_config_watch_mark_saved ( &w );
    ok &= ( w.last_size > 0 );

    FILE *f = mzdisk_fs_fopen ( mzdisk_config_file_path (), "ab" );
    ok &= ( f != NULL );
    if ( f ) {
        fputs ( "# external\n", f );
        fclose ( f );
    }
    ok &= mzdisk_config_watch_poll ( &w, 10000 );

    char ini[600];
    snprintf ( ini, sizeof ( ini ), "%s", mzdisk_config_file_path () );
    mzdisk_config_set_dir ( NULL );
    mzdisk_fs_remove ( ini );
    ok &= ( test_rmdir_utf8 ( cfgdir ) == 0 );
    rmdir ( tmpdir );
    TEST_ASSERT ( ok, "watch in dir" );
    return 0;
}


/** @brief Pomocná: zapíše text do mzdisk.ini v adresáři nastavení; true při úspěchu. */
static bool test_write_ini ( const char *content, size_t len )
{
    FILE *f = mzdisk_fs_fopen ( mzdisk_config_file_path (), "wb" );
    if ( f == NULL ) return false;
    size_t w = fwrite ( content, 1, len, f );
    return fclose ( f ) == 0 && w == len;
}


/** @brief Pomocná: nastaví adresář nastavení na nový dočasný adresář; false při chybě. */
static bool test_places_setup ( char *tmpdir, size_t size, const char *name )
{
    if ( test_make_tmpdir ( tmpdir, size, name ) == NULL ) return false;
    return mzdisk_config_set_dir ( tmpdir );
}


/** @brief Pomocná: smaže mzdisk.ini a dočasný adresář a vrátí adresář nastavení na pracovní. */
static void test_places_cleanup ( const char *tmpdir )
{
    mzdisk_fs_remove ( mzdisk_config_file_path () );
    mzdisk_config_set_dir ( NULL );
    rmdir ( tmpdir );
}


/** @brief Roundtrip paměti dialogu včetně diakritiky: Recent, záložky, příznaky rozbalení. */
static int test_config_places_roundtrip_utf8 ( void )
{
    static st_MZDISK_CONFIG cfg, l;
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( !test_places_setup ( tmpdir, sizeof ( tmpdir ), "cfgpl" ) ) TEST_FAIL ( "setup failed" );

    char jiri[512];
    snprintf ( jiri, sizeof ( jiri ), "%s/Jiří", tmpdir );
    mzdisk_config_init ( &cfg );
    int ok = mzdisk_dirs_recent_push ( &cfg, "/data/b" );
    ok &= mzdisk_dirs_recent_push ( &cfg, jiri );
    const char *names[2] = { "Hry ž", "" };
    const char *paths[2] = { "/h/hry", jiri };
    int rej = 0;
    ok &= mzdisk_dirs_bookmarks_assign ( &cfg, names, paths, 2, &rej );
    cfg.places_bookmarks_open = true;
    cfg.places_recent_open = true;
    cfg.places_devices_open = false;
    ok &= mzdisk_config_save ( &cfg );

    mzdisk_config_init ( &l );
    ok &= mzdisk_config_load ( &l );
    ok &= ( l.recent_dir_count == 2 ) && strcmp ( l.recent_dirs[0], jiri ) == 0
          && strcmp ( l.recent_dirs[1], "/data/b" ) == 0;
    ok &= ( l.bookmark_count == 2 ) && strcmp ( l.bookmarks[0].name, "Hry ž" ) == 0
          && strcmp ( l.bookmarks[0].path, "/h/hry" ) == 0
          && strcmp ( l.bookmarks[1].name, "Jiří" ) == 0 && strcmp ( l.bookmarks[1].path, jiri ) == 0;
    ok &= l.places_bookmarks_open && l.places_recent_open && !l.places_devices_open;

    /* v souboru jsou očekávané řádky */
    static char text[8192];
    FILE *f = mzdisk_fs_fopen ( mzdisk_config_file_path (), "rb" );
    size_t n = ( f != NULL ) ? fread ( text, 1, sizeof ( text ) - 1, f ) : 0;
    if ( f != NULL ) fclose ( f );
    text[n] = '\0';
    ok &= ( strstr ( text, "recent_dir_1=" ) != NULL );
    ok &= ( strstr ( text, "bookmark_1=Hry ž\t/h/hry" ) != NULL );

    test_places_cleanup ( tmpdir );
    TEST_ASSERT ( ok, "places roundtrip" );
    return 0;
}


/** @brief Starý mzdisk.ini bez nových klíčů: prázdná paměť dialogu, výchozí příznaky. */
static int test_config_places_missing_keys ( void )
{
    static st_MZDISK_CONFIG l;
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( !test_places_setup ( tmpdir, sizeof ( tmpdir ), "cfgpm" ) ) TEST_FAIL ( "setup failed" );
    const char ini[] = "language=cs\n";
    int ok = test_write_ini ( ini, sizeof ( ini ) - 1 );

    mzdisk_config_init ( &l );
    ok &= mzdisk_config_load ( &l );
    ok &= ( l.recent_dir_count == 0 && l.bookmark_count == 0 );
    ok &= !l.places_bookmarks_open && !l.places_recent_open && l.places_devices_open;
    ok &= ( strcmp ( l.language, "cs" ) == 0 );

    test_places_cleanup ( tmpdir );
    TEST_ASSERT ( ok, "missing keys" );
    return 0;
}


/** @brief Řádek delší než buffer se zahodí celý; následující klíč se načte, ostatní pole zůstanou. */
static int test_config_overlong_line_skipped ( void )
{
    static st_MZDISK_CONFIG l, ref;
    static char ini[4096];
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( !test_places_setup ( tmpdir, sizeof ( tmpdir ), "cfgol" ) ) TEST_FAIL ( "setup failed" );
    int len = snprintf ( ini, sizeof ( ini ), "recent_dir_1=" );
    memset ( ini + len, 'a', 3000 );
    len += 3000;
    len += snprintf ( ini + len, sizeof ( ini ) - (size_t) len, "\nlanguage=cs\n" );
    int ok = test_write_ini ( ini, (size_t) len );

    mzdisk_config_init ( &l );
    mzdisk_config_init ( &ref );
    ok &= mzdisk_config_load ( &l );
    ok &= ( l.recent_dir_count == 0 );
    ok &= ( strcmp ( l.language, "cs" ) == 0 );
    strncpy ( ref.language, "cs", sizeof ( ref.language ) - 1 );
    ok &= ( memcmp ( &l, &ref, sizeof ( l ) ) == 0 );

    test_places_cleanup ( tmpdir );
    TEST_ASSERT ( ok, "overlong line" );
    return 0;
}


/** @brief Poškozené záložky: bez TAB a s prázdnou cestou se přeskočí, prázdné jméno se odvodí z cesty. */
static int test_config_bookmark_malformed ( void )
{
    static st_MZDISK_CONFIG l;
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( !test_places_setup ( tmpdir, sizeof ( tmpdir ), "cfgbm" ) ) TEST_FAIL ( "setup failed" );
    const char ini[] = "bookmark_1=bez_tabu\nbookmark_2=jméno\t\nbookmark_3=\t/h/x\n";
    int ok = test_write_ini ( ini, sizeof ( ini ) - 1 );

    mzdisk_config_init ( &l );
    ok &= mzdisk_config_load ( &l );
    ok &= ( l.bookmark_count == 1 );
    ok &= ( strcmp ( l.bookmarks[0].name, "x" ) == 0 ) && ( strcmp ( l.bookmarks[0].path, "/h/x" ) == 0 );

    test_places_cleanup ( tmpdir );
    TEST_ASSERT ( ok, "malformed bookmarks" );
    return 0;
}


/**
 * @brief Složka, ve které začne souborový dialog: zapamatovaná, jinak složka Open, jinak náhradní.
 *
 * Neexistující zapamatovaná složka se přeskočí (odpojený disk, smazaná složka).
 */
static int test_config_dialog_dir ( void )
{
    char tmp[TEST_TMP_PATH_MAX], a[TEST_TMP_PATH_MAX + 8], b[TEST_TMP_PATH_MAX + 8], gone[TEST_TMP_PATH_MAX + 8];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cfgdd" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    snprintf ( a, sizeof ( a ), "%s/a", tmp );
    snprintf ( b, sizeof ( b ), "%s/b", tmp );
    snprintf ( gone, sizeof ( gone ), "%s/gone", tmp );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_mkdir_p ( a ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_mkdir_p ( b ), 0 );

    static st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    mzdisk_config_set_dialog_fallback ( tmp );
    /* výchozí "." ve všech last_*_dir se nebere jako zapamatovaná složka */
    TEST_ASSERT_EQ_STR ( cfg.last_get_dir, "." );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), tmp );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, "./" ), tmp );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, NULL ), tmp );

    snprintf ( cfg.last_open_dir, sizeof ( cfg.last_open_dir ), "%s", a );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), a );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_open_dir ), a );

    snprintf ( cfg.last_get_dir, sizeof ( cfg.last_get_dir ), "%s", b );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), b );

    snprintf ( cfg.last_get_dir, sizeof ( cfg.last_get_dir ), "%s", gone );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), a );
    snprintf ( cfg.last_open_dir, sizeof ( cfg.last_open_dir ), "%s", gone );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), tmp );

    /* koncový oddělovač se ořízne, kořen zůstane */
    mzdisk_config_set_dialog_fallback ( "/Users/m/Documents/" );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), "/Users/m/Documents" );
    mzdisk_config_set_dialog_fallback ( "C:\\Users\\m\\" );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), "C:\\Users\\m" );
    mzdisk_config_set_dialog_fallback ( "C:\\" );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), "C:\\" );
    mzdisk_config_set_dialog_fallback ( "/" );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), "/" );
    mzdisk_config_set_dialog_fallback ( NULL );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( &cfg, cfg.last_get_dir ), "" );
    TEST_ASSERT_EQ_STR ( mzdisk_config_dialog_dir ( NULL, NULL ), "" );

    test_rmdir_utf8 ( a );
    test_rmdir_utf8 ( b );
    test_rmdir_utf8 ( tmp );
    return 0;
}


int main ( void )
{
    TEST_INIT();

    RUN_TEST ( test_config_init_defaults );
    RUN_TEST ( test_config_add_recent_basic );
    RUN_TEST ( test_config_add_recent_pushes_front );
    RUN_TEST ( test_config_add_recent_dedup );
    RUN_TEST ( test_config_add_recent_same_file );
    RUN_TEST ( test_config_add_recent_already_first );
    RUN_TEST ( test_config_add_recent_overflow );
    RUN_TEST ( test_config_clear_recent );
    RUN_TEST ( test_config_save_load_roundtrip );
    RUN_TEST ( test_config_tab_visible_geometry_edit_kept );
    RUN_TEST ( test_config_save_suppressed );
    RUN_TEST ( test_config_save_filter );
    RUN_TEST ( test_config_save_marks_watch );
    RUN_TEST ( test_config_ui_scale_default );
    RUN_TEST ( test_config_ui_scale_roundtrip );
    RUN_TEST ( test_config_ui_scale_clamped );
    RUN_TEST ( test_config_dir_detail_default );
    RUN_TEST ( test_config_dir_detail_roundtrip );
    RUN_TEST ( test_config_legacy_keys_ignored );
    RUN_TEST ( test_watch_init_on_missing_file );
    RUN_TEST ( test_watch_detects_external_change );
    RUN_TEST ( test_watch_ignores_own_save );
    RUN_TEST ( test_watch_throttle );
    RUN_TEST ( test_atomic_save_no_partial );
    RUN_TEST ( test_config_add_recent_null_empty );
    RUN_TEST ( test_config_add_recent_long_path );
    RUN_TEST ( test_config_clear_recent_null );

    RUN_TEST ( test_resolve_dup_nonexistent );
    RUN_TEST ( test_resolve_dup_overwrite );
    RUN_TEST ( test_resolve_dup_skip );
    RUN_TEST ( test_resolve_dup_rename_basic );
    RUN_TEST ( test_resolve_dup_rename_multiple );
    RUN_TEST ( test_resolve_dup_rename_no_ext );
    RUN_TEST ( test_resolve_dup_rename_dot_in_dir );
    RUN_TEST ( test_resolve_dup_rename_buffer_overflow );
    RUN_TEST ( test_resolve_dup_rename_nonexistent );

    RUN_TEST ( test_rename_candidate_basic );
    RUN_TEST ( test_rename_candidate_skips_taken );
    RUN_TEST ( test_rename_candidate_no_ext );
    RUN_TEST ( test_rename_candidate_dot_in_dir );
    RUN_TEST ( test_rename_candidate_overflow );
    RUN_TEST ( test_resolve_dup_long_path );

    RUN_TEST ( test_config_set_dir_paths );
    RUN_TEST ( test_config_set_dir_tmp_boundary );
    RUN_TEST ( test_config_save_load_in_utf8_dir );
    RUN_TEST ( test_config_watch_in_dir_detects_external );
    RUN_TEST ( test_config_places_roundtrip_utf8 );
    RUN_TEST ( test_config_places_missing_keys );
    RUN_TEST ( test_config_overlong_line_skipped );
    RUN_TEST ( test_config_bookmark_malformed );
    RUN_TEST ( test_config_dialog_dir );

    TEST_SUMMARY();
}
