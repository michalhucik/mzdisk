/**
 * @file panel_hexdump.c
 * @brief Logika hexdump panelu - čtení sektorů/bloků a navigace.
 *
 * Čte raw sektorová data přímo přes dsk_read_sector() (bez auto-inverze).
 * Inverze a kódování znaků jsou čistě zobrazovací volby v rendereru.
 *
 * Podporuje dva režimy adresování:
 * - Track/Sector: čte jeden sektor na dané stopě dle sector ID.
 * - Block: na základě blokové konfigurace (origin, first_block,
 *   sectors_per_block, sector_order) přepočítá číslo bloku na
 *   track/sector a načte odpovídající počet po sobě jdoucích sektorů.
 *
 * Pořadí procházení sektorů v blokovém režimu (sector_order):
 * - ID: sekvenčně podle sector ID, přeskakuje nesekvenční ID.
 *   Čte sector ID mapu stopy přes dsk_read_short_track_info().
 * - Phys: podle fyzické pozice v sinfo[] poli DSK stopy,
 *   zachycuje všechny sektory včetně nesekvenčních.
 *
 * Model dávky D5 (bez ImGui): inspektor kurzoru (File offset ze span_*),
 * Auto inverze podle stopy, navigace PgUp a PgDn, čekající akce modálu
 * #41, klávesy editace (dříve handle_edit_input v panel_hexdump_imgui.cpp,
 * přesunuto beze změny chování editace) a Write s chybovým modálem.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include "panel_hexdump.h"
#include "panel_dir.h"
#include "i18n.h"
#include "libs/dsk/dsk.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"


/**
 * @brief Zjistí počet sektorů a velikost sektoru na dané stopě.
 *
 * @param disc Otevřený disk.
 * @param track Číslo stopy.
 * @param[out] sectors Počet sektorů.
 * @param[out] sector_size Velikost sektoru v bajtech.
 *
 * @pre disc != NULL, sectors != NULL, sector_size != NULL.
 * @post *sectors a *sector_size obsahují parametry stopy,
 *       nebo 0/256 pokud stopa neexistuje.
 */
void panel_hexdump_get_track_params ( st_MZDSK_DISC *disc, uint16_t track,
                                       uint16_t *sectors, uint16_t *sector_size )
{
    *sectors = 0;
    *sector_size = 256;

    st_DSK_TOOLS_TRACKS_RULES_INFO *tr = disc->tracks_rules;
    if ( !tr ) return;

    for ( int i = 0; i < (int) tr->count_rules; i++ ) {
        st_DSK_TOOLS_TRACK_RULE_INFO *r = &tr->rule[i];
        if ( track >= r->from_track && track < r->from_track + r->count_tracks ) {
            *sectors = r->sectors;
            *sector_size = (uint16_t) ( 128 << (uint8_t) r->ssize );
            return;
        }
    }
}


uint16_t panel_hexdump_get_sector_size ( st_MZDSK_DISC *disc, uint16_t track, uint16_t sector, uint16_t trk_ssize )
{
    uint32_t offset = 0;
    uint16_t ssize = 0;
    if ( !disc || !disc->handler || track > 255 || sector > 255
         || dsk_read_short_sector_info ( disc->handler, NULL, NULL, (uint8_t) track, (uint8_t) sector,
                                         &offset, &ssize ) != EXIT_SUCCESS ) return trk_ssize;
    return ssize;
}


/**
 * @brief Načte informace o stopě (sector ID mapa, velikosti).
 *
 * Wrapper nad dsk_read_short_track_info() pro pohodlnější použití
 * v rámci hexdump panelu.
 *
 * @param disc Otevřený disk.
 * @param track Číslo stopy.
 * @param[out] tinfo Výstupní informace o stopě.
 * @return true pokud stopa existuje a byla načtena, false při chybě.
 *
 * @pre disc != NULL, tinfo != NULL.
 */
static bool read_track_info ( st_MZDSK_DISC *disc, uint16_t track,
                              st_DSK_SHORT_TRACK_INFO *tinfo )
{
    return dsk_read_short_track_info ( disc->handler, NULL, (uint8_t) track, tinfo ) == EXIT_SUCCESS;
}


/**
 * @brief Najde fyzickou pozici sektoru s daným ID na stopě.
 *
 * Prohledá pole sinfo[] a vrátí index (0-based) sektoru
 * s hledaným ID.
 *
 * @param tinfo Informace o stopě.
 * @param sector_id Hledané ID sektoru.
 * @return Fyzická pozice (0-based), nebo -1 pokud ID neexistuje.
 *
 * @pre tinfo != NULL.
 */
static int find_sector_position ( const st_DSK_SHORT_TRACK_INFO *tinfo, uint8_t sector_id )
{
    for ( int i = 0; i < tinfo->sectors; i++ ) {
        if ( tinfo->sinfo[i] == sector_id ) return i;
    }
    return -1;
}


/**
 * @brief Spočítá kolik po sobě jdoucích ID sektorů existuje na stopě.
 *
 * Od sektoru s ID start_id+1 hledá souvislou řadu existujících ID.
 * Např. pro stopu s ID [1,2,3,4,5,6,7,8,9,22] a start_id=1
 * vrátí 8 (ID 2..9 existují, ID 10 ne).
 *
 * @param tinfo Informace o stopě.
 * @param start_id ID sektoru, od kterého se počítá (nezapočítává se).
 * @return Počet po sobě jdoucích následujících ID.
 *
 * @pre tinfo != NULL.
 */
static int count_consecutive_ids ( const st_DSK_SHORT_TRACK_INFO *tinfo, uint8_t start_id )
{
    int count = 0;
    for ( uint8_t next = start_id + 1; next > start_id; next++ ) { /* overflow ochrana */
        if ( find_sector_position ( tinfo, next ) < 0 ) break;
        count++;
    }
    return count;
}


/**
 * @brief Nejnižší ID sektoru v informacích o stopě.
 *
 * Začátek souvislé řady ID, od které krokování v pořadí ID na stopu vstupuje:
 * u běžných disků 1, u P-CP/M80 10x512 (sds400) na straně 0 ID 11 (bug 2026-12-14-008).
 *
 * @param tinfo Informace o stopě.
 * @return Nejnižší ID; 1, když stopa nemá sektory.
 *
 * @pre tinfo != NULL.
 */
static uint16_t tinfo_lowest_id ( const st_DSK_SHORT_TRACK_INFO *tinfo )
{
    if ( tinfo->sectors == 0 ) return 1;
    uint8_t lo = tinfo->sinfo[0];
    for ( int i = 1; i < tinfo->sectors; i++ ) {
        if ( tinfo->sinfo[i] < lo ) lo = tinfo->sinfo[i];
    }
    return lo;
}


/**
 * @brief Posune pozici (track, sector_id) o zadaný počet sektorů vpřed.
 *
 * Postup závisí na zvoleném pořadí sektorů:
 *
 * - ID režim: hledá sektor s ID+1 na aktuální stopě. Pokud neexistuje,
 *   přejde na další stopu a začne od jejího nejnižšího ID (obvykle 1,
 *   sds400 strana 0 ID 11). Sektory s nesekvenčním ID (např. LEMMINGS
 *   sektor 22) jsou přeskočeny, pokud na ně nenavazuje počáteční pozice.
 *
 * - Phys režim: postupuje podle fyzické pozice v sinfo[] poli stopy.
 *   Na konci stopy přejde na další stopu a začne od fyzické pozice 0
 *   (tj. sinfo[0]). Zachycuje všechny sektory včetně nesekvenčních.
 *
 * @param disc Otevřený disk.
 * @param order Pořadí procházení sektorů.
 * @param[in,out] track Aktuální stopa, aktualizuje se.
 * @param[in,out] sector_id Aktuální sector ID, aktualizuje se.
 * @param count Počet sektorů k přeskočení.
 * @param max_track Maximální číslo stopy.
 * @return true pokud je výsledná pozice platná, false pokud přetekla konec disku.
 *
 * @pre disc != NULL, track != NULL, sector_id != NULL, count >= 0.
 * @post Při úspěchu: *track a *sector_id ukazují na platný sektor.
 */
bool panel_hexdump_advance_sectors ( st_MZDSK_DISC *disc, en_HEXDUMP_SECTOR_ORDER order,
                                      uint16_t *track, uint16_t *sector_id,
                                      int count, uint16_t max_track )
{
    uint16_t t = *track;
    uint16_t s = *sector_id;

    while ( count > 0 ) {
        st_DSK_SHORT_TRACK_INFO tinfo;
        if ( !read_track_info ( disc, t, &tinfo ) ) return false;
        if ( tinfo.sectors == 0 ) return false;

        if ( order == HEXDUMP_SECTOR_ORDER_PHYS ) {
            /* fyzické pořadí: postup podle pozice v sinfo[] */
            int pos = find_sector_position ( &tinfo, (uint8_t) s );
            if ( pos < 0 ) return false;

            int remaining = tinfo.sectors - pos - 1;

            if ( count <= remaining ) {
                s = tinfo.sinfo[pos + count];
                count = 0;
            } else {
                count -= ( remaining + 1 );
                t++;
                if ( t > max_track ) return false;

                /* první fyzický sektor na další stopě */
                st_DSK_SHORT_TRACK_INFO next;
                if ( !read_track_info ( disc, t, &next ) ) return false;
                if ( next.sectors == 0 ) return false;
                s = next.sinfo[0];
            }

        } else {
            /* ID pořadí: postup podle sekvenčních ID */
            int remaining = count_consecutive_ids ( &tinfo, (uint8_t) s );

            if ( count <= remaining ) {
                s = (uint16_t) ( s + count );
                count = 0;
            } else {
                count -= ( remaining + 1 );
                t++;
                if ( t > max_track ) return false;
                /* začátek řady další stopy (sds400: strana 0 ID 11, strana 1 ID 1) */
                st_DSK_SHORT_TRACK_INFO next;
                if ( !read_track_info ( disc, t, &next ) ) return false;
                if ( next.sectors == 0 ) return false;
                s = tinfo_lowest_id ( &next );
            }
        }
    }

    *track = t;
    *sector_id = s;
    return true;
}


/**
 * @brief Posune pozici (track, sector_id) o jeden sektor zpět v pořadí ID (PgUp).
 *
 * Zrcadlo panel_hexdump_advance_sectors() s HEXDUMP_SECTOR_ORDER_ID: existuje-li
 * na stopě ID o jedna menší, přejde na něj; jinak přejde na předchozí stopu
 * na poslední ID souvislé řady od jejího nejnižšího ID (tam, odkud by krok
 * vpřed přešel na tuto stopu; sds400 strana 0 ID 11-20, bug 2026-12-14-008).
 *
 * @param disc Otevřený disk.
 * @param[in,out] track Aktuální stopa, aktualizuje se jen při úspěchu.
 * @param[in,out] sector_id Aktuální ID sektoru, aktualizuje se jen při úspěchu.
 * @return true = pozice se posunula; false = začátek disku nebo nečitelná stopa.
 *
 * @pre disc != NULL, track != NULL, sector_id != NULL.
 */
static bool retreat_sector_id ( st_MZDSK_DISC *disc, uint16_t *track, uint16_t *sector_id )
{
    st_DSK_SHORT_TRACK_INFO tinfo;
    if ( read_track_info ( disc, *track, &tinfo ) && *sector_id > 1 && *sector_id <= 255 &&
         find_sector_position ( &tinfo, (uint8_t) ( *sector_id - 1 ) ) >= 0 ) {
        ( *sector_id )--;
        return true;
    }

    if ( *track == 0 ) return false;
    const uint16_t t = (uint16_t) ( *track - 1 );
    if ( !read_track_info ( disc, t, &tinfo ) || tinfo.sectors == 0 ) return false;

    const uint16_t lo = tinfo_lowest_id ( &tinfo );
    const uint16_t s = (uint16_t) ( lo + count_consecutive_ids ( &tinfo, (uint8_t) lo ) );
    *track = t;
    *sector_id = s;
    return true;
}


/**
 * @brief Vrátí nejnižší ID sektoru na stopě (cíl Ctrl+PgUp a Ctrl+PgDn).
 *
 * @param disc  Otevřený disk.
 * @param track Absolutní stopa.
 * @return Nejnižší ID; 1, když stopu nejde přečíst nebo nemá sektory.
 *
 * @pre disc != NULL.
 */
static uint16_t first_sector_id ( st_MZDSK_DISC *disc, uint16_t track )
{
    st_DSK_SHORT_TRACK_INFO tinfo;
    if ( !read_track_info ( disc, track, &tinfo ) ) return 1;
    return tinfo_lowest_id ( &tinfo );
}


/**
 * @brief Rozsah ID sektorů stopy (nejnižší a nejvyšší ID).
 *
 * @param disc     Otevřený disk.
 * @param track    Absolutní stopa.
 * @param[out] lo  Nejnižší ID.
 * @param[out] hi  Nejvyšší ID.
 * @return true, když stopa jde přečíst a má sektory; jinak false a *lo = *hi = 1.
 *
 * @pre disc, lo a hi nejsou NULL.
 */
static bool track_id_range ( st_MZDSK_DISC *disc, uint16_t track, uint16_t *lo, uint16_t *hi )
{
    st_DSK_SHORT_TRACK_INFO tinfo;
    *lo = 1;
    *hi = 1;
    if ( !read_track_info ( disc, track, &tinfo ) || tinfo.sectors == 0 ) return false;
    uint8_t l = tinfo.sinfo[0];
    uint8_t m = tinfo.sinfo[0];
    for ( int i = 1; i < tinfo.sectors; i++ ) {
        if ( tinfo.sinfo[i] < l ) l = tinfo.sinfo[i];
        if ( tinfo.sinfo[i] > m ) m = tinfo.sinfo[i];
    }
    *lo = l;
    *hi = m;
    return true;
}


/**
 * @brief Obnoví parametry aktuální stopy v modelu (počet, velikost, rozsah ID a pořadí sektoru).
 *
 * @param hd   Datový model (hd->track a hd->sector jsou nastavené).
 * @param disc Otevřený disk.
 * @post max_sector podle panel_hexdump_get_track_params(), sector_size podle
 *       panel_hexdump_get_sector_size() (sektor mimo stopu: velikost z hlavičky stopy); sector_id_lo a sector_id_hi
 *       podle hlavičky stopy (bez ní 1 a max_sector); sector_ord je pořadí hd->sector mezi
 *       vzestupnými ID stopy, 0 když ID na stopě není.
 * @note Vedlejší efekt: čte hlavičku stopy (ne data sektorů).
 */
static void load_track_params ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    panel_hexdump_get_track_params ( disc, hd->track, &hd->max_sector, &hd->sector_size );
    hd->sector_size = panel_hexdump_get_sector_size ( disc, hd->track, hd->sector, hd->sector_size );
    st_DSK_SHORT_TRACK_INFO tinfo;
    if ( !read_track_info ( disc, hd->track, &tinfo ) || tinfo.sectors == 0 ) {
        /* hlavička nejde přečíst: dřívější model ID 1..počet */
        hd->sector_id_lo = 1;
        hd->sector_id_hi = hd->max_sector > 0 ? hd->max_sector : 1;
        hd->sector_ord = ( hd->sector >= 1 && hd->sector <= hd->max_sector ) ? hd->sector : 0;
        return;
    }
    uint8_t lo = tinfo.sinfo[0];
    uint8_t hi = tinfo.sinfo[0];
    uint16_t below = 0;
    bool found = false;
    for ( int i = 0; i < tinfo.sectors; i++ ) {
        if ( tinfo.sinfo[i] < lo ) lo = tinfo.sinfo[i];
        if ( tinfo.sinfo[i] > hi ) hi = tinfo.sinfo[i];
        if ( tinfo.sinfo[i] < hd->sector ) below++;
        if ( tinfo.sinfo[i] == hd->sector ) found = true;
    }
    hd->sector_id_lo = lo;
    hd->sector_id_hi = hi;
    hd->sector_ord = found ? (uint16_t) ( below + 1 ) : 0;
}


/**
 * @brief Ořízne kurzor do načtených dat (pre-flight N21).
 *
 * @param hd Datový model.
 * @post 0 <= cursor_pos <= max ( 0, data_size - 1 ).
 */
static void clamp_cursor ( st_PANEL_HEXDUMP_DATA *hd )
{
    const int last = ( hd->data_size > 0 ) ? (int) hd->data_size - 1 : 0;
    if ( hd->cursor_pos > last ) hd->cursor_pos = last;
    if ( hd->cursor_pos < 0 ) hd->cursor_pos = 0;
}


/**
 * @brief Smaže indikaci chyby převodu znaku ASCII editace.
 *
 * @param hd Datový model.
 * @post edit_convert_error == false, oba msgid NULL, znak 0.
 */
static void clear_convert_error ( st_PANEL_HEXDUMP_DATA *hd )
{
    hd->edit_convert_error = false;
    hd->edit_convert_error_msgid = NULL;
    hd->edit_convert_error_char = 0;
    hd->edit_convert_error_charset_msgid = NULL;
}


/**
 * @brief Ukončí editaci a zahodí neuložené změny (data[] z undo_data).
 *
 * Kurzor zůstává (existuje i mimo editaci). Disk nečte, refresh_pending
 * nemění.
 *
 * @param hd Datový model.
 * @post edit_mode == false, edit_dirty == false, pending == NONE, chyba převodu smazaná.
 */
static void edit_end ( st_PANEL_HEXDUMP_DATA *hd )
{
    if ( hd->edit_mode ) {
        memcpy ( hd->data, hd->undo_data, hd->data_size );
    }
    hd->edit_mode = false;
    hd->edit_dirty = false;
    hd->cursor_high_nibble = true;
    hd->pending = HEXDUMP_PENDING_NONE;
    clear_convert_error ( hd );
}


/**
 * @brief Dožene odložený přepočet, jakmile editace nemá změny (pre-flight N4).
 *
 * @param hd   Datový model.
 * @param disc Otevřený disk; NULL = nic (dožene views_frame session).
 * @note Vedlejší efekt: při refresh_pending čtení sektorů disku.
 */
static void catch_up_refresh ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    if ( disc && hd->refresh_pending && !( hd->edit_mode && hd->edit_dirty ) ) {
        panel_hexdump_refresh ( hd, disc );
    }
}


bool panel_hexdump_track_inverted ( st_MZDSK_DISC *disc, uint16_t track )
{
    if ( !disc || !disc->tracks_rules ) return false;
    const st_DSK_TOOLS_TRACKS_RULES_INFO *tr = disc->tracks_rules;
    for ( int i = 0; i < (int) tr->count_rules; i++ ) {
        const st_DSK_TOOLS_TRACK_RULE_INFO *r = &tr->rule[i];
        if ( track >= r->from_track && track < r->from_track + r->count_tracks ) {
            return ( r->sectors == 16 && r->ssize == DSK_SECTOR_SIZE_256 );
        }
    }
    return false;
}


bool panel_hexdump_auto_inverted ( const st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, uint16_t track )
{
    if ( !disc || !disc->tracks_rules || track >= disc->tracks_rules->total_tracks ) return false;
    if ( hd && hd->fs_all_inverted ) return true;
    return panel_hexdump_track_inverted ( disc, track );
}


void panel_hexdump_set_fs_inversion ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, bool all )
{
    if ( !hd ) return;
    hd->fs_all_inverted = all;
    if ( hd->invert_auto ) hd->invert = panel_hexdump_auto_inverted ( hd, disc, hd->track );
}


uint16_t panel_hexdump_max_sector_id ( st_MZDSK_DISC *disc )
{
    if ( !disc || !disc->tracks_rules ) return 0;
    uint16_t hi = 0;
    st_DSK_SHORT_TRACK_INFO tinfo;
    for ( uint16_t t = 0; t < disc->tracks_rules->total_tracks; t++ ) {
        if ( !read_track_info ( disc, t, &tinfo ) ) continue;
        for ( int i = 0; i < tinfo.sectors; i++ ) {
            if ( tinfo.sinfo[i] > hi ) hi = tinfo.sinfo[i];
        }
    }
    return hi;
}


/**
 * @brief Nastaví limity navigace (max_track, max_sector_id) podle geometrie disku.
 *
 * Jediné místo výpočtu limitů pro panel_hexdump_init() i panel_hexdump_reload(),
 * aby se po změně geometrie nemohly rozejít.
 *
 * @param hd   Datový model (nesmí být NULL).
 * @param disc Otevřený disk (nesmí být NULL); bez tracks_rules je max_track 0.
 * @post max_track == total_tracks - 1 (přetečení uint16_t u disku bez stop
 *       zachovává dřívější chování init), max_sector_id podle
 *       panel_hexdump_max_sector_id(), first_sector_id0 podle first_sector_id() stopy 0.
 * @note Vedlejší efekt: čte informace o stopách disku (bez čtení sektorů).
 */
static void set_limits ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    hd->max_track = disc->tracks_rules ? (uint16_t) ( disc->tracks_rules->total_tracks - 1 ) : 0;
    hd->max_sector_id = panel_hexdump_max_sector_id ( disc );
    hd->first_sector_id0 = first_sector_id ( disc, 0 );
}


void panel_hexdump_init ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    memset ( hd, 0, sizeof ( *hd ) );
    set_limits ( hd, disc );

    /* první existující sektor stopy 0, ne pevně ID 1 (sds400: ID 11-20, bug 2026-12-14-008) */
    hd->track = 0;
    hd->sector = hd->first_sector_id0;
    hd->invert = false;
    hd->invert_auto = true;
    hd->inspector_on = true;
    hd->charset = HEXDUMP_CHARSET_RAW;

    /* výchozí blokový režim: celý disk, 1 sektor/blok, ID pořadí */
    hd->addr_mode = HEXDUMP_ADDR_TRACK_SECTOR;
    hd->block = 0;
    hd->block_config.origin_track = 0;
    hd->block_config.origin_sector = hd->first_sector_id0;
    hd->block_config.first_block = 0;
    hd->block_config.sectors_per_block = 1;
    hd->block_config.sector_order = HEXDUMP_SECTOR_ORDER_ID;
    hd->block_config.cpm_map = false;

    load_track_params ( hd, disc );

    panel_hexdump_read_sector ( hd, disc );
}


bool panel_hexdump_block_to_track_sector ( const st_PANEL_HEXDUMP_DATA *hd,
                                            st_MZDSK_DISC *disc,
                                            uint16_t *out_track,
                                            uint16_t *out_sector )
{
    const st_HEXDUMP_BLOCK_CONFIG *cfg = &hd->block_config;

    if ( cfg->cpm_map ) {
        /* pořadí stop podle knihovny CP/M (P-CP/M80: strana 1 pozpátku, 10x512: válec) */
        (void) disc;
        return panel_hexdump_cpm_sector_at ( cfg, hd->block, 0, hd->max_track, out_track, out_sector );
    }

    /* kolik sektorů od originu ke začátku bloku */
    int32_t sector_offset = ( hd->block - cfg->first_block ) * (int32_t) cfg->sectors_per_block;

    if ( sector_offset < 0 ) return false;

    uint16_t t = cfg->origin_track;
    uint16_t s = cfg->origin_sector;

    if ( sector_offset > 0 ) {
        if ( !panel_hexdump_advance_sectors ( disc, cfg->sector_order, &t, &s,
                                (int) sector_offset, hd->max_track ) ) {
            return false;
        }
    }

    /* ověřit, že stopa je platná */
    if ( t > hd->max_track ) return false;

    *out_track = t;
    *out_sector = s;
    return true;
}


/**
 * @brief Zapíše do span_* sektor, který se právě čte do data[].
 *
 * Polohu dat sektoru v souboru DSK zjistí dsk_read_short_sector_info();
 * když ji knihovna nenajde, span_has_offset je false.
 *
 * @param hd     Datový model.
 * @param disc   Otevřený disk.
 * @param track  Absolutní stopa sektoru (<= 255).
 * @param sector ID sektoru (<= 255).
 * @param size   Bajtů sektoru v data[].
 *
 * @pre hd->span_count < PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK.
 * @post hd->span_count je o jedna větší.
 */
static void span_push ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc,
                        uint16_t track, uint16_t sector, uint16_t size )
{
    const int i = hd->span_count;
    uint32_t off = 0;
    uint16_t ssz = 0;
    hd->span_track[i] = track;
    hd->span_sector[i] = sector;
    hd->span_size[i] = size;
    hd->span_has_offset[i] = ( dsk_read_short_sector_info ( disc->handler, NULL, NULL, (uint8_t) track,
                                                            (uint8_t) sector, &off, &ssz ) == EXIT_SUCCESS );
    hd->span_file_offset[i] = hd->span_has_offset[i] ? off : 0;
    hd->span_count = i + 1;
}


/**
 * @brief Načte data aktuální pozice (tělo panel_hexdump_read_sector() bez Auto inverze).
 *
 * @param hd   Datový model.
 * @param disc Otevřený disk.
 * @post Viz panel_hexdump_read_sector(); při chybě span_count == 0 a data_size == 0.
 */
static void read_data ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    memset ( hd->data, 0, sizeof ( hd->data ) );
    hd->read_error = false;
    hd->out_of_range = false;
    hd->data_size = 0;
    hd->span_count = 0;

    if ( hd->addr_mode == HEXDUMP_ADDR_BLOCK ) {
        /* blokový režim: přepočítat blok na track/sector */
        uint16_t t, s;
        if ( !panel_hexdump_block_to_track_sector ( hd, disc, &t, &s ) ) {
            hd->read_error = true;
            hd->out_of_range = true;
            hd->is_loaded = false;
            return;
        }

        hd->track = t;
        hd->sector = s;

        /* načíst sectors_per_block po sobě jdoucích sektorů */
        uint16_t offset = 0;
        uint16_t ct = t;
        uint16_t cs = s;

        for ( uint16_t i = 0; i < hd->block_config.sectors_per_block; i++ ) {
            uint16_t trk_sectors, trk_ssize;
            panel_hexdump_get_track_params ( disc, ct, &trk_sectors, &trk_ssize );
            trk_ssize = panel_hexdump_get_sector_size ( disc, ct, cs, trk_ssize );

            if ( trk_sectors == 0 ) {
                hd->read_error = true;
                hd->is_loaded = false;
                return;
            }

            /* Audit M-39: dříve jen `break` bez indikace chyby -
             * uživatel viděl uříznutý dump jako kdyby byl celý blok.
             * Nyní se nastaví `read_error` a přeruší načítání, UI
             * zobrazí hlášku místo nekompletních dat. */
            if ( offset + trk_ssize > PANEL_HEXDUMP_MAX_DATA ) {
                hd->read_error = true;
                hd->is_loaded = false;
                return;
            }

            /* Audit L-27: runtime kontrola ct/cs > 255 před oříznutím
               do uint8_t pro dsk_read_sector(). DSK_MAX_TOTAL_TRACKS je
               aktuálně 255 (H-11/M-31 refactor pendoval), ale při budoucím
               rozšíření by tiché oříznutí vedlo k čtení jiné stopy. */
            if ( ct > 255 || cs > 255 ) {
                hd->read_error = true;
                hd->is_loaded = false;
                return;
            }

            /* span_* mají místo pro PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK sektorů */
            if ( hd->span_count >= PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK ) {
                hd->read_error = true;
                hd->is_loaded = false;
                return;
            }

            int res = dsk_read_sector ( disc->handler, (uint8_t) ct, (uint8_t) cs,
                                         hd->data + offset );
            if ( res != EXIT_SUCCESS ) {
                hd->read_error = true;
                hd->is_loaded = false;
                return;
            }

            span_push ( hd, disc, ct, cs, trk_ssize );
            offset += trk_ssize;

            /* posun na další sektor: CP/M podle knihovny, jinak dle zvoleného pořadí */
            if ( i + 1 < hd->block_config.sectors_per_block ) {
                const bool ok = hd->block_config.cpm_map
                    ? panel_hexdump_cpm_sector_at ( &hd->block_config, hd->block, (int32_t) i + 1,
                                                    hd->max_track, &ct, &cs )
                    : panel_hexdump_advance_sectors ( disc, hd->block_config.sector_order,
                                                      &ct, &cs, 1, hd->max_track );
                if ( !ok ) {
                    hd->read_error = true;
                    hd->is_loaded = false;
                    return;
                }
            }
        }

        hd->data_size = offset;
        hd->sector_size = offset; /* pro render_hex_content */
        hd->is_loaded = true;

        /* aktualizovat parametry stopy pro info zobrazení (sector_size přepíše velikost sektoru stopy) */
        load_track_params ( hd, disc );
        hd->data_size = offset;

    } else {
        /* režim track/sector: čtení jednoho sektoru podle ID; ID musí na stopě existovat
           (ne 1..počet: sds400 má na straně 0 ID 11-20, bug 2026-12-14-008) */
        load_track_params ( hd, disc );

        if ( hd->sector_ord == 0 ) {
            hd->read_error = true;
            hd->is_loaded = false;
            return;
        }

        int res = dsk_read_sector ( disc->handler, (uint8_t) hd->track,
                                     (uint8_t) hd->sector, hd->data );
        if ( res != EXIT_SUCCESS ) {
            hd->read_error = true;
            hd->is_loaded = false;
        } else {
            hd->is_loaded = true;
            hd->data_size = hd->sector_size;
            span_push ( hd, disc, hd->track, hd->sector, hd->sector_size );
        }
    }
}


void panel_hexdump_read_sector ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    read_data ( hd, disc );

    /* bez dat nic nepatří span_* (chyba uprostřed bloku) */
    if ( !hd->is_loaded ) {
        hd->data_size = 0;
        hd->span_count = 0;
    }

    /* Auto inverze podle stopy prvního sektoru (rozhodnutí 5) */
    if ( hd->invert_auto ) hd->invert = panel_hexdump_auto_inverted ( hd, disc, hd->track );
}


void panel_hexdump_refresh ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    if ( !hd || !disc ) return;

    /* neuložená editace: data uživatele nepřepsat, přepočet počká */
    if ( hd->edit_mode && hd->edit_dirty ) {
        hd->refresh_pending = true;
        return;
    }

    panel_hexdump_read_sector ( hd, disc );
    hd->refresh_pending = false;
    clamp_cursor ( hd );

    if ( hd->edit_mode ) {
        if ( hd->is_loaded ) {
            /* editace bez změn: "původní" data jsou nová data z disku */
            memcpy ( hd->undo_data, hd->data, hd->data_size );
        } else {
            /* bez dat není co editovat (invariant edit_mode => is_loaded) */
            edit_end ( hd );
        }
    }
}


void panel_hexdump_reload ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    if ( !hd || !disc ) return;

    if ( !( hd->edit_mode && hd->edit_dirty ) ) {
        panel_hexdump_init ( hd, disc );
        return;
    }

    /* neuložená editace zůstává (M4 D6): jen limity nové geometrie a odložený přepočet (L2) */
    set_limits ( hd, disc );
    panel_hexdump_refresh ( hd, disc );
}


void panel_hexdump_enter_edit ( st_PANEL_HEXDUMP_DATA *hd )
{
    if ( !hd || !hd->is_loaded || hd->data_size == 0 ) return;

    memcpy ( hd->undo_data, hd->data, hd->data_size );
    hd->edit_mode = true;
    hd->edit_dirty = false;
    clamp_cursor ( hd );
    hd->cursor_high_nibble = true;
    hd->pending = HEXDUMP_PENDING_NONE;
    clear_convert_error ( hd );
}


bool panel_hexdump_wants_text_input ( const st_PANEL_HEXDUMP_DATA *hd )
{
    return hd && hd->edit_mode && hd->cursor_in_ascii;
}


en_HEXDUMP_KEY_INPUT panel_hexdump_key_input_mode ( bool ctrl, bool alt )
{
    if ( alt ) return HEXDUMP_KEY_INPUT_CHARS_ONLY;
    if ( ctrl ) return HEXDUMP_KEY_INPUT_NONE;
    return HEXDUMP_KEY_INPUT_KEYS;
}


uint8_t panel_hexdump_ascii_char ( const uint32_t *chars, int count )
{
    for ( int i = 0; chars && i < count; i++ ) {
        if ( chars[i] >= 0x20 && chars[i] <= 0x7E ) return (uint8_t) chars[i];
    }
    return 0;
}


void panel_hexdump_cancel_edit ( st_PANEL_HEXDUMP_DATA *hd )
{
    if ( !hd ) return;
    edit_end ( hd );
}


en_MZDSK_RES panel_hexdump_write_data ( st_PANEL_HEXDUMP_DATA *hd,
                                          st_MZDSK_DISC *disc, bool *disk_written )
{
    if ( disk_written ) *disk_written = false;
    if ( !hd || !disc || !hd->edit_mode || !hd->is_loaded ) {
        return MZDSK_RES_DSK_ERROR;
    }

    /* sektory, které data[] pokrývá (poloha a část bufferu) */
    uint16_t sec_t[PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK];
    uint16_t sec_s[PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK];
    uint16_t sec_off[PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK];
    uint16_t sec_size[PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK];
    int n = 0;

    if ( hd->addr_mode == HEXDUMP_ADDR_BLOCK ) {
        /* blokový režim: všechny sektory bloku */
        uint16_t t, s;
        if ( !panel_hexdump_block_to_track_sector ( hd, disc, &t, &s ) ) {
            return MZDSK_RES_DSK_ERROR;
        }

        uint16_t offset = 0;

        for ( uint16_t i = 0; i < hd->block_config.sectors_per_block &&
                              n < PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK; i++ ) {
            uint16_t trk_sectors, trk_ssize;
            panel_hexdump_get_track_params ( disc, t, &trk_sectors, &trk_ssize );
            trk_ssize = panel_hexdump_get_sector_size ( disc, t, s, trk_ssize );

            if ( trk_sectors == 0 ) return MZDSK_RES_DSK_ERROR;
            /* geometrie se od čtení změnila: blok by se nezapsal celý */
            if ( offset + trk_ssize > hd->data_size ) return MZDSK_RES_DSK_ERROR;

            sec_t[n] = t;
            sec_s[n] = s;
            sec_off[n] = offset;
            sec_size[n] = trk_ssize;
            n++;
            offset += trk_ssize;

            /* posun na další sektor: CP/M podle knihovny, jinak dle zvoleného pořadí */
            if ( i + 1 < hd->block_config.sectors_per_block ) {
                const bool ok = hd->block_config.cpm_map
                    ? panel_hexdump_cpm_sector_at ( &hd->block_config, hd->block, (int32_t) i + 1,
                                                    hd->max_track, &t, &s )
                    : panel_hexdump_advance_sectors ( disc, hd->block_config.sector_order,
                                                      &t, &s, 1, hd->max_track );
                if ( !ok ) return MZDSK_RES_DSK_ERROR;
            }
        }
    } else {
        /* režim track/sector: jeden sektor */
        sec_t[0] = hd->track;
        sec_s[0] = hd->sector;
        sec_off[0] = 0;
        sec_size[0] = hd->data_size;
        n = 1;
    }

    /* 1. fáze (M1): čerstvý obsah sektorů z disku a přes něj jen bajty, které
       uživatel změnil (data != undo_data). Souběžná změna jiných bajtů téhož
       sektoru (Raw I/O, adresář) tak zůstane. Čte se všechno před prvním
       zápisem, aby chyba čtení nenechala blok zapsaný napůl. */
    uint8_t merged[PANEL_HEXDUMP_MAX_DATA];
    uint16_t covered = 0;
    uint8_t sec_buf[PANEL_HEXDUMP_MAX_SECTOR_SIZE];
    for ( int i = 0; i < n; i++ ) {
        if ( sec_t[i] > 255 || sec_s[i] > 255 || sec_size[i] > PANEL_HEXDUMP_MAX_SECTOR_SIZE ) {
            return MZDSK_RES_DSK_ERROR;
        }
        if ( dsk_read_sector ( disc->handler, (uint8_t) sec_t[i], (uint8_t) sec_s[i], sec_buf ) != EXIT_SUCCESS ) {
            return MZDSK_RES_DSK_ERROR;
        }
        for ( uint16_t j = 0; j < sec_size[i]; j++ ) {
            const uint16_t o = (uint16_t) ( sec_off[i] + j );
            merged[o] = ( hd->data[o] != hd->undo_data[o] ) ? hd->data[o] : sec_buf[j];
        }
        covered = (uint16_t) ( sec_off[i] + sec_size[i] );
    }
    if ( covered != hd->data_size ) return MZDSK_RES_DSK_ERROR;

    /* 2. fáze: zápis sektorů. dsk_write_sector() zapisuje celý sektor
       o jeho vlastní velikosti; sec_buf je proto vždy plný sektor. Příznak
       zápisu se nastaví před prvním zápisem: chyba dalšího sektoru bloku
       nechá dřívější sektory zapsané a session to musí vědět (final I1 D5,
       stejný vzor jako panel_boot_run_ex()). */
    for ( int i = 0; i < n; i++ ) {
        memcpy ( sec_buf, merged + sec_off[i], sec_size[i] );
        if ( disk_written ) *disk_written = true;
        if ( dsk_write_sector ( disc->handler, (uint8_t) sec_t[i], (uint8_t) sec_s[i], sec_buf ) != EXIT_SUCCESS ) {
            return MZDSK_RES_DSK_ERROR;
        }
    }

    /* po úspěšném zápisu: zapsaná část bufferu i undo odpovídají disku, dirty smazat */
    memcpy ( hd->data, merged, covered );
    memcpy ( hd->undo_data, merged, covered );
    hd->edit_dirty = false;

    return MZDSK_RES_OK;
}


/**
 * @brief Naplní blokovou konfiguraci předvolbou CP/M Blocks pro DPB.
 *
 * Počátek = absolutní stopa logické stopy OFF, sektor 1, blok 0;
 * sectors_per_block = block_size / 512 (nejméně 1), pořadí ID.
 * Nelineární pořadí stop (P-CP/M80, P-CP/M80 10x512) zapne cpm_map s kopií DPB.
 *
 * @param[out] cfg Konfigurace (přepíše se celá).
 * @param[in]  dpb CP/M DPB.
 */
static void cpm_preset_config ( st_HEXDUMP_BLOCK_CONFIG *cfg, const st_MZDSK_CPM_DPB *dpb )
{
    memset ( cfg, 0, sizeof ( *cfg ) );
    cfg->origin_track = mzdsk_cpm_logical_track_to_abs ( dpb, dpb->off );
    cfg->origin_sector = 1;
    cfg->first_block = 0;
    /* CP/M fyzický sektor je 512B, block_size / 512 = sectors_per_block */
    cfg->sectors_per_block = dpb->block_size / 512;
    if ( cfg->sectors_per_block < 1 ) {
        cfg->sectors_per_block = 1;
    }
    cfg->sector_order = HEXDUMP_SECTOR_ORDER_ID;
    cfg->cpm_map = ( dpb->side_map != MZDSK_CPM_SIDE_MAP_LINEAR );
    if ( cfg->cpm_map ) cfg->cpm_dpb = *dpb;
}


bool panel_hexdump_cpm_sector_at ( const st_HEXDUMP_BLOCK_CONFIG *cfg, int32_t block, int32_t index,
                                   uint16_t max_track, uint16_t *out_track, uint16_t *out_sector )
{
    if ( !cfg || index < 0 || cfg->cpm_dpb.spt == 0 || cfg->cpm_dpb.block_size < MZDSK_CPM_RECORD_SIZE ) {
        return false;
    }
    const int32_t cpm_block = block - cfg->first_block;
    if ( cpm_block < 0 ) return false;
    const uint32_t rec_per_block = cfg->cpm_dpb.block_size / MZDSK_CPM_RECORD_SIZE;
    /* 512B sektor = 4 záznamy po 128 B */
    const uint32_t record = (uint32_t) cpm_block * rec_per_block + (uint32_t) index * 4u;
    if ( record / rec_per_block > cfg->cpm_dpb.dsm ) return false;
    uint8_t t;
    uint8_t s;
    uint16_t off;
    mzdsk_cpm_record_to_physical ( &cfg->cpm_dpb, record, &t, &s, &off );
    if ( t > max_track ) return false;
    *out_track = t;
    *out_sector = s;
    return true;
}


bool panel_hexdump_cpm_map_matches ( const st_HEXDUMP_BLOCK_CONFIG *cfg )
{
    if ( !cfg ) return false;
    st_HEXDUMP_BLOCK_CONFIG preset;
    cpm_preset_config ( &preset, &cfg->cpm_dpb );
    return cfg->origin_track == preset.origin_track && cfg->origin_sector == preset.origin_sector
           && cfg->first_block == preset.first_block && cfg->sectors_per_block == preset.sectors_per_block
           && cfg->sector_order == preset.sector_order;
}


void panel_hexdump_preset_whole_disk ( st_PANEL_HEXDUMP_DATA *hd )
{
    hd->block_config.origin_track = 0;
    hd->block_config.origin_sector = hd->first_sector_id0 ? hd->first_sector_id0 : 1;
    hd->block_config.first_block = 0;
    hd->block_config.sectors_per_block = 1;
    hd->block_config.sector_order = HEXDUMP_SECTOR_ORDER_ID;
    hd->block_config.cpm_map = false;
}


void panel_hexdump_preset_cpm ( st_PANEL_HEXDUMP_DATA *hd,
                                 const st_MZDSK_CPM_DPB *dpb )
{
    cpm_preset_config ( &hd->block_config, dpb );
}


void panel_hexdump_set_invert ( st_PANEL_HEXDUMP_DATA *hd, bool on )
{
    if ( !hd ) return;
    hd->invert = on;
    hd->invert_auto = false;
}


void panel_hexdump_set_invert_auto ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    if ( !hd ) return;
    hd->invert_auto = true;
    hd->invert = panel_hexdump_auto_inverted ( hd, disc, hd->track );
}


bool panel_hexdump_cursor_info ( const st_PANEL_HEXDUMP_DATA *hd, st_PANEL_HEXDUMP_CURSOR_INFO *ci )
{
    if ( !ci ) return false;
    memset ( ci, 0, sizeof ( *ci ) );
    if ( !hd ) return false;

    ci->track = hd->track;
    ci->sector = hd->sector;
    if ( !hd->is_loaded || hd->data_size == 0 ||
         hd->cursor_pos < 0 || hd->cursor_pos >= (int) hd->data_size ) {
        return false;
    }

    const uint32_t off = (uint32_t) hd->cursor_pos;
    ci->valid = true;
    ci->offset = off;

    /* sektor, do kterého kurzor padne (v režimu Block jeden ze sectors_per_block) */
    uint32_t acc = 0;
    for ( int i = 0; i < hd->span_count; i++ ) {
        if ( off < acc + hd->span_size[i] ) {
            ci->track = hd->span_track[i];
            ci->sector = hd->span_sector[i];
            ci->has_file_offset = hd->span_has_offset[i];
            if ( ci->has_file_offset ) ci->file_offset = hd->span_file_offset[i] + ( off - acc );
            break;
        }
        acc += hd->span_size[i];
    }

    ci->disk_byte = hd->data[off];
    ci->value = hd->invert ? (uint8_t) ~hd->data[off] : hd->data[off];
    if ( off + 1 < hd->data_size ) {
        const uint8_t next = hd->invert ? (uint8_t) ~hd->data[off + 1] : hd->data[off + 1];
        ci->has_word = true;
        ci->word_le = (uint16_t) ( ci->value | ( next << 8 ) );
    }

    /* "1001 0010": horní nibble, mezera, dolní nibble */
    int p = 0;
    for ( int bit = 7; bit >= 0; bit-- ) {
        ci->bin[p++] = ( ci->value & ( 1u << bit ) ) ? '1' : '0';
        if ( bit == 4 ) ci->bin[p++] = ' ';
    }
    ci->bin[p] = '\0';
    return true;
}


bool panel_hexdump_navigate ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, const st_HEXDUMP_NAV *nav )
{
    if ( !hd || !disc || !nav ) return false;

    const bool dirty = hd->edit_mode && hd->edit_dirty;
    en_HEXDUMP_ADDR_MODE mode = hd->addr_mode;
    uint16_t t = hd->track;
    uint16_t s = hd->sector;
    int32_t b = hd->block;
    const int dir = ( nav->dir > 0 ) ? 1 : ( ( nav->dir < 0 ) ? -1 : 0 );

    switch ( nav->kind ) {
        case HEXDUMP_NAV_GOTO: {
            int tt = nav->track;
            if ( tt < 0 ) tt = 0;
            if ( tt > (int) hd->max_track ) tt = (int) hd->max_track;
            /* ID sektoru do rozsahu ID cílové stopy (sds400: strana 0 ID 11-20) */
            uint16_t lo = 1, hi = 1;
            if ( !track_id_range ( disc, (uint16_t) tt, &lo, &hi ) ) {
                uint16_t n = 0, ssize = 0;
                panel_hexdump_get_track_params ( disc, (uint16_t) tt, &n, &ssize );
                hi = n > 0 ? n : 1;
            }
            int ss = nav->sector;
            if ( ss > (int) hi ) ss = (int) hi;
            if ( ss < (int) lo ) ss = (int) lo;
            t = (uint16_t) tt;
            s = (uint16_t) ss;
            mode = HEXDUMP_ADDR_TRACK_SECTOR;
            break;
        }

        case HEXDUMP_NAV_BLOCK:
            b = (int32_t) nav->block;
            mode = HEXDUMP_ADDR_BLOCK;
            break;

        case HEXDUMP_NAV_PAGE:
            if ( dir == 0 ) return false;
            if ( mode == HEXDUMP_ADDR_BLOCK ) {
                /* o blok; blok mimo disk se nepřejde */
                const int32_t saved = hd->block;
                uint16_t bt, bs;
                hd->block = saved + dir;
                const bool ok = panel_hexdump_block_to_track_sector ( hd, disc, &bt, &bs );
                b = hd->block;
                hd->block = saved;
                if ( !ok ) return false;
            } else if ( dir > 0 ) {
                if ( !panel_hexdump_advance_sectors ( disc, HEXDUMP_SECTOR_ORDER_ID, &t, &s, 1, hd->max_track ) ) {
                    return false;
                }
            } else {
                if ( !retreat_sector_id ( disc, &t, &s ) ) return false;
            }
            break;

        case HEXDUMP_NAV_PAGE_TRACK:
            if ( dir == 0 || mode == HEXDUMP_ADDR_BLOCK ) return false;
            if ( dir < 0 && t == 0 ) return false;
            if ( dir > 0 && t >= hd->max_track ) return false;
            t = (uint16_t) ( t + dir );
            s = first_sector_id ( disc, t );
            break;

        case HEXDUMP_NAV_MODE:
            if ( nav->mode == mode ) return false;
            mode = nav->mode;
            break;

        default:
            return false;
    }

    /* stejný cíl (i po oříznutí GOTO): bez pohybu, #41 se neotevře (M9) */
    if ( mode == hd->addr_mode && t == hd->track && s == hd->sector && b == hd->block ) return false;

    if ( dirty ) {
        /* blok mimo disk se změnou neotevře #41 (M9); bez editace se na něj
           přejde a pohled ukáže Out of range */
        if ( nav->kind == HEXDUMP_NAV_BLOCK ) {
            const int32_t saved = hd->block;
            uint16_t bt, bs;
            hd->block = b;
            const bool ok = panel_hexdump_block_to_track_sector ( hd, disc, &bt, &bs );
            hd->block = saved;
            if ( !ok ) return false;
        }
        /* platný cíl: navigace počká na #41 (oprava vady 4 kap. 3 inventury D5) */
        hd->pending_nav = *nav;
        hd->pending = HEXDUMP_PENDING_NAV;
        return false;
    }

    /* přesun: editace bez změn končí (jako dřív při změně navigace) */
    if ( hd->edit_mode ) edit_end ( hd );
    hd->pending = HEXDUMP_PENDING_NONE;
    hd->addr_mode = mode;
    hd->track = t;
    hd->sector = s;
    hd->block = b;
    panel_hexdump_read_sector ( hd, disc );
    hd->refresh_pending = false;
    clamp_cursor ( hd );
    return true;
}


bool panel_hexdump_leave_edit ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    if ( !hd ) return true;

    if ( hd->edit_mode && hd->edit_dirty ) {
        hd->pending = HEXDUMP_PENDING_LEAVE_EDIT;
        return false;
    }

    edit_end ( hd );
    catch_up_refresh ( hd, disc );
    return true;
}


void panel_hexdump_revert_changes ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    if ( !hd || !hd->edit_mode ) return;

    memcpy ( hd->data, hd->undo_data, hd->data_size );
    hd->edit_dirty = false;
    hd->cursor_high_nibble = true;
    hd->pending = HEXDUMP_PENDING_NONE;
    clear_convert_error ( hd );
    catch_up_refresh ( hd, disc );
}


bool panel_hexdump_request_save ( st_PANEL_HEXDUMP_DATA *hd, bool save_as )
{
    if ( !hd || !( hd->edit_mode && hd->edit_dirty ) ) return false;
    hd->pending = save_as ? HEXDUMP_PENDING_SAVE_AS : HEXDUMP_PENDING_SAVE;
    return true;
}


bool panel_hexdump_request_save_copy ( st_PANEL_HEXDUMP_DATA *hd )
{
    if ( !hd || !( hd->edit_mode && hd->edit_dirty ) ) return false;
    hd->pending = HEXDUMP_PENDING_SAVE_COPY;
    return true;
}


/**
 * @brief Zda čekající akce nabízí v #41 Write (OPEN, CLOSE, EXIT; RELOAD ne, ruling D6).
 * @param kind Druh čekající akce.
 * @return true = Write se nabízí.
 */
static bool pending_offers_write ( en_HEXDUMP_PENDING kind )
{
    return kind == HEXDUMP_PENDING_OPEN || kind == HEXDUMP_PENDING_CLOSE || kind == HEXDUMP_PENDING_EXIT;
}


bool panel_hexdump_request_replace ( st_PANEL_HEXDUMP_DATA *hd, en_HEXDUMP_PENDING kind )
{
    if ( !hd || ( !pending_offers_write ( kind ) && kind != HEXDUMP_PENDING_RELOAD ) ) return false;
    if ( !( hd->edit_mode && hd->edit_dirty ) ) return false;
    hd->pending = kind;
    return true;
}


en_HEXDUMP_PENDING panel_hexdump_pending_write ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc,
                                                 st_MZDISK_ERROR_DIALOG *err, bool *disk_written )
{
    if ( disk_written ) *disk_written = false;
    if ( !hd ) return HEXDUMP_PENDING_NONE;

    /* RELOAD Write nemá: Reload ze souboru by zapsané změny stejně zahodil (ruling D6) */
    const en_HEXDUMP_PENDING kind = hd->pending;
    if ( !pending_offers_write ( kind ) ) return HEXDUMP_PENDING_NONE;

    /* akce čeká jen na tuto volbu: po chybě zanikne (modál chyby, editace zůstane) */
    hd->pending = HEXDUMP_PENDING_NONE;
    if ( !panel_hexdump_write ( hd, disc, err, disk_written ) ) return HEXDUMP_PENDING_NONE;
    return kind;
}


en_HEXDUMP_PENDING panel_hexdump_pending_discard ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc )
{
    if ( !hd ) return HEXDUMP_PENDING_NONE;

    const en_HEXDUMP_PENDING kind = hd->pending;
    if ( kind == HEXDUMP_PENDING_NONE ) return HEXDUMP_PENDING_NONE;

    const st_HEXDUMP_NAV nav = hd->pending_nav;
    edit_end ( hd );
    if ( kind == HEXDUMP_PENDING_NAV && disc ) (void) panel_hexdump_navigate ( hd, disc, &nav );
    /* navigace bez pohybu (okraj disku) i ostatní druhy: dohnat odložený přepočet */
    catch_up_refresh ( hd, disc );
    return kind;
}


void panel_hexdump_pending_cancel ( st_PANEL_HEXDUMP_DATA *hd )
{
    if ( !hd ) return;
    hd->pending = HEXDUMP_PENDING_NONE;
}


/**
 * @brief Zapíše napsaný znak do bajtu pod kurzorem podle kódování (ASCII sloupec).
 *
 * Převod podle hd->charset (logika přesunutá z panel_hexdump_imgui.cpp
 * beze změny chování):
 * - Raw: uloží se přímo ASCII hodnota.
 * - SharpMZ-EU/JP -> ASCII: reverzní jednobajtová konverze
 *   sharpmz_cnv_to() / sharpmz_jp_cnv_to().
 * - SharpMZ-EU/JP -> UTF-8 a MZ-CG: reverzní UTF-8 konverze.
 * Každý převod se ověří zpětným převodem (audit H-22: cnv_to() vrací
 * pro neznámé znaky mezeru, tichý zápis 0x20 by poškodil data). Při
 * inverzi se do data[] uloží invertovaná hodnota (data[] drží surové bajty).
 *
 * @param hd    Datový model v editaci s daty.
 * @param typed Napsaný znak 0x20-0x7E.
 * @post Úspěch: bajt zapsán, edit_dirty, chyba převodu smazaná, kurzor +1
 *       (na posledním bajtu zůstane). Nepřevoditelný znak: data beze
 *       změny, edit_convert_error s msgid, znakem a názvem kódování (N17).
 */
static void write_char ( st_PANEL_HEXDUMP_DATA *hd, uint8_t typed )
{
    uint8_t value = typed;
    bool valid = true;
    const char *charset_msgid = N_ ( "Raw ASCII" );

    switch ( hd->charset ) {
        case HEXDUMP_CHARSET_SHARPMZ_EU_ASCII:
            value = sharpmz_cnv_to ( typed );
            if ( sharpmz_cnv_from ( value ) != typed ) valid = false;
            charset_msgid = N_ ( "Sharp MZ EU ASCII" );
            break;

        case HEXDUMP_CHARSET_SHARPMZ_JP_ASCII:
            value = sharpmz_jp_cnv_to ( typed );
            if ( sharpmz_jp_cnv_from ( value ) != typed ) valid = false;
            charset_msgid = N_ ( "Sharp MZ JP ASCII" );
            break;

        case HEXDUMP_CHARSET_SHARPMZ_EU_UTF8:
        case HEXDUMP_CHARSET_SHARPMZ_EU_CG1:
        case HEXDUMP_CHARSET_SHARPMZ_EU_CG2: {
            /* první bajt UTF-8 zpětného převodu musí být napsaný ASCII znak */
            char str[2] = { (char) typed, '\0' };
            value = sharpmz_eu_convert_UTF8_to ( str );
            int conv, print;
            const char *back = sharpmz_eu_convert_to_UTF8 ( value, &conv, &print );
            if ( !conv || !back || (uint8_t) back[0] != typed ) valid = false;
            charset_msgid = N_ ( "Sharp MZ EU (UTF-8)" );
            break;
        }

        case HEXDUMP_CHARSET_SHARPMZ_JP_UTF8:
        case HEXDUMP_CHARSET_SHARPMZ_JP_CG1:
        case HEXDUMP_CHARSET_SHARPMZ_JP_CG2: {
            char str[2] = { (char) typed, '\0' };
            value = sharpmz_jp_convert_UTF8_to ( str );
            int conv, print;
            const char *back = sharpmz_jp_convert_to_UTF8 ( value, &conv, &print );
            if ( !conv || !back || (uint8_t) back[0] != typed ) valid = false;
            charset_msgid = N_ ( "Sharp MZ JP (UTF-8)" );
            break;
        }

        case HEXDUMP_CHARSET_RAW:
        default:
            break;
    }

    if ( !valid ) {
        /* nic nezapsat (bez tiché data corruption), render ukáže hlášku */
        hd->edit_convert_error = true;
        hd->edit_convert_error_msgid = N_ ( "Character '%c' cannot be encoded in %s" );
        hd->edit_convert_error_char = (char) typed;
        hd->edit_convert_error_charset_msgid = charset_msgid;
        return;
    }

    hd->data[hd->cursor_pos] = hd->invert ? (uint8_t) ~value : value;
    hd->edit_dirty = true;
    clear_convert_error ( hd );
    if ( hd->cursor_pos < (int) hd->data_size - 1 ) hd->cursor_pos++;
}


/**
 * @brief Zapíše hex číslici do nibblu bajtu pod kurzorem (hex sloupec).
 *
 * Uživatel edituje zobrazenou hodnotu (po inverzi); do data[] se při
 * inverzi uloží invertovaná. Po horním nibblu následuje dolní, po dolním
 * kurzor přejde na další bajt (na posledním zůstane).
 *
 * @param hd     Datový model v editaci s daty.
 * @param nibble Hodnota 0-15.
 * @post edit_dirty == true.
 */
static void write_nibble ( st_PANEL_HEXDUMP_DATA *hd, int nibble )
{
    const int pos = hd->cursor_pos;
    uint8_t b = hd->invert ? (uint8_t) ~hd->data[pos] : hd->data[pos];

    if ( hd->cursor_high_nibble ) {
        b = (uint8_t) ( ( nibble << 4 ) | ( b & 0x0F ) );
        hd->cursor_high_nibble = false;
    } else {
        b = (uint8_t) ( ( b & 0xF0 ) | nibble );
        hd->cursor_high_nibble = true;
        if ( hd->cursor_pos < (int) hd->data_size - 1 ) hd->cursor_pos++;
    }
    hd->data[pos] = hd->invert ? (uint8_t) ~b : b;
    hd->edit_dirty = true;
}


en_HEXDUMP_KEY_RESULT panel_hexdump_handle_keys ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc,
                                                  const st_HEXDUMP_KEYS *k )
{
    if ( !hd || !k ) return HEXDUMP_KEY_NONE;

    /* pod modálem #41 nic */
    if ( hd->pending != HEXDUMP_PENDING_NONE ) return HEXDUMP_KEY_NONE;

    /* PgUp, PgDn (s Ctrl po stopách) i mimo editaci */
    if ( k->page_up || k->page_down ) {
        if ( !disc ) return HEXDUMP_KEY_NONE;
        st_HEXDUMP_NAV nav;
        memset ( &nav, 0, sizeof ( nav ) );
        nav.kind = k->ctrl ? HEXDUMP_NAV_PAGE_TRACK : HEXDUMP_NAV_PAGE;
        nav.dir = k->page_down ? 1 : -1;
        const bool moved = panel_hexdump_navigate ( hd, disc, &nav );
        return ( moved || hd->pending != HEXDUMP_PENDING_NONE ) ? HEXDUMP_KEY_HANDLED : HEXDUMP_KEY_NONE;
    }

    if ( !hd->is_loaded || hd->data_size == 0 ) return HEXDUMP_KEY_NONE;
    clamp_cursor ( hd );

    bool handled = false;
    const int max_pos = (int) hd->data_size - 1;
    const int before = hd->cursor_pos;

    /* kurzor (i mimo editaci) */
    if ( k->left && hd->cursor_pos > 0 ) {
        hd->cursor_pos--;
        hd->cursor_high_nibble = true;
    }
    if ( k->right && hd->cursor_pos < max_pos ) {
        hd->cursor_pos++;
        hd->cursor_high_nibble = true;
    }
    if ( k->up && hd->cursor_pos >= PANEL_HEXDUMP_COLS ) {
        hd->cursor_pos -= PANEL_HEXDUMP_COLS;
        hd->cursor_high_nibble = true;
    }
    if ( k->down && hd->cursor_pos + PANEL_HEXDUMP_COLS <= max_pos ) {
        hd->cursor_pos += PANEL_HEXDUMP_COLS;
        hd->cursor_high_nibble = true;
    }
    if ( k->home ) {
        hd->cursor_pos = k->ctrl ? 0 : ( hd->cursor_pos / PANEL_HEXDUMP_COLS ) * PANEL_HEXDUMP_COLS;
        hd->cursor_high_nibble = true;
    }
    if ( k->end ) {
        int line_end = ( hd->cursor_pos / PANEL_HEXDUMP_COLS ) * PANEL_HEXDUMP_COLS + PANEL_HEXDUMP_COLS - 1;
        if ( k->ctrl || line_end > max_pos ) line_end = max_pos;
        hd->cursor_pos = line_end;
        hd->cursor_high_nibble = true;
    }
    if ( hd->cursor_pos != before ) handled = true;

    if ( !hd->edit_mode ) return handled ? HEXDUMP_KEY_HANDLED : HEXDUMP_KEY_NONE;

    /* Tab: přepnout hex <-> ASCII */
    if ( k->tab ) {
        hd->cursor_in_ascii = !hd->cursor_in_ascii;
        hd->cursor_high_nibble = true;
        handled = true;
    }

    /* Esc: opustit editaci (se změnou #41) */
    if ( k->escape ) {
        (void) panel_hexdump_leave_edit ( hd, disc );
        return HEXDUMP_KEY_HANDLED;
    }

    /* Ctrl+Enter: Write (K12) */
    if ( k->ctrl_enter && hd->edit_dirty ) return HEXDUMP_KEY_WRITE;

    /* Ctrl bez Alt je zkratka aplikace, ne zápis dat; Alt / Ctrl+Alt (AltGr)
       zapisuje jen znak v ASCII sloupci (N3, bug 2026-12-10-002) */
    const en_HEXDUMP_KEY_INPUT mode = panel_hexdump_key_input_mode ( k->ctrl, k->alt );
    if ( mode == HEXDUMP_KEY_INPUT_NONE ) return handled ? HEXDUMP_KEY_HANDLED : HEXDUMP_KEY_NONE;

    if ( hd->cursor_in_ascii ) {
        if ( k->ch >= 0x20 && k->ch <= 0x7E ) {
            write_char ( hd, k->ch );
            handled = true;
        }
    } else if ( mode == HEXDUMP_KEY_INPUT_KEYS && k->nibble >= 0 && k->nibble <= 15 ) {
        write_nibble ( hd, k->nibble );
        handled = true;
    }

    return handled ? HEXDUMP_KEY_HANDLED : HEXDUMP_KEY_NONE;
}


bool panel_hexdump_write ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, st_MZDISK_ERROR_DIALOG *err,
                           bool *disk_written )
{
    if ( !hd || !disc ) return false;

    const en_MZDSK_RES res = panel_hexdump_write_data ( hd, disc, disk_written );
    if ( res != MZDSK_RES_OK ) {
        /* rozhodnutí 6: chybový modál vrstvy D2, editace a změny zůstanou */
        mzdisk_dlg_error_set_res ( err, N_ ( "Write failed" ), NULL, res, NULL );
        return false;
    }

    catch_up_refresh ( hd, disc );
    return true;
}


bool panel_hexdump_inspector_shown ( const st_PANEL_HEXDUMP_DATA *hd, float panel_w_logical )
{
    return hd && hd->inspector_on && panel_w_logical >= (float) PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W;
}


st_PANEL_HEXDUMP_INSP_TOGGLE panel_hexdump_inspector_toggle ( const st_PANEL_HEXDUMP_DATA *hd, float panel_w_logical )
{
    st_PANEL_HEXDUMP_INSP_TOGGLE t;
    memset ( &t, 0, sizeof ( t ) );
    if ( !hd ) return t;
    t.enabled = ( panel_w_logical >= (float) PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W );
    t.narrow = !t.enabled;
    t.on = panel_hexdump_inspector_shown ( hd, panel_w_logical );
    return t;
}


st_PANEL_HEXDUMP_TB_PLAN panel_hexdump_toolbar_plan ( float avail_w, const st_PANEL_HEXDUMP_TB_WIDTHS *w )
{
    st_PANEL_HEXDUMP_TB_PLAN p;
    memset ( &p, 0, sizeof ( p ) );
    if ( !w ) return p;

    /* kroky 1 až 4 v pořadí N1 (rozhodnutí D6); při zalomení kroky 1 a 2 druhý řádek (akční skupina),
       3 a 4 první */
    const float saving[4] = { w->save_revert, w->save_get_put, w->save_info, w->save_labels };
    static const int rows[4] = { 2, 2, 1, 1 };
    const float full = w->nav_w + w->row_join_w + w->actions_w + w->group_gap + w->toggle_w;
    const st_PANEL_DIR_TB_WRAP t = panel_dir_toolbar_wrap ( avail_w, full, saving, rows, 4,
                                                            w->nav_w + w->group_gap + w->toggle_w, w->actions_w );
    p.level = t.level;
    p.wrap = t.wrap;
    p.revert_icon = t.step_on[0];
    p.icons_get_put = t.step_on[1];
    p.info_in_tip = t.step_on[2];
    p.labels_in_tip = t.step_on[3];
    return p;
}


st_PANEL_HEXDUMP_VIEW_FIT panel_hexdump_view_fit ( float full_w, float avail_w, float total_h, float max_h,
                                                   float row_h, float scrollbar, float border )
{
    st_PANEL_HEXDUMP_VIEW_FIT f;
    memset ( &f, 0, sizeof ( f ) );
    const float limit = ( max_h > row_h ) ? max_h : row_h;
    f.rows_h = ( total_h > max_h ) ? limit : total_h;
    f.vscroll = total_h > f.rows_h;
    f.child_h = f.rows_h;
    f.frame_w = full_w + ( f.vscroll ? scrollbar : 0.0f );
    f.hscroll = f.frame_w > avail_w;
    if ( f.hscroll ) {
        /* vodorovný posuvník: okno řádků o něj poroste, a když není kam, ubere řádkům */
        const float limit_h = ( max_h > row_h + scrollbar ) ? max_h : row_h + scrollbar;
        f.child_h = ( total_h + scrollbar < limit_h ) ? total_h + scrollbar : limit_h;
        f.rows_h = f.child_h - scrollbar;
        f.vscroll = total_h > f.rows_h;
        f.frame_w = ( avail_w > 1.0f ) ? avail_w : 1.0f;
    }
    f.content_w = full_w - border;
    f.view_w = f.frame_w - border - ( f.vscroll ? scrollbar : 0.0f );
    if ( f.view_w < 0.0f ) f.view_w = 0.0f;
    return f;
}


float panel_hexdump_scroll_x ( float scroll, float view_w, float content_w, float margin, st_PANEL_HEXDUMP_SPAN cell,
                               st_PANEL_HEXDUMP_SPAN pair )
{
    const float max = content_w - view_w;
    if ( max <= 0.0f ) return 0.0f;
    if ( scroll < 0.0f ) scroll = 0.0f;
    if ( scroll > max ) scroll = max;
    if ( cell.x1 <= cell.x0 ) return scroll;

    if ( pair.x1 > pair.x0 ) {
        const float x0 = ( pair.x0 < cell.x0 ) ? pair.x0 : cell.x0;
        const float x1 = ( pair.x1 > cell.x1 ) ? pair.x1 : cell.x1;
        if ( x1 - x0 + 2.0f * margin <= view_w ) {
            cell.x0 = x0;
            cell.x1 = x1;
        }
    }

    float t = scroll;
    if ( cell.x0 < scroll ) {
        t = ( cell.x1 + margin <= view_w ) ? 0.0f : cell.x0 - margin;
    } else if ( cell.x1 > scroll + view_w ) {
        t = cell.x1 + margin - view_w;
        if ( t > cell.x0 ) t = cell.x0;     /* pohled užší než buňka s okrajem: přednost má levá hrana */
    }
    if ( t < 0.0f ) t = 0.0f;
    return ( t > max ) ? max : t;
}


bool panel_hexdump_set_block_config ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc,
                                      const st_HEXDUMP_BLOCK_CONFIG *cfg )
{
    if ( !hd || !disc || !cfg ) return false;

    /* Write by s jinou konfigurací zapsal na jiné sektory */
    if ( hd->edit_mode && hd->edit_dirty ) return false;

    st_HEXDUMP_BLOCK_CONFIG c = *cfg;
    /* ruční změna generických polí = lineární adresování podle nich */
    if ( c.cpm_map && !panel_hexdump_cpm_map_matches ( &c ) ) c.cpm_map = false;
    if ( c.origin_track > hd->max_track ) c.origin_track = hd->max_track;
    if ( c.origin_sector < 1 ) c.origin_sector = 1;
    if ( c.sectors_per_block < 1 ) c.sectors_per_block = 1;
    if ( c.sectors_per_block > PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK ) {
        c.sectors_per_block = PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK;
    }

    if ( hd->edit_mode ) edit_end ( hd );
    hd->block_config = c;

    if ( hd->addr_mode == HEXDUMP_ADDR_BLOCK ) {
        panel_hexdump_read_sector ( hd, disc );
        hd->refresh_pending = false;
        clamp_cursor ( hd );
    }
    return true;
}




const char *panel_hexdump_action_disabled_reason ( const st_PANEL_HEXDUMP_DATA *hd,
                                                   en_HEXDUMP_ACTION action, bool busy )
{
    if ( !hd ) return N_ ( "No data." );

    const bool dirty = hd->edit_mode && hd->edit_dirty;

    switch ( action ) {
        case HEXDUMP_ACT_EDIT:
            if ( hd->edit_mode ) return NULL;
            if ( hd->is_loaded && hd->data_size > 0 ) return NULL;
            if ( hd->out_of_range ) return N_ ( "The block is outside the disk." );
            if ( hd->read_error ) return N_ ( "The sector could not be read." );
            return N_ ( "No data." );

        case HEXDUMP_ACT_WRITE:
            if ( busy ) return PANEL_DIR_BUSY_ACTION_TIP;
            return dirty ? NULL : N_ ( "No changes to write." );

        case HEXDUMP_ACT_REVERT:
            return dirty ? NULL : N_ ( "No changes to revert." );

        case HEXDUMP_ACT_GET:
        case HEXDUMP_ACT_PUT:
            return busy ? PANEL_DIR_BUSY_ACTION_TIP : NULL;

        case HEXDUMP_ACT_ORIGIN:
            return dirty ? N_ ( "Write or revert the changes first." ) : NULL;

        default:
            return NULL;
    }
}
