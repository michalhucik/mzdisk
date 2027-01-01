/**
 * @file test_session.c
 * @brief Testy session lifecycle - otevření, zavření, reload, přepínání.
 *
 * Kompiluje disk_session.c + všechny panel .c soubory.
 * Testuje celý GUI workflow bez ImGui závislostí.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <sys/stat.h>
#include <utime.h>
#include "test_framework.h"

#include "disk_session.h"
#include "config.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/dsk/dsk.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "bg_job_test_backend.h"
#include "fx_disk.h"
#include "fx_qd.h"
/* přepínač jazyka (test_use_lang(), test_lang_restore()) a kontrola MZDISK_TEST_LOCALE_DIR */
#include "test_lang.h"
/* cesty v UTF-8 nezávisle na locale (test Save As do cesty s diakritikou) */
#include "fs_utf8.h"
#ifdef _WIN32
#include <windows.h>
#endif


static char s_tmpdir[256];
static int setup_tmpdir ( void ) {
    return test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "sess" ) != NULL ? 0 : -1;
}

/**
 * @brief Vytvoří DSK soubor na disku z paměťového obrazu.
 */
static int create_dsk_file ( const char *path, int ( *format_fn )( st_HANDLER *, uint8_t, uint8_t ),
                              uint8_t tracks, uint8_t sides )
{
    st_HANDLER h = {0};
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( format_fn ( &h, tracks, sides ) != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr ); return EXIT_FAILURE;
    }
    st_HANDLER fh; st_DRIVER fd;
    generic_driver_file_init ( &fd );
    if ( !generic_driver_open_file ( &fh, &fd, (char *) path, FILE_DRIVER_OPMODE_W ) ) {
        free ( h.spec.memspec.ptr ); return EXIT_FAILURE;
    }
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );
    return EXIT_SUCCESS;
}


/* ===================================================================
 *  Testy
 * =================================================================== */


/** @brief Init: active_id = 0, count = 0, next_id = 1. */
static int test_session_manager_init ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( (int) mgr.active_id, 0 );
    TEST_ASSERT_EQ_INT ( (int) mgr.next_id, 1 );
    TEST_ASSERT_EQ_INT ( mgr.count, 0 );
    TEST_ASSERT_NULL ( mzdisk_session_get_active ( &mgr ) );
    return 0;
}


/** @brief Open FSMZ disk -> close -> cleanup. */
static int test_session_open_close ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/s1.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 80, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );

    en_MZDSK_RES res = mzdisk_session_open ( &mgr, p );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mgr.count, 1 );

    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->is_open, 1 );
    TEST_ASSERT_EQ_INT ( s->has_disk, 1 );   /* LOADED stav */
    /* první otevřená session dostane id 1 a stane se primární */
    TEST_ASSERT_EQ_INT ( (int) s->id, 1 );
    TEST_ASSERT_EQ_INT ( (int) mgr.active_id, 1 );
    TEST_ASSERT_EQ_INT ( s->is_primary, 1 );

    uint64_t id = s->id;
    mzdisk_session_close_by_id ( &mgr, id );
    TEST_ASSERT_EQ_INT ( mgr.count, 0 );
    TEST_ASSERT_EQ_INT ( (int) mgr.active_id, 0 );

    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Obraz, jehož hlavička uvádí na konci neformátované stopy, se otevře a okno na to upozorní (bug 2027-01-01-001).
 *
 * FSMZ 40 válců na 2 strany s hlavičkou přepsanou na 80 válců (tsize
 * přebývajících stop je 0): session ho načte s 80 stopami, Info nese počet
 * vynechaných, stavový řádek po Open je "Open - 1 finding" a disk není dirty.
 * Stejný obraz bez zásahu do hlavičky dá "Open - OK".
 */
static int test_session_load_unformatted_tail ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/ut.dsk", s_tmpdir );
    TEST_ASSERT_OK ( create_dsk_file ( p, mzdsk_tools_format_basic, 40, 2 ) );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    char buf[128];

    /* bez zásahu: žádný nález */
    TEST_ASSERT_EQ_INT ( mzdisk_session_load_findings ( s ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->info_data.unformatted_tracks, 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load_findings ( s ), 0 );
    mzdisk_session_set_last_op_loaded ( s, "Open" );
    mzdisk_session_last_op_text ( s, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "Open - OK" );

    /* hlavička: 80 válců (offset 0x30), tabulka velikostí beze změny */
    FILE *f = fopen ( p, "r+b" );
    TEST_ASSERT_NOT_NULL ( f );
    const int wrote = ( fseek ( f, 0x30, SEEK_SET ) == 0 ) && ( fputc ( 80, f ) == 80 );
    fclose ( f );
    TEST_ASSERT ( wrote, "header patched" );

    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_FSMZ );
    TEST_ASSERT_EQ_INT ( s->info_data.total_tracks, 80 );
    TEST_ASSERT_EQ_INT ( s->info_data.unformatted_tracks, 80 );
    TEST_ASSERT_EQ_INT ( s->geometry_data.total_tracks, 80 );
    TEST_ASSERT_EQ_INT ( s->fsmz_data.is_loaded, 1 );
    TEST_ASSERT ( !s->is_dirty, "opening does not modify the disk" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load_findings ( s ), 1 );
    mzdisk_session_set_last_op_loaded ( s, "Open" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_WARN );
    mzdisk_session_last_op_text ( s, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "Open - 1 finding" );

    /* bez média a NULL */
    TEST_ASSERT_EQ_INT ( mzdisk_session_load_findings ( NULL ), 0 );
    mzdisk_session_set_last_op_loaded ( NULL, "Open" );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Open FSMZ -> detect_result.type = FSMZ. */
static int test_session_detect_fsmz ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/sf.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 80, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, p );

    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_FSMZ );

    /* panelová data naplněna */
    TEST_ASSERT_EQ_INT ( s->geometry_data.is_loaded, 1 );
    TEST_ASSERT_EQ_INT ( s->geometry_data.total_tracks, 160 );
    TEST_ASSERT_EQ_INT ( s->boot_data.is_loaded, 1 );
    TEST_ASSERT_EQ_INT ( s->fsmz_data.is_loaded, 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Open CP/M -> detect_result.type = CP/M. */
static int test_session_detect_cpm ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/sc.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_cpm_sd, 160, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, p );

    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_CPM );
    TEST_ASSERT_EQ_INT ( s->cpm_data.is_loaded, 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Nová prázdná session má aktivní panel Info. */
static int test_session_active_tab_default_info ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_INFO );
    mzdisk_session_close_all ( &mgr );
    return 0;
}


/** @brief Načtení disku nemění active_tab. */
static int test_session_active_tab_kept_on_load ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/at.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_cpm_sd, 160, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    s->active_tab = MZDISK_TAB_FS_DIR;
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_FS_DIR );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief has_fs_panels: false bez disku, true s CP/M diskem. */
static int test_session_has_fs_panels ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/hf.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_cpm_sd, 160, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( mzdisk_session_has_fs_panels ( s ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_session_has_fs_panels ( NULL ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_has_fs_panels ( s ), 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Otevřít 3 disky -> přepínat aktivní. */
static int test_session_multiple ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p1[512], p2[512], p3[512];
    snprintf ( p1, sizeof ( p1 ), "%s/m1.dsk", s_tmpdir );
    snprintf ( p2, sizeof ( p2 ), "%s/m2.dsk", s_tmpdir );
    snprintf ( p3, sizeof ( p3 ), "%s/m3.dsk", s_tmpdir );
    create_dsk_file ( p1, mzdsk_tools_format_basic, 40, 1 );
    create_dsk_file ( p2, mzdsk_tools_format_basic, 80, 2 );
    create_dsk_file ( p3, mzdsk_tools_format_cpm_sd, 160, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, p1 );
    mzdisk_session_open ( &mgr, p2 );
    mzdisk_session_open ( &mgr, p3 );

    TEST_ASSERT_EQ_INT ( mgr.count, 3 );
    /* poslední otevřený dostal id 3 a je aktivní */
    TEST_ASSERT_EQ_INT ( (int) mgr.active_id, 3 );

    /* id jsou monotónní a unikátní */
    TEST_ASSERT_EQ_INT ( (int) mgr.sessions[0].id, 1 );
    TEST_ASSERT_EQ_INT ( (int) mgr.sessions[1].id, 2 );
    TEST_ASSERT_EQ_INT ( (int) mgr.sessions[2].id, 3 );

    /* jen první se stala primární, ostatní jsou detached */
    TEST_ASSERT_EQ_INT ( mgr.sessions[0].is_primary, 1 );
    TEST_ASSERT_EQ_INT ( mgr.sessions[1].is_primary, 0 );
    TEST_ASSERT_EQ_INT ( mgr.sessions[2].is_primary, 0 );

    /* přepnout na první (id = 1) */
    mzdisk_session_set_active_by_id ( &mgr, 1 );
    TEST_ASSERT_EQ_INT ( (int) mgr.active_id, 1 );

    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    TEST_ASSERT_EQ_INT ( s->geometry_data.total_tracks, 40 );

    /* get_by_id najde libovolnou otevřenou */
    TEST_ASSERT_NOT_NULL ( mzdisk_session_get_by_id ( &mgr, 2 ) );
    TEST_ASSERT_NULL ( mzdisk_session_get_by_id ( &mgr, 999 ) );

    /* get_primary vrací stabilně první (id = 1) */
    st_MZDISK_SESSION *primary = mzdisk_session_get_primary ( &mgr );
    TEST_ASSERT_NOT_NULL ( primary );
    TEST_ASSERT_EQ_INT ( (int) primary->id, 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( p1 ); remove ( p2 ); remove ( p3 ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief close_by_id pro neexistující id vrátí false a nic nezmění (plán D3: false = busy nebo neexistuje).
 *
 * Neexistující id, id 0, NULL manažer a druhé zavření téže session dají
 * false; zavření existující session true.
 */
static int test_session_close_unknown_id ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    const uint64_t id = s->id;
    TEST_ASSERT_EQ_INT ( mgr.count, 1 );

    TEST_ASSERT ( !mzdisk_session_close_by_id ( &mgr, id + 99 ), "unknown id -> false" );
    TEST_ASSERT ( !mzdisk_session_close_by_id ( &mgr, 0 ), "id 0 -> false" );
    TEST_ASSERT ( !mzdisk_session_close_by_id ( NULL, id ), "NULL manager -> false" );
    TEST_ASSERT_EQ_INT ( mgr.count, 1 );
    TEST_ASSERT ( s->is_open, "session stays open" );

    TEST_ASSERT ( mzdisk_session_close_by_id ( &mgr, id ), "existing id -> true" );
    TEST_ASSERT_EQ_INT ( mgr.count, 0 );
    TEST_ASSERT ( !mzdisk_session_close_by_id ( &mgr, id ), "second close -> false" );
    mzdisk_session_close_all ( &mgr );
    return 0;
}


/** @brief Zavření aktivní -> výběr jiné session. */
static int test_session_close_selects_next ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p1[512], p2[512];
    snprintf ( p1, sizeof ( p1 ), "%s/n1.dsk", s_tmpdir );
    snprintf ( p2, sizeof ( p2 ), "%s/n2.dsk", s_tmpdir );
    create_dsk_file ( p1, mzdsk_tools_format_basic, 40, 1 );
    create_dsk_file ( p2, mzdsk_tools_format_basic, 80, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, p1 );
    mzdisk_session_open ( &mgr, p2 );

    /* zavřít aktivní (id = 2) */
    mzdisk_session_close_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( mgr.count, 1 );
    TEST_ASSERT_EQ_INT ( (int) mgr.active_id, 1 ); /* přepnul na session id 1 */

    mzdisk_session_close_all ( &mgr );
    remove ( p1 ); remove ( p2 ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Append -> reload -> geometrie aktualizována. */
static int test_session_reload_after_append ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/rl.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, p );

    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    TEST_ASSERT_EQ_INT ( s->geometry_data.total_tracks, 40 );

    /* append 5 stop přes panel API */
    s->geom_edit_data.at_count = 5;
    s->geom_edit_data.at_sectors = 16;
    s->geom_edit_data.at_ssize_idx = 1; /* 256B */
    s->geom_edit_data.at_order_idx = 0;
    TEST_ASSERT_OK ( panel_geom_edit_append_tracks ( &s->geom_edit_data, &s->disc ) );

    /* reload panelů (jako v reálném GUI workflow) */
    mzdisk_session_reload_panels ( s );

    TEST_ASSERT_EQ_INT ( s->geometry_data.total_tracks, 45 );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_FSMZ );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Save -> reopen -> data zachována. */
static int test_session_save_reopen ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/sv.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 80, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, p );

    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    s->is_dirty = true;

    en_MZDSK_RES res = mzdisk_session_save ( s );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->is_dirty, 0 );

    mzdisk_session_close_all ( &mgr );

    /* znovu otevřít */
    mzdisk_session_manager_init ( &mgr );
    res = mzdisk_session_open ( &mgr, p );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    s = mzdisk_session_get_active ( &mgr );
    TEST_ASSERT_EQ_INT ( s->geometry_data.total_tracks, 160 );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Textové popisy všech FS typů. */
static int test_session_fs_type_str ( void )
{
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str ( MZDSK_FS_FSMZ ), "FSMZ" );
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str ( MZDSK_FS_CPM ), "CP/M" );
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str ( MZDSK_FS_MRS ), "MRS" );
    TEST_ASSERT_NOT_NULL ( mzdisk_session_fs_type_str ( MZDSK_FS_UNKNOWN ) );
    TEST_ASSERT_NOT_NULL ( mzdisk_session_fs_type_str ( MZDSK_FS_BOOT_ONLY ) );
    return 0;
}


/** @brief Detailní FS typ s CP/M SD/HD/P-CP/M80 rozlišením. */
static int test_session_fs_type_str_detail ( void )
{
    st_MZDSK_DETECT_RESULT r;
    memset ( &r, 0, sizeof ( r ) );

    /* FSMZ */
    r.type = MZDSK_FS_FSMZ;
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str_detail ( &r ), "FSMZ" );

    /* CP/M SD */
    r.type = MZDSK_FS_CPM;
    r.cpm_format = MZDSK_CPM_FORMAT_SD;
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str_detail ( &r ), "CP/M SD" );

    /* CP/M HD */
    r.cpm_format = MZDSK_CPM_FORMAT_HD;
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str_detail ( &r ), "CP/M HD" );

    /* Sharp P-CP/M80 */
    r.cpm_format = MZDSK_CPM_FORMAT_PCPM80;
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str_detail ( &r ), "P-CP/M80" );

    /* MRS */
    r.type = MZDSK_FS_MRS;
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str_detail ( &r ), "MRS" );

    /* Boot only */
    r.type = MZDSK_FS_BOOT_ONLY;
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str_detail ( &r ), "Boot only" );

    /* Unknown */
    r.type = MZDSK_FS_UNKNOWN;
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str_detail ( &r ), "Unknown" );

    /* NULL -> Unknown */
    TEST_ASSERT_EQ_STR ( mzdisk_session_fs_type_str_detail ( NULL ), "Unknown" );

    return 0;
}


/** @brief Nastavení poslední operace. */
static int test_session_set_last_op ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/lo.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, p );

    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );

    /* počáteční stav: žádná operace */
    TEST_ASSERT_EQ_INT ( s->last_op_status, 0 );

    /* nastavit OK; každé nastavení zvýší last_op_seq (rám podle něj nepřepíše výsledek panelu) */
    const uint32_t seq0 = s->last_op_seq;
    mzdisk_session_set_last_op ( s, 1, "Save" );
    TEST_ASSERT_EQ_INT ( (int) ( s->last_op_seq - seq0 ), 1 );
    TEST_ASSERT_EQ_INT ( s->last_op_status, 1 );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Save" );

    /* čísla jsou "bez čísla" */
    TEST_ASSERT_EQ_INT ( s->last_op_count, -1 );
    TEST_ASSERT_EQ_INT ( s->last_op_done, -1 );
    TEST_ASSERT_EQ_INT ( s->last_op_total, -1 );

    /* nastavit FAILED; čísla z předchozí operace s počtem se vrátí na -1 */
    mzdisk_session_set_last_op_count ( s, LAST_OP_WARN, "Check Extents", 3, 1, 2 );
    TEST_ASSERT_EQ_INT ( s->last_op_count, 3 );
    TEST_ASSERT_EQ_INT ( s->last_op_done, 1 );
    TEST_ASSERT_EQ_INT ( s->last_op_total, 2 );
    mzdisk_session_set_last_op ( s, 2, "Put" );
    TEST_ASSERT_EQ_INT ( (int) ( s->last_op_seq - seq0 ), 3 );
    TEST_ASSERT_EQ_INT ( s->last_op_status, 2 );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Put" );
    TEST_ASSERT_EQ_INT ( s->last_op_count, -1 );
    TEST_ASSERT_EQ_INT ( s->last_op_done, -1 );
    TEST_ASSERT_EQ_INT ( s->last_op_total, -1 );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Text stavového řádku z poslední operace (mzdisk_session_last_op_text(), D6).
 *
 * OK a FAILED "<op> - OK/FAILED", s done/total "<op> (d/t) - OK", WARN
 * s počtem souborů v jednotném i množném čísle, NONE prázdný řetězec,
 * malý buffer oříznutý bez přetečení. Test běží v locale "C" (msgid = text).
 */
static int test_session_last_op_text ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    char buf[128];

    /* nová session: žádná operace, čísla -1 */
    TEST_ASSERT_EQ_INT ( s->last_op_count, -1 );
    TEST_ASSERT_EQ_INT ( s->last_op_done, -1 );
    TEST_ASSERT_EQ_INT ( s->last_op_total, -1 );
    strcpy ( buf, "x" );
    mzdisk_session_last_op_text ( s, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "" );

    mzdisk_session_set_last_op ( s, LAST_OP_OK, "Save" );
    mzdisk_session_last_op_text ( s, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "Save - OK" );

    mzdisk_session_set_last_op ( s, LAST_OP_FAILED, "Open" );
    mzdisk_session_last_op_text ( s, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "Open - FAILED" );

    mzdisk_session_set_last_op_count ( s, LAST_OP_OK, "DnD Copy", -1, 2, 3 );
    mzdisk_session_last_op_text ( s, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "DnD Copy (2/3) - OK" );

    mzdisk_session_set_last_op_count ( s, LAST_OP_WARN, "Check Extents", 1, -1, -1 );
    mzdisk_session_last_op_text ( s, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "Check Extents - 1 file with errors" );

    mzdisk_session_set_last_op_count ( s, LAST_OP_WARN, "Check Extents", 3, -1, -1 );
    mzdisk_session_last_op_text ( s, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "Check Extents - 3 files with errors" );

    /* NONE: prázdný text i s uloženým názvem */
    mzdisk_session_set_last_op ( s, LAST_OP_NONE, "Save" );
    strcpy ( buf, "x" );
    mzdisk_session_last_op_text ( s, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "" );

    /* malý buffer (8 B): oříznutí bez přetečení, strážní bajty za ním zůstanou */
    char small[16];
    memset ( small, 'Z', sizeof ( small ) );
    mzdisk_session_set_last_op_count ( s, LAST_OP_WARN, "Check Extents", 3, -1, -1 );
    mzdisk_session_last_op_text ( s, small, 8 );
    TEST_ASSERT_EQ_INT ( (int) strlen ( small ), 7 );
    TEST_ASSERT ( strncmp ( small, "Check E", 7 ) == 0, "truncated prefix" );
    for ( int i = 8; i < (int) sizeof ( small ); i++ ) {
        TEST_ASSERT ( small[i] == 'Z', "no write past size" );
    }

    /* NULL vstupy bez pádu */
    mzdisk_session_last_op_text ( NULL, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "" );
    mzdisk_session_last_op_text ( s, NULL, 16 );
    mzdisk_session_last_op_text ( s, buf, 0 );

    mzdisk_session_close_all ( &mgr );
    return 0;
}


/** @brief create_empty vytvoří EMPTY session (okno bez disku). */
static int test_session_create_empty ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );

    /* allow_primary=true: první session se stane primární */
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->is_open, 1 );     /* slot obsazený */
    TEST_ASSERT_EQ_INT ( s->has_disk, 0 );    /* ale bez disku */
    TEST_ASSERT_EQ_INT ( s->is_primary, 1 );  /* první se stala primární */
    TEST_ASSERT_EQ_INT ( (int) s->id, 1 );
    TEST_ASSERT_EQ_INT ( (int) mgr.active_id, 1 );
    TEST_ASSERT_EQ_INT ( mgr.count, 1 );

    /* další create_empty s allow_primary=true, ale primární už je -> detached */
    st_MZDISK_SESSION *s2 = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s2 );
    TEST_ASSERT_EQ_INT ( s2->is_open, 1 );
    TEST_ASSERT_EQ_INT ( s2->has_disk, 0 );
    TEST_ASSERT_EQ_INT ( s2->is_primary, 0 );
    TEST_ASSERT_EQ_INT ( (int) s2->id, 2 );

    mzdisk_session_close_all ( &mgr );
    return 0;
}


/**
 * @brief Nová session má chybový modál zavřený a prázdný, i když předchozí
 *        session ve stejném slotu měla chybu otevřenou.
 */
static int test_session_error_dialog_closed_by_default ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );

    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( !s->error_dialog.open, "error dialog must be closed" );
    TEST_ASSERT_NULL ( s->error_dialog.title_msgid );
    TEST_ASSERT_EQ_INT ( s->error_dialog.file[0], '\0' );
    TEST_ASSERT_EQ_INT ( s->error_dialog.reason_text[0], '\0' );

    /* otevřená chyba nesmí přežít zavření session a obsazení slotu znovu */
    mzdisk_dlg_error_set_text ( &s->error_dialog, "Open failed", "C:/x.dsk", "Reason", NULL );
    TEST_ASSERT ( s->error_dialog.open, "error dialog set" );
    mzdisk_session_close_all ( &mgr );

    st_MZDISK_SESSION *s2 = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s2 );
    TEST_ASSERT ( s2 == s, "slot reused" );
    TEST_ASSERT ( !s2->error_dialog.open, "error dialog must be closed in new session" );
    TEST_ASSERT_NULL ( s2->error_dialog.title_msgid );
    TEST_ASSERT_EQ_INT ( s2->error_dialog.file[0], '\0' );
    TEST_ASSERT_EQ_INT ( s2->error_dialog.reason_text[0], '\0' );

    mzdisk_session_close_all ( &mgr );
    return 0;
}


/** @brief allow_primary=false: new session je vždy detached, i bez primární. */
static int test_session_create_empty_force_detached ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );

    /* Bez primární, ale allow_primary=false -> přesto detached. */
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, false );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->is_primary, 0 );

    mzdisk_session_close_all ( &mgr );
    return 0;
}


/**
 * @brief Session předá inverzi podle FS Hexdumpu, Geometry i Info, po load i po reload_panels
 *        (bug 2026-12-14-006): P-CP/M80 10x512 a MRS celý disk, CP/M SD jen boot stopa.
 */
static int test_session_fs_inversion_to_views ( void )
{
    static const en_FX_KIND kinds[3] = { FX_PCPM80_10, FX_MRS, FX_CPM_SD };
    static const bool expect_all[3] = { true, true, false };
    for ( int k = 0; k < 3; k++ ) {
        st_FX fx;
        memset ( &fx, 0, sizeof ( fx ) );
        if ( fx_open ( &fx, kinds[k] ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }
        /* přípravek MRS vytvoří FS jen v paměti: do souboru ho uložit, session čte soubor */
        TEST_ASSERT_EQ_INT ( mzdsk_disc_save ( &fx.disc ), MZDSK_RES_OK );

        static st_MZDISK_SESSION_MANAGER mgr;
        mzdisk_session_manager_init ( &mgr );
        st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
        TEST_ASSERT_NOT_NULL ( s );
        TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, fx.path ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( s->detect_result.type, fx.detect.type );

        for ( int pass = 0; pass < 2; pass++ ) {
            TEST_ASSERT_EQ_INT ( s->hexdump_data.fs_all_inverted, expect_all[k] );
            TEST_ASSERT_EQ_INT ( s->hexdump_data.track, 0 );
            TEST_ASSERT_EQ_INT ( s->hexdump_data.invert, expect_all[k] );   /* stopa 0 není 16x256 */
            TEST_ASSERT_EQ_INT ( s->geometry_data.tracks[0].is_inverted, expect_all[k] );
            TEST_ASSERT ( s->geometry_data.tracks[1].is_inverted, "boot track" );
            TEST_ASSERT_EQ_INT ( s->info_data.rules[0].is_inverted, expect_all[k] );
            mzdisk_session_reload_panels ( s );
        }

        mzdisk_session_close_all ( &mgr );
        fx_close ( &fx );
    }
    return 0;
}


/** @brief load načte DSK do existující EMPTY session. */
static int test_session_load_into_empty ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/le.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 80, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );

    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->has_disk, 0 );

    en_MZDSK_RES res = mzdisk_session_load ( s, p );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->has_disk, 1 );    /* LOADED stav */
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_FSMZ );
    TEST_ASSERT_EQ_INT ( s->geometry_data.total_tracks, 160 );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief load nad session s diskem nahradí disk (replace). */
static int test_session_load_replace ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p1[512], p2[512];
    snprintf ( p1, sizeof ( p1 ), "%s/r1.dsk", s_tmpdir );
    snprintf ( p2, sizeof ( p2 ), "%s/r2.dsk", s_tmpdir );
    create_dsk_file ( p1, mzdsk_tools_format_basic, 40, 1 );
    create_dsk_file ( p2, mzdsk_tools_format_cpm_sd, 160, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, p1 );

    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_FSMZ );
    uint64_t orig_id = s->id;

    /* load do stejné session - disk se zamění, session zůstává */
    en_MZDSK_RES res = mzdisk_session_load ( s, p2 );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( (int) s->id, (int) orig_id );  /* id stabilní */
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_CPM );
    TEST_ASSERT_EQ_INT ( mgr.count, 1 );  /* pořád 1 session */
    /* disk otevřený mimo session a přesunutý do ní: odkazy musí mířit do session */
    TEST_ASSERT ( s->disc.sector_info_cb_data == &s->disc, "sector_info_cb_data points to session disc" );
    TEST_ASSERT ( s->disc.filename == s->filepath, "disc filename points to session path" );

    mzdisk_session_close_all ( &mgr );
    remove ( p1 ); remove ( p2 ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Zapíše do souboru data, která nejsou platný DSK obraz.
 *
 * @param path Cesta k vytvářenému souboru.
 * @return 0 při úspěchu, -1 při chybě zápisu.
 */
static int create_invalid_file ( const char *path )
{
    FILE *f = fopen ( path, "wb" );
    if ( !f ) return -1;
    static const char junk[] = "This is not a DSK image, just some text.\n";
    for ( int i = 0; i < 64; i++ ) fwrite ( junk, 1, sizeof ( junk ) - 1, f );
    fclose ( f );
    return 0;
}


/**
 * @brief Společné tělo testů I1: neúspěšný load do session s diskem disk zachová.
 *
 * Session má načtený FSMZ disk s neuloženými změnami (is_dirty). Load
 * souboru @p bad_path musí selhat a nechat session beze změny: disk
 * (has_disk, is_dirty, cesta, display_name, typ FS) i obsah paměťové
 * kopie zůstávají a disk jde dál číst (bug 2026-12-10-007).
 *
 * @param mgr       Inicializovaný session manager (session do něj test otevře).
 * @param good_path Cesta k platnému FSMZ DSK.
 * @param bad_path  Cesta k chybějícímu nebo neplatnému souboru.
 * @return 0 = OK, 1 = selhání.
 */
static int check_failed_load_keeps_disk ( st_MZDISK_SESSION_MANAGER *mgr,
                                          const char *good_path, const char *bad_path )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, good_path ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    s->is_dirty = true;  /* neuložená paměťová kopie, jediná */

    char name_before[sizeof ( s->display_name )];
    snprintf ( name_before, sizeof ( name_before ), "%s", s->display_name );
    st_HANDLER *handler_before = s->disc.handler;

    TEST_ASSERT ( mzdisk_session_load ( s, bad_path ) != MZDSK_RES_OK, "load must fail" );
    TEST_ASSERT_EQ_INT ( s->has_disk, 1 );
    TEST_ASSERT_EQ_INT ( s->is_dirty, 1 );
    TEST_ASSERT_EQ_STR ( s->filepath, good_path );
    TEST_ASSERT_EQ_STR ( s->display_name, name_before );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_FSMZ );
    TEST_ASSERT ( s->disc.handler == handler_before, "disk handler kept" );
    TEST_ASSERT ( s->disc.filename == s->filepath, "disc filename points to session path" );

    /* disk je dál použitelný */
    uint8_t buf[256];
    TEST_ASSERT_EQ_INT ( mzdsk_disc_read_sector_sized ( &s->disc, 0, 1, buf, sizeof ( buf ) ), MZDSK_RES_OK );
    return 0;
}


/** @brief I1 (a): load chybějícího souboru do session s diskem zachová disk, has_disk i cestu. */
static int test_session_load_missing_keeps_disk ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512], missing[512];
    snprintf ( p, sizeof ( p ), "%s/km.dsk", s_tmpdir );
    snprintf ( missing, sizeof ( missing ), "%s/gone.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    int rc = check_failed_load_keeps_disk ( &mgr, p, missing );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return rc;
}


/** @brief I1 (b): load neplatného souboru do session s diskem zachová disk, has_disk i cestu. */
static int test_session_load_invalid_keeps_disk ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512], bad[512];
    snprintf ( p, sizeof ( p ), "%s/ki.dsk", s_tmpdir );
    snprintf ( bad, sizeof ( bad ), "%s/bad.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );
    if ( create_invalid_file ( bad ) ) TEST_FAIL ( "invalid file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    int rc = check_failed_load_keeps_disk ( &mgr, p, bad );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); remove ( bad ); rmdir ( s_tmpdir );
    return rc;
}


/**
 * @brief I3: Raw I/O stav je výchozí po create_empty i po úspěšném load.
 *
 * Po create_empty má Put "Whole file" zaškrtnuté a okno zavřené. Okno
 * otevřené nad starým diskem (se zastaralou geometrií max_track) se
 * úspěšným load jiného disku zavře a stav se vrátí na výchozí; neúspěšný
 * load stav nemění (disk zůstal). Bug 2026-12-10-008.
 */
static int test_session_raw_io_state_on_load ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p1[512], p2[512], missing[512];
    snprintf ( p1, sizeof ( p1 ), "%s/ri1.dsk", s_tmpdir );
    snprintf ( p2, sizeof ( p2 ), "%s/ri2.dsk", s_tmpdir );
    snprintf ( missing, sizeof ( missing ), "%s/rimiss.dsk", s_tmpdir );
    create_dsk_file ( p1, mzdsk_tools_format_basic, 80, 2 );
    create_dsk_file ( p2, mzdsk_tools_format_cpm_sd, 160, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );

    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.put_whole_file, 1 );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.is_open, 0 );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.start_sector, 1 );

    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p1 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.put_whole_file, 1 );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.is_open, 0 );

    /* Raw I/O otevřené nad prvním diskem (160 stop) */
    panel_raw_io_open_from_hexdump ( &s->raw_io_data, &s->hexdump_data, RAW_IO_ACTION_PUT );
    s->raw_io_data.put_whole_file = false;
    TEST_ASSERT_EQ_INT ( s->raw_io_data.is_open, 1 );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.max_track, 159 );

    /* neúspěšný load: disk zůstal, okno Raw I/O také */
    TEST_ASSERT ( mzdisk_session_load ( s, missing ) != MZDSK_RES_OK, "load must fail" );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.is_open, 1 );

    /* úspěšný load jiného disku: okno zavřené, stav výchozí */
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p2 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.is_open, 0 );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.put_whole_file, 1 );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.max_track, 0 );
    TEST_ASSERT_EQ_INT ( s->raw_io_data.show_put_confirm, 0 );

    mzdisk_session_close_all ( &mgr );
    remove ( p1 ); remove ( p2 ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief M5: čeká nejvýš jedna odložená akce; novější požadavek nahradí starší.
 *
 * Souběh křížku okna (pending_close) a Open jiného disku (pending_open_path)
 * nesmí po Save / Don't Save provést obojí (načíst disk a nechat viset
 * zavření). take_pending vrátí jedinou akci a vynuluje obě.
 */
static int test_session_pending_single_action ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    char path[MZDISK_MAX_PATH];

    /* bez požadavku nic */
    TEST_ASSERT_EQ_INT ( mzdisk_session_take_pending ( s, path, sizeof ( path ) ), MZDISK_PENDING_NONE );

    /* Open, pak zavření: platí zavření, cesta zmizí */
    mzdisk_session_request_pending_open ( s, "C:/a.dsk" );
    TEST_ASSERT_EQ_STR ( s->pending_open_path, "C:/a.dsk" );
    mzdisk_session_request_pending_close ( s );
    TEST_ASSERT_EQ_INT ( s->pending_close, 1 );
    TEST_ASSERT_EQ_INT ( s->pending_open_path[0], '\0' );
    TEST_ASSERT_EQ_INT ( mzdisk_session_take_pending ( s, path, sizeof ( path ) ), MZDISK_PENDING_CLOSE );
    TEST_ASSERT_EQ_INT ( s->pending_close, 0 );
    TEST_ASSERT_EQ_INT ( s->pending_open_path[0], '\0' );

    /* zavření, pak Open: platí Open s cestou, zavření zmizí */
    mzdisk_session_request_pending_close ( s );
    mzdisk_session_request_pending_open ( s, "C:/b.dsk" );
    TEST_ASSERT_EQ_INT ( s->pending_close, 0 );
    path[0] = '\0';
    TEST_ASSERT_EQ_INT ( mzdisk_session_take_pending ( s, path, sizeof ( path ) ), MZDISK_PENDING_OPEN );
    TEST_ASSERT_EQ_STR ( path, "C:/b.dsk" );
    TEST_ASSERT_EQ_INT ( s->pending_close, 0 );
    TEST_ASSERT_EQ_INT ( s->pending_open_path[0], '\0' );
    TEST_ASSERT_EQ_INT ( mzdisk_session_take_pending ( s, path, sizeof ( path ) ), MZDISK_PENDING_NONE );

    /* i ručně nastavené oba příznaky (starší kód) vrátí jedinou akci a vynulují se */
    s->pending_close = true;
    snprintf ( s->pending_open_path, sizeof ( s->pending_open_path ), "%s", "C:/c.dsk" );
    TEST_ASSERT ( mzdisk_session_take_pending ( s, path, sizeof ( path ) ) != MZDISK_PENDING_NONE, "one action" );
    TEST_ASSERT_EQ_INT ( s->pending_close, 0 );
    TEST_ASSERT_EQ_INT ( s->pending_open_path[0], '\0' );

    /* Cancel zruší obojí */
    mzdisk_session_request_pending_open ( s, "C:/d.dsk" );
    mzdisk_session_cancel_pending ( s );
    TEST_ASSERT_EQ_INT ( mzdisk_session_take_pending ( s, path, sizeof ( path ) ), MZDISK_PENDING_NONE );

    mzdisk_session_close_all ( &mgr );
    return 0;
}


/**
 * @brief M6: Save As přepíše cestu session až po úspěšném uložení.
 *
 * Uložení do neexistujícího adresáře selže a session si ponechá původní
 * cestu, display_name, disc.filename i is_dirty. Úspěšné Save As cestu
 * přepíše, vyčistí is_dirty a soubor jde znovu otevřít.
 */
static int test_session_save_as ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512], bad[600], dst[512];
    snprintf ( p, sizeof ( p ), "%s/sa.dsk", s_tmpdir );
    snprintf ( bad, sizeof ( bad ), "%s/no-such-dir/sa2.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/sa3.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, p ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    TEST_ASSERT_NOT_NULL ( s );
    s->is_dirty = true;
    char name_before[sizeof ( s->display_name )];
    snprintf ( name_before, sizeof ( name_before ), "%s", s->display_name );

    /* selhání: nic se nemění */
    TEST_ASSERT ( mzdisk_session_save_as ( &mgr, s, bad ) != MZDSK_RES_OK, "save to missing dir fails" );
    TEST_ASSERT_EQ_STR ( s->filepath, p );
    TEST_ASSERT_EQ_STR ( s->display_name, name_before );
    TEST_ASSERT ( s->disc.filename == s->filepath, "disc filename points to session path" );
    TEST_ASSERT_EQ_INT ( s->is_dirty, 1 );

    /* úspěch: nová cesta, čistý stav */
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_as ( &mgr, s, dst ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( s->filepath, dst );
    TEST_ASSERT ( strncmp ( s->display_name, "sa3.dsk (", 9 ) == 0, "display_name follows new file" );
    TEST_ASSERT ( s->disc.filename == s->filepath, "disc filename points to session path" );
    TEST_ASSERT_EQ_INT ( s->is_dirty, 0 );

    mzdisk_session_close_all ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    mzdisk_session_close_all ( &mgr );
    remove ( p ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


#ifdef _WIN32
/**
 * @brief Smaže prázdný adresář s cestou v UTF-8 (RemoveDirectoryW; jen úklid testu).
 * @param path Cesta v UTF-8.
 */
static void rmdir_utf8 ( const char *path )
{
    wchar_t w[512];
    if ( MultiByteToWideChar ( CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, w, 512 ) > 0 ) (void) RemoveDirectoryW ( w );
}


/**
 * @brief Tělo testu Save As do cest s diakritikou (locale už nastavené volajícím).
 *
 * Uloží DSK nejdřív do `<tmp>/žabka.dsk` (adresář ASCII: s kódovou stránkou
 * ANSI uložení tiše vytvoří "Ĺľabka.dsk" a ohlásí úspěch, případ z bugu),
 * pak do `<tmp>/Jiří/žabka.dsk` (zkomolený adresář neexistuje, uložení
 * selže). Pokaždé ověří širokým API, že soubor zadaného jména vznikl,
 * a znovu ho otevře přes session (otevření jde úzkým fopen() v generic_driver
 * jako uložení). Nakonec soubor nahradí jiným obrazem a ověří, že ho Save
 * pozná jako změněný (bug 2026-12-17-002).
 *
 * @return 0 = OK, 1 = selhání (uklizeno).
 */
static int save_as_utf8_body ( void )
{
    char src[512], dir[512], dst[2][600], changed[512];
    snprintf ( changed, sizeof ( changed ), "%s/changed.dsk", s_tmpdir );
    create_dsk_file ( changed, mzdsk_tools_format_cpm_sd, 40, 2 );
    snprintf ( src, sizeof ( src ), "%s/u.dsk", s_tmpdir );
    snprintf ( dir, sizeof ( dir ), "%s/Ji\xc5\x99\xc3\xad", s_tmpdir );        /* Jiří */
    snprintf ( dst[0], sizeof ( dst[0] ), "%s/\xc5\xbe" "abka.dsk", s_tmpdir );  /* žabka.dsk */
    snprintf ( dst[1], sizeof ( dst[1] ), "%s/\xc5\xbe" "abka.dsk", dir );
    create_dsk_file ( src, mzdsk_tools_format_basic, 40, 1 );
    int rc = ( mzdisk_fs_mkdir_p ( dir ) == 0 ) ? 0 : 1;
    if ( rc ) printf ( "\n    FAIL: mkdir %s", dir );
    static st_MZDISK_SESSION_MANAGER mgr;
    for ( int i = 0; ( i < 2 ) && ( rc == 0 ); i++ ) {
        rc = 1;
        mzdisk_session_manager_init ( &mgr );
        if ( mzdisk_session_open ( &mgr, src ) != MZDSK_RES_OK ) {
            printf ( "\n    FAIL: open source DSK" );
        } else if ( mzdisk_session_save_as ( &mgr, mzdisk_session_get_active ( &mgr ), dst[i] ) != MZDSK_RES_OK ) {
            printf ( "\n    FAIL: Save As to %s", dst[i] );
        } else if ( !mzdisk_fs_is_file ( dst[i] ) ) {
            printf ( "\n    FAIL: %s not created (name mangled by the CRT code page)", dst[i] );
        } else {
            mzdisk_session_close_all ( &mgr );
            if ( mzdisk_session_open ( &mgr, dst[i] ) != MZDSK_RES_OK ) {
                printf ( "\n    FAIL: reopen %s", dst[i] );
            } else if ( mzdisk_fs_copy_file ( changed, dst[i] ) != 0
                        || mzdisk_session_save ( mzdisk_session_get_active ( &mgr ) ) == MZDSK_RES_OK
                        || !mzdisk_session_save_refused ( mzdisk_session_get_active ( &mgr ) ) ) {
                /* bug 2026-12-17-002: změna souboru se pozná i v cestě mimo ASCII */
                printf ( "\n    FAIL: changed file %s not noticed", dst[i] );
            } else {
                rc = 0;
            }
        }
        mzdisk_session_close_all ( &mgr );
    }
    (void) mzdisk_fs_remove ( dst[0] );
    (void) mzdisk_fs_remove ( dst[1] );
    remove ( src );
    remove ( changed );
    rmdir_utf8 ( dir );
    rmdir ( s_tmpdir );
    return rc;
}


/**
 * @brief Bug 2026-12-15-004: Save As DSK do cesty s diakritikou při jazyku "auto".
 *
 * Napodobí spuštění z Průzkumníka (bez LC_ALL, LC_CTYPE, LC_MESSAGES a LANG,
 * které nastavuje shell MSYS2) a jazyk "auto": bez i18n_crt_utf8() by
 * kódová stránka CRT byla ANSI a uložení by vytvořilo soubor se zkomoleným
 * jménem. Proměnné prostředí a jazyk "en" se obnoví i při selhání.
 */
static int test_session_save_as_utf8_auto ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    static const char *vars[] = { "LC_ALL", "LC_CTYPE", "LC_MESSAGES", "LANG" };
    enum { N_VARS = sizeof ( vars ) / sizeof ( vars[0] ) };
    char saved[N_VARS][256];
    bool had[N_VARS];
    for ( int i = 0; i < N_VARS; i++ ) {
        const char *v = getenv ( vars[i] );
        had[i] = ( v != NULL );
        snprintf ( saved[i], sizeof ( saved[i] ), "%s", v ? v : "" );
        (void) _putenv_s ( vars[i], "" );
    }
    i18n_set_language ( "auto" );
    const int rc = save_as_utf8_body ();
    for ( int i = 0; i < N_VARS; i++ ) {
        if ( had[i] ) (void) _putenv_s ( vars[i], saved[i] );
    }
    test_lang_restore ();
    return rc;
}
#endif


/**
 * @brief Bug 009: po selhaném Save zůstane obnovovací kopie; Save As jinam uspěje
 *        a kopii původního souboru nesmaže.
 */
static int test_session_save_as_keeps_rescue_after_failed_save ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512], dst[512], rescue[1100];
    snprintf ( p, sizeof ( p ), "%s/rs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/rs_new.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, p ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &mgr );
    TEST_ASSERT_NOT_NULL ( s );
    s->is_dirty = true;

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, -1 );
    en_MZDSK_RES res = mzdisk_session_save ( s );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_DSK_ERROR );
    const char *rp = mzdsk_disc_rescue_path ( &s->disc );
    TEST_ASSERT_NOT_NULL ( rp );
    TEST_ASSERT_NOT_NULL ( mzdsk_disc_save_error_detail ( &s->disc ) );
    snprintf ( rescue, sizeof ( rescue ), "%s", rp );

    TEST_ASSERT_EQ_INT ( mzdisk_session_save_as ( &mgr, s, dst ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( s->filepath, dst );
    FILE *f = fopen ( rescue, "rb" );
    TEST_ASSERT_NOT_NULL ( f );
    if ( f ) fclose ( f );

    mzdisk_session_close_all ( &mgr );
    remove ( rescue ); remove ( p ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Překročení MZDISK_MAX_SESSIONS: 17. otevření vrátí NO_SPACE. */
static int test_session_max_boundary ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/mx.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );

    /* otevřít max slotů */
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        en_MZDSK_RES res = mzdisk_session_open ( &mgr, p );
        TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    }
    TEST_ASSERT_EQ_INT ( mgr.count, MZDISK_MAX_SESSIONS );

    /* další otevření musí selhat */
    en_MZDSK_RES res = mzdisk_session_open ( &mgr, p );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_NO_SPACE );
    TEST_ASSERT_EQ_INT ( mgr.count, MZDISK_MAX_SESSIONS );

    /* stejně tak create_empty */
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, false );
    TEST_ASSERT_NULL ( s );
    TEST_ASSERT_EQ_INT ( mgr.count, MZDISK_MAX_SESSIONS );

    /* zavření uvolní slot a další open funguje */
    st_MZDISK_SESSION *first = mzdisk_session_get_by_id ( &mgr, 1 );
    TEST_ASSERT_NOT_NULL ( first );
    mzdisk_session_close_by_id ( &mgr, 1 );
    TEST_ASSERT_EQ_INT ( mgr.count, MZDISK_MAX_SESSIONS - 1 );

    res = mzdisk_session_open ( &mgr, p );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mgr.count, MZDISK_MAX_SESSIONS );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Id jsou monotónní i napříč open/close cyklemy. */
static int test_session_id_monotonic ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof ( p ), "%s/id.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );

    mzdisk_session_open ( &mgr, p );
    mzdisk_session_open ( &mgr, p );
    mzdisk_session_open ( &mgr, p );
    TEST_ASSERT_EQ_INT ( (int) mgr.sessions[0].id, 1 );
    TEST_ASSERT_EQ_INT ( (int) mgr.sessions[1].id, 2 );
    TEST_ASSERT_EQ_INT ( (int) mgr.sessions[2].id, 3 );

    /* zavřít prostřední (id=2), slot [1] uvolněn */
    mzdisk_session_close_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( mgr.sessions[1].is_open, 0 );

    /* nová session recykluje slot [1], ale dostane nové id 4 */
    mzdisk_session_open ( &mgr, p );
    TEST_ASSERT_EQ_INT ( mgr.sessions[1].is_open, 1 );
    TEST_ASSERT_EQ_INT ( (int) mgr.sessions[1].id, 4 );

    /* get_by_id ignoruje staré id */
    TEST_ASSERT_NULL ( mzdisk_session_get_by_id ( &mgr, 2 ) );
    TEST_ASSERT_NOT_NULL ( mzdisk_session_get_by_id ( &mgr, 4 ) );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Počet volání testovacího callbacku uvolnění. */
static int s_release_calls = 0;
/** @brief Session z posledního volání testovacího callbacku uvolnění. */
static st_MZDISK_SESSION *s_release_last = NULL;
/** @brief has_disk session v okamžiku posledního volání (disk ještě nesmí být zavřený). */
static bool s_release_had_disk = false;

/**
 * @brief Testovací callback uvolnění: zapíše počet volání, session a její has_disk.
 *
 * @param session Session předaná z disk_session.c.
 */
static void test_release_hook ( st_MZDISK_SESSION *session )
{
    s_release_calls++;
    s_release_last = session;
    s_release_had_disk = session->has_disk;
}


/**
 * @brief Tělo testu callbacku uvolnění (viz test_session_release_hook()).
 *
 * @param mgr     Inicializovaný session manager; po návratu v něm mohou
 *                zůstat otevřené session (úklid dělá volající).
 * @param p1      Cesta k prvnímu platnému DSK.
 * @param p2      Cesta k druhému platnému DSK.
 * @param missing Cesta k neexistujícímu souboru.
 * @return 0 = OK, 1 = selhání. Callback zůstává zaregistrovaný i po
 *         selhání - odregistruje ho volající.
 */
static int release_hook_body ( st_MZDISK_SESSION_MANAGER *mgr, const char *p1, const char *p2,
                               const char *missing )
{
    s_release_calls = 0;
    s_release_last = NULL;

    /* první načtení (open = create_empty + load) */
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p1 ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s_release_calls, 1 );
    TEST_ASSERT ( s_release_last == s, "callback dostal načítanou session" );

    /* náhrada disku v session: callback ještě se starým diskem */
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p2 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_release_calls, 2 );
    TEST_ASSERT ( s_release_had_disk, "callback před uklizením starého disku" );

    /* neúspěšné načtení: callback i tak */
    TEST_ASSERT ( mzdisk_session_load ( s, missing ) != MZDSK_RES_OK, "chybějící soubor selže" );
    TEST_ASSERT_EQ_INT ( s_release_calls, 3 );
    TEST_ASSERT_EQ_INT ( s->has_disk, 1 );   /* disk zůstává (bug 2026-12-10-007) */

    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p1 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_release_calls, 4 );

    mzdisk_session_reload_panels ( s );
    TEST_ASSERT_EQ_INT ( s_release_calls, 5 );

    /* zavření: callback s ještě otevřeným diskem */
    mzdisk_session_close_by_id ( mgr, s->id );
    TEST_ASSERT_EQ_INT ( s_release_calls, 6 );
    TEST_ASSERT ( s_release_last == s, "callback dostal zavíranou session" );
    TEST_ASSERT ( s_release_had_disk, "callback před zavřením disku" );

    /* close_all: jednou za každou otevřenou session */
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p1 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p2 ), MZDSK_RES_OK );
    s_release_calls = 0;
    mzdisk_session_close_all ( mgr );
    TEST_ASSERT_EQ_INT ( s_release_calls, 2 );

    /* bez callbacku nic */
    mzdisk_session_set_release_hook ( NULL );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p1 ), MZDSK_RES_OK );
    mzdisk_session_close_all ( mgr );
    TEST_ASSERT_EQ_INT ( s_release_calls, 2 );

    return 0;
}


/**
 * @brief Callback uvolnění se volá při load (i neúspěšném), reload_panels, close_by_id a close_all.
 *
 * Panel FSMZ/CP/M/MRS v něm uvolňuje file-static dialogy session (bug
 * 2026-12-10-004: zastaralé potvrzení Format nad jiným diskem po
 * recyklaci slotu). Bez registrovaného callbacku se nic nevolá.
 * Callback, session i soubory se uklidí i při selhání některého assertu.
 */
static int test_session_release_hook ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p1[512], p2[512], missing[512];
    snprintf ( p1, sizeof ( p1 ), "%s/rh1.dsk", s_tmpdir );
    snprintf ( p2, sizeof ( p2 ), "%s/rh2.dsk", s_tmpdir );
    snprintf ( missing, sizeof ( missing ), "%s/missing.dsk", s_tmpdir );
    create_dsk_file ( p1, mzdsk_tools_format_basic, 40, 1 );
    create_dsk_file ( p2, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_set_release_hook ( test_release_hook );

    const int rc = release_hook_body ( &mgr, p1, p2, missing );

    /* úklid i při selhání: callback nesmí zůstat pro další testy */
    mzdisk_session_set_release_hook ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( p1 ); remove ( p2 ); rmdir ( s_tmpdir );
    return rc;
}


/**
 * @brief Tělo: close_disk_by_id v primární session zavře jen disk, okno zůstane EMPTY (bug 2026-12-10-001).
 *
 * @param mgr Inicializovaný manager s registrovaným test_release_hook().
 * @param p Cesta k platnému DSK.
 * @return 0 = OK, 1 = selhání.
 */
static int close_disk_primary_body ( st_MZDISK_SESSION_MANAGER *mgr, const char *p )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_primary ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    const uint64_t id = s->id;

    /* detached okno s diskem: musí zůstat beze změny */
    st_MZDISK_SESSION *d = mzdisk_session_create_empty ( mgr, false );
    TEST_ASSERT_NOT_NULL ( d );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( d, p ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mgr->count, 2 );

    /* stav vázaný na zavíraný disk */
    s->is_dirty = true;
    s->active_tab = MZDISK_TAB_HEXDUMP;
    mzdisk_session_set_last_op ( s, LAST_OP_OK, "Open" );
    mzdisk_dlg_error_set_text ( &s->error_dialog, "Open failed", "C:/x.dsk", "Reason", NULL );
    mgr->active_id = d->id;

    s_release_calls = 0;
    TEST_ASSERT ( mzdisk_session_close_disk_by_id ( mgr, id ), "close disk -> true" );

    /* hlavní okno má dál svou primární session, teď prázdnou */
    TEST_ASSERT ( mzdisk_session_get_primary ( mgr ) == s, "primary session stays" );
    TEST_ASSERT_EQ_INT ( (int) s->id, (int) id );
    TEST_ASSERT_EQ_INT ( s->is_open, 1 );
    TEST_ASSERT_EQ_INT ( s->is_primary, 1 );
    TEST_ASSERT_EQ_INT ( s->has_disk, 0 );
    TEST_ASSERT_EQ_INT ( s->is_dirty, 0 );
    TEST_ASSERT_EQ_INT ( s->window_number, 0 );
    TEST_ASSERT_EQ_INT ( s->window_open, 1 );
    TEST_ASSERT_EQ_INT ( s->filepath[0], '\0' );
    TEST_ASSERT_EQ_STR ( s->display_name, "New Window" );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_INFO );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_NONE );
    TEST_ASSERT ( !s->error_dialog.open, "error dialog of the closed disk dropped" );
    TEST_ASSERT_EQ_INT ( s->cpm_data.filter_user, -1 );
    TEST_ASSERT_EQ_INT ( mgr->count, 2 );
    /* akce přišla z hlavního okna: to je teď aktivní */
    TEST_ASSERT_EQ_INT ( (int) mgr->active_id, (int) id );
    /* callback uvolnění jednou, ještě s otevřeným diskem */
    TEST_ASSERT_EQ_INT ( s_release_calls, 1 );
    TEST_ASSERT ( s_release_last == s, "callback got the primary session" );
    TEST_ASSERT ( s_release_had_disk, "callback before the disk was closed" );

    /* detached okno nedotčené */
    TEST_ASSERT_EQ_INT ( d->is_open, 1 );
    TEST_ASSERT_EQ_INT ( d->has_disk, 1 );
    TEST_ASSERT_EQ_INT ( d->is_primary, 0 );

    /* do hlavního okna jde znovu otevřít disk */
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->has_disk, 1 );
    TEST_ASSERT ( mzdisk_session_get_primary ( mgr ) == s, "disk loads into the main window" );
    return 0;
}

/** @brief Close Disk v hlavním okně ponechá primární session ve stavu EMPTY (bug 2026-12-10-001). */
static int test_session_close_disk_primary_keeps_window ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512];
    snprintf ( p, sizeof ( p ), "%s/cdp.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_set_release_hook ( test_release_hook );

    const int rc = close_disk_primary_body ( &mgr, p );

    mzdisk_session_set_release_hook ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return rc;
}


/** @brief Close Disk v detached okně zavře celé okno jako dřív; neplatné id vrátí false. */
static int test_session_close_disk_detached_closes_window ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512];
    snprintf ( p, sizeof ( p ), "%s/cdd.dsk", s_tmpdir );
    create_dsk_file ( p, mzdsk_tools_format_basic, 40, 1 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *prim = mzdisk_session_create_empty ( &mgr, true );
    st_MZDISK_SESSION *d = mzdisk_session_create_empty ( &mgr, false );
    TEST_ASSERT_NOT_NULL ( prim );
    TEST_ASSERT_NOT_NULL ( d );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( d, p ), MZDSK_RES_OK );
    const uint64_t did = d->id;

    TEST_ASSERT ( !mzdisk_session_close_disk_by_id ( &mgr, 0 ), "id 0 -> false" );
    TEST_ASSERT ( !mzdisk_session_close_disk_by_id ( &mgr, did + 99 ), "unknown id -> false" );
    TEST_ASSERT ( !mzdisk_session_close_disk_by_id ( NULL, did ), "NULL manager -> false" );

    TEST_ASSERT ( mzdisk_session_close_disk_by_id ( &mgr, did ), "close detached -> true" );
    TEST_ASSERT_NULL ( mzdisk_session_get_by_id ( &mgr, did ) );
    TEST_ASSERT_EQ_INT ( mgr.count, 1 );
    TEST_ASSERT ( mzdisk_session_get_primary ( &mgr ) == prim, "primary untouched" );
    TEST_ASSERT_EQ_INT ( (int) mgr.active_id, (int) prim->id );

    mzdisk_session_close_all ( &mgr );
    remove ( p ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Načtení jiného disku zahodí filtr adresáře, reload panelů ho zachová; nová session má kotvu -1. */
static int test_session_load_resets_dir_filter ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p1[512], p2[512];
    snprintf ( p1, sizeof ( p1 ), "%s/df1.dsk", s_tmpdir );
    snprintf ( p2, sizeof ( p2 ), "%s/df2.dsk", s_tmpdir );
    create_dsk_file ( p1, mzdsk_tools_format_cpm_sd, 160, 2 );
    create_dsk_file ( p2, mzdsk_tools_format_cpm_sd, 160, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *e = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_EQ_INT ( e->fsmz_data.dir.anchor, -1 );
    TEST_ASSERT_EQ_INT ( e->cpm_data.dir.anchor, -1 );
    TEST_ASSERT_EQ_INT ( e->mrs_data.dir.anchor, -1 );

    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( e, p1 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( e->cpm_data.is_loaded, 1 );

    snprintf ( e->cpm_data.dir.filter, sizeof ( e->cpm_data.dir.filter ), "X" );
    mzdisk_session_reload_panels ( e );
    TEST_ASSERT_EQ_STR ( e->cpm_data.dir.filter, "X" );

    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( e, p2 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( e->cpm_data.dir.filter, "" );
    TEST_ASSERT_EQ_INT ( e->cpm_data.dir.anchor, -1 );

    mzdisk_session_close_all ( &mgr );
    remove ( p1 ); remove ( p2 ); rmdir ( s_tmpdir );
    return 0;
}


/* ===================================================================
 *  Úloha na pozadí session (defragmentace, bug 2026-12-10-006)
 * =================================================================== */


/**
 * @brief Cesty souborů testu úlohy session.
 */
typedef struct st_BUSY_PATHS {
    char cpm[512];      /**< CP/M SD disk se dvěma soubory (ONE.COM, TWO.COM). */
    char other[512];    /**< Druhý platný disk (FSMZ) pro pokus o načtení. */
    char data[512];     /**< Obsah souborů vkládaných na disk. */
    char save_as[512];  /**< Cíl pokusu o Save As. */
} st_BUSY_PATHS;

/** @brief Počet volání testovací funkce úlohy session. */
static int s_session_job_calls = 0;

/**
 * @brief Testovací funkce úlohy: nic nemění, počítá volání a vrátí MZDSK_RES_OK.
 *
 * @param disc Nepoužívá se. @param args Nepoužívá se.
 * @param log Log callback. @param log_data Data log callbacku.
 * @return MZDSK_RES_OK.
 */
static en_MZDSK_RES session_job_ok ( st_MZDSK_DISC *disc, const void *args,
                                     mzdisk_bg_log_fn_t log, void *log_data )
{
    (void) disc;
    (void) args;
    s_session_job_calls++;
    log ( "ok\n", log_data );
    return MZDSK_RES_OK;
}

/**
 * @brief Testovací funkce úlohy, která selže (MZDSK_RES_DSK_ERROR).
 *
 * @param disc Nepoužívá se. @param args Nepoužívá se.
 * @param log Nepoužívá se. @param log_data Nepoužívá se.
 * @return MZDSK_RES_DSK_ERROR.
 */
static en_MZDSK_RES session_job_fail ( st_MZDSK_DISC *disc, const void *args,
                                       mzdisk_bg_log_fn_t log, void *log_data )
{
    (void) disc;
    (void) args;
    (void) log;
    (void) log_data;
    return MZDSK_RES_DSK_ERROR;
}


/**
 * @brief Otevře CP/M disk se dvěma soubory zapsanými přes session a načte panel.
 *
 * @param mgr Inicializovaný session manager.
 * @param p   Cesty (p->cpm a p->data už existují).
 * @return Otevřená aktivní session, nebo NULL při chybě.
 */
static st_MZDISK_SESSION *open_cpm_two_files ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    if ( mzdisk_session_open ( mgr, p->cpm ) != MZDSK_RES_OK ) return NULL;
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    if ( !s || s->detect_result.type != MZDSK_FS_CPM ) return NULL;
    if ( panel_cpm_put_file ( &s->disc, &s->detect_result.cpm_dpb, p->data, "ONE", "COM", 0 ) != MZDSK_RES_OK ) return NULL;
    if ( panel_cpm_put_file ( &s->disc, &s->detect_result.cpm_dpb, p->data, "TWO", "COM", 0 ) != MZDSK_RES_OK ) return NULL;
    panel_cpm_load ( &s->cpm_data, &s->disc, &s->detect_result );
    return ( s->cpm_data.file_count == 2 ) ? s : NULL;
}


/**
 * @brief Spustí tělo testu úlohy session s ručním backendem a uklidí i po selhání.
 *
 * Připraví soubory (st_BUSY_PATHS), session manager a ruční backend. Po těle
 * odregistruje callback uvolnění, spustí čekající "vlákna", zavře všechny
 * session (sloučí úlohy) a vrátí výchozí stav bez backendu.
 *
 * @param body Tělo testu (0 = OK, 1 = selhání).
 * @return Výsledek těla, nebo 1 při chybě přípravy.
 */
static int run_busy_test ( int ( *body ) ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p ) )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    static st_BUSY_PATHS p;
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    snprintf ( p.cpm, sizeof ( p.cpm ), "%s/busy_cpm.dsk", s_tmpdir );
    snprintf ( p.other, sizeof ( p.other ), "%s/busy_other.dsk", s_tmpdir );
    snprintf ( p.data, sizeof ( p.data ), "%s/busy_data.bin", s_tmpdir );
    snprintf ( p.save_as, sizeof ( p.save_as ), "%s/busy_saveas.dsk", s_tmpdir );
    create_dsk_file ( p.cpm, mzdsk_tools_format_cpm_sd, 160, 2 );
    create_dsk_file ( p.other, mzdsk_tools_format_basic, 40, 1 );
    FILE *f = fopen ( p.data, "wb" );
    if ( f ) {
        for ( int i = 0; i < 300; i++ ) fputc ( i & 0xFF, f );
        fclose ( f );
    }

    mzdisk_session_manager_init ( &mgr );
    tb_install ( false );
    s_session_job_calls = 0;

    const int rc = body ( &mgr, &p );

    mzdisk_session_set_release_hook ( NULL );
    tb_run_all ();
    mzdisk_session_close_all ( &mgr );
    mzdisk_bg_set_backend ( NULL );
    remove ( p.cpm ); remove ( p.other ); remove ( p.data ); remove ( p.save_as );
    rmdir ( s_tmpdir );
    return rc;
}


/** @brief Tělo: zaneprázdněná session odmítne zavření, načtení, uložení a reload panelů. */
static int busy_refuses_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    s->is_dirty = true;

    TEST_ASSERT ( mzdisk_session_start_defrag ( s ), "start_defrag" );
    TEST_ASSERT ( mzdisk_session_is_busy ( s ), "busy" );
    TEST_ASSERT ( !mzdisk_session_start_defrag ( s ), "second defragmentation refused" );

    /* release hook před pokusem o zavření: odmítnuté zavření ho nesmí zavolat */
    s_release_calls = 0;
    mzdisk_session_set_release_hook ( test_release_hook );
    TEST_ASSERT ( !mzdisk_session_close_by_id ( mgr, s->id ), "close refused" );
    TEST_ASSERT ( !mzdisk_session_close_disk_by_id ( mgr, s->id ), "close disk refused" );
    TEST_ASSERT ( s->is_open, "window stays" );
    TEST_ASSERT ( s->has_disk, "disk stays" );
    TEST_ASSERT_EQ_INT ( mgr->count, 1 );
    TEST_ASSERT_EQ_INT ( s_release_calls, 0 );

    char before[MZDISK_MAX_PATH];
    memcpy ( before, s->filepath, sizeof ( before ) );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p->other ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_STR ( s->filepath, before );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_CPM );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_as ( mgr, s, p->save_as ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_STR ( s->filepath, before );
    TEST_ASSERT ( s->is_dirty, "dirty unchanged" );
    /* New Disk otevře nový disk v novém okně, soubor zaneprázdněného okna je tedy cizí */
    TEST_ASSERT_NULL ( mzdisk_session_new_disk_window ( mgr, s->id ) );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( mgr, s->id, before ), MZDISK_TARGET_OPEN_ELSEWHERE );
    mzdisk_session_reload_panels ( s );
    TEST_ASSERT_EQ_INT ( s_release_calls, 0 );
    TEST_ASSERT_EQ_INT ( s->cpm_data.file_count, 2 );
    mzdisk_session_set_release_hook ( NULL );

    /* po skončení úlohy jde session zavřít */
    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_poll_job ( s ), "poll" );
    TEST_ASSERT ( !mzdisk_session_is_busy ( s ), "no longer running" );
    TEST_ASSERT ( mzdisk_session_close_by_id ( mgr, s->id ), "close succeeds" );
    TEST_ASSERT_EQ_INT ( mgr->count, 0 );
    return 0;
}

/** @brief Zaneprázdněná session odmítne close_by_id, close_disk_by_id, load, save, save_as a reload_panels (bez release hooku). */
static int test_session_busy_refuses_close_load_save ( void )
{
    return run_busy_test ( busy_refuses_body );
}


/** @brief Tělo: dokončení úlohy proběhne v session i bez vykresleného panelu. */
static int poll_finishes_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( !s->is_dirty, "clean disk" );

    TEST_ASSERT ( mzdisk_session_start_defrag ( s ), "start_defrag" );
    TEST_ASSERT ( !mzdisk_session_poll_job ( s ), "still running" );
    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_poll_job ( s ), "poll joins" );
    TEST_ASSERT ( s->is_dirty, "dirty" );
    TEST_ASSERT ( !mzdisk_session_is_busy ( s ), "not running" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Defragmentation" );
    TEST_ASSERT ( s->job.reported, "reported" );
    TEST_ASSERT_EQ_INT ( s->job.result, MZDSK_RES_OK );
    TEST_ASSERT ( strstr ( s->job.log, "Defrag: writing files" ) != NULL, "library log" );
    TEST_ASSERT_EQ_INT ( s->cpm_data.file_count, 2 );
    TEST_ASSERT ( !mzdisk_session_poll_job ( s ), "second poll does nothing" );

    TEST_ASSERT ( mzdisk_session_close_by_id ( mgr, s->id ), "close" );
    return 0;
}

/** @brief poll_job převezme skončenou defragmentaci: dirty, last_op, nový adresář; pak jde okno zavřít. */
static int test_session_poll_finishes_without_panel ( void )
{
    return run_busy_test ( poll_finishes_body );
}


/** @brief Tělo: start defragmentace zavře okno Raw I/O. */
static int start_closes_raw_io_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    s->raw_io_data.is_open = true;
    s->raw_io_data.put_whole_file = false;
    TEST_ASSERT ( mzdisk_session_start_defrag ( s ), "start_defrag" );
    TEST_ASSERT ( !s->raw_io_data.is_open, "Raw I/O closed" );
    TEST_ASSERT ( s->raw_io_data.put_whole_file, "default state" );
    return 0;
}

/** @brief Start defragmentace vrátí Raw I/O na výchozí stav (okno zavřené). */
static int test_session_start_defrag_closes_raw_io ( void )
{
    return run_busy_test ( start_closes_raw_io_body );
}


/** @brief Tělo: close_all sloučí běžící úlohu (funkce doběhne) a zavře session. */
static int close_all_waits_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( mzdisk_bg_job_start ( &s->job, MZDISK_MAINT_OP_DEFRAG, session_job_ok, &s->disc, NULL, 0 ), "start" );
    TEST_ASSERT_EQ_INT ( s_session_job_calls, 0 );

    mzdisk_session_close_all ( mgr );
    TEST_ASSERT_EQ_INT ( s_session_job_calls, 1 );
    TEST_ASSERT_EQ_INT ( tb_state ()->wait_calls, 1 );
    TEST_ASSERT_EQ_INT ( mgr->count, 0 );
    TEST_ASSERT ( !s->is_open, "closed" );
    return 0;
}

/** @brief close_all nejdřív sloučí úlohu (bug 006: disk se nesmí zavřít pod vláknem). */
static int test_session_close_all_waits_job ( void )
{
    return run_busy_test ( close_all_waits_body );
}


/** @brief Tělo: any_busy platí, dokud běží úloha kterékoli session. */
static int any_busy_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    TEST_ASSERT ( !mzdisk_session_any_busy ( mgr ), "empty manager" );
    st_MZDISK_SESSION *a = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( a );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p->other ), MZDSK_RES_OK );
    st_MZDISK_SESSION *b = mzdisk_session_get_active ( mgr );
    TEST_ASSERT ( a != b, "two sessions" );
    TEST_ASSERT ( !mzdisk_session_any_busy ( mgr ), "nothing running" );

    TEST_ASSERT ( mzdisk_session_start_defrag ( b ), "FSMZ defrag" );
    TEST_ASSERT ( mzdisk_session_any_busy ( mgr ), "b running" );
    TEST_ASSERT ( !mzdisk_session_is_busy ( a ), "a not running" );

    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_any_busy ( mgr ), "busy until poll" );
    TEST_ASSERT ( mzdisk_session_poll_job ( b ), "poll" );
    TEST_ASSERT ( !mzdisk_session_any_busy ( mgr ), "nothing after poll" );
    TEST_ASSERT ( !mzdisk_session_any_busy ( NULL ), "NULL" );
    return 0;
}

/** @brief mzdisk_session_any_busy() přes všechny session. */
static int test_session_any_busy ( void )
{
    return run_busy_test ( any_busy_body );
}


/** @brief Tělo: neúspěšná úloha označí disk jako změněný a ohlásí FAILED. */
static int failure_marks_dirty_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( mzdisk_bg_job_start ( &s->job, MZDISK_MAINT_OP_DEFRAG, session_job_fail, &s->disc, NULL, 0 ), "start" );
    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_poll_job ( s ), "poll" );
    TEST_ASSERT ( s->is_dirty, "dirty even on error" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Defragmentation" );
    TEST_ASSERT_EQ_INT ( s->job.result, MZDSK_RES_DSK_ERROR );
    return 0;
}

/** @brief Neúspěšná defragmentace: is_dirty (obraz se mohl změnit) a last_op FAILED. */
static int test_session_defrag_failure_marks_dirty ( void )
{
    return run_busy_test ( failure_marks_dirty_body );
}


/** @brief Tělo: výsledek synchronní operace ohlásí poll_job bez sloučení. */
static int sync_result_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_FORMAT, MZDSK_RES_OK );
    TEST_ASSERT ( !mzdisk_session_poll_job ( s ), "nothing to join" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Format (File Area)" );
    TEST_ASSERT ( s->job.reported, "reported" );
    TEST_ASSERT ( !s->is_dirty, "sync result does not set dirty" );

    /* ohlášený výsledek se znovu nehlásí */
    mzdisk_session_set_last_op ( s, LAST_OP_OK, "Save" );
    (void) mzdisk_session_poll_job ( s );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Save" );
    return 0;
}

/** @brief poll_job ohlásí výsledek mzdisk_bg_job_set_result() (Format) do last_op jednou. */
static int test_session_poll_reports_sync_result ( void )
{
    return run_busy_test ( sync_result_body );
}


/**
 * @brief Tělo: neúspěšný Repair i Format označí disk jako neuložený a obnoví panely.
 *
 * Obnovu dokládá jedno volání callbacku uvolnění (volá ho jen
 * mzdisk_session_reload_panels()). Výsledek údržby po obnově panelů zůstane
 * (karta ho dál ukazuje). Úspěch bez is_dirty pokrývá sync_result_body().
 */
static int sync_failure_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( !s->is_dirty, "clean after open" );

    mzdisk_session_set_release_hook ( test_release_hook );
    s_release_calls = 0;
    mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_FORMAT, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( !mzdisk_session_poll_job ( s ), "nothing to join" );
    mzdisk_session_set_release_hook ( NULL );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_FAILED );
    TEST_ASSERT ( s->is_dirty, "failed Format sets dirty" );
    TEST_ASSERT_EQ_INT ( s->job.state, MZDISK_BG_DONE );
    TEST_ASSERT_EQ_INT ( s->job.op, MZDISK_MAINT_OP_FORMAT );
    TEST_ASSERT_EQ_INT ( s->job.result, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT_EQ_INT ( s_release_calls, 1 );

    s->is_dirty = false;
    mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_REPAIR, MZDSK_RES_FORMAT_ERROR );
    (void) mzdisk_session_poll_job ( s );
    TEST_ASSERT ( s->is_dirty, "failed Repair sets dirty" );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Repair DINFO" );

    /* ohlášené selhání se při dalším volání neopakuje */
    s->is_dirty = false;
    (void) mzdisk_session_poll_job ( s );
    TEST_ASSERT ( !s->is_dirty, "reported failure not repeated" );
    return 0;
}

/** @brief poll_job označí neúspěšný Repair nebo Format jako neuložený a obnoví panely. */
static int test_session_sync_failure_marks_dirty ( void )
{
    return run_busy_test ( sync_failure_body );
}


/** @brief Tělo: načtení jiného disku zahodí výsledek údržby. */
static int load_clears_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( mzdisk_session_start_defrag ( s ), "start" );
    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_poll_job ( s ), "poll" );
    TEST_ASSERT_EQ_INT ( s->job.state, MZDISK_BG_DONE );
    TEST_ASSERT ( s->job.log[0] != '\0', "log" );

    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p->other ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->job.state, MZDISK_BG_IDLE );
    TEST_ASSERT_EQ_INT ( s->job.op, MZDISK_MAINT_OP_NONE );
    TEST_ASSERT_EQ_STR ( s->job.log, "" );
    return 0;
}

/** @brief mzdisk_session_load() zahodí výsledek údržby předchozího disku. */
static int test_session_load_clears_job_result ( void )
{
    return run_busy_test ( load_clears_body );
}


/**
 * @brief Tělo: zápis v adresáři výsledek údržby zachová, výsledek Check smaže (K16, M3).
 *
 * Zápis adresáře končí znovunačtením panelu (cpm_reload v panelu adresáře,
 * mzdisk_session_reload_panels() po DnD, defragmentaci a Geometry Edit,
 * úspěšný Format na kartě); panel_cpm_load() `check` nuluje a `job` session
 * nemění. Zápisy bez znovunačtení (Boot Sector, Hexdump, Raw I/O) pokrývá
 * note_write_body() přes mzdisk_session_note_write().
 */
static int dir_write_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_FORMAT, MZDSK_RES_OK );
    (void) mzdisk_session_poll_job ( s );
    TEST_ASSERT ( s->job.reported, "reported" );

    panel_cpm_check_extents ( &s->cpm_data, &s->disc );
    TEST_ASSERT ( s->cpm_data.check.done, "check done" );

    /* Put v adresáři a znovunačtení panelů */
    TEST_ASSERT_EQ_INT ( panel_cpm_put_file ( &s->disc, &s->detect_result.cpm_dpb, p->data, "THREE", "COM", 0 ),
                         MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s );
    TEST_ASSERT_EQ_INT ( s->cpm_data.file_count, 3 );
    TEST_ASSERT ( !s->cpm_data.check.done, "check cleared by write" );

    /* výsledek údržby zůstává (nahradí ho jen další operace údržby nebo jiný disk) */
    TEST_ASSERT_EQ_INT ( s->job.state, MZDISK_BG_DONE );
    TEST_ASSERT_EQ_INT ( s->job.op, MZDISK_MAINT_OP_FORMAT );
    TEST_ASSERT_EQ_INT ( s->job.result, MZDSK_RES_OK );
    return 0;
}

/** @brief Put + reload_panels smaže výsledek Check, výsledek údržby v `job` zůstane (K16, M3). */
static int test_session_dir_write_keeps_maint_clears_check ( void )
{
    return run_busy_test ( dir_write_body );
}


/**
 * @brief Tělo: zápis bez znovunačtení panelů (Boot Sector, Hexdump, Raw I/O) smaže výsledek Check (K16).
 *
 * Simuluje zápis sektoru adresáře, po kterém volající nevolá
 * mzdisk_session_reload_panels(): mzdisk_session_note_write() musí nastavit
 * dirty a zahodit výsledek Check, výsledek údržby v `job` a načtený adresář
 * panelu nechat beze změny (M3).
 */
static int note_write_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( !s->is_dirty, "clean after load" );
    mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_FORMAT, MZDSK_RES_OK );
    (void) mzdisk_session_poll_job ( s );

    panel_cpm_check_extents ( &s->cpm_data, &s->disc );
    TEST_ASSERT ( s->cpm_data.check.done, "check done" );
    TEST_ASSERT ( s->cpm_data.check.log_len > 0, "check has a log" );

    mzdisk_session_note_write ( s );
    TEST_ASSERT ( s->is_dirty, "dirty" );
    TEST_ASSERT ( !s->cpm_data.check.done, "check cleared by write" );
    TEST_ASSERT_EQ_INT ( s->cpm_data.check.errors, 0 );
    TEST_ASSERT_EQ_INT ( s->cpm_data.check.log_len, 0 );
    TEST_ASSERT_EQ_STR ( s->cpm_data.check.log, "" );

    /* adresář panelu ani výsledek údržby se nemění */
    TEST_ASSERT ( s->cpm_data.is_loaded, "panel loaded" );
    TEST_ASSERT_EQ_INT ( s->cpm_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( s->job.state, MZDISK_BG_DONE );
    TEST_ASSERT_EQ_INT ( s->job.op, MZDISK_MAINT_OP_FORMAT );

    mzdisk_session_note_write ( NULL );
    return 0;
}

/** @brief mzdisk_session_note_write() nastaví dirty a smaže výsledek Check, `job` nechá (K16, M3). */
static int test_session_note_write_clears_check ( void )
{
    return run_busy_test ( note_write_body );
}


/**
 * @brief Tělo: Format po defragmentaci nahradí výsledek (op, log) a ohlásí se do last_op (M3).
 *
 * Neúspěšný Format navíc obnoví panely právě jednou (callback uvolnění).
 */
static int format_after_defrag_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( mzdisk_session_start_defrag ( s ), "start" );
    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_poll_job ( s ), "poll" );
    TEST_ASSERT_EQ_INT ( s->job.op, MZDISK_MAINT_OP_DEFRAG );
    TEST_ASSERT ( s->job.log[0] != '\0', "defragmentation log" );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Defragmentation" );

    mzdisk_session_set_release_hook ( test_release_hook );
    s_release_calls = 0;
    mzdisk_bg_job_set_result ( &s->job, MZDISK_MAINT_OP_FORMAT, MZDSK_RES_DSK_ERROR );
    (void) mzdisk_session_poll_job ( s );
    mzdisk_session_set_release_hook ( NULL );
    /* neúspěšný Format po defragmentaci obnoví panely právě jednou */
    TEST_ASSERT_EQ_INT ( s_release_calls, 1 );
    TEST_ASSERT ( s->is_dirty, "dirty" );
    TEST_ASSERT_EQ_INT ( s->job.op, MZDISK_MAINT_OP_FORMAT );
    TEST_ASSERT_EQ_STR ( s->job.log, "" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Format (File Area)" );
    return 0;
}

/** @brief Format po defragmentaci nahradí zobrazený výsledek a stavový řádek (M3). */
static int test_session_format_after_defrag_replaces_result ( void )
{
    return run_busy_test ( format_after_defrag_body );
}


/**
 * @brief Tělo: zápis bez znovunačtení panelů označí Block Map a Info jako zastaralé (bug 2026-12-11-001).
 *
 * open_cpm_two_files() zapíše soubory až po načtení session, takže mapa
 * a Info z načtení je ještě nevidí: přesně stav po zápisu z Hexdumpu nebo
 * Raw I/O. mzdisk_session_note_write() nastaví views_stale a příští
 * mzdisk_session_views_frame() s viditelnou mapou je přepočítá.
 */
static int views_note_write_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( !s->views_stale, "fresh after load" );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 0 );

    mzdisk_session_note_write ( s );
    TEST_ASSERT ( s->views_stale, "stale after write" );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recomputed" );
    TEST_ASSERT ( !s->views_stale, "fresh after recompute" );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 2 );
    TEST_ASSERT_EQ_INT ( s->info_data.cpm_dir_stats.used, 2 );
    TEST_ASSERT ( !mzdisk_session_views_frame ( s, true ), "nothing to recompute" );
    TEST_ASSERT ( !mzdisk_session_views_frame ( NULL, true ), "NULL session" );
    return 0;
}

/** @brief note_write nastaví views_stale; views_frame(s, true) přepočítá mapu a Info a příznak shodí. */
static int test_session_views_stale_after_note_write ( void )
{
    return run_busy_test ( views_note_write_body );
}


/**
 * @brief Tělo: zápis v adresáři (bez session) se v mapě projeví po přepnutí panelu.
 *
 * Adresářové panely po zápisu volají jen panel_X_load() svého panelu;
 * snímek bez viditelné mapy a Info (views_frame(s, false)) nastaví
 * views_stale, přepnutí na mapu ji přepočítá.
 */
static int views_tab_change_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( panel_cpm_put_file ( &s->disc, &s->detect_result.cpm_dpb, p->data, "THREE", "COM", 0 ),
                         MZDSK_RES_OK );
    panel_cpm_load ( &s->cpm_data, &s->disc, &s->detect_result );

    TEST_ASSERT ( !mzdisk_session_views_frame ( s, false ), "hidden views are not recomputed" );
    TEST_ASSERT ( s->views_stale, "stale while hidden" );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 0 );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recomputed when shown" );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 3 );
    TEST_ASSERT_EQ_INT ( s->info_data.cpm_dir_stats.used, 3 );
    return 0;
}

/** @brief views_frame(s, false) a pak (s, true) vrátí true a mapa ukáže zápis z adresáře. */
static int test_session_views_stale_on_tab_change ( void )
{
    return run_busy_test ( views_tab_change_body );
}


/** @brief Tělo: během úlohy session se mapa nepřepočítá, po převzetí úlohy ano. */
static int views_busy_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( mzdisk_session_start_defrag ( s ), "start" );
    mzdisk_session_note_write ( s );
    TEST_ASSERT ( s->views_stale, "stale" );
    TEST_ASSERT ( !mzdisk_session_views_frame ( s, true ), "refused while busy" );
    TEST_ASSERT ( s->views_stale, "still stale while busy" );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 0 );

    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_poll_job ( s ), "poll" );
    /* převzetí úlohy obnoví panely (reload_panels) včetně mapy a Info */
    TEST_ASSERT ( !s->views_stale, "fresh after reload_panels" );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 2 );

    /* po úloze už přepočet odmítnutý není */
    (void) mzdisk_session_views_frame ( s, false );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recompute allowed after the job" );
    return 0;
}

/** @brief Během úlohy views_frame(s, true) vrátí false a příznak drží; po poll_job přepočet proběhne. */
static int test_session_views_refresh_refused_when_busy ( void )
{
    return run_busy_test ( views_busy_body );
}


/** @brief Tělo: hned po načtení disku jsou mapa a Info aktuální. */
static int views_fresh_after_load_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p->other ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( !s->views_stale, "fresh after open" );
    TEST_ASSERT ( !mzdisk_session_views_frame ( s, true ), "nothing to recompute" );

    /* zastaralé views z předchozího disku nové načtení vynuluje */
    mzdisk_session_note_write ( s );
    s->is_dirty = false;
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p->cpm ), MZDSK_RES_OK );
    TEST_ASSERT ( !s->views_stale, "fresh after load" );
    TEST_ASSERT ( !mzdisk_session_views_frame ( s, true ), "nothing to recompute after load" );
    return 0;
}

/** @brief Po mzdisk_session_load() je views_stale false a views_frame nic nepřepočítá. */
static int test_session_views_fresh_after_load ( void )
{
    return run_busy_test ( views_fresh_after_load_body );
}


/**
 * @brief Tělo: výběr v mapě bloků přežije přepočet pohledů, ale ne načtení jiného disku (M1 dávky D4).
 *
 * Klíč výběru (jméno a user souboru) by na novém disku mohl trefit jiný
 * soubor se stejným jménem; mzdisk_session_load() proto výběr zruší.
 */
static int map_selection_load_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    mzdisk_session_note_write ( s );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recompute" );
    TEST_ASSERT ( panel_map_select_file ( &s->map_data, 0 ), "select ONE.COM" );

    /* přepočet po zápisu výběr zachová */
    mzdisk_session_note_write ( s );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recompute again" );
    TEST_ASSERT ( s->map_data.has_selection, "kept after views_frame" );

    /* načtení disku výběr zruší, i když nový disk soubor se stejným klíčem má */
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p->cpm ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 2 );
    TEST_ASSERT ( !s->map_data.has_selection, "cleared by load" );
    TEST_ASSERT_EQ_INT ( s->map_data.sel_file, -1 );
    return 0;
}

/** @brief mzdisk_session_load() zruší výběr v Block Map, views_frame ho zachová. */
static int test_session_load_clears_map_selection ( void )
{
    return run_busy_test ( map_selection_load_body );
}


/** @brief Tělo: mzdisk_session_reload_panels() výběr v Block Map zachová (M1 dávky D4). */
static int map_selection_reload_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    mzdisk_session_note_write ( s );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recompute" );
    TEST_ASSERT ( panel_map_select_file ( &s->map_data, 1 ), "select TWO.COM" );

    mzdisk_session_reload_panels ( s );
    TEST_ASSERT ( s->map_data.has_selection, "kept after reload_panels" );
    TEST_ASSERT_EQ_STR ( s->map_data.selection.name, "TWO.COM" );
    TEST_ASSERT_EQ_INT ( s->map_data.sel_file, 1 );
    return 0;
}

/** @brief mzdisk_session_reload_panels() zachová výběr v Block Map (klíč souboru). */
static int test_session_reload_keeps_map_selection ( void )
{
    return run_busy_test ( map_selection_reload_body );
}


/**
 * @brief Tělo: Show in Directory nad CP/M vybere soubor z mapy v adresáři a přepne na Directory.
 *
 * Soubor je skrytý filtrem jména i Userem; bez výběru v mapě funkce nic nezmění.
 */
static int show_in_dir_cpm_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    mzdisk_session_note_write ( s );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recompute" );
    s->active_tab = MZDISK_TAB_BLOCK_MAP;

    /* bez výběru v mapě: false, nic se nemění */
    TEST_ASSERT ( !mzdisk_session_show_in_dir ( s ), "no selection" );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_BLOCK_MAP );

    snprintf ( s->cpm_data.dir.filter, sizeof ( s->cpm_data.dir.filter ), "one" );
    s->cpm_data.filter_user = 5;
    panel_cpm_dir_update ( &s->cpm_data );
    TEST_ASSERT ( panel_map_select_file ( &s->map_data, 1 ), "select TWO.COM" );
    s->last_op_status = LAST_OP_NONE;

    TEST_ASSERT ( mzdisk_session_show_in_dir ( s ), "revealed" );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_FS_DIR );
    TEST_ASSERT_EQ_INT ( s->cpm_data.filter_user, 0 );
    TEST_ASSERT_EQ_STR ( s->cpm_data.dir.filter, "" );
    const int idx = panel_dir_single_selected ( &s->cpm_data.dir, s->cpm_data.selected );
    TEST_ASSERT ( idx >= 0, "single selection" );
    TEST_ASSERT_EQ_STR ( s->cpm_data.files[idx].filename, "TWO" );
    TEST_ASSERT ( s->cpm_data.dir.scroll_to_selected, "table scrolls" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_NONE );
    return 0;
}

/** @brief mzdisk_session_show_in_dir() nad CP/M: filtr zrušen, User souboru, vybraný soubor, záložka Directory. */
static int test_session_show_in_dir_cpm ( void )
{
    return run_busy_test ( show_in_dir_cpm_body );
}


/**
 * @brief Tělo: soubor z mapy chybí v datech adresáře: false, hláška ve stavovém řádku, adresář se nenačítá znovu.
 *
 * THREE.COM se zapíše přímo knihovnou (adresářový panel se nenačte), mapa se
 * přepočítá po note_write a soubor se v ní vybere. Výsledek Check CP/M
 * (nastavený ručně) ani filtr se nesmí ztratit - panel se znovu nenačítá.
 */
static int show_in_dir_missing_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( panel_cpm_put_file ( &s->disc, &s->detect_result.cpm_dpb, p->data, "THREE", "COM", 0 ),
                         MZDSK_RES_OK );
    mzdisk_session_note_write ( s );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recompute" );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 3 );
    TEST_ASSERT ( panel_map_select_file ( &s->map_data, 2 ), "select THREE.COM" );
    TEST_ASSERT_EQ_STR ( s->map_data.selection.name, "THREE.COM" );

    s->cpm_data.check.done = true;
    snprintf ( s->cpm_data.dir.filter, sizeof ( s->cpm_data.dir.filter ), "two" );
    panel_cpm_dir_update ( &s->cpm_data );
    s->active_tab = MZDISK_TAB_BLOCK_MAP;

    TEST_ASSERT ( !mzdisk_session_show_in_dir ( s ), "not in the directory data" );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_FS_DIR );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "File not found in the directory listing" );
    /* bez znovunačtení: počet souborů, Check i filtr beze změny */
    TEST_ASSERT_EQ_INT ( s->cpm_data.file_count, 2 );
    TEST_ASSERT ( s->cpm_data.check.done, "Check result kept" );
    TEST_ASSERT_EQ_STR ( s->cpm_data.dir.filter, "two" );
    TEST_ASSERT ( !s->cpm_data.dir.scroll_to_selected, "no scroll request" );
    return 0;
}

/** @brief mzdisk_session_show_in_dir(): soubor chybí v adresáři - false, LAST_OP_FAILED s hláškou, bez reloadu, záložka Directory. */
static int test_session_show_in_dir_missing ( void )
{
    return run_busy_test ( show_in_dir_missing_body );
}


/**
 * @brief Tělo: místa last_op v session ukládají msgid i v přeloženém GUI.
 *
 * Volá se v jazyce de (test_session_last_op_msgid_sites()): po doběhlé
 * defragmentaci (mzdisk_session_poll_job(), název z mzdisk_maint_op_name())
 * a po Show in Directory s chybějícím souborem musí v last_op_msg zůstat
 * anglický msgid; přeložený text vrací až mzdisk_session_last_op_text().
 */
static int last_op_msgid_sites_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );

    /* defragmentace ručním backendem */
    TEST_ASSERT ( mzdisk_session_start_defrag ( s ), "start_defrag" );
    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_poll_job ( s ), "poll joins" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Defragmentation" );
    char text[256];
    char expected[256];
    mzdisk_session_last_op_text ( s, text, sizeof ( text ) );
    snprintf ( expected, sizeof ( expected ), "%s - %s", _ ( "Defragmentation" ), _ ( "OK" ) );
    TEST_ASSERT_EQ_STR ( text, expected );
    TEST_ASSERT ( strstr ( text, "Defragmentation" ) == NULL, "status line translated" );

    /* Show in Directory: soubor z mapy chybí v datech adresáře */
    TEST_ASSERT_EQ_INT ( panel_cpm_put_file ( &s->disc, &s->detect_result.cpm_dpb, p->data, "THREE", "COM", 0 ),
                         MZDSK_RES_OK );
    mzdisk_session_note_write ( s );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recompute" );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 3 );
    TEST_ASSERT ( panel_map_select_file ( &s->map_data, 2 ), "select THREE.COM" );
    TEST_ASSERT ( !mzdisk_session_show_in_dir ( s ), "not in the directory data" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "File not found in the directory listing" );
    mzdisk_session_last_op_text ( s, text, sizeof ( text ) );
    snprintf ( expected, sizeof ( expected ), "%s - %s", _ ( "File not found in the directory listing" ),
               _ ( "FAILED" ) );
    TEST_ASSERT_EQ_STR ( text, expected );
    return 0;
}

/**
 * @brief last_op_msg je msgid i v přeloženém GUI (de); překládá se až při kreslení (D6).
 *
 * Bez .mo z `make gui` se test přeskočí s poznámkou (test_use_lang() vrátí
 * false). Jazyk "en" se obnoví na každém výstupu (test_lang_restore() za
 * run_busy_test(), které tělo i při selhání uklidí).
 */
static int test_session_last_op_msgid_sites ( void )
{
    if ( !test_use_lang ( "de" ) || strcmp ( _ ( "Defragmentation" ), "Defragmentation" ) == 0 ) {
        test_lang_restore ();
        printf ( "\n    note: de translation not available, skipped" );
        return 0;
    }
    const int rc = run_busy_test ( last_op_msgid_sites_body );
    test_lang_restore ();
    return rc;
}


/** @brief Tělo: Show in Directory nad FSMZ hledá soubor podle slotu adresáře. */
static int show_in_dir_fsmz_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p->other ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_FSMZ );

    static uint8_t buf[512];
    uint8_t name[FSMZ_FNAME_LENGTH];
    memset ( name, FSMZ_FNAME_TERMINATOR, sizeof ( name ) );
    memcpy ( name, "AAA", 3 );
    TEST_ASSERT_EQ_INT ( fsmz_write_file ( &s->disc, 0x01, name, 300, 0x1200, 0x1200, buf, FSMZ_MAX_DIR_ITEMS ),
                         MZDSK_RES_OK );
    memcpy ( name, "BBB", 3 );
    TEST_ASSERT_EQ_INT ( fsmz_write_file ( &s->disc, 0x01, name, 300, 0x1200, 0x1200, buf, FSMZ_MAX_DIR_ITEMS ),
                         MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s );
    TEST_ASSERT_EQ_INT ( s->map_data.file_total, 2 );
    TEST_ASSERT ( panel_map_select_file ( &s->map_data, 1 ), "select BBB" );

    TEST_ASSERT ( mzdisk_session_show_in_dir ( s ), "revealed" );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_FS_DIR );
    const int idx = panel_dir_single_selected ( &s->fsmz_data.dir, s->fsmz_data.selected );
    TEST_ASSERT ( idx >= 0, "single selection" );
    TEST_ASSERT_EQ_INT ( s->fsmz_data.files[idx].index, s->map_data.selection.id );
    return 0;
}

/** @brief mzdisk_session_show_in_dir() nad FSMZ: vybraný řádek má slot klíče mapy. */
static int test_session_show_in_dir_fsmz ( void )
{
    return run_busy_test ( show_in_dir_fsmz_body );
}


/** @brief Tělo: Info CP/M obsahuje DPB z detekce a obsazení adresářových slotů. */
static int info_cpm_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    mzdisk_session_note_write ( s );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recompute" );

    const st_PANEL_INFO_DATA *info = &s->info_data;
    /* obsazenost ze zdroje Block Map (D5): Used = Directory + Files, Free shodně */
    TEST_ASSERT ( info->has_usage, "usage" );
    TEST_ASSERT_EQ_INT ( info->usage.used, s->map_data.counts[MAP_BLOCK_DIR] + s->map_data.counts[MAP_BLOCK_FILE] );
    TEST_ASSERT_EQ_INT ( info->usage.free, s->map_data.counts[MAP_BLOCK_FREE] );
    TEST_ASSERT_EQ_INT ( info->usage.total, s->detect_result.cpm_dpb.dsm + 1 );
    TEST_ASSERT_EQ_STR ( info->variant_msgid, "SD (Lamac)" );
    TEST_ASSERT ( info->has_cpm_dpb, "DPB" );
    TEST_ASSERT_EQ_MEM ( &info->cpm_dpb, &s->detect_result.cpm_dpb, sizeof ( st_MZDSK_CPM_DPB ) );
    TEST_ASSERT_EQ_INT ( info->cpm_dpb.off, 4 );
    TEST_ASSERT ( info->has_cpm_dir_stats, "dir stats" );
    TEST_ASSERT_EQ_INT ( info->cpm_dir_stats.total, s->detect_result.cpm_dpb.drm + 1 );
    TEST_ASSERT_EQ_INT ( info->cpm_dir_stats.used, 2 );
    TEST_ASSERT_EQ_INT ( info->cpm_dir_stats.blocked, 0 );
    TEST_ASSERT_EQ_INT ( info->cpm_dir_stats.free, info->cpm_dir_stats.total - 2 );

    /* disk bez CP/M: DPB ani sloty nejsou */
    s->is_dirty = false;
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p->other ), MZDSK_RES_OK );
    TEST_ASSERT ( !s->info_data.has_cpm_dpb, "no DPB on FSMZ" );
    TEST_ASSERT ( !s->info_data.has_cpm_dir_stats, "no slots on FSMZ" );
    TEST_ASSERT_EQ_STR ( s->info_data.variant_msgid, "MZ-BASIC" );
    TEST_ASSERT ( s->info_data.has_usage, "FSMZ usage after load (map before Info)" );
    return 0;
}

/** @brief Info CP/M: DPB (SPT ... OFF) a Directory slots (Total, Used, Free, Blocked). */
static int test_info_cpm_dpb_and_slots ( void )
{
    return run_busy_test ( info_cpm_body );
}


/**
 * @brief Tělo: zápis platné IPLPRO mimo Boot Sector se po views_frame projeví v boot_data.
 *
 * FSMZ po formátu nemá platnou hlavičku IPLPRO. Hlavička zapsaná přímo
 * knihovnou (jako z Hexdumpu nebo Raw I/O) + mzdisk_session_note_write():
 * příští views_frame s viditelným pohledem znovu načte i Boot Sector.
 */
static int views_boot_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p->other ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_FSMZ );
    TEST_ASSERT ( s->boot_data.is_loaded, "boot loaded" );
    TEST_ASSERT ( !s->boot_data.iplpro_valid, "no IPLPRO after format" );

    st_FSMZ_IPLPRO_BLOCK ipl;
    memset ( &ipl, 0, sizeof ( ipl ) );
    ipl.ftype = 0x03;
    memcpy ( ipl.iplpro, "IPLPRO", 6 );
    memset ( ipl.fname, FSMZ_FNAME_TERMINATOR, sizeof ( ipl.fname ) );
    memcpy ( ipl.fname, "BOOT", 4 );
    ipl.fsize = 512;
    ipl.fstrt = 0x1200;
    ipl.fexec = 0x1200;
    ipl.block = 1;
    TEST_ASSERT_EQ_INT ( fs_mz_write_iplpro ( &s->disc, &ipl ), MZDSK_RES_OK );
    mzdisk_session_note_write ( s );

    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recomputed" );
    TEST_ASSERT ( s->boot_data.iplpro_valid, "Boot Sector sees the new header" );
    TEST_ASSERT_NOT_NULL ( s->boot_data.boot_type_msgid );
    TEST_ASSERT_EQ_STR ( s->boot_data.boot_type_msgid, "Mini" );
    TEST_ASSERT ( s->info_data.boot_valid, "Info sees the new header" );
    return 0;
}

/** @brief views_frame po zápisu obnoví i Boot Sector (boot_data.iplpro_valid). */
static int test_session_views_refresh_boot_after_write ( void )
{
    return run_busy_test ( views_boot_body );
}


/**
 * @brief Tělo: přepočet pohledů neuzavře otevřený modál Boot Sectoru a nezahodí jeho vstup (concern úkolu 1).
 *
 * Rozepsaný Rename a Set a odškrtnuté "Preserve FSMZ compatibility" musí
 * přežít mzdisk_session_views_frame() po zápisu jinde (panel_boot_load()
 * zachová st_PANEL_BOOT_UI).
 */
static int views_boot_modal_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p->other ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_FSMZ );

    s->boot_data.ui.show_rename = true;
    snprintf ( s->boot_data.ui.rename_buf, sizeof ( s->boot_data.ui.rename_buf ), "%s", "HALFTYPED" );
    s->boot_data.ui.show_set = true;
    s->boot_data.ui.set_fexec = 0x4321;
    panel_boot_set_preserve ( &s->boot_data, &s->disc, false );

    mzdisk_session_note_write ( s );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recomputed" );
    TEST_ASSERT ( s->boot_data.is_loaded, "boot reloaded" );
    TEST_ASSERT ( s->boot_data.ui.show_rename, "rename modal still open" );
    TEST_ASSERT_EQ_STR ( s->boot_data.ui.rename_buf, "HALFTYPED" );
    TEST_ASSERT ( s->boot_data.ui.show_set, "set modal still open" );
    TEST_ASSERT_EQ_INT ( s->boot_data.ui.set_fexec, 0x4321 );
    TEST_ASSERT ( !s->boot_data.ui.preserve_fsmz, "checkbox kept" );
    return 0;
}

/** @brief views_frame po zápisu jinde neuzavře modál Boot Sectoru ani nezahodí jeho vstup. */
static int test_session_views_keep_boot_modal ( void )
{
    return run_busy_test ( views_boot_modal_body );
}


/**
 * @brief Připraví Hexdump CP/M session na stopě 2, sektoru 1 s kurzorem na 0x34.
 *
 * @param s Session s CP/M diskem.
 * @return 0 = OK, 1 = čtení sektoru selhalo.
 */
static int hexdump_at_track2 ( st_MZDISK_SESSION *s )
{
    st_PANEL_HEXDUMP_DATA *hd = &s->hexdump_data;
    hd->addr_mode = HEXDUMP_ADDR_TRACK_SECTOR;
    hd->track = 2;
    hd->sector = 1;
    panel_hexdump_read_sector ( hd, &s->disc );
    if ( !hd->is_loaded ) return 1;
    hd->cursor_pos = 0x34;
    return 0;
}


/**
 * @brief Změní bajt sektoru stopy 2, sektoru 1 zápisem mimo Hexdump a ohlásí zápis.
 *
 * @param s      Session s CP/M diskem.
 * @param offset Pozice bajtu v sektoru.
 * @return 0 = OK, 1 = čtení nebo zápis selhal.
 */
static int poke_track2 ( st_MZDISK_SESSION *s, int offset )
{
    uint8_t sec[512];
    if ( mzdsk_disc_read_sector_sized ( &s->disc, 2, 1, sec, sizeof ( sec ) ) != MZDSK_RES_OK ) return 1;
    sec[offset] ^= 0x5A;
    if ( mzdsk_disc_write_sector_sized ( &s->disc, 2, 1, sec, sizeof ( sec ) ) != MZDSK_RES_OK ) return 1;
    mzdisk_session_note_write ( s );
    return 0;
}


/** @brief Tělo: po zápisu jinde Hexdump ukáže nová data a drží pozici i kurzor. */
static int views_hexdump_cursor_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p->cpm ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( hexdump_at_track2 ( s ), 0 );
    const uint8_t before = s->hexdump_data.data[0x34];

    TEST_ASSERT_EQ_INT ( poke_track2 ( s, 0x34 ), 0 );
    uint8_t raw[512];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( s->disc.handler, 2, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT ( raw[0x34] != before, "disk changed" );

    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recomputed" );
    const st_PANEL_HEXDUMP_DATA *hd = &s->hexdump_data;
    TEST_ASSERT_EQ_INT ( hd->data[0x34], raw[0x34] );
    TEST_ASSERT_EQ_INT ( hd->cursor_pos, 0x34 );
    TEST_ASSERT_EQ_INT ( hd->track, 2 );
    TEST_ASSERT_EQ_INT ( hd->sector, 1 );
    TEST_ASSERT ( !hd->refresh_pending, "nothing deferred" );
    return 0;
}

/** @brief views_frame obnoví data Hexdumpu na stejné stopě a sektoru, kurzor zůstane 0x34. */
static int test_session_views_hexdump_keeps_cursor ( void )
{
    return run_busy_test ( views_hexdump_cursor_body );
}


/** @brief Tělo: neuložená editace Hexdumpu přepočet odloží (refresh_pending), po Revert se dožene. */
static int views_hexdump_dirty_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p->cpm ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( hexdump_at_track2 ( s ), 0 );
    st_PANEL_HEXDUMP_DATA *hd = &s->hexdump_data;

    panel_hexdump_enter_edit ( hd );
    const uint8_t orig10 = hd->data[0x10];
    const uint8_t orig20 = hd->data[0x20];
    hd->data[0x10] = (uint8_t) ( orig10 ^ 0xFF );
    hd->edit_dirty = true;

    /* zápis jiného bajtu téhož sektoru mimo Hexdump (Raw I/O, adresář) */
    TEST_ASSERT_EQ_INT ( poke_track2 ( s, 0x20 ), 0 );
    uint8_t raw[512];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( s->disc.handler, 2, 1, raw ), EXIT_SUCCESS );

    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recomputed" );
    TEST_ASSERT ( hd->edit_mode, "still editing" );
    TEST_ASSERT_EQ_INT ( hd->data[0x10], (uint8_t) ( orig10 ^ 0xFF ) );
    TEST_ASSERT_EQ_INT ( hd->data[0x20], orig20 );
    TEST_ASSERT ( hd->refresh_pending, "deferred" );

    panel_hexdump_cancel_edit ( hd );
    panel_hexdump_refresh ( hd, &s->disc );
    TEST_ASSERT ( !hd->refresh_pending, "caught up" );
    TEST_ASSERT_EQ_INT ( hd->data[0x10], raw[0x10] );
    TEST_ASSERT_EQ_INT ( hd->data[0x20], raw[0x20] );
    TEST_ASSERT ( hd->data[0x20] != orig20, "new disk data" );
    return 0;
}

/** @brief Neuložená editace: views_frame data Hexdumpu nepřepíše, nastaví refresh_pending. */
static int test_session_views_hexdump_defers_dirty_edit ( void )
{
    return run_busy_test ( views_hexdump_dirty_body );
}


/** @brief Tělo: odložený přepočet Hexdumpu dožene views_frame, jakmile editace nemá změny. */
static int views_hexdump_catch_up_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p->cpm ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( hexdump_at_track2 ( s ), 0 );
    st_PANEL_HEXDUMP_DATA *hd = &s->hexdump_data;

    panel_hexdump_enter_edit ( hd );
    hd->data[0x10] ^= 0xFF;
    hd->edit_dirty = true;
    TEST_ASSERT_EQ_INT ( poke_track2 ( s, 0x20 ), 0 );
    TEST_ASSERT ( mzdisk_session_views_frame ( s, true ), "recomputed" );
    TEST_ASSERT ( hd->refresh_pending, "deferred" );

    /* editace se změnou dál: další snímek nic nepřepíše */
    TEST_ASSERT ( !mzdisk_session_views_frame ( s, true ), "no full recompute" );
    TEST_ASSERT ( hd->refresh_pending, "still deferred while dirty" );

    panel_hexdump_cancel_edit ( hd );
    TEST_ASSERT ( !mzdisk_session_views_frame ( s, true ), "no full recompute" );
    TEST_ASSERT ( !hd->refresh_pending, "caught up by views_frame" );
    uint8_t raw[512];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( s->disc.handler, 2, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_MEM ( hd->data, raw, 512 );
    return 0;
}

/** @brief Po Revert dožene views_frame odložený přepočet Hexdumpu (pre-flight N4) bez views_stale. */
static int test_session_views_hexdump_catch_up_after_revert ( void )
{
    return run_busy_test ( views_hexdump_catch_up_body );
}


/** @brief Tělo: přenačtení panelů (Change Track, Append, Shrink, DnD, konec úlohy) nechá editaci hexu se změnou. */
static int reload_keeps_hex_edit_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( mgr, p->cpm ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( mgr );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( hexdump_at_track2 ( s ), 0 );
    st_PANEL_HEXDUMP_DATA *hd = &s->hexdump_data;

    panel_hexdump_enter_edit ( hd );
    hd->data[0x10] ^= 0xFF;
    hd->edit_dirty = true;
    const uint8_t changed = hd->data[0x10];

    mzdisk_session_reload_panels ( s );
    TEST_ASSERT ( hd->edit_mode, "edit kept" );
    TEST_ASSERT ( hd->edit_dirty, "change kept" );
    TEST_ASSERT ( hd->refresh_pending, "refresh pending (M3 bar)" );
    TEST_ASSERT_EQ_INT ( hd->track, 2 );
    TEST_ASSERT_EQ_INT ( hd->data[0x10], changed );
    TEST_ASSERT_EQ_INT ( hd->pending, HEXDUMP_PENDING_NONE );
    return 0;
}

/** @brief M4 D6: mzdisk_session_reload_panels() neuloženou editaci Hexdumpu nezahodí a nastaví refresh_pending. */
static int test_session_reload_panels_keeps_hex_edit ( void )
{
    return run_busy_test ( reload_keeps_hex_edit_body );
}


/** @brief M7 D6: nová session hlásí přepnutí panelu až po změně active_tab, a jen jednou. */
static int test_session_take_tab_switch ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( s->shown_tab, -1 );
    TEST_ASSERT_EQ_STR ( s->pending_hex_open_path, "" );
    TEST_ASSERT ( !mzdisk_session_take_tab_switch ( s ), "first call" );
    TEST_ASSERT_EQ_INT ( s->shown_tab, s->active_tab );
    TEST_ASSERT ( !mzdisk_session_take_tab_switch ( s ), "no change" );

    s->active_tab = MZDISK_TAB_HEXDUMP;
    TEST_ASSERT ( mzdisk_session_take_tab_switch ( s ), "switch reported" );
    TEST_ASSERT ( !mzdisk_session_take_tab_switch ( s ), "reported once" );
    s->active_tab = MZDISK_TAB_BOOT_SECTOR;
    TEST_ASSERT ( mzdisk_session_take_tab_switch ( s ), "second switch reported" );
    TEST_ASSERT ( !mzdisk_session_take_tab_switch ( NULL ), "NULL" );

    mzdisk_session_close_all ( &mgr );
    return 0;
}


/* ===================================================================
 *  Quick Disk jako médium session (etapa A, úkol 6)
 * =================================================================== */


/**
 * @brief Zapíše dokument QD do souboru @p name v s_tmpdir a dokument uvolní.
 * @param doc  Dokument.
 * @param name Jméno souboru.
 * @param out  Výstup: plná cesta.
 * @param size Velikost @p out.
 * @return 0 = zapsáno.
 */
static int write_qd_file ( st_MZDSK_QD_DOC *doc, const char *name, char *out, size_t size )
{
    snprintf ( out, size, "%s/%s", s_tmpdir, name );
    const bool ok = fx_qd_write ( doc, out );
    mzdsk_qd_doc_free ( doc );
    return ok ? 0 : 1;
}


/** @brief Načtení QDF i MZQ: médium QD bez DSK, Directory při platném výpisu, Track při nálezech bez souborů. */
static int test_session_load_qd ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );

    for ( int f = 0; f < 2; f++ ) {
        const bool qdf = ( f == 0 );
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT ( fx_qd_make_doc ( &doc, qdf, 2 ), "fixture" );
        char p[512];
        TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, qdf ? "two.qdf" : "two.mzq", p, sizeof ( p ) ), 0 );

        st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
        TEST_ASSERT_NOT_NULL ( s );
        TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_EMPTY );
        TEST_ASSERT ( !mzdisk_session_has_media ( s ), "empty window has no medium" );
        TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_QD );
        TEST_ASSERT ( !s->has_disk, "QD is not a DSK" );
        TEST_ASSERT ( mzdisk_session_has_media ( s ), "has medium" );
        TEST_ASSERT_NOT_NULL ( s->qd );
        TEST_ASSERT_EQ_INT ( (int) s->qd->img.format, qdf ? (int) QD_FORMAT_QDF : (int) QD_FORMAT_MZQ );
        TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, 2 );
        TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_FS_DIR );
        TEST_ASSERT_EQ_STR ( s->filepath, p );
        TEST_ASSERT ( !s->is_dirty, "clean after load" );
        TEST_ASSERT ( strstr ( s->display_name, qdf ? "(QDF)" : "(MZQ)" ) != NULL, "display name with format" );
        TEST_ASSERT ( s->qd_info.is_loaded, "Info QD model loaded" );
        TEST_ASSERT ( !mzdisk_session_has_fs_panels ( s ), "no DSK filesystem panels" );
        char title[300];
        mzdisk_session_format_window_title ( s, title, sizeof ( title ) );
        TEST_ASSERT ( strstr ( title, qdf ? "two.qdf (QDF)" : "two.mzq (MZQ)" ) != NULL,
                      "title has file name and format" );
        mzdisk_session_close_all ( &mgr );
        remove ( p );
    }

    /* nálezy bez souborů: chráněný blok za počtem 0 -> Track */
    {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT ( fx_qd_make_protected ( &doc ), "protected fixture" );
        char p[512];
        TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "prot.mzq", p, sizeof ( p ) ), 0 );
        st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
        TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_QD );
        TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_BLOCK_MAP );
        mzdisk_session_close_all ( &mgr );
        remove ( p );
    }

    /* nenaformátovaný disk (bez počtu, výpis nejde otevřít) -> Track */
    {
        st_MZDSK_QD_DOC doc;
        memset ( &doc, 0, sizeof ( doc ) );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, true ), MZDSK_QD_OK );
        char p[512];
        TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "blank.qdf", p, sizeof ( p ) ), 0 );
        st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
        TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_BLOCK_MAP );
        mzdisk_session_close_all ( &mgr );
        remove ( p );
    }

    /* naformátovaný prázdný disk (čistý, 0 souborů) -> Directory */
    {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "empty fixture" );
        char p[512];
        TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "empty.mzq", p, sizeof ( p ) ), 0 );
        st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
        TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_FS_DIR );
        mzdisk_session_close_all ( &mgr );
        remove ( p );
    }

    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Reload Quick Disku nechá zobrazený panel, i když se obsah souboru změnil; nové načtení ho dál vybírá
 *        podle obsahu. Chybějící soubor, prázdné okno a DSK: chyba beze změny, panel zůstane.
 */
static int test_session_reload_keeps_tab ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_EQ_INT ( mzdisk_session_reload ( NULL ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( mzdisk_session_reload ( s ), MZDSK_RES_INVALID_PARAM );

    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "fixture" );
    char p[512];
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "rel.qdf", p, sizeof ( p ) ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    static const int tabs[] = { MZDISK_TAB_INFO, MZDISK_TAB_BLOCK_MAP, MZDISK_TAB_HEXDUMP, MZDISK_TAB_FS_DIR,
                                MZDISK_TAB_FS_MAINT };
    for ( size_t i = 0; i < sizeof ( tabs ) / sizeof ( tabs[0] ); i++ ) {
        s->active_tab = tabs[i];
        s->is_dirty = true;
        TEST_ASSERT_EQ_INT ( mzdisk_session_reload ( s ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( s->active_tab, tabs[i] );
        TEST_ASSERT ( !s->is_dirty, "changes discarded" );
        TEST_ASSERT_EQ_STR ( s->filepath, p );
    }

    /* soubor se mezitím změnil na nenaformátovaný: Maintenance zůstane, nové načtení vybere Track */
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, true ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "rel.qdf", p, sizeof ( p ) ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_session_reload ( s ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, 0 );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_FS_MAINT );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_BLOCK_MAP );

    /* soubor zmizel: dokument i panel zůstanou */
    remove ( p );
    s->active_tab = MZDISK_TAB_INFO;
    const st_MZDSK_QD_DOC *before = s->qd;
    TEST_ASSERT ( mzdisk_session_reload ( s ) != MZDSK_RES_OK, "missing file" );
    TEST_ASSERT ( s->qd == before, "document kept" );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_INFO );
    mzdisk_session_close_all ( &mgr );

    char dsk[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/rel.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( create_dsk_file ( dsk, mzdsk_tools_format_basic, 80, 2 ), EXIT_SUCCESS );
    s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, dsk ), MZDSK_RES_OK );
    s->active_tab = MZDISK_TAB_GEOMETRY;
    TEST_ASSERT_EQ_INT ( mzdisk_session_reload ( s ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_GEOMETRY );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Neúspěšné načtení `.mzq`, který obrazem není: chyba, dosavadní DSK i cesta zůstanou; totéž nad QD. */
static int test_session_load_qd_failure_keeps_previous ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char dsk[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/keep.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( create_dsk_file ( dsk, mzdsk_tools_format_basic, 80, 2 ), EXIT_SUCCESS );
    char bad[512];
    snprintf ( bad, sizeof ( bad ), "%s/bad.mzq", s_tmpdir );
    FILE *f = fopen ( bad, "wb" );
    TEST_ASSERT_NOT_NULL ( f );
    fputs ( "this is not a quick disk image", f );
    fclose ( f );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, dsk ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_DSK );
    TEST_ASSERT_NULL ( mzdisk_session_media_error ( s ) );
    s->is_dirty = true;

    TEST_ASSERT ( mzdisk_session_load ( s, bad ) != MZDSK_RES_OK, "bad.mzq refused" );
    TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_DSK );
    TEST_ASSERT ( s->has_disk, "DSK kept" );
    TEST_ASSERT_NULL ( s->qd );
    TEST_ASSERT ( s->is_dirty, "unsaved changes kept" );
    TEST_ASSERT_EQ_STR ( s->filepath, dsk );
    TEST_ASSERT_NOT_NULL ( mzdisk_session_media_error ( s ) );
    TEST_ASSERT_EQ_STR ( mzdisk_session_media_error ( s ), "Not a Quick Disk image" );

    /* totéž nad QD: dokument i cesta zůstanou */
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "fixture" );
    char qdf[512];
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "keep.qdf", qdf, sizeof ( qdf ) ), 0 );
    s->is_dirty = false;
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, qdf ), MZDSK_RES_OK );
    TEST_ASSERT ( !s->has_disk, "DSK replaced" );
    st_MZDSK_QD_DOC *before = s->qd;
    TEST_ASSERT ( mzdisk_session_load ( s, bad ) != MZDSK_RES_OK, "bad.mzq refused over QD" );
    TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_QD );
    TEST_ASSERT ( s->qd == before, "same document" );
    TEST_ASSERT_EQ_STR ( s->filepath, qdf );

    /* chybějící soubor s příponou .qdf: chyba, QD zůstane */
    char missing[512];
    snprintf ( missing, sizeof ( missing ), "%s/missing.qdf", s_tmpdir );
    TEST_ASSERT ( mzdisk_session_load ( s, missing ) != MZDSK_RES_OK, "missing refused" );
    TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_QD );

    /* úspěšné DSK po QD: médium DSK, dokument QD uvolněný */
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, dsk ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_DSK );
    TEST_ASSERT_NULL ( s->qd );
    TEST_ASSERT_NULL ( mzdisk_session_media_error ( s ) );

    mzdisk_session_close_all ( &mgr );
    remove ( dsk );
    remove ( bad );
    remove ( qdf );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Save a Save As QD: uložení stejného formátu, Save As jiného formátu odmítnuté s "Use Convert copy". */
static int test_session_qd_save_and_save_as ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "fixture" );
    char p[512];
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "orig.qdf", p, sizeof ( p ) ), 0 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );

    /* změna v paměti (jen přes knihovnu, panel Directory QD ještě není) */
    TEST_ASSERT_EQ_INT ( fx_qd_put ( s->qd, "ADDED", 50, 3 ), MZDSK_QD_OK );
    s->is_dirty = true;
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );
    TEST_ASSERT ( !s->is_dirty, "clean after save" );
    uint32_t size = 0;
    uint8_t *data = fx_qd_read_file ( p, &size );
    TEST_ASSERT_NOT_NULL ( data );
    TEST_ASSERT_EQ_INT ( (int) size, (int) s->qd->img.size );
    TEST_ASSERT ( memcmp ( data, s->qd->img.data, size ) == 0, "file equals document" );
    free ( data );

    /* Save As stejného formátu přepne okno na novou cestu */
    char p2[512];
    snprintf ( p2, sizeof ( p2 ), "%s/second.qdf", s_tmpdir );
    s->is_dirty = true;
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_as ( &mgr, s, p2 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( s->filepath, p2 );
    TEST_ASSERT ( !s->is_dirty, "clean after save as" );
    TEST_ASSERT ( strstr ( s->display_name, "second.qdf" ) != NULL, "display name follows path" );

    /* Save As jiného formátu (.mzq) i DSK odmítne, cesta ani soubor nevzniknou */
    const char *other[2] = { "third.mzq", "third.dsk" };
    for ( int i = 0; i < 2; i++ ) {
        char p3[512];
        snprintf ( p3, sizeof ( p3 ), "%s/%s", s_tmpdir, other[i] );
        s->is_dirty = true;
        TEST_ASSERT ( mzdisk_session_save_as ( &mgr, s, p3 ) != MZDSK_RES_OK, "other format refused" );
        TEST_ASSERT_NOT_NULL ( mzdisk_session_media_error ( s ) );
        TEST_ASSERT ( strstr ( mzdisk_session_media_error ( s ), "Use Convert copy" ) != NULL, "reason" );
        TEST_ASSERT_EQ_STR ( s->filepath, p2 );
        TEST_ASSERT ( s->is_dirty, "still dirty" );
        FILE *f = fopen ( p3, "rb" );
        TEST_ASSERT_NULL ( f );
    }

    mzdisk_session_close_all ( &mgr );
    remove ( p );
    remove ( p2 );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Save QD do souboru, který mezitím zmizel, ho nevytvoří znovu (bez CREATE_MISSING, finální review C1).
 *
 * Uložení skončí chybou, soubor nevznikne, okno zůstane dirty a vedle cesty
 * zůstane úplná obnovovací kopie (mzdisk_session_rescue_path()).
 */
static int test_session_qd_save_missing_not_recreated ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "fixture" );
    char p[512];
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "gone.qdf", p, sizeof ( p ) ), 0 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( s->qd, "ADDED", 50, 3 ), MZDSK_QD_OK );
    s->is_dirty = true;
    TEST_ASSERT_EQ_INT ( remove ( p ), 0 );

    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( s->is_dirty, "still dirty" );
    FILE *f = fopen ( p, "rb" );
    TEST_ASSERT_NULL ( f );
    const char *rp = mzdisk_session_rescue_path ( s );
    TEST_ASSERT_NOT_NULL ( rp );
    char rescue[1100];
    snprintf ( rescue, sizeof ( rescue ), "%s", rp );
    uint32_t size = 0;
    uint8_t *data = fx_qd_read_file ( rescue, &size );
    TEST_ASSERT_NOT_NULL ( data );
    TEST_ASSERT ( size == s->qd->img.size && memcmp ( data, s->qd->img.data, size ) == 0, "rescue holds the document" );
    free ( data );

    mzdisk_session_close_all ( &mgr );
    remove ( rescue );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Save Copy As (QD i DSK): soubor kopie vznikne, cesta okna a dirty se nemění; stejná cesta se odmítne. */
static int test_session_qd_save_copy_as ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 1 ), "fixture" );
    char p[512];
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "src.mzq", p, sizeof ( p ) ), 0 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( s->qd, "COPY", 40, 9 ), MZDSK_QD_OK );
    s->is_dirty = true;

    char c[512];
    snprintf ( c, sizeof ( c ), "%s/copy.mzq", s_tmpdir );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( &mgr, s, c ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( s->filepath, p );
    TEST_ASSERT ( s->is_dirty, "dirty unchanged" );
    uint32_t size = 0;
    uint8_t *data = fx_qd_read_file ( c, &size );
    TEST_ASSERT_NOT_NULL ( data );
    TEST_ASSERT_EQ_INT ( (int) size, (int) s->qd->img.size );
    TEST_ASSERT ( memcmp ( data, s->qd->img.data, size ) == 0, "copy equals document" );
    free ( data );

    /* kopie do vlastního souboru a do jiného formátu se odmítne */
    TEST_ASSERT ( mzdisk_session_save_copy_as ( &mgr, s, p ) != MZDSK_RES_OK, "same path refused" );
    TEST_ASSERT_NOT_NULL ( mzdisk_session_media_error ( s ) );
    char c2[512];
    snprintf ( c2, sizeof ( c2 ), "%s/copy.qdf", s_tmpdir );
    TEST_ASSERT ( mzdisk_session_save_copy_as ( &mgr, s, c2 ) != MZDSK_RES_OK, "other format refused" );
    TEST_ASSERT ( strstr ( mzdisk_session_media_error ( s ), "Use Convert copy" ) != NULL, "reason" );
    mzdisk_session_close_all ( &mgr );

    /* DSK: kopie vznikne, cesta a dirty beze změny */
    char dsk[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/src.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( create_dsk_file ( dsk, mzdsk_tools_format_basic, 80, 2 ), EXIT_SUCCESS );
    s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, dsk ), MZDSK_RES_OK );
    s->is_dirty = true;
    char dc[512];
    snprintf ( dc, sizeof ( dc ), "%s/copy.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( &mgr, s, dc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( s->filepath, dsk );
    TEST_ASSERT ( s->disc.filename == s->filepath, "disc.filename restored" );
    TEST_ASSERT ( s->is_dirty, "DSK dirty unchanged" );
    data = fx_qd_read_file ( dc, &size );
    TEST_ASSERT_NOT_NULL ( data );
    free ( data );
    TEST_ASSERT ( mzdisk_session_save_copy_as ( &mgr, s, dsk ) != MZDSK_RES_OK, "DSK same path refused" );

    mzdisk_session_close_all ( &mgr );
    remove ( p );
    remove ( c );
    remove ( dsk );
    remove ( dc );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Vytvoří pevný odkaz na soubor (cesty ASCII).
 * @param target Existující soubor.
 * @param link   Cesta odkazu.
 * @return true = odkaz vznikl (svazek bez pevných odkazů vrací false).
 */
static bool make_hardlink ( const char *target, const char *link_path )
{
#ifdef _WIN32
    return CreateHardLinkA ( link_path, target, NULL ) != 0;
#else
    return link ( target, link_path ) == 0;
#endif
}


/**
 * @brief Hledání okna pro soubor zvenku: okno se souborem (i přes `..`), prázdné okno s předností zadaného,
 *        aktivního a primárního.
 */
static int test_session_find_window ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char path[512], dotted[600];
    snprintf ( path, sizeof ( path ), "%s/okno.dsk", s_tmpdir );
    snprintf ( dotted, sizeof ( dotted ), "%s/./okno.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( create_dsk_file ( path, mzdsk_tools_format_basic, 80, 2 ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_NULL ( mzdisk_session_find_empty ( &mgr, 0 ) );
    TEST_ASSERT_NULL ( mzdisk_session_find_by_file ( &mgr, path ) );
    st_MZDISK_SESSION *p = mzdisk_session_create_empty ( &mgr, true );
    st_MZDISK_SESSION *a = mzdisk_session_create_empty ( &mgr, false );
    st_MZDISK_SESSION *b = mzdisk_session_create_empty ( &mgr, false );
    TEST_ASSERT ( p && a && b, "sessions" );

    mgr.active_id = a->id;
    TEST_ASSERT ( mzdisk_session_find_empty ( &mgr, b->id ) == b, "the given window first" );
    TEST_ASSERT ( mzdisk_session_find_empty ( &mgr, 0 ) == a, "then the active one" );
    TEST_ASSERT ( mzdisk_session_find_empty ( &mgr, 9999 ) == a, "unknown id" );
    mgr.active_id = 0;
    TEST_ASSERT ( mzdisk_session_find_empty ( &mgr, 0 ) == p, "then the primary one" );

    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( p, path ), MZDSK_RES_OK );
    TEST_ASSERT ( mzdisk_session_find_empty ( &mgr, p->id ) == a, "a window with a disk is not empty" );
    TEST_ASSERT ( mzdisk_session_find_by_file ( &mgr, path ) == p, "by path" );
    TEST_ASSERT ( mzdisk_session_find_by_file ( &mgr, dotted ) == p, "by identity" );
    TEST_ASSERT_NULL ( mzdisk_session_find_by_file ( &mgr, "" ) );
    TEST_ASSERT_NULL ( mzdisk_session_find_by_file ( NULL, path ) );
    mzdisk_session_close_all ( &mgr );
    return 0;
}


/**
 * @brief Ochrana cíle (RB7): vlastní soubor přes `..` a pevný odkaz, soubor druhého okna (DSK i QD) se odmítnou, nový soubor projde.
 *
 * Save Copy As i Convert copy skončí chybou se správným důvodem a žádný
 * soubor se nezmění.
 */
static int test_session_target_in_other_window ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char sub[512], p_src[512], p_other[512], p_dsk[512], v_src[600], v_other[600], v_dsk[600], p_new[512], p_link[512];
    snprintf ( sub, sizeof ( sub ), "%s/sub", s_tmpdir );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_mkdir_p ( sub ), 0 );
    snprintf ( v_src, sizeof ( v_src ), "%s/../src.mzq", sub );
    snprintf ( v_other, sizeof ( v_other ), "%s/../other.mzq", sub );
    snprintf ( v_dsk, sizeof ( v_dsk ), "%s/../disk.dsk", sub );
    snprintf ( p_new, sizeof ( p_new ), "%s/nový.mzq", s_tmpdir );
    snprintf ( p_link, sizeof ( p_link ), "%s/link.mzq", s_tmpdir );

    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 1 ), "fixture" );
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "src.mzq", p_src, sizeof ( p_src ) ), 0 );
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 2 ), "fixture 2" );
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "other.mzq", p_other, sizeof ( p_other ) ), 0 );
    snprintf ( p_dsk, sizeof ( p_dsk ), "%s/disk.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( create_dsk_file ( p_dsk, mzdsk_tools_format_basic, 80, 2 ), EXIT_SUCCESS );
    uint32_t n_src = 0, n_other = 0, n_dsk = 0;
    uint8_t *b_src = fx_qd_read_file ( p_src, &n_src );
    uint8_t *b_other = fx_qd_read_file ( p_other, &n_other );
    uint8_t *b_dsk = fx_qd_read_file ( p_dsk, &n_dsk );
    TEST_ASSERT ( b_src && b_other && b_dsk, "read originals" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    st_MZDISK_SESSION *o = mzdisk_session_create_empty ( &mgr, false );
    st_MZDISK_SESSION *k = mzdisk_session_create_empty ( &mgr, false );
    st_MZDISK_SESSION *e = mzdisk_session_create_empty ( &mgr, false );
    TEST_ASSERT ( s && o && k && e, "sessions" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p_src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( o, p_other ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( k, p_dsk ), MZDSK_RES_OK );

    /* kontrola samotná */
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, s, p_src ), MZDISK_TARGET_IS_SOURCE );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, s, v_src ), MZDISK_TARGET_IS_SOURCE );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, s, v_other ), MZDISK_TARGET_OPEN_ELSEWHERE );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, s, v_dsk ), MZDISK_TARGET_OPEN_ELSEWHERE );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, k, v_src ), MZDISK_TARGET_OPEN_ELSEWHERE );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, s, p_new ), MZDISK_TARGET_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, e, p_new ), MZDISK_TARGET_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, s, "" ), MZDISK_TARGET_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, s, NULL ), MZDISK_TARGET_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( NULL, s, v_src ), MZDISK_TARGET_IS_SOURCE );
#ifdef _WIN32
    char up[600];
    snprintf ( up, sizeof ( up ), "%s/OTHER.MZQ", s_tmpdir );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, s, up ), MZDISK_TARGET_OPEN_ELSEWHERE );
#endif
    if ( make_hardlink ( p_src, p_link ) ) {
        TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, s, p_link ), MZDISK_TARGET_IS_SOURCE );
        TEST_ASSERT_EQ_INT ( mzdisk_session_check_target ( &mgr, o, p_link ), MZDISK_TARGET_OPEN_ELSEWHERE );
        remove ( p_link );
    } else {
        printf ( "  note: hard links are not available, that part was skipped\n" );
    }

    /* Save Copy As: odmítnuto s důvodem, dirty beze změny */
    TEST_ASSERT_EQ_INT ( fx_qd_put ( s->qd, "EDIT", 40, 9 ), MZDSK_QD_OK );
    s->is_dirty = true;
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( &mgr, s, v_src ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_STR ( mzdisk_session_media_error ( s ), "Source and target are the same file" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( &mgr, s, v_other ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_STR ( mzdisk_session_media_error ( s ), "The file is open in another window." );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( &mgr, k, v_dsk ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( &mgr, k, v_src ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_STR ( mzdisk_session_media_error ( k ), "The file is open in another window." );
    TEST_ASSERT ( s->is_dirty, "dirty unchanged" );

    /* Convert copy: převod zůstane připravený pro jiný cíl */
    st_PANEL_QD_MAINT_DATA *m = &s->qd_maint;
    const char *bad[2] = { v_src, v_other };
    const char *why[2] = { "Source and target are the same file", "The file is open in another window." };
    for ( int i = 0; i < 2; i++ ) {
        TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( m, s->qd ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( m, s->qd, mzdisk_session_check_target ( &mgr, s, bad[i] ), bad[i] ),
                             MZDSK_QD_ERR_SAME_PATH );
        char txt[512];
        panel_qd_maint_convert_failure_text ( m, txt, sizeof ( txt ) );
        TEST_ASSERT ( strstr ( txt, why[i] ) != NULL, "convert reason" );
        TEST_ASSERT ( m->conv_ready, "conversion kept" );
    }

    /* export MZT: stejná kontrola těsně před zápisem */
    panel_qd_load ( &s->qd_dir, s->qd );
    panel_qd_dir_update ( &s->qd_dir, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_all ( &s->qd_dir.dir, s->qd_dir.selected, true );
    const char *mzt_bad[3] = { v_src, v_other, v_dsk };
    for ( int i = 0; i < 3; i++ ) {
        uint32_t n_exp = 7;
        TEST_ASSERT_EQ_INT ( panel_qd_export_mzt ( &s->qd_dir, s->qd,
                                                   mzdisk_session_check_target ( &mgr, s, mzt_bad[i] ),
                                                   mzt_bad[i], &n_exp, NULL ), MZDSK_QD_ERR_SAME_PATH );
        TEST_ASSERT_EQ_INT ( (int) n_exp, 0 );
    }

    /* žádný soubor se nezměnil */
    uint32_t n = 0;
    uint8_t *b = fx_qd_read_file ( p_src, &n );
    TEST_ASSERT ( b && n == n_src && memcmp ( b, b_src, n ) == 0, "source file unchanged" );
    free ( b );
    b = fx_qd_read_file ( p_other, &n );
    TEST_ASSERT ( b && n == n_other && memcmp ( b, b_other, n ) == 0, "other file unchanged" );
    free ( b );
    b = fx_qd_read_file ( p_dsk, &n );
    TEST_ASSERT ( b && n == n_dsk && memcmp ( b, b_dsk, n ) == 0, "DSK file unchanged" );
    free ( b );

    /* nový soubor (cesta s diakritikou) projde; otevřený v dalším okně se pak odmítne také */
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( &mgr, s, p_new ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( e, p_new ), MZDSK_RES_OK );
    char v_new[600];
    snprintf ( v_new, sizeof ( v_new ), "%s/../nový.mzq", sub );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( &mgr, s, v_new ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_STR ( mzdisk_session_media_error ( s ), "The file is open in another window." );

    mzdisk_session_close_all ( &mgr );
    free ( b_src );
    free ( b_other );
    free ( b_dsk );
    remove ( p_src );
    remove ( p_other );
    remove ( p_dsk );
    mzdisk_fs_remove ( p_new );
    rmdir ( sub );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Save As do souboru jiného okna se odmítne (bug 2026-12-16-007), vlastní soubor okna projde.
 *
 * Platí pro DSK i Quick Disk, i přes cestu s `..`, u Quick Disku s diakritikou. Po
 * odmítnutí je soubor druhého okna bajtově stejný a dokument, cesta, jméno
 * okna i dirty prvního okna beze změny.
 */
static int test_session_save_as_other_window ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char sub[512];
    snprintf ( sub, sizeof ( sub ), "%s/sub", s_tmpdir );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_mkdir_p ( sub ), 0 );

    /* [0] DSK, [1] Quick Disk: a = soubor okna, b = soubor druhého okna téhož druhu */
    char a[2][512], b[2][512];
    snprintf ( a[0], sizeof ( a[0] ), "%s/a.dsk", s_tmpdir );
    snprintf ( b[0], sizeof ( b[0] ), "%s/b.dsk", s_tmpdir );
    snprintf ( a[1], sizeof ( a[1] ), "%s/a.qdf", s_tmpdir );
    snprintf ( b[1], sizeof ( b[1] ), "%s/druh\xc3\xbd.qdf", s_tmpdir );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT_EQ_INT ( create_dsk_file ( a[0], mzdsk_tools_format_basic, 40, 1 ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_copy_file ( a[0], b[0] ), 0 );
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ) && fx_qd_write ( &doc, a[1] ), "QD 1" );
    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ) && fx_qd_write ( &doc, b[1] ), "QD 2" );
    mzdsk_qd_doc_free ( &doc );

    static st_MZDISK_SESSION_MANAGER mgr;
    for ( int i = 0; i < 2; i++ ) {
        mzdisk_session_manager_init ( &mgr );
        st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
        st_MZDISK_SESSION *o = mzdisk_session_create_empty ( &mgr, false );
        TEST_ASSERT ( s && o, "sessions" );
        TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, a[i] ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( mzdisk_session_load ( o, b[i] ), MZDSK_RES_OK );
        s->is_dirty = true;
        char name[sizeof ( s->display_name )];
        snprintf ( name, sizeof ( name ), "%s", s->display_name );
        uint32_t n0 = 0, n1 = 0;
        uint8_t *before = fx_qd_read_file ( b[i], &n0 );
        TEST_ASSERT_NOT_NULL ( before );

        char other[600];
        snprintf ( other, sizeof ( other ), "%s/../%s", sub, b[i] + strlen ( s_tmpdir ) + 1 );
        const char *targets[2] = { b[i], other };
        for ( int t = 0; t < 2; t++ ) {
            TEST_ASSERT_EQ_INT ( mzdisk_session_save_as ( &mgr, s, targets[t] ), MZDSK_RES_INVALID_PARAM );
            TEST_ASSERT_NOT_NULL ( mzdisk_session_media_error ( s ) );
            TEST_ASSERT_EQ_STR ( mzdisk_session_media_error ( s ), "The file is open in another window." );
            TEST_ASSERT_EQ_STR ( s->filepath, a[i] );
            TEST_ASSERT_EQ_STR ( s->display_name, name );
            TEST_ASSERT ( s->is_dirty, "dirty unchanged" );
            if ( i == 0 ) TEST_ASSERT ( s->disc.filename == s->filepath, "disc filename points to session path" );
        }
        uint8_t *after = fx_qd_read_file ( b[i], &n1 );
        TEST_ASSERT ( after && n0 == n1 && memcmp ( before, after, n0 ) == 0, "file of the other window unchanged" );
        free ( before );
        free ( after );

        /* vlastní soubor okna: totéž co Save */
        TEST_ASSERT_EQ_INT ( mzdisk_session_save_as ( &mgr, s, a[i] ), MZDSK_RES_OK );
        TEST_ASSERT ( !s->is_dirty, "clean after saving to its own file" );
        /* po zavření druhého okna je cíl volný */
        TEST_ASSERT ( mzdisk_session_close_by_id ( &mgr, o->id ), "close the other window" );
        TEST_ASSERT_EQ_INT ( mzdisk_session_save_as ( &mgr, s, b[i] ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_STR ( s->filepath, b[i] );
        mzdisk_session_close_all ( &mgr );
        mzdisk_fs_remove ( a[i] );
        mzdisk_fs_remove ( b[i] );
    }
    rmdir ( sub );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief "Vlastní" okno New Disk a kontrola cíle (bug 2026-12-16-007).
 *
 * Vlastní je okno, které New Disk vyvolalo, jinak primární; zaneprázdněné
 * okno disk nevymění, takže i jeho soubor je pro New Disk cizí. Soubor
 * vlastního okna se odmítne, když ho má otevřený i další okno.
 */
static int test_session_check_new_disk ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char p1[512], p2[512], pn[512];
    snprintf ( p1, sizeof ( p1 ), "%s/one.dsk", s_tmpdir );
    snprintf ( p2, sizeof ( p2 ), "%s/two.qdf", s_tmpdir );
    snprintf ( pn, sizeof ( pn ), "%s/new.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( create_dsk_file ( p1, mzdsk_tools_format_basic, 40, 1 ), EXIT_SUCCESS );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ) && fx_qd_write ( &doc, p2 ), "QD" );
    mzdsk_qd_doc_free ( &doc );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_NULL ( mzdisk_session_new_disk_window ( &mgr, 0 ) );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    st_MZDISK_SESSION *o = mzdisk_session_create_empty ( &mgr, false );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p1 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( o, p2 ), MZDSK_RES_OK );

    TEST_ASSERT ( mzdisk_session_new_disk_window ( &mgr, o->id ) == o, "the window that asked" );
    TEST_ASSERT ( mzdisk_session_new_disk_window ( &mgr, 0 ) == s, "no window: primary" );
    TEST_ASSERT ( mzdisk_session_new_disk_window ( &mgr, 999 ) == s, "closed window: primary" );

    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( &mgr, s->id, pn ), MZDISK_TARGET_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( &mgr, s->id, p1 ), MZDISK_TARGET_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( &mgr, s->id, p2 ), MZDISK_TARGET_OPEN_ELSEWHERE );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( &mgr, o->id, p2 ), MZDISK_TARGET_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( &mgr, o->id, p1 ), MZDISK_TARGET_OPEN_ELSEWHERE );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( &mgr, 0, p1 ), MZDISK_TARGET_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( &mgr, s->id, "" ), MZDISK_TARGET_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( NULL, 1, p1 ), MZDISK_TARGET_OK );

    /* tentýž soubor ve vlastním i dalším okně */
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( o, p1 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( &mgr, s->id, p1 ), MZDISK_TARGET_OPEN_ELSEWHERE );

    mzdisk_session_close_all ( &mgr );
    remove ( p1 );
    remove ( p2 );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Close Disk nad QD v primárním okně: okno zůstane EMPTY se stejným id, dokument uvolněný. */
static int test_session_qd_close_primary_empty ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "fixture" );
    char p[512];
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "close.qdf", p, sizeof ( p ) ), 0 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    const uint64_t id = s->id;
    TEST_ASSERT ( mzdisk_session_close_disk_by_id ( &mgr, id ), "closed" );
    st_MZDISK_SESSION *e = mzdisk_session_get_by_id ( &mgr, id );
    TEST_ASSERT_NOT_NULL ( e );
    TEST_ASSERT ( e->is_open && e->is_primary, "primary stays" );
    TEST_ASSERT_EQ_INT ( e->media, MZDISK_MEDIA_EMPTY );
    TEST_ASSERT_NULL ( e->qd );
    TEST_ASSERT ( !mzdisk_session_has_media ( e ), "empty" );
    TEST_ASSERT_EQ_STR ( e->filepath, "" );

    /* detached okno s QD se zavře celé */
    st_MZDISK_SESSION *d = mzdisk_session_create_empty ( &mgr, false );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( d, p ), MZDSK_RES_OK );
    const uint64_t did = d->id;
    TEST_ASSERT ( mzdisk_session_close_disk_by_id ( &mgr, did ), "detached closed" );
    TEST_ASSERT_NULL ( mzdisk_session_get_by_id ( &mgr, did ) );

    mzdisk_session_close_all ( &mgr );
    remove ( p );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * Připravená kopie Maintenance (Set count), výběr Recover i výsledky patří
 * médiu okna: soubor otevřený v jiném okně se odmítne a kopie zůstane,
 * načtení jiného obrazu, diskety i zavření média vše uvolní.
 */
static int test_session_qd_maint_copy_released ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    st_MZDSK_QD_DOC doc;
    char p[512], p2[512], p_dsk[512];
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "fixture" );
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "a.qdf", p, sizeof ( p ) ), 0 );
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "fixture 2" );
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "b.qdf", p2, sizeof ( p2 ) ), 0 );
    snprintf ( p_dsk, sizeof ( p_dsk ), "%s/disk.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( create_dsk_file ( p_dsk, mzdsk_tools_format_basic, 80, 2 ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    st_MZDISK_SESSION *o = mzdisk_session_create_empty ( &mgr, false );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( o, p2 ), MZDSK_RES_OK );
    const uint64_t id = s->id;

    for ( int how = 0; how < 3; how++ ) {
        TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
        st_PANEL_QD_MAINT_DATA *m = &s->qd_maint;
        TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( m, s->qd ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( panel_qd_maint_count_open ( m, s->qd ), MZDSK_QD_OK );
        snprintf ( m->count_text, sizeof ( m->count_text ), "2" );
        TEST_ASSERT_EQ_INT ( panel_qd_maint_count_update ( m, s->qd ), MZDSK_QD_OK );
        TEST_ASSERT ( m->copy_ready && m->recover.ready, "copy and Recover prepared" );

        const en_MZDISK_TARGET t = mzdisk_session_check_target ( &mgr, s, p2 );
        TEST_ASSERT_EQ_INT ( t, MZDISK_TARGET_OPEN_ELSEWHERE );
        TEST_ASSERT_EQ_INT ( panel_qd_maint_copy_refuse ( m, t, p2 ), MZDSK_QD_ERR_SAME_PATH );
        TEST_ASSERT ( m->copy_ready, "copy kept for another target" );
        TEST_ASSERT_EQ_INT ( m->saved[PANEL_QD_MAINT_COPY_SET_COUNT].result, PANEL_QD_MAINT_RESULT_FAILED );

        if ( how == 0 ) TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
        if ( how == 1 ) TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p_dsk ), MZDSK_RES_OK );
        if ( how == 2 ) {
            TEST_ASSERT ( mzdisk_session_close_disk_by_id ( &mgr, id ), "closed" );
            s = mzdisk_session_get_by_id ( &mgr, id );
            TEST_ASSERT_NOT_NULL ( s );
            m = &s->qd_maint;
        }
        TEST_ASSERT ( !m->copy_ready && !m->recover.ready, "released" );
        TEST_ASSERT_NULL ( m->copy_img.data );
        for ( int op = 0; op < PANEL_QD_MAINT_COPY_OPS; op++ ) {
            TEST_ASSERT_EQ_INT ( m->saved[op].result, PANEL_QD_MAINT_RESULT_NONE );
            TEST_ASSERT ( !m->copy_open[op], "dialog closed" );
        }
    }

    mzdisk_session_close_all ( &mgr );
    remove ( p );
    remove ( p2 );
    remove ( p_dsk );
    rmdir ( s_tmpdir );
    return 0;
}


/* ===================================================================
 *  Save a soubor změněný na disku (bug 2026-12-17-002)
 * =================================================================== */


/** @brief Druhy obrazu, nad kterými se ověřuje Save změněného souboru. */
typedef enum en_CHG_KIND {
    CHG_FSMZ = 0,   /**< DSK, MZ-BASIC. */
    CHG_CPM,        /**< DSK, CP/M SD. */
    CHG_QDF,        /**< Quick Disk QDF. */
    CHG_MZQ,        /**< Quick Disk MZQ. */
    CHG_KINDS       /**< Počet druhů. */
} en_CHG_KIND;


/**
 * @brief Vytvoří v s_tmpdir soubor obrazu daného druhu.
 * @param kind Druh obrazu.
 * @param stem Jméno bez přípony.
 * @param out  Výstup: plná cesta.
 * @param size Velikost @p out.
 * @return true = soubor vznikl.
 */
static bool chg_make_file ( en_CHG_KIND kind, const char *stem, char *out, size_t size )
{
    static const char *ext[CHG_KINDS] = { "dsk", "dsk", "qdf", "mzq" };
    snprintf ( out, size, "%s/%s.%s", s_tmpdir, stem, ext[kind] );
    if ( kind == CHG_FSMZ ) return create_dsk_file ( out, mzdsk_tools_format_basic, 40, 1 ) == EXIT_SUCCESS;
    if ( kind == CHG_CPM ) return create_dsk_file ( out, mzdsk_tools_format_cpm_sd, 40, 2 ) == EXIT_SUCCESS;
    st_MZDSK_QD_DOC doc;
    const bool ok = fx_qd_make_doc ( &doc, kind == CHG_QDF, 1 ) && fx_qd_write ( &doc, out );
    mzdsk_qd_doc_free ( &doc );
    return ok;
}


/**
 * @brief Změní obraz session v paměti (u diskety poslední bajt, u Quick Disku nový soubor) a nastaví dirty.
 * @param s    Session s médiem.
 * @param name Jméno přidaného souboru Quick Disku.
 * @param v    Hodnota posledního bajtu diskety a semínko těla souboru Quick Disku.
 * @return true = změněno.
 */
static bool chg_edit ( st_MZDISK_SESSION *s, const char *name, uint8_t v )
{
    s->is_dirty = true;
    if ( s->media == MZDISK_MEDIA_QD ) return fx_qd_put ( s->qd, name, 50, v ) == MZDSK_QD_OK;
    st_HANDLER *h = s->disc.handler;
    h->spec.memspec.ptr[h->spec.memspec.size - 1] = v;
    return true;
}


/**
 * @brief Přečte otisk souboru na disku; chybějící soubor dá otisk se samými nulami.
 * @param path Cesta.
 * @return Otisk.
 */
static st_MZDISK_FS_PRINT chg_print ( const char *path )
{
    st_MZDISK_FS_PRINT p = { 0, 0 };
    (void) mzdisk_fs_print_file ( path, &p );
    return p;
}


/**
 * @brief Ověří, že se soubor od pořízení otisku nezměnil.
 * @param path Cesta.
 * @param p    Dřívější otisk.
 * @return true = obsah je stejný.
 */
static bool chg_file_is ( const char *path, const st_MZDISK_FS_PRINT *p )
{
    const st_MZDISK_FS_PRINT now = chg_print ( path );
    return mzdisk_fs_print_equal ( &now, p );
}


/**
 * @brief Porovná obsah souboru s obrazem session v paměti.
 * @param path Cesta.
 * @param s    Session.
 * @return true = soubor odpovídá paměti.
 */
static bool chg_file_is_image ( const char *path, const st_MZDISK_SESSION *s )
{
    st_MZDISK_FS_PRINT img;
    return mzdisk_session_print_image ( s, &img ) && chg_file_is ( path, &img );
}


/**
 * @brief Změní poslední bajt souboru "jiným programem"; velikost i čas poslední změny zůstanou.
 *
 * Čas se po zápisu vrátí na původní hodnotu, takže změnu prozradí jen obsah
 * (horší případ než zápis ve stejné sekundě).
 *
 * @param path Cesta (ASCII).
 * @param mask Hodnota, kterou se bajt XORuje (druhé volání se stejnou hodnotou obsah vrátí).
 * @return true = změněno.
 */
static bool chg_foreign_write ( const char *path, uint8_t mask )
{
    struct stat st;
    if ( stat ( path, &st ) != 0 ) return false;
    FILE *f = fopen ( path, "r+b" );
    if ( !f ) return false;
    bool ok = fseek ( f, -1, SEEK_END ) == 0;
    const int c = fgetc ( f );
    ok = ok && c != EOF && fseek ( f, -1, SEEK_END ) == 0 && fputc ( c ^ mask, f ) != EOF;
    ok = ( fclose ( f ) == 0 ) && ok;
    struct utimbuf t;
    t.actime = st.st_atime;
    t.modtime = st.st_mtime;
    return ( utime ( path, &t ) == 0 ) && ok;
}


/** @brief Tělo testu nad jedním druhem obrazu; třetí parametr je cesta připraveného souboru. */
typedef int ( *chg_body_t )( en_CHG_KIND kind, st_MZDISK_SESSION_MANAGER *mgr, const char *path );


/**
 * @brief Spustí tělo testu nad všemi druhy obrazů a uklidí i po selhání.
 * @param body Tělo testu (0 = OK).
 * @return 0 = všechny druhy prošly.
 */
static int run_chg_test ( chg_body_t body )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    static const char *names[CHG_KINDS] = { "FSMZ", "CP/M", "QDF", "MZQ" };
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    int rc = 0;
    for ( int k = 0; k < CHG_KINDS; k++ ) {
        char p[512];
        mzdisk_session_manager_init ( &mgr );
        const int one = chg_make_file ( (en_CHG_KIND) k, "shared", p, sizeof ( p ) )
                        ? body ( (en_CHG_KIND) k, &mgr, p ) : 1;
        if ( one ) printf ( " [%s]", names[k] );
        rc |= one;
        mzdisk_session_close_all ( &mgr );
        remove ( p );
    }
    rmdir ( s_tmpdir );
    return rc;
}


/**
 * @brief Otevře soubor v novém okně.
 * @param mgr  Správce session.
 * @param path Cesta.
 * @return Session, NULL = selhalo.
 */
static st_MZDISK_SESSION *chg_open ( st_MZDISK_SESSION_MANAGER *mgr, const char *path )
{
    return mzdisk_session_open ( mgr, path ) == MZDSK_RES_OK ? mzdisk_session_get_active ( mgr ) : NULL;
}


/** @brief Tělo: dvě okna nad jedním souborem, Save druhého nepřepíše změny prvního bez souhlasu. */
static int chg_two_windows_body ( en_CHG_KIND kind, st_MZDISK_SESSION_MANAGER *mgr, const char *path )
{
    (void) kind;
    st_MZDISK_SESSION *a = chg_open ( mgr, path );
    st_MZDISK_SESSION *b = chg_open ( mgr, path );
    TEST_ASSERT ( a && b && a != b, "two windows" );
    TEST_ASSERT ( chg_edit ( a, "FROMA", 0xa1 ) && chg_edit ( b, "FROMB", 0xb2 ), "edits" );

    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( b ), MZDSK_RES_OK );
    TEST_ASSERT ( !mzdisk_session_save_refused ( b ), "B saved" );
    const st_MZDISK_FS_PRINT saved_b = chg_print ( path );

    /* Save v A nic nezapíše a důvod je poznat; opakování se chová stejně */
    for ( int i = 0; i < 2; i++ ) {
        TEST_ASSERT_EQ_INT ( mzdisk_session_save ( a ), MZDSK_RES_INVALID_PARAM );
        TEST_ASSERT ( mzdisk_session_save_refused ( a ), "refused" );
        TEST_ASSERT_NOT_NULL ( mzdisk_session_media_error ( a ) );
        TEST_ASSERT_EQ_STR ( mzdisk_session_media_error ( a ), mzdisk_dlg_file_changed_reason () );
        TEST_ASSERT ( a->is_dirty, "still dirty" );
        TEST_ASSERT ( chg_file_is ( path, &saved_b ), "file keeps changes of B" );
    }

    /* výslovný přepis uloží a další Save se už neptá */
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_overwrite ( a ), MZDSK_RES_OK );
    TEST_ASSERT ( !a->is_dirty && !mzdisk_session_save_refused ( a ), "clean" );
    TEST_ASSERT_NULL ( mzdisk_session_media_error ( a ) );
    TEST_ASSERT ( chg_file_is_image ( path, a ), "file holds A" );
    TEST_ASSERT ( chg_edit ( a, "FROMA2", 0xa3 ), "edit" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( a ), MZDSK_RES_OK );
    TEST_ASSERT ( chg_file_is_image ( path, a ), "file holds A again" );

    /* teď je změněný soubor pro B */
    TEST_ASSERT ( chg_edit ( b, "FROMB2", 0xb4 ), "edit" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( b ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( mzdisk_session_save_refused ( b ), "B refused" );
    return 0;
}

/** @brief Scénář bugu 2026-12-17-002 nad FSMZ, CP/M, QDF i MZQ. */
static int test_session_save_refuses_changed_file ( void )
{
    return run_chg_test ( chg_two_windows_body );
}


/** @brief Tělo: cizí změna se stejnou velikostí a časem se pozná, návrat stejného obsahu ne. */
static int chg_foreign_body ( en_CHG_KIND kind, st_MZDISK_SESSION_MANAGER *mgr, const char *path )
{
    (void) kind;
    st_MZDISK_SESSION *s = chg_open ( mgr, path );
    TEST_ASSERT_NOT_NULL ( s );

    /* bez cizí změny projde Save opakovaně */
    for ( int i = 0; i < 3; i++ ) {
        char name[16];
        snprintf ( name, sizeof ( name ), "EDIT%d", i );
        TEST_ASSERT ( chg_edit ( s, name, (uint8_t) ( 0x10 + i ) ), "edit" );
        TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );
        TEST_ASSERT ( chg_file_is_image ( path, s ), "saved" );
    }

    TEST_ASSERT ( chg_edit ( s, "LAST", 0x77 ), "edit" );
    TEST_ASSERT ( chg_foreign_write ( path, 0x55 ), "foreign write" );
    const st_MZDISK_FS_PRINT foreign = chg_print ( path );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( mzdisk_session_save_refused ( s ) && s->is_dirty, "refused" );
    TEST_ASSERT ( chg_file_is ( path, &foreign ), "foreign content kept" );

    /* jiný program vrátil (nebo přepsal) stejný obsah: není co ztratit */
    TEST_ASSERT ( chg_foreign_write ( path, 0x55 ), "foreign write back" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );
    TEST_ASSERT ( !mzdisk_session_save_refused ( s ) && chg_file_is_image ( path, s ), "saved without asking" );
    return 0;
}

/** @brief Změna jiným programem se stejnou velikostí a stejným časem souboru; stejný obsah se neptá. */
static int test_session_save_foreign_change ( void )
{
    return run_chg_test ( chg_foreign_body );
}


/** @brief Tělo: smazaný soubor se neptá, uložení se chová jako dřív (DSK soubor vytvoří, QD ohlásí chybu). */
static int chg_missing_body ( en_CHG_KIND kind, st_MZDISK_SESSION_MANAGER *mgr, const char *path )
{
    st_MZDISK_SESSION *s = chg_open ( mgr, path );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( chg_edit ( s, "EDIT", 0x42 ), "edit" );
    TEST_ASSERT_EQ_INT ( remove ( path ), 0 );
    en_MZDSK_RES res = MZDSK_RES_OK;
    const en_MZDISK_SAVE_STEP step = mzdisk_session_save_or_ask ( mgr, s, MZDISK_SAVE_ASK_SAVE, &res );
    TEST_ASSERT ( !mzdisk_session_save_refused ( s ), "no question" );
    TEST_ASSERT_EQ_INT ( s->save_ask, MZDISK_SAVE_ASK_NONE );
    if ( kind == CHG_FSMZ || kind == CHG_CPM ) {
        TEST_ASSERT_EQ_INT ( step, MZDISK_SAVE_STEP_SAVED );
        TEST_ASSERT ( chg_file_is_image ( path, s ), "created again" );
        return 0;
    }
    TEST_ASSERT_EQ_INT ( step, MZDISK_SAVE_STEP_FAILED );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_DSK_ERROR );
    TEST_ASSERT ( s->is_dirty, "still dirty" );
    const char *rp = mzdisk_session_rescue_path ( s );
    TEST_ASSERT_NOT_NULL ( rp );
    (void) mzdisk_fs_remove ( rp );
    return 0;
}

/** @brief Soubor smazaný z disku: Save se neptá a dopadne jako dřív. */
static int test_session_save_missing_file_no_question ( void )
{
    return run_chg_test ( chg_missing_body );
}


/** @brief Tělo: otisk po Save As, Save Copy As, Reload, neúspěšném Save a neúspěšném načtení. */
static int chg_print_follows_body ( en_CHG_KIND kind, st_MZDISK_SESSION_MANAGER *mgr, const char *path )
{
    (void) kind;
    char copy[512], as[512], missing[512];
    const char *ext = strrchr ( path, '.' );
    snprintf ( copy, sizeof ( copy ), "%s/copy%s", s_tmpdir, ext );
    snprintf ( as, sizeof ( as ), "%s/as%s", s_tmpdir, ext );
    snprintf ( missing, sizeof ( missing ), "%s/none%s", s_tmpdir, ext );
    st_MZDISK_SESSION *s = chg_open ( mgr, path );
    TEST_ASSERT_NOT_NULL ( s );
    const st_MZDISK_FS_PRINT loaded = chg_print ( path );
    TEST_ASSERT ( s->file_print_valid && mzdisk_fs_print_equal ( &s->file_print, &loaded ), "print after load" );

    /* Save Copy As otisk okna nemění: vlastní soubor je pořád ten načtený */
    TEST_ASSERT ( chg_edit ( s, "E1", 0x31 ), "edit" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( mgr, s, copy ), MZDSK_RES_OK );
    TEST_ASSERT ( mzdisk_fs_print_equal ( &s->file_print, &loaded ), "print not touched by the copy" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );

    /* kopie nezakryje cizí změnu */
    TEST_ASSERT ( chg_edit ( s, "E2", 0x32 ) && chg_foreign_write ( path, 0x0f ), "foreign" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_copy_as ( mgr, s, copy ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( mzdisk_session_save_refused ( s ), "refused" );

    /* Save As jinam: otisk nového souboru, důvod odmítnutí pryč */
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_as ( mgr, s, as ), MZDSK_RES_OK );
    TEST_ASSERT ( !mzdisk_session_save_refused ( s ), "cleared" );
    TEST_ASSERT ( chg_edit ( s, "E3", 0x33 ), "edit" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );
    TEST_ASSERT ( chg_edit ( s, "E4", 0x34 ) && chg_foreign_write ( as, 0x0f ), "foreign" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_INVALID_PARAM );

    /* Save As na vlastní změněný soubor (přepis potvrdil souborový dialog) uloží bez druhého dotazu */
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_as ( mgr, s, as ), MZDSK_RES_OK );
    TEST_ASSERT ( chg_file_is_image ( as, s ), "own file overwritten" );
    TEST_ASSERT ( chg_edit ( s, "E5", 0x35 ), "edit" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );

    /* neúspěšné načtení otisk nemění, Reload ho vezme z načteného souboru */
    TEST_ASSERT ( chg_edit ( s, "E6", 0x36 ) && chg_foreign_write ( as, 0x0f ), "foreign" );
    TEST_ASSERT ( mzdisk_session_load ( s, missing ) != MZDSK_RES_OK, "missing file" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( mzdisk_session_save_refused ( s ), "still refused" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, as ), MZDSK_RES_OK );
    TEST_ASSERT ( !mzdisk_session_save_refused ( s ), "cleared by reload" );
    s->is_dirty = true;
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );
    remove ( copy );
    remove ( as );
    return 0;
}

/** @brief Otisk okna: mění ho načtení, Save a Save As, ne kopie ani neúspěch. */
static int test_session_save_print_follows_file ( void )
{
    return run_chg_test ( chg_print_follows_body );
}


/** @brief Neúspěšné uložení po Overwrite otisk nezmění a nechá okno se změnami i odloženou akcí. */
static int test_session_save_failed_keeps_print ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char p[512];
    TEST_ASSERT ( chg_make_file ( CHG_FSMZ, "fail", p, sizeof ( p ) ), "fixture" );
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = chg_open ( &mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    const st_MZDISK_FS_PRINT loaded = chg_print ( p );
    TEST_ASSERT ( chg_edit ( s, "", 0x21 ) && chg_foreign_write ( p, 0x0f ), "foreign" );
    const st_MZDISK_FS_PRINT foreign = chg_print ( p );

    mzdisk_session_request_pending_close ( s );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, s, MZDISK_SAVE_ASK_PENDING, NULL ), MZDISK_SAVE_STEP_ASKED );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE, -1 );
    const st_MZDISK_SAVE_ANSWERED r = mzdisk_session_save_answer ( &mgr, s, MZDISK_SAVE_ANSWER_OVERWRITE );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    TEST_ASSERT ( r.tried && r.res == MZDSK_RES_DSK_ERROR, "save failed" );
    TEST_ASSERT ( !r.run_pending && !r.open_save_as && !r.cancel_exit, "nothing continues" );
    TEST_ASSERT ( s->is_dirty && s->pending_close, "window keeps changes and the waiting action" );
    TEST_ASSERT ( mzdisk_session_unsaved_waits ( s ), "unsaved changes modal returns" );
    TEST_ASSERT ( chg_file_is ( p, &foreign ), "file untouched" );
    TEST_ASSERT ( s->file_print_valid && mzdisk_fs_print_equal ( &s->file_print, &loaded ), "print unchanged" );
    /* další pokus se zase zeptá */
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, s, MZDISK_SAVE_ASK_PENDING, NULL ), MZDISK_SAVE_STEP_ASKED );

    mzdisk_session_close_all ( &mgr );
    remove ( p );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Quick Disk v cestě s diakritikou: změna souboru se pozná a Overwrite uloží. */
static int test_session_save_changed_utf8 ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "fixture" );
    char p[512], other[512];
    snprintf ( other, sizeof ( other ), "%s/other.qdf", s_tmpdir );
    /* žluťoučký.qdf */
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "\xc5\xbelu\xc5\xa5ou\xc4\x8dk\xc3\xbd.qdf", p, sizeof ( p ) ), 0 );
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ) && fx_qd_write ( &doc, other ), "other" );
    mzdsk_qd_doc_free ( &doc );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = chg_open ( &mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( chg_edit ( s, "EDIT", 1 ), "edit" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_copy_file ( other, p ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( mzdisk_session_save_refused ( s ), "refused" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_overwrite ( s ), MZDSK_RES_OK );
    TEST_ASSERT ( chg_file_is_image ( p, s ), "overwritten" );

    mzdisk_session_close_all ( &mgr );
    (void) mzdisk_fs_remove ( p );
    remove ( other );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Dotaz ze samotného Save: Cancel, Save As a Overwrite; věta o jiném okně jen když tam soubor je. */
static int test_session_save_ask_answers ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char p[512];
    TEST_ASSERT ( chg_make_file ( CHG_QDF, "ask", p, sizeof ( p ) ), "fixture" );
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *a = chg_open ( &mgr, p );
    st_MZDISK_SESSION *b = chg_open ( &mgr, p );
    TEST_ASSERT ( a && b, "windows" );
    TEST_ASSERT_NULL ( mzdisk_session_save_ask_first ( &mgr ) );
    TEST_ASSERT ( chg_edit ( a, "FROMA", 1 ) && chg_edit ( b, "FROMB", 2 ), "edits" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, b, MZDISK_SAVE_ASK_SAVE, NULL ), MZDISK_SAVE_STEP_SAVED );
    TEST_ASSERT_EQ_INT ( b->save_ask, MZDISK_SAVE_ASK_NONE );
    const st_MZDISK_FS_PRINT saved_b = chg_print ( p );

    static const en_MZDISK_SAVE_ANSWER refuse[2] = { MZDISK_SAVE_ANSWER_CANCEL, MZDISK_SAVE_ANSWER_SAVE_AS };
    for ( int i = 0; i < 2; i++ ) {
        snprintf ( a->last_save_error, sizeof ( a->last_save_error ), "old" );
        en_MZDSK_RES res = MZDSK_RES_OK;
        TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, a, MZDISK_SAVE_ASK_SAVE, &res ), MZDISK_SAVE_STEP_ASKED );
        TEST_ASSERT_EQ_INT ( res, MZDSK_RES_INVALID_PARAM );
        TEST_ASSERT_EQ_INT ( a->save_ask, MZDISK_SAVE_ASK_SAVE );
        TEST_ASSERT ( a->save_ask_elsewhere, "other window has the file" );
        TEST_ASSERT_EQ_STR ( a->last_save_error, "" );
        TEST_ASSERT ( mzdisk_session_save_ask_first ( &mgr ) == a, "waits for the answer" );
        const st_MZDISK_SAVE_ANSWERED r = mzdisk_session_save_answer ( &mgr, a, refuse[i] );
        TEST_ASSERT_EQ_INT ( r.why, MZDISK_SAVE_ASK_SAVE );
        TEST_ASSERT ( !r.tried && !r.run_pending && !r.cancel_exit, "nothing saved" );
        TEST_ASSERT_EQ_INT ( r.open_save_as, refuse[i] == MZDISK_SAVE_ANSWER_SAVE_AS );
        TEST_ASSERT_NULL ( mzdisk_session_save_ask_first ( &mgr ) );
        TEST_ASSERT ( a->is_dirty, "still dirty" );
        TEST_ASSERT ( chg_file_is ( p, &saved_b ), "file untouched" );
    }

    /* druhé okno zavřené: věta o jiném okně už neplatí */
    TEST_ASSERT ( mzdisk_session_close_by_id ( &mgr, b->id ), "close B" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, a, MZDISK_SAVE_ASK_SAVE, NULL ), MZDISK_SAVE_STEP_ASKED );
    TEST_ASSERT ( !a->save_ask_elsewhere, "no other window" );
    const st_MZDISK_SAVE_ANSWERED r = mzdisk_session_save_answer ( &mgr, a, MZDISK_SAVE_ANSWER_OVERWRITE );
    TEST_ASSERT ( r.tried && r.res == MZDSK_RES_OK, "overwritten" );
    TEST_ASSERT ( !r.run_pending && !r.open_save_as && !r.cancel_exit, "no waiting action" );
    TEST_ASSERT ( !a->is_dirty && chg_file_is_image ( p, a ), "file holds A" );

    /* bez čekajícího dotazu odpověď nic nedělá */
    TEST_ASSERT ( chg_edit ( a, "MORE", 3 ), "edit" );
    const st_MZDISK_SAVE_ANSWERED none = mzdisk_session_save_answer ( &mgr, a, MZDISK_SAVE_ANSWER_OVERWRITE );
    TEST_ASSERT ( none.why == MZDISK_SAVE_ASK_NONE && !none.tried && a->is_dirty, "no question, no save" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_answer ( &mgr, NULL, MZDISK_SAVE_ANSWER_OVERWRITE ).why, MZDISK_SAVE_ASK_NONE );
    TEST_ASSERT_NULL ( mzdisk_session_save_ask_first ( NULL ) );

    mzdisk_session_close_all ( &mgr );
    remove ( p );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Save z modálu neuložených změn: Overwrite pustí odloženou akci, Cancel a Save As ji zruší. */
static int test_session_save_ask_pending ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char p[512], next[512];
    TEST_ASSERT ( chg_make_file ( CHG_FSMZ, "pend", p, sizeof ( p ) ), "fixture" );
    TEST_ASSERT ( chg_make_file ( CHG_QDF, "next", next, sizeof ( next ) ), "fixture" );
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = chg_open ( &mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( chg_edit ( s, "", 0x51 ) && chg_foreign_write ( p, 0x0f ), "foreign" );
    TEST_ASSERT ( !mzdisk_session_unsaved_waits ( s ) && !mzdisk_session_unsaved_waits ( NULL ), "nothing waits" );

    static const en_MZDISK_SAVE_ANSWER answers[3] = {
        MZDISK_SAVE_ANSWER_CANCEL, MZDISK_SAVE_ANSWER_SAVE_AS, MZDISK_SAVE_ANSWER_OVERWRITE
    };
    for ( int i = 0; i < 3; i++ ) {
        const bool over = answers[i] == MZDISK_SAVE_ANSWER_OVERWRITE;
        mzdisk_session_request_pending_open ( s, next );
        TEST_ASSERT ( mzdisk_session_unsaved_waits ( s ), "unsaved modal" );
        TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, s, MZDISK_SAVE_ASK_PENDING, NULL ), MZDISK_SAVE_STEP_ASKED );
        TEST_ASSERT ( !mzdisk_session_unsaved_waits ( s ), "only one modal at a time" );
        TEST_ASSERT_EQ_STR ( s->pending_open_path, next );
        const st_MZDISK_SAVE_ANSWERED r = mzdisk_session_save_answer ( &mgr, s, answers[i] );
        TEST_ASSERT_EQ_INT ( r.why, MZDISK_SAVE_ASK_PENDING );
        TEST_ASSERT_EQ_INT ( r.run_pending, over );
        TEST_ASSERT_EQ_INT ( r.open_save_as, answers[i] == MZDISK_SAVE_ANSWER_SAVE_AS );
        TEST_ASSERT ( !r.cancel_exit, "no exit" );
        char path[512] = "";
        const en_MZDISK_PENDING_ACTION act = mzdisk_session_take_pending ( s, path, sizeof ( path ) );
        TEST_ASSERT_EQ_INT ( act, over ? MZDISK_PENDING_OPEN : MZDISK_PENDING_NONE );
        TEST_ASSERT_EQ_STR ( path, over ? next : "" );
        TEST_ASSERT_EQ_INT ( s->is_dirty, !over );
    }
    TEST_ASSERT ( chg_file_is_image ( p, s ), "overwritten" );

    /* křížek okna během dotazu ze samotného Save: po Overwrite se okno zavře, po Cancel ne */
    for ( int i = 0; i < 2; i++ ) {
        TEST_ASSERT ( chg_edit ( s, "", (uint8_t) ( 0x58 + i ) ) && chg_foreign_write ( p, i ? 0x11 : 0x0f ), "foreign" );
        TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, s, MZDISK_SAVE_ASK_SAVE, NULL ), MZDISK_SAVE_STEP_ASKED );
        mzdisk_session_request_pending_close ( s );
        TEST_ASSERT ( !mzdisk_session_unsaved_waits ( s ), "the question goes first" );
        const st_MZDISK_SAVE_ANSWERED r = mzdisk_session_save_answer (
            &mgr, s, i ? MZDISK_SAVE_ANSWER_OVERWRITE : MZDISK_SAVE_ANSWER_CANCEL );
        TEST_ASSERT_EQ_INT ( r.run_pending, i == 1 );
        TEST_ASSERT_EQ_INT ( mzdisk_session_take_pending ( s, NULL, 0 ), i ? MZDISK_PENDING_CLOSE : MZDISK_PENDING_NONE );
    }

    /* načtení jiného obrazu a zavření okna čekající dotaz zahodí */
    TEST_ASSERT ( chg_edit ( s, "", 0x52 ) && chg_foreign_write ( p, 0x0f ), "foreign" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, s, MZDISK_SAVE_ASK_SAVE, NULL ), MZDISK_SAVE_STEP_ASKED );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, next ), MZDSK_RES_OK );
    TEST_ASSERT_NULL ( mzdisk_session_save_ask_first ( &mgr ) );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
    TEST_ASSERT ( chg_edit ( s, "", 0x53 ) && chg_foreign_write ( p, 0x0f ), "foreign" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, s, MZDISK_SAVE_ASK_SAVE, NULL ), MZDISK_SAVE_STEP_ASKED );
    TEST_ASSERT ( mzdisk_session_close_by_id ( &mgr, s->id ), "close" );
    TEST_ASSERT_NULL ( mzdisk_session_save_ask_first ( &mgr ) );

    mzdisk_session_close_all ( &mgr );
    remove ( p );
    remove ( next );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Save All při ukončení: nezměněné soubory se uloží, na změněné se ptá postupně, Cancel zruší všechny dotazy. */
static int test_session_save_ask_exit ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char p[3][512];
    static const en_CHG_KIND kinds[3] = { CHG_FSMZ, CHG_QDF, CHG_CPM };
    static const char *stems[3] = { "e0", "e1", "e2" };
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s[3];
    for ( int i = 0; i < 3; i++ ) {
        TEST_ASSERT ( chg_make_file ( kinds[i], stems[i], p[i], sizeof ( p[i] ) ), "fixture" );
        s[i] = chg_open ( &mgr, p[i] );
        TEST_ASSERT_NOT_NULL ( s[i] );
    }

    static const en_MZDISK_SAVE_ANSWER answers[3] = {
        MZDISK_SAVE_ANSWER_CANCEL, MZDISK_SAVE_ANSWER_SAVE_AS, MZDISK_SAVE_ANSWER_OVERWRITE
    };
    for ( int round = 0; round < 3; round++ ) {
        for ( int i = 0; i < 3; i++ ) {
            char name[16];
            snprintf ( name, sizeof ( name ), "R%d", round );
            TEST_ASSERT ( chg_edit ( s[i], name, (uint8_t) ( 0x60 + round ) ), "edit" );
        }
        /* soubory oken 0 a 2 změní jiný program, pokaždé jinak */
        const uint8_t mask = (uint8_t) ( 1u << round );
        TEST_ASSERT ( chg_foreign_write ( p[0], mask ) && chg_foreign_write ( p[2], mask ), "foreign" );
        for ( int i = 0; i < 3; i++ ) {
            TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, s[i], MZDISK_SAVE_ASK_EXIT, NULL ),
                                 i == 1 ? MZDISK_SAVE_STEP_SAVED : MZDISK_SAVE_STEP_ASKED );
        }
        TEST_ASSERT ( !s[1]->is_dirty && chg_file_is_image ( p[1], s[1] ), "unchanged file saved" );
        TEST_ASSERT ( mzdisk_session_save_ask_first ( &mgr ) == s[0], "first window asks first" );

        st_MZDISK_SAVE_ANSWERED r = mzdisk_session_save_answer ( &mgr, s[0], answers[round] );
        TEST_ASSERT_EQ_INT ( r.why, MZDISK_SAVE_ASK_EXIT );
        if ( answers[round] != MZDISK_SAVE_ANSWER_OVERWRITE ) {
            /* ukončení i dotaz druhého okna zrušené, nic nepřepsané */
            TEST_ASSERT ( r.cancel_exit && !r.tried && !r.run_pending, "exit cancelled" );
            TEST_ASSERT_EQ_INT ( r.open_save_as, answers[round] == MZDISK_SAVE_ANSWER_SAVE_AS );
            TEST_ASSERT_NULL ( mzdisk_session_save_ask_first ( &mgr ) );
            TEST_ASSERT ( s[0]->is_dirty && s[2]->is_dirty, "changes stay" );
            TEST_ASSERT ( !chg_file_is_image ( p[0], s[0] ) && !chg_file_is_image ( p[2], s[2] ), "files untouched" );
            continue;
        }
        TEST_ASSERT ( r.tried && r.res == MZDSK_RES_OK && !r.cancel_exit && !r.run_pending, "first saved" );
        TEST_ASSERT ( mzdisk_session_save_ask_first ( &mgr ) == s[2], "second window asks next" );
        r = mzdisk_session_save_answer ( &mgr, s[2], MZDISK_SAVE_ANSWER_OVERWRITE );
        TEST_ASSERT ( r.tried && r.res == MZDSK_RES_OK, "second saved" );
        TEST_ASSERT_NULL ( mzdisk_session_save_ask_first ( &mgr ) );
        for ( int i = 0; i < 3; i++ ) {
            TEST_ASSERT ( !s[i]->is_dirty && chg_file_is_image ( p[i], s[i] ), "all saved" );
        }
    }

    /* tentýž soubor se změnami ve dvou oknech: první se uloží, druhé se zeptá a změny prvního nepřepíše */
    st_MZDISK_SESSION *again = chg_open ( &mgr, p[0] );
    TEST_ASSERT_NOT_NULL ( again );
    TEST_ASSERT ( chg_edit ( s[0], "", 0x71 ) && chg_edit ( again, "", 0x72 ), "both edited" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, s[0], MZDISK_SAVE_ASK_EXIT, NULL ), MZDISK_SAVE_STEP_SAVED );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( &mgr, again, MZDISK_SAVE_ASK_EXIT, NULL ), MZDISK_SAVE_STEP_ASKED );
    TEST_ASSERT ( again->save_ask_elsewhere && chg_file_is_image ( p[0], s[0] ), "first window kept on disk" );

    mzdisk_session_close_all ( &mgr );
    for ( int i = 0; i < 3; i++ ) remove ( p[i] );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Tělo: zaneprázdněné okno se na změněný soubor neptá, odmítne uložení jako dřív. */
static int busy_changed_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    s->is_dirty = true;
    TEST_ASSERT ( chg_foreign_write ( p->cpm, 0x0f ), "foreign" );
    const st_MZDISK_FS_PRINT foreign = chg_print ( p->cpm );
    TEST_ASSERT ( mzdisk_session_start_defrag ( s ), "start_defrag" );
    en_MZDSK_RES res = MZDSK_RES_OK;
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( mgr, s, MZDISK_SAVE_ASK_SAVE, &res ), MZDISK_SAVE_STEP_FAILED );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( !mzdisk_session_save_refused ( s ) && s->save_ask == MZDISK_SAVE_ASK_NONE, "no question" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_overwrite ( s ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( chg_file_is ( p->cpm, &foreign ), "file untouched" );

    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_poll_job ( s ), "poll" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( mgr, s, MZDISK_SAVE_ASK_SAVE, &res ), MZDISK_SAVE_STEP_ASKED );
    return 0;
}

/** @brief Zaneprázdněné okno: Save i Overwrite odmítnuté bez dotazu, po skončení úlohy se Save zeptá. */
static int test_session_save_changed_busy ( void )
{
    return run_busy_test ( busy_changed_body );
}


/**
 * @brief Upraví délku souboru: zkrátí ho, nebo doplní bajty 5Ah.
 * @param path Cesta (ASCII).
 * @param size Nová délka.
 * @return true = hotovo.
 */
static bool chg_resize ( const char *path, long size )
{
    FILE *f = fopen ( path, "rb" );
    uint8_t *buf = malloc ( (size_t) size );
    bool ok = f && buf;
    if ( ok ) {
        memset ( buf, 0x5a, (size_t) size );
        ok = fread ( buf, 1, (size_t) size, f ) > 0;
    }
    if ( f ) fclose ( f );
    f = ok ? fopen ( path, "wb" ) : NULL;
    ok = f && fwrite ( buf, 1, (size_t) size, f ) == (size_t) size;
    if ( f ) ok = ( fclose ( f ) == 0 ) && ok;
    free ( buf );
    return ok;
}


/**
 * @brief Otisk po načtení odpovídá bajtům souboru i u useknutého a u velkého obrazu (recenze M1).
 *
 * Useknutý DSK bez dat poslední stopy se otevře a čtení chybějících dat obraz
 * v paměti nezvětší (do opravy bugu 2026-12-17-005 ho zvětšilo a Save pak
 * tvrdilo, že se soubor změnil). Chybí-li i část hlavičky poslední stopy,
 * otevření se odmítne. Druhá varianta je soubor nad stropem čtení pro
 * rozpoznání Quick Disku (MZDSK_QD_LOAD_MAX).
 */
static int test_session_save_truncated_file ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    static st_MZDISK_SESSION_MANAGER mgr;
    const long sizes[2] = { 0, (long) MZDSK_QD_LOAD_MAX + 100 }; /* 0 = useknutá poslední stopa, níž */
    for ( int i = 0; i < 2; i++ ) {
        char p[512];
        long size = sizes[i];
        if ( i == 0 ) {
            snprintf ( p, sizeof ( p ), "%s/cut.dsk", s_tmpdir );
            TEST_ASSERT ( create_dsk_file ( p, mzdsk_tools_format_cpm_sd, 5, 1 ) == EXIT_SUCCESS, "five tracks" );
            const long full = (long) chg_print ( p ).size;
            TEST_ASSERT ( chg_resize ( p, full - 0x12a4 ), "cut in the header of the last track" ); /* stopa má 0x1300 B */
            mzdisk_session_manager_init ( &mgr );
            TEST_ASSERT ( chg_open ( &mgr, p ) == NULL, "incomplete track header is refused" );
            mzdisk_session_close_all ( &mgr );
            size = full - 0x1200; /* hlavička poslední stopy celá, data chybějí */
        } else {
            TEST_ASSERT ( chg_make_file ( CHG_CPM, "cut", p, sizeof ( p ) ), "fixture" );
        }
        TEST_ASSERT ( chg_resize ( p, size ), "resize" );
        mzdisk_session_manager_init ( &mgr );
        st_MZDISK_SESSION *s = chg_open ( &mgr, p );
        TEST_ASSERT_NOT_NULL ( s );
        TEST_ASSERT_EQ_INT ( (int) s->disc.handler->spec.memspec.size, (int) size );
        const st_MZDISK_FS_PRINT loaded = chg_print ( p );
        TEST_ASSERT_EQ_INT ( (int) loaded.size, (int) size );
        TEST_ASSERT ( s->file_print_valid && mzdisk_fs_print_equal ( &s->file_print, &loaded ), "print of the file" );
        TEST_ASSERT ( chg_edit ( s, "", 0x24 ), "edit" );
        TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_OK );
        TEST_ASSERT ( chg_file_is_image ( p, s ), "saved without asking" );
        /* skutečná změna se pozná dál */
        TEST_ASSERT ( chg_edit ( s, "", 0x25 ) && chg_foreign_write ( p, 0x0f ), "foreign" );
        TEST_ASSERT_EQ_INT ( mzdisk_session_save ( s ), MZDSK_RES_INVALID_PARAM );
        TEST_ASSERT ( mzdisk_session_save_refused ( s ), "refused" );
        mzdisk_session_close_all ( &mgr );
        remove ( p );
    }
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Soubor jiné velikosti se pozná bez čtení obsahu (recenze M3).
 *
 * Že se obsah nečte, dokazuje soubor, který číst nejde: na Windows ho drží
 * otevřený bez sdílení jiný handle, jinde nemá práva ke čtení. Se stejnou
 * velikostí se nečitelný soubor za změněný nepokládá.
 */
static int test_session_save_other_size_not_read ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    char p[512];
    TEST_ASSERT ( chg_make_file ( CHG_FSMZ, "size", p, sizeof ( p ) ), "fixture" );
    st_MZDISK_SESSION *s = chg_open ( &mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( chg_edit ( s, "", 0x26 ), "edit" );
    const long size = (long) s->file_print.size;
    for ( int i = 0; i < 2; i++ ) {
        if ( i == 0 ) TEST_ASSERT ( chg_resize ( p, size + 1 ), "foreign write" );
        if ( i == 1 ) TEST_ASSERT ( chg_resize ( p, size ), "original size" );
#ifdef _WIN32
        HANDLE h = CreateFileA ( p, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL );
        TEST_ASSERT ( h != INVALID_HANDLE_VALUE, "lock" );
#else
        TEST_ASSERT_EQ_INT ( chmod ( p, 0 ), 0 );
#endif
        FILE *f = fopen ( p, "rb" );
        const bool readable = ( f != NULL );
        if ( f ) fclose ( f );
        const en_MZDSK_RES res = readable ? MZDSK_RES_OK : mzdisk_session_save ( s );
        const bool refused = mzdisk_session_save_refused ( s );
#ifdef _WIN32
        CloseHandle ( h );
#else
        chmod ( p, 0644 );
#endif
        if ( readable ) {
            /* root čte i bez práv: nejde nic dokázat */
            printf ( " (skipped: unreadable file cannot be made)" );
            break;
        }
        TEST_ASSERT_EQ_INT ( refused, i == 0 );
        TEST_ASSERT ( res != MZDSK_RES_OK && s->is_dirty, "nothing saved" );
    }
    const char *rescue = mzdisk_session_rescue_path ( s );
    if ( rescue ) remove ( rescue );
    mzdisk_session_close_all ( &mgr );
    remove ( p );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Tělo: úloha skončila, zatímco jiné okno čeká na odpověď: "Exit When Done" musí počkat (recenze M2). */
static int exit_wait_body ( st_MZDISK_SESSION_MANAGER *mgr, const st_BUSY_PATHS *p )
{
    st_MZDISK_SESSION *s = open_cpm_two_files ( mgr, p );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT ( !mzdisk_session_exit_must_wait ( mgr ), "idle" );
    st_MZDISK_SESSION *other = chg_open ( mgr, p->other );
    TEST_ASSERT_NOT_NULL ( other );
    TEST_ASSERT ( mzdisk_session_start_defrag ( s ), "start_defrag" );
    TEST_ASSERT ( mzdisk_session_exit_must_wait ( mgr ), "job is running" );
    TEST_ASSERT ( chg_edit ( other, "", 0x27 ) && chg_foreign_write ( p->other, 0x0f ), "foreign" );
    TEST_ASSERT_EQ_INT ( mzdisk_session_save_or_ask ( mgr, other, MZDISK_SAVE_ASK_SAVE, NULL ), MZDISK_SAVE_STEP_ASKED );

    tb_run_all ();
    TEST_ASSERT ( mzdisk_session_poll_job ( s ), "poll" );
    TEST_ASSERT ( !mzdisk_session_any_busy ( mgr ), "job finished" );
    TEST_ASSERT ( mzdisk_session_exit_must_wait ( mgr ), "the question is open" );
    (void) mzdisk_session_save_answer ( mgr, other, MZDISK_SAVE_ANSWER_CANCEL );
    TEST_ASSERT ( !mzdisk_session_exit_must_wait ( mgr ), "answered" );
    /* totéž dotaz na neuloženou editaci Hexdumpu (#41): ukončení by ho nepřepsalo a zrušilo by se */
    other->hexdump_data.pending = HEXDUMP_PENDING_NAV;
    TEST_ASSERT ( mzdisk_session_exit_must_wait ( mgr ), "Hexdump question is open" );
    other->hexdump_data.pending = HEXDUMP_PENDING_NONE;
    TEST_ASSERT ( !mzdisk_session_exit_must_wait ( mgr ), "Hexdump answered" );
    return 0;
}

/** @brief "Exit When Done" se během dotazu na změněný soubor neztratí. */
static int test_session_exit_waits_for_question ( void )
{
    return run_busy_test ( exit_wait_body );
}


/** @brief "Exit When Done" čeká i na dotaz na neuloženou editaci Hexdumpu Quick Disku, v primárním i odpojeném okně. */
static int test_session_exit_waits_for_qd_hexdump ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "fixture" );
    char p[512];
    TEST_ASSERT_EQ_INT ( write_qd_file ( &doc, "exit.qdf", p, sizeof ( p ) ), 0 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    for ( int i = 0; i < 2; i++ ) {
        st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, i == 0 );
        TEST_ASSERT_NOT_NULL ( s );
        TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, p ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_QD );
        TEST_ASSERT ( !mzdisk_session_exit_must_wait ( &mgr ), "no question" );
        s->qd_hex.pending = PANEL_QD_HEX_PENDING_CLOSE;
        TEST_ASSERT ( mzdisk_session_exit_must_wait ( &mgr ), "Quick Disk Hexdump question is open" );
        s->qd_hex.pending = PANEL_QD_HEX_PENDING_NONE;
        TEST_ASSERT ( !mzdisk_session_exit_must_wait ( &mgr ), "answered" );
    }
    mzdisk_session_close_all ( &mgr );
    remove ( p );
    rmdir ( s_tmpdir );
    return 0;
}


int main ( void )
{
    memory_driver_init();
    TEST_INIT();

    RUN_TEST ( test_session_manager_init );
    RUN_TEST ( test_session_open_close );
    RUN_TEST ( test_session_detect_fsmz );
    RUN_TEST ( test_session_detect_cpm );
    RUN_TEST ( test_session_load_unformatted_tail );
    RUN_TEST ( test_session_multiple );
    RUN_TEST ( test_session_close_unknown_id );
    RUN_TEST ( test_session_close_selects_next );
    RUN_TEST ( test_session_close_disk_primary_keeps_window );
    RUN_TEST ( test_session_close_disk_detached_closes_window );
    RUN_TEST ( test_session_reload_after_append );
    RUN_TEST ( test_session_save_reopen );
    RUN_TEST ( test_session_fs_type_str );
    RUN_TEST ( test_session_fs_type_str_detail );
    RUN_TEST ( test_session_set_last_op );
    RUN_TEST ( test_session_last_op_text );
    RUN_TEST ( test_session_create_empty );
    RUN_TEST ( test_session_create_empty_force_detached );
    RUN_TEST ( test_session_load_into_empty );
    RUN_TEST ( test_session_fs_inversion_to_views );
    RUN_TEST ( test_session_load_replace );
    RUN_TEST ( test_session_load_missing_keeps_disk );
    RUN_TEST ( test_session_load_invalid_keeps_disk );
    RUN_TEST ( test_session_raw_io_state_on_load );
    RUN_TEST ( test_session_pending_single_action );
    RUN_TEST ( test_session_save_as );
#ifdef _WIN32
    RUN_TEST ( test_session_save_as_utf8_auto );
#endif
    RUN_TEST ( test_session_save_as_keeps_rescue_after_failed_save );
    RUN_TEST ( test_session_max_boundary );
    RUN_TEST ( test_session_id_monotonic );
    RUN_TEST ( test_session_active_tab_default_info );
    RUN_TEST ( test_session_active_tab_kept_on_load );
    RUN_TEST ( test_session_has_fs_panels );
    RUN_TEST ( test_session_error_dialog_closed_by_default );
    RUN_TEST ( test_session_release_hook );
    RUN_TEST ( test_session_load_resets_dir_filter );
    RUN_TEST ( test_session_busy_refuses_close_load_save );
    RUN_TEST ( test_session_poll_finishes_without_panel );
    RUN_TEST ( test_session_start_defrag_closes_raw_io );
    RUN_TEST ( test_session_close_all_waits_job );
    RUN_TEST ( test_session_any_busy );
    RUN_TEST ( test_session_defrag_failure_marks_dirty );
    RUN_TEST ( test_session_poll_reports_sync_result );
    RUN_TEST ( test_session_sync_failure_marks_dirty );
    RUN_TEST ( test_session_load_clears_job_result );
    RUN_TEST ( test_session_dir_write_keeps_maint_clears_check );
    RUN_TEST ( test_session_note_write_clears_check );
    RUN_TEST ( test_session_format_after_defrag_replaces_result );
    RUN_TEST ( test_session_views_stale_after_note_write );
    RUN_TEST ( test_session_views_stale_on_tab_change );
    RUN_TEST ( test_session_views_refresh_refused_when_busy );
    RUN_TEST ( test_session_views_fresh_after_load );
    RUN_TEST ( test_session_load_clears_map_selection );
    RUN_TEST ( test_session_reload_keeps_map_selection );
    RUN_TEST ( test_session_show_in_dir_cpm );
    RUN_TEST ( test_session_show_in_dir_missing );
    RUN_TEST ( test_session_show_in_dir_fsmz );
    RUN_TEST ( test_session_last_op_msgid_sites );
    RUN_TEST ( test_info_cpm_dpb_and_slots );
    RUN_TEST ( test_session_views_refresh_boot_after_write );
    RUN_TEST ( test_session_views_keep_boot_modal );
    RUN_TEST ( test_session_views_hexdump_keeps_cursor );
    RUN_TEST ( test_session_views_hexdump_defers_dirty_edit );
    RUN_TEST ( test_session_views_hexdump_catch_up_after_revert );
    RUN_TEST ( test_session_reload_panels_keeps_hex_edit );
    RUN_TEST ( test_session_take_tab_switch );
    RUN_TEST ( test_session_load_qd );
    RUN_TEST ( test_session_reload_keeps_tab );
    RUN_TEST ( test_session_load_qd_failure_keeps_previous );
    RUN_TEST ( test_session_qd_save_and_save_as );
    RUN_TEST ( test_session_qd_save_missing_not_recreated );
    RUN_TEST ( test_session_qd_save_copy_as );
    RUN_TEST ( test_session_find_window );
    RUN_TEST ( test_session_target_in_other_window );
    RUN_TEST ( test_session_save_as_other_window );
    RUN_TEST ( test_session_check_new_disk );
    RUN_TEST ( test_session_qd_close_primary_empty );
    RUN_TEST ( test_session_qd_maint_copy_released );
    RUN_TEST ( test_session_save_refuses_changed_file );
    RUN_TEST ( test_session_save_foreign_change );
    RUN_TEST ( test_session_save_missing_file_no_question );
    RUN_TEST ( test_session_save_print_follows_file );
    RUN_TEST ( test_session_save_failed_keeps_print );
    RUN_TEST ( test_session_save_truncated_file );
    RUN_TEST ( test_session_save_other_size_not_read );
    RUN_TEST ( test_session_exit_waits_for_question );
    RUN_TEST ( test_session_exit_waits_for_qd_hexdump );
    RUN_TEST ( test_session_save_changed_utf8 );
    RUN_TEST ( test_session_save_ask_answers );
    RUN_TEST ( test_session_save_ask_pending );
    RUN_TEST ( test_session_save_ask_exit );
    RUN_TEST ( test_session_save_changed_busy );

    TEST_SUMMARY();
}
