/**
 * @file panel_geometry.c
 * @brief Naplnění datového modelu geometrie + logika editace geometrie.
 *
 * Čte disc->tracks_rules a převádí pravidla geometrie na per-track
 * pole st_PANEL_GEOMETRY_TRACK. Detekuje FSMZ inverzi (16x256B).
 * Čte ID sektorů, velikosti jednotlivých sektorů (smíšené stopy, K18)
 * a filler z track headerů v DSK obrazu.
 * Obsahuje i logiku výběru stopy a předvyplnění formulářů (D4) a řádky
 * tabulky stop se skupinami stejných po sobě jdoucích stop (K09, D5).
 *
 * Editace geometrie: Change Track, Append Tracks, Shrink, Write Sector IDs.
 * Wrappuje funkce z dsk_tools.h s validací a chybovým hlášením; texty
 * výsledků jdou přes gettext (_()), stejně jako zbytek GUI.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include "panel_geometry.h"
#include "libs/dsk/dsk_tools.h"
#include "i18n.h"


/**
 * @brief Načte ID sektorů, velikosti sektorů a filler z track headerů pro všechny absolutní stopy.
 *
 * Pro každou stopu přečte hlavičku (dsk_tools_read_track_header_info()),
 * zkopíruje ID sektorů do data->tracks[].sector_ids[], velikosti sektorů
 * (sinfo[s].ssize přes dsk_decode_sector_size(), kódy nad 3 se berou jako
 * 1024 B; ssize 0 znamená velikost z hlavičky stopy, stejné pravidlo jako
 * dsk_compute_sector_offset() a dsk_tools_sector_iterate() knihovny dsk)
 * do data->tracks[].sector_sizes[] a filler do data->tracks[].filler.
 * Pak nastaví mixed_sizes (velikosti sektorů se liší navzájem; shodná
 * velikost jiná než sector_size hlavičky smíšená není). Stopa, jejíž
 * hlavičku nelze přečíst, má ID a filler nulové a velikosti sektorů rovné
 * sector_size (mixed_sizes false).
 *
 * @param data Datový model s naplněnými tracks (sectors, sector_size, is_inverted).
 * @param disc Otevřený diskový obraz.
 *
 * @pre data->total_tracks a data->tracks[].sectors jsou naplněné, ostatní pole stop vynulovaná.
 * @post Pro každou stopu platí invarianty sector_sizes a mixed_sizes z st_PANEL_GEOMETRY_TRACK.
 */
static void load_sector_ids ( st_PANEL_GEOMETRY_DATA *data, st_MZDSK_DISC *disc )
{
    for ( int i = 0; i < (int) data->total_tracks; i++ ) {
        st_PANEL_GEOMETRY_TRACK *t = &data->tracks[i];
        int nsec = t->sectors;
        if ( nsec > PANEL_GEOMETRY_MAX_SECTORS ) nsec = PANEL_GEOMETRY_MAX_SECTORS;
        for ( int s = 0; s < nsec; s++ ) t->sector_sizes[s] = t->sector_size;

        st_DSK_TRACK_HEADER_INFO info;
        if ( dsk_tools_read_track_header_info ( disc->handler, (uint8_t) i, &info ) != EXIT_SUCCESS ) {
            continue;
        }
        for ( int s = 0; s < nsec; s++ ) {
            t->sector_ids[s] = info.sinfo[s].sector;
            /* ssize 0 = velikost z hlavičky stopy (pravidlo knihovny dsk, dsk.c dsk_compute_sector_offset) */
            t->sector_sizes[s] = ( info.sinfo[s].ssize != 0 )
                                 ? dsk_decode_sector_size ( (en_DSK_SECTOR_SIZE) info.sinfo[s].ssize )
                                 : t->sector_size;
            if ( t->sector_sizes[s] != t->sector_sizes[0] ) t->mixed_sizes = true;
        }
        t->filler = info.filler;
    }
}


void panel_geometry_load ( st_PANEL_GEOMETRY_DATA *data, st_MZDSK_DISC *disc )
{
    memset ( data, 0, sizeof ( *data ) );

    st_DSK_TOOLS_TRACKS_RULES_INFO *tr = disc->tracks_rules;
    if ( !tr ) return;

    data->total_tracks = tr->total_tracks;
    data->sides = tr->sides;

    uint16_t track_idx = 0;

    for ( int i = 0; i < (int) tr->count_rules; i++ ) {
        st_DSK_TOOLS_TRACK_RULE_INFO *r = &tr->rule[i];
        uint16_t sector_size = dsk_decode_sector_size ( r->ssize );
        bool inverted = ( r->sectors == 16 && r->ssize == DSK_SECTOR_SIZE_256 );

        for ( int j = 0; j < (int) r->count_tracks; j++ ) {
            if ( track_idx >= PANEL_GEOMETRY_MAX_TRACKS ) break;

            data->tracks[track_idx].sectors = r->sectors;
            data->tracks[track_idx].sector_size = sector_size;
            data->tracks[track_idx].is_inverted = inverted;
            track_idx++;
        }

        if ( r->sectors > data->max_sectors ) {
            data->max_sectors = r->sectors;
        }
    }

    /* načíst ID sektorů z track headerů */
    load_sector_ids ( data, disc );

    data->is_loaded = true;
}


void panel_geometry_apply_fs_inversion ( st_PANEL_GEOMETRY_DATA *data, bool all )
{
    if ( !data || !all || !data->is_loaded ) return;
    const int n = ( data->total_tracks < PANEL_GEOMETRY_MAX_TRACKS ) ? data->total_tracks : PANEL_GEOMETRY_MAX_TRACKS;
    for ( int i = 0; i < n; i++ ) data->tracks[i].is_inverted = true;
}


int panel_geometry_track_side ( const st_PANEL_GEOMETRY_DATA *g, int track )
{
    const int sides = ( g && g->sides == 2 ) ? 2 : 1;
    return track % sides;
}


int panel_geometry_track_phys ( const st_PANEL_GEOMETRY_DATA *g, int track )
{
    const int sides = ( g && g->sides == 2 ) ? 2 : 1;
    return track / sides;
}


bool panel_geometry_tracks_equal ( const st_PANEL_GEOMETRY_TRACK *a, const st_PANEL_GEOMETRY_TRACK *b )
{
    if ( !a || !b ) return false;
    /* skutečné velikosti sektorů, ne sector_size hlavičky (ruling D5 T6) */
    if ( a->sectors != b->sectors || a->is_inverted != b->is_inverted ) return false;
    const int n = ( a->sectors > PANEL_GEOMETRY_MAX_SECTORS ) ? PANEL_GEOMETRY_MAX_SECTORS : a->sectors;
    for ( int s = 0; s < n; s++ ) {
        if ( a->sector_sizes[s] != b->sector_sizes[s] || a->sector_ids[s] != b->sector_ids[s] ) return false;
    }
    /* filler se nesrovnává (ruling K09) */
    return true;
}


uint16_t panel_geometry_track_size ( const st_PANEL_GEOMETRY_TRACK *t )
{
    if ( !t ) return 0;
    if ( !t->mixed_sizes && t->sectors > 0 && t->sector_sizes[0] != 0 ) return t->sector_sizes[0];
    return t->sector_size;
}


/**
 * @brief Najde skupinu stejných po sobě jdoucích stop, ve které leží @p track (K09).
 *
 * Rozšiřuje úsek od @p track oběma směry, dokud jsou sousední stopy stejné
 * (panel_geometry_tracks_equal()). Protože je porovnání tranzitivní (rovnost
 * polí), dává stejné hranice jako průchod v panel_geometry_build_rows().
 *
 * @param g     Geometrie (naplněná).
 * @param track Absolutní stopa v rozsahu 0..total_tracks-1.
 * @param first Výstup: první stopa úseku.
 * @return Počet stop úseku (1 = samostatná stopa, >= 2 = skupina).
 * @pre g != NULL, first != NULL, track v rozsahu.
 */
static int group_extent ( const st_PANEL_GEOMETRY_DATA *g, int track, int *first )
{
    const int total = ( g->total_tracks > PANEL_GEOMETRY_MAX_TRACKS ) ? PANEL_GEOMETRY_MAX_TRACKS : (int) g->total_tracks;
    int a = track, b = track;
    while ( a > 0 && panel_geometry_tracks_equal ( &g->tracks[a - 1], &g->tracks[track] ) ) a--;
    while ( b + 1 < total && panel_geometry_tracks_equal ( &g->tracks[b + 1], &g->tracks[track] ) ) b++;
    *first = a;
    return b - a + 1;
}


/* =====================================================================
 *  Editace geometrie
 * ===================================================================== */


/**
 * @brief Mapování indexu combo boxu pořadí sektorů na en_DSK_SECTOR_ORDER_TYPE.
 *
 * Index 0 = Normal, 1 = LEC, 2 = LEC HD, 3 = Custom.
 */
static const en_DSK_SECTOR_ORDER_TYPE s_order_map[] = {
    DSK_SEC_ORDER_NORMAL,
    DSK_SEC_ORDER_INTERLACED_LEC,
    DSK_SEC_ORDER_INTERLACED_LEC_HD,
    DSK_SEC_ORDER_CUSTOM,
};


/**
 * @brief Parsuje řetězec custom sektorové mapy "1,2,3,..." do pole uint8_t.
 *
 * @param str Vstupní řetězec (např. "1,3,5,2,4,6").
 * @param out Výstupní pole ID sektorů.
 * @param max_count Maximální počet prvků ve výstupním poli.
 * @return Počet naparsovaných sektorů, nebo -1 při chybě formátu.
 */
static int parse_custom_sector_map ( const char *str, uint8_t *out, int max_count )
{
    if ( !str || !out || max_count <= 0 ) return -1;
    if ( str[0] == '\0' ) return -1;

    int count = 0;
    const char *p = str;

    while ( *p != '\0' && count < max_count ) {
        /* přeskočit mezery */
        while ( *p == ' ' ) p++;
        if ( *p == '\0' ) break;

        /* parsovat číslo */
        char *end = NULL;
        long val = strtol ( p, &end, 10 );
        if ( end == p ) return -1; /* žádné číslo */
        if ( val < 0 || val > 255 ) return -1;

        out[count++] = (uint8_t) val;
        p = end;

        /* přeskočit čárku a mezery */
        while ( *p == ' ' ) p++;
        if ( *p == ',' ) p++;
    }

    return count;
}


/**
 * @brief Společná validace parametrů Append Tracks (modál #38 i panel_geom_edit_append_tracks()).
 *
 * Jediné místo s pravidly přidání stop, aby se kontrola v modálu a v operaci
 * nerozešla.
 *
 * @param e     Editační model (at_*).
 * @param total Současný počet absolutních stop.
 * @param sides Počet stran (1 nebo 2).
 * @return NULL = parametry projdou; jinak důvod (N_(), volající překládá).
 * @pre e != NULL.
 */
static const char *append_check ( const st_PANEL_GEOM_EDIT_DATA *e, int total, int sides )
{
    if ( e->at_count < 1 ) return N_( "Track count must be at least 1" );
    if ( sides == 2 && ( e->at_count % 2 ) != 0 ) return N_( "For 2-sided disks, the track count must be even" );
    if ( total + e->at_count > DSK_MAX_TOTAL_TRACKS )
        return N_( "The image would exceed the maximum number of tracks" );
    if ( e->at_sectors < 1 || e->at_sectors > DSK_MAX_SECTORS ) return N_( "Sector count is out of range" );
    if ( e->at_ssize_idx < 0 || e->at_ssize_idx > 3 ) return N_( "Sector size is out of range" );
    if ( e->at_order_idx < 0 || e->at_order_idx > 3 ) return N_( "Sector order is out of range" );
    if ( s_order_map[e->at_order_idx] == DSK_SEC_ORDER_CUSTOM ) {
        uint8_t map[DSK_MAX_SECTORS];
        const int parsed = parse_custom_sector_map ( e->at_custom_map, map, DSK_MAX_SECTORS );
        if ( parsed < 0 || parsed != e->at_sectors ) return N_( "The sector map must list one ID for each sector" );
    }
    return NULL;
}


/**
 * @brief Společná validace parametru Shrink Image (modál #39 i panel_geom_edit_shrink()).
 *
 * @param new_total Požadovaný nový počet absolutních stop.
 * @param total     Současný počet absolutních stop.
 * @param sides     Počet stran (1 nebo 2).
 * @return NULL = parametr projde; jinak důvod (N_(), volající překládá).
 */
static const char *shrink_check ( int new_total, int total, int sides )
{
    if ( new_total < 1 ) return N_( "New track count must be at least 1" );
    if ( new_total >= total ) return N_( "New track count must be less than the current count" );
    if ( sides == 2 && ( new_total % 2 ) != 0 ) return N_( "For 2-sided disks, the track count must be even" );
    return NULL;
}


void panel_geom_edit_init ( st_PANEL_GEOM_EDIT_DATA *data,
                             const st_MZDSK_DISC *disc )
{
    if ( !data ) return;
    memset ( data, 0, sizeof ( *data ) );

    /* výchozí hodnoty pro Change Track */
    data->ct_sectors = 9;
    data->ct_ssize_idx = 2;   /* 512 B */
    data->ct_order_idx = 0;   /* Normal */

    /* výchozí hodnoty pro Append Tracks */
    data->at_count = 1;
    data->at_sectors = 9;
    data->at_ssize_idx = 2;   /* 512 B */
    data->at_order_idx = 0;   /* Normal */

    /* výchozí hodnota pro Shrink */
    if ( disc && disc->tracks_rules ) {
        int total = (int) disc->tracks_rules->total_tracks;
        data->sh_new_total = ( total > 1 ) ? total - 1 : 1;
    } else {
        data->sh_new_total = 1;
    }
}


/**
 * @brief Po odmítnuté změně stop nastaví výsledek, když je důvodem useknutý obraz.
 * @param data Editační model; `result_msg` se změní jen při návratu true.
 * @param disc Disk, nad kterým operace selhala.
 * @return true = text je nastavený; false = jiný důvod.
 */
static bool result_truncated ( st_PANEL_GEOM_EDIT_DATA *data, const st_MZDSK_DISC *disc )
{
    if ( (int) disc->handler->err != (int) DSK_ERROR_TRUNCATED ) return false;
    snprintf ( data->result_msg, sizeof ( data->result_msg ), "%s",
               _( "The image is truncated. Repair it with mzdsk-dsk first." ) );
    return true;
}


int panel_geom_edit_change_track ( st_PANEL_GEOM_EDIT_DATA *data,
                                    st_MZDSK_DISC *disc )
{
    if ( !data || !disc || !disc->tracks_rules ) return EXIT_FAILURE;

    data->show_result = false;

    /* validace */
    int total = (int) disc->tracks_rules->total_tracks;
    if ( data->ct_track < 0 || data->ct_track >= total ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ),
                   _( "Track %d out of range (0-%d)" ), data->ct_track, total - 1 );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    if ( data->ct_sectors < 1 || data->ct_sectors > DSK_MAX_SECTORS ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ),
                   _( "Sector count %d out of range (1-%d)" ), data->ct_sectors, DSK_MAX_SECTORS );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    if ( data->ct_filler < 0 || data->ct_filler > 255 ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ),
                   _( "Filler byte %d out of range (0-255)" ), data->ct_filler );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    en_DSK_SECTOR_SIZE ssize = (en_DSK_SECTOR_SIZE) data->ct_ssize_idx;
    en_DSK_SECTOR_ORDER_TYPE order = s_order_map[data->ct_order_idx];

    /* sestavit sektorovou mapu */
    uint8_t sector_map[DSK_MAX_SECTORS];

    if ( order == DSK_SEC_ORDER_CUSTOM ) {
        int parsed = parse_custom_sector_map ( data->ct_custom_map, sector_map,
                                                DSK_MAX_SECTORS );
        if ( parsed < 0 || parsed != data->ct_sectors ) {
            /* záporný výsledek není počet: prázdné pole, text, který není číslo, nebo ID mimo 0 až 255 */
            if ( parsed < 0 ) {
                snprintf ( data->result_msg, sizeof ( data->result_msg ), "%s",
                           _( "The sector map must list one ID for each sector" ) );
            } else {
                snprintf ( data->result_msg, sizeof ( data->result_msg ),
                           _( "Custom sector map: expected %d values, got %d" ),
                           data->ct_sectors, parsed );
            }
            data->is_error = true;
            data->show_result = true;
            return EXIT_FAILURE;
        }
    } else {
        dsk_tools_make_sector_map ( (uint8_t) data->ct_sectors, order, sector_map );
    }

    /* provést operaci */
    int res = dsk_tools_change_track ( disc->handler, NULL,
                                         (uint8_t) data->ct_track,
                                         (uint8_t) data->ct_sectors,
                                         ssize, sector_map,
                                         (uint8_t) data->ct_filler );
    if ( res != EXIT_SUCCESS ) {
        if ( !result_truncated ( data, disc ) ) {
            snprintf ( data->result_msg, sizeof ( data->result_msg ),
                       _( "Change track %d failed" ), data->ct_track );
        }
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    snprintf ( data->result_msg, sizeof ( data->result_msg ),
               _( "Track %d changed: %d sectors x %d B" ),
               data->ct_track, data->ct_sectors,
               (int) dsk_decode_sector_size ( ssize ) );
    data->is_error = false;
    data->show_result = true;
    return EXIT_SUCCESS;
}


int panel_geom_edit_append_tracks ( st_PANEL_GEOM_EDIT_DATA *data,
                                     st_MZDSK_DISC *disc )
{
    if ( !data || !disc || !disc->tracks_rules ) return EXIT_FAILURE;

    data->show_result = false;

    int total = (int) disc->tracks_rules->total_tracks;
    int sides = (int) disc->tracks_rules->sides;

    /* validace (stejná pravidla jako modál #38, append_check()) */
    const char *invalid = append_check ( data, total, sides );
    if ( invalid ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ), "%s", _( invalid ) );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    en_DSK_SECTOR_SIZE ssize = (en_DSK_SECTOR_SIZE) data->at_ssize_idx;
    en_DSK_SECTOR_ORDER_TYPE order = s_order_map[data->at_order_idx];

    /* custom mapa pro append */
    uint8_t custom_map[DSK_MAX_SECTORS];
    uint8_t *map_ptr = NULL;

    if ( order == DSK_SEC_ORDER_CUSTOM ) {
        /* počet hodnot ověřilo append_check() */
        (void) parse_custom_sector_map ( data->at_custom_map, custom_map, DSK_MAX_SECTORS );
        map_ptr = custom_map;
    }

    /* sestavit popis - 1 pravidlo */
    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    if ( !desc ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ),
                   _( "Memory allocation failed" ) );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = (uint8_t) ( ( total + data->at_count ) / sides );
    desc->sides = (uint8_t) sides;

    dsk_tools_assign_description ( desc, 0, (uint8_t) total,
                                    (uint8_t) data->at_sectors, ssize,
                                    order, map_ptr,
                                    (uint8_t) data->at_filler );

    /* provést operaci */
    int res = dsk_tools_add_tracks ( disc->handler, desc );
    free ( desc );

    if ( res != EXIT_SUCCESS ) {
        if ( !result_truncated ( data, disc ) ) {
            snprintf ( data->result_msg, sizeof ( data->result_msg ),
                       _( "Append %d tracks failed" ), data->at_count );
        }
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    snprintf ( data->result_msg, sizeof ( data->result_msg ),
               _( "Appended %d tracks (%d sectors x %d B each)" ),
               data->at_count, data->at_sectors,
               (int) dsk_decode_sector_size ( ssize ) );
    data->is_error = false;
    data->show_result = true;
    return EXIT_SUCCESS;
}


int panel_geom_edit_shrink ( st_PANEL_GEOM_EDIT_DATA *data,
                              st_MZDSK_DISC *disc )
{
    if ( !data || !disc || !disc->tracks_rules ) return EXIT_FAILURE;

    data->show_result = false;

    int total = (int) disc->tracks_rules->total_tracks;
    int sides = (int) disc->tracks_rules->sides;

    /* validace (stejná pravidla jako modál #39, shrink_check()) */
    const char *invalid = shrink_check ( data->sh_new_total, total, sides );
    if ( invalid ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ), "%s", _( invalid ) );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    /* provést operaci */
    int res = dsk_tools_shrink_image ( disc->handler, NULL,
                                         (uint8_t) data->sh_new_total );
    if ( res != EXIT_SUCCESS ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ),
                   _( "Shrink to %d tracks failed" ), data->sh_new_total );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    snprintf ( data->result_msg, sizeof ( data->result_msg ),
               _( "Disk shrunk from %d to %d total tracks" ),
               total, data->sh_new_total );
    data->is_error = false;
    data->show_result = true;
    return EXIT_SUCCESS;
}


/* =====================================================================
 *  Edit Sector IDs
 * ===================================================================== */


int panel_geom_edit_apply_sector_ids ( st_PANEL_GEOM_EDIT_DATA *data,
                                        st_MZDSK_DISC *disc )
{
    if ( !data || !disc || !disc->tracks_rules ) return EXIT_FAILURE;

    data->show_result = false;

    if ( !data->si_loaded || data->si_count <= 0 ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ),
                   _( "No sector IDs loaded" ) );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    int total = (int) disc->tracks_rules->total_tracks;
    if ( data->si_track < 0 || data->si_track >= total ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ),
                   _( "Track %d out of range (0-%d)" ), data->si_track, total - 1 );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    int res = dsk_tools_set_sector_ids ( disc->handler,
                                          (uint8_t) data->si_track,
                                          data->si_ids,
                                          (uint8_t) data->si_count );
    if ( res != EXIT_SUCCESS ) {
        snprintf ( data->result_msg, sizeof ( data->result_msg ),
                   _( "Failed to set sector IDs for track %d" ), data->si_track );
        data->is_error = true;
        data->show_result = true;
        return EXIT_FAILURE;
    }

    snprintf ( data->result_msg, sizeof ( data->result_msg ),
               _( "Sector IDs for track %d changed successfully" ), data->si_track );
    data->is_error = false;
    data->show_result = true;
    return EXIT_SUCCESS;
}


/* =====================================================================
 *  Výběr stopy a předvyplnění formulářů (D4)
 * ===================================================================== */


/**
 * @brief Převede velikost sektoru v bajtech na index comba (0-3).
 *
 * @param sector_size Velikost sektoru (128/256/512/1024).
 * @return Index 0-3; neznámá velikost -> 2 (512 B, výchozí formuláře).
 */
static int ssize_to_idx ( uint16_t sector_size )
{
    switch ( sector_size ) {
        case 128: return 0;
        case 256: return 1;
        case 512: return 2;
        case 1024: return 3;
        default: return 2;
    }
}


/**
 * @brief Zformátuje ID sektorů do textu "1,2,3,...".
 *
 * @param ids ID sektorů.
 * @param count Počet ID.
 * @param buf Výstupní buffer (vždy ukončený NUL).
 * @param size Velikost bufferu (> 0).
 */
static void format_sector_map ( const uint8_t *ids, int count, char *buf, size_t size )
{
    size_t pos = 0;
    buf[0] = '\0';
    for ( int i = 0; i < count; i++ ) {
        int n = snprintf ( buf + pos, size - pos, "%s%u", ( i > 0 ) ? "," : "", (unsigned) ids[i] );
        if ( n < 0 || (size_t) n >= size - pos ) break;
        pos += (size_t) n;
    }
}


int panel_geom_edit_detect_order ( const uint8_t *ids, int count )
{
    if ( !ids || count < 1 || count > PANEL_GEOMETRY_MAX_SECTORS ) return 3;

    /* indexy comba 0-2 odpovídají s_order_map[0-2] */
    for ( int idx = 0; idx < 3; idx++ ) {
        uint8_t map[PANEL_GEOMETRY_MAX_SECTORS];
        dsk_tools_make_sector_map ( (uint8_t) count, s_order_map[idx], map );
        if ( memcmp ( map, ids, (size_t) count ) == 0 ) return idx;
    }
    return 3;
}


void panel_geom_edit_select_track ( st_PANEL_GEOM_EDIT_DATA *e,
                                     const st_PANEL_GEOMETRY_DATA *g,
                                     int track )
{
    if ( !e || !g ) return;

    if ( !g->is_loaded || g->total_tracks == 0 ) {
        e->sel_track = -1;
        e->si_loaded = false;
        e->si_count = 0;
        return;
    }

    if ( track < 0 ) track = 0;
    if ( track >= (int) g->total_tracks ) track = (int) g->total_tracks - 1;

    const st_PANEL_GEOMETRY_TRACK *t = &g->tracks[track];
    int nsec = ( t->sectors > PANEL_GEOMETRY_MAX_SECTORS ) ? PANEL_GEOMETRY_MAX_SECTORS : t->sectors;

    e->sel_track = track;
    e->ct_track = track;
    e->ct_sectors = ( nsec > 0 ) ? nsec : 1;
    e->ct_ssize_idx = ssize_to_idx ( t->sector_size );
    e->ct_filler = t->filler;
    e->ct_order_idx = ( nsec > 0 ) ? panel_geom_edit_detect_order ( t->sector_ids, nsec ) : 0;
    e->ct_custom_map[0] = '\0';
    if ( e->ct_order_idx == 3 ) {
        format_sector_map ( t->sector_ids, nsec, e->ct_custom_map, sizeof ( e->ct_custom_map ) );
    }

    e->si_track = track;
    memset ( e->si_ids, 0, sizeof ( e->si_ids ) );
    memcpy ( e->si_ids, t->sector_ids, (size_t) nsec );
    e->si_count = nsec;
    e->si_loaded = true;
    e->si_preset_idx = 0;

    /* vybraná stopa ve skupině stejných stop: skupinu rozbalit, aby byl řádek vidět (K09) */
    if ( track < PANEL_GEOMETRY_MAX_TRACKS ) {
        int first = track;
        if ( group_extent ( g, track, &first ) >= 2 ) e->group_open[first] = true;
    }
}


bool panel_geom_edit_ct_changed ( const st_PANEL_GEOM_EDIT_DATA *e,
                                   const st_PANEL_GEOMETRY_DATA *g )
{
    if ( !e || !g || !g->is_loaded ) return false;
    if ( e->sel_track < 0 || e->sel_track >= (int) g->total_tracks ) return false;

    const st_PANEL_GEOMETRY_TRACK *t = &g->tracks[e->sel_track];
    int nsec = ( t->sectors > PANEL_GEOMETRY_MAX_SECTORS ) ? PANEL_GEOMETRY_MAX_SECTORS : t->sectors;

    if ( e->ct_sectors != nsec ) return true;
    if ( e->ct_ssize_idx != ssize_to_idx ( t->sector_size ) ) return true;
    if ( e->ct_filler != t->filler ) return true;

    int cur_order = ( nsec > 0 ) ? panel_geom_edit_detect_order ( t->sector_ids, nsec ) : 0;
    if ( e->ct_order_idx != cur_order ) return true;

    if ( cur_order == 3 ) {
        uint8_t map[PANEL_GEOMETRY_MAX_SECTORS];
        int parsed = parse_custom_sector_map ( e->ct_custom_map, map, PANEL_GEOMETRY_MAX_SECTORS );
        if ( parsed != nsec ) return true;
        if ( memcmp ( map, t->sector_ids, (size_t) nsec ) != 0 ) return true;
    }
    return false;
}


const char *panel_geom_edit_change_invalid_reason ( const st_PANEL_GEOM_EDIT_DATA *e,
                                                    const st_PANEL_GEOMETRY_DATA *g )
{
    if ( !e || !g || !g->is_loaded || e->sel_track < 0 || e->sel_track >= (int) g->total_tracks )
        return N_( "No geometry data available." );
    if ( !panel_geom_edit_ct_changed ( e, g ) ) return N_( "The values match the track header." );
    if ( e->ct_sectors < 1 || e->ct_sectors > DSK_MAX_SECTORS ) return N_( "Sector count is out of range" );
    if ( e->ct_order_idx == 3 ) {
        uint8_t map[DSK_MAX_SECTORS];
        if ( parse_custom_sector_map ( e->ct_custom_map, map, DSK_MAX_SECTORS ) != e->ct_sectors )
            return N_( "The sector map must list one ID for each sector" );
    }
    return NULL;
}


const char *panel_geom_edit_sector_ids_invalid_reason ( const st_PANEL_GEOM_EDIT_DATA *e )
{
    if ( !e || !e->si_loaded || e->si_count <= 0 ) return N_( "The track has no sectors." );
    return NULL;
}


void panel_geom_edit_after_reload ( st_PANEL_GEOM_EDIT_DATA *e,
                                     const st_PANEL_GEOMETRY_DATA *g )
{
    if ( !e || !g ) return;

    /* potvrzení Change Track (#37) a Write Sector IDs (#40) ukazují a po volbě zapisují
       ct_* / si_*, které výběr stopy níže přepíše z hlavičky: bezpečná výchozí volba
       je potvrzení zavřít (jako Cancel), ne ho tiše změnit (oprava M5 review vlny 2) */
    e->pending_ct = false;
    e->pending_si = false;

    if ( !g->is_loaded || g->total_tracks == 0 ) {
        panel_geom_edit_select_track ( e, g, 0 );
        memset ( e->group_open, 0, sizeof ( e->group_open ) );
        return;
    }

    /* ruling K09 (upřesnění D5 T6): skupiny se po přenačtení sbalí kromě skupiny
       vybrané stopy - tu rozbalí výběr níže, výběr tak zůstane na viditelném řádku */
    memset ( e->group_open, 0, sizeof ( e->group_open ) );
    /* bez výběru (-1) zůstane bez výběru; platný výběr se ořízne a předvyplní (D4 úkol 3) */
    if ( e->sel_track >= 0 ) panel_geom_edit_select_track ( e, g, e->sel_track );
    /* otevřený formulář Append nebo Shrink a jeho rozepsané hodnoty přežijí přenačtení
       panelů (mzdisk_session_reload_panels(), jediná cesta, která Geometry přenačítá;
       vzor Boot Sector): OK modálu hlídá validace proti nové geometrii
       (panel_geom_edit_*_invalid_reason()) */
    if ( !e->pending_at ) panel_geom_edit_prefill_append ( e, g );
    if ( !e->pending_sh ) panel_geom_edit_prefill_shrink ( e, g );
}


void panel_geom_edit_prefill_append ( st_PANEL_GEOM_EDIT_DATA *e, const st_PANEL_GEOMETRY_DATA *g )
{
    if ( !e || !g || !g->is_loaded || g->total_tracks == 0 ) return;

    /* geometrie poslední stopy */
    const st_PANEL_GEOMETRY_TRACK *last = &g->tracks[g->total_tracks - 1];
    int nsec = ( last->sectors > PANEL_GEOMETRY_MAX_SECTORS ) ? PANEL_GEOMETRY_MAX_SECTORS : last->sectors;
    e->at_count = ( g->sides == 2 ) ? 2 : 1;
    e->at_sectors = ( nsec > 0 ) ? nsec : 1;
    e->at_ssize_idx = ssize_to_idx ( last->sector_size );
    e->at_filler = last->filler;
    e->at_order_idx = ( nsec > 0 ) ? panel_geom_edit_detect_order ( last->sector_ids, nsec ) : 0;
    e->at_custom_map[0] = '\0';
    if ( e->at_order_idx == 3 ) {
        format_sector_map ( last->sector_ids, nsec, e->at_custom_map, sizeof ( e->at_custom_map ) );
    }
}


void panel_geom_edit_prefill_shrink ( st_PANEL_GEOM_EDIT_DATA *e, const st_PANEL_GEOMETRY_DATA *g )
{
    if ( !e || !g || !g->is_loaded || g->total_tracks == 0 ) return;

    /* o jeden válec méně: největší platný počet menší než současný (u dvou stran
       sudý, takže i lichý počet stop dá platnou hodnotu: 3 -> 2, 161 -> 160);
       nelze-li (shrink_disabled_reason != NULL), hodnota 1 je jen zástupná,
       tlačítko lišty je zakázané */
    const int total = (int) g->total_tracks;
    const int sh = ( g->sides == 2 ) ? ( ( total - 1 ) & ~1 ) : total - 1;
    e->sh_new_total = ( sh < 1 ) ? 1 : sh;
}


int panel_geometry_summary_fit ( const float *pair_w, int count, float pair_gap, float ellipsis_gap,
                                 float ellipsis_w, float avail, bool *ellipsis )
{
    if ( ellipsis ) *ellipsis = false;
    if ( !pair_w || count <= 0 ) return 0;

    /* šířka prvních k dvojic s mezerami mezi nimi */
    float prefix[PANEL_GEOMETRY_SUMMARY_MAX_PAIRS + 1];
    if ( count > PANEL_GEOMETRY_SUMMARY_MAX_PAIRS ) count = PANEL_GEOMETRY_SUMMARY_MAX_PAIRS;
    prefix[0] = 0.0f;
    for ( int k = 1; k <= count; k++ ) {
        prefix[k] = prefix[k - 1] + pair_w[k - 1] + ( ( k > 1 ) ? pair_gap : 0.0f );
    }
    if ( prefix[count] <= avail ) return count;

    /* celý se nevejde: nejvíc celých dvojic, za kterými se vejde výpustka */
    for ( int k = count - 1; k >= 0; k-- ) {
        const float w = prefix[k] + ( ( k > 0 ) ? ellipsis_gap : 0.0f ) + ellipsis_w;
        if ( w <= avail ) {
            if ( ellipsis ) *ellipsis = true;
            return k;
        }
    }
    return 0;
}


int panel_geometry_sector_width_px ( uint16_t sector_size )
{
    switch ( sector_size ) {
        case 128: return 6;
        case 256: return 8;
        case 512: return 10;
        case 1024: return 14;
        default: return 8;
    }
}


void panel_geometry_sectors_text ( const st_PANEL_GEOMETRY_TRACK *t, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    if ( !t ) {
        buf[0] = '\0';
        return;
    }
    if ( t->mixed_sizes ) {
        /* K18: smíšené velikosti sektorů, jedna velikost by lhala */
        snprintf ( buf, size, ngettext ( "%u sector, mixed", "%u sectors, mixed", (unsigned long) t->sectors ),
                   (unsigned) t->sectors );
        return;
    }
    /* celé formátovací msgid, aby šla přeložit i zkratka "inv" */
    snprintf ( buf, size, t->is_inverted ? _( "%u x %u B inv" ) : _( "%u x %u B" ), (unsigned) t->sectors,
               (unsigned) panel_geometry_track_size ( t ) );
}


/* =====================================================================
 *  Řádky tabulky stop se skupinami stejných stop (K09)
 * ===================================================================== */


int panel_geometry_build_rows ( const st_PANEL_GEOMETRY_DATA *g, const st_PANEL_GEOM_EDIT_DATA *e,
                                st_PANEL_GEOMETRY_ROW *rows, int max )
{
    if ( !g || !g->is_loaded || !rows || max <= 0 ) return 0;
    const int total = ( g->total_tracks > PANEL_GEOMETRY_MAX_TRACKS ) ? PANEL_GEOMETRY_MAX_TRACKS : (int) g->total_tracks;

    int n = 0;
    int t = 0;
    while ( t < total && n < max ) {
        int len = 1;
        while ( t + len < total && panel_geometry_tracks_equal ( &g->tracks[t + len], &g->tracks[t] ) ) len++;
        rows[n].first_track = t;
        rows[n].count = len;
        rows[n].is_child = false;
        n++;
        if ( len >= 2 && e && e->group_open[t] ) {
            for ( int i = 0; i < len && n < max; i++ ) {
                rows[n].first_track = t + i;
                rows[n].count = 1;
                rows[n].is_child = true;
                n++;
            }
        }
        t += len;
    }
    return n;
}


void panel_geometry_toggle_group ( st_PANEL_GEOM_EDIT_DATA *e, const st_PANEL_GEOMETRY_DATA *g, int track )
{
    if ( !e || !g || !g->is_loaded ) return;
    const int total = ( g->total_tracks > PANEL_GEOMETRY_MAX_TRACKS ) ? PANEL_GEOMETRY_MAX_TRACKS : (int) g->total_tracks;
    if ( track < 0 || track >= total ) return;
    int first = track;
    if ( group_extent ( g, track, &first ) < 2 ) return;
    e->group_open[first] = !e->group_open[first];
}


/**
 * @brief Nese řádek výběr stopy? (řádek rozbalené skupiny ne, ten zastupují řádky dětí)
 *
 * @param r Řádek.
 * @param e Editační model (group_open).
 * @return true pro samostatnou stopu, dítě a sbalenou skupinu.
 * @pre r != NULL, e != NULL, r->first_track v rozsahu group_open.
 */
static bool row_carries_selection ( const st_PANEL_GEOMETRY_ROW *r, const st_PANEL_GEOM_EDIT_DATA *e )
{
    if ( r->count < 2 || r->is_child ) return true;
    return !e->group_open[r->first_track];
}


int panel_geometry_rows_sel_index ( const st_PANEL_GEOMETRY_ROW *rows, int n, const st_PANEL_GEOM_EDIT_DATA *e )
{
    if ( !rows || !e || e->sel_track < 0 ) return -1;
    for ( int i = 0; i < n; i++ ) {
        const st_PANEL_GEOMETRY_ROW *r = &rows[i];
        if ( !row_carries_selection ( r, e ) ) continue;
        if ( e->sel_track >= r->first_track && e->sel_track < r->first_track + r->count ) return i;
    }
    return -1;
}


int panel_geometry_rows_step ( const st_PANEL_GEOMETRY_ROW *rows, int n, const st_PANEL_GEOM_EDIT_DATA *e, int step )
{
    if ( step == 0 ) return -1;
    const int dir = ( step > 0 ) ? 1 : -1;
    int i = panel_geometry_rows_sel_index ( rows, n, e );
    if ( i < 0 ) return -1;
    for ( i += dir; i >= 0 && i < n; i += dir ) {
        if ( !row_carries_selection ( &rows[i], e ) ) continue;
        /* nahoru do sbalené skupiny: její poslední stopa (sousední řádek po rozbalení),
           aby šipky nahoru procházely řádky přesně obráceně než šipky dolů */
        if ( dir < 0 && rows[i].count >= 2 && !rows[i].is_child ) return rows[i].first_track + rows[i].count - 1;
        return rows[i].first_track;
    }
    return -1;
}


void panel_geometry_row_click ( st_PANEL_GEOM_EDIT_DATA *e, const st_PANEL_GEOMETRY_DATA *g,
                                const st_PANEL_GEOMETRY_ROW *row )
{
    if ( !e || !g || !row || !g->is_loaded ) return;
    const int first = row->first_track;
    if ( first < 0 || first >= (int) g->total_tracks || first >= PANEL_GEOMETRY_MAX_TRACKS ) return;

    if ( row->count >= 2 && !row->is_child ) {
        /* řádek skupiny: přepnout a vybrat první stopu (výběr by skupinu rozbalil, proto stav předem) */
        const bool was_open = e->group_open[first];
        if ( e->sel_track != first ) panel_geom_edit_select_track ( e, g, first );
        e->group_open[first] = !was_open;
        return;
    }
    if ( e->sel_track != first ) panel_geom_edit_select_track ( e, g, first );
}


const char *panel_geom_edit_append_disabled_reason ( const st_PANEL_GEOMETRY_DATA *g )
{
    if ( !g || !g->is_loaded ) return NULL;
    int step = ( g->sides == 2 ) ? 2 : 1;
    if ( (int) g->total_tracks + step > PANEL_GEOMETRY_MAX_TRACKS ) {
        return N_( "Maximum tracks reached" );
    }
    return NULL;
}


const char *panel_geom_edit_shrink_disabled_reason ( const st_PANEL_GEOMETRY_DATA *g )
{
    if ( !g || !g->is_loaded ) return NULL;
    int sides = ( g->sides == 2 ) ? 2 : 1;
    if ( (int) g->total_tracks <= sides ) {
        return ( sides == 2 ) ? N_( "Disk has only 1 cylinder" ) : N_( "Disk has only 1 track" );
    }
    return NULL;
}


const char *panel_geom_edit_append_invalid_reason ( const st_PANEL_GEOM_EDIT_DATA *e,
                                                    const st_PANEL_GEOMETRY_DATA *g )
{
    if ( !e || !g || !g->is_loaded || g->total_tracks == 0 ) return N_( "No geometry data available." );
    return append_check ( e, (int) g->total_tracks, (int) g->sides );
}


const char *panel_geom_edit_shrink_invalid_reason ( const st_PANEL_GEOM_EDIT_DATA *e,
                                                    const st_PANEL_GEOMETRY_DATA *g )
{
    if ( !e || !g || !g->is_loaded || g->total_tracks == 0 ) return N_( "No geometry data available." );
    return shrink_check ( e->sh_new_total, (int) g->total_tracks, (int) g->sides );
}


bool panel_geom_edit_fill_preset ( st_PANEL_GEOM_EDIT_DATA *e )
{
    if ( !e || !e->si_loaded || e->si_count <= 0 || e->si_count > PANEL_GEOMETRY_MAX_SECTORS ) return false;
    if ( e->si_preset_idx < 1 || e->si_preset_idx > 3 ) return false;
    /* preset 1-3 = pořadí comba Sector order 0-2 (Normal, LEC, LEC HD) */
    uint8_t map[DSK_MAX_SECTORS];
    dsk_tools_make_sector_map ( (uint8_t) e->si_count, s_order_map[e->si_preset_idx - 1], map );
    for ( int i = 0; i < e->si_count; i++ ) e->si_ids[i] = map[i];
    return true;
}
