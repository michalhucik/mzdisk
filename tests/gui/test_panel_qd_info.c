/**
 * @file test_panel_qd_info.c
 * @brief Testy modelu panelu Info pro Quick Disk (panel_qd_info.c) bez ImGui.
 *
 * Obrazy vytváří fx_qd.h knihovnou mzdsk_qd v paměti; texty se ověřují
 * v anglických msgid (test nenastavuje katalog překladů).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test_framework.h"

#include "panels/panel_qd_info.h"
#include "fx_qd.h"


/**
 * @brief Text hodnoty řádku souhrnu.
 * @param d   Model.
 * @param row Řádek (en_PANEL_QD_INFO_ROW).
 * @return Statický buffer s hodnotou (platí do dalšího volání).
 */
static const char *row ( const st_PANEL_QD_INFO_DATA *d, int row )
{
    static char buf[PANEL_QD_INFO_VALUE_MAX];
    panel_qd_info_row_value ( d, row, buf, sizeof ( buf ) );
    return buf;
}


/**
 * @brief Text hodnoty řádku volného místa.
 * @param d   Model.
 * @param row Řádek (en_PANEL_QD_SPACE_ROW).
 * @return Statický buffer s hodnotou (platí do dalšího volání).
 */
static const char *space ( const st_PANEL_QD_INFO_DATA *d, int row )
{
    static char buf[PANEL_QD_INFO_VALUE_MAX];
    panel_qd_info_space_value ( d, row, buf, sizeof ( buf ) );
    return buf;
}


/** @brief Čistý QDF se dvěma soubory: formát, velikosti, hlavička, počty, volné místo, žádný nález. */
static int test_panel_qd_info_model ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "fixture" );
    static st_PANEL_QD_INFO_DATA d;
    panel_qd_info_load ( &d, &doc );
    TEST_ASSERT ( d.is_loaded, "loaded" );

    TEST_ASSERT_EQ_STR ( panel_qd_info_row_label ( PANEL_QD_INFO_ROW_FORMAT ), "Image format" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_FORMAT ), "QDF" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_SIZE ), "81936 B" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_USUAL_SIZE ), "81936 B" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_HEADER ), "16 B" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_FILES ), "2" );
    char want[64];
    snprintf ( want, sizeof ( want ), "%u", (unsigned) doc.dir.layout.n_blocks );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_BLOCKS ), want );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_EDITING ), "Allowed" );

    TEST_ASSERT ( doc.space_ok, "space ok" );
    TEST_ASSERT_EQ_STR ( panel_qd_info_space_label ( PANEL_QD_SPACE_ROW_FREE ), "Free" );
    TEST_ASSERT_EQ_STR ( panel_qd_info_space_label ( PANEL_QD_SPACE_ROW_LARGEST ), "Largest next file" );
    TEST_ASSERT_EQ_STR ( panel_qd_info_space_label ( PANEL_QD_SPACE_ROW_FILES_LEFT ), "Files left" );
    snprintf ( want, sizeof ( want ), "%u B", (unsigned) doc.space.free_bytes );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_FREE ), want );
    snprintf ( want, sizeof ( want ), "%u B", (unsigned) doc.space.max_body );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_LARGEST ), want );
    snprintf ( want, sizeof ( want ), "%u", (unsigned) ( QD_DIR_FILES_MAX - 2 ) );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_FILES_LEFT ), want );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_LIMIT ), "End of track" );
    TEST_ASSERT_NULL ( panel_qd_info_space_reason ( &d ) );
    TEST_ASSERT_EQ_INT ( d.n_findings, 0 );

    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief MZQ: obvyklá velikost "up to", bez hlavičky, mez délky MZQ. */
static int test_panel_qd_info_mzq ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "fixture" );
    static st_PANEL_QD_INFO_DATA d;
    panel_qd_info_load ( &d, &doc );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_FORMAT ), "MZQ" );
    char want[64];
    snprintf ( want, sizeof ( want ), "%u B", (unsigned) doc.img.size );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_SIZE ), want );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_USUAL_SIZE ), "up to 82958 B" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_HEADER ), "None" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_FILES ), "0" );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_LIMIT ), "MZQ size limit" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Chráněný blok za počtem: "Limited by block #1", nález Protected, úpravy zakázané. */
static int test_panel_qd_info_protected ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_protected ( &doc ), "fixture" );
    TEST_ASSERT ( doc.space_ok && doc.space.blocked, "blocked space" );
    static st_PANEL_QD_INFO_DATA d;
    panel_qd_info_load ( &d, &doc );
    TEST_ASSERT_EQ_INT ( d.limit_block, 1 );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_LIMIT ), "Limited by block #1" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_EDITING ), "Not allowed (findings)" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_FILES ), "0" );

    bool found = false;
    for ( int i = 0; i < d.n_findings; i++ ) {
        if ( d.findings[i].kind == MZDSK_QD_F_PROTECTED ) {
            found = true;
            char text[PANEL_QD_INFO_VALUE_MAX * 2];
            panel_qd_info_finding_text ( &d, i, text, sizeof ( text ) );
            TEST_ASSERT_EQ_STR ( text, "Protected blocks after the counted range" );
        }
    }
    TEST_ASSERT ( found, "protected finding listed" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Nenaformátovaný disk: knihovna otevře prázdný výpis i bez počtu, panel ale ukáže
 *        počet souborů "Unknown" (náhled studie), bloků 0, místo "Unknown" s důvodem
 *        "bez počtu", nález "no count", úpravy zakázané.
 */
static int test_panel_qd_info_blank ( void )
{
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, true ), MZDSK_QD_OK );
    TEST_ASSERT ( doc.dir_ok && !doc.space_ok, "library: listing without count, no space" );
    static st_PANEL_QD_INFO_DATA d;
    panel_qd_info_load ( &d, &doc );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_FILES ), "Unknown" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_BLOCKS ), "0" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_EDITING ), "Not allowed (findings)" );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_FREE ), "Unknown" );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_LARGEST ), "Unknown" );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_FILES_LEFT ), "Unknown" );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_LIMIT ), "Unknown" );
    TEST_ASSERT_EQ_STR ( panel_qd_info_space_reason ( &d ), "The track has no block count." );
    /* bez výpisu (modelový stav, knihovna ho dává jen při chybě rozboru): řádky i důvod */
    d.dir_ok = false;
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_FILES ), "Unknown" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_BLOCKS ), "Unknown" );
    TEST_ASSERT_EQ_STR ( panel_qd_info_space_reason ( &d ), "The file listing cannot be read." );
    d.dir_ok = true;
    TEST_ASSERT ( d.n_findings >= 1, "findings" );
    TEST_ASSERT_EQ_INT ( d.findings[0].kind, MZDSK_QD_F_NO_COUNT );
    char text[PANEL_QD_INFO_VALUE_MAX * 2];
    panel_qd_info_finding_text ( &d, 0, text, sizeof ( text ) );
    TEST_ASSERT_EQ_STR ( text, "Track does not start with a block count" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Neznámá data mimo bloky: text nálezu s počtem bajtů a offsetem prvního; nález s počtem > 1 dostane počet. */
static int test_panel_qd_info_finding_counts ( void )
{
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "fixture" );
    static st_PANEL_QD_INFO_DATA d;
    panel_qd_info_load ( &d, &doc );
    /* nálezy podstrčené do modelu (obraz s nimi by test jen opisoval z knihovny) */
    d.n_findings = 2;
    d.findings[0].kind = MZDSK_QD_F_UNKNOWN_DATA;
    d.findings[0].count = 12;
    d.unknown_first = 0x1234;
    d.findings[1].kind = MZDSK_QD_F_MISSING_BLOCKS;
    d.findings[1].count = 3;
    char text[PANEL_QD_INFO_VALUE_MAX * 2];
    panel_qd_info_finding_text ( &d, 0, text, sizeof ( text ) );
    TEST_ASSERT_EQ_STR ( text, "Unknown data outside blocks (12 B, first at file offset 0x01234)" );
    panel_qd_info_finding_text ( &d, 1, text, sizeof ( text ) );
    TEST_ASSERT_EQ_STR ( text, "Blocks are missing in the counted range (3)" );
    panel_qd_info_finding_text ( &d, 5, text, sizeof ( text ) );
    TEST_ASSERT_EQ_STR ( text, "" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/** @brief Nález neznámých dat udává offset v souboru obrazu: u QDF o 16 B hlavičky víc než offset stopy, u MZQ stejný. */
static int test_panel_qd_info_finding_file_offset ( void )
{
    for ( int f = 0; f < 2; f++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT ( fx_qd_make_doc ( &doc, f != 0, 1 ), "fixture" );
        const uint32_t at = doc.img.size - 100;
        doc.img.data[at] = 0x42;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_UINT ( doc.findings.unknown_first, at - ( f ? QD_QDF_HEADER_SIZE : 0 ) );
        static st_PANEL_QD_INFO_DATA d;
        panel_qd_info_load ( &d, &doc );
        TEST_ASSERT_EQ_INT ( d.n_findings, 1 );
        char text[PANEL_QD_INFO_VALUE_MAX * 2], want[PANEL_QD_INFO_VALUE_MAX * 2];
        panel_qd_info_finding_text ( &d, 0, text, sizeof ( text ) );
        snprintf ( want, sizeof ( want ), "Unknown data outside blocks (1 B, first at file offset 0x%05X)", (unsigned) at );
        TEST_ASSERT_EQ_STR ( text, want );
        /* pruh nálezu panelu Track uvádí offset stopy jako jeho tabulka (P06) */
        panel_qd_info_finding_track_text ( &d, 0, text, sizeof ( text ) );
        snprintf ( want, sizeof ( want ), "Unknown data outside blocks (1 B, first at track offset 0x%05X)",
                   (unsigned) doc.findings.unknown_first );
        TEST_ASSERT_EQ_STR ( text, want );
        mzdsk_qd_doc_free ( &doc );
    }
    return 0;
}


/** @brief GUI kopie popisků nálezů (N_()) se shoduje s knihovnou mzdsk_qd_finding_msgid(). */
static int test_panel_qd_info_finding_table ( void )
{
    for ( int f = 0; f <= MZDSK_QD_F_COUNT; f++ ) {
        TEST_ASSERT_EQ_STR ( panel_qd_info_finding_label ( f ),
                             mzdsk_qd_finding_msgid ( (en_MZDSK_QD_FINDING) f ) );
    }
    TEST_ASSERT_EQ_STR ( panel_qd_info_finding_label ( -1 ), mzdsk_qd_finding_msgid ( (en_MZDSK_QD_FINDING) -1 ) );
    return 0;
}


/** @brief Bez dokumentu: model nenačtený, řádky prázdné. */
static int test_panel_qd_info_null ( void )
{
    static st_PANEL_QD_INFO_DATA d;
    panel_qd_info_load ( &d, NULL );
    TEST_ASSERT ( !d.is_loaded, "not loaded" );
    TEST_ASSERT_EQ_STR ( row ( &d, PANEL_QD_INFO_ROW_FORMAT ), "" );
    TEST_ASSERT_EQ_STR ( space ( &d, PANEL_QD_SPACE_ROW_FREE ), "" );
    TEST_ASSERT_EQ_STR ( panel_qd_info_row_label ( PANEL_QD_INFO_ROW_COUNT ), "" );
    TEST_ASSERT_EQ_STR ( panel_qd_info_space_label ( PANEL_QD_SPACE_ROW_COUNT ), "" );
    return 0;
}


int main ( void )
{
    TEST_INIT ();
    RUN_TEST ( test_panel_qd_info_model );
    RUN_TEST ( test_panel_qd_info_mzq );
    RUN_TEST ( test_panel_qd_info_protected );
    RUN_TEST ( test_panel_qd_info_blank );
    RUN_TEST ( test_panel_qd_info_finding_counts );
    RUN_TEST ( test_panel_qd_info_finding_file_offset );
    RUN_TEST ( test_panel_qd_info_finding_table );
    RUN_TEST ( test_panel_qd_info_null );
    TEST_SUMMARY ();
}
