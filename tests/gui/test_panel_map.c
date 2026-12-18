/**
 * @file test_panel_map.c
 * @brief Testy modelu Block Map (panel_map.c): typy bloků, vlastníci, soubory, počty, barvy, výběr.
 *
 * Disky se vytvářejí v paměti sdíleným přípravkem gui/fx_disk.h
 * (formátovací funkce mzdsk_tools), uloží se do dočasného souboru
 * a otevřou paměťovým driverem jako v test_panel_cpm.c.
 * Soubory se zapisují přímo knihovnami (mzdsk_cpm, mzdsk_ipldisk,
 * mzdsk_mrs), aby test nezávisel na datech adresářových panelů.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "test_framework.h"

#include "panels/panel_map.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "gui/fx_disk.h"


/** @brief Model mapy (velký, proto statický). */
static st_PANEL_MAP_DATA s_map;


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
 * @brief Zapíše CP/M soubor uživatele 0 se vzorkem dat.
 *
 * @param fx   Přípravek s CP/M diskem.
 * @param name Jméno (max 8 znaků).
 * @param size Velikost v bajtech (max 8192).
 * @return Výsledek mzdsk_cpm_write_file().
 */
static en_MZDSK_RES cpm_put ( st_FX *fx, const char *name, uint32_t size )
{
    static uint8_t buf[8192];
    for ( uint32_t i = 0; i < sizeof ( buf ); i++ ) buf[i] = (uint8_t) i;
    return mzdsk_cpm_write_file ( &fx->disc, &fx->detect.cpm_dpb, name, "COM", 0, buf, size );
}


/**
 * @brief Najde v modelu soubor podle jména klíče.
 *
 * @param data Načtený model.
 * @param name Jméno klíče ("NAME.EXT").
 * @return Index do files[], nebo -1.
 */
static int find_file ( const st_PANEL_MAP_DATA *data, const char *name )
{
    for ( int i = 0; i < data->file_total; i++ ) {
        if ( strcmp ( data->files[i].key.name, name ) == 0 ) return i;
    }
    return -1;
}


/** @brief Součet všech counts[]. */
static int counts_sum ( const st_PANEL_MAP_DATA *data )
{
    int sum = 0;
    for ( int t = 0; t <= MAP_BLOCK_NOT_ON_DISK; t++ ) sum += data->counts[t];
    return sum;
}


/* ===================================================================
 *  CP/M
 * =================================================================== */


/**
 * @brief Tělo: CP/M SD se 3 soubory, z nichž jeden má 2 úseky.
 *
 * A (1 blok), B (1 blok), C (1 blok), smazat B, D (2 bloky): D dostane
 * uvolněný blok B a blok za C, takže má dva souvislé úseky.
 */
static int cpm_owner_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "A", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "B", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "C", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdsk_cpm_delete_file ( &fx->disc, &fx->detect.cpm_dpb, "B", "COM", 0 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "D", 4096 ), MZDSK_RES_OK );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( s_map.fs_type, MZDSK_FS_CPM );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 3 );
    TEST_ASSERT_EQ_INT ( (int) s_map.block_size, 2048 );

    const int a = find_file ( &s_map, "A.COM" );
    const int c = find_file ( &s_map, "C.COM" );
    const int d = find_file ( &s_map, "D.COM" );
    TEST_ASSERT ( a >= 0 && c >= 0 && d >= 0, "files found" );
    TEST_ASSERT_EQ_INT ( s_map.files[a].key.user, 0 );
    TEST_ASSERT_EQ_INT ( s_map.files[a].key.id, -1 );

    /* adresář v blocích 0 a 1, data od bloku 2 */
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_DIR], 2 );
    TEST_ASSERT_EQ_INT ( s_map.blocks[0], MAP_BLOCK_DIR );
    TEST_ASSERT_EQ_INT ( s_map.owner[0], PANEL_MAP_OWNER_NONE );
    TEST_ASSERT_EQ_INT ( s_map.owner[2], a );
    TEST_ASSERT_EQ_INT ( s_map.owner[3], d );
    TEST_ASSERT_EQ_INT ( s_map.owner[4], c );
    TEST_ASSERT_EQ_INT ( s_map.owner[5], d );
    TEST_ASSERT_EQ_INT ( s_map.owner[6], PANEL_MAP_OWNER_NONE );
    TEST_ASSERT_EQ_INT ( s_map.blocks[6], MAP_BLOCK_FREE );

    TEST_ASSERT_EQ_INT ( s_map.files[a].blocks, 1 );
    TEST_ASSERT_EQ_INT ( s_map.files[a].fragments, 1 );
    TEST_ASSERT_EQ_INT ( s_map.files[a].first_block, 2 );
    TEST_ASSERT_EQ_INT ( s_map.files[d].blocks, 2 );
    TEST_ASSERT_EQ_INT ( s_map.files[d].fragments, 2 );
    TEST_ASSERT_EQ_INT ( s_map.files[d].first_block, 3 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_FILE], 4 );

    /* vlastník je jen u souborových bloků */
    for ( int b = 0; b < s_map.block_count; b++ ) {
        if ( s_map.owner[b] != PANEL_MAP_OWNER_NONE ) {
            TEST_ASSERT_EQ_INT ( s_map.blocks[b], MAP_BLOCK_FILE );
        }
    }
    return 0;
}

/** @brief CP/M: vlastníci bloků, počty bloků a úseků souborů, adresář 2 bloky. */
static int test_map_cpm_owner_and_files ( void )
{
    return run_fx ( FX_CPM_SD, cpm_owner_body );
}


/**
 * @brief Tělo: poškozený CP/M adresář, kde dvě položky sdílí blok; blok patří dřívější položce.
 *
 * A (blok 2) a B (blok 3); do raw položky B se dopíše jako druhý blok i blok 2. Pravidlo
 * "vyhrává první vlastník" je stejné jako u FSMZ (dřívější položka adresáře).
 */
static int cpm_shared_block_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "A", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "B", 2048 ), MZDSK_RES_OK );

    static st_MZDSK_CPM_DIRENTRY raw[256];
    const int n = mzdsk_cpm_read_raw_directory ( &fx->disc, &fx->detect.cpm_dpb, raw, 256 );
    int b_entry = -1;
    for ( int i = 0; i < n; i++ ) {
        if ( raw[i].user == 0 && raw[i].fname[0] == 'B' && raw[i].fname[1] == ' ' ) b_entry = i;
    }
    TEST_ASSERT ( b_entry >= 0, "raw entry of B" );
    /* CP/M SD má DSM > 255: čísla bloků jsou 16bitová LE (alloc[0..1] = první blok) */
    TEST_ASSERT ( fx->detect.cpm_dpb.dsm > 255, "16-bit block numbers" );
    TEST_ASSERT_EQ_INT ( raw[b_entry].alloc[0] | ( raw[b_entry].alloc[1] << 8 ), 3 );
    raw[b_entry].alloc[2] = 2;
    raw[b_entry].alloc[3] = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_cpm_write_dir_entry ( &fx->disc, &fx->detect.cpm_dpb, b_entry, &raw[b_entry] ),
                         MZDSK_RES_OK );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int a = find_file ( &s_map, "A.COM" );
    const int b = find_file ( &s_map, "B.COM" );
    TEST_ASSERT ( a >= 0 && b >= 0, "files found" );
    TEST_ASSERT ( a < b, "A precedes B in the directory" );
    TEST_ASSERT_EQ_INT ( s_map.owner[2], a );
    TEST_ASSERT_EQ_INT ( s_map.owner[3], b );
    TEST_ASSERT_EQ_INT ( s_map.files[a].blocks, 1 );
    TEST_ASSERT_EQ_INT ( s_map.files[b].blocks, 1 );
    return 0;
}

/** @brief CP/M: blok sdílený dvěma položkami poškozeného adresáře patří dřívější položce (jako FSMZ). */
static int test_map_cpm_shared_block_first_owner ( void )
{
    return run_fx ( FX_CPM_SD, cpm_shared_block_body );
}


/**
 * @brief Tělo: jméno s atributovými bity F1-F4 (bit 7 ve jméně) má své bloky jako vlastník.
 *
 * refdata/dsk/cpmsd.dsk má takové položky (STAT, KONTROL, ZAP); knihovna
 * jméno v adresáři maskuje, párování raw položky na soubor musí maskovat také.
 */
static int cpm_attr_name_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "STAT", 2048 ), MZDSK_RES_OK );

    static st_MZDSK_CPM_DIRENTRY raw[256];
    const int n = mzdsk_cpm_read_raw_directory ( &fx->disc, &fx->detect.cpm_dpb, raw, 256 );
    int e = -1;
    for ( int i = 0; i < n; i++ ) {
        if ( raw[i].user == 0 && raw[i].fname[0] == 'S' && raw[i].fname[1] == 'T' ) e = i;
    }
    TEST_ASSERT ( e >= 0, "raw entry of STAT" );
    raw[e].fname[0] |= 0x80;    /* F1 */
    raw[e].fname[1] |= 0x80;    /* F2 */
    TEST_ASSERT_EQ_INT ( mzdsk_cpm_write_dir_entry ( &fx->disc, &fx->detect.cpm_dpb, e, &raw[e] ), MZDSK_RES_OK );
    const int blk = raw[e].alloc[0] | ( raw[e].alloc[1] << 8 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int f = find_file ( &s_map, "STAT.COM" );
    TEST_ASSERT ( f >= 0, "STAT.COM in the map" );
    TEST_ASSERT_EQ_INT ( s_map.blocks[blk], MAP_BLOCK_FILE );
    TEST_ASSERT_EQ_INT ( s_map.owner[blk], f );
    TEST_ASSERT_EQ_INT ( s_map.files[f].blocks, 1 );
    return 0;
}

/** @brief CP/M: soubor s atributy F1-F4 v bitu 7 jména vlastní své bloky (žádné sirotčí bloky). */
static int test_map_cpm_attr_bits_in_name ( void )
{
    return run_fx ( FX_CPM_SD, cpm_attr_name_body );
}


/** @brief Tělo: rezervované stopy CP/M nejsou bloky mřížky. */
static int cpm_system_tracks_body ( st_FX *fx )
{
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( s_map.system_tracks, 4 );
    TEST_ASSERT_EQ_INT ( s_map.block_count, fx->detect.cpm_dpb.dsm + 1 );
    TEST_ASSERT_EQ_INT ( counts_sum ( &s_map ), s_map.block_count );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_SYSTEM], 0 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_RESERVED], 0 );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 0 );
    /* boot stopa CP/M disku je samostatná řada */
    TEST_ASSERT ( s_map.has_boot_map, "boot map" );
    TEST_ASSERT_EQ_INT ( s_map.boot_block_count, PANEL_MAP_BOOT_BLOCKS );
    return 0;
}

/** @brief CP/M: system_tracks == OFF (4), rezervované stopy nejsou v mřížce ani v counts[]. */
static int test_map_cpm_system_tracks ( void )
{
    return run_fx ( FX_CPM_SD, cpm_system_tracks_body );
}


/** @brief Tělo: pruh rozvržení CP/M počítá všechny segmenty v bajtech. */
static int cpm_layout_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "A", 4096 ), MZDSK_RES_OK );
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.has_disk_layout, "layout" );
    TEST_ASSERT_EQ_INT ( s_map.layout_segment_count, 4 );

    /* System: stopy 0, 2, 3 po 9 x 512 B a boot stopa 1 po 16 x 256 B */
    const st_PANEL_MAP_LAYOUT_SEGMENT *seg = s_map.layout_segments;
    TEST_ASSERT_EQ_INT ( seg[0].type, MAP_BLOCK_SYSTEM );
    TEST_ASSERT_EQ_INT ( (int) seg[0].size_bytes, 3 * 9 * 512 + 16 * 256 );
    TEST_ASSERT_EQ_STR ( seg[0].label, "System" );
    TEST_ASSERT_EQ_INT ( seg[1].type, MAP_BLOCK_DIR );
    TEST_ASSERT_EQ_INT ( (int) seg[1].size_bytes, 2 * 2048 );
    TEST_ASSERT_EQ_INT ( seg[2].type, MAP_BLOCK_FILE );
    TEST_ASSERT_EQ_INT ( (int) seg[2].size_bytes, 2 * 2048 );
    TEST_ASSERT_EQ_INT ( seg[3].type, MAP_BLOCK_FREE );
    TEST_ASSERT_EQ_INT ( (int) seg[3].size_bytes, s_map.counts[MAP_BLOCK_FREE] * 2048 );

    uint32_t sum = 0;
    for ( int i = 0; i < s_map.layout_segment_count; i++ ) sum += s_map.layout_segments[i].size_bytes;
    TEST_ASSERT_EQ_INT ( (int) s_map.layout_total_bytes, (int) sum );
    return 0;
}

/** @brief CP/M: pruh rozvržení v bajtech (System = rezervované stopy v bajtech, ne počet stop). */
static int test_map_layout_bytes_cpm ( void )
{
    return run_fx ( FX_CPM_SD, cpm_layout_body );
}


/** @brief Tělo: sousední běhy souborů mají různé barvy, přiřazení je deterministické. */
static int palette_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "A", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "B", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "C", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "E", 2048 ), MZDSK_RES_OK );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    int colors[4];
    const char *names[4] = { "A.COM", "B.COM", "C.COM", "E.COM" };
    for ( int i = 0; i < 4; i++ ) {
        const int f = find_file ( &s_map, names[i] );
        TEST_ASSERT ( f >= 0, "file" );
        colors[i] = s_map.files[f].color;
        TEST_ASSERT ( colors[i] >= 0 && colors[i] < PANEL_MAP_PALETTE_COUNT, "palette index" );
    }
    /* bloky 2, 3, 4, 5: sousedé se liší */
    TEST_ASSERT ( colors[0] != colors[1], "A/B differ" );
    TEST_ASSERT ( colors[1] != colors[2], "B/C differ" );
    TEST_ASSERT ( colors[2] != colors[3], "C/E differ" );

    /* dvojí načtení = stejné barvy */
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    for ( int i = 0; i < 4; i++ ) {
        TEST_ASSERT_EQ_INT ( s_map.files[find_file ( &s_map, names[i] )].color, colors[i] );
    }

    /* paleta ze spec v pořadí */
    TEST_ASSERT_EQ_INT ( (int) panel_map_palette[0], 0xE54D2E );
    TEST_ASSERT_EQ_INT ( (int) panel_map_palette[3], 0x00A2C7 );
    TEST_ASSERT_EQ_INT ( (int) panel_map_palette[7], 0x0BD8B6 );
    return 0;
}

/**
 * @brief Tělo: 8 souborů bez dotýkajících se běhů (mezi nimi volné bloky) dostane aspoň 4 různé barvy.
 *
 * Zapíše 16 souborů po 1 bloku a smaže každý druhý; zbylých 8 souborů
 * od sebe dělí volný blok. Soubor i začíná na barvě i % 8, takže mapa
 * není jednobarevná (R4).
 */
static int palette_variety_body ( st_FX *fx )
{
    char name[8];
    for ( int i = 0; i < 16; i++ ) {
        snprintf ( name, sizeof ( name ), "F%02d", i );
        TEST_ASSERT_EQ_INT ( cpm_put ( fx, name, 2048 ), MZDSK_RES_OK );
    }
    for ( int i = 1; i < 16; i += 2 ) {
        snprintf ( name, sizeof ( name ), "F%02d", i );
        TEST_ASSERT_EQ_INT ( mzdsk_cpm_delete_file ( &fx->disc, &fx->detect.cpm_dpb, name, "COM", 0 ), MZDSK_RES_OK );
    }

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 8 );
    unsigned used = 0;
    for ( int f = 0; f < s_map.file_total; f++ ) {
        TEST_ASSERT_EQ_INT ( s_map.files[f].blocks, 1 );
        used |= 1u << s_map.files[f].color;
    }
    int distinct = 0;
    for ( int k = 0; k < PANEL_MAP_PALETTE_COUNT; k++ ) {
        if ( used & ( 1u << k ) ) distinct++;
    }
    TEST_ASSERT ( distinct >= 4, "at least 4 distinct colours" );
    return 0;
}

/** @brief Barvy: 8 souborů bez dotýkajících se běhů použije aspoň 4 různé barvy palety (R4). */
static int test_map_palette_variety ( void )
{
    return run_fx ( FX_CPM_SD, palette_variety_body );
}

/** @brief Barvy: soubory s dotýkajícími se běhy mají různou barvu; dvojí load = stejné barvy. */
static int test_map_palette_neighbours_differ ( void )
{
    return run_fx ( FX_CPM_SD, palette_body );
}


/** @brief Tělo: výběr přežije přepočet po zápisu jiného souboru. */
static int sel_survives_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "A", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "B", 4096 ), MZDSK_RES_OK );
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( !s_map.has_selection, "no selection after first load" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, -1 );
    TEST_ASSERT_EQ_INT ( s_map.sel_block, -1 );

    TEST_ASSERT ( panel_map_select_block ( &s_map, 4 ), "select B by its second block" );
    TEST_ASSERT ( s_map.has_selection, "selected" );
    TEST_ASSERT_EQ_STR ( s_map.selection.name, "B.COM" );
    TEST_ASSERT_EQ_INT ( s_map.sel_block, 4 );

    /* zápis jiného souboru a přepočet */
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "0FIRST", 2048 ), MZDSK_RES_OK );
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.has_selection, "selection kept" );
    TEST_ASSERT ( s_map.sel_file >= 0, "sel_file" );
    TEST_ASSERT_EQ_STR ( s_map.files[s_map.sel_file].key.name, "B.COM" );
    TEST_ASSERT_EQ_INT ( s_map.sel_block, 4 );

    /* výběr souboru ze seznamu: vybraný blok = první blok souboru */
    const int a = find_file ( &s_map, "A.COM" );
    TEST_ASSERT ( panel_map_select_file ( &s_map, a ), "select_file" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, a );
    TEST_ASSERT_EQ_INT ( s_map.sel_block, s_map.files[a].first_block );
    TEST_ASSERT ( !panel_map_select_file ( &s_map, s_map.file_total ), "index out of range" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, a );

    panel_map_clear_selection ( &s_map );
    TEST_ASSERT ( !s_map.has_selection, "cleared" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, -1 );
    TEST_ASSERT_EQ_INT ( s_map.sel_block, -1 );
    return 0;
}

/** @brief Výběr (identita souboru) přežije přepočet a najde soubor i na novém indexu. */
static int test_map_selection_survives_refresh ( void )
{
    return run_fx ( FX_CPM_SD, sel_survives_body );
}


/** @brief Tělo: smazání vybraného souboru výběr při přepočtu zruší. */
static int sel_gone_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "A", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "B", 2048 ), MZDSK_RES_OK );
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( panel_map_select_file ( &s_map, find_file ( &s_map, "B.COM" ) ), "select" );

    TEST_ASSERT_EQ_INT ( mzdsk_cpm_delete_file ( &fx->disc, &fx->detect.cpm_dpb, "B", "COM", 0 ), MZDSK_RES_OK );
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( !s_map.has_selection, "selection cleared" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, -1 );
    TEST_ASSERT_EQ_INT ( s_map.sel_block, -1 );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 1 );
    return 0;
}

/** @brief Vybraný soubor, který po přepočtu na disku není, výběr zruší. */
static int test_map_selection_cleared_when_file_gone ( void )
{
    return run_fx ( FX_CPM_SD, sel_gone_body );
}


/** @brief Tělo: klik do volného bloku nebo do adresáře výběr zruší. */
static int sel_free_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "A", 2048 ), MZDSK_RES_OK );
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( panel_map_select_block ( &s_map, 2 ), "select A" );
    TEST_ASSERT_EQ_INT ( s_map.blocks[10], MAP_BLOCK_FREE );
    TEST_ASSERT ( !panel_map_select_block ( &s_map, 10 ), "free block" );
    TEST_ASSERT ( !s_map.has_selection, "cleared by free block" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, -1 );
    TEST_ASSERT_EQ_INT ( s_map.sel_block, -1 );

    TEST_ASSERT ( panel_map_select_block ( &s_map, 2 ), "select A again" );
    TEST_ASSERT ( !panel_map_select_block ( &s_map, 0 ), "directory block" );
    TEST_ASSERT ( !s_map.has_selection, "cleared by directory block" );
    TEST_ASSERT ( !panel_map_select_block ( &s_map, -1 ), "negative" );
    TEST_ASSERT ( !panel_map_select_block ( &s_map, s_map.block_count ), "past end" );
    return 0;
}

/** @brief panel_map_select_block na volný (nebo nesouborový) blok vrátí false a zruší výběr. */
static int test_map_select_block_free_clears ( void )
{
    return run_fx ( FX_CPM_SD, sel_free_body );
}


/** @brief Tělo: šipky ve FILES (panel_map_select_step) bez výběru začnou na kraji a na krajích se zastaví. */
static int sel_step_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "A", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "B", 2048 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "C", 2048 ), MZDSK_RES_OK );
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    panel_map_clear_selection ( &s_map );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 3 );

    TEST_ASSERT ( panel_map_select_step ( &s_map, 1 ), "down without selection" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, 0 );
    TEST_ASSERT_EQ_INT ( s_map.sel_block, s_map.files[0].first_block );
    TEST_ASSERT ( panel_map_select_step ( &s_map, 1 ), "down" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, 1 );
    TEST_ASSERT ( panel_map_select_step ( &s_map, 1 ), "down to last" );
    TEST_ASSERT ( !panel_map_select_step ( &s_map, 1 ), "stays on last" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, 2 );
    TEST_ASSERT ( panel_map_select_step ( &s_map, -1 ), "up" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, 1 );

    panel_map_clear_selection ( &s_map );
    TEST_ASSERT ( panel_map_select_step ( &s_map, -1 ), "up without selection" );
    TEST_ASSERT_EQ_INT ( s_map.sel_file, 2 );
    TEST_ASSERT ( !panel_map_select_step ( &s_map, 0 ), "zero step" );
    TEST_ASSERT ( !panel_map_select_step ( NULL, 1 ), "NULL" );
    return 0;
}

/** @brief panel_map_select_step: Down/Up bez výběru vybere první/poslední soubor, na krajích vrátí false. */
static int test_map_select_step ( void )
{
    return run_fx ( FX_CPM_SD, sel_step_body );
}


/** @brief Tělo: prázdný seznam souborů: krok nic nevybere. */
static int sel_step_empty_body ( st_FX *fx )
{
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    panel_map_clear_selection ( &s_map );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 0 );
    TEST_ASSERT ( !panel_map_select_step ( &s_map, 1 ), "no files" );
    TEST_ASSERT ( !s_map.has_selection, "nothing selected" );
    return 0;
}

/** @brief panel_map_select_step bez souborů vrátí false a výběr nevznikne. */
static int test_map_select_step_no_files ( void )
{
    return run_fx ( FX_CPM_SD, sel_step_empty_body );
}


/** @brief Tělo: převod bloku CP/M SD na stopu a sektory. */
static int location_body ( st_FX *fx )
{
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    char buf[64];

    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 57, buf, sizeof ( buf ) ), "block 57" );
    TEST_ASSERT_EQ_STR ( buf, "29 / 4-7" );

    /* blok 2: záznamy 32..47, stopa 0 dat (abs. 4) sektor 9, pak stopa 1 (abs. 5) sektory 1-3 */
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 2, buf, sizeof ( buf ) ), "block 2" );
    TEST_ASSERT_EQ_STR ( buf, "4 / 9 - 5 / 3" );

    /* začátek se shoduje s knihovní mzdsk_cpm_block_to_physical() */
    uint8_t tr, sec;
    uint16_t off;
    mzdsk_cpm_block_to_physical ( &fx->detect.cpm_dpb, 100, &tr, &sec, &off );
    char expect[16];
    snprintf ( expect, sizeof ( expect ), "%u / %u", tr, sec );
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 100, buf, sizeof ( buf ) ), "block 100" );
    TEST_ASSERT ( strncmp ( buf, expect, strlen ( expect ) ) == 0, "start matches library" );

    TEST_ASSERT ( !panel_map_block_location ( &s_map, &fx->disc, -1, buf, sizeof ( buf ) ), "negative" );
    TEST_ASSERT ( !panel_map_block_location ( &s_map, &fx->disc, s_map.block_count, buf, sizeof ( buf ) ), "past end" );
    return 0;
}

/** @brief Stopa a sektory bloku: CP/M SD blok 57 = "29 / 4-7", přes hranu stopy "T / a - T+1 / b". */
static int test_map_block_location_spans_tracks ( void )
{
    return run_fx ( FX_CPM_SD, location_body );
}


/** @brief Tělo: P-CP/M80 - poloha bloků v pořadí stop knihovny, systémové stopy včetně boot stopy. */
static int pcpm80_body ( st_FX *fx )
{
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( s_map.block_count, 156 );
    /* logická stopa 0 (abs 0) a boot stopa za datovou oblastí (logická 79 = abs 1) */
    TEST_ASSERT_EQ_INT ( s_map.system_tracks, 2 );

    char buf[64];
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 0, buf, sizeof ( buf ) ), "block 0" );
    TEST_ASSERT_EQ_STR ( buf, "2 / 1-4" );
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 77, buf, sizeof ( buf ) ), "block 77" );
    TEST_ASSERT_EQ_STR ( buf, "78 / 5-8" );
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 78, buf, sizeof ( buf ) ), "block 78" );
    TEST_ASSERT_EQ_STR ( buf, "79 / 1-4" );
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 155, buf, sizeof ( buf ) ), "block 155" );
    TEST_ASSERT_EQ_STR ( buf, "3 / 5-8" );

    /* pruh rozvržení pokrývá celý disk: System = abs 0 (8 x 512) + boot abs 1 (16 x 256) */
    TEST_ASSERT ( s_map.has_disk_layout, "layout" );
    TEST_ASSERT_EQ_INT ( s_map.layout_segments[0].type, MAP_BLOCK_SYSTEM );
    TEST_ASSERT_EQ_INT ( (int) s_map.layout_segments[0].size_bytes, 8 * 512 + 16 * 256 );
    TEST_ASSERT_EQ_INT ( (int) s_map.layout_total_bytes, 80 * 4096 );
    return 0;
}

/** @brief P-CP/M80: blok 78 = abs. stopa 79 (strana 1 pozpátku), System 2 stopy, rozvržení = celý disk. */
static int test_map_pcpm80_track_order ( void )
{
    return run_fx ( FX_PCPM80, pcpm80_body );
}


/** @brief Tělo: P-CP/M80 10x512 - blok přes obě strany válce, válec 0 (s boot stopou) jako System. */
static int pcpm80_10_body ( st_FX *fx )
{
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( s_map.block_count, 192 );
    /* logická stopa 0 = válec 0 = abs 0 a boot stopa abs 1; za DSM nic nezbývá */
    TEST_ASSERT_EQ_INT ( s_map.system_tracks, 2 );

    char buf[64];
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 0, buf, sizeof ( buf ) ), "block 0" );
    TEST_ASSERT_EQ_STR ( buf, "3 / 1-4" );
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 2, buf, sizeof ( buf ) ), "block 2" );
    TEST_ASSERT_EQ_STR ( buf, "3 / 9 - 2 / 12" );
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 191, buf, sizeof ( buf ) ), "block 191" );
    TEST_ASSERT_EQ_STR ( buf, "79 / 5-8" );

    TEST_ASSERT ( s_map.has_disk_layout, "layout" );
    TEST_ASSERT_EQ_INT ( s_map.layout_segments[0].type, MAP_BLOCK_SYSTEM );
    TEST_ASSERT_EQ_INT ( (int) s_map.layout_segments[0].size_bytes, 10 * 512 + 16 * 256 );
    /* System + bloky 0..DSM; 12 sektorů válce 39 za DSM (abs 79 ID 9-10, abs 78 ID 11-20)
       originální DPB nevyužívá a pruh je nezahrnuje */
    TEST_ASSERT_EQ_INT ( (int) s_map.layout_total_bytes, 10 * 512 + 16 * 256 + 192 * 2048 );
    return 0;
}

/** @brief P-CP/M80 10x512 (sds400): blok 2 = "3 / 9 - 2 / 12", System 2 stopy, rozvržení = celý disk. */
static int test_map_pcpm80_10_track_order ( void )
{
    return run_fx ( FX_PCPM80_10, pcpm80_10_body );
}


/* ===================================================================
 *  FSMZ
 * =================================================================== */


/**
 * @brief Zapíše FSMZ soubor daného typu přes fsmz_write_file() (data jsou nuly).
 *
 * Rozložení určí knihovna podle typu: 03h řetěz, 04h index s úseky
 * (size = počet záznamů x 32), ostatní souvisle.
 *
 * @param fx    Přípravek s FSMZ diskem.
 * @param name  Jméno v ASCII (podmnožina Sharp MZ ASCII, max 16 znaků).
 * @param size  Velikost dat v bajtech (max 8192).
 * @param ftype Typ souboru (0x01 OBJ, 0x03 a 0x04 datové soubory BASICu).
 * @return Výsledek fsmz_write_file().
 */
static en_MZDSK_RES fsmz_put_type ( st_FX *fx, const char *name, uint16_t size, uint8_t ftype )
{
    static uint8_t buf[8192];
    uint8_t mz_fname[FSMZ_FNAME_LENGTH];
    memset ( mz_fname, FSMZ_FNAME_TERMINATOR, sizeof ( mz_fname ) );
    memcpy ( mz_fname, name, strlen ( name ) );
    return fsmz_write_file ( &fx->disc, ftype, mz_fname, size, 0x1200, 0x1200, buf, FSMZ_MAX_DIR_ITEMS );
}


/**
 * @brief Zapíše FSMZ soubor typu OBJ.
 *
 * @param fx   Přípravek s FSMZ diskem.
 * @param name Jméno v ASCII (podmnožina Sharp MZ ASCII, max 16 znaků).
 * @param size Velikost v bajtech (max 8192).
 * @return Výsledek fsmz_write_file().
 */
static en_MZDSK_RES fsmz_put ( st_FX *fx, const char *name, uint16_t size )
{
    return fsmz_put_type ( fx, name, size, 0x01 );
}


/**
 * @brief Najde FSMZ soubor v adresáři knihovnou (nezávisle na modelu mapy).
 *
 * @param fx    Přípravek.
 * @param name  Jméno v ASCII.
 * @param block Výstup: počáteční blok.
 * @param size  Výstup: velikost.
 * @param slot  Výstup: slot v adresáři (dir.position - 2 jako panel_fsmz).
 * @return 0 = nalezen, 1 = ne.
 */
static int fsmz_find ( st_FX *fx, const char *name, uint16_t *block, uint16_t *size, int *slot )
{
    st_FSMZ_DIR dir;
    if ( fsmz_open_dir ( &fx->disc, &dir ) != MZDSK_RES_OK ) return 1;
    en_MZDSK_RES res;
    st_FSMZ_DIR_ITEM *item;
    const size_t len = strlen ( name );
    while ( ( item = fsmz_read_dir ( &fx->disc, &dir, FSMZ_MAX_DIR_ITEMS, &res ) ) != NULL ) {
        if ( res != MZDSK_RES_OK ) break;
        if ( item->ftype == 0x00 ) continue;
        if ( memcmp ( item->fname, name, len ) == 0 && item->fname[len] == FSMZ_FNAME_TERMINATOR ) {
            *block = item->block;
            *size = item->fsize;
            *slot = dir.position - 2;
            return 0;
        }
    }
    return 1;
}


/** @brief Tělo: FSMZ soubor vlastní souvislé bloky B .. B + fsmz_blocks_from_size(S) - 1; bootstrap. */
static int fsmz_owner_body ( st_FX *fx )
{
    /* mini bootstrap ve 2 blocích od bloku 1 */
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

    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "FIRST", 300 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "SECOND", 1000 ), MZDSK_RES_OK );

    uint16_t blk, size;
    int slot;
    TEST_ASSERT_EQ_INT ( fsmz_find ( fx, "SECOND", &blk, &size, &slot ), 0 );
    const int n = fsmz_blocks_from_size ( size );
    TEST_ASSERT_EQ_INT ( n, 4 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( (int) s_map.block_size, 256 );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 2 );
    const int f = find_file ( &s_map, "SECOND" );
    TEST_ASSERT ( f >= 0, "SECOND in files" );
    TEST_ASSERT_EQ_INT ( s_map.files[f].key.id, slot );
    TEST_ASSERT_EQ_INT ( s_map.files[f].key.user, -1 );

    for ( int b = blk; b < blk + n; b++ ) {
        TEST_ASSERT_EQ_INT ( s_map.owner[b], f );
    }
    TEST_ASSERT ( s_map.owner[blk + n] != f, "after the run" );
    TEST_ASSERT ( s_map.owner[blk - 1] != f, "before the run" );
    TEST_ASSERT_EQ_INT ( s_map.files[f].blocks, n );
    TEST_ASSERT_EQ_INT ( s_map.files[f].fragments, 1 );
    TEST_ASSERT_EQ_INT ( s_map.files[f].first_block, blk );

    /* IPLPRO blok 0 je systém, bootstrap bloky 1 a 2 */
    TEST_ASSERT_EQ_INT ( s_map.blocks[0], MAP_BLOCK_SYSTEM );
    TEST_ASSERT_EQ_INT ( s_map.blocks[1], MAP_BLOCK_BOOTSTRAP );
    TEST_ASSERT_EQ_INT ( s_map.blocks[2], MAP_BLOCK_BOOTSTRAP );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_BOOTSTRAP], 2 );
    TEST_ASSERT_EQ_INT ( s_map.owner[1], PANEL_MAP_OWNER_NONE );
    /* FSMZ disk nemá samostatnou boot řadu (boot je součástí mřížky) */
    TEST_ASSERT ( !s_map.has_boot_map, "no separate boot row" );

    /* převod FSMZ bloku: jeden sektor na blok */
    char buf[32];
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, blk, buf, sizeof ( buf ) ), "location" );
    const uint16_t trsec = fsmz_block2trsec ( blk );
    char expect[32];
    snprintf ( expect, sizeof ( expect ), "%u / %u", ( trsec >> 8 ) & 0xFF, trsec & 0xFF );
    TEST_ASSERT_EQ_STR ( buf, expect );
    return 0;
}

/** @brief FSMZ: vlastník ze `block` a `size` adresáře, bootstrap je MAP_BLOCK_BOOTSTRAP. */
static int test_map_fsmz_owner_from_block_size ( void )
{
    return run_fx ( FX_FSMZ, fsmz_owner_body );
}


/**
 * @brief Tělo: FSMZ blok sdílený dvěma položkami poškozeného adresáře patří dřívější položce.
 *
 * SECOND (4 bloky) se v adresáři přesměruje na začátek FIRST (2 bloky):
 * první dva bloky zůstanou FIRST, další dva (původní bloky SECOND) patří SECOND.
 */
static int fsmz_shared_block_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "FIRST", 300 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "SECOND", 1000 ), MZDSK_RES_OK );

    uint16_t b1, s1, b2, s2;
    int slot1, slot2;
    TEST_ASSERT_EQ_INT ( fsmz_find ( fx, "FIRST", &b1, &s1, &slot1 ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_find ( fx, "SECOND", &b2, &s2, &slot2 ), 0 );
    TEST_ASSERT ( slot1 < slot2, "FIRST precedes SECOND in the directory" );
    TEST_ASSERT_EQ_INT ( fsmz_blocks_from_size ( s1 ), 2 );
    TEST_ASSERT_EQ_INT ( b2, b1 + 2 );

    /* položka SECOND začne na bloku FIRST (pozice položky = slot + 1) */
    st_FSMZ_DIR dir;
    TEST_ASSERT_EQ_INT ( fsmz_open_dir ( &fx->disc, &dir ), MZDSK_RES_OK );
    st_FSMZ_DIR_ITEM copy;
    en_MZDSK_RES res;
    st_FSMZ_DIR_ITEM *item;
    int found = 0;
    while ( ( item = fsmz_read_dir ( &fx->disc, &dir, FSMZ_MAX_DIR_ITEMS, &res ) ) != NULL ) {
        if ( res != MZDSK_RES_OK ) break;
        if ( dir.position - 2 == slot2 ) {
            memcpy ( &copy, item, sizeof ( copy ) );
            found = 1;
            break;
        }
    }
    TEST_ASSERT ( found, "SECOND item" );
    copy.block = b1;
    TEST_ASSERT_EQ_INT ( fsmz_save_diritem_to_position ( &fx->disc, &copy, (uint8_t) ( slot2 + 1 ), FSMZ_MAX_DIR_ITEMS ),
                         MZDSK_RES_OK );
    uint16_t nb;
    TEST_ASSERT_EQ_INT ( fsmz_find ( fx, "SECOND", &nb, &s2, &slot2 ), 0 );
    TEST_ASSERT_EQ_INT ( nb, b1 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int f1 = find_file ( &s_map, "FIRST" );
    const int f2 = find_file ( &s_map, "SECOND" );
    TEST_ASSERT ( f1 >= 0 && f2 >= 0, "both files" );
    TEST_ASSERT_EQ_INT ( s_map.owner[b1], f1 );
    TEST_ASSERT_EQ_INT ( s_map.owner[b1 + 1], f1 );
    TEST_ASSERT_EQ_INT ( s_map.owner[b1 + 2], f2 );
    TEST_ASSERT_EQ_INT ( s_map.owner[b1 + 3], f2 );
    TEST_ASSERT_EQ_INT ( s_map.files[f1].blocks, 2 );
    TEST_ASSERT_EQ_INT ( s_map.files[f2].blocks, 2 );
    return 0;
}

/** @brief FSMZ: blok sdílený dvěma položkami poškozeného adresáře patří dřívější položce (vyhrává první vlastník, M2). */
static int test_map_fsmz_shared_block_first_owner ( void )
{
    return run_fx ( FX_FSMZ, fsmz_shared_block_body );
}


/**
 * @brief Přepíše v adresáři FSMZ počáteční blok a velikost položky ve slotu.
 *
 * @param fx    Přípravek s FSMZ diskem.
 * @param slot  Slot položky (dir.position - 2).
 * @param block Nový počáteční blok, nebo -1 = beze změny.
 * @param fsize Nová velikost v bajtech, nebo -1 = beze změny.
 * @return 0 = zapsáno, 1 = položka nenalezena nebo chyba zápisu.
 */
static int fsmz_patch_item ( st_FX *fx, int slot, int block, int fsize )
{
    st_FSMZ_DIR dir;
    if ( fsmz_open_dir ( &fx->disc, &dir ) != MZDSK_RES_OK ) return 1;
    st_FSMZ_DIR_ITEM copy;
    en_MZDSK_RES res;
    st_FSMZ_DIR_ITEM *item;
    int found = 0;
    while ( ( item = fsmz_read_dir ( &fx->disc, &dir, FSMZ_MAX_DIR_ITEMS, &res ) ) != NULL ) {
        if ( res != MZDSK_RES_OK ) break;
        if ( dir.position - 2 == slot ) {
            memcpy ( &copy, item, sizeof ( copy ) );
            found = 1;
            break;
        }
    }
    if ( !found ) return 1;
    if ( block >= 0 ) copy.block = (uint16_t) block;
    if ( fsize >= 0 ) copy.fsize = (uint16_t) fsize;
    return ( fsmz_save_diritem_to_position ( &fx->disc, &copy, (uint8_t) ( slot + 1 ), FSMZ_MAX_DIR_ITEMS )
             == MZDSK_RES_OK ) ? 0 : 1;
}


/**
 * @brief Přepíše v adresáři FSMZ typ položky ve slotu.
 *
 * @param fx    Přípravek s FSMZ diskem.
 * @param slot  Slot položky (dir.position - 2).
 * @param ftype Nový typ.
 * @return 0 = zapsáno, 1 = položka nenalezena nebo chyba zápisu.
 */
static int fsmz_patch_ftype ( st_FX *fx, int slot, uint8_t ftype )
{
    st_FSMZ_DIR dir;
    if ( fsmz_read_dirblock_with_diritem_position ( &fx->disc, &dir, (uint8_t) ( slot + 1 ), FSMZ_MAX_DIR_ITEMS ) != MZDSK_RES_OK ) return 1;
    st_FSMZ_DIR_ITEM copy;
    memcpy ( &copy, &dir.dir_bl->item[( slot + 1 ) & 0x07], sizeof ( copy ) );
    copy.ftype = ftype;
    return ( fsmz_save_diritem_to_position ( &fx->disc, &copy, (uint8_t) ( slot + 1 ), FSMZ_MAX_DIR_ITEMS )
             == MZDSK_RES_OK ) ? 0 : 1;
}


/**
 * @brief Zapíše do bajtů 254-255 FSMZ bloku odkaz na další blok (LE), zbytek bloku zachová.
 *
 * Tvar odkazu odpovídá formátu dat ftype 03h podle KB (254 B dat + 2 B čísla
 * dalšího bloku, 0 = konec), který ověřuje fsmz_file_blocks() v knihovně.
 *
 * @param fx    Přípravek s FSMZ diskem.
 * @param block Blok, do kterého se odkaz zapíše.
 * @param next  Číslo dalšího bloku (0 = konec řetězu).
 * @return 0 = zapsáno, 1 = chyba čtení nebo zápisu.
 */
static int fsmz_set_link ( st_FX *fx, uint16_t block, uint16_t next )
{
    uint8_t buf[FSMZ_SECTOR_SIZE];
    if ( fsmz_read_block ( &fx->disc, block, buf ) != MZDSK_RES_OK ) return 1;
    buf[254] = (uint8_t) ( next & 0xFF );
    buf[255] = (uint8_t) ( next >> 8 );
    return ( fsmz_write_block ( &fx->disc, block, buf ) == MZDSK_RES_OK ) ? 0 : 1;
}


/**
 * @brief Tělo: souvislý běh souboru končí před začátkem dalšího souboru adresáře.
 *
 * FIRST (2 bloky) a SECOND (2 bloky) leží za sebou; velikost FIRST se
 * v adresáři zvětší na 4 bloky. Bloky SECOND patří SECOND, ne dřívější
 * položce FIRST (pravidlo R9, souvislý běh).
 */
static int fsmz_truncate_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "FIRST", 512 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "SECOND", 512 ), MZDSK_RES_OK );
    uint16_t b1, s1, b2, s2;
    int slot1, slot2;
    TEST_ASSERT_EQ_INT ( fsmz_find ( fx, "FIRST", &b1, &s1, &slot1 ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_find ( fx, "SECOND", &b2, &s2, &slot2 ), 0 );
    TEST_ASSERT_EQ_INT ( b2, b1 + 2 );
    TEST_ASSERT_EQ_INT ( fsmz_patch_item ( fx, slot1, -1, 1024 ), 0 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int f1 = find_file ( &s_map, "FIRST" );
    const int f2 = find_file ( &s_map, "SECOND" );
    TEST_ASSERT ( f1 >= 0 && f2 >= 0, "both files" );
    TEST_ASSERT_EQ_INT ( s_map.owner[b1], f1 );
    TEST_ASSERT_EQ_INT ( s_map.owner[b1 + 1], f1 );
    TEST_ASSERT_EQ_INT ( s_map.owner[b2], f2 );
    TEST_ASSERT_EQ_INT ( s_map.owner[b2 + 1], f2 );
    TEST_ASSERT_EQ_INT ( s_map.files[f1].blocks, 2 );
    TEST_ASSERT_EQ_INT ( s_map.files[f2].blocks, 2 );
    return 0;
}

/** @brief FSMZ: souvislý běh se ořízne před nejbližším vyšším začátkem jiného souboru (R9). */
static int test_map_fsmz_run_truncated_at_next_start ( void )
{
    return run_fx ( FX_FSMZ, fsmz_truncate_body );
}


/**
 * @brief Připraví soubor CHAIN typu 03h (2 bloky od C) a za ním soubor TAIL (1 blok od C + 2).
 *
 * CHAIN se zapíše jako souvislý soubor typu 01h (fsmz_write_file() by typ
 * 03h zapsala jako řetěz) a typ 03h a velikost `fsize` se mu nastaví
 * v adresáři, takže souvislý běh (oříznutý začátkem TAIL) má 2 bloky
 * a zbytek musí dodat řetěz odkazů, který test zapíše.
 *
 * @param fx    Přípravek s FSMZ diskem.
 * @param fsize Velikost CHAIN zapsaná do adresáře.
 * @param c     Výstup: první blok CHAIN.
 * @return 0 = připraveno, 1 = chyba.
 */
static int fsmz_chain_setup ( st_FX *fx, int fsize, uint16_t *c )
{
    uint16_t s, bt;
    int slot, slot_t;
    if ( fsmz_put_type ( fx, "CHAIN", 2 * 254, 0x01 ) != MZDSK_RES_OK ) return 1;
    if ( fsmz_put ( fx, "TAIL", 100 ) != MZDSK_RES_OK ) return 1;
    if ( fsmz_find ( fx, "CHAIN", c, &s, &slot ) != 0 ) return 1;
    if ( fsmz_find ( fx, "TAIL", &bt, &s, &slot_t ) != 0 ) return 1;
    if ( bt != *c + 2 ) return 1;
    if ( fsmz_patch_ftype ( fx, slot, 0x03 ) != 0 ) return 1;
    return fsmz_patch_item ( fx, slot, -1, fsize );
}


/**
 * @brief Tělo: řetěz ftype 03h skočí do vzdáleného bloku (jako DATAFILE na basic.dsk: 226 -> 1493).
 *
 * CHAIN má 4 * 254 - 1 B (4 bloky); řetěz C -> C+1 -> D -> D+1 -> 0, D = C + 40 je
 * v bitmapě obsazený a bez vlastníka. CHAIN má 4 bloky ve 2 úsecích,
 * TAIL svůj blok.
 */
static int fsmz_chain_jump_body ( st_FX *fx )
{
    uint16_t c;
    TEST_ASSERT_EQ_INT ( fsmz_chain_setup ( fx, 4 * 254 - 1, &c ), 0 );
    const uint16_t d = c + 40;
    TEST_ASSERT_EQ_INT ( fsmz_update_dinfo_farea_bitmap ( &fx->disc, FSMZ_DINFO_BITMAP_SET, d, 2 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c, c + 1 ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c + 1, d ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, d, d + 1 ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, d + 1, 0 ), 0 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int fc = find_file ( &s_map, "CHAIN" );
    const int ft = find_file ( &s_map, "TAIL" );
    TEST_ASSERT ( fc >= 0 && ft >= 0, "both files" );
    TEST_ASSERT_EQ_INT ( s_map.blocks[d], MAP_BLOCK_FILE );
    TEST_ASSERT_EQ_INT ( s_map.owner[c], fc );
    TEST_ASSERT_EQ_INT ( s_map.owner[c + 1], fc );
    TEST_ASSERT_EQ_INT ( s_map.owner[c + 2], ft );
    TEST_ASSERT_EQ_INT ( s_map.owner[d], fc );
    TEST_ASSERT_EQ_INT ( s_map.owner[d + 1], fc );
    TEST_ASSERT_EQ_INT ( s_map.files[fc].blocks, 4 );
    TEST_ASSERT_EQ_INT ( s_map.files[fc].fragments, 2 );
    TEST_ASSERT_EQ_INT ( s_map.files[ft].blocks, 1 );
    return 0;
}

/** @brief FSMZ: soubor ftype 03h vlastní i vzdálené bloky svého řetězu odkazů (R9). */
static int test_map_fsmz_chain_03_distant_block ( void )
{
    return run_fx ( FX_FSMZ, fsmz_chain_jump_body );
}


/**
 * @brief Tělo: zastaralý řetěz ukazuje do bloku jiného souboru (jako Egypt.Data na basic.dsk: 1490 -> 378).
 *
 * OTHER (2 bloky) leží před CHAIN; řetěz CHAIN C -> C+1 -> první blok OTHER.
 * Řetěz se tam zastaví: CHAIN má jen svůj souvislý běh, OTHER oba bloky.
 */
static int fsmz_chain_stale_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "OTHER", 512 ), MZDSK_RES_OK );
    uint16_t c, o, s;
    int slot;
    TEST_ASSERT_EQ_INT ( fsmz_chain_setup ( fx, 4 * 254 - 1, &c ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_find ( fx, "OTHER", &o, &s, &slot ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c, c + 1 ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c + 1, o ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, o, o + 1 ), 0 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int fc = find_file ( &s_map, "CHAIN" );
    const int fo = find_file ( &s_map, "OTHER" );
    TEST_ASSERT ( fc >= 0 && fo >= 0, "both files" );
    TEST_ASSERT_EQ_INT ( s_map.owner[o], fo );
    TEST_ASSERT_EQ_INT ( s_map.owner[o + 1], fo );
    TEST_ASSERT_EQ_INT ( s_map.files[fo].blocks, 2 );
    TEST_ASSERT_EQ_INT ( s_map.files[fc].blocks, 2 );
    TEST_ASSERT_EQ_INT ( s_map.files[fc].fragments, 1 );
    return 0;
}

/** @brief FSMZ: řetěz 03h do bloku jiného souboru se zastaví a soubor zůstane u souvislého běhu. */
static int test_map_fsmz_chain_03_stale_falls_back ( void )
{
    return run_fx ( FX_FSMZ, fsmz_chain_stale_body );
}


/**
 * @brief Tělo: řetěz se smyčkou (C -> C+1 -> D -> C) neprojde kontrolou tvaru.
 *
 * Velikost 10 * 254 B chce 11 bloků řetězu; smyčka je neplatný tvar, takže
 * CHAIN má jako u `era` jen souvislý běh C, C+1 (oříznutý začátkem TAIL)
 * a blok D zůstane bez vlastníka.
 */
static int fsmz_chain_loop_body ( st_FX *fx )
{
    uint16_t c;
    TEST_ASSERT_EQ_INT ( fsmz_chain_setup ( fx, 10 * 254, &c ), 0 );
    const uint16_t d = c + 40;
    TEST_ASSERT_EQ_INT ( fsmz_update_dinfo_farea_bitmap ( &fx->disc, FSMZ_DINFO_BITMAP_SET, d, 1 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c, c + 1 ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c + 1, d ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, d, c ), 0 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int fc = find_file ( &s_map, "CHAIN" );
    TEST_ASSERT ( fc >= 0, "CHAIN" );
    TEST_ASSERT_EQ_INT ( s_map.owner[c], fc );
    TEST_ASSERT_EQ_INT ( s_map.owner[c + 1], fc );
    TEST_ASSERT_EQ_INT ( s_map.owner[d], PANEL_MAP_OWNER_NONE );
    TEST_ASSERT_EQ_INT ( s_map.files[fc].blocks, 2 );
    TEST_ASSERT_EQ_INT ( s_map.files[fc].fragments, 1 );
    return 0;
}

/** @brief FSMZ: řetěz 03h se smyčkou je neplatný, soubor má jen souvislý běh. */
static int test_map_fsmz_chain_03_loop_guard ( void )
{
    return run_fx ( FX_FSMZ, fsmz_chain_loop_body );
}


/**
 * @brief Tělo: řetěz delší, než dovoluje velikost souboru, neprojde kontrolou tvaru.
 *
 * CHAIN má 3 * 254 - 1 B (3 bloky); řetěz C -> C+1 -> D -> D+1 má na třetím
 * bloku odkaz místo konce 0. Tvar je neplatný (jako u `era`), CHAIN má
 * jen souvislý běh C, C+1 a bloky D, D+1 zůstanou bez vlastníka.
 */
static int fsmz_chain_limit_body ( st_FX *fx )
{
    uint16_t c;
    TEST_ASSERT_EQ_INT ( fsmz_chain_setup ( fx, 3 * 254 - 1, &c ), 0 );
    const uint16_t d = c + 40;
    TEST_ASSERT_EQ_INT ( fsmz_update_dinfo_farea_bitmap ( &fx->disc, FSMZ_DINFO_BITMAP_SET, d, 2 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c, c + 1 ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c + 1, d ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, d, d + 1 ), 0 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int fc = find_file ( &s_map, "CHAIN" );
    TEST_ASSERT ( fc >= 0, "CHAIN" );
    TEST_ASSERT_EQ_INT ( s_map.owner[d], PANEL_MAP_OWNER_NONE );
    TEST_ASSERT_EQ_INT ( s_map.owner[d + 1], PANEL_MAP_OWNER_NONE );
    TEST_ASSERT_EQ_INT ( s_map.files[fc].blocks, 2 );
    return 0;
}

/** @brief FSMZ: řetěz 03h delší než floor(fsize / 254) + 1 bloků je neplatný, soubor má jen souvislý běh. */
static int test_map_fsmz_chain_03_length_limit ( void )
{
    return run_fx ( FX_FSMZ, fsmz_chain_limit_body );
}


/**
 * @brief Tělo: data na násobek 254 B mají v řetězu prázdný blok navíc.
 *
 * Disketový BASIC (K&P V1.5A, měřeno v emulátoru, KB fsmz-mrs-format.md)
 * při délce dat přesně 254 B připojil blok bez platných dat (KB to ověřila jen
 * pro k = 1; pravidlo floor(fsize / 254) + 1 se zde zkouší pro k = 3). CHAIN má
 * 3 * 254 B a řetěz C -> C+1 -> D -> D+1 -> 0: soubor vlastní všechny 4 bloky.
 */
static int fsmz_chain_empty_tail_body ( st_FX *fx )
{
    uint16_t c;
    TEST_ASSERT_EQ_INT ( fsmz_chain_setup ( fx, 3 * 254, &c ), 0 );
    const uint16_t d = c + 40;
    TEST_ASSERT_EQ_INT ( fsmz_update_dinfo_farea_bitmap ( &fx->disc, FSMZ_DINFO_BITMAP_SET, d, 2 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c, c + 1 ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, c + 1, d ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, d, d + 1 ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_set_link ( fx, d + 1, 0 ), 0 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int fc = find_file ( &s_map, "CHAIN" );
    TEST_ASSERT ( fc >= 0, "CHAIN" );
    TEST_ASSERT_EQ_INT ( s_map.owner[d + 1], fc );
    TEST_ASSERT_EQ_INT ( s_map.files[fc].blocks, 4 );
    return 0;
}

/** @brief FSMZ: soubor 03h s daty na násobek 254 B vlastní i prázdný poslední blok řetězu. */
static int test_map_fsmz_chain_03_empty_tail_block ( void )
{
    return run_fx ( FX_FSMZ, fsmz_chain_empty_tail_body );
}


/**
 * @brief Připraví díru o 1 bloku: A, H, B souvisle (po 1 bloku), H smazaný.
 *
 * @param fx Přípravek s FSMZ diskem.
 * @param[out] hole Blok díry (dřív H).
 * @param[out] b    Blok souboru B.
 * @return 0 = připraveno, 1 = chyba.
 */
static int fsmz_hole_setup ( st_FX *fx, uint16_t *hole, uint16_t *b )
{
    uint16_t s;
    int slot;
    if ( fsmz_put ( fx, "A", 256 ) != MZDSK_RES_OK ) return 1;
    if ( fsmz_put ( fx, "H", 256 ) != MZDSK_RES_OK ) return 1;
    if ( fsmz_put ( fx, "B", 256 ) != MZDSK_RES_OK ) return 1;
    if ( fsmz_find ( fx, "H", hole, &s, &slot ) != 0 ) return 1;
    if ( fsmz_find ( fx, "B", b, &s, &slot ) != 0 ) return 1;
    uint8_t name[] = { 'H', 0x0D };
    return ( fsmz_unlink_file ( &fx->disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK ) ? 0 : 1;
}


/**
 * @brief Tělo: soubor 04h zapsaný knihovnou vlastní index v díře a oba úseky za B.
 *
 * 129 záznamů = index + 2 úseky po 16 blocích = 33 bloků ve 2 fragmentech;
 * B svůj blok nepřijde.
 */
static int fsmz_indexed_body ( st_FX *fx )
{
    uint16_t hole, b;
    TEST_ASSERT_EQ_INT ( fsmz_hole_setup ( fx, &hole, &b ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_put_type ( fx, "RND", 129 * 32, 0x04 ), MZDSK_RES_OK );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int fr = find_file ( &s_map, "RND" );
    const int fb = find_file ( &s_map, "B" );
    TEST_ASSERT ( fr >= 0 && fb >= 0, "RND, B" );
    TEST_ASSERT_EQ_INT ( s_map.owner[hole], fr );
    TEST_ASSERT_EQ_INT ( s_map.owner[b], fb );
    for ( int k = 1; k <= 32; k++ ) TEST_ASSERT_EQ_INT ( s_map.owner[b + k], fr );
    TEST_ASSERT_EQ_INT ( s_map.owner[b + 33], PANEL_MAP_OWNER_NONE );
    TEST_ASSERT_EQ_INT ( s_map.files[fr].blocks, 33 );
    TEST_ASSERT_EQ_INT ( s_map.files[fr].fragments, 2 );
    return 0;
}

/** @brief FSMZ: soubor 04h vlastní indexový blok a úseky podle indexu. */
static int test_map_fsmz_indexed_04 ( void )
{
    return run_fx ( FX_FSMZ, fsmz_indexed_body );
}


/**
 * @brief Tělo: řetěz 03h zapsaný knihovnou: první blok v díře, další dva za B.
 */
static int fsmz_chain_written_body ( st_FX *fx )
{
    uint16_t hole, b;
    TEST_ASSERT_EQ_INT ( fsmz_hole_setup ( fx, &hole, &b ), 0 );
    TEST_ASSERT_EQ_INT ( fsmz_put_type ( fx, "SEQ", 600, 0x03 ), MZDSK_RES_OK );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    const int fs = find_file ( &s_map, "SEQ" );
    const int fb = find_file ( &s_map, "B" );
    TEST_ASSERT ( fs >= 0 && fb >= 0, "SEQ, B" );
    TEST_ASSERT_EQ_INT ( s_map.owner[hole], fs );
    TEST_ASSERT_EQ_INT ( s_map.owner[b], fb );
    TEST_ASSERT_EQ_INT ( s_map.owner[b + 1], fs );
    TEST_ASSERT_EQ_INT ( s_map.owner[b + 2], fs );
    TEST_ASSERT_EQ_INT ( s_map.files[fs].blocks, 3 );
    TEST_ASSERT_EQ_INT ( s_map.files[fs].fragments, 2 );
    return 0;
}

/** @brief FSMZ: řetěz 03h zapsaný knihovnou (přes díru) má v mapě všechny své bloky. */
static int test_map_fsmz_chain_03_written ( void )
{
    return run_fx ( FX_FSMZ, fsmz_chain_written_body );
}


/** @brief Tělo: součet counts[] FSMZ = block_count, used bez Over area. */
static int fsmz_counts_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( fsmz_put ( fx, "ONE", 600 ), MZDSK_RES_OK );
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( s_map.block_count, 160 * 16 );
    TEST_ASSERT_EQ_INT ( counts_sum ( &s_map ), s_map.block_count );
    TEST_ASSERT ( s_map.counts[MAP_BLOCK_OVER] > 0, "over area exists" );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_META], 1 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_DIR], 8 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_FILE], 3 );

    const int used = panel_map_used_count ( &s_map );
    TEST_ASSERT_EQ_INT ( used, s_map.block_count - s_map.counts[MAP_BLOCK_FREE] - s_map.counts[MAP_BLOCK_OVER] );

    /* pruh: segment Over area je poslední a v bajtech */
    const st_PANEL_MAP_LAYOUT_SEGMENT *last = &s_map.layout_segments[s_map.layout_segment_count - 1];
    TEST_ASSERT_EQ_INT ( last->type, MAP_BLOCK_OVER );
    TEST_ASSERT_EQ_INT ( (int) last->size_bytes, s_map.counts[MAP_BLOCK_OVER] * 256 );
    TEST_ASSERT_EQ_INT ( (int) s_map.layout_total_bytes, s_map.block_count * 256 );
    return 0;
}

/** @brief FSMZ: součet counts[] == block_count; panel_map_used_count() nezapočítá Over area. */
static int test_map_counts_sum_fsmz_over_area ( void )
{
    return run_fx ( FX_FSMZ, fsmz_counts_body );
}


/**
 * @brief Tělo: M7: volné buňky pod souborovou oblastí FSMZ jsou System, ne Free; pole DINFO modelu.
 *
 * Čerstvý formát: blok 0 bez platné IPLPRO a volné buňky 1-14 a 24-47
 * knihovna hlásí jako FSMZ_BLOCK_FREE; model je dá do System (oblast
 * mimo soubory, šrafa Info), takže Free = jen volné bloky farea .. blocks-1.
 */
static int fsmz_free_below_farea_body ( st_FX *fx )
{
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT ( s_map.fsmz_has_dinfo, "DINFO fields" );
    TEST_ASSERT_EQ_INT ( s_map.fsmz_farea, 48 );
    TEST_ASSERT_EQ_INT ( s_map.fsmz_last_block, 2047 );
    TEST_ASSERT_EQ_INT ( s_map.fsmz_dinfo_used, 48 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_FREE], 1999 );
    for ( int b = 0; b < 48; b++ ) {
        TEST_ASSERT ( s_map.blocks[b] != MAP_BLOCK_FREE, "no Free below farea" );
    }
    TEST_ASSERT_EQ_INT ( s_map.blocks[0], MAP_BLOCK_SYSTEM );
    TEST_ASSERT_EQ_INT ( s_map.blocks[1], MAP_BLOCK_SYSTEM );
    TEST_ASSERT_EQ_INT ( s_map.blocks[15], MAP_BLOCK_META );
    TEST_ASSERT_EQ_INT ( s_map.blocks[16], MAP_BLOCK_DIR );
    TEST_ASSERT_EQ_INT ( s_map.blocks[47], MAP_BLOCK_SYSTEM );
    TEST_ASSERT_EQ_INT ( s_map.blocks[48], MAP_BLOCK_FREE );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_SYSTEM], 48 - 1 - 8 );

    st_PANEL_MAP_FS_USAGE u;
    TEST_ASSERT ( panel_map_fs_usage ( &s_map, &u ), "usage" );
    TEST_ASSERT_EQ_INT ( u.free, s_map.counts[MAP_BLOCK_FREE] );
    TEST_ASSERT_EQ_INT ( u.total, u.system + u.used + u.free + u.reserved + u.bad );
    return 0;
}

/** @brief FSMZ (M7): counts[MAP_BLOCK_FREE] == 1999, žádný blok < farea (48) není Free. */
static int test_map_fsmz_free_below_farea_is_system ( void )
{
    return run_fx ( FX_FSMZ, fsmz_free_below_farea_body );
}


/** @brief Tělo: panel_map_fs_usage() bez načtené mřížky (Boot only) vrací false. */
static int fs_usage_boot_only_body ( st_FX *fx )
{
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    st_PANEL_MAP_FS_USAGE u;
    memset ( &u, 0x55, sizeof ( u ) );
    TEST_ASSERT ( !panel_map_fs_usage ( &s_map, &u ), "boot only has no FS usage" );
    TEST_ASSERT ( !u.valid, "invalid" );
    TEST_ASSERT_EQ_INT ( u.total, 0 );
    TEST_ASSERT ( !panel_map_fs_usage ( NULL, &u ), "NULL map" );
    TEST_ASSERT ( !panel_map_fs_usage ( &s_map, NULL ), "NULL out" );
    return 0;
}

/** @brief panel_map_fs_usage(): Boot only, NULL model i NULL výstup = false, výstup vynulovaný. */
static int test_map_fs_usage_invalid ( void )
{
    return run_fx ( FX_BOOT_ONLY, fs_usage_boot_only_body );
}


/* ===================================================================
 *  MRS
 * =================================================================== */


/**
 * @brief Zapíše MRS soubor (přípona DAT) přes konfiguraci z detekce.
 *
 * @param fx   Přípravek s MRS diskem.
 * @param name Jméno (max 8 znaků).
 * @param size Velikost v bajtech (max 8192).
 * @return Výsledek fsmrs_write_file().
 */
static en_MZDSK_RES mrs_put ( st_FX *fx, const char *name, uint32_t size )
{
    static uint8_t buf[8192];
    uint8_t fname[8];
    memset ( fname, ' ', sizeof ( fname ) );
    memcpy ( fname, name, strlen ( name ) );
    return fsmrs_write_file ( &fx->detect.mrs_config, fname, (const uint8_t *) "DAT", 0x1200, 0x1200, buf, size );
}


/** @brief Tělo: vlastník MRS bloku podle hodnoty FAT, FAT 2 bloky, adresář 7. */
static int mrs_owner_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( mrs_put ( fx, "FIRST", 3 * 512 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mrs_put ( fx, "SECOND", 2 * 512 ), MZDSK_RES_OK );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( s_map.block_count, FSMRS_COUNT_BLOCKS );
    TEST_ASSERT_EQ_INT ( (int) s_map.block_size, 512 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_META], 2 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_DIR], 7 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_SYSTEM], 36 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_FILE], 5 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_NOT_ON_DISK], 0 );
    TEST_ASSERT_EQ_INT ( counts_sum ( &s_map ), FSMRS_COUNT_BLOCKS );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 2 );

    const uint8_t *fat = fx->detect.mrs_config.fat;
    int owned = 0;
    for ( int b = 0; b < s_map.block_count; b++ ) {
        const uint8_t v = fat[b];
        if ( v >= 1 && v < FSMRS_FAT_FAT ) {
            TEST_ASSERT ( s_map.owner[b] >= 0, "file block has an owner" );
            TEST_ASSERT_EQ_INT ( s_map.files[s_map.owner[b]].key.id, v );
            owned++;
        } else {
            TEST_ASSERT_EQ_INT ( s_map.owner[b], PANEL_MAP_OWNER_NONE );
        }
    }
    TEST_ASSERT_EQ_INT ( owned, 5 );

    const int f = find_file ( &s_map, "FIRST.DAT" );
    TEST_ASSERT ( f >= 0, "FIRST.DAT" );
    TEST_ASSERT_EQ_INT ( s_map.files[f].blocks, 3 );
    TEST_ASSERT_EQ_INT ( s_map.files[f].key.user, -1 );

    /* převod MRS bloku 88: stopa 9, sektor 8 */
    char buf[32];
    TEST_ASSERT ( panel_map_block_location ( &s_map, &fx->disc, 88, buf, sizeof ( buf ) ), "location" );
    TEST_ASSERT_EQ_STR ( buf, "9 / 8" );
    return 0;
}

/** @brief MRS: owner[] podle FAT (file_id), FAT 2 bloky, Directory 7, System 36. */
static int test_map_mrs_owner_from_fat ( void )
{
    return run_fx ( FX_MRS, mrs_owner_body );
}


/** @brief Tělo: MRS na obrazu se 134 stopami, bloky za koncem obrazu jsou "Not on disk". */
static int mrs_short_body ( st_FX *fx )
{
    TEST_ASSERT_NOT_NULL ( fx->disc.tracks_rules );
    TEST_ASSERT_EQ_INT ( fx->disc.tracks_rules->total_tracks, 134 );

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT_EQ_INT ( s_map.block_count, FSMRS_COUNT_BLOCKS );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_NOT_ON_DISK], 234 );
    TEST_ASSERT_EQ_INT ( s_map.blocks[1205], MAP_BLOCK_FREE );
    TEST_ASSERT_EQ_INT ( s_map.blocks[1206], MAP_BLOCK_NOT_ON_DISK );
    TEST_ASSERT_EQ_INT ( s_map.blocks[1439], MAP_BLOCK_NOT_ON_DISK );
    TEST_ASSERT_EQ_INT ( counts_sum ( &s_map ), FSMRS_COUNT_BLOCKS );
    TEST_ASSERT_EQ_INT ( panel_map_used_count ( &s_map ),
                         FSMRS_COUNT_BLOCKS - s_map.counts[MAP_BLOCK_FREE] - 234 );

    char buf[32];
    TEST_ASSERT ( !panel_map_block_location ( &s_map, &fx->disc, 1300, buf, sizeof ( buf ) ),
                  "block outside the image has no location" );

    const st_PANEL_MAP_LAYOUT_SEGMENT *last = &s_map.layout_segments[s_map.layout_segment_count - 1];
    TEST_ASSERT_EQ_INT ( last->type, MAP_BLOCK_NOT_ON_DISK );
    TEST_ASSERT_EQ_INT ( (int) last->size_bytes, 234 * 512 );
    return 0;
}

/** @brief MRS 134 stop: bloky, jejichž stopa v obraze není, jsou MAP_BLOCK_NOT_ON_DISK (234). */
static int test_map_mrs_short_image_not_on_disk ( void )
{
    return run_fx ( FX_MRS_SHORT, mrs_short_body );
}


/* ===================================================================
 *  BOOT_ONLY a řádky USAGE
 * =================================================================== */


/**
 * @brief Tělo: disk jen s boot stopou: počty z boot řady, mřížka prázdná, řádky USAGE z boot řady.
 *
 * IPLPRO s bootstrapem 512 B od bloku 1: blok 0 System, bloky 1-2
 * Bootstrap, zbylých 13 Free.
 */
static int boot_only_body ( st_FX *fx )
{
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

    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );
    TEST_ASSERT ( s_map.has_boot_map, "boot row" );
    TEST_ASSERT_EQ_INT ( s_map.fs_type, MZDSK_FS_BOOT_ONLY );
    TEST_ASSERT_EQ_INT ( s_map.block_count, 0 );
    TEST_ASSERT_EQ_INT ( s_map.boot_block_count, PANEL_MAP_BOOT_BLOCKS );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_SYSTEM], 1 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_BOOTSTRAP], 2 );
    TEST_ASSERT_EQ_INT ( s_map.counts[MAP_BLOCK_FREE], 13 );
    TEST_ASSERT_EQ_INT ( counts_sum ( &s_map ), PANEL_MAP_BOOT_BLOCKS );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 0 );

    st_PANEL_MAP_USAGE_ROW rows[PANEL_MAP_MAX_LAYOUT_SEGMENTS];
    const int n = panel_map_usage_rows ( &s_map, rows, PANEL_MAP_MAX_LAYOUT_SEGMENTS );
    TEST_ASSERT_EQ_INT ( n, 3 );
    TEST_ASSERT_EQ_INT ( rows[0].type, MAP_BLOCK_SYSTEM );
    TEST_ASSERT_EQ_INT ( rows[0].value, 1 );
    TEST_ASSERT ( !rows[0].is_tracks, "System counts blocks" );
    TEST_ASSERT_EQ_INT ( rows[1].type, MAP_BLOCK_BOOTSTRAP );
    TEST_ASSERT_EQ_INT ( rows[1].value, 2 );
    TEST_ASSERT_EQ_INT ( rows[2].type, MAP_BLOCK_FREE );
    TEST_ASSERT_EQ_INT ( rows[2].value, 13 );
    return 0;
}

/** @brief BOOT_ONLY: counts[] a řádky USAGE z 16 bloků boot řady (M6). */
static int test_map_boot_only_counts ( void )
{
    return run_fx ( FX_BOOT_ONLY, boot_only_body );
}


/**
 * @brief Tělo: řádky USAGE CP/M: pořadí spec, System jako rezervované stopy, jen nenulové počty.
 */
static int usage_rows_cpm_body ( st_FX *fx )
{
    TEST_ASSERT_EQ_INT ( cpm_put ( fx, "ONE", 3000 ), MZDSK_RES_OK );
    panel_map_load ( &s_map, &fx->disc, &fx->detect );
    TEST_ASSERT ( s_map.is_loaded, "loaded" );

    st_PANEL_MAP_USAGE_ROW rows[PANEL_MAP_MAX_LAYOUT_SEGMENTS];
    const int n = panel_map_usage_rows ( &s_map, rows, PANEL_MAP_MAX_LAYOUT_SEGMENTS );
    TEST_ASSERT_EQ_INT ( n, 4 );
    TEST_ASSERT_EQ_INT ( rows[0].type, MAP_BLOCK_SYSTEM );
    TEST_ASSERT ( rows[0].is_tracks, "CP/M System = reserved tracks" );
    TEST_ASSERT_EQ_INT ( rows[0].value, s_map.system_tracks );
    TEST_ASSERT_EQ_INT ( rows[1].type, MAP_BLOCK_DIR );
    TEST_ASSERT_EQ_INT ( rows[1].value, s_map.counts[MAP_BLOCK_DIR] );
    TEST_ASSERT_EQ_INT ( rows[2].type, MAP_BLOCK_FILE );
    TEST_ASSERT_EQ_INT ( rows[2].value, s_map.counts[MAP_BLOCK_FILE] );
    TEST_ASSERT_EQ_INT ( rows[3].type, MAP_BLOCK_FREE );
    TEST_ASSERT_EQ_INT ( rows[1].value + rows[2].value + rows[3].value, s_map.block_count );

    /* málo místa: jen první řádky, NULL a nulové místo = 0 */
    TEST_ASSERT_EQ_INT ( panel_map_usage_rows ( &s_map, rows, 2 ), 2 );
    TEST_ASSERT_EQ_INT ( rows[1].type, MAP_BLOCK_DIR );
    TEST_ASSERT_EQ_INT ( panel_map_usage_rows ( &s_map, NULL, 9 ), 0 );
    TEST_ASSERT_EQ_INT ( panel_map_usage_rows ( NULL, rows, 9 ), 0 );
    return 0;
}

/** @brief Řádky USAGE z modelu (M3): pořadí, rezervované stopy CP/M, vynechání nul. */
static int test_map_usage_rows_cpm ( void )
{
    return run_fx ( FX_CPM_SD, usage_rows_cpm_body );
}


/* ===================================================================
 *  Bez disku
 * =================================================================== */


/** @brief Velikost buňky mřížky z plochy a počtu bloků. */
static int test_map_grid_cell_px ( void )
{
    int cols = 0;
    int s = panel_map_grid_cell_px ( 731.0f, 540.0f, 351, 0, &cols );
    TEST_ASSERT ( s >= 10 && s <= 28, "cell in 10..28" );
    TEST_ASSERT ( cols >= 1, "columns" );
    TEST_ASSERT ( cols * ( s + 2 ) <= 731, "columns fit the width" );
    TEST_ASSERT_EQ_INT ( s, 28 );
    TEST_ASSERT_EQ_INT ( cols, 24 );

    s = panel_map_grid_cell_px ( 731.0f, 540.0f, 1440, 9, &cols );
    TEST_ASSERT ( s >= 10 && s <= 28, "MRS cell" );
    TEST_ASSERT_EQ_INT ( cols % 9, 0 );
    TEST_ASSERT ( cols * ( s + 2 ) <= 731, "MRS columns fit" );

    s = panel_map_grid_cell_px ( 731.0f, 540.0f, 2048, 16, &cols );
    TEST_ASSERT_EQ_INT ( cols % 16, 0 );
    TEST_ASSERT ( cols * ( s + 2 ) <= 731, "FSMZ columns fit" );

    /* vzorec dá buňku, se kterou by mřížka přetekla výšku: buňka se zmenší, až se vejde */
    s = panel_map_grid_cell_px ( 687.0f, 594.0f, 2048, 16, &cols );
    TEST_ASSERT_EQ_INT ( cols % 16, 0 );
    TEST_ASSERT ( ( ( 2048 + cols - 1 ) / cols ) * ( s + 2 ) - 2 <= 594, "FSMZ grid fits the height" );
    TEST_ASSERT ( cols * ( s + 2 ) <= 687, "FSMZ columns fit after shrinking" );
    TEST_ASSERT_EQ_INT ( s, 11 );

    /* mnoho bloků: nejmenší buňka, mřížka se posouvá */
    s = panel_map_grid_cell_px ( 731.0f, 540.0f, 4096, 0, &cols );
    TEST_ASSERT_EQ_INT ( s, 10 );
    TEST_ASSERT_EQ_INT ( cols, 731 / 12 );

    /* úzká plocha: aspoň jeden sloupec, bez zaokrouhlení na stopu pod šířkou stopy */
    s = panel_map_grid_cell_px ( 20.0f, 540.0f, 1440, 9, &cols );
    TEST_ASSERT_EQ_INT ( cols, 1 );
    s = panel_map_grid_cell_px ( 0.0f, 0.0f, 0, 0, NULL );
    TEST_ASSERT ( s >= 10 && s <= 28, "degenerate input" );
    return 0;
}


/** @brief Popisky typů pro USAGE a pruh (msgid, překlad až v renderu). */
static int test_map_type_labels ( void )
{
    TEST_ASSERT_EQ_STR ( panel_map_type_label ( MAP_BLOCK_META, MZDSK_FS_MRS ), "FAT" );
    TEST_ASSERT_EQ_STR ( panel_map_type_label ( MAP_BLOCK_META, MZDSK_FS_FSMZ ), "Metadata" );
    TEST_ASSERT_EQ_STR ( panel_map_type_label ( MAP_BLOCK_FILE, MZDSK_FS_CPM ), "Files" );
    TEST_ASSERT_EQ_STR ( panel_map_type_label ( MAP_BLOCK_OVER, MZDSK_FS_FSMZ ), "Over area" );
    TEST_ASSERT_EQ_STR ( panel_map_type_label ( MAP_BLOCK_NOT_ON_DISK, MZDSK_FS_MRS ), "Not on disk" );
    TEST_ASSERT_EQ_STR ( panel_map_type_label ( (en_MAP_BLOCK_TYPE) 99, MZDSK_FS_MRS ), "Unknown" );
    return 0;
}


/**
 * @brief Šířky segmentů pruhu (panel_map_bar_widths()): poměr, minimum, zbytek nejširšímu, nulový součet, jeden segment.
 *
 * Šířky v testu vycházejí na celé px, porovnávají se jako int.
 */
static int test_map_bar_widths ( void )
{
    float w[3];

    /* v poměru velikostí */
    const uint64_t prop[2] = { 1, 3 };
    panel_map_bar_widths ( prop, 2, 100.0f, 4.0f, w );
    TEST_ASSERT_EQ_INT ( (int) w[0], 25 );
    TEST_ASSERT_EQ_INT ( (int) w[1], 75 );

    /* malý segment dostane minimum, přídavek se ubere nejširšímu */
    const uint64_t tiny[2] = { 1, 999 };
    panel_map_bar_widths ( tiny, 2, 100.0f, 4.0f, w );
    TEST_ASSERT_EQ_INT ( (int) w[0], 4 );
    TEST_ASSERT_EQ_INT ( (int) w[1], 96 );

    /* zbytek po zaokrouhlení dolů jde nejširšímu (při shodě prvnímu) */
    const uint64_t thirds[3] = { 1, 1, 1 };
    panel_map_bar_widths ( thirds, 3, 100.0f, 0.0f, w );
    TEST_ASSERT_EQ_INT ( (int) w[0], 34 );
    TEST_ASSERT_EQ_INT ( (int) w[1], 33 );
    TEST_ASSERT_EQ_INT ( (int) w[2], 33 );
    const uint64_t big_last[3] = { 1, 1, 5 };
    panel_map_bar_widths ( big_last, 3, 100.0f, 4.0f, w );
    TEST_ASSERT_EQ_INT ( (int) w[0], 14 );
    TEST_ASSERT_EQ_INT ( (int) w[1], 14 );
    TEST_ASSERT_EQ_INT ( (int) w[2], 72 );

    /* nulový součet a nulová šířka pruhu: všechny šířky 0 */
    const uint64_t zero[2] = { 0, 0 };
    w[0] = w[1] = 9.0f;
    panel_map_bar_widths ( zero, 2, 100.0f, 4.0f, w );
    TEST_ASSERT_EQ_INT ( (int) w[0], 0 );
    TEST_ASSERT_EQ_INT ( (int) w[1], 0 );
    panel_map_bar_widths ( prop, 2, 0.0f, 4.0f, w );
    TEST_ASSERT_EQ_INT ( (int) w[0], 0 );
    TEST_ASSERT_EQ_INT ( (int) w[1], 0 );

    /* segment s nulovou velikostí se nekreslí ani s minimem */
    const uint64_t gap[2] = { 0, 5 };
    panel_map_bar_widths ( gap, 2, 50.0f, 4.0f, w );
    TEST_ASSERT_EQ_INT ( (int) w[0], 0 );
    TEST_ASSERT_EQ_INT ( (int) w[1], 50 );

    /* jeden segment zabere celou šířku */
    const uint64_t one[1] = { 7 };
    panel_map_bar_widths ( one, 1, 123.0f, 4.0f, w );
    TEST_ASSERT_EQ_INT ( (int) w[0], 123 );
    return 0;
}


/**
 * @brief Krytí ztlumené buňky podle typu (R04): soubory 40 %, struktury 70 %, volno a šrafa 100 %.
 */
static int test_map_dim_alpha_by_type ( void )
{
    TEST_ASSERT_EQ_INT ( panel_map_dim_alpha_pct ( MAP_BLOCK_FILE ), PANEL_MAP_DIM_ALPHA_PCT );
    TEST_ASSERT_EQ_INT ( PANEL_MAP_DIM_ALPHA_PCT, 40 );
    TEST_ASSERT_EQ_INT ( PANEL_MAP_DIM_STRUCT_ALPHA_PCT, 70 );
    const en_MAP_BLOCK_TYPE structs[] = {
        MAP_BLOCK_SYSTEM, MAP_BLOCK_RESERVED, MAP_BLOCK_META, MAP_BLOCK_DIR, MAP_BLOCK_BOOTSTRAP, MAP_BLOCK_BAD,
    };
    for ( size_t i = 0; i < sizeof ( structs ) / sizeof ( structs[0] ); i++ ) {
        TEST_ASSERT_EQ_INT ( panel_map_dim_alpha_pct ( structs[i] ), PANEL_MAP_DIM_STRUCT_ALPHA_PCT );
    }
    TEST_ASSERT_EQ_INT ( panel_map_dim_alpha_pct ( MAP_BLOCK_FREE ), 100 );
    TEST_ASSERT_EQ_INT ( panel_map_dim_alpha_pct ( MAP_BLOCK_OVER ), 100 );
    TEST_ASSERT_EQ_INT ( panel_map_dim_alpha_pct ( MAP_BLOCK_NOT_ON_DISK ), 100 );
    return 0;
}


/** @brief Disk bez rozpoznaného FS: model se nenačte a výběr nejde nastavit. */
static int test_map_unknown_fs_not_loaded ( void )
{
    st_MZDSK_DETECT_RESULT detect;
    memset ( &detect, 0, sizeof ( detect ) );
    detect.type = MZDSK_FS_UNKNOWN;
    st_MZDSK_DISC disc;
    memset ( &disc, 0, sizeof ( disc ) );
    memset ( &s_map, 0, sizeof ( s_map ) );
    panel_map_load ( &s_map, &disc, &detect );
    TEST_ASSERT ( !s_map.is_loaded, "not loaded" );
    TEST_ASSERT_EQ_INT ( s_map.block_count, 0 );
    TEST_ASSERT_EQ_INT ( s_map.file_total, 0 );
    TEST_ASSERT ( !panel_map_select_block ( &s_map, 0 ), "no block" );
    TEST_ASSERT ( !panel_map_select_file ( &s_map, 0 ), "no file" );
    TEST_ASSERT_EQ_INT ( panel_map_used_count ( &s_map ), 0 );
    return 0;
}


int main ( void )
{
    memory_driver_init ();
    TEST_INIT ();

    RUN_TEST ( test_map_cpm_owner_and_files );
    RUN_TEST ( test_map_cpm_shared_block_first_owner );
    RUN_TEST ( test_map_cpm_attr_bits_in_name );
    RUN_TEST ( test_map_cpm_system_tracks );
    RUN_TEST ( test_map_layout_bytes_cpm );
    RUN_TEST ( test_map_fsmz_owner_from_block_size );
    RUN_TEST ( test_map_fsmz_shared_block_first_owner );
    RUN_TEST ( test_map_fsmz_run_truncated_at_next_start );
    RUN_TEST ( test_map_fsmz_chain_03_distant_block );
    RUN_TEST ( test_map_fsmz_chain_03_stale_falls_back );
    RUN_TEST ( test_map_fsmz_chain_03_loop_guard );
    RUN_TEST ( test_map_fsmz_chain_03_length_limit );
    RUN_TEST ( test_map_fsmz_chain_03_empty_tail_block );
    RUN_TEST ( test_map_fsmz_chain_03_written );
    RUN_TEST ( test_map_fsmz_indexed_04 );
    RUN_TEST ( test_map_counts_sum_fsmz_over_area );
    RUN_TEST ( test_map_fsmz_free_below_farea_is_system );
    RUN_TEST ( test_map_fs_usage_invalid );
    RUN_TEST ( test_map_mrs_owner_from_fat );
    RUN_TEST ( test_map_mrs_short_image_not_on_disk );
    RUN_TEST ( test_map_palette_neighbours_differ );
    RUN_TEST ( test_map_palette_variety );
    RUN_TEST ( test_map_selection_survives_refresh );
    RUN_TEST ( test_map_selection_cleared_when_file_gone );
    RUN_TEST ( test_map_select_block_free_clears );
    RUN_TEST ( test_map_select_step );
    RUN_TEST ( test_map_select_step_no_files );
    RUN_TEST ( test_map_block_location_spans_tracks );
    RUN_TEST ( test_map_pcpm80_track_order );
    RUN_TEST ( test_map_pcpm80_10_track_order );
    RUN_TEST ( test_map_boot_only_counts );
    RUN_TEST ( test_map_usage_rows_cpm );
    RUN_TEST ( test_map_grid_cell_px );
    RUN_TEST ( test_map_type_labels );
    RUN_TEST ( test_map_bar_widths );
    RUN_TEST ( test_map_dim_alpha_by_type );
    RUN_TEST ( test_map_unknown_fs_not_loaded );

    TEST_SUMMARY ();
}
