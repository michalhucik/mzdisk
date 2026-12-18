/**
 * @file panel_qd_track.c
 * @brief Panel Track pro Quick Disk: model mapy stopy, tabulky bloků, výběru a zvětšení (čisté C).
 *
 * Model počítá z dokumentu Quick Disku bloky stopy (vlastní rozbor
 * qd_layout_scan()), jejich oblast vůči rozsahu počtu, vlastníka, ochranu
 * a CRC, a úseky stopy mimo bloky. Popis modelu a pravidel je
 * v panel_qd_track.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "panels/panel_qd_track.h"
#include "libs/qd/qd_dir.h"
#include "panels/panel_qd_info.h"
#include "i18n.h"


/* ------------------------------------------------------------------------
 * Popisky
 * ------------------------------------------------------------------------ */


const char *panel_qd_track_kind_label ( int kind )
{
    switch ( kind ) {
        case QD_BLOCK_COUNT:   return N_ ( "Count" );
        case QD_BLOCK_HEADER:  return N_ ( "Header" );
        case QD_BLOCK_BODY:    return N_ ( "Body" );
        case QD_BLOCK_DATA:    return N_ ( "Data" );
        case QD_BLOCK_PATTERN: return N_ ( "Pattern" );
        case QD_BLOCK_RAW:     return N_ ( "Raw" );
        default:               return "?";
    }
}


const char *panel_qd_track_tail_label ( int tail )
{
    switch ( tail ) {
        case QD_TAIL_CRC_OK:   return N_ ( "CRC OK" );
        case QD_TAIL_CRC_BAD:  return N_ ( "CRC bad" );
        case QD_TAIL_TEXT:     return N_ ( "Text" );
        case QD_TAIL_TEXT_BAD: return N_ ( "Text bad" );
        case QD_TAIL_MISSING:  return N_ ( "Missing" );
        default:               return "?";
    }
}


bool panel_qd_track_tail_ok ( int tail )
{
    return tail == QD_TAIL_CRC_OK || tail == QD_TAIL_TEXT;
}


const char *panel_qd_track_area_label ( int area )
{
    switch ( area ) {
        case PANEL_QD_TRACK_AREA_COUNTED:  return N_ ( "Counted" );
        case PANEL_QD_TRACK_AREA_AFTER:    return N_ ( "After the counted range" );
        case PANEL_QD_TRACK_AREA_NO_COUNT: return N_ ( "No block count" );
        default:                           return "";
    }
}


const char *panel_qd_track_cat_label ( int cat )
{
    switch ( cat ) {
        case PANEL_QD_TRACK_CAT_GAP:     return N_ ( "Gap" );
        case PANEL_QD_TRACK_CAT_SYNC:    return N_ ( "Sync" );
        case PANEL_QD_TRACK_CAT_COUNT:   return N_ ( "Count" );
        case PANEL_QD_TRACK_CAT_HEADER:  return N_ ( "Header" );
        case PANEL_QD_TRACK_CAT_FILE:    return N_ ( "File data" );
        case PANEL_QD_TRACK_CAT_OTHER:   return N_ ( "Other data" );
        case PANEL_QD_TRACK_CAT_PATTERN: return N_ ( "Pattern" );
        case PANEL_QD_TRACK_CAT_UNKNOWN: return N_ ( "Unknown bytes" );
        case PANEL_QD_TRACK_CAT_END:     return N_ ( "End" );
        default:                         return "";
    }
}


const char *panel_qd_track_span_label ( int cat )
{
    switch ( cat ) {
        case PANEL_QD_TRACK_CAT_GAP:     return N_ ( "Gap" );
        case PANEL_QD_TRACK_CAT_PATTERN: return N_ ( "Pattern remainder" );
        case PANEL_QD_TRACK_CAT_OTHER:   return N_ ( "Other data" );
        case PANEL_QD_TRACK_CAT_UNKNOWN: return N_ ( "Unknown bytes" );
        case PANEL_QD_TRACK_CAT_END:     return N_ ( "End" );
        default:                         return "";
    }
}


uint32_t panel_qd_track_cat_rgb ( int cat )
{
    switch ( cat ) {
        case PANEL_QD_TRACK_CAT_GAP:     return PANEL_QD_TRACK_COL_GAP;
        case PANEL_QD_TRACK_CAT_SYNC:    return PANEL_QD_TRACK_COL_SYNC;
        case PANEL_QD_TRACK_CAT_COUNT:   return PANEL_QD_TRACK_COL_COUNT;
        case PANEL_QD_TRACK_CAT_HEADER:  return PANEL_QD_TRACK_COL_HEADER;
        case PANEL_QD_TRACK_CAT_FILE:    return 0xE54D2Eu;  /* první barva palety Block Map; render bere panel_map_palette */
        case PANEL_QD_TRACK_CAT_OTHER:   return PANEL_QD_TRACK_COL_OTHER;
        case PANEL_QD_TRACK_CAT_PATTERN: return PANEL_QD_TRACK_COL_PATTERN;
        case PANEL_QD_TRACK_CAT_UNKNOWN: return PANEL_QD_TRACK_COL_UNKNOWN;
        case PANEL_QD_TRACK_CAT_END:     return PANEL_QD_TRACK_COL_END;
        default:                         return PANEL_QD_TRACK_COL_GAP;
    }
}


/* ------------------------------------------------------------------------
 * Naplnění modelu
 * ------------------------------------------------------------------------ */


/**
 * @brief Uvolní pole modelu (bloky, úseky, řádky) a vynuluje jejich počty.
 * @param d Model.
 */
static void track_free ( st_PANEL_QD_TRACK_DATA *d )
{
    free ( d->blocks );
    free ( d->spans );
    free ( d->rows );
    d->blocks = NULL;
    d->spans = NULL;
    d->rows = NULL;
    d->n_blocks = 0;
    d->n_spans = 0;
    d->n_rows = 0;
}


void panel_qd_track_reset ( st_PANEL_QD_TRACK_DATA *d )
{
    if ( !d ) return;
    track_free ( d );
    memset ( d, 0, sizeof ( *d ) );
    d->sel = -1;
}


bool panel_qd_track_stale ( const st_PANEL_QD_TRACK_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return false;
    if ( !doc || !doc->img.data ) return d->is_loaded;
    return !d->is_loaded || d->key_doc != (const void *) doc || d->key_data != doc->img.data
           || d->key_size != doc->img.size || d->revision != doc->revision;
}


/**
 * @brief Přidá úsek mimo bloky; sousední úsek stejné kategorie prodlouží.
 * @param d     Model.
 * @param cap   Kapacita pole úseků (vstup i výstup).
 * @param start Začátek úseku.
 * @param len   Délka (> 0).
 * @param cat   Kategorie.
 * @return false při selhání alokace.
 */
static bool span_add ( st_PANEL_QD_TRACK_DATA *d, uint32_t *cap, uint32_t start, uint32_t len, int cat )
{
    if ( len == 0 ) return true;
    if ( d->n_spans > 0 ) {
        st_PANEL_QD_TRACK_SPAN *last = &d->spans[d->n_spans - 1];
        if ( last->cat == cat && last->start + last->len == start ) {
            last->len += len;
            return true;
        }
    }
    if ( d->n_spans == *cap ) {
        const uint32_t ncap = *cap ? *cap * 2u : 16u;
        st_PANEL_QD_TRACK_SPAN *n = (st_PANEL_QD_TRACK_SPAN *) realloc ( d->spans, ncap * sizeof ( *n ) );
        if ( !n ) return false;
        d->spans = n;
        *cap = ncap;
    }
    d->spans[d->n_spans].start = start;
    d->spans[d->n_spans].len = len;
    d->spans[d->n_spans].cat = cat;
    d->n_spans++;
    return true;
}


/**
 * @brief Rozdělí bajty stopy mimo bloky na úseky (mezera, zbytek vzoru, jiný zbytek, neznámá data, konec zápisu).
 *
 * Úsek před blokem i je `end + post_sync` předchozího bloku (u prvního 0)
 * až `sync_offset` bloku i, za posledním blokem až konec stopy (stejné
 * úseky jako mzdsk_qd_unknown_bytes()). Bajty od `write_end` dál jsou End,
 * jinak podle tříd knihovny (mzdsk_qd_outside_classes()): neznámé Unknown
 * bytes, zbytek vzoru (R3, R-C, R-D, R-K 2) Pattern remainder, jiný známý
 * zbytek (R-K 1 starý blok počtu, R-L 0FFh na konci MZQ) Other data,
 * ostatní (00h a 16h) mezera.
 *
 * @param d       Model s naplněnými bloky.
 * @param t       Stopa.
 * @param cls     Třídy bajtů stopy z mzdsk_qd_outside_classes() (`track_size` bajtů).
 * @return false při selhání alokace.
 */
static bool track_spans ( st_PANEL_QD_TRACK_DATA *d, const uint8_t *t, const uint8_t *cls )
{
    const uint32_t tsize = d->track_size;
    uint32_t last_nz = 0;
    for ( uint32_t k = tsize; k > 0; k-- ) {
        if ( t[k - 1] != 0x00 ) {
            last_nz = k;
            break;
        }
    }
    d->write_end = last_nz < tsize ? last_nz : tsize;

    uint32_t cap = 0;
    bool ok = true;
    for ( uint32_t i = 0; i <= d->n_blocks && ok; i++ ) {
        uint32_t a = 0;
        if ( i > 0 ) a = d->blocks[i - 1].b.end + d->blocks[i - 1].b.post_sync;
        uint32_t b = ( i < d->n_blocks ) ? d->blocks[i].b.sync_offset : tsize;
        if ( b > tsize ) b = tsize;
        if ( a >= b ) continue;
        uint32_t run_start = a;
        int run_cat = -1;
        for ( uint32_t k = a; k < b; k++ ) {
            int cat;
            if ( k >= d->write_end ) {
                cat = PANEL_QD_TRACK_CAT_END;
            } else if ( cls[k] == MZDSK_QD_OUTSIDE_UNKNOWN ) {
                cat = PANEL_QD_TRACK_CAT_UNKNOWN;
            } else if ( cls[k] == MZDSK_QD_OUTSIDE_PATTERN ) {
                cat = PANEL_QD_TRACK_CAT_PATTERN;
            } else if ( cls[k] == MZDSK_QD_OUTSIDE_REMNANT ) {
                cat = PANEL_QD_TRACK_CAT_OTHER;
            } else {
                cat = PANEL_QD_TRACK_CAT_GAP;
            }
            if ( cat != run_cat ) {
                if ( run_cat >= 0 && !span_add ( d, &cap, run_start, k - run_start, run_cat ) ) ok = false;
                run_start = k;
                run_cat = cat;
            }
        }
        if ( ok && run_cat >= 0 && !span_add ( d, &cap, run_start, b - run_start, run_cat ) ) ok = false;
    }
    for ( uint32_t s = 0; s < d->n_spans; s++ ) d->cats |= 1u << d->spans[s].cat;
    return ok;
}


/**
 * @brief Sestaví řádky tabulky podle `list_gaps`.
 *
 * Bloky v pořadí na stopě; za posledním blokem rozsahu počtu dělicí řádek,
 * pokud za ním nějaký blok je; se zapnutým `list_gaps` mezi bloky úseky
 * mimo bloky v pořadí offsetů.
 *
 * @param d Model.
 * @return false při selhání alokace (řádky zůstanou prázdné).
 */
static bool track_rows ( st_PANEL_QD_TRACK_DATA *d )
{
    free ( d->rows );
    d->rows = NULL;
    d->n_rows = 0;
    d->rows_gaps = d->list_gaps;
    const uint32_t max = d->n_blocks + ( d->list_gaps ? d->n_spans : 0 ) + 1;
    if ( d->n_blocks == 0 && !d->list_gaps ) return true;
    d->rows = (st_PANEL_QD_TRACK_ROW *) malloc ( max * sizeof ( *d->rows ) );
    if ( !d->rows ) return false;

    const bool divider = d->has_count && d->counted_last != UINT32_MAX && d->counted_last + 1 < d->n_blocks;
    uint32_t s = 0;
    for ( uint32_t i = 0; i <= d->n_blocks; i++ ) {
        const uint32_t limit = ( i < d->n_blocks ) ? d->blocks[i].b.sync_offset : UINT32_MAX;
        if ( d->list_gaps ) {
            while ( s < d->n_spans && d->spans[s].start < limit ) {
                d->rows[d->n_rows].kind = PANEL_QD_TRACK_ROW_SPAN;
                d->rows[d->n_rows].index = s;
                d->n_rows++;
                s++;
            }
        }
        if ( i == d->n_blocks ) break;
        d->rows[d->n_rows].kind = PANEL_QD_TRACK_ROW_BLOCK;
        d->rows[d->n_rows].index = i;
        d->n_rows++;
        if ( divider && i == d->counted_last ) {
            d->rows[d->n_rows].kind = PANEL_QD_TRACK_ROW_DIVIDER;
            d->rows[d->n_rows].index = 0;
            d->n_rows++;
        }
    }
    return true;
}


/**
 * @brief Přiřadí blokům vlastníky z výpisu dokumentu (hlavička a tělo souboru N patří souboru N).
 * @param d   Model s naplněnými bloky.
 * @param doc Dokument s platným výpisem (`dir_ok`).
 */
static void track_owners ( st_PANEL_QD_TRACK_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    d->n_files = doc->dir.n_entries;
    for ( uint32_t e = 0; e < doc->dir.n_entries; e++ ) {
        const st_QD_DIR_ENTRY *en = &doc->dir.entries[e];
        const uint32_t idx[2] = { en->header_block, en->body_block };
        for ( int k = 0; k < 2; k++ ) {
            if ( idx[k] == QD_DIR_NO_BLOCK || idx[k] >= d->n_blocks ) continue;
            st_PANEL_QD_TRACK_BLOCK *tb = &d->blocks[idx[k]];
            tb->owner = (int) e;
            tb->owner_named = !( en->flags & QD_DIR_F_HEADER_KIND );
            if ( tb->owner_named ) memcpy ( tb->owner_name, en->hdr.fname, sizeof ( tb->owner_name ) );
        }
    }
}


bool panel_qd_track_load ( st_PANEL_QD_TRACK_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return false;
    if ( !panel_qd_track_stale ( d, doc ) ) return false;

    const bool list_gaps = d->list_gaps;
    const bool detail_open = d->detail_open;
    const bool export_body = d->export_body;
    const int keys_frame = d->keys_frame;
    panel_qd_track_reset ( d );
    d->list_gaps = list_gaps;
    d->detail_open = detail_open;
    d->export_body = export_body;
    d->keys_frame = keys_frame;
    d->counted_last = UINT32_MAX;
    if ( !doc || !doc->img.data ) return true;

    d->is_loaded = true;
    d->key_doc = (const void *) doc;
    d->key_data = doc->img.data;
    d->key_size = doc->img.size;
    d->revision = doc->revision;
    d->format = doc->img.format;
    d->header_size = ( doc->img.format == QD_FORMAT_QDF ) ? QD_QDF_HEADER_SIZE : 0;

    uint32_t tsize = 0;
    const uint8_t *t = qd_image_track ( &doc->img, &tsize );
    if ( !t ) return true;
    d->track_size = tsize;
    d->view_start = 0;
    d->view_len = tsize;

    st_QD_LAYOUT lay;
    if ( qd_layout_scan ( t, tsize, (en_QD_FORMAT) doc->img.format, &lay ) != QD_OK ) return true;
    if ( lay.n_blocks > 0 ) {
        d->blocks = (st_PANEL_QD_TRACK_BLOCK *) calloc ( lay.n_blocks, sizeof ( *d->blocks ) );
        if ( !d->blocks ) {
            qd_layout_free ( &lay );
            return true;
        }
    }
    d->n_blocks = lay.n_blocks;
    d->has_count = lay.has_count != 0;
    d->count = lay.count;
    if ( d->has_count ) d->counted_last = ( d->count < d->n_blocks ) ? d->count : d->n_blocks - 1;

    for ( uint32_t i = 0; i < d->n_blocks; i++ ) {
        st_PANEL_QD_TRACK_BLOCK *tb = &d->blocks[i];
        tb->b = lay.blocks[i];
        tb->owner = -1;
        if ( !d->has_count ) {
            tb->area = PANEL_QD_TRACK_AREA_NO_COUNT;
        } else {
            tb->area = ( i <= d->counted_last ) ? PANEL_QD_TRACK_AREA_COUNTED : PANEL_QD_TRACK_AREA_AFTER;
        }
        tb->prot = tb->area == PANEL_QD_TRACK_AREA_AFTER && panel_qd_track_tail_ok ( tb->b.tail )
                   && tb->b.kind != QD_BLOCK_PATTERN;
        if ( d->format == QD_FORMAT_QDF && ( tb->b.tail == QD_TAIL_CRC_OK || tb->b.tail == QD_TAIL_CRC_BAD )
             && tb->b.tail_offset + QD_QDF_TAIL_SIZE <= tsize && tb->b.tail_offset >= tb->b.marker_offset ) {
            tb->crc_known = true;
            tb->crc_stored = (uint16_t) ( t[tb->b.tail_offset] | ( t[tb->b.tail_offset + 1] << 8 ) );
            tb->crc_computed = qd_crc16 ( t + tb->b.marker_offset, tb->b.tail_offset - tb->b.marker_offset );
        }
    }
    /* třídy bajtů mimo bloky po bajtech: jediná implementace pravidel R3, R-C, R-D, R-K a R-L je v knihovně */
    uint8_t *cls = (uint8_t *) malloc ( tsize ? tsize : 1 );
    if ( cls ) d->unknown_total = mzdsk_qd_outside_classes ( t, tsize, &lay, cls );
    qd_layout_free ( &lay );
    if ( doc->dir_ok ) track_owners ( d, doc );

    for ( uint32_t i = 0; i < d->n_blocks; i++ ) {
        st_PANEL_QD_TRACK_BLOCK *tb = &d->blocks[i];
        switch ( tb->b.kind ) {
            case QD_BLOCK_COUNT:   tb->cat = PANEL_QD_TRACK_CAT_COUNT; break;
            case QD_BLOCK_HEADER:  tb->cat = PANEL_QD_TRACK_CAT_HEADER; break;
            case QD_BLOCK_BODY:    tb->cat = ( tb->owner >= 0 ) ? PANEL_QD_TRACK_CAT_FILE : PANEL_QD_TRACK_CAT_OTHER; break;
            case QD_BLOCK_PATTERN: tb->cat = PANEL_QD_TRACK_CAT_PATTERN; break;
            default:               tb->cat = PANEL_QD_TRACK_CAT_OTHER; break;
        }
        /* R4 Block Map: soubor i začíná na barvě palety i % 8 (těla sousedních souborů dělí hlavička) */
        tb->color = ( tb->cat == PANEL_QD_TRACK_CAT_FILE ) ? tb->owner % 8 : 0;
        d->cats |= 1u << tb->cat;
    }
    if ( d->n_blocks > 0 ) d->cats |= 1u << PANEL_QD_TRACK_CAT_SYNC;

    const bool built = cls && track_spans ( d, t, cls ) && track_rows ( d );
    free ( cls );
    if ( !built ) {
        /* bez paměti: model bez bloků (render ukáže prázdnou stopu) */
        track_free ( d );
        d->cats = 0;
        return true;
    }
    d->scan_ok = true;
    return true;
}


void panel_qd_track_set_list_gaps ( st_PANEL_QD_TRACK_DATA *d, bool on )
{
    if ( !d ) return;
    d->list_gaps = on;
    if ( d->is_loaded && d->scan_ok ) (void) track_rows ( d );
    d->rows_gaps = on;
    if ( d->sel >= 0 ) d->scroll_to_sel = true;
}


int panel_qd_track_row_of_block ( const st_PANEL_QD_TRACK_DATA *d, int block )
{
    if ( !d || block < 0 ) return -1;
    for ( uint32_t r = 0; r < d->n_rows; r++ ) {
        if ( d->rows[r].kind == PANEL_QD_TRACK_ROW_BLOCK && d->rows[r].index == (uint32_t) block ) return (int) r;
    }
    return -1;
}


/* ------------------------------------------------------------------------
 * Texty tabulky a detailu
 * ------------------------------------------------------------------------ */


/**
 * @brief Je index bloku platný?
 * @param d     Model.
 * @param block Index.
 * @return true = 0 <= block < n_blocks.
 */
static bool block_ok ( const st_PANEL_QD_TRACK_DATA *d, int block )
{
    return d && block >= 0 && (uint32_t) block < d->n_blocks;
}


bool panel_qd_track_no_blocks ( const st_PANEL_QD_TRACK_DATA *d )
{
    return d && d->is_loaded && d->n_blocks == 0;
}


void panel_qd_track_owner_text ( const st_PANEL_QD_TRACK_DATA *d, int block, bool jp, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    snprintf ( buf, size, "-" );
    if ( !block_ok ( d, block ) ) return;
    const st_PANEL_QD_TRACK_BLOCK *tb = &d->blocks[block];
    if ( tb->owner < 0 ) return;
    if ( tb->owner_named ) {
        mzdsk_qd_name_to_utf8 ( tb->owner_name, jp, buf, size );
        if ( buf[0] != '\0' ) return;
    }
    snprintf ( buf, size, _ ( "File %u" ), (unsigned) ( tb->owner + 1 ) );
}


void panel_qd_track_cell ( const st_PANEL_QD_TRACK_DATA *d, int row, int col, bool jp, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || row < 0 || (uint32_t) row >= d->n_rows ) return;
    const st_PANEL_QD_TRACK_ROW *r = &d->rows[row];

    if ( r->kind == PANEL_QD_TRACK_ROW_DIVIDER ) {
        if ( col == PANEL_QD_TRACK_COL_KIND ) snprintf ( buf, size, "%s", _ ( "After the counted range" ) );
        return;
    }
    if ( r->kind == PANEL_QD_TRACK_ROW_SPAN ) {
        if ( r->index >= d->n_spans ) return;
        const st_PANEL_QD_TRACK_SPAN *s = &d->spans[r->index];
        switch ( col ) {
            case PANEL_QD_TRACK_COL_KIND:   snprintf ( buf, size, "%s", _ ( panel_qd_track_span_label ( s->cat ) ) ); break;
            case PANEL_QD_TRACK_COL_OFFSET: panel_qd_offset_text ( s->start, buf, size ); break;
            case PANEL_QD_TRACK_COL_BODY:   snprintf ( buf, size, "%u", (unsigned) s->len ); break;
            default: break;
        }
        return;
    }
    if ( r->index >= d->n_blocks ) return;
    const st_QD_BLOCK *b = &d->blocks[r->index].b;
    switch ( col ) {
        case PANEL_QD_TRACK_COL_NUM:    snprintf ( buf, size, "%u", (unsigned) r->index ); break;
        case PANEL_QD_TRACK_COL_KIND:   snprintf ( buf, size, "%s", _ ( panel_qd_track_kind_label ( b->kind ) ) ); break;
        case PANEL_QD_TRACK_COL_OFFSET: panel_qd_offset_text ( b->sync_offset, buf, size ); break;
        case PANEL_QD_TRACK_COL_BODY:   snprintf ( buf, size, "%u", (unsigned) b->payload_size ); break;
        case PANEL_QD_TRACK_COL_TAIL:   snprintf ( buf, size, "%s", _ ( panel_qd_track_tail_label ( b->tail ) ) ); break;
        case PANEL_QD_TRACK_COL_OWNER:  panel_qd_track_owner_text ( d, (int) r->index, jp, buf, size ); break;
        default: break;
    }
}


/**
 * @brief Přidá řádek detailu.
 * @param out   Pole řádků.
 * @param n     Počet řádků (zvýší se).
 * @param label Popisek (msgid).
 * @param mono  Hodnota neproporcionálním písmem.
 * @return Buffer hodnoty nového řádku (prázdný).
 */
static char *detail_add ( st_PANEL_QD_TRACK_INFO *out, int *n, const char *label, bool mono )
{
    st_PANEL_QD_TRACK_INFO *r = &out[( *n )++];
    r->label = label;
    r->mono = mono;
    r->value[0] = '\0';
    return r->value;
}


int panel_qd_track_detail ( const st_PANEL_QD_TRACK_DATA *d, int block, bool jp, st_PANEL_QD_TRACK_INFO *out )
{
    if ( !out || !block_ok ( d, block ) ) return 0;
    const st_PANEL_QD_TRACK_BLOCK *tb = &d->blocks[block];
    const st_QD_BLOCK *b = &tb->b;
    const size_t vs = sizeof ( out[0].value );
    int n = 0;
    char *v;

    v = detail_add ( out, &n, N_ ( "Block" ), true );
    snprintf ( v, vs, "%d", block );
    v = detail_add ( out, &n, N_ ( "Kind" ), false );
    snprintf ( v, vs, "%s", _ ( panel_qd_track_kind_label ( b->kind ) ) );
    v = detail_add ( out, &n, N_ ( "Area" ), false );
    snprintf ( v, vs, "%s", _ ( panel_qd_track_area_label ( tb->area ) ) );
    v = detail_add ( out, &n, N_ ( "Owner" ), true );
    if ( tb->owner >= 0 ) {
        char name[PANEL_QD_TRACK_TEXT_MAX];
        panel_qd_track_owner_text ( d, block, jp, name, sizeof ( name ) );
        snprintf ( v, vs, _ ( "%s (file %u)" ), name, (unsigned) ( tb->owner + 1 ) );
    } else {
        snprintf ( v, vs, "-" );
    }
    v = detail_add ( out, &n, N_ ( "Track offset" ), true );
    panel_qd_offset_text ( b->sync_offset, v, vs );
    v = detail_add ( out, &n, N_ ( "Body" ), true );
    snprintf ( v, vs, _ ( "%u B" ), (unsigned) b->payload_size );
    v = detail_add ( out, &n, N_ ( "Marker" ), true );
    snprintf ( v, vs, "%02Xh", (unsigned) b->marker );
    v = detail_add ( out, &n, N_ ( "Flag" ), true );
    if ( b->kind == QD_BLOCK_HEADER || b->kind == QD_BLOCK_BODY || b->kind == QD_BLOCK_DATA ) {
        snprintf ( v, vs, "%02Xh", (unsigned) b->flag );
    } else {
        snprintf ( v, vs, "-" );
    }
    v = detail_add ( out, &n, N_ ( "Gap before" ), true );
    snprintf ( v, vs, _ ( "%u B" ), (unsigned) ( b->sync_offset - b->gap_start ) );
    if ( d->format == QD_FORMAT_QDF ) {
        v = detail_add ( out, &n, N_ ( "Stored CRC" ), true );
        if ( tb->crc_known ) snprintf ( v, vs, "%04Xh", (unsigned) tb->crc_stored );
        else snprintf ( v, vs, "-" );
        v = detail_add ( out, &n, N_ ( "Computed CRC" ), true );
        if ( tb->crc_known ) snprintf ( v, vs, "%04Xh", (unsigned) tb->crc_computed );
        else snprintf ( v, vs, "-" );
    } else {
        v = detail_add ( out, &n, N_ ( "Tail" ), false );
        snprintf ( v, vs, "%s", _ ( panel_qd_track_tail_label ( b->tail ) ) );
    }
    return n;
}


/* ------------------------------------------------------------------------
 * Výběr
 * ------------------------------------------------------------------------ */


bool panel_qd_track_select ( st_PANEL_QD_TRACK_DATA *d, int block )
{
    if ( !d ) return false;
    if ( !block_ok ( d, block ) ) {
        d->sel = -1;
        return false;
    }
    d->sel = block;
    d->scroll_to_sel = true;
    return true;
}


bool panel_qd_track_select_step ( st_PANEL_QD_TRACK_DATA *d, int delta )
{
    if ( !d || d->n_blocks == 0 || delta == 0 ) return false;
    int next;
    if ( d->sel < 0 ) {
        next = ( delta > 0 ) ? 0 : (int) d->n_blocks - 1;
    } else {
        next = d->sel + delta;
        if ( next < 0 ) next = 0;
        if ( next >= (int) d->n_blocks ) next = (int) d->n_blocks - 1;
    }
    if ( next == d->sel ) return false;
    return panel_qd_track_select ( d, next );
}


int panel_qd_track_first_finding_block ( const st_PANEL_QD_TRACK_DATA *d )
{
    if ( !d ) return -1;
    for ( uint32_t i = 0; i < d->n_blocks; i++ ) {
        const st_PANEL_QD_TRACK_BLOCK *tb = &d->blocks[i];
        if ( tb->prot ) return (int) i;
        if ( tb->b.marker != QD_MARKER ) return (int) i;
        if ( tb->area == PANEL_QD_TRACK_AREA_COUNTED ) {
            if ( !panel_qd_track_tail_ok ( tb->b.tail ) ) return (int) i;
            if ( i > 0 && tb->owner < 0 ) return (int) i;
        }
    }
    return -1;
}


uint32_t panel_qd_track_marker_file_offset ( const st_PANEL_QD_TRACK_DATA *d, int block )
{
    if ( !block_ok ( d, block ) ) return UINT32_MAX;
    return d->header_size + d->blocks[block].b.marker_offset;
}


bool panel_qd_track_block_range ( const st_PANEL_QD_TRACK_DATA *d, uint32_t block, bool body_only,
                                  uint32_t *file_from, uint32_t *len )
{
    if ( file_from ) *file_from = 0;
    if ( len ) *len = 0;
    if ( !d || block >= d->n_blocks ) return false;
    const st_QD_BLOCK *b = &d->blocks[block].b;
    const uint32_t from = body_only ? b->payload_offset : b->sync_offset;
    const uint32_t to = body_only ? b->payload_offset + b->payload_size : b->end;
    if ( to <= from ) return false;
    if ( file_from ) *file_from = d->header_size + from;
    if ( len ) *len = to - from;
    return true;
}


void panel_qd_track_export_name ( const char *image_path, uint32_t block, bool body_only, char *out, size_t size )
{
    if ( !out || size == 0 ) return;
    const char *name = image_path ? image_path : "";
    for ( const char *p = name; *p; p++ ) {
        if ( *p == '/' || *p == '\\' ) name = p + 1;
    }
    const char *dot = strrchr ( name, '.' );
    const int n = dot ? (int) ( dot - name ) : (int) strlen ( name );
    snprintf ( out, size, "%.*s-block%u%s.bin", n > 0 ? n : 5, n > 0 ? name : "image", (unsigned) block, body_only ? "-data" : "" );
}


/* ------------------------------------------------------------------------
 * Zvětšení a osa
 * ------------------------------------------------------------------------ */


/**
 * @brief Nastaví zobrazený rozsah oříznutý na stopu a nejmenší délku.
 * @param d     Model.
 * @param start Začátek (smí být záporný, ořízne se).
 * @param len   Délka.
 */
static void view_set ( st_PANEL_QD_TRACK_DATA *d, int64_t start, int64_t len )
{
    const int64_t ts = d->track_size;
    if ( ts <= 0 ) {
        d->view_start = 0;
        d->view_len = 0;
        return;
    }
    const int64_t min = ( PANEL_QD_TRACK_ZOOM_MIN < ts ) ? PANEL_QD_TRACK_ZOOM_MIN : ts;
    if ( len < min ) len = min;
    if ( len > ts ) len = ts;
    if ( start + len > ts ) start = ts - len;
    if ( start < 0 ) start = 0;
    d->view_start = (uint32_t) start;
    d->view_len = (uint32_t) len;
}


bool panel_qd_track_zoomed ( const st_PANEL_QD_TRACK_DATA *d )
{
    return d && d->track_size > 0 && d->view_len < d->track_size;
}


bool panel_qd_track_zoom_to_selection ( st_PANEL_QD_TRACK_DATA *d )
{
    if ( !block_ok ( d, d ? d->sel : -1 ) ) return false;
    const st_QD_BLOCK *b = &d->blocks[d->sel].b;
    const int64_t s = b->sync_offset;
    const int64_t e = (int64_t) b->end + b->post_sync;
    const int64_t margin = ( e - s ) * PANEL_QD_TRACK_ZOOM_MARGIN_PCT / 100;
    int64_t a = s - margin;
    int64_t z = e + margin;
    if ( z - a < (int64_t) PANEL_QD_TRACK_ZOOM_MIN ) {
        const int64_t c = ( s + e ) / 2;
        a = c - PANEL_QD_TRACK_ZOOM_MIN / 2;
        z = a + PANEL_QD_TRACK_ZOOM_MIN;
    }
    view_set ( d, a, z - a );
    return true;
}


void panel_qd_track_zoom_reset ( st_PANEL_QD_TRACK_DATA *d )
{
    if ( !d ) return;
    d->view_start = 0;
    d->view_len = d->track_size;
}


void panel_qd_track_zoom_at ( st_PANEL_QD_TRACK_DATA *d, uint32_t anchor, double factor )
{
    if ( !d || d->track_size == 0 || d->view_len == 0 || factor <= 0.0 ) return;
    const double frac = ( (double) anchor - (double) d->view_start ) / (double) d->view_len;
    double len = (double) d->view_len * factor;
    if ( len > (double) d->track_size ) len = (double) d->track_size;
    if ( len < 1.0 ) len = 1.0;
    const double start = (double) anchor - frac * len;
    view_set ( d, (int64_t) ( start + ( start < 0 ? -0.5 : 0.5 ) ), (int64_t) ( len + 0.5 ) );
}


void panel_qd_track_pan ( st_PANEL_QD_TRACK_DATA *d, int64_t delta )
{
    if ( !d ) return;
    view_set ( d, (int64_t) d->view_start + delta, d->view_len );
}


st_PANEL_QD_TRACK_FIT panel_qd_track_narrow_fit ( float avail_h, float legend_h, float cap_h, float fixed_h,
                                                  float row_h, float border )
{
    st_PANEL_QD_TRACK_FIT fit;
    const float with_legend = avail_h - legend_h - cap_h - fixed_h;
    const float min_h = row_h * (float) ( PANEL_QD_TRACK_TABLE_MIN_ROWS + 1 ) + border;
    fit.legend = with_legend >= row_h * (float) ( PANEL_QD_TRACK_LEGEND_MIN_ROWS + 1 ) + border;
    fit.caption = fit.legend || avail_h - cap_h - fixed_h >= min_h;
    fit.table_h = floorf ( fit.legend ? with_legend : avail_h - fixed_h - ( fit.caption ? cap_h : 0.0f ) );
    if ( fit.table_h < min_h ) fit.table_h = min_h;
    return fit;
}


int panel_qd_track_axis ( const st_PANEL_QD_TRACK_DATA *d, st_PANEL_QD_TRACK_TICK *out )
{
    if ( !d || !out || d->track_size == 0 || d->view_len == 0 ) return 0;
    int n = 0;
    if ( panel_qd_track_zoomed ( d ) ) {
        for ( int i = 0; i < PANEL_QD_TRACK_AXIS_ZOOMED; i++ ) {
            const uint64_t off = d->view_start
                                 + (uint64_t) d->view_len * (uint64_t) i / ( PANEL_QD_TRACK_AXIS_ZOOMED - 1 );
            out[n].offset = (uint32_t) off;
            panel_qd_offset_text ( out[n].offset, out[n].label, sizeof ( out[n].label ) );
            n++;
        }
        return n;
    }
    /* krok mocnina dvou od 16 B: nejmenší, se kterým je značek nejvýš 6 (0 a pět dalších) */
    uint32_t step = 16;
    while ( d->track_size / step > 5u && step < 0x40000000u ) step *= 2u;
    for ( uint64_t off = 0; off <= d->track_size && n < PANEL_QD_TRACK_AXIS_MAX; off += step ) {
        out[n].offset = (uint32_t) off;
        panel_qd_offset_text ( out[n].offset, out[n].label, sizeof ( out[n].label ) );
        n++;
    }
    return n;
}
