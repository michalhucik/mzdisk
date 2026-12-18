/**
 * @file test_dialogs.c
 * @brief Testy logiky sdílené vrstvy dialogů mzdisk GUI (dialogs.c).
 *
 * Testuje tabulku důvodů chyb pro kódy en_MZDSK_RES (shoda s
 * mzdsk_get_error()), naplnění a vyčištění stavu chybového modálu
 * (st_MZDISK_ERROR_DIALOG) a převod volby dotazu na existující soubor
 * (en_MZDISK_DLG_DUP) na režim en_MZDSK_EXPORT_DUP_MODE a větu Rename
 * tohoto dotazu (mzdisk_dlg_rename_note()) a výběr věty modálu Open failed
 * (mzdisk_dlg_open_failure_note()). Bez ImGui.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test_framework.h"
#include "dialogs.h"


/**
 * @brief Tabulka důvodů odpovídá textům mzdsk_get_error() a mimo rozsah
 *        vrací "Unknown error".
 */
static int test_dlg_res_reason_table ( void )
{
    for ( int r = MZDSK_RES_WRITE_PROTECTED; r <= MZDSK_RES_UNKNOWN_ERROR; r++ ) {
        const char *reason = mzdisk_dlg_res_reason ( (en_MZDSK_RES) r );
        TEST_ASSERT_NOT_NULL ( reason );
        TEST_ASSERT_EQ_STR ( reason, mzdsk_get_error ( (en_MZDSK_RES) r ) );
    }
    TEST_ASSERT_EQ_STR ( mzdisk_dlg_res_reason ( (en_MZDSK_RES) 99 ), "Unknown error" );
    TEST_ASSERT_EQ_STR ( mzdisk_dlg_res_reason ( (en_MZDSK_RES) -3 ), "Unknown error" );
    return 0;
}


/** @brief GUI kopie důvodů chyb Quick Disku (N_()) se shoduje s knihovnou mzdsk_qd_res_string(). */
static int test_dlg_qd_res_reason_table ( void )
{
    for ( int r = MZDSK_QD_OK; r <= MZDSK_QD_ERR_UNSUPPORTED + 1; r++ ) {
        TEST_ASSERT_EQ_STR ( mzdisk_dlg_qd_res_reason ( (en_MZDSK_QD_RES) r ),
                             mzdsk_qd_res_string ( (en_MZDSK_QD_RES) r ) );
    }
    TEST_ASSERT_EQ_STR ( mzdisk_dlg_qd_res_reason ( (en_MZDSK_QD_RES) -1 ), "Unknown error" );
    return 0;
}


/** @brief Setter chybového modálu s důvodem jako msgid: důvod se uloží jako ukazatel, text zůstane prázdný. */
static int test_dlg_error_set_reason ( void )
{
    st_MZDISK_ERROR_DIALOG e;
    memset ( &e, 0, sizeof ( e ) );
    mzdisk_dlg_error_set_reason ( &e, "Open failed", "/x/a.mzq", "Not a Quick Disk image", "Note" );
    TEST_ASSERT ( e.open, "open" );
    TEST_ASSERT_EQ_STR ( e.reason_msgid, "Not a Quick Disk image" );
    TEST_ASSERT_EQ_STR ( e.reason_text, "" );
    TEST_ASSERT_EQ_STR ( e.file, "/x/a.mzq" );
    TEST_ASSERT_EQ_STR ( e.note_msgid, "Note" );
    return 0;
}


/**
 * @brief Věta modálu Open failed: čitelný soubor s chybou DSK nebo formátu
 *        dostane větu o poškozeném kontejneru, jinak větu o existenci souboru (D6).
 */
static int test_dlg_open_failure_note ( void )
{
    static const char DAMAGED[] = "The DSK container may be damaged. Check it with mzdsk-dsk check "
                                  "and repair it with mzdsk-dsk repair.";
    static const char EXISTS[] = "Check that the file exists and is a valid DSK image.";

    TEST_ASSERT_EQ_STR ( mzdisk_dlg_open_failure_note ( MZDSK_RES_DSK_ERROR, true ), DAMAGED );
    TEST_ASSERT_EQ_STR ( mzdisk_dlg_open_failure_note ( MZDSK_RES_FORMAT_ERROR, true ), DAMAGED );
    TEST_ASSERT_EQ_STR ( mzdisk_dlg_open_failure_note ( MZDSK_RES_DSK_ERROR, false ), EXISTS );
    TEST_ASSERT_EQ_STR ( mzdisk_dlg_open_failure_note ( MZDSK_RES_FORMAT_ERROR, false ), EXISTS );
    TEST_ASSERT_EQ_STR ( mzdisk_dlg_open_failure_note ( MZDSK_RES_FILE_NOT_FOUND, true ), EXISTS );
    TEST_ASSERT_EQ_STR ( mzdisk_dlg_open_failure_note ( MZDSK_RES_UNKNOWN_ERROR, true ), EXISTS );
    return 0;
}


/** @brief set_res otevře modál, uloží soubor a msgid důvodu, volný text vynuluje. */
static int test_dlg_error_set_res ( void )
{
    st_MZDISK_ERROR_DIALOG e;
    memset ( &e, 0, sizeof ( e ) );
    /* předchozí volný text musí set_res smazat */
    snprintf ( e.reason_text, sizeof ( e.reason_text ), "%s", "stale" );

    mzdisk_dlg_error_set_res ( &e, "Save failed", "C:/a.dsk", MZDSK_RES_WRITE_PROTECTED,
                               "The disk stays open with unsaved changes." );

    TEST_ASSERT ( e.open, "dialog must be open" );
    TEST_ASSERT_EQ_STR ( e.title_msgid, "Save failed" );
    TEST_ASSERT_EQ_STR ( e.note_msgid, "The disk stays open with unsaved changes." );
    TEST_ASSERT_EQ_STR ( e.file, "C:/a.dsk" );
    TEST_ASSERT_NOT_NULL ( e.reason_msgid );
    TEST_ASSERT_EQ_STR ( e.reason_msgid, "Write protected" );
    TEST_ASSERT_EQ_INT ( e.reason_text[0], '\0' );
    return 0;
}


/** @brief set_text ořízne dlouhý důvod na buffer, msgid důvodu je NULL, NULL soubor = "". */
static int test_dlg_error_set_text_truncates ( void )
{
    static char longtxt[3001];
    memset ( longtxt, 'x', 3000 );
    longtxt[3000] = '\0';

    st_MZDISK_ERROR_DIALOG e;
    memset ( &e, 0, sizeof ( e ) );
    snprintf ( e.file, sizeof ( e.file ), "%s", "stale.dsk" );

    mzdisk_dlg_error_set_text ( &e, "Drag and drop failed", NULL, longtxt, NULL );

    TEST_ASSERT ( e.open, "dialog must be open" );
    TEST_ASSERT_EQ_STR ( e.title_msgid, "Drag and drop failed" );
    TEST_ASSERT_NULL ( e.note_msgid );
    TEST_ASSERT_NULL ( e.reason_msgid );
    TEST_ASSERT_EQ_INT ( (int) strlen ( e.reason_text ), MZDISK_DLG_REASON_MAX - 1 );
    TEST_ASSERT_EQ_INT ( e.file[0], '\0' );
    return 0;
}


/** @brief clear zavře modál a vynuluje texty i ukazatele. */
static int test_dlg_error_clear ( void )
{
    st_MZDISK_ERROR_DIALOG e;
    memset ( &e, 0, sizeof ( e ) );
    mzdisk_dlg_error_set_text ( &e, "Open failed", "C:/b.dsk", "Some reason", "Note" );
    TEST_ASSERT ( e.open, "dialog must be open before clear" );

    mzdisk_dlg_error_clear ( &e );

    TEST_ASSERT ( !e.open, "dialog must be closed" );
    TEST_ASSERT_EQ_INT ( e.file[0], '\0' );
    TEST_ASSERT_EQ_INT ( e.reason_text[0], '\0' );
    TEST_ASSERT_NULL ( e.title_msgid );
    TEST_ASSERT_NULL ( e.note_msgid );
    TEST_ASSERT_NULL ( e.reason_msgid );
    return 0;
}


/** @brief Novější chyba přepíše otevřenou (nejvýš jeden chybový modál na session). */
static int test_dlg_error_newer_overwrites ( void )
{
    st_MZDISK_ERROR_DIALOG e;
    memset ( &e, 0, sizeof ( e ) );
    mzdisk_dlg_error_set_text ( &e, "Open failed", "C:/old.dsk", "Old reason", "Old note" );
    mzdisk_dlg_error_set_res ( &e, "Save failed", NULL, MZDSK_RES_DISK_FULL, NULL );

    TEST_ASSERT ( e.open, "dialog must stay open" );
    TEST_ASSERT_EQ_STR ( e.title_msgid, "Save failed" );
    TEST_ASSERT_NULL ( e.note_msgid );
    TEST_ASSERT_EQ_STR ( e.reason_msgid, "Disc full (size)" );
    TEST_ASSERT_EQ_INT ( e.reason_text[0], '\0' );
    TEST_ASSERT_EQ_INT ( e.file[0], '\0' );
    return 0;
}


/** @brief Volba dotazu na existující soubor -> režim duplicit, Cancel a čekání -> -1. */
static int test_dlg_dup_to_mode ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_dlg_dup_to_mode ( MZDISK_DLG_DUP_SKIP ), MZDSK_EXPORT_DUP_SKIP );
    TEST_ASSERT_EQ_INT ( mzdisk_dlg_dup_to_mode ( MZDISK_DLG_DUP_RENAME ), MZDSK_EXPORT_DUP_RENAME );
    TEST_ASSERT_EQ_INT ( mzdisk_dlg_dup_to_mode ( MZDISK_DLG_DUP_OVERWRITE ), MZDSK_EXPORT_DUP_OVERWRITE );
    TEST_ASSERT_EQ_INT ( mzdisk_dlg_dup_to_mode ( MZDISK_DLG_DUP_CANCEL ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_dlg_dup_to_mode ( MZDISK_DLG_DUP_PENDING ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_dlg_dup_to_mode ( 42 ), -1 );
    return 0;
}


/**
 * @brief Věta Rename v dotazu "soubor existuje": jméno kandidáta bez adresáře,
 *        bez kandidáta obecná věta s ~N, malý buffer se ořízne a ukončí.
 */
static int test_dlg_rename_note ( void )
{
    char out[128];
    mzdisk_dlg_rename_note ( "C:/export/dir.v1/KEYB~2.COM", out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "Rename keeps both files: the new one is saved as KEYB~2.COM." );
    mzdisk_dlg_rename_note ( "C:\\export\\CMT~3", out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "Rename keeps both files: the new one is saved as CMT~3." );
    mzdisk_dlg_rename_note ( "TIME~2.COM", out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "Rename keeps both files: the new one is saved as TIME~2.COM." );
    mzdisk_dlg_rename_note ( "", out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "Rename keeps both files: the new one gets a ~N suffix." );
    mzdisk_dlg_rename_note ( NULL, out, (int) sizeof ( out ) );
    TEST_ASSERT_EQ_STR ( out, "Rename keeps both files: the new one gets a ~N suffix." );
    char small[8];
    mzdisk_dlg_rename_note ( "KEYB~2.COM", small, (int) sizeof ( small ) );
    TEST_ASSERT_EQ_INT ( (int) strlen ( small ), 7 );
    mzdisk_dlg_rename_note ( "KEYB~2.COM", NULL, 16 );
    out[0] = 'x';
    mzdisk_dlg_rename_note ( "KEYB~2.COM", out, 0 );
    TEST_ASSERT ( out[0] == 'x', "out_size 0 nic nezapíše" );
    return 0;
}


/**
 * @brief Sbírání řádků chyb nepřeteče buffer: délka se zastaví na size - 1,
 *        bajty za bufferem zůstanou netknuté a další volání nic nezapíší.
 */
static int test_dlg_append_line_overflow ( void )
{
    struct {
        char buf[64];
        char guard[16];
    } s;
    memset ( s.guard, 0x5A, sizeof ( s.guard ) );
    s.buf[0] = '\0';
    int len = 0;

    /* 20 řádků po 24 B = 480 B do bufferu 64 B (vzor Put na plný disk) */
    bool all_fit = true;
    for ( int i = 0; i < 20; i++ ) {
        if ( !mzdisk_dlg_append_line ( s.buf, sizeof ( s.buf ), &len, "%s: %s\n",
                                       "FILE.COM", "Disk is full!" ) ) {
            all_fit = false;
        }
        TEST_ASSERT ( len >= 0 && len <= (int) sizeof ( s.buf ) - 1, "length within buffer" );
        TEST_ASSERT_EQ_INT ( (int) strlen ( s.buf ), len );
    }
    TEST_ASSERT ( !all_fit, "overflow reported" );
    TEST_ASSERT_EQ_INT ( len, (int) sizeof ( s.buf ) - 1 );
    for ( size_t i = 0; i < sizeof ( s.guard ); i++ ) {
        TEST_ASSERT ( s.guard[i] == 0x5A, "guard bytes untouched" );
    }

    /* řádky, které se vešly celé, zůstanou celé */
    TEST_ASSERT ( strncmp ( s.buf, "FILE.COM: Disk is full!\nFILE.COM: Disk is full!\n", 48 ) == 0,
                  "whole lines kept" );

    /* NULL a nulová velikost nic nezapíší */
    int zero = 0;
    TEST_ASSERT ( !mzdisk_dlg_append_line ( NULL, 16, &zero, "%s", "x" ), "NULL buffer" );
    TEST_ASSERT_EQ_INT ( zero, 0 );
    TEST_ASSERT ( !mzdisk_dlg_append_line ( s.buf, 0, &zero, "%s", "x" ), "zero size" );
    TEST_ASSERT_EQ_INT ( zero, 0 );
    return 0;
}


/** @brief Ořez řádku chyby nerozdělí vícebajtový znak UTF-8 (uk text). */
static int test_dlg_append_line_utf8_cut ( void )
{
    char buf[8];
    buf[0] = '\0';
    int len = 0;
    /* "ab" + 3x U+0416 (2 B) = 8 B; do 7 B se vejde "ab" + 2 znaky (6 B) */
    TEST_ASSERT ( !mzdisk_dlg_append_line ( buf, sizeof ( buf ), &len, "%s",
                                            "ab\xD0\x96\xD0\x96\xD0\x96" ), "truncated" );
    TEST_ASSERT_EQ_INT ( len, 6 );
    TEST_ASSERT_EQ_STR ( buf, "ab\xD0\x96\xD0\x96" );

    /* samotné měření délky: neúplná 3bajtová sekvence na konci se uřízne */
    TEST_ASSERT_EQ_INT ( (int) mzdisk_dlg_utf8_cut_len ( "a\xE2\x82", 3 ), 1 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_dlg_utf8_cut_len ( "a\xE2\x82\xAC", 4 ), 4 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_dlg_utf8_cut_len ( "abc", 3 ), 3 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_dlg_utf8_cut_len ( "\xD0", 1 ), 0 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_dlg_utf8_cut_len ( NULL, 5 ), 0 );
    return 0;
}


/**
 * @brief mzdisk_dlg_append_file_error(): řádek "kdo: důvod" pro chyby hromadných operací.
 *
 * Oddělovací tvar (trailing false) dá řádky oddělené '\n' bez koncového,
 * tvar Delete (trailing true) ukončí '\n' každý řádek. Důvod je text
 * mzdisk_dlg_res_reason() (v testech bez katalogu nepřeložený). Ořez
 * při plném bufferu, NULL a nulová velikost bez efektu.
 */
static int test_dlg_append_file_error ( void )
{
    const char *locked = mzdisk_dlg_res_reason ( MZDSK_RES_FILE_LOCKED );
    const char *nf = mzdisk_dlg_res_reason ( MZDSK_RES_FILE_NOT_FOUND );
    char want[256];
    char buf[256];

    buf[0] = '\0';
    TEST_ASSERT ( mzdisk_dlg_append_file_error ( buf, sizeof ( buf ), "A.COM (user 0)", MZDSK_RES_FILE_LOCKED, false ),
                  "first fits" );
    TEST_ASSERT ( mzdisk_dlg_append_file_error ( buf, sizeof ( buf ), "B", MZDSK_RES_FILE_NOT_FOUND, false ),
                  "second fits" );
    snprintf ( want, sizeof ( want ), "A.COM (user 0): %s\nB: %s", locked, nf );
    TEST_ASSERT_EQ_STR ( buf, want );

    buf[0] = '\0';
    (void) mzdisk_dlg_append_file_error ( buf, sizeof ( buf ), "X.DAT", MZDSK_RES_FILE_LOCKED, true );
    (void) mzdisk_dlg_append_file_error ( buf, sizeof ( buf ), "Y.DAT", MZDSK_RES_FILE_NOT_FOUND, true );
    snprintf ( want, sizeof ( want ), "X.DAT: %s\nY.DAT: %s\n", locked, nf );
    TEST_ASSERT_EQ_STR ( buf, want );

    /* plný buffer: ořez, buffer ukončený nulou */
    char small[8];
    small[0] = '\0';
    TEST_ASSERT ( !mzdisk_dlg_append_file_error ( small, sizeof ( small ), "LONGNAME", MZDSK_RES_FILE_LOCKED, true ),
                  "truncated" );
    TEST_ASSERT_EQ_INT ( (int) strlen ( small ), 7 );

    /* NULL a nulová velikost bez efektu */
    TEST_ASSERT ( !mzdisk_dlg_append_file_error ( NULL, 10, "A", MZDSK_RES_FILE_LOCKED, false ), "NULL buf" );
    small[0] = 'q';
    TEST_ASSERT ( !mzdisk_dlg_append_file_error ( small, 0, "A", MZDSK_RES_FILE_LOCKED, false ), "size 0" );
    TEST_ASSERT ( small[0] == 'q', "size 0 writes nothing" );
    buf[0] = '\0';
    TEST_ASSERT ( !mzdisk_dlg_append_file_error ( buf, sizeof ( buf ), NULL, MZDSK_RES_FILE_LOCKED, false ),
                  "NULL who" );
    TEST_ASSERT_EQ_STR ( buf, "" );
    return 0;
}


/** @brief mzdisk_dlg_save_failure_text(): bez detailu a bez kopie je jen důvod. */
static int test_dlg_save_failure_text_reason_only ( void )
{
    char buf[256];
    mzdisk_dlg_save_failure_text ( buf, sizeof ( buf ), MZDSK_RES_DSK_ERROR, NULL, NULL, true );
    TEST_ASSERT_EQ_STR ( buf, mzdisk_dlg_res_reason ( MZDSK_RES_DSK_ERROR ) );
    return 0;
}


/** @brief mzdisk_dlg_save_failure_text(): detail v závorce za důvodem, bez kopie. */
static int test_dlg_save_failure_text_detail ( void )
{
    char buf[256], exp[256];
    mzdisk_dlg_save_failure_text ( buf, sizeof ( buf ), MZDSK_RES_DSK_ERROR,
                                   "writing the image file: No space left on device", NULL, true );
    snprintf ( exp, sizeof ( exp ), "%s (writing the image file: No space left on device)",
               mzdisk_dlg_res_reason ( MZDSK_RES_DSK_ERROR ) );
    TEST_ASSERT_EQ_STR ( buf, exp );
    return 0;
}


/** @brief mzdisk_dlg_save_failure_text(): cesta kopie bez detailu přijde po prázdném řádku. */
static int test_dlg_save_failure_text_path_only ( void )
{
    char buf[256], exp[256];
    mzdisk_dlg_save_failure_text ( buf, sizeof ( buf ), MZDSK_RES_DSK_ERROR, NULL, "C:/d/x.dsk.rescue-1", true );
    snprintf ( exp, sizeof ( exp ), "%s\n\nA complete copy of the modified image was saved to:\nC:/d/x.dsk.rescue-1",
               mzdisk_dlg_res_reason ( MZDSK_RES_DSK_ERROR ) );
    TEST_ASSERT_EQ_STR ( buf, exp );
    return 0;
}


/** @brief mzdisk_dlg_save_failure_text(): detail i cesta kopie dohromady. */
static int test_dlg_save_failure_text_both ( void )
{
    char buf[256], exp[256];
    mzdisk_dlg_save_failure_text ( buf, sizeof ( buf ), MZDSK_RES_DSK_ERROR, "d", "/p/r", true );
    snprintf ( exp, sizeof ( exp ), "%s (d)\n\nA complete copy of the modified image was saved to:\n/p/r",
               mzdisk_dlg_res_reason ( MZDSK_RES_DSK_ERROR ) );
    TEST_ASSERT_EQ_STR ( buf, exp );
    return 0;
}


/**
 * @brief mzdisk_dlg_save_failure_text(): starší kopie (rescue_current false) má vlastní větu.
 *
 * Kopie z dřívějšího neúspěšného uložení neobsahuje poslední změny (bug 009,
 * selhání ve fázi RESCUE_*); text ji nesmí popsat jako kopii upraveného obrazu.
 *
 * @return 0 = test prošel, 1 = selhal.
 */
static int test_dlg_save_failure_text_older_copy ( void )
{
    char buf[256], exp[256];
    mzdisk_dlg_save_failure_text ( buf, sizeof ( buf ), MZDSK_RES_DSK_ERROR, "d", "/p/r", false );
    snprintf ( exp, sizeof ( exp ),
               "%s (d)\n\nA complete copy from an earlier failed save (without the latest changes) is at:\n/p/r",
               mzdisk_dlg_res_reason ( MZDSK_RES_DSK_ERROR ) );
    TEST_ASSERT_EQ_STR ( buf, exp );
    TEST_ASSERT ( strstr ( buf, "of the modified image" ) == NULL, "older copy is not called the modified image" );
    /* bez cesty se příznak neuplatní */
    mzdisk_dlg_save_failure_text ( buf, sizeof ( buf ), MZDSK_RES_DSK_ERROR, NULL, NULL, false );
    TEST_ASSERT_EQ_STR ( buf, mzdisk_dlg_res_reason ( MZDSK_RES_DSK_ERROR ) );
    return 0;
}


/** @brief mzdisk_dlg_save_failure_text(): ořez po celých znacích UTF-8, vždy ukončeno nulou. */
static int test_dlg_save_failure_text_truncates ( void )
{
    char buf[40];
    mzdisk_dlg_save_failure_text ( buf, sizeof ( buf ), MZDSK_RES_DSK_ERROR,
                                   "\xC4\x9B\xC4\x9B\xC4\x9B\xC4\x9B\xC4\x9B\xC4\x9B\xC4\x9B\xC4\x9B\xC4\x9B\xC4\x9B", "/p", true );
    const size_t n = strlen ( buf );
    TEST_ASSERT ( n < sizeof ( buf ), "result fits the buffer" );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_dlg_utf8_cut_len ( buf, n ), (int) n );
    mzdisk_dlg_save_failure_text ( buf, 1, MZDSK_RES_DSK_ERROR, "x", "/p", true );
    TEST_ASSERT_EQ_INT ( buf[0], '\0' );
    mzdisk_dlg_save_failure_text ( NULL, 10, MZDSK_RES_DSK_ERROR, NULL, NULL, true );
    return 0;
}


/** @brief Buffer důvodu pojme nejdelší cestu kopie (MZDISK_CONFIG_PATH_MAX) i s detailem. */
static int test_dlg_save_failure_text_long_path_fits ( void )
{
    static char path[MZDISK_CONFIG_PATH_MAX], buf[MZDISK_DLG_REASON_MAX];
    memset ( path, 'p', sizeof ( path ) - 1 );
    path[sizeof ( path ) - 1] = '\0';
    mzdisk_dlg_save_failure_text ( buf, sizeof ( buf ), MZDSK_RES_DSK_ERROR,
                                   "writing the image file: No space left on device", path, true );
    TEST_ASSERT ( strstr ( buf, path ) != NULL, "full rescue path is not cut" );
    return 0;
}


int main ( void )
{
    TEST_INIT();

    RUN_TEST ( test_dlg_res_reason_table );
    RUN_TEST ( test_dlg_qd_res_reason_table );
    RUN_TEST ( test_dlg_error_set_reason );
    RUN_TEST ( test_dlg_open_failure_note );
    RUN_TEST ( test_dlg_error_set_res );
    RUN_TEST ( test_dlg_error_set_text_truncates );
    RUN_TEST ( test_dlg_error_clear );
    RUN_TEST ( test_dlg_error_newer_overwrites );
    RUN_TEST ( test_dlg_dup_to_mode );
    RUN_TEST ( test_dlg_rename_note );
    RUN_TEST ( test_dlg_append_line_overflow );
    RUN_TEST ( test_dlg_append_line_utf8_cut );
    RUN_TEST ( test_dlg_append_file_error );
    RUN_TEST ( test_dlg_save_failure_text_reason_only );
    RUN_TEST ( test_dlg_save_failure_text_detail );
    RUN_TEST ( test_dlg_save_failure_text_path_only );
    RUN_TEST ( test_dlg_save_failure_text_both );
    RUN_TEST ( test_dlg_save_failure_text_older_copy );
    RUN_TEST ( test_dlg_save_failure_text_truncates );
    RUN_TEST ( test_dlg_save_failure_text_long_path_fits );

    TEST_SUMMARY();
}
