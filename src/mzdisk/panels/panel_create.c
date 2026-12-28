/**
 * @file panel_create.c
 * @brief Logika vytváření nového diskového obrazu (DSK nebo Quick Disk).
 *
 * Obsahuje statická data předdefinovaných presetů, inicializaci stavu,
 * načítání presetů do editovatelných pravidel a kompletní workflow
 * pro vytvoření a volitelné formátování DSK obrazu. Médium Quick Disk
 * vytvoří obraz QDF nebo MZQ přes model mzdsk_qd (create_quick_disk()).
 *
 * Podporované formátovací režimy:
 * - Neformátovaný disk (libovolný preset)
 * - Formátovaný MZ-BASIC (FSMZ)
 * - Formátovaný CP/M SD (Lamač)
 * - Formátovaný CP/M HD (Lucky-Soft)
 * - Formátovaný MRS (Veselý 1993)
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "panels/panel_create.h"
#include "dialogs.h"
#include "i18n.h"

#include "libs/dsk/dsk.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "libs/qd/qd_mzq.h"


/* ====================================================================
 *  Předdefinovaná data presetů
 * ==================================================================== */


/** @brief Mapa sektorů pro Lemmings stopu 16 (10 sektorů, custom řazení). */
static const uint8_t s_lemmings_sector_map[10] = { 1, 6, 2, 7, 3, 8, 4, 9, 5, 21 };


/* --- Pravidla pro každý preset --- */

/** @brief Pravidla pro Custom formát (výchozí: 16x256B normální). */
static const st_PANEL_CREATE_PREDEF_RULE s_rules_custom[] = {
    { 0, 16, 1, 1, NULL, 0xFF }
};

/** @brief Pravidla pro MZ-BASIC (16x256B normální na všech stopách). */
static const st_PANEL_CREATE_PREDEF_RULE s_rules_mzbasic[] = {
    { 0, 16, 1, 1, NULL, 0xFF }
};

/** @brief Pravidla pro CP/M SD (stopa 0: 9x512B LEC, stopa 1: boot 16x256B, stopy 2+: 9x512B LEC). */
static const st_PANEL_CREATE_PREDEF_RULE s_rules_cpm_sd[] = {
    { 0, 9,  2, 2, NULL, 0xE5 },
    { 1, 16, 1, 1, NULL, 0xFF },
    { 2, 9,  2, 2, NULL, 0xE5 }
};

/** @brief Pravidla pro CP/M HD (stopa 0: 18x512B LEC HD, stopa 1: boot 16x256B, stopy 2+: 18x512B LEC HD). */
static const st_PANEL_CREATE_PREDEF_RULE s_rules_cpm_hd[] = {
    { 0, 18, 2, 3, NULL, 0xE5 },
    { 1, 16, 1, 1, NULL, 0xFF },
    { 2, 18, 2, 3, NULL, 0xE5 }
};

/** @brief Pravidla pro MRS (stopa 0: 9x512B LEC, stopa 1: boot 16x256B, stopy 2+: 9x512B LEC). */
static const st_PANEL_CREATE_PREDEF_RULE s_rules_mrs[] = {
    { 0, 9,  2, 2, NULL, 0xE5 },
    { 1, 16, 1, 1, NULL, 0xFF },
    { 2, 9,  2, 2, NULL, 0xE5 }
};

/** @brief Pravidla pro Lemmings (stopa 16: 10x512B custom mapa). */
static const st_PANEL_CREATE_PREDEF_RULE s_rules_lemmings[] = {
    { 0,  9,  2, 2, NULL, 0xE5 },
    { 1,  16, 1, 1, NULL, 0xE5 },
    { 2,  9,  2, 2, NULL, 0xE5 },
    { 16, 10, 2, 0, s_lemmings_sector_map, 0xE5 },
    { 17, 9,  2, 2, NULL, 0xE5 }
};


/**
 * @brief Pole předdefinovaných presetů.
 *
 * Pořadí odpovídá indexům v combo boxu:
 * 0 = Custom, 1 = MZ-BASIC, 2 = CP/M SD, 3 = CP/M HD, 4 = MRS, 5 = Lemmings.
 * Názvy jsou msgid (N_()), render je překládá `_()` při kreslení.
 */
static const st_PANEL_CREATE_PREDEF s_presets[PANEL_CREATE_PRESET_COUNT] = {
    { N_ ( "Custom format" ),      2, 160, 1, s_rules_custom,   false },
    { N_ ( "Sharp MZ-BASIC" ),     2, 160, 1, s_rules_mzbasic,  true  },
    { N_ ( "Sharp LEC CP/M SD" ),  2, 160, 3, s_rules_cpm_sd,   true  },
    { N_ ( "Sharp LEC CP/M HD" ),  2, 160, 3, s_rules_cpm_hd,   true  },
    { N_ ( "Sharp MRS" ),          2, 160, 3, s_rules_mrs,      true  },
    { N_ ( "Sharp Lemmings" ),     2, 160, 5, s_rules_lemmings, false }
};


const st_PANEL_CREATE_PREDEF* panel_create_get_presets ( void )
{
    return s_presets;
}


/* ====================================================================
 *  Inicializace a načítání presetů
 * ==================================================================== */


void panel_create_load_preset ( st_PANEL_CREATE_DATA *data, int preset_idx )
{
    if ( !data || preset_idx < 0 || preset_idx >= PANEL_CREATE_PRESET_COUNT ) return;

    const st_PANEL_CREATE_PREDEF *p = &s_presets[preset_idx];

    data->preset_idx = preset_idx;
    data->sides = p->default_sides;
    data->tracks = p->default_tracks;
    data->count_rules = p->count_rules;
    data->format_filesystem = p->formattable;

    for ( int i = 0; i < p->count_rules && i < PANEL_CREATE_MAX_RULES; i++ ) {
        st_PANEL_CREATE_RULE *r = &data->rules[i];
        const st_PANEL_CREATE_PREDEF_RULE *pr = &p->rules[i];

        r->from_track = pr->from_track;
        r->sectors = pr->sectors;
        r->sector_size_idx = pr->ssize_idx;
        r->order_idx = pr->order_idx;
        r->filler = pr->filler;

        if ( pr->sector_map ) {
            memcpy ( r->sector_map, pr->sector_map, pr->sectors );
        } else {
            dsk_tools_make_sector_map ( pr->sectors,
                (en_DSK_SECTOR_ORDER_TYPE) pr->order_idx,
                r->sector_map );
        }
    }
}


void panel_create_init ( st_PANEL_CREATE_DATA *data, const st_MZDISK_CONFIG *cfg )
{
    if ( !data || !cfg ) return;

    memset ( data, 0, sizeof ( *data ) );
    data->is_open = false;
    data->created = false;
    data->error_msg[0] = '\0';

    strncpy ( data->filename, "new_disk", sizeof ( data->filename ) - 1 );
    /* složka: poslední New Disk, jinak poslední Open, jinak náhradní složka dialogů
       (prázdná by dala cíl "/new_disk.dsk", na macOS z Finderu i dialog v "/") */
    snprintf ( data->directory, sizeof ( data->directory ), "%s",
               mzdisk_config_dialog_dir ( cfg, cfg->last_create_dir ) );

    /* médium: disketa; nový Quick Disk QDF naformátovaný (design, Výchozí volby) */
    data->medium = PANEL_CREATE_MEDIUM_FLOPPY;
    data->qd_format = QD_FORMAT_QDF;
    data->qd_blank = false;

    /* výchozí preset: MZ-BASIC (index 1) */
    panel_create_load_preset ( data, 1 );
}


/* ====================================================================
 *  Editace pravidel a geometrie (K09)
 * ==================================================================== */


/** @brief Index presetu "Sharp LEC CP/M SD" (podporuje jednostranný disk). */
#define PANEL_CREATE_PRESET_CPM_SD 2

/** @brief Index presetu "Sharp LEC CP/M HD" (podporuje jednostranný disk). */
#define PANEL_CREATE_PRESET_CPM_HD 3

/** @brief Počet voleb pořadí sektorů (Custom/Normal/LEC/LEC HD). */
#define PANEL_CREATE_ORDER_COUNT 4

/** @brief Velikost sektoru v bajtech podle sector_size_idx (0 až 3). */
static const uint32_t s_ssize_bytes[] = { 128, 256, 512, 1024 };


void panel_create_mark_custom ( st_PANEL_CREATE_DATA *data )
{
    if ( !data ) return;
    data->preset_idx = PANEL_CREATE_PRESET_CUSTOM;
    data->format_filesystem = false;
}


bool panel_create_add_rule ( st_PANEL_CREATE_DATA *data )
{
    if ( !data || data->count_rules >= PANEL_CREATE_MAX_RULES ) return false;

    st_PANEL_CREATE_RULE *nr = &data->rules[data->count_rules];
    memset ( nr, 0, sizeof ( *nr ) );
    nr->from_track = ( data->count_rules > 0 )
                     ? data->rules[data->count_rules - 1].from_track + 1
                     : 0;
    nr->sectors = 16;
    nr->sector_size_idx = 1;
    nr->order_idx = 1;
    nr->filler = 0xFF;
    dsk_tools_make_sector_map ( (uint8_t) nr->sectors, DSK_SEC_ORDER_NORMAL, nr->sector_map );
    data->count_rules++;

    panel_create_mark_custom ( data );
    return true;
}


bool panel_create_remove_rule ( st_PANEL_CREATE_DATA *data, int idx )
{
    if ( !data || data->count_rules <= 1 || idx < 0 || idx >= data->count_rules ) return false;

    for ( int j = idx; j < data->count_rules - 1; j++ ) {
        data->rules[j] = data->rules[j + 1];
    }
    data->count_rules--;
    /* první pravidlo platí vždy od stopy 0 */
    data->rules[0].from_track = 0;

    panel_create_mark_custom ( data );
    return true;
}


void panel_create_set_rule_order ( st_PANEL_CREATE_DATA *data, int idx, int order_idx )
{
    if ( !data || idx < 0 || idx >= data->count_rules ) return;
    if ( order_idx < 0 || order_idx >= PANEL_CREATE_ORDER_COUNT ) return;

    st_PANEL_CREATE_RULE *r = &data->rules[idx];
    r->order_idx = order_idx;
    if ( order_idx != DSK_SEC_ORDER_CUSTOM ) {
        dsk_tools_make_sector_map ( (uint8_t) r->sectors, (en_DSK_SECTOR_ORDER_TYPE) order_idx, r->sector_map );
    }
    panel_create_mark_custom ( data );
}


/**
 * @brief Ořízne požadovaný počet stop na platný rozsah pro daný počet stran.
 *
 * Ořez na 1 až DSK_MAX_TOTAL_TRACKS; při dvou stranách lichý počet
 * zaokrouhlí nahoru na sudý (na DSK_MAX_TOTAL_TRACKS, který je sudý, dolů).
 * Preset ani data nemění - sdílí ho panel_create_set_tracks() (změna
 * uživatelem, preset ponechá) a panel_create_set_sides() (srovnání
 * po změně stran, preset řídí výjimka Sides).
 *
 * @param tracks Požadovaný celkový počet absolutních stop.
 * @param sides  Počet stran (1 nebo 2).
 * @return Platný počet stop.
 */
static int create_clamp_tracks ( int tracks, int sides )
{
    if ( tracks < 1 ) tracks = 1;
    if ( tracks > DSK_MAX_TOTAL_TRACKS ) tracks = DSK_MAX_TOTAL_TRACKS;
    if ( sides == 2 && ( tracks % 2 ) != 0 ) {
        tracks++;
        if ( tracks > DSK_MAX_TOTAL_TRACKS ) tracks -= 2;
    }
    return tracks;
}


void panel_create_set_tracks ( st_PANEL_CREATE_DATA *data, int tracks )
{
    if ( !data ) return;
    /* preset ani Format se nemění: formátovací funkce presetů berou
     * data->tracks (rozhodnutí Michala 2026-12-10, výjimka z K09) */
    data->tracks = create_clamp_tracks ( tracks, data->sides );
}


void panel_create_set_sides ( st_PANEL_CREATE_DATA *data, int sides )
{
    if ( !data || ( sides != 1 && sides != 2 ) || sides == data->sides ) return;

    data->sides = sides;
    if ( data->preset_idx != PANEL_CREATE_PRESET_CPM_SD
         && data->preset_idx != PANEL_CREATE_PRESET_CPM_HD ) {
        panel_create_mark_custom ( data );
    }
    /* dvě strany potřebují sudý počet stop; srovnání preset nepřepíná */
    data->tracks = create_clamp_tracks ( data->tracks, data->sides );
}


bool panel_create_open_map ( st_PANEL_CREATE_DATA *data, int idx )
{
    if ( !data || idx < 0 || idx >= data->count_rules ) return false;
    memcpy ( data->map_edit, data->rules[idx].sector_map, sizeof ( data->map_edit ) );
    data->map_rule_idx = idx;
    data->map_open = true;
    return true;
}


void panel_create_apply_map ( st_PANEL_CREATE_DATA *data )
{
    if ( !data ) return;
    const int idx = data->map_rule_idx;
    if ( idx < 0 || idx >= data->count_rules ) return;

    st_PANEL_CREATE_RULE *r = &data->rules[idx];
    int n = r->sectors;
    if ( n < 0 ) n = 0;
    if ( n > DSK_MAX_SECTORS ) n = DSK_MAX_SECTORS;
    memcpy ( r->sector_map, data->map_edit, (size_t) n );
    r->order_idx = DSK_SEC_ORDER_CUSTOM;
    data->map_open = false;
    panel_create_mark_custom ( data );
}


/* ====================================================================
 *  Rozvržení okna: ustálení, horní hrana, stropy (W1 a S3 posudku D2)
 * ==================================================================== */


/** @brief Tolerance shody dvou měření rozměru okna v px (panel_create_settle_update()). */
#define PANEL_CREATE_SETTLE_EPS 0.5f


/**
 * @brief Zaokrouhlí rozměr v px dolů na celé px (bez libm).
 *
 * @param v Rozměr v px; |v| musí být menší než rozsah typu long.
 * @return Největší celé číslo <= v.
 */
static float px_floor ( float v )
{
    const float t = (float) (long) v;
    return ( t > v ) ? t - 1.0f : t;
}


/**
 * @brief Zaokrouhlí rozměr v px nahoru na celé px (bez libm).
 *
 * @param v Rozměr v px; |v| musí být menší než rozsah typu long.
 * @return Nejmenší celé číslo >= v.
 */
static float px_ceil ( float v )
{
    const float t = (float) (long) v;
    return ( t < v ) ? t + 1.0f : t;
}


/**
 * @brief Shodují se dvě měření rozměru (rozdíl menší než PANEL_CREATE_SETTLE_EPS)?
 *
 * @param a První rozměr v px.
 * @param b Druhý rozměr v px.
 * @return true = shoda.
 */
static bool px_same ( float a, float b )
{
    const float d = a - b;
    return ( d < PANEL_CREATE_SETTLE_EPS ) && ( d > -PANEL_CREATE_SETTLE_EPS );
}


void panel_create_settle_reset ( st_PANEL_CREATE_SETTLE *s )
{
    if ( !s ) return;
    memset ( s, 0, sizeof ( *s ) );
}


bool panel_create_settle_update ( st_PANEL_CREATE_SETTLE *s, float win_h, float body_h, float need_h )
{
    if ( !s ) return true;
    if ( s->settled ) {
        /* snímek se kreslil viditelně */
        if ( s->visible_frames < 1000000 ) s->visible_frames++;
        return true;
    }

    const bool same = ( s->frames > 0 ) && px_same ( win_h, s->last_win_h ) && px_same ( body_h, s->last_body_h )
                      && px_same ( need_h, s->last_need_h );
    s->frames++;
    s->last_win_h = win_h;
    s->last_body_h = body_h;
    s->last_need_h = need_h;
    if ( same || s->frames >= PANEL_CREATE_SETTLE_MAX_FRAMES ) s->settled = true;
    return s->settled;
}


float panel_create_window_top ( float host_h, float top_frac, float min_top, float bottom, float need_h )
{
    float top = px_floor ( host_h * top_frac );
    if ( need_h > 0.0f ) {
        const float need = px_ceil ( need_h );
        if ( top + need > bottom ) {
            /* posun výš, nejvýš na spodek lišty (výchozí hrana nad lištou se jen nesnižuje) */
            const float raised = px_floor ( bottom - need );
            const float limit = ( min_top < top ) ? min_top : top;
            top = ( raised < limit ) ? limit : raised;
        }
    }
    return top;
}


float panel_create_body_max_h ( float max_h, float head_h, float tail_h, float pad_y, float min_h )
{
    const float h = px_floor ( max_h - head_h - tail_h - pad_y );
    return ( h < min_h ) ? min_h : h;
}


bool panel_create_rules_capped ( int count_rules, float rest_h, float capped_h, float body_max_h )
{
    if ( count_rules <= PANEL_CREATE_RULES_VISIBLE_ROWS ) return false;
    return rest_h + capped_h <= body_max_h;
}


uint64_t panel_create_total_bytes ( const st_PANEL_CREATE_DATA *data )
{
    if ( !data || data->count_rules < 1 ) return 0;

    uint64_t total = 0;
    for ( int abs_t = 0; abs_t < data->tracks; abs_t++ ) {
        int rule_idx = 0;
        for ( int r = 0; r < data->count_rules; r++ ) {
            if ( data->rules[r].from_track <= abs_t ) rule_idx = r;
        }
        const st_PANEL_CREATE_RULE *rule = &data->rules[rule_idx];
        const int ss = rule->sector_size_idx;
        if ( ss < 0 || ss > 3 ) continue;
        total += (uint64_t) rule->sectors * s_ssize_bytes[ss];
    }
    return total;
}


/* ====================================================================
 *  Mapovací tabulka sector size index -> en_DSK_SECTOR_SIZE
 * ==================================================================== */


/** @brief Převodní tabulka z indexu velikosti sektoru na enum en_DSK_SECTOR_SIZE. */
static const en_DSK_SECTOR_SIZE s_ssize_values[] = {
    DSK_SECTOR_SIZE_128,    /* index 0 */
    DSK_SECTOR_SIZE_256,    /* index 1 */
    DSK_SECTOR_SIZE_512,    /* index 2 */
    DSK_SECTOR_SIZE_1024    /* index 3 */
};


/* ====================================================================
 *  Vytvoření diskety
 * ==================================================================== */


/** @brief Formátování nového DSK (číslo = index presetu, 0 = jen geometrie podle pravidel). */
typedef enum en_CREATE_FORMAT {
    CREATE_FORMAT_NONE = 0,     /**< neformátovaný disk podle data->rules */
    CREATE_FORMAT_BASIC = 1,    /**< MZ-BASIC (FSMZ) */
    CREATE_FORMAT_CPM_SD = 2,   /**< CP/M SD */
    CREATE_FORMAT_CPM_HD = 3,   /**< CP/M HD */
    CREATE_FORMAT_MRS = 4,      /**< MRS */
} en_CREATE_FORMAT;

/** @brief Výchozí číslo bloku, kde začíná FAT na MRS disketě. */
#define FSMRS_DEFAULT_FAT_BLOCK 36

/* error_msg musí pojmout předponu a celý text selhání uložení (mzdisk_dlg_save_failure_text() s cestou kopie) */
_Static_assert ( sizeof ( ( (st_PANEL_CREATE_DATA *) 0 )->error_msg ) >= MZDISK_DLG_REASON_MAX + 64,
                 "panel_create error_msg must hold a save failure text" );


/**
 * @brief Zapíše do otevřeného média neformátovaný DSK podle pravidel geometrie z UI stavu.
 *
 * @param handler Otevřený paměťový handler.
 * @param data Datový model s pravidly geometrie.
 * @return EXIT_SUCCESS při úspěchu, EXIT_FAILURE při chybě (i nedostatek paměti).
 */
static int create_rules_image ( st_HANDLER *handler, st_PANEL_CREATE_DATA *data )
{
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) calloc ( 1, dsk_tools_compute_description_size ( (uint8_t) data->count_rules ) );
    if ( !desc ) return EXIT_FAILURE;

    desc->tracks = (uint8_t) ( data->tracks / data->sides );
    desc->sides = (uint8_t) data->sides;
    desc->count_rules = (uint16_t) data->count_rules;

    for ( int r = 0; r < data->count_rules; r++ ) {
        dsk_tools_assign_description ( desc, (uint8_t) r,
            (uint8_t) data->rules[r].from_track,
            (uint8_t) data->rules[r].sectors,
            s_ssize_values[data->rules[r].sector_size_idx],
            (en_DSK_SECTOR_ORDER_TYPE) data->rules[r].order_idx,
            data->rules[r].sector_map,
            data->rules[r].filler );
    }

    int ret = dsk_tools_create_image ( handler, desc );
    free ( desc );
    return ret;
}


/**
 * @brief Zapíše do otevřeného média prázdný DSK s geometrií MRS (souborový systém zapíše až fsmrs_format_fs()).
 *
 * @param handler Otevřený paměťový handler.
 * @param tracks_per_side Počet stop na stranu.
 * @param sides Počet stran.
 * @return EXIT_SUCCESS při úspěchu, EXIT_FAILURE při chybě (i nedostatek paměti).
 */
static int create_mrs_image ( st_HANDLER *handler, uint8_t tracks_per_side, uint8_t sides )
{
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) calloc ( 1, dsk_tools_compute_description_size ( 3 ) );
    if ( !desc ) return EXIT_FAILURE;

    desc->count_rules = 3;
    desc->sides = sides;
    desc->tracks = tracks_per_side;

    dsk_tools_assign_description ( desc, 0, 0,
        9, DSK_SECTOR_SIZE_512,
        DSK_SEC_ORDER_INTERLACED_LEC, NULL, 0xE5 );
    dsk_tools_assign_description ( desc, 1, 1,
        MZDSK_FSMZ_SECTORS_ON_TRACK, MZDSK_FSMZ_SECTOR_SSIZE,
        DSK_SEC_ORDER_NORMAL, NULL, 0xFF );
    dsk_tools_assign_description ( desc, 2, 2,
        9, DSK_SECTOR_SIZE_512,
        DSK_SEC_ORDER_INTERLACED_LEC, NULL, 0xE5 );

    int ret = dsk_tools_create_image ( handler, desc );
    free ( desc );
    return ret;
}


/**
 * @brief Vytvoří DSK v paměti, případně ho naformátuje, a uloží ho do data->created_filepath.
 *
 * Soubor se otevře až s hotovým obrazem (mzdsk_disc_save(), přes obnovovací kopii), takže chyba při vytváření
 * ani plný svazek nezničí soubor, který má nový disk nahradit (bug 2026-12-17-028). Selže-li až přepis souboru,
 * je soubor neúplný a vedle něj zůstane úplná obnovovací kopie. Soubor ani kopii funkce nemaže.
 *
 * @param data Datový model s naplněným created_filepath.
 * @param format Formátování; CREATE_FORMAT_NONE = jen geometrie podle pravidel.
 * @return EXIT_SUCCESS; EXIT_FAILURE s data->error_msg (přeložený `_()` při vzniku), u chyby uložení s důvodem,
 *         detailem knihovny a cestou ke kopii (mzdisk_dlg_save_failure_text()) jako u chyby Save.
 */
static int create_floppy ( st_PANEL_CREATE_DATA *data, en_CREATE_FORMAT format )
{
    st_HANDLER *handler = generic_driver_open_memory ( NULL, &g_memory_driver_realloc, 1 );
    if ( !handler ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s", _ ( "Memory allocation failed" ) );
        return EXIT_FAILURE;
    }
    handler->spec.memspec.swelling_enabled = 1;

    const uint8_t sides = (uint8_t) data->sides;
    const uint8_t tracks = (uint8_t) data->tracks;
    const uint8_t tracks_per_side = (uint8_t) ( data->tracks / data->sides );
    const char *failed;
    int ret;
    switch ( format ) {
        case CREATE_FORMAT_BASIC:
            ret = mzdsk_tools_format_basic ( handler, tracks_per_side, sides );
            failed = _ ( "Error formatting MZ-BASIC disk" );
            break;
        case CREATE_FORMAT_CPM_SD:
            ret = mzdsk_tools_format_cpm_sd ( handler, tracks, sides );
            failed = _ ( "Error formatting CP/M SD disk" );
            break;
        case CREATE_FORMAT_CPM_HD:
            ret = mzdsk_tools_format_cpm_hd ( handler, tracks, sides );
            failed = _ ( "Error formatting CP/M HD disk" );
            break;
        case CREATE_FORMAT_MRS:
            ret = create_mrs_image ( handler, tracks_per_side, sides );
            failed = _ ( "Error creating MRS DSK image" );
            break;
        default:
            ret = create_rules_image ( handler, data );
            failed = _ ( "Error creating DSK image" );
            break;
    }
    if ( ret != EXIT_SUCCESS ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s", failed );
        generic_driver_close ( handler );
        free ( handler );
        return EXIT_FAILURE;
    }

    st_MZDSK_DISC disc;
    if ( mzdsk_disc_attach_memory ( &disc, handler, data->created_filepath, FILE_DRIVER_OPMODE_RW ) != MZDSK_RES_OK ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s", failed );
        return EXIT_FAILURE;
    }

    if ( format == CREATE_FORMAT_MRS ) {
        disc.sector_info_cb = fsmrs_sector_info_cb;
        disc.sector_info_cb_data = NULL;
        en_MZDSK_RES res = fsmrs_format_fs ( &disc, FSMRS_DEFAULT_FAT_BLOCK );
        if ( res != MZDSK_RES_OK ) {
            snprintf ( data->error_msg, sizeof ( data->error_msg ),
                       _ ( "MRS filesystem initialization failed: %s" ), mzdsk_get_error ( res ) );
            mzdsk_disc_close ( &disc );
            return EXIT_FAILURE;
        }
    }

    en_MZDSK_RES res = mzdsk_disc_save ( &disc );
    if ( res != MZDSK_RES_OK ) {
        /* text se skládá před mzdsk_disc_close(): detail a cesta kopie patří disku;
         * jen MZDSK_RES_DSK_ERROR je nastavuje (ostatní kódy mohou nést starší stav) */
        const bool dsk_err = ( res == MZDSK_RES_DSK_ERROR );
        char why[MZDISK_DLG_REASON_MAX];
        mzdisk_dlg_save_failure_text ( why, sizeof ( why ), res,
                                       dsk_err ? mzdsk_disc_save_error_detail ( &disc ) : NULL,
                                       dsk_err ? mzdsk_disc_rescue_path ( &disc ) : NULL,
                                       mzdsk_disc_rescue_is_current ( &disc ) );
        int len = 0;
        data->error_msg[0] = '\0';
        (void) mzdisk_dlg_append_line ( data->error_msg, sizeof ( data->error_msg ), &len,
                                        _ ( "Cannot save DSK file: %s" ), why );
        mzdsk_disc_close ( &disc );
        return EXIT_FAILURE;
    }

    mzdsk_disc_close ( &disc );
    return EXIT_SUCCESS;
}


/* ====================================================================
 *  Quick Disk
 * ==================================================================== */


void panel_create_set_medium ( st_PANEL_CREATE_DATA *data, int medium )
{
    if ( !data ) return;
    if ( medium != PANEL_CREATE_MEDIUM_FLOPPY && medium != PANEL_CREATE_MEDIUM_QD ) return;
    data->medium = medium;
}


const char *panel_create_extension ( const st_PANEL_CREATE_DATA *data )
{
    if ( !data || data->medium != PANEL_CREATE_MEDIUM_QD ) return ".dsk";
    return ( data->qd_format == QD_FORMAT_MZQ ) ? ".mzq" : ".qdf";
}


uint32_t panel_create_qd_file_size ( const st_PANEL_CREATE_DATA *data )
{
    if ( !data ) return 0;
    /* mzdsk_qd_create(): naformátovaný i Blank mají stejnou délku */
    if ( data->qd_format == QD_FORMAT_QDF ) return QD_QDF_FILE_SIZE;
    if ( data->qd_format == QD_FORMAT_MZQ ) return QD_MZQ_FORMATTED_SIZE;
    return 0;
}


const char *panel_create_qd_blank_note ( const st_PANEL_CREATE_DATA *data )
{
    if ( !data || data->medium != PANEL_CREATE_MEDIUM_QD || !data->qd_blank ) return NULL;
    return N_ ( "Format this disk before adding files." );
}


/**
 * @brief Vytvoří obraz Quick Disku v paměti a uloží ho do souboru.
 *
 * mzdsk_qd_create() podle data->qd_format a data->qd_blank, pak
 * mzdsk_qd_save_image() s GENERIC_DRIVER_SAVE_CREATE_MISSING a vlastní
 * obnovovací kopií (po selhání ve fázi ORIG_* zůstane kopie na disku a její
 * cestu nese hláška, stejně jako u MRS). Dokument v paměti se vždy uvolní.
 *
 * @param filepath Plná cesta k výstupnímu souboru.
 * @param data     Datový model (formát, Blank, error_msg).
 * @return EXIT_SUCCESS; EXIT_FAILURE s data->error_msg.
 */
static int create_quick_disk ( const char *filepath, st_PANEL_CREATE_DATA *data )
{
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    const en_QD_FORMAT fmt = ( data->qd_format == QD_FORMAT_MZQ ) ? QD_FORMAT_MZQ : QD_FORMAT_QDF;
    en_MZDSK_QD_RES res = mzdsk_qd_create ( &doc, fmt, data->qd_blank );
    if ( res != MZDSK_QD_OK ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s%s", _ ( "Cannot create Quick Disk image: " ),
                   _ ( mzdisk_dlg_qd_res_reason ( res ) ) );
        mzdsk_qd_doc_free ( &doc );
        return EXIT_FAILURE;
    }

    st_GENERIC_DRIVER_RESCUE rescue;
    memset ( &rescue, 0, sizeof ( rescue ) );
    res = mzdsk_qd_save_image ( &doc.img, filepath, GENERIC_DRIVER_SAVE_CREATE_MISSING, &rescue );
    mzdsk_qd_doc_free ( &doc );
    if ( res == MZDSK_QD_OK ) {
        generic_driver_rescue_forget ( &rescue );
        return EXIT_SUCCESS;
    }

    char detail[160];
    const char *phase = generic_driver_save_phase_name ( rescue.fail_phase );
    if ( rescue.fail_errno != 0 ) {
        snprintf ( detail, sizeof ( detail ), "%s: %s", phase, strerror ( rescue.fail_errno ) );
    } else {
        snprintf ( detail, sizeof ( detail ), "%s", phase );
    }
    char text[MZDISK_DLG_REASON_MAX];
    mzdisk_dlg_save_failure_text ( text, sizeof ( text ), MZDSK_RES_DSK_ERROR, detail,
                                   generic_driver_rescue_path ( &rescue ), true );
    snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s%s", _ ( "Cannot save Quick Disk file: " ), text );
    /* kopii model nevede: soubor zůstane na disku, cestu nese hláška */
    generic_driver_rescue_forget ( &rescue );
    return EXIT_FAILURE;
}


/* ====================================================================
 *  Hlavní execute funkce
 * ==================================================================== */


void panel_create_target_path ( const st_PANEL_CREATE_DATA *data, char *buf, size_t size )
{
    snprintf ( buf, size, "%s/%s%s", data->directory, data->filename, panel_create_extension ( data ) );
}


int panel_create_execute ( st_PANEL_CREATE_DATA *data, en_MZDISK_TARGET target )
{
    if ( !data ) return EXIT_FAILURE;

    data->error_msg[0] = '\0';
    data->created = false;

    /* Sestavit plnou cestu k souboru */
    panel_create_target_path ( data, data->created_filepath, sizeof ( data->created_filepath ) );

    /* soubor jiného okna nebo vlastní s neuloženými změnami: odmítnout dřív než dotazem
       na přepis i po něm (bugy 2026-12-16-007 a 2026-12-17-001) */
    if ( target != MZDISK_TARGET_OK ) {
        data->confirm_overwrite = false;
        snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s", _ ( mzdisk_dlg_target_reason ( target ) ) );
        return EXIT_FAILURE;
    }

    /* Kontrola existence - pokud soubor existuje a nemáme potvrzení,
       požádáme o potvrzení přepisu přes confirm_overwrite dialog */
    if ( !data->confirm_overwrite ) {
        FILE *test = fopen ( data->created_filepath, "rb" );
        if ( test ) {
            fclose ( test );
            data->confirm_overwrite = true;
            return EXIT_FAILURE;
        }
    }
    data->confirm_overwrite = false;

    int ret;

    if ( data->medium == PANEL_CREATE_MEDIUM_QD ) {
        /* Quick Disk: obraz v paměti a bezpečné uložení; okno volajícího se nemění */
        ret = create_quick_disk ( data->created_filepath, data );
    } else {
        /* preset, který formátovat neumíme, a Custom: jen geometrie */
        const bool format = data->format_filesystem && data->preset_idx >= CREATE_FORMAT_BASIC
                            && data->preset_idx <= CREATE_FORMAT_MRS;
        ret = create_floppy ( data, format ? (en_CREATE_FORMAT) data->preset_idx : CREATE_FORMAT_NONE );
    }

    if ( ret == EXIT_SUCCESS ) {
        data->created = true;
    }

    return ret;
}
