/**
 * @file panel_qd_info.c
 * @brief Panel Info pro Quick Disk: naplnění modelu z dokumentu a texty hodnot (viz panel_qd_info.h).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <string.h>

#include "panel_qd_info.h"
#include "libs/qd/qd_mzq.h"
#include "i18n.h"


/**
 * @brief GUI kopie popisků nálezů, indexovaná en_MZDSK_QD_FINDING.
 *
 * Znění a pořadí odpovídá mzdsk_qd_finding_msgid() (`src/libs/mzdsk_qd/mzdsk_qd.c`);
 * shodu hlídá test `test_panel_qd_info_finding_table`. Texty jsou značené
 * `N_()`, aby se dostaly do katalogu `mzdisk`; knihovna zůstává beze změny.
 */
static const char *s_finding_label[MZDSK_QD_F_COUNT] = {
    N_ ( "Track does not start with a block count" ),
    N_ ( "Block count is odd (file without body)" ),
    N_ ( "Block count exceeds the maximum" ),
    N_ ( "Last block extends past the end of the track" ),
    N_ ( "Blocks are missing in the counted range" ),
    N_ ( "Blocks in the counted range are not header and body pairs" ),
    N_ ( "Blocks in the counted range have a bad CRC" ),
    N_ ( "Blocks with a non-standard marker" ),
    N_ ( "Protected blocks after the counted range" ),
    N_ ( "Blocks with a bad CRC after the counted range" ),
    N_ ( "Unknown data outside blocks" ),
    N_ ( "Non-standard image size or header" ),
};


/** @brief Popisky řádků souhrnu, indexované en_PANEL_QD_INFO_ROW. */
static const char *s_row_label[PANEL_QD_INFO_ROW_COUNT] = {
    N_ ( "Image format" ),   /* ne "Format": ten msgid je v katalogu sloveso (Formátovat) */
    N_ ( "File size" ),
    N_ ( "Usual size" ),
    N_ ( "Header" ),
    N_ ( "Files" ),
    N_ ( "Blocks found" ),
    N_ ( "Editing" ),
};


/** @brief Popisky řádků volného místa, indexované en_PANEL_QD_SPACE_ROW. */
static const char *s_space_label[PANEL_QD_SPACE_ROW_COUNT] = {
    N_ ( "Free" ),
    N_ ( "Largest next file" ),
    N_ ( "Files left" ),
    N_ ( "Limit" ),
};


/**
 * @brief Najde index bloku rozboru, jehož začátek (sync) je mezí zápisu.
 *
 * qd_dir_space() při `blocked` nastaví `end` na `sync_offset` prvního
 * chráněného bloku za soubory.
 *
 * @param doc Dokument s platným výpisem.
 * @return Index bloku, nebo -1, když mez žádnému bloku neodpovídá.
 */
static int find_limit_block ( const st_MZDSK_QD_DOC *doc )
{
    const st_QD_LAYOUT *lay = &doc->dir.layout;
    for ( uint32_t i = 0; i < lay->n_blocks; i++ ) {
        if ( lay->blocks[i].sync_offset == doc->space.end ) return (int) i;
    }
    return -1;
}


/**
 * @brief Zjistí, zda model obsahuje nález daného druhu.
 *
 * @param d    Model; nesmí být NULL.
 * @param kind Druh nálezu en_MZDSK_QD_FINDING.
 * @return true, když je nález v seznamu modelu.
 */
static bool has_finding ( const st_PANEL_QD_INFO_DATA *d, int kind )
{
    for ( int i = 0; i < d->n_findings; i++ ) {
        if ( d->findings[i].kind == kind ) return true;
    }
    return false;
}


void panel_qd_info_load ( st_PANEL_QD_INFO_DATA *d, const st_MZDSK_QD_DOC *doc )
{
    if ( !d ) return;
    memset ( d, 0, sizeof ( *d ) );
    d->limit_block = -1;
    if ( !doc || !doc->img.data ) return;

    d->is_loaded = true;
    d->revision = doc->revision;
    d->format = (int) doc->img.format;
    d->file_size = doc->img.size;
    d->dir_ok = doc->dir_ok;
    if ( doc->dir_ok ) {
        d->files = doc->dir.n_entries;
        d->blocks = doc->dir.layout.n_blocks;
    }
    d->clean = mzdsk_qd_doc_is_clean ( doc );

    d->space_ok = doc->space_ok;
    if ( doc->space_ok ) {
        d->free_bytes = doc->space.free_bytes;
        d->max_body = doc->space.max_body;
        d->files_left = doc->space.files_left;
        d->fits = doc->space.fits != 0;
        d->blocked = doc->space.blocked != 0;
        if ( d->blocked && doc->dir_ok ) d->limit_block = find_limit_block ( doc );
    }

    for ( int f = 0; f < MZDSK_QD_F_COUNT; f++ ) {
        if ( doc->findings.n[f] == 0 ) continue;
        d->findings[d->n_findings].kind = f;
        d->findings[d->n_findings].count = doc->findings.n[f];
        d->n_findings++;
    }
    d->unknown_first = doc->findings.unknown_first;
    if ( d->unknown_first != UINT32_MAX && doc->img.format == QD_FORMAT_QDF ) d->unknown_first += QD_QDF_HEADER_SIZE;
}


const char *panel_qd_info_row_label ( int row )
{
    if ( row < 0 || row >= PANEL_QD_INFO_ROW_COUNT ) return "";
    return s_row_label[row];
}


void panel_qd_info_row_value ( const st_PANEL_QD_INFO_DATA *d, int row, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || !d->is_loaded ) return;
    const bool qdf = ( d->format == QD_FORMAT_QDF );

    switch ( row ) {
        case PANEL_QD_INFO_ROW_FORMAT:
            /* jména formátů se nepřekládají */
            snprintf ( buf, size, "%s", qdf ? "QDF" : "MZQ" );
            break;
        case PANEL_QD_INFO_ROW_SIZE:
            snprintf ( buf, size, _ ( "%u B" ), (unsigned) d->file_size );
            break;
        case PANEL_QD_INFO_ROW_USUAL_SIZE:
            if ( qdf ) snprintf ( buf, size, _ ( "%u B" ), (unsigned) QD_QDF_FILE_SIZE );
            else snprintf ( buf, size, _ ( "up to %u B" ), (unsigned) QD_MZQ_MAX_SIZE );
            break;
        case PANEL_QD_INFO_ROW_HEADER:
            if ( qdf ) snprintf ( buf, size, _ ( "%u B" ), (unsigned) QD_QDF_HEADER_SIZE );
            else snprintf ( buf, size, "%s", _ ( "None" ) );
            break;
        case PANEL_QD_INFO_ROW_FILES:
            /* knihovna otevře prázdný výpis i na stopě bez počtu; "0" by tam tvrdilo
               naformátovaný prázdný disk, proto "Unknown" (náhled studie) */
            if ( d->dir_ok && !has_finding ( d, MZDSK_QD_F_NO_COUNT ) ) snprintf ( buf, size, "%u", (unsigned) d->files );
            else snprintf ( buf, size, "%s", _ ( "Unknown" ) );
            break;
        case PANEL_QD_INFO_ROW_BLOCKS:
            if ( d->dir_ok ) snprintf ( buf, size, "%u", (unsigned) d->blocks );
            else snprintf ( buf, size, "%s", _ ( "Unknown" ) );
            break;
        case PANEL_QD_INFO_ROW_EDITING:
            snprintf ( buf, size, "%s", d->clean ? _ ( "Allowed" ) : _ ( "Not allowed (findings)" ) );
            break;
        default:
            break;
    }
}


const char *panel_qd_info_space_label ( int row )
{
    if ( row < 0 || row >= PANEL_QD_SPACE_ROW_COUNT ) return "";
    return s_space_label[row];
}


void panel_qd_info_space_value ( const st_PANEL_QD_INFO_DATA *d, int row, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || !d->is_loaded || row < 0 || row >= PANEL_QD_SPACE_ROW_COUNT ) return;
    if ( !d->space_ok ) {
        snprintf ( buf, size, "%s", _ ( "Unknown" ) );
        return;
    }

    switch ( row ) {
        case PANEL_QD_SPACE_ROW_FREE:
            snprintf ( buf, size, _ ( "%u B" ), (unsigned) d->free_bytes );
            break;
        case PANEL_QD_SPACE_ROW_LARGEST:
            /* fits rozhoduje i při max_body 0 (vejde se soubor s prázdným tělem) */
            if ( d->fits ) snprintf ( buf, size, _ ( "%u B" ), (unsigned) d->max_body );
            else snprintf ( buf, size, "%s", _ ( "No space" ) );
            break;
        case PANEL_QD_SPACE_ROW_FILES_LEFT:
            snprintf ( buf, size, "%u", (unsigned) d->files_left );
            break;
        case PANEL_QD_SPACE_ROW_LIMIT:
            if ( d->blocked && d->limit_block >= 0 ) {
                snprintf ( buf, size, _ ( "Limited by block #%d" ), d->limit_block );
            } else if ( d->blocked ) {
                snprintf ( buf, size, "%s", _ ( "Protected block" ) );
            } else if ( d->format == QD_FORMAT_QDF ) {
                snprintf ( buf, size, "%s", _ ( "End of track" ) );
            } else {
                snprintf ( buf, size, "%s", _ ( "MZQ size limit" ) );
            }
            break;
        default:
            break;
    }
}


const char *panel_qd_info_space_reason ( const st_PANEL_QD_INFO_DATA *d )
{
    if ( !d || !d->is_loaded || d->space_ok ) return NULL;
    if ( !d->dir_ok ) return N_ ( "The file listing cannot be read." );
    if ( has_finding ( d, MZDSK_QD_F_NO_COUNT ) ) return N_ ( "The track has no block count." );
    return N_ ( "The block count range is damaged." );
}


const char *panel_qd_info_finding_label ( int kind )
{
    if ( kind < 0 || kind >= MZDSK_QD_F_COUNT ) return N_ ( "Unknown finding" );
    return s_finding_label[kind];
}


const char *panel_qd_offset_text ( uint32_t offset, char *buf, size_t size )
{
    snprintf ( buf, size, "0x%05X", (unsigned) offset );
    return buf;
}


/**
 * @brief Text položky seznamu nálezů s offsetem v souboru, nebo ve stopě.
 * @param d     Model.
 * @param index Index nálezu; mimo rozsah = prázdný text.
 * @param track true = offset stopy (u QDF bez 16 B hlavičky), false = offset v souboru obrazu.
 * @param buf   Výstup.
 * @param size  Velikost @p buf.
 */
static void finding_text ( const st_PANEL_QD_INFO_DATA *d, int index, bool track, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d || index < 0 || index >= d->n_findings ) return;
    const st_PANEL_QD_INFO_FINDING *f = &d->findings[index];
    const char *label = _ ( panel_qd_info_finding_label ( f->kind ) );

    if ( f->kind == MZDSK_QD_F_UNKNOWN_DATA ) {
        const uint32_t base = ( track && d->format == QD_FORMAT_QDF ) ? QD_QDF_HEADER_SIZE : 0;
        char off[PANEL_QD_OFFSET_MAX];
        panel_qd_offset_text ( d->unknown_first - base, off, sizeof ( off ) );
        snprintf ( buf, size, track ? _ ( "%s (%u B, first at track offset %s)" ) : _ ( "%s (%u B, first at file offset %s)" ),
                   label, (unsigned) f->count, off );
    } else if ( f->count > 1 ) {
        snprintf ( buf, size, "%s (%u)", label, (unsigned) f->count );
    } else {
        snprintf ( buf, size, "%s", label );
    }
}


void panel_qd_info_finding_text ( const st_PANEL_QD_INFO_DATA *d, int index, char *buf, size_t size )
{
    finding_text ( d, index, false, buf, size );
}


void panel_qd_info_finding_track_text ( const st_PANEL_QD_INFO_DATA *d, int index, char *buf, size_t size )
{
    finding_text ( d, index, true, buf, size );
}
