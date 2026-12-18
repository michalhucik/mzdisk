/**
 * @file test_panel_hexdump.c
 * @brief Testy GUI hexdump vieweru/editoru.
 *
 * Testuje inicializaci, čtení sektorů, konverzi blok->track/sector,
 * editaci s undo a zápis dat, a model dávky D5: inspektor kurzoru
 * (File offset, hodnoty), Auto inverzi, navigaci PgUp a PgDn,
 * čekající akce modálu #41, klávesy editace a chybu zápisu, a dávky D6:
 * stráž Open a Reload (#41 s Write), přenačtení panelů s neuloženou
 * editací (i po Shrink), a opravy bugu 2026-12-13-002: stráž zavření disku
 * nebo okna a ukončení aplikace (#41 s Write, Cancel, chyba zápisu).
 * Obrazy disků vznikají v paměti (formátovací funkce mzdsk_tools nebo
 * popis geometrie dsk_tools), na refdata/ testy nezávisí.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "test_framework.h"

#include "panels/panel_hexdump.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "libs/dsk/dsk.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "gui/fx_disk.h"


static char s_tmpdir[256];
static int setup_tmpdir ( void ) {
    return test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "hd" ) != NULL ? 0 : -1;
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


/** @brief Inicializace na T0/S1. */
static int test_hexdump_init ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof(p), "%s/hd.dsk", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, p ) ) { remove(p); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &disc );
    TEST_ASSERT_EQ_INT ( hd.is_loaded, 1 );

    mzdsk_disc_close ( &disc ); remove(p); rmdir(s_tmpdir);
    return 0;
}

/** @brief Čtení sektoru do bufferu. */
static int test_hexdump_read ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof(p), "%s/hd2.dsk", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, p ) ) { remove(p); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &disc );
    panel_hexdump_read_sector ( &hd, &disc );
    TEST_ASSERT ( hd.data_size > 0, "data loaded" );

    mzdsk_disc_close ( &disc ); remove(p); rmdir(s_tmpdir);
    return 0;
}

/** @brief Edit mode -> revert -> data obnovena. */
static int test_hexdump_edit_revert ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof(p), "%s/hd3.dsk", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, p ) ) { remove(p); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &disc );
    panel_hexdump_read_sector ( &hd, &disc );

    /* zapamatovat originální data */
    uint8_t orig[1024];
    memcpy ( orig, hd.data, hd.data_size );

    /* enter edit + modifikace */
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( hd.edit_mode, 1 );
    if ( hd.data_size > 0 ) hd.data[0] ^= 0xFF;

    /* revert -> data obnovena */
    panel_hexdump_cancel_edit ( &hd );
    TEST_ASSERT_EQ_INT ( hd.edit_mode, 0 );
    TEST_ASSERT_EQ_MEM ( hd.data, orig, hd.data_size );

    mzdsk_disc_close ( &disc ); remove(p); rmdir(s_tmpdir);
    return 0;
}

/** @brief Edit -> write -> data persistována na disku. */
static int test_hexdump_write ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof(p), "%s/hd4.dsk", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, p ) ) { remove(p); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &disc );
    panel_hexdump_read_sector ( &hd, &disc );

    panel_hexdump_enter_edit ( &hd );
    if ( hd.data_size > 0 ) hd.data[0] = 0xAB;

    en_MZDSK_RES res = panel_hexdump_write_data ( &hd, &disc, NULL );
    TEST_ASSERT_EQ_INT ( res, MZDSK_RES_OK );

    /* znovu přečíst a ověřit */
    panel_hexdump_read_sector ( &hd, &disc );
    TEST_ASSERT_EQ_INT ( hd.data[0], 0xAB );

    mzdsk_disc_close ( &disc ); remove(p); rmdir(s_tmpdir);
    return 0;
}

/** @brief Dotaz na sektory/velikost pro stopu. */
static int test_hexdump_track_params ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof(p), "%s/hd5.dsk", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, p ) ) { remove(p); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    uint16_t sectors = 0, sector_size = 0;
    panel_hexdump_get_track_params ( &disc, 0, &sectors, &sector_size );
    TEST_ASSERT_EQ_INT ( sectors, 16 );
    TEST_ASSERT_EQ_INT ( sector_size, 256 );

    mzdsk_disc_close ( &disc ); remove(p); rmdir(s_tmpdir);
    return 0;
}

/** @brief Whole-disk preset. */
static int test_hexdump_preset_whole ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char p[512]; snprintf ( p, sizeof(p), "%s/hd6.dsk", s_tmpdir );
    st_MZDSK_DISC disc;
    if ( create_fsmz_disc ( &disc, p ) ) { remove(p); rmdir(s_tmpdir); TEST_FAIL("disc"); }

    st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &disc );
    panel_hexdump_preset_whole_disk ( &hd );
    TEST_ASSERT_EQ_INT ( hd.block_config.sectors_per_block, 1 );

    mzdsk_disc_close ( &disc ); remove(p); rmdir(s_tmpdir);
    return 0;
}


/**
 * @brief Režim vstupu editace podle modifikátorů: Ctrl bez Alt je zkratka
 *        (nic se nezapíše), Alt i Ctrl+Alt (AltGr) jen znaková fronta.
 */
static int test_hexdump_key_input_mode ( void )
{
    TEST_ASSERT_EQ_INT ( panel_hexdump_key_input_mode ( false, false ), HEXDUMP_KEY_INPUT_KEYS );
    TEST_ASSERT_EQ_INT ( panel_hexdump_key_input_mode ( true, false ), HEXDUMP_KEY_INPUT_NONE );
    TEST_ASSERT_EQ_INT ( panel_hexdump_key_input_mode ( true, true ), HEXDUMP_KEY_INPUT_CHARS_ONLY );
    TEST_ASSERT_EQ_INT ( panel_hexdump_key_input_mode ( false, true ), HEXDUMP_KEY_INPUT_CHARS_ONLY );
    return 0;
}


/**
 * @brief Textový vstup platformy (AltGr, bug 2026-12-10-002) chce jen editace s kurzorem v ASCII sloupci.
 */
static int test_hexdump_wants_text_input ( void )
{
    static st_PANEL_HEXDUMP_DATA hd;
    memset ( &hd, 0, sizeof ( hd ) );
    TEST_ASSERT_EQ_INT ( panel_hexdump_wants_text_input ( NULL ), 0 );
    TEST_ASSERT_EQ_INT ( panel_hexdump_wants_text_input ( &hd ), 0 );
    hd.cursor_in_ascii = true;
    TEST_ASSERT_EQ_INT ( panel_hexdump_wants_text_input ( &hd ), 0 );
    hd.edit_mode = true;
    TEST_ASSERT_EQ_INT ( panel_hexdump_wants_text_input ( &hd ), 1 );
    hd.cursor_in_ascii = false;
    TEST_ASSERT_EQ_INT ( panel_hexdump_wants_text_input ( &hd ), 0 );
    return 0;
}


/* ===================================================================
 * Model D5: pomocníci
 * =================================================================== */


/**
 * @brief Vytvoří obraz podle popisu geometrie, uloží ho a otevře jako GUI.
 *
 * @param fx   Přípravek (vynulovaný).
 * @param desc Popis geometrie (vlastní volající).
 * @return 0 = OK, 1 = chyba (volající vždy zavolá fx_close()).
 * @note Vedlejší efekt: vytvoří dočasný adresář a soubor obrazu.
 */
static int open_desc_image ( st_FX *fx, st_DSK_DESCRIPTION *desc )
{
    if ( test_make_tmpdir ( fx->dir, sizeof ( fx->dir ), "hdx" ) == NULL ) return 1;
    snprintf ( fx->path, sizeof ( fx->path ), "%s/c.dsk", fx->dir );

    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( dsk_tools_create_image ( &h, desc ) != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr );
        return 1;
    }

    st_HANDLER fh;
    st_DRIVER fd;
    generic_driver_file_init ( &fd );
    if ( !generic_driver_open_file ( &fh, &fd, fx->path, FILE_DRIVER_OPMODE_W ) ) {
        free ( h.spec.memspec.ptr );
        return 1;
    }
    generic_driver_write ( &fh, 0, h.spec.memspec.ptr, h.spec.memspec.size );
    generic_driver_close ( &fh );
    free ( h.spec.memspec.ptr );

    if ( mzdsk_disc_open_memory ( &fx->disc, fx->path, FILE_DRIVER_OPMODE_RW ) != MZDSK_RES_OK ) return 1;
    fx->open = true;
    return 0;
}


/**
 * @brief Obraz 2 stopy x 16 x 256 B; stopa 0 prokládaná 1, 9, 2, 10, ... jako basic.dsk (K15).
 *
 * @param fx Přípravek (vynulovaný).
 * @return 0 = OK, 1 = chyba.
 */
static int open_interleaved ( st_FX *fx )
{
    static uint8_t map[16] = { 1, 9, 2, 10, 3, 11, 4, 12, 5, 13, 6, 14, 7, 15, 8, 16 };
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) calloc ( 1, dsk_tools_compute_description_size ( 2 ) );
    if ( !desc ) return 1;
    desc->tracks = 2;
    desc->sides = 1;
    desc->count_rules = 2;
    dsk_tools_assign_description ( desc, 0, 0, 16, DSK_SECTOR_SIZE_256, DSK_SEC_ORDER_CUSTOM, map, 0xE5 );
    dsk_tools_assign_description ( desc, 1, 1, 16, DSK_SECTOR_SIZE_256, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    const int rc = open_desc_image ( fx, desc );
    free ( desc );
    return rc;
}


/**
 * @brief Obraz: stopa 0 9 x 512 B, stopa 1 jen 5 x 512 B (ID 1-5).
 *
 * @param fx Přípravek (vynulovaný).
 * @return 0 = OK, 1 = chyba.
 */
static int open_short_track ( st_FX *fx )
{
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) calloc ( 1, dsk_tools_compute_description_size ( 2 ) );
    if ( !desc ) return 1;
    desc->tracks = 2;
    desc->sides = 1;
    desc->count_rules = 2;
    dsk_tools_assign_description ( desc, 0, 0, 9, DSK_SECTOR_SIZE_512, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    dsk_tools_assign_description ( desc, 1, 1, 5, DSK_SECTOR_SIZE_512, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    const int rc = open_desc_image ( fx, desc );
    free ( desc );
    return rc;
}


/**
 * @brief Otevře FSMZ disk (40 stop, 1 strana) jako dosavadní testy, ale v přípravku.
 *
 * @param fx Přípravek (vynulovaný).
 * @return 0 = OK, 1 = chyba.
 */
static int open_fsmz ( st_FX *fx )
{
    if ( test_make_tmpdir ( fx->dir, sizeof ( fx->dir ), "hdf" ) == NULL ) return 1;
    snprintf ( fx->path, sizeof ( fx->path ), "%s/f.dsk", fx->dir );
    if ( create_fsmz_disc ( &fx->disc, fx->path ) != EXIT_SUCCESS ) return 1;
    fx->open = true;
    return 0;
}


/** @brief Navigace zadaného druhu (ostatní pole nulová). */
static bool nav_do ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, en_HEXDUMP_NAV_KIND kind,
                     int track, int sector, int block, int dir )
{
    st_HEXDUMP_NAV n;
    memset ( &n, 0, sizeof ( n ) );
    n.kind = kind;
    n.track = track;
    n.sector = sector;
    n.block = block;
    n.dir = dir;
    return panel_hexdump_navigate ( hd, disc, &n );
}

/** @brief Přejde na stopu a sektor (GOTO). */
static bool nav_goto ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, int track, int sector )
{
    return nav_do ( hd, disc, HEXDUMP_NAV_GOTO, track, sector, 0, 0 );
}

/** @brief O stránku (sektor, v režimu Block blok) dopředu nebo dozadu. */
static bool nav_page ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, int dir )
{
    return nav_do ( hd, disc, HEXDUMP_NAV_PAGE, 0, 0, 0, dir );
}

/** @brief O stopu dopředu nebo dozadu (Ctrl+PgDn, Ctrl+PgUp). */
static bool nav_page_track ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, int dir )
{
    return nav_do ( hd, disc, HEXDUMP_NAV_PAGE_TRACK, 0, 0, 0, dir );
}

/** @brief Přejde na blok (režim Block). */
static bool nav_block ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, int block )
{
    return nav_do ( hd, disc, HEXDUMP_NAV_BLOCK, 0, 0, block, 0 );
}


/** @brief Prázdná sada kláves (nibble -1, žádný znak). */
static st_HEXDUMP_KEYS keys_none ( void )
{
    st_HEXDUMP_KEYS k;
    memset ( &k, 0, sizeof ( k ) );
    k.nibble = -1;
    return k;
}

/** @brief Zapíše jeden nibble klávesou (bez modifikátorů). */
static en_HEXDUMP_KEY_RESULT key_nibble ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, int nibble )
{
    st_HEXDUMP_KEYS k = keys_none ();
    k.nibble = nibble;
    return panel_hexdump_handle_keys ( hd, disc, &k );
}

/** @brief Zapíše jeden znak klávesou (bez modifikátorů). */
static en_HEXDUMP_KEY_RESULT key_char ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, uint8_t ch )
{
    st_HEXDUMP_KEYS k = keys_none ();
    k.ch = ch;
    return panel_hexdump_handle_keys ( hd, disc, &k );
}

/** @brief Pošle jednu klávesu bez dat (pole vybírá volající nastavením v `k`). */
static en_HEXDUMP_KEY_RESULT key_send ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, st_HEXDUMP_KEYS k )
{
    return panel_hexdump_handle_keys ( hd, disc, &k );
}


/** @brief Změní bajt sektoru na disku mimo Hexdump (surový zápis bez inverze). */
static int poke_raw ( st_MZDSK_DISC *disc, int track, int sector, int offset, uint8_t value )
{
    uint8_t sec[1024];
    if ( dsk_read_sector ( disc->handler, (uint8_t) track, (uint8_t) sector, sec ) != EXIT_SUCCESS ) return 1;
    sec[offset] = value;
    if ( dsk_write_sector ( disc->handler, (uint8_t) track, (uint8_t) sector, sec ) != EXIT_SUCCESS ) return 1;
    return 0;
}


/** @brief K15: File offset na prokládané stopě odpovídá fyzické pozici sektoru v souboru DSK. */
static int test_hexdump_file_offset_interleaved ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_interleaved ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_PANEL_HEXDUMP_CURSOR_INFO ci;
    uint32_t off = 0;
    uint16_t ssz = 0;

    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 0, 9 ), "goto 0/9" );
    hd.cursor_pos = 0x10;
    TEST_ASSERT ( panel_hexdump_cursor_info ( &hd, &ci ), "valid" );
    TEST_ASSERT_EQ_INT ( ci.track, 0 );
    TEST_ASSERT_EQ_INT ( ci.sector, 9 );
    TEST_ASSERT_EQ_UINT ( ci.offset, 0x10 );
    TEST_ASSERT ( ci.has_file_offset, "file offset" );
    TEST_ASSERT_EQ_UINT ( ci.file_offset, 0x310 );
    TEST_ASSERT_EQ_INT ( dsk_read_short_sector_info ( fx.disc.handler, NULL, NULL, 0, 9, &off, &ssz ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_UINT ( ci.file_offset, off + 0x10 );

    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 0, 2 ), "goto 0/2" );
    hd.cursor_pos = 0;
    TEST_ASSERT ( panel_hexdump_cursor_info ( &hd, &ci ), "valid" );
    TEST_ASSERT_EQ_INT ( ci.sector, 2 );
    TEST_ASSERT_EQ_UINT ( ci.file_offset, 0x400 );
    TEST_ASSERT_EQ_INT ( dsk_read_short_sector_info ( fx.disc.handler, NULL, NULL, 0, 2, &off, &ssz ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_UINT ( ci.file_offset, off );

    fx_close ( &fx );
    return 0;
}


/** @brief File offset v režimu Block: kurzor ve druhém sektoru bloku ukáže ten sektor. */
static int test_hexdump_file_offset_block_span ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_preset_whole_disk ( &hd );
    hd.block_config.sectors_per_block = 2;
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 0 ), "block 0" );
    TEST_ASSERT_EQ_INT ( hd.addr_mode, HEXDUMP_ADDR_BLOCK );
    TEST_ASSERT_EQ_INT ( hd.data_size, 512 );
    TEST_ASSERT_EQ_INT ( hd.span_count, 2 );

    hd.cursor_pos = 0x110;
    st_PANEL_HEXDUMP_CURSOR_INFO ci;
    TEST_ASSERT ( panel_hexdump_cursor_info ( &hd, &ci ), "valid" );
    TEST_ASSERT_EQ_INT ( ci.track, 0 );
    TEST_ASSERT_EQ_INT ( ci.sector, 2 );
    TEST_ASSERT_EQ_UINT ( ci.offset, 0x110 );
    TEST_ASSERT ( ci.has_file_offset, "file offset" );
    TEST_ASSERT_EQ_UINT ( ci.file_offset, 0x310 );
    uint32_t off = 0;
    uint16_t ssz = 0;
    TEST_ASSERT_EQ_INT ( dsk_read_short_sector_info ( fx.disc.handler, NULL, NULL, 0, 2, &off, &ssz ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_UINT ( ci.file_offset, off + 0x10 );

    fx_close ( &fx );
    return 0;
}


/** @brief Hodnoty inspektoru: zobrazená hodnota po inverzi, bajt na disku, Bin, Word LE. */
static int test_hexdump_cursor_values ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    /* stopa 0 FSMZ je invertovaná: na disku 0x6D 0xBE = zobrazeno 0x92 0x41 */
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 0, 1, 0x34, 0x6D ), 0 );
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 0, 1, 0x35, 0xBE ), 0 );

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( hd.invert, "auto inverted" );
    hd.cursor_pos = 0x34;
    st_PANEL_HEXDUMP_CURSOR_INFO ci;
    TEST_ASSERT ( panel_hexdump_cursor_info ( &hd, &ci ), "valid" );
    TEST_ASSERT_EQ_UINT ( ci.value, 0x92 );
    TEST_ASSERT_EQ_UINT ( ci.disk_byte, 0x6D );
    TEST_ASSERT_EQ_STR ( ci.bin, "1001 0010" );
    TEST_ASSERT ( ci.has_word, "word" );
    TEST_ASSERT_EQ_UINT ( ci.word_le, 0x4192 );

    hd.cursor_pos = hd.data_size - 1;
    TEST_ASSERT ( panel_hexdump_cursor_info ( &hd, &ci ), "valid" );
    TEST_ASSERT ( !ci.has_word, "no word on last byte" );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief N2: nejvyšší ID sektoru na disku (rezerva textu pozice lišty) bere skutečná ID, ne počet sektorů.
 *
 * CP/M SD: stopy 9 x 512 B s ID 1..9 a boot stopa 16 x 256 B (ID 1..16) dávají 16;
 * po přepsání ID stopy 2 na 193..201 (3 číslice, víc než počet sektorů) 201,
 * a totéž v modelu po panel_hexdump_init() (max_sector_id).
 */
static int test_hexdump_max_sector_id ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_CPM_SD ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    TEST_ASSERT_EQ_INT ( panel_hexdump_max_sector_id ( &fx.disc ), 16 );
    const uint8_t ids[9] = { 193, 194, 195, 196, 197, 198, 199, 200, 201 };
    TEST_ASSERT_EQ_INT ( dsk_tools_set_sector_ids ( fx.disc.handler, 2, ids, 9 ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( panel_hexdump_max_sector_id ( &fx.disc ), 201 );

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT_EQ_INT ( hd.max_sector_id, 201 );

    fx_close ( &fx );
    return 0;
}


/** @brief Auto inverze sleduje stopu: CP/M SD stopa 0 ne, boot stopa 1 (16 x 256) ano, stopa 2 ne. */
static int test_hexdump_auto_invert_follows_track ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_CPM_SD ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( hd.invert_auto, "auto on after init" );
    TEST_ASSERT ( !hd.invert, "track 0 not inverted" );
    TEST_ASSERT ( !panel_hexdump_track_inverted ( &fx.disc, 0 ), "track 0" );
    TEST_ASSERT ( panel_hexdump_track_inverted ( &fx.disc, 1 ), "track 1" );

    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 0, 9 ), "goto 0/9" );
    TEST_ASSERT ( nav_page ( &hd, &fx.disc, 1 ), "PgDn over the track edge" );
    TEST_ASSERT_EQ_INT ( hd.track, 1 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );
    TEST_ASSERT ( hd.invert, "track 1 inverted" );

    TEST_ASSERT ( nav_page_track ( &hd, &fx.disc, 1 ), "Ctrl+PgDn" );
    TEST_ASSERT_EQ_INT ( hd.track, 2 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );
    TEST_ASSERT ( !hd.invert, "track 2 not inverted" );

    fx_close ( &fx );
    return 0;
}


/** @brief K17: ruční inverze drží napříč stopami, Auto ji vrátí podle stopy. */
static int test_hexdump_manual_invert_survives_pages ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( hd.invert, "FSMZ inverted" );
    panel_hexdump_set_invert ( &hd, false );
    TEST_ASSERT ( !hd.invert, "manual off" );
    TEST_ASSERT ( !hd.invert_auto, "auto off" );

    for ( int i = 0; i < 48; i++ ) {
        if ( !nav_page ( &hd, &fx.disc, 1 ) ) TEST_FAIL ( "PgDn" );
    }
    TEST_ASSERT_EQ_INT ( hd.track, 3 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );
    TEST_ASSERT ( !hd.invert, "still off" );
    TEST_ASSERT ( !hd.invert_auto, "still manual" );

    panel_hexdump_set_invert_auto ( &hd, &fx.disc );
    TEST_ASSERT ( hd.invert_auto, "auto back" );
    TEST_ASSERT ( hd.invert, "inverted by track" );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief Auto inverze podle FS (bug 2026-12-14-006): MRS a P-CP/M80 10x512 invertují všechny stopy,
 *        CP/M SD jen boot stopu; ruční volbu příznak FS nepřepíše.
 */
static int test_hexdump_invert_auto_by_fs ( void )
{
    st_FX fx;
    static st_PANEL_HEXDUMP_DATA hd;
    static const en_FX_KIND all_kinds[2] = { FX_MRS, FX_PCPM80_10 };
    for ( int k = 0; k < 2; k++ ) {
        memset ( &fx, 0, sizeof ( fx ) );
        if ( fx_open ( &fx, all_kinds[k] ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }
        panel_hexdump_init ( &hd, &fx.disc );
        TEST_ASSERT ( !hd.invert, "track 0 by geometry only" );
        panel_hexdump_set_fs_inversion ( &hd, &fx.disc, mzdsk_detect_all_tracks_inverted ( &fx.detect ) );
        TEST_ASSERT ( hd.fs_all_inverted, "FS inverts all tracks" );
        TEST_ASSERT ( hd.invert, "track 0 inverted by FS" );
        TEST_ASSERT ( panel_hexdump_auto_inverted ( &hd, &fx.disc, 3 ), "data track" );
        TEST_ASSERT ( !panel_hexdump_auto_inverted ( &hd, &fx.disc, fx.disc.tracks_rules->total_tracks ),
                      "past end" );
        /* navigace s Auto drží inverzi i na další stopě */
        TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 3, 1 ), "goto track 3" );
        TEST_ASSERT ( hd.invert, "track 3 inverted" );
        /* ruční volba platí dál, příznak FS ji nepřepíše */
        panel_hexdump_set_invert ( &hd, false );
        panel_hexdump_set_fs_inversion ( &hd, &fx.disc, true );
        TEST_ASSERT ( !hd.invert, "manual stays" );
        panel_hexdump_set_invert_auto ( &hd, &fx.disc );
        TEST_ASSERT ( hd.invert, "auto back by FS" );
        fx_close ( &fx );
    }

    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_CPM_SD ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_set_fs_inversion ( &hd, &fx.disc, mzdsk_detect_all_tracks_inverted ( &fx.detect ) );
    TEST_ASSERT ( !hd.fs_all_inverted, "CP/M SD" );
    TEST_ASSERT ( !hd.invert, "CP/M data track normal" );
    TEST_ASSERT ( panel_hexdump_auto_inverted ( &hd, &fx.disc, 1 ), "boot track inverted" );
    TEST_ASSERT ( !panel_hexdump_auto_inverted ( &hd, &fx.disc, 4 ), "directory track normal" );
    fx_close ( &fx );
    return 0;
}


/**
 * @brief Disk bez ID 1 na stopě 0 (P-CP/M80 10x512, sds400): init začne nejnižším ID stopy,
 *        čte bez chyby a předvolba Whole Disk má stejný počátek (bug 2026-12-14-008).
 */
static int test_hexdump_init_first_sector_of_track0 ( void )
{
    st_FX fx;
    static st_PANEL_HEXDUMP_DATA hd;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_PCPM80_10 ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT_EQ_INT ( hd.first_sector_id0, 11 );
    TEST_ASSERT_EQ_INT ( hd.sector, 11 );
    TEST_ASSERT ( !hd.read_error, "track 0 sector 11 readable" );
    TEST_ASSERT_EQ_INT ( (int) hd.data_size, 512 );
    TEST_ASSERT_EQ_INT ( hd.sector_id_lo, 11 );
    TEST_ASSERT_EQ_INT ( hd.sector_id_hi, 20 );
    TEST_ASSERT_EQ_INT ( hd.sector_ord, 1 );
    TEST_ASSERT_EQ_INT ( hd.block_config.origin_sector, 11 );
    /* Goto na ID 20 strany 0, pak na stranu 1 (ID 1-10): sektor se ořízne do rozsahu ID stopy */
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 0, 20 ), "goto 0/20" );
    TEST_ASSERT ( !hd.read_error, "sector 20 readable" );
    TEST_ASSERT_EQ_INT ( hd.sector_ord, 10 );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 3, 20 ), "goto 3/20" );
    TEST_ASSERT_EQ_INT ( hd.sector, 10 );
    TEST_ASSERT ( !hd.read_error, "side 1 sector 10" );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 2, 1 ), "goto 2/1" );
    TEST_ASSERT_EQ_INT ( hd.sector, 11 );
    TEST_ASSERT ( !hd.read_error, "side 0 sector 11" );
    /* PgDn z posledního ID strany 0 na první ID další stopy */
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 2, 20 ), "goto 2/20" );
    TEST_ASSERT ( nav_page ( &hd, &fx.disc, 1 ), "PgDn" );
    TEST_ASSERT_EQ_INT ( hd.track, 3 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );
    TEST_ASSERT ( !hd.read_error, "track 3 sector 1" );
    /* opačný přechod strana 1 -> 0: PgDn z ID 10 na ID 11 další stopy, PgUp z ID 1 na ID 20 */
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 3, 10 ), "goto 3/10" );
    TEST_ASSERT ( nav_page ( &hd, &fx.disc, 1 ), "PgDn 3/10" );
    TEST_ASSERT_EQ_INT ( hd.track, 4 );
    TEST_ASSERT_EQ_INT ( hd.sector, 11 );
    TEST_ASSERT ( !hd.read_error, "track 4 sector 11" );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 1, 1 ), "goto 1/1" );
    TEST_ASSERT ( nav_page ( &hd, &fx.disc, -1 ), "PgUp 1/1" );
    TEST_ASSERT_EQ_INT ( hd.track, 0 );
    TEST_ASSERT_EQ_INT ( hd.sector, 20 );
    TEST_ASSERT ( !hd.read_error, "track 0 sector 20" );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 4, 11 ), "goto 4/11" );
    TEST_ASSERT ( nav_page ( &hd, &fx.disc, -1 ), "PgUp 4/11" );
    TEST_ASSERT_EQ_INT ( hd.track, 3 );
    TEST_ASSERT_EQ_INT ( hd.sector, 10 );
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_preset_whole_disk ( &hd );
    TEST_ASSERT_EQ_INT ( hd.block_config.origin_sector, 11 );
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 0 ), "block 0" );
    TEST_ASSERT ( !hd.read_error, "block 0 readable" );
    TEST_ASSERT_EQ_INT ( (int) hd.span_sector[0], 11 );
    /* blok 26 = první sektor stopy 2 (stopa 0 ID 11-20 = bloky 0-9, boot stopa 1 16 x 256 B ID 1-16 =
       bloky 10-25; strana 0 začíná ID 11, sudé stopy se neztratí) */
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 26 ), "block 26" );
    TEST_ASSERT ( !hd.read_error, "block 26 readable" );
    TEST_ASSERT_EQ_INT ( (int) hd.span_track[0], 2 );
    TEST_ASSERT_EQ_INT ( (int) hd.span_sector[0], 11 );
    fx_close ( &fx );

    /* běžný disk dál začíná ID 1 */
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_CPM_SD ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );
    TEST_ASSERT_EQ_INT ( hd.block_config.origin_sector, 1 );
    fx_close ( &fx );
    return 0;
}


/**
 * @brief Výběr znaku ASCII sloupce jen ze znakové fronty: znak mimo ASCII nezapíše nic,
 *        písmeno jen jako znak se zapíše, snímek bez znaku nic (bugy 2026-12-14-010 a -011).
 */
static int test_hexdump_ascii_char_source ( void )
{
    const uint32_t e_caron[1] = { 0x011B };
    const uint32_t a_small[1] = { 'a' };
    const uint32_t at_sign[1] = { '@' };
    const uint32_t mixed[2] = { 0x011B, 'x' };
    const uint32_t ctrl_only[1] = { 0x08 };
    /* klávesa 2 české klávesnice: znak U+011B -> nic (kód klávesy 2 se nepoužije) */
    TEST_ASSERT_EQ_INT ( panel_hexdump_ascii_char ( e_caron, 1 ), 0 );
    /* písmeno jen jako znak (VK_PACKET, IME) */
    TEST_ASSERT_EQ_INT ( panel_hexdump_ascii_char ( a_small, 1 ), 'a' );
    /* AltGr: znak z fronty */
    TEST_ASSERT_EQ_INT ( panel_hexdump_ascii_char ( at_sign, 1 ), '@' );
    /* snímek bez znaku (jen opakování klávesy ImGui) nezapíše nic */
    TEST_ASSERT_EQ_INT ( panel_hexdump_ascii_char ( NULL, 0 ), 0 );
    /* řídicí znak se nezapíše */
    TEST_ASSERT_EQ_INT ( panel_hexdump_ascii_char ( ctrl_only, 1 ), 0 );
    /* první ASCII znak fronty i za znakem mimo ASCII */
    TEST_ASSERT_EQ_INT ( panel_hexdump_ascii_char ( mixed, 2 ), 'x' );
    return 0;
}


/** @brief PgDn a PgUp přes hranu kratší stopy krokují po ID. */
static int test_hexdump_page_crosses_shorter_track ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_short_track ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 0, 9 ), "goto 0/9" );
    TEST_ASSERT ( nav_page ( &hd, &fx.disc, 1 ), "PgDn" );
    TEST_ASSERT_EQ_INT ( hd.track, 1 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );
    TEST_ASSERT ( hd.is_loaded, "loaded" );
    TEST_ASSERT ( nav_page ( &hd, &fx.disc, -1 ), "PgUp" );
    TEST_ASSERT_EQ_INT ( hd.track, 0 );
    TEST_ASSERT_EQ_INT ( hd.sector, 9 );
    TEST_ASSERT ( nav_page ( &hd, &fx.disc, -1 ), "PgUp within the track" );
    TEST_ASSERT_EQ_INT ( hd.sector, 8 );

    fx_close ( &fx );
    return 0;
}


/** @brief GOTO ořízne sektor na počet sektorů cílové stopy. */
static int test_hexdump_goto_clamps_sector ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_short_track ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 1, 9 ), "goto 1/9" );
    TEST_ASSERT_EQ_INT ( hd.track, 1 );
    TEST_ASSERT_EQ_INT ( hd.sector, 5 );
    TEST_ASSERT_EQ_INT ( hd.max_sector, 5 );
    TEST_ASSERT ( hd.is_loaded, "loaded" );

    fx_close ( &fx );
    return 0;
}


/** @brief Na okraji disku PgDn ani Ctrl+PgUp nepohne a vrátí false. */
static int test_hexdump_page_end_of_disk ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_short_track ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 1, 5 ), "goto 1/5" );
    hd.cursor_pos = 7;
    TEST_ASSERT ( !nav_page ( &hd, &fx.disc, 1 ), "PgDn at the end" );
    TEST_ASSERT_EQ_INT ( hd.track, 1 );
    TEST_ASSERT_EQ_INT ( hd.sector, 5 );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 7 );
    TEST_ASSERT ( !nav_page_track ( &hd, &fx.disc, 1 ), "Ctrl+PgDn at the end" );

    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 0, 1 ), "goto 0/1" );
    TEST_ASSERT ( !nav_page_track ( &hd, &fx.disc, -1 ), "Ctrl+PgUp on track 0" );
    TEST_ASSERT ( !nav_page ( &hd, &fx.disc, -1 ), "PgUp on the first sector" );
    TEST_ASSERT_EQ_INT ( hd.track, 0 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );

    fx_close ( &fx );
    return 0;
}


/** @brief Blok za koncem disku: out_of_range, bez dat, kurzor 0 (N21), editace se nezapne. */
static int test_hexdump_block_out_of_range ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_preset_whole_disk ( &hd );
    hd.cursor_pos = 0x50;
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 100000 ), "moved" );
    TEST_ASSERT ( hd.out_of_range, "out of range" );
    TEST_ASSERT_EQ_INT ( hd.data_size, 0 );
    TEST_ASSERT ( !hd.is_loaded, "not loaded" );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 0 );

    st_PANEL_HEXDUMP_CURSOR_INFO ci;
    TEST_ASSERT ( !panel_hexdump_cursor_info ( &hd, &ci ), "no cursor" );
    TEST_ASSERT ( !ci.valid, "invalid" );

    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT ( !hd.edit_mode, "no edit without data" );

    /* PgDn za koncem nepohne; zpět do rozsahu ano */
    TEST_ASSERT ( !nav_page ( &hd, &fx.disc, 1 ), "PgDn beyond the end" );
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 3 ), "block 3" );
    TEST_ASSERT ( !hd.out_of_range, "in range" );
    TEST_ASSERT ( hd.is_loaded, "loaded" );
    TEST_ASSERT ( nav_page ( &hd, &fx.disc, 1 ), "PgDn in Block mode" );
    TEST_ASSERT_EQ_INT ( hd.block, 4 );

    fx_close ( &fx );
    return 0;
}


/** @brief Navigace se změnou v editaci čeká na #41: Discard ji provede, Cancel nic nezmění. */
static int test_hexdump_nav_with_dirty_edit_pends ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_enter_edit ( &hd );
    const uint8_t orig = hd.data[0];
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0xC ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( hd.edit_dirty, "dirty" );
    TEST_ASSERT ( hd.data[0] != orig, "byte changed" );

    TEST_ASSERT ( !nav_page ( &hd, &fx.disc, 1 ), "pending" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NAV );
    TEST_ASSERT_EQ_INT ( hd.track, 0 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );

    TEST_ASSERT_EQ_INT ( panel_hexdump_pending_discard ( &hd, &fx.disc ), HEXDUMP_PENDING_NAV );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
    TEST_ASSERT_EQ_INT ( hd.track, 0 );
    TEST_ASSERT_EQ_INT ( hd.sector, 2 );
    TEST_ASSERT ( !hd.edit_mode, "edit closed" );
    TEST_ASSERT ( !hd.edit_dirty, "clean" );
    uint8_t raw[256];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 2, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_MEM ( hd.data, raw, 256 );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( raw[0], orig );

    /* druhý běh: Cancel nechá pozici i změnu */
    hd.cursor_pos = 0;
    panel_hexdump_enter_edit ( &hd );
    const uint8_t orig2 = hd.data[0];
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x3 ), HEXDUMP_KEY_HANDLED );
    const uint8_t changed2 = hd.data[0];
    TEST_ASSERT ( changed2 != orig2, "byte changed" );
    TEST_ASSERT ( !nav_goto ( &hd, &fx.disc, 5, 3 ), "pending" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NAV );
    panel_hexdump_pending_cancel ( &hd );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
    TEST_ASSERT_EQ_INT ( hd.track, 0 );
    TEST_ASSERT_EQ_INT ( hd.sector, 2 );
    TEST_ASSERT ( hd.edit_mode, "still editing" );
    TEST_ASSERT ( hd.edit_dirty, "still dirty" );
    TEST_ASSERT_EQ_INT ( hd.data[0], changed2 );

    fx_close ( &fx );
    return 0;
}


/** @brief K12: Save, Save As a Save Copy As s neuloženou editací hexu čekají na #41; Discard editaci zahodí a vrátí druh. */
static int test_hexdump_save_guard ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( !panel_hexdump_request_save ( &hd, false ), "no edit" );
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT ( !panel_hexdump_request_save ( &hd, false ), "edit without changes" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );

    const uint8_t orig = hd.data[0];
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x1 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( panel_hexdump_request_save ( &hd, false ), "blocked" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_SAVE );
    TEST_ASSERT_EQ_INT ( panel_hexdump_pending_discard ( &hd, &fx.disc ), HEXDUMP_PENDING_SAVE );
    TEST_ASSERT ( !hd.edit_mode, "edit discarded" );
    TEST_ASSERT_EQ_INT ( hd.data[0], orig );

    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x1 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( panel_hexdump_request_save ( &hd, true ), "blocked" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_SAVE_AS );
    panel_hexdump_pending_cancel ( &hd );
    TEST_ASSERT ( hd.edit_dirty, "kept" );

    /* Save Copy As (finální review M1): stejná stráž, Discard vrátí SAVE_COPY */
    TEST_ASSERT ( panel_hexdump_request_save_copy ( &hd ), "copy blocked" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_SAVE_COPY );
    TEST_ASSERT ( !panel_hexdump_request_replace ( &hd, HEXDUMP_PENDING_SAVE_COPY ), "SAVE_COPY is not a replace" );
    TEST_ASSERT_EQ_INT ( panel_hexdump_pending_discard ( &hd, &fx.disc ), HEXDUMP_PENDING_SAVE_COPY );
    TEST_ASSERT ( !hd.edit_mode, "edit discarded" );
    TEST_ASSERT ( !panel_hexdump_request_save_copy ( &hd ), "no edit, copy not blocked" );
    TEST_ASSERT ( !panel_hexdump_request_save_copy ( NULL ), "NULL" );

    fx_close ( &fx );
    return 0;
}


/** @brief Klávesy editace: nibbly, Esc se změnou, Ctrl+Enter, Ctrl bez Alt nic nezapíše. */
static int test_hexdump_keys_nibbles ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );

    /* mimo editaci nibble nic nezapíše */
    const uint8_t orig0 = hd.data[0];
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0xA ), HEXDUMP_KEY_NONE );
    TEST_ASSERT_EQ_INT ( hd.data[0], orig0 );

    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 0 );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0xA ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 0 );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x5 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 1 );
    TEST_ASSERT ( hd.edit_dirty, "dirty" );
    /* stopa 0 FSMZ je invertovaná: zapisuje se zobrazená hodnota, do dat inverze */
    TEST_ASSERT ( hd.invert, "inverted" );
    TEST_ASSERT_EQ_UINT ( hd.data[0], (uint8_t) ~0xA5 );
    hd.cursor_pos = 0;
    st_PANEL_HEXDUMP_CURSOR_INFO ci;
    TEST_ASSERT ( panel_hexdump_cursor_info ( &hd, &ci ), "valid" );
    TEST_ASSERT_EQ_UINT ( ci.value, 0xA5 );
    hd.cursor_pos = 1;

    /* Ctrl bez Alt je zkratka aplikace: nic se nezapíše */
    const uint8_t orig1 = hd.data[1];
    st_HEXDUMP_KEYS k = keys_none ();
    k.ctrl = true;
    k.nibble = 0x3;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_NONE );
    TEST_ASSERT_EQ_INT ( hd.data[1], orig1 );
    TEST_ASSERT ( hd.cursor_high_nibble, "nibble untouched" );
    /* Alt (AltGr) v hex sloupci také nic */
    k.alt = true;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_NONE );
    TEST_ASSERT_EQ_INT ( hd.data[1], orig1 );

    /* Esc se změnou: čeká #41 */
    k = keys_none ();
    k.escape = true;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_LEAVE_EDIT );
    TEST_ASSERT ( hd.edit_mode, "still editing" );
    /* pod modálem klávesy nereagují */
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x7 ), HEXDUMP_KEY_NONE );
    TEST_ASSERT_EQ_INT ( hd.data[1], orig1 );
    panel_hexdump_pending_cancel ( &hd );

    /* Ctrl+Enter = Write */
    k = keys_none ();
    k.ctrl_enter = true;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_WRITE );

    /* Esc se změnou a Discard: editace zavřená, data jako na disku */
    k = keys_none ();
    k.escape = true;
    (void) key_send ( &hd, &fx.disc, k );
    TEST_ASSERT_EQ_INT ( panel_hexdump_pending_discard ( &hd, &fx.disc ), HEXDUMP_PENDING_LEAVE_EDIT );
    TEST_ASSERT ( !hd.edit_mode, "closed" );
    TEST_ASSERT_EQ_INT ( hd.data[0], orig0 );

    /* Esc bez změny editaci zavře hned */
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( !hd.edit_mode, "closed" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );

    fx_close ( &fx );
    return 0;
}


/** @brief N3 (bug 2026-12-10-002): Ctrl+Alt (AltGr) + '@' v ASCII sloupci znak zapíše. */
static int test_hexdump_keys_altgr_writes_char ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_set_invert ( &hd, false );
    panel_hexdump_enter_edit ( &hd );
    st_HEXDUMP_KEYS k = keys_none ();
    k.tab = true;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( hd.cursor_in_ascii, "ASCII column" );

    k = keys_none ();
    k.ctrl = true;
    k.alt = true;
    k.ch = '@';
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_UINT ( hd.data[0], '@' );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 1 );

    /* Ctrl bez Alt se znakem je zkratka: nic */
    k.alt = false;
    k.ch = '#';
    const uint8_t orig1 = hd.data[1];
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_NONE );
    TEST_ASSERT_EQ_INT ( hd.data[1], orig1 );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 1 );

    fx_close ( &fx );
    return 0;
}


/** @brief ASCII sloupec: zápis znaku podle kódování, chyba převodu jako msgid s parametry (N17). */
static int test_hexdump_keys_ascii_charsets ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_set_invert ( &hd, false );
    panel_hexdump_enter_edit ( &hd );
    st_HEXDUMP_KEYS k = keys_none ();
    k.tab = true;
    (void) key_send ( &hd, &fx.disc, k );

    /* Raw: přímý ASCII, 0x7F nic */
    hd.charset = HEXDUMP_CHARSET_RAW;
    TEST_ASSERT_EQ_INT ( key_char ( &hd, &fx.disc, 'A' ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_UINT ( hd.data[0], 0x41 );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 1 );
    const uint8_t orig1 = hd.data[1];
    TEST_ASSERT_EQ_INT ( key_char ( &hd, &fx.disc, 0x7F ), HEXDUMP_KEY_NONE );
    TEST_ASSERT_EQ_INT ( hd.data[1], orig1 );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 1 );

    /* SharpMZ-EU -> ASCII: reverzní převod */
    hd.charset = HEXDUMP_CHARSET_SHARPMZ_EU_ASCII;
    TEST_ASSERT_EQ_INT ( key_char ( &hd, &fx.disc, 'a' ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_UINT ( hd.data[1], sharpmz_cnv_to ( 'a' ) );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 2 );

    /* znak bez kódu: EU ASCII převede celé 0x20-0x7E (změřeno sondou nad
       sharpmz_cnv_to/from), JP ASCII ne (malá písmena a 0x5E-0x7E);
       nic se nezapíše, chyba převodu */
    hd.charset = HEXDUMP_CHARSET_SHARPMZ_JP_ASCII;
    uint8_t bad = 0;
    for ( int c = 0x21; c <= 0x7E; c++ ) {
        if ( sharpmz_jp_cnv_from ( sharpmz_jp_cnv_to ( (uint8_t) c ) ) != (uint8_t) c ) { bad = (uint8_t) c; break; }
    }
    TEST_ASSERT ( bad != 0, "some character has no JP ASCII code" );
    const uint8_t orig2 = hd.data[2];
    TEST_ASSERT_EQ_INT ( key_char ( &hd, &fx.disc, bad ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( hd.data[2], orig2 );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 2 );
    TEST_ASSERT ( hd.edit_convert_error, "convert error" );
    TEST_ASSERT_NOT_NULL ( hd.edit_convert_error_msgid );
    TEST_ASSERT_EQ_STR ( hd.edit_convert_error_msgid, "Character '%c' cannot be encoded in %s" );
    TEST_ASSERT_EQ_INT ( hd.edit_convert_error_char, bad );
    TEST_ASSERT_NOT_NULL ( hd.edit_convert_error_charset_msgid );
    TEST_ASSERT_EQ_STR ( hd.edit_convert_error_charset_msgid, "Sharp MZ JP ASCII" );

    /* další platný znak chybu smaže */
    TEST_ASSERT_EQ_INT ( key_char ( &hd, &fx.disc, 'B' ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( !hd.edit_convert_error, "cleared" );
    TEST_ASSERT ( hd.edit_convert_error_msgid == NULL, "msgid cleared" );

    fx_close ( &fx );
    return 0;
}


/** @brief Rozhodnutí 6: chyba zápisu otevře chybový modál, editace a změna zůstanou. */
static int test_hexdump_write_error_keeps_edit ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x2 ), HEXDUMP_KEY_HANDLED );
    const uint8_t changed = hd.data[0];

    /* stopa za koncem disku (40 stop, 1 strana): zápis selže */
    hd.track = (uint16_t) ( hd.max_track + 1 );
    TEST_ASSERT ( panel_hexdump_write_data ( &hd, &fx.disc, NULL ) != MZDSK_RES_OK, "low-level write fails" );

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    TEST_ASSERT ( !panel_hexdump_write ( &hd, &fx.disc, &err, NULL ), "write failed" );
    TEST_ASSERT ( err.open, "modal open" );
    TEST_ASSERT_NOT_NULL ( err.title_msgid );
    TEST_ASSERT_EQ_STR ( err.title_msgid, "Write failed" );
    TEST_ASSERT_NOT_NULL ( err.reason_msgid );
    TEST_ASSERT ( hd.edit_mode, "still editing" );
    TEST_ASSERT ( hd.edit_dirty, "still dirty" );
    TEST_ASSERT_EQ_INT ( hd.data[0], changed );

    /* zpět na platnou stopu: zápis projde */
    hd.track = 0;
    memset ( &err, 0, sizeof ( err ) );
    TEST_ASSERT ( panel_hexdump_write ( &hd, &fx.disc, &err, NULL ), "written" );
    TEST_ASSERT ( !err.open, "no modal" );
    TEST_ASSERT ( !hd.edit_dirty, "clean" );
    TEST_ASSERT ( hd.edit_mode, "still editing" );
    uint8_t raw[256];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( raw[0], changed );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief N4: odložený přepočet (refresh_pending) se dožene hned, jakmile
 *        editace nemá změny: po Write, Revert a Discard.
 */
static int test_hexdump_refresh_pending_caught_up ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    uint8_t raw[256];

    /* Write */
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x1 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 0, 1, 0x20, 0x11 ), 0 );
    panel_hexdump_refresh ( &hd, &fx.disc );
    TEST_ASSERT ( hd.refresh_pending, "deferred" );
    TEST_ASSERT ( hd.data[0x20] != 0x11, "old data kept" );
    TEST_ASSERT ( panel_hexdump_write ( &hd, &fx.disc, &err, NULL ), "written" );
    TEST_ASSERT ( !hd.refresh_pending, "caught up after Write" );
    /* Write zapisuje jen změněné bajty přes čerstvě přečtený sektor (M1):
       změna jinde v témže sektoru zůstane */
    TEST_ASSERT_EQ_INT ( hd.data[0x20], 0x11 );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_MEM ( hd.data, raw, 256 );
    TEST_ASSERT_EQ_MEM ( hd.undo_data, raw, 256 );

    /* Revert (editace zůstane otevřená) */
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x2 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 0, 1, 0x21, 0x22 ), 0 );
    panel_hexdump_refresh ( &hd, &fx.disc );
    TEST_ASSERT ( hd.refresh_pending, "deferred" );
    panel_hexdump_revert_changes ( &hd, &fx.disc );
    TEST_ASSERT ( !hd.refresh_pending, "caught up after Revert" );
    TEST_ASSERT ( hd.edit_mode, "still editing" );
    TEST_ASSERT ( !hd.edit_dirty, "clean" );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_MEM ( hd.data, raw, 256 );
    TEST_ASSERT_EQ_MEM ( hd.undo_data, raw, 256 );

    /* Discard z Esc (#41) */
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x3 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 0, 1, 0x22, 0x33 ), 0 );
    panel_hexdump_refresh ( &hd, &fx.disc );
    TEST_ASSERT ( hd.refresh_pending, "deferred" );
    TEST_ASSERT ( !panel_hexdump_leave_edit ( &hd, &fx.disc ), "pending" );
    TEST_ASSERT_EQ_INT ( panel_hexdump_pending_discard ( &hd, &fx.disc ), HEXDUMP_PENDING_LEAVE_EDIT );
    TEST_ASSERT ( !hd.refresh_pending, "caught up after Discard" );
    TEST_ASSERT ( !hd.edit_mode, "closed" );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_MEM ( hd.data, raw, 256 );

    fx_close ( &fx );
    return 0;
}


/** @brief Chyba čtení při přepočtu editace bez změn: editace skončí, kurzor 0 (N21). */
static int test_hexdump_refresh_read_error_ends_edit ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    hd.cursor_pos = 0x40;
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT ( hd.edit_mode, "editing" );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 0x40 );

    /* stopa zmizela (např. zmenšený obraz): čtení selže */
    hd.track = (uint16_t) ( hd.max_track + 1 );
    panel_hexdump_refresh ( &hd, &fx.disc );
    TEST_ASSERT ( hd.read_error, "read error" );
    TEST_ASSERT ( !hd.is_loaded, "not loaded" );
    TEST_ASSERT ( !hd.edit_mode, "edit ended" );
    TEST_ASSERT_EQ_INT ( hd.data_size, 0 );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 0 );
    TEST_ASSERT ( !hd.refresh_pending, "nothing pending" );

    fx_close ( &fx );
    return 0;
}


/** @brief Kurzor se pohybuje šipkami, Home, End a Ctrl+Home, Ctrl+End i mimo editaci; PgDn listuje. */
static int test_hexdump_cursor_keys_outside_edit ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( !hd.edit_mode, "viewing" );
    st_HEXDUMP_KEYS k = keys_none ();
    k.right = true;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 1 );
    k = keys_none ();
    k.down = true;
    (void) key_send ( &hd, &fx.disc, k );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 17 );
    k = keys_none ();
    k.end = true;
    (void) key_send ( &hd, &fx.disc, k );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 31 );
    k = keys_none ();
    k.home = true;
    (void) key_send ( &hd, &fx.disc, k );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 16 );
    k = keys_none ();
    k.ctrl = true;
    k.end = true;
    (void) key_send ( &hd, &fx.disc, k );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 255 );
    k = keys_none ();
    k.ctrl = true;
    k.home = true;
    (void) key_send ( &hd, &fx.disc, k );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 0 );
    k = keys_none ();
    k.left = true;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_NONE );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 0 );

    /* PgDn: další sektor, kurzor zůstane; Ctrl+PgDn: další stopa */
    hd.cursor_pos = 0x21;
    k = keys_none ();
    k.page_down = true;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( hd.sector, 2 );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, 0x21 );
    k.ctrl = true;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( hd.track, 1 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );
    k = keys_none ();
    k.page_up = true;
    TEST_ASSERT_EQ_INT ( key_send ( &hd, &fx.disc, k ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( hd.track, 0 );
    TEST_ASSERT_EQ_INT ( hd.sector, 16 );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief M1: Write zapíše jen změněné bajty přes čerstvě přečtený sektor;
 *        souběžná změna jinde v témže sektoru (bez přepočtu) přežije.
 */
static int test_hexdump_write_merges_concurrent_change ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    uint8_t raw[256];

    /* Track/Sector: změna bajtu 0, mezitím zápis bajtu 0x40 mimo Hexdump bez přepočtu */
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x5 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0xA ), HEXDUMP_KEY_HANDLED );
    const uint8_t mine0 = hd.data[0];
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 0, 1, 0x40, 0x77 ), 0 );
    TEST_ASSERT ( hd.data[0x40] != 0x77, "buffer has old byte" );
    TEST_ASSERT ( panel_hexdump_write ( &hd, &fx.disc, &err, NULL ), "written" );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( raw[0], mine0 );
    TEST_ASSERT_EQ_INT ( raw[0x40], 0x77 );
    /* buffer i undo odpovídají disku po zápisu */
    TEST_ASSERT_EQ_MEM ( hd.data, raw, 256 );
    TEST_ASSERT_EQ_MEM ( hd.undo_data, raw, 256 );
    TEST_ASSERT ( !hd.edit_dirty, "clean" );

    /* Block, 2 sektory na blok: změna ve druhém sektoru, souběžná změna v obou */
    panel_hexdump_cancel_edit ( &hd );
    st_HEXDUMP_BLOCK_CONFIG cfg = hd.block_config;
    cfg.origin_track = 1;
    cfg.origin_sector = 1;
    cfg.first_block = 0;
    cfg.sectors_per_block = 2;
    cfg.sector_order = HEXDUMP_SECTOR_ORDER_ID;
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "config" );
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 0 ), "block 0" );
    TEST_ASSERT_EQ_INT ( hd.data_size, 512 );
    panel_hexdump_enter_edit ( &hd );
    hd.cursor_pos = 0x110;
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x1 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x2 ), HEXDUMP_KEY_HANDLED );
    const uint8_t mine110 = hd.data[0x110];
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 1, 1, 0x05, 0x55 ), 0 );
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 1, 2, 0x20, 0x66 ), 0 );
    TEST_ASSERT ( panel_hexdump_write ( &hd, &fx.disc, &err, NULL ), "block written" );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 1, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( raw[0x05], 0x55 );
    TEST_ASSERT_EQ_MEM ( hd.data, raw, 256 );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 1, 2, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( raw[0x10], mine110 );
    TEST_ASSERT_EQ_INT ( raw[0x20], 0x66 );
    TEST_ASSERT_EQ_MEM ( hd.data + 256, raw, 256 );
    TEST_ASSERT_EQ_MEM ( hd.undo_data + 256, raw, 256 );

    fx_close ( &fx );
    return 0;
}


/** @brief Počet zbývajících úspěšných zápisů driveru s injektovanou chybou (fail_write_cb()). */
static int s_writes_left;

/** @brief Původní zápisový callback paměťového driveru (volá ho fail_write_cb()). */
static generic_driver_write_cb s_orig_write_cb;


/**
 * @brief Zápisový callback s injektovanou chybou: prvních s_writes_left zápisů projde, další selžou.
 *
 * @param h            Handler.
 * @param offset       Offset zápisu.
 * @param buffer       Data.
 * @param count_bytes  Počet bajtů.
 * @param writelen     Výstup: zapsaná délka (při chybě 0).
 * @return Výsledek původního callbacku, nebo EXIT_FAILURE po vyčerpání čítače.
 * @note Vedlejší efekt: sníží s_writes_left.
 */
static int fail_write_cb ( st_HANDLER *h, uint32_t offset, void *buffer, uint32_t count_bytes, uint32_t *writelen )
{
    if ( s_writes_left <= 0 ) {
        if ( writelen ) *writelen = 0;
        return EXIT_FAILURE;
    }
    s_writes_left--;
    return s_orig_write_cb ( h, offset, buffer, count_bytes, writelen );
}


/**
 * @brief Final I1: blok přes hranu stopy, zápis druhého sektoru selže; Write ohlásí zápis (disk_written) i chybu.
 *
 * Blok 0 začíná na T0/S16 (poslední sektor stopy 0) a pokračuje T1/S1.
 * Driver nechá projít jen první zápis sektoru: T0/S16 se zapíše, T1/S1 ne.
 * Výstup `disk_written` musí být true (session se označí jako změněná),
 * výsledek false s otevřeným chybovým modálem a editace zůstane se změnami.
 * Chyba před prvním zápisem (stopa za koncem disku) dává `disk_written` false.
 */
static int test_hexdump_write_partial_block_reports_written ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_HEXDUMP_BLOCK_CONFIG cfg = hd.block_config;
    cfg.origin_track = 0;
    cfg.origin_sector = 16;
    cfg.first_block = 0;
    cfg.sectors_per_block = 2;
    cfg.sector_order = HEXDUMP_SECTOR_ORDER_ID;
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "config" );
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 0 ), "block 0" );
    TEST_ASSERT_EQ_INT ( hd.data_size, 512 );
    TEST_ASSERT_EQ_INT ( hd.span_count, 2 );

    uint8_t before0[256], before1[256], raw[256];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 16, before0 ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 1, 1, before1 ), EXIT_SUCCESS );

    /* změna v obou sektorech bloku */
    panel_hexdump_enter_edit ( &hd );
    hd.cursor_pos = 0x00;
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x3 ), HEXDUMP_KEY_HANDLED );
    hd.cursor_pos = 0x100;
    hd.cursor_high_nibble = true;
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x4 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( hd.edit_dirty, "dirty" );

    /* driver: první zápis projde, druhý selže */
    st_DRIVER failing = *(st_DRIVER *) fx.disc.handler->driver;
    void *orig_driver = fx.disc.handler->driver;
    s_orig_write_cb = failing.write_cb;
    failing.write_cb = fail_write_cb;
    s_writes_left = 1;
    fx.disc.handler->driver = &failing;

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    bool written = false;
    const bool ok = panel_hexdump_write ( &hd, &fx.disc, &err, &written );
    fx.disc.handler->driver = orig_driver;

    TEST_ASSERT ( !ok, "write fails on the second sector" );
    TEST_ASSERT ( written, "disk_written: the first sector was written" );
    TEST_ASSERT ( err.open, "error modal open" );
    TEST_ASSERT_EQ_STR ( err.title_msgid, "Write failed" );
    TEST_ASSERT ( hd.edit_mode && hd.edit_dirty, "edit and changes stay" );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 16, raw ), EXIT_SUCCESS );
    TEST_ASSERT ( memcmp ( raw, before0, sizeof ( raw ) ) != 0, "T0/S16 written" );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 1, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_MEM ( raw, before1, sizeof ( raw ) );

    /* chyba před prvním zápisem: disk_written zůstane false */
    panel_hexdump_cancel_edit ( &hd );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 0, 1 ), "track/sector mode" );
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x5 ), HEXDUMP_KEY_HANDLED );
    hd.track = (uint16_t) ( hd.max_track + 1 );
    memset ( &err, 0, sizeof ( err ) );
    written = true;
    TEST_ASSERT ( !panel_hexdump_write ( &hd, &fx.disc, &err, &written ), "write fails" );
    TEST_ASSERT ( !written, "nothing written before the failure" );

    /* úspěch: disk_written true */
    hd.track = 0;
    written = false;
    TEST_ASSERT ( panel_hexdump_write ( &hd, &fx.disc, &err, &written ), "written" );
    TEST_ASSERT ( written, "disk_written on success" );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief M9: s neuloženou editací neplatný cíl (okraj disku, blok mimo disk)
 *        ani stejný cíl #41 neotevře; platný cíl ano.
 */
static int test_hexdump_nav_invalid_target_no_pending ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x7 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( hd.edit_dirty, "dirty" );

    /* okraj disku: PgUp na prvním sektoru, Ctrl+PgUp na stopě 0 */
    TEST_ASSERT ( !nav_page ( &hd, &fx.disc, -1 ), "PgUp at start" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
    TEST_ASSERT ( !nav_page_track ( &hd, &fx.disc, -1 ), "Ctrl+PgUp at start" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );

    /* stejný cíl: GOTO na aktuální stopu a sektor, i po oříznutí */
    TEST_ASSERT ( !nav_goto ( &hd, &fx.disc, 0, 1 ), "same target" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
    TEST_ASSERT ( !nav_goto ( &hd, &fx.disc, 0, 0 ), "clamped to same" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );

    /* stejný režim */
    st_HEXDUMP_NAV n;
    memset ( &n, 0, sizeof ( n ) );
    n.kind = HEXDUMP_NAV_MODE;
    n.mode = HEXDUMP_ADDR_TRACK_SECTOR;
    TEST_ASSERT ( !panel_hexdump_navigate ( &hd, &fx.disc, &n ), "same mode" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );

    /* editace a změna zůstaly */
    TEST_ASSERT ( hd.edit_mode, "still editing" );
    TEST_ASSERT ( hd.edit_dirty, "still dirty" );

    /* platný cíl čeká na #41 */
    TEST_ASSERT ( !nav_goto ( &hd, &fx.disc, 0, 2 ), "pending" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NAV );
    panel_hexdump_pending_cancel ( &hd );

    /* režim Block: blok mimo disk se změnou #41 neotevře, platný blok ano */
    panel_hexdump_cancel_edit ( &hd );
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 0 ), "block 0" );
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x7 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( !nav_block ( &hd, &fx.disc, 100000 ), "out of range" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
    TEST_ASSERT ( !nav_block ( &hd, &fx.disc, -1 ), "negative block" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
    TEST_ASSERT ( !nav_block ( &hd, &fx.disc, 0 ), "same block" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
    TEST_ASSERT ( !nav_block ( &hd, &fx.disc, 1 ), "pending" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NAV );
    TEST_ASSERT_EQ_INT ( hd.pending_nav.block, 1 );

    /* bez editace: GOTO na stejný cíl je bez pohybu */
    panel_hexdump_pending_cancel ( &hd );
    panel_hexdump_cancel_edit ( &hd );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 3, 4 ), "goto 3/4" );
    TEST_ASSERT ( !nav_goto ( &hd, &fx.disc, 3, 4 ), "same target without edit" );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief Předvolba CP/M Blocks na P-CP/M80 10x512 (sds400): blok přechází ze strany 1 na stranu 0 válce.
 *
 * Blok 2 = abs. 3 ID 9, 10 a abs. 2 ID 11, 12 (bug 2026-12-14-005); čtení i Write jdou sektor
 * po sektoru přes panel_hexdump_cpm_sector_at(), ne lineárně po ID na jedné stopě.
 * Hexdump ukazuje surová (na médiu invertovaná) data, Auto inverze platí jen pro stopy 16x256.
 */
static int test_hexdump_cpm_blocks_pcpm80_10 ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_PCPM80_10 ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_HEXDUMP_BLOCK_CONFIG saved = hd.block_config;
    panel_hexdump_preset_cpm ( &hd, &fx.detect.cpm_dpb );
    st_HEXDUMP_BLOCK_CONFIG cfg = hd.block_config;
    hd.block_config = saved;
    TEST_ASSERT ( cfg.cpm_map, "library mapping" );
    TEST_ASSERT_EQ_INT ( cfg.origin_track, 3 );
    TEST_ASSERT_EQ_INT ( cfg.sectors_per_block, 4 );

    uint16_t t, s;
    TEST_ASSERT ( panel_hexdump_cpm_sector_at ( &cfg, 2, 2, 79, &t, &s ), "block 2 index 2" );
    TEST_ASSERT_EQ_INT ( t, 2 ); TEST_ASSERT_EQ_INT ( s, 11 );
    TEST_ASSERT ( !panel_hexdump_cpm_sector_at ( &cfg, 192, 0, 79, &t, &s ), "block past DSM" );
    TEST_ASSERT ( !panel_hexdump_cpm_sector_at ( &cfg, 2, -1, 79, &t, &s ), "negative index" );
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "config" );

    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 3, 9, 0x00, 0xA9 ), 0 );
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 2, 11, 0x00, 0xB1 ), 0 );
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 2, 12, 0x00, 0xB2 ), 0 );

    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 2 ), "block 2" );
    TEST_ASSERT_EQ_INT ( hd.track, 3 );
    TEST_ASSERT_EQ_INT ( hd.sector, 9 );
    TEST_ASSERT_EQ_INT ( hd.data_size, 2048 );
    TEST_ASSERT_EQ_INT ( hd.data[0], 0xA9 );
    TEST_ASSERT_EQ_INT ( hd.data[1024], 0xB1 );
    TEST_ASSERT_EQ_INT ( hd.data[1536], 0xB2 );
    TEST_ASSERT_EQ_INT ( hd.data[512 + 1], 0x1A );   /* ID 10 nezměněný, surová výplň */

    /* Write: třetí sektor bloku = abs 2, ID 11 */
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT ( hd.edit_mode, "edit" );
    hd.data[1024 + 9] = 0x6D;
    hd.edit_dirty = true;
    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    TEST_ASSERT ( panel_hexdump_write ( &hd, &fx.disc, &err, NULL ), "write" );
    uint8_t sec[512];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 2, 11, sec ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( sec[9], 0x6D );
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 3, 11 - 10, sec ), EXIT_SUCCESS );
    TEST_ASSERT ( sec[9] != 0x6D, "abs 3 ID 1 untouched" );
    /* knihovna čte invertovaně: tentýž bajt jako ~0x6D */
    uint8_t blk[2048];
    TEST_ASSERT_EQ_INT ( mzdsk_cpm_read_block ( &fx.disc, &fx.detect.cpm_dpb, 2, blk, sizeof ( blk ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( blk[1024 + 9], (uint8_t) ~0x6D );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief Předvolba CP/M Blocks na P-CP/M80 adresuje bloky v pořadí stop knihovny (bug 2026-04-22-002).
 *
 * Blok 78 leží na abs. stopě 79 (strana 1, poslední cylindr), blok 155 na abs. 3;
 * čtení i Write jdou na totéž místo jako mzdsk_cpm_block_to_physical(). Ruční změna
 * počátku mapování knihovnou vypne (generické lineární adresování).
 */
static int test_hexdump_cpm_blocks_pcpm80 ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_PCPM80 ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_HEXDUMP_BLOCK_CONFIG saved = hd.block_config;
    panel_hexdump_preset_cpm ( &hd, &fx.detect.cpm_dpb );
    st_HEXDUMP_BLOCK_CONFIG cfg = hd.block_config;
    hd.block_config = saved;
    TEST_ASSERT ( cfg.cpm_map, "library mapping" );
    TEST_ASSERT_EQ_INT ( cfg.origin_track, 2 );
    TEST_ASSERT_EQ_INT ( cfg.sectors_per_block, 4 );
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "config" );

    /* značky na místech, kde leží bloky 78 (abs 79, S1) a 155 (abs 3, S5) */
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 79, 1, 0x00, 0xA7 ), 0 );
    TEST_ASSERT_EQ_INT ( poke_raw ( &fx.disc, 3, 5, 0x00, 0xB3 ), 0 );

    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 78 ), "block 78" );
    TEST_ASSERT_EQ_INT ( hd.track, 79 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );
    TEST_ASSERT_EQ_INT ( hd.data_size, 2048 );
    TEST_ASSERT_EQ_INT ( hd.data[0], 0xA7 );

    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 155 ), "block 155" );
    TEST_ASSERT_EQ_INT ( hd.track, 3 );
    TEST_ASSERT_EQ_INT ( hd.sector, 5 );
    TEST_ASSERT_EQ_INT ( hd.data[0], 0xB3 );

    /* blok 156 je za DSM: mimo datovou oblast */
    TEST_ASSERT ( !nav_block ( &hd, &fx.disc, 156 ) || hd.out_of_range, "block 156 outside" );

    /* Write bloku 78: poslední sektor bloku = abs 79, S4 */
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 78 ), "block 78 again" );
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT ( hd.edit_mode, "edit" );
    hd.data[3 * 512 + 7] = 0x5C;
    hd.edit_dirty = true;
    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    TEST_ASSERT ( panel_hexdump_write ( &hd, &fx.disc, &err, NULL ), "write" );
    uint8_t sec[512];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 79, 4, sec ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( sec[7], 0x5C );
    uint8_t blk[2048];
    TEST_ASSERT_EQ_INT ( mzdsk_cpm_read_block ( &fx.disc, &fx.detect.cpm_dpb, 78, blk, sizeof ( blk ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( blk[3 * 512 + 7], 0x5C );

    /* ruční změna počátku: generické lineární adresování */
    cfg = hd.block_config;
    cfg.origin_track = 4;
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "manual" );
    TEST_ASSERT ( !hd.block_config.cpm_map, "manual origin drops library mapping" );

    /* SD předvolba mapování knihovnou nepotřebuje */
    st_MZDSK_CPM_DPB sd;
    mzdsk_cpm_init_dpb ( &sd, MZDSK_CPM_FORMAT_SD );
    panel_hexdump_preset_cpm ( &hd, &sd );
    TEST_ASSERT ( !hd.block_config.cpm_map, "SD linear" );
    TEST_ASSERT_EQ_INT ( hd.block_config.origin_track, 4 );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief Konfigurace bloku: bez změn ji změní a blok přečte znovu (editace
 *        bez změn skončí), s neuloženou editací ji odmítne.
 */
static int test_hexdump_set_block_config ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 0 ), "block mode" );
    TEST_ASSERT_EQ_INT ( hd.data_size, 256 );

    st_HEXDUMP_BLOCK_CONFIG cfg = hd.block_config;
    cfg.sectors_per_block = 2;
    cfg.origin_track = 2;
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "applied" );
    TEST_ASSERT ( !hd.edit_mode, "clean edit ended" );
    TEST_ASSERT_EQ_INT ( hd.data_size, 512 );
    TEST_ASSERT_EQ_INT ( hd.track, 2 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );

    /* meze: sectors_per_block 1..8, origin_sector >= 1, origin_track <= max_track */
    cfg.sectors_per_block = 99;
    cfg.origin_sector = 0;
    cfg.origin_track = 9999;
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "clamped" );
    TEST_ASSERT_EQ_INT ( hd.block_config.sectors_per_block, PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK );
    TEST_ASSERT_EQ_INT ( hd.block_config.origin_sector, 1 );
    TEST_ASSERT_EQ_INT ( hd.block_config.origin_track, hd.max_track );
    cfg.sectors_per_block = 0;
    cfg.origin_track = 0;
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "clamped low" );
    TEST_ASSERT_EQ_INT ( hd.block_config.sectors_per_block, 1 );

    /* s neuloženou editací odmítnuto, nic se nezmění */
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x9 ), HEXDUMP_KEY_HANDLED );
    const st_HEXDUMP_BLOCK_CONFIG before = hd.block_config;
    cfg.sectors_per_block = 4;
    TEST_ASSERT ( !panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "refused" );
    TEST_ASSERT_EQ_INT ( hd.block_config.sectors_per_block, before.sectors_per_block );
    TEST_ASSERT ( hd.edit_dirty, "edit kept" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );

    /* v režimu Track/Sector se jen uloží, data se nečtou */
    panel_hexdump_cancel_edit ( &hd );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 3, 2 ), "goto" );
    cfg.sectors_per_block = 3;
    TEST_ASSERT ( panel_hexdump_set_block_config ( &hd, &fx.disc, &cfg ), "stored" );
    TEST_ASSERT_EQ_INT ( hd.block_config.sectors_per_block, 3 );
    TEST_ASSERT_EQ_INT ( hd.track, 3 );
    TEST_ASSERT_EQ_INT ( hd.sector, 2 );
    TEST_ASSERT_EQ_INT ( hd.data_size, 256 );

    fx_close ( &fx );
    return 0;
}


/** @brief M4: ruční inverze se stejnou hodnotou (vypnutí čipu Auto) drží hodnotu a vypne Auto. */
static int test_hexdump_auto_off_keeps_invert ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( hd.invert_auto, "auto" );
    TEST_ASSERT ( hd.invert, "FSMZ track inverted" );
    panel_hexdump_set_invert ( &hd, hd.invert );
    TEST_ASSERT ( !hd.invert_auto, "auto off" );
    TEST_ASSERT ( hd.invert, "value kept" );
    panel_hexdump_set_invert_auto ( &hd, &fx.disc );
    TEST_ASSERT ( hd.invert_auto, "auto again" );

    fx_close ( &fx );
    return 0;
}


/** @brief N13: důvody zakázání akcí lišty (busy, chyba čtení, bez změn, neuložená editace). */
static int test_hexdump_action_disabled_reason ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );

    /* prohlížení s daty: Edit, Get, Put a Origin povolené; Write a Revert bez změn ne */
    TEST_ASSERT ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_EDIT, false ) == NULL, "edit" );
    TEST_ASSERT ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_GET, false ) == NULL, "get" );
    TEST_ASSERT ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_PUT, false ) == NULL, "put" );
    TEST_ASSERT ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_ORIGIN, false ) == NULL, "origin" );
    TEST_ASSERT_EQ_STR ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_WRITE, false ), "No changes to write." );
    TEST_ASSERT_EQ_STR ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_REVERT, false ), "No changes to revert." );

    /* busy (obrana): Get, Put a Write zakázané s textem úlohy */
    const char *busy_tip = "Not available while the disk is being defragmented.";
    TEST_ASSERT_EQ_STR ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_GET, true ), busy_tip );
    TEST_ASSERT_EQ_STR ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_PUT, true ), busy_tip );

    /* editace se změnou: Write a Revert povolené, Origin ne; busy zakáže Write */
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x1 ), HEXDUMP_KEY_HANDLED );
    TEST_ASSERT ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_WRITE, false ) == NULL, "write" );
    TEST_ASSERT ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_REVERT, false ) == NULL, "revert" );
    TEST_ASSERT_EQ_STR ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_WRITE, true ), busy_tip );
    TEST_ASSERT_EQ_STR ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_ORIGIN, false ),
                         "Write or revert the changes first." );
    /* vypnutí editace jde vždy (se změnou přes #41) */
    TEST_ASSERT ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_EDIT, false ) == NULL, "leave edit" );
    panel_hexdump_cancel_edit ( &hd );

    /* chyba čtení a blok mimo disk: Edit zakázaný s důvodem */
    hd.track = (uint16_t) ( hd.max_track + 1 );
    panel_hexdump_read_sector ( &hd, &fx.disc );
    TEST_ASSERT ( hd.read_error, "read error" );
    TEST_ASSERT_EQ_STR ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_EDIT, false ),
                         "The sector could not be read." );
    TEST_ASSERT ( nav_block ( &hd, &fx.disc, 100000 ), "out of range" );
    TEST_ASSERT_EQ_STR ( panel_hexdump_action_disabled_reason ( &hd, HEXDUMP_ACT_EDIT, false ),
                         "The block is outside the disk." );

    TEST_ASSERT ( panel_hexdump_action_disabled_reason ( NULL, HEXDUMP_ACT_EDIT, false ) != NULL, "NULL" );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief V03: přepínač inspektoru ukazuje skutečný stav; v úzké ploše je vypnutý a zakázaný (volba zůstane).
 */
static int test_hexdump_inspector_toggle_state ( void )
{
    static st_PANEL_HEXDUMP_DATA hd;
    memset ( &hd, 0, sizeof ( hd ) );
    const float wide = (float) PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W;
    const float narrow = wide - 1.0f;

    hd.inspector_on = true;
    st_PANEL_HEXDUMP_INSP_TOGGLE t = panel_hexdump_inspector_toggle ( &hd, wide );
    TEST_ASSERT ( t.on && t.enabled && !t.narrow, "wide, on" );
    t = panel_hexdump_inspector_toggle ( &hd, narrow );
    TEST_ASSERT ( !t.on, "narrow: drawn off although the user choice is on" );
    TEST_ASSERT ( !t.enabled && t.narrow, "narrow: disabled with the reason" );
    TEST_ASSERT ( hd.inspector_on, "user choice kept" );

    hd.inspector_on = false;
    t = panel_hexdump_inspector_toggle ( &hd, wide );
    TEST_ASSERT ( !t.on && t.enabled && !t.narrow, "wide, off" );
    t = panel_hexdump_inspector_toggle ( &hd, narrow );
    TEST_ASSERT ( !t.on && !t.enabled && t.narrow, "narrow, off" );

    t = panel_hexdump_inspector_toggle ( NULL, wide );
    TEST_ASSERT ( !t.on && !t.enabled, "NULL" );
    return 0;
}


/** @brief M3: šířka řádku je jedna konstanta pro model i render. */
static int test_hexdump_cols_constant ( void )
{
    TEST_ASSERT_EQ_INT ( PANEL_HEXDUMP_COLS, 16 );
    return 0;
}


/** @brief Šířky lišty pro test_hexdump_toolbar_plan (en editace při měřítku 1,0, zaokrouhlené). */
static st_PANEL_HEXDUMP_TB_WIDTHS tb_widths ( void )
{
    st_PANEL_HEXDUMP_TB_WIDTHS w;
    w.nav_w = 600.0f;
    w.actions_w = 420.0f;
    w.toggle_w = 28.0f;
    w.row_join_w = 17.0f;
    w.group_gap = 16.0f;
    w.save_revert = 60.0f;
    w.save_get_put = 90.0f;
    w.save_info = 80.0f;
    w.save_labels = 110.0f;
    return w;
}


/** @brief Lišta: jeden řádek se zkracuje po krocích N1 (Revert, Get a Put, text pozice, popisky), teprve když nestačí ani krok 4, akce se zalomí (ruling úzké lišty). */
static int test_hexdump_toolbar_plan ( void )
{
    const st_PANEL_HEXDUMP_TB_WIDTHS w = tb_widths ();
    /* plná šířka 600 + 17 + 420 + 16 + 28 = 1081 */
    st_PANEL_HEXDUMP_TB_PLAN p = panel_hexdump_toolbar_plan ( 1081.0f, &w );
    TEST_ASSERT ( !p.wrap && p.level == 0, "full width fits" );
    TEST_ASSERT ( !p.icons_get_put && !p.info_in_tip && !p.labels_in_tip && !p.revert_icon, "no steps" );

    /* krok 1: Revert jen ikona (1081 - 60 = 1021) */
    p = panel_hexdump_toolbar_plan ( 1021.0f, &w );
    TEST_ASSERT ( !p.wrap && p.level == 1 && p.revert_icon && !p.icons_get_put, "step 1 revert" );

    /* krok 2: Get a Put jen ikony (1021 - 90 = 931) */
    p = panel_hexdump_toolbar_plan ( 931.0f, &w );
    TEST_ASSERT ( !p.wrap && p.level == 2 && p.icons_get_put && !p.info_in_tip, "step 2 get put" );

    /* krok 3: text pozice do bubliny (931 - 80 = 851) */
    p = panel_hexdump_toolbar_plan ( 851.0f, &w );
    TEST_ASSERT ( !p.wrap && p.level == 3 && p.info_in_tip && !p.labels_in_tip, "step 3 info" );

    /* po všech krocích 1081 - 340 = 741 */
    p = panel_hexdump_toolbar_plan ( 741.0f, &w );
    TEST_ASSERT ( !p.wrap && p.level == 4 && p.revert_icon && p.labels_in_tip, "step 4 still one row" );

    /* 740: zalomení; řádek 1 = 600 + 16 + 28 = 644 se vejde bez kroků 3 a 4, řádek 2 = 420 také (M1) */
    p = panel_hexdump_toolbar_plan ( 740.0f, &w );
    TEST_ASSERT ( p.wrap && p.level == 4, "wrap" );
    TEST_ASSERT ( !p.info_in_tip && !p.labels_in_tip && !p.icons_get_put && !p.revert_icon, "rows fit without steps" );

    /* 600: řádek 1 potřebuje krok 3 (644 - 80 = 564), řádek 2 nic */
    p = panel_hexdump_toolbar_plan ( 600.0f, &w );
    TEST_ASSERT ( p.wrap && p.info_in_tip && !p.labels_in_tip, "row 1 step 3" );
    TEST_ASSERT ( !p.revert_icon && !p.icons_get_put, "row 2 no steps" );

    /* 400: řádek 1 kroky 3 a 4 (454 > 400), řádek 2 jen krok 1 (420 - 60 = 360) */
    p = panel_hexdump_toolbar_plan ( 400.0f, &w );
    TEST_ASSERT ( p.wrap && p.info_in_tip && p.labels_in_tip && p.revert_icon && !p.icons_get_put, "steps per row" );

    /* 300: řádek 2 i krok 2 (420 - 150 = 270) */
    p = panel_hexdump_toolbar_plan ( 300.0f, &w );
    TEST_ASSERT ( p.wrap && p.revert_icon && p.icons_get_put, "row 2 steps 1 and 2" );

    p = panel_hexdump_toolbar_plan ( 100.0f, NULL );
    TEST_ASSERT ( !p.wrap && p.level == 0, "NULL widths" );
    return 0;
}


/** @brief Inspektor: zapnutý od šířky plochy 908 logických px (PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W), vypnutý nikdy. */
static int test_hexdump_inspector_shown ( void )
{
    static st_PANEL_HEXDUMP_DATA hd;
    memset ( &hd, 0, sizeof ( hd ) );
    hd.inspector_on = true;
    TEST_ASSERT_EQ_INT ( PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W, 908 );
    TEST_ASSERT ( panel_hexdump_inspector_shown ( &hd, 908.0f ), "908" );
    TEST_ASSERT ( !panel_hexdump_inspector_shown ( &hd, 907.0f ), "907" );
    hd.inspector_on = false;
    TEST_ASSERT ( !panel_hexdump_inspector_shown ( &hd, 1280.0f ), "off" );
    TEST_ASSERT ( !panel_hexdump_inspector_shown ( NULL, 1280.0f ), "NULL" );
    return 0;
}


/**
 * @brief M4 D6 a bug 2026-12-13-002: stráž Open, Reload, zavření a ukončení odloží akci na #41 jen
 *        s neuloženou editací; Discard vrátí druh.
 */
static int test_hexdump_request_replace_blocks_dirty_edit ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( !panel_hexdump_request_replace ( NULL, HEXDUMP_PENDING_OPEN ), "NULL model" );
    TEST_ASSERT ( !panel_hexdump_request_replace ( &hd, HEXDUMP_PENDING_OPEN ), "no edit" );
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT ( !panel_hexdump_request_replace ( &hd, HEXDUMP_PENDING_OPEN ), "edit without changes" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );

    const en_HEXDUMP_PENDING kinds[4] = { HEXDUMP_PENDING_OPEN, HEXDUMP_PENDING_RELOAD,
                                          HEXDUMP_PENDING_CLOSE, HEXDUMP_PENDING_EXIT };
    for ( int i = 0; i < 4; i++ ) {
        panel_hexdump_enter_edit ( &hd );
        const uint8_t orig = hd.data[0];
        TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x1 ), HEXDUMP_KEY_HANDLED );
        /* jiný druh než OPEN, RELOAD, CLOSE a EXIT stráž neuzná */
        TEST_ASSERT ( !panel_hexdump_request_replace ( &hd, HEXDUMP_PENDING_SAVE ), "SAVE is not a replace" );
        TEST_ASSERT ( !panel_hexdump_request_replace ( &hd, HEXDUMP_PENDING_NAV ), "NAV is not a replace" );
        TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
        TEST_ASSERT ( panel_hexdump_request_replace ( &hd, kinds[i] ), "blocked" );
        TEST_ASSERT_EQ_INT ( hd.pending, kinds[i] );
        TEST_ASSERT_EQ_INT ( panel_hexdump_pending_discard ( &hd, &fx.disc ), kinds[i] );
        TEST_ASSERT ( !hd.edit_mode, "edit discarded" );
        TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
        TEST_ASSERT_EQ_INT ( hd.data[0], orig );
    }

    fx_close ( &fx );
    return 0;
}


/**
 * @brief M4 D6: Write v #41 u OPEN zapíše změnu na disk, vrátí OPEN a editace zůstane bez změn;
 *        u RELOAD Write není (ruling D6), pending_write nic nezapíše a RELOAD nechá čekat.
 */
static int test_hexdump_pending_write_then_replace ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );

    /* bez čekajícího OPEN nic nezapíše */
    bool written = true;
    TEST_ASSERT_EQ_INT ( panel_hexdump_pending_write ( &hd, &fx.disc, &err, &written ), HEXDUMP_PENDING_NONE );
    TEST_ASSERT ( !written, "nothing written without pending" );

    panel_hexdump_enter_edit ( &hd );
    const uint8_t want = (uint8_t) ( hd.data[0x10] ^ 0xFF );
    hd.data[0x10] = want;
    hd.edit_dirty = true;

    /* čekající SAVE pending_write nemění */
    TEST_ASSERT ( panel_hexdump_request_save ( &hd, false ), "save blocked" );
    TEST_ASSERT_EQ_INT ( panel_hexdump_pending_write ( &hd, &fx.disc, &err, &written ), HEXDUMP_PENDING_NONE );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_SAVE );
    TEST_ASSERT ( hd.edit_dirty, "SAVE pending untouched" );
    panel_hexdump_pending_cancel ( &hd );

    /* RELOAD Write nemá: nic se nezapíše, RELOAD dál čeká na Cancel nebo Discard */
    uint8_t before[256];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, before ), EXIT_SUCCESS );
    TEST_ASSERT ( panel_hexdump_request_replace ( &hd, HEXDUMP_PENDING_RELOAD ), "reload blocked" );
    written = true;
    TEST_ASSERT_EQ_INT ( panel_hexdump_pending_write ( &hd, &fx.disc, &err, &written ), HEXDUMP_PENDING_NONE );
    TEST_ASSERT ( !written, "RELOAD: nothing written" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_RELOAD );
    TEST_ASSERT ( hd.edit_dirty, "RELOAD: edit kept" );
    TEST_ASSERT ( !err.open, "RELOAD: no error modal" );
    uint8_t after[256];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, after ), EXIT_SUCCESS );
    TEST_ASSERT ( memcmp ( before, after, sizeof ( before ) ) == 0, "RELOAD: disk unchanged" );
    panel_hexdump_pending_cancel ( &hd );

    TEST_ASSERT ( panel_hexdump_request_replace ( &hd, HEXDUMP_PENDING_OPEN ), "open blocked" );
    written = false;
    TEST_ASSERT_EQ_INT ( panel_hexdump_pending_write ( &hd, &fx.disc, &err, &written ), HEXDUMP_PENDING_OPEN );
    TEST_ASSERT ( written, "disk written" );
    TEST_ASSERT ( !err.open, "no error modal" );
    TEST_ASSERT ( !hd.edit_dirty, "clean" );
    TEST_ASSERT ( hd.edit_mode, "still editing" );
    TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
    uint8_t raw[256];
    TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, raw ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( raw[0x10], want );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief Bug 2026-12-13-002: Cancel v #41 u čekajícího zavření (CLOSE) i ukončení (EXIT) akci zruší
 *        a editaci nechá; Write zapíše změnu a vrátí čekající druh, editace zůstane bez změn.
 */
static int test_hexdump_pending_write_close_exit ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );

    const en_HEXDUMP_PENDING kinds[2] = { HEXDUMP_PENDING_CLOSE, HEXDUMP_PENDING_EXIT };
    for ( int i = 0; i < 2; i++ ) {
        panel_hexdump_enter_edit ( &hd );
        const int off = 0x20 + i;
        const uint8_t want = (uint8_t) ( hd.data[off] ^ 0xFF );
        hd.data[off] = want;
        hd.edit_dirty = true;
        /* Cancel: akce zanikne, editace i změna zůstanou */
        TEST_ASSERT ( panel_hexdump_request_replace ( &hd, kinds[i] ), "blocked" );
        panel_hexdump_pending_cancel ( &hd );
        TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
        TEST_ASSERT ( hd.edit_mode && hd.edit_dirty, "Cancel keeps the edit" );
        TEST_ASSERT_EQ_INT ( hd.data[off], want );
        TEST_ASSERT ( panel_hexdump_request_replace ( &hd, kinds[i] ), "blocked" );
        bool written = false;
        TEST_ASSERT_EQ_INT ( panel_hexdump_pending_write ( &hd, &fx.disc, &err, &written ), kinds[i] );
        TEST_ASSERT ( written, "disk written" );
        TEST_ASSERT ( !err.open, "no error modal" );
        TEST_ASSERT ( !hd.edit_dirty, "clean" );
        TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
        uint8_t raw[256];
        TEST_ASSERT_EQ_INT ( dsk_read_sector ( fx.disc.handler, 0, 1, raw ), EXIT_SUCCESS );
        TEST_ASSERT_EQ_INT ( raw[off], want );
    }

    fx_close ( &fx );
    return 0;
}


/**
 * @brief M4 D6 a bug 2026-12-13-002: neúspěšný Write v #41 u OPEN, CLOSE i EXIT otevře chybový modál, akce
 *        zanikne, editace a změna zůstanou.
 */
static int test_hexdump_pending_write_error_keeps_edit ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x2 ), HEXDUMP_KEY_HANDLED );
    const uint8_t changed = hd.data[0];

    /* stopa za koncem disku (40 stop, 1 strana): zápis selže (vzor test_hexdump_write_error_keeps_edit);
       stejně pro Open, zavření i ukončení (bug 2026-12-13-002) */
    hd.track = (uint16_t) ( hd.max_track + 1 );
    const en_HEXDUMP_PENDING kinds[3] = { HEXDUMP_PENDING_OPEN, HEXDUMP_PENDING_CLOSE, HEXDUMP_PENDING_EXIT };
    for ( int i = 0; i < 3; i++ ) {
        TEST_ASSERT ( panel_hexdump_request_replace ( &hd, kinds[i] ), "action blocked" );

        st_MZDISK_ERROR_DIALOG err;
        memset ( &err, 0, sizeof ( err ) );
        bool written = true;
        TEST_ASSERT_EQ_INT ( panel_hexdump_pending_write ( &hd, &fx.disc, &err, &written ), HEXDUMP_PENDING_NONE );
        TEST_ASSERT ( !written, "nothing written" );
        TEST_ASSERT ( err.open, "error modal open" );
        TEST_ASSERT_NOT_NULL ( err.title_msgid );
        TEST_ASSERT_EQ_STR ( err.title_msgid, "Write failed" );
        TEST_ASSERT ( hd.edit_mode, "still editing" );
        TEST_ASSERT ( hd.edit_dirty, "still dirty" );
        TEST_ASSERT_EQ_INT ( hd.pending, HEXDUMP_PENDING_NONE );
        TEST_ASSERT_EQ_INT ( hd.data[0], changed );
    }

    fx_close ( &fx );
    return 0;
}


/**
 * @brief M4 D6: přenačtení panelů bez editace = init (T0/S1); s neuloženou editací pozice, data,
 *        editace i kurzor zůstanou a nastaví se refresh_pending.
 */
static int test_hexdump_reload_keeps_dirty_edit ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( open_fsmz ( &fx ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 1, 3 ), "goto T1/S3" );
    panel_hexdump_reload ( &hd, &fx.disc );
    TEST_ASSERT_EQ_INT ( hd.track, 0 );
    TEST_ASSERT_EQ_INT ( hd.sector, 1 );
    TEST_ASSERT ( !hd.refresh_pending, "no pending without edit" );

    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, 1, 3 ), "goto T1/S3" );
    panel_hexdump_enter_edit ( &hd );
    hd.cursor_pos = 0x21;
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x7 ), HEXDUMP_KEY_HANDLED );
    static uint8_t before[PANEL_HEXDUMP_MAX_DATA];
    memcpy ( before, hd.data, hd.data_size );
    const uint16_t size = hd.data_size;
    const int cursor = hd.cursor_pos;
    const uint16_t max_track = hd.max_track;

    panel_hexdump_reload ( &hd, &fx.disc );
    TEST_ASSERT_EQ_INT ( hd.track, 1 );
    TEST_ASSERT_EQ_INT ( hd.sector, 3 );
    TEST_ASSERT_EQ_INT ( hd.data_size, size );
    TEST_ASSERT_EQ_MEM ( hd.data, before, size );
    TEST_ASSERT ( hd.edit_mode, "still editing" );
    TEST_ASSERT ( hd.edit_dirty, "still dirty" );
    TEST_ASSERT ( hd.refresh_pending, "refresh pending" );
    TEST_ASSERT_EQ_INT ( hd.cursor_pos, cursor );
    TEST_ASSERT_EQ_INT ( hd.max_track, max_track );

    fx_close ( &fx );
    return 0;
}


/**
 * @brief M4 D6: přenačtení po Shrink s neuloženou editací na zmizelé stopě - limity nové geometrie,
 *        editace zůstane; Write pak selže chybovým modálem a změna v data[] zůstane.
 */
static int test_hexdump_reload_shrunk_write_fails ( void )
{
    st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    if ( fx_open ( &fx, FX_CPM_SD ) ) { fx_close ( &fx ); TEST_FAIL ( "image" ); }

    static st_PANEL_HEXDUMP_DATA hd;
    panel_hexdump_init ( &hd, &fx.disc );
    TEST_ASSERT_NOT_NULL ( fx.disc.tracks_rules );
    const int total = (int) fx.disc.tracks_rules->total_tracks;
    TEST_ASSERT_EQ_INT ( hd.max_track, total - 1 );
    TEST_ASSERT ( nav_goto ( &hd, &fx.disc, total - 1, 1 ), "goto last track" );
    TEST_ASSERT_EQ_INT ( hd.track, total - 1 );
    panel_hexdump_enter_edit ( &hd );
    TEST_ASSERT_EQ_INT ( key_nibble ( &hd, &fx.disc, 0x3 ), HEXDUMP_KEY_HANDLED );
    const uint8_t changed = hd.data[0];

    /* Shrink o 2 stopy a obnova tracks_rules (krok 1 mzdisk_session_reload_panels()) */
    TEST_ASSERT_EQ_INT ( dsk_tools_shrink_image ( fx.disc.handler, NULL, (uint8_t) ( total - 2 ) ), EXIT_SUCCESS );
    dsk_tools_destroy_track_rules ( fx.disc.tracks_rules );
    fx.disc.tracks_rules = dsk_tools_get_tracks_rules ( fx.disc.handler );
    TEST_ASSERT_NOT_NULL ( fx.disc.tracks_rules );
    TEST_ASSERT_EQ_INT ( (int) fx.disc.tracks_rules->total_tracks, total - 2 );

    panel_hexdump_reload ( &hd, &fx.disc );
    TEST_ASSERT_EQ_INT ( hd.max_track, total - 3 );
    TEST_ASSERT ( hd.edit_mode, "still editing" );
    TEST_ASSERT ( hd.edit_dirty, "still dirty" );
    TEST_ASSERT ( hd.refresh_pending, "refresh pending" );
    TEST_ASSERT_EQ_INT ( hd.data[0], changed );

    st_MZDISK_ERROR_DIALOG err;
    memset ( &err, 0, sizeof ( err ) );
    TEST_ASSERT ( !panel_hexdump_write ( &hd, &fx.disc, &err, NULL ), "write fails on removed track" );
    TEST_ASSERT ( err.open, "error modal open" );
    TEST_ASSERT_NOT_NULL ( err.title_msgid );
    TEST_ASSERT_EQ_STR ( err.title_msgid, "Write failed" );
    TEST_ASSERT ( hd.edit_dirty, "change kept" );
    TEST_ASSERT_EQ_INT ( hd.data[0], changed );

    fx_close ( &fx );
    return 0;
}


/** @brief Rozměry pohledu: široké okno beze změny a bez vodorovného posuvníku, úzké s ním a s celým obsahem na dosah. */
static int test_hexdump_view_fit ( void )
{
    /* široké okno, řádky se vejdou: rám je jen obsah */
    st_PANEL_HEXDUMP_VIEW_FIT f = panel_hexdump_view_fit ( 601.0f, 1000.0f, 288.0f, 500.0f, 18.0f, 8.0f, 1.0f );
    TEST_ASSERT ( !f.vscroll && !f.hscroll, "wide, short: no scrollbar" );
    TEST_ASSERT ( f.frame_w == 601.0f && f.rows_h == 288.0f && f.child_h == 288.0f, "wide, short: size of the content" );
    TEST_ASSERT ( f.content_w == f.view_w, "wide, short: nothing to scroll" );

    /* široké okno, řádky se nevejdou: rám širší o posuvník řádků (V08) */
    f = panel_hexdump_view_fit ( 601.0f, 609.0f, 2304.0f, 500.0f, 18.0f, 8.0f, 1.0f );
    TEST_ASSERT ( f.vscroll && !f.hscroll, "wide, long: rows scroll only" );
    TEST_ASSERT ( f.frame_w == 609.0f && f.rows_h == 500.0f && f.child_h == 500.0f, "wide, long: frame with the scrollbar" );
    TEST_ASSERT ( f.content_w == f.view_w, "wide, long: nothing to scroll sideways" );

    /* úzké okno s místem dole: okno řádků roste o posuvník, řádky zůstanou všechny */
    f = panel_hexdump_view_fit ( 601.0f, 527.0f, 288.0f, 500.0f, 18.0f, 8.0f, 1.0f );
    TEST_ASSERT ( f.hscroll && !f.vscroll, "narrow, short: sideways only" );
    TEST_ASSERT ( f.frame_w == 527.0f && f.rows_h == 288.0f && f.child_h == 296.0f, "narrow, short: all rows visible" );
    TEST_ASSERT ( f.content_w - f.view_w == 74.0f, "narrow, short: the rest of the frame can be reached" );

    /* úzké okno bez místa dole: oba posuvníky, řádky přijdou o výšku vodorovného */
    f = panel_hexdump_view_fit ( 601.0f, 527.0f, 2304.0f, 500.0f, 18.0f, 8.0f, 1.0f );
    TEST_ASSERT ( f.hscroll && f.vscroll && f.rows_h == 492.0f && f.child_h == 500.0f, "narrow, long: both scrollbars" );
    TEST_ASSERT ( f.content_w - f.view_w == 82.0f, "narrow, long: the vertical scrollbar hides nothing" );

    /* vodorovný posuvník vyvolá svislý, když se řádky vešly jen těsně */
    f = panel_hexdump_view_fit ( 601.0f, 527.0f, 288.0f, 290.0f, 18.0f, 8.0f, 1.0f );
    TEST_ASSERT ( f.hscroll && f.vscroll && f.child_h == 290.0f, "narrow, tight: the rows scroll too" );

    /* krajní plochy: aspoň jeden řádek a nezáporné rozměry */
    f = panel_hexdump_view_fit ( 601.0f, -5.0f, 288.0f, -40.0f, 18.0f, 8.0f, 1.0f );
    TEST_ASSERT ( f.rows_h == 18.0f && f.child_h == 26.0f && f.frame_w == 1.0f && f.view_w == 0.0f, "no room: one row" );
    return 0;
}


/** @brief Cílový vodorovný posuv: nejmenší krok k buňce kurzoru, protějšek když se vejde, návrat na začátek, meze. */
static int test_hexdump_scroll_x ( void )
{
    const st_PANEL_HEXDUMP_SPAN none = { 0.0f, 0.0f };
    const st_PANEL_HEXDUMP_SPAN hex0 = { 58.0f, 82.0f }, asc0 = { 465.0f, 473.0f };
    const st_PANEL_HEXDUMP_SPAN hex15 = { 426.0f, 450.0f }, asc15 = { 585.0f, 593.0f };
    const float vw = 518.0f, cw = 600.0f, m = 8.0f;

    TEST_ASSERT ( panel_hexdump_scroll_x ( 30.0f, 600.0f, 600.0f, m, asc15, none ) == 0.0f, "content fits: no scroll" );
    /* kurzor vidět: posuv se nemění */
    TEST_ASSERT ( panel_hexdump_scroll_x ( 0.0f, vw, cw, m, hex0, asc0 ) == 0.0f, "visible at the start" );
    TEST_ASSERT ( panel_hexdump_scroll_x ( 40.0f, vw, cw, m, hex15, none ) == 40.0f, "visible: user scroll kept" );
    /* poslední znak: na konec obsahu; bez protějšku hex buňka vidět je a posuv se nemění */
    TEST_ASSERT ( panel_hexdump_scroll_x ( 0.0f, vw, cw, m, asc15, none ) == 82.0f, "last character" );
    TEST_ASSERT ( panel_hexdump_scroll_x ( 0.0f, vw, cw, m, hex15, asc15 ) == 82.0f, "the character of the same byte too" );
    /* zpátky doleva: na začátek, aby byl vidět i offset */
    TEST_ASSERT ( panel_hexdump_scroll_x ( 82.0f, vw, cw, m, hex0, asc0 ) == 0.0f, "back to the offset column" );
    /* protějšek se nevejde: rozhoduje jen editovaný sloupec */
    TEST_ASSERT ( panel_hexdump_scroll_x ( 0.0f, 180.0f, cw, m, hex15, asc15 ) == 450.0f + m - 180.0f, "pair ignored, hex edited" );
    TEST_ASSERT ( panel_hexdump_scroll_x ( 0.0f, 150.0f, cw, m, asc0, hex0 ) == 473.0f + m - 150.0f, "pair ignored, text edited" );
    TEST_ASSERT ( panel_hexdump_scroll_x ( 400.0f, 60.0f, cw, m, hex0, none ) == 58.0f - m, "left in a very narrow view" );
    /* pohled užší než buňka a posuv mimo meze */
    TEST_ASSERT ( panel_hexdump_scroll_x ( 0.0f, 10.0f, cw, m, hex15, none ) == 426.0f, "view narrower than the cell" );
    TEST_ASSERT ( panel_hexdump_scroll_x ( 500.0f, vw, cw, m, none, none ) == 82.0f, "clamped to the end" );
    TEST_ASSERT ( panel_hexdump_scroll_x ( -3.0f, vw, cw, m, none, none ) == 0.0f, "clamped to the start" );
    return 0;
}


int main ( void )
{
    memory_driver_init();
    TEST_INIT();
    RUN_TEST ( test_hexdump_init );
    RUN_TEST ( test_hexdump_read );
    RUN_TEST ( test_hexdump_edit_revert );
    RUN_TEST ( test_hexdump_write );
    RUN_TEST ( test_hexdump_track_params );
    RUN_TEST ( test_hexdump_preset_whole );
    RUN_TEST ( test_hexdump_key_input_mode );
    RUN_TEST ( test_hexdump_wants_text_input );
    RUN_TEST ( test_hexdump_file_offset_interleaved );
    RUN_TEST ( test_hexdump_file_offset_block_span );
    RUN_TEST ( test_hexdump_cursor_values );
    RUN_TEST ( test_hexdump_auto_invert_follows_track );
    RUN_TEST ( test_hexdump_manual_invert_survives_pages );
    RUN_TEST ( test_hexdump_init_first_sector_of_track0 );
    RUN_TEST ( test_hexdump_ascii_char_source );
    RUN_TEST ( test_hexdump_page_crosses_shorter_track );
    RUN_TEST ( test_hexdump_goto_clamps_sector );
    RUN_TEST ( test_hexdump_page_end_of_disk );
    RUN_TEST ( test_hexdump_block_out_of_range );
    RUN_TEST ( test_hexdump_nav_with_dirty_edit_pends );
    RUN_TEST ( test_hexdump_save_guard );
    RUN_TEST ( test_hexdump_keys_nibbles );
    RUN_TEST ( test_hexdump_keys_altgr_writes_char );
    RUN_TEST ( test_hexdump_keys_ascii_charsets );
    RUN_TEST ( test_hexdump_write_error_keeps_edit );
    RUN_TEST ( test_hexdump_refresh_pending_caught_up );
    RUN_TEST ( test_hexdump_refresh_read_error_ends_edit );
    RUN_TEST ( test_hexdump_cursor_keys_outside_edit );
    RUN_TEST ( test_hexdump_inspector_shown );
    RUN_TEST ( test_hexdump_inspector_toggle_state );
    RUN_TEST ( test_hexdump_toolbar_plan );
    RUN_TEST ( test_hexdump_view_fit );
    RUN_TEST ( test_hexdump_scroll_x );
    RUN_TEST ( test_hexdump_write_merges_concurrent_change );
    RUN_TEST ( test_hexdump_write_partial_block_reports_written );
    RUN_TEST ( test_hexdump_nav_invalid_target_no_pending );
    RUN_TEST ( test_hexdump_set_block_config );
    RUN_TEST ( test_hexdump_cpm_blocks_pcpm80 );
    RUN_TEST ( test_hexdump_cpm_blocks_pcpm80_10 );
    RUN_TEST ( test_hexdump_invert_auto_by_fs );
    RUN_TEST ( test_hexdump_auto_off_keeps_invert );
    RUN_TEST ( test_hexdump_action_disabled_reason );
    RUN_TEST ( test_hexdump_cols_constant );
    RUN_TEST ( test_hexdump_max_sector_id );
    RUN_TEST ( test_hexdump_request_replace_blocks_dirty_edit );
    RUN_TEST ( test_hexdump_pending_write_then_replace );
    RUN_TEST ( test_hexdump_pending_write_close_exit );
    RUN_TEST ( test_hexdump_pending_write_error_keeps_edit );
    RUN_TEST ( test_hexdump_reload_keeps_dirty_edit );
    RUN_TEST ( test_hexdump_reload_shrunk_write_fails );
    TEST_SUMMARY();
}
