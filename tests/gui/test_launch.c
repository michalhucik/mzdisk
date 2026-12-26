/**
 * @file test_launch.c
 * @brief Testy spuštění se soubory (launch): parametry, seznam cest, zpráva mezi procesy.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "test_framework.h"
#include "launch.h"

/** @brief Zkratka: rozebere pole parametrů (argv[0] doplní). */
#define PARSE( l, ... )                                                             \
    do {                                                                            \
        char *av[] = { "mzdisk", __VA_ARGS__ };                                     \
        mzdisk_launch_parse ( (int) ( sizeof ( av ) / sizeof ( av[0] ) ), av, l );  \
    } while ( 0 )


/** @brief Soubory se berou v pořadí, volby ostatních modulů i s hodnotou se přeskočí. */
static int test_launch_files_and_options ( void )
{
    st_MZDISK_LAUNCH l;
    PARSE ( &l, "a.dsk", "--ui-dpi-scale", "1.5", "--console", "disk č. 2.qdf", "--video-driver", "x11", "c.mzq" );
    TEST_ASSERT_EQ_INT ( l.files.count, 3 );
    TEST_ASSERT_EQ_STR ( l.files.items[0], "a.dsk" );
    TEST_ASSERT_EQ_STR ( l.files.items[1], "disk č. 2.qdf" );
    TEST_ASSERT_EQ_STR ( l.files.items[2], "c.mzq" );
    TEST_ASSERT ( !l.new_process, "shared process by default" );
    TEST_ASSERT_NULL ( l.unknown );
    mzdisk_paths_clear ( &l.files );
    TEST_ASSERT_EQ_INT ( l.files.count, 0 );
    return 0;
}


/** @brief --new-process platí kdekoli, "--" ukončí volby, neznámá volba se ohlásí a soubory zůstanou. */
static int test_launch_new_process_and_unknown ( void )
{
    st_MZDISK_LAUNCH l;
    PARSE ( &l, "a.dsk", "--new-process", "--bogus", "--other", "--", "--new-process", "-b.dsk" );
    TEST_ASSERT ( l.new_process, "separate process" );
    TEST_ASSERT_NOT_NULL ( l.unknown );
    TEST_ASSERT_EQ_STR ( l.unknown, "--bogus" );
    TEST_ASSERT_EQ_INT ( l.files.count, 3 );
    TEST_ASSERT_EQ_STR ( l.files.items[1], "--new-process" );
    TEST_ASSERT_EQ_STR ( l.files.items[2], "-b.dsk" );
    mzdisk_paths_clear ( &l.files );

    char *only[] = { "mzdisk" };
    mzdisk_launch_parse ( 1, only, &l );
    TEST_ASSERT ( l.files.count == 0 && !l.new_process && !l.unknown, "no parameters" );
    return 0;
}


/** @brief Volby režimu snímků: s hodnotou i bez ní, soubor za nimi se nesplete s hodnotou. */
static int test_launch_shot_options ( void )
{
    st_MZDISK_LAUNCH l;
    PARSE ( &l, "--shot-open", "x.dsk", "--shot-dirty", "y.dsk", "--shot-busy", "--shot-out", "o.png", "--shot-tab" );
    TEST_ASSERT_EQ_INT ( l.files.count, 1 );
    TEST_ASSERT_EQ_STR ( l.files.items[0], "y.dsk" );
    TEST_ASSERT_NULL ( l.unknown );
    mzdisk_paths_clear ( &l.files );
    return 0;
}


/** @brief Seznam je fronta: prázdnou cestu nepřijme, cestu delší než výstup vyjme jako "". */
static int test_launch_paths_queue ( void )
{
    st_MZDISK_PATHS p = { 0 };
    char out[6];
    TEST_ASSERT ( !mzdisk_paths_pop ( &p, out, sizeof ( out ) ), "empty" );
    TEST_ASSERT ( !mzdisk_paths_add ( &p, "" ) && !mzdisk_paths_add ( &p, NULL ), "nothing to add" );
    TEST_ASSERT ( mzdisk_paths_add ( &p, "first" ) && mzdisk_paths_add ( &p, "second" ) && mzdisk_paths_add ( &p, "3" ), "add" );
    TEST_ASSERT ( mzdisk_paths_pop ( &p, out, sizeof ( out ) ), "pop 1" );
    TEST_ASSERT_EQ_STR ( out, "first" );
    TEST_ASSERT ( mzdisk_paths_pop ( &p, out, sizeof ( out ) ), "pop 2" );
    TEST_ASSERT_EQ_STR ( out, "" );
    TEST_ASSERT ( mzdisk_paths_pop ( &p, out, sizeof ( out ) ), "pop 3" );
    TEST_ASSERT_EQ_STR ( out, "3" );
    TEST_ASSERT_EQ_INT ( p.count, 0 );
    mzdisk_paths_clear ( &p );
    return 0;
}


/** @brief Zpráva nese cesty beze změny, prázdná znamená nové okno, cizí a useknutá data se odmítnou. */
static int test_launch_message ( void )
{
    st_MZDISK_PATHS in = { 0 }, out = { 0 };
    size_t size = 0;
    char *m = mzdisk_launch_pack ( &in, &size );
    TEST_ASSERT_NOT_NULL ( m );
    TEST_ASSERT_EQ_INT ( mzdisk_launch_unpack ( m, size, &out ), 0 );
    free ( m );

    TEST_ASSERT ( mzdisk_paths_add ( &in, "C:\\Diskety\\žluťoučký kůň.dsk" ) && mzdisk_paths_add ( &in, "/tmp/b.mzq" ), "add" );
    m = mzdisk_launch_pack ( &in, &size );
    TEST_ASSERT_NOT_NULL ( m );
    TEST_ASSERT_EQ_INT ( mzdisk_launch_unpack ( m, size, &out ), 2 );
    TEST_ASSERT_EQ_STR ( out.items[0], in.items[0] );
    TEST_ASSERT_EQ_STR ( out.items[1], in.items[1] );

    TEST_ASSERT_EQ_INT ( mzdisk_launch_unpack ( m, size - 1, &out ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_launch_unpack ( m, 4, &out ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_launch_unpack ( NULL, 0, &out ), -1 );
    m[0] = 'X';
    TEST_ASSERT_EQ_INT ( mzdisk_launch_unpack ( m, size, &out ), -1 );
    TEST_ASSERT_EQ_INT ( out.count, 2 );
    free ( m );
    mzdisk_paths_clear ( &in );
    mzdisk_paths_clear ( &out );
    return 0;
}


/** @brief Druh souboru podle přípony bez ohledu na velikost písmen; neznámá přípona je obraz. */
static int test_launch_file_kind ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_launch_file_kind ( "a/GAME.MZF" ), MZDISK_FILE_MZF );
    TEST_ASSERT_EQ_INT ( mzdisk_launch_file_kind ( "x.m12" ), MZDISK_FILE_MZF );
    TEST_ASSERT_EQ_INT ( mzdisk_launch_file_kind ( "x.dsk" ), MZDISK_FILE_IMAGE );
    TEST_ASSERT_EQ_INT ( mzdisk_launch_file_kind ( "mzf" ), MZDISK_FILE_IMAGE );
    TEST_ASSERT_EQ_INT ( mzdisk_launch_file_kind ( "x.mzf.dsk" ), MZDISK_FILE_IMAGE );
    TEST_ASSERT_EQ_INT ( mzdisk_launch_file_kind ( NULL ), MZDISK_FILE_IMAGE );
    return 0;
}


/** @brief Relativní cesta (i s diakritikou) se doplní pracovním adresářem, absolutní zůstane. */
static int test_launch_make_absolute ( void )
{
    st_MZDISK_PATHS p = { 0 };
#ifdef _WIN32
    const char *abs = "C:\\disky\\a.dsk";
#else
    const char *abs = "/disky/a.dsk";
#endif
    TEST_ASSERT ( mzdisk_paths_add ( &p, "čtverák.dsk" ) && mzdisk_paths_add ( &p, abs ), "add" );
    TEST_ASSERT ( mzdisk_launch_make_absolute ( &p ), "all absolute" );
    const size_t n = strlen ( p.items[0] ), tail = strlen ( "čtverák.dsk" );
    TEST_ASSERT ( n > tail + 1, "longer" );
    TEST_ASSERT_EQ_STR ( p.items[0] + n - tail, "čtverák.dsk" );
#ifdef _WIN32
    TEST_ASSERT ( p.items[0][1] == ':', "drive" );
#else
    TEST_ASSERT ( p.items[0][0] == '/', "root" );
#endif
    TEST_ASSERT_EQ_STR ( p.items[1], abs );
    mzdisk_paths_clear ( &p );
    return 0;
}


/** @brief Zkratka: převede text puštění a porovná výsledek (NULL = text se odmítne a výstup je ""). */
#define DROP_TEXT( text, expect )                                                               \
    do {                                                                                        \
        char out_[256] = "x";                                                                   \
        const bool ok_ = mzdisk_launch_drop_text_path ( text, out_, sizeof ( out_ ) );          \
        if ( expect ) {                                                                         \
            TEST_ASSERT ( ok_, "accepted: " text );                                             \
            TEST_ASSERT_EQ_STR ( out_, (const char *) ( expect ) );                             \
        } else {                                                                                \
            TEST_ASSERT ( !ok_, "refused: " text );                                             \
            TEST_ASSERT_EQ_STR ( out_, "" );                                                    \
        }                                                                                       \
    } while ( 0 )


/** @brief Text puštěný ze Souborů pod X11: obyčejná cesta a URI file: (bug 2026-12-18-002). */
static int test_launch_drop_text_path ( void )
{
#ifndef _WIN32
    /* GTK 4 posílá text/plain s cestou, mezera a diakritika beze změny */
    DROP_TEXT ( "/home/u/Disky/můj disk.dsk", "/home/u/Disky/můj disk.dsk" );
    DROP_TEXT ( "  /a/b.mzf\r\n", "/a/b.mzf" );
    /* URI: %XX v UTF-8, localhost a krátký tvar file:/ */
    DROP_TEXT ( "file:///home/u/m%C5%AFj%20disk.dsk", "/home/u/můj disk.dsk" );
    DROP_TEXT ( "FILE://LocalHost/x/y.qdf", "/x/y.qdf" );
    DROP_TEXT ( "file:/x/%2fy", "/x//y" );
#else
    DROP_TEXT ( "C:\\Disky\\můj disk.dsk", "C:\\Disky\\můj disk.dsk" );
    DROP_TEXT ( "\\\\server\\share\\a.dsk", "\\\\server\\share\\a.dsk" );
    DROP_TEXT ( "file:///C:/Disky/m%C5%AFj%20disk.dsk", "C:/Disky/můj disk.dsk" );
#endif
    /* cizí stroj, jiné schéma, relativní cesta, prázdný text */
    DROP_TEXT ( "file://server/x/y.dsk", NULL );
    DROP_TEXT ( "file://localhostx/y.dsk", NULL );
    DROP_TEXT ( "file://", NULL );
    DROP_TEXT ( "file:x.dsk", NULL );
    DROP_TEXT ( "http://example.org/a.dsk", NULL );
    DROP_TEXT ( "disk.dsk", NULL );
    DROP_TEXT ( "Disky/disk.dsk", NULL );
    DROP_TEXT ( "   ", NULL );
    DROP_TEXT ( "", NULL );
    /* neplatné %, %00 a řídicí znak uvnitř */
    DROP_TEXT ( "file:///a%2", NULL );
    DROP_TEXT ( "file:///a%zz", NULL );
    DROP_TEXT ( "file:///a%00b", NULL );
    DROP_TEXT ( "/a\tb", NULL );
    TEST_ASSERT ( !mzdisk_launch_drop_text_path ( NULL, (char[4]) { 'x' }, 4 ), "NULL" );

    /* nevejde se: odmítne a výstup je prázdný; cesta musí být absolutní podle systému */
#ifdef _WIN32
    const char *fits = "C:/ab", *too_long = "C:/abc";
#else
    const char *fits = "/abcd", *too_long = "/abcde";
#endif
    char small[6] = "x";
    TEST_ASSERT ( !mzdisk_launch_drop_text_path ( too_long, small, sizeof ( small ) ), "too long" );
    TEST_ASSERT_EQ_STR ( small, "" );
    TEST_ASSERT ( mzdisk_launch_drop_text_path ( fits, small, sizeof ( small ) ), "fits" );
    TEST_ASSERT_EQ_STR ( small, fits );
    return 0;
}


/** @brief Puštění bez polohy (most GNOME z Waylandu) bere poslední polohu tahu v témž okně (bug 2026-12-18-002). */
static int test_launch_drop_use_last_pos ( void )
{
    TEST_ASSERT ( mzdisk_launch_drop_use_last_pos ( 5, 0.0f, 0.0f, 5 ), "same window, no position" );
    TEST_ASSERT ( !mzdisk_launch_drop_use_last_pos ( 5, 0.0f, 0.0f, 0 ), "no last position" );
    TEST_ASSERT ( !mzdisk_launch_drop_use_last_pos ( 5, 0.0f, 0.0f, 6 ), "other window" );
    TEST_ASSERT ( !mzdisk_launch_drop_use_last_pos ( 5, 10.0f, 0.0f, 5 ), "own position x" );
    TEST_ASSERT ( !mzdisk_launch_drop_use_last_pos ( 5, 0.0f, 7.0f, 5 ), "own position y" );
    return 0;
}


/** @brief --version platí jen jako jediný parametr, jinak se program spustí normálně. */
static int test_launch_wants_version ( void )
{
    char *ver[] = { "mzdisk", "--version" };
    char *none[] = { "mzdisk" };
    char *more[] = { "mzdisk", "--version", "a.dsk" };
    char *file[] = { "mzdisk", "--version.dsk" };
    char *upper[] = { "mzdisk", "--Version" };
    TEST_ASSERT ( mzdisk_launch_wants_version ( 2, ver ), "only --version" );
    TEST_ASSERT ( !mzdisk_launch_wants_version ( 1, none ), "no parameters" );
    TEST_ASSERT ( !mzdisk_launch_wants_version ( 3, more ), "with a file" );
    TEST_ASSERT ( !mzdisk_launch_wants_version ( 2, file ), "other word" );
    TEST_ASSERT ( !mzdisk_launch_wants_version ( 2, upper ), "case sensitive" );

    st_MZDISK_LAUNCH l;
    mzdisk_launch_parse ( 3, more, &l );
    TEST_ASSERT_NOT_NULL ( l.unknown );
    TEST_ASSERT_EQ_STR ( l.unknown, "--version" );
    TEST_ASSERT_EQ_INT ( l.files.count, 1 );
    mzdisk_paths_clear ( &l.files );
    return 0;
}


int main ( void )
{
    TEST_INIT ();
    RUN_TEST ( test_launch_files_and_options );
    RUN_TEST ( test_launch_new_process_and_unknown );
    RUN_TEST ( test_launch_shot_options );
    RUN_TEST ( test_launch_paths_queue );
    RUN_TEST ( test_launch_message );
    RUN_TEST ( test_launch_file_kind );
    RUN_TEST ( test_launch_make_absolute );
    RUN_TEST ( test_launch_drop_text_path );
    RUN_TEST ( test_launch_drop_use_last_pos );
    RUN_TEST ( test_launch_wants_version );
    TEST_SUMMARY ();
}
