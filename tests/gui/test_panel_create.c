/**
 * @file test_panel_create.c
 * @brief Testy GUI panelu pro vytváření nových disků.
 *
 * Testuje načítání předdefinovaných presetů (geometrie, pravidla),
 * kompletní workflow vytvoření DSK souboru s formátováním a nový Quick
 * Disk (QDF výchozí, MZQ, Blank, selhání nezmění dokument okna).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "test_framework.h"

#include "libs/dsk/dsk.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "libs/qd/qd_mzq.h"
#include "panels/panel_create.h"
#include "disk_session.h"
#include "fs_utf8.h"
#include "fx_qd.h"


/* ===================================================================
 *  Testy načítání presetů
 * =================================================================== */


/** @brief MZ-BASIC preset: 160T, 2 sides, 1 pravidlo (16x256B). */
static int test_preset_basic ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    /* výchozí preset je MZ-BASIC (index 1) */
    TEST_ASSERT_EQ_INT ( data.preset_idx, 1 );
    TEST_ASSERT_EQ_INT ( data.sides, 2 );
    TEST_ASSERT_EQ_INT ( data.tracks, 160 );
    TEST_ASSERT_EQ_INT ( data.count_rules, 1 );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 1 );

    /* pravidlo: 16 sektorů, 256B, Normal */
    TEST_ASSERT_EQ_INT ( data.rules[0].from_track, 0 );
    TEST_ASSERT_EQ_INT ( data.rules[0].sectors, 16 );
    TEST_ASSERT_EQ_INT ( data.rules[0].sector_size_idx, 1 ); /* 256B */
    return 0;
}


/** @brief CP/M SD preset: 3 pravidla (data, boot, data). */
static int test_preset_cpm_sd ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    panel_create_load_preset ( &data, 2 ); /* CP/M SD */

    TEST_ASSERT_EQ_INT ( data.sides, 2 );
    TEST_ASSERT_EQ_INT ( data.tracks, 160 );
    TEST_ASSERT_EQ_INT ( data.count_rules, 3 );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 1 );

    /* pravidlo 0: stopa 0 = 9x512B */
    TEST_ASSERT_EQ_INT ( data.rules[0].from_track, 0 );
    TEST_ASSERT_EQ_INT ( data.rules[0].sectors, 9 );
    TEST_ASSERT_EQ_INT ( data.rules[0].sector_size_idx, 2 ); /* 512B */

    /* pravidlo 1: stopa 1 = 16x256B (boot) */
    TEST_ASSERT_EQ_INT ( data.rules[1].from_track, 1 );
    TEST_ASSERT_EQ_INT ( data.rules[1].sectors, 16 );
    TEST_ASSERT_EQ_INT ( data.rules[1].sector_size_idx, 1 ); /* 256B */

    /* pravidlo 2: stopy 2+ = 9x512B */
    TEST_ASSERT_EQ_INT ( data.rules[2].from_track, 2 );
    TEST_ASSERT_EQ_INT ( data.rules[2].sectors, 9 );
    return 0;
}


/** @brief CP/M HD preset: 18 sektorů na datových stopách. */
static int test_preset_cpm_hd ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    panel_create_load_preset ( &data, 3 ); /* CP/M HD */

    TEST_ASSERT_EQ_INT ( data.count_rules, 3 );
    TEST_ASSERT_EQ_INT ( data.rules[0].sectors, 18 );
    TEST_ASSERT_EQ_INT ( data.rules[2].sectors, 18 );
    return 0;
}


/** @brief MRS preset: stejná geometrie jako CP/M SD. */
static int test_preset_mrs ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    panel_create_load_preset ( &data, 4 ); /* MRS */

    TEST_ASSERT_EQ_INT ( data.count_rules, 3 );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 1 );
    TEST_ASSERT_EQ_INT ( data.rules[0].sectors, 9 );
    TEST_ASSERT_EQ_INT ( data.rules[1].sectors, 16 );
    TEST_ASSERT_EQ_INT ( data.rules[2].sectors, 9 );
    return 0;
}


/** @brief Lemmings preset: 5 pravidel, custom mapa na stopě 16. */
static int test_preset_lemmings ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    panel_create_load_preset ( &data, 5 ); /* Lemmings */

    TEST_ASSERT_EQ_INT ( data.count_rules, 5 );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 0 ); /* neformátovatelný */

    /* pravidlo 3: stopa 16 = 10 sektorů, custom mapa */
    TEST_ASSERT_EQ_INT ( data.rules[3].from_track, 16 );
    TEST_ASSERT_EQ_INT ( data.rules[3].sectors, 10 );
    return 0;
}


/** @brief Custom preset: neformátovatelný. */
static int test_preset_custom ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    panel_create_load_preset ( &data, 0 ); /* Custom */

    TEST_ASSERT_EQ_INT ( data.format_filesystem, 0 );
    TEST_ASSERT_EQ_INT ( data.count_rules, 1 );
    return 0;
}


/** @brief Neplatný index presetu se tiše ignoruje. */
static int test_preset_invalid_index ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    /* zapamatovat stav po init (preset 1 = MZ-BASIC) */
    int orig_tracks = data.tracks;

    panel_create_load_preset ( &data, -1 );
    TEST_ASSERT_EQ_INT ( data.tracks, orig_tracks ); /* nezměněno */

    panel_create_load_preset ( &data, 99 );
    TEST_ASSERT_EQ_INT ( data.tracks, orig_tracks ); /* nezměněno */
    return 0;
}


/* ===================================================================
 *  Testy editace pravidel (K09: první změna přepne preset na Custom)
 * =================================================================== */


/**
 * @brief Připraví datový model s presetem CP/M SD (index 2).
 *
 * @param data Datový model k inicializaci.
 * @param cfg  Konfigurace pro panel_create_init().
 */
static void init_cpm_sd ( st_PANEL_CREATE_DATA *data, st_MZDISK_CONFIG *cfg )
{
    mzdisk_config_init ( cfg );
    panel_create_init ( data, cfg );
    panel_create_load_preset ( data, 2 ); /* CP/M SD */
}


/** @brief "+ Add rule" přidá pravidlo 16x256B Normal od další stopy a přepne na Custom. */
static int test_create_add_rule_switches_custom ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );

    TEST_ASSERT ( panel_create_add_rule ( &data ), "add_rule refused" );
    TEST_ASSERT_EQ_INT ( data.count_rules, 4 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, PANEL_CREATE_PRESET_CUSTOM );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 0 );
    TEST_ASSERT_EQ_INT ( data.rules[3].from_track, 3 );
    TEST_ASSERT_EQ_INT ( data.rules[3].sectors, 16 );
    TEST_ASSERT_EQ_INT ( data.rules[3].sector_size_idx, 1 );
    TEST_ASSERT_EQ_INT ( data.rules[3].order_idx, 1 );
    TEST_ASSERT_EQ_INT ( data.rules[3].filler, 0xFF );
    return 0;
}


/** @brief Při PANEL_CREATE_MAX_RULES pravidlech se další nepřidá a preset zůstane. */
static int test_create_add_rule_at_max_refused ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );
    data.count_rules = PANEL_CREATE_MAX_RULES;

    TEST_ASSERT ( !panel_create_add_rule ( &data ), "add_rule accepted at max" );
    TEST_ASSERT_EQ_INT ( data.count_rules, PANEL_CREATE_MAX_RULES );
    TEST_ASSERT_EQ_INT ( data.preset_idx, 2 );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 1 );
    return 0;
}


/** @brief Odebrání pravidla posune další pravidla a přepne na Custom. */
static int test_create_remove_rule_switches_custom ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );

    TEST_ASSERT ( panel_create_remove_rule ( &data, 1 ), "remove_rule refused" );
    TEST_ASSERT_EQ_INT ( data.count_rules, 2 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, PANEL_CREATE_PRESET_CUSTOM );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 0 );
    /* původní pravidlo 2 (stopy 2+, 9x512B) je teď na indexu 1 */
    TEST_ASSERT_EQ_INT ( data.rules[1].from_track, 2 );
    TEST_ASSERT_EQ_INT ( data.rules[1].sectors, 9 );
    return 0;
}


/** @brief Poslední pravidlo nejde odebrat; neplatný index se odmítne. */
static int test_create_remove_last_rule_refused ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg ); /* MZ-BASIC, 1 pravidlo */

    TEST_ASSERT ( !panel_create_remove_rule ( &data, 0 ), "last rule removed" );
    TEST_ASSERT_EQ_INT ( data.count_rules, 1 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, 1 );

    init_cpm_sd ( &data, &cfg );
    TEST_ASSERT ( !panel_create_remove_rule ( &data, 3 ), "index out of range accepted" );
    TEST_ASSERT ( !panel_create_remove_rule ( &data, -1 ), "negative index accepted" );
    TEST_ASSERT_EQ_INT ( data.count_rules, 3 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, 2 );
    return 0;
}


/** @brief Změna pořadí sektorů přegeneruje mapu (Normal = 1..N) a přepne na Custom. */
static int test_create_rule_order_switches_custom ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg ); /* pravidlo 0: 9 sektorů LEC */

    panel_create_set_rule_order ( &data, 0, 1 ); /* Normal */
    TEST_ASSERT_EQ_INT ( data.rules[0].order_idx, 1 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, PANEL_CREATE_PRESET_CUSTOM );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 0 );
    for ( int i = 0; i < 9; i++ ) {
        TEST_ASSERT_EQ_INT ( data.rules[0].sector_map[i], i + 1 );
    }
    return 0;
}


/** @brief Pořadí Custom mapu nemění (edituje ji modál Map). */
static int test_create_rule_order_custom_keeps_map ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );
    uint8_t before[DSK_MAX_SECTORS];
    memcpy ( before, data.rules[0].sector_map, sizeof ( before ) );

    panel_create_set_rule_order ( &data, 0, 0 ); /* Custom */
    TEST_ASSERT_EQ_INT ( data.rules[0].order_idx, 0 );
    TEST_ASSERT_EQ_MEM ( data.rules[0].sector_map, before, 9 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, PANEL_CREATE_PRESET_CUSTOM );
    return 0;
}


/** @brief Změna stran u presetu CP/M SD preset ponechá (podporuje jednostranný disk). */
static int test_create_sides_cpm_keeps_preset ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );

    panel_create_set_sides ( &data, 1 );
    TEST_ASSERT_EQ_INT ( data.sides, 1 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, 2 );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 1 );
    return 0;
}


/** @brief Změna stran u presetu MZ-BASIC přepne na Custom. */
static int test_create_sides_basic_switches_custom ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg ); /* MZ-BASIC */

    panel_create_set_sides ( &data, 1 );
    TEST_ASSERT_EQ_INT ( data.sides, 1 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, PANEL_CREATE_PRESET_CUSTOM );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 0 );
    return 0;
}


/** @brief Počet stop: ořez 1 až DSK_MAX_TOTAL_TRACKS, při dvou stranách sudý. */
static int test_create_set_tracks_even ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg ); /* 2 strany */

    panel_create_set_tracks ( &data, 161 );
    TEST_ASSERT_EQ_INT ( data.tracks, 162 );
    panel_create_set_tracks ( &data, 0 );
    TEST_ASSERT_EQ_INT ( data.tracks, 2 );
    panel_create_set_tracks ( &data, 204 );
    TEST_ASSERT_EQ_INT ( data.tracks, 204 );
    panel_create_set_tracks ( &data, 999 );
    TEST_ASSERT_EQ_INT ( data.tracks, DSK_MAX_TOTAL_TRACKS );

    panel_create_set_sides ( &data, 1 );
    panel_create_set_tracks ( &data, 161 );
    TEST_ASSERT_EQ_INT ( data.tracks, 161 );
    return 0;
}


/**
 * @brief Změna Tracks na presetu ponechá preset i Format (rozhodnutí Michala 2026-12-10).
 *
 * Formátovací funkce presetů berou data->tracks, preset s jiným počtem
 * stop proto vytvoří formátovaný disk; pravidla zůstanou.
 */
static int test_create_set_tracks_keeps_preset ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg ); /* 160 stop, 2 strany */

    panel_create_set_tracks ( &data, 159 ); /* srovná se na 160 */
    TEST_ASSERT_EQ_INT ( data.tracks, 160 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, 2 ) /* CP/M SD */;

    panel_create_set_tracks ( &data, 80 );
    TEST_ASSERT_EQ_INT ( data.tracks, 80 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, 2 ) /* CP/M SD */;
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 1 );
    TEST_ASSERT_EQ_INT ( data.count_rules, 3 );

    /* stejně u presetu MZ-BASIC (index 1) */
    panel_create_load_preset ( &data, 1 );
    panel_create_set_tracks ( &data, 100 );
    TEST_ASSERT_EQ_INT ( data.tracks, 100 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, 1 );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 1 );
    return 0;
}


/** @brief Sides u CP/M SD srovná lichý počet stop, ale preset ponechá (výjimka K09 platí i pro srovnání). */
static int test_create_sides_cpm_even_keeps_preset ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );

    panel_create_set_sides ( &data, 1 );
    data.tracks = 81; /* lichý počet bez přepnutí presetu (jen pro test srovnání) */
    panel_create_set_sides ( &data, 2 );
    TEST_ASSERT_EQ_INT ( data.tracks, 82 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, 2 ) /* CP/M SD */;
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 1 );
    return 0;
}


/** @brief Přechod na dvě strany srovná lichý počet stop na sudý. */
static int test_create_sides_two_makes_tracks_even ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );

    panel_create_set_sides ( &data, 1 );
    panel_create_set_tracks ( &data, 81 );
    panel_create_set_sides ( &data, 2 );
    TEST_ASSERT_EQ_INT ( data.sides, 2 );
    TEST_ASSERT_EQ_INT ( data.tracks, 82 );

    /* neplatný počet stran se ignoruje */
    panel_create_set_sides ( &data, 3 );
    TEST_ASSERT_EQ_INT ( data.sides, 2 );
    return 0;
}


/** @brief mark_custom přepne preset na Custom a vypne formátování. */
static int test_create_mark_custom ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );

    panel_create_mark_custom ( &data );
    TEST_ASSERT_EQ_INT ( data.preset_idx, PANEL_CREATE_PRESET_CUSTOM );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 0 );
    TEST_ASSERT_EQ_INT ( data.count_rules, 3 ); /* pravidla zůstanou */
    return 0;
}


/** @brief Celková velikost podle pravidel: CP/M SD 160 stop = 736768 B (souhrn 720 KB). */
static int test_create_total_bytes ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );

    /* 9x512 + 16x256 + 158 x 9x512 */
    TEST_ASSERT ( panel_create_total_bytes ( &data ) == 736768ULL, "CP/M SD total" );
    TEST_ASSERT ( panel_create_total_bytes ( NULL ) == 0ULL, "NULL total" );

    panel_create_set_tracks ( &data, 2 );
    TEST_ASSERT ( panel_create_total_bytes ( &data ) == 4608ULL + 4096ULL, "2 tracks total" );
    return 0;
}


/** @brief Map: Cancel (bez apply) nic nemění; OK zapíše mapu, pořadí Custom a preset Custom. */
static int test_create_map_apply_switches_custom ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    init_cpm_sd ( &data, &cfg );

    TEST_ASSERT ( !panel_create_open_map ( &data, 3 ), "open_map accepted index out of range" );
    TEST_ASSERT ( panel_create_open_map ( &data, 0 ), "open_map refused" );
    TEST_ASSERT_EQ_INT ( data.map_open, 1 );
    TEST_ASSERT_EQ_INT ( data.map_rule_idx, 0 );
    TEST_ASSERT_EQ_MEM ( data.map_edit, data.rules[0].sector_map, 9 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, 2 ); /* otevření preset nemění */

    for ( int i = 0; i < 9; i++ ) data.map_edit[i] = (uint8_t) ( 9 - i );
    panel_create_apply_map ( &data );
    TEST_ASSERT_EQ_INT ( data.map_open, 0 );
    TEST_ASSERT_EQ_INT ( data.rules[0].order_idx, 0 );
    TEST_ASSERT_EQ_INT ( data.rules[0].sector_map[0], 9 );
    TEST_ASSERT_EQ_INT ( data.rules[0].sector_map[8], 1 );
    TEST_ASSERT_EQ_INT ( data.preset_idx, PANEL_CREATE_PRESET_CUSTOM );
    TEST_ASSERT_EQ_INT ( data.format_filesystem, 0 );
    return 0;
}


/* ===================================================================
 *  Testy execute (vytvoření DSK souborů)
 * =================================================================== */


/** @brief Execute MZ-BASIC preset -> vytvoří DSK s FSMZ. */
static int test_execute_basic ( void )
{
    char orig_dir[1024];
    if ( getcwd ( orig_dir, sizeof ( orig_dir ) ) == NULL ) {
        TEST_FAIL ( "getcwd failed" );
    }

    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "create" ) == NULL ) {
        TEST_FAIL ( "mkdtemp failed" );
    }

    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    /* preset MZ-BASIC (index 1) */
    panel_create_load_preset ( &data, 1 );
    strncpy ( data.directory, tmpdir, sizeof ( data.directory ) - 1 );
    strncpy ( data.filename, "test_basic", sizeof ( data.filename ) - 1 );

    int ret = panel_create_execute ( &data, MZDISK_TARGET_OK );

    if ( ret != EXIT_SUCCESS ) {
        /* úklid */
        char path[2048];
        snprintf ( path, sizeof ( path ), "%s/test_basic.dsk", tmpdir );
        remove ( path );
        rmdir ( tmpdir );
        fprintf ( stderr, "    error_msg: %s\n", data.error_msg );
        TEST_FAIL ( "panel_create_execute failed" );
    }

    TEST_ASSERT_EQ_INT ( data.created, 1 );

    /* ověřit, že soubor existuje a má správnou geometrii */
    st_MZDSK_DISC disc;
    en_MZDSK_RES res = mzdsk_disc_open_memory ( &disc, data.created_filepath,
                                                  FILE_DRIVER_OPMODE_RO );
    if ( res != MZDSK_RES_OK ) {
        remove ( data.created_filepath );
        rmdir ( tmpdir );
        TEST_FAIL ( "cannot reopen created DSK" );
    }

    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 160 );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->sides, 2 );

    /* detekce musí najít FSMZ */
    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );
    TEST_ASSERT_EQ_INT ( detect.type, MZDSK_FS_FSMZ );

    mzdsk_disc_close ( &disc );
    remove ( data.created_filepath );
    rmdir ( tmpdir );
    return 0;
}


/**
 * @brief Execute MRS: selhání uložení naformátovaného obrazu ohlásí detail a cestu obnovovací kopie.
 *
 * Vložená chyba ve fázi ORIG_WRITE (generic_driver_test_save_fault()) nechá
 * soubor neúplný a vedle něj úplnou kopii naformátovaného MRS obrazu. Hláška
 * musí nést důvod, detail knihovny a cestu ke kopii (mzdisk_dlg_save_failure_text(),
 * dřív jen "Cannot save DSK file: <důvod>"); kopie se musí dát otevřít jako MRS.
 * Chyba už ve fázi RESCUE_WRITE kopii nevytvoří (ani neúplnou: adresář je pak
 * po smazání obrazu prázdný) a věta o kopii v hlášce není.
 */
static int test_execute_mrs_save_failure_reports_rescue ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "create" ) == NULL ) {
        TEST_FAIL ( "mkdtemp failed" );
    }

    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );
    panel_create_load_preset ( &data, 4 ); /* MRS */
    strncpy ( data.directory, tmpdir, sizeof ( data.directory ) - 1 );
    strncpy ( data.filename, "test_mrs", sizeof ( data.filename ) - 1 );

    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, -1 );
    int ret = panel_create_execute ( &data, MZDISK_TARGET_OK );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );

    /* cesta kopie = řádek za větou o kopii */
    static const char sentence[] = "A complete copy of the modified image was saved to:\n";
    char rescue[2048] = "";
    const char *at = strstr ( data.error_msg, sentence );
    if ( at ) snprintf ( rescue, sizeof ( rescue ), "%s", at + strlen ( sentence ) );
    const bool prefix_ok = ( strncmp ( data.error_msg, "Cannot save DSK file: ", 22 ) == 0 );
    const bool detail_ok = ( strstr ( data.error_msg, "(writing the image file" ) != NULL );
    const bool rescue_named = ( strstr ( rescue, ".rescue-" ) != NULL );

    int rescue_type = -1;
    if ( rescue_named ) {
        st_MZDSK_DISC disc;
        if ( mzdsk_disc_open_memory ( &disc, rescue, FILE_DRIVER_OPMODE_RO ) == MZDSK_RES_OK ) {
            st_MZDSK_DETECT_RESULT detect;
            mzdsk_detect_filesystem ( &disc, &detect );
            rescue_type = (int) detect.type;
            mzdsk_disc_close ( &disc );
        }
        remove ( rescue );
    }
    remove ( data.created_filepath );

    /* fáze RESCUE_WRITE: kopie nevznikne, věta o kopii chybí */
    panel_create_init ( &data, &cfg );
    panel_create_load_preset ( &data, 4 );
    strncpy ( data.directory, tmpdir, sizeof ( data.directory ) - 1 );
    strncpy ( data.filename, "test_mrs2", sizeof ( data.filename ) - 1 );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE, -1 );
    int ret2 = panel_create_execute ( &data, MZDISK_TARGET_OK );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    const bool no_copy_sentence = ( strstr ( data.error_msg, "complete copy" ) == NULL );
    const bool prefix2_ok = ( strncmp ( data.error_msg, "Cannot save DSK file: ", 22 ) == 0 );
    remove ( data.created_filepath );
    /* prázdný adresář = po RESCUE_WRITE nezůstala žádná (ani neúplná) kopie */
    const bool dir_empty = ( rmdir ( tmpdir ) == 0 );

    TEST_ASSERT_EQ_INT ( ret, EXIT_FAILURE );
    TEST_ASSERT ( prefix_ok, "error starts with the save message" );
    TEST_ASSERT ( detail_ok, "error carries the library detail in parentheses" );
    TEST_ASSERT ( rescue_named, "error names the rescue copy" );
    TEST_ASSERT_EQ_INT ( rescue_type, MZDSK_FS_MRS );
    TEST_ASSERT_EQ_INT ( ret2, EXIT_FAILURE );
    TEST_ASSERT ( prefix2_ok, "RESCUE_WRITE failure keeps the save message" );
    TEST_ASSERT ( no_copy_sentence, "no rescue sentence without a copy" );
    TEST_ASSERT ( dir_empty, "no rescue copy left after a RESCUE_WRITE failure" );
    return 0;
}


/**
 * @brief Přepis existujícího souboru: selže-li uložení, zůstane původní obsah (bug 2026-12-17-028).
 *
 * Projde všechny formátované presety i neformátovaný disk s chybou ve fázi RESCUE_WRITE (plný svazek).
 */
static int test_execute_failure_keeps_old_file ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "create" ) == NULL ) {
        TEST_FAIL ( "mkdtemp failed" );
    }

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    int bad = 0;
    for ( int preset = 0; preset <= 5; preset++ ) {
        st_PANEL_CREATE_DATA data;
        panel_create_init ( &data, &cfg );
        panel_create_load_preset ( &data, preset );
        strncpy ( data.directory, tmpdir, sizeof ( data.directory ) - 1 );
        strncpy ( data.filename, "old", sizeof ( data.filename ) - 1 );
        char path[2048];
        panel_create_target_path ( &data, path, sizeof ( path ) );
        FILE *f = fopen ( path, "wb" );
        if ( f ) {
            fputs ( "precious", f );
            fclose ( f );
        }
        data.confirm_overwrite = true;
        generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE, -1 );
        int ret = panel_create_execute ( &data, MZDISK_TARGET_OK );
        generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
        char back[16] = "";
        f = fopen ( path, "rb" );
        if ( f ) {
            size_t n = fread ( back, 1, sizeof ( back ) - 1, f );
            back[n] = '\0';
            fclose ( f );
        }
        if ( ret != EXIT_FAILURE || data.created || strcmp ( back, "precious" ) != 0
             || strncmp ( data.error_msg, "Cannot save DSK file: ", 22 ) != 0 ) {
            printf ( "    preset %d: ret %d, file '%s', message '%s'\n", preset, ret, back, data.error_msg );
            bad++;
        }
        remove ( path );
    }
    rmdir ( tmpdir );

    TEST_ASSERT_EQ_INT ( bad, 0 );
    return 0;
}


/** @brief Execute CP/M SD preset -> vytvoří DSK s CP/M. */
static int test_execute_cpm_sd ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "create" ) == NULL ) {
        TEST_FAIL ( "mkdtemp failed" );
    }

    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    panel_create_load_preset ( &data, 2 ); /* CP/M SD */
    strncpy ( data.directory, tmpdir, sizeof ( data.directory ) - 1 );
    strncpy ( data.filename, "test_cpm", sizeof ( data.filename ) - 1 );

    int ret = panel_create_execute ( &data, MZDISK_TARGET_OK );

    if ( ret != EXIT_SUCCESS ) {
        char path[2048];
        snprintf ( path, sizeof ( path ), "%s/test_cpm.dsk", tmpdir );
        remove ( path );
        rmdir ( tmpdir );
        fprintf ( stderr, "    error_msg: %s\n", data.error_msg );
        TEST_FAIL ( "panel_create_execute failed" );
    }

    TEST_ASSERT_EQ_INT ( data.created, 1 );

    st_MZDSK_DISC disc;
    en_MZDSK_RES res = mzdsk_disc_open_memory ( &disc, data.created_filepath,
                                                  FILE_DRIVER_OPMODE_RO );
    if ( res != MZDSK_RES_OK ) {
        remove ( data.created_filepath );
        rmdir ( tmpdir );
        TEST_FAIL ( "cannot reopen created DSK" );
    }

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &disc, &detect );
    TEST_ASSERT_EQ_INT ( detect.type, MZDSK_FS_CPM );

    mzdsk_disc_close ( &disc );
    remove ( data.created_filepath );
    rmdir ( tmpdir );
    return 0;
}


/** @brief Execute Custom (neformátovaný) preset. */
static int test_execute_custom_unformatted ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "create" ) == NULL ) {
        TEST_FAIL ( "mkdtemp failed" );
    }

    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );

    panel_create_load_preset ( &data, 0 ); /* Custom */
    data.sides = 1;
    data.tracks = 40;
    strncpy ( data.directory, tmpdir, sizeof ( data.directory ) - 1 );
    strncpy ( data.filename, "test_custom", sizeof ( data.filename ) - 1 );

    int ret = panel_create_execute ( &data, MZDISK_TARGET_OK );

    if ( ret != EXIT_SUCCESS ) {
        char path[2048];
        snprintf ( path, sizeof ( path ), "%s/test_custom.dsk", tmpdir );
        remove ( path );
        rmdir ( tmpdir );
        fprintf ( stderr, "    error_msg: %s\n", data.error_msg );
        TEST_FAIL ( "panel_create_execute failed" );
    }

    TEST_ASSERT_EQ_INT ( data.created, 1 );

    st_MZDSK_DISC disc;
    en_MZDSK_RES res = mzdsk_disc_open_memory ( &disc, data.created_filepath,
                                                  FILE_DRIVER_OPMODE_RO );
    if ( res != MZDSK_RES_OK ) {
        remove ( data.created_filepath );
        rmdir ( tmpdir );
        TEST_FAIL ( "cannot reopen created DSK" );
    }

    TEST_ASSERT_EQ_INT ( disc.tracks_rules->total_tracks, 40 );
    TEST_ASSERT_EQ_INT ( disc.tracks_rules->sides, 1 );

    mzdsk_disc_close ( &disc );
    remove ( data.created_filepath );
    rmdir ( tmpdir );
    return 0;
}


/* ===================================================================
 *  Rozvržení okna: horní hrana, strop těla, strop tabulky, ustálení
 * =================================================================== */


/**
 * @brief Míry okna 1280x800 při měřítku 1,0, jak je bere render: lišta končí na y 62
 *        (menu 22 + MZDISK_FRAME_TOOLBAR_H 40), dolní mez y 772 = 800 - ui_statusline_height() (24 + mezera 4;
 *        linka stavového řádku je až na y 776).
 */
#define T_HOST_H   800.0f
#define T_MIN_TOP   62.0f
#define T_BOTTOM   772.0f


/** @brief Okno, které se pod 12 % vejde, má horní hranu na 12 % (y 96); neznámá potřebná výška také. */
static int test_create_window_top_default ( void )
{
    TEST_ASSERT_EQ_INT ( (int) panel_create_window_top ( T_HOST_H, PANEL_CREATE_TOP_FRAC, T_MIN_TOP, T_BOTTOM, 543.0f ), 96 );
    TEST_ASSERT_EQ_INT ( (int) panel_create_window_top ( T_HOST_H, PANEL_CREATE_TOP_FRAC, T_MIN_TOP, T_BOTTOM, 676.0f ), 96 );
    TEST_ASSERT_EQ_INT ( (int) panel_create_window_top ( T_HOST_H, PANEL_CREATE_TOP_FRAC, T_MIN_TOP, T_BOTTOM, 0.0f ), 96 );
    /* 1920x1040: 12 % = 124,8 -> 124 (dolů jako dřívější umístění přes ImGui) */
    TEST_ASSERT_EQ_INT ( (int) panel_create_window_top ( 1040.0f, PANEL_CREATE_TOP_FRAC, T_MIN_TOP, 1012.0f, 687.0f ), 124 );
    return 0;
}


/** @brief Okno Lemmings (687 px) se při 1280x800 pod 12 % nevejde: hrana na 772 - 687 = 85 (snímek y 85..771). */
static int test_create_window_top_raised ( void )
{
    const float top = panel_create_window_top ( T_HOST_H, PANEL_CREATE_TOP_FRAC, T_MIN_TOP, T_BOTTOM, 687.0f );
    TEST_ASSERT_EQ_INT ( (int) top, 85 );
    TEST_ASSERT ( top + 687.0f <= T_BOTTOM, "window crosses the status line" );
    /* zlomková potřebná výška (měřítko 1,75) se zaokrouhlí nahoru, hrana dolů */
    const float top2 = panel_create_window_top ( 1400.0f, PANEL_CREATE_TOP_FRAC, 108.0f, 1358.0f, 1202.4f );
    TEST_ASSERT_EQ_INT ( (int) top2, 155 );
    TEST_ASSERT ( top2 + 1202.4f <= 1358.0f, "fractional window crosses the status line" );
    return 0;
}


/** @brief Okno vyšší než celé místo pod lištou: hrana na spodku lišty (min_top), nikdy výš. */
static int test_create_window_top_min ( void )
{
    TEST_ASSERT_EQ_INT ( (int) panel_create_window_top ( T_HOST_H, PANEL_CREATE_TOP_FRAC, T_MIN_TOP, T_BOTTOM, 900.0f ), 62 );
    /* výchozí hrana nad min_top (velmi nízké okno volajícího): výchozí hrana se nemění */
    TEST_ASSERT_EQ_INT ( (int) panel_create_window_top ( 300.0f, PANEL_CREATE_TOP_FRAC, T_MIN_TOP, 276.0f, 100.0f ), 36 );
    return 0;
}


/** @brief Strop těla: strop okna bez záhlaví, části pod tělem a dolního okraje; dolů na celé px, nejméně min_h. */
static int test_create_body_max_h ( void )
{
    /* Lemmings 1280x800: strop okna 687, záhlaví 38, pod tělem 61, okraj 16 -> tělo 572 px (obsah 572 se vejde) */
    TEST_ASSERT_EQ_INT ( (int) panel_create_body_max_h ( 687.0f, 38.0f, 61.0f, 16.0f, 56.0f ), 572 );
    TEST_ASSERT_EQ_INT ( (int) panel_create_body_max_h ( 687.5f, 38.25f, 61.0f, 16.0f, 56.0f ), 572 );
    TEST_ASSERT_EQ_INT ( (int) panel_create_body_max_h ( 100.0f, 38.0f, 61.0f, 16.0f, 56.0f ), 56 );
    return 0;
}


/** @brief Tabulka má vlastní strop jen nad 5 pravidel a jen když se tělo se zkrácenou tabulkou vejde. */
static int test_create_rules_capped ( void )
{
    /* do 5 pravidel nikdy */
    TEST_ASSERT_EQ_INT ( panel_create_rules_capped ( 5, 356.0f, 216.0f, 1000.0f ), 0 );
    TEST_ASSERT_EQ_INT ( panel_create_rules_capped ( 1, 0.0f, 216.0f, 1000.0f ), 0 );
    /* 10 pravidel, tělo se zkrácenou tabulkou (356 + 216 = 572) se vejde */
    TEST_ASSERT_EQ_INT ( panel_create_rules_capped ( 10, 356.0f, 216.0f, 572.0f ), 1 );
    /* nevejde: posouvá se celé tělo, tabulka bez stropu (žádné dva posuvníky) */
    TEST_ASSERT_EQ_INT ( panel_create_rules_capped ( 10, 356.0f, 216.0f, 571.0f ), 0 );
    return 0;
}


/** @brief Ustálení: výšky prvních snímků podle posudku (439, 119, 475, 682) okno skryjí, shoda dvou snímků ho ukáže. */
static int test_create_settle_sequence ( void )
{
    st_PANEL_CREATE_SETTLE s;
    panel_create_settle_reset ( &s );
    TEST_ASSERT_EQ_INT ( s.settled, 0 );

    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 439.0f, 4.0f, 0.0f ), 0 );
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 119.0f, 360.0f, 500.0f ), 0 );
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 475.0f, 567.0f, 687.0f ), 0 );
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 682.0f, 567.0f, 687.0f ), 0 );
    /* shoda s minulým měřením: okno ustálené, příští snímek viditelný */
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 682.0f, 567.0f, 687.0f ), 1 );
    TEST_ASSERT_EQ_INT ( s.visible_frames, 0 );
    TEST_ASSERT_EQ_INT ( s.frames, 5 );

    /* viditelné snímky se počítají, ustálení drží i při změně výšky (změna presetu) */
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 682.0f, 567.0f, 687.0f ), 1 );
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 543.0f, 428.0f, 687.0f ), 1 );
    TEST_ASSERT_EQ_INT ( s.visible_frames, 2 );
    TEST_ASSERT_EQ_INT ( s.frames, 5 );

    /* nové otevření */
    panel_create_settle_reset ( &s );
    TEST_ASSERT_EQ_INT ( s.settled, 0 );
    TEST_ASSERT_EQ_INT ( s.visible_frames, 0 );
    TEST_ASSERT_EQ_INT ( s.frames, 0 );
    return 0;
}


/** @brief První měření se nikdy neshoduje (ani s nulovým stavem po resetu); změna o méně než 0,5 px je shoda. */
static int test_create_settle_first_and_tolerance ( void )
{
    st_PANEL_CREATE_SETTLE s;
    panel_create_settle_reset ( &s );
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 0.0f, 0.0f, 0.0f ), 0 );
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 0.4f, 0.0f, 0.3f ), 1 );

    panel_create_settle_reset ( &s );
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 600.0f, 500.0f, 600.0f ), 0 );
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 600.0f, 500.6f, 600.0f ), 0 );
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 600.0f, 500.6f, 600.0f ), 1 );
    return 0;
}


/** @brief Pojistka: kmitající výška nenechá okno skryté déle než PANEL_CREATE_SETTLE_MAX_FRAMES snímků; NULL = ustálené. */
static int test_create_settle_max_frames ( void )
{
    st_PANEL_CREATE_SETTLE s;
    panel_create_settle_reset ( &s );
    for ( int i = 1; i < PANEL_CREATE_SETTLE_MAX_FRAMES; i++ ) {
        TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, ( i & 1 ) ? 100.0f : 200.0f, 50.0f, 300.0f ), 0 );
    }
    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( &s, 300.0f, 50.0f, 300.0f ), 1 );
    TEST_ASSERT_EQ_INT ( s.frames, PANEL_CREATE_SETTLE_MAX_FRAMES );

    TEST_ASSERT_EQ_INT ( panel_create_settle_update ( NULL, 1.0f, 1.0f, 1.0f ), 1 );
    panel_create_settle_reset ( NULL );
    return 0;
}


/** @brief panel_create_init() nuluje stav ustálení (okno se po otevření znovu skryje, dokud se neustálí). */
static int test_create_init_resets_settle ( void )
{
    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    memset ( &data, 0, sizeof ( data ) );
    data.settle.settled = true;
    data.settle.visible_frames = 7;
    panel_create_init ( &data, &cfg );
    TEST_ASSERT_EQ_INT ( data.settle.settled, 0 );
    TEST_ASSERT_EQ_INT ( data.settle.visible_frames, 0 );
    return 0;
}


/* ===================================================================
 *  Quick Disk
 * =================================================================== */


/**
 * @brief Nový Quick Disk: výchozí QDF naformátovaný, přípona a délka podle formátu.
 *
 * Výchozí médium je disketa (".dsk"); po volbě Quick Disk je formát QDF,
 * naformátovaný, přípona ".qdf" a délka 81 936 B. Vytvořený soubor je
 * čistý QDF bez souborů. MZQ dá ".mzq" a 61 454 B, přepnutí zpět na
 * disketu nechá preset beze změny.
 */
static int test_create_qd_qdf_default ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    TEST_ASSERT ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "createqd" ) != NULL, "tmpdir" );

    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );
    const int preset = data.preset_idx;
    TEST_ASSERT_EQ_INT ( data.medium, PANEL_CREATE_MEDIUM_FLOPPY );
    TEST_ASSERT_EQ_STR ( panel_create_extension ( &data ), ".dsk" );

    panel_create_set_medium ( &data, PANEL_CREATE_MEDIUM_QD );
    TEST_ASSERT_EQ_INT ( data.medium, PANEL_CREATE_MEDIUM_QD );
    TEST_ASSERT_EQ_INT ( data.qd_format, QD_FORMAT_QDF );
    TEST_ASSERT_EQ_INT ( data.qd_blank, 0 );
    TEST_ASSERT_EQ_STR ( panel_create_extension ( &data ), ".qdf" );
    TEST_ASSERT_EQ_INT ( (int) panel_create_qd_file_size ( &data ), (int) QD_QDF_FILE_SIZE );
    TEST_ASSERT ( panel_create_qd_blank_note ( &data ) == NULL, "formatted: no note" );

    strncpy ( data.directory, tmpdir, sizeof ( data.directory ) - 1 );
    strncpy ( data.filename, "newqd", sizeof ( data.filename ) - 1 );
    const int ret = panel_create_execute ( &data, MZDISK_TARGET_OK );
    if ( ret != EXIT_SUCCESS ) fprintf ( stderr, "    error_msg: %s\n", data.error_msg );
    TEST_ASSERT_EQ_INT ( ret, EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( data.created, 1 );
    const size_t plen = strlen ( data.created_filepath );
    TEST_ASSERT ( plen > 4 && strcmp ( data.created_filepath + plen - 4, ".qdf" ) == 0, "path has .qdf" );

    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_load ( &doc, data.created_filepath ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( doc.img.format, QD_FORMAT_QDF );
    TEST_ASSERT_EQ_INT ( (int) doc.img.size, (int) QD_QDF_FILE_SIZE );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "formatted QDF is clean" );
    TEST_ASSERT_EQ_INT ( (int) doc.dir.n_entries, 0 );
    mzdsk_qd_doc_free ( &doc );
    remove ( data.created_filepath );

    /* MZQ */
    data.qd_format = QD_FORMAT_MZQ;
    TEST_ASSERT_EQ_STR ( panel_create_extension ( &data ), ".mzq" );
    TEST_ASSERT_EQ_INT ( (int) panel_create_qd_file_size ( &data ), (int) QD_MZQ_FORMATTED_SIZE );
    TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, MZDISK_TARGET_OK ), EXIT_SUCCESS );
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_load ( &doc, data.created_filepath ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( doc.img.format, QD_FORMAT_MZQ );
    TEST_ASSERT_EQ_INT ( (int) doc.img.size, (int) QD_MZQ_FORMATTED_SIZE );
    mzdsk_qd_doc_free ( &doc );
    remove ( data.created_filepath );

    /* zpět na disketu: nastavení diskety zůstalo */
    panel_create_set_medium ( &data, PANEL_CREATE_MEDIUM_FLOPPY );
    TEST_ASSERT_EQ_STR ( panel_create_extension ( &data ), ".dsk" );
    TEST_ASSERT_EQ_INT ( data.preset_idx, preset );
    panel_create_set_medium ( &data, 7 );
    TEST_ASSERT_EQ_INT ( data.medium, PANEL_CREATE_MEDIUM_FLOPPY );

    rmdir ( tmpdir );
    return 0;
}


/**
 * @brief Blank: poznámka "Format this disk before adding files.", obraz bez bloků stejné délky a otevření na Track.
 *
 * Nový Blank QD se po načtení do okna otevře na slotu Track
 * (MZDISK_TAB_BLOCK_MAP), rozhodnutí R-J podle design.md; rám po vytvoření
 * panel nemění.
 */
static int test_create_qd_blank_note ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    TEST_ASSERT ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "createqdb" ) != NULL, "tmpdir" );

    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );
    data.qd_blank = true;
    TEST_ASSERT ( panel_create_qd_blank_note ( &data ) == NULL, "floppy: no note" );
    panel_create_set_medium ( &data, PANEL_CREATE_MEDIUM_QD );
    const char *note = panel_create_qd_blank_note ( &data );
    TEST_ASSERT ( note != NULL, "blank note" );
    TEST_ASSERT_EQ_STR ( note, "Format this disk before adding files." );
    TEST_ASSERT_EQ_INT ( (int) panel_create_qd_file_size ( &data ), (int) QD_QDF_FILE_SIZE );

    strncpy ( data.directory, tmpdir, sizeof ( data.directory ) - 1 );
    strncpy ( data.filename, "blankqd", sizeof ( data.filename ) - 1 );
    TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, MZDISK_TARGET_OK ), EXIT_SUCCESS );
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_load ( &doc, data.created_filepath ), MZDSK_QD_OK );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( &doc ), "blank is not clean" );
    TEST_ASSERT ( doc.findings.n[MZDSK_QD_F_NO_COUNT] > 0, "blank has no block count" );
    TEST_ASSERT_EQ_INT ( (int) doc.img.size, (int) QD_QDF_FILE_SIZE );
    mzdsk_qd_doc_free ( &doc );

    /* otevření v okně: Track (R-J), ne Maintenance ani Directory */
    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, data.created_filepath ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_QD );
    TEST_ASSERT_EQ_INT ( s->active_tab, MZDISK_TAB_BLOCK_MAP );
    mzdisk_session_close_all ( &mgr );
    remove ( data.created_filepath );

    data.qd_blank = false;
    TEST_ASSERT ( panel_create_qd_blank_note ( &data ) == NULL, "formatted: no note" );
    rmdir ( tmpdir );
    return 0;
}


/**
 * @brief Selhání vytvoření Quick Disku nezmění dokument okna ani jeho soubor.
 *
 * Okno má otevřený disk.qdf s jedním souborem. Vytvoření do neexistujícího
 * adresáře selže; přepis téhož disk.qdf s vloženou chybou ve fázi
 * RESCUE_WRITE (před zásahem do cíle) také. Ani jednou se nenastaví
 * `created` (rám pak nic neotevře), session má stejné médium, cestu,
 * revizi a soubory a soubor na disku je bajtově stejný.
 */
static int test_create_qd_failure_keeps_document ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    TEST_ASSERT ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "createqdf" ) != NULL, "tmpdir" );
    char path[TEST_TMP_PATH_MAX + 32];
    snprintf ( path, sizeof ( path ), "%s/disk.qdf", tmpdir );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ) && fx_qd_write ( &doc, path ), "image written" );
    mzdsk_qd_doc_free ( &doc );
    uint32_t size0 = 0;
    uint8_t *orig = fx_qd_read_file ( path, &size0 );
    TEST_ASSERT ( orig != NULL, "read image" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, path ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    TEST_ASSERT ( s && s->media == MZDISK_MEDIA_QD && s->qd, "QD session" );
    char fp0[sizeof ( s->filepath )];
    memcpy ( fp0, s->filepath, sizeof ( fp0 ) );
    const uint32_t rev0 = s->qd->revision;

    st_PANEL_CREATE_DATA data;
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    panel_create_init ( &data, &cfg );
    panel_create_set_medium ( &data, PANEL_CREATE_MEDIUM_QD );

    /* neexistující adresář */
    snprintf ( data.directory, sizeof ( data.directory ), "%s/missing", tmpdir );
    strncpy ( data.filename, "disk", sizeof ( data.filename ) - 1 );
    TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, MZDISK_TARGET_OK ), EXIT_FAILURE );
    TEST_ASSERT_EQ_INT ( data.created, 0 );
    TEST_ASSERT ( data.error_msg[0] != '\0', "error reported" );

    /* přepis otevřeného souboru s chybou před zásahem do cíle */
    snprintf ( data.directory, sizeof ( data.directory ), "%s", tmpdir );
    TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, MZDISK_TARGET_OK ), EXIT_FAILURE );
    TEST_ASSERT_EQ_INT ( data.confirm_overwrite, 1 );
    mzdsk_qd_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE, -1 );
    const int ret = panel_create_execute ( &data, MZDISK_TARGET_OK );
    mzdsk_qd_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    TEST_ASSERT_EQ_INT ( ret, EXIT_FAILURE );
    TEST_ASSERT_EQ_INT ( data.created, 0 );
    TEST_ASSERT ( strstr ( data.error_msg, "Cannot save Quick Disk file" ) != NULL, "save error reported" );

    /* rám otevírá jen při created: dokument okna zůstal */
    TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_QD );
    TEST_ASSERT_EQ_STR ( s->filepath, fp0 );
    TEST_ASSERT_EQ_INT ( (int) s->qd->revision, (int) rev0 );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, 1 );
    TEST_ASSERT ( !s->is_dirty, "window stays clean" );
    uint32_t size1 = 0;
    uint8_t *now = fx_qd_read_file ( path, &size1 );
    TEST_ASSERT ( now != NULL && size1 == size0 && memcmp ( now, orig, size0 ) == 0, "file on disk unchanged" );
    free ( now );
    free ( orig );

    mzdisk_session_close_all ( &mgr );
    remove ( path );
    rmdir ( tmpdir );
    return 0;
}


/**
 * @brief New Disk odmítne soubor otevřený v jiném okně, DSK i Quick Disk (bug 2026-12-16-007).
 *
 * Odmítne hned (bez dotazu na přepis) i po potvrzeném přepisu, když se cíl
 * mezitím otevřel jinde. Soubor zůstane bajtově stejný.
 */
static int test_create_refuses_open_file ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    TEST_ASSERT ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "createopen" ) != NULL, "tmpdir" );

    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    for ( int medium = PANEL_CREATE_MEDIUM_FLOPPY; medium <= PANEL_CREATE_MEDIUM_QD; medium++ ) {
        st_PANEL_CREATE_DATA data;
        panel_create_init ( &data, &cfg );
        panel_create_set_medium ( &data, medium );
        snprintf ( data.directory, sizeof ( data.directory ), "%s", tmpdir );
        /* DSK zapisuje generic_driver úzkou cestou: diakritika jen u Quick Disku (v aplikaci ji řeší i18n_crt_utf8()) */
        snprintf ( data.filename, sizeof ( data.filename ), "%s",
                   medium == PANEL_CREATE_MEDIUM_QD ? "otev\xc5\x99" "en\xc3\xbd" : "open" );
        char path[1200];
        panel_create_target_path ( &data, path, sizeof ( path ) );
        TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, MZDISK_TARGET_OK ), EXIT_SUCCESS );
        TEST_ASSERT_EQ_STR ( data.created_filepath, path );
        uint32_t n0 = 0, n1 = 0;
        uint8_t *before = fx_qd_read_file ( path, &n0 );
        TEST_ASSERT_NOT_NULL ( before );

        /* bez dotazu na přepis */
        data.qd_blank = true;
        data.format_filesystem = false;
        TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, MZDISK_TARGET_OPEN_ELSEWHERE ), EXIT_FAILURE );
        TEST_ASSERT_EQ_STR ( data.error_msg, "The file is open in another window." );
        TEST_ASSERT_EQ_INT ( data.created, 0 );
        TEST_ASSERT_EQ_INT ( data.confirm_overwrite, 0 );

        /* po potvrzení přepisu */
        data.confirm_overwrite = true;
        TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, MZDISK_TARGET_OPEN_ELSEWHERE ), EXIT_FAILURE );
        TEST_ASSERT_EQ_INT ( data.created, 0 );
        TEST_ASSERT_EQ_INT ( data.confirm_overwrite, 0 );

        uint8_t *after = fx_qd_read_file ( path, &n1 );
        TEST_ASSERT ( after && n0 == n1 && memcmp ( before, after, n0 ) == 0, "file unchanged" );
        free ( before );
        free ( after );
        mzdisk_fs_remove ( path );
    }
    rmdir ( tmpdir );
    return 0;
}


/**
 * @brief Druhy neuložených změn okna pro test_create_own_file_unsaved_refused().
 */
enum {
    UNSAVED_DOCUMENT = 0,   /**< Změněný dokument (dirty). */
    UNSAVED_HEXDUMP,        /**< Neuložená editace Hexdumpu, dirty false. */
    UNSAVED_KINDS           /**< Počet druhů. */
};


/**
 * @brief New Disk přes soubor okna s neuloženými změnami cíl odmítne před zápisem (bug 2026-12-17-001).
 *
 * Postup okna Create: kontrola cíle správcem session a panel_create_execute(),
 * bez dotazu na přepis i po jeho potvrzení. Pro disketu i Quick Disk, se
 * změněným dokumentem i s neuloženou editací Hexdumpu. Soubor, dokument,
 * cesta, dirty i editace zůstanou. Bez neuložených změn vytvoření projde
 * jako dřív (nejdřív dotaz na přepis).
 */
static int test_create_own_file_unsaved_refused ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    TEST_ASSERT ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "createown" ) != NULL, "tmpdir" );
    st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    static st_MZDISK_SESSION_MANAGER mgr;

    for ( int medium = PANEL_CREATE_MEDIUM_FLOPPY; medium <= PANEL_CREATE_MEDIUM_QD; medium++ ) {
        for ( int kind = 0; kind < UNSAVED_KINDS; kind++ ) {
            const bool qd = ( medium == PANEL_CREATE_MEDIUM_QD );
            static st_PANEL_CREATE_DATA data;
            panel_create_init ( &data, &cfg );
            panel_create_set_medium ( &data, medium );
            snprintf ( data.directory, sizeof ( data.directory ), "%s", tmpdir );
            snprintf ( data.filename, sizeof ( data.filename ), "own" );
            char path[1200];
            panel_create_target_path ( &data, path, sizeof ( path ) );
            TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, MZDISK_TARGET_OK ), EXIT_SUCCESS );
            uint32_t n0 = 0, n1 = 0;
            uint8_t *before = fx_qd_read_file ( path, &n0 );
            TEST_ASSERT_NOT_NULL ( before );

            mzdisk_session_manager_init ( &mgr );
            st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
            TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, path ), MZDSK_RES_OK );
            char fp[sizeof ( s->filepath )];
            memcpy ( fp, s->filepath, sizeof ( fp ) );
            if ( kind == UNSAVED_DOCUMENT ) {
                if ( qd ) TEST_ASSERT_EQ_INT ( fx_qd_put ( s->qd, "NEW", 100, 5 ), MZDSK_QD_OK );
                s->is_dirty = true;
            } else if ( qd ) {
                TEST_ASSERT ( panel_qd_hex_edit_begin ( &s->qd_hex, s->qd ), "edit" );
                TEST_ASSERT ( panel_qd_hex_edit_set_byte ( &s->qd_hex, 40, (uint8_t) ~s->qd_hex.edit_data[40] ), "byte" );
            } else {
                s->hexdump_data.edit_mode = true;
                s->hexdump_data.edit_dirty = true;
            }

            /* jiný obsah, aby byl přepis na bajtech vidět */
            data.qd_blank = true;
            data.format_filesystem = false;
            /* [0] první Create (bez dotazu), [1] po potvrzeném přepisu */
            for ( int confirmed = 0; confirmed < 2; confirmed++ ) {
                data.confirm_overwrite = ( confirmed != 0 );
                const en_MZDISK_TARGET t = mzdisk_session_check_new_disk ( &mgr, s->id, path );
                TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, t ), EXIT_FAILURE );
                TEST_ASSERT_EQ_INT ( data.created, 0 );
                TEST_ASSERT_EQ_INT ( data.confirm_overwrite, 0 );
                TEST_ASSERT_EQ_STR ( data.error_msg, "The file is open with unsaved changes. Save or discard them first, "
                                                     "or choose another file name." );
                TEST_ASSERT_EQ_INT ( t, MZDISK_TARGET_UNSAVED );
            }
            uint8_t *after = fx_qd_read_file ( path, &n1 );
            TEST_ASSERT ( after && n0 == n1 && memcmp ( before, after, n0 ) == 0, "file unchanged" );
            free ( after );
            TEST_ASSERT_EQ_STR ( s->filepath, fp );
            TEST_ASSERT_EQ_INT ( s->is_dirty, kind == UNSAVED_DOCUMENT );
            if ( qd ) {
                TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, kind == UNSAVED_DOCUMENT ? 1 : 0 );
                TEST_ASSERT_EQ_INT ( panel_qd_hex_edit_dirty ( &s->qd_hex ), kind == UNSAVED_HEXDUMP );
            } else {
                TEST_ASSERT_EQ_INT ( s->hexdump_data.edit_dirty, kind == UNSAVED_HEXDUMP );
            }
            /* jiné jméno v témže adresáři jde */
            snprintf ( data.filename, sizeof ( data.filename ), "other" );
            char other[1200];
            panel_create_target_path ( &data, other, sizeof ( other ) );
            TEST_ASSERT_EQ_INT ( mzdisk_session_check_new_disk ( &mgr, s->id, other ), MZDISK_TARGET_OK );

            /* po zahození změn se vlastní soubor přepíše jako dřív: dotaz, pak zápis */
            s->is_dirty = false;
            if ( qd ) panel_qd_hex_edit_discard ( &s->qd_hex );
            s->hexdump_data.edit_mode = s->hexdump_data.edit_dirty = false;
            snprintf ( data.filename, sizeof ( data.filename ), "own" );
            TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, mzdisk_session_check_new_disk ( &mgr, s->id, path ) ), EXIT_FAILURE );
            TEST_ASSERT_EQ_INT ( data.confirm_overwrite, 1 );
            TEST_ASSERT_EQ_STR ( data.error_msg, "" );
            TEST_ASSERT_EQ_INT ( panel_create_execute ( &data, mzdisk_session_check_new_disk ( &mgr, s->id, path ) ), EXIT_SUCCESS );
            TEST_ASSERT_EQ_INT ( data.created, 1 );
            after = fx_qd_read_file ( path, &n1 );
            TEST_ASSERT ( after && ( n0 != n1 || memcmp ( before, after, n0 ) != 0 ), "file replaced" );
            free ( before );
            free ( after );
            mzdisk_session_close_all ( &mgr );
            mzdisk_fs_remove ( path );
        }
    }
    rmdir ( tmpdir );
    return 0;
}


/* === Spuštění === */

/** @brief Složka New Disk: bez last_create_dir poslední Open, bez obojího náhradní složka dialogů. */
static int test_create_init_directory_fallback ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX], sub[TEST_TMP_PATH_MAX + 8];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "crdir" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    snprintf ( sub, sizeof ( sub ), "%s/open", tmpdir );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_mkdir_p ( sub ), 0 );
    static st_MZDISK_CONFIG cfg;
    static st_PANEL_CREATE_DATA data;
    mzdisk_config_init ( &cfg );
    mzdisk_config_set_dialog_fallback ( tmpdir );
    panel_create_init ( &data, &cfg );
    TEST_ASSERT_EQ_STR ( data.directory, tmpdir );
    snprintf ( cfg.last_open_dir, sizeof ( cfg.last_open_dir ), "%s", sub );
    panel_create_init ( &data, &cfg );
    TEST_ASSERT_EQ_STR ( data.directory, sub );
    snprintf ( cfg.last_create_dir, sizeof ( cfg.last_create_dir ), "%s", tmpdir );
    panel_create_init ( &data, &cfg );
    TEST_ASSERT_EQ_STR ( data.directory, tmpdir );
    mzdisk_config_set_dialog_fallback ( NULL );
    rmdir ( sub );
    rmdir ( tmpdir );
    return 0;
}


int main ( void )
{
    memory_driver_init();
    TEST_INIT();

    RUN_TEST ( test_preset_basic );
    RUN_TEST ( test_preset_cpm_sd );
    RUN_TEST ( test_preset_cpm_hd );
    RUN_TEST ( test_preset_mrs );
    RUN_TEST ( test_preset_lemmings );
    RUN_TEST ( test_preset_custom );
    RUN_TEST ( test_preset_invalid_index );
    RUN_TEST ( test_execute_basic );
    RUN_TEST ( test_execute_cpm_sd );
    RUN_TEST ( test_execute_mrs_save_failure_reports_rescue );
    RUN_TEST ( test_execute_failure_keeps_old_file );
    RUN_TEST ( test_execute_custom_unformatted );
    RUN_TEST ( test_create_add_rule_switches_custom );
    RUN_TEST ( test_create_add_rule_at_max_refused );
    RUN_TEST ( test_create_remove_rule_switches_custom );
    RUN_TEST ( test_create_remove_last_rule_refused );
    RUN_TEST ( test_create_rule_order_switches_custom );
    RUN_TEST ( test_create_rule_order_custom_keeps_map );
    RUN_TEST ( test_create_sides_cpm_keeps_preset );
    RUN_TEST ( test_create_sides_basic_switches_custom );
    RUN_TEST ( test_create_set_tracks_even );
    RUN_TEST ( test_create_set_tracks_keeps_preset );
    RUN_TEST ( test_create_sides_cpm_even_keeps_preset );
    RUN_TEST ( test_create_sides_two_makes_tracks_even );
    RUN_TEST ( test_create_mark_custom );
    RUN_TEST ( test_create_total_bytes );
    RUN_TEST ( test_create_map_apply_switches_custom );
    RUN_TEST ( test_create_window_top_default );
    RUN_TEST ( test_create_window_top_raised );
    RUN_TEST ( test_create_window_top_min );
    RUN_TEST ( test_create_body_max_h );
    RUN_TEST ( test_create_rules_capped );
    RUN_TEST ( test_create_settle_sequence );
    RUN_TEST ( test_create_settle_first_and_tolerance );
    RUN_TEST ( test_create_settle_max_frames );
    RUN_TEST ( test_create_init_resets_settle );
    RUN_TEST ( test_create_qd_qdf_default );
    RUN_TEST ( test_create_qd_blank_note );
    RUN_TEST ( test_create_qd_failure_keeps_document );
    RUN_TEST ( test_create_refuses_open_file );
    RUN_TEST ( test_create_own_file_unsaved_refused );
    RUN_TEST ( test_create_init_directory_fallback );

    TEST_SUMMARY();
}
