/**
 * @file test_panel_qd_track.c
 * @brief Testy modelu panelu Track Quick Disku (panel_qd_track.c): bloky, úseky, vlastníci, CRC, zvětšení.
 *
 * Dokumenty vznikají v paměti přes gui/fx_qd.h (knihovna mzdsk_qd a
 * zapisovač qd); žádná externí data.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_framework.h"
#include "fx_qd.h"

#include "panels/panel_qd_info.h"
#include "panels/panel_qd_track.h"


/** @brief Model testu (statický: alokace uvolní panel_qd_track_reset()). */
static st_PANEL_QD_TRACK_DATA s_d;


/**
 * @brief Najde v řádcích detailu hodnotu podle popisku.
 * @param rows  Řádky detailu.
 * @param n     Počet řádků.
 * @param label Popisek (msgid).
 * @return Hodnota, nebo NULL, když popisek chybí.
 */
static const char *detail_value ( const st_PANEL_QD_TRACK_INFO *rows, int n, const char *label )
{
    for ( int i = 0; i < n; i++ ) {
        if ( strcmp ( rows[i].label, label ) == 0 ) return rows[i].value;
    }
    return NULL;
}


/**
 * @brief Text buňky tabulky (anglicky, bez katalogu).
 * @param row Řádek.
 * @param col Sloupec.
 * @return Statický buffer s textem buňky.
 */
static const char *cell ( int row, int col )
{
    static char buf[PANEL_QD_TRACK_TEXT_MAX];
    panel_qd_track_cell ( &s_d, row, col, false, buf, sizeof ( buf ) );
    return buf;
}


/** @brief Všechny bloky rozboru včetně bloků za počtem jsou v modelu i v tabulce, za počtem s dělicím řádkem. */
static int test_qd_track_rows_all_blocks ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 0 ), "formatted QDF" );
    st_QD_LAYOUT lay;
    TEST_ASSERT_EQ_INT ( qd_image_scan ( &doc.img, &lay ), QD_OK );
    const uint32_t n_lib = lay.n_blocks;
    qd_layout_free ( &lay );

    TEST_ASSERT ( panel_qd_track_load ( &s_d, &doc ), "loaded" );
    TEST_ASSERT ( s_d.scan_ok, "scan ok" );
    TEST_ASSERT_EQ_UINT ( s_d.n_blocks, n_lib );
    TEST_ASSERT_EQ_UINT ( s_d.n_blocks, 2 );
    TEST_ASSERT_EQ_UINT ( s_d.track_size, QD_QDF_TRACK_SIZE );
    TEST_ASSERT_EQ_UINT ( s_d.header_size, QD_QDF_HEADER_SIZE );
    /* blok s počtem (počet 0) a vzor po formátování za rozsahem počtu */
    TEST_ASSERT_EQ_INT ( s_d.blocks[0].b.kind, QD_BLOCK_COUNT );
    TEST_ASSERT_EQ_INT ( s_d.blocks[0].area, PANEL_QD_TRACK_AREA_COUNTED );
    TEST_ASSERT_EQ_INT ( s_d.blocks[1].b.kind, QD_BLOCK_PATTERN );
    TEST_ASSERT_EQ_INT ( s_d.blocks[1].area, PANEL_QD_TRACK_AREA_AFTER );
    TEST_ASSERT ( !s_d.blocks[1].prot, "pattern is not protected" );
    TEST_ASSERT_EQ_INT ( s_d.blocks[1].cat, PANEL_QD_TRACK_CAT_PATTERN );
    TEST_ASSERT_EQ_UINT ( s_d.n_rows, 3 );
    TEST_ASSERT_EQ_INT ( s_d.rows[0].kind, PANEL_QD_TRACK_ROW_BLOCK );
    TEST_ASSERT_EQ_INT ( s_d.rows[1].kind, PANEL_QD_TRACK_ROW_DIVIDER );
    TEST_ASSERT_EQ_INT ( s_d.rows[2].kind, PANEL_QD_TRACK_ROW_BLOCK );
    TEST_ASSERT_EQ_STR ( cell ( 1, PANEL_QD_TRACK_COL_KIND ), "After the counted range" );
    TEST_ASSERT_EQ_STR ( cell ( 2, PANEL_QD_TRACK_COL_NUM ), "1" );
    TEST_ASSERT_EQ_STR ( cell ( 2, PANEL_QD_TRACK_COL_KIND ), "Pattern" );
    TEST_ASSERT_EQ_INT ( panel_qd_track_row_of_block ( &s_d, 1 ), 2 );
    mzdsk_qd_doc_free ( &doc );

    /* chráněný blok za počtem 0 (MZQ) */
    TEST_ASSERT ( fx_qd_make_protected ( &doc ), "protected MZQ" );
    TEST_ASSERT ( panel_qd_track_load ( &s_d, &doc ), "reloaded for another document" );
    TEST_ASSERT_EQ_UINT ( s_d.n_blocks, 2 );
    TEST_ASSERT_EQ_UINT ( s_d.header_size, 0 );
    TEST_ASSERT_EQ_INT ( s_d.blocks[1].area, PANEL_QD_TRACK_AREA_AFTER );
    TEST_ASSERT ( s_d.blocks[1].prot, "protected" );
    TEST_ASSERT_EQ_INT ( s_d.blocks[1].owner, -1 );
    TEST_ASSERT_EQ_INT ( s_d.blocks[1].cat, PANEL_QD_TRACK_CAT_OTHER );
    TEST_ASSERT_EQ_STR ( cell ( 2, PANEL_QD_TRACK_COL_OWNER ), "-" );
    TEST_ASSERT_EQ_INT ( panel_qd_track_first_finding_block ( &s_d ), 1 );

    /* úseky mimo bloky: řádky mezi bloky, bajty bloků a úseků pokrývají celou stopu */
    panel_qd_track_set_list_gaps ( &s_d, true );
    TEST_ASSERT ( s_d.n_rows > 3, "span rows" );
    uint64_t covered = 0;
    uint32_t blocks_seen = 0;
    for ( uint32_t r = 0; r < s_d.n_rows; r++ ) {
        const st_PANEL_QD_TRACK_ROW *row = &s_d.rows[r];
        if ( row->kind == PANEL_QD_TRACK_ROW_SPAN ) {
            covered += s_d.spans[row->index].len;
            TEST_ASSERT_EQ_STR ( cell ( (int) r, PANEL_QD_TRACK_COL_NUM ), "" );
        } else if ( row->kind == PANEL_QD_TRACK_ROW_BLOCK ) {
            const st_QD_BLOCK *b = &s_d.blocks[row->index].b;
            covered += ( b->end + b->post_sync ) - b->sync_offset;
            blocks_seen++;
        }
    }
    TEST_ASSERT_EQ_UINT ( blocks_seen, s_d.n_blocks );
    TEST_ASSERT_EQ_UINT ( (uint32_t) covered, s_d.track_size );
    TEST_ASSERT_EQ_INT ( s_d.rows[0].kind, PANEL_QD_TRACK_ROW_SPAN );
    TEST_ASSERT_EQ_STR ( cell ( 0, PANEL_QD_TRACK_COL_KIND ), "Gap" );
    TEST_ASSERT_EQ_STR ( cell ( 0, PANEL_QD_TRACK_COL_OFFSET ), "0x00000" );
    panel_qd_track_set_list_gaps ( &s_d, false );
    TEST_ASSERT_EQ_UINT ( s_d.n_rows, 3 );

    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/** @brief Vlastník: hlavička a tělo souboru N patří souboru N, počet a vzor nikomu; barvy palety podle souboru. */
static int test_qd_track_owner ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "QDF with two files" );
    panel_qd_track_load ( &s_d, &doc );
    TEST_ASSERT ( s_d.n_blocks >= 5, "count, two headers, two bodies" );
    TEST_ASSERT_EQ_UINT ( s_d.n_files, 2 );
    TEST_ASSERT_EQ_INT ( s_d.blocks[0].owner, -1 );
    TEST_ASSERT_EQ_INT ( s_d.blocks[1].owner, 0 );
    TEST_ASSERT_EQ_INT ( s_d.blocks[2].owner, 0 );
    TEST_ASSERT_EQ_INT ( s_d.blocks[3].owner, 1 );
    TEST_ASSERT_EQ_INT ( s_d.blocks[4].owner, 1 );
    TEST_ASSERT_EQ_INT ( s_d.blocks[1].cat, PANEL_QD_TRACK_CAT_HEADER );
    TEST_ASSERT_EQ_INT ( s_d.blocks[2].cat, PANEL_QD_TRACK_CAT_FILE );
    TEST_ASSERT_EQ_INT ( s_d.blocks[2].color, 0 );
    TEST_ASSERT_EQ_INT ( s_d.blocks[4].color, 1 );
    TEST_ASSERT_EQ_STR ( cell ( 0, PANEL_QD_TRACK_COL_OWNER ), "-" );
    TEST_ASSERT_EQ_STR ( cell ( 1, PANEL_QD_TRACK_COL_OWNER ), "FILE0" );
    TEST_ASSERT_EQ_STR ( cell ( 4, PANEL_QD_TRACK_COL_OWNER ), "FILE1" );
    TEST_ASSERT_EQ_STR ( cell ( 2, PANEL_QD_TRACK_COL_KIND ), "Body" );
    TEST_ASSERT_EQ_STR ( cell ( 2, PANEL_QD_TRACK_COL_BODY ), "100" );

    st_PANEL_QD_TRACK_INFO rows[PANEL_QD_TRACK_DETAIL_ROWS];
    int n = panel_qd_track_detail ( &s_d, 4, false, rows );
    TEST_ASSERT_EQ_STR ( detail_value ( rows, n, "Owner" ), "FILE1 (file 2)" );
    TEST_ASSERT_EQ_STR ( detail_value ( rows, n, "Area" ), "Counted" );
    TEST_ASSERT_EQ_STR ( detail_value ( rows, n, "Kind" ), "Body" );
    TEST_ASSERT_EQ_STR ( detail_value ( rows, n, "Flag" ), "05h" );
    TEST_ASSERT_EQ_STR ( detail_value ( rows, n, "Marker" ), "A5h" );
    /* detail a tabulka ukazují tentýž offset stopy, ne offset v souboru (P06) */
    TEST_ASSERT_EQ_STR ( detail_value ( rows, n, "Track offset" ), cell ( 4, PANEL_QD_TRACK_COL_OFFSET ) );
    n = panel_qd_track_detail ( &s_d, 0, false, rows );
    TEST_ASSERT_EQ_STR ( detail_value ( rows, n, "Owner" ), "-" );
    TEST_ASSERT_EQ_STR ( detail_value ( rows, n, "Flag" ), "-" );
    TEST_ASSERT_EQ_INT ( panel_qd_track_first_finding_block ( &s_d ), -1 );

    /* View bytes míří na značku: hlavička QDF + marker_offset */
    TEST_ASSERT_EQ_UINT ( panel_qd_track_marker_file_offset ( &s_d, 2 ),
                          QD_QDF_HEADER_SIZE + s_d.blocks[2].b.marker_offset );
    TEST_ASSERT_EQ_UINT ( panel_qd_track_marker_file_offset ( &s_d, 99 ), UINT32_MAX );

    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/** @brief P06: pruh nálezu Track uvádí tentýž offset stopy jako řádek úseku neznámých bajtů v tabulce (QDF i MZQ). */
static int test_qd_track_notice_matches_table ( void )
{
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT ( fx_qd_make_doc ( &doc, f != 0, 1 ), "doc" );
        doc.img.data[doc.img.size - 100] = 0x42;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        static st_PANEL_QD_INFO_DATA info;
        panel_qd_info_load ( &info, &doc );
        panel_qd_track_load ( &s_d, &doc );
        panel_qd_track_set_list_gaps ( &s_d, true );
        const char *off = NULL;
        for ( uint32_t r = 0; r < s_d.n_rows && !off; r++ ) {
            const st_PANEL_QD_TRACK_ROW *row = &s_d.rows[r];
            if ( row->kind == PANEL_QD_TRACK_ROW_SPAN && s_d.spans[row->index].cat == PANEL_QD_TRACK_CAT_UNKNOWN ) {
                off = cell ( (int) r, PANEL_QD_TRACK_COL_OFFSET );
            }
        }
        TEST_ASSERT_NOT_NULL ( off );
        char want[160], text[160];
        snprintf ( want, sizeof ( want ), "Unknown data outside blocks (1 B, first at track offset %s)", off );
        panel_qd_info_finding_track_text ( &info, 0, text, sizeof ( text ) );
        TEST_ASSERT_EQ_STR ( text, want );
        mzdsk_qd_doc_free ( &doc );
        panel_qd_track_reset ( &s_d );
    }
    return 0;
}


/** @brief QDF má v detailu uložené a spočítané CRC, MZQ místo nich doslovný stav konce. */
static int test_qd_track_qdf_crc_columns ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "QDF" );
    panel_qd_track_load ( &s_d, &doc );
    TEST_ASSERT ( s_d.blocks[2].crc_known, "QDF CRC known" );
    TEST_ASSERT_EQ_UINT ( s_d.blocks[2].crc_stored, s_d.blocks[2].crc_computed );
    TEST_ASSERT_EQ_STR ( cell ( 2, PANEL_QD_TRACK_COL_TAIL ), "CRC OK" );
    st_PANEL_QD_TRACK_INFO rows[PANEL_QD_TRACK_DETAIL_ROWS];
    int n = panel_qd_track_detail ( &s_d, 2, false, rows );
    const char *stored = detail_value ( rows, n, "Stored CRC" );
    const char *computed = detail_value ( rows, n, "Computed CRC" );
    TEST_ASSERT_NOT_NULL ( stored );
    TEST_ASSERT_NOT_NULL ( computed );
    TEST_ASSERT_EQ_STR ( stored, computed );
    char want[16];
    snprintf ( want, sizeof ( want ), "%04Xh", (unsigned) s_d.blocks[2].crc_stored );
    TEST_ASSERT_EQ_STR ( stored, want );
    TEST_ASSERT_NULL ( detail_value ( rows, n, "Tail" ) );
    mzdsk_qd_doc_free ( &doc );

    /* poškozené CRC těla: uložené se liší od spočítaného, buňka "CRC bad" */
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "QDF" );
    panel_qd_track_load ( &s_d, &doc );
    const uint32_t body_byte = QD_QDF_HEADER_SIZE + s_d.blocks[2].b.payload_offset;
    doc.img.data[body_byte] ^= 0xFF;
    mzdsk_qd_doc_refresh ( &doc );
    doc.revision++;
    TEST_ASSERT ( panel_qd_track_load ( &s_d, &doc ), "new revision reloads" );
    TEST_ASSERT_EQ_STR ( cell ( 2, PANEL_QD_TRACK_COL_TAIL ), "CRC bad" );
    TEST_ASSERT ( s_d.blocks[2].crc_stored != s_d.blocks[2].crc_computed, "CRC differs" );
    TEST_ASSERT_EQ_INT ( panel_qd_track_first_finding_block ( &s_d ), 2 );
    mzdsk_qd_doc_free ( &doc );

    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 1 ), "MZQ" );
    panel_qd_track_load ( &s_d, &doc );
    TEST_ASSERT ( !s_d.blocks[2].crc_known, "MZQ has no CRC" );
    TEST_ASSERT_EQ_STR ( cell ( 2, PANEL_QD_TRACK_COL_TAIL ), "Text" );
    n = panel_qd_track_detail ( &s_d, 2, false, rows );
    TEST_ASSERT_EQ_STR ( detail_value ( rows, n, "Tail" ), "Text" );
    TEST_ASSERT_NULL ( detail_value ( rows, n, "Stored CRC" ) );
    TEST_ASSERT_NULL ( detail_value ( rows, n, "Computed CRC" ) );
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/** @brief Úseky Unknown bytes jsou po bajtech přesně maska knihovny (mzdsk_qd_unknown_mask()); čistý obraz nemá Unknown ani Other data. */
static int test_qd_track_unknown_from_library ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "QDF" );
    panel_qd_track_load ( &s_d, &doc );
    TEST_ASSERT_EQ_UINT ( s_d.unknown_total, 0 );
    TEST_ASSERT ( !( s_d.cats & ( 1u << PANEL_QD_TRACK_CAT_UNKNOWN ) ), "clean: no unknown bytes" );
    TEST_ASSERT ( !( s_d.cats & ( 1u << PANEL_QD_TRACK_CAT_OTHER ) ), "clean: no other data" );
    TEST_ASSERT ( s_d.cats & ( 1u << PANEL_QD_TRACK_CAT_PATTERN ), "pattern remainder" );
    TEST_ASSERT ( s_d.cats & ( 1u << PANEL_QD_TRACK_CAT_END ), "end of write" );
    TEST_ASSERT ( s_d.cats & ( 1u << PANEL_QD_TRACK_CAT_FILE ), "file data" );

    /* neznámé bajty v mezeře před blokem 1 a uprostřed konce stopy */
    uint8_t *t = doc.img.data + QD_QDF_HEADER_SIZE;
    const uint32_t gap = s_d.blocks[1].b.gap_start + 20;
    t[gap] = 0x33;
    t[gap + 1] = 0x55;
    t[gap + 2] = 0x55;
    t[QD_QDF_TRACK_SIZE - 100] = 0x77;
    mzdsk_qd_doc_refresh ( &doc );
    doc.revision++;
    TEST_ASSERT ( doc.findings.n[MZDSK_QD_F_UNKNOWN_DATA] > 0, "library sees unknown bytes" );
    panel_qd_track_load ( &s_d, &doc );
    TEST_ASSERT_EQ_UINT ( s_d.unknown_total, doc.findings.n[MZDSK_QD_F_UNKNOWN_DATA] );
    uint32_t first = UINT32_MAX;
    for ( uint32_t i = 0; i < s_d.n_spans; i++ ) {
        if ( s_d.spans[i].cat == PANEL_QD_TRACK_CAT_UNKNOWN ) {
            first = s_d.spans[i].start;
            break;
        }
    }
    TEST_ASSERT_EQ_UINT ( first, doc.findings.unknown_first );
    TEST_ASSERT ( s_d.cats & ( 1u << PANEL_QD_TRACK_CAT_UNKNOWN ), "unknown category present" );
    /* konec zápisu je až za posledním nenulovým bajtem */
    TEST_ASSERT_EQ_UINT ( s_d.write_end, QD_QDF_TRACK_SIZE - 99 );

    /* po bajtech: bajt úseku je Unknown právě tehdy, když ho knihovna označí v masce */
    st_QD_LAYOUT lay;
    TEST_ASSERT_EQ_INT ( qd_layout_scan ( t, QD_QDF_TRACK_SIZE, QD_FORMAT_QDF, &lay ), QD_OK );
    uint8_t *mask = (uint8_t *) malloc ( QD_QDF_TRACK_SIZE );
    TEST_ASSERT_NOT_NULL ( mask );
    const uint32_t lib_n = mzdsk_qd_unknown_mask ( t, QD_QDF_TRACK_SIZE, &lay, mask );
    qd_layout_free ( &lay );
    uint32_t mismatch = 0, span_bytes = 0, mask_in_spans = 0;
    for ( uint32_t i = 0; i < s_d.n_spans; i++ ) {
        const st_PANEL_QD_TRACK_SPAN *sp = &s_d.spans[i];
        for ( uint32_t k = sp->start; k < sp->start + sp->len; k++ ) {
            span_bytes++;
            if ( mask[k] ) mask_in_spans++;
            if ( ( sp->cat == PANEL_QD_TRACK_CAT_UNKNOWN ) != ( mask[k] == 1 ) ) mismatch++;
        }
    }
    free ( mask );
    TEST_ASSERT_EQ_UINT ( mismatch, 0 );
    TEST_ASSERT_EQ_UINT ( mask_in_spans, lib_n );
    TEST_ASSERT_EQ_UINT ( lib_n, 4 );
    TEST_ASSERT ( span_bytes > 0, "spans checked" );
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/**
 * @brief Zbytek starého bloku počtu po QS v ROM (R-K 1) je úsek Other data, ne Unknown bytes.
 *
 * QDF se 2 soubory; blok počtu se přepíše od 4807 jako v ROM MZ-800
 * v emulátoru, od 4836 pak zůstane `A5 počet CRC` starého bloku. Knihovna ho
 * uzná, model ukáže 4 bajty jako Other data a obraz je čistý.
 */
static int test_qd_track_count_remnant_other ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "QDF" );
    uint8_t *t = doc.img.data + QD_QDF_HEADER_SIZE;
    TEST_ASSERT_EQ_UINT ( t[QD_GAP_FIRST + 10], QD_MARKER );
    const uint8_t count = t[QD_GAP_FIRST + 11];
    memset ( t + 4807, QD_SYNC, 10 );
    t[4817] = QD_MARKER;
    t[4818] = count;
    const uint16_t crc = qd_crc16 ( t + 4817, 2 );
    t[4819] = (uint8_t) ( crc & 0xFF );
    t[4820] = (uint8_t) ( crc >> 8 );
    memset ( t + 4821, QD_SYNC, 15 );
    TEST_ASSERT_EQ_UINT ( t[4836], QD_MARKER );
    mzdsk_qd_doc_refresh ( &doc );
    doc.revision++;
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ), "clean with the old count remnant" );
    panel_qd_track_load ( &s_d, &doc );
    TEST_ASSERT_EQ_UINT ( s_d.unknown_total, 0 );
    TEST_ASSERT ( !( s_d.cats & ( 1u << PANEL_QD_TRACK_CAT_UNKNOWN ) ), "no unknown bytes" );
    int found = 0;
    for ( uint32_t i = 0; i < s_d.n_spans; i++ ) {
        if ( s_d.spans[i].cat == PANEL_QD_TRACK_CAT_OTHER ) {
            TEST_ASSERT_EQ_UINT ( s_d.spans[i].start, 4836 );
            TEST_ASSERT_EQ_UINT ( s_d.spans[i].len, 4 );
            found++;
        }
    }
    TEST_ASSERT_EQ_INT ( found, 1 );
    TEST_ASSERT ( s_d.cats & ( 1u << PANEL_QD_TRACK_CAT_OTHER ), "other data in the legend" );
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/** @brief Model se znovu naplní jen při změně revize (nebo dokumentu); jinak výběr zůstane. */
static int test_qd_track_reload_on_revision ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 1 ), "MZQ" );
    TEST_ASSERT ( panel_qd_track_load ( &s_d, &doc ), "first load" );
    TEST_ASSERT ( !panel_qd_track_stale ( &s_d, &doc ), "fresh" );
    TEST_ASSERT ( panel_qd_track_select ( &s_d, 2 ), "select" );
    TEST_ASSERT ( !panel_qd_track_load ( &s_d, &doc ), "same revision: no reload" );
    TEST_ASSERT_EQ_INT ( s_d.sel, 2 );
    const uint32_t before = s_d.n_blocks;
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "NEXT", 50, 3 ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_track_stale ( &s_d, &doc ), "stale after edit" );
    TEST_ASSERT ( panel_qd_track_load ( &s_d, &doc ), "reloaded" );
    TEST_ASSERT_EQ_UINT ( s_d.n_blocks, before + 2 );
    TEST_ASSERT_EQ_INT ( s_d.sel, -1 );
    TEST_ASSERT ( !panel_qd_track_load ( &s_d, &doc ), "stable" );
    /* výběr šipkami */
    TEST_ASSERT ( panel_qd_track_select_step ( &s_d, 1 ), "first block" );
    TEST_ASSERT_EQ_INT ( s_d.sel, 0 );
    TEST_ASSERT ( panel_qd_track_select_step ( &s_d, -1 ) == false, "stays at 0" );
    TEST_ASSERT ( panel_qd_track_select ( &s_d, -1 ) == false, "cleared" );
    TEST_ASSERT_EQ_INT ( s_d.sel, -1 );
    mzdsk_qd_doc_free ( &doc );

    panel_qd_track_load ( &s_d, NULL );
    TEST_ASSERT ( !s_d.is_loaded, "no document" );
    TEST_ASSERT_EQ_UINT ( s_d.n_blocks, 0 );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/** @brief Osa celé stopy po 16K, zvětšení na výběr s okolím a nejmenším rozsahem, 5 popisků, Whole track. */
static int test_qd_track_zoom_axis ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "QDF" );
    panel_qd_track_load ( &s_d, &doc );
    st_PANEL_QD_TRACK_TICK ticks[PANEL_QD_TRACK_AXIS_MAX];
    int n = panel_qd_track_axis ( &s_d, ticks );
    TEST_ASSERT_EQ_INT ( n, 6 );
    TEST_ASSERT_EQ_STR ( ticks[0].label, "0x00000" );
    TEST_ASSERT_EQ_STR ( ticks[1].label, "0x04000" );
    TEST_ASSERT_EQ_STR ( ticks[5].label, "0x14000" );
    TEST_ASSERT_EQ_UINT ( ticks[5].offset, QD_QDF_TRACK_SIZE );
    TEST_ASSERT ( !panel_qd_track_zoomed ( &s_d ), "whole track" );
    TEST_ASSERT ( !panel_qd_track_zoom_to_selection ( &s_d ), "no selection" );

    panel_qd_track_select ( &s_d, 2 );
    TEST_ASSERT ( panel_qd_track_zoom_to_selection ( &s_d ), "zoomed" );
    TEST_ASSERT ( panel_qd_track_zoomed ( &s_d ), "zoomed state" );
    const st_QD_BLOCK *b = &s_d.blocks[2].b;
    TEST_ASSERT ( s_d.view_start <= b->sync_offset, "block start visible" );
    TEST_ASSERT ( s_d.view_start + s_d.view_len >= b->end + b->post_sync, "block end visible" );
    TEST_ASSERT ( s_d.view_len >= PANEL_QD_TRACK_ZOOM_MIN, "min range" );
    n = panel_qd_track_axis ( &s_d, ticks );
    TEST_ASSERT_EQ_INT ( n, PANEL_QD_TRACK_AXIS_ZOOMED );
    char want[16];
    snprintf ( want, sizeof ( want ), "0x%05X", (unsigned) s_d.view_start );
    TEST_ASSERT_EQ_STR ( ticks[0].label, want );

    /* Ctrl+kolečko a tažení zůstanou ve stopě */
    panel_qd_track_zoom_at ( &s_d, 100, 0.01 );
    TEST_ASSERT_EQ_UINT ( s_d.view_len, PANEL_QD_TRACK_ZOOM_MIN );
    panel_qd_track_pan ( &s_d, -1000000 );
    TEST_ASSERT_EQ_UINT ( s_d.view_start, 0 );
    panel_qd_track_pan ( &s_d, 1000000 );
    TEST_ASSERT_EQ_UINT ( s_d.view_start + s_d.view_len, s_d.track_size );
    panel_qd_track_zoom_at ( &s_d, 100, 1000.0 );
    TEST_ASSERT ( !panel_qd_track_zoomed ( &s_d ), "zoomed out to the whole track" );
    panel_qd_track_zoom_to_selection ( &s_d );
    panel_qd_track_zoom_reset ( &s_d );
    TEST_ASSERT_EQ_UINT ( s_d.view_start, 0 );
    TEST_ASSERT_EQ_UINT ( s_d.view_len, s_d.track_size );
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/**
 * @brief Obraz bez bloků: prázdný model se stopou, bez řádků, End přes celou stopu.
 *
 * Stav B (panel_qd_track_no_blocks()) platí i se zapnutým výpisem úseků,
 * kdy tabulka má řádek End (review úkolu 10, M3).
 */
static int test_qd_track_blank ( void )
{
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, true ), MZDSK_QD_OK );
    panel_qd_track_load ( &s_d, &doc );
    TEST_ASSERT ( s_d.is_loaded, "loaded" );
    TEST_ASSERT_EQ_UINT ( s_d.n_blocks, 0 );
    TEST_ASSERT_EQ_UINT ( s_d.n_rows, 0 );
    TEST_ASSERT_EQ_UINT ( s_d.track_size, QD_QDF_TRACK_SIZE );
    TEST_ASSERT ( !s_d.has_count, "no count" );
    TEST_ASSERT_EQ_UINT ( s_d.n_spans, 1 );
    TEST_ASSERT_EQ_INT ( s_d.spans[0].cat, PANEL_QD_TRACK_CAT_END );
    TEST_ASSERT_EQ_UINT ( s_d.cats, 1u << PANEL_QD_TRACK_CAT_END );
    TEST_ASSERT ( !panel_qd_track_select ( &s_d, 0 ), "nothing to select" );
    TEST_ASSERT ( panel_qd_track_no_blocks ( &s_d ), "state B" );
    panel_qd_track_set_list_gaps ( &s_d, true );
    TEST_ASSERT ( s_d.n_rows > 0, "End row listed" );
    TEST_ASSERT ( panel_qd_track_no_blocks ( &s_d ), "state B with listed gaps" );
    panel_qd_track_set_list_gaps ( &s_d, false );
    TEST_ASSERT ( !panel_qd_track_no_blocks ( NULL ), "NULL" );
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/** @brief Popisky druhů, konců, oblastí a kategorií odpovídají enumům knihovny. */
static int test_qd_track_labels ( void )
{
    TEST_ASSERT_EQ_STR ( panel_qd_track_kind_label ( QD_BLOCK_COUNT ), "Count" );
    TEST_ASSERT_EQ_STR ( panel_qd_track_kind_label ( QD_BLOCK_RAW ), "Raw" );
    TEST_ASSERT_EQ_STR ( panel_qd_track_tail_label ( QD_TAIL_CRC_BAD ), "CRC bad" );
    TEST_ASSERT_EQ_STR ( panel_qd_track_tail_label ( QD_TAIL_TEXT_BAD ), "Text bad" );
    TEST_ASSERT_EQ_STR ( panel_qd_track_tail_label ( QD_TAIL_MISSING ), "Missing" );
    TEST_ASSERT ( panel_qd_track_tail_ok ( QD_TAIL_TEXT ), "text ok" );
    TEST_ASSERT ( !panel_qd_track_tail_ok ( QD_TAIL_MISSING ), "missing not ok" );
    TEST_ASSERT_EQ_STR ( panel_qd_track_area_label ( PANEL_QD_TRACK_AREA_AFTER ), "After the counted range" );
    TEST_ASSERT_EQ_STR ( panel_qd_track_cat_label ( PANEL_QD_TRACK_CAT_FILE ), "File data" );
    TEST_ASSERT_EQ_STR ( panel_qd_track_span_label ( PANEL_QD_TRACK_CAT_PATTERN ), "Pattern remainder" );
    TEST_ASSERT_EQ_STR ( panel_qd_track_span_label ( PANEL_QD_TRACK_CAT_OTHER ), "Other data" );
    TEST_ASSERT_EQ_UINT ( panel_qd_track_cat_rgb ( PANEL_QD_TRACK_CAT_UNKNOWN ), PANEL_QD_TRACK_COL_UNKNOWN );
    return 0;
}


/** @brief Export block: celý blok od synchronizace po CRC, tělo jen data; u QDF offset souboru = stopa + 16, u MZQ shodný. */
static int test_qd_track_block_range ( void )
{
    for ( int qdf = 0; qdf < 2; qdf++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT ( fx_qd_make_doc ( &doc, qdf != 0, 1 ), "doc" );
        st_PANEL_QD_TRACK_DATA d;
        memset ( &d, 0, sizeof ( d ) );
        panel_qd_track_reset ( &d );
        TEST_ASSERT ( panel_qd_track_load ( &d, &doc ), "loaded" );
        TEST_ASSERT_EQ_UINT ( d.n_blocks, 3 );
        const uint32_t hdr = qdf ? 16u : 0u;
        const st_QD_BLOCK *b = &d.blocks[2].b;
        uint32_t from = 0, len = 0;
        TEST_ASSERT ( panel_qd_track_block_range ( &d, 2, false, &from, &len ), "whole block" );
        TEST_ASSERT_EQ_UINT ( from, hdr + b->sync_offset );
        TEST_ASSERT_EQ_UINT ( len, b->end - b->sync_offset );
        TEST_ASSERT_EQ_INT ( doc.img.data[from], 0x16 );
        TEST_ASSERT ( panel_qd_track_block_range ( &d, 2, true, &from, &len ), "body" );
        TEST_ASSERT_EQ_UINT ( from, hdr + b->payload_offset );
        TEST_ASSERT_EQ_UINT ( len, 100 );
        TEST_ASSERT_EQ_INT ( memcmp ( doc.img.data + from, doc.img.data + hdr + b->payload_offset, len ), 0 );
        /* neexistující blok a blok bez dat */
        TEST_ASSERT ( !panel_qd_track_block_range ( &d, 3, false, &from, &len ), "no block 3" );
        TEST_ASSERT_EQ_UINT ( len, 0 );
        d.blocks[2].b.payload_size = 0;
        TEST_ASSERT ( !panel_qd_track_block_range ( &d, 2, true, &from, &len ), "empty body" );

        char name[64];
        panel_qd_track_export_name ( "C:\\qd\\hra.v1.qdf", 2, false, name, sizeof ( name ) );
        TEST_ASSERT_EQ_STR ( name, "hra.v1-block2.bin" );
        panel_qd_track_export_name ( "", 0, true, name, sizeof ( name ) );
        TEST_ASSERT_EQ_STR ( name, "image-block0-data.bin" );
        panel_qd_track_reset ( &d );
        mzdsk_qd_doc_free ( &doc );
    }
    return 0;
}


/** @brief P01: rozdělení výšky úzkého panelu mezi legendu, popisek a tabulku, hranice prahů. */
static int test_qd_track_narrow_fit ( void )
{
    /* řádek 28, okraje 2, legenda 20, popisek 20, pevná část 52: tři řádky = 114, dva = 86 */
    st_PANEL_QD_TRACK_FIT f = panel_qd_track_narrow_fit ( 400.0f, 20.0f, 20.0f, 52.0f, 28.0f, 2.0f );
    TEST_ASSERT ( f.legend && f.table_h == 308.0f, "room for everything" );
    f = panel_qd_track_narrow_fit ( 206.0f, 20.0f, 20.0f, 52.0f, 28.0f, 2.0f );
    TEST_ASSERT ( f.legend && f.table_h == 114.0f, "3 rows with the legend" );
    f = panel_qd_track_narrow_fit ( 205.0f, 20.0f, 20.0f, 52.0f, 28.0f, 2.0f );
    TEST_ASSERT ( !f.legend && f.table_h == 133.0f, "legend gives way" );
    f = panel_qd_track_narrow_fit ( 158.0f, 20.0f, 20.0f, 52.0f, 28.0f, 2.0f );
    TEST_ASSERT ( !f.legend && f.table_h == 86.0f, "2 rows just fit" );
    TEST_ASSERT ( f.caption, "caption kept" );
    f = panel_qd_track_narrow_fit ( 157.0f, 20.0f, 20.0f, 52.0f, 28.0f, 2.0f );
    TEST_ASSERT ( !f.legend && !f.caption && f.table_h == 105.0f, "caption gives way" );
    f = panel_qd_track_narrow_fit ( 40.0f, 20.0f, 20.0f, 52.0f, 28.0f, 2.0f );
    TEST_ASSERT ( !f.legend && f.table_h == 86.0f, "never below 2 rows" );
    return 0;
}


int main ( void )
{
    TEST_INIT ();
    RUN_TEST ( test_qd_track_rows_all_blocks );
    RUN_TEST ( test_qd_track_owner );
    RUN_TEST ( test_qd_track_notice_matches_table );
    RUN_TEST ( test_qd_track_qdf_crc_columns );
    RUN_TEST ( test_qd_track_unknown_from_library );
    RUN_TEST ( test_qd_track_count_remnant_other );
    RUN_TEST ( test_qd_track_reload_on_revision );
    RUN_TEST ( test_qd_track_zoom_axis );
    RUN_TEST ( test_qd_track_blank );
    RUN_TEST ( test_qd_track_labels );
    RUN_TEST ( test_qd_track_block_range );
    RUN_TEST ( test_qd_track_narrow_fit );
    TEST_SUMMARY ();
}
