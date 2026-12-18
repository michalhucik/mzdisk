/**
 * @file test_panel_info.c
 * @brief Testy modelu Info (panel_info.c): obsazenost ze zdroje Block Map, LAYOUT, DPB, bootstrap, procenta.
 *
 * Disky se vytvářejí v paměti sdíleným přípravkem gui/fx_disk.h. Info se
 * plní z modelu Block Map (panel_map_load() před panel_info_load()), stejně
 * jako v session; testy ověřují, že obsazenost Info odpovídá počtům mapy
 * (rulingy D5 k posudku konceptů v1, zadání d5-info.spec.md
 * a d5-info-states.spec.md).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "test_framework.h"

#include "panels/panel_info.h"
#include "panels/panel_map.h"
#include "panels/panel_boot.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk_tools.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "gui/fx_disk.h"


/** @brief Model mapy (velký, proto statický). */
static st_PANEL_MAP_DATA s_map;

/** @brief Model Info. */
static st_PANEL_INFO_DATA s_info;


/**
 * @brief Spustí tělo testu nad přípravkem a vždy uklidí.
 *
 * @param kind Druh disku.
 * @param body Tělo testu (0 = OK, 1 = selhání).
 * @return Výsledek těla, nebo 1 při chybě přípravy.
 */
static int run_fx ( en_FX_KIND kind, int ( *body ) ( st_FX *fx ) )
{
    static st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    memset ( &s_map, 0, sizeof ( s_map ) );
    memset ( &s_info, 0, sizeof ( s_info ) );
    int rc = 1;
    if ( fx_open ( &fx, kind ) == 0 ) {
        rc = body ( &fx );
    } else {
        printf ( "\n    FAIL: fixture %d\n", (int) kind );
    }
    fx_close ( &fx );
    return rc;
}


/**
 * @brief Načte mapu a Info v pořadí session (mapa před Info).
 *
 * @param fx Přípravek s otevřeným diskem.
 */
static void load_views ( st_FX *fx )
{
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    panel_info_load ( &s_info, &fx->disc, &fx->detect, &s_map );
}


/**
 * @brief Zapíše FSMZ soubor typu OBJ (data jsou nuly) jako fsmz_put v test_panel_map.c.
 *
 * @param fx   Přípravek s FSMZ diskem.
 * @param name Jméno v ASCII (max 16 znaků).
 * @param size Velikost v bajtech (max 8192).
 * @return Výsledek fsmz_write_file().
 */
static en_MZDSK_RES fsmz_put ( st_FX *fx, const char *name, uint16_t size )
{
    static uint8_t buf[8192];
    uint8_t mz_fname[FSMZ_FNAME_LENGTH];
    memset ( mz_fname, FSMZ_FNAME_TERMINATOR, sizeof ( mz_fname ) );
    memcpy ( mz_fname, name, strlen ( name ) );
    return fsmz_write_file ( &fx->disc, 0x01, mz_fname, size, 0x1200, 0x1200, buf, FSMZ_MAX_DIR_ITEMS );
}


/* ===================================================================
 *  FSMZ
 * =================================================================== */


/** @brief Tělo: čerstvý FSMZ: System 48, Used 0, Free 1999, Reserved 1, celek 2048, bez upozornění DINFO. */
static int fsmz_fresh_body ( st_FX *fx )
{
    load_views ( fx );
    TEST_ASSERT ( s_info.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( s_info.fs_type, MZDSK_FS_FSMZ );
    TEST_ASSERT ( s_info.has_usage, "usage" );
    TEST_ASSERT ( !s_info.fs_unreadable, "readable" );
    TEST_ASSERT_EQ_INT ( s_info.usage.system, 48 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.free, 1999 );
    TEST_ASSERT_EQ_INT ( s_info.usage.reserved, 1 );
    TEST_ASSERT_EQ_INT ( s_info.usage.bad, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.total, 2048 );
    TEST_ASSERT_EQ_INT ( (int) s_info.block_size, 256 );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_farea, 48 );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_last_block, 2047 );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_dinfo_used, 48 );
    TEST_ASSERT ( !s_info.fsmz_dinfo_mismatch, "DINFO counter agrees" );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_dir_total, 63 );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_dir_used, 0 );
    TEST_ASSERT_NOT_NULL ( s_info.variant_msgid );
    TEST_ASSERT_EQ_STR ( s_info.variant_msgid, "MZ-BASIC" );
    /* plný FSMZ má boot stopu, po formátu bez platné hlavičky */
    TEST_ASSERT ( s_info.has_boot_card, "boot card" );
    TEST_ASSERT ( !s_info.boot_valid, "no bootstrap after format" );
    TEST_ASSERT ( !s_info.has_mrs_info, "no MRS layout" );
    TEST_ASSERT ( !s_info.has_cpm_dpb, "no DPB" );
    return 0;
}

/** @brief FSMZ po formátu: obsazenost z bitmapy a kategorií Block Map (48 / 0 / 1999 / 1 / 2048). */
static int test_info_fsmz_usage_fresh ( void )
{
    return run_fx ( FX_FSMZ, fsmz_fresh_body );
}


/** @brief Tělo: po zápisu 600 B (3 bloky) Used a Free Info souhlasí s počty mapy (M7). */
static int fsmz_matches_map_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "ONE", 600 ), MZDSK_RES_OK );
    load_views ( fx );
    TEST_ASSERT ( s_info.has_usage, "usage" );
    TEST_ASSERT_EQ_INT ( s_info.usage.used, 3 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used_files, 3 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used_bootstrap, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.free, 1996 );
    /* M7: pod farea žádný Free, takže Free Info = Free mapy */
    TEST_ASSERT_EQ_INT ( s_info.usage.free, s_map.counts[MAP_BLOCK_FREE] );
    TEST_ASSERT_EQ_INT ( s_info.usage.used + s_info.usage.free, 1999 );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_dir_used, 1 );
    TEST_ASSERT ( !s_info.fsmz_dinfo_mismatch, "library keeps the DINFO counter" );
    return 0;
}

/** @brief FSMZ: Used 3 a Free 1996 po zápisu souboru; Free Info == counts[MAP_BLOCK_FREE] mapy. */
static int test_info_fsmz_usage_matches_map ( void )
{
    return run_fx ( FX_FSMZ, fsmz_matches_map_body );
}


/** @brief Tělo: čítač DINFO used mimo bitmapu dá upozornění, Repair ho odstraní. */
static int fsmz_mismatch_body ( st_FX *fx )
{
    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT_EQ_INT ( fsmz_read_dinfo ( &fx->disc, &dinfo ), MZDSK_RES_OK );
    dinfo.used = 509;
    TEST_ASSERT_EQ_INT ( fsmz_write_dinfo ( &fx->disc, &dinfo ), MZDSK_RES_OK );

    load_views ( fx );
    TEST_ASSERT ( s_info.has_usage, "usage" );
    TEST_ASSERT ( s_info.fsmz_dinfo_mismatch, "warning" );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_dinfo_used, 509 );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_bitmap_used, 48 );
    /* obsazenost se z čítače nepočítá */
    TEST_ASSERT_EQ_INT ( s_info.usage.system, 48 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.free, 1999 );

    TEST_ASSERT_EQ_INT ( fsmz_tool_repair_dinfo ( &fx->disc, FSMZ_MAX_DIR_ITEMS ), MZDSK_RES_OK );
    load_views ( fx );
    TEST_ASSERT ( !s_info.fsmz_dinfo_mismatch, "repaired" );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_dinfo_used, 48 );
    return 0;
}

/** @brief FSMZ: DINFO used 509 proti farea + bitům bitmapy 48 = upozornění; po fsmz_tool_repair_dinfo() zmizí. */
static int test_info_fsmz_dinfo_mismatch_warning ( void )
{
    return run_fx ( FX_FSMZ, fsmz_mismatch_body );
}


/** @brief Tělo: obsazený bit bloku `blocks` je Reserved, ale čítač DINFO ho počítá (vzorec repair). */
static int fsmz_blocks_bit_body ( st_FX *fx )
{
    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT_EQ_INT ( fsmz_read_dinfo ( &fx->disc, &dinfo ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dinfo.used, dinfo.farea );
    const int rel = dinfo.blocks - dinfo.farea;
    dinfo.map[rel / 8] |= (uint8_t) ( 1u << ( rel % 8 ) );
    TEST_ASSERT_EQ_INT ( fsmz_write_dinfo ( &fx->disc, &dinfo ), MZDSK_RES_OK );

    /* před opravou: used 48, bitmapa 48 + 1 */
    load_views ( fx );
    TEST_ASSERT ( s_map.fsmz_has_dinfo, "dinfo" );
    TEST_ASSERT_EQ_INT ( s_map.fsmz_bitmap_bits, 1 );
    TEST_ASSERT ( s_info.fsmz_dinfo_mismatch, "warning before repair" );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_dinfo_used, 48 );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_bitmap_used, 49 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.reserved, 1 );

    /* simulovaný Repair: used = farea + počet všech bitů */
    dinfo.used = (uint16_t) ( dinfo.farea + 1 );
    TEST_ASSERT_EQ_INT ( fsmz_write_dinfo ( &fx->disc, &dinfo ), MZDSK_RES_OK );
    load_views ( fx );
    TEST_ASSERT ( !s_info.fsmz_dinfo_mismatch, "no warning after repair" );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_dinfo_used, 49 );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_bitmap_used, 49 );
    TEST_ASSERT_EQ_INT ( s_info.usage.reserved, 1 );
    return 0;
}

/** @brief FSMZ: bit bloku `blocks` se do porovnání s čítačem DINFO počítá jako u repair, ve výpisu zůstane Reserved. */
static int test_info_fsmz_dinfo_blocks_bit ( void )
{
    return run_fx ( FX_FSMZ, fsmz_blocks_bit_body );
}


/* ===================================================================
 *  CP/M
 * =================================================================== */


/** @brief Tělo: CP/M SD: obsazenost z alokační mapy, varianta, řádky DPB s výkladem. */
static int cpm_body ( st_FX *fx )
{
    load_views ( fx );
    TEST_ASSERT ( s_info.has_usage, "usage" );
    TEST_ASSERT_EQ_INT ( s_info.usage.system, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used, 2 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used_dir, 2 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used_files, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.free, 349 );
    TEST_ASSERT_EQ_INT ( s_info.usage.reserved, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.total, 351 );
    TEST_ASSERT_EQ_INT ( (int) s_info.block_size, 2048 );
    TEST_ASSERT_NOT_NULL ( s_info.variant_msgid );
    TEST_ASSERT_EQ_STR ( s_info.variant_msgid, "SD (Lamac)" );
    TEST_ASSERT ( s_info.has_cpm_dpb, "DPB" );
    TEST_ASSERT ( s_info.has_cpm_dir_stats, "dir stats" );
    TEST_ASSERT ( s_info.has_boot_card, "CP/M SD has the FSMZ boot track" );
    /* CP/M LEC: invertovaná jen boot stopa 16x256 */
    for ( int i = 0; i < s_info.rule_count; i++ ) {
        const bool boot = ( s_info.rules[i].sectors == 16 );
        if ( s_info.rules[i].is_inverted != boot ) TEST_FAIL ( "CP/M SD inversion" );
    }

    st_PANEL_INFO_DPB_ROW rows[10];
    TEST_ASSERT_EQ_INT ( panel_info_dpb_rows ( &s_info.cpm_dpb, rows ), 10 );
    static const char *const fields[10] = { "SPT", "BSH", "BLM", "EXM", "DSM", "DRM", "AL0", "AL1", "CKS", "OFF" };
    static const char *const values[10] = { "36", "4", "15", "0", "350", "127", "0xC0", "0x00", "32", "4" };
    static const char *const meanings[10] = {
        "128 B sectors per track", "2048 B per block", "", "", "351 blocks",
        "128 directory entries", "2 directory blocks", "", "", "4 reserved tracks"
    };
    for ( int i = 0; i < 10; i++ ) {
        TEST_ASSERT_EQ_STR ( rows[i].field, fields[i] );
        TEST_ASSERT_EQ_STR ( rows[i].value, values[i] );
        TEST_ASSERT_EQ_STR ( rows[i].meaning, meanings[i] );
    }
    return 0;
}

/** @brief CP/M SD: System 0, Used 2 (adresář), Free 349, celek 351; DPB SPT ... OFF s výkladem. */
static int test_info_cpm_usage_and_dpb ( void )
{
    return run_fx ( FX_CPM_SD, cpm_body );
}


/** @brief Tělo: Sharp P-CP/M80 - varianta, obsazenost 156 bloků a DPB z PCPM.SYS. */
static int pcpm80_body ( st_FX *fx )
{
    load_views ( fx );
    TEST_ASSERT ( s_info.has_usage, "usage" );
    TEST_ASSERT_EQ_INT ( s_info.usage.used_dir, 1 );
    TEST_ASSERT_EQ_INT ( s_info.usage.free, 155 );
    TEST_ASSERT_EQ_INT ( s_info.usage.total, 156 );
    TEST_ASSERT_NOT_NULL ( s_info.variant_msgid );
    TEST_ASSERT_EQ_STR ( s_info.variant_msgid, "P-CP/M80 (Sharp)" );
    TEST_ASSERT ( s_info.has_boot_card, "P-CP/M80 has the FSMZ boot track" );

    st_PANEL_INFO_DPB_ROW rows[10];
    TEST_ASSERT_EQ_INT ( panel_info_dpb_rows ( &s_info.cpm_dpb, rows ), 10 );
    static const char *const values[10] = { "32", "4", "15", "1", "155", "63", "0x80", "0x00", "16", "1" };
    for ( int i = 0; i < 10; i++ ) TEST_ASSERT_EQ_STR ( rows[i].value, values[i] );
    return 0;
}

/** @brief P-CP/M80: varianta "P-CP/M80 (Sharp)", 156 bloků, DPB 20 00 04 0F 01 9B 00 3F 00 80 00 10 00 01 00. */
static int test_info_pcpm80 ( void )
{
    return run_fx ( FX_PCPM80, pcpm80_body );
}


/** @brief Tělo: Sharp P-CP/M80 10x512 - varianta, obsazenost 192 bloků (adresář 2) a DPB z PCPM.SYS sds400. */
static int pcpm80_10_body ( st_FX *fx )
{
    load_views ( fx );
    TEST_ASSERT ( s_info.has_usage, "usage" );
    TEST_ASSERT_EQ_INT ( s_info.usage.used_dir, 2 );
    TEST_ASSERT_EQ_INT ( s_info.usage.free, 190 );
    TEST_ASSERT_EQ_INT ( s_info.usage.total, 192 );
    TEST_ASSERT_NOT_NULL ( s_info.variant_msgid );
    TEST_ASSERT_EQ_STR ( s_info.variant_msgid, "P-CP/M80 10x512 (Sharp)" );
    /* data na médiu invertovaná na všech stopách (bug 2026-12-14-006) */
    TEST_ASSERT ( s_info.rule_count >= 2, "rules" );
    for ( int i = 0; i < s_info.rule_count; i++ ) {
        if ( !s_info.rules[i].is_inverted ) TEST_FAIL ( "rule not inverted" );
    }
    TEST_ASSERT ( s_info.has_boot_card, "P-CP/M80 10x512 has the FSMZ boot track" );

    st_PANEL_INFO_DPB_ROW rows[10];
    TEST_ASSERT_EQ_INT ( panel_info_dpb_rows ( &s_info.cpm_dpb, rows ), 10 );
    static const char *const values[10] = { "80", "4", "15", "1", "191", "127", "0xC0", "0x00", "32", "1" };
    for ( int i = 0; i < 10; i++ ) TEST_ASSERT_EQ_STR ( rows[i].value, values[i] );
    return 0;
}

/** @brief P-CP/M80 10x512: varianta "P-CP/M80 10x512 (Sharp)", 192 bloků, DPB 50 00 04 0F 01 BF 00 7F 00 C0 00 20 00 01 00. */
static int test_info_pcpm80_10 ( void )
{
    return run_fx ( FX_PCPM80_10, pcpm80_10_body );
}


/* ===================================================================
 *  MRS
 * =================================================================== */


/** @brief Tělo: MRS: System 36, Used 9 (FAT 2 + adresář 7), Free 1395, celek 1440, LAYOUT. */
static int mrs_body ( st_FX *fx )
{
    load_views ( fx );
    TEST_ASSERT ( s_info.has_usage, "usage" );
    TEST_ASSERT_EQ_INT ( s_info.usage.system, 36 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used, 9 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used_meta, 2 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used_dir, 7 );
    TEST_ASSERT_EQ_INT ( s_info.usage.used_files, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.free, 1395 );
    TEST_ASSERT_EQ_INT ( s_info.usage.bad, 0 );
    TEST_ASSERT_EQ_INT ( s_info.usage.total, 1440 );
    TEST_ASSERT_EQ_INT ( (int) s_info.block_size, 512 );
    TEST_ASSERT ( s_info.variant_msgid == NULL, "MRS has no variant" );
    /* MRS: invertovaný celý disk včetně systémových stop (bug 2026-12-14-006) */
    for ( int i = 0; i < s_info.rule_count; i++ ) {
        if ( !s_info.rules[i].is_inverted ) TEST_FAIL ( "MRS rule not inverted" );
    }

    TEST_ASSERT ( s_info.has_mrs_info, "layout" );
    TEST_ASSERT_EQ_INT ( s_info.mrs_fat_first, 36 );
    TEST_ASSERT_EQ_INT ( s_info.mrs_fat_last, 38 );
    TEST_ASSERT_EQ_INT ( s_info.mrs_dir_first, 39 );
    TEST_ASSERT_EQ_INT ( s_info.mrs_dir_last, 44 );
    TEST_ASSERT_EQ_INT ( s_info.mrs_data_first, 45 );
    TEST_ASSERT_EQ_INT ( s_info.mrs_data_last, 1439 );
    TEST_ASSERT_EQ_INT ( s_info.mrs_files_used, 0 );
    TEST_ASSERT_EQ_INT ( s_info.mrs_files_total, fx->detect.mrs_config.max_files );
    TEST_ASSERT_EQ_INT ( s_info.mrs_files_usable, fx->detect.mrs_config.usable_files );
    return 0;
}

/** @brief MRS: obsazenost z FAT (36 / 9 / 1395 / 1440) a LAYOUT jako rozsahy bloků. */
static int test_info_mrs_usage ( void )
{
    return run_fx ( FX_MRS, mrs_body );
}


/** @brief Tělo: MRS na 134 stopách: celek bez bloků mimo obraz, data končí blokem 1205. */
static int mrs_short_body ( st_FX *fx )
{
    load_views ( fx );
    TEST_ASSERT ( s_info.has_usage, "usage" );
    TEST_ASSERT_EQ_INT ( s_info.usage.total, 1206 );
    TEST_ASSERT_EQ_INT ( s_info.mrs_data_last, 1205 );
    return 0;
}

/** @brief MRS 134 stop: celek 1206 (bez Not on disk), mrs_data_last 1205. */
static int test_info_mrs_short_total ( void )
{
    return run_fx ( FX_MRS_SHORT, mrs_short_body );
}


/* ===================================================================
 *  Boot only, bez FS, bez mapy
 * =================================================================== */


/** @brief Tělo: Boot only: bez obsazenosti, karta bootstrapu; po zápisu IPLPRO typ Mini. */
static int boot_only_body ( st_FX *fx )
{
    load_views ( fx );
    TEST_ASSERT_EQ_INT ( s_info.fs_type, MZDSK_FS_BOOT_ONLY );
    TEST_ASSERT ( !s_info.has_usage, "no usage" );
    TEST_ASSERT ( !s_info.fs_unreadable, "nothing to read" );
    TEST_ASSERT ( s_info.has_boot_card, "boot card" );
    TEST_ASSERT ( !s_info.boot_valid, "invalid header" );
    TEST_ASSERT ( !s_info.boot_unreadable, "readable" );
    TEST_ASSERT ( s_info.variant_msgid == NULL, "no variant" );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_farea, 0 );
    TEST_ASSERT_EQ_INT ( s_info.fsmz_last_block, 0 );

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
    TEST_ASSERT_EQ_INT ( fs_mz_write_iplpro ( &fx->disc, &ipl ), MZDSK_RES_OK );

    load_views ( fx );
    TEST_ASSERT ( s_info.boot_valid, "valid header" );
    TEST_ASSERT_NOT_NULL ( s_info.boot_type_msgid );
    TEST_ASSERT_EQ_STR ( s_info.boot_type_msgid, "Mini" );
    TEST_ASSERT_EQ_INT ( s_info.boot_blocks, 2 );
    TEST_ASSERT_EQ_INT ( s_info.boot_size_bytes, 512 );
    TEST_ASSERT_EQ_INT ( s_info.boot_start_block, 1 );
    TEST_ASSERT_EQ_STR ( s_info.boot_name, "BOOT" );
    TEST_ASSERT ( !s_info.has_usage, "still no usage" );
    return 0;
}

/** @brief Boot only: !has_usage, karta bootstrapu bez platné hlavičky; IPLPRO od bloku 1 = "Mini". */
static int test_info_boot_only_no_stats ( void )
{
    return run_fx ( FX_BOOT_ONLY, boot_only_body );
}


/**
 * @brief Tělo M1: bootstrap od bloku 20 a libovolný blok 15 (DINFO `blocks` 10) mimo FS FSMZ.
 *
 * Blok 15 boot stopy CP/M, MRS a Boot only není DINFO; Boot Sector i Info
 * ho proto nesmí brát v úvahu a oba musí ukázat stejný typ "Normal" (ne
 * "Over FSMZ"). Boot Sector na takovém disku nemá DINFO ani kartu DINFO.
 */
static int boot_type_agrees_body ( st_FX *fx )
{
    st_FSMZ_IPLPRO_BLOCK ipl;
    memset ( &ipl, 0, sizeof ( ipl ) );
    ipl.ftype = 0x03;
    memcpy ( ipl.iplpro, "IPLPRO", 6 );
    memset ( ipl.fname, FSMZ_FNAME_TERMINATOR, sizeof ( ipl.fname ) );
    memcpy ( ipl.fname, "HIGH", 4 );
    ipl.fsize = 512;
    ipl.fstrt = 0x1200;
    ipl.fexec = 0x1200;
    ipl.block = 20;
    TEST_ASSERT_EQ_INT ( fs_mz_write_iplpro ( &fx->disc, &ipl ), MZDSK_RES_OK );

    /* libovolný obsah bloku 15: kdyby se četl jako DINFO, blok 20 > blocks 10 = "Over FSMZ" */
    st_FSMZ_DINFO_BLOCK junk;
    memset ( &junk, 0, sizeof ( junk ) );
    junk.farea = 0x30;
    junk.used = 5;
    junk.blocks = 10;
    TEST_ASSERT_EQ_INT ( fsmz_write_dinfo ( &fx->disc, &junk ), MZDSK_RES_OK );

    st_MZDSK_DETECT_RESULT detect;
    mzdsk_detect_filesystem ( &fx->disc, &detect );
    TEST_ASSERT_EQ_INT ( detect.type, fx->detect.type );

    load_views ( fx );
    static st_PANEL_BOOT_DATA boot;
    memset ( &boot, 0, sizeof ( boot ) );
    panel_boot_load ( &boot, &fx->disc, &detect );

    TEST_ASSERT ( s_info.boot_valid && boot.iplpro_valid, "valid header in both panels" );
    TEST_ASSERT_NOT_NULL ( s_info.boot_type_msgid );
    TEST_ASSERT_NOT_NULL ( boot.boot_type_msgid );
    TEST_ASSERT_EQ_STR ( s_info.boot_type_msgid, "Normal" );
    TEST_ASSERT_EQ_STR ( boot.boot_type_msgid, s_info.boot_type_msgid );
    TEST_ASSERT ( !boot.has_dinfo, "no DINFO outside FSMZ" );
    /* jméno a rozsah ze sdíleného čtení */
    TEST_ASSERT_EQ_STR ( boot.name, "HIGH" );
    TEST_ASSERT_EQ_STR ( s_info.boot_name, "HIGH" );
    TEST_ASSERT_EQ_INT ( boot.block_count, 2 );
    TEST_ASSERT_EQ_INT ( boot.block_end, 21 );
    TEST_ASSERT_EQ_INT ( s_info.boot_blocks, 2 );
    return 0;
}

/** @brief M1 final review: Boot Sector a Info dávají stejný typ bootstrapu na CP/M a Boot only (DINFO jen na FSMZ). */
static int test_info_boot_type_agrees_with_boot_panel ( void )
{
    TEST_ASSERT_EQ_INT ( run_fx ( FX_CPM_SD, boot_type_agrees_body ), 0 );
    TEST_ASSERT_EQ_INT ( run_fx ( FX_BOOT_ONLY, boot_type_agrees_body ), 0 );
    return 0;
}


/** @brief Tělo: disk bez FS: jen geometrie, bez karty bootstrapu. */
static int no_fs_body ( st_FX *fx )
{
    load_views ( fx );
    TEST_ASSERT ( s_info.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( s_info.fs_type, MZDSK_FS_UNKNOWN );
    TEST_ASSERT ( !s_info.has_usage, "no usage" );
    TEST_ASSERT ( !s_info.fs_unreadable, "no FS to read" );
    TEST_ASSERT ( !s_info.has_boot_card, "no boot track" );
    TEST_ASSERT_EQ_INT ( s_info.rule_count, 1 );
    TEST_ASSERT_EQ_INT ( s_info.rules[0].count_tracks, 160 );
    TEST_ASSERT_EQ_INT ( s_info.rules[0].sectors, 9 );
    TEST_ASSERT_EQ_INT ( s_info.rules[0].sector_size, 512 );
    TEST_ASSERT ( !s_info.rules[0].is_inverted, "normal" );
    TEST_ASSERT_EQ_INT ( (int) s_info.total_size_bytes, 160 * 9 * 512 );
    return 0;
}

/** @brief Disk bez rozpoznaného FS: UNKNOWN, bez obsazenosti a bez karty bootstrapu, jedno pravidlo 160 stop. */
static int test_info_no_fs_geometry_only ( void )
{
    return run_fx ( FX_NO_FS, no_fs_body );
}


/** @brief Tělo: bez modelu mapy (NULL) Info obsazenost nemá a nehlásí nečitelný FS. */
static int no_map_body ( st_FX *fx )
{
    panel_info_load ( &s_info, &fx->disc, &fx->detect, NULL );
    TEST_ASSERT ( s_info.is_loaded, "loaded" );
    TEST_ASSERT ( !s_info.has_usage, "no usage without map" );
    TEST_ASSERT ( !s_info.fs_unreadable, "not attempted" );
    TEST_ASSERT_EQ_STR ( s_info.variant_msgid, "MZ-BASIC" );
    return 0;
}

/** @brief panel_info_load() s map == NULL: has_usage false, ostatní karty se plní. */
static int test_info_without_map ( void )
{
    return run_fx ( FX_FSMZ, no_map_body );
}


/** @brief Tělo: rozpoznaný FS, jehož mapa se nenačetla: fs_unreadable. */
static int unreadable_body ( st_FX *fx )
{
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    s_map.is_loaded = false;    /* jako po chybě čtení alokační mapy */
    panel_info_load ( &s_info, &fx->disc, &fx->detect, &s_map );
    TEST_ASSERT ( !s_info.has_usage, "no usage" );
    TEST_ASSERT ( s_info.fs_unreadable, "Not readable." );
    return 0;
}

/** @brief CP/M s nenačtenou mapou: fs_unreadable (karta FILESYSTEM ukáže "Not readable."). */
static int test_info_fs_unreadable ( void )
{
    return run_fx ( FX_CPM_SD, unreadable_body );
}


/* ===================================================================
 *  Procenta pruhu
 * =================================================================== */


/** @brief panel_info_percents(): metoda největšího zbytku, součet 100, součet 0 = nuly. */
static int test_info_percents_largest_remainder ( void )
{
    int pct[4];

    const int a[4] = { 48, 1509, 490, 1 };
    panel_info_percents ( a, 4, pct );
    TEST_ASSERT_EQ_INT ( pct[0], 2 );
    TEST_ASSERT_EQ_INT ( pct[1], 74 );
    TEST_ASSERT_EQ_INT ( pct[2], 24 );
    TEST_ASSERT_EQ_INT ( pct[3], 0 );

    const int b[3] = { 36, 880, 524 };
    panel_info_percents ( b, 3, pct );
    TEST_ASSERT_EQ_INT ( pct[0], 3 );
    TEST_ASSERT_EQ_INT ( pct[1], 61 );
    TEST_ASSERT_EQ_INT ( pct[2], 36 );

    const int c[2] = { 215, 136 };
    panel_info_percents ( c, 2, pct );
    TEST_ASSERT_EQ_INT ( pct[0], 61 );
    TEST_ASSERT_EQ_INT ( pct[1], 39 );

    const int d[2] = { 0, 0 };
    pct[0] = pct[1] = 7;
    panel_info_percents ( d, 2, pct );
    TEST_ASSERT_EQ_INT ( pct[0], 0 );
    TEST_ASSERT_EQ_INT ( pct[1], 0 );
    return 0;
}


/* ===================================================================
 *  Popisky karet, řádky obsazenosti, LAYOUT, DIRECTORY SLOTS (úkol 2)
 * =================================================================== */


/**
 * @brief Zjistí, zda pole popisků obsahuje daný text.
 *
 * @param labels Popisky.
 * @param n      Počet popisků.
 * @param text   Hledaný text.
 * @return true = popisek je v poli.
 */
static bool has_label ( const char *const *labels, int n, const char *text )
{
    for ( int i = 0; i < n; i++ ) {
        if ( labels[i] && strcmp ( labels[i], text ) == 0 ) return true;
    }
    return false;
}


/** @brief Tělo: FSMZ: FILESYSTEM System, Used, Free, Reserved, File area, Directory (bez Bad); GEOMETRY bez DSK format. */
static int labels_fsmz_body ( st_FX *fx )
{
    load_views ( fx );
    const char *l[PANEL_INFO_MAX_CARD_LABELS];
    const int n = panel_info_card_labels ( &s_info, PANEL_INFO_CARD_FILESYSTEM, l, PANEL_INFO_MAX_CARD_LABELS );
    TEST_ASSERT_EQ_INT ( n, 6 );
    static const char *const want[6] = { "System area", "Used", "Free", "Reserved", "File area", "Directory" };
    for ( int i = 0; i < 6; i++ ) TEST_ASSERT_EQ_STR ( l[i], want[i] );
    TEST_ASSERT ( !has_label ( l, n, "Bad" ), "no Bad on FSMZ" );

    const int g = panel_info_card_labels ( &s_info, PANEL_INFO_CARD_GEOMETRY, l, PANEL_INFO_MAX_CARD_LABELS );
    TEST_ASSERT_EQ_INT ( g, 3 );
    TEST_ASSERT_EQ_STR ( l[0], "Total tracks" );
    TEST_ASSERT_EQ_STR ( l[1], "Sides" );
    TEST_ASSERT_EQ_STR ( l[2], "Total size" );
    TEST_ASSERT ( !has_label ( l, g, "DSK format" ), "no DSK format" );

    /* kapacita výstupu se dodrží */
    TEST_ASSERT_EQ_INT ( panel_info_card_labels ( &s_info, PANEL_INFO_CARD_FILESYSTEM, l, 2 ), 2 );
    TEST_ASSERT_EQ_INT ( panel_info_card_labels ( NULL, PANEL_INFO_CARD_FILESYSTEM, l, 16 ), 0 );
    return 0;
}

/** @brief Tělo: MRS: Bad jen při usage.bad > 0; LAYOUT FAT, Directory, Data area. */
static int labels_mrs_body ( st_FX *fx )
{
    load_views ( fx );
    const char *l[PANEL_INFO_MAX_CARD_LABELS];
    int n = panel_info_card_labels ( &s_info, PANEL_INFO_CARD_FILESYSTEM, l, PANEL_INFO_MAX_CARD_LABELS );
    TEST_ASSERT_EQ_INT ( n, 6 );
    static const char *const want[6] = { "System area", "Used", "Free", "FAT", "Directory", "Data area" };
    for ( int i = 0; i < 6; i++ ) TEST_ASSERT_EQ_STR ( l[i], want[i] );
    TEST_ASSERT ( !has_label ( l, n, "Bad" ), "no Bad without bad blocks" );
    TEST_ASSERT ( !has_label ( l, n, "Reserved" ), "no Reserved on MRS" );

    s_info.usage.bad = 3;
    n = panel_info_card_labels ( &s_info, PANEL_INFO_CARD_FILESYSTEM, l, PANEL_INFO_MAX_CARD_LABELS );
    TEST_ASSERT_EQ_INT ( n, 7 );
    TEST_ASSERT_EQ_STR ( l[3], "Bad" );
    return 0;
}

/** @brief Tělo: CP/M: Used, Free a 10 polí DPB SPT ... OFF; GEOMETRY tři řádky. */
static int labels_cpm_body ( st_FX *fx )
{
    load_views ( fx );
    const char *l[PANEL_INFO_MAX_CARD_LABELS];
    const int n = panel_info_card_labels ( &s_info, PANEL_INFO_CARD_FILESYSTEM, l, PANEL_INFO_MAX_CARD_LABELS );
    TEST_ASSERT_EQ_INT ( n, 12 );
    TEST_ASSERT_EQ_STR ( l[0], "Used" );
    TEST_ASSERT_EQ_STR ( l[1], "Free" );
    static const char *const fields[10] = { "SPT", "BSH", "BLM", "EXM", "DSM", "DRM", "AL0", "AL1", "CKS", "OFF" };
    for ( int i = 0; i < 10; i++ ) TEST_ASSERT_EQ_STR ( l[2 + i], fields[i] );
    TEST_ASSERT ( !has_label ( l, n, "System area" ), "CP/M has no System area row" );
    TEST_ASSERT_EQ_INT ( panel_info_card_labels ( &s_info, PANEL_INFO_CARD_GEOMETRY, l, PANEL_INFO_MAX_CARD_LABELS ), 3 );

    /* nečitelný FS: karta ukáže jen "Not readable." */
    s_info.has_usage = false;
    s_info.fs_unreadable = true;
    TEST_ASSERT_EQ_INT ( panel_info_card_labels ( &s_info, PANEL_INFO_CARD_FILESYSTEM, l, PANEL_INFO_MAX_CARD_LABELS ), 0 );
    return 0;
}

/** @brief Tělo: Boot only a disk bez FS nemají popisky FILESYSTEM, GEOMETRY ano. */
static int labels_no_fs_body ( st_FX *fx )
{
    load_views ( fx );
    const char *l[PANEL_INFO_MAX_CARD_LABELS];
    TEST_ASSERT_EQ_INT ( panel_info_card_labels ( &s_info, PANEL_INFO_CARD_FILESYSTEM, l, PANEL_INFO_MAX_CARD_LABELS ), 0 );
    TEST_ASSERT_EQ_INT ( panel_info_card_labels ( &s_info, PANEL_INFO_CARD_GEOMETRY, l, PANEL_INFO_MAX_CARD_LABELS ), 3 );
    return 0;
}

/** @brief panel_info_card_labels(): FSMZ, MRS (Bad jen při > 0), CP/M (10 polí DPB), Boot only a bez FS; GEOMETRY bez "DSK format". */
static int test_info_card_labels ( void )
{
    if ( run_fx ( FX_FSMZ, labels_fsmz_body ) ) return 1;
    if ( run_fx ( FX_MRS, labels_mrs_body ) ) return 1;
    if ( run_fx ( FX_CPM_SD, labels_cpm_body ) ) return 1;
    if ( run_fx ( FX_BOOT_ONLY, labels_no_fs_body ) ) return 1;
    return run_fx ( FX_NO_FS, labels_no_fs_body );
}


/** @brief Tělo: FSMZ řádky obsazenosti: šrafa System a Reserved, bubliny s čísly, procenta se součtem 100. */
static int usage_rows_fsmz_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "ONE", 600 ), MZDSK_RES_OK );
    load_views ( fx );
    st_PANEL_INFO_USAGE_ROW r[PANEL_INFO_MAX_USAGE_ROWS];
    TEST_ASSERT_EQ_INT ( panel_info_usage_rows ( &s_info, r ), 4 );
    TEST_ASSERT_EQ_STR ( r[0].label, "System area" );
    TEST_ASSERT_EQ_INT ( r[0].blocks, 48 );
    TEST_ASSERT_EQ_INT ( (int) r[0].bytes, 48 * 256 );
    TEST_ASSERT_EQ_INT ( r[0].swatch, PANEL_INFO_SWATCH_HATCH );
    TEST_ASSERT_EQ_STR ( r[0].tip, "Blocks 0-47: boot header, DINFO, directory and unused space below the file area." );
    TEST_ASSERT_EQ_STR ( r[1].label, "Used" );
    TEST_ASSERT_EQ_INT ( r[1].blocks, 3 );
    TEST_ASSERT_EQ_INT ( r[1].swatch, PANEL_INFO_SWATCH_USED );
    TEST_ASSERT_EQ_STR ( r[1].tip, "Files 3, bootstrap 0" );
    TEST_ASSERT_EQ_STR ( r[2].label, "Free" );
    TEST_ASSERT_EQ_INT ( r[2].blocks, 1996 );
    TEST_ASSERT_EQ_INT ( r[2].swatch, PANEL_INFO_SWATCH_FREE );
    TEST_ASSERT_EQ_STR ( r[2].tip, "" );
    TEST_ASSERT ( !r[2].help_icon, "Free has no help icon" );
    TEST_ASSERT_EQ_STR ( r[3].label, "Reserved" );
    TEST_ASSERT_EQ_INT ( r[3].blocks, 1 );
    TEST_ASSERT_EQ_INT ( r[3].swatch, PANEL_INFO_SWATCH_HATCH );
    TEST_ASSERT ( r[3].help_icon, "Reserved has the help icon" );
    TEST_ASSERT_EQ_STR ( r[3].tip, "Block 2047 lies outside the file area. The disk BASIC does not use it." );
    TEST_ASSERT_EQ_INT ( r[0].pct + r[1].pct + r[2].pct + r[3].pct, 100 );
    return 0;
}

/** @brief Tělo: MRS řádky: System, Used (bublina FAT, adresář, soubory), Free; Bad až při bad > 0. */
static int usage_rows_mrs_body ( st_FX *fx )
{
    load_views ( fx );
    st_PANEL_INFO_USAGE_ROW r[PANEL_INFO_MAX_USAGE_ROWS];
    TEST_ASSERT_EQ_INT ( panel_info_usage_rows ( &s_info, r ), 3 );
    TEST_ASSERT_EQ_STR ( r[0].label, "System area" );
    TEST_ASSERT_EQ_INT ( r[0].blocks, 36 );
    TEST_ASSERT_EQ_STR ( r[1].tip, "FAT 2, directory 7, files 0" );
    TEST_ASSERT_EQ_INT ( r[0].pct + r[1].pct + r[2].pct, 100 );
    /* 36 / 9 / 1395: 2,5 % + 0,625 % + 96,875 % -> největší zbytky dostanou Free a Used */
    TEST_ASSERT_EQ_INT ( r[0].pct, 2 );

    s_info.usage.bad = 5;
    TEST_ASSERT_EQ_INT ( panel_info_usage_rows ( &s_info, r ), 4 );
    TEST_ASSERT_EQ_STR ( r[3].label, "Bad" );
    TEST_ASSERT_EQ_INT ( r[3].swatch, PANEL_INFO_SWATCH_BAD );
    TEST_ASSERT_EQ_INT ( (int) r[3].bytes, 5 * 512 );

    st_PANEL_INFO_LAYOUT_ROW lr[PANEL_INFO_MAX_LAYOUT_ROWS];
    TEST_ASSERT_EQ_INT ( panel_info_layout_rows ( &s_info, lr ), 3 );
    TEST_ASSERT_EQ_STR ( lr[0].label, "FAT" );
    TEST_ASSERT_EQ_INT ( lr[0].first, 36 );
    TEST_ASSERT_EQ_INT ( lr[0].last, 38 );
    TEST_ASSERT_EQ_STR ( lr[0].tip, "The original MRS driver marks the third FAT block as a directory block. "
                                    "The Block Map therefore shows 2 FAT and 7 directory blocks." );
    TEST_ASSERT_EQ_STR ( lr[1].label, "Directory" );
    TEST_ASSERT_EQ_INT ( lr[1].first, 39 );
    TEST_ASSERT_EQ_INT ( lr[1].last, 44 );
    TEST_ASSERT_EQ_STR ( lr[1].tip, "" );
    TEST_ASSERT_EQ_STR ( lr[2].label, "Data area" );
    TEST_ASSERT_EQ_INT ( lr[2].first, 45 );
    TEST_ASSERT_EQ_INT ( lr[2].last, 1439 );

    st_PANEL_INFO_SLOT_PAIR sp[PANEL_INFO_MAX_SLOT_PAIRS];
    TEST_ASSERT_EQ_INT ( panel_info_slot_pairs ( &s_info, sp ), 3 );
    TEST_ASSERT_EQ_STR ( sp[0].label, "Used" );
    TEST_ASSERT_EQ_STR ( sp[1].label, "Usable" );
    TEST_ASSERT_EQ_STR ( sp[2].label, "Total" );
    TEST_ASSERT_EQ_INT ( sp[2].value, fx->detect.mrs_config.max_files );
    return 0;
}

/** @brief Tělo: CP/M: Used a Free bez System, LAYOUT nemá, sloty Used, Free, Blocked (bublina), Total. */
static int usage_rows_cpm_body ( st_FX *fx )
{
    load_views ( fx );
    st_PANEL_INFO_USAGE_ROW r[PANEL_INFO_MAX_USAGE_ROWS];
    TEST_ASSERT_EQ_INT ( panel_info_usage_rows ( &s_info, r ), 2 );
    TEST_ASSERT_EQ_STR ( r[0].label, "Used" );
    TEST_ASSERT_EQ_INT ( r[0].blocks, 2 );
    TEST_ASSERT_EQ_INT ( (int) r[0].bytes, 2 * 2048 );
    TEST_ASSERT_EQ_STR ( r[0].tip, "Directory 2, files 0" );
    TEST_ASSERT_EQ_STR ( r[1].label, "Free" );
    TEST_ASSERT_EQ_INT ( r[0].pct + r[1].pct, 100 );

    st_PANEL_INFO_LAYOUT_ROW lr[PANEL_INFO_MAX_LAYOUT_ROWS];
    TEST_ASSERT_EQ_INT ( panel_info_layout_rows ( &s_info, lr ), 0 );

    st_PANEL_INFO_SLOT_PAIR sp[PANEL_INFO_MAX_SLOT_PAIRS];
    TEST_ASSERT_EQ_INT ( panel_info_slot_pairs ( &s_info, sp ), 4 );
    TEST_ASSERT_EQ_STR ( sp[2].label, "Blocked" );
    TEST_ASSERT_NOT_NULL ( sp[2].tip );
    TEST_ASSERT_EQ_STR ( sp[3].label, "Total" );
    TEST_ASSERT_EQ_INT ( sp[3].value, 128 );
    TEST_ASSERT_EQ_INT ( sp[0].value + sp[1].value + sp[2].value, sp[3].value );
    return 0;
}

/** @brief Tělo: FSMZ LAYOUT File area 48-2046, Directory 16-23; sloty Used 1, Free 62, Total 63. */
static int layout_fsmz_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "ONE", 600 ), MZDSK_RES_OK );
    load_views ( fx );
    st_PANEL_INFO_LAYOUT_ROW lr[PANEL_INFO_MAX_LAYOUT_ROWS];
    TEST_ASSERT_EQ_INT ( panel_info_layout_rows ( &s_info, lr ), 2 );
    TEST_ASSERT_EQ_STR ( lr[0].label, "File area" );
    TEST_ASSERT_EQ_INT ( lr[0].first, 48 );
    TEST_ASSERT_EQ_INT ( lr[0].last, 2046 );
    TEST_ASSERT_EQ_STR ( lr[1].label, "Directory" );
    TEST_ASSERT_EQ_INT ( lr[1].first, 16 );
    TEST_ASSERT_EQ_INT ( lr[1].last, 23 );

    st_PANEL_INFO_SLOT_PAIR sp[PANEL_INFO_MAX_SLOT_PAIRS];
    TEST_ASSERT_EQ_INT ( panel_info_slot_pairs ( &s_info, sp ), 3 );
    TEST_ASSERT_EQ_STR ( sp[0].label, "Used" );
    TEST_ASSERT_EQ_INT ( sp[0].value, 1 );
    TEST_ASSERT_EQ_STR ( sp[1].label, "Free" );
    TEST_ASSERT_EQ_INT ( sp[1].value, 62 );
    TEST_ASSERT_EQ_STR ( sp[2].label, "Total" );
    TEST_ASSERT_EQ_INT ( sp[2].value, 63 );
    TEST_ASSERT ( sp[0].tip == NULL, "no tip" );
    return 0;
}

/** @brief Tělo: Boot only nemá řádky obsazenosti, LAYOUT ani sloty. */
static int rows_boot_only_body ( st_FX *fx )
{
    load_views ( fx );
    st_PANEL_INFO_USAGE_ROW r[PANEL_INFO_MAX_USAGE_ROWS];
    st_PANEL_INFO_LAYOUT_ROW lr[PANEL_INFO_MAX_LAYOUT_ROWS];
    st_PANEL_INFO_SLOT_PAIR sp[PANEL_INFO_MAX_SLOT_PAIRS];
    TEST_ASSERT_EQ_INT ( panel_info_usage_rows ( &s_info, r ), 0 );
    TEST_ASSERT_EQ_INT ( panel_info_layout_rows ( &s_info, lr ), 0 );
    TEST_ASSERT_EQ_INT ( panel_info_slot_pairs ( &s_info, sp ), 0 );
    return 0;
}

/**
 * @brief Tělo V04: řádek "System area" v Info je jiná veličina než kategorie "System" v Block Map.
 *
 * FSMZ: Info počítá celou oblast pod souborovou oblastí (bloky 0 .. farea-1),
 * Block Map ji dělí na kategorie System, Metadata (DINFO), Directory
 * (a Bootstrap, leží-li tam). Platí: Info "System area" == počet bloků mapy
 * pod farea == součet těchto kategorií mapy. MRS: obě čísla jsou tatáž
 * (bloky FAT 0xFF). Popisek Info se nesmí shodovat s žádným řádkem USAGE mapy.
 */
static int system_area_vs_map_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "ONE", 600 ), MZDSK_RES_OK );
    load_views ( fx );
    st_PANEL_INFO_USAGE_ROW r[PANEL_INFO_MAX_USAGE_ROWS];
    TEST_ASSERT ( panel_info_usage_rows ( &s_info, r ) > 0, "rows" );
    TEST_ASSERT_EQ_STR ( r[0].label, "System area" );

    st_PANEL_MAP_USAGE_ROW mr[PANEL_MAP_MAX_LAYOUT_SEGMENTS];
    const int mn = panel_map_usage_rows ( &s_map, mr, PANEL_MAP_MAX_LAYOUT_SEGMENTS );
    for ( int i = 0; i < mn; i++ ) {
        TEST_ASSERT ( strcmp ( r[0].label, panel_map_type_label ( mr[i].type, s_map.fs_type ) ) != 0,
                      "Info label differs from every Block Map USAGE label" );
    }

    if ( s_info.fs_type == MZDSK_FS_FSMZ ) {
        /* typy bloků mapy pod souborovou oblastí */
        int below[MAP_BLOCK_NOT_ON_DISK + 1];
        memset ( below, 0, sizeof ( below ) );
        TEST_ASSERT ( s_info.fsmz_farea > 0 && s_info.fsmz_farea <= s_map.block_count, "farea in the grid" );
        for ( int b = 0; b < s_info.fsmz_farea; b++ ) below[s_map.blocks[b]]++;
        TEST_ASSERT_EQ_INT ( below[MAP_BLOCK_SYSTEM] + below[MAP_BLOCK_META] + below[MAP_BLOCK_DIR]
                                 + below[MAP_BLOCK_BOOTSTRAP],
                             s_info.fsmz_farea );
        TEST_ASSERT_EQ_INT ( r[0].blocks, s_info.fsmz_farea );
        /* kategorie System mapy leží celá pod farea a je jen částí systémové oblasti */
        TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_SYSTEM], below[MAP_BLOCK_SYSTEM] );
        TEST_ASSERT ( s_map.counts[MAP_BLOCK_SYSTEM] < r[0].blocks, "Block Map System is a part of the system area" );
    } else {
        TEST_ASSERT_EQ_INT ( r[0].blocks, s_map.counts[MAP_BLOCK_SYSTEM] );
    }
    return 0;
}

/** @brief Tělo V04 pro MRS (bez zápisu souboru FSMZ). */
static int system_area_vs_map_mrs_body ( st_FX *fx )
{
    load_views ( fx );
    st_PANEL_INFO_USAGE_ROW r[PANEL_INFO_MAX_USAGE_ROWS];
    TEST_ASSERT ( panel_info_usage_rows ( &s_info, r ) > 0, "rows" );
    TEST_ASSERT_EQ_STR ( r[0].label, "System area" );
    TEST_ASSERT ( strcmp ( r[0].label, panel_map_type_label ( MAP_BLOCK_SYSTEM, MZDSK_FS_MRS ) ) != 0, "label differs" );
    TEST_ASSERT_EQ_INT ( r[0].blocks, s_map.counts[MAP_BLOCK_SYSTEM] );
    return 0;
}

/** @brief V04: Info "System area" proti Block Map: FSMZ součet System + Metadata + Directory pod farea, MRS shodně. */
static int test_info_system_area_vs_map ( void )
{
    if ( run_fx ( FX_FSMZ, system_area_vs_map_body ) ) return 1;
    return run_fx ( FX_MRS, system_area_vs_map_mrs_body );
}


/**
 * @brief Ověří text segmentu pruhu podle popisku řádku: Used a Free mají formát, ostatní řádky žádný.
 *
 * @param r Řádky obsazenosti.
 * @param n Počet řádků.
 * @return 0 = OK, 1 = selhání.
 */
static int check_bar_fmt ( const st_PANEL_INFO_USAGE_ROW *r, int n )
{
    for ( int i = 0; i < n; i++ ) {
        if ( strcmp ( r[i].label, "Used" ) == 0 ) {
            TEST_ASSERT_NOT_NULL ( r[i].bar_fmt );
            TEST_ASSERT_EQ_STR ( r[i].bar_fmt, "Used %d %%" );
        } else if ( strcmp ( r[i].label, "Free" ) == 0 ) {
            TEST_ASSERT_NOT_NULL ( r[i].bar_fmt );
            TEST_ASSERT_EQ_STR ( r[i].bar_fmt, "Free %d %%" );
        } else {
            TEST_ASSERT ( r[i].bar_fmt == NULL, "no bar text for System area, Reserved, Bad" );
        }
    }
    return 0;
}

/** @brief Tělo: FSMZ se 4 řádky (System area, Used, Free, Reserved). */
static int bar_fmt_fsmz_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "ONE", 600 ), MZDSK_RES_OK );
    load_views ( fx );
    st_PANEL_INFO_USAGE_ROW r[PANEL_INFO_MAX_USAGE_ROWS];
    const int n = panel_info_usage_rows ( &s_info, r );
    TEST_ASSERT_EQ_INT ( n, 4 );
    return check_bar_fmt ( r, n );
}

/** @brief Tělo: MRS s Bad (5 řádků; Bad má plnou barvu jako Used, ale text nemá). */
static int bar_fmt_mrs_body ( st_FX *fx )
{
    load_views ( fx );
    s_info.usage.bad = 5;
    st_PANEL_INFO_USAGE_ROW r[PANEL_INFO_MAX_USAGE_ROWS];
    const int n = panel_info_usage_rows ( &s_info, r );
    TEST_ASSERT_EQ_INT ( n, 4 );
    return check_bar_fmt ( r, n );
}

/** @brief Tělo: CP/M (Used, Free). */
static int bar_fmt_cpm_body ( st_FX *fx )
{
    load_views ( fx );
    st_PANEL_INFO_USAGE_ROW r[PANEL_INFO_MAX_USAGE_ROWS];
    const int n = panel_info_usage_rows ( &s_info, r );
    TEST_ASSERT_EQ_INT ( n, 2 );
    return check_bar_fmt ( r, n );
}

/**
 * @brief T7a M2: text segmentu pruhu Info určuje řádek modelu (bar_fmt), ne typ čtverečku.
 *
 * Used a Free nesou formát "Used %d %%" a "Free %d %%", System area,
 * Reserved a Bad žádný (NULL), na FSMZ, MRS i CP/M.
 */
static int test_info_bar_text_from_row ( void )
{
    if ( run_fx ( FX_FSMZ, bar_fmt_fsmz_body ) ) return 1;
    if ( run_fx ( FX_MRS, bar_fmt_mrs_body ) ) return 1;
    return run_fx ( FX_CPM_SD, bar_fmt_cpm_body );
}


/** @brief Řádky obsazenosti, LAYOUT a DIRECTORY SLOTS pro FSMZ, MRS, CP/M a Boot only (čísla a bubliny). */
static int test_info_card_rows ( void )
{
    if ( run_fx ( FX_FSMZ, usage_rows_fsmz_body ) ) return 1;
    if ( run_fx ( FX_FSMZ, layout_fsmz_body ) ) return 1;
    if ( run_fx ( FX_MRS, usage_rows_mrs_body ) ) return 1;
    if ( run_fx ( FX_CPM_SD, usage_rows_cpm_body ) ) return 1;
    return run_fx ( FX_BOOT_ONLY, rows_boot_only_body );
}


/** @brief panel_info_size_text(): pod 1024 B v bajtech, jinak celé KB dolů. */
static int test_info_size_text ( void )
{
    char buf[32];
    panel_info_size_text ( 256, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "256 B" );
    panel_info_size_text ( 2048, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "2 KB" );
    panel_info_size_text ( 125440, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "122 KB" );
    panel_info_size_text ( 386304, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "377 KB" );
    panel_info_size_text ( 0, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "0 B" );
    panel_info_size_text ( 1023, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "1023 B" );
    return 0;
}


int main ( void )
{
    memory_driver_init ();
    TEST_INIT ();

    RUN_TEST ( test_info_fsmz_usage_fresh );
    RUN_TEST ( test_info_fsmz_usage_matches_map );
    RUN_TEST ( test_info_fsmz_dinfo_mismatch_warning );
    RUN_TEST ( test_info_fsmz_dinfo_blocks_bit );
    RUN_TEST ( test_info_cpm_usage_and_dpb );
    RUN_TEST ( test_info_pcpm80 );
    RUN_TEST ( test_info_pcpm80_10 );
    RUN_TEST ( test_info_mrs_usage );
    RUN_TEST ( test_info_mrs_short_total );
    RUN_TEST ( test_info_boot_only_no_stats );
    RUN_TEST ( test_info_boot_type_agrees_with_boot_panel );
    RUN_TEST ( test_info_no_fs_geometry_only );
    RUN_TEST ( test_info_without_map );
    RUN_TEST ( test_info_fs_unreadable );
    RUN_TEST ( test_info_percents_largest_remainder );
    RUN_TEST ( test_info_card_labels );
    RUN_TEST ( test_info_card_rows );
    RUN_TEST ( test_info_bar_text_from_row );
    RUN_TEST ( test_info_system_area_vs_map );
    RUN_TEST ( test_info_size_text );

    TEST_SUMMARY ();
}
