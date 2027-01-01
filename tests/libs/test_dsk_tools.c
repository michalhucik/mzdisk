/**
 * @file test_dsk_tools.c
 * @brief Testy geometrických operací nad DSK obrazy.
 *
 * Všechny testy si vytvářejí disky od nuly v paměti.
 * Testuje: create, add_tracks, shrink, change_track.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "test_framework.h"

#include "libs/dsk/dsk.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"


/* ====================================================================
 *  Pomocné funkce
 * ==================================================================== */

/**
 * @brief Vytvoří prázdný DSK obraz v paměti.
 *
 * Inicializuje handler s memory driverem (realloc variantou),
 * sestaví description z parametrů a zavolá dsk_tools_create_image().
 *
 * @param h Handler (musí být předalokovaný, nulovaný).
 * @param tracks_per_side Počet stop na stranu.
 * @param sides Počet stran (1 nebo 2).
 * @param sectors Počet sektorů na stopu.
 * @param ssize Kódovaná velikost sektoru.
 * @param filler Filler byte.
 * @return EXIT_SUCCESS / EXIT_FAILURE
 */
static int create_test_disk ( st_HANDLER *h,
                               int tracks_per_side, int sides,
                               int sectors, en_DSK_SECTOR_SIZE ssize,
                               uint8_t filler )
{
    memset ( h, 0, sizeof ( st_HANDLER ) );
    h->driver = &g_memory_driver_realloc;
    h->spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h->spec.memspec.size = 1;
    h->type = HANDLER_TYPE_MEMORY;
    h->status = HANDLER_STATUS_READY;

    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    if ( !desc ) return EXIT_FAILURE;

    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = (uint8_t) tracks_per_side;
    desc->sides = (uint8_t) sides;

    dsk_tools_assign_description ( desc, 0, 0,
                                    (uint8_t) sectors, ssize,
                                    DSK_SEC_ORDER_NORMAL, NULL, filler );

    int res = dsk_tools_create_image ( h, desc );
    free ( desc );
    return res;
}


/**
 * @brief Uvolní paměťový buffer handleru.
 *
 * @param h Handler s paměťovým driverem.
 */
static void free_test_disk ( st_HANDLER *h )
{
    if ( h->spec.memspec.ptr ) {
        free ( h->spec.memspec.ptr );
        h->spec.memspec.ptr = NULL;
        h->spec.memspec.size = 0;
    }
}


/**
 * @brief Přečte DSK header z handleru.
 *
 * @param h Handler.
 * @param hdr Výstupní buffer pro header.
 * @return EXIT_SUCCESS / EXIT_FAILURE
 */
static int read_header ( st_HANDLER *h, st_DSK_HEADER *hdr )
{

    return generic_driver_read ( h, 0, hdr, sizeof ( st_DSK_HEADER ) );
}


/* ====================================================================
 *  Testy: vytváření DSK
 * ==================================================================== */


/** @brief Vytvoření 1-sided disku (80T, 9s, 512B). */
static int test_create_1sided ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 80, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );

    TEST_ASSERT_EQ_INT ( hdr.tracks, 80 );
    TEST_ASSERT_EQ_INT ( hdr.sides, 1 );

    /* Ověř fileinfo */
    TEST_ASSERT_EQ_MEM ( hdr.file_info, DSK_DEFAULT_FILEINFO, DSK_FILEINFO_FIELD_LENGTH );

    /* Ověř tsize - všech 80 stop musí mít nenulový tsize */
    for ( int i = 0; i < 80; i++ ) {
        TEST_ASSERT ( hdr.tsize[i] != 0, "tsize must be non-zero for existing tracks" );
    }
    /* Stopy za koncem musí být 0 */
    for ( int i = 80; i < DSK_MAX_TOTAL_TRACKS; i++ ) {
        TEST_ASSERT_EQ_INT ( hdr.tsize[i], 0 );
    }

    free_test_disk ( &h );
    return 0;
}


/** @brief Vytvoření 2-sided disku (80T x 2, 9s, 512B). */
static int test_create_2sided ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 80, 2, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );

    TEST_ASSERT_EQ_INT ( hdr.tracks, 80 );
    TEST_ASSERT_EQ_INT ( hdr.sides, 2 );

    /* 160 absolutních stop (80 x 2 strany) */
    for ( int i = 0; i < 160; i++ ) {
        TEST_ASSERT ( hdr.tsize[i] != 0, "tsize must be non-zero" );
    }
    for ( int i = 160; i < DSK_MAX_TOTAL_TRACKS; i++ ) {
        TEST_ASSERT_EQ_INT ( hdr.tsize[i], 0 );
    }

    free_test_disk ( &h );
    return 0;
}


/** @brief Vytvoření FSMZ-like disku (80T, 1s, 16s x 256B). */
static int test_create_fsmz_geometry ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 80, 1, 16, DSK_SECTOR_SIZE_256, 0x00 ) );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );

    TEST_ASSERT_EQ_INT ( hdr.tracks, 80 );
    TEST_ASSERT_EQ_INT ( hdr.sides, 1 );

    /* track rules musí ukazovat 16 sektorů x 256B */
    st_DSK_TOOLS_TRACKS_RULES_INFO *rules = dsk_tools_get_tracks_rules ( &h );
    TEST_ASSERT_NOT_NULL ( rules );
    TEST_ASSERT_EQ_INT ( rules->total_tracks, 80 );
    TEST_ASSERT_EQ_INT ( rules->count_rules, 1 );
    TEST_ASSERT_EQ_INT ( rules->rule[0].sectors, 16 );
    TEST_ASSERT_EQ_INT ( rules->rule[0].ssize, DSK_SECTOR_SIZE_256 );
    dsk_tools_destroy_track_rules ( rules );

    free_test_disk ( &h );
    return 0;
}


/**
 * @brief Pravidlo se stejným řazením a jiným počtem sektorů dostane vlastní ID sektorů.
 *
 * Abs. stopa 0 = 8x512, abs. stopa 1 = 16x256, obě DSK_SEC_ORDER_NORMAL
 * (geometrie Sharp P-CP/M80). Dřív se mapa ID přegenerovala jen při změně
 * řazení, takže stopa 1 převzala mapu 8 sektorů a zbylých 8 ID bylo
 * z neinicializované paměti.
 */
static int test_create_rules_same_order_new_sector_map ( void )
{
    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;

    size_t desc_size = dsk_tools_compute_description_size ( 3 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) calloc ( 1, desc_size );
    TEST_ASSERT_NOT_NULL ( desc );
    desc->count_rules = 3;
    desc->tracks = 4;
    desc->sides = 2;
    dsk_tools_assign_description ( desc, 0, 0, 8, DSK_SECTOR_SIZE_512, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    dsk_tools_assign_description ( desc, 1, 1, 16, DSK_SECTOR_SIZE_256, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    dsk_tools_assign_description ( desc, 2, 2, 8, DSK_SECTOR_SIZE_512, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    int res = dsk_tools_create_image ( &h, desc );
    free ( desc );
    TEST_ASSERT_OK ( res );

    uint8_t sec[512];
    for ( int id = 1; id <= 16; id++ ) {
        TEST_ASSERT_OK ( dsk_read_sector ( &h, 1, (uint8_t) id, sec ) );
    }
    for ( int id = 1; id <= 8; id++ ) {
        TEST_ASSERT_OK ( dsk_read_sector ( &h, 0, (uint8_t) id, sec ) );
        TEST_ASSERT_OK ( dsk_read_sector ( &h, 2, (uint8_t) id, sec ) );
    }

    free_test_disk ( &h );
    return 0;
}


/** @brief Filler byte musí být v datech nových sektorů. */
static int test_create_filler ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 1, 1, 1, DSK_SECTOR_SIZE_256, 0xAB ) );

    /* Přečti první sektor (za hlavičkou DSK + hlavičkou stopy) */
    uint8_t sector[256];

    uint32_t offset = sizeof ( st_DSK_HEADER ) + sizeof ( st_DSK_TRACK_INFO );
    TEST_ASSERT_OK ( generic_driver_read ( &h, offset, sector, 256 ) );

    /* Všechny bajty musí být 0xAB */
    for ( int i = 0; i < 256; i++ ) {
        TEST_ASSERT_BYTE ( sector, i, 0xAB );
    }

    free_test_disk ( &h );
    return 0;
}


/* ====================================================================
 *  Testy: add_tracks
 * ==================================================================== */


/** @brief Append 2 stop na 1-sided disk (80 -> 82). */
static int test_append_1sided ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 80, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    uint32_t size_before = h.spec.memspec.size;

    /* Sestavit description pro append: nový celkový počet = 82 */
    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = 82;  /* nový celkový počet stop na stranu */
    desc->sides = 1;
    dsk_tools_assign_description ( desc, 0, 80,  /* first new abs track */
                                    9, DSK_SECTOR_SIZE_512,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );

    TEST_ASSERT_OK ( dsk_tools_add_tracks ( &h, desc ) );
    free ( desc );

    /* Buffer se musel zvětšit */
    TEST_ASSERT ( h.spec.memspec.size > size_before, "buffer must grow" );

    /* Header musí mít 82 stop */
    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, 82 );
    TEST_ASSERT_EQ_INT ( hdr.sides, 1 );

    /* tsize pro 80..81 musí být nenulové */
    TEST_ASSERT ( hdr.tsize[80] != 0, "new track 80 tsize" );
    TEST_ASSERT ( hdr.tsize[81] != 0, "new track 81 tsize" );
    TEST_ASSERT_EQ_INT ( hdr.tsize[82], 0 );

    /* Track rules musí potvrzovat 82 stop */
    st_DSK_TOOLS_TRACKS_RULES_INFO *rules = dsk_tools_get_tracks_rules ( &h );
    TEST_ASSERT_NOT_NULL ( rules );
    TEST_ASSERT_EQ_INT ( rules->total_tracks, 82 );
    dsk_tools_destroy_track_rules ( rules );

    free_test_disk ( &h );
    return 0;
}


/** @brief Append 2 stop na 2-sided disk (80x2=160 -> 81x2=162). */
static int test_append_2sided ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 80, 2, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* description: nový celkový = 81 stop na stranu, first new abs track = 160 */
    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = 81;
    desc->sides = 2;
    dsk_tools_assign_description ( desc, 0, 160,
                                    9, DSK_SECTOR_SIZE_512,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );

    TEST_ASSERT_OK ( dsk_tools_add_tracks ( &h, desc ) );
    free ( desc );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, 81 );
    TEST_ASSERT_EQ_INT ( hdr.sides, 2 );

    /* tsize[160] a tsize[161] musí být nenulové */
    TEST_ASSERT ( hdr.tsize[160] != 0, "new track 160 tsize" );
    TEST_ASSERT ( hdr.tsize[161] != 0, "new track 161 tsize" );
    TEST_ASSERT_EQ_INT ( hdr.tsize[162], 0 );

    st_DSK_TOOLS_TRACKS_RULES_INFO *rules = dsk_tools_get_tracks_rules ( &h );
    TEST_ASSERT_NOT_NULL ( rules );
    TEST_ASSERT_EQ_INT ( rules->total_tracks, 162 );
    TEST_ASSERT_EQ_INT ( rules->sides, 2 );
    dsk_tools_destroy_track_rules ( rules );

    free_test_disk ( &h );
    return 0;
}


/** @brief Append nesmí poškodit existující data na starých stopách. */
static int test_append_preserves_old_data ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 2, 1, 1, DSK_SECTOR_SIZE_256, 0x42 ) );

    /* Zapamatuj si header a první stopu před appendem */
    uint32_t track0_offset = sizeof ( st_DSK_HEADER );
    st_DSK_TRACK_INFO trk0;

    TEST_ASSERT_OK ( generic_driver_read ( &h, track0_offset, &trk0,
                                            sizeof ( st_DSK_TRACK_INFO )) );

    /* Append 1 stopu */
    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = 3;
    desc->sides = 1;
    dsk_tools_assign_description ( desc, 0, 2, 1, DSK_SECTOR_SIZE_256,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0xFF );
    TEST_ASSERT_OK ( dsk_tools_add_tracks ( &h, desc ) );
    free ( desc );

    /* Stará stopa 0 musí mít zachovaná data */
    st_DSK_TRACK_INFO trk0_after;
    TEST_ASSERT_OK ( generic_driver_read ( &h, track0_offset, &trk0_after,
                                            sizeof ( st_DSK_TRACK_INFO )) );
    TEST_ASSERT_EQ_MEM ( &trk0, &trk0_after, sizeof ( st_DSK_TRACK_INFO ) );

    /* Starý sektor musí mít filler 0x42 */
    uint8_t sector[256];
    TEST_ASSERT_OK ( generic_driver_read ( &h, track0_offset + sizeof ( st_DSK_TRACK_INFO ),
                                            sector, 256) );
    TEST_ASSERT_BYTE ( sector, 0, 0x42 );
    TEST_ASSERT_BYTE ( sector, 255, 0x42 );

    /* Nová stopa musí mít filler 0xFF */
    uint32_t new_track_offset = dsk_compute_track_offset ( 2, NULL );
    /* Potřebujeme přečíst tsize z headeru */
    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    new_track_offset = dsk_compute_track_offset ( 2, hdr.tsize );
    uint8_t new_sector[256];
    TEST_ASSERT_OK ( generic_driver_read ( &h, new_track_offset + sizeof ( st_DSK_TRACK_INFO ),
                                            new_sector, 256) );
    TEST_ASSERT_BYTE ( new_sector, 0, 0xFF );

    free_test_disk ( &h );
    return 0;
}


/* ====================================================================
 *  Testy: shrink
 * ==================================================================== */


/** @brief Shrink 1-sided disku z 80 na 40 stop. */
static int test_shrink_1sided ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 80, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    uint32_t size_before = h.spec.memspec.size;

    TEST_ASSERT_OK ( dsk_tools_shrink_image ( &h, NULL, 40 ) );

    /* Buffer se musel zmenšit */
    TEST_ASSERT ( h.spec.memspec.size < size_before, "buffer must shrink" );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, 40 );
    TEST_ASSERT_EQ_INT ( hdr.sides, 1 );

    /* tsize za stopou 39 musí být 0 */
    for ( int i = 40; i < DSK_MAX_TOTAL_TRACKS; i++ ) {
        TEST_ASSERT_EQ_INT ( hdr.tsize[i], 0 );
    }

    free_test_disk ( &h );
    return 0;
}


/** @brief Shrink 2-sided disku z 160 na 80 stop. */
static int test_shrink_2sided ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 80, 2, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    TEST_ASSERT_OK ( dsk_tools_shrink_image ( &h, NULL, 80 ) );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, 40 );  /* 80 abs / 2 sides = 40 per side */
    TEST_ASSERT_EQ_INT ( hdr.sides, 2 );

    st_DSK_TOOLS_TRACKS_RULES_INFO *rules = dsk_tools_get_tracks_rules ( &h );
    TEST_ASSERT_NOT_NULL ( rules );
    TEST_ASSERT_EQ_INT ( rules->total_tracks, 80 );
    dsk_tools_destroy_track_rules ( rules );

    free_test_disk ( &h );
    return 0;
}


/** @brief Shrink na 0 stop musí selhat. */
static int test_shrink_to_zero_fails ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    TEST_ASSERT_FAIL ( dsk_tools_shrink_image ( &h, NULL, 0 ) );

    free_test_disk ( &h );
    return 0;
}


/** @brief Shrink na lichý počet stop u 2-sided disku musí selhat. */
static int test_shrink_odd_2sided_fails ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 2, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    TEST_ASSERT_FAIL ( dsk_tools_shrink_image ( &h, NULL, 5 ) );

    free_test_disk ( &h );
    return 0;
}


/* ====================================================================
 *  Testy: append + shrink roundtrip
 * ==================================================================== */


/** @brief Append a pak shrink zpět na původní velikost. */
static int test_append_then_shrink_roundtrip ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 40, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* Append 10 stop (40 -> 50) */
    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = 50;
    desc->sides = 1;
    dsk_tools_assign_description ( desc, 0, 40, 9, DSK_SECTOR_SIZE_512,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    TEST_ASSERT_OK ( dsk_tools_add_tracks ( &h, desc ) );
    free ( desc );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, 50 );

    /* Shrink zpět na 40 */
    TEST_ASSERT_OK ( dsk_tools_shrink_image ( &h, NULL, 40 ) );

    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, 40 );

    st_DSK_TOOLS_TRACKS_RULES_INFO *rules = dsk_tools_get_tracks_rules ( &h );
    TEST_ASSERT_NOT_NULL ( rules );
    TEST_ASSERT_EQ_INT ( rules->total_tracks, 40 );
    dsk_tools_destroy_track_rules ( rules );

    free_test_disk ( &h );
    return 0;
}


/* ====================================================================
 *  Testy: edge cases - maximální a minimální velikosti
 * ==================================================================== */


/** @brief Append až na DSK_MAX_TOTAL_TRACKS (204) stop. */
static int test_append_to_max_tracks ( void )
{
    st_HANDLER h;
    /* 1-sided, 100 stop, malé sektory pro rychlost */
    TEST_ASSERT_OK ( create_test_disk ( &h, 100, 1, 1, DSK_SECTOR_SIZE_128, 0x00 ) );

    /* Append 104 stop (100 -> 204 = DSK_MAX_TOTAL_TRACKS) */
    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = DSK_MAX_TOTAL_TRACKS;
    desc->sides = 1;
    dsk_tools_assign_description ( desc, 0, 100, 1, DSK_SECTOR_SIZE_128,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0x00 );
    TEST_ASSERT_OK ( dsk_tools_add_tracks ( &h, desc ) );
    free ( desc );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, DSK_MAX_TOTAL_TRACKS );

    st_DSK_TOOLS_TRACKS_RULES_INFO *rules = dsk_tools_get_tracks_rules ( &h );
    TEST_ASSERT_NOT_NULL ( rules );
    TEST_ASSERT_EQ_INT ( rules->total_tracks, DSK_MAX_TOTAL_TRACKS );
    dsk_tools_destroy_track_rules ( rules );

    free_test_disk ( &h );
    return 0;
}


/** @brief Shrink na 1 stopu (minimum). */
static int test_shrink_to_minimum ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 1, DSK_SECTOR_SIZE_128, 0x00 ) );

    TEST_ASSERT_OK ( dsk_tools_shrink_image ( &h, NULL, 1 ) );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, 1 );

    free_test_disk ( &h );
    return 0;
}


/** @brief Shrink na 2 stopy u 2-sided disku (minimum). */
static int test_shrink_2sided_to_minimum ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 2, 1, DSK_SECTOR_SIZE_128, 0x00 ) );

    TEST_ASSERT_OK ( dsk_tools_shrink_image ( &h, NULL, 2 ) );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, 1 );  /* 2 abs / 2 sides = 1 per side */
    TEST_ASSERT_EQ_INT ( hdr.sides, 2 );

    free_test_disk ( &h );
    return 0;
}


/** @brief Vytvoření disku se všemi podporovanými velikostmi sektorů. */
static int test_create_all_sector_sizes ( void )
{
    en_DSK_SECTOR_SIZE sizes[] = {
        DSK_SECTOR_SIZE_128, DSK_SECTOR_SIZE_256,
        DSK_SECTOR_SIZE_512, DSK_SECTOR_SIZE_1024
    };
    int expected_bytes[] = { 128, 256, 512, 1024 };

    for ( int i = 0; i < 4; i++ ) {
        st_HANDLER h;
        TEST_ASSERT_OK ( create_test_disk ( &h, 2, 1, 4, sizes[i], 0xAA ) );

        st_DSK_TOOLS_TRACKS_RULES_INFO *rules = dsk_tools_get_tracks_rules ( &h );
        TEST_ASSERT_NOT_NULL ( rules );
        TEST_ASSERT_EQ_INT ( rules->rule[0].ssize, sizes[i] );
        TEST_ASSERT_EQ_INT ( dsk_decode_sector_size ( rules->rule[0].ssize ),
                              expected_bytes[i] );
        dsk_tools_destroy_track_rules ( rules );

        free_test_disk ( &h );
    }
    return 0;
}


/** @brief Append s jinou velikostí sektorů než původní stopy. */
static int test_append_different_sector_size ( void )
{
    st_HANDLER h;
    /* Původní: 9x512B */
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* Append: 16x256B (jiná geometrie) */
    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = 12;
    desc->sides = 1;
    dsk_tools_assign_description ( desc, 0, 10, 16, DSK_SECTOR_SIZE_256,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0x00 );
    TEST_ASSERT_OK ( dsk_tools_add_tracks ( &h, desc ) );
    free ( desc );

    st_DSK_TOOLS_TRACKS_RULES_INFO *rules = dsk_tools_get_tracks_rules ( &h );
    TEST_ASSERT_NOT_NULL ( rules );
    TEST_ASSERT_EQ_INT ( rules->total_tracks, 12 );
    /* Musí být 2 pravidla (9x512B + 16x256B) */
    TEST_ASSERT ( rules->count_rules >= 2, "at least 2 rules after mixed append" );
    dsk_tools_destroy_track_rules ( rules );

    free_test_disk ( &h );
    return 0;
}


/* ====================================================================
 *  set_sector_id / set_sector_ids
 * ==================================================================== */


/** @brief Změna jednoho sector ID na stopě (idx=0, new_id=42). */
static int test_set_sector_id_basic ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* Změnit sector ID na indexu 0 z výchozího (1) na 42 */
    TEST_ASSERT_OK ( dsk_tools_set_sector_id ( &h, 0, 0, 42 ) );

    /* Zpětně přečíst a ověřit */
    st_DSK_TRACK_HEADER_INFO info;
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 0, &info ) );
    TEST_ASSERT_EQ_INT ( info.sinfo[0].sector, 42 );
    /* Ostatní sektory nedotčeny */
    TEST_ASSERT_EQ_INT ( info.sinfo[1].sector, 2 );
    TEST_ASSERT_EQ_INT ( info.sinfo[8].sector, 9 );

    free_test_disk ( &h );
    return 0;
}


/** @brief Změna posledního sektoru na stopě (idx=sectors-1). */
static int test_set_sector_id_last ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    TEST_ASSERT_OK ( dsk_tools_set_sector_id ( &h, 0, 8, 99 ) );

    st_DSK_TRACK_HEADER_INFO info;
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 0, &info ) );
    TEST_ASSERT_EQ_INT ( info.sinfo[8].sector, 99 );
    /* Prvních 8 sektorů nedotčeno */
    TEST_ASSERT_EQ_INT ( info.sinfo[0].sector, 1 );

    free_test_disk ( &h );
    return 0;
}


/** @brief sector_idx >= sectors -> EXIT_FAILURE. */
static int test_set_sector_id_out_of_range ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    TEST_ASSERT_FAIL ( dsk_tools_set_sector_id ( &h, 0, 9, 42 ) );
    TEST_ASSERT_FAIL ( dsk_tools_set_sector_id ( &h, 0, 255, 42 ) );

    free_test_disk ( &h );
    return 0;
}


/** @brief Přepsání všech ID najednou (9 sektorů). */
static int test_set_sector_ids_all ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    uint8_t new_ids[] = { 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    TEST_ASSERT_OK ( dsk_tools_set_sector_ids ( &h, 0, new_ids, 9 ) );

    st_DSK_TRACK_HEADER_INFO info;
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 0, &info ) );
    for ( int i = 0; i < 9; i++ ) {
        TEST_ASSERT_EQ_INT ( info.sinfo[i].sector, new_ids[i] );
    }

    free_test_disk ( &h );
    return 0;
}


/** @brief count != skutečný počet sektorů -> EXIT_FAILURE. */
static int test_set_sector_ids_count_mismatch ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    uint8_t ids5[] = { 1, 2, 3, 4, 5 };
    TEST_ASSERT_FAIL ( dsk_tools_set_sector_ids ( &h, 0, ids5, 5 ) );

    uint8_t ids10[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
    TEST_ASSERT_FAIL ( dsk_tools_set_sector_ids ( &h, 0, ids10, 10 ) );

    free_test_disk ( &h );
    return 0;
}


/** @brief Po změně ID zůstanou sektorová data beze změny. */
static int test_set_sector_ids_preserves_data ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* Zapsat vzorek dat do prvního sektoru (offset = track header + 0) */
    uint8_t marker[512];
    memset ( marker, 0xAB, sizeof ( marker ) );
    /* offset stopy 0 = sizeof(st_DSK_HEADER) = 256, data za track headerem (+256) */
    uint32_t data_offset = 256 + sizeof ( st_DSK_TRACK_INFO );
    TEST_ASSERT_OK ( dsk_write_on_offset ( &h, data_offset, marker, sizeof ( marker ) ) );

    /* Změnit sector IDs */
    uint8_t new_ids[] = { 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    TEST_ASSERT_OK ( dsk_tools_set_sector_ids ( &h, 0, new_ids, 9 ) );

    /* Ověřit, že data jsou nedotčena */
    uint8_t readback[512];
    TEST_ASSERT_OK ( dsk_read_on_offset ( &h, data_offset, readback, sizeof ( readback ) ) );
    TEST_ASSERT_EQ_MEM ( readback, marker, sizeof ( marker ) );

    free_test_disk ( &h );
    return 0;
}


/** @brief Po změně ID zůstanou FDC status registry beze změny. */
static int test_set_sector_ids_preserves_fdc ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* Nastavit FDC status na sektoru 0 */
    TEST_ASSERT_OK ( dsk_tools_set_sector_fdc_status ( &h, 0, 0, 0x40, 0x20 ) );

    /* Ověřit nastavení */
    st_DSK_TRACK_HEADER_INFO info;
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 0, &info ) );
    TEST_ASSERT_EQ_INT ( info.sinfo[0].fdc_sts1, 0x40 );
    TEST_ASSERT_EQ_INT ( info.sinfo[0].fdc_sts2, 0x20 );

    /* Změnit sector IDs */
    uint8_t new_ids[] = { 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    TEST_ASSERT_OK ( dsk_tools_set_sector_ids ( &h, 0, new_ids, 9 ) );

    /* Ověřit, že FDC status zůstal */
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 0, &info ) );
    TEST_ASSERT_EQ_INT ( info.sinfo[0].fdc_sts1, 0x40 );
    TEST_ASSERT_EQ_INT ( info.sinfo[0].fdc_sts2, 0x20 );

    free_test_disk ( &h );
    return 0;
}


/**
 * @brief Shrink zachová custom sector IDs na zůstávajících stopách.
 *
 * Regrese: shrink se týká konce disku (odřezává stopy), takže custom
 * IDs zapsaná na začátku musí zůstat beze změny.
 */
static int test_shrink_preserves_sector_ids ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 80, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* Přepsat IDs na stopě 0 na obrácené pořadí */
    uint8_t new_ids[] = { 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    TEST_ASSERT_OK ( dsk_tools_set_sector_ids ( &h, 0, new_ids, 9 ) );

    /* Shrink z 80 na 40 stop */
    TEST_ASSERT_OK ( dsk_tools_shrink_image ( &h, NULL, 40 ) );

    st_DSK_HEADER hdr;
    TEST_ASSERT_OK ( read_header ( &h, &hdr ) );
    TEST_ASSERT_EQ_INT ( hdr.tracks, 40 );

    /* Stopa 0 musí mít stále upravená IDs */
    st_DSK_TRACK_HEADER_INFO info;
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 0, &info ) );
    for ( int i = 0; i < 9; i++ ) {
        TEST_ASSERT_EQ_INT ( info.sinfo[i].sector, new_ids[i] );
    }

    free_test_disk ( &h );
    return 0;
}


/**
 * @brief Append nových stop nezmění custom sector IDs na existujících stopách.
 *
 * Regrese: add_tracks smí ovlivnit jen nově přidané stopy, staré IDs
 * musí zůstat beze změny.
 */
static int test_append_preserves_sector_ids ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 40, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* Nastavit custom IDs na stopě 0 */
    uint8_t new_ids[] = { 5, 4, 3, 2, 1, 9, 8, 7, 6 };
    TEST_ASSERT_OK ( dsk_tools_set_sector_ids ( &h, 0, new_ids, 9 ) );

    /* Append 5 stop (40 -> 45) se stejnou geometrií */
    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = 45;
    desc->sides = 1;
    dsk_tools_assign_description ( desc, 0, 40, 9, DSK_SECTOR_SIZE_512,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );
    TEST_ASSERT_OK ( dsk_tools_add_tracks ( &h, desc ) );
    free ( desc );

    /* Stopa 0 musí mít stále upravená IDs */
    st_DSK_TRACK_HEADER_INFO info;
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 0, &info ) );
    for ( int i = 0; i < 9; i++ ) {
        TEST_ASSERT_EQ_INT ( info.sinfo[i].sector, new_ids[i] );
    }

    /* Nové stopy mají výchozí IDs (1..9) */
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 44, &info ) );
    for ( int i = 0; i < 9; i++ ) {
        TEST_ASSERT_EQ_INT ( info.sinfo[i].sector, i + 1 );
    }

    free_test_disk ( &h );
    return 0;
}


/**
 * @brief Zápis duplicitních sector ID na stopě projde bez chyby.
 *
 * dsk_tools_set_sector_ids nevaliduje unikátnost - duplicita je
 * explicitně povolena (některé kopírky/chráněné disky ji používají).
 * Test dokumentuje, že zápis projde a data se přečtou tak, jak byla
 * zapsána.
 */
static int test_set_sector_ids_duplicate_allowed ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* Duplicita ID 1 na prvních dvou slotech */
    uint8_t dup_ids[] = { 1, 1, 2, 3, 4, 5, 6, 7, 8 };
    TEST_ASSERT_OK ( dsk_tools_set_sector_ids ( &h, 0, dup_ids, 9 ) );

    st_DSK_TRACK_HEADER_INFO info;
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 0, &info ) );
    for ( int i = 0; i < 9; i++ ) {
        TEST_ASSERT_EQ_INT ( info.sinfo[i].sector, dup_ids[i] );
    }

    free_test_disk ( &h );
    return 0;
}


/* ====================================================================
 *  Délka dat sektoru v Sector Info (bug 2026-11-10-003)
 * ==================================================================== */


/**
 * @brief Vynuluje pole délky dat u všech sektorů jedné stopy.
 *
 * Simuluje obraz vytvořený knihovnou dsk_tools < 3.4.0, která pole
 * délky dat nevyplňovala.
 *
 * @param h Handler s DSK obrazem.
 * @param abstrack Absolutní číslo stopy.
 * @return EXIT_SUCCESS / EXIT_FAILURE
 */
static int zero_track_data_lengths ( st_HANDLER *h, uint8_t abstrack )
{
    st_DSK_SHORT_IMAGE_INFO iinfo;
    if ( EXIT_SUCCESS != dsk_read_short_image_info ( h, &iinfo ) ) return EXIT_FAILURE;
    uint32_t offset = dsk_compute_track_offset ( abstrack, iinfo.tsize );

    st_DSK_TRACK_INFO trk;
    if ( EXIT_SUCCESS != dsk_read_on_offset ( h, offset, &trk, sizeof ( trk ) ) ) return EXIT_FAILURE;
    for ( int i = 0; i < trk.sectors; i++ ) {
        dsk_sector_info_set_data_length ( &trk.sinfo[i], 0 );
    }
    return dsk_write_on_offset ( h, offset, &trk, sizeof ( trk ) );
}


/** @brief Nově vytvořený obraz má u každého sektoru vyplněnou délku dat. */
static int test_create_sets_sector_data_length ( void )
{
    static const struct { en_DSK_SECTOR_SIZE ssize; int sectors; int bytes; } cases[] = {
        { DSK_SECTOR_SIZE_128,  9,  128 },
        { DSK_SECTOR_SIZE_256,  16, 256 },
        { DSK_SECTOR_SIZE_512,  9,  512 },
        { DSK_SECTOR_SIZE_1024, 5,  1024 },
    };

    for ( size_t c = 0; c < sizeof ( cases ) / sizeof ( cases[0] ); c++ ) {
        st_HANDLER h;
        TEST_ASSERT_OK ( create_test_disk ( &h, 2, 2, cases[c].sectors, cases[c].ssize, 0xE5 ) );

        for ( int t = 0; t < 4; t++ ) {
            st_DSK_TRACK_HEADER_INFO info;
            TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, (uint8_t) t, &info ) );
            for ( int i = 0; i < cases[c].sectors; i++ ) {
                TEST_ASSERT_EQ_INT ( dsk_sector_info_get_data_length ( &info.sinfo[i] ), cases[c].bytes );
            }
        }

        /* Uložení je little-endian: nižší bajt na offsetu 6, vyšší na 7 */
        st_DSK_TRACK_INFO trk;
        TEST_ASSERT_OK ( dsk_read_on_offset ( &h, sizeof ( st_DSK_HEADER ), &trk, sizeof ( trk ) ) );
        const uint8_t *raw = (const uint8_t *) &trk.sinfo[0];
        TEST_ASSERT_EQ_INT ( raw[6], cases[c].bytes & 0xff );
        TEST_ASSERT_EQ_INT ( raw[7], cases[c].bytes >> 8 );

        free_test_disk ( &h );
    }
    return 0;
}


/** @brief dsk_tools_change_track zapíše délku dat podle nové velikosti sektoru. */
static int test_change_track_sets_sector_data_length ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 4, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    uint8_t map[16];
    for ( int i = 0; i < 16; i++ ) map[i] = (uint8_t) ( i + 1 );
    TEST_ASSERT_OK ( dsk_tools_change_track ( &h, NULL, 1, 16, DSK_SECTOR_SIZE_256, map, 0xFF ) );

    st_DSK_TRACK_HEADER_INFO info;
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 1, &info ) );
    for ( int i = 0; i < 16; i++ ) {
        TEST_ASSERT_EQ_INT ( dsk_sector_info_get_data_length ( &info.sinfo[i] ), 256 );
    }

    /* Sousední stopa zůstává 512 B */
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 2, &info ) );
    TEST_ASSERT_EQ_INT ( dsk_sector_info_get_data_length ( &info.sinfo[0] ), 512 );

    free_test_disk ( &h );
    return 0;
}


/** @brief Diagnostika nově vytvořeného obrazu nehlásí žádný problém. */
static int test_diag_new_image_is_clean ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 5, 2, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_EQ_INT ( diag->image_flags, DSK_DIAG_IMAGE_OK );
    TEST_ASSERT_EQ_INT ( dsk_tools_diag_has_repairable_errors ( diag ), 0 );
    dsk_tools_destroy_diag_result ( diag );

    free_test_disk ( &h );
    return 0;
}


/**
 * @brief Nulová délka dat sektoru je detekována jako opravitelná chyba.
 *
 * Nesmí být fatální a nesmí nastavit souhrnný flag TRACK_ERRORS.
 */
static int test_diag_detects_zero_data_length ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 5, 2, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );
    TEST_ASSERT_OK ( zero_track_data_lengths ( &h, 3 ) );

    st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_EQ_INT ( diag->image_flags, DSK_DIAG_IMAGE_ZERO_DATALEN );
    TEST_ASSERT_EQ_INT ( diag->zero_datalen_tracks, 1 );
    for ( int t = 0; t < diag->count_tracks; t++ ) {
        TEST_ASSERT_EQ_INT ( diag->tracks[t].flags,
                             ( t == 3 ) ? DSK_DIAG_TRACK_ZERO_DATALEN : DSK_DIAG_TRACK_OK );
    }
    TEST_ASSERT_EQ_INT ( dsk_tools_diag_has_repairable_errors ( diag ), 1 );
    TEST_ASSERT_EQ_INT ( dsk_tools_diag_has_fatal_errors ( diag ), 0 );
    dsk_tools_destroy_diag_result ( diag );

    free_test_disk ( &h );
    return 0;
}


/**
 * @brief Repair doplní nulové délky dat a nic jiného nezmění.
 *
 * Kontroluje se celý obraz: po opravě musí být bajt po bajtu shodný
 * s kopií pořízenou před vynulováním délek (včetně vlastního FDC
 * statusu, ID sektoru a sektorových dat).
 */
static int test_repair_fills_zero_data_length ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 5, 2, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    /* Vlastní FDC status, ID sektoru a data, aby bylo co poškodit */
    TEST_ASSERT_OK ( dsk_tools_set_sector_fdc_status ( &h, 3, 2, 0x40, 0x20 ) );
    TEST_ASSERT_OK ( dsk_tools_set_sector_id ( &h, 3, 4, 77 ) );
    uint8_t marker[512];
    memset ( marker, 0xAB, sizeof ( marker ) );
    st_DSK_SHORT_IMAGE_INFO iinfo;
    TEST_ASSERT_OK ( dsk_read_short_image_info ( &h, &iinfo ) );
    uint32_t t3 = dsk_compute_track_offset ( 3, iinfo.tsize );
    TEST_ASSERT_OK ( dsk_write_on_offset ( &h, t3 + sizeof ( st_DSK_TRACK_INFO ), marker, sizeof ( marker ) ) );

    /* Referenční kopie správného obrazu */
    uint32_t size = 0;
    TEST_ASSERT_OK ( generic_driver_get_size ( &h, &size ) );
    uint8_t *reference = (uint8_t *) malloc ( size );
    TEST_ASSERT_NOT_NULL ( reference );
    for ( uint32_t off = 0; off < size; off += 256 ) {
        TEST_ASSERT_OK ( dsk_read_on_offset ( &h, off, reference + off, 256 ) );
    }

    /* Poškození: nulové délky na dvou stopách */
    TEST_ASSERT_OK ( zero_track_data_lengths ( &h, 0 ) );
    TEST_ASSERT_OK ( zero_track_data_lengths ( &h, 3 ) );

    st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_EQ_INT ( diag->zero_datalen_tracks, 2 );
    TEST_ASSERT_OK ( dsk_tools_repair ( &h, diag ) );
    dsk_tools_destroy_diag_result ( diag );

    /* Po opravě je obraz bajt po bajtu shodný s referencí */
    uint32_t size_after = 0;
    TEST_ASSERT_OK ( generic_driver_get_size ( &h, &size_after ) );
    TEST_ASSERT_EQ_UINT ( size_after, size );
    for ( uint32_t off = 0; off < size; off += 256 ) {
        uint8_t buf[256];
        TEST_ASSERT_OK ( dsk_read_on_offset ( &h, off, buf, sizeof ( buf ) ) );
        TEST_ASSERT_EQ_MEM ( buf, reference + off, sizeof ( buf ) );
    }
    free ( reference );

    diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_EQ_INT ( diag->image_flags, DSK_DIAG_IMAGE_OK );
    dsk_tools_destroy_diag_result ( diag );

    free_test_disk ( &h );
    return 0;
}


/**
 * @brief Nenulová délka dat se při opravě nepřepisuje.
 *
 * Délka odlišná od velikosti dané polem N není diagnostikou hlášena
 * a repair se jí nedotkne, ani když na téže stopě opravuje jiný sektor.
 */
static int test_repair_keeps_nonzero_data_length ( void )
{
    st_HANDLER h;
    TEST_ASSERT_OK ( create_test_disk ( &h, 2, 1, 9, DSK_SECTOR_SIZE_512, 0xE5 ) );

    st_DSK_TRACK_INFO trk;
    TEST_ASSERT_OK ( dsk_read_on_offset ( &h, sizeof ( st_DSK_HEADER ), &trk, sizeof ( trk ) ) );
    dsk_sector_info_set_data_length ( &trk.sinfo[1], 300 );
    TEST_ASSERT_OK ( dsk_write_on_offset ( &h, sizeof ( st_DSK_HEADER ), &trk, sizeof ( trk ) ) );

    st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_EQ_INT ( diag->image_flags, DSK_DIAG_IMAGE_OK );
    dsk_tools_destroy_diag_result ( diag );

    TEST_ASSERT_OK ( dsk_read_on_offset ( &h, sizeof ( st_DSK_HEADER ), &trk, sizeof ( trk ) ) );
    dsk_sector_info_set_data_length ( &trk.sinfo[5], 0 );
    TEST_ASSERT_OK ( dsk_write_on_offset ( &h, sizeof ( st_DSK_HEADER ), &trk, sizeof ( trk ) ) );

    diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_OK ( dsk_tools_repair ( &h, diag ) );
    dsk_tools_destroy_diag_result ( diag );

    st_DSK_TRACK_HEADER_INFO info;
    TEST_ASSERT_OK ( dsk_tools_read_track_header_info ( &h, 0, &info ) );
    TEST_ASSERT_EQ_INT ( dsk_sector_info_get_data_length ( &info.sinfo[1] ), 300 );
    TEST_ASSERT_EQ_INT ( dsk_sector_info_get_data_length ( &info.sinfo[5] ), 512 );

    free_test_disk ( &h );
    return 0;
}


/* ====================================================================
 *  main
 * ==================================================================== */


/* ====================================================================
 *  Useknutý obraz (bug 2026-12-17-005)
 * ==================================================================== */

/** @brief Velikost stopy 9x512 B i s hlavičkou. */
#define CUT_TRACK 0x1300

/**
 * @brief Vytvoří obraz 9x512 B a zkrátí ho na `size` bajtů.
 * @param h     Výstupní handler (uvolnit free_test_disk()).
 * @param size  Nová velikost obrazu v paměti.
 * @param sides Počet stran; stop je vždy 6 celkem.
 * @return EXIT_SUCCESS / EXIT_FAILURE
 */
static int cut_image ( st_HANDLER *h, uint32_t size, int sides )
{
    if ( EXIT_SUCCESS != create_test_disk ( h, 6 / sides, sides, 9, DSK_SECTOR_SIZE_512, 0xE5 ) ) return EXIT_FAILURE;
    /* data první stopy a poslední strany odlišná od filleru, ať je vidět, že je oprava nemění */
    h->spec.memspec.ptr[0x100 + 0x100] = 0x11;
    h->spec.memspec.ptr[0x100 + 4 * CUT_TRACK + 0x100] = 0x44;
    return generic_driver_truncate ( h, size );
}

/** @brief Čtení za koncem obrazu vrátí chybu a obraz v paměti nezvětší. */
static int test_read_past_end_fails ( void )
{
    st_HANDLER h;
    uint8_t buf[512];
    /* poslední stopě chybí druhá půlka dat */
    const uint32_t size = 0x100 + 5 * CUT_TRACK + 0x900;
    TEST_ASSERT_OK ( cut_image ( &h, size, 1 ) );
    TEST_ASSERT_OK ( dsk_read_sector ( &h, 5, 1, buf ) );
    TEST_ASSERT ( EXIT_SUCCESS != dsk_read_sector ( &h, 5, 9, buf ), "sector behind the end" );
    TEST_ASSERT ( EXIT_SUCCESS != dsk_read_on_offset ( &h, size - 1, buf, 2 ), "range over the end" );
    TEST_ASSERT_OK ( dsk_read_on_offset ( &h, size - 2, buf, 2 ) );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );
    free_test_disk ( &h );

    /* hlavička stopy chybí: bez opravy rozhodoval náhodný obsah paměti */
    const uint32_t cuts[4] = { 100, 0x100, 0x100 + 5 * CUT_TRACK, 0x100 + 5 * CUT_TRACK + 0x5c };
    for ( int i = 0; i < 4; i++ ) {
        st_DSK_SHORT_IMAGE_INFO iinfo;
        st_DSK_SHORT_TRACK_INFO tinfo;
        TEST_ASSERT_OK ( cut_image ( &h, cuts[i], 1 ) );
        TEST_ASSERT_OK ( dsk_read_short_image_info ( &h, &iinfo ) );
        TEST_ASSERT ( EXIT_SUCCESS != dsk_read_short_track_info ( &h, &iinfo, 5, &tinfo ), "missing track header" );
        TEST_ASSERT ( dsk_tools_get_tracks_rules ( &h ) == NULL, "no geometry of an incomplete image" );
        TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) cuts[i] );
        free_test_disk ( &h );
    }
    TEST_ASSERT_OK ( cut_image ( &h, 50, 1 ) );
    st_DSK_SHORT_IMAGE_INFO iinfo;
    TEST_ASSERT ( EXIT_SUCCESS != dsk_read_short_image_info ( &h, &iinfo ), "missing image header" );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, 50 );
    free_test_disk ( &h );
    return 0;
}

/** @brief Diagnostika useknutého obrazu: počet skutečných stop, flagy a velikosti, obraz beze změny. */
static int test_diag_truncated ( void )
{
    static const struct { uint32_t size; int sides; int actual; uint16_t flags; uint32_t expected; int repairable; } c[] = {
        /* chybí data poslední stopy */
        { 0x100 + 5 * CUT_TRACK + 0x900, 1, 6, DSK_DIAG_IMAGE_TRUNCATED | DSK_DIAG_IMAGE_TRACK_ERRORS, 0x100 + 6 * CUT_TRACK, 1 },
        /* končí přesně za hlavičkou poslední stopy */
        { 0x100 + 5 * CUT_TRACK + 0x100, 1, 6, DSK_DIAG_IMAGE_TRUNCATED | DSK_DIAG_IMAGE_TRACK_ERRORS, 0x100 + 6 * CUT_TRACK, 1 },
        /* chybí celá poslední stopa (dřív "OK") */
        { 0x100 + 5 * CUT_TRACK, 1, 5, DSK_DIAG_IMAGE_BAD_TRACKCOUNT | DSK_DIAG_IMAGE_TRACK_ERRORS, 0x100 + 5 * CUT_TRACK, 1 },
        /* totéž u dvou stran: chybí druhá strana */
        { 0x100 + 5 * CUT_TRACK, 2, 5, DSK_DIAG_IMAGE_BAD_TRACKCOUNT | DSK_DIAG_IMAGE_TRACK_ERRORS | DSK_DIAG_IMAGE_ODD_DOUBLE, 0x100 + 5 * CUT_TRACK, 1 },
        /* není ani jedna stopa */
        { 0x100, 1, 0, DSK_DIAG_IMAGE_BAD_TRACKCOUNT | DSK_DIAG_IMAGE_TRACK_ERRORS, 0x100, 0 },
    };
    for ( size_t i = 0; i < sizeof ( c ) / sizeof ( c[0] ); i++ ) {
        st_HANDLER h;
        TEST_ASSERT_OK ( cut_image ( &h, c[i].size, c[i].sides ) );
        st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
        TEST_ASSERT_NOT_NULL ( diag );
        TEST_ASSERT_EQ_INT ( diag->actual_tracks, c[i].actual );
        TEST_ASSERT_EQ_INT ( diag->image_flags, c[i].flags );
        TEST_ASSERT_EQ_INT ( (int) diag->expected_image_size, (int) c[i].expected );
        TEST_ASSERT_EQ_INT ( (int) diag->actual_file_size, (int) c[i].size );
        TEST_ASSERT_EQ_INT ( dsk_tools_diag_has_repairable_errors ( diag ), c[i].repairable );
        TEST_ASSERT_EQ_INT ( dsk_tools_diag_has_fatal_errors ( diag ), !c[i].repairable );
        TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) c[i].size );
        dsk_tools_destroy_diag_result ( diag );
        free_test_disk ( &h );
    }
    return 0;
}

/** @brief Oprava useknutého obrazu: zbylé bajty beze změny, chybějící data filler, výsledek bez nálezů. */
static int test_repair_truncated ( void )
{
    static const struct { uint32_t size; int sides; int tracks; } c[] = {
        { 0x100 + 5 * CUT_TRACK + 0x900, 1, 6 },         /* doplní data */
        { 0x100 + 5 * CUT_TRACK + 0x100, 1, 6 },
        { 0x100 + 5 * CUT_TRACK, 1, 5 },                 /* opraví počet stop */
        { 0x100 + 5 * CUT_TRACK, 2, 6 },                 /* doplní prázdnou druhou stranu */
        { 0x100 + 4 * CUT_TRACK + 0x900, 2, 6 },         /* doplní data i druhou stranu */
    };
    for ( size_t i = 0; i < sizeof ( c ) / sizeof ( c[0] ); i++ ) {
        st_HANDLER full, h;
        TEST_ASSERT_OK ( cut_image ( &full, 0x100 + 6 * CUT_TRACK, c[i].sides ) );
        TEST_ASSERT_OK ( cut_image ( &h, c[i].size, c[i].sides ) );
        st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
        TEST_ASSERT_NOT_NULL ( diag );
        TEST_ASSERT_OK ( dsk_tools_repair ( &h, diag ) );
        dsk_tools_destroy_diag_result ( diag );

        diag = dsk_tools_diagnose ( &h );
        TEST_ASSERT_NOT_NULL ( diag );
        TEST_ASSERT_EQ_INT ( diag->image_flags, DSK_DIAG_IMAGE_OK );
        TEST_ASSERT_EQ_INT ( diag->actual_tracks, c[i].tracks );
        dsk_tools_destroy_diag_result ( diag );
        TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, 0x100 + c[i].tracks * CUT_TRACK );
        if ( c[i].tracks == 6 ) {
            /* chyběl jen filler, takže vyjde původní obraz */
            TEST_ASSERT ( memcmp ( h.spec.memspec.ptr, full.spec.memspec.ptr, full.spec.memspec.size ) == 0, "original image" );
        } else {
            TEST_ASSERT ( memcmp ( h.spec.memspec.ptr + 0x100, full.spec.memspec.ptr + 0x100, 5 * CUT_TRACK ) == 0, "tracks kept" );
        }
        free_test_disk ( &h );
        free_test_disk ( &full );
    }
    return 0;
}


/** @brief Diagnostika musí vrátit přesně `flags`, po opravě čistý obraz. @return 1 = sedí, 0 = ne. */
static int diagnose_and_repair ( st_HANDLER *h, int flags )
{
    st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( h );
    if ( diag == NULL ) return 0;
    int ok = ( (int) diag->image_flags == flags ) && EXIT_SUCCESS == dsk_tools_repair ( h, diag );
    dsk_tools_destroy_diag_result ( diag );
    if ( ( diag = dsk_tools_diagnose ( h ) ) == NULL ) return 0;
    ok = ok && diag->image_flags == DSK_DIAG_IMAGE_OK;
    dsk_tools_destroy_diag_result ( diag );
    return ok;
}


/** @brief Stopa se sektory různých velikostí není chyba a repair obraz nezmění ani nezkrátí (bug 2026-12-17-009). */
static int test_mixed_sector_sizes_kept ( void )
{
    const uint32_t size = 0x100 + 6 * CUT_TRACK;
    const uint32_t track2 = 0x100 + 2 * CUT_TRACK;
    st_HANDLER h;
    TEST_ASSERT_OK ( cut_image ( &h, size, 1 ) );
    uint8_t *before = malloc ( size );
    TEST_ASSERT_NOT_NULL ( before );

    /* stopa 2: 8 x 512 a 2 x 256 B, v souboru stejně dlouhá jako 9 x 512 B */
    st_DSK_TRACK_INFO *trk = (st_DSK_TRACK_INFO *) ( h.spec.memspec.ptr + track2 );
    trk->sectors = 10;
    trk->sinfo[9] = trk->sinfo[8];
    for ( int i = 8; i < 10; i++ ) {
        trk->sinfo[i].sector = (uint8_t) ( i + 1 );
        trk->sinfo[i].ssize = DSK_SECTOR_SIZE_256;
        dsk_sector_info_set_data_length ( &trk->sinfo[i], 256 );
    }
    memcpy ( before, h.spec.memspec.ptr, size );
    TEST_ASSERT ( diagnose_and_repair ( &h, DSK_DIAG_IMAGE_OK ), "mixed track is valid" );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );
    TEST_ASSERT_EQ_MEM ( h.spec.memspec.ptr, before, size );

    /* špatná tsize v hlavičce obrazu se spočítá ze sektorů */
    h.spec.memspec.ptr[offsetof ( st_DSK_HEADER, tsize ) + 2] = 0x20;
    TEST_ASSERT ( diagnose_and_repair ( &h, DSK_DIAG_IMAGE_BAD_TSIZE ), "tsize repaired" );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );
    TEST_ASSERT_EQ_MEM ( h.spec.memspec.ptr, before, size );

    /* chybná velikost jen v Sector Info: velikost stopy platí z hlavičky, ale sektory by se četly na špatném místě */
    trk = (st_DSK_TRACK_INFO *) ( h.spec.memspec.ptr + 0x100 + 3 * CUT_TRACK );
    trk->sinfo[0].ssize = DSK_SECTOR_SIZE_1024;
    st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_EQ_INT ( (int) diag->image_flags, DSK_DIAG_IMAGE_TRACK_ERRORS );
    TEST_ASSERT_EQ_INT ( diag->tracks[3].flags, DSK_DIAG_TRACK_SECTOR_SIZES );
    TEST_ASSERT ( !dsk_tools_diag_has_repairable_errors ( diag ) && dsk_tools_diag_has_fatal_errors ( diag ), "not repairable" );
    TEST_ASSERT_OK ( dsk_tools_repair ( &h, diag ) );
    dsk_tools_destroy_diag_result ( diag );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );

    free ( before );
    free_test_disk ( &h );
    return 0;
}


/** @brief Výplň za posledním sektorem stopy, kterou potvrzují délky dat sektorů, není chyba; smíšená poslední stopa se neuřízne. */
static int test_track_padding_is_valid ( void )
{
    const uint32_t size = 0x100 + 6 * CUT_TRACK;
    for ( int t = 2; t <= 5; t += 3 ) {
        st_HANDLER h;
        TEST_ASSERT_OK ( cut_image ( &h, size, 1 ) );
        uint8_t *before = malloc ( size );
        TEST_ASSERT_NOT_NULL ( before );
        st_DSK_TRACK_INFO *trk = (st_DSK_TRACK_INFO *) ( h.spec.memspec.ptr + 0x100 + (uint32_t) t * CUT_TRACK );
        trk->sectors = 8; /* 8 x 512 B a 512 B výplně */
        memcpy ( before, h.spec.memspec.ptr, size );
        TEST_ASSERT ( diagnose_and_repair ( &h, DSK_DIAG_IMAGE_OK ), "padding is valid" );
        TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );
        TEST_ASSERT_EQ_MEM ( h.spec.memspec.ptr, before, size );

        /* nepotvrzuje-li menší součet délka dat, sektory za chybným kódem leží jinde, než kde je čtení hledá */
        trk->sinfo[0].ssize = DSK_SECTOR_SIZE_256;
        st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
        TEST_ASSERT_NOT_NULL ( diag );
        TEST_ASSERT_EQ_INT ( diag->tracks[t].flags, DSK_DIAG_TRACK_SECTOR_SIZES );
        dsk_tools_destroy_diag_result ( diag );
        free ( before );
        free_test_disk ( &h );
    }

    /* poslední stopa 8 x 512 a 2 x 256 B se špatnou tsize a daty navíc za koncem obrazu */
    st_HANDLER h;
    TEST_ASSERT_OK ( cut_image ( &h, size, 1 ) );
    st_DSK_TRACK_INFO *trk = (st_DSK_TRACK_INFO *) ( h.spec.memspec.ptr + 0x100 + 5 * CUT_TRACK );
    trk->sectors = 10;
    trk->sinfo[9] = trk->sinfo[8];
    for ( int i = 8; i < 10; i++ ) {
        trk->sinfo[i].sector = (uint8_t) ( i + 1 );
        trk->sinfo[i].ssize = DSK_SECTOR_SIZE_256;
        dsk_sector_info_set_data_length ( &trk->sinfo[i], 256 );
    }
    uint8_t *before = malloc ( size );
    TEST_ASSERT_NOT_NULL ( before );
    memcpy ( before, h.spec.memspec.ptr, size );
    h.spec.memspec.ptr[offsetof ( st_DSK_HEADER, tsize ) + 5] = 0x20;
    TEST_ASSERT_OK ( generic_driver_truncate ( &h, size + 0x300 ) );
    TEST_ASSERT ( diagnose_and_repair ( &h, DSK_DIAG_IMAGE_BAD_TSIZE | DSK_DIAG_IMAGE_TRAILING_DATA ), "mixed last track repaired" );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );
    TEST_ASSERT_EQ_MEM ( h.spec.memspec.ptr, before, size );
    free ( before );
    free_test_disk ( &h );
    return 0;
}


/** @brief repair nezahodí platná data: delší sektor na poslední stopě a poškozená hlavička stopy uprostřed jsou neopravitelné. */
static int test_repair_keeps_valid_data ( void )
{
    const uint32_t size = 0x100 + 6 * CUT_TRACK;
    for ( int damage = 0; damage < 2; damage++ ) {
        st_HANDLER h;
        TEST_ASSERT_OK ( cut_image ( &h, size, 1 ) );
        int track = 5, flags = DSK_DIAG_TRACK_SECTOR_SIZES;
        if ( damage == 0 ) {
            /* sektor 1 poslední stopy má tři kopie (1536 B), za obrazem je 300 B navíc */
            TEST_ASSERT_OK ( generic_driver_truncate ( &h, size + 0x400 + 300 ) );
            st_DSK_TRACK_INFO *trk = (st_DSK_TRACK_INFO *) ( h.spec.memspec.ptr + 0x100 + 5 * CUT_TRACK );
            dsk_sector_info_set_data_length ( &trk->sinfo[0], 1536 );
            h.spec.memspec.ptr[offsetof ( st_DSK_HEADER, tsize ) + 5] = 0x17;
        } else {
            track = 2;
            flags = DSK_DIAG_TRACK_NO_TRACKINFO;
            memset ( h.spec.memspec.ptr + 0x100 + 2 * CUT_TRACK, 0, 5 );
        }
        st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
        TEST_ASSERT_NOT_NULL ( diag );
        TEST_ASSERT_EQ_INT ( diag->tracks[track].flags, flags );
        TEST_ASSERT ( dsk_tools_diag_has_fatal_errors ( diag ), "fatal, the file is not saved" );
        dsk_tools_destroy_diag_result ( diag );
        free_test_disk ( &h );
    }

    /* za poslední platnou stopou jen neznámá data: obraz se dál zkrátí */
    st_HANDLER h;
    TEST_ASSERT_OK ( cut_image ( &h, size, 1 ) );
    memset ( h.spec.memspec.ptr + 0x100 + 5 * CUT_TRACK, 0, 5 );
    st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_EQ_INT ( diag->tracks[5].flags, DSK_DIAG_TRACK_NO_TRACKINFO );
    TEST_ASSERT ( !dsk_tools_diag_has_fatal_errors ( diag ), "repairable" );
    TEST_ASSERT_OK ( dsk_tools_repair ( &h, diag ) );
    dsk_tools_destroy_diag_result ( diag );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) ( 0x100 + 5 * CUT_TRACK ) );
    free_test_disk ( &h );
    return 0;
}


/**
 * @brief Obraz, ve kterém za poslední použitelnou stopou leží další, repair odmítne beze změny.
 *
 * Poškozená hlavička jedné stopy (i s chybným tsize), dvě poškozené hlavičky za sebou, nesmyslný počet sektorů
 * a počet stop v hlavičce obrazu menší než skutečný.
 */
static int test_repair_refuses_tracks_behind ( void )
{
    const uint32_t size = 0x100 + 6 * CUT_TRACK;
    for ( int damage = 0; damage < 6; damage++ ) {
        st_HANDLER h;
        TEST_ASSERT_OK ( cut_image ( &h, size, 1 ) );
        uint8_t *img = h.spec.memspec.ptr;
        uint8_t *track2 = img + 0x100 + 2 * CUT_TRACK;
        uint8_t *tsize = img + offsetof ( st_DSK_HEADER, tsize );
        if ( damage < 4 ) memset ( track2, 0, 5 );
        if ( damage == 1 ) tsize[2] = 0;
        if ( damage == 2 ) tsize[2]++;
        if ( damage == 3 ) memset ( track2 + CUT_TRACK, 0, 5 );
        if ( damage == 4 ) track2[offsetof ( st_DSK_TRACK_INFO, sectors )] = 0xff;
        if ( damage == 5 ) img[offsetof ( st_DSK_HEADER, tracks )] = 3;
        uint8_t *before = malloc ( size );
        TEST_ASSERT_NOT_NULL ( before );
        memcpy ( before, img, size );

        st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
        TEST_ASSERT_NOT_NULL ( diag );
        TEST_ASSERT ( diag->image_flags & DSK_DIAG_IMAGE_TRACKS_FOLLOW, "more tracks behind" );
        TEST_ASSERT ( dsk_tools_diag_has_fatal_errors ( diag ), "fatal" );
        TEST_ASSERT ( EXIT_SUCCESS != dsk_tools_repair ( &h, diag ), "refused" );
        dsk_tools_destroy_diag_result ( diag );
        TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );
        TEST_ASSERT_EQ_MEM ( h.spec.memspec.ptr, before, size );
        free ( before );
        free_test_disk ( &h );
    }
    return 0;
}


/**
 * @brief Diagnostika a oprava najdou všechny stopy, i když se údaje o velikosti stopy rozcházejí (bug 2026-12-17-009).
 *
 * Velikost stopy je v obrazu třikrát (hlavička obrazu, hlavička stopy, Sector Info). Rozhoduje ta, za kterou leží
 * další stopa nebo konec obrazu. Ověřeno u prostřední i poslední stopy, jedno- i oboustranného obrazu.
 */
static int test_repair_ambiguous_track_size ( void )
{
    const uint32_t size = 0x100 + 6 * CUT_TRACK;
    for ( int sides = 1; sides <= 2; sides++ ) {
        for ( int t = 2; t <= 5; t += 3 ) {
            for ( int damage = 0; damage < 4; damage++ ) {
                st_HANDLER h;
                TEST_ASSERT_OK ( cut_image ( &h, size, sides ) );
                st_DSK_TRACK_INFO *trk = (st_DSK_TRACK_INFO *) ( h.spec.memspec.ptr + 0x100 + (uint32_t) t * CUT_TRACK );
                uint8_t *tsize = h.spec.memspec.ptr + offsetof ( st_DSK_HEADER, tsize ) + t;
                const uint8_t good = *tsize;
                /* ve všech případech součet Sector Info nesedí: repair obraz zachová, ale stopu ohlásí jako neopravitelnou */
                int flags = DSK_DIAG_IMAGE_TRACK_ERRORS;
                switch ( damage ) {
                    case 0: /* jeden chybný kód v Sector Info a zároveň chybná tsize */
                        trk->sinfo[0].ssize = DSK_SECTOR_SIZE_1024;
                        *tsize = 0x20;
                        flags |= DSK_DIAG_IMAGE_BAD_TSIZE;
                        break;
                    case 1: /* kódy velikostí přepsané hodnotou E5h a tsize = 0 */
                        for ( int i = 0; i < 9; i++ ) trk->sinfo[i].ssize = 0xE5;
                        *tsize = 0;
                        flags |= DSK_DIAG_IMAGE_BAD_TSIZE;
                        break;
                    case 2: /* platná stopa 8 x 512 a 4 x 128 B: kód 0 se čte jako velikost z hlavičky stopy */
                        trk->sectors = 12;
                        for ( int i = 8; i < 12; i++ ) {
                            trk->sinfo[i] = trk->sinfo[7];
                            trk->sinfo[i].sector = (uint8_t) ( i + 1 );
                            trk->sinfo[i].ssize = DSK_SECTOR_SIZE_128;
                            dsk_sector_info_set_data_length ( &trk->sinfo[i], 128 );
                        }
                        break;
                    default: /* hlavička stopy tvrdí 256 B, Sector Info velikost neuvádí, tsize je správná */
                        trk->ssize = DSK_SECTOR_SIZE_256;
                        for ( int i = 0; i < 9; i++ ) trk->sinfo[i].ssize = 0;
                        break;
                }
                uint8_t *expected = malloc ( size );
                TEST_ASSERT_NOT_NULL ( expected );
                memcpy ( expected, h.spec.memspec.ptr, size );
                expected[offsetof ( st_DSK_HEADER, tsize ) + t] = good;
                st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
                TEST_ASSERT_NOT_NULL ( diag );
                TEST_ASSERT_EQ_INT ( (int) diag->image_flags, flags );
                TEST_ASSERT ( dsk_tools_diag_has_fatal_errors ( diag ), "sector sizes are reported" );
                TEST_ASSERT_OK ( dsk_tools_repair ( &h, diag ) );
                dsk_tools_destroy_diag_result ( diag );
                diag = dsk_tools_diagnose ( &h );
                TEST_ASSERT_NOT_NULL ( diag );
                TEST_ASSERT_EQ_INT ( (int) diag->image_flags, DSK_DIAG_IMAGE_TRACK_ERRORS );
                for ( int i = 0; i < diag->count_tracks; i++ ) {
                    TEST_ASSERT_EQ_INT ( diag->tracks[i].flags, i == t ? DSK_DIAG_TRACK_SECTOR_SIZES : DSK_DIAG_TRACK_OK );
                }
                dsk_tools_destroy_diag_result ( diag );
                TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );
                TEST_ASSERT_EQ_MEM ( h.spec.memspec.ptr, expected, size );
                free ( expected );
                free_test_disk ( &h );
            }
        }
    }
    return 0;
}


/** @brief Poslední smíšená stopa useknutá přesně za počtem krát velikost z hlavičky stopy je TRUNCATED a repair ji doplní. */
static int test_truncated_mixed_last_track ( void )
{
    /* stopa 5: hlavička 256 B, sektory 5 x 256 a 5 x 512 B = 3840 B; v souboru zbylo 10 x 256 B */
    const uint32_t track5 = 0x100 + 5 * CUT_TRACK;
    st_HANDLER h;
    TEST_ASSERT_OK ( cut_image ( &h, track5 + 0x100 + 2560, 1 ) );
    st_DSK_TRACK_INFO *trk = (st_DSK_TRACK_INFO *) ( h.spec.memspec.ptr + track5 );
    trk->ssize = DSK_SECTOR_SIZE_256;
    trk->sectors = 10;
    for ( int i = 0; i < 10; i++ ) {
        trk->sinfo[i] = trk->sinfo[0];
        trk->sinfo[i].sector = (uint8_t) ( i + 1 );
        trk->sinfo[i].ssize = ( i < 5 ) ? DSK_SECTOR_SIZE_256 : DSK_SECTOR_SIZE_512;
        dsk_sector_info_set_data_length ( &trk->sinfo[i], ( i < 5 ) ? 256 : 512 );
    }
    h.spec.memspec.ptr[offsetof ( st_DSK_HEADER, tsize ) + 5] = ( 0x100 + 3840 ) / 0x100;
    TEST_ASSERT ( diagnose_and_repair ( &h, DSK_DIAG_IMAGE_TRUNCATED | DSK_DIAG_IMAGE_TRACK_ERRORS ), "truncated track repaired" );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) ( track5 + 0x100 + 3840 ) );
    uint8_t sec[512];
    TEST_ASSERT_OK ( dsk_read_sector_sized ( &h, 5, 10, sec, sizeof ( sec ) ) );
    free_test_disk ( &h );
    return 0;
}


/** @brief Pořadí zápisu (od 0), který failing_write_cb() odmítne; počítadlo g_write_no. */
static int g_fail_write, g_write_no;

/** @brief Zápis do paměti, ze kterého jediný (g_fail_write) selže. */
static int failing_write_cb ( st_HANDLER *h, uint32_t offset, void *buffer, uint32_t count_bytes, uint32_t *writelen )
{
    *writelen = 0;
    if ( g_write_no++ == g_fail_write ) return EXIT_FAILURE;
    return g_memory_driver_realloc.write_cb ( h, offset, buffer, count_bytes, writelen );
}

/** @brief Chyba kteréhokoli zápisu při vytváření obrazu je chyba celé operace, i u posledního sektoru (bug 2026-12-17-028). */
static int test_create_reports_write_error ( void )
{
    st_DRIVER driver = g_memory_driver_realloc;
    driver.write_cb = failing_write_cb;

    /* 1 stopa s 3 sektory po 128 B: lichý počet doplní výplň na 256 B */
    st_DSK_DESCRIPTION *desc = calloc ( 1, dsk_tools_compute_description_size ( 1 ) );
    TEST_ASSERT_NOT_NULL ( desc );
    desc->count_rules = 1;
    desc->tracks = 1;
    desc->sides = 1;
    dsk_tools_assign_description ( desc, 0, 0, 3, DSK_SECTOR_SIZE_128, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );

    /* 6 zápisů: hlavička obrazu, hlavička stopy, 3 sektory a výplň; -1 = nic neselže */
    for ( g_fail_write = -1; g_fail_write < 6; g_fail_write++ ) {
        st_HANDLER *h = generic_driver_open_memory ( NULL, &driver, 1 );
        TEST_ASSERT_NOT_NULL ( h );
        h->spec.memspec.swelling_enabled = 1;
        g_write_no = 0;
        const int res = dsk_tools_create_image ( h, desc );
        generic_driver_close ( h );
        free ( h );
        TEST_ASSERT_EQ_INT ( res, g_fail_write < 0 ? EXIT_SUCCESS : EXIT_FAILURE );
        if ( g_fail_write < 0 ) TEST_ASSERT_EQ_INT ( g_write_no, 6 );
    }
    free ( desc );
    return 0;
}


/** @brief Sektor menší než velikost z hlavičky stopy se čte a zapisuje jen ve své velikosti (bug 2026-12-17-013). */
static int test_sector_own_size ( void )
{
    const uint32_t size = 0x100 + 6 * CUT_TRACK;
    st_HANDLER h;
    TEST_ASSERT_OK ( cut_image ( &h, size, 1 ) );

    /* stopa 2: 8 x 512 a 2 x 256 B */
    st_DSK_TRACK_INFO *trk = (st_DSK_TRACK_INFO *) ( h.spec.memspec.ptr + 0x100 + 2 * CUT_TRACK );
    trk->sectors = 10;
    trk->sinfo[9] = trk->sinfo[8];
    for ( int i = 8; i < 10; i++ ) {
        trk->sinfo[i].sector = (uint8_t) ( i + 1 );
        trk->sinfo[i].ssize = DSK_SECTOR_SIZE_256;
    }
    uint8_t *before = malloc ( size );
    TEST_ASSERT_NOT_NULL ( before );
    memcpy ( before, h.spec.memspec.ptr, size );

    uint32_t offset = 0;
    uint16_t ssize = 0;
    TEST_ASSERT_OK ( dsk_read_short_sector_info ( &h, NULL, NULL, 2, 8, &offset, &ssize ) );
    TEST_ASSERT_EQ_INT ( ssize, 512 );
    TEST_ASSERT_OK ( dsk_read_short_sector_info ( &h, NULL, NULL, 2, 10, &offset, &ssize ) );
    TEST_ASSERT_EQ_INT ( ssize, 256 );
    TEST_ASSERT_EQ_INT ( (int) offset, 0x100 + 3 * CUT_TRACK - 256 );

    /* zápis posledního sektoru nesmí zasáhnout hlavičku další stopy, čtení buffer za 256 B */
    uint8_t buf[512];
    memset ( buf, 0xAA, sizeof ( buf ) );
    TEST_ASSERT_OK ( dsk_write_sector ( &h, 2, 10, buf ) );
    memset ( before + offset, 0xAA, 256 );
    TEST_ASSERT_EQ_MEM ( h.spec.memspec.ptr, before, size );
    memset ( buf, 0x55, sizeof ( buf ) );
    TEST_ASSERT_OK ( dsk_read_sector ( &h, 2, 10, buf ) );
    TEST_ASSERT_EQ_INT ( buf[255], 0xAA );
    TEST_ASSERT_EQ_INT ( buf[256], 0x55 );

    /* volající s pevnou velikostí dostane chybu a nic se nepřenese */
    memset ( buf, 0x55, sizeof ( buf ) );
    TEST_ASSERT_FAIL ( dsk_read_sector_sized ( &h, 2, 10, buf, 512 ) );
    TEST_ASSERT_EQ_INT ( (int) h.err, (int) DSK_ERROR_SECTOR_SIZE );
    TEST_ASSERT_EQ_INT ( buf[0], 0x55 );
    TEST_ASSERT_FAIL ( dsk_write_sector_sized ( &h, 2, 10, buf, 512 ) );
    TEST_ASSERT_EQ_MEM ( h.spec.memspec.ptr, before, size );
    TEST_ASSERT_OK ( dsk_read_sector_sized ( &h, 2, 10, buf, 256 ) );
    TEST_ASSERT_EQ_INT ( buf[0], 0xAA );

    free ( before );
    free_test_disk ( &h );
    return 0;
}


/** @brief Useknutý obraz: přidání stop a změna velikosti stopy skončí chybou DSK_ERROR_TRUNCATED a obraz nezmění ani bajt. */
static int test_truncated_refuses_resize ( void )
{
    const uint32_t size = 0x100 + 5 * CUT_TRACK + 0x900;
    st_HANDLER h;
    TEST_ASSERT_OK ( cut_image ( &h, size, 1 ) );
    uint8_t *before = malloc ( size );
    TEST_ASSERT_NOT_NULL ( before );
    memcpy ( before, h.spec.memspec.ptr, size );

    uint8_t map[DSK_MAX_SECTORS];
    dsk_tools_make_sector_map ( 10, DSK_SEC_ORDER_NORMAL, map );
    st_DSK_DESCRIPTION *desc = calloc ( 1, dsk_tools_compute_description_size ( 1 ) );
    TEST_ASSERT_NOT_NULL ( desc );
    desc->count_rules = 1;
    desc->sides = 1;
    desc->tracks = 8;
    dsk_tools_assign_description ( desc, 0, 6, 9, DSK_SECTOR_SIZE_512, DSK_SEC_ORDER_NORMAL, NULL, 0xE5 );

    TEST_ASSERT ( EXIT_SUCCESS != dsk_tools_add_tracks ( &h, desc ), "add tracks" );
    TEST_ASSERT_EQ_INT ( (int) h.err, DSK_ERROR_TRUNCATED );
    TEST_ASSERT ( strstr ( dsk_error_message ( &h, h.driver ), "truncated" ) != NULL, "message" );
    /* zvětšení i zmenšení stopy přesouvá konec obrazu */
    h.err = HANDLER_ERROR_NONE;
    TEST_ASSERT ( EXIT_SUCCESS != dsk_tools_change_track ( &h, NULL, 1, 10, DSK_SECTOR_SIZE_512, map, 0 ), "grow" );
    TEST_ASSERT_EQ_INT ( (int) h.err, DSK_ERROR_TRUNCATED );
    TEST_ASSERT ( EXIT_SUCCESS != dsk_tools_change_track ( &h, NULL, 1, 8, DSK_SECTOR_SIZE_512, map, 0 ), "shrink" );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );
    TEST_ASSERT_EQ_MEM ( h.spec.memspec.ptr, before, size );

    /* stejná velikost nic nepřesouvá; po repair jde i přidání */
    TEST_ASSERT_OK ( dsk_tools_change_track ( &h, NULL, 1, 9, DSK_SECTOR_SIZE_512, map, 0 ) );
    st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_OK ( dsk_tools_repair ( &h, diag ) );
    dsk_tools_destroy_diag_result ( diag );
    TEST_ASSERT_OK ( dsk_tools_add_tracks ( &h, desc ) );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, 0x100 + 8 * CUT_TRACK );
    free ( desc );
    free ( before );
    free_test_disk ( &h );
    return 0;
}


/* ====================================================================
 *  Neformátované stopy na konci tabulky velikostí (bug 2027-01-01-001)
 * ==================================================================== */


/**
 * @brief Přepíše v hlavičce obrazu počet stop na stranu (a volitelně počet stran), tabulku velikostí nechá.
 *
 * @param h      Handler obrazu.
 * @param tracks Nová hodnota pole tracks.
 * @param sides  Nová hodnota pole sides; 0 = beze změny.
 * @return EXIT_SUCCESS / EXIT_FAILURE
 */
static int set_header_tracks ( st_HANDLER *h, uint8_t tracks, uint8_t sides )
{
    st_DSK_HEADER hdr;
    if ( EXIT_SUCCESS != read_header ( h, &hdr ) ) return EXIT_FAILURE;
    hdr.tracks = tracks;
    if ( sides != 0 ) hdr.sides = sides;
    return generic_driver_write ( h, 0, &hdr, sizeof ( hdr ) );
}


/**
 * @brief Hlavička uvádí víc stop, než má obraz, a přebývající mají tsize 0: obraz se čte s existujícími stopami.
 *
 * Tvar obrazu gunfright.dsk (DSKLib v1.1): 80 stop na 2 strany v hlavičce,
 * v souboru 10 válců. Počet stop je bez neformátovaných, geometrie se určí,
 * diagnostika rozdíl dál hlásí a repair ho srovná; čtení obraz nemění.
 */
static int test_unformatted_tail_tracks ( void )
{
    st_HANDLER h;
    st_DSK_SHORT_IMAGE_INFO iinfo;
    st_DSK_SHORT_TRACK_INFO tinfo;

    /* dvě strany: 10 válců, hlavička 80 */
    TEST_ASSERT_OK ( create_test_disk ( &h, 10, 2, 16, DSK_SECTOR_SIZE_256, 0xff ) );
    const uint32_t size = h.spec.memspec.size;
    TEST_ASSERT_OK ( set_header_tracks ( &h, 80, 0 ) );

    TEST_ASSERT_OK ( dsk_read_short_image_info ( &h, &iinfo ) );
    TEST_ASSERT_EQ_INT ( iinfo.tracks, 10 );
    TEST_ASSERT_EQ_INT ( iinfo.sides, 2 );
    TEST_ASSERT_EQ_INT ( iinfo.header_tracks, 80 );
    TEST_ASSERT_EQ_INT ( iinfo.unformatted_tracks, 140 );
    TEST_ASSERT_OK ( dsk_read_short_track_info ( &h, &iinfo, 19, &tinfo ) );
    TEST_ASSERT ( EXIT_SUCCESS != dsk_read_short_track_info ( &h, &iinfo, 20, &tinfo ), "track 20 does not exist" );

    st_DSK_TOOLS_TRACKS_RULES_INFO *rules = dsk_tools_get_tracks_rules ( &h );
    TEST_ASSERT_NOT_NULL ( rules );
    TEST_ASSERT_EQ_INT ( rules->total_tracks, 20 );
    TEST_ASSERT_EQ_INT ( rules->unformatted_tracks, 140 );
    TEST_ASSERT_EQ_INT ( rules->count_rules, 1 );
    TEST_ASSERT_EQ_INT ( rules->rule[0].count_tracks, 20 );
    dsk_tools_destroy_track_rules ( rules );

    /* diagnostika měří proti hlavičce a nález hlásí jako dřív */
    st_DSK_DIAG_RESULT *diag = dsk_tools_diagnose ( &h );
    TEST_ASSERT_NOT_NULL ( diag );
    TEST_ASSERT_EQ_INT ( diag->header_tracks, 160 );
    TEST_ASSERT_EQ_INT ( diag->actual_tracks, 20 );
    TEST_ASSERT_EQ_INT ( diag->image_flags, DSK_DIAG_IMAGE_BAD_TRACKCOUNT | DSK_DIAG_IMAGE_TRACK_ERRORS );
    TEST_ASSERT_EQ_INT ( dsk_tools_diag_has_repairable_errors ( diag ), 1 );
    dsk_tools_destroy_diag_result ( diag );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );

    /* repair srovná hlavičku, pak už nic nepřebývá */
    TEST_ASSERT ( diagnose_and_repair ( &h, DSK_DIAG_IMAGE_BAD_TRACKCOUNT | DSK_DIAG_IMAGE_TRACK_ERRORS ), "repair" );
    TEST_ASSERT_OK ( dsk_read_short_image_info ( &h, &iinfo ) );
    TEST_ASSERT_EQ_INT ( iinfo.tracks, 10 );
    TEST_ASSERT_EQ_INT ( iinfo.header_tracks, 10 );
    TEST_ASSERT_EQ_INT ( iinfo.unformatted_tracks, 0 );
    TEST_ASSERT_EQ_INT ( (int) h.spec.memspec.size, (int) size );
    free_test_disk ( &h );

    /* jedna strana: 5 stop, hlavička 40 */
    TEST_ASSERT_OK ( create_test_disk ( &h, 5, 1, 9, DSK_SECTOR_SIZE_512, 0xe5 ) );
    TEST_ASSERT_OK ( set_header_tracks ( &h, 40, 0 ) );
    TEST_ASSERT_OK ( dsk_read_short_image_info ( &h, &iinfo ) );
    TEST_ASSERT_EQ_INT ( iinfo.tracks, 5 );
    TEST_ASSERT_EQ_INT ( iinfo.unformatted_tracks, 35 );
    rules = dsk_tools_get_tracks_rules ( &h );
    TEST_ASSERT_NOT_NULL ( rules );
    TEST_ASSERT_EQ_INT ( rules->total_tracks, 5 );
    dsk_tools_destroy_track_rules ( rules );
    free_test_disk ( &h );

    /* obraz bez přebývajících stop: nic se nevynechává */
    TEST_ASSERT_OK ( create_test_disk ( &h, 5, 2, 9, DSK_SECTOR_SIZE_512, 0xe5 ) );
    TEST_ASSERT_OK ( dsk_read_short_image_info ( &h, &iinfo ) );
    TEST_ASSERT_EQ_INT ( iinfo.tracks, 5 );
    TEST_ASSERT_EQ_INT ( iinfo.unformatted_tracks, 0 );
    free_test_disk ( &h );
    return 0;
}


/**
 * @brief Dvě strany a lichý počet formátovaných stop: vynechají se jen celé válce, neúplný válec zůstává chybou.
 */
static int test_unformatted_tail_odd_2sided ( void )
{
    st_HANDLER h;
    st_DSK_SHORT_IMAGE_INFO iinfo;

    /* 5 stop vytvořených jednostranně, hlavička přepsaná na 40 válců a 2 strany */
    TEST_ASSERT_OK ( create_test_disk ( &h, 5, 1, 9, DSK_SECTOR_SIZE_512, 0xe5 ) );
    TEST_ASSERT_OK ( set_header_tracks ( &h, 40, 2 ) );
    TEST_ASSERT_OK ( dsk_read_short_image_info ( &h, &iinfo ) );
    TEST_ASSERT_EQ_INT ( iinfo.tracks, 3 );
    TEST_ASSERT_EQ_INT ( iinfo.unformatted_tracks, 74 );
    TEST_ASSERT ( dsk_tools_get_tracks_rules ( &h ) == NULL, "half a cylinder is still an error" );
    free_test_disk ( &h );
    return 0;
}


int main ( void )
{
    memory_driver_init ();

    TEST_INIT ();

    /* vytváření DSK */
    RUN_TEST ( test_create_1sided );
    RUN_TEST ( test_create_2sided );
    RUN_TEST ( test_create_fsmz_geometry );
    RUN_TEST ( test_create_filler );
    RUN_TEST ( test_create_all_sector_sizes );
    RUN_TEST ( test_create_rules_same_order_new_sector_map );

    /* add_tracks */
    RUN_TEST ( test_append_1sided );
    RUN_TEST ( test_append_2sided );
    RUN_TEST ( test_append_preserves_old_data );
    RUN_TEST ( test_append_to_max_tracks );
    RUN_TEST ( test_append_different_sector_size );

    /* shrink */
    RUN_TEST ( test_shrink_1sided );
    RUN_TEST ( test_shrink_2sided );
    RUN_TEST ( test_shrink_to_zero_fails );
    RUN_TEST ( test_shrink_odd_2sided_fails );
    RUN_TEST ( test_shrink_to_minimum );
    RUN_TEST ( test_shrink_2sided_to_minimum );

    /* roundtrip */
    RUN_TEST ( test_append_then_shrink_roundtrip );

    /* set_sector_id / set_sector_ids */
    RUN_TEST ( test_set_sector_id_basic );
    RUN_TEST ( test_set_sector_id_last );
    RUN_TEST ( test_set_sector_id_out_of_range );
    RUN_TEST ( test_set_sector_ids_all );
    RUN_TEST ( test_set_sector_ids_count_mismatch );
    RUN_TEST ( test_set_sector_ids_preserves_data );
    RUN_TEST ( test_set_sector_ids_preserves_fdc );

    /* interakce sector IDs s geometrickými operacemi (P2.1, P2.2) */
    RUN_TEST ( test_shrink_preserves_sector_ids );
    RUN_TEST ( test_append_preserves_sector_ids );
    RUN_TEST ( test_set_sector_ids_duplicate_allowed );

    /* délka dat sektoru v Sector Info (bug 2026-11-10-003) */
    RUN_TEST ( test_create_sets_sector_data_length );
    RUN_TEST ( test_change_track_sets_sector_data_length );
    RUN_TEST ( test_diag_new_image_is_clean );
    RUN_TEST ( test_diag_detects_zero_data_length );
    RUN_TEST ( test_repair_fills_zero_data_length );
    RUN_TEST ( test_repair_keeps_nonzero_data_length );

    /* useknutý obraz (bug 2026-12-17-005) */
    RUN_TEST ( test_read_past_end_fails );
    RUN_TEST ( test_diag_truncated );
    RUN_TEST ( test_repair_truncated );
    RUN_TEST ( test_truncated_refuses_resize );
    RUN_TEST ( test_mixed_sector_sizes_kept );
    RUN_TEST ( test_track_padding_is_valid );
    RUN_TEST ( test_repair_keeps_valid_data );
    RUN_TEST ( test_repair_refuses_tracks_behind );
    RUN_TEST ( test_repair_ambiguous_track_size );
    RUN_TEST ( test_truncated_mixed_last_track );
    RUN_TEST ( test_sector_own_size );
    RUN_TEST ( test_create_reports_write_error );

    /* neformátované stopy na konci tabulky velikostí (bug 2027-01-01-001) */
    RUN_TEST ( test_unformatted_tail_tracks );
    RUN_TEST ( test_unformatted_tail_odd_2sided );

    TEST_SUMMARY ();
}
