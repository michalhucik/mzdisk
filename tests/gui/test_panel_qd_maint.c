/**
 * @file test_panel_qd_maint.c
 * @brief Testy panelu Maintenance pro Quick Disk (panel_qd_maint.c): Check, Convert copy, Compact, Recover, Expert a Format bez ImGui.
 *
 * Obrazy vytváří fx_qd.h knihovnou mzdsk_qd v paměti. Testy s session
 * zapisují obraz do dočasného adresáře (test_make_tmpdir()) a otevírají ho
 * mzdisk_session_open(); vše po sobě uklidí. Texty se ověřují v anglických
 * msgid (test nenastavuje katalog překladů).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "test_framework.h"

#include "panels/panel_qd_maint.h"
#include "panels/panel_qd_hex.h"
#include "disk_session.h"
#include "fs_utf8.h"
#include "fx_qd.h"
#include "libs/generic_driver/memory_driver.h"
#include "libs/qd/qd_mzq.h"


/** @brief Dočasný adresář testu (test_make_tmpdir()). */
static char s_tmpdir[256];


/**
 * @brief Najde položku seznamu, která obsahuje daný text.
 * @param items Položky.
 * @param n     Počet položek.
 * @param text  Hledaný text.
 * @return Index položky, nebo -1.
 */
static int find_item ( char ( *items )[PANEL_QD_MAINT_LINE_MAX], int n, const char *text )
{
    for ( int i = 0; i < n; i++ ) {
        if ( strstr ( items[i], text ) ) return i;
    }
    return -1;
}


/**
 * @brief Najde řádek zprávy převodu podle popisku.
 * @param rows Řádky.
 * @param n    Počet řádků.
 * @param label Popisek (msgid).
 * @return Index řádku, nebo -1.
 */
static int find_row ( const st_PANEL_QD_MAINT_ROW *rows, int n, const char *label )
{
    for ( int i = 0; i < n; i++ ) {
        if ( rows[i].label && strcmp ( rows[i].label, label ) == 0 ) return i;
    }
    return -1;
}


/**
 * @brief Check nemění dokument ani dirty session; výsledek patří revizi dokumentu.
 *
 * Čistý obraz se dvěma soubory dá CLEAN s počty 2 souborů, chráněný blok
 * FINDINGS; session zůstane čistá a s neuloženou změnou (dirty) zůstane
 * dirty, bajty a revize dokumentu se nemění. Po úpravě dokumentu (vyšší
 * revize) výsledek přestane platit.
 */
static int test_qd_maint_check_keeps_dirty ( void )
{
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqdm" ) != NULL, "tmpdir" );
    char path[512];
    snprintf ( path, sizeof ( path ), "%s/disk.qdf", s_tmpdir );
    st_MZDSK_QD_DOC doc;
    const bool made = fx_qd_make_doc ( &doc, true, 2 ) && fx_qd_write ( &doc, path );
    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT ( made, "image written" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, path ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    TEST_ASSERT ( s && s->media == MZDISK_MEDIA_QD && s->qd, "QD session" );

    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    TEST_ASSERT ( !panel_qd_maint_check_current ( &d, s->qd ), "no check yet" );

    const uint32_t rev = s->qd->revision;
    const uint32_t size = s->qd->img.size;
    uint8_t *before = (uint8_t *) malloc ( size );
    TEST_ASSERT ( before != NULL, "alloc" );
    memcpy ( before, s->qd->img.data, size );

    /* čistá session zůstane čistá */
    TEST_ASSERT ( !s->is_dirty, "loaded clean" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check ( &d, s->qd ), PANEL_QD_MAINT_CHECK_CLEAN );
    TEST_ASSERT ( !s->is_dirty, "check keeps clean session clean" );
    TEST_ASSERT_EQ_INT ( (int) s->qd->revision, (int) rev );
    TEST_ASSERT ( memcmp ( before, s->qd->img.data, size ) == 0, "bytes unchanged" );
    TEST_ASSERT ( panel_qd_maint_check_current ( &d, s->qd ), "check current" );
    TEST_ASSERT_EQ_INT ( (int) d.check.files, 2 );
    char sum[256];
    panel_qd_maint_check_summary ( &d, sum, sizeof ( sum ) );
    TEST_ASSERT ( strstr ( sum, "No findings" ) != NULL, "summary clean" );

    /* dirty session zůstane dirty */
    s->is_dirty = true;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check ( &d, s->qd ), PANEL_QD_MAINT_CHECK_CLEAN );
    TEST_ASSERT ( s->is_dirty, "check keeps dirty session dirty" );

    /* úprava dokumentu: výsledek patří starší revizi */
    TEST_ASSERT_EQ_INT ( fx_qd_put ( s->qd, "NEW", 10, 3 ), MZDSK_QD_OK );
    TEST_ASSERT ( !panel_qd_maint_check_current ( &d, s->qd ), "stale after edit" );
    free ( before );

    /* obraz s nálezy: FINDINGS se seznamem, dokument beze změny */
    st_MZDSK_QD_DOC prot;
    TEST_ASSERT ( fx_qd_make_protected ( &prot ), "protected doc" );
    const uint32_t prev = prot.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check ( &d, &prot ), PANEL_QD_MAINT_CHECK_FINDINGS );
    TEST_ASSERT ( d.check.n_findings > 0, "findings listed" );
    TEST_ASSERT_EQ_INT ( (int) prot.revision, (int) prev );
    panel_qd_maint_check_summary ( &d, sum, sizeof ( sum ) );
    TEST_ASSERT ( strstr ( sum, "finding" ) != NULL, "summary findings" );
    mzdsk_qd_doc_free ( &prot );

    /* dokument bez dat: chyba spuštění, ne nález */
    st_MZDSK_QD_DOC empty;
    memset ( &empty, 0, sizeof ( empty ) );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check ( &d, &empty ), PANEL_QD_MAINT_CHECK_ERROR );

    panel_qd_maint_reset ( &d );
    mzdisk_session_close_all ( &mgr );
    remove ( path );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Souhlas se ztrátou je potřeba jen při needs_accept; bez souhlasu nejde uložit.
 *
 * Čistý QDF -> MZQ: needs_accept false, uložení projde bez souhlasu, zdroj se
 * nemění a výsledek je čistý MZQ se stejnými soubory. MZQ s chráněným
 * blokem a neznámým bajtem za ním -> QDF: needs_accept true, bez souhlasu
 * MZDSK_QD_ERR_LOSS a nic se nezapíše; se souhlasem se zapíše. Obraz bez
 * bloků se odmítne (MZDSK_QD_ERR_NO_BLOCKS).
 */
static int test_qd_maint_convert_accept_only_when_lossy ( void )
{
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqdc" ) != NULL, "tmpdir" );
    char out[512], out2[512];
    snprintf ( out, sizeof ( out ), "%s/copy.mzq", s_tmpdir );
    snprintf ( out2, sizeof ( out2 ), "%s/copy.qdf", s_tmpdir );

    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );

    /* bezeztrátový převod */
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "qdf doc" );
    const uint32_t rev = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_target ( &doc ), QD_FORMAT_MZQ );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( !panel_qd_maint_convert_needs_accept ( &d ), "lossless: no consent" );
    TEST_ASSERT ( panel_qd_maint_convert_can_save ( &d ), "lossless: save enabled" );
    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_CONV_ROWS];
    const int n = panel_qd_maint_convert_rows ( &d, rows, PANEL_QD_MAINT_CONV_ROWS );
    TEST_ASSERT ( find_row ( rows, n, "Blocks in" ) >= 0, "row blocks in" );
    TEST_ASSERT ( find_row ( rows, n, "Result size" ) >= 0, "row result size" );
    const int loss = find_row ( rows, n, "Data loss" );
    TEST_ASSERT ( loss >= 0 && strcmp ( rows[loss].value, "No" ) == 0, "data loss no" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_OK, out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( d.conv_result, PANEL_QD_MAINT_RESULT_OK );
    TEST_ASSERT ( !d.conv_ready, "saved conversion released" );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );
    TEST_ASSERT_EQ_INT ( doc.img.format, QD_FORMAT_QDF );

    st_MZDSK_QD_DOC back;
    memset ( &back, 0, sizeof ( back ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_load ( &back, out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( back.img.format, QD_FORMAT_MZQ );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &back ), "converted copy clean" );
    TEST_ASSERT_EQ_INT ( (int) back.dir.n_entries, 2 );
    mzdsk_qd_doc_free ( &back );

    /* "Open in new window" jednorázově */
    d.conv_open_new = true;
    const char *op = panel_qd_maint_take_open_new ( &d );
    TEST_ASSERT ( op && strcmp ( op, out ) == 0, "open path" );
    TEST_ASSERT ( panel_qd_maint_take_open_new ( &d ) == NULL, "taken once" );
    mzdsk_qd_doc_free ( &doc );

    /* ztrátový převod: chráněný blok a neznámý bajt za ním */
    st_MZDSK_QD_DOC prot;
    TEST_ASSERT ( fx_qd_make_protected ( &prot ), "protected doc" );
    TEST_ASSERT ( prot.img.size > 1500, "room for stray" );
    prot.img.data[1500] = 0x37;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &prot ), MZDSK_QD_OK );
    TEST_ASSERT ( prot.findings.n[MZDSK_QD_F_UNKNOWN_DATA] > 0, "unknown byte" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( &d, &prot ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_maint_convert_needs_accept ( &d ), "lossy: consent needed" );
    TEST_ASSERT ( !panel_qd_maint_convert_can_save ( &d ), "lossy: save disabled" );
    const int n2 = panel_qd_maint_convert_rows ( &d, rows, PANEL_QD_MAINT_CONV_ROWS );
    TEST_ASSERT ( find_row ( rows, n2, "Unknown bytes dropped" ) >= 0, "row unknown dropped" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &prot, MZDISK_TARGET_OK, out2 ), MZDSK_QD_ERR_LOSS );
    TEST_ASSERT ( d.conv_ready, "kept after refusal" );
    TEST_ASSERT ( access ( out2, F_OK ) != 0, "nothing written without consent" );
    d.conv_accept = true;
    TEST_ASSERT ( panel_qd_maint_convert_can_save ( &d ), "consent enables save" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &prot, MZDISK_TARGET_OK, out2 ), MZDSK_QD_OK );
    TEST_ASSERT ( access ( out2, F_OK ) == 0, "written with consent" );
    mzdsk_qd_doc_free ( &prot );

    /* obraz bez bloků: převod se odmítne */
    st_MZDSK_QD_DOC blank;
    memset ( &blank, 0, sizeof ( blank ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &blank, QD_FORMAT_MZQ, true ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( &d, &blank ), MZDSK_QD_ERR_NO_BLOCKS );
    TEST_ASSERT ( !d.conv_ready && !panel_qd_maint_convert_can_save ( &d ), "nothing to save" );
    mzdsk_qd_doc_free ( &blank );

    panel_qd_maint_reset ( &d );
    remove ( out );
    remove ( out2 );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Cíl, který je zdroj nebo soubor otevřený v jiném okně, se odmítne se správným důvodem a nic se nezapíše.
 */
static int test_qd_maint_convert_same_path_refused ( void )
{
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqds" ) != NULL, "tmpdir" );
    char src[512];
    snprintf ( src, sizeof ( src ), "%s/disk.qdf", s_tmpdir );

    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ) && fx_qd_write ( &doc, src ), "source written" );
    uint32_t size0 = 0;
    uint8_t *orig = fx_qd_read_file ( src, &size0 );
    TEST_ASSERT ( orig != NULL, "read source" );

    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_IS_SOURCE, src ), MZDSK_QD_ERR_SAME_PATH );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_OPEN_ELSEWHERE, src ), MZDSK_QD_ERR_SAME_PATH );
    TEST_ASSERT_EQ_STR ( d.conv_reason, "The file is open in another window." );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_IS_SOURCE, src ), MZDSK_QD_ERR_SAME_PATH );
    TEST_ASSERT_EQ_INT ( d.conv_result, PANEL_QD_MAINT_RESULT_FAILED );
    TEST_ASSERT_EQ_INT ( d.conv_res, MZDSK_QD_ERR_SAME_PATH );
    TEST_ASSERT ( d.conv_ready, "conversion kept for another target" );
    char txt[512];
    panel_qd_maint_convert_result_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "Source and target are the same file" ) != NULL, "reason text" );

    uint32_t size1 = 0;
    uint8_t *now = fx_qd_read_file ( src, &size1 );
    TEST_ASSERT ( now != NULL && size1 == size0 && memcmp ( now, orig, size0 ) == 0, "source file unchanged" );
    free ( now );
    free ( orig );

    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    remove ( src );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Tón Check pro stavový řádek: čistý obraz OK, obraz s nálezy WARN s počtem nálezů, bez dat FAILED.
 *
 * Kontroluje i text, který z tónu složí session: WARN přes
 * mzdisk_session_set_last_op_findings() dá "Check - N finding(s)"
 * (msgid bez katalogu), OK "Check - OK".
 */
static int test_qd_maint_check_status_warn_with_count ( void )
{
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    int count = -7;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check_tone ( &d, &count ), PANEL_QD_MAINT_TONE_FAILED );
    TEST_ASSERT_EQ_INT ( count, 0 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    st_MZDISK_SESSION *s = mzdisk_session_create_empty ( &mgr, true );
    TEST_ASSERT_NOT_NULL ( s );
    char line[256];

    /* čistý obraz: OK, bez počtu */
    st_MZDSK_QD_DOC clean;
    TEST_ASSERT ( fx_qd_make_doc ( &clean, true, 2 ), "clean doc" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check ( &d, &clean ), PANEL_QD_MAINT_CHECK_CLEAN );
    count = -7;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check_tone ( &d, &count ), PANEL_QD_MAINT_TONE_OK );
    TEST_ASSERT_EQ_INT ( count, 0 );
    mzdisk_session_set_last_op ( s, LAST_OP_OK, "Check" );
    mzdisk_session_last_op_text ( s, line, sizeof ( line ) );
    TEST_ASSERT_EQ_STR ( line, "Check - OK" );
    mzdsk_qd_doc_free ( &clean );

    /* poškozený obraz (chráněný blok a neznámý bajt): WARN s počtem nálezů */
    st_MZDSK_QD_DOC prot;
    TEST_ASSERT ( fx_qd_make_protected ( &prot ), "protected doc" );
    TEST_ASSERT ( prot.img.size > 1500, "room for stray" );
    prot.img.data[1500] = 0x37;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &prot ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check ( &d, &prot ), PANEL_QD_MAINT_CHECK_FINDINGS );
    TEST_ASSERT ( d.check.n_findings >= 2, "two kinds of findings" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check_tone ( &d, &count ), PANEL_QD_MAINT_TONE_WARN );
    TEST_ASSERT_EQ_INT ( count, d.check.n_findings );
    mzdisk_session_set_last_op_findings ( s, "Check", count );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_WARN );
    TEST_ASSERT_EQ_INT ( s->last_op_count, count );
    mzdisk_session_last_op_text ( s, line, sizeof ( line ) );
    char want[64];
    snprintf ( want, sizeof ( want ), "Check - %d findings", count );
    TEST_ASSERT_EQ_STR ( line, want );
    mzdisk_session_set_last_op_findings ( s, "Check", 1 );
    mzdisk_session_last_op_text ( s, line, sizeof ( line ) );
    TEST_ASSERT_EQ_STR ( line, "Check - 1 finding" );
    char sum[256];
    panel_qd_maint_check_summary ( &d, sum, sizeof ( sum ) );
    snprintf ( want, sizeof ( want ), "%d findings:", count );
    TEST_ASSERT ( strstr ( sum, want ) != NULL, "summary plural" );
    mzdsk_qd_doc_free ( &prot );

    /* dokument bez dat: FAILED */
    st_MZDSK_QD_DOC empty;
    memset ( &empty, 0, sizeof ( empty ) );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check ( &d, &empty ), PANEL_QD_MAINT_CHECK_ERROR );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_check_tone ( &d, &count ), PANEL_QD_MAINT_TONE_FAILED );

    panel_qd_maint_reset ( &d );
    mzdisk_session_close_all ( &mgr );
    return 0;
}


/**
 * @brief Převod připravený pro starší revizi se neuloží: zahodí se a důvod řekne, ať se spustí znovu.
 */
static int test_qd_maint_convert_stale_revision_refused ( void )
{
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqdr" ) != NULL, "tmpdir" );
    char out[512];
    snprintf ( out, sizeof ( out ), "%s/copy.mzq", s_tmpdir );

    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "qdf doc" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "LATE", 10, 5 ), MZDSK_QD_OK );
    TEST_ASSERT ( doc.revision != d.conv_revision, "document changed" );

    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_OK, out ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT ( !d.conv_ready, "stale conversion discarded" );
    TEST_ASSERT_EQ_INT ( d.conv_result, PANEL_QD_MAINT_RESULT_FAILED );
    TEST_ASSERT ( access ( out, F_OK ) != 0, "nothing written" );
    char txt[512];
    panel_qd_maint_convert_result_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "Run Convert copy again" ) != NULL, "reason tells to convert again" );

    /* NULL dokument = zastaralý */
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, NULL, MZDISK_TARGET_OK, out ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT ( !d.conv_ready, "discarded without document" );

    /* nová příprava nad aktuální revizí projde a starý důvod nezůstane */
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( d.conv_reason == NULL, "reason cleared" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_OK, out ), MZDSK_QD_OK );
    TEST_ASSERT ( access ( out, F_OK ) == 0, "written after new prepare" );

    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    remove ( out );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Přípona cíle převodu musí odpovídat cílovému formátu (pravidlo Save Copy As).
 *
 * QDF -> MZQ: ".qdf" a ".dsk" se odmítnou (MZDSK_QD_ERR_NAME, převod zůstane
 * připravený, nic se nezapíše), ".MZQ" a soubor bez přípony projdou.
 */
static int test_qd_maint_convert_target_ext ( void )
{
    TEST_ASSERT ( panel_qd_maint_target_ext_ok ( "a/b.qdf", QD_FORMAT_QDF ), "qdf for qdf" );
    TEST_ASSERT ( !panel_qd_maint_target_ext_ok ( "a/b.qdf", QD_FORMAT_MZQ ), "qdf for mzq" );
    TEST_ASSERT ( panel_qd_maint_target_ext_ok ( "a\\b.MzQ", QD_FORMAT_MZQ ), "mzq case-insensitive" );
    TEST_ASSERT ( !panel_qd_maint_target_ext_ok ( "b.dsk", QD_FORMAT_QDF ), "dsk refused" );
    TEST_ASSERT ( panel_qd_maint_target_ext_ok ( "dir.qdf/copy", QD_FORMAT_MZQ ), "no extension passes" );
    TEST_ASSERT ( !panel_qd_maint_target_ext_ok ( NULL, QD_FORMAT_MZQ ), "NULL" );

    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqde" ) != NULL, "tmpdir" );
    char bad[512], dsk[512], good[512];
    snprintf ( bad, sizeof ( bad ), "%s/copy.qdf", s_tmpdir );
    snprintf ( dsk, sizeof ( dsk ), "%s/copy.dsk", s_tmpdir );
    snprintf ( good, sizeof ( good ), "%s/copy.MZQ", s_tmpdir );

    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "qdf doc" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_OK, bad ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT ( d.conv_ready, "kept for another target" );
    TEST_ASSERT ( access ( bad, F_OK ) != 0, "nothing written" );
    char txt[512];
    panel_qd_maint_convert_result_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, ".mzq" ) != NULL, "reason names the extension" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_OK, dsk ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_OK, good ), MZDSK_QD_OK );
    TEST_ASSERT ( access ( good, F_OK ) == 0, "written" );

    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    remove ( good );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Bug 2026-12-16-001: zpráva převodu se po odmítnutém cíli znovu otevře až po zavření chybového modálu.
 *
 * Odložené znovuotevření (panel_qd_maint_convert_reopen_later()) čeká, dokud je
 * chybový modál otevřený; pak otevře zprávu jednou. Zahozený převod
 * odložené otevření zruší. Text pro chybový modál (panel_qd_maint_convert_failure_text())
 * neopakuje titulek "Convert copy failed".
 */
static int test_qd_maint_convert_reopen_after_error ( void )
{
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqdo" ) != NULL, "tmpdir" );
    char bad[512];
    snprintf ( bad, sizeof ( bad ), "%s/copy.qdf", s_tmpdir );

    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "qdf doc" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_convert_save ( &d, &doc, MZDISK_TARGET_OK, bad ), MZDSK_QD_ERR_NAME );

    char txt[512];
    panel_qd_maint_convert_failure_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, ".mzq" ) != NULL, "failure text names the extension" );
    TEST_ASSERT ( strstr ( txt, "Convert copy failed" ) == NULL, "failure text without the title" );
    panel_qd_maint_convert_result_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strncmp ( txt, "Convert copy failed: ", 21 ) == 0, "card text keeps the prefix" );

    d.conv_open = false;
    panel_qd_maint_convert_reopen_later ( &d );
    TEST_ASSERT ( !d.conv_open, "not reopened at once" );
    TEST_ASSERT ( !panel_qd_maint_convert_reopen_poll ( &d, true ), "waits for the error modal" );
    TEST_ASSERT ( !panel_qd_maint_convert_reopen_poll ( &d, true ), "still waits" );
    TEST_ASSERT ( !d.conv_open, "report closed while the error is open" );
    TEST_ASSERT ( panel_qd_maint_convert_reopen_poll ( &d, false ), "reopens after the error" );
    TEST_ASSERT ( d.conv_open, "report open" );
    TEST_ASSERT ( d.conv_ready, "conversion kept" );
    d.conv_open = false;
    TEST_ASSERT ( !panel_qd_maint_convert_reopen_poll ( &d, false ), "reopens only once" );
    TEST_ASSERT ( !d.conv_open, "no second reopen" );

    /* zahozený převod odložené otevření zruší */
    panel_qd_maint_convert_reopen_later ( &d );
    panel_qd_maint_dlg_release ( &d );
    TEST_ASSERT ( !panel_qd_maint_convert_reopen_poll ( &d, false ), "released: no reopen" );
    TEST_ASSERT ( !d.conv_open, "released: report closed" );

    /* bez připraveného převodu se nic neodkládá */
    panel_qd_maint_convert_reopen_later ( &d );
    TEST_ASSERT ( !panel_qd_maint_convert_reopen_poll ( &d, false ), "nothing ready: no reopen" );

    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Potvrzení Formatu vyjmenuje ztracené soubory, data za počtem a změnu délky nebo hlavičky (R-E).
 *
 * Čistý MZQ se dvěma soubory: "1: FILE0", "2: FILE1", bez změny délky;
 * Format pak projde a předpověď délky souhlasí. Chráněný blok s neznámým
 * bajtem: řádky protected a unknown. Delší MZQ než QD_MZQ_MAX_SIZE a QDF
 * s nestandardní rezervou hlavičky: řádky File length / Header reserve
 * a předpověď odpovídá výsledku mzdsk_qd_format().
 */
static int test_qd_maint_format_lists_losses ( void )
{
    static char items[PANEL_QD_MAINT_ITEMS_MAX][PANEL_QD_MAINT_LINE_MAX];
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );

    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 2 ), "mzq doc" );
    int n = panel_qd_maint_format_items ( &doc, false, items, PANEL_QD_MAINT_ITEMS_MAX );
    TEST_ASSERT ( find_item ( items, n, "1: FILE0" ) == 0, "file 1 first" );
    TEST_ASSERT ( find_item ( items, n, "2: FILE1" ) == 1, "file 2 second" );
    TEST_ASSERT ( find_item ( items, n, "File length" ) < 0, "no length change" );
    uint32_t pred = 0;
    bool hdr = true;
    TEST_ASSERT ( !panel_qd_maint_format_predict ( &doc, &pred, &hdr ), "no change predicted" );
    TEST_ASSERT_EQ_INT ( (int) pred, (int) doc.img.size );
    const uint32_t rev = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_format_run ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( d.format_result, PANEL_QD_MAINT_RESULT_OK );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev + 1 );
    TEST_ASSERT_EQ_INT ( (int) doc.dir.n_entries, 0 );
    TEST_ASSERT_EQ_INT ( (int) doc.img.size, (int) pred );
    n = panel_qd_maint_format_items ( &doc, false, items, PANEL_QD_MAINT_ITEMS_MAX );
    TEST_ASSERT ( find_item ( items, n, "No files" ) == 0, "empty disk says no files" );
    mzdsk_qd_doc_free ( &doc );

    /* chráněný blok a neznámý bajt za počtem */
    st_MZDSK_QD_DOC prot;
    TEST_ASSERT ( fx_qd_make_protected ( &prot ), "protected doc" );
    prot.img.data[1500] = 0x37;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &prot ), MZDSK_QD_OK );
    n = panel_qd_maint_format_items ( &prot, false, items, PANEL_QD_MAINT_ITEMS_MAX );
    TEST_ASSERT ( find_item ( items, n, "protected block" ) >= 0, "protected listed" );
    TEST_ASSERT ( find_item ( items, n, "unknown byte" ) >= 0, "unknown listed" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_format_run ( &d, &prot ), MZDSK_QD_OK );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &prot ), "formatted image is clean" );
    mzdsk_qd_doc_free ( &prot );

    /* MZQ nad QD_MZQ_MAX_SIZE: nový standardní obraz (R-E) */
    st_MZDSK_QD_DOC big;
    TEST_ASSERT ( fx_qd_make_doc ( &big, false, 1 ), "mzq doc" );
    {
        const uint32_t nsize = QD_MZQ_MAX_SIZE + 100;
        uint8_t *buf = (uint8_t *) calloc ( nsize, 1 );
        TEST_ASSERT ( buf != NULL, "alloc" );
        memcpy ( buf, big.img.data, big.img.size );
        mzdsk_qd_doc_free ( &big );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &big, QD_FORMAT_MZQ, buf, nsize ), MZDSK_QD_OK );
        free ( buf );
    }
    TEST_ASSERT ( panel_qd_maint_format_predict ( &big, &pred, &hdr ), "length change predicted" );
    TEST_ASSERT_EQ_INT ( (int) pred, (int) QD_MZQ_FORMATTED_SIZE );
    TEST_ASSERT ( !hdr, "MZQ has no header" );
    n = panel_qd_maint_format_items ( &big, false, items, PANEL_QD_MAINT_ITEMS_MAX );
    TEST_ASSERT ( find_item ( items, n, "1: FILE0" ) >= 0, "file listed" );
    TEST_ASSERT ( find_item ( items, n, "File length changes" ) >= 0, "length change listed" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_format_run ( &d, &big ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) big.img.size, (int) pred );
    char txt[256];
    panel_qd_maint_format_result_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "File length changed" ) != NULL, "result names the length change" );
    mzdsk_qd_doc_free ( &big );

    /* QDF s nestandardní rezervou hlavičky */
    st_MZDSK_QD_DOC q;
    TEST_ASSERT ( fx_qd_make_doc ( &q, true, 1 ), "qdf doc" );
    q.img.data[QD_QDF_SIGNATURE_SIZE] = 0x00;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &q ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_maint_format_predict ( &q, &pred, &hdr ), "header change predicted" );
    TEST_ASSERT ( hdr, "header reserve reset" );
    TEST_ASSERT_EQ_INT ( (int) pred, (int) QD_QDF_FILE_SIZE );
    n = panel_qd_maint_format_items ( &q, false, items, PANEL_QD_MAINT_ITEMS_MAX );
    TEST_ASSERT ( find_item ( items, n, "Header reserve bytes" ) >= 0, "header change listed" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_format_run ( &d, &q ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( q.img.data[QD_QDF_SIGNATURE_SIZE], QD_QDF_RESERVED_BYTE );
    TEST_ASSERT ( d.format_hdr_reset, "result records header reset" );
    mzdsk_qd_doc_free ( &q );

    panel_qd_maint_reset ( &d );
    return 0;
}


/**
 * @brief Změní bajt stopy a znovu rozebere dokument.
 * @param doc Dokument.
 * @param at  Offset ve stopě.
 * @param x   Maska XOR.
 * @return true při úspěchu.
 */
static bool flip_track ( st_MZDSK_QD_DOC *doc, uint32_t at, uint8_t x )
{
    qd_image_track ( &doc->img, NULL )[at] ^= x;
    return mzdsk_qd_doc_refresh ( doc ) == MZDSK_QD_OK;
}


/**
 * @brief Porovná jméno souboru výpisu s ASCII textem.
 * @param doc  Dokument.
 * @param i    Index souboru.
 * @param name Očekávané jméno.
 * @return true při shodě.
 */
static bool entry_is ( const st_MZDSK_QD_DOC *doc, uint32_t i, const char *name )
{
    return i < doc->dir.n_entries && memcmp ( doc->dir.entries[i].hdr.fname, name, strlen ( name ) ) == 0;
}


/**
 * @brief Compact čistého obrazu je úprava dokumentu: soubory v pořadí, revize + 1; předpověď dokument nemění.
 */
static int test_qd_maint_compact_clean_in_place ( void )
{
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 3 ), "doc" );
    const uint32_t mid = 1;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, &mid, 1 ), MZDSK_QD_OK );
    const uint32_t free0 = doc.space.free_bytes;
    const uint32_t rev = doc.revision;

    panel_qd_maint_state_load ( &d, &doc );
    TEST_ASSERT_EQ_INT ( d.compact_mode, PANEL_QD_MAINT_COMPACT_IN_PLACE );
    char txt[512];
    panel_qd_maint_compact_reason ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "" );

    /* bez předpovědi nic */
    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_run ( &d, &doc ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );

    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( !d.copy_ready, "clean image needs no copy" );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );
    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_COMPACT_ROWS];
    const int n = panel_qd_maint_compact_rows ( &d, rows, PANEL_QD_MAINT_COMPACT_ROWS );
    /* čistý obraz: mimo bloky je jen zbytek formátování, ne data */
    const int out = find_row ( rows, n, "Remains of formatting (dropped bytes)" );
    TEST_ASSERT ( out >= 0 && d.compact_rep.dropped_outside > 0, "outside bytes always listed" );
    TEST_ASSERT ( find_row ( rows, n, "Non-zero bytes outside blocks (dropped)" ) < 0, "not listed as data" );
    /* smazání už bloky srovnalo, Compact tedy nic nezíská a dialog to řekne */
    TEST_ASSERT_EQ_INT ( (int) d.compact_free_new, (int) d.compact_free_old );
    panel_qd_maint_compact_text ( &d, txt, sizeof ( txt ) );
    /* nejdřív, co se změní (N06) */
    TEST_ASSERT_EQ_STR ( txt, "Changes the open image; the file changes after Save.\n"
                              "The files keep their order and content.\n"
                              "The bytes outside blocks are only remains of formatting, no data is lost.\n"
                              "No free space is gained." );
    d.compact_free_new++;
    panel_qd_maint_compact_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "No free space" ) == NULL, "gain is in the Free space row" );
    d.compact_free_new--;
    const int unk = find_row ( rows, n, "Unknown bytes among them" );
    TEST_ASSERT ( unk >= 0 && strcmp ( rows[unk].value, "0" ) == 0, "only the formatting pattern" );
    for ( int i = 0; i < n; i++ ) TEST_ASSERT ( !rows[i].loss, "a clean image loses nothing" );
    TEST_ASSERT ( find_row ( rows, n, "Blocks after the count (dropped)" ) >= 0, "dropped blocks listed" );
    TEST_ASSERT ( find_row ( rows, n, "Free space" ) >= 0, "free space listed" );
    TEST_ASSERT ( panel_qd_maint_compact_warning ( &d ) == NULL, "pattern only, no warning" );
    TEST_ASSERT ( !panel_qd_maint_compact_drops ( &d ), "not destructive" );

    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_run ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev + 1 );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &doc ) && doc.dir.n_entries == 2, "clean, two files" );
    TEST_ASSERT ( entry_is ( &doc, 0, "FILE0" ) && entry_is ( &doc, 1, "FILE2" ), "order kept" );
    TEST_ASSERT ( doc.space.free_bytes >= free0, "no space lost" );
    TEST_ASSERT_EQ_INT ( (int) d.compact_free_new, (int) doc.space.free_bytes );
    TEST_ASSERT_EQ_INT ( d.compact_result, PANEL_QD_MAINT_RESULT_OK );
    panel_qd_maint_compact_result_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "Compacted." ) != NULL, "result text" );

    /* zrušené potvrzení dalšího Compact: věta výsledku dál popisuje ten, který proběhl */
    char done[512];
    snprintf ( done, sizeof ( done ), "%s", txt );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_delete ( &doc, &mid, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( d.compact_free_old != free0, "the new prediction has other numbers" );
    panel_qd_maint_compact_result_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, done );

    /* předpověď patří starší revizi */
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "NEXT", 10, 1 ), MZDSK_QD_OK );
    const uint32_t rev2 = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_run ( &d, &doc ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev2 );

    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Compact copy: obraz s nálezy zůstane beze změny, chráněný blok se bez souhlasu neuloží a kopie ho má.
 *
 * Bajt mimo bloky předpověď ukáže i s upozorněním, že může jít o nerozpoznaný blok.
 */
static int test_qd_maint_compact_copy_keeps_doc ( void )
{
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqmk" ) != NULL, "tmpdir" );
    char out[512];
    snprintf ( out, sizeof ( out ), "%s/příliš.mzq", s_tmpdir );
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_protected ( &doc ), "protected doc" );
    doc.img.data[1500] = 0x37;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    const uint32_t size = doc.img.size;
    const uint32_t rev = doc.revision;
    uint8_t *before = (uint8_t *) malloc ( size );
    TEST_ASSERT_NOT_NULL ( before );
    memcpy ( before, doc.img.data, size );

    panel_qd_maint_state_load ( &d, &doc );
    TEST_ASSERT_EQ_INT ( d.compact_mode, PANEL_QD_MAINT_COMPACT_COPY );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_prepare ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( d.copy_ready && d.copy_op == PANEL_QD_MAINT_COPY_COMPACT, "copy prepared" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_run ( &d, &doc ), MZDSK_QD_ERR_NOT_CLEAN );

    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_COMPACT_ROWS];
    const int n = panel_qd_maint_compact_rows ( &d, rows, PANEL_QD_MAINT_COMPACT_ROWS );
    const int o = find_row ( rows, n, "Non-zero bytes outside blocks (dropped)" );
    TEST_ASSERT ( o >= 0 && strcmp ( rows[o].value, "1" ) == 0, "outside byte listed" );
    /* P17: skutečná ztráta je zvýrazněná, řádek ztráty s nulou ne */
    const int lost = find_row ( rows, n, "Unknown bytes among them" );
    TEST_ASSERT ( lost >= 0 && rows[lost].loss, "unknown byte is a loss" );
    const int blocks = find_row ( rows, n, "Blocks after the count (dropped)" );
    TEST_ASSERT ( blocks >= 0 && !rows[blocks].loss, "no blocks dropped" );
    const int moved = find_row ( rows, n, "First protected block" );
    char want[64];
    snprintf ( want, sizeof ( want ), "file offset 0x%05X -> 0x%05X", (unsigned) doc.dir.layout.blocks[1].sync_offset,
               (unsigned) d.compact_rep.protected_new_offset );
    TEST_ASSERT ( moved >= 0, "move listed" );
    TEST_ASSERT_EQ_STR ( rows[moved].value, want );
    /* poznámka nad souhlasem neodporuje řádku s polohou (N02) */
    char note[512];
    TEST_ASSERT_EQ_INT ( (int) d.compact_rep.protected_new_offset, (int) d.compact_rep.protected_old_offset );
    panel_qd_maint_compact_protected_note ( &d, note, sizeof ( note ) );
    TEST_ASSERT_EQ_STR ( note, "Protected blocks are copied byte for byte, but their position can change. "
                               "Software that expects them at a fixed place may stop working. "
                               "In this copy the first one stays where it is." );
    d.compact_rep.protected_new_offset++;
    panel_qd_maint_compact_protected_note ( &d, note, sizeof ( note ) );
    TEST_ASSERT_EQ_STR ( note, "Protected blocks are copied byte for byte, but their position can change. "
                               "Software that expects them at a fixed place may stop working." );
    d.compact_rep.protected_new_offset--;
    TEST_ASSERT ( panel_qd_maint_compact_warning ( &d ) != NULL, "unrecognized block warning" );
    TEST_ASSERT ( panel_qd_maint_compact_drops ( &d ), "drops data" );

    /* otevřený obraz se nemění, věta o Save sem nepatří */
    char txt[512];
    panel_qd_maint_compact_text ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "Changes the open image" ) == NULL, "copy does not change the image" );

    /* bez souhlasu s přesunem chráněných bloků nejde uložit */
    TEST_ASSERT_EQ_STR ( panel_qd_maint_compact_copy_error ( &d ), "Confirm the note above to save." );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_save_copy ( &d, &doc, &d.copy_img, out, "" ), MZDSK_QD_ERR_LOSS );
    d.compact_keep = true;
    TEST_ASSERT ( panel_qd_maint_compact_copy_error ( &d ) == NULL, "consent given" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_save_copy ( &d, &doc, &d.copy_img, out, "" ), MZDSK_QD_OK );
    TEST_ASSERT ( !d.copy_ready, "copy released" );
    TEST_ASSERT ( doc.img.size == size && doc.revision == rev && memcmp ( before, doc.img.data, size ) == 0,
                  "document unchanged" );
    free ( before );

    st_MZDSK_QD_DOC back;
    memset ( &back, 0, sizeof ( back ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_load ( &back, out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) back.findings.n[MZDSK_QD_F_PROTECTED], 1 );
    TEST_ASSERT_EQ_INT ( (int) back.findings.n[MZDSK_QD_F_UNKNOWN_DATA], 0 );
    mzdsk_qd_doc_free ( &back );

    d.saved[PANEL_QD_MAINT_COPY_COMPACT].open_new = true;
    const char *op = panel_qd_maint_take_open_new ( &d );
    TEST_ASSERT ( op && strcmp ( op, out ) == 0, "open path" );
    TEST_ASSERT ( panel_qd_maint_take_open_new ( &d ) == NULL, "taken once" );

    /* úprava dokumentu připravenou kopii zneplatní */
    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_prepare ( &d, &doc ), MZDSK_QD_OK );
    d.compact_keep = true;
    doc.revision++;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_save_copy ( &d, &doc, &d.copy_img, out, "" ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT ( !d.copy_ready, "stale copy dropped" );
    panel_qd_maint_copy_failure_text ( &d, PANEL_QD_MAINT_COPY_COMPACT, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "The image changed" ) != NULL, "stale reason" );

    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    mzdisk_fs_remove ( out );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Recover uloží právě vybrané soubory v pořadí seznamu: 2 ze 3 v obráceném pořadí, do MZQ, zdroj beze změny.
 */
static int test_qd_maint_recover_pick_and_order ( void )
{
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqmr" ) != NULL, "tmpdir" );
    char out[512];
    snprintf ( out, sizeof ( out ), "%s/out.mzq", s_tmpdir );
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 3 ), "doc" );
    /* vadný konec bloku počtu: Compact nejde, Recover ano */
    TEST_ASSERT ( flip_track ( &doc, doc.dir.layout.blocks[0].tail_offset, 0xFF ), "damage count" );

    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    st_PANEL_QD_MAINT_RECOVER *r = &d.recover;
    TEST_ASSERT ( d.copy_open[PANEL_QD_MAINT_COPY_RECOVER], "dialog open" );
    TEST_ASSERT_EQ_INT ( r->n, 3 );
    TEST_ASSERT_EQ_INT ( r->n_picked, 3 );
    TEST_ASSERT_EQ_INT ( r->format, QD_FORMAT_QDF );
    TEST_ASSERT_EQ_INT ( (int) r->track_base, QD_QDF_HEADER_SIZE );
    static st_PANEL_QD_TRACK_DATA track;
    memset ( &track, 0, sizeof ( track ) );
    /* File offset = začátek bloku hlavičky: stejný bod jako u přeskočeného bloku, v Export block a v mzdsk-qd blocks */
    panel_qd_track_load ( &track, &doc );
    for ( int i = 0; i < 3; i++ ) {
        uint32_t off = 0, len = 0;
        TEST_ASSERT ( panel_qd_track_block_range ( &track, (uint32_t) ( 2 * i + 1 ), false, &off, &len ), "block range" );
        TEST_ASSERT_EQ_INT ( (int) panel_qd_maint_recover_offset ( &d, i ), (int) off );
    }
    TEST_ASSERT_EQ_INT ( (int) panel_qd_maint_recover_offset ( &d, 3 ), 0 );
    panel_qd_track_reset ( &track );

    /* FILE1 pryč, FILE2 před FILE0 */
    panel_qd_maint_recover_pick ( &d, 1, false );
    TEST_ASSERT_EQ_INT ( r->n_picked, 2 );
    r->sel = 2;
    TEST_ASSERT ( !panel_qd_maint_recover_move ( &d, 1 ), "last row cannot go down" );
    TEST_ASSERT ( panel_qd_maint_recover_move ( &d, -1 ) && panel_qd_maint_recover_move ( &d, -1 ), "moved up" );
    TEST_ASSERT_EQ_INT ( r->sel, 0 );
    TEST_ASSERT ( r->order[0] == 2 && r->order[1] == 0 && r->order[2] == 1, "order" );
    r->format = QD_FORMAT_MZQ;

    /* zavření bez zahození (Show in Hexdump) výběr nad touž revizí zachová */
    d.copy_open[PANEL_QD_MAINT_COPY_RECOVER] = false;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( r->order[0] == 2 && r->n_picked == 2 && r->format == QD_FORMAT_MZQ, "selection kept" );

    TEST_ASSERT ( panel_qd_maint_recover_error ( &d ) == NULL, "can save" );
    const uint32_t rev = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_build ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( d.copy_ready && d.copy_op == PANEL_QD_MAINT_COPY_RECOVER, "copy prepared" );

    /* přípona podle zvoleného formátu */
    char bad[512];
    snprintf ( bad, sizeof ( bad ), "%s/out.qdf", s_tmpdir );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_save_copy ( &d, &doc, &d.copy_img, bad, "" ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT ( d.copy_ready && access ( bad, F_OK ) != 0, "kept, not written" );
    panel_qd_maint_copy_reopen_later ( &d );
    TEST_ASSERT ( !panel_qd_maint_copy_reopen_poll ( &d, true ), "waits for the error dialog" );
    d.copy_open[PANEL_QD_MAINT_COPY_RECOVER] = false;
    TEST_ASSERT ( panel_qd_maint_copy_reopen_poll ( &d, false ), "reopened" );
    TEST_ASSERT ( d.copy_open[PANEL_QD_MAINT_COPY_RECOVER], "dialog back" );

    TEST_ASSERT_EQ_INT ( panel_qd_maint_save_copy ( &d, &doc, &d.copy_img, out, "" ), MZDSK_QD_OK );
    TEST_ASSERT ( !d.copy_ready && !r->ready, "released after save" );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );

    st_MZDSK_QD_DOC back;
    memset ( &back, 0, sizeof ( back ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_load ( &back, out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( back.img.format, QD_FORMAT_MZQ );
    TEST_ASSERT ( mzdsk_qd_doc_is_clean ( &back ) && back.dir.n_entries == 2, "two files" );
    TEST_ASSERT ( entry_is ( &back, 0, "FILE2" ) && entry_is ( &back, 1, "FILE0" ), "picked order" );
    mzdsk_qd_doc_free ( &back );

    /* rozbor ze starší revize se neuloží */
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    doc.revision++;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_build ( &d, &doc ), MZDSK_QD_ERR_LIB );
    TEST_ASSERT ( !d.copy_ready, "stale scan refused" );

    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    remove ( out );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Recover bez nalezeného nebo vybraného souboru nejde uložit a řekne proč; příliš mnoho dat má vlastní větu.
 */
static int test_qd_maint_recover_none_disabled ( void )
{
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_MZQ, true ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( d.recover.n, 0 );
    TEST_ASSERT_EQ_INT ( d.recover.sel, -1 );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_recover_error ( &d ), "No files to recover were found." );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_build ( &d, &doc ), MZDSK_QD_ERR_NO_BLOCKS );
    TEST_ASSERT ( !d.copy_ready, "nothing to save" );
    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );

    /* nic vybraného */
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 2 ), "doc" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    panel_qd_maint_recover_pick ( &d, 0, false );
    panel_qd_maint_recover_pick ( &d, 1, false );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_recover_error ( &d ), "Select at least one file." );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_build ( &d, &doc ), MZDSK_QD_ERR_NO_BLOCKS );
    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );

    /* soubory z dlouhého MZQ se na standardní disk nevejdou: dialog zůstane, vynechání chybu zruší */
    st_QD_WRITER w;
    TEST_ASSERT_EQ_INT ( qd_writer_begin ( &w, QD_FORMAT_MZQ, 0 ), QD_OK );
    qd_writer_count ( &w, QD_MARKER, 6 );
    const uint32_t len = 40000;
    uint8_t *body = (uint8_t *) calloc ( 1, 3 + len );
    TEST_ASSERT_NOT_NULL ( body );
    body[0] = QD_FLAG_BODY;
    body[1] = (uint8_t) ( len & 0xFF );
    body[2] = (uint8_t) ( len >> 8 );
    for ( int i = 0; i < 3; i++ ) {
        uint8_t h[3 + QD_HEADER_SIZE];
        memset ( h, 0, sizeof ( h ) );
        h[1] = QD_HEADER_SIZE;
        h[3] = 0x01;
        memset ( h + 4, 0x0D, 17 );
        h[4] = (uint8_t) ( 'A' + i );
        h[3 + 20] = body[1];
        h[3 + 21] = body[2];
        qd_writer_raw ( &w, QD_MARKER, h, sizeof ( h ) );
        qd_writer_raw ( &w, QD_MARKER, body, 3 + len );
    }
    free ( body );
    st_QD_IMAGE img;
    TEST_ASSERT_EQ_INT ( qd_writer_finish ( &w, 0, &img ), QD_OK );
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_MZQ, img.data, img.size ), MZDSK_QD_OK );
    qd_image_free ( &img );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( d.recover.n, 3 );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_build ( &d, &doc ), MZDSK_QD_ERR_LIMIT );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_recover_error ( &d ), "The selected files do not fit on one Quick Disk." );
    TEST_ASSERT ( d.copy_open[PANEL_QD_MAINT_COPY_RECOVER] && !d.copy_ready, "dialog stays" );
    panel_qd_maint_recover_pick ( &d, 0, false );
    panel_qd_maint_recover_pick ( &d, 1, false );
    TEST_ASSERT ( panel_qd_maint_recover_error ( &d ) == NULL, "change of selection clears the error" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_build ( &d, &doc ), MZDSK_QD_OK );

    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Vadný konec bloku a chybějící počet: Compact nejde, důvod je konkrétní a odkáže na Recover.
 *
 * Kopie textů stavů a důvodů přeskočení v GUI souhlasí s knihovnou.
 */
static int test_qd_maint_compact_reason ( void )
{
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    char txt[512];
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "doc" );
    TEST_ASSERT ( flip_track ( &doc, doc.dir.layout.blocks[2].tail_offset, 0xFF ), "damage" );
    panel_qd_maint_state_load ( &d, &doc );
    TEST_ASSERT_EQ_INT ( d.compact_mode, PANEL_QD_MAINT_COMPACT_BLOCKED );
    panel_qd_maint_compact_reason ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "A counted block has a bad CRC (block 2)." ) != NULL, "reason with block" );
    TEST_ASSERT ( strstr ( txt, "Recover" ) != NULL, "points to Recover" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_prepare ( &d, &doc ), MZDSK_QD_ERR_ENTRY_DAMAGED );
    TEST_ASSERT ( !d.copy_ready, "nothing prepared" );
    mzdsk_qd_doc_free ( &doc );

    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_MZQ, true ), MZDSK_QD_OK );
    panel_qd_maint_state_load ( &d, &doc );
    TEST_ASSERT_EQ_INT ( d.compact_mode, PANEL_QD_MAINT_COMPACT_BLOCKED );
    TEST_ASSERT ( !d.has_count && d.blank, "no count block, no blocks at all" );
    /* prázdná stopa na Recover neodkazuje: není co zachránit (P13) */
    panel_qd_maint_compact_reason ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "The track has no blocks. Use Format to write an empty directory." );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_no_count_reason ( &d ), txt );
    mzdsk_qd_doc_free ( &doc );

    /* zničený počet, bloky jsou: odkaz na Recover zůstává */
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "doc" );
    TEST_ASSERT ( flip_track ( &doc, doc.dir.layout.blocks[0].marker_offset, 0xFF ), "destroy the count" );
    panel_qd_maint_state_load ( &d, &doc );
    TEST_ASSERT_EQ_INT ( d.compact_mode, PANEL_QD_MAINT_COMPACT_BLOCKED );
    TEST_ASSERT ( !d.blank, "blocks are on the track" );
    panel_qd_maint_compact_reason ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "Use Recover" ) != NULL, "points to Recover" );
    mzdsk_qd_doc_free ( &doc );

    for ( int s = MZDSK_QD_COMPACT_OK; s <= MZDSK_QD_COMPACT_PROTECTED + 1; s++ ) {
        TEST_ASSERT_EQ_STR ( panel_qd_maint_compact_state_label ( (en_MZDSK_QD_COMPACT_STATE) s ),
                             mzdsk_qd_compact_state_string ( (en_MZDSK_QD_COMPACT_STATE) s ) );
    }
    for ( int s = 0; s <= MZDSK_QD_SKIP_OTHER + 1; s++ ) {
        TEST_ASSERT_EQ_STR ( panel_qd_maint_skip_label ( (en_MZDSK_QD_SKIP) s ),
                             mzdsk_qd_skip_string ( (en_MZDSK_QD_SKIP) s ) );
    }
    /* další exemplář hlavičky ztraceného souboru číslo nalezeného souboru nemá */
    st_MZDSK_QD_SKIPPED rep;
    memset ( &rep, 0, sizeof ( rep ) );
    rep.lost = MZDSK_QD_LOST_REPEATED;
    rep.reason = MZDSK_QD_SKIP_NO_BODY;
    panel_qd_maint_skip_reason ( &rep, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "same header as another skipped block" );
    panel_qd_maint_reset ( &d );
    return 0;
}


/**
 * @brief Recover vypíše přeskočené bloky s důvodem, označí soubory nalezené hledáním a stejná jména.
 */
static int test_qd_maint_recover_lists_skipped ( void )
{
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    char txt[128];
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 3 ), "doc" );
    TEST_ASSERT ( flip_track ( &doc, doc.dir.layout.blocks[4].tail_offset, 0xFF ), "damage" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( d.recover.n, 2 );
    TEST_ASSERT_EQ_INT ( (int) d.recover.rec.n_skip, 2 );
    const st_MZDSK_QD_SKIPPED *s = &d.recover.rec.skip[1];
    TEST_ASSERT_EQ_INT ( (int) s->block, 4 );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_skip_label ( s->reason ), "bad tail (CRC does not match)" );
    TEST_ASSERT_EQ_INT ( (int) s->offset, (int) ( QD_QDF_HEADER_SIZE + doc.dir.layout.blocks[4].sync_offset ) );
    panel_qd_maint_recover_note ( &d, 0, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "" );
    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );

    /* vadná délka první hlavičky: další soubory najde jen hledání */
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 3 ), "doc" );
    TEST_ASSERT ( flip_track ( &doc, doc.dir.layout.blocks[1].marker_offset + 3, 0xFF ), "damage length" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( d.recover.n, 2 );
    panel_qd_maint_recover_note ( &d, 0, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "found by search" );
    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );

    /* stejná jména: poznámka, upozornění podle výběru */
    TEST_ASSERT ( fx_qd_make_dup_names ( &doc ), "dup names" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( d.recover.same_picked, "same names picked" );
    panel_qd_maint_recover_note ( &d, 1, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "same name as 1" );
    panel_qd_maint_recover_pick ( &d, 0, false );
    TEST_ASSERT ( !d.recover.same_picked, "only one of them picked" );
    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Posudek etapy B, P02: Recover nad 24 soubory s 12 vadnými těly dá jméno každého ztraceného souboru a souhrn 12 a 12.
 *
 * Blok bez čitelné hlavičky má "-" a tělo, jehož délka hlavičce neodpovídá,
 * "not certain"; souhrn pak místo nuly ztracených řekne, že v přeskočených
 * blocích mohou být další soubory.
 */
static int test_qd_maint_recover_names_lost_files ( void )
{
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    char txt[256], raw[MZDSK_QD_NAME_SIZE + 1], want[16];
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 24 ), "doc" );
    for ( int i = 0; i < 12; i++ ) {
        TEST_ASSERT ( flip_track ( &doc, doc.dir.layout.blocks[4 * i + 2].tail_offset, 0xFF ), "damage" );
    }
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( d.recover.n, 12 );
    TEST_ASSERT_EQ_INT ( (int) d.recover.rec.n_skip, 24 );
    for ( int i = 0; i < 24; i++ ) {
        const st_MZDSK_QD_SKIPPED *s = &d.recover.rec.skip[i];
        TEST_ASSERT ( panel_qd_maint_skip_owner_label ( s->lost ) == NULL, "name known" );
        snprintf ( want, sizeof ( want ), "FILE%d\r", i / 2 * 2 );
        memcpy ( raw, s->fname, MZDSK_QD_NAME_SIZE );
        raw[MZDSK_QD_NAME_SIZE] = '\0';
        TEST_ASSERT ( strncmp ( raw, want, strlen ( want ) ) == 0, "name of the lost file" );
    }
    TEST_ASSERT ( panel_qd_maint_recover_summary ( &d, txt, sizeof ( txt ) ), "losses" );
    TEST_ASSERT_EQ_STR ( txt, "Files that can be saved: 12, files that cannot: 12." );
    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );

    /* bez ztrát: souhrn není varování; vadné CRC hlavičky: "-" u ní i u těla za ní */
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "doc" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( !panel_qd_maint_recover_summary ( &d, txt, sizeof ( txt ) ), "nothing lost" );
    TEST_ASSERT_EQ_STR ( txt, "Files that can be saved: 2, files that cannot: 0." );
    /* flip_track() revizi nemění, dřívější rozbor proto pryč */
    panel_qd_maint_reset ( &d );
    TEST_ASSERT ( flip_track ( &doc, doc.dir.layout.blocks[1].tail_offset, 0xFF ), "damage header" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) d.recover.rec.n_skip, 2 );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_skip_owner_label ( d.recover.rec.skip[0].lost ), "-" );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_skip_owner_label ( d.recover.rec.skip[1].lost ), "-" );
    TEST_ASSERT ( panel_qd_maint_recover_summary ( &d, txt, sizeof ( txt ) ), "losses" );
    TEST_ASSERT_EQ_STR ( txt, "Files that can be saved: 1. Skipped blocks may contain other files." );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_skip_owner_label ( MZDSK_QD_LOST_UNCERTAIN ), "not certain" );
    panel_qd_maint_reset ( &d );
    TEST_ASSERT ( !panel_qd_maint_recover_summary ( &d, txt, sizeof ( txt ) ) && txt[0] == '\0', "no scan, no text" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Opakovaný posudek, N01: souhrn Recover nepopírá ztrátu a řádky hlaviček mimo bloky a opakovaných hlaviček.
 *
 * Vadná délka hlavičky: věta místo nuly (blok spolkl i tělo, podle počtu tedy jeden chybí). Vadná délka těla, která překryje
 * soubor s vadným tělem: oba ztracené, "at least". Druhý exemplář hlavičky
 * zachráněného souboru: jméno zůstane a důvod řekne, se kterým souborem se shoduje.
 */
static int test_qd_maint_recover_summary_not_denying ( void )
{
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    char txt[256];
    for ( int v = 0; v < 3; v++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 4 ), "doc" );
        uint8_t *track = qd_image_track ( &doc.img, NULL );
        const st_QD_BLOCK *b = doc.dir.layout.blocks;
        if ( v == 0 ) {
            track[b[3].marker_offset + 3] = 0x0F;
        } else if ( v == 1 ) {
            track[b[6].tail_offset] ^= 0xFF;
            track[b[4].marker_offset + 3] = 0x02;
        } else {
            const uint32_t len = b[3].end - b[3].sync_offset;
            memset ( track + b[2].sync_offset, 0x00, b[2].end + b[2].post_sync - b[2].sync_offset );
            memcpy ( track + b[2].sync_offset, track + b[3].sync_offset, len );
        }
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
        TEST_ASSERT ( panel_qd_maint_recover_summary ( &d, txt, sizeof ( txt ) ), "warning" );
        const st_MZDSK_QD_RECOVER *rec = &d.recover.rec;
        const st_MZDSK_QD_SKIPPED *last = &rec->skip[rec->n_skip - 1];
        if ( v == 0 ) {
            TEST_ASSERT_EQ_STR ( txt, "Files that can be saved: 3. Other files may be missing or in skipped blocks; see Check." );
            TEST_ASSERT_EQ_STR ( panel_qd_maint_skip_owner_label ( last->lost ), "-" );
        } else if ( v == 1 ) {
            TEST_ASSERT_EQ_STR ( txt, "Files that can be saved: 2, files that cannot: at least 2. "
                                      "Other files may be missing or in skipped blocks; see Check." );
            const st_MZDSK_QD_SKIPPED *h = NULL;
            for ( uint32_t i = 0; i < rec->n_skip; i++ ) if ( rec->skip[i].block == MZDSK_QD_BLOCK_NONE ) h = &rec->skip[i];
            TEST_ASSERT_NOT_NULL ( h );
            TEST_ASSERT ( panel_qd_maint_skip_owner_label ( h->lost ) == NULL, "name of the overlapped file" );
            TEST_ASSERT ( memcmp ( h->fname, "FILE2\r", 6 ) == 0, "FILE2" );
            panel_qd_maint_skip_reason ( h, txt, sizeof ( txt ) );
            TEST_ASSERT_EQ_STR ( txt, "header inside other data" );
        } else {
            TEST_ASSERT_EQ_STR ( txt, "Files that can be saved: 3, files that cannot: at least 1. "
                                      "Skipped blocks may contain other files." );
            TEST_ASSERT ( panel_qd_maint_skip_owner_label ( last->lost ) == NULL, "name of the repeated header" );
            TEST_ASSERT ( memcmp ( last->fname, "FILE1\r", 6 ) == 0, "FILE1" );
            panel_qd_maint_skip_reason ( last, txt, sizeof ( txt ) );
            TEST_ASSERT_EQ_STR ( txt, "same header as file 1" );
        }
        panel_qd_maint_reset ( &d );
        mzdsk_qd_doc_free ( &doc );
    }
    return 0;
}


/**
 * @brief Závěrečný posudek, I1: souhrn Recover přizná soubor, po kterém nezůstal blok ani hlavička.
 *
 * 0 soubor vynulovaný; 1 vynulovaný a vadná délka jiné hlavičky (oba důvody,
 * jedna věta); 2 vynulovaný a vadné tělo jiného; 3 zbyl jen blok počtu: nic se
 * nezachrání a souhrn je varování; 4 vynulovaný blok počtu: zachrání se vše;
 * 5 chráněný blok a 6 prázdný disk: chybějící soubory se nezmíní.
 */
static int test_qd_maint_recover_summary_missing_files ( void )
{
    static const struct {
        bool warn;
        const char *text;
    } want[7] = {
        { true, "Files that can be saved: 3. Other files may be missing; see Check." },
        { true, "Files that can be saved: 2. Other files may be missing or in skipped blocks; see Check." },
        { true, "Files that can be saved: 2, files that cannot: at least 1. Other files may be missing; see Check." },
        { true, "Files that can be saved: 0. Other files may be missing; see Check." },
        { false, "Files that can be saved: 4, files that cannot: 0." },
        { true, "Files that can be saved: 0. Skipped blocks may contain other files." },
        { false, "Files that can be saved: 0, files that cannot: 0." },
    };
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    char txt[256];
    for ( int v = 0; v < 7; v++ ) {
        st_MZDSK_QD_DOC doc;
        if ( v == 5 ) TEST_ASSERT ( fx_qd_make_protected ( &doc ), "doc" );
        else TEST_ASSERT ( fx_qd_make_doc ( &doc, true, ( v == 6 ) ? 0 : 4 ), "doc" );
        uint32_t size = 0;
        uint8_t *track = qd_image_track ( &doc.img, &size );
        const st_QD_BLOCK *b = doc.dir.layout.blocks;
        if ( v < 3 ) memset ( track + b[3].sync_offset, 0x00, b[5].sync_offset - b[3].sync_offset );
        if ( v == 1 ) track[b[5].marker_offset + 3] = 0x0F;
        if ( v == 2 ) track[b[6].tail_offset] ^= 0xFF;
        if ( v == 3 ) memset ( track + b[1].sync_offset, 0x00, size - b[1].sync_offset );
        if ( v == 4 ) memset ( track + b[0].sync_offset, 0x00, b[1].sync_offset - b[0].sync_offset );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_summary ( &d, txt, sizeof ( txt ) ), want[v].warn );
        TEST_ASSERT_EQ_STR ( txt, want[v].text );
        panel_qd_maint_reset ( &d );
        mzdsk_qd_doc_free ( &doc );
    }
    return 0;
}


/**
 * @brief Fix CRC, Recover a Compact copy na cestu dokumentu zapsanou přes "..": SAME_PATH, soubor bajtově stejný.
 *
 * Fix CRC bloku vybraného v panelu Track pak do jiného souboru konec opraví.
 */
static int test_qd_maint_expert_same_path ( void )
{
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqme" ) != NULL, "tmpdir" );
    const char *base = s_tmpdir;
    for ( const char *p = s_tmpdir; *p; p++ ) {
        if ( *p == '/' || *p == '\\' ) base = p + 1;
    }
    char src[512], alias[800], out[512];
    snprintf ( src, sizeof ( src ), "%s/disk.qdf", s_tmpdir );
    snprintf ( alias, sizeof ( alias ), "%s/../%s/disk.qdf", s_tmpdir, base );
    snprintf ( out, sizeof ( out ), "%s/fixed.qdf", s_tmpdir );

    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    static st_PANEL_QD_TRACK_DATA track;
    memset ( &track, 0, sizeof ( track ) );
    st_MZDSK_QD_DOC doc;

    /* počet 2 a vadný konec až za počtem: Compact copy i Recover smí a Fix CRC má co opravit */
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "doc" );
    st_QD_IMAGE less;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_count ( &doc, 2, &less, NULL ), MZDSK_QD_OK );
    mzdsk_qd_doc_free ( &doc );
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &doc, QD_FORMAT_QDF, less.data, less.size ), MZDSK_QD_OK );
    qd_image_free ( &less );
    TEST_ASSERT ( flip_track ( &doc, doc.dir.layout.blocks[4].tail_offset, 0xFF ), "damage" );
    TEST_ASSERT ( fx_qd_write ( &doc, src ), "source written" );
    uint32_t size0 = 0;
    uint8_t *orig = fx_qd_read_file ( src, &size0 );
    TEST_ASSERT_NOT_NULL ( orig );

    /* důvody zákazu Fix CRC */
    panel_qd_maint_state_load ( &d, &doc );
    TEST_ASSERT ( d.has_count, "has count" );
    TEST_ASSERT ( panel_qd_maint_crc_reason ( &d, &track, &doc ) != NULL, "track model not loaded" );
    panel_qd_track_load ( &track, &doc );
    panel_qd_track_select ( &track, -1 );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_crc_selected ( &track, &doc ), -1 );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_crc_reason ( &d, &track, &doc ), "Select a block in the Track panel first." );
    panel_qd_track_select ( &track, 2 );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_crc_reason ( &d, &track, &doc ),
                         "The CRC of the selected block is already correct." );
    panel_qd_track_select ( &track, 4 );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_crc_selected ( &track, &doc ), 4 );
    TEST_ASSERT ( panel_qd_maint_crc_reason ( &d, &track, &doc ) == NULL, "bad CRC can be fixed" );

    TEST_ASSERT_EQ_INT ( panel_qd_maint_crc_prepare ( &d, &doc, 4 ), MZDSK_QD_OK );
    TEST_ASSERT ( d.crc_stored != d.crc_computed, "CRC differs" );
    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_EXPERT_ROWS];
    const int n = panel_qd_maint_crc_rows ( &d, &doc, rows, PANEL_QD_MAINT_EXPERT_ROWS );
    /* "File offset" je v dialozích QD začátek bloku, tady jde o polohu bajtů CRC */
    TEST_ASSERT ( find_row ( rows, n, "File offset" ) < 0, "not the start of the block" );
    const int off = find_row ( rows, n, "CRC file offset" );
    char want[32];
    /* zápis CRC s "h" jako detail bloku v panelu Track */
    const int crc = find_row ( rows, n, "Stored CRC" );
    snprintf ( want, sizeof ( want ), "%04Xh", (unsigned) d.crc_stored );
    TEST_ASSERT ( crc >= 0 && strcmp ( rows[crc].value, want ) == 0, "stored CRC is hexadecimal" );
    const int calc = find_row ( rows, n, "Computed CRC" );
    snprintf ( want, sizeof ( want ), "%04Xh", (unsigned) d.crc_computed );
    TEST_ASSERT ( calc >= 0 && strcmp ( rows[calc].value, want ) == 0, "computed CRC is hexadecimal" );
    const uint32_t crc_at = QD_QDF_HEADER_SIZE + doc.dir.layout.blocks[4].tail_offset;
    snprintf ( want, sizeof ( want ), "0x%05X", (unsigned) crc_at );
    TEST_ASSERT ( off >= 0 && strcmp ( rows[off].value, want ) == 0, "offset in the image file" );
    /* offset z dialogu jde beze změny vložit do Go to Hexdumpu (P06) */
    static st_PANEL_QD_HEX_DATA hex;
    panel_qd_hex_reset ( &hex );
    panel_qd_hex_load ( &hex, &doc );
    uint32_t go = 0;
    TEST_ASSERT_NULL ( panel_qd_hex_parse_goto ( &hex, rows[off].value, &go ) );
    TEST_ASSERT_EQ_INT ( (int) go, (int) crc_at );
    panel_qd_hex_reset ( &hex );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_save_copy ( &d, &doc, &d.copy_img, alias, src ), MZDSK_QD_ERR_SAME_PATH );
    TEST_ASSERT ( d.copy_ready, "kept for another target" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_copy_refuse ( &d, MZDISK_TARGET_OPEN_ELSEWHERE, out ), MZDSK_QD_ERR_SAME_PATH );
    char txt[900];
    panel_qd_maint_copy_failure_text ( &d, PANEL_QD_MAINT_COPY_FIX_CRC, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "The file is open in another window." );
    TEST_ASSERT ( d.copy_ready && access ( out, F_OK ) != 0, "refused target not written" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_save_copy ( &d, &doc, &d.copy_img, out, src ), MZDSK_QD_OK );
    st_MZDSK_QD_DOC back;
    memset ( &back, 0, sizeof ( back ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_load ( &back, out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( back.dir.layout.blocks[4].tail, QD_TAIL_CRC_OK );
    mzdsk_qd_doc_free ( &back );
    panel_qd_maint_copy_result_text ( &d, PANEL_QD_MAINT_COPY_FIX_CRC, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "Saved a QDF copy: " ) == txt, "result text" );

    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_build ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_save_copy ( &d, &doc, &d.copy_img, alias, src ), MZDSK_QD_ERR_SAME_PATH );

    TEST_ASSERT_EQ_INT ( d.compact_mode, PANEL_QD_MAINT_COMPACT_COPY );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_compact_prepare ( &d, &doc ), MZDSK_QD_OK );
    d.compact_keep = true;
    TEST_ASSERT_EQ_INT ( panel_qd_maint_save_copy ( &d, &doc, &d.copy_img, alias, src ), MZDSK_QD_ERR_SAME_PATH );

    uint32_t size1 = 0;
    uint8_t *now = fx_qd_read_file ( src, &size1 );
    TEST_ASSERT ( now && size1 == size0 && memcmp ( now, orig, size0 ) == 0, "source file unchanged" );
    free ( now );
    free ( orig );

    /* zánik dialogů session kopii i rozbor uvolní */
    panel_qd_maint_dlg_release ( &d );
    TEST_ASSERT ( !d.copy_ready && !d.recover.ready && d.copy_img.data == NULL, "released" );
    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );

    /* MZQ nemá CRC */
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 1 ), "mzq" );
    panel_qd_maint_state_load ( &d, &doc );
    TEST_ASSERT_EQ_STR ( panel_qd_maint_crc_reason ( &d, &track, &doc ), "MZQ images have no CRC to fix." );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_crc_prepare ( &d, &doc, 1 ), MZDSK_QD_ERR_UNSUPPORTED );
    mzdsk_qd_doc_free ( &doc );

    panel_qd_track_reset ( &track );
    panel_qd_maint_reset ( &d );
    remove ( src );
    remove ( out );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Set count vyjmenuje ubrané a přidané bloky; nepovolený počet dostane větu s maximem, zničený počet odkáže na Recover.
 */
static int test_qd_maint_expert_set_count_report ( void )
{
    static st_PANEL_QD_MAINT_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_PANEL_QD_MAINT_ROW rows[PANEL_QD_MAINT_EXPERT_ROWS];
    char txt[512];
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 3 ), "doc" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_open ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_STR ( d.count_text, "6" );
    TEST_ASSERT_EQ_INT ( (int) panel_qd_maint_count_max ( &d ), 6 );
    /* pravidlo je vidět před psaním, zakázané uložení vysvětluje řádek What changes */
    panel_qd_maint_count_rule ( &d, txt, sizeof ( txt ) );
    TEST_ASSERT_EQ_STR ( txt, "Even number, at most 6." );
    int n = panel_qd_maint_count_rows ( &d, rows, PANEL_QD_MAINT_EXPERT_ROWS );
    int ch = find_row ( rows, n, "What changes" );
    TEST_ASSERT ( ch >= 0, "change row" );
    TEST_ASSERT_EQ_STR ( rows[ch].value, "Nothing, this is the current count" );
    const int can = find_row ( rows, n, "Blocks that can be counted" );
    TEST_ASSERT ( can >= 0 && strcmp ( rows[can].value, "6" ) == 0, "blocks without the count block" );
    /* po otevření uživatel nic špatně nezadal: uložit nejde, ale bez chybové věty */
    TEST_ASSERT ( !panel_qd_maint_count_error ( &d, txt, sizeof ( txt ) ), "same count cannot be saved" );
    TEST_ASSERT_EQ_STR ( txt, "" );
    TEST_ASSERT ( !d.copy_ready, "no copy of the same count" );

    snprintf ( d.count_text, sizeof ( d.count_text ), "2" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_update ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( d.copy_ready && d.copy_op == PANEL_QD_MAINT_COPY_SET_COUNT, "copy prepared" );
    TEST_ASSERT ( panel_qd_maint_count_error ( &d, txt, sizeof ( txt ) ) && txt[0] == '\0', "can save" );
    n = panel_qd_maint_count_rows ( &d, rows, PANEL_QD_MAINT_EXPERT_ROWS );
    ch = find_row ( rows, n, "What changes" );
    TEST_ASSERT ( ch >= 0, "change row" );
    TEST_ASSERT_EQ_STR ( rows[ch].value, "Blocks 3 to 6 are no longer counted" );

    /* lichý, příliš velký, záporný a nečíselný */
    static const char *const wrong[] = { "3", "8", "-2", "abc", "", "300" };
    for ( size_t i = 0; i < sizeof ( wrong ) / sizeof ( wrong[0] ); i++ ) {
        snprintf ( d.count_text, sizeof ( d.count_text ), "%s", wrong[i] );
        TEST_ASSERT_EQ_INT ( panel_qd_maint_count_update ( &d, &doc ), MZDSK_QD_ERR_INDEX );
        TEST_ASSERT ( !d.copy_ready, "no copy" );
        TEST_ASSERT ( !panel_qd_maint_count_error ( &d, txt, sizeof ( txt ) ), "cannot save" );
        TEST_ASSERT_EQ_STR ( txt, "Enter an even number of blocks, at most 6." );
    }

    /* přidané bloky: počet 2 -> 0x6 */
    snprintf ( d.count_text, sizeof ( d.count_text ), "2" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_update ( &d, &doc ), MZDSK_QD_OK );
    st_MZDSK_QD_DOC two;
    memset ( &two, 0, sizeof ( two ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_from_buffer ( &two, QD_FORMAT_QDF, d.copy_img.data, d.copy_img.size ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) two.dir.n_entries, 1 );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_open ( &d, &two ), MZDSK_QD_OK );
    snprintf ( d.count_text, sizeof ( d.count_text ), "0x6" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_update ( &d, &two ), MZDSK_QD_OK );
    n = panel_qd_maint_count_rows ( &d, rows, PANEL_QD_MAINT_EXPERT_ROWS );
    ch = find_row ( rows, n, "What changes" );
    TEST_ASSERT ( ch >= 0, "change row" );
    TEST_ASSERT_EQ_STR ( rows[ch].value, "Blocks 3 to 6 are added to the count" );
    mzdsk_qd_doc_free ( &two );

    /* počet větší než počet bloků (255 a 8 nad 6 bloky): po otevření bez chybové věty, mění se jen hodnota počtu */
    st_MZDSK_QD_DOC big;
    TEST_ASSERT ( fx_qd_make_doc ( &big, true, 3 ), "doc" );
    uint8_t *cnt = qd_image_track ( &big.img, NULL ) + big.dir.layout.blocks[0].payload_offset;
    cnt[0] = 255;
    big.revision++;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &big ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_open ( &d, &big ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_STR ( d.count_text, "255" );
    TEST_ASSERT ( !panel_qd_maint_count_error ( &d, txt, sizeof ( txt ) ) && txt[0] == '\0', "no sentence for 255" );
    n = panel_qd_maint_count_rows ( &d, rows, PANEL_QD_MAINT_EXPERT_ROWS );
    ch = find_row ( rows, n, "What changes" );
    TEST_ASSERT ( ch >= 0 && strcmp ( rows[ch].value, "Nothing, this is the current count" ) == 0, "reason for 255" );
    cnt[0] = 8;
    big.revision++;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &big ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_open ( &d, &big ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_STR ( d.count_text, "8" );
    TEST_ASSERT ( !panel_qd_maint_count_error ( &d, txt, sizeof ( txt ) ), "invalid current count cannot be saved" );
    TEST_ASSERT_EQ_STR ( txt, "" );
    snprintf ( d.count_text, sizeof ( d.count_text ), "6" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_update ( &d, &big ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_maint_count_error ( &d, txt, sizeof ( txt ) ), "valid count can be saved" );
    n = panel_qd_maint_count_rows ( &d, rows, PANEL_QD_MAINT_EXPERT_ROWS );
    ch = find_row ( rows, n, "What changes" );
    TEST_ASSERT ( ch >= 0, "change row" );
    TEST_ASSERT_EQ_STR ( rows[ch].value, "Only the count, the same blocks stay counted" );

    /* stejný počet, vadné CRC bloku počtu: opraví se jen CRC */
    cnt[0] = 6;
    qd_image_track ( &big.img, NULL )[big.dir.layout.blocks[0].tail_offset] ^= 0xFF;
    big.revision++;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &big ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_open ( &d, &big ), MZDSK_QD_OK );
    TEST_ASSERT ( d.copy_ready && panel_qd_maint_count_error ( &d, txt, sizeof ( txt ) ), "CRC can be fixed" );
    n = panel_qd_maint_count_rows ( &d, rows, PANEL_QD_MAINT_EXPERT_ROWS );
    ch = find_row ( rows, n, "What changes" );
    TEST_ASSERT ( ch >= 0, "change row" );
    TEST_ASSERT_EQ_STR ( rows[ch].value, "Only the CRC of the count block" );
    mzdsk_qd_doc_free ( &big );

    /* zničený blok počtu: první blok je hlavička souboru */
    const st_QD_BLOCK cb = doc.dir.layout.blocks[0];
    memset ( qd_image_track ( &doc.img, NULL ) + cb.sync_offset, 0, cb.end + cb.post_sync - cb.sync_offset );
    doc.revision++;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &doc ), MZDSK_QD_OK );
    panel_qd_maint_state_load ( &d, &doc );
    TEST_ASSERT ( !d.has_count, "count block destroyed" );
    TEST_ASSERT_EQ_INT ( panel_qd_maint_count_open ( &d, &doc ), MZDSK_QD_ERR_NO_BLOCKS );
    panel_qd_maint_copy_failure_text ( &d, PANEL_QD_MAINT_COPY_SET_COUNT, txt, sizeof ( txt ) );
    TEST_ASSERT ( strstr ( txt, "Recover" ) != NULL, "points to Recover" );
    static st_PANEL_QD_TRACK_DATA track;
    memset ( &track, 0, sizeof ( track ) );
    panel_qd_track_load ( &track, &doc );
    panel_qd_track_select ( &track, 0 );
    const char *why = panel_qd_maint_crc_reason ( &d, &track, &doc );
    TEST_ASSERT ( why && strstr ( why, "Recover" ) != NULL, "block 0 is not a count block" );
    panel_qd_track_reset ( &track );

    panel_qd_maint_reset ( &d );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


int main ( void )
{
    TEST_INIT ();
    memory_driver_init ();
    RUN_TEST ( test_qd_maint_check_keeps_dirty );
    RUN_TEST ( test_qd_maint_convert_accept_only_when_lossy );
    RUN_TEST ( test_qd_maint_convert_same_path_refused );
    RUN_TEST ( test_qd_maint_format_lists_losses );
    RUN_TEST ( test_qd_maint_check_status_warn_with_count );
    RUN_TEST ( test_qd_maint_convert_stale_revision_refused );
    RUN_TEST ( test_qd_maint_convert_target_ext );
    RUN_TEST ( test_qd_maint_convert_reopen_after_error );
    RUN_TEST ( test_qd_maint_compact_clean_in_place );
    RUN_TEST ( test_qd_maint_compact_copy_keeps_doc );
    RUN_TEST ( test_qd_maint_recover_pick_and_order );
    RUN_TEST ( test_qd_maint_recover_none_disabled );
    RUN_TEST ( test_qd_maint_compact_reason );
    RUN_TEST ( test_qd_maint_recover_lists_skipped );
    RUN_TEST ( test_qd_maint_recover_names_lost_files );
    RUN_TEST ( test_qd_maint_recover_summary_not_denying );
    RUN_TEST ( test_qd_maint_recover_summary_missing_files );
    RUN_TEST ( test_qd_maint_expert_same_path );
    RUN_TEST ( test_qd_maint_expert_set_count_report );
    TEST_SUMMARY ();
}
