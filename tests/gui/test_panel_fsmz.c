/**
 * @file test_panel_fsmz.c
 * @brief Testy GUI FSMZ operací přes panel vrstvu.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "test_framework.h"

#include "panels/panel_fsmz.h"
#include "panels/panel_dir.h"
#include "dialogs.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzf/mzf.h"
#include "libs/mzf/mzf_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"


static char s_tmpdir[256];
static int setup_tmpdir ( void ) {
    return test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "gfsmz" ) != NULL ? 0 : -1;
}

static int create_fsmz_disc ( st_MZDSK_DISC *disc, const char *path )
{
    st_HANDLER h = {0};
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( mzdsk_tools_format_basic ( &h, 80, 2 ) != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr ); return EXIT_FAILURE;
    }
    st_HANDLER fh; st_DRIVER fd;
    generic_driver_file_init ( &fd );
    generic_driver_open_file ( &fh, &fd, (char *) path, FILE_DRIVER_OPMODE_W );
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );
    return ( mzdsk_disc_open_memory ( disc, (char *) path, FILE_DRIVER_OPMODE_RW ) == MZDSK_RES_OK )
           ? EXIT_SUCCESS : EXIT_FAILURE;
}

/**
 * @brief Vytvoří MZF zadaného typu s tělem podle vzorku i & 0xFF.
 *
 * @param path Cesta k výstupnímu MZF. @param name Jméno v ASCII.
 * @param body_size Délka těla. @param ftype Typ souboru v hlavičce.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int create_test_mzf_type ( const char *path, const char *name, uint16_t body_size, uint8_t ftype )
{
    uint8_t fname[16];
    memset ( fname, 0x0D, 16 );
    memcpy ( fname, name, strlen(name) );
    st_MZF_HEADER *hdr = mzf_tools_create_mzfhdr ( ftype, body_size, 0x1200, 0x1200, fname, (unsigned)strlen(name), NULL );
    if ( !hdr ) return EXIT_FAILURE;
    st_MZF mzf; mzf.header = *hdr; free(hdr);
    mzf.body = (uint8_t *) malloc(body_size);
    for ( uint16_t i = 0; i < body_size; i++ ) mzf.body[i] = (uint8_t)(i & 0xFF);
    mzf.body_size = body_size;
    st_HANDLER h = {0};
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc(1,1);
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    mzf_save ( &h, &mzf );
    free(mzf.body);
    int ret = generic_driver_save_memory ( &h, (char *)path );
    free(h.spec.memspec.ptr);
    return ret;
}


/**
 * @brief Vytvoří MZF typu OBJ (0x01) se vzorkem i & 0xFF; viz create_test_mzf_type().
 *
 * @param path Cesta k výstupnímu MZF. @param name Jméno v ASCII. @param body_size Délka těla.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int create_test_mzf ( const char *path, const char *name, uint16_t body_size )
{
    return create_test_mzf_type ( path, name, body_size, 0x01 );
}


/** @brief Load adresáře -> správný počet souborů. */
static int test_gui_fsmz_load ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512]; snprintf ( dp, sizeof(dp), "%s/f.dsk", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    st_PANEL_FSMZ_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.is_loaded, 1 );
    TEST_ASSERT_EQ_INT ( data.file_count, 0 );

    mzdsk_disc_close ( &disc ); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief Put MZF -> load -> soubor v adresáři. */
static int test_gui_fsmz_put ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/fp.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/fp.mzf", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_test_mzf ( mp, "GUIPUT", 256 );

    en_MZDSK_RES res = panel_fsmz_put_file ( &disc, mp );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    st_PANEL_FSMZ_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );

    /* rozpracovaný hromadný Get končí načtením i zavřením dialogů */
    data.bulk_get.active = data.bulk_get.ask_pending = true;
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT ( !data.bulk_get.active && !data.bulk_get.ask_pending, "Get ended by load" );
    data.bulk_get.active = data.bulk_get.ask_pending = true;
    panel_fsmz_dlg_release ( &data );
    TEST_ASSERT ( !data.bulk_get.active && !data.bulk_get.ask_pending, "Get ended by release" );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief Delete -> soubor zmizí z dat. modelu. */
static int test_gui_fsmz_delete ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/fd.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/fd.mzf", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_test_mzf ( mp, "GUIDEL", 256 );
    panel_fsmz_put_file ( &disc, mp );

    st_PANEL_FSMZ_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );

    en_MZDSK_RES res = panel_fsmz_delete_file ( &disc, &data.files[0] );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.file_count, 0 );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/**
 * @brief Textový popis typu - přesné zkratky pro známé kódy.
 *
 * Ověřuje mapování 0x01-0x05 na OBJ/BTX/BSD/BRD/RB (regrese: 0x05 dříve
 * vracelo "BRD" stejně jako 0x04) a zástupný řetězec pro neznámý kód.
 */
static int test_gui_fsmz_type_str ( void )
{
    TEST_ASSERT_EQ_STR ( panel_fsmz_type_str ( 0x01 ), "OBJ" );
    TEST_ASSERT_EQ_STR ( panel_fsmz_type_str ( 0x02 ), "BTX" );
    TEST_ASSERT_EQ_STR ( panel_fsmz_type_str ( 0x03 ), "BSD" );
    TEST_ASSERT_EQ_STR ( panel_fsmz_type_str ( 0x04 ), "BRD" );
    TEST_ASSERT_EQ_STR ( panel_fsmz_type_str ( 0x05 ), "RB" );
    TEST_ASSERT_EQ_STR ( panel_fsmz_type_str ( 0x00 ), "???" );
    TEST_ASSERT_EQ_STR ( panel_fsmz_type_str ( 0xFF ), "???" );
    return 0;
}


/** @brief Vytvoří disk a vloží soubory ALPHA, BETA, GAMMA; načte data panelu. */
static int fsmz_disc_with_three ( st_MZDSK_DISC *disc, st_PANEL_FSMZ_DATA *data, const char *dp, const char *mp )
{
    if ( create_fsmz_disc ( disc, dp ) ) return 1;
    const char *names[3] = { "ALPHA", "BETA", "GAMMA" };
    for ( int i = 0; i < 3; i++ ) {
        create_test_mzf ( mp, names[i], 256 );
        if ( panel_fsmz_put_file ( disc, mp ) != MZDSK_RES_OK ) return 1;
    }
    memset ( data, 0, sizeof ( *data ) );
    panel_fsmz_load ( data, disc );
    return ( data->file_count == 3 ) ? 0 : 1;
}

/** @brief Jméno z ASCII rozsahu 0x20-0x5D dá ve všech 8 režimech týž UTF-8 řetězec. */
static int test_gui_fsmz_name_utf8_modes ( void )
{
    st_PANEL_FSMZ_FILE f;
    memset ( &f, 0, sizeof ( f ) );
    memset ( f.mz_fname, 0x0D, sizeof ( f.mz_fname ) );
    memcpy ( f.mz_fname, "HELLO 1-A", 9 );
    for ( int cs = 0; cs < MZDSK_NAME_CHARSET_COUNT; cs++ ) {
        char out[80];
        panel_fsmz_name_utf8 ( &f, cs, out, (int) sizeof ( out ) );
        TEST_ASSERT_EQ_STR ( out, "HELLO 1-A" );
    }
    char small[4];
    panel_fsmz_name_utf8 ( &f, MZDSK_NAME_CHARSET_EU_UTF8, small, (int) sizeof ( small ) );
    TEST_ASSERT ( strlen ( small ) < sizeof ( small ), "truncated, NUL-terminated" );
    return 0;
}

/** @brief Filtr jména (malá písmena) funguje i v CG režimu, odvybere skryté a řídí počet zobrazených. */
static int test_gui_fsmz_filter_cg_mode ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/ff.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/ff.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_PANEL_FSMZ_DATA data;
    if ( fsmz_disc_with_three ( &disc, &data, dp, mp ) ) { remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    for ( int i = 0; i < 3; i++ ) data.selected[i] = true;
    snprintf ( data.dir.filter, sizeof ( data.dir.filter ), "amm" );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_CG1 );
    TEST_ASSERT_EQ_INT ( data.dir.visible_count, 1 );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &data.dir, data.selected ), 1 );
    TEST_ASSERT ( !data.selected[0] && !data.selected[1] && data.selected[2], "only GAMMA stays selected" );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief delete_selected smaže vybrané a po load zůstane jen nevybraný soubor. */
static int test_gui_fsmz_delete_selected ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/fs.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/fs.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_PANEL_FSMZ_DATA data;
    if ( fsmz_disc_with_three ( &disc, &data, dp, mp ) ) { remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    data.selected[0] = true;
    data.selected[2] = true;
    en_MZDSK_RES err = MZDSK_RES_UNKNOWN_ERROR;
    TEST_ASSERT_EQ_INT ( panel_fsmz_delete_selected ( &data, &disc, &err, NULL, 0 ), 0 );
    TEST_ASSERT_EQ_INT ( err, MZDSK_RES_OK );

    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );
    TEST_ASSERT_EQ_STR ( data.files[0].name, "BETA" );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief Zamčený soubor nejde smazat: selhání se spočítá, první chyba vrátí a řádek zůstane vybraný. */
static int test_gui_fsmz_delete_selected_failure ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/fl.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/fl.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_PANEL_FSMZ_DATA data;
    if ( fsmz_disc_with_three ( &disc, &data, dp, mp ) ) { remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_file ( &disc, &data.files[1], true ), MZDSK_RES_OK );
    panel_fsmz_load ( &data, &disc );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_all ( &data.dir, data.selected, true );
    en_MZDSK_RES err = MZDSK_RES_OK;
    TEST_ASSERT_EQ_INT ( panel_fsmz_delete_selected ( &data, &disc, &err, NULL, 0 ), 1 );
    TEST_ASSERT_NEQ_INT ( err, MZDSK_RES_OK );
    TEST_ASSERT ( data.selected[1] && !data.selected[0] && !data.selected[2], "only the locked file stays selected" );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief Load zachová filtr, detail_narrow_on a dialogy (pole hlavičky zneplatní), vynuluje výběr a kotvu; release vynuluje dlg a nechá filtr. */
static int test_gui_fsmz_dlg_release_clears ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/fr.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/fr.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_PANEL_FSMZ_DATA data;
    if ( fsmz_disc_with_three ( &disc, &data, dp, mp ) ) { remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    snprintf ( data.dir.filter, sizeof ( data.dir.filter ), "X" );
    data.dlg.pending_rename = true;
    data.dlg.pending_repair = true;
    data.selected[0] = true;
    data.dir.anchor = 0;
    data.dir.detail_narrow_on = true;
    data.dlg.hdr.file_idx = 1;
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_STR ( data.dir.filter, "X" );
    TEST_ASSERT ( data.dlg.pending_rename && data.dlg.pending_repair, "dlg kept" );
    TEST_ASSERT ( !data.selected[0], "selection cleared" );
    TEST_ASSERT_EQ_INT ( data.dir.anchor, -1 );
    TEST_ASSERT ( data.dir.detail_narrow_on, "detail_narrow_on kept" );
    TEST_ASSERT_EQ_INT ( data.dlg.hdr.file_idx, -1 );

    data.dlg.pending_delete = true;
    data.dlg.pending_repair = true;
    data.dlg.pending_defrag = true;
    data.dlg.pending_format = true;
    data.dlg.rename_index = 2;
    data.dlg.attr_open = true;
    data.dlg.hdr.file_idx = 0;
    panel_fsmz_dlg_release ( &data );
    TEST_ASSERT ( !data.dlg.pending_delete && !data.dlg.pending_rename && !data.dlg.pending_repair
                  && !data.dlg.pending_defrag && !data.dlg.pending_format, "all false" );
    TEST_ASSERT_EQ_INT ( data.dlg.rename_index, -1 );
    TEST_ASSERT_EQ_INT ( data.dlg.hdr.file_idx, -1 );
    TEST_ASSERT ( !data.dlg.attr_open, "attr_open false" );
    TEST_ASSERT_EQ_STR ( data.dir.filter, "X" );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief Log testovací defragmentace (sbírá zprávy funkce úlohy). */
static char s_defrag_log[4096];

/**
 * @brief Log callback testu funkce úlohy: připíše zprávu do s_defrag_log (oříznutí na kapacitu).
 *
 * @param message Zpráva. @param log_data Nepoužívá se.
 */
static void defrag_log_cb ( const char *message, void *log_data )
{
    (void) log_data;
    size_t len = strlen ( s_defrag_log );
    snprintf ( s_defrag_log + len, sizeof ( s_defrag_log ) - len, "%s", message );
}

/**
 * @brief Ověří, že MZF soubor má za 128B hlavičkou tělo se vzorkem i & 0xFF délky @p size.
 *
 * @param path Cesta k MZF. @param size Očekávaná délka těla.
 * @return 1 = shoda, 0 = jinak.
 */
static int mzf_body_matches ( const char *path, int size )
{
    FILE *f = fopen ( path, "rb" );
    if ( !f ) return 0;
    int ok = ( fseek ( f, 128, SEEK_SET ) == 0 );
    for ( int i = 0; ok && i < size; i++ ) {
        if ( fgetc ( f ) != ( i & 0xFF ) ) ok = 0;
    }
    fclose ( f );
    return ok;
}

/** @brief Funkce úlohy defragmentace: 2 soubory, první smazaný, druhý zůstane čitelný. */
static int test_gui_fsmz_defrag_job ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512], out[512];
    snprintf ( dp, sizeof(dp), "%s/fdf.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/fdf.mzf", s_tmpdir );
    snprintf ( out, sizeof(out), "%s/fdf_out.mzf", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_test_mzf ( mp, "ALPHA", 1000 );
    TEST_ASSERT_EQ_INT ( panel_fsmz_put_file ( &disc, mp ), MZDSK_RES_OK );
    create_test_mzf ( mp, "BETA", 2000 );
    TEST_ASSERT_EQ_INT ( panel_fsmz_put_file ( &disc, mp ), MZDSK_RES_OK );

    st_PANEL_FSMZ_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.file_count, 2 );
    int del = ( strncmp ( data.files[0].name, "ALPHA", 5 ) == 0 ) ? 0 : 1;
    TEST_ASSERT_EQ_INT ( panel_fsmz_delete_file ( &disc, &data.files[del] ), MZDSK_RES_OK );

    st_PANEL_FSMZ_DEFRAG_ARGS args;
    memset ( &args, 0, sizeof ( args ) );
    args.dir_items = FSMZ_MAX_DIR_ITEMS;
    s_defrag_log[0] = '\0';
    TEST_ASSERT_EQ_INT ( panel_fsmz_defrag_job ( &disc, &args, defrag_log_cb, NULL ), MZDSK_RES_OK );
    TEST_ASSERT ( strstr ( s_defrag_log, "Defrag: writing files" ) != NULL, "library log" );

    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );
    TEST_ASSERT ( strncmp ( data.files[0].name, "BETA", 4 ) == 0, "BETA remains" );
    TEST_ASSERT_EQ_INT ( panel_fsmz_get_file ( &disc, &data.files[0], out ), MZDSK_RES_OK );
    const int same = mzf_body_matches ( out, 2000 );
    remove ( out );
    TEST_ASSERT ( same, "file content preserved" );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/**
 * @brief Put a Get souboru 03h a 04h přes panel: řetěz a index, Get vrátí stejné tělo.
 *
 * Mezi soubory je díra (smazaný soubor), takže řetěz i index nejsou souvislé
 * a souvislé čtení by vrátilo jiná data.
 */
static int test_gui_fsmz_get_basic_data_files ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512], out[512];
    snprintf ( dp, sizeof(dp), "%s/fbd.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/fbd.mzf", s_tmpdir );
    snprintf ( out, sizeof(out), "%s/fbd_out.mzf", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_test_mzf ( mp, "HOLE", 300 );
    TEST_ASSERT_EQ_INT ( panel_fsmz_put_file ( &disc, mp ), MZDSK_RES_OK );
    create_test_mzf ( mp, "MID", 256 );
    TEST_ASSERT_EQ_INT ( panel_fsmz_put_file ( &disc, mp ), MZDSK_RES_OK );

    st_PANEL_FSMZ_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_fsmz_load ( &data, &disc );
    int hole = ( strncmp ( data.files[0].name, "HOLE", 4 ) == 0 ) ? 0 : 1;
    TEST_ASSERT_EQ_INT ( panel_fsmz_delete_file ( &disc, &data.files[hole] ), MZDSK_RES_OK );

    create_test_mzf_type ( mp, "SEQ", 600, 0x03 );
    TEST_ASSERT_EQ_INT ( panel_fsmz_put_file ( &disc, mp ), MZDSK_RES_OK );
    create_test_mzf_type ( mp, "RND", 129 * 32, 0x04 );
    TEST_ASSERT_EQ_INT ( panel_fsmz_put_file ( &disc, mp ), MZDSK_RES_OK );
    /* 04h s neúplným záznamem odmítne knihovna */
    create_test_mzf_type ( mp, "BAD", 33, 0x04 );
    TEST_ASSERT_EQ_INT ( panel_fsmz_put_file ( &disc, mp ), MZDSK_RES_INVALID_PARAM );

    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.file_count, 3 );
    int checked = 0;
    for ( int i = 0; i < data.file_count; i++ ) {
        int size = 0;
        if ( strncmp ( data.files[i].name, "SEQ", 3 ) == 0 ) size = 600;
        if ( strncmp ( data.files[i].name, "RND", 3 ) == 0 ) size = 129 * 32;
        if ( size == 0 ) continue;
        TEST_ASSERT_EQ_INT ( panel_fsmz_get_file ( &disc, &data.files[i], out ), MZDSK_RES_OK );
        FILE *f = fopen ( out, "rb" );
        TEST_ASSERT ( f != NULL, "out" );
        fseek ( f, 0, SEEK_END );
        long len = ftell ( f );
        fclose ( f );
        TEST_ASSERT_EQ_INT ( (int) len, 128 + size );
        const int same = mzf_body_matches ( out, size );
        remove ( out );
        TEST_ASSERT ( same, "body" );
        checked++;
    }
    TEST_ASSERT_EQ_INT ( checked, 2 );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/* ===== Detail a Attributes (D3 úkol 4) ===== */

/** @brief Otevře disk se třemi soubory do proměnných disc/data testu; při chybě test selže. */
#define FSMZ_THREE_OPEN(tag) \
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" ); \
    char dp[512], mp[512]; \
    snprintf ( dp, sizeof(dp), "%s/" tag ".dsk", s_tmpdir ); \
    snprintf ( mp, sizeof(mp), "%s/" tag ".mzf", s_tmpdir ); \
    st_MZDSK_DISC disc; st_PANEL_FSMZ_DATA data; \
    if ( fsmz_disc_with_three ( &disc, &data, dp, mp ) ) { remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

/** @brief Zavře disk a smaže dočasné soubory testu otevřeného přes FSMZ_THREE_OPEN. */
#define FSMZ_THREE_CLOSE() \
    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir)

/** @brief set_addr zapíše Start, Exec a Type; po load jsou hodnoty v položce. */
static int test_gui_fsmz_set_addr ( void )
{
    FSMZ_THREE_OPEN ( "sa" );
    TEST_ASSERT_EQ_INT ( panel_fsmz_set_addr ( &disc, &data.files[1], 0x1200, 0x1234, 0x02 ), MZDSK_RES_OK );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.files[1].start_addr, 0x1200 );
    TEST_ASSERT_EQ_INT ( data.files[1].exec_addr, 0x1234 );
    TEST_ASSERT_EQ_INT ( data.files[1].ftype, 0x02 );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/** @brief set_addr u zamčeného souboru vrátí MZDSK_RES_FILE_LOCKED a nic nezapíše. */
static int test_gui_fsmz_set_addr_locked ( void )
{
    FSMZ_THREE_OPEN ( "sl" );
    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_file ( &disc, &data.files[0], true ), MZDSK_RES_OK );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( panel_fsmz_set_addr ( &disc, &data.files[0], 0x3000, 0x3000, 0x01 ), MZDSK_RES_FILE_LOCKED );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.files[0].start_addr, 0x1200 );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/** @brief commit_header Type 0 odmítne s MZDSK_RES_INVALID_PARAM a typ zůstane. */
static int test_gui_fsmz_commit_header_type_zero_refused ( void )
{
    FSMZ_THREE_OPEN ( "tz" );
    TEST_ASSERT_EQ_INT ( panel_fsmz_commit_header ( &data, &disc, 1, 0, 0x00 ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( panel_fsmz_commit_header ( &data, &disc, 1, 0, 0x100 ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( panel_fsmz_commit_header ( &data, &disc, 1, 3, 0x01 ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( panel_fsmz_commit_header ( &data, &disc, 5, 1, 0x01 ), MZDSK_RES_INVALID_PARAM );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_INT ( data.files[1].ftype, 0x01 );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/** @brief Po commitu pole hlavičky zůstane vybraný týž soubor, filtr a ostatní hodnoty se nezmění. */
static int test_gui_fsmz_commit_header_keeps_selection ( void )
{
    FSMZ_THREE_OPEN ( "ks" );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_only ( &data.dir, data.selected, 2 );
    data.dir.detail_narrow_on = true;
    TEST_ASSERT_EQ_INT ( panel_fsmz_commit_header ( &data, &disc, 2, 1, 0x2000 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &data.dir, data.selected ), 2 );
    TEST_ASSERT_EQ_INT ( data.files[2].start_addr, 0x2000 );
    TEST_ASSERT_EQ_INT ( data.files[2].exec_addr, 0x1200 );
    TEST_ASSERT_EQ_INT ( data.files[2].ftype, 0x01 );
    TEST_ASSERT ( data.dir.detail_narrow_on, "detail_narrow_on kept" );

    TEST_ASSERT_EQ_INT ( panel_fsmz_commit_header ( &data, &disc, 2, 0, 0x05 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( panel_fsmz_commit_header ( &data, &disc, 2, 2, 0xABCD ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( data.files[2].ftype, 0x05 );
    TEST_ASSERT_EQ_INT ( data.files[2].exec_addr, 0xABCD );
    TEST_ASSERT_EQ_INT ( data.files[2].start_addr, 0x2000 );
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &data.dir, data.selected ), 2 );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/** @brief Platný typ FSMZ je 0x01 až 0xFF. */
static int test_gui_fsmz_type_valid ( void )
{
    TEST_ASSERT ( !panel_fsmz_type_valid ( 0x00 ), "0" );
    TEST_ASSERT ( panel_fsmz_type_valid ( 0x01 ), "1" );
    TEST_ASSERT ( panel_fsmz_type_valid ( 0xFF ), "FF" );
    TEST_ASSERT ( !panel_fsmz_type_valid ( 0x100 ), "100" );
    return 0;
}

/** @brief lock_selected: SET zamkne oba vybrané, CLEAR je odemkne, KEEP nic a vrací 0. */
static int test_gui_fsmz_lock_selected ( void )
{
    FSMZ_THREE_OPEN ( "ls" );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    data.selected[0] = true;
    data.selected[2] = true;
    en_MZDSK_RES err = MZDSK_RES_UNKNOWN_ERROR;
    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_selected ( &data, &disc, PANEL_DIR_TRI_SET, &err, NULL, 0 ), 2 );
    TEST_ASSERT_EQ_INT ( err, MZDSK_RES_OK );
    TEST_ASSERT ( data.files[0].locked && data.files[2].locked && !data.files[1].locked, "SET" );
    TEST_ASSERT ( data.selected[0] && data.selected[2] && !data.selected[1], "selection kept" );

    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_selected ( &data, &disc, PANEL_DIR_TRI_KEEP, &err, NULL, 0 ), 0 );
    TEST_ASSERT ( data.files[0].locked && data.files[2].locked, "KEEP unchanged" );

    /* soubor už v cílovém stavu se nepřepisuje: SET znovu = 0 zápisů */
    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_selected ( &data, &disc, PANEL_DIR_TRI_SET, &err, NULL, 0 ), 0 );

    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_selected ( &data, &disc, PANEL_DIR_TRI_CLEAR, &err, NULL, 0 ), 2 );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT ( !data.files[0].locked && !data.files[2].locked, "CLEAR" );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/**
 * @brief lock_selected přeskočí vybraný řádek skrytý filtrem.
 *
 * Invariant "vybrané jsou zobrazené" drží panel_fsmz_dir_update(); test ho
 * záměrně poruší (výběr nastavený až po filtru), aby ověřil stráž
 * `!dir.visible[i]` v panel_fsmz_lock_selected().
 */
static int test_gui_fsmz_lock_selected_skips_hidden ( void )
{
    FSMZ_THREE_OPEN ( "lh" );
    snprintf ( data.dir.filter, sizeof ( data.dir.filter ), "%s", "ALPHA" );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT ( data.dir.visible[0] && !data.dir.visible[1] && !data.dir.visible[2], "filter shows only ALPHA" );
    data.selected[0] = true;
    data.selected[1] = true; /* vybraný, ale skrytý */
    en_MZDSK_RES err = MZDSK_RES_UNKNOWN_ERROR;
    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_selected ( &data, &disc, PANEL_DIR_TRI_SET, &err, NULL, 0 ), 1 );
    TEST_ASSERT_EQ_INT ( err, MZDSK_RES_OK );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT ( data.files[0].locked, "visible selected file locked" );
    TEST_ASSERT ( !data.files[1].locked, "hidden selected file unchanged" );
    TEST_ASSERT ( !data.files[2].locked, "unselected file unchanged" );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/**
 * @brief lock_selected: chyba zámku nese jméno souboru (modál Attributes jako u CP/M).
 *
 * BETA má v datech panelu neplatnou pozici v adresáři (slot 200), takže
 * zápis zámku selže; ALPHA se zamkne. Řádek chyby je "BETA: <důvod>" s důvodem
 * první chyby z mzdisk_dlg_res_reason(), úspěšný soubor v textu není.
 */
static int test_gui_fsmz_lock_selected_error_names_file ( void )
{
    FSMZ_THREE_OPEN ( "le" );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    data.selected[0] = true;
    data.selected[1] = true;
    data.files[1].index = 200;
    en_MZDSK_RES first = MZDSK_RES_OK;
    char err[256] = "x";
    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_selected ( &data, &disc, PANEL_DIR_TRI_SET, &first, err,
                                                    (int) sizeof ( err ) ), 1 );
    TEST_ASSERT_NEQ_INT ( first, MZDSK_RES_OK );
    char expect[128];
    snprintf ( expect, sizeof ( expect ), "BETA: %s", mzdisk_dlg_res_reason ( first ) );
    TEST_ASSERT_EQ_STR ( err, expect );
    TEST_ASSERT ( strstr ( err, "ALPHA" ) == NULL, "successful file not in the error" );

    /* bez chyby zůstane buffer prázdný */
    err[0] = 'x';
    data.selected[1] = false;
    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_selected ( &data, &disc, PANEL_DIR_TRI_CLEAR, &first, err,
                                                    (int) sizeof ( err ) ), 1 );
    TEST_ASSERT_EQ_STR ( err, "" );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/**
 * @brief delete_selected: každý soubor, který se smazat nepodařil, má v chybě svůj důvod.
 *
 * BETA je zamčená (MZDSK_RES_FILE_LOCKED), GAMMA má v datech panelu jméno,
 * které na disku není (zastaralý adresář, jiná chyba knihovny). Dřív dostaly
 * oba řádky důvod první chyby (`first_err`).
 */
static int test_gui_fsmz_delete_selected_reason_per_file ( void )
{
    FSMZ_THREE_OPEN ( "dr" );
    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_file ( &disc, &data.files[1], true ), MZDSK_RES_OK );
    panel_fsmz_load ( &data, &disc );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    data.files[2].mz_fname[0] = 'Z';
    data.selected[1] = true;
    data.selected[2] = true;
    en_MZDSK_RES first = MZDSK_RES_OK;
    char err[256] = "x";
    TEST_ASSERT_EQ_INT ( panel_fsmz_delete_selected ( &data, &disc, &first, err, (int) sizeof ( err ) ), 2 );

    const char *locked = mzdisk_dlg_res_reason ( MZDSK_RES_FILE_LOCKED );
    char line[128];
    snprintf ( line, sizeof ( line ), "BETA: %s\n", locked );
    TEST_ASSERT ( strstr ( err, line ) != NULL, "BETA has the lock reason" );
    const char *g = strstr ( err, "GAMMA: " );
    TEST_ASSERT ( g != NULL, "GAMMA has its own line" );
    TEST_ASSERT ( strncmp ( g + 7, locked, strlen ( locked ) ) != 0, "GAMMA reason differs from the first error" );
    TEST_ASSERT ( strstr ( err, "ALPHA" ) == NULL, "unselected file not in the error" );
    TEST_ASSERT ( data.selected[1] && data.selected[2], "failed rows stay selected" );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/** @brief Volné položky adresáře: 3 soubory -> 60 (FSMZ_MAX_DIR_ITEMS 63). */
static int test_gui_fsmz_free_entries ( void )
{
    FSMZ_THREE_OPEN ( "fe" );
    TEST_ASSERT_EQ_INT ( panel_fsmz_free_entries ( &data ), 60 );
    data.file_count = 200;
    TEST_ASSERT_EQ_INT ( panel_fsmz_free_entries ( &data ), 0 );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/** @brief lock_file zamkne a odemkne soubor podle pozice v adresáři. */
static int test_gui_fsmz_lock_file ( void )
{
    FSMZ_THREE_OPEN ( "lf" );
    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_file ( &disc, &data.files[2], true ), MZDSK_RES_OK );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT ( data.files[2].locked && !data.files[0].locked && !data.files[1].locked, "only 2 locked" );
    TEST_ASSERT_EQ_INT ( panel_fsmz_lock_file ( &disc, &data.files[2], false ), MZDSK_RES_OK );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT ( !data.files[2].locked, "unlocked" );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/** @brief rename_file přejmenuje soubor; obsazené jméno se odmítne. */
static int test_gui_fsmz_rename_file ( void )
{
    FSMZ_THREE_OPEN ( "rn" );
    TEST_ASSERT_EQ_INT ( panel_fsmz_rename_file ( &disc, &data.files[1], "DELTA" ), MZDSK_RES_OK );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_STR ( data.files[1].name, "DELTA" );
    TEST_ASSERT_NEQ_INT ( panel_fsmz_rename_file ( &disc, &data.files[1], "ALPHA" ), MZDSK_RES_OK );
    panel_fsmz_load ( &data, &disc );
    TEST_ASSERT_EQ_STR ( data.files[1].name, "DELTA" );
    FSMZ_THREE_CLOSE ();
    return 0;
}


/**
 * @brief Reveal ("Show in Directory" z Block Map) podle slotu: předchozí výběr 3 souborů zmizí,
 *        filtr jména se vymaže a vybraný je jen hledaný soubor (i když ho filtr skrýval).
 */
static int test_gui_fsmz_reveal_selects_only ( void )
{
    FSMZ_THREE_OPEN ( "rv" );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_all ( &data.dir, data.selected, true );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &data.dir, data.selected ), 3 );
    /* filtr skryje BETA a odvybere ji */
    snprintf ( data.dir.filter, sizeof ( data.dir.filter ), "amm" );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT ( !data.dir.visible[1], "BETA hidden" );

    TEST_ASSERT ( panel_fsmz_reveal ( &data, data.files[1].index ), "revealed" );
    TEST_ASSERT_EQ_STR ( data.dir.filter, "" );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &data.dir, data.selected ), 1 );
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &data.dir, data.selected ), 1 );
    TEST_ASSERT ( !data.selected[0] && !data.selected[2], "others not selected" );
    TEST_ASSERT_EQ_INT ( data.dir.visible_count, 3 );
    TEST_ASSERT ( data.dir.scroll_to_selected, "table scrolls to the row" );
    FSMZ_THREE_CLOSE ();
    return 0;
}

/** @brief Reveal slotu, který v adresáři není: false, filtr ani výběr se nemění. */
static int test_gui_fsmz_reveal_missing_returns_false ( void )
{
    FSMZ_THREE_OPEN ( "rm" );
    snprintf ( data.dir.filter, sizeof ( data.dir.filter ), "amm" );
    panel_fsmz_dir_update ( &data, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_all ( &data.dir, data.selected, true );
    TEST_ASSERT ( !panel_fsmz_reveal ( &data, 99 ), "slot 99 is empty" );
    TEST_ASSERT ( !panel_fsmz_reveal ( &data, -1 ), "negative slot" );
    TEST_ASSERT_EQ_STR ( data.dir.filter, "amm" );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &data.dir, data.selected ), 1 );
    TEST_ASSERT ( !data.dir.scroll_to_selected, "no scroll request" );
    FSMZ_THREE_CLOSE ();
    return 0;
}


int main ( void )
{
    memory_driver_init();
    TEST_INIT();
    RUN_TEST ( test_gui_fsmz_load );
    RUN_TEST ( test_gui_fsmz_put );
    RUN_TEST ( test_gui_fsmz_delete );
    RUN_TEST ( test_gui_fsmz_type_str );
    RUN_TEST ( test_gui_fsmz_name_utf8_modes );
    RUN_TEST ( test_gui_fsmz_filter_cg_mode );
    RUN_TEST ( test_gui_fsmz_delete_selected );
    RUN_TEST ( test_gui_fsmz_delete_selected_failure );
    RUN_TEST ( test_gui_fsmz_delete_selected_reason_per_file );
    RUN_TEST ( test_gui_fsmz_dlg_release_clears );
    RUN_TEST ( test_gui_fsmz_defrag_job );
    RUN_TEST ( test_gui_fsmz_get_basic_data_files );
    RUN_TEST ( test_gui_fsmz_set_addr );
    RUN_TEST ( test_gui_fsmz_set_addr_locked );
    RUN_TEST ( test_gui_fsmz_commit_header_type_zero_refused );
    RUN_TEST ( test_gui_fsmz_commit_header_keeps_selection );
    RUN_TEST ( test_gui_fsmz_type_valid );
    RUN_TEST ( test_gui_fsmz_lock_selected );
    RUN_TEST ( test_gui_fsmz_lock_selected_skips_hidden );
    RUN_TEST ( test_gui_fsmz_lock_selected_error_names_file );
    RUN_TEST ( test_gui_fsmz_free_entries );
    RUN_TEST ( test_gui_fsmz_lock_file );
    RUN_TEST ( test_gui_fsmz_rename_file );
    RUN_TEST ( test_gui_fsmz_reveal_selects_only );
    RUN_TEST ( test_gui_fsmz_reveal_missing_returns_false );
    TEST_SUMMARY();
}
