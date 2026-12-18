/**
 * @file test_panel_bulk_get.c
 * @brief Testy hromadného Get společného panelům adresáře (panel_bulk_get.c).
 *
 * Zdroj je náhradní adresář, jehož "soubory" jsou jednobajtové: obsah je
 * číslo řádku ('0' + index), takže je poznat, který soubor na disku v počítači
 * zůstal. Pokrývá bugy 2026-12-17-003 (cíl otevřený v okně) a 2026-12-17-006
 * (režim Ask přepisoval bez dotazu).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "test_framework.h"

#include "config.h"
#include "dialogs.h"
#include "fs_utf8.h"
#include "panels/panel_bulk_get.h"


/** @brief Počet řádků náhradního adresáře. */
#define ROWS 4

/** @brief Dočasný adresář testu. */
static char s_tmpdir[256];
/** @brief Jména cílových souborů řádků. */
static const char *s_names[ROWS];
/** @brief Cesta, kterou má otevřenou jiné okno; "" = žádná. */
static char s_open_path[512];
/** @brief Stav (velký pro zásobník). */
static st_PANEL_BULK_GET s_b;


/** @brief Náhrada mzdisk_session_check_target(): otevřený je jen s_open_path. */
static en_MZDISK_TARGET fake_check ( uint64_t session_id, const char *path )
{
    if ( session_id != 7 ) return MZDISK_TARGET_OK;
    return ( s_open_path[0] && strcmp ( path, s_open_path ) == 0 ) ? MZDISK_TARGET_OPEN_ELSEWHERE : MZDISK_TARGET_OK;
}


/** @brief Jméno řádku (panel_bulk_get_name_cb). */
static void fake_name ( void *ctx, int idx, char *out, int size )
{
    (void) ctx;
    snprintf ( out, (size_t) size, "%s", s_names[idx] );
}


/** @brief Zapíše bajt '0' + index; cíl nekontroluje, to dělá společný postup (panel_bulk_get_write_cb). */
static const char *fake_write ( void *ctx, int idx, const char *path )
{
    (void) ctx;
    FILE *f = mzdisk_fs_fopen ( path, "wb" );
    if ( !f ) return mzdisk_dlg_res_reason ( MZDSK_RES_DSK_ERROR );
    fputc ( '0' + idx, f );
    fclose ( f );
    return NULL;
}


/**
 * @brief Cesta k souboru v dočasném adresáři.
 * @param name Jméno.
 * @return Statický buffer (přepíše ho další volání).
 */
static const char *at ( const char *name )
{
    static char p[512];
    snprintf ( p, sizeof ( p ), "%s/%s", s_tmpdir, name );
    return p;
}


/**
 * @brief První bajt souboru.
 * @param name Jméno v dočasném adresáři.
 * @return Bajt, nebo '-' pro neexistující soubor.
 */
static int content ( const char *name )
{
    FILE *f = mzdisk_fs_fopen ( at ( name ), "rb" );
    if ( !f ) return '-';
    const int c = fgetc ( f );
    fclose ( f );
    return c;
}


/**
 * @brief Vytvoří soubor s obsahem 'X' (existoval před Get).
 * @param name Jméno v dočasném adresáři.
 */
static void make_old ( const char *name )
{
    FILE *f = mzdisk_fs_fopen ( at ( name ), "wb" );
    if ( f ) {
        fputc ( 'X', f );
        fclose ( f );
    }
}


/**
 * @brief Připraví prázdný adresář, řádky A až D a zdroj s vybranými řádky 0 až 2.
 * @param mode Režim existujícího souboru.
 * @return Zdroj.
 */
static st_PANEL_BULK_GET_SRC setup ( int mode )
{
    static const bool sel[ROWS] = { true, true, true, false };
    s_names[0] = "A.BIN";
    s_names[1] = "B.BIN";
    s_names[2] = "C.BIN";
    s_names[3] = "D.BIN";
    s_open_path[0] = '\0';
    (void) test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "bget" );
    const st_PANEL_BULK_GET_SRC src = { ROWS, sel, mode, fake_name, fake_write, NULL, fake_check, 7 };
    return src;
}


/** @brief Smaže soubory testu i adresář. */
static void teardown ( void )
{
    static const char *const names[] = { "A.BIN", "A~2.BIN", "A~3.BIN", "B.BIN", "B~2.BIN", "C.BIN", "a.bin",
                                         "GAME_1.BIN", "_NUL", "Ä.BIN", "ä.BIN", "ä~2.BIN" };
    for ( size_t i = 0; i < sizeof ( names ) / sizeof ( names[0] ); i++ ) (void) mzdisk_fs_remove ( at ( names[i] ) );
    rmdir ( s_tmpdir );
}


/** @brief Bez kolizí se zapíší jen vybrané soubory a Get hned skončí, i v režimu Ask. */
static int test_bulk_get_no_conflict ( void )
{
    const st_PANEL_BULK_GET_SRC src = setup ( MZDSK_EXPORT_DUP_ASK );
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "finished" );
    char out[64] = "untouched";
    TEST_ASSERT_EQ_INT ( panel_bulk_get_finish ( &s_b, "Export", out, sizeof ( out ) ), 0 );
    TEST_ASSERT_EQ_STR ( out, "untouched" );
    TEST_ASSERT_EQ_INT ( s_b.ok_count, 3 );
    TEST_ASSERT ( !s_b.active && !s_b.ask_pending, "idle" );
    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), '0' );
    TEST_ASSERT_EQ_INT ( content ( "C.BIN" ), '2' );
    TEST_ASSERT_EQ_INT ( content ( "D.BIN" ), '-' );
    teardown ();
    return 0;
}


/** @brief Ask: existující soubor se bez odpovědi nezmění; Skip, Overwrite a Rename platí pro jeden soubor (bug 2026-12-17-006). */
static int test_bulk_get_ask_each ( void )
{
    const st_PANEL_BULK_GET_SRC src = setup ( MZDSK_EXPORT_DUP_ASK );
    make_old ( "A.BIN" );
    make_old ( "B.BIN" );
    make_old ( "C.BIN" );

    TEST_ASSERT ( !panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "asks" );
    TEST_ASSERT ( s_b.active && s_b.ask_pending, "pending" );
    TEST_ASSERT_EQ_STR ( s_b.conflict_path, at ( "A.BIN" ) );
    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), 'X' );

    TEST_ASSERT ( !panel_bulk_get_answer ( &s_b, &src, MZDSK_EXPORT_DUP_SKIP, false ), "asks again" );
    TEST_ASSERT_EQ_STR ( s_b.conflict_path, at ( "B.BIN" ) );
    TEST_ASSERT ( !panel_bulk_get_answer ( &s_b, &src, MZDSK_EXPORT_DUP_RENAME, false ), "asks again" );
    TEST_ASSERT_EQ_STR ( s_b.conflict_path, at ( "C.BIN" ) );
    TEST_ASSERT ( panel_bulk_get_answer ( &s_b, &src, MZDSK_EXPORT_DUP_OVERWRITE, false ), "finished" );

    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), 'X' );
    TEST_ASSERT_EQ_INT ( content ( "B.BIN" ), 'X' );
    TEST_ASSERT_EQ_INT ( content ( "B~2.BIN" ), '1' );
    TEST_ASSERT_EQ_INT ( content ( "C.BIN" ), '2' );
    TEST_ASSERT_EQ_INT ( s_b.ok_count, 2 );
    TEST_ASSERT_EQ_INT ( s_b.failed_count, 0 );
    teardown ();
    return 0;
}


/** @brief Apply to all vyřídí i další kolize; Cancel nechá zbytek být a další odpověď nic neudělá. */
static int test_bulk_get_apply_all_and_cancel ( void )
{
    st_PANEL_BULK_GET_SRC src = setup ( MZDSK_EXPORT_DUP_ASK );
    make_old ( "A.BIN" );
    make_old ( "C.BIN" );
    TEST_ASSERT ( !panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "asks" );
    TEST_ASSERT ( panel_bulk_get_answer ( &s_b, &src, MZDSK_EXPORT_DUP_OVERWRITE, true ), "no more questions" );
    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), '0' );
    TEST_ASSERT_EQ_INT ( content ( "B.BIN" ), '1' );
    TEST_ASSERT_EQ_INT ( content ( "C.BIN" ), '2' );
    teardown ();

    src = setup ( MZDSK_EXPORT_DUP_ASK );
    make_old ( "B.BIN" );
    TEST_ASSERT ( !panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "asks" );
    TEST_ASSERT ( panel_bulk_get_answer ( &s_b, &src, -1, false ), "cancelled" );
    TEST_ASSERT ( s_b.cancelled, "cancel is known" );
    TEST_ASSERT_EQ_INT ( panel_bulk_get_finish ( &s_b, "Export", NULL, 0 ), 0 );
    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), '0' );
    TEST_ASSERT_EQ_INT ( content ( "B.BIN" ), 'X' );
    TEST_ASSERT_EQ_INT ( content ( "C.BIN" ), '-' );
    TEST_ASSERT ( !panel_bulk_get_answer ( &s_b, &src, MZDSK_EXPORT_DUP_OVERWRITE, true ), "nothing to answer" );
    TEST_ASSERT_EQ_INT ( content ( "B.BIN" ), 'X' );
    teardown ();
    return 0;
}


/** @brief Režimy bez dotazu: Overwrite přepíše, Skip nechá, Rename uloží vedle. */
static int test_bulk_get_modes ( void )
{
    st_PANEL_BULK_GET_SRC src = setup ( MZDSK_EXPORT_DUP_OVERWRITE );
    make_old ( "A.BIN" );
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "finished" );
    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), '0' );
    TEST_ASSERT_EQ_INT ( content ( "A~2.BIN" ), '-' );
    teardown ();

    src = setup ( MZDSK_EXPORT_DUP_SKIP );
    make_old ( "A.BIN" );
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "finished" );
    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), 'X' );
    TEST_ASSERT_EQ_INT ( s_b.ok_count, 2 );
    teardown ();

    src = setup ( MZDSK_EXPORT_DUP_RENAME );
    make_old ( "A.BIN" );
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "finished" );
    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), 'X' );
    TEST_ASSERT_EQ_INT ( content ( "A~2.BIN" ), '0' );
    teardown ();
    return 0;
}


/** @brief Cíl otevřený v jiném okně se nezmění ani při Overwrite, Get pokračuje a řekne to (bug 2026-12-17-003). */
static int test_bulk_get_open_target_refused ( void )
{
    const st_PANEL_BULK_GET_SRC src = setup ( MZDSK_EXPORT_DUP_OVERWRITE );
    make_old ( "B.BIN" );
    snprintf ( s_open_path, sizeof ( s_open_path ), "%s", at ( "B.BIN" ) );
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "finished" );
    char out[256] = "";
    TEST_ASSERT_EQ_INT ( panel_bulk_get_finish ( &s_b, "Export", out, sizeof ( out ) ), 1 );
    TEST_ASSERT_EQ_STR ( out, "Export: 2 OK, 1 failed:\nB.BIN: The file is open in another window.\n" );
    TEST_ASSERT_EQ_INT ( content ( "B.BIN" ), 'X' );
    TEST_ASSERT_EQ_INT ( content ( "C.BIN" ), '2' );

    /* Get jednoho souboru jde stejnou cestou */
    TEST_ASSERT_EQ_STR ( panel_bulk_get_one ( &src, 0, s_open_path ), "The file is open in another window." );
    TEST_ASSERT_EQ_INT ( content ( "B.BIN" ), 'X' );

    /* bez kontroly od rámu není co odmítnout; cizí okno smí */
    TEST_ASSERT_NULL ( panel_get_target_reason ( NULL, 7, s_open_path ) );
    TEST_ASSERT_NULL ( panel_get_target_reason ( fake_check, 8, s_open_path ) );
    teardown ();
    return 0;
}


/** @brief Dva soubory stejného jména (CP/M v různých userech): Overwrite nesmí přepsat soubor téhož Get, ani po dotazu. */
static int test_bulk_get_same_name_twice ( void )
{
    st_PANEL_BULK_GET_SRC src = setup ( MZDSK_EXPORT_DUP_OVERWRITE );
    s_names[1] = "A.BIN";
    s_names[2] = "a.bin";
    make_old ( "A.BIN" );
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "finished" );
    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), '0' );
    TEST_ASSERT_EQ_INT ( content ( "A~2.BIN" ), '1' );
    TEST_ASSERT_EQ_INT ( s_b.ok_count, 3 );
    (void) mzdisk_fs_remove ( at ( "a~3.bin" ) );
    (void) mzdisk_fs_remove ( at ( "a~2.bin" ) );
    teardown ();

    src = setup ( MZDSK_EXPORT_DUP_ASK );
    s_names[1] = "A.BIN";
    TEST_ASSERT ( !panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "asks" );
    TEST_ASSERT_EQ_INT ( s_b.conflict_idx, 1 );
    TEST_ASSERT ( panel_bulk_get_answer ( &s_b, &src, MZDSK_EXPORT_DUP_OVERWRITE, false ), "finished" );
    TEST_ASSERT_EQ_INT ( content ( "A.BIN" ), '0' );
    TEST_ASSERT_EQ_INT ( content ( "A~2.BIN" ), '1' );
    teardown ();
    return 0;
}


/**
 * @brief Jména, která počítač nezná nebo bere jako stejná: dvojtečka nesmí zapsat do skrytého proudu NTFS
 *        a "ä" nesmí přepsat "Ä" z téhož Get, ať souborový systém velikost písmen rozlišuje, nebo ne.
 */
static int test_bulk_get_host_names ( void )
{
    const st_PANEL_BULK_GET_SRC src = setup ( MZDSK_EXPORT_DUP_OVERWRITE );
    s_names[0] = "Ä.BIN";
    s_names[1] = "ä.BIN";
    s_names[2] = "GAME:1.BIN";
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, s_tmpdir ), "finished" );
    TEST_ASSERT_EQ_INT ( s_b.ok_count, 3 );
    TEST_ASSERT_EQ_INT ( content ( "Ä.BIN" ), '0' );
    const int second = content ( "ä.BIN" );
    TEST_ASSERT ( second == '1' || ( second == '0' && content ( "ä~2.BIN" ) == '1' ), "both files kept" );
    TEST_ASSERT_EQ_INT ( content ( "GAME_1.BIN" ), '2' );
    teardown ();

    const st_PANEL_BULK_GET_SRC nul = setup ( MZDSK_EXPORT_DUP_OVERWRITE );
    s_names[0] = "NUL";
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &nul, s_tmpdir ), "finished" );
    TEST_ASSERT_EQ_INT ( content ( "_NUL" ), '0' );
    teardown ();
    return 0;
}


/** @brief Složka, ze které cesta přeteče, neexistuje nebo je prázdná: každý soubor selže, nic se nezkrátí. */
static int test_bulk_get_bad_directory ( void )
{
    const st_PANEL_BULK_GET_SRC src = setup ( MZDSK_EXPORT_DUP_RENAME );
    char dir[PANEL_BULK_GET_PATH_MAX];
    memset ( dir, 'x', sizeof ( dir ) );
    dir[sizeof ( dir ) - 1] = '\0';
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, dir ), "finished" );
    TEST_ASSERT_EQ_INT ( s_b.failed_count, 3 );

    snprintf ( dir, sizeof ( dir ), "%s/missing", s_tmpdir );
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, dir ), "finished" );
    TEST_ASSERT_EQ_INT ( s_b.failed_count, 3 );
    TEST_ASSERT_EQ_INT ( s_b.ok_count, 0 );

    /* prázdná složka nesmí znamenat pracovní adresář programu (bug 2026-12-17-011) */
    TEST_ASSERT ( panel_bulk_get_start ( &s_b, &src, "" ), "finished" );
    TEST_ASSERT_EQ_INT ( s_b.failed_count, 3 );
    TEST_ASSERT_EQ_INT ( s_b.ok_count, 0 );
    teardown ();
    return 0;
}


int main ( void )
{
    TEST_INIT();
    RUN_TEST ( test_bulk_get_no_conflict );
    RUN_TEST ( test_bulk_get_ask_each );
    RUN_TEST ( test_bulk_get_apply_all_and_cancel );
    RUN_TEST ( test_bulk_get_modes );
    RUN_TEST ( test_bulk_get_open_target_refused );
    RUN_TEST ( test_bulk_get_same_name_twice );
    RUN_TEST ( test_bulk_get_host_names );
    RUN_TEST ( test_bulk_get_bad_directory );
    TEST_SUMMARY();
}
