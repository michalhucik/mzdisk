/**
 * @file test_shot_mode.c
 * @brief Testy parseru voleb režimu deterministických snímků (shot_mode).
 */

#include <string.h>
#include "test_framework.h"
#include "shot_mode.h"
#include "config.h"
#include "disk_session.h"


/** @brief Plná sada voleb se zkopíruje do st_MZDISK_SHOT_OPTS. */
static int test_shot_parse_full ( void )
{
    char *argv[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-tab", "hexdump",
                     "--shot-size", "1920x1040", "--ui-dpi-scale", "1.0",
                     "--shot-out", "x.png", "--shot-lang", "de" };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    TEST_ASSERT ( mzdisk_shot_parse ( 13, argv, &o, err, sizeof ( err ) ), "parse ok" );
    TEST_ASSERT ( o.enabled, "enabled" );
    TEST_ASSERT_EQ_INT ( o.tab, MZDISK_TAB_HEXDUMP );
    TEST_ASSERT_EQ_INT ( o.width, 1920 );
    TEST_ASSERT_EQ_INT ( o.height, 1040 );
    TEST_ASSERT ( o.dpi_scale == 1.0f, "dpi" );
    TEST_ASSERT_EQ_STR ( o.dsk_path, "a.dsk" );
    TEST_ASSERT_EQ_STR ( o.out_path, "x.png" );
    TEST_ASSERT_EQ_STR ( o.lang, "de" );
    return 0;
}


/** @brief Volba --shot-dialog: platná jména, výchozí NONE a chybný název. */
static int test_shot_dialog ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-out", "x.png" };
    char *a2[] = { "mzdisk", "--shot-out", "x.png", "--shot-dialog", "settings" };
    char *a3[] = { "mzdisk", "--shot-out", "x.png", "--shot-dialog", "create" };
    char *a4[] = { "mzdisk", "--shot-out", "x.png", "--shot-dialog", "about" };
    char *a5[] = { "mzdisk", "--shot-out", "x.png", "--shot-dialog", "foo" };

    TEST_ASSERT ( mzdisk_shot_parse ( 3, a1, &o, err, sizeof ( err ) ), "default parse ok" );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_NONE );
    TEST_ASSERT ( mzdisk_shot_parse ( 5, a2, &o, err, sizeof ( err ) ), "settings parse ok" );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_SETTINGS );
    TEST_ASSERT ( mzdisk_shot_parse ( 5, a3, &o, err, sizeof ( err ) ), "create parse ok" );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_CREATE );
    TEST_ASSERT ( mzdisk_shot_parse ( 5, a4, &o, err, sizeof ( err ) ), "about parse ok" );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_ABOUT );
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a5, &o, err, sizeof ( err ) ), "unknown dialog fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( NULL ), -1 );
    return 0;
}


/** @brief Výchozí hodnoty při zadání jen --shot-out. */
static int test_shot_parse_defaults ( void )
{
    char *argv[] = { "mzdisk", "--shot-out", "x.png" };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    TEST_ASSERT ( mzdisk_shot_parse ( 3, argv, &o, err, sizeof ( err ) ), "parse ok" );
    TEST_ASSERT ( o.enabled, "enabled" );
    TEST_ASSERT_EQ_INT ( o.tab, -1 );
    TEST_ASSERT_EQ_INT ( o.width, 1280 );
    TEST_ASSERT_EQ_INT ( o.height, 800 );
    TEST_ASSERT ( o.dpi_scale == 0.0f, "dpi default 0" );
    TEST_ASSERT_EQ_STR ( o.dsk_path, "" );
    TEST_ASSERT_EQ_STR ( o.lang, "" );
    return 0;
}


/** @brief Chybné kombinace a hodnoty vrací false s neprázdným err. */
static int test_shot_parse_errors ( void )
{
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk" };
    char *a2[] = { "mzdisk", "--shot-out", "x.png", "--shot-tab", "foo" };
    char *a3[] = { "mzdisk", "--shot-out", "x.png", "--shot-size", "0x5" };
    char *a4[] = { "mzdisk", "--shot-out", "x.png", "--shot-size", "abc" };
    char *a5[] = { "mzdisk", "--ui-dpi-scale", "9" };
    char *a6[] = { "mzdisk", "--shot-out" };
    char **cases[] = { a1, a2, a3, a4, a5, a6 };
    int counts[] = { 3, 5, 5, 5, 3, 2 };

    for ( int i = 0; i < 6; i++ ) {
        st_MZDISK_SHOT_OPTS o;
        char err[128] = "";
        TEST_ASSERT ( !mzdisk_shot_parse ( counts[i], cases[i], &o, err, sizeof ( err ) ),
                      "must fail" );
        TEST_ASSERT ( err[0] != '\0', "err set" );
    }
    return 0;
}


/** @brief Bez voleb (jen --console) je režim vypnutý; --ui-dpi-scale ho nezapíná. */
static int test_shot_parse_none ( void )
{
    char *argv[] = { "mzdisk", "--console" };
    char *argv2[] = { "mzdisk", "--ui-dpi-scale", "2.0" };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    TEST_ASSERT ( mzdisk_shot_parse ( 2, argv, &o, err, sizeof ( err ) ), "parse ok" );
    TEST_ASSERT ( !o.enabled, "disabled" );
    TEST_ASSERT ( mzdisk_shot_parse ( 3, argv2, &o, err, sizeof ( err ) ), "parse ok 2" );
    TEST_ASSERT ( !o.enabled, "disabled 2" );
    TEST_ASSERT ( o.dpi_scale == 2.0f, "dpi stored" );
    return 0;
}


/** @brief --video-driver uloží hodnotu doslova, nezapíná režim snímků; bez hodnoty a příliš dlouhá = chyba. */
static int test_shot_parse_video_driver ( void )
{
    char *a1[] = { "mzdisk", "--video-driver", "x11,wayland" };
    char *a2[] = { "mzdisk", "--video-driver" };
    char *a3[] = { "mzdisk", "--console" };
    char longv[MZDISK_SHOT_VIDEO_DRIVER_MAX + 8];
    memset ( longv, 'x', sizeof ( longv ) - 1 );
    longv[sizeof ( longv ) - 1] = '\0';
    char *a4[] = { "mzdisk", "--video-driver", longv };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    TEST_ASSERT ( mzdisk_shot_parse ( 3, a1, &o, err, sizeof ( err ) ), "parse ok" );
    TEST_ASSERT ( !o.enabled, "not shot mode" );
    TEST_ASSERT ( strcmp ( o.video_driver, "x11,wayland" ) == 0, "value stored" );
    TEST_ASSERT ( mzdisk_shot_parse ( 1, a3, &o, err, sizeof ( err ) ), "parse ok 2" );
    TEST_ASSERT ( o.video_driver[0] == '\0', "default empty" );
    TEST_ASSERT ( !mzdisk_shot_parse ( 2, a2, &o, err, sizeof ( err ) ), "missing value" );
    TEST_ASSERT ( err[0] != '\0', "missing value err" );
    TEST_ASSERT ( !mzdisk_shot_parse ( 3, a4, &o, err, sizeof ( err ) ), "too long" );
    return 0;
}


/** @brief Jména panelů se mapují na en_MZDISK_TAB. */
static int test_shot_tab_names ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "info" ), MZDISK_TAB_INFO );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "geometry" ), MZDISK_TAB_GEOMETRY );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "boot" ), MZDISK_TAB_BOOT_SECTOR );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "map" ), MZDISK_TAB_BLOCK_MAP );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "hexdump" ), MZDISK_TAB_HEXDUMP );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "dir" ), MZDISK_TAB_FS_DIR );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "maint" ), MZDISK_TAB_FS_MAINT );
    /* alias panelu Track Quick Disku (slot Block Map, R5 plánu QD) */
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "track" ), MZDISK_TAB_BLOCK_MAP );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "foo" ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( NULL ), -1 );
    return 0;
}


/** @brief --shot-tab geometry-edit zůstává platné jako alias panelu Geometry (sloučení D4). */
static int test_shot_tab_geometry_edit_alias ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_shot_tab_from_name ( "geometry-edit" ), MZDISK_TAB_GEOMETRY );
    char err[128] = "";
    st_MZDISK_SHOT_OPTS o;
    char *argv[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-tab", "geometry-edit", "--shot-out", "x.png" };
    TEST_ASSERT ( mzdisk_shot_parse ( 7, argv, &o, err, sizeof ( err ) ), "parse ok" );
    TEST_ASSERT_EQ_INT ( o.tab, MZDISK_TAB_GEOMETRY );
    return 0;
}


/** @brief Opakovaná volba --shot-recent sbírá cesty v zadaném pořadí. */
static int test_shot_recent_collects ( void )
{
    char *argv[] = { "mzdisk", "--shot-recent", "C:/a/one.dsk", "--shot-out", "x.png",
                     "--shot-recent", "two.dsk" };
    char *argv0[] = { "mzdisk", "--shot-out", "x.png" };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    TEST_ASSERT ( mzdisk_shot_parse ( 7, argv, &o, err, sizeof ( err ) ), "parse ok" );
    TEST_ASSERT ( o.enabled, "enabled" );
    TEST_ASSERT_EQ_INT ( o.recent_count, 2 );
    TEST_ASSERT_EQ_STR ( o.recent[0], "C:/a/one.dsk" );
    TEST_ASSERT_EQ_STR ( o.recent[1], "two.dsk" );
    TEST_ASSERT ( mzdisk_shot_parse ( 3, argv0, &o, err, sizeof ( err ) ), "parse ok 0" );
    TEST_ASSERT_EQ_INT ( o.recent_count, 0 );
    return 0;
}


/** @brief Více než MZDISK_CONFIG_RECENT_MAX voleb --shot-recent je chyba. */
static int test_shot_recent_overflow_rejected ( void )
{
    char *argv[3 + 2 * ( MZDISK_CONFIG_RECENT_MAX + 1 )];
    int argc = 0;
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    argv[argc++] = "mzdisk";
    argv[argc++] = "--shot-out";
    argv[argc++] = "x.png";
    for ( int i = 0; i < MZDISK_CONFIG_RECENT_MAX; i++ ) {
        argv[argc++] = "--shot-recent";
        argv[argc++] = "d.dsk";
    }
    TEST_ASSERT ( mzdisk_shot_parse ( argc, argv, &o, err, sizeof ( err ) ), "max ok" );
    TEST_ASSERT_EQ_INT ( o.recent_count, MZDISK_CONFIG_RECENT_MAX );

    argv[argc++] = "--shot-recent";
    argv[argc++] = "d.dsk";
    TEST_ASSERT ( !mzdisk_shot_parse ( argc, argv, &o, err, sizeof ( err ) ), "overflow fails" );
    TEST_ASSERT ( err[0] != '\0', "err set" );
    return 0;
}


/**
 * @brief Hodnota --shot-recent délky MZDISK_CONFIG_PATH_MAX znaků je chyba.
 *
 * Položka recent má kapacitu MZDISK_CONFIG_PATH_MAX bajtů včetně ukončovací
 * nuly, takže nejdelší přijatá cesta má MZDISK_CONFIG_PATH_MAX - 1 znaků.
 */
static int test_shot_recent_too_long_rejected ( void )
{
    static char path[MZDISK_CONFIG_PATH_MAX + 1];
    char *argv[] = { "mzdisk", "--shot-out", "x.png", "--shot-recent", path };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    memset ( path, 'a', MZDISK_CONFIG_PATH_MAX - 1 );
    path[MZDISK_CONFIG_PATH_MAX - 1] = '\0';
    TEST_ASSERT ( mzdisk_shot_parse ( 5, argv, &o, err, sizeof ( err ) ), "max length ok" );
    TEST_ASSERT_EQ_INT ( o.recent_count, 1 );
    TEST_ASSERT_EQ_INT ( (int) strlen ( o.recent[0] ), MZDISK_CONFIG_PATH_MAX - 1 );

    memset ( path, 'a', MZDISK_CONFIG_PATH_MAX );
    path[MZDISK_CONFIG_PATH_MAX] = '\0';
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, argv, &o, err, sizeof ( err ) ), "too long fails" );
    TEST_ASSERT ( err[0] != '\0', "err set" );
    return 0;
}


/**
 * @brief Volba --shot-dirty: příznak bez hodnoty, výchozí false, vyžaduje --shot-open.
 *
 * Volba stojí i na konci argumentů (nemá hodnotu, nesmí hlásit "Missing value").
 */
static int test_shot_dirty ( void )
{
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png", "--shot-dirty" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png" };
    char *a3[] = { "mzdisk", "--shot-out", "x.png", "--shot-dirty" };
    char *a4[] = { "mzdisk", "--shot-dirty", "--shot-open", "a.dsk", "--shot-out", "x.png" };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    TEST_ASSERT ( mzdisk_shot_parse ( 6, a1, &o, err, sizeof ( err ) ), "dirty last ok" );
    TEST_ASSERT ( o.dirty, "dirty set" );
    TEST_ASSERT ( o.enabled, "enabled" );
    TEST_ASSERT ( mzdisk_shot_parse ( 6, a4, &o, err, sizeof ( err ) ), "dirty first ok" );
    TEST_ASSERT ( o.dirty, "dirty set first" );
    TEST_ASSERT_EQ_STR ( o.dsk_path, "a.dsk" );
    TEST_ASSERT ( mzdisk_shot_parse ( 5, a2, &o, err, sizeof ( err ) ), "default ok" );
    TEST_ASSERT ( !o.dirty, "dirty default false" );
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 4, a3, &o, err, sizeof ( err ) ), "dirty without open fails" );
    TEST_ASSERT ( err[0] != '\0', "err set" );
    return 0;
}


/**
 * @brief Volba --shot-last-op STAV:TEXT: stavy ok/failed, TEXT doslova (i s dvojtečkou).
 *
 * failed:Save dá last_op_msg "Save", ze kterého stavový řádek složí
 * "Save - FAILED".
 */
static int test_shot_last_op ( void )
{
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png",
                   "--shot-last-op", "failed:Save" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png",
                   "--shot-last-op", "ok:Put 3 files" };
    char *a3[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png",
                   "--shot-last-op", "failed:A:B" };
    char *a4[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png" };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    TEST_ASSERT ( mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "failed ok" );
    TEST_ASSERT_EQ_INT ( o.last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_STR ( o.last_op_msg, "Save" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a2, &o, err, sizeof ( err ) ), "ok ok" );
    TEST_ASSERT_EQ_INT ( o.last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_STR ( o.last_op_msg, "Put 3 files" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a3, &o, err, sizeof ( err ) ), "colon in text ok" );
    TEST_ASSERT_EQ_STR ( o.last_op_msg, "A:B" );
    TEST_ASSERT ( mzdisk_shot_parse ( 5, a4, &o, err, sizeof ( err ) ), "default ok" );
    TEST_ASSERT_EQ_INT ( o.last_op_status, LAST_OP_NONE );
    TEST_ASSERT_EQ_STR ( o.last_op_msg, "" );
    return 0;
}


/**
 * @brief Chybné hodnoty --shot-last-op a ok:TEXT bez --shot-open vrací false s err.
 *
 * failed:TEXT bez --shot-open je povolené (okno bez disku po neúspěšném
 * otevření), viz test_shot_last_op_failed_without_open().
 */
static int test_shot_last_op_errors ( void )
{
    static char long_text[MZDISK_SHOT_LAST_OP_MSG_MAX + 8];
    static char max_text[MZDISK_SHOT_LAST_OP_MSG_MAX + 8];
    char *vals[] = { "error:Save", "failed", "failed:", ":Save", "none:Save", long_text };
    char *no_open[] = { "mzdisk", "--shot-out", "x.png", "--shot-last-op", "ok:Save" };
    char *ok_max[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png",
                       "--shot-last-op", max_text };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    /* "failed:" + MZDISK_SHOT_LAST_OP_MSG_MAX znaků = o jeden znak víc, než se vejde */
    strcpy ( long_text, "failed:" );
    memset ( long_text + 7, 'a', MZDISK_SHOT_LAST_OP_MSG_MAX );
    long_text[7 + MZDISK_SHOT_LAST_OP_MSG_MAX] = '\0';
    /* nejdelší přijatý TEXT má MZDISK_SHOT_LAST_OP_MSG_MAX - 1 znaků */
    strcpy ( max_text, "ok:" );
    memset ( max_text + 3, 'a', MZDISK_SHOT_LAST_OP_MSG_MAX - 1 );
    max_text[3 + MZDISK_SHOT_LAST_OP_MSG_MAX - 1] = '\0';

    for ( size_t i = 0; i < sizeof ( vals ) / sizeof ( vals[0] ); i++ ) {
        char *argv[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png",
                         "--shot-last-op", vals[i] };
        err[0] = '\0';
        TEST_ASSERT ( !mzdisk_shot_parse ( 7, argv, &o, err, sizeof ( err ) ), "must fail" );
        TEST_ASSERT ( err[0] != '\0', "err set" );
    }
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, no_open, &o, err, sizeof ( err ) ), "ok without open fails" );
    TEST_ASSERT ( err[0] != '\0', "err set no open" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, ok_max, &o, err, sizeof ( err ) ), "max length ok" );
    TEST_ASSERT_EQ_INT ( (int) strlen ( o.last_op_msg ), MZDISK_SHOT_LAST_OP_MSG_MAX - 1 );
    return 0;
}


/**
 * @brief --shot-last-op failed:TEXT bez --shot-open: stav okna bez disku po
 *        neúspěšném otevření (stavový řádek "Open - FAILED").
 */
static int test_shot_last_op_failed_without_open ( void )
{
    char *argv[] = { "mzdisk", "--shot-out", "x.png", "--shot-last-op", "failed:Open" };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    TEST_ASSERT ( mzdisk_shot_parse ( 5, argv, &o, err, sizeof ( err ) ), "failed without open ok" );
    TEST_ASSERT_EQ_STR ( err, "" );
    TEST_ASSERT_EQ_INT ( o.last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_STR ( o.last_op_msg, "Open" );
    TEST_ASSERT_EQ_STR ( o.dsk_path, "" );
    return 0;
}


/** @brief Volba --shot-hover: nav:JMÉNO a recent:N (od 1), výchozí NONE. */
static int test_shot_hover ( void )
{
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png",
                   "--shot-hover", "nav:map" };
    char *a2[] = { "mzdisk", "--shot-hover", "recent:2", "--shot-out", "x.png",
                   "--shot-recent", "one.dsk", "--shot-recent", "two.dsk" };
    char *a3[] = { "mzdisk", "--shot-out", "x.png" };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    TEST_ASSERT ( mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "nav ok" );
    TEST_ASSERT_EQ_INT ( o.hover, MZDISK_SHOT_HOVER_NAV );
    TEST_ASSERT_EQ_INT ( o.hover_index, MZDISK_TAB_BLOCK_MAP );
    TEST_ASSERT ( mzdisk_shot_parse ( 9, a2, &o, err, sizeof ( err ) ), "recent ok" );
    TEST_ASSERT_EQ_INT ( o.hover, MZDISK_SHOT_HOVER_RECENT );
    TEST_ASSERT_EQ_INT ( o.hover_index, 1 );
    TEST_ASSERT ( mzdisk_shot_parse ( 3, a3, &o, err, sizeof ( err ) ), "default ok" );
    TEST_ASSERT_EQ_INT ( o.hover, MZDISK_SHOT_HOVER_NONE );
    TEST_ASSERT_EQ_INT ( o.hover_index, -1 );
    return 0;
}


/**
 * @brief Chybné cíle --shot-hover a porušené závislosti vrací false s err.
 *
 * Případy s diskem mají --shot-open, případy recent jsou bez disku se dvěma
 * volbami --shot-recent; navíc nav bez --shot-open a recent s --shot-open.
 */
static int test_shot_hover_errors ( void )
{
    char *with_disk[] = { "nav:foo", "nav:", "foo:1", "map", "" };
    char *no_disk[] = { "recent:0", "recent:3", "recent:x", "recent:", "recent:2x",
                        "recent:-1", "recent:99999999999" };
    char *nav_no_open[] = { "mzdisk", "--shot-out", "x.png", "--shot-hover", "nav:map" };
    char *recent_open[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png",
                            "--shot-recent", "one.dsk", "--shot-hover", "recent:1" };
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";

    for ( size_t i = 0; i < sizeof ( with_disk ) / sizeof ( with_disk[0] ); i++ ) {
        char *argv[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "x.png",
                         "--shot-hover", with_disk[i] };
        err[0] = '\0';
        TEST_ASSERT ( !mzdisk_shot_parse ( 7, argv, &o, err, sizeof ( err ) ), "disk case must fail" );
        TEST_ASSERT ( err[0] != '\0', "err set disk case" );
    }
    for ( size_t i = 0; i < sizeof ( no_disk ) / sizeof ( no_disk[0] ); i++ ) {
        char *argv[] = { "mzdisk", "--shot-out", "x.png", "--shot-recent", "one.dsk",
                         "--shot-recent", "two.dsk", "--shot-hover", no_disk[i] };
        err[0] = '\0';
        TEST_ASSERT ( !mzdisk_shot_parse ( 9, argv, &o, err, sizeof ( err ) ), "recent case must fail" );
        TEST_ASSERT ( err[0] != '\0', "err set recent case" );
    }
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, nav_no_open, &o, err, sizeof ( err ) ), "nav without open fails" );
    TEST_ASSERT ( err[0] != '\0', "err set nav" );
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 9, recent_open, &o, err, sizeof ( err ) ), "recent with open fails" );
    TEST_ASSERT ( err[0] != '\0', "err set recent open" );
    return 0;
}


/** @brief mzdisk_shot_modal_from_name: osm jmen vzorových modálů, NULL a neznámé jméno. */
static int test_shot_modal_names ( void )
{
    static const char *names[] = { "confirm", "exists", "error", "rename", "unsaved", "delete", "exit", "message" };
    for ( int i = 0; i < 8; i++ ) {
        TEST_ASSERT_EQ_INT ( mzdisk_shot_modal_from_name ( names[i] ), i + 1 );
    }
    TEST_ASSERT_EQ_INT ( MZDISK_SHOT_MODAL_CONFIRM, 1 );
    TEST_ASSERT_EQ_INT ( MZDISK_SHOT_MODAL_MESSAGE, 8 );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_modal_from_name ( NULL ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_modal_from_name ( "x" ), -1 );
    return 0;
}


/** @brief --shot-modal delete se zapíše do opts.modal; bez volby NONE; neznámé jméno selže. */
static int test_shot_modal_parse ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-modal", "delete", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-modal", "foo", "--shot-out", "a.png" };

    TEST_ASSERT ( mzdisk_shot_parse ( 5, a1, &o, err, sizeof ( err ) ), "parse ok" );
    TEST_ASSERT_EQ_INT ( o.modal, MZDISK_SHOT_MODAL_DELETE );
    TEST_ASSERT ( o.enabled, "enabled" );
    TEST_ASSERT ( mzdisk_shot_parse ( 3, a2, &o, err, sizeof ( err ) ), "default parse ok" );
    TEST_ASSERT_EQ_INT ( o.modal, MZDISK_SHOT_MODAL_NONE );
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a3, &o, err, sizeof ( err ) ), "unknown modal fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    return 0;
}


/** @brief --shot-modal spolu s --shot-dialog se odmítne (jeden snímek, jedno okno). */
static int test_shot_modal_with_dialog_rejected ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *argv[] = { "mzdisk", "--shot-modal", "error", "--shot-dialog", "about", "--shot-out", "a.png" };

    TEST_ASSERT ( !mzdisk_shot_parse ( 7, argv, &o, err, sizeof ( err ) ), "modal + dialog fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    return 0;
}


/** @brief --shot-dialog raw-get vyžaduje --shot-open (okno Raw I/O patří načtenému disku). */
static int test_shot_dialog_raw_requires_open ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-dialog", "raw-get", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-dialog", "raw-get", "--shot-out", "a.png", "--shot-open", "a.dsk" };

    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a1, &o, err, sizeof ( err ) ), "raw-get without open fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a2, &o, err, sizeof ( err ) ), "raw-get with open ok" );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_RAW_GET );
    return 0;
}


/** @brief Nová jména --shot-dialog: raw-put, raw-block, create-lemmings, create-map, create-rules, create-qd, create-qd-blank, qd-order, qd-put-raw, qd-block, dnd-loss, file-changed. */
static int test_shot_dialog_new_names ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "raw-get" ), MZDISK_SHOT_DIALOG_RAW_GET );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "raw-put" ), MZDISK_SHOT_DIALOG_RAW_PUT );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "raw-block" ), MZDISK_SHOT_DIALOG_RAW_BLOCK );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "create-lemmings" ), MZDISK_SHOT_DIALOG_CREATE_LEMMINGS );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "create-map" ), MZDISK_SHOT_DIALOG_CREATE_MAP );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "create-rules" ), MZDISK_SHOT_DIALOG_CREATE_RULES );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "create-qd" ), MZDISK_SHOT_DIALOG_CREATE_QD );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "create-qd-blank" ), MZDISK_SHOT_DIALOG_CREATE_QD_BLANK );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "qd-order" ), MZDISK_SHOT_DIALOG_QD_ORDER );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "qd-put-raw" ), MZDISK_SHOT_DIALOG_QD_PUT_RAW );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "qd-block" ), MZDISK_SHOT_DIALOG_QD_BLOCK );

    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "dnd-loss" ), MZDISK_SHOT_DIALOG_DND_LOSS );

    /* create-* nevyžadují disk, raw-put a raw-block ano */
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-dialog", "create-map", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-dialog", "raw-block", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-dialog", "raw-put", "--shot-out", "a.png" };
    TEST_ASSERT ( mzdisk_shot_parse ( 5, a1, &o, err, sizeof ( err ) ), "create-map without open ok" );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_CREATE_MAP );
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a2, &o, err, sizeof ( err ) ), "raw-block without open fails" );
    char *a_qd[] = { "mzdisk", "--shot-dialog", "qd-order", "--shot-out", "a.png", "--shot-open", "a.qdf" };
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a_qd, &o, err, sizeof ( err ) ), "qd-order without open fails" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a_qd, &o, err, sizeof ( err ) ), err );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_QD_ORDER );
    a_qd[2] = (char *) "dnd-loss";
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a_qd, &o, err, sizeof ( err ) ), "dnd-loss without open fails" );
    TEST_ASSERT_EQ_STR ( err, "--shot-dialog dnd-loss requires --shot-open" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a_qd, &o, err, sizeof ( err ) ), err );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_DND_LOSS );
    a_qd[2] = (char *) "file-changed";
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a_qd, &o, err, sizeof ( err ) ), "file-changed without open fails" );
    TEST_ASSERT_EQ_STR ( err, "--shot-dialog file-changed requires --shot-open" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a_qd, &o, err, sizeof ( err ) ), err );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_FILE_CHANGED );
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a3, &o, err, sizeof ( err ) ), "raw-put without open fails" );
    return 0;
}


/** @brief Jména --shot-dialog nabídky Help: shortcuts a help-menu, obě bez disku. */
static int test_shot_dialog_help_names ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "shortcuts" ), MZDISK_SHOT_DIALOG_SHORTCUTS );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_dialog_from_name ( "help-menu" ), MZDISK_SHOT_DIALOG_HELP_MENU );

    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-dialog", "shortcuts", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-dialog", "help-menu", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-dialog", "shortcuts", "--shot-modal", "error", "--shot-out", "a.png" };
    TEST_ASSERT ( mzdisk_shot_parse ( 5, a1, &o, err, sizeof ( err ) ), "shortcuts without open ok" );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_SHORTCUTS );
    TEST_ASSERT ( mzdisk_shot_parse ( 5, a2, &o, err, sizeof ( err ) ), "help-menu without open ok" );
    TEST_ASSERT_EQ_INT ( o.dialog, MZDISK_SHOT_DIALOG_HELP_MENU );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a3, &o, err, sizeof ( err ) ), "shortcuts + modal fails" );
    return 0;
}


/** @brief --shot-select "3,4,5" dá tři indexy v pořadí zadání. */
static int test_shot_select_parse ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *argv[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-select", "3,4,5", "--shot-out", "a.png" };

    TEST_ASSERT ( mzdisk_shot_parse ( 7, argv, &o, err, sizeof ( err ) ), "parse ok" );
    TEST_ASSERT_EQ_INT ( o.select_count, 3 );
    TEST_ASSERT_EQ_INT ( o.select[0], 3 );
    TEST_ASSERT_EQ_INT ( o.select[1], 4 );
    TEST_ASSERT_EQ_INT ( o.select[2], 5 );
    return 0;
}


/** @brief Neplatný seznam --shot-select: nečíslo, prázdná položka, víc než 16 položek, bez --shot-open. */
static int test_shot_select_invalid ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-select", "x", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-select", "1,,2", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-select", "0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16",
                   "--shot-out", "a.png" };
    char *a4[] = { "mzdisk", "--shot-select", "1", "--shot-out", "a.png" };

    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "x fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a2, &o, err, sizeof ( err ) ), "1,,2 fails" );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a3, &o, err, sizeof ( err ) ), "17 items fail" );
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a4, &o, err, sizeof ( err ) ), "select without open fails" );
    return 0;
}


/** @brief --shot-filter zkopíruje text filtru; výchozí je prázdný. */
static int test_shot_filter_parse ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-filter", "XYZ", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-out", "a.png" };

    TEST_ASSERT ( mzdisk_shot_parse ( 3, a2, &o, err, sizeof ( err ) ), "default ok" );
    TEST_ASSERT_EQ_STR ( o.filter, "" );
    TEST_ASSERT_EQ_INT ( o.cpm_user, -2 );
    TEST_ASSERT_EQ_INT ( o.detail, -1 );
    TEST_ASSERT_EQ_INT ( o.select_count, 0 );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "filter ok" );
    TEST_ASSERT_EQ_STR ( o.filter, "XYZ" );
    return 0;
}


/** @brief --shot-user přijme 0 až 15, 16 a nečíslo odmítne. */
static int test_shot_user_range ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-user", "15", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-user", "16", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-user", "-1", "--shot-out", "a.png" };

    TEST_ASSERT ( mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "15 ok" );
    TEST_ASSERT_EQ_INT ( o.cpm_user, 15 );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a2, &o, err, sizeof ( err ) ), "16 fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a3, &o, err, sizeof ( err ) ), "-1 fails" );
    return 0;
}


/** @brief --shot-map-select BLOCK: 0 až 4095, výchozí -1, jiná hodnota a chybějící --shot-open je chyba. */
static int test_shot_map_select_parse ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a0[] = { "mzdisk", "--shot-out", "a.png" };
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-map-select", "57", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-map-select", "4096", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-map-select", "x1", "--shot-out", "a.png" };
    char *a4[] = { "mzdisk", "--shot-map-select", "5", "--shot-out", "a.png" };
    char *a5[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-map-select", "4095", "--shot-out", "a.png" };

    TEST_ASSERT ( mzdisk_shot_parse ( 3, a0, &o, err, sizeof ( err ) ), "default ok" );
    TEST_ASSERT_EQ_INT ( o.map_select, -1 );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "57 ok" );
    TEST_ASSERT_EQ_INT ( o.map_select, 57 );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a5, &o, err, sizeof ( err ) ), "4095 ok" );
    TEST_ASSERT_EQ_INT ( o.map_select, 4095 );
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a2, &o, err, sizeof ( err ) ), "4096 fails" );
    char expect[96];
    snprintf ( expect, sizeof ( expect ), "Invalid --shot-map-select (expected 0 to %d): 4096", MZDISK_SHOT_MAP_BLOCK_MAX );
    TEST_ASSERT_EQ_STR ( err, expect );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a3, &o, err, sizeof ( err ) ), "not a number fails" );
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a4, &o, err, sizeof ( err ) ), "requires --shot-open" );
    TEST_ASSERT ( strstr ( err, "--shot-open" ) != NULL, "message names --shot-open" );
    return 0;
}


/** @brief --shot-hex edit|edit-high|block|find|range|unsaved|cursor:N (N 0 až 8191); jiná hodnota a chybějící --shot-open je chyba. */
static int test_shot_hex_option ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a0[] = { "mzdisk", "--shot-out", "a.png" };
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-hex", "edit", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-hex", "block", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-hex", "cursor:52", "--shot-out", "a.png" };
    char *a4[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-hex", "cursor:abc", "--shot-out", "a.png" };
    char *a5[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-hex", "view", "--shot-out", "a.png" };
    char *a6[] = { "mzdisk", "--shot-hex", "edit", "--shot-out", "a.png" };
    char *a7[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-hex", "cursor:8192", "--shot-out", "a.png" };
    char *a8[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-hex", "edit-high", "--shot-out", "a.png" };
    int pos = -1;

    TEST_ASSERT ( mzdisk_shot_parse ( 3, a0, &o, err, sizeof ( err ) ), "default ok" );
    TEST_ASSERT_EQ_STR ( o.hex, "" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "edit ok" );
    TEST_ASSERT_EQ_STR ( o.hex, "edit" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a8, &o, err, sizeof ( err ) ), "edit-high ok" );
    TEST_ASSERT_EQ_STR ( o.hex, "edit-high" );
    TEST_ASSERT ( !mzdisk_shot_hex_cursor ( "edit-high", NULL ), "edit-high is not a cursor" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a2, &o, err, sizeof ( err ) ), "block ok" );
    TEST_ASSERT_EQ_STR ( o.hex, "block" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a3, &o, err, sizeof ( err ) ), "cursor:52 ok" );
    TEST_ASSERT ( mzdisk_shot_hex_cursor ( o.hex, &pos ), "cursor value parses" );
    TEST_ASSERT_EQ_INT ( pos, 52 );
    TEST_ASSERT ( !mzdisk_shot_hex_cursor ( "edit", NULL ), "edit is not a cursor" );
    /* stavy Hexdumpu Quick Disku */
    static char s_find[] = "find", s_range[] = "range", s_unsaved[] = "unsaved";
    char *const qd[3] = { s_find, s_range, s_unsaved };
    for ( int i = 0; i < 3; i++ ) {
        char *q[] = { "mzdisk", "--shot-open", "a.qdf", "--shot-hex", qd[i], "--shot-out", "a.png" };
        TEST_ASSERT ( mzdisk_shot_parse ( 7, q, &o, err, sizeof ( err ) ), "Quick Disk state ok" );
        TEST_ASSERT_EQ_STR ( o.hex, qd[i] );
    }
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a4, &o, err, sizeof ( err ) ), "cursor:abc fails" );
    TEST_ASSERT_EQ_STR ( err, "Invalid --shot-hex (expected edit, edit-high, edit-pending, block, find, range, unsaved or cursor:N): cursor:abc" );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a5, &o, err, sizeof ( err ) ), "unknown state fails" );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a7, &o, err, sizeof ( err ) ), "cursor over 8191 fails" );
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a6, &o, err, sizeof ( err ) ), "requires --shot-open" );
    TEST_ASSERT_EQ_STR ( err, "--shot-hex requires --shot-open" );
    return 0;
}


/** @brief --shot-hex edit-pending (M3 D6: editace s odloženým přepočtem) vyžaduje --shot-open. */
static int test_shot_parse_hex_edit_pending ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-hex", "edit-pending", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-hex", "edit-pending", "--shot-out", "a.png" };

    TEST_ASSERT ( mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "edit-pending ok" );
    TEST_ASSERT_EQ_STR ( o.hex, "edit-pending" );
    TEST_ASSERT ( !mzdisk_shot_hex_cursor ( "edit-pending", NULL ), "edit-pending is not a cursor" );
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a2, &o, err, sizeof ( err ) ), "requires --shot-open" );
    TEST_ASSERT_EQ_STR ( err, "--shot-hex requires --shot-open" );
    return 0;
}


/**
 * @brief --shot-charset: platný kód s --shot-open přijat a převeden na kódování
 *        jmen i Hexdumpu, neznámý kód a volba bez --shot-open jsou chyba.
 */
static int test_shot_parse_charset ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-charset", "eu-cg1", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-charset", "eu-cg3", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-charset", "eu-cg1", "--shot-out", "a.png" };
    char *a4[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-out", "a.png" };
    int name_cs = 0, hex_cs = 0;

    TEST_ASSERT ( mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "eu-cg1 ok" );
    TEST_ASSERT_EQ_STR ( o.charset, "eu-cg1" );
    TEST_ASSERT ( mzdisk_shot_charset_lookup ( o.charset, &name_cs, &hex_cs ), "eu-cg1 lookup" );
    TEST_ASSERT_EQ_INT ( name_cs, MZDSK_NAME_CHARSET_EU_CG1 );
    TEST_ASSERT_EQ_INT ( hex_cs, HEXDUMP_CHARSET_SHARPMZ_EU_CG1 );

    /* raw mění jen Hexdump, jména zůstanou výchozí (-1 = beze změny) */
    TEST_ASSERT ( mzdisk_shot_charset_lookup ( "raw", &name_cs, &hex_cs ), "raw lookup" );
    TEST_ASSERT_EQ_INT ( name_cs, -1 );
    TEST_ASSERT_EQ_INT ( hex_cs, HEXDUMP_CHARSET_RAW );
    TEST_ASSERT ( mzdisk_shot_charset_lookup ( "jp-ascii", &name_cs, &hex_cs ), "jp-ascii lookup" );
    TEST_ASSERT_EQ_INT ( name_cs, MZDSK_NAME_CHARSET_JP_ASCII );
    TEST_ASSERT_EQ_INT ( hex_cs, HEXDUMP_CHARSET_SHARPMZ_JP_ASCII );
    TEST_ASSERT ( !mzdisk_shot_charset_lookup ( NULL, &name_cs, &hex_cs ), "NULL lookup fails" );

    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a2, &o, err, sizeof ( err ) ), "eu-cg3 fails" );
    TEST_ASSERT ( strstr ( err, "Invalid --shot-charset" ) != NULL, "error text" );
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a3, &o, err, sizeof ( err ) ), "requires --shot-open" );
    TEST_ASSERT_EQ_STR ( err, "--shot-charset requires --shot-open" );
    TEST_ASSERT ( mzdisk_shot_parse ( 5, a4, &o, err, sizeof ( err ) ), "default parse ok" );
    TEST_ASSERT_EQ_STR ( o.charset, "" );
    return 0;
}


/** @brief --shot-detail on|off; jiná hodnota je chyba. */
static int test_shot_detail_parse ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-detail", "on", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-detail", "off", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-detail", "yes", "--shot-out", "a.png" };

    TEST_ASSERT ( mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "on ok" );
    TEST_ASSERT_EQ_INT ( o.detail, 1 );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a2, &o, err, sizeof ( err ) ), "off ok" );
    TEST_ASSERT_EQ_INT ( o.detail, 0 );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a3, &o, err, sizeof ( err ) ), "yes fails" );
    return 0;
}


/** @brief --shot-modal attributes vyžaduje --shot-open a výběr aspoň 2 souborů. */
static int test_shot_modal_attributes_requires_select ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-modal", "attributes", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-modal", "attributes", "--shot-select", "1",
                   "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-modal", "attributes", "--shot-select", "3,4",
                   "--shot-out", "a.png" };
    char *a4[] = { "mzdisk", "--shot-modal", "attributes", "--shot-out", "a.png" };

    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a1, &o, err, sizeof ( err ) ), "no select fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    TEST_ASSERT ( !mzdisk_shot_parse ( 9, a2, &o, err, sizeof ( err ) ), "one selected fails" );
    TEST_ASSERT ( mzdisk_shot_parse ( 9, a3, &o, err, sizeof ( err ) ), "two selected ok" );
    TEST_ASSERT_EQ_INT ( o.modal, MZDISK_SHOT_MODAL_ATTRIBUTES );
    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a4, &o, err, sizeof ( err ) ), "without open fails" );
    return 0;
}


/** @brief Jména --shot-maint: repair-ok, check-err, defrag-ok, defrag-fail, format-ok, qd-check, qd-convert, qd-format, qd-format-ok, qd-compact, qd-recover, qd-expert -> 1 až 12; neznámé -> -1. */
static int test_shot_maint_names ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "repair-ok" ), MZDISK_SHOT_MAINT_REPAIR_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "check-err" ), MZDISK_SHOT_MAINT_CHECK_ERR );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "defrag-ok" ), MZDISK_SHOT_MAINT_DEFRAG_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "defrag-fail" ), MZDISK_SHOT_MAINT_DEFRAG_FAIL );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "format-ok" ), MZDISK_SHOT_MAINT_FORMAT_OK );
    TEST_ASSERT_EQ_INT ( MZDISK_SHOT_MAINT_REPAIR_OK, 1 );
    TEST_ASSERT_EQ_INT ( MZDISK_SHOT_MAINT_FORMAT_OK, 5 );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "qd-check" ), MZDISK_SHOT_MAINT_QD_CHECK );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "qd-convert" ), MZDISK_SHOT_MAINT_QD_CONVERT );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "qd-format" ), MZDISK_SHOT_MAINT_QD_FORMAT );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "qd-format-ok" ), MZDISK_SHOT_MAINT_QD_FORMAT_OK );
    TEST_ASSERT_EQ_INT ( MZDISK_SHOT_MAINT_QD_FORMAT_OK, 9 );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "qd-compact" ), MZDISK_SHOT_MAINT_QD_COMPACT );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "qd-recover" ), MZDISK_SHOT_MAINT_QD_RECOVER );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "qd-expert" ), MZDISK_SHOT_MAINT_QD_EXPERT );
    TEST_ASSERT_EQ_INT ( MZDISK_SHOT_MAINT_QD_EXPERT, 12 );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( "x" ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_shot_maint_from_name ( NULL ), -1 );
    return 0;
}


/** @brief --shot-busy (bez hodnoty) vyžaduje --shot-open; výchozí false. */
static int test_shot_busy_requires_open ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-busy", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-busy", "--shot-tab", "dir", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-out", "a.png" };

    TEST_ASSERT ( mzdisk_shot_parse ( 3, a3, &o, err, sizeof ( err ) ), "default ok" );
    TEST_ASSERT ( !o.busy, "default busy false" );
    TEST_ASSERT_EQ_INT ( o.maint, MZDISK_SHOT_MAINT_NONE );
    TEST_ASSERT ( !mzdisk_shot_parse ( 4, a1, &o, err, sizeof ( err ) ), "busy without open fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    TEST_ASSERT ( mzdisk_shot_parse ( 8, a2, &o, err, sizeof ( err ) ), "busy with open ok" );
    TEST_ASSERT ( o.busy, "busy" );
    TEST_ASSERT ( o.enabled, "enabled" );
    TEST_ASSERT_EQ_INT ( o.tab, MZDISK_TAB_FS_DIR );
    return 0;
}


/** @brief --shot-maint NAME vyžaduje --shot-open, neplatné jméno je chyba, nejde s --shot-busy. */
static int test_shot_maint_requires_open ( void )
{
    st_MZDISK_SHOT_OPTS o;
    char err[128] = "";
    char *a1[] = { "mzdisk", "--shot-maint", "format-ok", "--shot-out", "a.png" };
    char *a2[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-maint", "defrag-fail", "--shot-out", "a.png" };
    char *a3[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-maint", "bogus", "--shot-out", "a.png" };
    char *a4[] = { "mzdisk", "--shot-open", "a.dsk", "--shot-maint", "defrag-ok", "--shot-busy",
                   "--shot-out", "a.png" };

    TEST_ASSERT ( !mzdisk_shot_parse ( 5, a1, &o, err, sizeof ( err ) ), "maint without open fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    TEST_ASSERT ( mzdisk_shot_parse ( 7, a2, &o, err, sizeof ( err ) ), "maint with open ok" );
    TEST_ASSERT_EQ_INT ( o.maint, MZDISK_SHOT_MAINT_DEFRAG_FAIL );
    TEST_ASSERT ( !mzdisk_shot_parse ( 7, a3, &o, err, sizeof ( err ) ), "unknown name fails" );
    err[0] = '\0';
    TEST_ASSERT ( !mzdisk_shot_parse ( 8, a4, &o, err, sizeof ( err ) ), "maint with busy fails" );
    TEST_ASSERT ( err[0] != '\0', "error message set" );
    return 0;
}


int main ( void )
{
    RUN_TEST ( test_shot_parse_full );
    RUN_TEST ( test_shot_parse_defaults );
    RUN_TEST ( test_shot_dialog );
    RUN_TEST ( test_shot_parse_errors );
    RUN_TEST ( test_shot_parse_none );
    RUN_TEST ( test_shot_parse_video_driver );
    RUN_TEST ( test_shot_tab_names );
    RUN_TEST ( test_shot_tab_geometry_edit_alias );
    RUN_TEST ( test_shot_recent_collects );
    RUN_TEST ( test_shot_recent_overflow_rejected );
    RUN_TEST ( test_shot_recent_too_long_rejected );
    RUN_TEST ( test_shot_dirty );
    RUN_TEST ( test_shot_last_op );
    RUN_TEST ( test_shot_last_op_errors );
    RUN_TEST ( test_shot_last_op_failed_without_open );
    RUN_TEST ( test_shot_hover );
    RUN_TEST ( test_shot_hover_errors );
    RUN_TEST ( test_shot_modal_names );
    RUN_TEST ( test_shot_modal_parse );
    RUN_TEST ( test_shot_modal_with_dialog_rejected );
    RUN_TEST ( test_shot_dialog_raw_requires_open );
    RUN_TEST ( test_shot_dialog_new_names );
    RUN_TEST ( test_shot_dialog_help_names );
    RUN_TEST ( test_shot_select_parse );
    RUN_TEST ( test_shot_select_invalid );
    RUN_TEST ( test_shot_filter_parse );
    RUN_TEST ( test_shot_user_range );
    RUN_TEST ( test_shot_detail_parse );
    RUN_TEST ( test_shot_map_select_parse );
    RUN_TEST ( test_shot_hex_option );
    RUN_TEST ( test_shot_parse_hex_edit_pending );
    RUN_TEST ( test_shot_parse_charset );
    RUN_TEST ( test_shot_modal_attributes_requires_select );
    RUN_TEST ( test_shot_maint_names );
    RUN_TEST ( test_shot_busy_requires_open );
    RUN_TEST ( test_shot_maint_requires_open );
    TEST_SUMMARY();
}
