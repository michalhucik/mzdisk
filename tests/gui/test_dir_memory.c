/**
 * @file test_dir_memory.c
 * @brief Testy čisté logiky paměti adresářů souborového dialogu (dir_memory.c).
 *
 * Ověřuje normalizaci a porovnání cest, seznam posledních adresářů,
 * pravidla záložek a stavový automat sledování dialogu.
 */

#include <stdio.h>
#include <string.h>
#include "test_framework.h"
#include "config.h"
#include "dir_memory.h"


/** @brief Normalizace odřízne koncové oddělovače kromě kořene; neplatné vstupy vrací false. */
static int test_dirs_normalize ( void )
{
    char out[64];
    TEST_ASSERT ( mzdisk_dirs_normalize ( "C:\\x\\", out, sizeof ( out ) ), "C:\\x\\" );
    TEST_ASSERT_EQ_STR ( out, "C:\\x" );
    TEST_ASSERT ( mzdisk_dirs_normalize ( "C:\\", out, sizeof ( out ) ), "C:\\" );
    TEST_ASSERT_EQ_STR ( out, "C:\\" );
    TEST_ASSERT ( mzdisk_dirs_normalize ( "/a/b//", out, sizeof ( out ) ), "/a/b//" );
    TEST_ASSERT_EQ_STR ( out, "/a/b" );
    TEST_ASSERT ( mzdisk_dirs_normalize ( "/", out, sizeof ( out ) ), "/" );
    TEST_ASSERT_EQ_STR ( out, "/" );
    TEST_ASSERT ( !mzdisk_dirs_normalize ( "", out, sizeof ( out ) ), "prázdný" );
    TEST_ASSERT ( !mzdisk_dirs_normalize ( ".", out, sizeof ( out ) ), "tečka" );
    TEST_ASSERT ( !mzdisk_dirs_normalize ( NULL, out, sizeof ( out ) ), "NULL" );
    TEST_ASSERT ( !mzdisk_dirs_normalize ( "/abcdef", out, 4 ), "přetečení" );
    return 0;
}


/** @brief Recent: nejnovější první, deduplikace, limit 10, neplatná cesta beze změny. */
static int test_dirs_recent_push_order_dedup_limit ( void )
{
    static st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );

    TEST_ASSERT ( mzdisk_dirs_recent_push ( &cfg, "/A" ), "push A" );
    TEST_ASSERT ( mzdisk_dirs_recent_push ( &cfg, "/B" ), "push B" );
    TEST_ASSERT ( mzdisk_dirs_recent_push ( &cfg, "/A" ), "push A znovu" );
    TEST_ASSERT_EQ_INT ( cfg.recent_dir_count, 2 );
    TEST_ASSERT_EQ_STR ( cfg.recent_dirs[0], "/A" );
    TEST_ASSERT_EQ_STR ( cfg.recent_dirs[1], "/B" );

    TEST_ASSERT ( !mzdisk_dirs_recent_push ( &cfg, "." ), "tečka" );
    TEST_ASSERT_EQ_INT ( cfg.recent_dir_count, 2 );

    TEST_ASSERT ( mzdisk_dirs_recent_push ( &cfg, "/x" ), "push /x" );
    TEST_ASSERT ( !mzdisk_dirs_recent_push ( &cfg, "/x/" ), "duplicita s lomítkem" );
    TEST_ASSERT_EQ_STR ( cfg.recent_dirs[0], "/x" );
    TEST_ASSERT_EQ_INT ( cfg.recent_dir_count, 3 );

    for ( int i = 0; i < 12; i++ ) {
        char p[32];
        snprintf ( p, sizeof ( p ), "/d%d", i );
        mzdisk_dirs_recent_push ( &cfg, p );
    }
    TEST_ASSERT_EQ_INT ( cfg.recent_dir_count, MZDISK_CONFIG_RECENT_DIRS_MAX );
    TEST_ASSERT_EQ_STR ( cfg.recent_dirs[0], "/d11" );
    TEST_ASSERT_EQ_STR ( cfg.recent_dirs[9], "/d2" );
    return 0;
}


#ifdef _WIN32
/** @brief Windows: cesty se liší jen velikostí písmen = jedna položka. */
static int test_dirs_recent_case ( void )
{
    static st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    TEST_ASSERT ( mzdisk_dirs_recent_push ( &cfg, "C:\\Data" ), "první" );
    TEST_ASSERT ( !mzdisk_dirs_recent_push ( &cfg, "c:\\data" ), "stejná cesta" );
    TEST_ASSERT_EQ_INT ( cfg.recent_dir_count, 1 );
    return 0;
}
#endif


/** @brief Pravidla záložky: TAB, odvozené jméno, ořez na hranici UTF-8, limity cesty. */
static int test_dirs_bookmark_set_rules ( void )
{
    st_MZDISK_BOOKMARK bm;
    TEST_ASSERT ( mzdisk_dirs_bookmark_set ( &bm, "a\tb", "/h/x" ), "TAB" );
    TEST_ASSERT_EQ_STR ( bm.name, "a b" );
    TEST_ASSERT_EQ_STR ( bm.path, "/h/x" );

    TEST_ASSERT ( mzdisk_dirs_bookmark_set ( &bm, "", "/h/Jiří" ), "prázdné jméno" );
    TEST_ASSERT_EQ_STR ( bm.name, "Jiří" );

    char longname[401];
    for ( int i = 0; i < 100; i++ ) memcpy ( longname + 2 * i, "\xC5\xBE", 2 );
    longname[200] = '\0';
    TEST_ASSERT ( mzdisk_dirs_bookmark_set ( &bm, longname, "/h/x" ), "dlouhé jméno" );
    size_t n = strlen ( bm.name );
    TEST_ASSERT ( n <= 127 && n > 0, "délka <= 127" );
    TEST_ASSERT ( n % 2 == 0, "celé znaky ž" );

    char longpath[1025];
    memset ( longpath, 'a', 1024 );
    longpath[0] = '/';
    longpath[1024] = '\0';
    st_MZDISK_BOOKMARK keep = bm;
    TEST_ASSERT ( !mzdisk_dirs_bookmark_set ( &bm, "n", longpath ), "dlouhá cesta" );
    TEST_ASSERT ( memcmp ( &keep, &bm, sizeof ( bm ) ) == 0, "beze změny" );
    TEST_ASSERT ( !mzdisk_dirs_bookmark_set ( &bm, "n", "" ), "prázdná cesta" );
    return 0;
}


/** @brief Hromadné přiřazení: limit 32, počet odmítnutých, true jen při změně. */
static int test_dirs_bookmarks_assign ( void )
{
    static st_MZDISK_CONFIG cfg;
    mzdisk_config_init ( &cfg );
    char pbuf[33][16];
    const char *names[33], *paths[33];
    for ( int i = 0; i < 33; i++ ) {
        snprintf ( pbuf[i], sizeof ( pbuf[i] ), "/p%d", i );
        names[i] = "";
        paths[i] = pbuf[i];
    }
    int rejected = -1;
    TEST_ASSERT ( mzdisk_dirs_bookmarks_assign ( &cfg, names, paths, 33, &rejected ), "změna" );
    TEST_ASSERT_EQ_INT ( cfg.bookmark_count, 32 );
    TEST_ASSERT_EQ_INT ( rejected, 1 );
    TEST_ASSERT_EQ_STR ( cfg.bookmarks[0].name, "p0" );
    TEST_ASSERT ( !mzdisk_dirs_bookmarks_assign ( &cfg, names, paths, 33, NULL ), "beze změny" );
    return 0;
}


/** @brief Prostý průběh sledování dialogu. */
static int test_dlg_track_simple ( void )
{
    en_MZDISK_DLG_TRACK t = MZDISK_DLG_TRACK_IDLE;
    TEST_ASSERT ( !mzdisk_dlg_track_before_open ( &t, false ), "before_open" );
    TEST_ASSERT_EQ_INT ( t, MZDISK_DLG_TRACK_REQUESTED );
    TEST_ASSERT ( !mzdisk_dlg_track_frame ( &t, true ), "frame otevřený" );
    TEST_ASSERT_EQ_INT ( t, MZDISK_DLG_TRACK_OPEN );
    TEST_ASSERT ( !mzdisk_dlg_track_frame ( &t, true ), "frame otevřený 2" );
    TEST_ASSERT ( mzdisk_dlg_track_frame ( &t, false ), "frame zavřený" );
    TEST_ASSERT_EQ_INT ( t, MZDISK_DLG_TRACK_IDLE );
    return 0;
}


/** @brief Zřetězené otevření: výsledek předchozího dialogu se vyzvedne hned. */
static int test_dlg_track_chained_open ( void )
{
    en_MZDISK_DLG_TRACK t = MZDISK_DLG_TRACK_OPEN;
    TEST_ASSERT ( mzdisk_dlg_track_before_open ( &t, false ), "vyzvednout" );
    TEST_ASSERT_EQ_INT ( t, MZDISK_DLG_TRACK_REQUESTED );
    return 0;
}


/** @brief OpenDialog při otevřeném dialogu nic neotevře, stav se nemění. */
static int test_dlg_track_open_ignored_while_open ( void )
{
    en_MZDISK_DLG_TRACK t = MZDISK_DLG_TRACK_OPEN;
    TEST_ASSERT ( !mzdisk_dlg_track_before_open ( &t, true ), "ignorováno" );
    TEST_ASSERT_EQ_INT ( t, MZDISK_DLG_TRACK_OPEN );
    return 0;
}


int main ( void )
{
    printf ( "=== test_dir_memory ===\n" );
    RUN_TEST ( test_dirs_normalize );
    RUN_TEST ( test_dirs_recent_push_order_dedup_limit );
#ifdef _WIN32
    RUN_TEST ( test_dirs_recent_case );
#endif
    RUN_TEST ( test_dirs_bookmark_set_rules );
    RUN_TEST ( test_dirs_bookmarks_assign );
    RUN_TEST ( test_dlg_track_simple );
    RUN_TEST ( test_dlg_track_chained_open );
    RUN_TEST ( test_dlg_track_open_ignored_while_open );
    TEST_SUMMARY();
}
