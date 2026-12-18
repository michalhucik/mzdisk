/**
 * @file test_panel_geometry.c
 * @brief Testy GUI vrstvy editace geometrie (panel_geometry).
 *
 * Testuje operace append/shrink/change-track přes GUI panel API,
 * které volají dsk_tools funkce s parametry sestavenými z UI stavu.
 *
 * Motivace: Původní bug v GUI append přepisoval DSK header místo
 * přičítání stop a nastavoval absolute_track=0, čímž ničil disk.
 * Knihovní testy (test_dsk_tools) testují dsk_tools přímo - tento
 * soubor testuje GUI wrapper, který bug obsahoval.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "test_framework.h"

#include "libs/dsk/dsk.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "panels/panel_geometry.h"


/* ===================================================================
 *  Pomocné funkce
 * =================================================================== */


/**
 * @brief Vytvoří CP/M SD disk v paměti (160T, 2 strany).
 *
 * Geometrie: stopa 0 = 9x512B LEC, stopa 1 = 16x256B (boot),
 * stopy 2-159 = 9x512B LEC. Handler se alokuje na haldě.
 *
 * @param disc Výstupní diskový obraz.
 * @return EXIT_SUCCESS při úspěchu.
 */
static int create_cpm_sd_memory ( st_MZDSK_DISC *disc )
{
    memset ( disc, 0, sizeof ( *disc ) );

    /* alokovat handler na haldě (st_MZDSK_DISC drží ukazatel) */
    st_HANDLER *h = (st_HANDLER *) calloc ( 1, sizeof ( st_HANDLER ) );
    if ( !h ) return EXIT_FAILURE;

    h->driver = &g_memory_driver_realloc;
    h->spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h->spec.memspec.size = 1;
    h->type = HANDLER_TYPE_MEMORY;
    h->status = HANDLER_STATUS_READY;

    disc->handler = h;
    disc->cache = (uint8_t *) malloc ( 1024 );
    if ( !disc->cache ) { free ( h ); return EXIT_FAILURE; }

    /* 3 pravidla: stopa 0 = 9x512 LEC, stopa 1 = 16x256 (boot), stopy 2+ = 9x512 LEC */
    size_t desc_size = dsk_tools_compute_description_size ( 3 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    if ( !desc ) return EXIT_FAILURE;
    memset ( desc, 0, desc_size );

    desc->tracks = 80;
    desc->sides = 2;
    desc->count_rules = 3;

    dsk_tools_assign_description ( desc, 0, 0, 9, DSK_SECTOR_SIZE_512,
                                    DSK_SEC_ORDER_INTERLACED_LEC, NULL, 0xE5 );
    dsk_tools_assign_description ( desc, 1, 1, 16, DSK_SECTOR_SIZE_256,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0xFF );
    dsk_tools_assign_description ( desc, 2, 2, 9, DSK_SECTOR_SIZE_512,
                                    DSK_SEC_ORDER_INTERLACED_LEC, NULL, 0xE5 );

    int ret = dsk_tools_create_image ( h, desc );
    free ( desc );

    if ( ret != EXIT_SUCCESS ) return EXIT_FAILURE;

    /* naplnit tracks_rules */
    disc->tracks_rules = dsk_tools_get_tracks_rules ( h );
    if ( !disc->tracks_rules ) return EXIT_FAILURE;

    return EXIT_SUCCESS;
}


/**
 * @brief Uvolní zdroje disku vytvořeného v paměti.
 *
 * @param disc Diskový obraz.
 */
static void cleanup_disc ( st_MZDSK_DISC *disc )
{
    if ( disc->tracks_rules ) {
        free ( disc->tracks_rules );
        disc->tracks_rules = NULL;
    }
    if ( disc->cache ) {
        free ( disc->cache );
        disc->cache = NULL;
    }
    if ( disc->handler ) {
        if ( disc->handler->spec.memspec.ptr ) {
            free ( disc->handler->spec.memspec.ptr );
        }
        free ( disc->handler );
        disc->handler = NULL;
    }
}


/**
 * @brief Znovu načte tracks_rules po geometrické změně.
 *
 * @param disc Diskový obraz.
 * @return Nový tracks_rules nebo NULL.
 */
static st_DSK_TOOLS_TRACKS_RULES_INFO* reload_tracks_rules ( st_MZDSK_DISC *disc )
{
    if ( disc->tracks_rules ) {
        free ( disc->tracks_rules );
    }
    disc->tracks_rules = dsk_tools_get_tracks_rules ( disc->handler );
    return disc->tracks_rules;
}


/* ===================================================================
 *  Testy panel_geometry_load
 * =================================================================== */


/** @brief Načtení geometrie z CP/M SD disku. */
static int test_geom_load_cpm_sd ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOMETRY_DATA data;
    panel_geometry_load ( &data, &disc );

    TEST_ASSERT_EQ_INT ( data.is_loaded, 1 );
    TEST_ASSERT_EQ_INT ( data.total_tracks, 160 );
    TEST_ASSERT_EQ_INT ( data.sides, 2 );

    /* stopa 0: 9 sektorů x 512B */
    TEST_ASSERT_EQ_INT ( data.tracks[0].sectors, 9 );
    TEST_ASSERT_EQ_INT ( data.tracks[0].sector_size, 512 );

    /* stopa 1: 16 sektorů x 256B (boot track, invertovaná) */
    TEST_ASSERT_EQ_INT ( data.tracks[1].sectors, 16 );
    TEST_ASSERT_EQ_INT ( data.tracks[1].sector_size, 256 );
    TEST_ASSERT_EQ_INT ( data.tracks[1].is_inverted, 1 );

    /* stopy 2+: 9 sektorů x 512B */
    TEST_ASSERT_EQ_INT ( data.tracks[2].sectors, 9 );
    TEST_ASSERT_EQ_INT ( data.tracks[2].sector_size, 512 );
    TEST_ASSERT_EQ_INT ( data.tracks[159].sectors, 9 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Inverze FS v Geometry (bug 2026-12-14-006): all == true označí všechny stopy, false nic nemění. */
static int test_geom_apply_fs_inversion ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    static st_PANEL_GEOMETRY_DATA data;
    panel_geometry_load ( &data, &disc );
    panel_geometry_apply_fs_inversion ( &data, false );
    TEST_ASSERT ( !data.tracks[0].is_inverted, "CP/M data track normal" );
    TEST_ASSERT ( data.tracks[1].is_inverted, "boot track inverted" );
    TEST_ASSERT ( !data.tracks[159].is_inverted, "last track normal" );

    panel_geometry_apply_fs_inversion ( &data, true );
    for ( int i = 0; i < data.total_tracks; i++ ) {
        if ( !data.tracks[i].is_inverted ) TEST_FAIL ( "track not inverted" );
    }
    panel_geometry_apply_fs_inversion ( NULL, true );

    cleanup_disc ( &disc );
    return 0;
}


/* ===================================================================
 *  Testy panel_geom_edit_append_tracks (REGRESE PRO PŮVODNÍ BUG!)
 * =================================================================== */


/** @brief Append 2 stop přes GUI vrstvu - header.tracks se správně zvýší. */
static int test_geom_append_basic ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );

    edit.at_count = 2;
    edit.at_sectors = 9;
    edit.at_ssize_idx = 2;     /* 512 B */
    edit.at_order_idx = 0;     /* Normal */

    int ret = panel_geom_edit_append_tracks ( &edit, &disc );
    TEST_ASSERT_OK ( ret );
    TEST_ASSERT_EQ_INT ( edit.is_error, 0 );

    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );

    /* KLÍČOVÁ KONTROLA: total_tracks = 162, ne 2! (původní bug) */
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 162 );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->sides, 2 );

    /* ověřit, že nové stopy mají správnou geometrii */
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    TEST_ASSERT_EQ_INT ( geom.tracks[160].sectors, 9 );
    TEST_ASSERT_EQ_INT ( geom.tracks[160].sector_size, 512 );
    TEST_ASSERT_EQ_INT ( geom.tracks[161].sectors, 9 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Useknutý obraz: přidání stop i změna velikosti stopy se odmítnou beze změny a řeknou proč. */
static int test_geom_truncated_refused ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    const uint32_t size = disc.handler->spec.memspec.size - 2304;
    TEST_ASSERT_OK ( generic_driver_truncate ( disc.handler, size ) );

    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.at_count = 2;
    edit.at_sectors = 9;
    edit.at_ssize_idx = 2;
    TEST_ASSERT ( EXIT_SUCCESS != panel_geom_edit_append_tracks ( &edit, &disc ), "append refused" );
    TEST_ASSERT ( edit.is_error && edit.show_result, "error shown" );
    TEST_ASSERT_EQ_STR ( edit.result_msg, "The image is truncated. Repair it with mzdsk-dsk first." );

    edit.ct_track = 2;
    edit.ct_sectors = 10;
    edit.ct_ssize_idx = 2;
    edit.ct_order_idx = 0;
    TEST_ASSERT ( EXIT_SUCCESS != panel_geom_edit_change_track ( &edit, &disc ), "resize refused" );
    TEST_ASSERT_EQ_STR ( edit.result_msg, "The image is truncated. Repair it with mzdsk-dsk first." );

    TEST_ASSERT_EQ_INT ( (int) disc.handler->spec.memspec.size, (int) size );
    TEST_ASSERT_EQ_INT ( reload_tracks_rules ( &disc )->total_tracks, 160 );
    cleanup_disc ( &disc );
    return 0;
}


/** @brief Append zachová data na původních stopách. */
static int test_geom_append_preserves_data ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    /* zapsat vzor do sektoru 1 stopy 2 (datová stopa 9x512B, LEC ID od 1) */
    uint8_t marker[512];
    memset ( marker, 0xAB, sizeof ( marker ) );
    TEST_ASSERT_OK ( dsk_write_sector ( disc.handler, 2, 1, marker ) );

    /* ověřit, že zápis funguje */
    uint8_t check[512];
    TEST_ASSERT_OK ( dsk_read_sector ( disc.handler, 2, 1, check ) );
    TEST_ASSERT_EQ_MEM ( check, marker, sizeof ( marker ) );

    /* append */
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.at_count = 2;
    edit.at_sectors = 9;
    edit.at_ssize_idx = 2;
    edit.at_order_idx = 0;
    TEST_ASSERT_OK ( panel_geom_edit_append_tracks ( &edit, &disc ) );

    /* ověřit, že data na stopě 2 jsou netknutá */
    uint8_t readback[512];
    TEST_ASSERT_OK ( dsk_read_sector ( disc.handler, 2, 1, readback ) );
    TEST_ASSERT_EQ_MEM ( readback, marker, sizeof ( marker ) );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Append lichého počtu stop na dvoustranný disk selže. */
static int test_geom_append_odd_2sided_fails ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.at_count = 3; /* lichý - musí selhat na 2-sided disku */
    edit.at_sectors = 9;
    edit.at_ssize_idx = 2;

    int ret = panel_geom_edit_append_tracks ( &edit, &disc );
    TEST_ASSERT_FAIL ( ret );
    TEST_ASSERT_EQ_INT ( edit.is_error, 1 );

    cleanup_disc ( &disc );
    return 0;
}


/* ===================================================================
 *  Testy panel_geom_edit_shrink
 * =================================================================== */


/** @brief Shrink přes GUI vrstvu - zmenšení počtu stop. */
static int test_geom_shrink_basic ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.sh_new_total = 80;

    int ret = panel_geom_edit_shrink ( &edit, &disc );
    TEST_ASSERT_OK ( ret );

    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 80 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Shrink na lichý počet na 2-sided disku selže. */
static int test_geom_shrink_odd_2sided_fails ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.sh_new_total = 79;

    int ret = panel_geom_edit_shrink ( &edit, &disc );
    TEST_ASSERT_FAIL ( ret );
    TEST_ASSERT_EQ_INT ( edit.is_error, 1 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Shrink na větší nebo stejný počet stop selže. */
static int test_geom_shrink_no_increase ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.sh_new_total = 160;

    int ret = panel_geom_edit_shrink ( &edit, &disc );
    TEST_ASSERT_FAIL ( ret );
    TEST_ASSERT_EQ_INT ( edit.is_error, 1 );

    cleanup_disc ( &disc );
    return 0;
}


/* ===================================================================
 *  Testy panel_geom_edit_change_track
 * =================================================================== */


/** @brief Change track přes GUI vrstvu. */
static int test_geom_change_track ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );

    edit.ct_track = 5;
    edit.ct_sectors = 18;
    edit.ct_ssize_idx = 2;
    edit.ct_order_idx = 0;
    edit.ct_filler = 0xE5;

    int ret = panel_geom_edit_change_track ( &edit, &disc );
    TEST_ASSERT_OK ( ret );

    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );

    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    TEST_ASSERT_EQ_INT ( geom.tracks[5].sectors, 18 );
    TEST_ASSERT_EQ_INT ( geom.tracks[5].sector_size, 512 );

    /* okolní stopy nedotčeny */
    TEST_ASSERT_EQ_INT ( geom.tracks[4].sectors, 9 );
    TEST_ASSERT_EQ_INT ( geom.tracks[6].sectors, 9 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Change track na neexistující stopu selže. */
static int test_geom_change_track_out_of_range ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.ct_track = 200;
    edit.ct_sectors = 9;

    int ret = panel_geom_edit_change_track ( &edit, &disc );
    TEST_ASSERT_FAIL ( ret );
    TEST_ASSERT_EQ_INT ( edit.is_error, 1 );

    cleanup_disc ( &disc );
    return 0;
}


/* ===================================================================
 *  Append + shrink roundtrip přes GUI
 * =================================================================== */


/** @brief Append a pak shrink zpět na původní velikost. */
static int test_geom_append_shrink_roundtrip ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    /* append 4 stopy */
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.at_count = 4;
    edit.at_sectors = 9;
    edit.at_ssize_idx = 2;
    edit.at_order_idx = 0;
    TEST_ASSERT_OK ( panel_geom_edit_append_tracks ( &edit, &disc ) );

    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 164 );

    /* shrink zpět na 160 */
    panel_geom_edit_init ( &edit, &disc );
    edit.sh_new_total = 160;
    TEST_ASSERT_OK ( panel_geom_edit_shrink ( &edit, &disc ) );

    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 160 );

    cleanup_disc ( &disc );
    return 0;
}


/* ===================================================================
 *  Append na FSMZ disku (jiná geometrie: 16x256B)
 * =================================================================== */


/**
 * @brief Vytvoří FSMZ disk v paměti (80 stop na stranu, 16x256B) se zadaným počtem stran.
 *
 * @param disc  Výstupní diskový obraz.
 * @param sides Počet stran (1 = 80 absolutních stop, 2 = 160).
 * @return EXIT_SUCCESS při úspěchu.
 */
static int create_fsmz_memory_sides ( st_MZDSK_DISC *disc, int sides )
{
    memset ( disc, 0, sizeof ( *disc ) );

    st_HANDLER *h = (st_HANDLER *) calloc ( 1, sizeof ( st_HANDLER ) );
    if ( !h ) return EXIT_FAILURE;

    h->driver = &g_memory_driver_realloc;
    h->spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h->spec.memspec.size = 1;
    h->type = HANDLER_TYPE_MEMORY;
    h->status = HANDLER_STATUS_READY;

    disc->handler = h;
    disc->cache = (uint8_t *) malloc ( 1024 );
    if ( !disc->cache ) { free ( h ); return EXIT_FAILURE; }

    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    if ( !desc ) return EXIT_FAILURE;
    memset ( desc, 0, desc_size );

    desc->tracks = 80;
    desc->sides = (uint8_t) sides;
    desc->count_rules = 1;

    dsk_tools_assign_description ( desc, 0, 0, 16, DSK_SECTOR_SIZE_256,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0xFF );

    int ret = dsk_tools_create_image ( h, desc );
    free ( desc );

    if ( ret != EXIT_SUCCESS ) return EXIT_FAILURE;

    disc->tracks_rules = dsk_tools_get_tracks_rules ( h );
    if ( !disc->tracks_rules ) return EXIT_FAILURE;

    return EXIT_SUCCESS;
}


/**
 * @brief Vytvoří FSMZ disk v paměti (80T, 1 strana, 16x256B).
 *
 * @param disc Výstupní diskový obraz.
 * @return EXIT_SUCCESS při úspěchu.
 */
static int create_fsmz_memory ( st_MZDSK_DISC *disc )
{
    return create_fsmz_memory_sides ( disc, 1 );
}


/** @brief Append na FSMZ disk (16x256B) - jiná geometrie než CP/M. */
static int test_geom_append_fsmz ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_fsmz_memory ( &disc ) );

    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 80 );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->sides, 1 );

    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.at_count = 5;
    edit.at_sectors = 16;
    edit.at_ssize_idx = 1;     /* 256B */
    edit.at_order_idx = 0;

    TEST_ASSERT_OK ( panel_geom_edit_append_tracks ( &edit, &disc ) );

    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 85 );

    /* nové stopy mají FSMZ geometrii */
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    TEST_ASSERT_EQ_INT ( geom.tracks[80].sectors, 16 );
    TEST_ASSERT_EQ_INT ( geom.tracks[80].sector_size, 256 );
    TEST_ASSERT_EQ_INT ( geom.tracks[84].sectors, 16 );

    cleanup_disc ( &disc );
    return 0;
}


/* ===================================================================
 *  Vícenásobný append bez reloadu (simulace chybného UI workflow)
 * =================================================================== */


/** @brief Dva po sobě jdoucí appendy s reloadem pravidel mezi nimi. */
static int test_geom_multiple_appends ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    /* 1. append: 160 -> 162 */
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.at_count = 2;
    edit.at_sectors = 9;
    edit.at_ssize_idx = 2;
    edit.at_order_idx = 0;
    TEST_ASSERT_OK ( panel_geom_edit_append_tracks ( &edit, &disc ) );
    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 162 );

    /* 2. append: 162 -> 164 */
    panel_geom_edit_init ( &edit, &disc );
    edit.at_count = 2;
    edit.at_sectors = 18;      /* jiný počet sektorů */
    edit.at_ssize_idx = 2;
    edit.at_order_idx = 0;
    TEST_ASSERT_OK ( panel_geom_edit_append_tracks ( &edit, &disc ) );
    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 164 );

    /* ověřit, že nové stopy mají správnou geometrii */
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    TEST_ASSERT_EQ_INT ( geom.tracks[160].sectors, 9 );   /* 1. append */
    TEST_ASSERT_EQ_INT ( geom.tracks[162].sectors, 18 );   /* 2. append */

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Tři appendy za sebou - kumulativní. */
static int test_geom_triple_append ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    for ( int i = 0; i < 3; i++ ) {
        st_PANEL_GEOM_EDIT_DATA edit;
        panel_geom_edit_init ( &edit, &disc );
        edit.at_count = 2;
        edit.at_sectors = 9;
        edit.at_ssize_idx = 2;
        edit.at_order_idx = 0;
        TEST_ASSERT_OK ( panel_geom_edit_append_tracks ( &edit, &disc ) );
        TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    }

    /* 160 + 3*2 = 166 */
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 166 );

    cleanup_disc ( &disc );
    return 0;
}


/* ===================================================================
 *  Simulace session reload workflow
 * =================================================================== */


/**
 * @brief Simuluje mzdisk_session_reload_panels() bez celé session infrastruktury.
 *
 * Provede stejnou sekvenci jako disk_session.c:
 * 1. Zruší a znovu načte tracks_rules
 * 2. Znovu načte panel_geometry_load
 * 3. Aktualizuje geom_edit_init
 *
 * @param disc Diskový obraz.
 * @param geom Výstupní geometrie.
 * @param edit Výstupní editační data.
 */
static void simulate_session_reload ( st_MZDSK_DISC *disc,
                                       st_PANEL_GEOMETRY_DATA *geom,
                                       st_PANEL_GEOM_EDIT_DATA *edit )
{
    if ( disc->tracks_rules ) {
        free ( disc->tracks_rules );
        disc->tracks_rules = NULL;
    }
    disc->tracks_rules = dsk_tools_get_tracks_rules ( disc->handler );

    panel_geometry_load ( geom, disc );
    panel_geom_edit_init ( edit, disc );
}


/** @brief Append -> reload -> append -> reload (celý GUI workflow). */
static int test_geom_append_reload_append ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOMETRY_DATA geom;
    st_PANEL_GEOM_EDIT_DATA edit;

    /* 1. append 2 stop */
    panel_geom_edit_init ( &edit, &disc );
    edit.at_count = 2;
    edit.at_sectors = 9;
    edit.at_ssize_idx = 2;
    edit.at_order_idx = 0;
    TEST_ASSERT_OK ( panel_geom_edit_append_tracks ( &edit, &disc ) );

    /* reload (jako session_reload_panels) */
    simulate_session_reload ( &disc, &geom, &edit );

    TEST_ASSERT_EQ_INT ( geom.total_tracks, 162 );
    TEST_ASSERT_EQ_INT ( geom.is_loaded, 1 );

    /* sh_new_total by měl být 161 (total - 1) */
    TEST_ASSERT_EQ_INT ( edit.sh_new_total, 161 );

    /* 2. append dalších 4 stop */
    edit.at_count = 4;
    edit.at_sectors = 9;
    edit.at_ssize_idx = 2;
    edit.at_order_idx = 0;
    TEST_ASSERT_OK ( panel_geom_edit_append_tracks ( &edit, &disc ) );

    /* reload */
    simulate_session_reload ( &disc, &geom, &edit );

    TEST_ASSERT_EQ_INT ( geom.total_tracks, 166 );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 166 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Change track -> reload -> ověřit panel geometrie. */
static int test_geom_change_track_reload ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOMETRY_DATA geom;
    st_PANEL_GEOM_EDIT_DATA edit;

    /* change track 10 na 18 sektorů */
    panel_geom_edit_init ( &edit, &disc );
    edit.ct_track = 10;
    edit.ct_sectors = 18;
    edit.ct_ssize_idx = 2;
    edit.ct_order_idx = 0;
    edit.ct_filler = 0xE5;
    TEST_ASSERT_OK ( panel_geom_edit_change_track ( &edit, &disc ) );

    /* reload */
    simulate_session_reload ( &disc, &geom, &edit );

    /* geometrie musí reflektovat změnu */
    TEST_ASSERT_EQ_INT ( geom.tracks[10].sectors, 18 );
    TEST_ASSERT_EQ_INT ( geom.tracks[9].sectors, 9 );   /* okolní nedotčeny */
    TEST_ASSERT_EQ_INT ( geom.tracks[11].sectors, 9 );
    TEST_ASSERT_EQ_INT ( geom.total_tracks, 160 );       /* počet stop nezměněn */

    cleanup_disc ( &disc );
    return 0;
}


/* ===================================================================
 *  Testy ID sektorů: výběr stopy (select_track) a apply_sector_ids
 * =================================================================== */


/** @brief Výběr stopy naplní si_ids[] z ID sektorů načtené geometrie (bez čtení disku). */
static int test_geom_select_loads_sector_ids ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );

    /* Stopa 0 = 9x512B s LEC interleave */
    panel_geom_edit_select_track ( &edit, &geom, 0 );
    TEST_ASSERT_EQ_INT ( edit.si_track, 0 );

    TEST_ASSERT_EQ_INT ( edit.si_loaded, 1 );
    TEST_ASSERT_EQ_INT ( edit.si_count, 9 );
    /* LEC pořadí: 1, 6, 2, 7, 3, 8, 4, 9, 5 */
    TEST_ASSERT_EQ_INT ( edit.si_ids[0], 1 );
    TEST_ASSERT_EQ_INT ( edit.si_ids[1], 6 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Apply sector IDs zapíše nová ID a zpětné čtení ověří. */
static int test_geom_apply_sector_ids ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );

    /* Vybrat stopu 0 (ID z geometrie) */
    panel_geom_edit_select_track ( &edit, &geom, 0 );
    TEST_ASSERT_EQ_INT ( edit.si_loaded, 1 );

    /* Změnit na reverzní pořadí */
    for ( int i = 0; i < edit.si_count; i++ ) {
        edit.si_ids[i] = (uint8_t) ( 9 - i );
    }

    /* Aplikovat */
    TEST_ASSERT_OK ( panel_geom_edit_apply_sector_ids ( &edit, &disc ) );
    TEST_ASSERT_EQ_INT ( edit.is_error, 0 );

    /* Zpětně načíst geometrii z hlaviček a ověřit */
    panel_geometry_load ( &geom, &disc );
    panel_geom_edit_select_track ( &edit, &geom, 0 );
    TEST_ASSERT_EQ_INT ( edit.si_ids[0], 9 );
    TEST_ASSERT_EQ_INT ( edit.si_ids[1], 8 );
    TEST_ASSERT_EQ_INT ( edit.si_ids[8], 1 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Apply -> session reload -> geometrie reflektuje nová ID. */
static int test_geom_apply_sector_ids_reload ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOMETRY_DATA geom;
    st_PANEL_GEOM_EDIT_DATA edit;

    /* Vybrat stopu 2 a změnit její sector IDs */
    panel_geometry_load ( &geom, &disc );
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_select_track ( &edit, &geom, 2 );
    TEST_ASSERT_EQ_INT ( edit.si_loaded, 1 );

    /* Nastavit sekvenční pořadí */
    for ( int i = 0; i < edit.si_count; i++ ) {
        edit.si_ids[i] = (uint8_t) ( i + 1 );
    }
    TEST_ASSERT_OK ( panel_geom_edit_apply_sector_ids ( &edit, &disc ) );

    /* Reload */
    simulate_session_reload ( &disc, &geom, &edit );

    /* Geometrie musí reflektovat nová ID */
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_ids[0], 1 );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_ids[1], 2 );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_ids[8], 9 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Po apply zůstanou sektorová data beze změny. */
static int test_geom_apply_sector_ids_preserves_data ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    /* Zapsat vzorek dat na stopu 2, sektor 1 (LEC: první sektor) */
    uint8_t marker[512];
    memset ( marker, 0xCD, sizeof ( marker ) );
    TEST_ASSERT_OK ( dsk_write_sector ( disc.handler, 2, 1, marker ) );

    /* Změnit sector IDs */
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_select_track ( &edit, &geom, 2 );

    for ( int i = 0; i < edit.si_count; i++ ) {
        edit.si_ids[i] = (uint8_t) ( 9 - i );
    }
    TEST_ASSERT_OK ( panel_geom_edit_apply_sector_ids ( &edit, &disc ) );

    /* Ověřit data přes raw offset (sektor 1 je na pozici podle nového ID mapování) */
    /* Data na fyzické pozici zůstávají - čteme přes raw offset */
    st_DSK_SHORT_IMAGE_INFO sii;
    TEST_ASSERT_OK ( dsk_read_short_image_info ( disc.handler, &sii ) );
    uint32_t track_offset = dsk_compute_track_offset ( 2, sii.tsize );
    uint8_t readback[512];
    /* Fyzicky prvni sektor = offset track_header + sizeof(track_info) */
    TEST_ASSERT_OK ( dsk_read_on_offset ( disc.handler,
                                           track_offset + sizeof ( st_DSK_TRACK_INFO ),
                                           readback, sizeof ( readback ) ) );
    TEST_ASSERT_EQ_MEM ( readback, marker, sizeof ( marker ) );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Stopa mimo rozsah se ořízne na poslední; nenaplněná geometrie -> si_loaded == false. */
static int test_geom_select_sector_ids_out_of_range ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );

    panel_geom_edit_select_track ( &edit, &geom, 999 );
    TEST_ASSERT_EQ_INT ( edit.si_track, 159 );
    TEST_ASSERT_EQ_INT ( edit.si_loaded, 1 );

    geom.is_loaded = false;
    panel_geom_edit_select_track ( &edit, &geom, 0 );
    TEST_ASSERT_EQ_INT ( edit.si_loaded, 0 );
    TEST_ASSERT_EQ_INT ( edit.sel_track, -1 );

    cleanup_disc ( &disc );
    return 0;
}


/* === Spuštění === */

/* ===================================================================
 *  Výběr stopy, předvyplnění, Append/Shrink výchozí hodnoty (D4)
 * =================================================================== */


/** @brief Výběr jiné stopy zahodí rozpracované ct_* a předvyplní hodnoty z hlavičky. */
static int test_geom_select_prefills_discards ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );

    panel_geom_edit_select_track ( &edit, &geom, 2 );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 2 );
    TEST_ASSERT_EQ_INT ( edit.ct_sectors, 9 );
    TEST_ASSERT_EQ_INT ( edit.ct_ssize_idx, 2 );
    TEST_ASSERT_EQ_INT ( edit.ct_filler, 0xE5 );
    TEST_ASSERT_EQ_INT ( edit.ct_order_idx, 1 );  /* LEC */
    TEST_ASSERT_EQ_INT ( edit.si_count, 9 );
    TEST_ASSERT_EQ_INT ( edit.si_ids[1], 6 );

    /* rozpracovaná změna */
    edit.ct_sectors = 5;
    edit.ct_filler = 0x11;
    edit.ct_order_idx = 3;

    panel_geom_edit_select_track ( &edit, &geom, 1 );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 1 );
    TEST_ASSERT_EQ_INT ( edit.ct_sectors, 16 );
    TEST_ASSERT_EQ_INT ( edit.ct_ssize_idx, 1 );
    TEST_ASSERT_EQ_INT ( edit.ct_filler, 0xFF );
    TEST_ASSERT_EQ_INT ( edit.ct_order_idx, 0 );
    TEST_ASSERT_EQ_INT ( edit.si_count, 16 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Detekce pořadí: LEC, Normal, Custom s mapou. */
static int test_geom_detect_order_lec ( void )
{
    const uint8_t lec[9] = { 1, 6, 2, 7, 3, 8, 4, 9, 5 };
    const uint8_t normal[9] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    const uint8_t other[4] = { 4, 3, 2, 1 };
    TEST_ASSERT_EQ_INT ( panel_geom_edit_detect_order ( lec, 9 ), 1 );
    TEST_ASSERT_EQ_INT ( panel_geom_edit_detect_order ( normal, 9 ), 0 );
    TEST_ASSERT_EQ_INT ( panel_geom_edit_detect_order ( other, 4 ), 3 );

    uint8_t hd[16];
    dsk_tools_make_sector_map ( 16, DSK_SEC_ORDER_INTERLACED_LEC_HD, hd );
    TEST_ASSERT_EQ_INT ( panel_geom_edit_detect_order ( hd, 16 ), 2 );

    /* Custom stopa: mapa v ct_custom_map */
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    uint8_t custom[9] = { 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    TEST_ASSERT_OK ( dsk_tools_set_sector_ids ( disc.handler, 4, custom, 9 ) );
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_select_track ( &edit, &geom, 4 );
    TEST_ASSERT_EQ_INT ( edit.ct_order_idx, 3 );
    TEST_ASSERT_EQ_STR ( edit.ct_custom_map, "9,8,7,6,5,4,3,2,1" );
    cleanup_disc ( &disc );
    return 0;
}


/** @brief Po výběru je ct_changed false, po změně jakéhokoli pole true. */
static int test_geom_ct_unchanged_disabled ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_select_track ( &edit, &geom, 3 );

    TEST_ASSERT_EQ_INT ( panel_geom_edit_ct_changed ( &edit, &geom ), 0 );
    edit.ct_filler = 0x00;
    TEST_ASSERT_EQ_INT ( panel_geom_edit_ct_changed ( &edit, &geom ), 1 );
    edit.ct_filler = 0xE5;
    edit.ct_order_idx = 0;
    TEST_ASSERT_EQ_INT ( panel_geom_edit_ct_changed ( &edit, &geom ), 1 );
    edit.ct_order_idx = 1;
    edit.ct_sectors = 8;
    TEST_ASSERT_EQ_INT ( panel_geom_edit_ct_changed ( &edit, &geom ), 1 );
    edit.ct_sectors = 9;
    edit.ct_ssize_idx = 1;
    TEST_ASSERT_EQ_INT ( panel_geom_edit_ct_changed ( &edit, &geom ), 1 );
    edit.ct_ssize_idx = 2;
    TEST_ASSERT_EQ_INT ( panel_geom_edit_ct_changed ( &edit, &geom ), 0 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Po Shrinku na 100 stop se výběr 150 ořízne na 99. */
static int test_geom_select_clamped_after_shrink ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_select_track ( &edit, &geom, 150 );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 150 );

    edit.sh_new_total = 100;
    TEST_ASSERT_OK ( panel_geom_edit_shrink ( &edit, &disc ) );
    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    panel_geometry_load ( &geom, &disc );
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 99 );
    TEST_ASSERT_EQ_INT ( edit.sh_new_total, 98 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Append: Count 2 u dvou stran, geometrie poslední stopy. */
static int test_geom_append_prefill_two_sides ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    edit.at_sectors = 3;
    panel_geom_edit_after_reload ( &edit, &geom );

    TEST_ASSERT_EQ_INT ( edit.at_count, 2 );
    TEST_ASSERT_EQ_INT ( edit.at_sectors, 9 );
    TEST_ASSERT_EQ_INT ( edit.at_ssize_idx, 2 );
    TEST_ASSERT_EQ_INT ( edit.at_filler, 0xE5 );
    TEST_ASSERT_EQ_INT ( edit.at_order_idx, 1 );

    /* jedna strana: Count 1 */
    geom.sides = 1;
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT_EQ_INT ( edit.at_count, 1 );
    TEST_ASSERT_EQ_INT ( edit.sh_new_total, 159 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Shrink: výchozí total - 2 u dvou stran. */
static int test_geom_shrink_prefill ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT_EQ_INT ( edit.sh_new_total, 158 );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 0 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Předvyplnění Append při otevření modálu nezahodí rozpracovaný formulář stopy. */
static int test_geom_prefill_append_keeps_track_form ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_select_track ( &edit, &geom, 5 );

    /* rozpracovaná stopa a hodnoty Append z dřívějška */
    edit.ct_sectors = 4;
    edit.ct_filler = 0x12;
    edit.at_count = 6;
    edit.at_sectors = 3;
    edit.at_custom_map[0] = 'x';
    edit.at_custom_map[1] = '\0';

    panel_geom_edit_prefill_append ( &edit, &geom );
    TEST_ASSERT_EQ_INT ( edit.at_count, 2 );
    TEST_ASSERT_EQ_INT ( edit.at_sectors, 9 );
    TEST_ASSERT_EQ_INT ( edit.at_ssize_idx, 2 );
    TEST_ASSERT_EQ_INT ( edit.at_filler, 0xE5 );
    TEST_ASSERT_EQ_INT ( edit.at_order_idx, 1 );
    TEST_ASSERT_EQ_STR ( edit.at_custom_map, "" );
    /* formulář stopy beze změny */
    TEST_ASSERT_EQ_INT ( edit.sel_track, 5 );
    TEST_ASSERT_EQ_INT ( edit.ct_sectors, 4 );
    TEST_ASSERT_EQ_INT ( edit.ct_filler, 0x12 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Předvyplnění Shrink: total - 2 u dvou stran, total - 1 u jedné, nejméně 1; formulář stopy beze změny. */
static int test_geom_prefill_shrink_keeps_track_form ( void )
{
    static st_PANEL_GEOMETRY_DATA g;
    memset ( &g, 0, sizeof ( g ) );
    g.is_loaded = true;
    g.sides = 2;
    g.total_tracks = 160;
    st_PANEL_GEOM_EDIT_DATA e;
    memset ( &e, 0, sizeof ( e ) );
    e.sel_track = 7;
    e.ct_sectors = 4;
    e.sh_new_total = 10;

    panel_geom_edit_prefill_shrink ( &e, &g );
    TEST_ASSERT_EQ_INT ( e.sh_new_total, 158 );
    TEST_ASSERT_EQ_INT ( e.sel_track, 7 );
    TEST_ASSERT_EQ_INT ( e.ct_sectors, 4 );

    g.sides = 1;
    g.total_tracks = 35;
    panel_geom_edit_prefill_shrink ( &e, &g );
    TEST_ASSERT_EQ_INT ( e.sh_new_total, 34 );

    g.total_tracks = 1;
    panel_geom_edit_prefill_shrink ( &e, &g );
    TEST_ASSERT_EQ_INT ( e.sh_new_total, 1 );

    /* nenaplněná geometrie: beze změny */
    g.is_loaded = false;
    e.sh_new_total = 77;
    panel_geom_edit_prefill_shrink ( &e, &g );
    TEST_ASSERT_EQ_INT ( e.sh_new_total, 77 );
    return 0;
}


/**
 * @brief Otevřený modál Append přežije přenačtení i s rozepsanými hodnotami (D4 úkol 3).
 *
 * Vzor Boot Sector: přenačtení panelů (mzdisk_session_reload_panels()) nesmí
 * zavřít formulář ani zahodit vstup. Zavřený modál se po přenačtení předvyplní
 * jako dřív.
 */
static int test_geom_reload_keeps_open_append ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_after_reload ( &edit, &geom );

    /* tlačítko lišty: předvyplnění a otevření, pak rozepsané hodnoty */
    panel_geom_edit_prefill_append ( &edit, &geom );
    edit.pending_at = true;
    edit.at_count = 6;
    edit.at_sectors = 3;
    edit.at_ssize_idx = 0;
    edit.at_order_idx = 3;
    edit.at_filler = 0x12;
    snprintf ( edit.at_custom_map, sizeof ( edit.at_custom_map ), "3,1,2" );

    panel_geometry_load ( &geom, &disc );
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT ( edit.pending_at, "modal stays open" );
    TEST_ASSERT_EQ_INT ( edit.at_count, 6 );
    TEST_ASSERT_EQ_INT ( edit.at_sectors, 3 );
    TEST_ASSERT_EQ_INT ( edit.at_ssize_idx, 0 );
    TEST_ASSERT_EQ_INT ( edit.at_order_idx, 3 );
    TEST_ASSERT_EQ_INT ( edit.at_filler, 0x12 );
    TEST_ASSERT_EQ_STR ( edit.at_custom_map, "3,1,2" );
    /* Shrink zavřený: předvyplní se */
    TEST_ASSERT_EQ_INT ( edit.sh_new_total, 158 );

    /* po zavření modálu přenačtení předvyplní jako dřív */
    edit.pending_at = false;
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT_EQ_INT ( edit.at_count, 2 );
    TEST_ASSERT_EQ_INT ( edit.at_sectors, 9 );
    TEST_ASSERT_EQ_STR ( edit.at_custom_map, "" );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Otevřený modál Shrink přežije přenačtení i s rozepsaným počtem stop (D4 úkol 3). */
static int test_geom_reload_keeps_open_shrink ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_after_reload ( &edit, &geom );

    panel_geom_edit_prefill_shrink ( &edit, &geom );
    edit.pending_sh = true;
    edit.sh_new_total = 50;
    edit.at_count = 6;

    panel_geometry_load ( &geom, &disc );
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT ( edit.pending_sh, "modal stays open" );
    TEST_ASSERT_EQ_INT ( edit.sh_new_total, 50 );
    /* Append zavřený: předvyplní se */
    TEST_ASSERT_EQ_INT ( edit.at_count, 2 );

    edit.pending_sh = false;
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT_EQ_INT ( edit.sh_new_total, 158 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Bez vybrané stopy (sel_track -1) přenačtení výběr nevytvoří (D4 úkol 3). */
static int test_geom_reload_keeps_no_selection ( void )
{
    static st_PANEL_GEOMETRY_DATA g;
    memset ( &g, 0, sizeof ( g ) );
    g.is_loaded = true;
    g.sides = 2;
    g.total_tracks = 10;
    for ( int t = 0; t < 10; t++ ) {
        g.tracks[t].sectors = 9;
        g.tracks[t].sector_size = 512;
        for ( int i = 0; i < 9; i++ ) {
            g.tracks[t].sector_ids[i] = (uint8_t) ( i + 1 );
            g.tracks[t].sector_sizes[i] = 512;
        }
    }
    st_PANEL_GEOM_EDIT_DATA e;
    memset ( &e, 0, sizeof ( e ) );
    e.sel_track = -1;
    e.group_open[0] = true;
    panel_geom_edit_after_reload ( &e, &g );
    TEST_ASSERT_EQ_INT ( e.sel_track, -1 );
    TEST_ASSERT ( !e.group_open[0], "groups collapsed" );
    /* Append a Shrink se předvyplní i bez výběru */
    TEST_ASSERT_EQ_INT ( e.at_count, 2 );
    TEST_ASSERT_EQ_INT ( e.sh_new_total, 8 );

    /* platný výběr se dál jen ořízne */
    e.sel_track = 20;
    panel_geom_edit_after_reload ( &e, &g );
    TEST_ASSERT_EQ_INT ( e.sel_track, 9 );
    return 0;
}


/**
 * @brief Přenačtení zavře otevřená potvrzení Change Track a Write Sector IDs (oprava M5 review vlny 2).
 *
 * Potvrzení ukazuje a po volbě zapisuje hodnoty ct_* / si_*, které přenačtení
 * přepíše z hlavičky stopy; potvrdit by se tak mohla jiná (stará nebo nová)
 * data, než uživatel viděl. Bezpečná výchozí volba: přenačtení obě potvrzení
 * zavře (pending_ct, pending_si = false); Append a Shrink zůstanou otevřené.
 */
static int test_geom_reload_closes_track_confirms ( void )
{
    static st_PANEL_GEOMETRY_DATA g;
    memset ( &g, 0, sizeof ( g ) );
    g.is_loaded = true;
    g.sides = 2;
    g.total_tracks = 10;
    for ( int t = 0; t < 10; t++ ) {
        g.tracks[t].sectors = 9;
        g.tracks[t].sector_size = 512;
        for ( int i = 0; i < 9; i++ ) {
            g.tracks[t].sector_ids[i] = (uint8_t) ( i + 1 );
            g.tracks[t].sector_sizes[i] = 512;
        }
    }
    st_PANEL_GEOM_EDIT_DATA e;
    memset ( &e, 0, sizeof ( e ) );
    panel_geom_edit_select_track ( &e, &g, 3 );
    e.ct_sectors = 18;
    e.pending_ct = true;
    e.pending_si = true;
    e.pending_at = true;
    e.pending_sh = true;
    panel_geom_edit_after_reload ( &e, &g );
    TEST_ASSERT ( !e.pending_ct, "Change Track confirm closed" );
    TEST_ASSERT ( !e.pending_si, "Write Sector IDs confirm closed" );
    TEST_ASSERT ( e.pending_at && e.pending_sh, "Append and Shrink stay open" );
    TEST_ASSERT_EQ_INT ( e.sel_track, 3 );
    TEST_ASSERT_EQ_INT ( e.ct_sectors, 9 );

    /* nenačtená geometrie: potvrzení se zavřou také */
    e.pending_ct = true;
    e.pending_si = true;
    g.is_loaded = false;
    panel_geom_edit_after_reload ( &e, &g );
    TEST_ASSERT ( !e.pending_ct && !e.pending_si, "confirms closed without geometry" );
    return 0;
}


/**
 * @brief Shrink dvoustranného disku s lichým počtem stop: předvyplnění je platné (D4 úkol 3).
 *
 * 3 stopy a 2 strany dávaly sh_new_total 1 (lichý, modál hned s důvodem) při
 * povoleném tlačítku. Předvyplnění je největší sudý počet menší než současný.
 */
static int test_geom_shrink_prefill_odd_two_sided ( void )
{
    static st_PANEL_GEOMETRY_DATA g;
    memset ( &g, 0, sizeof ( g ) );
    g.is_loaded = true;
    g.sides = 2;
    st_PANEL_GEOM_EDIT_DATA e;
    memset ( &e, 0, sizeof ( e ) );

    const int totals[4] = { 3, 5, 161, 160 };
    const int expect[4] = { 2, 4, 160, 158 };
    for ( int k = 0; k < 4; k++ ) {
        g.total_tracks = (uint16_t) totals[k];
        TEST_ASSERT_NULL ( panel_geom_edit_shrink_disabled_reason ( &g ) );
        panel_geom_edit_prefill_shrink ( &e, &g );
        TEST_ASSERT_EQ_INT ( e.sh_new_total, expect[k] );
        TEST_ASSERT_NULL ( panel_geom_edit_shrink_invalid_reason ( &e, &g ) );
    }
    /* 2 stopy: tlačítko zakázané, hodnota jen zástupná */
    g.total_tracks = 2;
    TEST_ASSERT_NOT_NULL ( panel_geom_edit_shrink_disabled_reason ( &g ) );
    panel_geom_edit_prefill_shrink ( &e, &g );
    TEST_ASSERT_EQ_INT ( e.sh_new_total, 1 );
    return 0;
}


/**
 * @brief Souhrn lišty v úzkém okně: celé dvojice zleva, za poslední vejitou výpustka (D4 úkol 4).
 *
 * Dvojice 80, 60 a 90 px, mezera dvojic 24, mezera před výpustkou 6,
 * výpustka 12: celý souhrn 278 px.
 */
static int test_geom_summary_fit ( void )
{
    const float w[3] = { 80.0f, 60.0f, 90.0f };
    bool ell = true;
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( w, 3, 24.0f, 6.0f, 12.0f, 278.0f, &ell ), 3 );
    TEST_ASSERT ( !ell, "everything fits: no ellipsis" );
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( w, 3, 24.0f, 6.0f, 12.0f, 1000.0f, &ell ), 3 );
    TEST_ASSERT ( !ell, "wide: no ellipsis" );

    /* 277 px: dvě dvojice (164) + 6 + 12 = 182 */
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( w, 3, 24.0f, 6.0f, 12.0f, 277.0f, &ell ), 2 );
    TEST_ASSERT ( ell, "cut: ellipsis" );
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( w, 3, 24.0f, 6.0f, 12.0f, 182.0f, &ell ), 2 );
    /* 181 px: jedna dvojice (80) + 6 + 12 = 98 */
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( w, 3, 24.0f, 6.0f, 12.0f, 181.0f, &ell ), 1 );
    TEST_ASSERT ( ell, "one pair: ellipsis" );
    /* 97 px: jen výpustka */
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( w, 3, 24.0f, 6.0f, 12.0f, 97.0f, &ell ), 0 );
    TEST_ASSERT ( ell, "only ellipsis" );
    /* ani výpustka: nic */
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( w, 3, 24.0f, 6.0f, 12.0f, 11.0f, &ell ), 0 );
    TEST_ASSERT ( !ell, "nothing fits" );
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( w, 3, 24.0f, 6.0f, 12.0f, -5.0f, &ell ), 0 );
    TEST_ASSERT ( !ell, "negative space" );

    /* neplatné vstupy */
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( NULL, 3, 24.0f, 6.0f, 12.0f, 500.0f, &ell ), 0 );
    TEST_ASSERT ( !ell, "NULL widths" );
    TEST_ASSERT_EQ_INT ( panel_geometry_summary_fit ( w, 0, 24.0f, 6.0f, 12.0f, 500.0f, NULL ), 0 );
    return 0;
}


/** @brief Text sektorů včetně příznaku inverze. */
static int test_geom_sectors_text_inverted ( void )
{
    char buf[32];
    st_PANEL_GEOMETRY_TRACK t;
    memset ( &t, 0, sizeof ( t ) );
    t.sectors = 16;
    t.sector_size = 256;
    t.is_inverted = true;
    panel_geometry_sectors_text ( &t, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "16 x 256 B inv" );
    t.sectors = 9;
    t.sector_size = 512;
    t.is_inverted = false;
    panel_geometry_sectors_text ( &t, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "9 x 512 B" );
    return 0;
}


/** @brief Šířka sektoru v logických px. */
static int test_geom_sector_width_px ( void )
{
    TEST_ASSERT_EQ_INT ( panel_geometry_sector_width_px ( 128 ), 6 );
    TEST_ASSERT_EQ_INT ( panel_geometry_sector_width_px ( 256 ), 8 );
    TEST_ASSERT_EQ_INT ( panel_geometry_sector_width_px ( 512 ), 10 );
    TEST_ASSERT_EQ_INT ( panel_geometry_sector_width_px ( 1024 ), 14 );
    return 0;
}


/** @brief Důvody zakázání Append a Shrink. */
static int test_geom_disabled_reasons ( void )
{
    static st_PANEL_GEOMETRY_DATA g;
    memset ( &g, 0, sizeof ( g ) );
    g.is_loaded = true;
    g.sides = 2;
    g.total_tracks = 160;
    TEST_ASSERT_NULL ( panel_geom_edit_append_disabled_reason ( &g ) );
    TEST_ASSERT_NULL ( panel_geom_edit_shrink_disabled_reason ( &g ) );

    g.total_tracks = PANEL_GEOMETRY_MAX_TRACKS;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_append_disabled_reason ( &g ), "Maximum tracks reached" );

    g.sides = 1;
    g.total_tracks = 1;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_shrink_disabled_reason ( &g ), "Disk has only 1 track" );
    return 0;
}


/** @brief Shrink: 2 strany a 2 stopy nemají platný cíl, důvod "1 cylinder". */
static int test_geom_shrink_reason_two_sided_min ( void )
{
    static st_PANEL_GEOMETRY_DATA g;
    memset ( &g, 0, sizeof ( g ) );
    g.is_loaded = true;
    g.sides = 2;
    g.total_tracks = 2;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_shrink_disabled_reason ( &g ), "Disk has only 1 cylinder" );
    g.total_tracks = 4;
    TEST_ASSERT_NULL ( panel_geom_edit_shrink_disabled_reason ( &g ) );
    st_PANEL_GEOM_EDIT_DATA e;
    memset ( &e, 0, sizeof ( e ) );
    panel_geom_edit_after_reload ( &e, &g );
    TEST_ASSERT_EQ_INT ( e.sh_new_total, 2 );
    return 0;
}


/** @brief ct_changed na Custom stopě: nezměněná mapa false, upravená true. */
static int test_geom_ct_changed_custom ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    uint8_t custom[9] = { 9, 8, 7, 6, 5, 4, 3, 2, 1 };
    TEST_ASSERT_OK ( dsk_tools_set_sector_ids ( disc.handler, 4, custom, 9 ) );
    st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_select_track ( &edit, &geom, 4 );
    TEST_ASSERT_EQ_INT ( panel_geom_edit_ct_changed ( &edit, &geom ), 0 );
    strcpy ( edit.ct_custom_map, "9,8,7,6,5,4,3,1,2" );
    TEST_ASSERT_EQ_INT ( panel_geom_edit_ct_changed ( &edit, &geom ), 1 );
    /* mapa, kterou nejde přečíst, nehlásí počet hodnot -1 */
    strcpy ( edit.ct_custom_map, "9,8,x" );
    TEST_ASSERT_EQ_INT ( panel_geom_edit_change_track ( &edit, &disc ), EXIT_FAILURE );
    TEST_ASSERT_EQ_STR ( edit.result_msg, "The sector map must list one ID for each sector" );
    strcpy ( edit.ct_custom_map, "9,8" );
    TEST_ASSERT_EQ_INT ( panel_geom_edit_change_track ( &edit, &disc ), EXIT_FAILURE );
    TEST_ASSERT_EQ_STR ( edit.result_msg, "Custom sector map: expected 9 values, got 2" );
    cleanup_disc ( &disc );
    return 0;
}




/**
 * @brief Připraví geometrii bez disku: total stop, sides stran, všechny stopy 9 x 512 B.
 * @param g     Výstup.
 * @param total Počet absolutních stop.
 * @param sides Počet stran.
 */
static void make_geom ( st_PANEL_GEOMETRY_DATA *g, int total, int sides )
{
    memset ( g, 0, sizeof ( *g ) );
    g->is_loaded = true;
    g->sides = (uint8_t) sides;
    g->total_tracks = (uint16_t) total;
    for ( int t = 0; t < total; t++ ) {
        g->tracks[t].sectors = 9;
        g->tracks[t].sector_size = 512;
        for ( int i = 0; i < 9; i++ ) g->tracks[t].sector_ids[i] = (uint8_t) ( i + 1 );
    }
}


/** @brief Change Track: shoda s hlavičkou, počet sektorů a vlastní mapa mají důvod; platná změna ne. Write Sector IDs: stopa bez sektorů. */
static int test_geom_change_invalid_reason ( void )
{
    static const char *const map_reason = "The sector map must list one ID for each sector";
    static st_PANEL_GEOMETRY_DATA g;
    static st_PANEL_GEOM_EDIT_DATA e;
    memset ( &e, 0, sizeof ( e ) );
    make_geom ( &g, 160, 2 );
    g.tracks[3].sectors = 0;
    panel_geom_edit_select_track ( &e, &g, 2 );
    TEST_ASSERT_EQ_STR ( panel_geom_edit_change_invalid_reason ( &e, &g ), "The values match the track header." );
    TEST_ASSERT_NULL ( panel_geom_edit_sector_ids_invalid_reason ( &e ) );
    e.ct_sectors = 5;
    TEST_ASSERT_NULL ( panel_geom_edit_change_invalid_reason ( &e, &g ) );
    e.ct_sectors = DSK_MAX_SECTORS + 1;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_change_invalid_reason ( &e, &g ), "Sector count is out of range" );
    e.ct_sectors = 0;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_change_invalid_reason ( &e, &g ), "Sector count is out of range" );

    /* vlastní mapa: prázdná, nečíselná, kratší a delší; stejná pravidla jako zápis */
    e.ct_sectors = 9;
    e.ct_order_idx = 3;
    static const char *const bad[5] = { "", "9,8,x", "9,8", "1,2,3,4,5,6,7,8,9,10", "1,2,3,4,5,6,7,8,256" };
    for ( int i = 0; i < 5; i++ ) {
        snprintf ( e.ct_custom_map, sizeof ( e.ct_custom_map ), "%s", bad[i] );
        TEST_ASSERT_EQ_STR ( panel_geom_edit_change_invalid_reason ( &e, &g ), map_reason );
    }
    snprintf ( e.ct_custom_map, sizeof ( e.ct_custom_map ), "9,8,7,6,5,4,3,2,1" );
    TEST_ASSERT_NULL ( panel_geom_edit_change_invalid_reason ( &e, &g ) );

    panel_geom_edit_select_track ( &e, &g, 3 );
    TEST_ASSERT_EQ_STR ( panel_geom_edit_sector_ids_invalid_reason ( &e ), "The track has no sectors." );
    e.sel_track = -1;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_change_invalid_reason ( &e, &g ), "No geometry data available." );
    g.is_loaded = false;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_change_invalid_reason ( &e, &g ), "No geometry data available." );
    TEST_ASSERT_EQ_STR ( panel_geom_edit_change_invalid_reason ( NULL, NULL ), "No geometry data available." );
    TEST_ASSERT_EQ_STR ( panel_geom_edit_sector_ids_invalid_reason ( NULL ), "The track has no sectors." );
    return 0;
}


/** @brief Append: sudost u dvou stran, Count aspoň 1, max stop, počet sektorů, mapa Custom; jedna strana lichý počet povolí. */
static int test_geom_append_invalid_reason ( void )
{
    static st_PANEL_GEOMETRY_DATA g;
    st_PANEL_GEOM_EDIT_DATA e;
    memset ( &e, 0, sizeof ( e ) );
    make_geom ( &g, 160, 2 );
    e.at_count = 2;
    e.at_sectors = 9;
    e.at_ssize_idx = 2;
    e.at_order_idx = 0;
    TEST_ASSERT_NULL ( panel_geom_edit_append_invalid_reason ( &e, &g ) );
    e.at_count = 3;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_append_invalid_reason ( &e, &g ),
                         "For 2-sided disks, the track count must be even" );
    e.at_count = 0;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_append_invalid_reason ( &e, &g ), "Track count must be at least 1" );

    /* jedna strana: lichý počet projde */
    make_geom ( &g, 35, 1 );
    e.at_count = 3;
    TEST_ASSERT_NULL ( panel_geom_edit_append_invalid_reason ( &e, &g ) );

    /* mez DSK_MAX_TOTAL_TRACKS: 202 + 2 = 204 projde, 202 + 4 ne */
    make_geom ( &g, DSK_MAX_TOTAL_TRACKS - 2, 2 );
    e.at_count = 2;
    TEST_ASSERT_NULL ( panel_geom_edit_append_invalid_reason ( &e, &g ) );
    e.at_count = 4;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_append_invalid_reason ( &e, &g ),
                         "The image would exceed the maximum number of tracks" );

    make_geom ( &g, 160, 2 );
    e.at_count = 2;
    e.at_sectors = DSK_MAX_SECTORS + 1;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_append_invalid_reason ( &e, &g ), "Sector count is out of range" );
    e.at_sectors = 9;
    e.at_order_idx = 3;
    snprintf ( e.at_custom_map, sizeof ( e.at_custom_map ), "1,2" );
    TEST_ASSERT_EQ_STR ( panel_geom_edit_append_invalid_reason ( &e, &g ),
                         "The sector map must list one ID for each sector" );
    snprintf ( e.at_custom_map, sizeof ( e.at_custom_map ), "1,3,5,7,9,2,4,6,8" );
    TEST_ASSERT_NULL ( panel_geom_edit_append_invalid_reason ( &e, &g ) );

    g.is_loaded = false;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_append_invalid_reason ( &e, &g ), "No geometry data available." );
    return 0;
}


/** @brief Shrink: sudé a liché počty u dvou i jedné strany, meze 1 a total - 1. */
static int test_geom_shrink_invalid_reason ( void )
{
    static st_PANEL_GEOMETRY_DATA g;
    st_PANEL_GEOM_EDIT_DATA e;
    memset ( &e, 0, sizeof ( e ) );
    make_geom ( &g, 160, 2 );
    e.sh_new_total = 158;
    TEST_ASSERT_NULL ( panel_geom_edit_shrink_invalid_reason ( &e, &g ) );
    e.sh_new_total = 159;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_shrink_invalid_reason ( &e, &g ),
                         "For 2-sided disks, the track count must be even" );
    e.sh_new_total = 2;
    TEST_ASSERT_NULL ( panel_geom_edit_shrink_invalid_reason ( &e, &g ) );
    e.sh_new_total = 1;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_shrink_invalid_reason ( &e, &g ),
                         "For 2-sided disks, the track count must be even" );
    e.sh_new_total = 0;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_shrink_invalid_reason ( &e, &g ), "New track count must be at least 1" );
    e.sh_new_total = 160;
    TEST_ASSERT_EQ_STR ( panel_geom_edit_shrink_invalid_reason ( &e, &g ),
                         "New track count must be less than the current count" );

    make_geom ( &g, 35, 1 );
    e.sh_new_total = 34;
    TEST_ASSERT_NULL ( panel_geom_edit_shrink_invalid_reason ( &e, &g ) );
    e.sh_new_total = 33;
    TEST_ASSERT_NULL ( panel_geom_edit_shrink_invalid_reason ( &e, &g ) );
    e.sh_new_total = 1;
    TEST_ASSERT_NULL ( panel_geom_edit_shrink_invalid_reason ( &e, &g ) );
    e.sh_new_total = 35;
    TEST_ASSERT_NOT_NULL ( panel_geom_edit_shrink_invalid_reason ( &e, &g ) );
    return 0;
}


/** @brief Důvod modálu je tentýž, kterým operace nad diskem selže (sdílená kontrola). */
static int test_geom_invalid_reason_matches_operation ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    static st_PANEL_GEOMETRY_DATA g;
    panel_geometry_load ( &g, &disc );
    st_PANEL_GEOM_EDIT_DATA e;
    panel_geom_edit_init ( &e, &disc );
    panel_geom_edit_after_reload ( &e, &g );

    e.at_count = 3;
    const char *r = panel_geom_edit_append_invalid_reason ( &e, &g );
    TEST_ASSERT_NOT_NULL ( r );
    TEST_ASSERT_FAIL ( panel_geom_edit_append_tracks ( &e, &disc ) );
    TEST_ASSERT_EQ_STR ( e.result_msg, r );

    e.sh_new_total = (int) g.total_tracks - 1;
    r = panel_geom_edit_shrink_invalid_reason ( &e, &g );
    TEST_ASSERT_NOT_NULL ( r );
    TEST_ASSERT_FAIL ( panel_geom_edit_shrink ( &e, &disc ) );
    TEST_ASSERT_EQ_STR ( e.result_msg, r );

    /* platné hodnoty z předvyplnění projdou kontrolou i operací */
    panel_geom_edit_prefill_shrink ( &e, &g );
    TEST_ASSERT_NULL ( panel_geom_edit_shrink_invalid_reason ( &e, &g ) );
    TEST_ASSERT_OK ( panel_geom_edit_shrink ( &e, &disc ) );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Fill: preset Normal a LEC vyplní si_ids, preset 0 a nenačtená ID nic nemění. */
static int test_geom_fill_preset ( void )
{
    st_PANEL_GEOM_EDIT_DATA e;
    memset ( &e, 0, sizeof ( e ) );
    e.si_loaded = true;
    e.si_count = 9;
    for ( int i = 0; i < 9; i++ ) e.si_ids[i] = 0x55;

    e.si_preset_idx = 0;
    TEST_ASSERT ( !panel_geom_edit_fill_preset ( &e ), "preset 0 = no change" );
    TEST_ASSERT_EQ_INT ( e.si_ids[0], 0x55 );

    e.si_preset_idx = 1;
    TEST_ASSERT ( panel_geom_edit_fill_preset ( &e ), "Normal" );
    for ( int i = 0; i < 9; i++ ) TEST_ASSERT_EQ_INT ( e.si_ids[i], i + 1 );

    e.si_preset_idx = 2;
    TEST_ASSERT ( panel_geom_edit_fill_preset ( &e ), "LEC" );
    TEST_ASSERT_EQ_INT ( panel_geom_edit_detect_order ( e.si_ids, 9 ), 1 );

    e.si_preset_idx = 3;
    TEST_ASSERT ( panel_geom_edit_fill_preset ( &e ), "LEC HD" );
    TEST_ASSERT_EQ_INT ( panel_geom_edit_detect_order ( e.si_ids, 9 ), 2 );

    e.si_loaded = false;
    e.si_preset_idx = 1;
    e.si_ids[0] = 0x77;
    TEST_ASSERT ( !panel_geom_edit_fill_preset ( &e ), "not loaded" );
    TEST_ASSERT_EQ_INT ( e.si_ids[0], 0x77 );
    TEST_ASSERT ( !panel_geom_edit_fill_preset ( NULL ), "NULL" );
    return 0;
}

/**
 * @brief panel_geometry_track_side() a panel_geometry_track_phys(): strana = stopa % stran, stopa na straně = stopa / stran.
 *
 * Sémantika přesunutá z renderu (nález M5): sides jiné než 2 se bere jako 1; NULL geometrie = 1 strana.
 */
static int test_geom_track_side ( void )
{
    st_PANEL_GEOMETRY_DATA g;
    memset ( &g, 0, sizeof ( g ) );
    g.sides = 2;
    TEST_ASSERT_EQ_INT ( panel_geometry_track_side ( &g, 0 ), 0 );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_side ( &g, 1 ), 1 );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_side ( &g, 7 ), 1 );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_phys ( &g, 7 ), 3 );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_phys ( &g, 8 ), 4 );
    g.sides = 1;
    TEST_ASSERT_EQ_INT ( panel_geometry_track_side ( &g, 7 ), 0 );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_phys ( &g, 7 ), 7 );
    g.sides = 0;
    TEST_ASSERT_EQ_INT ( panel_geometry_track_side ( &g, 5 ), 0 );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_phys ( &g, 5 ), 5 );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_side ( NULL, 5 ), 0 );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_phys ( NULL, 5 ), 5 );
    return 0;
}


/* ===================================================================
 *  Seskupení stejných stop (K09) a smíšené velikosti sektorů (K18)
 * =================================================================== */


/**
 * @brief Ověří řádek tabulky stop.
 * @param r     Řádek.
 * @param first Očekávaná první stopa.
 * @param count Očekávaný počet stop.
 * @param child Očekávaný příznak is_child.
 * @return 0 = shoda, 1 = rozdíl (vypíše).
 */
static int check_row ( const st_PANEL_GEOMETRY_ROW *r, int first, int count, bool child )
{
    if ( r->first_track == first && r->count == count && r->is_child == child ) return 0;
    printf ( "    row {%d,%d,%d} != expected {%d,%d,%d}\n", r->first_track, r->count, (int) r->is_child,
             first, count, (int) child );
    return 1;
}


/** @brief CP/M SD 160 stop: řádky {0,1}, {1,1}, {2,158}; po rozbalení skupiny 2 je 161 řádků (skupina + 158 dětí). */
static int test_geom_rows_group_cpm_sd ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    static st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_after_reload ( &edit, &geom );

    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];
    int n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 3 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[0], 0, 1, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[1], 1, 1, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[2], 2, 158, false ), 0 );

    panel_geometry_toggle_group ( &edit, &geom, 2 );
    n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 161 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[2], 2, 158, false ), 0 );
    for ( int i = 0; i < 158; i++ ) {
        TEST_ASSERT_EQ_INT ( check_row ( &rows[3 + i], 2 + i, 1, true ), 0 );
    }

    /* toggle libovolnou stopou skupiny ji zase sbalí; samostatná stopa nic nedělá */
    panel_geometry_toggle_group ( &edit, &geom, 100 );
    TEST_ASSERT_EQ_INT ( panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS ), 3 );
    panel_geometry_toggle_group ( &edit, &geom, 1 );
    TEST_ASSERT_EQ_INT ( panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS ), 3 );

    /* malá kapacita výpis zastaví */
    TEST_ASSERT_EQ_INT ( panel_geometry_build_rows ( &geom, &edit, rows, 2 ), 2 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief FSMZ 160 stop (2 strany, 16 x 256 B): jediný řádek {0,160}. */
static int test_geom_rows_fsmz_single_group ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_fsmz_memory_sides ( &disc, 2 ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    TEST_ASSERT_EQ_INT ( geom.total_tracks, 160 );

    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];
    const int n = panel_geometry_build_rows ( &geom, NULL, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 1 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[0], 0, 160, false ), 0 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Stopa 80 s jinou mapou ID rozdělí skupinu: {2,78}, {80,1}, {81,79}; filler skupinu nedělí. */
static int test_geom_rows_split_by_ids ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    /* stopa 80: stejná geometrie 9 x 512 B, ale pořadí Normal místo LEC */
    uint8_t map[DSK_MAX_SECTORS];
    dsk_tools_make_sector_map ( 9, DSK_SEC_ORDER_NORMAL, map );
    TEST_ASSERT_OK ( dsk_tools_change_track ( disc.handler, NULL, 80, 9, DSK_SECTOR_SIZE_512, map, 0xE5 ) );
    /* stopa 120: jiný filler, jinak stejná - skupinu nedělí */
    dsk_tools_make_sector_map ( 9, DSK_SEC_ORDER_INTERLACED_LEC, map );
    TEST_ASSERT_OK ( dsk_tools_change_track ( disc.handler, NULL, 120, 9, DSK_SECTOR_SIZE_512, map, 0x00 ) );
    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );

    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    TEST_ASSERT_EQ_INT ( geom.tracks[120].filler, 0x00 );
    TEST_ASSERT_EQ_INT ( geom.tracks[121].filler, 0xE5 );

    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];
    const int n = panel_geometry_build_rows ( &geom, NULL, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 5 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[2], 2, 78, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[3], 80, 1, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[4], 81, 79, false ), 0 );

    /* porovnání: filler se nesrovnává, ID ano, NULL ne */
    TEST_ASSERT ( panel_geometry_tracks_equal ( &geom.tracks[119], &geom.tracks[120] ), "filler ignored" );
    TEST_ASSERT ( !panel_geometry_tracks_equal ( &geom.tracks[79], &geom.tracks[80] ), "ids differ" );
    TEST_ASSERT ( !panel_geometry_tracks_equal ( &geom.tracks[1], &geom.tracks[2] ), "geometry differs" );
    TEST_ASSERT ( !panel_geometry_tracks_equal ( NULL, &geom.tracks[2] ), "NULL" );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Výběr stopy ve sbalené skupině skupinu rozbalí; after_reload sbalí skupiny kromě skupiny výběru. */
static int test_geom_select_opens_group ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    static st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT ( !edit.group_open[2], "group collapsed after reload" );

    panel_geom_edit_select_track ( &edit, &geom, 57 );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 57 );
    TEST_ASSERT ( edit.group_open[2], "selection opened the group" );

    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];
    int n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 161 );
    /* výběr nese řádek dítěte stopy 57 (řádek 3 = stopa 2) */
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_sel_index ( rows, n, &edit ), 3 + 55 );

    /* ruling D5 T6: po přenačtení zůstane rozbalená jen skupina vybrané stopy */
    edit.group_open[100] = true; /* cizí příznak (ne první stopa skupiny) se smaže */
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 57 );
    for ( int i = 0; i < PANEL_GEOMETRY_MAX_TRACKS; i++ ) {
        TEST_ASSERT ( edit.group_open[i] == ( i == 2 ), "only the selected group stays open" );
    }
    n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 161 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_sel_index ( rows, n, &edit ), 3 + 55 );

    /* výběr samostatné stopy: po přenačtení jsou všechny skupiny sbalené */
    panel_geom_edit_select_track ( &edit, &geom, 1 );
    panel_geom_edit_after_reload ( &edit, &geom );
    for ( int i = 0; i < PANEL_GEOMETRY_MAX_TRACKS; i++ ) {
        TEST_ASSERT ( !edit.group_open[i], "all groups collapsed after reload" );
    }
    n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 3 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_sel_index ( rows, n, &edit ), 1 );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief Šipky přes viditelné řádky a klik na řádek skupiny (přepne skupinu a vybere první stopu). */
static int test_geom_rows_step_and_click ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    static st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_after_reload ( &edit, &geom );
    panel_geom_edit_select_track ( &edit, &geom, 1 );

    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];
    int n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    /* dolů ze stopy 1 na sbalenou skupinu: cíl je její první stopa */
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, 1 ), 2 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, -1 ), 0 );
    panel_geom_edit_select_track ( &edit, &geom, 2 );
    n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    /* v rozbalené skupině: dolů na stopu 3, nahoru přes řádek skupiny na stopu 1 */
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, 1 ), 3 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, -1 ), 1 );
    panel_geom_edit_select_track ( &edit, &geom, 159 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, 1 ), -1 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, 0 ), -1 );

    /* klik na řádek rozbalené skupiny ji sbalí a vybere první stopu */
    panel_geometry_row_click ( &edit, &geom, &rows[2] );
    TEST_ASSERT ( !edit.group_open[2], "click collapsed the group" );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 2 );
    n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 3 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_sel_index ( rows, n, &edit ), 2 );
    /* druhý klik ji rozbalí, výběr zůstane */
    panel_geometry_row_click ( &edit, &geom, &rows[2] );
    TEST_ASSERT ( edit.group_open[2], "click opened the group" );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 2 );
    /* klik na samostatnou stopu ji vybere a skupinu nechá */
    st_PANEL_GEOMETRY_ROW r1 = { 1, 1, false };
    panel_geometry_row_click ( &edit, &geom, &r1 );
    TEST_ASSERT_EQ_INT ( edit.sel_track, 1 );
    TEST_ASSERT ( edit.group_open[2], "single row click keeps groups" );

    cleanup_disc ( &disc );
    return 0;
}


/** @brief K18: poslední sektor stopy 2 přepsaný na 256 B -> smíšená stopa, text "9 sectors, mixed", řádky {2,1}, {3,157}. */
static int test_geom_mixed_sector_sizes ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );

    /* ssize v Sector Info 9. sektoru hlavičky stopy 2 (hlavička 0x18 B + 8 x 8 B, ssize na offsetu 3) */
    st_DSK_SHORT_IMAGE_INFO sii;
    TEST_ASSERT_OK ( dsk_read_short_image_info ( disc.handler, &sii ) );
    const uint32_t off = dsk_compute_track_offset ( 2, sii.tsize ) + 0x18 + 8 * 8 + 3;
    const uint8_t code = DSK_SECTOR_SIZE_256;
    TEST_ASSERT_OK ( dsk_write_on_offset ( disc.handler, off, &code, 1 ) );
    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );

    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    TEST_ASSERT ( geom.tracks[2].mixed_sizes, "track 2 mixed" );
    TEST_ASSERT ( !geom.tracks[3].mixed_sizes, "track 3 not mixed" );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_size, 512 );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_sizes[0], 512 );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_sizes[8], 256 );
    TEST_ASSERT_EQ_INT ( geom.tracks[1].sector_sizes[15], 256 );
    TEST_ASSERT_EQ_INT ( geom.tracks[1].sector_sizes[16], 0 );

    char buf[48];
    panel_geometry_sectors_text ( &geom.tracks[2], buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "9 sectors, mixed" );
    panel_geometry_sectors_text ( &geom.tracks[3], buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "9 x 512 B" );
    st_PANEL_GEOMETRY_TRACK one;
    memset ( &one, 0, sizeof ( one ) );
    one.sectors = 1;
    one.sector_size = 512;
    one.sector_sizes[0] = 256;
    one.mixed_sizes = true;
    panel_geometry_sectors_text ( &one, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "1 sector, mixed" );

    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];
    const int n = panel_geometry_build_rows ( &geom, NULL, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 4 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[2], 2, 1, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[3], 3, 157, false ), 0 );

    cleanup_disc ( &disc );
    return 0;
}


/**
 * @brief Šipky po přenačtení vždy vedou na platný řádek: průchod dolů navštíví stopy 0..159 po jedné, nahoru zpět.
 *
 * Simuluje table_keys(): cíl z panel_geometry_rows_step(), výběr přes
 * panel_geom_edit_select_track(), řádky znovu sestavené po každém kroku.
 * Každý krok musí mít řádek výběru (rows_sel_index >= 0). Nakonec stav po
 * sbalení skupiny klikem: šipky z řádku skupiny vedou na sousední řádek.
 */
static int test_geom_arrows_walk_all_rows ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    static st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    panel_geom_edit_select_track ( &edit, &geom, 57 );
    panel_geom_edit_after_reload ( &edit, &geom );
    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];

    /* z výběru 57 (rozbalená skupina) nahoru až na stopu 0 */
    int n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT ( panel_geometry_rows_sel_index ( rows, n, &edit ) >= 0, "selection row after reload" );
    for ( int expect = 56; expect >= 0; expect-- ) {
        const int next = panel_geometry_rows_step ( rows, n, &edit, -1 );
        TEST_ASSERT_EQ_INT ( next, expect );
        panel_geom_edit_select_track ( &edit, &geom, next );
        n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
        TEST_ASSERT ( panel_geometry_rows_sel_index ( rows, n, &edit ) >= 0, "selection row going up" );
    }
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, -1 ), -1 );

    /* po přenačtení na stopě 0 jsou skupiny sbalené; dolů projde všechny stopy */
    panel_geom_edit_after_reload ( &edit, &geom );
    n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 3 );
    for ( int expect = 1; expect < 160; expect++ ) {
        const int next = panel_geometry_rows_step ( rows, n, &edit, 1 );
        TEST_ASSERT_EQ_INT ( next, expect );
        panel_geom_edit_select_track ( &edit, &geom, next );
        n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
        TEST_ASSERT ( panel_geometry_rows_sel_index ( rows, n, &edit ) >= 0, "selection row going down" );
    }
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, 1 ), -1 );

    /* sbalení klikem (výběr = první stopa skupiny ve sbaleném řádku): nahoru na stopu 1, dolů nic */
    panel_geometry_row_click ( &edit, &geom, &rows[2] );
    n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 3 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_sel_index ( rows, n, &edit ), 2 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, -1 ), 1 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, 1 ), -1 );

    cleanup_disc ( &disc );
    return 0;
}


/**
 * @brief Zapíše kód velikosti do Sector Info sektorů first..last stopy @p track (pole ssize, offset 3).
 * @return EXIT_SUCCESS při úspěchu.
 */
static int patch_sector_ssize ( st_MZDSK_DISC *disc, int track, int first, int last, uint8_t code )
{
    st_DSK_SHORT_IMAGE_INFO sii;
    if ( dsk_read_short_image_info ( disc->handler, &sii ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    const uint32_t base = dsk_compute_track_offset ( (uint8_t) track, sii.tsize ) + 0x18;
    for ( int s = first; s <= last; s++ ) {
        if ( dsk_write_on_offset ( disc->handler, base + (uint32_t) s * 8 + 3, &code, 1 ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}


/**
 * @brief Tři případy velikostí (ruling D5 T6): shoda s hlavičkou, všechny stejné ale jiné než hlavička, smíšené.
 *
 * Stopa 3 beze změny (9 x 512 B, hlavička 512 B), stopa 2 všechny sektory
 * 256 B při hlavičce 512 B (nesmíšená, text "9 x 256 B", vlastní řádek),
 * stopa 4 jen 9. sektor 256 B (smíšená). Skupiny srovnávají skutečné
 * velikosti, ne velikost z hlavičky.
 */
static int test_geom_sector_sizes_three_cases ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    TEST_ASSERT_OK ( patch_sector_ssize ( &disc, 2, 0, 8, DSK_SECTOR_SIZE_256 ) );
    TEST_ASSERT_OK ( patch_sector_ssize ( &disc, 4, 8, 8, DSK_SECTOR_SIZE_256 ) );
    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    char buf[48];

    /* 1. všechny stejné a shodné s hlavičkou */
    TEST_ASSERT ( !geom.tracks[3].mixed_sizes, "track 3 not mixed" );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_size ( &geom.tracks[3] ), 512 );
    panel_geometry_sectors_text ( &geom.tracks[3], buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "9 x 512 B" );

    /* 2. všechny stejné, ale jiné než hlavička: není smíšená, ukazuje skutečnou velikost */
    TEST_ASSERT ( !geom.tracks[2].mixed_sizes, "track 2 not mixed" );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_size, 512 );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_sizes[0], 256 );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_sizes[8], 256 );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_size ( &geom.tracks[2] ), 256 );
    panel_geometry_sectors_text ( &geom.tracks[2], buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "9 x 256 B" );

    /* 3. smíšená */
    TEST_ASSERT ( geom.tracks[4].mixed_sizes, "track 4 mixed" );
    TEST_ASSERT_EQ_INT ( panel_geometry_track_size ( &geom.tracks[4] ), 512 );
    panel_geometry_sectors_text ( &geom.tracks[4], buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "9 sectors, mixed" );

    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];
    const int n = panel_geometry_build_rows ( &geom, NULL, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 6 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[2], 2, 1, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[3], 3, 1, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[4], 4, 1, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[5], 5, 155, false ), 0 );

    /* skupina srovnává skutečné velikosti: stejné sektory při jiné hlavičce jsou stejné stopy */
    st_PANEL_GEOMETRY_TRACK a = geom.tracks[2];
    st_PANEL_GEOMETRY_TRACK b = geom.tracks[2];
    b.sector_size = 256;
    TEST_ASSERT ( panel_geometry_tracks_equal ( &a, &b ), "header size not compared" );
    TEST_ASSERT ( !panel_geometry_tracks_equal ( &geom.tracks[2], &geom.tracks[3] ), "actual sizes compared" );

    cleanup_disc ( &disc );
    return 0;
}


/**
 * @brief ssize == 0 v Sector Info znamená velikost z hlavičky stopy (pravidlo knihovny dsk, dsk.c:102-105).
 *
 * Stopa 2: sektory 1-4 mají ssize 0, ostatní 512 B jako hlavička -> nesmíšená, "9 x 512 B",
 * ve skupině se stopami 3-159. Stopa 80: sektor 1 má ssize 0, sektor 9 má 256 B -> smíšená
 * (0 se počítá jako 512 B, ne jako 128 B).
 */
static int test_geom_sector_ssize_zero_is_header ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    TEST_ASSERT_OK ( patch_sector_ssize ( &disc, 2, 0, 3, 0 ) );
    TEST_ASSERT_OK ( patch_sector_ssize ( &disc, 80, 0, 0, 0 ) );
    TEST_ASSERT_OK ( patch_sector_ssize ( &disc, 80, 8, 8, DSK_SECTOR_SIZE_256 ) );
    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );

    TEST_ASSERT ( !geom.tracks[2].mixed_sizes, "ssize 0 = header size, not mixed" );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_sizes[0], 512 );
    TEST_ASSERT_EQ_INT ( geom.tracks[2].sector_sizes[8], 512 );
    char buf[48];
    panel_geometry_sectors_text ( &geom.tracks[2], buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "9 x 512 B" );

    TEST_ASSERT ( geom.tracks[80].mixed_sizes, "track 80 mixed" );
    TEST_ASSERT_EQ_INT ( geom.tracks[80].sector_sizes[0], 512 );
    TEST_ASSERT_EQ_INT ( geom.tracks[80].sector_sizes[8], 256 );

    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];
    const int n = panel_geometry_build_rows ( &geom, NULL, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 5 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[2], 2, 78, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[3], 80, 1, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[4], 81, 79, false ), 0 );

    cleanup_disc ( &disc );
    return 0;
}


/**
 * @brief Šipky symetricky přes sbalenou skupinu uprostřed (geometrie jako new_fd_lemmings.dsk).
 *
 * Stopa 16 má 10 sektorů: řádky 0, 1, "2-15 x 14", 16, "17-159 x 143". Průchod dolů
 * od stopy 0 (po přenačtení vše sbalené) navštíví 0..159; průchod nahoru od 159
 * (po přenačtení je sbalená skupina 2-15) navštíví 158..0, tedy přesně obráceně.
 * Šipka nahoru do sbalené skupiny vybere její POSLEDNÍ stopu (16 -> 15).
 */
static int test_geom_arrows_symmetric_collapsed_group ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_cpm_sd_memory ( &disc ) );
    uint8_t map[DSK_MAX_SECTORS];
    dsk_tools_make_sector_map ( 10, DSK_SEC_ORDER_NORMAL, map );
    TEST_ASSERT_OK ( dsk_tools_change_track ( disc.handler, NULL, 16, 10, DSK_SECTOR_SIZE_512, map, 0xE5 ) );
    TEST_ASSERT_NOT_NULL ( reload_tracks_rules ( &disc ) );
    static st_PANEL_GEOMETRY_DATA geom;
    panel_geometry_load ( &geom, &disc );
    static st_PANEL_GEOM_EDIT_DATA edit;
    panel_geom_edit_init ( &edit, &disc );
    static st_PANEL_GEOMETRY_ROW rows[PANEL_GEOMETRY_MAX_ROWS];

    /* výběr 16 po přenačtení: obě skupiny sbalené; nahoru -> 15, dolů -> 17 */
    panel_geom_edit_select_track ( &edit, &geom, 16 );
    panel_geom_edit_after_reload ( &edit, &geom );
    int n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    TEST_ASSERT_EQ_INT ( n, 5 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[2], 2, 14, false ), 0 );
    TEST_ASSERT_EQ_INT ( check_row ( &rows[4], 17, 143, false ), 0 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, -1 ), 15 );
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, 1 ), 17 );

    /* dolů od 0 přes všechny řádky */
    panel_geom_edit_select_track ( &edit, &geom, 0 );
    panel_geom_edit_after_reload ( &edit, &geom );
    n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    for ( int expect = 1; expect < 160; expect++ ) {
        const int next = panel_geometry_rows_step ( rows, n, &edit, 1 );
        TEST_ASSERT_EQ_INT ( next, expect );
        panel_geom_edit_select_track ( &edit, &geom, next );
        n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    }
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, 1 ), -1 );

    /* nahoru od 159 po přenačtení (skupina 2-15 sbalená): přesně obráceně */
    panel_geom_edit_after_reload ( &edit, &geom );
    TEST_ASSERT ( !edit.group_open[2] && edit.group_open[17], "2-15 collapsed, 17-159 open" );
    n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
    for ( int expect = 158; expect >= 0; expect-- ) {
        const int next = panel_geometry_rows_step ( rows, n, &edit, -1 );
        TEST_ASSERT_EQ_INT ( next, expect );
        panel_geom_edit_select_track ( &edit, &geom, next );
        n = panel_geometry_build_rows ( &geom, &edit, rows, PANEL_GEOMETRY_MAX_ROWS );
        TEST_ASSERT ( panel_geometry_rows_sel_index ( rows, n, &edit ) >= 0, "selection row going up" );
    }
    TEST_ASSERT_EQ_INT ( panel_geometry_rows_step ( rows, n, &edit, -1 ), -1 );

    cleanup_disc ( &disc );
    return 0;
}


int main ( void )
{
    memory_driver_init();
    TEST_INIT();

    RUN_TEST ( test_geom_load_cpm_sd );
    RUN_TEST ( test_geom_apply_fs_inversion );
    RUN_TEST ( test_geom_track_side );
    RUN_TEST ( test_geom_append_basic );
    RUN_TEST ( test_geom_truncated_refused );
    RUN_TEST ( test_geom_append_preserves_data );
    RUN_TEST ( test_geom_append_odd_2sided_fails );
    RUN_TEST ( test_geom_shrink_basic );
    RUN_TEST ( test_geom_shrink_odd_2sided_fails );
    RUN_TEST ( test_geom_shrink_no_increase );
    RUN_TEST ( test_geom_change_track );
    RUN_TEST ( test_geom_change_track_out_of_range );
    RUN_TEST ( test_geom_append_shrink_roundtrip );
    RUN_TEST ( test_geom_append_fsmz );
    RUN_TEST ( test_geom_multiple_appends );
    RUN_TEST ( test_geom_triple_append );
    RUN_TEST ( test_geom_append_reload_append );
    RUN_TEST ( test_geom_change_track_reload );

    /* edit sector IDs */
    RUN_TEST ( test_geom_select_loads_sector_ids );
    RUN_TEST ( test_geom_apply_sector_ids );
    RUN_TEST ( test_geom_apply_sector_ids_reload );
    RUN_TEST ( test_geom_apply_sector_ids_preserves_data );
    RUN_TEST ( test_geom_select_sector_ids_out_of_range );

    /* výběr stopy a předvyplnění (D4) */
    RUN_TEST ( test_geom_select_prefills_discards );
    RUN_TEST ( test_geom_detect_order_lec );
    RUN_TEST ( test_geom_ct_unchanged_disabled );
    RUN_TEST ( test_geom_select_clamped_after_shrink );
    RUN_TEST ( test_geom_append_prefill_two_sides );
    RUN_TEST ( test_geom_shrink_prefill );
    RUN_TEST ( test_geom_sectors_text_inverted );
    RUN_TEST ( test_geom_sector_width_px );
    RUN_TEST ( test_geom_disabled_reasons );
    RUN_TEST ( test_geom_shrink_reason_two_sided_min );
    RUN_TEST ( test_geom_ct_changed_custom );
    RUN_TEST ( test_geom_prefill_append_keeps_track_form );
    RUN_TEST ( test_geom_prefill_shrink_keeps_track_form );
    RUN_TEST ( test_geom_change_invalid_reason );
    RUN_TEST ( test_geom_append_invalid_reason );
    RUN_TEST ( test_geom_shrink_invalid_reason );
    RUN_TEST ( test_geom_invalid_reason_matches_operation );
    RUN_TEST ( test_geom_fill_preset );

    /* seskupení stop (K09) a smíšené velikosti sektorů (K18), D5 */
    RUN_TEST ( test_geom_rows_group_cpm_sd );
    RUN_TEST ( test_geom_rows_fsmz_single_group );
    RUN_TEST ( test_geom_rows_split_by_ids );
    RUN_TEST ( test_geom_select_opens_group );
    RUN_TEST ( test_geom_rows_step_and_click );
    RUN_TEST ( test_geom_mixed_sector_sizes );
    RUN_TEST ( test_geom_sector_sizes_three_cases );
    RUN_TEST ( test_geom_arrows_walk_all_rows );
    RUN_TEST ( test_geom_sector_ssize_zero_is_header );
    RUN_TEST ( test_geom_arrows_symmetric_collapsed_group );
    RUN_TEST ( test_geom_reload_keeps_open_append );
    RUN_TEST ( test_geom_reload_keeps_open_shrink );
    RUN_TEST ( test_geom_reload_keeps_no_selection );
    RUN_TEST ( test_geom_reload_closes_track_confirms );
    RUN_TEST ( test_geom_shrink_prefill_odd_two_sided );
    RUN_TEST ( test_geom_summary_fit );

    TEST_SUMMARY();
}
