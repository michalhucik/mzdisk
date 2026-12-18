/**
 * @file test_panel_mrs.c
 * @brief Testy GUI MRS operací přes panel vrstvu.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "test_framework.h"

#include "panels/panel_mrs.h"
#include "panels/panel_dir.h"
#include "dialogs.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/mzf/mzf.h"
#include "libs/mzf/mzf_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"


static char s_tmpdir[256];
static int setup_tmpdir ( void ) {
    return test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "gmrs" ) != NULL ? 0 : -1;
}

static int create_mrs_disc ( st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect, const char *path )
{
    /* vytvořit MRS disk přes preset + fsmrs_format_fs */
    st_HANDLER h = {0};
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc(1,1);
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( mzdsk_tools_create_from_preset ( &h, MZDSK_PRESET_MRS, 2 ) != EXIT_SUCCESS ) {
        free(h.spec.memspec.ptr); return EXIT_FAILURE;
    }
    st_HANDLER fh; st_DRIVER fd;
    generic_driver_file_init ( &fd );
    generic_driver_open_file ( &fh, &fd, (char *)path, FILE_DRIVER_OPMODE_W );
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free(h.spec.memspec.ptr);

    if ( mzdsk_disc_open_memory ( disc, (char *)path, FILE_DRIVER_OPMODE_RW ) != MZDSK_RES_OK )
        return EXIT_FAILURE;

    /* inicializovat MRS FS */
    disc->sector_info_cb = fsmrs_sector_info_cb;
    disc->sector_info_cb_data = NULL;
    if ( fsmrs_format_fs ( disc, 36 ) != MZDSK_RES_OK ) return EXIT_FAILURE;

    mzdsk_detect_filesystem ( disc, detect );
    return ( detect->type == MZDSK_FS_MRS ) ? EXIT_SUCCESS : EXIT_FAILURE;
}

static int create_test_mzf ( const char *path, const char *name, uint16_t body_size )
{
    uint8_t fname[16];
    memset ( fname, 0x0D, 16 );
    memcpy ( fname, name, strlen(name) );
    st_MZF_HEADER *hdr = mzf_tools_create_mzfhdr ( 0x01, body_size, 0x1200, 0x1200, fname, (unsigned)strlen(name), NULL );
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
 * @brief Vytvoří MZF soubor s daným typem a surovými bajty jména (bez konverze).
 */
static int create_test_mzf_raw ( const char *path, uint8_t ftype, const uint8_t *fname,
                                 unsigned fname_len, uint16_t body_size )
{
    st_MZF_HEADER *hdr = mzf_tools_create_mzfhdr ( ftype, body_size, 0x1200, 0x1200, fname, fname_len, NULL );
    if ( !hdr ) return EXIT_FAILURE;
    st_MZF mzf; mzf.header = *hdr; free(hdr);
    mzf.body = (uint8_t *) malloc(body_size);
    if ( !mzf.body ) return EXIT_FAILURE;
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
 * @brief panel_mrs_mzf_name83(): rozklad 8.3 na poslední tečce, výplň mezerami, skutečná mezera uvnitř
 *        zůstane (bug 2026-12-14-003),
 *        CP/M export (ftype 0x22) jako ASCII s maskovaným bitem 7, jiný typ
 *        převedený ze Sharp MZ ASCII (EU) do ASCII (bug 2026-04-22-001).
 */
static int test_gui_mrs_mzf_name83 ( void )
{
    uint8_t fname[8], ext[3];

    /* CP/M export: "HELLO   .TXT" s R/O a SYS v bitu 7 přípony */
    const uint8_t cpm[] = { 'H','E','L','L','O',' ',' ',' ','.', 'T' | 0x80, 'X' | 0x80, 'T' };
    st_MZF_HEADER *hdr = mzf_tools_create_mzfhdr ( 0x22, 0, 0, 0, cpm, sizeof ( cpm ), NULL );
    TEST_ASSERT_NOT_NULL ( hdr );
    panel_mrs_mzf_name83 ( hdr, fname, ext );
    free ( hdr );
    TEST_ASSERT ( memcmp ( fname, "HELLO   ", 8 ) == 0, "0x22 name" );
    TEST_ASSERT ( memcmp ( ext, "TXT", 3 ) == 0, "0x22 ext without bit 7" );

    /* jiný typ: jméno v Sharp MZ ASCII (jak ho zapisuje MRS export přes
       mzf_tools_set_fname()), malá písmena se vrátí do ASCII */
    st_MZF_HEADER obj;
    memset ( &obj, 0, sizeof ( obj ) );
    obj.ftype = 0x01;
    mzf_tools_set_fname ( &obj, "util+.DAT" );
    TEST_ASSERT ( obj.fname.name[0] != 'u', "fixture: name is Sharp MZ coded" );
    panel_mrs_mzf_name83 ( &obj, fname, ext );
    TEST_ASSERT ( memcmp ( fname, "util+   ", 8 ) == 0, "0x01 lowercase name" );
    TEST_ASSERT ( memcmp ( ext, "DAT", 3 ) == 0, "0x01 ext" );

    /* grafický kód Sharp MZ (0xC5, bez ASCII obdoby) na začátku a uprostřed:
       žádná úvodní mezera (BAD_NAME), uvnitř '_' */
    const uint8_t gfx_lead[] = { 0xC5, 'A', 'B', '.', 'X' };
    hdr = mzf_tools_create_mzfhdr ( 0x01, 0, 0, 0, gfx_lead, sizeof ( gfx_lead ), NULL );
    TEST_ASSERT_NOT_NULL ( hdr );
    panel_mrs_mzf_name83 ( hdr, fname, ext );
    free ( hdr );
    TEST_ASSERT ( memcmp ( fname, "AB      ", 8 ) == 0, "leading graphic trimmed" );
    TEST_ASSERT ( memcmp ( ext, "X  ", 3 ) == 0, "leading graphic ext" );

    const uint8_t gfx_mid[] = { 'A', 0xC5, 'B' };
    hdr = mzf_tools_create_mzfhdr ( 0x01, 0, 0, 0, gfx_mid, sizeof ( gfx_mid ), NULL );
    TEST_ASSERT_NOT_NULL ( hdr );
    panel_mrs_mzf_name83 ( hdr, fname, ext );
    free ( hdr );
    TEST_ASSERT ( memcmp ( fname, "A_B     ", 8 ) == 0, "inner graphic -> _" );

    /* bez tečky: jméno zkrácené na 8, přípona prázdná */
    const uint8_t nodot[] = { 'L','O','N','G','N','A','M','E','1','2' };
    hdr = mzf_tools_create_mzfhdr ( 0x01, 0, 0, 0, nodot, sizeof ( nodot ), NULL );
    TEST_ASSERT_NOT_NULL ( hdr );
    panel_mrs_mzf_name83 ( hdr, fname, ext );
    free ( hdr );
    TEST_ASSERT ( memcmp ( fname, "LONGNAME", 8 ) == 0, "no dot name" );
    TEST_ASSERT ( memcmp ( ext, "   ", 3 ) == 0, "no dot ext" );

    /* skutečná mezera uvnitř zůstane, dělí se na poslední tečce (bug 2026-12-14-003) */
    memset ( &obj, 0, sizeof ( obj ) );
    obj.ftype = 0x01;
    mzf_tools_set_fname ( &obj, "FLAPPY v.BAS" );
    panel_mrs_mzf_name83 ( &obj, fname, ext );
    TEST_ASSERT ( memcmp ( fname, "FLAPPY v", 8 ) == 0, "inner space kept" );
    TEST_ASSERT ( memcmp ( ext, "BAS", 3 ) == 0, "inner space ext" );

    memset ( &obj, 0, sizeof ( obj ) );
    obj.ftype = 0x01;
    mzf_tools_set_fname ( &obj, "kdos...DAT" );
    panel_mrs_mzf_name83 ( &obj, fname, ext );
    TEST_ASSERT ( memcmp ( fname, "kdos..  ", 8 ) == 0, "dots in name: last dot splits" );
    TEST_ASSERT ( memcmp ( ext, "DAT", 3 ) == 0, "dots in name ext" );

    /* NULL: samé mezery */
    panel_mrs_mzf_name83 ( NULL, fname, ext );
    TEST_ASSERT ( memcmp ( fname, "        ", 8 ) == 0, "NULL name" );
    TEST_ASSERT ( memcmp ( ext, "   ", 3 ) == 0, "NULL ext" );
    return 0;
}


/**
 * @brief Import MZF z CP/M exportu s atributem R/O: MRS přípona bez bitu 7 (bug 2026-12-14-001, nález kontroly).
 */
static int test_gui_mrs_put_mzf_cpm_attrs ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/mca.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/mca.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_mrs_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    const uint8_t cpm[] = { 'H','E','L','L','O',' ',' ',' ','.', 'T' | 0x80, 'X', 'T' };
    if ( create_test_mzf_raw ( mp, 0x22, cpm, sizeof ( cpm ), 128 ) != EXIT_SUCCESS ) TEST_FAIL ( "mzf" );

    en_MZDSK_RES res = panel_mrs_put_file_mzf ( &detect.mrs_config, mp );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    const uint8_t want_name[8] = { 'H','E','L','L','O',' ',' ',' ' };
    const uint8_t want_ext[3] = { 'T','X','T' };
    TEST_ASSERT_NOT_NULL ( fsmrs_search_file ( &detect.mrs_config, want_name, want_ext ) );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief Load adresáře + FAT vizualizace. */
static int test_gui_mrs_load ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512]; snprintf ( dp, sizeof(dp), "%s/m.dsk", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_mrs_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    st_PANEL_MRS_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.is_loaded, 1 );
    TEST_ASSERT_EQ_INT ( data.file_count, 0 );

    mzdsk_disc_close ( &disc ); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief Put MZF -> load -> soubor v adresáři. */
static int test_gui_mrs_put ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/mp.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/mp.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_mrs_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_test_mzf ( mp, "MRSPUT", 512 );

    en_MZDSK_RES res = panel_mrs_put_file_mzf ( &detect.mrs_config, mp );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    st_PANEL_MRS_DATA data;
    memset ( &data, 0, sizeof(data) );
    /* reload detekce pro aktuální stav */
    mzdsk_detect_filesystem ( &disc, &detect );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief put_file (raw) - nová _ex varianta pro GUI. */
static int test_gui_mrs_put_raw ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof(dp), "%s/mraw.dsk", s_tmpdir );
    snprintf ( fp, sizeof(fp), "%s/raw.bin", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_mrs_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    FILE *f = fopen ( fp, "wb" );
    for ( int i = 0; i < 256; i++ ) fputc ( i & 0xFF, f );
    fclose ( f );

    en_MZDSK_RES res = panel_mrs_put_file ( &detect.mrs_config, fp, "RAWIMP", "DAT", 0x1200, 0x1200 );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    mzdsk_detect_filesystem ( &disc, &detect );
    st_PANEL_MRS_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );
    TEST_ASSERT_EQ_STR ( data.files[0].name, "RAWIMP" );
    TEST_ASSERT_EQ_STR ( data.files[0].ext, "DAT" );

    mzdsk_disc_close ( &disc ); remove(fp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/**
 * @brief panel_mrs_split_name(): zadané "JMÉNO.PŘÍPONA" z Rename se dělí na poslední tečce jako CLI
 *        (nález kontroly bugu 2026-12-14-003: OK bez úprav u "kdos..   " dávalo jméno "kdos" a příponu "..").
 */
static int test_gui_mrs_split_name ( void )
{
    char name[9], ext[4];
    bool has_ext = false;
    panel_mrs_split_name ( "kdos...   ", name, ext, &has_ext );
    TEST_ASSERT_EQ_STR ( name, "kdos.." );
    TEST_ASSERT_EQ_STR ( ext, "   " );
    TEST_ASSERT ( has_ext, "dot -> ext" );
    panel_mrs_split_name ( "FLAPPY v.BAS", name, ext, &has_ext );
    TEST_ASSERT_EQ_STR ( name, "FLAPPY v" );
    TEST_ASSERT_EQ_STR ( ext, "BAS" );
    panel_mrs_split_name ( "LONGNAME12.ABCD", name, ext, &has_ext );
    TEST_ASSERT_EQ_STR ( name, "LONGNAME" );
    TEST_ASSERT_EQ_STR ( ext, "ABC" );
    panel_mrs_split_name ( "NOEXT", name, ext, &has_ext );
    TEST_ASSERT_EQ_STR ( name, "NOEXT" );
    TEST_ASSERT_EQ_STR ( ext, "" );
    TEST_ASSERT ( !has_ext, "no dot" );
    panel_mrs_split_name ( NULL, name, ext, NULL );
    TEST_ASSERT_EQ_STR ( name, "" );
    TEST_ASSERT_EQ_STR ( ext, "" );
    return 0;
}


/**
 * @brief Jméno MRS s mezerou uvnitř nebo s tečkou projde exportem do MZF a importem beze změny
 *        a seznam ho ukáže celé (bug 2026-12-14-003; cesta drag and drop MRS -> MRS).
 */
static int test_gui_mrs_mzf_name_roundtrip ( void )
{
    static const struct { const char *name; const char *ext; } cases[] = {
        { "FLAPPY v", "BAS" }, { "kdos..", "" }, { "A.B", "C" },
    };
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char da[512], db[512], fp[512], mp[512];
    snprintf ( da, sizeof ( da ), "%s/rta.dsk", s_tmpdir );
    snprintf ( db, sizeof ( db ), "%s/rtb.dsk", s_tmpdir );
    snprintf ( fp, sizeof ( fp ), "%s/rt.bin", s_tmpdir );
    snprintf ( mp, sizeof ( mp ), "%s/rt.mzf", s_tmpdir );
    st_MZDSK_DISC a, b;
    st_MZDSK_DETECT_RESULT deta, detb;
    if ( create_mrs_disc ( &a, &deta, da ) ) { remove ( da ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc a" ); }
    if ( create_mrs_disc ( &b, &detb, db ) ) { mzdsk_disc_close ( &a ); remove ( da ); remove ( db ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc b" ); }

    FILE *f = fopen ( fp, "wb" );
    TEST_ASSERT_NOT_NULL ( f );
    for ( int i = 0; i < 512; i++ ) fputc ( i & 0xFF, f );
    fclose ( f );

    static st_PANEL_MRS_DATA data;
    for ( int c = 0; c < (int) ( sizeof ( cases ) / sizeof ( cases[0] ) ); c++ ) {
        TEST_ASSERT_EQ_INT ( panel_mrs_put_file ( &deta.mrs_config, fp, cases[c].name, cases[c].ext, 0x1200, 0x1200 ),
                             MZDSK_RES_OK );
        mzdsk_detect_filesystem ( &a, &deta );
        memset ( &data, 0, sizeof ( data ) );
        panel_mrs_load ( &data, &deta );
        TEST_ASSERT_EQ_INT ( data.file_count, c + 1 );
        TEST_ASSERT_EQ_STR ( data.files[c].name, cases[c].name );

        TEST_ASSERT_EQ_INT ( panel_mrs_get_file_mzf_ex ( &deta.mrs_config, &data.files[c], mp, NULL, 0x1200, 0x1200 ),
                             MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( panel_mrs_put_file_mzf ( &detb.mrs_config, mp ), MZDSK_RES_OK );
        mzdsk_detect_filesystem ( &b, &detb );
        memset ( &data, 0, sizeof ( data ) );
        panel_mrs_load ( &data, &detb );
        TEST_ASSERT_EQ_INT ( data.file_count, c + 1 );
        TEST_ASSERT_EQ_STR ( data.files[c].name, cases[c].name );
        char ext[4] = "   ";
        memcpy ( ext, cases[c].ext, strlen ( cases[c].ext ) );
        TEST_ASSERT_EQ_STR ( data.files[c].ext, ext );
        remove ( mp );
    }

    mzdsk_disc_close ( &a ); mzdsk_disc_close ( &b );
    remove ( fp ); remove ( da ); remove ( db ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief put_file_mzf_ex s override přepíše jméno z MZF hlavičky. */
static int test_gui_mrs_put_mzf_ex_override ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/movr.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/movr.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_mrs_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_test_mzf ( mp, "MZFSRC", 256 );

    /* Override jméno na OTHER.DAT */
    en_MZDSK_RES res = panel_mrs_put_file_mzf_ex ( &detect.mrs_config, mp, "OTHER", "DAT" );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    mzdsk_detect_filesystem ( &disc, &detect );
    st_PANEL_MRS_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );
    TEST_ASSERT_EQ_STR ( data.files[0].name, "OTHER" );
    TEST_ASSERT_EQ_STR ( data.files[0].ext, "DAT" );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief put_file_mzf_ex s NULL override chová se jako put_file_mzf. */
static int test_gui_mrs_put_mzf_ex_null_override ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/mnl.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/mnl.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_mrs_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_test_mzf ( mp, "KEEP", 256 );

    en_MZDSK_RES res = panel_mrs_put_file_mzf_ex ( &detect.mrs_config, mp, NULL, NULL );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    mzdsk_detect_filesystem ( &disc, &detect );
    st_PANEL_MRS_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );
    TEST_ASSERT_EQ_STR ( data.files[0].name, "KEEP" );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief Delete -> soubor zmizí. */
static int test_gui_mrs_delete ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/md.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/md.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_mrs_disc ( &disc, &detect, dp ) ) { remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_test_mzf ( mp, "MRSDEL", 512 );
    panel_mrs_put_file_mzf ( &detect.mrs_config, mp );

    mzdsk_detect_filesystem ( &disc, &detect );
    st_PANEL_MRS_DATA data;
    memset ( &data, 0, sizeof(data) );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );

    en_MZDSK_RES res = panel_mrs_delete_file ( &detect.mrs_config, &data.files[0] );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    mzdsk_detect_filesystem ( &disc, &detect );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 0 );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}


/** @brief Vytvoří MRS disk se třemi soubory ALPHA, BETA, GAMMA a načte panel. */
static int mrs_disc_with_three ( st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                                 st_PANEL_MRS_DATA *data, const char *dp, const char *mp )
{
    if ( create_mrs_disc ( disc, detect, dp ) ) return 1;
    const char *names[3] = { "ALPHA", "BETA", "GAMMA" };
    for ( int i = 0; i < 3; i++ ) {
        create_test_mzf ( mp, names[i], 512 );
        if ( panel_mrs_put_file_mzf ( &detect->mrs_config, mp ) != MZDSK_RES_OK ) return 1;
    }
    mzdsk_detect_filesystem ( disc, detect );
    memset ( data, 0, sizeof ( *data ) );
    panel_mrs_load ( data, detect );
    return ( data->file_count == 3 ) ? 0 : 1;
}

/** @brief Filtr jména řídí viditelnost řádků a odvybírá skryté. */
static int test_gui_mrs_dir_filter ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/mf.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/mf.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    st_PANEL_MRS_DATA data;
    if ( mrs_disc_with_three ( &disc, &detect, &data, dp, mp ) ) { mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    for ( int i = 0; i < 3; i++ ) data.selected[i] = true;
    snprintf ( data.dir.filter, sizeof ( data.dir.filter ), "amm" );
    panel_mrs_dir_update ( &data );
    TEST_ASSERT_EQ_INT ( data.dir.visible_count, 1 );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &data.dir, data.selected ), 1 );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief delete_selected smaže vybrané soubory; po novém načtení zůstane nevybraný. */
static int test_gui_mrs_delete_selected ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/ms.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/ms.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    st_PANEL_MRS_DATA data;
    if ( mrs_disc_with_three ( &disc, &detect, &data, dp, mp ) ) { mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    panel_mrs_dir_update ( &data );
    data.selected[0] = true;
    data.selected[2] = true;
    en_MZDSK_RES err = MZDSK_RES_UNKNOWN_ERROR;
    TEST_ASSERT_EQ_INT ( panel_mrs_delete_selected ( &data, &detect.mrs_config, &err, NULL, 0 ), 0 );
    TEST_ASSERT_EQ_INT ( err, MZDSK_RES_OK );

    mzdsk_detect_filesystem ( &disc, &detect );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/**
 * @brief delete_selected: každý selhaný soubor má v chybě svůj důvod (oprava M4 review vlny 2).
 *
 * ALPHA má v datech panelu pozici mimo adresář (zastaralý adresář, panel vrátí
 * MZDSK_RES_UNKNOWN_ERROR bez zápisu); disk je jen pro čtení, takže smazání
 * GAMMA selže až zápisem FAT (jiný kód). Řádek má tvar "JMÉNO.EXT: důvod\n".
 */
static int test_gui_mrs_delete_selected_reason_per_file ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/mx.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/mx.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    st_PANEL_MRS_DATA data;
    if ( mrs_disc_with_three ( &disc, &detect, &data, dp, mp ) ) { mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    panel_mrs_dir_update ( &data );
    int ia = -1, ig = -1;
    for ( int i = 0; i < data.file_count; i++ ) {
        if ( strcmp ( data.files[i].name, "ALPHA" ) == 0 ) ia = i;
        if ( strcmp ( data.files[i].name, "GAMMA" ) == 0 ) ig = i;
    }
    TEST_ASSERT ( ia >= 0 && ig >= 0, "files found" );
    char alpha[32], gamma[32];
    snprintf ( alpha, sizeof ( alpha ), "%s.%s: ", data.files[ia].name, data.files[ia].ext );
    snprintf ( gamma, sizeof ( gamma ), "%s.%s: ", data.files[ig].name, data.files[ig].ext );
    TEST_ASSERT ( detect.mrs_config.max_files < 255, "index 255 is outside the directory" );
    data.files[ia].index = 255;
    data.selected[ia] = true;
    data.selected[ig] = true;
    generic_driver_set_handler_readonly_status ( disc.handler, 1 );

    en_MZDSK_RES first = MZDSK_RES_OK;
    char err[512] = "x";
    TEST_ASSERT_EQ_INT ( panel_mrs_delete_selected ( &data, &detect.mrs_config, &first, err, (int) sizeof ( err ) ), 2 );

    const char *unk = mzdisk_dlg_res_reason ( MZDSK_RES_UNKNOWN_ERROR );
    char line[160];
    snprintf ( line, sizeof ( line ), "%s%s\n", alpha, unk );
    TEST_ASSERT ( strstr ( err, line ) != NULL, "stale ALPHA has its own reason" );
    const char *g = strstr ( err, gamma );
    TEST_ASSERT ( g != NULL, "GAMMA has its own line" );
    TEST_ASSERT ( strncmp ( g + strlen ( gamma ), unk, strlen ( unk ) ) != 0, "GAMMA reason differs from ALPHA" );
    TEST_ASSERT ( strstr ( err, "BETA" ) == NULL, "unselected file not in the error" );
    TEST_ASSERT ( data.selected[ia] && data.selected[ig], "failed rows stay selected" );

    generic_driver_set_handler_readonly_status ( disc.handler, 0 );
    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}

/** @brief Load zachová filtr a dialogy; release vynuluje dlg a bulk Get, filtr nechá. */
static int test_gui_mrs_dlg_release_clears ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512];
    snprintf ( dp, sizeof(dp), "%s/mr.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/mr.mzf", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    st_PANEL_MRS_DATA data;
    if ( mrs_disc_with_three ( &disc, &detect, &data, dp, mp ) ) { mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    snprintf ( data.dir.filter, sizeof ( data.dir.filter ), "X" );
    data.dlg.pending_rename = true;
    data.selected[0] = true;
    data.dir.anchor = 0;
    data.dir.detail_narrow_on = true;
    data.dlg.hdr.file_idx = 1;
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_STR ( data.dir.filter, "X" );
    TEST_ASSERT ( data.dlg.pending_rename, "dlg kept" );
    TEST_ASSERT ( !data.selected[0], "selection cleared" );
    TEST_ASSERT_EQ_INT ( data.dir.anchor, -1 );
    TEST_ASSERT ( data.dir.detail_narrow_on, "detail_narrow_on kept" );
    TEST_ASSERT_EQ_INT ( data.dlg.hdr.file_idx, -1 );

    data.dlg.pending_delete = true;
    data.dlg.put_as.open = true;
    data.dlg.pending_defrag = true;
    data.dlg.pending_format = true;
    data.dlg.rename_index = 1;
    data.dlg.hdr.file_idx = 0;
    data.bulk_get.run.active = true;
    panel_mrs_dlg_release ( &data );
    TEST_ASSERT ( !data.dlg.pending_delete && !data.dlg.pending_rename && !data.dlg.put_as.open
                  && !data.dlg.pending_defrag && !data.dlg.pending_format, "all false" );
    TEST_ASSERT_EQ_INT ( data.dlg.rename_index, -1 );
    TEST_ASSERT_EQ_INT ( data.dlg.hdr.file_idx, -1 );
    TEST_ASSERT ( !data.bulk_get.run.active, "bulk finished" );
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

/** @brief Funkce úlohy defragmentace: 2 soubory, první smazaný, druhý zůstane čitelný. */
static int test_gui_mrs_defrag_job ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], mp[512], out[512];
    snprintf ( dp, sizeof(dp), "%s/mdf.dsk", s_tmpdir );
    snprintf ( mp, sizeof(mp), "%s/mdf.mzf", s_tmpdir );
    snprintf ( out, sizeof(out), "%s/mdf.out", s_tmpdir );
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect;
    if ( create_mrs_disc ( &disc, &detect, dp ) ) { mzdsk_disc_close ( &disc ); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }
    create_test_mzf ( mp, "ALPHA", 1024 );
    TEST_ASSERT_EQ_INT ( panel_mrs_put_file_mzf ( &detect.mrs_config, mp ), MZDSK_RES_OK );
    create_test_mzf ( mp, "BETA", 2048 );
    TEST_ASSERT_EQ_INT ( panel_mrs_put_file_mzf ( &detect.mrs_config, mp ), MZDSK_RES_OK );

    mzdsk_detect_filesystem ( &disc, &detect );
    st_PANEL_MRS_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 2 );
    int del = ( strncmp ( data.files[0].name, "ALPHA", 5 ) == 0 ) ? 0 : 1;
    TEST_ASSERT_EQ_INT ( panel_mrs_delete_file ( &detect.mrs_config, &data.files[del] ), MZDSK_RES_OK );

    st_PANEL_MRS_DEFRAG_ARGS args;
    memset ( &args, 0, sizeof ( args ) );
    args.fat_block = detect.mrs_config.fat_block;
    s_defrag_log[0] = '\0';
    TEST_ASSERT_EQ_INT ( panel_mrs_defrag_job ( &disc, &args, defrag_log_cb, NULL ), MZDSK_RES_OK );
    TEST_ASSERT ( strstr ( s_defrag_log, "Defrag: writing files" ) != NULL, "library log" );

    mzdsk_detect_filesystem ( &disc, &detect );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.file_count, 1 );
    TEST_ASSERT ( strncmp ( data.files[0].name, "BETA", 4 ) == 0, "BETA remains" );
    TEST_ASSERT_EQ_INT ( panel_mrs_get_file ( &detect.mrs_config, &data.files[0], out ), MZDSK_RES_OK );
    FILE *f = fopen ( out, "rb" );
    TEST_ASSERT_NOT_NULL ( f );
    int same = 1;
    for ( int i = 0; i < 2048; i++ ) {
        if ( fgetc ( f ) != ( i & 0xFF ) ) { same = 0; break; }
    }
    fclose ( f );
    remove ( out );
    TEST_ASSERT ( same, "file content preserved" );

    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir);
    return 0;
}



/* ===== Detail (D3 úkol 4) ===== */

/** @brief Otevře MRS disk se třemi soubory do proměnných disc/detect/data testu; při chybě test selže. */
#define MRS_THREE_OPEN(tag) \
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" ); \
    char dp[512], mp[512]; \
    snprintf ( dp, sizeof(dp), "%s/" tag ".dsk", s_tmpdir ); \
    snprintf ( mp, sizeof(mp), "%s/" tag ".mzf", s_tmpdir ); \
    st_MZDSK_DISC disc; st_MZDSK_DETECT_RESULT detect; st_PANEL_MRS_DATA data; \
    if ( mrs_disc_with_three ( &disc, &detect, &data, dp, mp ) ) { mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir); TEST_FAIL("disc"); }

/** @brief Zavře disk a smaže dočasné soubory testu otevřeného přes MRS_THREE_OPEN. */
#define MRS_THREE_CLOSE() \
    mzdsk_disc_close ( &disc ); remove(mp); remove(dp); rmdir(s_tmpdir)

/** @brief set_addr zapíše Start a Exec; po load jsou hodnoty v položce, ostatní soubory beze změny. */
static int test_gui_mrs_set_addr ( void )
{
    MRS_THREE_OPEN ( "sa" );
    TEST_ASSERT_EQ_INT ( panel_mrs_set_addr ( &detect.mrs_config, &data.files[1], 0x2000, 0x2345 ), MZDSK_RES_OK );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_INT ( data.files[1].start_addr, 0x2000 );
    TEST_ASSERT_EQ_INT ( data.files[1].exec_addr, 0x2345 );
    TEST_ASSERT_EQ_INT ( data.files[0].start_addr, 0x1200 );
    MRS_THREE_CLOSE ();
    return 0;
}

/** @brief Po commitu pole hlavičky zůstane vybraný týž soubor; neplatné pole a hodnota se odmítnou. */
static int test_gui_mrs_commit_header_keeps_selection ( void )
{
    MRS_THREE_OPEN ( "ks" );
    panel_mrs_dir_update ( &data );
    panel_dir_select_only ( &data.dir, data.selected, 2 );
    data.dir.detail_narrow_on = true;
    TEST_ASSERT_EQ_INT ( panel_mrs_commit_header ( &data, &detect.mrs_config, &detect, 2, 0, 0x3000 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &data.dir, data.selected ), 2 );
    TEST_ASSERT_EQ_INT ( data.files[2].start_addr, 0x3000 );
    TEST_ASSERT_EQ_INT ( data.files[2].exec_addr, 0x1200 );
    TEST_ASSERT ( data.dir.detail_narrow_on, "detail_narrow_on kept" );

    TEST_ASSERT_EQ_INT ( panel_mrs_commit_header ( &data, &detect.mrs_config, &detect, 2, 1, 0x3003 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( data.files[2].exec_addr, 0x3003 );
    TEST_ASSERT_EQ_INT ( data.files[2].start_addr, 0x3000 );
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &data.dir, data.selected ), 2 );

    TEST_ASSERT_EQ_INT ( panel_mrs_commit_header ( &data, &detect.mrs_config, &detect, 2, 2, 0x1 ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( panel_mrs_commit_header ( &data, &detect.mrs_config, &detect, 2, 0, 0x10000 ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( panel_mrs_commit_header ( &data, &detect.mrs_config, &detect, 7, 0, 0x1 ), MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( data.files[2].start_addr, 0x3000 );
    MRS_THREE_CLOSE ();
    return 0;
}

/** @brief rename_file přejmenuje jméno i příponu; obsazené jméno se odmítne. */
static int test_gui_mrs_rename_file ( void )
{
    MRS_THREE_OPEN ( "rn" );
    TEST_ASSERT_EQ_INT ( panel_mrs_rename_file ( &detect.mrs_config, &data.files[1], "DELTA", "DAT" ), MZDSK_RES_OK );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_STR ( data.files[1].name, "DELTA" );
    TEST_ASSERT_EQ_STR ( data.files[1].ext, "DAT" );
    TEST_ASSERT_EQ_INT ( panel_mrs_rename_file ( &detect.mrs_config, &data.files[1], "ALPHA", NULL ), MZDSK_RES_FILE_EXISTS );
    panel_mrs_load ( &data, &detect );
    TEST_ASSERT_EQ_STR ( data.files[1].name, "DELTA" );
    MRS_THREE_CLOSE ();
    return 0;
}

/**
 * @brief Reveal ("Show in Directory" z Block Map) podle file_id: soubor skrytý filtrem se ukáže,
 *        filtr jména se vymaže a vybraný je jen on.
 */
static int test_gui_mrs_reveal_by_id ( void )
{
    MRS_THREE_OPEN ( "rv" );
    panel_mrs_dir_update ( &data );
    panel_dir_select_all ( &data.dir, data.selected, true );
    /* filtr "amm" skryje BETA a nechá vybraný jen GAMMA */
    snprintf ( data.dir.filter, sizeof ( data.dir.filter ), "amm" );
    panel_mrs_dir_update ( &data );
    TEST_ASSERT ( !data.dir.visible[1], "BETA hidden" );
    TEST_ASSERT ( data.selected[2], "GAMMA selected before reveal" );

    TEST_ASSERT ( panel_mrs_reveal ( &data, data.files[1].file_id ), "revealed" );
    TEST_ASSERT_EQ_STR ( data.dir.filter, "" );
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &data.dir, data.selected ), 1 );
    TEST_ASSERT_EQ_INT ( data.dir.visible_count, 3 );
    TEST_ASSERT ( data.dir.scroll_to_selected, "table scrolls to the row" );
    MRS_THREE_CLOSE ();
    return 0;
}

/** @brief Reveal file_id, který v adresáři není: false, filtr ani výběr se nemění. */
static int test_gui_mrs_reveal_missing_returns_false ( void )
{
    MRS_THREE_OPEN ( "rm" );
    snprintf ( data.dir.filter, sizeof ( data.dir.filter ), "amm" );
    panel_mrs_dir_update ( &data );
    panel_dir_select_all ( &data.dir, data.selected, true );
    TEST_ASSERT ( !panel_mrs_reveal ( &data, 200 ), "no such id" );
    TEST_ASSERT ( !panel_mrs_reveal ( &data, -1 ), "negative id" );
    TEST_ASSERT_EQ_STR ( data.dir.filter, "amm" );
    TEST_ASSERT_EQ_INT ( panel_dir_count_selected ( &data.dir, data.selected ), 1 );
    TEST_ASSERT ( !data.dir.scroll_to_selected, "no scroll request" );
    MRS_THREE_CLOSE ();
    return 0;
}

int main ( void )
{
    memory_driver_init();
    TEST_INIT();
    RUN_TEST ( test_gui_mrs_load );
    RUN_TEST ( test_gui_mrs_put );
    RUN_TEST ( test_gui_mrs_put_raw );
    RUN_TEST ( test_gui_mrs_put_mzf_ex_override );
    RUN_TEST ( test_gui_mrs_put_mzf_ex_null_override );
    RUN_TEST ( test_gui_mrs_mzf_name83 );
    RUN_TEST ( test_gui_mrs_mzf_name_roundtrip );
    RUN_TEST ( test_gui_mrs_split_name );
    RUN_TEST ( test_gui_mrs_put_mzf_cpm_attrs );
    RUN_TEST ( test_gui_mrs_delete );
    RUN_TEST ( test_gui_mrs_dir_filter );
    RUN_TEST ( test_gui_mrs_delete_selected );
    RUN_TEST ( test_gui_mrs_delete_selected_reason_per_file );
    RUN_TEST ( test_gui_mrs_dlg_release_clears );
    RUN_TEST ( test_gui_mrs_defrag_job );
    RUN_TEST ( test_gui_mrs_set_addr );
    RUN_TEST ( test_gui_mrs_commit_header_keeps_selection );
    RUN_TEST ( test_gui_mrs_rename_file );
    RUN_TEST ( test_gui_mrs_reveal_by_id );
    RUN_TEST ( test_gui_mrs_reveal_missing_returns_false );
    TEST_SUMMARY();
}
