/**
 * @file test_config_paths.c
 * @brief Testy modulu config_paths (volba adresáře nastavení, převzetí mzdisk.ini,
 *        kořen zdrojů, adresář překladů a file: URI).
 *
 * Testy pracují jen v dočasných adresářích (test_make_tmpdir) a po sobě uklidí.
 * Testy kořene zdrojů a překladů mění pracovní adresář (chdir) a po sobě ho vrací.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "test_framework.h"
#include "config.h"
#include "config_paths.h"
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


/** @brief Zapíše řetězec do souboru přes fs_utf8; 0 = OK. */
static int put_text ( const char *dir, const char *name, const char *text )
{
    char path[1024];
    if ( mzdisk_fs_path_join ( dir, name, path, sizeof ( path ) ) != 0 ) return -1;
    FILE *f = mzdisk_fs_fopen ( path, "wb" );
    if ( !f ) return -1;
    size_t len = strlen ( text );
    size_t n = fwrite ( text, 1, len, f );
    if ( fclose ( f ) != 0 ) return -1;
    return ( n == len ) ? 0 : -1;
}


/** @brief Přečte soubor do @p buf (max size-1 bajtů); vrací počet bajtů, -1 při chybě. */
static int get_text ( const char *dir, const char *name, char *buf, size_t size )
{
    char path[1024];
    if ( mzdisk_fs_path_join ( dir, name, path, sizeof ( path ) ) != 0 ) return -1;
    FILE *f = mzdisk_fs_fopen ( path, "rb" );
    if ( !f ) return -1;
    size_t n = fread ( buf, 1, size - 1, f );
    fclose ( f );
    buf[n] = '\0';
    return (int) n;
}


/** @brief Zda soubor @p dir/@p name obsahuje přesně @p expected. */
static int file_equals ( const char *dir, const char *name, const char *expected )
{
    char buf[256];
    if ( get_text ( dir, name, buf, sizeof ( buf ) ) < 0 ) return 0;
    return strcmp ( buf, expected ) == 0;
}


/** @brief Smaže soubor @p dir/@p name (chyba se ignoruje). */
static void rm_file ( const char *dir, const char *name )
{
    char path[1024];
    if ( mzdisk_fs_path_join ( dir, name, path, sizeof ( path ) ) == 0 ) mzdisk_fs_remove ( path );
}


/** @brief Vyrobí "<dir>/<name>" do @p out (velikost 1024). */
static void join_path ( const char *dir, const char *name, char *out )
{
    mzdisk_fs_path_join ( dir, name, out, 1024 );
}


/**
 * @brief Sestaví cestu "<base>/aaa.../aaa..." přesně o @p target_len znacích.
 *
 * Složky mají nejvýše 101 znaků, aby nepřekročily limit jména složky souborového systému.
 *
 * @param base       Počáteční cesta (UTF-8).
 * @param target_len Požadovaná délka výsledku (musí být větší než strlen(base) + 1).
 * @param[out] out   Výsledek; musí mít aspoň target_len + 1 bajtů.
 */
static void build_path_of_len ( const char *base, size_t target_len, char *out )
{
    size_t len = strlen ( base );
    memcpy ( out, base, len + 1 );
    while ( len < target_len ) {
        size_t rem = target_len - len;
        if ( rem == 1 ) {
            out[len++] = 'a';
        } else {
            size_t n = rem - 1;
            if ( n > 100 ) n = 100;
            out[len++] = '/';
            memset ( out + len, 'a', n );
            len += n;
        }
    }
    out[len] = '\0';
}


/** @brief ENV neexistující adresář se založí a vybere. */
static int test_paths_choose_env_creates ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpenv" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char a[1024], ab[1024], out[1024];
    join_path ( tmp, "a", a );
    join_path ( a, "b", ab );

    en_MZDISK_CFGDIR_SOURCE src = mzdisk_paths_choose_config_dir ( ab, NULL, out, sizeof ( out ) );
    int ok = ( src == MZDISK_CFGDIR_ENV ) && strcmp ( out, ab ) == 0 && mzdisk_fs_is_dir ( ab );

    test_rmdir_utf8 ( ab );
    test_rmdir_utf8 ( a );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "ENV vytvořen a vybrán" );
    return 0;
}


/** @brief Prázdné ENV se přeskočí a použije se PREF. */
static int test_paths_choose_env_empty_uses_pref ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpemp" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char out[1024];

    en_MZDISK_CFGDIR_SOURCE src = mzdisk_paths_choose_config_dir ( "", tmp, out, sizeof ( out ) );
    int ok = ( src == MZDISK_CFGDIR_PREF ) && strcmp ( out, tmp ) == 0;

    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "PREF při prázdném ENV" );
    return 0;
}


/** @brief ENV pod běžným souborem je nepoužitelné, použije se PREF. */
static int test_paths_choose_env_unusable ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpunu" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char file[1024], env[1024], pref[1024], out[1024];
    join_path ( tmp, "soubor", file );
    join_path ( file, "sub", env );
    join_path ( tmp, "p", pref );
    int ok = ( put_text ( tmp, "soubor", "x" ) == 0 );

    en_MZDISK_CFGDIR_SOURCE src = mzdisk_paths_choose_config_dir ( env, pref, out, sizeof ( out ) );
    ok &= ( src == MZDISK_CFGDIR_PREF ) && strcmp ( out, pref ) == 0;

    test_rmdir_utf8 ( pref );
    rm_file ( tmp, "soubor" );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "PREF při nepoužitelném ENV" );
    return 0;
}


/** @brief ENV delší než MZDISK_CONFIG_PATH_MAX se přeskočí, použije se PREF. */
static int test_paths_choose_env_too_long ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cplng" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char env[1101], out[1024];
    memset ( env, 'a', 1100 );
    env[1100] = '\0';

    en_MZDISK_CFGDIR_SOURCE src = mzdisk_paths_choose_config_dir ( env, tmp, out, sizeof ( out ) );
    int ok = ( src == MZDISK_CFGDIR_PREF ) && strcmp ( out, tmp ) == 0;

    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "PREF při příliš dlouhém ENV" );
    return 0;
}


/**
 * @brief Hranice délky: "<dir>/mzdisk.ini" se ještě vejde do MZDISK_CONFIG_PATH_MAX,
 *        "<dir>/mzdisk.ini.tmp.<pid>" už ne. ENV se odmítne a na disku nic nevznikne.
 */
static int test_paths_choose_env_tmp_boundary ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpbnd" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );

    /* nejdelší adresář, pro který se ještě vejde "<dir>/mzdisk.ini" + koncová nula */
    const size_t file_len = strlen ( MZDISK_CONFIG_FILENAME );
    const size_t dir_len = MZDISK_CONFIG_PATH_MAX - 1 - 1 - file_len;
    char env[MZDISK_CONFIG_PATH_MAX + 64], out[MZDISK_CONFIG_PATH_MAX + 64];
    build_path_of_len ( tmp, dir_len, env );

    int ok = ( strlen ( env ) == dir_len );
    char file[MZDISK_CONFIG_PATH_MAX + 64];
    ok &= ( mzdisk_fs_path_join ( env, MZDISK_CONFIG_FILENAME, file, sizeof ( file ) ) == 0 ) && strlen ( file ) < MZDISK_CONFIG_PATH_MAX;

    en_MZDISK_CFGDIR_SOURCE src = mzdisk_paths_choose_config_dir ( env, tmp, out, sizeof ( out ) );
    ok &= ( src == MZDISK_CFGDIR_PREF ) && strcmp ( out, tmp ) == 0;
    /* nic nevzniklo: první složka cesty (podle build_path_of_len 100 znaků) neexistuje */
    char first_comp[TEST_TMP_PATH_MAX + 128];
    size_t tl = strlen ( tmp );
    memcpy ( first_comp, tmp, tl );
    first_comp[tl] = '/';
    memset ( first_comp + tl + 1, 'a', 100 );
    first_comp[tl + 101] = '\0';
    ok &= !mzdisk_fs_is_dir ( first_comp );

    int rm = test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "ENV na hranici .tmp.<pid> odmítnut, PREF vybrán" );
    TEST_ASSERT_EQ_INT ( rm, 0 );
    return 0;
}


/** @brief PREF končí oddělovačem (jako výsledek SDL_GetPrefPath): vybere se a převzetí dopadne DONE. */
static int test_paths_pref_trailing_separator ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cptrs" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
#ifdef _WIN32
    const char *sep = "\\";
#else
    const char *sep = "/";
#endif
    char pref[1024], src[1024], out[1024];
    snprintf ( pref, sizeof ( pref ), "%s%s%s%s", tmp, sep, "pref", sep );
    join_path ( tmp, "src", src );
    int ok = mzdisk_fs_mkdir_p ( src ) == 0 && put_text ( src, MZDISK_CONFIG_FILENAME, "[settings]\n" ) == 0;

    en_MZDISK_CFGDIR_SOURCE cs = mzdisk_paths_choose_config_dir ( NULL, pref, out, sizeof ( out ) );
    ok &= ( cs == MZDISK_CFGDIR_PREF ) && strcmp ( out, pref ) == 0;

    const char *dirs[] = { src };
    int idx = -1;
    en_MZDISK_MIGRATE r = mzdisk_paths_migrate_config ( out, dirs, 1, &idx );
    ok &= ( r == MZDISK_MIGRATE_DONE ) && idx == 0;
    ok &= file_equals ( out, MZDISK_CONFIG_FILENAME, "[settings]\n" );

    rm_file ( out, MZDISK_CONFIG_FILENAME );
    rm_file ( src, MZDISK_CONFIG_FILENAME );
    char pref_noslash[1024];
    join_path ( tmp, "pref", pref_noslash );
    test_rmdir_utf8 ( pref_noslash );
    test_rmdir_utf8 ( src );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "PREF s koncovým oddělovačem, DONE" );
    return 0;
}


/** @brief Bez ENV i PREF se vrací pracovní adresář a out je prázdné. */
static int test_paths_choose_fallback_cwd ( void )
{
    char out[64] = "zbytek";
    en_MZDISK_CFGDIR_SOURCE src = mzdisk_paths_choose_config_dir ( NULL, NULL, out, sizeof ( out ) );
    TEST_ASSERT_EQ_INT ( (int) src, (int) MZDISK_CFGDIR_CWD );
    TEST_ASSERT_EQ_STR ( out, "" );
    src = mzdisk_paths_choose_config_dir ( "", "", out, sizeof ( out ) );
    TEST_ASSERT_EQ_INT ( (int) src, (int) MZDISK_CFGDIR_CWD );
    return 0;
}


/** @brief Cíl s mzdisk.ini se nepřepisuje. */
static int test_paths_migrate_not_needed ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmnn" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char dst[1024], src[1024];
    join_path ( tmp, "dst", dst );
    join_path ( tmp, "src", src );
    int ok = mzdisk_fs_mkdir_p ( dst ) == 0 && mzdisk_fs_mkdir_p ( src ) == 0;
    ok &= ( put_text ( dst, MZDISK_CONFIG_FILENAME, "X" ) == 0 ) && ( put_text ( src, MZDISK_CONFIG_FILENAME, "Y" ) == 0 );

    const char *dirs[] = { src };
    int idx = -7;
    en_MZDISK_MIGRATE r = mzdisk_paths_migrate_config ( dst, dirs, 1, &idx );
    ok &= ( r == MZDISK_MIGRATE_NOT_NEEDED ) && file_equals ( dst, MZDISK_CONFIG_FILENAME, "X" );

    rm_file ( dst, MZDISK_CONFIG_FILENAME );
    rm_file ( src, MZDISK_CONFIG_FILENAME );
    test_rmdir_utf8 ( dst );
    test_rmdir_utf8 ( src );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "NOT_NEEDED" );
    return 0;
}


/** @brief Převzetí z druhého zdroje: oba soubory bajtově shodné, zdroje nezměněné. */
static int test_paths_migrate_done_both ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmdb" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char dst[1024], s0[1024], s1[1024];
    join_path ( tmp, "dst", dst );
    join_path ( tmp, "s0", s0 );
    join_path ( tmp, "s1", s1 );
    int ok = mzdisk_fs_mkdir_p ( dst ) == 0 && mzdisk_fs_mkdir_p ( s0 ) == 0 && mzdisk_fs_mkdir_p ( s1 ) == 0;
    const char *ini = "[General]\nfoo=1\nlanguage=cs\n";
    const char *imgui = "[Window][Debug]\nPos=1,2\n";
    ok &= ( put_text ( s1, MZDISK_CONFIG_FILENAME, ini ) == 0 ) && ( put_text ( s1, MZDISK_IMGUI_INI_FILENAME, imgui ) == 0 );

    const char *dirs[] = { s0, s1 };
    int idx = -1;
    en_MZDISK_MIGRATE r = mzdisk_paths_migrate_config ( dst, dirs, 2, &idx );
    ok &= ( r == MZDISK_MIGRATE_DONE ) && idx == 1;
    ok &= file_equals ( dst, MZDISK_CONFIG_FILENAME, ini ) && file_equals ( dst, MZDISK_IMGUI_INI_FILENAME, imgui );
    ok &= file_equals ( s1, MZDISK_CONFIG_FILENAME, ini ) && file_equals ( s1, MZDISK_IMGUI_INI_FILENAME, imgui );

    rm_file ( dst, MZDISK_CONFIG_FILENAME );
    rm_file ( dst, MZDISK_IMGUI_INI_FILENAME );
    rm_file ( s1, MZDISK_CONFIG_FILENAME );
    rm_file ( s1, MZDISK_IMGUI_INI_FILENAME );
    test_rmdir_utf8 ( dst );
    test_rmdir_utf8 ( s0 );
    test_rmdir_utf8 ( s1 );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "DONE s oběma soubory" );
    return 0;
}


/** @brief Existující mzdisk-imgui.ini v cíli se nepřepíše. */
static int test_paths_migrate_keeps_imgui ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmki" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char dst[1024], src[1024];
    join_path ( tmp, "dst", dst );
    join_path ( tmp, "src", src );
    int ok = mzdisk_fs_mkdir_p ( dst ) == 0 && mzdisk_fs_mkdir_p ( src ) == 0;
    ok &= ( put_text ( src, MZDISK_CONFIG_FILENAME, "A" ) == 0 ) && ( put_text ( src, MZDISK_IMGUI_INI_FILENAME, "S" ) == 0 );
    ok &= ( put_text ( dst, MZDISK_IMGUI_INI_FILENAME, "L" ) == 0 );

    const char *dirs[] = { src };
    int idx = -1;
    en_MZDISK_MIGRATE r = mzdisk_paths_migrate_config ( dst, dirs, 1, &idx );
    ok &= ( r == MZDISK_MIGRATE_DONE ) && file_equals ( dst, MZDISK_CONFIG_FILENAME, "A" );
    ok &= file_equals ( dst, MZDISK_IMGUI_INI_FILENAME, "L" );

    rm_file ( dst, MZDISK_CONFIG_FILENAME );
    rm_file ( dst, MZDISK_IMGUI_INI_FILENAME );
    rm_file ( src, MZDISK_CONFIG_FILENAME );
    rm_file ( src, MZDISK_IMGUI_INI_FILENAME );
    test_rmdir_utf8 ( dst );
    test_rmdir_utf8 ( src );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "mzdisk-imgui.ini cíle zůstal" );
    return 0;
}


/** @brief Bez zdrojového mzdisk.ini je NO_SOURCE a cíl nevznikne. */
static int test_paths_migrate_no_source ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmns" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char dst[1024], src[1024], p[1024];
    join_path ( tmp, "dst", dst );
    join_path ( tmp, "src", src );
    int ok = mzdisk_fs_mkdir_p ( dst ) == 0 && mzdisk_fs_mkdir_p ( src ) == 0;

    const char *dirs[] = { src, NULL };
    en_MZDISK_MIGRATE r = mzdisk_paths_migrate_config ( dst, dirs, 2, NULL );
    join_path ( dst, MZDISK_CONFIG_FILENAME, p );
    ok &= ( r == MZDISK_MIGRATE_NO_SOURCE ) && !mzdisk_fs_is_file ( p );

    test_rmdir_utf8 ( dst );
    test_rmdir_utf8 ( src );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "NO_SOURCE" );
    return 0;
}


/** @brief Cíl, který je běžným souborem, dá FAILED a nezanechá .tmp.* ve zdroji. */
static int test_paths_migrate_failed ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmfl" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char dst[1024], src[1024];
    join_path ( tmp, "dst", dst );
    join_path ( tmp, "src", src );
    int ok = ( put_text ( tmp, "dst", "soubor" ) == 0 ) && mzdisk_fs_mkdir_p ( src ) == 0;
    ok &= ( put_text ( src, MZDISK_CONFIG_FILENAME, "A" ) == 0 );

    const char *dirs[] = { src };
    en_MZDISK_MIGRATE r = mzdisk_paths_migrate_config ( dst, dirs, 1, NULL );
    ok &= ( r == MZDISK_MIGRATE_FAILED ) && mzdisk_fs_is_file ( dst ) && file_equals ( tmp, "dst", "soubor" );

    /* ve zdroji smí zůstat jen mzdisk.ini (žádný .tmp.<pid>) */
    char tmpname[64], p[1024];
    snprintf ( tmpname, sizeof ( tmpname ), "%s.tmp.%ld", MZDISK_CONFIG_FILENAME, (long) getpid() );
    join_path ( src, tmpname, p );
    ok &= !mzdisk_fs_is_file ( p );

    rm_file ( src, MZDISK_CONFIG_FILENAME );
    rm_file ( tmp, "dst" );
    test_rmdir_utf8 ( src );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "FAILED" );
    return 0;
}


/** @brief Převzetí do adresáře s diakritikou v cestě. */
static int test_paths_migrate_utf8_dir ( void )
{
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmu8" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char dst[1024], src[1024];
    join_path ( tmp, "Jiří", dst );
    join_path ( tmp, "src", src );
    int ok = mzdisk_fs_mkdir_p ( dst ) == 0 && mzdisk_fs_mkdir_p ( src ) == 0;
    ok &= ( put_text ( src, MZDISK_CONFIG_FILENAME, "ř" ) == 0 );

    const char *dirs[] = { src };
    int idx = -1;
    en_MZDISK_MIGRATE r = mzdisk_paths_migrate_config ( dst, dirs, 1, &idx );
    ok &= ( r == MZDISK_MIGRATE_DONE ) && idx == 0 && file_equals ( dst, MZDISK_CONFIG_FILENAME, "ř" );

    rm_file ( dst, MZDISK_CONFIG_FILENAME );
    rm_file ( src, MZDISK_CONFIG_FILENAME );
    test_rmdir_utf8 ( dst );
    test_rmdir_utf8 ( src );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "DONE v UTF-8 adresáři" );
    return 0;
}


/** @brief Kořen zdrojů: pracovní adresář, base_path, nikde. */
static int test_paths_resource_root ( void )
{
    char orig[1024];
    if ( getcwd ( orig, sizeof ( orig ) ) == NULL ) TEST_FAIL ( "getcwd failed" );
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cprr" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char cwd_dir[1024], base[1024], cwd_res[1024], base_res[1024], out[1024];
    join_path ( tmp, "cwd", cwd_dir );
    join_path ( tmp, "base", base );
    join_path ( cwd_dir, "ui_resources", cwd_res );
    join_path ( base, "ui_resources", base_res );
    int ok = mzdisk_fs_mkdir_p ( cwd_dir ) == 0 && mzdisk_fs_mkdir_p ( base ) == 0;
    ok &= ( chdir ( cwd_dir ) == 0 );

    /* nikde */
    mzdisk_paths_resource_root ( base, out, sizeof ( out ) );
    ok &= ( strcmp ( out, "" ) == 0 );
    mzdisk_paths_resource_root ( NULL, out, sizeof ( out ) );
    ok &= ( strcmp ( out, "" ) == 0 );
    /* base s ui_resources */
    ok &= mzdisk_fs_mkdir_p ( base_res ) == 0;
    mzdisk_paths_resource_root ( base, out, sizeof ( out ) );
    ok &= ( strcmp ( out, base ) == 0 );
    mzdisk_paths_resource_root ( "", out, sizeof ( out ) );
    ok &= ( strcmp ( out, "" ) == 0 );
    /* zdroje vedle programu mají přednost před cizími v pracovním adresáři (bug 2026-12-19-002) */
    ok &= mzdisk_fs_mkdir_p ( cwd_res ) == 0;
    mzdisk_paths_resource_root ( base, out, sizeof ( out ) );
    ok &= ( strcmp ( out, base ) == 0 );
    /* jen v pracovním adresáři (vývoj: build-gui/ zdroje nemá) */
    test_rmdir_utf8 ( base_res );
    mzdisk_paths_resource_root ( base, out, sizeof ( out ) );
    ok &= ( strcmp ( out, "" ) == 0 );

    ok &= ( chdir ( orig ) == 0 );
    test_rmdir_utf8 ( cwd_res );
    test_rmdir_utf8 ( base_res );
    test_rmdir_utf8 ( cwd_dir );
    test_rmdir_utf8 ( base );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "resource_root" );
    return 0;
}


/** @brief Adresář překladů: base_path, pracovní adresář, výchozí src/locale. */
static int test_paths_locale_dir ( void )
{
    char orig[1024];
    if ( getcwd ( orig, sizeof ( orig ) ) == NULL ) TEST_FAIL ( "getcwd failed" );
    char tmp[TEST_TMP_PATH_MAX];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cploc" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    char cwd_dir[1024], base[1024], cwd_loc[1024], base_loc[1024], out[1024];
    join_path ( tmp, "cwd", cwd_dir );
    join_path ( tmp, "base", base );
    join_path ( cwd_dir, "locale", cwd_loc );
    join_path ( base, "locale", base_loc );
    int ok = mzdisk_fs_mkdir_p ( cwd_dir ) == 0 && mzdisk_fs_mkdir_p ( base ) == 0;
    ok &= ( chdir ( cwd_dir ) == 0 );

    mzdisk_paths_locale_dir ( base, out, sizeof ( out ) );
    ok &= ( strcmp ( out, "src/locale" ) == 0 );
    mzdisk_paths_locale_dir ( NULL, out, sizeof ( out ) );
    ok &= ( strcmp ( out, "src/locale" ) == 0 );
    ok &= mzdisk_fs_mkdir_p ( base_loc ) == 0;
    mzdisk_paths_locale_dir ( base, out, sizeof ( out ) );
    ok &= ( strcmp ( out, base_loc ) == 0 );
    mzdisk_paths_locale_dir ( "", out, sizeof ( out ) );
    ok &= ( strcmp ( out, "src/locale" ) == 0 );
    ok &= mzdisk_fs_mkdir_p ( cwd_loc ) == 0;
    mzdisk_paths_locale_dir ( base, out, sizeof ( out ) );
    ok &= ( strcmp ( out, base_loc ) == 0 );
    test_rmdir_utf8 ( base_loc );
    mzdisk_paths_locale_dir ( base, out, sizeof ( out ) );
    ok &= ( strcmp ( out, "locale" ) == 0 );

    ok &= ( chdir ( orig ) == 0 );
    test_rmdir_utf8 ( cwd_loc );
    test_rmdir_utf8 ( base_loc );
    test_rmdir_utf8 ( cwd_dir );
    test_rmdir_utf8 ( base );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "locale_dir" );
    return 0;
}


/** @brief file: URI pro Windows (znaky mimo ASCII nekódované, bug 2026-12-17-030) i POSIX cesty a oříznutí. */
static int test_paths_file_uri ( void )
{
    char out[256];
    TEST_ASSERT_EQ_INT ( mzdisk_paths_file_uri ( "C:\\Users\\Jiří\\AppData\\Roaming\\mzdisk\\", out, sizeof ( out ) ), 0 );
    TEST_ASSERT_EQ_STR ( out, "file:///C:/Users/Jiří/AppData/Roaming/mzdisk/" );
    TEST_ASSERT_EQ_INT ( mzdisk_paths_file_uri ( "C:\\a b#1%20\\ř", out, sizeof ( out ) ), 0 );
    TEST_ASSERT_EQ_STR ( out, "file:///C:/a%20b%231%2520/ř" );
    TEST_ASSERT_EQ_INT ( mzdisk_paths_file_uri ( "/home/Jiří", out, sizeof ( out ) ), 0 );
    TEST_ASSERT_EQ_STR ( out, "file:///home/Ji%C5%99%C3%AD" );
    TEST_ASSERT_EQ_INT ( mzdisk_paths_file_uri ( "/home/a b/.local/share/mzdisk/", out, sizeof ( out ) ), 0 );
    TEST_ASSERT_EQ_STR ( out, "file:///home/a%20b/.local/share/mzdisk/" );
    TEST_ASSERT_EQ_INT ( mzdisk_paths_file_uri ( "/home/a b/.local/share/mzdisk/", out, 10 ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_paths_file_uri ( "rel/path", out, sizeof ( out ) ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_paths_file_uri ( NULL, out, sizeof ( out ) ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_paths_file_uri ( "/home/x", NULL, 16 ), -1 );
    return 0;
}


/**
 * @brief Vytvoří soubor "<root>/<sub>/<name>" (včetně adresářů) s obsahem "x".
 *
 * @param root Kořen (UTF-8, existující adresář).
 * @param sub  Podadresář relativně ke kořeni, např. "docs/en".
 * @param name Jméno souboru.
 * @return 0 = OK.
 */
static int mk_doc ( const char *root, const char *sub, const char *name )
{
    char dir[1024];
    join_path ( root, sub, dir );
    if ( mzdisk_fs_mkdir_p ( dir ) != 0 ) return -1;
    return put_text ( dir, name, "x" );
}


/** @brief Smaže soubor vytvořený mk_doc() a prázdné adresáře "<root>/<sub>" od nejhlubšího nahoru (neprázdné zůstanou). */
static void rm_doc ( const char *root, const char *sub, const char *name )
{
    char rel[256];
    snprintf ( rel, sizeof ( rel ), "%s", sub );
    char dir[1024];
    join_path ( root, rel, dir );
    rm_file ( dir, name );
    for ( ;; ) {
        join_path ( root, rel, dir );
        test_rmdir_utf8 ( dir );
        char *slash = strrchr ( rel, '/' );
        if ( !slash ) break;
        *slash = '\0';
    }
}


/** @brief Příručka: .html má přednost před .md ve stejném kořeni. */
static int test_manual_prefers_html ( void )
{
    char tmp[TEST_TMP_PATH_MAX], out[1024], expect[1024], d[1024];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmh" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    const char *roots[1] = { tmp };
    int ok = mk_doc ( tmp, "docs/en", "gui-mzdisk.html" ) == 0 && mk_doc ( tmp, "docs/en", "gui-mzdisk.md" ) == 0;
    join_path ( tmp, "docs/en", d );
    join_path ( d, "gui-mzdisk.html", expect );
    ok &= mzdisk_paths_manual ( roots, 1, "en", out, sizeof ( out ) ) == 0 && strcmp ( out, expect ) == 0;
    rm_doc ( tmp, "docs/en", "gui-mzdisk.html" );
    rm_doc ( tmp, "docs/en", "gui-mzdisk.md" );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "html before md" );
    return 0;
}


/** @brief Příručka: jen docs-html/en/gui-mzdisk.html. */
static int test_manual_docs_html_dir ( void )
{
    char tmp[TEST_TMP_PATH_MAX], out[1024], expect[1024], d[1024];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmd" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    const char *roots[1] = { tmp };
    int ok = mk_doc ( tmp, "docs-html/en", "gui-mzdisk.html" ) == 0;
    join_path ( tmp, "docs-html/en", d );
    join_path ( d, "gui-mzdisk.html", expect );
    ok &= mzdisk_paths_manual ( roots, 1, "en", out, sizeof ( out ) ) == 0 && strcmp ( out, expect ) == 0;
    rm_doc ( tmp, "docs-html/en", "gui-mzdisk.html" );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "docs-html" );
    return 0;
}


/** @brief Příručka: jen .md jako poslední možnost. */
static int test_manual_md_fallback ( void )
{
    char tmp[TEST_TMP_PATH_MAX], out[1024], expect[1024], d[1024];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmm" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    const char *roots[1] = { tmp };
    int ok = mk_doc ( tmp, "docs/en", "gui-mzdisk.md" ) == 0;
    join_path ( tmp, "docs/en", d );
    join_path ( d, "gui-mzdisk.md", expect );
    ok &= mzdisk_paths_manual ( roots, 1, "en", out, sizeof ( out ) ) == 0 && strcmp ( out, expect ) == 0;
    rm_doc ( tmp, "docs/en", "gui-mzdisk.md" );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "md fallback" );
    return 0;
}


/** @brief Příručka: "cs" dává adresář cz, ne cs. */
static int test_manual_cs_maps_to_cz ( void )
{
    char tmp[TEST_TMP_PATH_MAX], out[1024], expect[1024], d[1024];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmc" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    const char *roots[1] = { tmp };
    int ok = mk_doc ( tmp, "docs/cz", "gui-mzdisk.md" ) == 0 && mk_doc ( tmp, "docs/en", "gui-mzdisk.md" ) == 0;
    join_path ( tmp, "docs/cz", d );
    join_path ( d, "gui-mzdisk.md", expect );
    ok &= mzdisk_paths_manual ( roots, 1, "cs", out, sizeof ( out ) ) == 0 && strcmp ( out, expect ) == 0;
    rm_doc ( tmp, "docs/cz", "gui-mzdisk.md" );
    rm_doc ( tmp, "docs/en", "gui-mzdisk.md" );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "cs -> cz" );
    return 0;
}


/** @brief Příručka: jiný jazyk, prázdný řetězec i NULL dávají en. */
static int test_manual_other_lang_en ( void )
{
    char tmp[TEST_TMP_PATH_MAX], out[1024], expect[1024], d[1024];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmo" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    const char *roots[1] = { tmp };
    int ok = mk_doc ( tmp, "docs/cz", "gui-mzdisk.md" ) == 0 && mk_doc ( tmp, "docs/en", "gui-mzdisk.md" ) == 0;
    join_path ( tmp, "docs/en", d );
    join_path ( d, "gui-mzdisk.md", expect );
    const char *langs[4] = { "de", "ja", "", NULL };
    for ( int i = 0; i < 4; i++ ) {
        ok &= mzdisk_paths_manual ( roots, 1, langs[i], out, sizeof ( out ) ) == 0 && strcmp ( out, expect ) == 0;
    }
    rm_doc ( tmp, "docs/cz", "gui-mzdisk.md" );
    rm_doc ( tmp, "docs/en", "gui-mzdisk.md" );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "other langs -> en" );
    return 0;
}


/** @brief Příručka: soubor v obou kořenech, vyhraje první kořen. */
static int test_manual_root_order ( void )
{
    char tmp[TEST_TMP_PATH_MAX], out[1024], expect[1024], d[1024], r1[1024], r2[1024];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmr" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    join_path ( tmp, "r1", r1 );
    join_path ( tmp, "r2", r2 );
    int ok = mzdisk_fs_mkdir_p ( r1 ) == 0 && mzdisk_fs_mkdir_p ( r2 ) == 0;
    const char *roots[2] = { r1, r2 };
    ok &= mk_doc ( r2, "docs/en", "gui-mzdisk.md" ) == 0;
    join_path ( r2, "docs/en", d );
    join_path ( d, "gui-mzdisk.md", expect );
    /* jen druhý kořen ho má */
    ok &= mzdisk_paths_manual ( roots, 2, "en", out, sizeof ( out ) ) == 0 && strcmp ( out, expect ) == 0;
    /* oba kořeny: první vyhrává i s horším formátem (.md v r1, .html v r2) */
    ok &= mk_doc ( r1, "docs/en", "gui-mzdisk.md" ) == 0 && mk_doc ( r2, "docs/en", "gui-mzdisk.html" ) == 0;
    join_path ( r1, "docs/en", d );
    join_path ( d, "gui-mzdisk.md", expect );
    ok &= mzdisk_paths_manual ( roots, 2, "en", out, sizeof ( out ) ) == 0 && strcmp ( out, expect ) == 0;
    rm_doc ( r1, "docs/en", "gui-mzdisk.md" );
    rm_doc ( r2, "docs/en", "gui-mzdisk.md" );
    rm_doc ( r2, "docs/en", "gui-mzdisk.html" );
    test_rmdir_utf8 ( r1 );
    test_rmdir_utf8 ( r2 );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "root order" );
    return 0;
}


/** @brief Příručka: nic nenalezeno (včetně 0 kořenů) dává -1 a prázdný out. */
static int test_manual_not_found ( void )
{
    char tmp[TEST_TMP_PATH_MAX], out[1024];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmn" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    const char *roots[1] = { tmp };
    strcpy ( out, "junk" );
    int ok = mzdisk_paths_manual ( roots, 1, "en", out, sizeof ( out ) ) == -1 && out[0] == '\0';
    strcpy ( out, "junk" );
    ok &= mzdisk_paths_manual ( NULL, 0, "cs", out, sizeof ( out ) ) == -1 && out[0] == '\0';
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "not found" );
    return 0;
}


/** @brief Příručka: malý out_size dává -1 a prázdný out (cesta se neořízne). */
static int test_manual_truncation ( void )
{
    char tmp[TEST_TMP_PATH_MAX], out[1024], small[8];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpmt" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    const char *roots[1] = { tmp };
    int ok = mk_doc ( tmp, "docs/en", "gui-mzdisk.md" ) == 0;
    strcpy ( small, "junk" );
    ok &= mzdisk_paths_manual ( roots, 1, "en", small, sizeof ( small ) ) == -1 && small[0] == '\0';
    ok &= mzdisk_paths_manual ( roots, 1, "en", out, sizeof ( out ) ) == 0;
    rm_doc ( tmp, "docs/en", "gui-mzdisk.md" );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "truncation" );
    return 0;
}


/** @brief Jazyk z hlavičky katalogu: běžné hodnoty (cs, ja), region se ořízne, hlavička s dalšími řádky. */
static int test_lang_from_header_values ( void )
{
    char out[32];
    mzdisk_paths_lang_from_po_header ( "Project-Id-Version: mzdisk\nLanguage: cs\nMIME-Version: 1.0\n", out, sizeof ( out ) );
    int ok = strcmp ( out, "cs" ) == 0;
    mzdisk_paths_lang_from_po_header ( "Language: ja\n", out, sizeof ( out ) );
    ok &= strcmp ( out, "ja" ) == 0;
    /* Bez koncového \n i s mezerami okolo */
    mzdisk_paths_lang_from_po_header ( "X: y\nLanguage:   de  ", out, sizeof ( out ) );
    ok &= strcmp ( out, "de" ) == 0;
    /* CRLF */
    mzdisk_paths_lang_from_po_header ( "Language: pl\r\nX: y\r\n", out, sizeof ( out ) );
    ok &= strcmp ( out, "pl" ) == 0;
    TEST_ASSERT ( ok, "lang from header" );
    return 0;
}


/** @brief Jazyk z hlavičky: region (cs_CZ, cs-CZ, cs_CZ.UTF-8, sr@latin) se ořízne na samotný jazyk. */
static int test_lang_from_header_region ( void )
{
    char out[32];
    mzdisk_paths_lang_from_po_header ( "Language: cs_CZ\n", out, sizeof ( out ) );
    int ok = strcmp ( out, "cs" ) == 0;
    mzdisk_paths_lang_from_po_header ( "Language: cs-CZ\n", out, sizeof ( out ) );
    ok &= strcmp ( out, "cs" ) == 0;
    mzdisk_paths_lang_from_po_header ( "Language: cs_CZ.UTF-8\n", out, sizeof ( out ) );
    ok &= strcmp ( out, "cs" ) == 0;
    mzdisk_paths_lang_from_po_header ( "Language: sr@latin\n", out, sizeof ( out ) );
    ok &= strcmp ( out, "sr" ) == 0;
    TEST_ASSERT ( ok, "lang region" );
    return 0;
}


/** @brief Jazyk z hlavičky: NULL, prázdná, bez řádku Language a prázdná hodnota dávají "". */
static int test_lang_from_header_empty ( void )
{
    char out[32];
    strcpy ( out, "junk" );
    mzdisk_paths_lang_from_po_header ( NULL, out, sizeof ( out ) );
    int ok = out[0] == '\0';
    strcpy ( out, "junk" );
    mzdisk_paths_lang_from_po_header ( "", out, sizeof ( out ) );
    ok &= out[0] == '\0';
    strcpy ( out, "junk" );
    mzdisk_paths_lang_from_po_header ( "Content-Type: text/plain\nLanguage-Team: x\n", out, sizeof ( out ) );
    ok &= out[0] == '\0';
    strcpy ( out, "junk" );
    mzdisk_paths_lang_from_po_header ( "Language: \n", out, sizeof ( out ) );
    ok &= out[0] == '\0';
    /* out_size == 0 nesmí nic zapsat ani spadnout */
    mzdisk_paths_lang_from_po_header ( "Language: cs\n", out, 0 );
    TEST_ASSERT ( ok, "lang empty" );
    return 0;
}


/** @brief Jazyk z hlavičky: malý out_size ořízne hodnotu bezpečně s koncovou nulou. */
static int test_lang_from_header_small_buffer ( void )
{
    char out[3];
    memset ( out, 'x', sizeof ( out ) );
    mzdisk_paths_lang_from_po_header ( "Language: abcdef\n", out, sizeof ( out ) );
    TEST_ASSERT ( strcmp ( out, "ab" ) == 0, "small buffer" );
    return 0;
}


/** @brief Řetězec hlavičky -> jazyk -> adresář příručky: cs_CZ dá cz. */
static int test_lang_to_manual_dir ( void )
{
    char tmp[TEST_TMP_PATH_MAX], out[1024], lang[32];
    if ( test_make_tmpdir ( tmp, sizeof ( tmp ), "cpml" ) == NULL ) TEST_FAIL ( "mkdtemp failed" );
    const char *roots[1] = { tmp };
    int ok = mk_doc ( tmp, "docs/cz", "gui-mzdisk.md" ) == 0;
    mzdisk_paths_lang_from_po_header ( "Language: cs_CZ\n", lang, sizeof ( lang ) );
    ok &= mzdisk_paths_manual ( roots, 1, lang, out, sizeof ( out ) ) == 0 && strstr ( out, "docs/cz" ) != NULL;
    rm_doc ( tmp, "docs/cz", "gui-mzdisk.md" );
    test_rmdir_utf8 ( tmp );
    TEST_ASSERT ( ok, "lang to manual" );
    return 0;
}


/** @brief Náhradní složka dialogů: pracovní adresář, není-li kořen, jinak Dokumenty, jinak domov. */
static int test_paths_dialog_fallback ( void )
{
    TEST_ASSERT_EQ_STR ( mzdisk_paths_dialog_fallback ( "/home/m/proj", "/home/m/Documents/", "/home/m/" ), "/home/m/proj" );
    /* macOS z Finderu: pracovní adresář "/" */
    TEST_ASSERT_EQ_STR ( mzdisk_paths_dialog_fallback ( "/", "/Users/m/Documents/", "/Users/m/" ), "/Users/m/Documents/" );
    TEST_ASSERT_EQ_STR ( mzdisk_paths_dialog_fallback ( "//", NULL, "/Users/m/" ), "/Users/m/" );
    TEST_ASSERT_EQ_STR ( mzdisk_paths_dialog_fallback ( "C:\\", "", "C:\\Users\\m\\" ), "C:\\Users\\m\\" );
    TEST_ASSERT_EQ_STR ( mzdisk_paths_dialog_fallback ( "D:", "D:\\Docs", NULL ), "D:\\Docs" );
    TEST_ASSERT_EQ_STR ( mzdisk_paths_dialog_fallback ( "c:/", NULL, NULL ), "" );
    TEST_ASSERT_EQ_STR ( mzdisk_paths_dialog_fallback ( "C:\\apps\\mzdisk", "x", "y" ), "C:\\apps\\mzdisk" );
    TEST_ASSERT_EQ_STR ( mzdisk_paths_dialog_fallback ( NULL, NULL, NULL ), "" );
    TEST_ASSERT_EQ_STR ( mzdisk_paths_dialog_fallback ( "", "", "" ), "" );
    return 0;
}


int main ( void )
{
    TEST_INIT();
    RUN_TEST ( test_paths_choose_env_creates );
    RUN_TEST ( test_paths_choose_env_empty_uses_pref );
    RUN_TEST ( test_paths_choose_env_unusable );
    RUN_TEST ( test_paths_choose_env_too_long );
    RUN_TEST ( test_paths_choose_env_tmp_boundary );
    RUN_TEST ( test_paths_pref_trailing_separator );
    RUN_TEST ( test_paths_choose_fallback_cwd );
    RUN_TEST ( test_paths_migrate_not_needed );
    RUN_TEST ( test_paths_migrate_done_both );
    RUN_TEST ( test_paths_migrate_keeps_imgui );
    RUN_TEST ( test_paths_migrate_no_source );
    RUN_TEST ( test_paths_migrate_failed );
    RUN_TEST ( test_paths_migrate_utf8_dir );
    RUN_TEST ( test_paths_resource_root );
    RUN_TEST ( test_paths_locale_dir );
    RUN_TEST ( test_paths_file_uri );
    RUN_TEST ( test_manual_prefers_html );
    RUN_TEST ( test_manual_docs_html_dir );
    RUN_TEST ( test_manual_md_fallback );
    RUN_TEST ( test_manual_cs_maps_to_cz );
    RUN_TEST ( test_manual_other_lang_en );
    RUN_TEST ( test_manual_root_order );
    RUN_TEST ( test_manual_not_found );
    RUN_TEST ( test_manual_truncation );
    RUN_TEST ( test_lang_from_header_values );
    RUN_TEST ( test_lang_from_header_region );
    RUN_TEST ( test_lang_from_header_empty );
    RUN_TEST ( test_lang_from_header_small_buffer );
    RUN_TEST ( test_lang_to_manual_dir );
    RUN_TEST ( test_paths_dialog_fallback );
    TEST_SUMMARY();
}
