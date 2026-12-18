/**
 * @file panel_map.c
 * @brief Naplnění modelu mapy bloků z otevřeného disku: typy, vlastníci, soubory, počty, barvy, pruh, výběr.
 *
 * Unifikuje tři API (FSMZ, CP/M, MRS) do modelu st_PANEL_MAP_DATA. Vše
 * se počítá z aktuálního obsahu disku (ne z dat adresářových panelů):
 * - FSMZ: typy z fsmz_tool_get_block_map() (volné buňky pod farea jako
 *   System, M7), soubory a vlastníci z rozpisu
 *   fsmz_dir_blocks_build() (tentýž, podle kterého `era` uvolňuje bloky):
 *   souvislé soubory souvislý běh oříznutý začátkem dalšího souboru,
 *   řetěz 03h a index s úseky 04h podle ověřeného tvaru; pravidlo R9,
 *   viz load_fsmz_map().
 * - CP/M: typy z mzdsk_cpm_get_alloc_map() a AL0/AL1, soubory
 *   z mzdsk_cpm_read_directory_ex(), vlastníci z raw adresáře (jediné
 *   místo v GUI, které vlastníky bloků CP/M počítá; dřívější kopie
 *   v panel_cpm.c zanikla s Alloc Map).
 * - MRS: FAT a adresář z fsmrs_init() nad diskem, vlastník = hodnota FAT
 *   (file_id); bloky za koncem obrazu jsou MAP_BLOCK_NOT_ON_DISK.
 *
 * Blok sdílený více položkami poškozeného adresáře patří u FSMZ (stejný
 * počáteční blok) i CP/M prvnímu vlastníkovi (dřívější položce adresáře).
 * U MRS dva vlastníci
 * jednoho bloku vzniknout nemohou: vlastníka určuje jediný bajt FAT
 * daného bloku (file_id), ne rozsahy v položkách adresáře.
 *
 * Jména CP/M sanitizuje a skládá cpm_names_sanitize()
 * a cpm_names_key_name(); totéž volá panel_cpm.c, takže klíč souboru
 * mapy najde soubor v adresáři (panel_cpm_reveal()).
 *
 * Texty (popisky kategorií a segmentů) jsou msgid značené N_(), překládá
 * je render.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include <stdio.h>
#include "panel_map.h"
#include "cpm_names.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk_tools.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "i18n.h"


const uint32_t panel_map_palette[PANEL_MAP_PALETTE_COUNT] = {
    0xE54D2Eu, 0xD6409Fu, 0x5B5BD6u, 0x00A2C7u,
    0x978365u, 0xBDEE63u, 0xBAA7FFu, 0x0BD8B6u,
};


/** @brief Pořadí kategorií USAGE a segmentů pruhu (d4-map.spec.md). */
static const en_MAP_BLOCK_TYPE s_usage_order[PANEL_MAP_MAX_LAYOUT_SEGMENTS] = {
    MAP_BLOCK_SYSTEM, MAP_BLOCK_BOOTSTRAP, MAP_BLOCK_META, MAP_BLOCK_DIR, MAP_BLOCK_FILE,
    MAP_BLOCK_BAD, MAP_BLOCK_FREE, MAP_BLOCK_OVER, MAP_BLOCK_NOT_ON_DISK,
};




_Static_assert ( PANEL_MAP_MAX_FILES <= INT16_MAX, "owner[] je int16_t" );
_Static_assert ( FSMRS_COUNT_BLOCKS <= PANEL_MAP_MAX_BLOCKS, "MRS mřížka se vejde do modelu" );


/* =====================================================================
 *  Pomocné funkce
 * ===================================================================== */


/**
 * @brief Velikost absolutní stopy obrazu v bajtech podle tracks_rules.
 *
 * @param disc     Disk (tracks_rules smí být NULL).
 * @param track    Absolutní stopa.
 * @param fallback Velikost, když stopa v pravidlech není nebo pravidla chybí.
 * @return Počet bajtů stopy.
 */
static uint32_t track_bytes ( const st_MZDSK_DISC *disc, int track, uint32_t fallback )
{
    const st_DSK_TOOLS_TRACKS_RULES_INFO *tr = disc ? disc->tracks_rules : NULL;
    if ( !tr ) return fallback;
    for ( int i = 0; i < (int) tr->count_rules; i++ ) {
        const st_DSK_TOOLS_TRACK_RULE_INFO *r = &tr->rule[i];
        if ( track >= r->from_track && track < r->from_track + r->count_tracks ) {
            return (uint32_t) r->sectors * (uint32_t) ( 128u << (uint8_t) r->ssize );
        }
    }
    return fallback;
}


/**
 * @brief Porovná dva klíče souboru (jméno, user, id).
 *
 * @return true = tentýž soubor.
 */
static bool key_equal ( const st_PANEL_MAP_FILE_KEY *a, const st_PANEL_MAP_FILE_KEY *b )
{
    return a->user == b->user && a->id == b->id && strcmp ( a->name, b->name ) == 0;
}


/**
 * @brief Přidá soubor na konec files[] s prázdnými statistikami.
 *
 * @param data Model.
 * @param name Jméno klíče (zkrátí se na velikost key.name).
 * @param user User klíče.
 * @param id   Id klíče.
 * @return Index nového souboru, nebo -1, když je files[] plné.
 */
static int add_file ( st_PANEL_MAP_DATA *data, const char *name, int user, int id )
{
    if ( data->file_total >= PANEL_MAP_MAX_FILES ) return -1;
    st_PANEL_MAP_FILE *f = &data->files[data->file_total];
    memset ( f, 0, sizeof ( *f ) );
    strncpy ( f->key.name, name, sizeof ( f->key.name ) - 1 );
    f->key.name[sizeof ( f->key.name ) - 1] = '\0';
    f->key.user = user;
    f->key.id = id;
    f->first_block = -1;
    return data->file_total++;
}


/* =====================================================================
 *  Boot řada (CP/M, MRS, BOOT_ONLY)
 * ===================================================================== */


/**
 * @brief Naplní boot track mapu (16 bloků FSMZ boot stopy) pro non-FSMZ systémy.
 *
 * Čte IPLPRO hlavičku a na jejím základě klasifikuje bloky boot stopy:
 * - Blok 0: IPLPRO hlavička (pokud platná) jako MAP_BLOCK_SYSTEM, jinak volný.
 * - Bootstrap bloky: dle rozsahu block .. block + ceil(fsize / 256) - 1 z IPLPRO.
 * - Ostatní: volné.
 *
 * @param data Výstupní model (naplní boot_blocks[], has_boot_map).
 * @param disc Otevřený diskový obraz.
 *
 * @pre data != NULL, disc je platně otevřený.
 * @post Při úspěchu data->has_boot_map == true, boot_block_count == 16.
 */
static void load_boot_track_map ( st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc )
{
    st_FSMZ_IPLPRO_BLOCK iplpro;

    if ( fsmz_read_iplpro ( disc, &iplpro ) != MZDSK_RES_OK ) {
        return;
    }

    data->boot_block_count = PANEL_MAP_BOOT_BLOCKS;

    for ( int i = 0; i < PANEL_MAP_BOOT_BLOCKS; i++ ) {
        data->boot_blocks[i] = MAP_BLOCK_FREE;
    }

    /* pokud je IPLPRO hlavička platná, označíme blok 0 a bootstrap rozsah */
    if ( fsmz_tool_test_iplpro_header ( &iplpro ) == EXIT_SUCCESS ) {
        data->boot_blocks[0] = MAP_BLOCK_SYSTEM;

        uint16_t system_start = iplpro.block;
        uint16_t system_end = iplpro.block + ( iplpro.fsize / FSMZ_SECTOR_SIZE ) - 1;
        if ( iplpro.fsize % FSMZ_SECTOR_SIZE ) system_end++;

        for ( int i = 0; i < PANEL_MAP_BOOT_BLOCKS; i++ ) {
            if ( i >= system_start && i <= system_end ) {
                data->boot_blocks[i] = MAP_BLOCK_BOOTSTRAP;
            }
        }
    }

    data->has_boot_map = true;
}


/* =====================================================================
 *  FSMZ
 * ===================================================================== */


/**
 * @brief Poslední blok souvislého běhu FSMZ souboru (pravidlo R9, heuristika).
 *
 * Běh je block .. block + n - 1, ale končí nejpozději blokem před nejbližším
 * ostře vyšším počátečním blokem jiného souboru adresáře. Soubor se stejným
 * počátečním blokem běh nezkracuje (sdílené bloky pak dostane dřívější
 * položka, "vyhrává první vlastník").
 *
 * Pole `fsize` souboru nemusí odpovídat souvislému úseku
 * (refdata/dsk/basic.dsk: DATAFILE od bloku 224 má fsize 0x4192 = 66 bloků
 * po 256 B, ale ZAPIS DAT začíná na bloku 227). Bez oříznutí by
 * dřívější položka přivlastnila bloky dalších souborů a ty by měly
 * 0 bloků. U DATAFILE (ftype 03h) to vysvětluje řetěz odkazů (KB
 * fsmz-mrs-format.md). Ořezávají se jen souvisle čtené soubory (souvislý
 * typ, neplatný tvar), u nich je oříznutí ochrana proti přivlastnění
 * cizích bloků. Řetězy 03h a indexy 04h se neořezávají, jejich bloky
 * dává rozpis.
 *
 * @param starts  Počáteční bloky souborů v pořadí adresáře.
 * @param count   Počet souborů.
 * @param f       Index souboru.
 * @param n       Počet bloků z velikosti (fsmz_blocks_from_size()).
 * @return Poslední blok běhu; při n == 0 starts[f] - 1 (prázdný běh).
 */
static int fsmz_run_end ( const uint16_t *starts, int count, int f, int n )
{
    int end = (int) starts[f] + n - 1;
    for ( int g = 0; g < count; g++ ) {
        if ( starts[g] > starts[f] && (int) starts[g] - 1 < end ) end = (int) starts[g] - 1;
    }
    return end;
}


/**
 * @brief Naplní mapu FSMZ: soubory z adresáře, typy z blokové mapy, vlastníky z rozpisu bloků.
 *
 * Adresář se čte jako v panel_fsmz_load() (FSMZ_MAX_DIR_ITEMS položek,
 * smazané ftype == 0 se přeskočí, slot = dir.position - 2) a před blokovou
 * mapou, protože fsmz_read_dir() vrací ukazatel do disc->cache.
 *
 * Vlastníci (pravidlo R9) z fsmz_dir_blocks_build() s bitmapou z disku,
 * tedy ze stejného rozpisu, podle kterého `era` uvolňuje bloky:
 * 1. Soubory čtené souvisle (fsmz_dir_blocks_data_layout(): souvislé typy,
 *    neplatný tvar, nečitelný soubor, soubor přepnutý na souvislý úsek):
 *    bloky block .. min(block + fsmz_blocks_from_size(size) - 1, nejbližší
 *    ostře vyšší začátek jiného souboru - 1) (fsmz_run_end()).
 * 2. Řetěz 03h a index s úseky 04h: bloky seznamu `list` rozpisu (ověřený
 *    tvar; u nejistého souboru FSMZ_DIR_BLOCKS_UNCERTAIN navíc bloky
 *    souvislého úseku mimo tvar, stejně jako je uvolní `era`), které ještě
 *    nemají vlastníka (souvislé soubory mají přednost, jako dřív).
 *
 * Vlastníka dostanou jen bloky, které bitmapa DINFO hlásí jako obsazené
 * (MAP_BLOCK_FILE). Blok, na který si dělá nárok více položek, patří
 * dřívější položce adresáře (v rámci kroku). Když rozpis selže (chyba čtení
 * adresáře nebo paměti), soubory zůstanou bez bloků.
 *
 * M7: blok pod souborovou oblastí (i < stats.farea_start), který knihovna
 * hlásí jako FSMZ_BLOCK_FREE (blok 0 bez platné IPLPRO, buňky 1-14
 * a 24 .. farea-1), dostane MAP_BLOCK_SYSTEM: leží mimo souborovou oblast,
 * soubor do něj zapsat nelze, a Free mapy tak souhlasí s Free Info.
 * Z DINFO (čte se kvůli rozpisu) se naplní fsmz_has_dinfo, fsmz_farea,
 * fsmz_last_block (`blocks`), fsmz_dinfo_used (`used`) a fsmz_bitmap_bits
 * (všechny nastavené bity bitmapy pro bloky farea .. blocks, jako repair).
 *
 * @param data Výstupní model (vynulovaný, owner[] = NONE).
 * @param disc Otevřený diskový obraz.
 * @post Při úspěchu blokové mapy is_loaded == true a žádný blok < farea
 *       není MAP_BLOCK_FREE.
 * @note Vedlejší efekt: čtení sektorů disku; na disk nezapisuje.
 */
static void load_fsmz_map ( st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc )
{
    data->block_size = FSMZ_SECTOR_SIZE;

    /* 1. adresář (ukazatele do cache se nesmí míchat s dalším čtením) */
    st_FSMZ_DIR dir;
    if ( fsmz_open_dir ( disc, &dir ) == MZDSK_RES_OK ) {
        en_MZDSK_RES res;
        st_FSMZ_DIR_ITEM *item;
        while ( ( item = fsmz_read_dir ( disc, &dir, FSMZ_MAX_DIR_ITEMS, &res ) ) != NULL ) {
            if ( res != MZDSK_RES_OK ) break;
            if ( item->ftype == 0x00 ) continue;

            /* jméno: surové bajty Sharp MZ ASCII do terminátoru (render je převede) */
            char name[FSMZ_FNAME_LENGTH + 1];
            int j = 0;
            while ( j < FSMZ_FNAME_LENGTH && item->fname[j] != FSMZ_FNAME_TERMINATOR && item->fname[j] >= 0x20 ) {
                name[j] = (char) item->fname[j];
                j++;
            }
            name[j] = '\0';

            const int slot = ( dir.position >= 2 ) ? dir.position - 2 : 0;
            if ( add_file ( data, name, -1, slot ) < 0 ) break;
        }
    }

    /* 2. typy bloků */
    en_FSMZ_BLOCK_TYPE fsmz_map[PANEL_MAP_MAX_BLOCKS];
    st_FSMZ_MAP_STATS stats;
    if ( fsmz_tool_get_block_map ( disc, fsmz_map, PANEL_MAP_MAX_BLOCKS, &stats ) != MZDSK_RES_OK ) {
        data->file_total = 0;
        return;
    }

    data->block_count = stats.total_blocks;
    if ( data->block_count > PANEL_MAP_MAX_BLOCKS ) data->block_count = PANEL_MAP_MAX_BLOCKS;
    if ( data->block_count < 0 ) data->block_count = 0;

    for ( int i = 0; i < data->block_count; i++ ) {
        switch ( fsmz_map[i] ) {
            case FSMZ_BLOCK_IPLPRO:     data->blocks[i] = MAP_BLOCK_SYSTEM; break;
            case FSMZ_BLOCK_META:       data->blocks[i] = MAP_BLOCK_META; break;
            case FSMZ_BLOCK_DIR:        data->blocks[i] = MAP_BLOCK_DIR; break;
            case FSMZ_BLOCK_USED:       data->blocks[i] = MAP_BLOCK_FILE; break;
            case FSMZ_BLOCK_BOOTSTRAP:  data->blocks[i] = MAP_BLOCK_BOOTSTRAP; break;
            case FSMZ_BLOCK_OVER_FAREA: data->blocks[i] = MAP_BLOCK_OVER; break;
            case FSMZ_BLOCK_FREE:
            default:
                /* M7: volná buňka pod souborovou oblastí není místo pro soubory */
                data->blocks[i] = ( i < stats.farea_start ) ? MAP_BLOCK_SYSTEM : MAP_BLOCK_FREE;
                break;
        }
    }

    /* 3. DINFO (pole pro Info) a rozpis bloků (položky v pořadí adresáře, stejné jako files[]) */
    st_FSMZ_DINFO_BLOCK dinfo;
    if ( fsmz_read_dinfo ( disc, &dinfo ) != MZDSK_RES_OK ) {
        data->is_loaded = true;
        return;
    }
    data->fsmz_has_dinfo = true;
    data->fsmz_farea = dinfo.farea;
    data->fsmz_last_block = dinfo.blocks;
    data->fsmz_dinfo_used = dinfo.used;
    /* bity bloků farea .. blocks včetně bloku `blocks` (Reserved): stejný rozsah
       jako fsmz_tool_repair_dinfo(), aby po Repair upozornění K01 zmizelo */
    data->fsmz_bitmap_bits = 0;
    for ( uint32_t rel = 0; rel < FSMZ_FAREA_BITMAP_SIZE * 8; rel++ ) {
        if ( (uint32_t) dinfo.farea + rel > dinfo.blocks ) break;
        if ( ( dinfo.map[rel / 8] >> ( rel % 8 ) ) & 1 ) data->fsmz_bitmap_bits++;
    }

    st_FSMZ_DIR_BLOCKS db;
    if ( fsmz_dir_blocks_build ( disc, FSMZ_MAX_DIR_ITEMS, dinfo.farea,
                                 fsmz_last_usable_block ( disc, &dinfo ), &dinfo, &db ) != MZDSK_RES_OK ) {
        data->is_loaded = true;
        return;
    }
    const int count = ( db.items_count < data->file_total ) ? db.items_count : data->file_total;
    uint16_t starts[PANEL_MAP_MAX_FILES];
    for ( int f = 0; f < count; f++ ) starts[f] = db.items[f].block;

    /* 3a. souvisle čtené soubory: běh oříznutý začátkem dalšího souboru (R9) */
    for ( int f = 0; f < count; f++ ) {
        const st_FSMZ_DIR_BLOCKS_ITEM *it = &db.items[f];
        if ( fsmz_dir_blocks_data_layout ( it ) != FSMZ_FILE_LAYOUT_CONTIGUOUS ) continue;
        const int end = fsmz_run_end ( starts, count, f, fsmz_blocks_from_size ( it->fsize ) );
        for ( int b = starts[f]; b <= end && b < data->block_count; b++ ) {
            if ( data->blocks[b] == MAP_BLOCK_FILE && data->owner[b] == PANEL_MAP_OWNER_NONE ) {
                data->owner[b] = (int16_t) f;
            }
        }
    }

    /* 3b. řetěz 03h a index s úseky 04h: bloky seznamu list (jako era) bez vlastníka */
    for ( int f = 0; f < count; f++ ) {
        const st_FSMZ_DIR_BLOCKS_ITEM *it = &db.items[f];
        if ( fsmz_dir_blocks_data_layout ( it ) == FSMZ_FILE_LAYOUT_CONTIGUOUS ) continue;
        for ( uint16_t k = 0; k < it->count; k++ ) {
            const int b = it->list[k];
            if ( b < data->block_count && data->blocks[b] == MAP_BLOCK_FILE && data->owner[b] == PANEL_MAP_OWNER_NONE ) {
                data->owner[b] = (int16_t) f;
            }
        }
    }

    fsmz_dir_blocks_free ( &db );
    data->is_loaded = true;
}


/* =====================================================================
 *  CP/M (vlastníci bloků z raw adresáře)
 * ===================================================================== */


/**
 * @brief Extrahuje jméno souboru z raw adresářové položky.
 *
 * Kopíruje fname[0..7] s maskováním bitu 7 (atributy F1-F8, jako knihovna
 * v mzdsk_cpm_read_directory_ex()) a ořezáním koncových mezer, znaky mimo
 * 0x20-0x7E nahradí mezerou, null-terminuje (shodně se sanitizací jmen
 * v panel_cpm_load()). Bez maskování by soubor s atributem ve jméně (např.
 * F1 u STAT.COM na refdata/dsk/cpmsd.dsk) neměl své bloky.
 *
 * @param entry Raw adresářová položka.
 * @param name Výstupní buffer (min 9 bajtů).
 */
static void cpm_extract_raw_filename ( const st_MZDSK_CPM_DIRENTRY *entry, char *name )
{
    int len = 8;
    while ( len > 0 && ( entry->fname[len - 1] & 0x7F ) == 0x20 ) len--;
    for ( int i = 0; i < len; i++ ) {
        uint8_t c = entry->fname[i] & 0x7F;
        name[i] = ( c >= 0x20 && c <= 0x7E ) ? (char) c : ' ';
    }
    name[len] = '\0';
}


/**
 * @brief Extrahuje příponu z raw adresářové položky.
 *
 * Kopíruje ext[0..2] s maskováním bitu 7 (atributy) a ořezáním koncových
 * mezer, znaky mimo 0x20-0x7E nahradí mezerou, null-terminuje.
 *
 * @param entry Raw adresářová položka.
 * @param ext Výstupní buffer (min 4 bajty).
 */
static void cpm_extract_raw_extension ( const st_MZDSK_CPM_DIRENTRY *entry, char *ext )
{
    int len = 3;
    while ( len > 0 && ( entry->ext[len - 1] & 0x7F ) == 0x20 ) len--;
    for ( int i = 0; i < len; i++ ) {
        uint8_t c = entry->ext[i] & 0x7F;
        ext[i] = ( c >= 0x20 && c <= 0x7E ) ? (char) c : ' ';
    }
    ext[len] = '\0';
}


/**
 * @brief Najde index souboru v poli z mzdsk_cpm_read_directory_ex() pro raw položku.
 *
 * @param files Soubory (jména po cpm_names_sanitize(), shodně s raw extrakcí).
 * @param count Počet souborů.
 * @param user  User z raw položky.
 * @param fname Extrahované jméno.
 * @param ext   Extrahovaná přípona.
 * @return Index při nalezení, -1 jinak.
 */
static int cpm_find_file_index ( const st_MZDSK_CPM_FILE_INFO_EX *files, int count, uint8_t user,
                                 const char *fname, const char *ext )
{
    for ( int i = 0; i < count; i++ ) {
        if ( files[i].user == user &&
             strcmp ( files[i].filename, fname ) == 0 &&
             strcmp ( files[i].extension, ext ) == 0 ) {
            return i;
        }
    }
    return -1;
}


/**
 * @brief Sestaví owner[] CP/M z raw adresářových položek.
 *
 * Raw adresář (max 256 položek), user <= 15, párování na soubory podle
 * usera, jména a přípony, 8bitová (DSM <= 255) nebo 16bitová (LE) čísla
 * bloků. Vlastník se zapíše jen u bloků typu MAP_BLOCK_FILE (adresářové
 * bloky AL0/AL1 a volné bloky vlastníka nemají). Blok sdílený více
 * položkami poškozeného adresáře patří první položce v pořadí raw
 * adresáře, která ho uvádí (vyhrává první vlastník, stejně jako u FSMZ).
 * Adresář s více než 256 položkami (vlastní DPB s DRM > 255) se čte jen
 * do 256. položky; bloky dalších položek zůstanou bez vlastníka.
 *
 * @param data  Model s naplněnými blocks[] a cpm_dpb.
 * @param disc  Otevřený disk.
 * @param files Soubory z mzdsk_cpm_read_directory_ex() (jména po cpm_names_sanitize()).
 * @param count Počet souborů (== data->file_total).
 */
static void cpm_build_block_ownership ( st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc,
                                        const st_MZDSK_CPM_FILE_INFO_EX *files, int count )
{
    const st_MZDSK_CPM_DPB *dpb = &data->cpm_dpb;
    const int total = data->block_count;

    st_MZDSK_CPM_DIRENTRY raw_entries[256];
    int raw_count = mzdsk_cpm_read_raw_directory ( disc, dpb, raw_entries, 256 );
    if ( raw_count <= 0 ) return;

    for ( int i = 0; i < raw_count; i++ ) {
        if ( raw_entries[i].user == MZDSK_CPM_DELETED_ENTRY ) continue;
        if ( raw_entries[i].user > 15 ) continue;

        char fname[9], ext[4];
        cpm_extract_raw_filename ( &raw_entries[i], fname );
        cpm_extract_raw_extension ( &raw_entries[i], ext );

        int file_idx = cpm_find_file_index ( files, count, raw_entries[i].user, fname, ext );
        if ( file_idx < 0 ) continue;

        if ( dpb->dsm <= 255 ) {
            /* 8bitová čísla bloků (16 slotů) */
            for ( int b = 0; b < 16; b++ ) {
                uint8_t blk = raw_entries[i].alloc[b];
                if ( blk == 0 ) continue;
                if ( blk <= dpb->dsm && blk < total && data->blocks[blk] == MAP_BLOCK_FILE
                     && data->owner[blk] == PANEL_MAP_OWNER_NONE ) {
                    data->owner[blk] = (int16_t) file_idx;
                }
            }
        } else {
            /* 16bitová čísla bloků (8 slotů, LE) */
            for ( int b = 0; b < 8; b++ ) {
                uint16_t blk = (uint16_t) raw_entries[i].alloc[b * 2]
                             | ( (uint16_t) raw_entries[i].alloc[b * 2 + 1] << 8 );
                if ( blk == 0 ) continue;
                if ( blk <= dpb->dsm && blk < total && data->blocks[blk] == MAP_BLOCK_FILE
                     && data->owner[blk] == PANEL_MAP_OWNER_NONE ) {
                    data->owner[blk] = (int16_t) file_idx;
                }
            }
        }
    }
}


/**
 * @brief Počet logických stop CP/M, které zabírá datová oblast (bloky 0..DSM).
 *
 * @param dpb DPB (spt > 0, block_size >= 128).
 * @return ceil((DSM + 1) * záznamů_na_blok / SPT); 0 pro neplatné DPB.
 */
static int cpm_data_tracks ( const st_MZDSK_CPM_DPB *dpb )
{
    if ( dpb->spt == 0 || dpb->block_size < MZDSK_CPM_RECORD_SIZE ) return 0;
    const uint32_t records = (uint32_t) ( dpb->dsm + 1 ) * ( dpb->block_size / MZDSK_CPM_RECORD_SIZE );
    return (int) ( ( records + dpb->spt - 1 ) / dpb->spt );
}


/**
 * @brief Převede pořadí systémové stopy CP/M na absolutní stopu DSK.
 *
 * Systémové stopy jsou absolutní stopy rezervovaných logických stop
 * 0..OFF-1 a u nelineárního pořadí (P-CP/M80) i logických stop za datovou
 * oblastí (boot stopa). Logická stopa válcového režimu (P-CP/M80 10x512)
 * pokrývá dvě absolutní stopy (mzdsk_cpm_logical_track_parts()), pořadí i
 * proto prochází jejich části.
 *
 * @param dpb DPB.
 * @param i   Pořadí systémové stopy (0 .. system_tracks - 1).
 * @return Absolutní stopa DSK.
 */
static int cpm_system_track_abs ( const st_MZDSK_CPM_DPB *dpb, int i )
{
    const int parts = (int) mzdsk_cpm_logical_track_parts ( dpb );
    const int reserved = dpb->off * parts;
    const int j = ( i < reserved ) ? i : i - reserved;
    const int logical = ( i < reserved ) ? j / parts : dpb->off + cpm_data_tracks ( dpb ) + j / parts;
    return (int) mzdsk_cpm_logical_track_part_to_abs ( dpb, (uint16_t) logical, (uint8_t) ( j % parts ) );
}


/**
 * @brief Naplní mapu CP/M: typy z alokační bitmapy a AL0/AL1, soubory a vlastníky z adresáře.
 *
 * Rezervované stopy (DPB OFF) nejsou bloky mřížky, model je hlásí
 * v system_tracks jako absolutní stopy (OFF * části logické stopy, u
 * P-CP/M80 10x512 válec 0 = 2 stopy); u nelineárního pořadí stop (P-CP/M80)
 * k nim přičte absolutní stopy za datovou oblastí (boot stopa abs. 1),
 * u SD a HD ne (jejich počet zůstává OFF). Obsazený blok s bitem v AL0/AL1 je adresář, ostatní
 * obsazené bloky jsou soubory. Adresář s více než 256 položkami
 * (vlastní DPB s DRM > 255) se ořízne: soubory na PANEL_MAP_MAX_FILES
 * (256), vlastníci na prvních 256 raw položek.
 *
 * @param data   Výstupní model (vynulovaný, owner[] = NONE).
 * @param disc   Otevřený diskový obraz.
 * @param detect Výsledek auto-detekce (DPB).
 * @post Při úspěchu alokační mapy is_loaded == true.
 */
static void load_cpm_map ( st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect )
{
    st_MZDSK_CPM_ALLOC_MAP alloc_map;

    data->cpm_dpb = detect->cpm_dpb;
    data->block_size = detect->cpm_dpb.block_size;
    const int parts = (int) mzdsk_cpm_logical_track_parts ( &detect->cpm_dpb );
    data->system_tracks = detect->cpm_dpb.off * parts;
    if ( detect->cpm_dpb.side_map != MZDSK_CPM_SIDE_MAP_LINEAR && disc && disc->tracks_rules ) {
        const int trailing = (int) disc->tracks_rules->total_tracks
                             - ( detect->cpm_dpb.off + cpm_data_tracks ( &detect->cpm_dpb ) ) * parts;
        if ( trailing > 0 ) data->system_tracks += trailing;
    }

    if ( mzdsk_cpm_get_alloc_map ( disc, &data->cpm_dpb, &alloc_map ) != MZDSK_RES_OK ) {
        return;
    }

    data->block_count = alloc_map.total_blocks;
    if ( data->block_count > PANEL_MAP_MAX_BLOCKS ) data->block_count = PANEL_MAP_MAX_BLOCKS;

    /* adresářové bloky: bit 15 AL0/AL1 = blok 0, bit 14 = blok 1, ... */
    const uint16_t al = ( (uint16_t) data->cpm_dpb.al0 << 8 ) | data->cpm_dpb.al1;

    for ( int i = 0; i < data->block_count; i++ ) {
        const bool is_used = ( alloc_map.map[i / 8] & ( 1 << ( i % 8 ) ) ) != 0;
        if ( !is_used ) {
            data->blocks[i] = MAP_BLOCK_FREE;
        } else if ( i < 16 && ( al & ( 0x8000u >> i ) ) ) {
            data->blocks[i] = MAP_BLOCK_DIR;
        } else {
            data->blocks[i] = MAP_BLOCK_FILE;
        }
    }

    /* soubory v pořadí adresáře */
    st_MZDSK_CPM_FILE_INFO_EX files[PANEL_MAP_MAX_FILES];
    int count = mzdsk_cpm_read_directory_ex ( disc, &data->cpm_dpb, files, PANEL_MAP_MAX_FILES );
    if ( count < 0 ) count = 0;

    for ( int i = 0; i < count; i++ ) {
        cpm_names_sanitize ( &files[i] );
        char name[sizeof ( files[i].filename ) + sizeof ( files[i].extension ) + 1];
        cpm_names_key_name ( &files[i], name, sizeof ( name ) );
        (void) add_file ( data, name, files[i].user, -1 );
    }

    cpm_build_block_ownership ( data, disc, files, data->file_total );
    data->is_loaded = true;
}


/* =====================================================================
 *  MRS
 * ===================================================================== */


/**
 * @brief Naplní mapu MRS z FAT a adresáře přečtených z disku.
 *
 * Konfigurace se čte znovu (fsmrs_init() s fat_block z detekce), aby mapa
 * odpovídala disku i po zápisu mimo adresářový panel. Vlastník bloku typu
 * FILE je soubor s file_id == hodnota FAT (bez takového souboru NONE).
 * Každý blok má v FAT jediný bajt, proto jeden blok nemůže mít dva
 * vlastníky (na rozdíl od FSMZ a CP/M, kde se rozsahy položek mohou překrýt).
 * Bloky, jejichž stopa (fsmrs_block2trsec()) není v obraze
 * (disc->tracks_rules->total_tracks), jsou MAP_BLOCK_NOT_ON_DISK bez
 * ohledu na hodnotu FAT.
 *
 * @param data   Výstupní model (vynulovaný, owner[] = NONE).
 * @param disc   Otevřený diskový obraz.
 * @param detect Výsledek auto-detekce (mrs_config.fat_block).
 * @post Při úspěšném fsmrs_init() is_loaded == true; jinak mřížka zůstane prázdná.
 */
static void load_mrs_map ( st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect )
{
    st_FSMRS_CONFIG cfg;
    en_FSMRS_BLOCK_TYPE mrs_map[FSMRS_COUNT_BLOCKS];
    st_FSMRS_MAP_STATS stats;

    data->block_size = FSMRS_SECTOR_SIZE;

    if ( fsmrs_init ( disc, detect->mrs_config.fat_block, &cfg ) != MZDSK_RES_OK ) {
        return;
    }
    fsmrs_get_block_map ( &cfg, mrs_map, FSMRS_COUNT_BLOCKS, &stats );

    data->block_count = stats.total_blocks;
    if ( data->block_count > PANEL_MAP_MAX_BLOCKS ) data->block_count = PANEL_MAP_MAX_BLOCKS;

    /* soubory v pořadí adresáře, mapování file_id -> index */
    int id_to_idx[256];
    for ( int i = 0; i < 256; i++ ) id_to_idx[i] = PANEL_MAP_OWNER_NONE;

    for ( int i = 0; i < cfg.max_files; i++ ) {
        const st_FSMRS_DIR_ITEM *item = fsmrs_get_dir_item ( &cfg, (uint16_t) i );
        if ( !item || !fsmrs_is_dir_item_active ( item ) ) continue;

        /* "NAME.EXT": jméno do první mezery, přípona bez koncových mezer, mimo ASCII mezera */
        char name[13];
        int n = 0;
        for ( int j = 0; j < 8 && item->fname[j] > 0x20; j++ ) {
            name[n++] = ( item->fname[j] <= 0x7E ) ? (char) item->fname[j] : ' ';
        }
        int ext_len = 3;
        while ( ext_len > 0 && item->ext[ext_len - 1] <= 0x20 ) ext_len--;
        if ( ext_len > 0 ) {
            name[n++] = '.';
            for ( int j = 0; j < ext_len; j++ ) {
                const uint8_t c = item->ext[j];
                name[n++] = ( c >= 0x20 && c <= 0x7E ) ? (char) c : ' ';
            }
        }
        name[n] = '\0';

        const int idx = add_file ( data, name, -1, item->file_id );
        if ( idx < 0 ) break;
        if ( id_to_idx[item->file_id] == PANEL_MAP_OWNER_NONE ) id_to_idx[item->file_id] = idx;
    }

    const int image_tracks = disc->tracks_rules ? (int) disc->tracks_rules->total_tracks : -1;

    for ( int b = 0; b < data->block_count; b++ ) {
        const int track = ( fsmrs_block2trsec ( (uint16_t) b ) >> 8 ) & 0xFF;
        if ( image_tracks >= 0 && track >= image_tracks ) {
            data->blocks[b] = MAP_BLOCK_NOT_ON_DISK;
            continue;
        }
        switch ( mrs_map[b] ) {
            case FSMRS_BLOCK_FAT:    data->blocks[b] = MAP_BLOCK_META; break;
            case FSMRS_BLOCK_DIR:    data->blocks[b] = MAP_BLOCK_DIR; break;
            case FSMRS_BLOCK_SYSTEM: data->blocks[b] = MAP_BLOCK_SYSTEM; break;
            case FSMRS_BLOCK_BAD:    data->blocks[b] = MAP_BLOCK_BAD; break;
            case FSMRS_BLOCK_FILE:
                data->blocks[b] = MAP_BLOCK_FILE;
                data->owner[b] = (int16_t) id_to_idx[cfg.fat[b]];
                break;
            case FSMRS_BLOCK_FREE:
            default:                 data->blocks[b] = MAP_BLOCK_FREE; break;
        }
    }

    data->is_loaded = true;
}


/* =====================================================================
 *  Odvozené údaje: počty, soubory, barvy, pruh, výběr
 * ===================================================================== */


/**
 * @brief Spočítá counts[] z mřížky (u BOOT_ONLY z boot řady).
 *
 * @param data Model s naplněnými blocks[] (případně boot_blocks[]).
 */
static void compute_counts ( st_PANEL_MAP_DATA *data )
{
    memset ( data->counts, 0, sizeof ( data->counts ) );
    if ( data->block_count > 0 ) {
        for ( int b = 0; b < data->block_count; b++ ) data->counts[data->blocks[b]]++;
    } else if ( data->has_boot_map ) {
        for ( int b = 0; b < data->boot_block_count; b++ ) data->counts[data->boot_blocks[b]]++;
    }
}


/**
 * @brief Spočítá u souborů počet bloků, úseků a první blok z owner[].
 *
 * @param data Model s naplněnými owner[] a files[].
 */
static void compute_file_stats ( st_PANEL_MAP_DATA *data )
{
    for ( int b = 0; b < data->block_count; b++ ) {
        const int o = data->owner[b];
        if ( o < 0 || o >= data->file_total ) continue;
        st_PANEL_MAP_FILE *f = &data->files[o];
        f->blocks++;
        if ( f->first_block < 0 ) f->first_block = b;
        if ( b == 0 || data->owner[b - 1] != o ) f->fragments++;
    }
}


/**
 * @brief Přidělí souborům barvy palety tak, aby se dotýkající se běhy lišily.
 *
 * Soubory v pořadí files[] (pořadí adresáře): soubor i začne na barvě
 * i % PANEL_MAP_PALETTE_COUNT a od ní cyklicky vezme první barvu, kterou
 * nemá žádný soubor j < i s blokem sousedícím (b - 1 nebo b + 1) s blokem
 * souboru i; jsou-li obsazené všechny barvy, dostane
 * i % PANEL_MAP_PALETTE_COUNT. Start na i % 8 (rozhodnutí R4 dávky D4)
 * dává pestrou mapu; start vždy na barvě 0 dával na skutečných discích
 * jen 2 až 3 barvy. Výsledek závisí jen na owner[] a pořadí souborů
 * (deterministický).
 *
 * @param data Model s naplněnými owner[] a files[].
 */
static void assign_colors ( st_PANEL_MAP_DATA *data )
{
    for ( int i = 0; i < data->file_total; i++ ) {
        unsigned mask = 0;
        for ( int b = 1; b < data->block_count; b++ ) {
            const int a = data->owner[b - 1];
            const int c = data->owner[b];
            if ( a < 0 || c < 0 || a == c ) continue;
            if ( a == i && c < i ) mask |= 1u << data->files[c].color;
            if ( c == i && a < i ) mask |= 1u << data->files[a].color;
        }
        const int start = i % PANEL_MAP_PALETTE_COUNT;
        int color = start;
        for ( int n = 0; n < PANEL_MAP_PALETTE_COUNT; n++ ) {
            const int k = ( start + n ) % PANEL_MAP_PALETTE_COUNT;
            if ( !( mask & ( 1u << k ) ) ) {
                color = k;
                break;
            }
        }
        data->files[i].color = color;
    }
}


/**
 * @brief Doplňující popis segmentu pruhu (msgid), nebo NULL.
 *
 * @param type Typ segmentu.
 * @param fs   Typ FS.
 * @return Statický msgid, nebo NULL.
 */
static const char *segment_detail ( en_MAP_BLOCK_TYPE type, en_MZDSK_FS_TYPE fs )
{
    if ( type == MAP_BLOCK_SYSTEM && fs == MZDSK_FS_CPM ) return N_( "Reserved tracks: boot track and CCP, BDOS, BIOS" );
    if ( type == MAP_BLOCK_OVER ) return N_( "Blocks past the end of the file area" );
    if ( type == MAP_BLOCK_NOT_ON_DISK ) return N_( "Blocks whose track is missing from the image" );
    return NULL;
}


/**
 * @brief Sestaví pruh rozvržení disku v bajtech v pořadí kategorií USAGE.
 *
 * Segment kategorie = counts[typ] * block_size; u CP/M navíc System =
 * systémové stopy (rezervované 0 .. OFF-1, u P-CP/M80 i boot stopa za
 * datovou oblastí, cpm_system_track_abs()) v bajtech podle tracks_rules
 * (boot stopa 16 x 256 B, ostatní podle geometrie; bez pravidel SPT * 128 B
 * na stopu).
 *
 * @param data Model s counts[], block_size a system_tracks.
 * @param disc Disk (tracks_rules pro velikost rezervovaných stop).
 */
static void build_layout ( st_PANEL_MAP_DATA *data, const st_MZDSK_DISC *disc )
{
    data->layout_segment_count = 0;
    data->layout_total_bytes = 0;

    for ( int i = 0; i < PANEL_MAP_MAX_LAYOUT_SEGMENTS; i++ ) {
        const en_MAP_BLOCK_TYPE t = s_usage_order[i];
        uint32_t bytes = (uint32_t) data->counts[t] * data->block_size;
        if ( t == MAP_BLOCK_SYSTEM && data->fs_type == MZDSK_FS_CPM ) {
            const uint32_t fallback = (uint32_t) data->cpm_dpb.spt * MZDSK_CPM_RECORD_SIZE;
            for ( int i = 0; i < data->system_tracks; i++ ) {
                bytes += track_bytes ( disc, cpm_system_track_abs ( &data->cpm_dpb, i ), fallback );
            }
        }
        if ( bytes == 0 ) continue;

        st_PANEL_MAP_LAYOUT_SEGMENT *seg = &data->layout_segments[data->layout_segment_count++];
        seg->label = panel_map_type_label ( t, data->fs_type );
        seg->detail = segment_detail ( t, data->fs_type );
        seg->size_bytes = bytes;
        seg->type = t;
        data->layout_total_bytes += bytes;
    }

    data->has_disk_layout = ( data->layout_segment_count > 0 );
}


/**
 * @brief Obnoví výběr po přepočtu podle uloženého klíče.
 *
 * @param data      Přepočítaný model (výběr vynulovaný).
 * @param had_sel   Byl vybraný soubor před přepočtem.
 * @param key       Klíč vybraného souboru.
 * @param old_block Vybraný blok před přepočtem.
 */
static void restore_selection ( st_PANEL_MAP_DATA *data, bool had_sel,
                                const st_PANEL_MAP_FILE_KEY *key, int old_block )
{
    panel_map_clear_selection ( data );
    if ( !had_sel ) return;

    for ( int i = 0; i < data->file_total; i++ ) {
        if ( !key_equal ( &data->files[i].key, key ) ) continue;
        data->has_selection = true;
        data->selection = data->files[i].key;
        data->sel_file = i;
        if ( old_block >= 0 && old_block < data->block_count && data->owner[old_block] == i ) {
            data->sel_block = old_block;
        } else {
            data->sel_block = data->files[i].first_block;
        }
        return;
    }
}


/* =====================================================================
 *  Veřejné API
 * ===================================================================== */


void panel_map_load ( st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect )
{
    /* výběr přežije přepočet (identita souboru, ne index) */
    const bool had_sel = data->has_selection;
    const st_PANEL_MAP_FILE_KEY key = data->selection;
    const int old_block = data->sel_block;

    memset ( data, 0, sizeof ( *data ) );
    data->fs_type = detect->type;
    for ( int b = 0; b < PANEL_MAP_MAX_BLOCKS; b++ ) data->owner[b] = PANEL_MAP_OWNER_NONE;

    switch ( detect->type ) {
        case MZDSK_FS_FSMZ:
            load_fsmz_map ( data, disc );
            break;
        case MZDSK_FS_BOOT_ONLY:
            data->block_size = FSMZ_SECTOR_SIZE;
            load_boot_track_map ( data, disc );
            data->is_loaded = data->has_boot_map;
            break;
        case MZDSK_FS_CPM:
            load_boot_track_map ( data, disc );
            load_cpm_map ( data, disc, detect );
            break;
        case MZDSK_FS_MRS:
            load_boot_track_map ( data, disc );
            load_mrs_map ( data, disc, detect );
            break;
        default:
            break;
    }

    compute_counts ( data );
    compute_file_stats ( data );
    assign_colors ( data );
    if ( data->is_loaded ) build_layout ( data, disc );
    restore_selection ( data, had_sel, &key, old_block );
}


int panel_map_used_count ( const st_PANEL_MAP_DATA *data )
{
    if ( !data ) return 0;
    int used = 0;
    for ( int t = 0; t <= MAP_BLOCK_NOT_ON_DISK; t++ ) {
        if ( t == MAP_BLOCK_FREE || t == MAP_BLOCK_OVER || t == MAP_BLOCK_NOT_ON_DISK ) continue;
        used += data->counts[t];
    }
    return used;
}


/**
 * @brief Přičte jeden blok do obsazenosti FS podle jeho typu.
 *
 * SYSTEM a RESERVED = System; FILE, BOOTSTRAP, META, DIR = Used (s rozpadem);
 * FREE = Free; BAD = Bad; OVER a NOT_ON_DISK leží mimo FS a nepočítají se.
 *
 * @param u    Obsazenost (mění se čítače).
 * @param type Typ bloku.
 */
static void fs_usage_add ( st_PANEL_MAP_FS_USAGE *u, en_MAP_BLOCK_TYPE type )
{
    switch ( type ) {
        case MAP_BLOCK_SYSTEM:
        case MAP_BLOCK_RESERVED:    u->system++; break;
        case MAP_BLOCK_FILE:        u->used++; u->used_files++; break;
        case MAP_BLOCK_BOOTSTRAP:   u->used++; u->used_bootstrap++; break;
        case MAP_BLOCK_META:        u->used++; u->used_meta++; break;
        case MAP_BLOCK_DIR:         u->used++; u->used_dir++; break;
        case MAP_BLOCK_FREE:        u->free++; break;
        case MAP_BLOCK_BAD:         u->bad++; break;
        case MAP_BLOCK_OVER:
        case MAP_BLOCK_NOT_ON_DISK:
        default:                    break;
    }
}


bool panel_map_fs_usage ( const st_PANEL_MAP_DATA *map, st_PANEL_MAP_FS_USAGE *out )
{
    st_PANEL_MAP_FS_USAGE u;
    memset ( &u, 0, sizeof ( u ) );
    if ( out ) *out = u;

    if ( !map || !map->is_loaded || map->block_count <= 0 ) return false;

    switch ( map->fs_type ) {
        case MZDSK_FS_FSMZ:
            if ( !map->fsmz_has_dinfo ) return false;
            for ( int b = 0; b < map->block_count; b++ ) {
                if ( b < map->fsmz_farea ) {
                    u.system++;
                } else if ( b < map->fsmz_last_block ) {
                    fs_usage_add ( &u, map->blocks[b] );
                } else if ( b == map->fsmz_last_block ) {
                    u.reserved++;
                }
                /* b > fsmz_last_block: Over area, mimo souborový systém */
            }
            break;
        case MZDSK_FS_CPM:
        case MZDSK_FS_MRS:
            for ( int b = 0; b < map->block_count; b++ ) fs_usage_add ( &u, map->blocks[b] );
            break;
        default:
            return false;
    }

    u.total = u.system + u.used + u.free + u.reserved + u.bad;
    u.valid = true;
    if ( out ) *out = u;
    return true;
}


int panel_map_usage_rows ( const st_PANEL_MAP_DATA *data, st_PANEL_MAP_USAGE_ROW *rows, int max_rows )
{
    if ( !data || !rows || max_rows <= 0 ) return 0;
    int n = 0;
    for ( int i = 0; i < PANEL_MAP_MAX_LAYOUT_SEGMENTS && n < max_rows; i++ ) {
        const en_MAP_BLOCK_TYPE t = s_usage_order[i];
        if ( t == MAP_BLOCK_SYSTEM && data->fs_type == MZDSK_FS_CPM && data->system_tracks > 0 ) {
            rows[n].type = t;
            rows[n].value = data->system_tracks;
            rows[n].is_tracks = true;
            n++;
            continue;
        }
        if ( data->counts[t] <= 0 ) continue;
        rows[n].type = t;
        rows[n].value = data->counts[t];
        rows[n].is_tracks = false;
        n++;
    }
    return n;
}


bool panel_map_select_block ( st_PANEL_MAP_DATA *data, int block )
{
    if ( block < 0 || block >= data->block_count || data->owner[block] < 0
         || data->owner[block] >= data->file_total ) {
        panel_map_clear_selection ( data );
        return false;
    }
    const int f = data->owner[block];
    data->has_selection = true;
    data->selection = data->files[f].key;
    data->sel_file = f;
    data->sel_block = block;
    return true;
}


bool panel_map_select_file ( st_PANEL_MAP_DATA *data, int file_idx )
{
    if ( file_idx < 0 || file_idx >= data->file_total ) return false;
    data->has_selection = true;
    data->selection = data->files[file_idx].key;
    data->sel_file = file_idx;
    data->sel_block = data->files[file_idx].first_block;
    return true;
}


bool panel_map_select_step ( st_PANEL_MAP_DATA *data, int delta )
{
    if ( !data || delta == 0 || data->file_total <= 0 ) return false;
    int target;
    if ( !data->has_selection || data->sel_file < 0 ) {
        target = ( delta > 0 ) ? 0 : data->file_total - 1;
    } else {
        target = data->sel_file + delta;
        if ( target < 0 ) target = 0;
        if ( target >= data->file_total ) target = data->file_total - 1;
        if ( target == data->sel_file ) return false;
    }
    return panel_map_select_file ( data, target );
}


void panel_map_clear_selection ( st_PANEL_MAP_DATA *data )
{
    if ( !data ) return;
    data->has_selection = false;
    memset ( &data->selection, 0, sizeof ( data->selection ) );
    data->sel_file = -1;
    data->sel_block = -1;
}


/**
 * @brief Převede 128B záznam datové oblasti CP/M na absolutní stopu a sektor.
 *
 * Volá mzdsk_cpm_record_to_physical() (pořadí stop podle DPB, u P-CP/M80
 * strana 1 pozpátku), takže mapa ukazuje totéž místo, ze kterého čte knihovna.
 *
 * @param dpb    DPB (spt > 0).
 * @param record Index záznamu od začátku datové oblasti.
 * @param track  Výstup: absolutní stopa.
 * @param sector Výstup: sektor od 1.
 */
static void cpm_record_location ( const st_MZDSK_CPM_DPB *dpb, uint32_t record,
                                  unsigned *track, unsigned *sector )
{
    uint8_t t;
    uint8_t s;
    uint16_t offset;
    mzdsk_cpm_record_to_physical ( dpb, record, &t, &s, &offset );
    *track = t;
    *sector = s;
}


bool panel_map_block_location ( const st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc, int block,
                                char *buf, size_t size )
{
    if ( !buf || size == 0 ) return false;
    buf[0] = '\0';
    if ( !data || !data->is_loaded || block < 0 || block >= data->block_count ) return false;

    unsigned t0, s0, t1, s1;
    switch ( data->fs_type ) {
        case MZDSK_FS_FSMZ: {
            const uint16_t trsec = fsmz_block2trsec ( (uint16_t) block );
            t0 = t1 = ( trsec >> 8 ) & 0xFF;
            s0 = s1 = trsec & 0xFF;
            break;
        }
        case MZDSK_FS_MRS: {
            const uint16_t trsec = fsmrs_block2trsec ( (uint16_t) block );
            t0 = t1 = ( trsec >> 8 ) & 0xFF;
            s0 = s1 = trsec & 0xFF;
            break;
        }
        case MZDSK_FS_CPM: {
            const st_MZDSK_CPM_DPB *dpb = &data->cpm_dpb;
            if ( dpb->spt == 0 || dpb->block_size < MZDSK_CPM_RECORD_SIZE ) return false;
            const uint32_t rpb = dpb->block_size / MZDSK_CPM_RECORD_SIZE;
            const uint32_t first = (uint32_t) block * rpb;
            cpm_record_location ( dpb, first, &t0, &s0 );
            cpm_record_location ( dpb, first + rpb - 1, &t1, &s1 );
            break;
        }
        default:
            return false;
    }

    if ( disc && disc->tracks_rules ) {
        const unsigned total = disc->tracks_rules->total_tracks;
        if ( t0 >= total || t1 >= total ) return false;
    }

    if ( t0 != t1 ) {
        snprintf ( buf, size, "%u / %u - %u / %u", t0, s0, t1, s1 );
    } else if ( s0 != s1 ) {
        snprintf ( buf, size, "%u / %u-%u", t0, s0, s1 );
    } else {
        snprintf ( buf, size, "%u / %u", t0, s0 );
    }
    return true;
}


/* dokumentace v panel_map.h */
void panel_map_bar_widths ( const uint64_t *sizes, int n, float total_w, float min_w, float *out )
{
    if ( n <= 0 ) return;
    uint64_t total = 0;
    for ( int i = 0; i < n; i++ ) {
        out[i] = 0.0f;
        total += sizes[i];
    }
    if ( total == 0 || total_w <= 0.0f ) return;

    float sum = 0.0f;
    int widest = -1;
    for ( int i = 0; i < n; i++ ) {
        if ( sizes[i] == 0 ) continue;
        /* oříznutí == floor pro nezáporné hodnoty */
        out[i] = (float) (long long) ( (double) total_w * (double) sizes[i] / (double) total );
        if ( out[i] < min_w ) out[i] = min_w;
        if ( widest < 0 || out[i] > out[widest] ) widest = i;
        sum += out[i];
    }
    out[widest] += total_w - sum;
}


/**
 * @brief Počet sloupců mřížky pro danou buňku: celé buňky s mezerou do šířky, zaokrouhlené na stopu.
 *
 * @param w                Šířka plochy v logických px.
 * @param s                Velikost buňky v logických px.
 * @param blocks_per_track Bloků na stopu (0 = bez zaokrouhlení).
 * @return Počet sloupců (>= 1).
 */
static int grid_columns ( float w, int s, int blocks_per_track )
{
    int cols = ( w > 0.0f ) ? (int) ( w / (float) ( s + PANEL_MAP_CELL_GAP ) ) : 1;
    if ( cols < 1 ) cols = 1;
    if ( blocks_per_track > 0 && cols >= blocks_per_track ) cols -= cols % blocks_per_track;
    return cols;
}


int panel_map_grid_cell_px ( float w, float h, int n, int blocks_per_track, int *columns )
{
    if ( n <= 0 ) n = 1;
    const double area = ( w > 0.0f && h > 0.0f ) ? (double) w * (double) h / (double) n : 0.0;

    /* floor(sqrt(area)) bez libm: stačí do PANEL_MAP_CELL_MAX + 2, výš se ořízne */
    int root = 0;
    while ( root <= PANEL_MAP_CELL_MAX + 2 && (double) ( root + 1 ) * ( root + 1 ) <= area ) root++;

    int s = root - 2;
    if ( s < PANEL_MAP_CELL_MIN ) s = PANEL_MAP_CELL_MIN;
    if ( s > PANEL_MAP_CELL_MAX ) s = PANEL_MAP_CELL_MAX;

    int cols = grid_columns ( w, s, blocks_per_track );
    /* zaokrouhlení odmocniny a sloupců na stopu může mřížku nechat vyšší
       než plocha: buňka se zmenšuje, dokud se nevejde (nebo je nejmenší) */
    while ( s > PANEL_MAP_CELL_MIN && h > 0.0f
            && (float) ( ( ( n + cols - 1 ) / cols ) * ( s + PANEL_MAP_CELL_GAP ) - PANEL_MAP_CELL_GAP ) > h ) {
        s--;
        cols = grid_columns ( w, s, blocks_per_track );
    }

    if ( columns ) *columns = cols;
    return s;
}


const char *panel_map_type_label ( en_MAP_BLOCK_TYPE type, en_MZDSK_FS_TYPE fs )
{
    switch ( type ) {
        case MAP_BLOCK_FREE:        return N_( "Free" );
        case MAP_BLOCK_FILE:        return N_( "Files" );
        case MAP_BLOCK_SYSTEM:      return N_( "System" );
        case MAP_BLOCK_META:        return ( fs == MZDSK_FS_MRS ) ? N_( "FAT" ) : N_( "Metadata" );
        case MAP_BLOCK_DIR:         return N_( "Directory" );
        case MAP_BLOCK_BOOTSTRAP:   return N_( "Bootstrap" );
        case MAP_BLOCK_BAD:         return N_( "Bad" );
        case MAP_BLOCK_RESERVED:    return N_( "Reserved" );
        case MAP_BLOCK_OVER:        return N_( "Over area" );
        case MAP_BLOCK_NOT_ON_DISK: return N_( "Not on disk" );
        default:                    return N_( "Unknown" );
    }
}


int panel_map_dim_alpha_pct ( en_MAP_BLOCK_TYPE type )
{
    switch ( type ) {
        case MAP_BLOCK_FILE:        return PANEL_MAP_DIM_ALPHA_PCT;
        case MAP_BLOCK_FREE:
        case MAP_BLOCK_OVER:
        case MAP_BLOCK_NOT_ON_DISK: return 100;
        default:                    return PANEL_MAP_DIM_STRUCT_ALPHA_PCT;
    }
}
