/**
 * @file test_panel_boot.c
 * @brief Testy modelu panelu Boot Sector (panel_boot.c).
 *
 * Testuje načítání IPLPRO/DINFO dat, operace přes panel_boot_run()
 * (Get, Put Bottom, Clear, Rename, Set) včetně hlášení chyb do chybového
 * modálu vrstvy D2 (st_MZDISK_ERROR_DIALOG), důvody zákazu operací
 * (panel_boot_op_disabled_reason()), zachování stavu ovládání přes
 * panel_boot_load(), přepočet Max bottom blocks a seznam popisků karet
 * pro společný sloupec hodnot (panel_boot_card_labels()). Používá temp
 * soubory pro MZF a DSK; CP/M SD a Boot only z přípravku gui/fx_disk.h.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "test_framework.h"

#include "panels/panel_boot.h"
#include "dialogs.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/mzf/mzf.h"
#include "libs/mzf/mzf_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "gui/fx_disk.h"


/* ===================================================================
 *  Pomocné funkce
 * =================================================================== */


static char s_tmpdir[256];

static int setup_tmpdir ( void )
{
    return test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "boot" ) != NULL ? 0 : -1;
}


/**
 * @brief Vytvoří FSMZ disk s daným počtem stop na stranu (2 strany) jako soubor a otevře ho do paměti.
 *
 * @param disc     Výstupní disk.
 * @param filepath Cesta k souboru obrazu.
 * @param tracks   Počet stop na stranu.
 * @return EXIT_SUCCESS, nebo EXIT_FAILURE.
 */
static int create_fsmz_disc_tracks ( st_MZDSK_DISC *disc, const char *filepath, int tracks );


/**
 * @brief Vytvoří FSMZ disk 80 stop x 2 strany jako soubor a otevře ho do paměti.
 *
 * @param disc     Výstupní disk.
 * @param filepath Cesta k souboru obrazu.
 * @return EXIT_SUCCESS, nebo EXIT_FAILURE.
 */
static int create_fsmz_disc ( st_MZDSK_DISC *disc, const char *filepath )
{
    return create_fsmz_disc_tracks ( disc, filepath, 80 );
}


static int create_fsmz_disc_tracks ( st_MZDSK_DISC *disc, const char *filepath, int tracks )
{
    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;

    if ( mzdsk_tools_format_basic ( &h, (uint8_t) tracks, 2 ) != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr );
        return EXIT_FAILURE;
    }

    st_HANDLER fh;
    st_DRIVER fd;
    generic_driver_file_init ( &fd );
    if ( !generic_driver_open_file ( &fh, &fd, (char *) filepath, FILE_DRIVER_OPMODE_W ) ) {
        free ( h.spec.memspec.ptr );
        return EXIT_FAILURE;
    }
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );

    en_MZDSK_RES res = mzdsk_disc_open_memory ( disc, (char *) filepath, FILE_DRIVER_OPMODE_RW );
    return ( res == MZDSK_RES_OK ) ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Vytvoří testovací MZF soubor (bootstrap typ 0x03).
 */
static int create_test_boot_mzf ( const char *path, uint16_t body_size )
{
    uint8_t fname[] = "MYBOOT";
    st_MZF_HEADER *hdr = mzf_tools_create_mzfhdr (
        0x03, body_size, 0x1200, 0x1200, fname, 6, NULL
    );
    if ( !hdr ) return EXIT_FAILURE;

    st_MZF mzf;
    mzf.header = *hdr;
    free ( hdr );

    mzf.body = (uint8_t *) malloc ( body_size );
    if ( !mzf.body ) return EXIT_FAILURE;
    for ( uint16_t i = 0; i < body_size; i++ ) mzf.body[i] = (uint8_t) ( i & 0xFF );
    mzf.body_size = body_size;

    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;

    en_MZF_ERROR err = mzf_save ( &h, &mzf );
    free ( mzf.body );

    if ( err != MZF_OK ) {
        free ( h.spec.memspec.ptr );
        return EXIT_FAILURE;
    }

    int ret = generic_driver_save_memory ( &h, (char *) path );
    free ( h.spec.memspec.ptr );
    return ret;
}


/**
 * @brief Je v poli msgid daný řetězec?
 * @param labels Pole msgid.
 * @param n      Počet prvků.
 * @param s      Hledaný msgid.
 * @return 1 = ano, 0 = ne.
 */
static int has_label ( const char *const *labels, int n, const char *s )
{
    for ( int i = 0; i < n; i++ ) {
        if ( labels[i] && strcmp ( labels[i], s ) == 0 ) return 1;
    }
    return 0;
}


/* ===================================================================
 *  Testy
 * =================================================================== */


/** @brief Load na disku bez bootstrapu: has_iplpro ale iplpro_valid = false. */
static int test_boot_load_empty ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/empty.dsk", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create_fsmz_disc" );
    }

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );

    TEST_ASSERT_EQ_INT ( data.is_loaded, 1 );
    /* IPLPRO hlavička existuje (přečtena), ale není validní (prázdný disk) */
    TEST_ASSERT_EQ_INT ( data.iplpro_valid, 0 );
    TEST_ASSERT_EQ_INT ( data.has_dinfo, 1 );
    TEST_ASSERT_EQ_INT ( data.is_full_fsmz, 1 );
    TEST_ASSERT_NULL ( data.boot_type_msgid );

    mzdsk_disc_close ( &disc );
    remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Put bottom přes panel_boot_run -> model se sám znovu načte -> správné pole. */
static int test_boot_put_bottom_load ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], mzf_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/boot.dsk", s_tmpdir );
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s/boot.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }

    /* vytvořit MZF bootstrap (256B tělo = 1 FSMZ blok) */
    if ( create_test_boot_mzf ( mzf_path, 256 ) != EXIT_SUCCESS ) {
        mzdsk_disc_close ( &disc );
        remove ( dsk_path ); remove ( mzf_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create MZF" );
    }

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    en_MZDSK_RES res = panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, mzf_path, &err );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT ( !err.open, "no error modal" );

    /* panel_boot_run po zápisu model znovu načte */
    TEST_ASSERT_EQ_INT ( data.iplpro_valid, 1 );
    TEST_ASSERT_EQ_INT ( data.fsize, 256 );
    TEST_ASSERT_EQ_INT ( data.fstrt, 0x1200 );
    TEST_ASSERT_EQ_INT ( data.block, 1 );

    mzdsk_disc_close ( &disc );
    remove ( mzf_path ); remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Put bottom -> metadata odpovídají vstupu, typ je msgid "Mini". */
static int test_boot_put_metadata ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], mzf_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/meta.dsk", s_tmpdir );
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s/meta.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }
    create_test_boot_mzf ( mzf_path, 512 );

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, mzf_path, &err ),
                         MZDSK_RES_OK );

    TEST_ASSERT_EQ_INT ( data.iplpro_valid, 1 );
    TEST_ASSERT_EQ_INT ( data.fsize, 512 );
    TEST_ASSERT_EQ_INT ( data.fstrt, 0x1200 );
    TEST_ASSERT_EQ_INT ( data.fexec, 0x1200 );
    TEST_ASSERT_EQ_INT ( data.block, 1 );
    TEST_ASSERT_EQ_INT ( data.block_count, 2 ); /* 512B = 2 bloky po 256B */
    TEST_ASSERT ( strlen ( data.name ) > 0, "bootstrap name non-empty" );
    TEST_ASSERT_NOT_NULL ( data.boot_type_msgid );
    TEST_ASSERT_EQ_STR ( data.boot_type_msgid, "Mini" );

    mzdsk_disc_close ( &disc );
    remove ( mzf_path ); remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Clear bootstrap přes panel_boot_run -> iplpro_valid = false. */
static int test_boot_clear ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], mzf_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/clr.dsk", s_tmpdir );
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s/clr.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }
    create_test_boot_mzf ( mzf_path, 256 );

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    /* put + clear */
    TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, mzf_path, &err ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( data.iplpro_valid, 1 );
    TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_CLEAR, NULL, &err ), MZDSK_RES_OK );

    /* model se po Clear znovu načetl - bootstrap je pryč */
    TEST_ASSERT_EQ_INT ( data.iplpro_valid, 0 );
    TEST_ASSERT ( !err.open, "no error modal" );

    mzdsk_disc_close ( &disc );
    remove ( mzf_path ); remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief DINFO blok: volume_number, farea, blocks. */
static int test_boot_dinfo ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/dinfo.dsk", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );

    TEST_ASSERT_EQ_INT ( data.has_dinfo, 1 );
    TEST_ASSERT ( data.farea > 0, "farea > 0" );
    TEST_ASSERT ( data.dinfo_blocks > 0, "dinfo blocks > 0" );

    mzdsk_disc_close ( &disc );
    remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Bootstrap příliš velký -> chyba NO_SPACE. */
static int test_boot_too_large ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], mzf_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/big.dsk", s_tmpdir );
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s/big.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }

    /* MZF s tělem 16*256 = 4096B = 16 bloků (max je 14 v mini režimu) */
    create_test_boot_mzf ( mzf_path, 4096 );

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );
    TEST_ASSERT ( data.ui.preserve_fsmz, "Mini mode by default on full FSMZ" );

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    en_MZDSK_RES res = panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, mzf_path, &err );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_NO_SPACE );

    mzdsk_disc_close ( &disc );
    remove ( mzf_path ); remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Export bootstrapu na lokální disk musí vrátit OK a vytvořit MZF.
 *
 * Regrese: panel_boot_get_bootstrap() dříve otevíral paměťový handler
 * pro MZF s count_bytes=0 a bez swelling_enabled, čímž mzf_write_header()
 * selhal i tam, kde byla IPLPRO hlavička platná (typicky CP/M disk
 * s P-CP/M80 boot sektorem). GUI pak hlásilo "Failed to export bootstrap."
 * i když v CLI stejný export procházel.
 */
static int test_boot_get_bootstrap_export ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], in_mzf[512], out_mzf[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/exp.dsk", s_tmpdir );
    snprintf ( in_mzf,   sizeof ( in_mzf ),   "%s/in.mzf",  s_tmpdir );
    snprintf ( out_mzf,  sizeof ( out_mzf ),  "%s/out.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }

    /* Nainstalovat bootstrap (256 B = 1 blok), aby byl IPLPRO platný. */
    if ( create_test_boot_mzf ( in_mzf, 256 ) != EXIT_SUCCESS ) {
        mzdsk_disc_close ( &disc );
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create in MZF" );
    }

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );
    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, in_mzf, &err ),
                         MZDSK_RES_OK );

    /* Export do out.mzf - tohle byl hlášený bug. */
    en_MZDSK_RES res = panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_GET, out_mzf, &err );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );
    TEST_ASSERT ( !err.open, "no error modal" );

    /* Výstupní soubor musí existovat a být neprázdný. */
    FILE *f = fopen ( out_mzf, "rb" );
    TEST_ASSERT ( f != NULL, "output MZF file exists" );
    fseek ( f, 0, SEEK_END );
    long sz = ftell ( f );
    fclose ( f );
    TEST_ASSERT ( sz >= (long) ( MZF_HEADER_SIZE + 256 ), "output MZF has header + body" );

    /* cíl otevřený v jiném okně (bug 2026-12-17-003): odmítnutí s důvodem, soubor beze změny */
    f = fopen ( out_mzf, "wb" );
    TEST_ASSERT_NOT_NULL ( f );
    fputs ( "OPEN", f );
    fclose ( f );
    TEST_ASSERT_EQ_INT ( panel_boot_get_checked ( &data, &disc, &detect, MZDISK_TARGET_OPEN_ELSEWHERE, out_mzf, &err ),
                         MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( err.open, "error modal" );
    TEST_ASSERT_EQ_STR ( err.title_msgid, "Get bootstrap failed" );
    TEST_ASSERT_EQ_STR ( err.reason_msgid, "The file is open in another window." );
    f = fopen ( out_mzf, "rb" );
    TEST_ASSERT_NOT_NULL ( f );
    fseek ( f, 0, SEEK_END );
    TEST_ASSERT_EQ_INT ( (int) ftell ( f ), 4 );
    fclose ( f );
    mzdisk_dlg_error_clear ( &err );
    TEST_ASSERT_EQ_INT ( panel_boot_get_checked ( &data, &disc, &detect, MZDISK_TARGET_OK, out_mzf, &err ), MZDSK_RES_OK );
    TEST_ASSERT ( !err.open, "no error modal" );

    mzdsk_disc_close ( &disc );
    remove ( out_mzf ); remove ( in_mzf ); remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief CP/M disk: system tracks info. */
static int test_boot_cpm_system_tracks ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/cpm.dsk", s_tmpdir );

    /* vytvořit CP/M SD disk */
    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    mzdsk_tools_format_cpm_sd ( &h, 160, 2 );

    st_HANDLER fh;
    st_DRIVER fd;
    generic_driver_file_init ( &fd );
    generic_driver_open_file ( &fh, &fd, dsk_path, FILE_DRIVER_OPMODE_W );
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );

    st_MZDSK_DISC disc;
    mzdsk_disc_open_memory ( &disc, dsk_path, FILE_DRIVER_OPMODE_RO );

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );
    TEST_ASSERT_EQ_INT ( detect.type, MZDSK_FS_CPM );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );

    TEST_ASSERT_EQ_INT ( data.has_system_tracks, 1 );
    TEST_ASSERT ( data.system_tracks_count > 0, "has system tracks" );
    TEST_ASSERT ( data.system_tracks_size > 0, "system tracks size > 0" );

    mzdsk_disc_close ( &disc );
    remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief P-CP/M80 (OFF 1) nemá kartu SYSTEM TRACKS: jediná rezervovaná stopa (abs. 0) je na všech
 *        známých disketách prázdná, CCP + BDOS + BIOS na ní není; boot stopa IPLPRO se karta týká jako dřív.
 */
static int test_boot_pcpm80_no_system_tracks ( void )
{
    static st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    TEST_ASSERT_EQ_INT ( fx_open ( &fx, FX_PCPM80 ), 0 );
    static st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &fx.disc, &fx.detect );
    TEST_ASSERT_EQ_INT ( data.has_system_tracks, 0 );
    TEST_ASSERT_EQ_INT ( data.system_tracks_count, 0 );
    fx_close ( &fx );
    return 0;
}


/**
 * @brief panel_boot_classify(): Mini, Bottom, Over FSMZ a Normal podle bloků a DINFO.
 *
 * Sdílená klasifikace pro Boot Sector i Info (oprava vady 1 inventury D5).
 */
static int test_boot_classify ( void )
{
    TEST_ASSERT_EQ_STR ( panel_boot_classify ( 1, 2, true, 2047 ), "Mini" );
    TEST_ASSERT_EQ_STR ( panel_boot_classify ( 1, 20, true, 2047 ), "Bottom" );
    TEST_ASSERT_EQ_STR ( panel_boot_classify ( 2048, 2050, true, 2047 ), "Over FSMZ" );
    TEST_ASSERT_EQ_STR ( panel_boot_classify ( 48, 223, true, 2047 ), "Normal" );
    /* bez DINFO se "Over FSMZ" nerozpozná */
    TEST_ASSERT_EQ_STR ( panel_boot_classify ( 2048, 2050, false, 0 ), "Normal" );
    return 0;
}


/**
 * @brief Důvody zákazu operací: Put jen bez platné IPLPRO, Normal a Over jen na plném FSMZ, busy vše.
 *
 * Čerstvý FSMZ (bez platné IPLPRO): Put Bottom, Normal i Over povolené,
 * Get, Rename, Set a Clear "No valid bootstrap."; po Put Bottom všechna Put
 * "Clear the current bootstrap first."; CP/M SD po Clear Put Bottom povolené,
 * Normal a Over "Needs a full FSMZ disk."; busy zakáže vše textem D3.
 */
static int test_boot_put_disabled_reason ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], mzf_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/dis.dsk", s_tmpdir );
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s/dis.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }
    create_test_boot_mzf ( mzf_path, 256 );
    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    static st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );

    TEST_ASSERT_NULL ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_PUT_BOTTOM, false ) );
    TEST_ASSERT_NULL ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_PUT_NORMAL, false ) );
    TEST_ASSERT_NULL ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_PUT_OVER, false ) );
    TEST_ASSERT_EQ_STR ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_GET, false ), "No valid bootstrap." );
    TEST_ASSERT_EQ_STR ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_RENAME, false ), "No valid bootstrap." );
    TEST_ASSERT_EQ_STR ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_SET, false ), "No valid bootstrap." );
    TEST_ASSERT_EQ_STR ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_CLEAR, false ), "No valid bootstrap." );

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, mzf_path, &err ),
                         MZDSK_RES_OK );
    for ( int op = PANEL_BOOT_OP_PUT_BOTTOM; op <= PANEL_BOOT_OP_PUT_OVER; op++ ) {
        TEST_ASSERT_EQ_STR ( panel_boot_op_disabled_reason ( &data, (en_PANEL_BOOT_OP) op, false ),
                             "Clear the current bootstrap first." );
    }
    TEST_ASSERT_NULL ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_GET, false ) );
    TEST_ASSERT_NULL ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_CLEAR, false ) );

    /* busy: vše zakázané textem D3 */
    for ( int op = PANEL_BOOT_OP_GET; op <= PANEL_BOOT_OP_SET; op++ ) {
        TEST_ASSERT_EQ_STR ( panel_boot_op_disabled_reason ( &data, (en_PANEL_BOOT_OP) op, true ),
                             "Not available while the disk is being defragmented." );
    }
    mzdsk_disc_close ( &disc );
    remove ( mzf_path ); remove ( dsk_path ); rmdir ( s_tmpdir );

    /* CP/M SD: po Clear Put Bottom povolené, Normal a Over jen na plném FSMZ */
    static st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    TEST_ASSERT_EQ_INT ( fx_open ( &fx, FX_CPM_SD ), 0 );
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &fx.disc, &fx.detect );
    memset ( &err, 0, sizeof ( err ) );
    if ( data.iplpro_valid ) {
        TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &fx.disc, &fx.detect, PANEL_BOOT_OP_CLEAR, NULL, &err ),
                             MZDSK_RES_OK );
    }
    TEST_ASSERT ( !data.iplpro_valid, "CP/M without bootstrap" );
    TEST_ASSERT_NULL ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_PUT_BOTTOM, false ) );
    TEST_ASSERT_EQ_STR ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_PUT_NORMAL, false ),
                         "Needs a full FSMZ disk." );
    TEST_ASSERT_EQ_STR ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_PUT_OVER, false ),
                         "Needs a full FSMZ disk." );
    for ( int op = PANEL_BOOT_OP_GET; op <= PANEL_BOOT_OP_SET; op++ ) {
        TEST_ASSERT_NOT_NULL ( panel_boot_op_disabled_reason ( &data, (en_PANEL_BOOT_OP) op, true ) );
    }
    fx_close ( &fx );
    return 0;
}


/**
 * @brief Put Bottom s MZF větším než max_bottom_blocks otevře chybový modál a disk nezmění.
 */
static int test_boot_run_put_bottom_too_large_opens_error ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], mzf_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/big2.dsk", s_tmpdir );
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s/big2.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }
    /* 16 bloků, Mini režim dovolí 14 */
    create_test_boot_mzf ( mzf_path, 4096 );
    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.max_bottom_blocks, 14 );

    uint8_t before[4096], after[4096];
    TEST_ASSERT_EQ_INT ( fsmz_read_blocks ( &disc, 0, sizeof ( before ), before ), MZDSK_RES_OK );

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    en_MZDSK_RES res = panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, mzf_path, &err );
    TEST_ASSERT ( res != MZDSK_RES_OK, "too large bootstrap fails" );
    TEST_ASSERT ( err.open, "error modal open" );
    TEST_ASSERT_NOT_NULL ( err.title_msgid );
    TEST_ASSERT_EQ_STR ( err.title_msgid, "Put bootstrap failed" );
    TEST_ASSERT ( err.reason_msgid != NULL || err.reason_text[0] != '\0', "reason present" );
    TEST_ASSERT_EQ_STR ( err.file, mzf_path );

    TEST_ASSERT_EQ_INT ( fsmz_read_blocks ( &disc, 0, sizeof ( after ), after ), MZDSK_RES_OK );
    TEST_ASSERT ( memcmp ( before, after, sizeof ( before ) ) == 0, "disk unchanged" );
    TEST_ASSERT_EQ_INT ( data.iplpro_valid, 0 );

    mzdsk_disc_close ( &disc );
    remove ( mzf_path ); remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Get do neexistujícího adresáře otevře chybový modál s důvodem z mzdisk_dlg_res_reason().
 *
 * Zakázaná operace (Get bez platné IPLPRO) také otevře modál, s textem důvodu zákazu.
 */
static int test_boot_run_io_error_opens_error ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], mzf_path[512], bad_path[600];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/io.dsk", s_tmpdir );
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s/io.mzf", s_tmpdir );
    snprintf ( bad_path, sizeof ( bad_path ), "%s/nope/x.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }
    create_test_boot_mzf ( mzf_path, 256 );
    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );

    /* zakázaná operace: Get bez bootstrapu */
    TEST_ASSERT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_GET, bad_path, &err ) != MZDSK_RES_OK,
                  "disabled Get fails" );
    TEST_ASSERT ( err.open, "error modal for disabled op" );
    TEST_ASSERT_EQ_STR ( err.title_msgid, "Get bootstrap failed" );
    TEST_ASSERT_EQ_STR ( err.reason_text, "No valid bootstrap." );
    mzdisk_dlg_error_clear ( &err );

    TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, mzf_path, &err ),
                         MZDSK_RES_OK );
    TEST_ASSERT ( !err.open, "no error after put" );

    en_MZDSK_RES res = panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_GET, bad_path, &err );
    TEST_ASSERT ( res != MZDSK_RES_OK, "Get into missing directory fails" );
    TEST_ASSERT ( err.open, "error modal open" );
    TEST_ASSERT_EQ_STR ( err.title_msgid, "Get bootstrap failed" );
    TEST_ASSERT ( err.reason_msgid == mzdisk_dlg_res_reason ( res ), "reason from mzdisk_dlg_res_reason" );
    TEST_ASSERT_EQ_STR ( err.file, bad_path );

    mzdsk_disc_close ( &disc );
    remove ( mzf_path ); remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Rename a Set přes panel_boot_run mění IPLPRO; Set s typem 0 otevře "Set header failed". */
static int test_boot_run_rename_set ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], mzf_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/rs.dsk", s_tmpdir );
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s/rs.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }
    create_test_boot_mzf ( mzf_path, 256 );
    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );
    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, mzf_path, &err ),
                         MZDSK_RES_OK );

    /* Rename: modál předvyplní jméno, run zapíše nové */
    panel_boot_begin_rename ( &data );
    TEST_ASSERT ( data.ui.show_rename, "rename modal requested" );
    TEST_ASSERT_EQ_STR ( data.ui.rename_buf, data.name );
    snprintf ( data.ui.rename_buf, sizeof ( data.ui.rename_buf ), "%s", "NEWBOOT" );
    TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_RENAME, NULL, &err ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( data.name, "NEWBOOT" );

    /* Set: modál předvyplní hodnoty z hlavičky */
    panel_boot_begin_set ( &data );
    TEST_ASSERT ( data.ui.show_set, "set modal requested" );
    TEST_ASSERT_EQ_INT ( data.ui.set_fstrt, 0x1200 );
    data.ui.set_fstrt = 0x2000;
    data.ui.set_fexec = 0x2010;
    TEST_ASSERT_EQ_INT ( panel_boot_run ( &data, &disc, &detect, PANEL_BOOT_OP_SET, NULL, &err ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( data.fstrt, 0x2000 );
    TEST_ASSERT_EQ_INT ( data.fexec, 0x2010 );
    TEST_ASSERT ( !err.open, "no error so far" );

    TEST_ASSERT_EQ_INT ( data.ftype, 0x03 );

    /* navržené jméno pro Get */
    panel_boot_begin_get ( &data );
    TEST_ASSERT_EQ_STR ( data.ui.suggested_name, "NEWBOOT.mzf" );

    mzdsk_disc_close ( &disc );
    remove ( mzf_path ); remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief panel_boot_load zachová stav ovládání (zaškrtávátko, otevřený modál a jeho vstup). */
static int test_boot_reload_keeps_ui_state ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/ui.dsk", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }
    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );
    TEST_ASSERT ( data.ui.preserve_fsmz, "default Mini mode" );

    panel_boot_set_preserve ( &data, &disc, false );
    data.ui.show_rename = true;
    snprintf ( data.ui.rename_buf, sizeof ( data.ui.rename_buf ), "%s", "ABC" );
    data.ui.show_set = true;
    data.ui.set_fstrt = 0x1234;

    panel_boot_load ( &data, &disc, &detect );
    TEST_ASSERT ( !data.ui.preserve_fsmz, "unchecked box survives reload" );
    TEST_ASSERT ( data.ui.show_rename, "rename modal survives reload" );
    TEST_ASSERT_EQ_STR ( data.ui.rename_buf, "ABC" );
    TEST_ASSERT ( data.ui.show_set, "set modal survives reload" );
    TEST_ASSERT_EQ_INT ( data.ui.set_fstrt, 0x1234 );
    /* Max bottom blocks odpovídá zachovanému zaškrtávátku */
    TEST_ASSERT_EQ_INT ( data.max_bottom_blocks, 160 * 16 - 1 );

    mzdsk_disc_close ( &disc );
    remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief panel_boot_set_preserve přepočítá Max bottom blocks (Mini 14, jinak celý disk bez bloku 0). */
static int test_boot_preserve_recalc ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/pr.dsk", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }
    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );

    st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );
    TEST_ASSERT_EQ_INT ( data.max_bottom_blocks, 14 );
    panel_boot_set_preserve ( &data, &disc, false );
    TEST_ASSERT_EQ_INT ( data.max_bottom_blocks, 160 * 16 - 1 );
    panel_boot_set_preserve ( &data, &disc, true );
    TEST_ASSERT_EQ_INT ( data.max_bottom_blocks, 14 );

    mzdsk_disc_close ( &disc );
    remove ( dsk_path ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Popisky karet z jedné funkce: FSMZ IPLPRO + DINFO ("Last block") + Max bottom blocks; CP/M SYSTEM TRACKS bez DINFO.
 */
static int test_boot_card_labels_shared_column ( void )
{
    static st_FX fx;
    static st_PANEL_BOOT_DATA data;
    const char *labels[PANEL_BOOT_MAX_CARD_LABELS];

    memset ( &fx, 0, sizeof ( fx ) );
    TEST_ASSERT_EQ_INT ( fx_open ( &fx, FX_FSMZ ), 0 );
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &fx.disc, &fx.detect );
    int n = panel_boot_card_labels ( &data, labels, PANEL_BOOT_MAX_CARD_LABELS );
    fx_close ( &fx );
    TEST_ASSERT ( n > 0 && n <= PANEL_BOOT_MAX_CARD_LABELS, "label count" );
    static const char *const fsmz_has[] = {
        "Name", "Name encoding", "File type", "Size", "Start address", "Exec address", "Start block",
        "Block count", "Block range", "Bootstrap type", "Volume", "File area start", "Used blocks",
        "Last block", "Max bottom blocks"
    };
    for ( size_t i = 0; i < sizeof ( fsmz_has ) / sizeof ( fsmz_has[0] ); i++ ) {
        TEST_ASSERT ( has_label ( labels, n, fsmz_has[i] ), fsmz_has[i] );
    }
    TEST_ASSERT ( !has_label ( labels, n, "Total blocks" ), "no Total blocks (K21)" );
    TEST_ASSERT ( !has_label ( labels, n, "Reserved tracks" ), "FSMZ without SYSTEM TRACKS" );

    memset ( &fx, 0, sizeof ( fx ) );
    TEST_ASSERT_EQ_INT ( fx_open ( &fx, FX_CPM_SD ), 0 );
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &fx.disc, &fx.detect );
    n = panel_boot_card_labels ( &data, labels, PANEL_BOOT_MAX_CARD_LABELS );
    fx_close ( &fx );
    static const char *const cpm_has[] = {
        "Name", "Bootstrap type", "Reserved tracks", "System tracks", "Abs. track range", "Total size",
        "Content", "Max bottom blocks"
    };
    for ( size_t i = 0; i < sizeof ( cpm_has ) / sizeof ( cpm_has[0] ); i++ ) {
        TEST_ASSERT ( has_label ( labels, n, cpm_has[i] ), cpm_has[i] );
    }
    TEST_ASSERT ( !has_label ( labels, n, "Volume" ), "CP/M without DINFO (N12)" );
    TEST_ASSERT ( !has_label ( labels, n, "Last block" ), "CP/M without DINFO" );

    /* omezení výstupu */
    TEST_ASSERT_EQ_INT ( panel_boot_card_labels ( &data, labels, 2 ), 2 );
    TEST_ASSERT_EQ_INT ( panel_boot_card_labels ( NULL, labels, PANEL_BOOT_MAX_CARD_LABELS ), 0 );
    return 0;
}


/* === Spuštění === */


/**
 * @brief Plán lišty: zkracování Set, Rename, Get a Put v jednom řádku, pak zalomení Rename, Set a Clear.
 */
static int test_boot_toolbar_plan ( void )
{
    st_PANEL_BOOT_TB_WIDTHS w;
    memset ( &w, 0, sizeof ( w ) );
    w.get_put_w = 160.0f;
    w.edit_w = 250.0f;
    w.join_w = 17.0f;
    w.save_set = 40.0f;
    w.save_rename = 60.0f;
    w.save_get_put = 70.0f;

    /* celá lišta 427 px */
    st_PANEL_BOOT_TB_PLAN p = panel_boot_toolbar_plan ( 500.0f, &w );
    TEST_ASSERT_EQ_INT ( p.level, 0 );
    TEST_ASSERT ( !p.wrap && !p.icon_set && !p.icon_rename && !p.icons_get_put, "full toolbar" );

    p = panel_boot_toolbar_plan ( 400.0f, &w );
    TEST_ASSERT_EQ_INT ( p.level, 1 );
    TEST_ASSERT ( !p.wrap && p.icon_set && !p.icon_rename, "Set first" );

    p = panel_boot_toolbar_plan ( 330.0f, &w );
    TEST_ASSERT_EQ_INT ( p.level, 2 );
    TEST_ASSERT ( !p.wrap && p.icon_set && p.icon_rename && !p.icons_get_put, "then Rename" );

    p = panel_boot_toolbar_plan ( 300.0f, &w );
    TEST_ASSERT_EQ_INT ( p.level, 3 );
    TEST_ASSERT ( !p.wrap && p.icons_get_put, "all steps still in one row" );

    /* 257 px po všech krocích se nevejde: zalomení, každý řádek jen své kroky */
    p = panel_boot_toolbar_plan ( 200.0f, &w );
    TEST_ASSERT ( p.wrap, "wrapped" );
    TEST_ASSERT_EQ_INT ( p.level, 3 );
    TEST_ASSERT ( !p.icons_get_put, "row 1 (160 px) fits with labels" );
    TEST_ASSERT ( p.icon_set && p.icon_rename, "row 2 shortened" );

    p = panel_boot_toolbar_plan ( 120.0f, &w );
    TEST_ASSERT ( p.wrap && p.icons_get_put && p.icon_set && p.icon_rename, "both rows shortened" );

    p = panel_boot_toolbar_plan ( 100.0f, NULL );
    TEST_ASSERT ( p.level == 0 && !p.wrap, "NULL widths" );
    return 0;
}


/**
 * @brief Výstup zápisu panel_boot_run_ex(): chyba před prvním zápisem false, chyba po začátku zápisu true.
 *
 * Put Over na plném FSMZ 40 stop x 2 strany (1280 bloků) zapisuje tělo
 * od bloku 2048 (za bitmapou DINFO): zápis začne a selže.
 */
static int test_boot_run_disk_written ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk_path[512], dsk2_path[512], mzf_path[512], big_path[512], out_path[512];
    snprintf ( dsk_path, sizeof ( dsk_path ), "%s/wr.dsk", s_tmpdir );
    snprintf ( dsk2_path, sizeof ( dsk2_path ), "%s/wr40.dsk", s_tmpdir );
    snprintf ( mzf_path, sizeof ( mzf_path ), "%s/wr.mzf", s_tmpdir );
    snprintf ( big_path, sizeof ( big_path ), "%s/wrbig.mzf", s_tmpdir );
    snprintf ( out_path, sizeof ( out_path ), "%s/wrout.mzf", s_tmpdir );

    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dsk_path ) != EXIT_SUCCESS ) {
        remove ( dsk_path ); rmdir ( s_tmpdir );
        TEST_FAIL ( "create disc" );
    }
    create_test_boot_mzf ( mzf_path, 256 );
    create_test_boot_mzf ( big_path, 4096 );
    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );
    static st_PANEL_BOOT_DATA data;
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &disc, &detect );
    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    bool wr = true;

    /* zakázaná operace (Clear bez bootstrapu): bez I/O */
    TEST_ASSERT ( panel_boot_run_ex ( &data, &disc, &detect, PANEL_BOOT_OP_CLEAR, NULL, &err, &wr ) != MZDSK_RES_OK,
                  "disabled clear fails" );
    TEST_ASSERT ( !wr, "disabled: nothing written" );
    mzdisk_dlg_error_clear ( &err );

    /* validace před zápisem: příliš velký bottom bootstrap */
    wr = true;
    TEST_ASSERT ( panel_boot_run_ex ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, big_path, &err, &wr )
                  != MZDSK_RES_OK, "too large fails" );
    TEST_ASSERT ( !wr, "too large: nothing written" );
    mzdisk_dlg_error_clear ( &err );

    /* úspěšný Put zapisuje */
    TEST_ASSERT_EQ_INT ( panel_boot_run_ex ( &data, &disc, &detect, PANEL_BOOT_OP_PUT_BOTTOM, mzf_path, &err, &wr ),
                         MZDSK_RES_OK );
    TEST_ASSERT ( wr, "put: written" );

    /* Get nezapisuje na disk */
    TEST_ASSERT_EQ_INT ( panel_boot_run_ex ( &data, &disc, &detect, PANEL_BOOT_OP_GET, out_path, &err, &wr ),
                         MZDSK_RES_OK );
    TEST_ASSERT ( !wr, "get: disk not written" );

    /* Rename a Clear se zapisují */
    panel_boot_begin_rename ( &data );
    TEST_ASSERT_EQ_INT ( panel_boot_run_ex ( &data, &disc, &detect, PANEL_BOOT_OP_RENAME, NULL, &err, &wr ),
                         MZDSK_RES_OK );
    TEST_ASSERT ( wr, "rename: written" );
    TEST_ASSERT_EQ_INT ( panel_boot_run_ex ( &data, &disc, &detect, PANEL_BOOT_OP_CLEAR, NULL, &err, &wr ),
                         MZDSK_RES_OK );
    TEST_ASSERT ( wr, "clear: written" );
    mzdsk_disc_close ( &disc );

    /* chyba až po začátku zápisu: Put Over za konec malého disku */
    st_MZDSK_DISC small;
    if ( create_fsmz_disc_tracks ( &small, dsk2_path, 40 ) != EXIT_SUCCESS ) TEST_FAIL ( "create small disc" );
    mzdsk_detect_filesystem ( &small, &detect );
    memset ( &data, 0, sizeof ( data ) );
    panel_boot_load ( &data, &small, &detect );
    TEST_ASSERT ( data.is_full_fsmz, "40-track disk is full FSMZ" );
    TEST_ASSERT ( panel_boot_op_disabled_reason ( &data, PANEL_BOOT_OP_PUT_OVER, false ) == NULL, "Over allowed" );
    wr = false;
    TEST_ASSERT ( panel_boot_run_ex ( &data, &small, &detect, PANEL_BOOT_OP_PUT_OVER, mzf_path, &err, &wr )
                  != MZDSK_RES_OK, "over beyond the disk fails" );
    TEST_ASSERT ( err.open, "error modal" );
    TEST_ASSERT ( wr, "write started: disk may have changed" );
    mzdsk_disc_close ( &small );

    remove ( mzf_path ); remove ( big_path ); remove ( out_path );
    remove ( dsk_path ); remove ( dsk2_path ); rmdir ( s_tmpdir );
    return 0;
}

int main ( void )
{
    memory_driver_init();
    TEST_INIT();

    RUN_TEST ( test_boot_load_empty );
    RUN_TEST ( test_boot_put_bottom_load );
    RUN_TEST ( test_boot_put_metadata );
    RUN_TEST ( test_boot_clear );
    RUN_TEST ( test_boot_dinfo );
    RUN_TEST ( test_boot_too_large );
    RUN_TEST ( test_boot_get_bootstrap_export );
    RUN_TEST ( test_boot_cpm_system_tracks );
    RUN_TEST ( test_boot_pcpm80_no_system_tracks );
    RUN_TEST ( test_boot_classify );
    RUN_TEST ( test_boot_put_disabled_reason );
    RUN_TEST ( test_boot_run_put_bottom_too_large_opens_error );
    RUN_TEST ( test_boot_run_io_error_opens_error );
    RUN_TEST ( test_boot_run_rename_set );
    RUN_TEST ( test_boot_reload_keeps_ui_state );
    RUN_TEST ( test_boot_preserve_recalc );
    RUN_TEST ( test_boot_card_labels_shared_column );
    RUN_TEST ( test_boot_toolbar_plan );
    RUN_TEST ( test_boot_run_disk_written );

    TEST_SUMMARY();
}
