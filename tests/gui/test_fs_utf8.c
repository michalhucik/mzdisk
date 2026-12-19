/**
 * @file test_fs_utf8.c
 * @brief Testy modulu fs_utf8 (souborové operace nad cestami v UTF-8).
 *
 * Ověřuje spojování a textové porovnání cest, zakládání adresářů s diakritikou, zápis a čtení
 * souboru, atomické přejmenování, bajtové kopírování, dočasné soubory a chování nad
 * neexistujícími cestami. Testy pracují jen v dočasném adresáři.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "test_framework.h"
#include "fs_utf8.h"

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#endif

/** @brief Smaže prázdný adresář s cestou v UTF-8 (na Windows přes _wrmdir); 0 = OK. */
static int test_rmdir_utf8 ( const char *path )
{
#ifdef _WIN32
    wchar_t w[1024];
    if ( MultiByteToWideChar ( CP_UTF8, 0, path, -1, w, 1024 ) <= 0 ) return -1;
    return _wrmdir ( w );
#else
    return rmdir ( path );
#endif
}



/** @brief Zapíše @p len bajtů do souboru přes fs_utf8; 0 = OK. */
static int write_bytes ( const char *path, const unsigned char *data, size_t len )
{
    FILE *f = mzdisk_fs_fopen ( path, "wb" );
    if ( !f ) return -1;
    size_t n = fwrite ( data, 1, len, f );
    if ( fclose ( f ) != 0 ) return -1;
    return ( n == len ) ? 0 : -1;
}


/** @brief Spojování cest: prázdný adresář, oddělovače, oříznutí. */
static int test_fs_utf8_path_join ( void )
{
    char out[64];
    TEST_ASSERT_EQ_INT ( mzdisk_fs_path_join ( "", "a", out, sizeof ( out ) ), 0 );
    TEST_ASSERT_EQ_STR ( out, "a" );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_path_join ( "C:\\x\\", "a", out, sizeof ( out ) ), 0 );
    TEST_ASSERT_EQ_STR ( out, "C:\\x\\a" );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_path_join ( "/h/x", "a", out, sizeof ( out ) ), 0 );
    TEST_ASSERT_EQ_STR ( out, "/h/x/a" );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_path_join ( "/h/x/", "a", out, sizeof ( out ) ), 0 );
    TEST_ASSERT_EQ_STR ( out, "/h/x/a" );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_path_join ( "/h/x", "a", out, 4 ), -1 );
    return 0;
}


/** @brief Adresáře i soubory s diakritikou v cestě: mkdir_p, zápis, stat, čtení. */
static int test_fs_utf8_roundtrip_nonascii ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "fsu8" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );

    char deep[512], file[600];
    snprintf ( deep, sizeof ( deep ), "%s/Jiří/ž/x", tmpdir );
    snprintf ( file, sizeof ( file ), "%s/soubor-ř.ini", deep );

    int ok = 1;
    ok &= ( mzdisk_fs_mkdir_p ( deep ) == 0 );
    ok &= mzdisk_fs_is_dir ( deep );
    ok &= !mzdisk_fs_is_file ( deep );
    ok &= ( write_bytes ( file, (const unsigned char *) "abc", 3 ) == 0 );
    long long size = -1;
    ok &= mzdisk_fs_stat ( file, NULL, NULL, &size );
    ok &= ( size == 3 );
    ok &= mzdisk_fs_is_file ( file );
    char buf[8] = { 0 };
    FILE *f = mzdisk_fs_fopen ( file, "rb" );
    if ( f ) {
        ok &= ( fread ( buf, 1, sizeof ( buf ), f ) == 3 );
        fclose ( f );
    } else {
        ok = 0;
    }
    ok &= ( memcmp ( buf, "abc", 3 ) == 0 );

    mzdisk_fs_remove ( file );
    char p[512];
    snprintf ( p, sizeof ( p ), "%s/Jiří/ž/x", tmpdir ); test_rmdir_utf8 ( p );
    snprintf ( p, sizeof ( p ), "%s/Jiří/ž", tmpdir ); test_rmdir_utf8 ( p );
    snprintf ( p, sizeof ( p ), "%s/Jiří", tmpdir ); test_rmdir_utf8 ( p );
    rmdir ( tmpdir );
    ok &= !mzdisk_fs_is_dir ( deep ) && !mzdisk_fs_is_dir ( tmpdir );
    TEST_ASSERT ( ok, "non-ASCII roundtrip" );
    return 0;
}


/** @brief rename_replace nahradí existující cíl a zdroj zmizí. */
static int test_fs_utf8_rename_replace ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "fsu8r" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/new", tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/old", tmpdir );

    int ok = 1;
    ok &= ( write_bytes ( dst, (const unsigned char *) "old", 3 ) == 0 );
    ok &= ( write_bytes ( src, (const unsigned char *) "newer", 5 ) == 0 );
    ok &= ( mzdisk_fs_rename_replace ( src, dst ) == 0 );
    long long size = -1;
    ok &= mzdisk_fs_stat ( dst, NULL, NULL, &size );
    ok &= ( size == 5 );
    ok &= !mzdisk_fs_is_file ( src );

    mzdisk_fs_remove ( dst );
    rmdir ( tmpdir );
    TEST_ASSERT ( ok, "rename_replace" );
    return 0;
}


/** @brief copy_file: bajtová shoda; chybný zdroj nezanechá cíl ani .tmp. */
static int test_fs_utf8_copy_file ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "fsu8c" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char src[512], dst[512], missing[512], tmp[600];
    snprintf ( src, sizeof ( src ), "%s/src.bin", tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/dst.bin", tmpdir );
    snprintf ( missing, sizeof ( missing ), "%s/missing.bin", tmpdir );

    unsigned char data[300];
    for ( int i = 0; i < 300; i++ ) data[i] = (unsigned char) ( i & 0xFF );

    int ok = 1;
    ok &= ( write_bytes ( src, data, sizeof ( data ) ) == 0 );
    ok &= ( mzdisk_fs_copy_file ( src, dst ) == 0 );
    unsigned char back[400];
    size_t n = 0;
    FILE *f = mzdisk_fs_fopen ( dst, "rb" );
    if ( f ) { n = fread ( back, 1, sizeof ( back ), f ); fclose ( f ); }
    ok &= ( n == sizeof ( data ) && memcmp ( back, data, sizeof ( data ) ) == 0 );

    char dst2[512];
    snprintf ( dst2, sizeof ( dst2 ), "%s/dst2.bin", tmpdir );
    ok &= ( mzdisk_fs_copy_file ( missing, dst2 ) == -1 );
    ok &= !mzdisk_fs_is_file ( dst2 );
    snprintf ( tmp, sizeof ( tmp ), "%s.tmp.%d", dst2, (int) getpid () );
    ok &= !mzdisk_fs_is_file ( tmp );

    mzdisk_fs_remove ( src );
    mzdisk_fs_remove ( dst );
    rmdir ( tmpdir );
    TEST_ASSERT ( ok, "copy_file" );
    return 0;
}


/** @brief Otisk obsahu: známé hodnoty FNV-1a 64, soubor = paměť (i s diakritikou), chybějící soubor = false. */
static int test_fs_utf8_print ( void )
{
    st_MZDISK_FS_PRINT p, q;
    mzdisk_fs_print_init ( &p );
    TEST_ASSERT ( p.size == 0 && p.hash == 0xcbf29ce484222325ULL, "empty" );
    mzdisk_fs_print_add ( &p, "a", 1 );
    TEST_ASSERT ( p.size == 1 && p.hash == 0xaf63dc4c8601ec8cULL, "\"a\"" );

    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "fsu8p" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char path[512];
    snprintf ( path, sizeof ( path ), "%s/\xc5\xbe" "abka.bin", tmpdir );
    /* délka přes hranici bloku čtení */
    static unsigned char data[40001];
    for ( size_t i = 0; i < sizeof ( data ); i++ ) data[i] = (unsigned char) ( i * 31 + 7 );
    mzdisk_fs_print_init ( &p );
    mzdisk_fs_print_add ( &p, data, 5 );
    mzdisk_fs_print_add ( &p, data + 5, sizeof ( data ) - 5 );

    int ok = ( write_bytes ( path, data, sizeof ( data ) ) == 0 );
    ok &= mzdisk_fs_print_file ( path, &q ) && mzdisk_fs_print_equal ( &p, &q );
    data[40000] ^= 1;
    ok &= ( write_bytes ( path, data, sizeof ( data ) ) == 0 );
    ok &= mzdisk_fs_print_file ( path, &q ) && !mzdisk_fs_print_equal ( &p, &q ) && q.size == p.size;
    mzdisk_fs_remove ( path );
    const st_MZDISK_FS_PRINT before = q;
    ok &= !mzdisk_fs_print_file ( path, &q ) && !mzdisk_fs_print_file ( NULL, &q );
    ok &= mzdisk_fs_print_equal ( &before, &q );
    rmdir ( tmpdir );
    TEST_ASSERT ( ok, "print of a file" );
    return 0;
}


/** @brief Neexistující cesty: stat false, remove -1, mkdir_p existujícího 0. */
static int test_fs_utf8_stat_missing ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "fsu8m" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char missing[512];
    snprintf ( missing, sizeof ( missing ), "%s/neni", tmpdir );

    int ok = 1;
    ok &= !mzdisk_fs_stat ( missing, NULL, NULL, NULL );
    ok &= ( mzdisk_fs_remove ( missing ) == -1 );
    ok &= ( mzdisk_fs_mkdir_p ( tmpdir ) == 0 );
    rmdir ( tmpdir );
    TEST_ASSERT ( ok, "missing paths" );
    return 0;
}


/** @brief Textové porovnání cest: oddělovače rovnocenné a sloučené, velikost písmen jen na Windows, NULL = různé. */
static int test_fs_utf8_paths_same ( void )
{
    TEST_ASSERT ( mzdisk_fs_paths_same ( "C:/a/b.qdf", "C:/a/b.qdf" ), "same" );
    TEST_ASSERT ( mzdisk_fs_paths_same ( "C:/a//b.qdf", "C:\\a\\b.qdf" ), "separators" );
    TEST_ASSERT ( !mzdisk_fs_paths_same ( "C:/a/b.qdf", "C:/a/b.mzq" ), "different" );
    TEST_ASSERT ( !mzdisk_fs_paths_same ( "C:/a/b", "C:/a/b/c" ), "prefix" );
    TEST_ASSERT ( !mzdisk_fs_paths_same ( NULL, "a" ), "NULL a" );
    TEST_ASSERT ( !mzdisk_fs_paths_same ( "a", NULL ), "NULL b" );
#ifdef _WIN32
    TEST_ASSERT ( mzdisk_fs_paths_same ( "C:/A/B.QDF", "c:/a/b.qdf" ), "case on Windows" );
#else
    TEST_ASSERT ( !mzdisk_fs_paths_same ( "/A/B.QDF", "/a/b.qdf" ), "case elsewhere" );
#endif
    return 0;
}


/**
 * @brief mzdisk_fs_make_temp(): dva jedinečné soubory s příponou v dočasném adresáři s diakritikou.
 *
 * Dočasný adresář se přesměruje do `<tmp>/Jiří` (Windows: TMP a TEMP přes
 * _wputenv_s(), které čte GetTempPathW(); jinde TMPDIR); vrácená cesta
 * v UTF-8 ho musí obsahovat a soubory musí existovat (review opravy bugu
 * 2026-12-15-004: getenv ( "TEMP" ) dával cestu v kódové stránce ANSI).
 * Proměnné se obnoví i při selhání.
 */
static int test_fs_utf8_make_temp ( void )
{
    char tmpdir[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmpdir, sizeof ( tmpdir ), "fsu8t" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char dir[512];
    snprintf ( dir, sizeof ( dir ), "%s/Jiří", tmpdir );
    int ok = ( mzdisk_fs_mkdir_p ( dir ) == 0 );

#ifdef _WIN32
    static const wchar_t *vars[] = { L"TMP", L"TEMP" };
    wchar_t saved[2][1024];
    bool had[2];
    wchar_t wdir[1024];
    ok &= ( MultiByteToWideChar ( CP_UTF8, 0, dir, -1, wdir, 1024 ) > 0 );
    for ( int i = 0; i < 2; i++ ) {
        const wchar_t *v = _wgetenv ( vars[i] );
        had[i] = ( v != NULL );
        swprintf ( saved[i], 1024, L"%ls", v ? v : L"" );
        (void) _wputenv_s ( vars[i], wdir );
    }
#else
    const char *old = getenv ( "TMPDIR" );
    char saved[1024];
    bool had = ( old != NULL );
    snprintf ( saved, sizeof ( saved ), "%s", old ? old : "" );
    setenv ( "TMPDIR", dir, 1 );
#endif

    char a[1024], b[1024];
    int ra = mzdisk_fs_make_temp ( "mzdisk_t_", ".mzf", a, sizeof ( a ) );
    int rb = mzdisk_fs_make_temp ( "mzdisk_t_", ".mzf", b, sizeof ( b ) );
    char tiny[8];
    int rt = mzdisk_fs_make_temp ( "mzdisk_t_", ".mzf", tiny, sizeof ( tiny ) );

#ifdef _WIN32
    for ( int i = 0; i < 2; i++ ) (void) _wputenv_s ( vars[i], had[i] ? saved[i] : L"" );
#else
    if ( had ) setenv ( "TMPDIR", saved, 1 );
    else unsetenv ( "TMPDIR" );
#endif

    ok &= ( ra == 0 ) && ( rb == 0 );
    ok &= ( strstr ( a, "Jiří" ) != NULL ) && ( strcmp ( a, b ) != 0 );
    size_t al = strlen ( a );
    ok &= ( al > 4 ) && ( strcmp ( a + al - 4, ".mzf" ) == 0 );
    ok &= mzdisk_fs_is_file ( a ) && mzdisk_fs_is_file ( b );
    ok &= ( rt == -1 ) && ( tiny[0] == '\0' );

    if ( ra == 0 ) mzdisk_fs_remove ( a );
    if ( rb == 0 ) mzdisk_fs_remove ( b );
    test_rmdir_utf8 ( dir );
    rmdir ( tmpdir );
    TEST_ASSERT ( ok, "temp files in a directory with diacritics" );
    return 0;
}


/** @brief mzdisk_fs_file_id(): stejná pro různé zápisy téže cesty; mzdisk_fs_safe_name(): zakázané znaky a konec jména. */
static int test_fs_utf8_id_and_safe_name ( void )
{
    char dir[256], a[512], b[512], same[512];
    TEST_ASSERT ( test_make_tmpdir ( dir, sizeof ( dir ), "fsid" ) != NULL, "tmpdir" );
    snprintf ( a, sizeof ( a ), "%s/Ä.bin", dir );
    snprintf ( same, sizeof ( same ), "%s/./Ä.bin", dir );
    snprintf ( b, sizeof ( b ), "%s/other.bin", dir );
    FILE *fa = mzdisk_fs_fopen ( a, "wb" );
    FILE *fb = mzdisk_fs_fopen ( b, "wb" );
    if ( fa ) fclose ( fa );
    if ( fb ) fclose ( fb );
    uint64_t ia[2] = { 1, 1 }, is[2] = { 2, 2 }, ib[2] = { 3, 3 }, none[2] = { 4, 5 };
    const bool ok = mzdisk_fs_file_id ( a, ia ) && mzdisk_fs_file_id ( same, is ) && mzdisk_fs_file_id ( b, ib );
    mzdisk_fs_remove ( a );
    mzdisk_fs_remove ( b );
    const bool missing = mzdisk_fs_file_id ( a, none );
    rmdir ( dir );
    TEST_ASSERT ( ok, "identity known" );
    TEST_ASSERT ( ia[0] == is[0] && ia[1] == is[1], "same file" );
    TEST_ASSERT ( ia[0] != ib[0] || ia[1] != ib[1], "different files" );
    TEST_ASSERT ( !missing && none[0] == 4 && none[1] == 5, "missing file keeps the output" );
    TEST_ASSERT ( !mzdisk_fs_file_id ( NULL, none ), "NULL" );

    char n1[] = "A/B\\C:D*E?F\"G<H>I|J\x01.bin";
    mzdisk_fs_safe_name ( n1, sizeof ( n1 ) );
    TEST_ASSERT_EQ_STR ( n1, "A_B_C_D_E_F_G_H_I_J_.bin" );
    char n2[] = "Ä ok. . ";
    mzdisk_fs_safe_name ( n2, sizeof ( n2 ) );
    TEST_ASSERT_EQ_STR ( n2, "Ä ok" );
    char n3[] = " ..";
    mzdisk_fs_safe_name ( n3, sizeof ( n3 ) );
    TEST_ASSERT_EQ_STR ( n3, "" );
    mzdisk_fs_safe_name ( NULL, 0 );

    /* zařízení Windows: zápis do NUL by data zahodil a ohlásil úspěch */
    static const char *const dev[][2] = { { "NUL", "_NUL" }, { "nul", "_nul" }, { "CON.mzf", "_CON.mzf" },
        { "AUX .TXT", "_AUX .TXT" }, { "COM1.mzf", "_COM1.mzf" }, { "LPT9", "_LPT9" }, { "COM0", "COM0" },
        { "NULL", "NULL" }, { "CONS.COM", "CONS.COM" }, { "A.NUL", "A.NUL" } };
    for ( size_t i = 0; i < sizeof ( dev ) / sizeof ( dev[0] ); i++ ) {
        char name[32];
        snprintf ( name, sizeof ( name ), "%s", dev[i][0] );
        mzdisk_fs_safe_name ( name, sizeof ( name ) );
        TEST_ASSERT_EQ_STR ( name, dev[i][1] );
    }
    char full[4] = "PRN";
    mzdisk_fs_safe_name ( full, sizeof ( full ) );
    TEST_ASSERT_EQ_STR ( full, "_RN" );
    return 0;
}


/** @brief mzdisk_fs_close_written(): úspěšný zápis 0, dřívější chyba zápisu -1, i když samotné fclose() uspěje. */
static int test_fs_utf8_close_written ( void )
{
    char dir[512], path[640];
    TEST_ASSERT ( test_make_tmpdir ( dir, sizeof ( dir ), "fs_close" ), "temporary directory" );
    snprintf ( path, sizeof ( path ), "%s/a.ini", dir );
    FILE *f = mzdisk_fs_fopen ( path, "w" );
    TEST_ASSERT ( f != NULL, "open for writing" );
    fprintf ( f, "x=1\n" );
    const int good = mzdisk_fs_close_written ( f );
    /* zápis do souboru otevřeného jen pro čtení nastaví ferror(), zavření pak uspěje */
    f = mzdisk_fs_fopen ( path, "r" );
    TEST_ASSERT ( f != NULL, "open for reading" );
    fprintf ( f, "x=2\n" );
    const bool flagged = ferror ( f ) != 0;
    const int bad = mzdisk_fs_close_written ( f );
    mzdisk_fs_remove ( path );
    test_rmdir_utf8 ( dir );
    TEST_ASSERT_EQ_INT ( good, 0 );
    TEST_ASSERT ( flagged, "the failed write sets the error flag" );
    TEST_ASSERT_EQ_INT ( bad, -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_fs_close_written ( NULL ), -1 );
    return 0;
}


int main ( void )
{
    TEST_INIT();
    RUN_TEST ( test_fs_utf8_path_join );
    RUN_TEST ( test_fs_utf8_roundtrip_nonascii );
    RUN_TEST ( test_fs_utf8_rename_replace );
    RUN_TEST ( test_fs_utf8_copy_file );
    RUN_TEST ( test_fs_utf8_close_written );
    RUN_TEST ( test_fs_utf8_print );
    RUN_TEST ( test_fs_utf8_stat_missing );
    RUN_TEST ( test_fs_utf8_paths_same );
    RUN_TEST ( test_fs_utf8_make_temp );
    RUN_TEST ( test_fs_utf8_id_and_safe_name );
    TEST_SUMMARY();
}
