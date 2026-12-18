/**
 * @file test_panel_raw_io.c
 * @brief Testy GUI panelu pro surový sektorový/blokový I/O.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "test_framework.h"

#include "panels/panel_raw_io.h"
#include "panels/panel_hexdump.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "gui/fx_disk.h"


static char s_tmpdir[256];
static int setup_tmpdir ( void ) {
    return test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "rio" ) != NULL ? 0 : -1;
}

static int create_fsmz_disc ( st_MZDSK_DISC *disc, const char *path )
{
    st_HANDLER h = {0};
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( mzdsk_tools_format_basic ( &h, 40, 1 ) != EXIT_SUCCESS ) {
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


/** @brief Inicializace datového modelu. */
static int test_raw_io_init ( void )
{
    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    TEST_ASSERT_EQ_INT ( data.is_open, 0 );
    return 0;
}

/** @brief Export sektorů -> import -> data zachována. */
static int test_raw_io_get_put_roundtrip ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof ( dp ), "%s/rio.dsk", s_tmpdir );
    snprintf ( fp, sizeof ( fp ), "%s/sector.bin", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove ( dp ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc" ); }

    /* zapsat marker do sektoru T0/S1 */
    uint8_t marker[256];
    memset ( marker, 0xAB, sizeof ( marker ) );
    dsk_write_sector ( disc.handler, 0, 1, marker );

    /* get: export T0/S1 */
    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    data.addr_mode = HEXDUMP_ADDR_TRACK_SECTOR;
    data.start_track = 0;
    data.start_sector = 1;
    data.sector_count = 1;
    strncpy ( data.filepath, fp, sizeof ( data.filepath ) - 1 );

    en_MZDSK_RES res = panel_raw_io_execute_get ( &data, &disc );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    /* přepsat sektor nulami */
    uint8_t zeros[256];
    memset ( zeros, 0x00, sizeof ( zeros ) );
    dsk_write_sector ( disc.handler, 0, 1, zeros );

    /* put: importovat zpět */
    res = panel_raw_io_execute_put ( &data, &disc );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    /* ověřit, že data jsou zpět */
    uint8_t readback[256];
    dsk_read_sector ( disc.handler, 0, 1, readback );
    TEST_ASSERT_EQ_MEM ( readback, marker, sizeof ( marker ) );

    mzdsk_disc_close ( &disc );
    remove ( fp ); remove ( dp ); rmdir ( s_tmpdir );
    return 0;
}

/**
 * @brief Put s put_whole_file=true zapíše celý soubor bez ohledu na
 *        sector_count / byte_count.
 *
 * Regrese: UI checkbox "Whole file" je defaultně zapnutý, což musí
 * i v C vrstvě override sector_count (malá hodnota, třeba 1) tak, aby
 * se zapsal celý soubor.
 */
static int test_raw_io_put_whole_file ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof ( dp ), "%s/rio_wf.dsk", s_tmpdir );
    snprintf ( fp, sizeof ( fp ), "%s/whole.bin", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove ( dp ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc" ); }

    /* Připravit soubor velikosti 3 FSMZ sektorů (256*3 = 768 B).
       Každý sektor vyplníme jiným markerem, ať poznáme pozici. */
    uint8_t file_data[768];
    for ( int s = 0; s < 3; s++ ) {
        memset ( file_data + s * 256, (uint8_t) ( 0x10 + s ), 256 );
    }
    FILE *fw = fopen ( fp, "wb" );
    TEST_ASSERT ( fw != NULL, "create test file" );
    fwrite ( file_data, 1, sizeof ( file_data ), fw );
    fclose ( fw );

    /* put s whole_file=true a sector_count=1 (schválně podhodnocený) */
    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );  /* default put_whole_file = true */
    TEST_ASSERT_EQ_INT ( data.put_whole_file, 1 );
    data.addr_mode = HEXDUMP_ADDR_TRACK_SECTOR;
    data.start_track = 0;
    data.start_sector = 1;
    data.sector_count = 1;  /* override přes put_whole_file */
    data.byte_count = 0;
    strncpy ( data.filepath, fp, sizeof ( data.filepath ) - 1 );

    en_MZDSK_RES res = panel_raw_io_execute_put ( &data, &disc );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    /* Ověřit, že všechny 3 sektory obsahují odpovídající markery. */
    uint8_t rb[256];
    dsk_read_sector ( disc.handler, 0, 1, rb );
    TEST_ASSERT_EQ_INT ( rb[0], 0x10 );
    dsk_read_sector ( disc.handler, 0, 2, rb );
    TEST_ASSERT_EQ_INT ( rb[0], 0x11 );
    dsk_read_sector ( disc.handler, 0, 3, rb );
    TEST_ASSERT_EQ_INT ( rb[0], 0x12 );

    mzdsk_disc_close ( &disc );
    remove ( fp ); remove ( dp ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Zpráva o úspěchu Get a Put má plurál podle počtu bajtů (ngettext, D6).
 *
 * Bez překladu (locale "C") vrací ngettext anglický tvar podle počtu:
 * 1 bajt "Exported 1 byte to file", 512 bajtů "Exported 512 bytes to file",
 * Put obdobně "Imported". Rozsah se omezí Byte count (1) nebo dvěma
 * sektory FSMZ po 256 B (512); Put bez režimu Whole file.
 */
static int test_raw_io_export_plural ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof ( dp ), "%s/rio_pl.dsk", s_tmpdir );
    snprintf ( fp, sizeof ( fp ), "%s/plural.bin", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove ( dp ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc" ); }

    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    data.addr_mode = HEXDUMP_ADDR_TRACK_SECTOR;
    data.start_track = 0;
    data.start_sector = 1;
    data.put_whole_file = false;
    strncpy ( data.filepath, fp, sizeof ( data.filepath ) - 1 );

    /* 1 bajt: jednotné číslo */
    data.sector_count = 1;
    data.byte_count = 1;
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get ( &data, &disc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( data.success_msg, "Exported 1 byte to file" );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_put ( &data, &disc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( data.success_msg, "Imported 1 byte from file" );

    /* 512 bajtů (dva sektory po 256 B): množné číslo */
    data.sector_count = 2;
    data.byte_count = 0;
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get ( &data, &disc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( data.success_msg, "Exported 512 bytes to file" );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_put ( &data, &disc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( data.success_msg, "Imported 512 bytes from file" );

    mzdsk_disc_close ( &disc );
    remove ( fp ); remove ( dp ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Open from hexdump context. */
static int test_raw_io_open_from_hexdump ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512]; snprintf ( dp, sizeof ( dp ), "%s/rioh.dsk", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove ( dp ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc" ); }

    st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &disc );

    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    panel_raw_io_open_from_hexdump ( &data, &hd, RAW_IO_ACTION_GET );

    TEST_ASSERT_EQ_INT ( data.is_open, 1 );
    TEST_ASSERT_EQ_INT ( data.action, RAW_IO_ACTION_GET );
    /* otevření vnutí polohu okna na PANEL_RAW_IO_RECENTER_FRAMES snímků (K20) */
    TEST_ASSERT_EQ_INT ( data.recenter_frames, PANEL_RAW_IO_RECENTER_FRAMES );

    mzdsk_disc_close ( &disc );
    remove ( dp ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Raw I/O z Hexdumpu s předvolbou CP/M Blocks na P-CP/M80 10x512 jde sektor po sektoru knihovnou.
 *
 * Bloky 2 a 3: blok 2 = abs. 3 ID 9, 10 a abs. 2 ID 11, 12; blok 3 = abs. 2 ID 13-16
 * (bug 2026-12-14-005). Put zapíše tatáž místa.
 */
static int test_raw_io_cpm_blocks_pcpm80_10 ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_PCPM80_10 ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    uint8_t sec[512];
    for ( int id = 1; id <= 10; id++ ) {
        memset ( sec, id, sizeof ( sec ) );
        TEST_ASSERT_EQ_INT ( dsk_write_sector ( fx.disc.handler, 3, (uint8_t) id, sec ), EXIT_SUCCESS );
    }
    for ( int id = 11; id <= 20; id++ ) {
        memset ( sec, 0x40 + id, sizeof ( sec ) );
        TEST_ASSERT_EQ_INT ( dsk_write_sector ( fx.disc.handler, 2, (uint8_t) id, sec ), EXIT_SUCCESS );
    }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_HEXDUMP_BLOCK_CONFIG saved = hd.block_config;
    panel_hexdump_preset_cpm ( &hd, &fx.detect.cpm_dpb );
    st_HEXDUMP_BLOCK_CONFIG cfg = hd.block_config;
    hd.block_config = saved;
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "config" );
    hd.addr_mode = HEXDUMP_ADDR_BLOCK;
    hd.block = 2;

    static st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    panel_raw_io_open_from_hexdump ( &data, &hd, RAW_IO_ACTION_GET );
    TEST_ASSERT ( data.block_config.cpm_map, "mapping copied" );
    data.block_count = 2;
    char fp[600];
    snprintf ( fp, sizeof ( fp ), "%s/blk.bin", fx.dir );
    strncpy ( data.filepath, fp, sizeof ( data.filepath ) - 1 );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get ( &data, &fx.disc ), MZDSK_RES_OK );

    FILE *f = fopen ( fp, "rb" );
    TEST_ASSERT_NOT_NULL ( f );
    static uint8_t buf[2 * 2048];
    const size_t n = fread ( buf, 1, sizeof ( buf ), f );
    fclose ( f );
    TEST_ASSERT_EQ_INT ( (int) n, 2 * 2048 );
    static const int expect[8] = { 9, 10, 0x40 + 11, 0x40 + 12, 0x40 + 13, 0x40 + 14, 0x40 + 15, 0x40 + 16 };
    for ( int i = 0; i < 8; i++ ) TEST_ASSERT_EQ_INT ( buf[i * 512], expect[i] );

    /* Put zpět po vymazání: tatáž místa */
    memset ( sec, 0, sizeof ( sec ) );
    TEST_ASSERT_EQ_INT ( dsk_write_sector ( fx.disc.handler, 2, 12, sec ), EXIT_SUCCESS );
    data.action = RAW_IO_ACTION_PUT;
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_put ( &data, &fx.disc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 2, 12, sec ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( sec[0], 0x40 + 12 );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 2, 17, sec ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( sec[0], 0x40 + 17 );   /* za koncem přenosu beze změny */

    remove ( fp );
    fx_close ( &fx );
    return 0;
}


/**
 * @brief Raw I/O z Hexdumpu s předvolbou CP/M Blocks na P-CP/M80 jde po blocích v pořadí stop knihovny.
 *
 * Bloky 78 až 80: blok 78 a 79 = abs. 79 sektory 1-8, blok 80 = abs. 77 sektory 1-4
 * (strana 1 pozpátku), ne lineárně abs. 80 (mimo disk). Put stejných bloků zapíše tatáž místa.
 * Ruční změna počátku v Raw I/O mapování knihovnou vypne (panel_raw_io_block_config_edited()).
 */
static int test_raw_io_cpm_blocks_pcpm80 ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_PCPM80 ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    /* každý sektor dostane značku podle polohy */
    uint8_t sec[512];
    for ( int t = 77; t <= 79; t++ ) {
        for ( int id = 1; id <= 8; id++ ) {
            memset ( sec, (int) ( ( t - 77 ) * 16 + id ), sizeof ( sec ) );
            TEST_ASSERT_EQ_INT ( dsk_write_sector ( fx.disc.handler, (uint8_t) t, (uint8_t) id, sec ), EXIT_SUCCESS );
        }
    }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_HEXDUMP_BLOCK_CONFIG saved = hd.block_config;
    panel_hexdump_preset_cpm ( &hd, &fx.detect.cpm_dpb );
    st_HEXDUMP_BLOCK_CONFIG cfg = hd.block_config;
    hd.block_config = saved;
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "config" );
    hd.addr_mode = HEXDUMP_ADDR_BLOCK;
    hd.block = 78;

    static st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    panel_raw_io_open_from_hexdump ( &data, &hd, RAW_IO_ACTION_GET );
    TEST_ASSERT ( data.block_config.cpm_map, "mapping copied" );
    data.block_count = 3;
    char fp[600];
    snprintf ( fp, sizeof ( fp ), "%s/blk.bin", fx.dir );
    strncpy ( data.filepath, fp, sizeof ( data.filepath ) - 1 );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get ( &data, &fx.disc ), MZDSK_RES_OK );

    FILE *f = fopen ( fp, "rb" );
    TEST_ASSERT_NOT_NULL ( f );
    static uint8_t buf[3 * 2048];
    const size_t n = fread ( buf, 1, sizeof ( buf ), f );
    fclose ( f );
    TEST_ASSERT_EQ_INT ( (int) n, 3 * 2048 );
    for ( int i = 0; i < 8; i++ ) TEST_ASSERT_EQ_INT ( buf[i * 512], 32 + i + 1 );   /* abs 79, S1-8 */
    for ( int i = 0; i < 4; i++ ) TEST_ASSERT_EQ_INT ( buf[4096 + i * 512], i + 1 ); /* abs 77, S1-4 */

    /* Put zpět po vymazání: tatáž místa */
    memset ( sec, 0, sizeof ( sec ) );
    TEST_ASSERT_EQ_INT ( dsk_write_sector ( fx.disc.handler, 77, 2, sec ), EXIT_SUCCESS );
    data.action = RAW_IO_ACTION_PUT;
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_put ( &data, &fx.disc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 77, 2, sec ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( sec[0], 2 );

    /* ruční změna počátku: generické lineární adresování */
    data.block_config.origin_track = 4;
    panel_raw_io_block_config_edited ( &data );
    TEST_ASSERT ( !data.block_config.cpm_map, "manual origin drops mapping" );

    remove ( fp );
    fx_close ( &fx );
    return 0;
}


/** @brief Get do souboru otevřeného v okně se odmítne a soubor se nezmění; jinak jako obyčejný Get (bug 2026-12-17-003). */
static int test_raw_io_get_open_target_refused ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof ( dp ), "%s/rio.dsk", s_tmpdir );
    snprintf ( fp, sizeof ( fp ), "%s/open.dsk", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove ( dp ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc" ); }
    FILE *f = fopen ( fp, "wb" );
    TEST_ASSERT_NOT_NULL ( f );
    fputs ( "OPEN", f );
    fclose ( f );

    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    data.action = RAW_IO_ACTION_GET;
    data.start_track = 0;
    data.start_sector = 1;
    data.sector_count = 1;
    data.show_success = true;
    snprintf ( data.filepath, sizeof ( data.filepath ), "%s", fp );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get_checked ( &data, &disc, MZDISK_TARGET_OPEN_ELSEWHERE ),
                         MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( data.show_error && !data.show_success, "error shown" );
    TEST_ASSERT_EQ_STR ( data.error_msg, "The file is open in another window." );
    char buf[8] = "";
    f = fopen ( fp, "rb" );
    TEST_ASSERT_NOT_NULL ( f );
    TEST_ASSERT_EQ_INT ( (int) fread ( buf, 1, sizeof ( buf ), f ), 4 );
    fclose ( f );
    TEST_ASSERT_EQ_STR ( buf, "OPEN" );

    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get_checked ( &data, &disc, MZDISK_TARGET_OK ), MZDSK_RES_OK );
    TEST_ASSERT ( data.show_success && !data.show_error, "written" );

    mzdsk_disc_close ( &disc ); remove ( fp ); remove ( dp ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Velikost souboru v bajtech; -1 = nejde otevřít. */
static long file_len ( const char *path )
{
    FILE *f = fopen ( path, "rb" );
    if ( !f ) return -1;
    fseek ( f, 0, SEEK_END );
    const long n = ftell ( f );
    fclose ( f );
    return n;
}


/**
 * @brief Get s offsetem 0 soubor nahradí celý, s větším do něj vloží data; na přepis se ptá jen jednou (bug 2026-12-17-022).
 */
static int test_raw_io_get_replaces_file ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof ( dp ), "%s/rio.dsk", s_tmpdir );
    snprintf ( fp, sizeof ( fp ), "%s/out.bin", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove ( dp ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc" ); }

    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    data.action = RAW_IO_ACTION_GET;
    data.start_track = 0;
    data.start_sector = 1;
    data.sector_count = 4;
    snprintf ( data.filepath, sizeof ( data.filepath ), "%s", fp );
    TEST_ASSERT ( !panel_raw_io_get_needs_confirm ( &data ), "no file yet" );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get ( &data, &disc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( (int) file_len ( fp ), 1024 );
    TEST_ASSERT ( panel_raw_io_get_needs_confirm ( &data ), "existing file" );

    data.sector_count = 1;
    data.file_offset = 256;
    TEST_ASSERT ( !panel_raw_io_get_needs_confirm ( &data ), "embedding does not ask" );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get ( &data, &disc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( (int) file_len ( fp ), 1024 );

    data.file_offset = 0;
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get ( &data, &disc ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( (int) file_len ( fp ), 256 );

    snprintf ( data.overwrite_ok, sizeof ( data.overwrite_ok ), "%s", fp );
    TEST_ASSERT ( !panel_raw_io_get_needs_confirm ( &data ), "already confirmed" );
    strncat ( data.filepath, "2", sizeof ( data.filepath ) - strlen ( data.filepath ) - 1 );
    TEST_ASSERT ( !panel_raw_io_get_needs_confirm ( &data ), "another path, no file" );

    mzdsk_disc_close ( &disc ); remove ( fp ); remove ( dp ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Get, který skončí chybou, existující soubor nezmění a nový nezaloží (bug 2026-12-17-022). */
static int test_raw_io_failed_get_keeps_file ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof ( dp ), "%s/rio.dsk", s_tmpdir );
    snprintf ( fp, sizeof ( fp ), "%s/out.bin", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove ( dp ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc" ); }

    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    data.action = RAW_IO_ACTION_GET;
    data.start_track = 0;
    data.start_sector = 1;
    data.sector_count = 100000;     /* za konec disku */
    snprintf ( data.filepath, sizeof ( data.filepath ), "%s", fp );
    TEST_ASSERT ( panel_raw_io_execute_get ( &data, &disc ) != MZDSK_RES_OK, "past the end" );
    TEST_ASSERT_EQ_INT ( (int) file_len ( fp ), -1 );

    FILE *f = fopen ( fp, "wb" );
    TEST_ASSERT_NOT_NULL ( f );
    fputs ( "keep", f );
    fclose ( f );
    TEST_ASSERT ( panel_raw_io_execute_get ( &data, &disc ) != MZDSK_RES_OK, "past the end" );
    TEST_ASSERT ( data.show_error, "error shown" );
    TEST_ASSERT_EQ_INT ( (int) file_len ( fp ), 4 );

    /* byte offset za koncem sektoru (FSMZ 256 B): není co zapsat, soubor se nesmí vyprázdnit */
    data.sector_count = 1;
    data.byte_offset = 400;
    TEST_ASSERT ( panel_raw_io_execute_get ( &data, &disc ) != MZDSK_RES_OK, "nothing to export" );
    TEST_ASSERT ( data.show_error && !data.show_success, "error shown" );
    TEST_ASSERT_EQ_INT ( (int) file_len ( fp ), 4 );

    /* offset od 65536 nesmí přetéct na začátek sektoru; Put s ním nic nezapíše a ohlásí chybu */
    data.byte_offset = 65536;
    TEST_ASSERT ( panel_raw_io_execute_get ( &data, &disc ) != MZDSK_RES_OK, "nothing to export" );
    TEST_ASSERT_EQ_INT ( (int) file_len ( fp ), 4 );
    uint8_t before[256], after[256];
    TEST_ASSERT_OK ( dsk_read_sector_sized ( disc.handler, 0, 1, before, 256 ) );
    data.action = RAW_IO_ACTION_PUT;
    data.put_whole_file = false;
    TEST_ASSERT ( panel_raw_io_execute_put ( &data, &disc ) != MZDSK_RES_OK, "nothing to import" );
    TEST_ASSERT ( data.show_error && !data.show_success, "error shown" );
    TEST_ASSERT_OK ( dsk_read_sector_sized ( disc.handler, 0, 1, after, 256 ) );
    TEST_ASSERT_EQ_MEM ( after, before, 256 );

    mzdsk_disc_close ( &disc ); remove ( fp ); remove ( dp ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Put s inverzí převede jen zapisovaná data, zbytek částečně zapsaného sektoru zůstane (bug 2026-12-17-023). */
static int test_raw_io_put_inverted_partial ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dp[512], fp[512];
    snprintf ( dp, sizeof ( dp ), "%s/rio.dsk", s_tmpdir );
    snprintf ( fp, sizeof ( fp ), "%s/in.bin", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, dp ) ) { remove ( dp ); rmdir ( s_tmpdir ); TEST_FAIL ( "disc" ); }
    uint8_t sec[256], want[256];
    for ( int i = 0; i < 256; i++ ) sec[i] = (uint8_t) i;
    TEST_ASSERT_OK ( dsk_write_sector_sized ( disc.handler, 3, 2, sec, 256 ) );
    memcpy ( want, sec, 256 );
    memset ( want + 10, (uint8_t) ~0x41, 5 );

    FILE *f = fopen ( fp, "wb" );
    TEST_ASSERT_NOT_NULL ( f );
    fputs ( "AAAAA", f );
    fclose ( f );
    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    data.action = RAW_IO_ACTION_PUT;
    data.start_track = 3;
    data.start_sector = 2;
    data.sector_count = 1;
    data.byte_offset = 10;
    data.byte_count = 5;
    data.invert = true;
    snprintf ( data.filepath, sizeof ( data.filepath ), "%s", fp );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_put ( &data, &disc ), MZDSK_RES_OK );
    TEST_ASSERT_OK ( dsk_read_sector_sized ( disc.handler, 3, 2, sec, 256 ) );
    TEST_ASSERT_EQ_MEM ( sec, want, 256 );

    mzdsk_disc_close ( &disc ); remove ( fp ); remove ( dp ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Put, který skončí chybou za koncem disku, nechá obraz beze změny; byte offset pokračuje do dalšího sektoru. */
static int test_raw_io_put_all_or_nothing ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char fp[512];
    snprintf ( fp, sizeof ( fp ), "%s/in.bin", s_tmpdir );
    FILE *f = fopen ( fp, "wb" );
    TEST_ASSERT_NOT_NULL ( f );
    for ( int i = 0; i < 1000; i++ ) fputc ( 'A', f );
    fclose ( f );

    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_FSMZ ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }
    st_HANDLER *h = fx.disc.handler;
    const uint32_t size = (uint32_t) h->spec.memspec.size;
    uint8_t *before = malloc ( size );
    TEST_ASSERT_NOT_NULL ( before );
    memcpy ( before, h->spec.memspec.ptr, size );

    st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    data.action = RAW_IO_ACTION_PUT;
    data.max_track = (uint16_t) ( fx.disc.tracks_rules->total_tracks - 1 );
    data.start_track = data.max_track;
    data.start_sector = 15;         /* do konce disku zbývají dva sektory po 256 B, soubor má 1000 B */
    data.put_whole_file = true;
    snprintf ( data.filepath, sizeof ( data.filepath ), "%s", fp );
    TEST_ASSERT ( panel_raw_io_execute_put ( &data, &fx.disc ) != MZDSK_RES_OK, "past the end" );
    TEST_ASSERT ( data.show_error, "error shown" );
    TEST_ASSERT_EQ_INT ( (int) h->spec.memspec.size, (int) size );
    TEST_ASSERT_EQ_MEM ( h->spec.memspec.ptr, before, size );

    /* offset 300 = bajt 44 druhého sektoru, první se nemění */
    uint8_t s1[256], s2[256], got[256];
    TEST_ASSERT_OK ( dsk_read_sector_sized ( h, 3, 1, s1, 256 ) );
    TEST_ASSERT_OK ( dsk_read_sector_sized ( h, 3, 2, s2, 256 ) );
    data.put_whole_file = false;
    data.start_track = 3;
    data.start_sector = 1;
    data.sector_count = 2;
    data.byte_offset = 300;
    data.byte_count = 5;
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_put ( &data, &fx.disc ), MZDSK_RES_OK );
    TEST_ASSERT_OK ( dsk_read_sector_sized ( h, 3, 1, got, 256 ) );
    TEST_ASSERT_EQ_MEM ( got, s1, 256 );
    memset ( s2 + 44, 'A', 5 );
    TEST_ASSERT_OK ( dsk_read_sector_sized ( h, 3, 2, got, 256 ) );
    TEST_ASSERT_EQ_MEM ( got, s2, 256 );

    free ( before );
    fx_close ( &fx );
    remove ( fp );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Hexdump i Raw I/O přenesou sektor v jeho vlastní velikosti, když má stopa sektory různé (bug 2026-12-17-013).
 */
static int test_raw_io_mixed_sector_sizes ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_PCPM80 ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    /* stopa 5: poslední dva sektory jsou 256 B (v souboru tak za nimi zůstane 512 B nevyužitých) */
    uint32_t off = 0;
    uint16_t ssize = 0;
    TEST_ASSERT_OK ( dsk_read_short_sector_info ( fx.disc.handler, NULL, NULL, 5, 1, &off, &ssize ) );
    st_DSK_TRACK_INFO trk;
    TEST_ASSERT_OK ( dsk_read_on_offset ( fx.disc.handler, off - sizeof ( trk ), &trk, sizeof ( trk ) ) );
    trk.sinfo[6].ssize = DSK_SECTOR_SIZE_256;
    trk.sinfo[7].ssize = DSK_SECTOR_SIZE_256;
    TEST_ASSERT_OK ( dsk_write_on_offset ( fx.disc.handler, off - sizeof ( trk ), &trk, sizeof ( trk ) ) );

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    hd.track = 5;
    hd.sector = trk.sinfo[0].sector;
    panel_hexdump_read_sector ( &hd, &fx.disc );
    TEST_ASSERT_EQ_INT ( hd.data_size, 512 );
    hd.sector = trk.sinfo[6].sector;
    panel_hexdump_read_sector ( &hd, &fx.disc );
    TEST_ASSERT_EQ_INT ( hd.data_size, 256 );

    /* Put 1 sektoru z delšího souboru zapíše 256 B a následující sektor nechá */
    char fp[600];
    snprintf ( fp, sizeof ( fp ), "%s/mix.bin", fx.dir );
    FILE *f = fopen ( fp, "wb" );
    TEST_ASSERT_NOT_NULL ( f );
    for ( int i = 0; i < 512; i++ ) fputc ( 0x5A, f );
    fclose ( f );
    static st_PANEL_RAW_IO_DATA data;
    panel_raw_io_init ( &data );
    panel_raw_io_open_from_hexdump ( &data, &hd, RAW_IO_ACTION_PUT );
    data.sector_count = 1;
    data.put_whole_file = false;
    strncpy ( data.filepath, fp, sizeof ( data.filepath ) - 1 );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_put ( &data, &fx.disc ), MZDSK_RES_OK );
    uint8_t buf[512];
    TEST_ASSERT_OK ( dsk_read_sector ( fx.disc.handler, 5, trk.sinfo[6].sector, buf ) );
    TEST_ASSERT_EQ_INT ( buf[255], 0x5A );
    TEST_ASSERT_OK ( dsk_read_sector ( fx.disc.handler, 5, trk.sinfo[7].sector, buf ) );
    TEST_ASSERT ( buf[0] != 0x5A, "next sector untouched" );

    /* Get téhož sektoru zapíše do nového souboru 256 B */
    data.action = RAW_IO_ACTION_GET;
    snprintf ( fp, sizeof ( fp ), "%s/mixget.bin", fx.dir );
    strncpy ( data.filepath, fp, sizeof ( data.filepath ) - 1 );
    TEST_ASSERT_EQ_INT ( panel_raw_io_execute_get ( &data, &fx.disc ), MZDSK_RES_OK );
    f = fopen ( fp, "rb" );
    TEST_ASSERT_NOT_NULL ( f );
    const size_t n = fread ( buf, 1, sizeof ( buf ), f );
    fclose ( f );
    TEST_ASSERT_EQ_INT ( (int) n, 256 );

    fx_close ( &fx );
    return 0;
}


int main ( void )
{
    memory_driver_init();
    TEST_INIT();
    RUN_TEST ( test_raw_io_init );
    RUN_TEST ( test_raw_io_get_put_roundtrip );
    RUN_TEST ( test_raw_io_put_whole_file );
    RUN_TEST ( test_raw_io_export_plural );
    RUN_TEST ( test_raw_io_open_from_hexdump );
    RUN_TEST ( test_raw_io_cpm_blocks_pcpm80 );
    RUN_TEST ( test_raw_io_cpm_blocks_pcpm80_10 );
    RUN_TEST ( test_raw_io_get_open_target_refused );
    RUN_TEST ( test_raw_io_get_replaces_file );
    RUN_TEST ( test_raw_io_failed_get_keeps_file );
    RUN_TEST ( test_raw_io_put_inverted_partial );
    RUN_TEST ( test_raw_io_put_all_or_nothing );
    RUN_TEST ( test_raw_io_mixed_sector_sizes );
    TEST_SUMMARY();
}
