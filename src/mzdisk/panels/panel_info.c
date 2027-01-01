/**
 * @file panel_info.c
 * @brief Naplnění datového modelu informačního panelu z disku a z modelu Block Map.
 *
 * Geometrie se čte z disc->tracks_rules, obsazenost FS z modelu mapy
 * (panel_map_fs_usage(), stejný zdroj jako Block Map), bootstrap jednou
 * pro všechny FS přes panel_boot_read_summary() (stejné čtení jako Boot
 * Sector), DPB a sloty adresáře CP/M a LAYOUT MRS z disku. Texty modelu
 * jsou msgid (N_()) nebo hotové překlady výkladu DPB (ngettext()).
 *
 * Pro render (panel_info_imgui.cpp) skládá z modelu řádky karet bez ImGui:
 * řádky obsazenosti a pruhu (panel_info_usage_rows()), LAYOUT
 * (panel_info_layout_rows()), dvojice DIRECTORY SLOTS
 * (panel_info_slot_pairs()), popisky pro šířku sloupce
 * (panel_info_card_labels()) a text velikosti (panel_info_size_text()).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include <stdio.h>
#include "panel_info.h"
#include "panel_boot.h"
#include "i18n.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk_tools.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"


/**
 * @brief Dekóduje velikost sektoru z en_DSK_SECTOR_SIZE na bajty.
 *
 * @param ssize Kód velikosti sektoru z DSK.
 * @return Velikost sektoru v bajtech (128 << ssize).
 */
static uint16_t decode_sector_size ( en_DSK_SECTOR_SIZE ssize )
{
    return (uint16_t) ( 128 << (uint8_t) ssize );
}


/**
 * @brief Naplní geometrii, track rules a celkovou velikost z disc->tracks_rules.
 *
 * Inverze skupiny stop: stopy 16x256 B (FSMZ, boot) vždy, ostatní, má-li
 * FS invertovaná data všech stop (mzdsk_detect_all_tracks_inverted(): MRS,
 * P-CP/M80 10x512).
 *
 * @param data   Výstupní model.
 * @param disc   Otevřený disk; bez tracks_rules zůstane geometrie nulová.
 * @param detect Výsledek detekce FS; NULL = inverze jen podle geometrie.
 */
static void load_geometry ( st_PANEL_INFO_DATA *data, st_MZDSK_DISC *disc, const st_MZDSK_DETECT_RESULT *detect )
{
    st_DSK_TOOLS_TRACKS_RULES_INFO *tr = disc->tracks_rules;
    if ( !tr ) return;

    data->total_tracks = tr->total_tracks;
    data->unformatted_tracks = tr->unformatted_tracks;
    data->sides = tr->sides;
    data->rule_count = ( tr->count_rules > PANEL_INFO_MAX_RULES )
                       ? PANEL_INFO_MAX_RULES
                       : (int) tr->count_rules;

    data->total_size_bytes = 0;

    for ( int i = 0; i < data->rule_count; i++ ) {
        st_DSK_TOOLS_TRACK_RULE_INFO *r = &tr->rule[i];
        data->rules[i].from_track = r->from_track;
        data->rules[i].count_tracks = r->count_tracks;
        data->rules[i].sectors = r->sectors;
        data->rules[i].sector_size = decode_sector_size ( r->ssize );
        data->rules[i].is_inverted = ( r->sectors == 16 && r->ssize == DSK_SECTOR_SIZE_256 )
                                     || mzdsk_detect_all_tracks_inverted ( detect );

        data->total_size_bytes += (uint32_t) r->count_tracks * r->sectors * data->rules[i].sector_size;
    }
}


/**
 * @brief Naplní kartu bootstrapu: jednou pro všechny FS s boot stopou FSMZ (oprava vady 1).
 *
 * Karta existuje, má-li disk boot stopu FSMZ (mzboot_track == 1), i když
 * hlavička IPLPRO platná není. Hlavičku a typ čte panel_boot_read_summary()
 * stejně jako Boot Sector (final M1 D5): DINFO (kvůli "Over FSMZ") se bere
 * jen na FS FSMZ, Boot only, CP/M a MRS DINFO nemají (oprava vady 3: Boot
 * only bez statistik z nevalidního DINFO).
 *
 * @param data Výstupní model (has_boot_card, boot_*; fs_type už nastavený).
 * @param disc Otevřený disk.
 * @note Vedlejší efekt: čtení bloku 0 (a u FSMZ bloku 15).
 */
static void load_boot ( st_PANEL_INFO_DATA *data, st_MZDSK_DISC *disc )
{
    const st_DSK_TOOLS_TRACKS_RULES_INFO *tr = disc->tracks_rules;
    if ( !tr || tr->mzboot_track != 1 ) return;
    data->has_boot_card = true;

    st_PANEL_BOOT_SUMMARY sum;
    panel_boot_read_summary ( disc, data->fs_type, &sum );
    if ( !sum.readable ) {
        data->boot_unreadable = true;
        return;
    }
    if ( !sum.valid ) return;

    data->boot_valid = true;
    memcpy ( data->boot_name, sum.name, sizeof ( data->boot_name ) );
    memcpy ( data->mz_boot_name, sum.mz_name, sizeof ( data->mz_boot_name ) );
    data->mz_boot_name_len = sum.mz_name_len;
    data->boot_size_bytes = sum.fsize;
    data->boot_start_block = sum.block;
    data->boot_blocks = sum.block_count;
    data->boot_type_msgid = sum.type_msgid;
}


/**
 * @brief Naplní obsazenost a FSMZ pole z modelu mapy.
 *
 * Upozornění K01 (fsmz_dinfo_mismatch) porovná čítač DINFO `used`
 * s farea + počtem všech bitů bitmapy (fsmz_bitmap_used, vzorec
 * fsmz_tool_repair_dinfo()), ne se System + Used: obsazený bit bloku
 * `blocks` je ve výpisu Reserved, ale repair ho do `used` počítá, takže
 * po Repair upozornění vždy zmizí.
 *
 * @param data Výstupní model (fs_type už nastavený).
 * @param map  Model mapy; NULL = bez obsazenosti (fs_unreadable zůstane false).
 */
static void load_usage ( st_PANEL_INFO_DATA *data, const st_PANEL_MAP_DATA *map )
{
    if ( data->fs_type == MZDSK_FS_FSMZ ) data->fsmz_dir_total = FSMZ_MAX_DIR_ITEMS;
    if ( !map ) return;

    data->has_usage = panel_map_fs_usage ( map, &data->usage );
    if ( data->has_usage ) data->block_size = map->block_size;

    const bool recognized = ( data->fs_type == MZDSK_FS_FSMZ || data->fs_type == MZDSK_FS_CPM
                              || data->fs_type == MZDSK_FS_MRS );
    data->fs_unreadable = recognized && !data->has_usage;

    if ( data->fs_type == MZDSK_FS_FSMZ && data->has_usage ) {
        data->fsmz_farea = map->fsmz_farea;
        data->fsmz_last_block = map->fsmz_last_block;
        data->fsmz_dinfo_used = map->fsmz_dinfo_used;
        data->fsmz_bitmap_used = map->fsmz_farea + map->fsmz_bitmap_bits;
        /* čítač DINFO má být farea + všechny bity bitmapy (vzorec repair), K01;
           bit bloku `blocks` se počítá, přestože je ve výpisu Reserved */
        data->fsmz_dinfo_mismatch = ( data->fsmz_dinfo_used != data->fsmz_bitmap_used );
        data->fsmz_dir_used = map->file_total;
    }
}


/**
 * @brief Naplní CP/M údaje: kopii DPB, variantu presetu a obsazení adresářových slotů.
 *
 * @param data   Výstupní model.
 * @param disc   Otevřený disk (čtení adresáře pro mzdsk_cpm_get_dir_stats()).
 * @param detect Výsledek auto-detekce (DPB a formát).
 * @post has_cpm_dpb == true; has_cpm_dir_stats podle úspěchu čtení.
 */
static void load_cpm_info ( st_PANEL_INFO_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect )
{
    data->has_cpm_dpb = true;
    data->cpm_dpb = detect->cpm_dpb;
    data->has_cpm_dir_stats = ( mzdsk_cpm_get_dir_stats ( disc, &data->cpm_dpb, &data->cpm_dir_stats ) == MZDSK_RES_OK );

    switch ( detect->cpm_format ) {
        case MZDSK_CPM_FORMAT_SD: data->variant_msgid = N_( "SD (Lamac)" ); break;
        case MZDSK_CPM_FORMAT_HD: data->variant_msgid = N_( "HD (Lucky-Soft)" ); break;
        case MZDSK_CPM_FORMAT_PCPM80: data->variant_msgid = N_( "P-CP/M80 (Sharp)" ); break;
        case MZDSK_CPM_FORMAT_PCPM80_10: data->variant_msgid = N_( "P-CP/M80 10x512 (Sharp)" ); break;
        default:                  data->variant_msgid = N_( "Custom" ); break;
    }
}


/**
 * @brief Naplní MRS LAYOUT (rozsahy FAT, adresáře a dat) a sloty adresáře z fsmrs_init() nad diskem.
 *
 * Konfigurace se čte znovu (fat_block z detekce), aby Info odpovídalo disku
 * i po zápisu. Poslední datový blok je nejvyšší blok, jehož stopa
 * (fsmrs_block2trsec()) v obraze je (jako MAP_BLOCK_NOT_ON_DISK mapy).
 *
 * @param data   Výstupní model (has_mrs_info, mrs_*).
 * @param disc   Otevřený disk.
 * @param detect Výsledek auto-detekce (mrs_config.fat_block).
 * @note Vedlejší efekt: čtení FAT a adresáře MRS.
 */
static void load_mrs_info ( st_PANEL_INFO_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect )
{
    st_FSMRS_CONFIG cfg;
    if ( fsmrs_init ( disc, detect->mrs_config.fat_block, &cfg ) != MZDSK_RES_OK ) return;

    data->has_mrs_info = true;
    data->mrs_fat_first = cfg.fat_block;
    data->mrs_fat_last = cfg.fat_block + cfg.fat_sectors - 1;
    data->mrs_dir_first = cfg.dir_block;
    data->mrs_dir_last = cfg.dir_block + cfg.dir_sectors - 1;
    data->mrs_data_first = cfg.data_block;
    data->mrs_files_used = cfg.used_files;
    data->mrs_files_usable = cfg.usable_files;
    data->mrs_files_total = cfg.max_files;

    const int image_tracks = disc->tracks_rules ? (int) disc->tracks_rules->total_tracks : -1;
    int last = FSMRS_COUNT_BLOCKS - 1;
    while ( last > 0 && image_tracks >= 0
            && ( ( fsmrs_block2trsec ( (uint16_t) last ) >> 8 ) & 0xFF ) >= image_tracks ) {
        last--;
    }
    data->mrs_data_last = last;
}


void panel_info_load ( st_PANEL_INFO_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                       const st_PANEL_MAP_DATA *map )
{
    memset ( data, 0, sizeof ( *data ) );

    data->fs_type = detect->type;

    load_geometry ( data, disc, detect );
    load_usage ( data, map );

    switch ( detect->type ) {
        case MZDSK_FS_FSMZ:
            data->variant_msgid = N_( "MZ-BASIC" );
            break;
        case MZDSK_FS_CPM:
            load_cpm_info ( data, disc, detect );
            break;
        case MZDSK_FS_MRS:
            load_mrs_info ( data, disc, detect );
            break;
        default:
            break;
    }

    load_boot ( data, disc );

    data->is_loaded = true;
}


void panel_info_percents ( const int *values, int n, int *pct )
{
    if ( !values || !pct || n <= 0 ) return;

    int64_t sum = 0;
    for ( int i = 0; i < n; i++ ) {
        pct[i] = 0;
        if ( values[i] > 0 ) sum += values[i];
    }
    if ( sum == 0 ) return;

    int given = 0;
    for ( int i = 0; i < n; i++ ) {
        const int64_t v = ( values[i] > 0 ) ? values[i] : 0;
        pct[i] = (int) ( v * 100 / sum );
        given += pct[i];
    }

    /* zbylé body největším zbytkům; při shodě dřívější index */
    while ( given < 100 ) {
        int best = -1;
        int64_t best_rem = -1;
        for ( int i = 0; i < n; i++ ) {
            const int64_t v = ( values[i] > 0 ) ? values[i] : 0;
            /* zbytek po přidělených bodech: v * 100 - pct * sum (záporný = už dostal navíc) */
            const int64_t rem = v * 100 - (int64_t) pct[i] * sum;
            if ( rem > best_rem ) {
                best_rem = rem;
                best = i;
            }
        }
        if ( best < 0 ) break;
        pct[best]++;
        given++;
    }
}


/**
 * @brief Spočítá nastavené bity 16bitové hodnoty.
 *
 * @param v Hodnota.
 * @return Počet jedniček (0..16).
 */
static unsigned bit_count16 ( uint16_t v )
{
    unsigned n = 0;
    while ( v ) {
        n += v & 1u;
        v >>= 1;
    }
    return n;
}


/**
 * @brief Vyplní jeden řádek DPB: pole, hodnotu a výklad.
 *
 * @param row     Výstupní řádek.
 * @param field   Jméno pole (statický řetězec).
 * @param hex     true = hodnota "0x%02X", false = desítkově.
 * @param value   Hodnota pole.
 * @param meaning Hotový (přeložený) formát výkladu s jedním %u, nebo NULL = bez výkladu.
 * @param arg     Číslo dosazené do výkladu.
 */
static void dpb_row ( st_PANEL_INFO_DPB_ROW *row, const char *field, bool hex, unsigned value,
                      const char *meaning, unsigned arg )
{
    row->field = field;
    snprintf ( row->value, sizeof ( row->value ), hex ? "0x%02X" : "%u", value );
    if ( meaning ) {
        snprintf ( row->meaning, sizeof ( row->meaning ), meaning, arg );
    } else {
        row->meaning[0] = '\0';
    }
}


int panel_info_dpb_rows ( const st_MZDSK_CPM_DPB *dpb, st_PANEL_INFO_DPB_ROW rows[PANEL_INFO_DPB_ROWS] )
{
    if ( !dpb || !rows ) return 0;

    const unsigned dir_blocks = bit_count16 ( (uint16_t) ( ( dpb->al0 << 8 ) | dpb->al1 ) );
    const unsigned blocks = (unsigned) dpb->dsm + 1;
    const unsigned entries = (unsigned) dpb->drm + 1;
    int n = 0;

    /* "128 B" je velikost logického sektoru CP/M, plurál podle počtu sektorů (SPT) */
    dpb_row ( &rows[n++], "SPT", false, dpb->spt,
              ngettext ( "%u B sector per track", "%u B sectors per track", dpb->spt ), MZDSK_CPM_RECORD_SIZE );
    dpb_row ( &rows[n++], "BSH", false, dpb->bsh,
              ngettext ( "%u B per block", "%u B per block", dpb->block_size ), dpb->block_size );
    dpb_row ( &rows[n++], "BLM", false, dpb->blm, NULL, 0 );
    dpb_row ( &rows[n++], "EXM", false, dpb->exm, NULL, 0 );
    dpb_row ( &rows[n++], "DSM", false, dpb->dsm,
              ngettext ( "%u block", "%u blocks", blocks ), blocks );
    dpb_row ( &rows[n++], "DRM", false, dpb->drm,
              ngettext ( "%u directory entry", "%u directory entries", entries ), entries );
    dpb_row ( &rows[n++], "AL0", true, dpb->al0,
              ngettext ( "%u directory block", "%u directory blocks", dir_blocks ), dir_blocks );
    dpb_row ( &rows[n++], "AL1", true, dpb->al1, NULL, 0 );
    dpb_row ( &rows[n++], "CKS", false, dpb->cks, NULL, 0 );
    dpb_row ( &rows[n++], "OFF", false, dpb->off,
              ngettext ( "%u reserved track", "%u reserved tracks", dpb->off ), dpb->off );
    return n;
}


void panel_info_size_text ( uint64_t bytes, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    if ( bytes < 1024 ) {
        snprintf ( buf, size, _( "%u B" ), (unsigned) bytes );
    } else {
        /* KB dolů: FSMZ Free 125440 B = "122 KB" (zadání d5-info-states.spec.md) */
        snprintf ( buf, size, _( "%llu KB" ), (unsigned long long) ( bytes / 1024u ) );
    }
}


/**
 * @brief Vyplní jeden řádek obsazenosti (bez procent a bubliny).
 *
 * @param row        Výstupní řádek (bublina se vyprázdní, bar_fmt = NULL).
 * @param label      msgid popisku.
 * @param blocks     Počet bloků.
 * @param block_size Velikost bloku v bajtech.
 * @param swatch     Způsob kreslení.
 */
static void usage_row ( st_PANEL_INFO_USAGE_ROW *row, const char *label, int blocks, uint32_t block_size,
                        en_PANEL_INFO_SWATCH swatch )
{
    row->label = label;
    row->blocks = blocks;
    row->bytes = (uint64_t) ( blocks > 0 ? blocks : 0 ) * block_size;
    row->pct = 0;
    row->swatch = swatch;
    row->help_icon = false;
    row->bar_fmt = NULL;
    row->tip[0] = '\0';
}


int panel_info_usage_rows ( const st_PANEL_INFO_DATA *d, st_PANEL_INFO_USAGE_ROW rows[PANEL_INFO_MAX_USAGE_ROWS] )
{
    if ( !d || !rows || !d->has_usage ) return 0;

    const st_PANEL_MAP_FS_USAGE *u = &d->usage;
    const uint32_t bs = d->block_size;
    const bool fsmz = ( d->fs_type == MZDSK_FS_FSMZ );
    const bool mrs = ( d->fs_type == MZDSK_FS_MRS );
    int n = 0;

    if ( fsmz || mrs ) {
        st_PANEL_INFO_USAGE_ROW *r = &rows[n++];
        /* "System area", ne "System": Block Map tutéž oblast FSMZ dělí na System, Metadata a Directory (V04) */
        usage_row ( r, N_( "System area" ), u->system, bs, PANEL_INFO_SWATCH_HATCH );
        if ( fsmz ) {
            snprintf ( r->tip, sizeof ( r->tip ),
                       _( "Blocks 0-%d: boot header, DINFO, directory and unused space below the file area." ),
                       d->fsmz_farea - 1 );
        }
    }

    st_PANEL_INFO_USAGE_ROW *used = &rows[n++];
    usage_row ( used, N_( "Used" ), u->used, bs, PANEL_INFO_SWATCH_USED );
    /* celý formát s popiskem, aby překlad mohl změnit pořadí i mezeru před % */
    used->bar_fmt = N_( "Used %d %%" );
    if ( fsmz ) {
        snprintf ( used->tip, sizeof ( used->tip ), _( "Files %d, bootstrap %d" ), u->used_files, u->used_bootstrap );
    } else if ( mrs ) {
        snprintf ( used->tip, sizeof ( used->tip ), _( "FAT %d, directory %d, files %d" ),
                   u->used_meta, u->used_dir, u->used_files );
    } else if ( d->fs_type == MZDSK_FS_CPM ) {
        snprintf ( used->tip, sizeof ( used->tip ), _( "Directory %d, files %d" ), u->used_dir, u->used_files );
    }

    st_PANEL_INFO_USAGE_ROW *free_row = &rows[n++];
    usage_row ( free_row, N_( "Free" ), u->free, bs, PANEL_INFO_SWATCH_FREE );
    free_row->bar_fmt = N_( "Free %d %%" );

    if ( fsmz && u->reserved > 0 ) {
        st_PANEL_INFO_USAGE_ROW *r = &rows[n++];
        usage_row ( r, N_( "Reserved" ), u->reserved, bs, PANEL_INFO_SWATCH_HATCH );
        r->help_icon = true;
        /* rozhodnutí 3: blok s číslem `blocks` disketový BASIC nepoužívá */
        snprintf ( r->tip, sizeof ( r->tip ),
                   _( "Block %d lies outside the file area. The disk BASIC does not use it." ), d->fsmz_last_block );
    }

    if ( mrs && u->bad > 0 ) {
        usage_row ( &rows[n++], N_( "Bad" ), u->bad, bs, PANEL_INFO_SWATCH_BAD );
    }

    int values[PANEL_INFO_MAX_USAGE_ROWS];
    int pct[PANEL_INFO_MAX_USAGE_ROWS];
    for ( int i = 0; i < n; i++ ) values[i] = rows[i].blocks;
    panel_info_percents ( values, n, pct );
    for ( int i = 0; i < n; i++ ) rows[i].pct = pct[i];
    return n;
}


/**
 * @brief Vyplní jeden řádek LAYOUT bez bubliny.
 *
 * @param row   Výstupní řádek.
 * @param label msgid popisku.
 * @param first První blok.
 * @param last  Poslední blok.
 */
static void layout_row ( st_PANEL_INFO_LAYOUT_ROW *row, const char *label, int first, int last )
{
    row->label = label;
    row->first = first;
    row->last = last;
    row->tip[0] = '\0';
}


int panel_info_layout_rows ( const st_PANEL_INFO_DATA *d, st_PANEL_INFO_LAYOUT_ROW rows[PANEL_INFO_MAX_LAYOUT_ROWS] )
{
    if ( !d || !rows ) return 0;

    if ( d->fs_type == MZDSK_FS_FSMZ && d->has_usage ) {
        /* adresář: první položka rezervovaná, FSMZ_MAX_DIR_ITEMS + 1 položek po FSMZ_DIRITEMS_PER_BLOCK v bloku */
        const int dir_blocks = ( FSMZ_MAX_DIR_ITEMS + 1 ) / FSMZ_DIRITEMS_PER_BLOCK;
        layout_row ( &rows[0], N_( "File area" ), d->fsmz_farea, d->fsmz_last_block - 1 );
        layout_row ( &rows[1], N_( "Directory" ), FSMZ_ALOCBLOCK_DIR, FSMZ_ALOCBLOCK_DIR + dir_blocks - 1 );
        return 2;
    }

    if ( d->fs_type == MZDSK_FS_MRS && d->has_mrs_info ) {
        layout_row ( &rows[0], N_( "FAT" ), d->mrs_fat_first, d->mrs_fat_last );
        /* K05: počty FAT a adresáře z Block Map (značky 0xFA a 0xFD), komentář fsmrs_init() */
        snprintf ( rows[0].tip, sizeof ( rows[0].tip ),
                   _( "The original MRS driver marks the third FAT block as a directory block. "
                      "The Block Map therefore shows %d FAT and %d directory blocks." ),
                   d->usage.used_meta, d->usage.used_dir );
        layout_row ( &rows[1], N_( "Directory" ), d->mrs_dir_first, d->mrs_dir_last );
        layout_row ( &rows[2], N_( "Data area" ), d->mrs_data_first, d->mrs_data_last );
        return 3;
    }

    return 0;
}


/**
 * @brief Vyplní jednu dvojici DIRECTORY SLOTS.
 *
 * @param p     Výstupní dvojice.
 * @param label msgid popisku.
 * @param value Hodnota.
 * @param tip   msgid bubliny, nebo NULL.
 */
static void slot_pair ( st_PANEL_INFO_SLOT_PAIR *p, const char *label, int value, const char *tip )
{
    p->label = label;
    p->value = value;
    p->tip = tip;
}


int panel_info_slot_pairs ( const st_PANEL_INFO_DATA *d, st_PANEL_INFO_SLOT_PAIR pairs[PANEL_INFO_MAX_SLOT_PAIRS] )
{
    if ( !d || !pairs ) return 0;

    if ( d->fs_type == MZDSK_FS_FSMZ && d->has_usage ) {
        slot_pair ( &pairs[0], N_( "Used" ), d->fsmz_dir_used, NULL );
        slot_pair ( &pairs[1], N_( "Free" ), d->fsmz_dir_total - d->fsmz_dir_used, NULL );
        slot_pair ( &pairs[2], N_( "Total" ), d->fsmz_dir_total, NULL );
        return 3;
    }

    if ( d->fs_type == MZDSK_FS_MRS && d->has_mrs_info ) {
        slot_pair ( &pairs[0], N_( "Used" ), d->mrs_files_used, NULL );
        slot_pair ( &pairs[1], N_( "Usable" ), d->mrs_files_usable, NULL );
        slot_pair ( &pairs[2], N_( "Total" ), d->mrs_files_total, NULL );
        return 3;
    }

    if ( d->fs_type == MZDSK_FS_CPM && d->has_cpm_dir_stats ) {
        const st_MZDSK_CPM_DIR_STATS *ds = &d->cpm_dir_stats;
        slot_pair ( &pairs[0], N_( "Used" ), (int) ds->used, NULL );
        slot_pair ( &pairs[1], N_( "Free" ), (int) ds->free, NULL );
        /* text bubliny převzatý z dřívějšího oddílu Directory Slots (CP/M Alloc Map) */
        slot_pair ( &pairs[2], N_( "Blocked" ), (int) ds->blocked,
                    N_( "Allocated directory slots with user > 15 (outside the\n"
                        "displayable CP/M 2.2 user areas 0-15). BDOS treats them\n"
                        "as occupied but the SEARCH loop matches only the active\n"
                        "USRCODE (0-15), so they never appear in directory\n"
                        "listings." ) );
        slot_pair ( &pairs[3], N_( "Total" ), (int) ds->total, NULL );
        return 4;
    }

    return 0;
}


/** @brief Jména polí DPB v pořadí tabulky (nepřekládají se). */
static const char *const s_dpb_fields[PANEL_INFO_DPB_ROWS] = {
    "SPT", "BSH", "BLM", "EXM", "DSM", "DRM", "AL0", "AL1", "CKS", "OFF"
};


int panel_info_card_labels ( const st_PANEL_INFO_DATA *d, en_PANEL_INFO_CARD card,
                             const char **out, int max )
{
    if ( !d || !d->is_loaded || !out || max <= 0 ) return 0;
    int n = 0;

    if ( card == PANEL_INFO_CARD_GEOMETRY ) {
        static const char *const geom[3] = { N_( "Total tracks" ), N_( "Sides" ), N_( "Total size" ) };
        for ( int i = 0; i < 3 && n < max; i++ ) out[n++] = geom[i];
        return n;
    }

    /* FILESYSTEM: řádky obsazenosti, pak DPB (CP/M) nebo LAYOUT (FSMZ, MRS) */
    if ( d->fs_unreadable ) return 0;
    st_PANEL_INFO_USAGE_ROW usage[PANEL_INFO_MAX_USAGE_ROWS];
    const int nu = panel_info_usage_rows ( d, usage );
    for ( int i = 0; i < nu && n < max; i++ ) out[n++] = usage[i].label;

    if ( d->fs_type == MZDSK_FS_CPM && d->has_cpm_dpb ) {
        for ( int i = 0; i < PANEL_INFO_DPB_ROWS && n < max; i++ ) out[n++] = s_dpb_fields[i];
    } else {
        st_PANEL_INFO_LAYOUT_ROW layout[PANEL_INFO_MAX_LAYOUT_ROWS];
        const int nl = panel_info_layout_rows ( d, layout );
        for ( int i = 0; i < nl && n < max; i++ ) out[n++] = layout[i].label;
    }
    return n;
}
