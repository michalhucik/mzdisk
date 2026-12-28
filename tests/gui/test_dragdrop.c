/**
 * @file test_dragdrop.c
 * @brief Testy dnd_transfer_file - přenos souboru mezi sessions.
 *
 * Testuje same-FS (FSMZ->FSMZ) i cross-FS (FSMZ->CPM) přenos
 * přes dočasný MZF soubor, včetně copy a move variant.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include "test_framework.h"

#include "disk_session.h"
#include "dragdrop.h"
#include "config.h"
#include "panels/panel_fsmz.h"
#include "panels/panel_cpm.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"
#include "libs/mzf/mzf.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "bg_job_test_backend.h"
#include "fx_qd.h"
#include "fx_dnd.h"
#include "panels/panel_qd.h"
#include "dialogs.h"
#include "i18n.h"


/* ===================================================================
 *  Testy
 * =================================================================== */


/** @brief NULL arguments - ochrana. */
static int test_dnd_null_args ( void )
{
    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( NULL, 0, NULL, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( err[0] != '\0', "err_msg should be populated" );
    return 0;
}


/** @brief Same-FS FSMZ -> FSMZ copy. */
static int test_dnd_fsmz_to_fsmz_copy ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/src.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/dst.dsk", s_tmpdir );

    uint8_t body[] = { 0xde, 0xad, 0xbe, 0xef, 0x42, 0x00, 0xff };
    if ( create_fsmz_with_file ( src, "HELLO", body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "create src" );
    if ( create_empty_fsmz ( dst ) != EXIT_SUCCESS )
        TEST_FAIL ( "create dst" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );

    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_src );
    TEST_ASSERT_NOT_NULL ( s_dst );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 0 );

    /* copy */
    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_dst->is_dirty, 1 );
    TEST_ASSERT_EQ_INT ( s_src->is_dirty, 0 );  /* copy nemění zdroj */

    /* reload panelů a ověřit, že cíl má soubor a zdroj ho zachoval */
    mzdisk_session_reload_panels ( s_dst );
    mzdisk_session_reload_panels ( s_src );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Same-FS FSMZ -> FSMZ move (soubor se ze zdroje smaže). */
static int test_dnd_fsmz_to_fsmz_move ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/src.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/dst.dsk", s_tmpdir );

    uint8_t body[] = { 0x01, 0x02, 0x03, 0x04 };
    if ( create_fsmz_with_file ( src, "MOVE", body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "create src" );
    if ( create_empty_fsmz ( dst ) != EXIT_SUCCESS )
        TEST_FAIL ( "create dst" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, true,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_src->is_dirty, 1 );  /* move změní zdroj */
    TEST_ASSERT_EQ_INT ( s_dst->is_dirty, 1 );

    mzdisk_session_reload_panels ( s_src );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 0 );  /* zdroj prázdný po move */
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Cross-FS FSMZ -> CP/M copy. */
static int test_dnd_fsmz_to_cpm_copy ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/src.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/dst.dsk", s_tmpdir );

    uint8_t body[] = { 'H', 'i', '!', '\n' };
    if ( create_fsmz_with_file ( src, "X", body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "create src" );
    if ( create_empty_cpm ( dst ) != EXIT_SUCCESS )
        TEST_FAIL ( "create dst" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->detect_result.type, MZDSK_FS_FSMZ );
    TEST_ASSERT_EQ_INT ( s_dst->detect_result.type, MZDSK_FS_CPM );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_dst->is_dirty, 1 );

    /* Po reloadu má CP/M cíl 1 soubor */
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Index mimo rozsah = INVALID_PARAM, cíl beze změny. */
static int test_dnd_invalid_index ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/s.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/d.dsk", s_tmpdir );

    uint8_t body[] = { 1, 2, 3 };
    create_fsmz_with_file ( src, "A", body, sizeof ( body ) );
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 99, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( s_dst->is_dirty, 0 );  /* cíl se nezměnil */

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief fill_payload z single-klik (clicked není v selected). */
static int test_dnd_fill_payload_single ( void )
{
    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    bool sel[5] = { false, false, false, false, false };

    /* ne-selected klik -> jen clicked index */
    dnd_fill_payload ( &p, 42, MZDSK_FS_FSMZ, 3, sel, 5 );
    TEST_ASSERT_EQ_INT ( (int) p.source_session_id, 42 );
    TEST_ASSERT_EQ_INT ( p.fs_type, MZDSK_FS_FSMZ );
    TEST_ASSERT_EQ_INT ( p.count, 1 );
    TEST_ASSERT_EQ_INT ( p.file_indices[0], 3 );
    return 0;
}


/** @brief fill_payload z multi-select (clicked je v selected). */
static int test_dnd_fill_payload_multi ( void )
{
    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    bool sel[6] = { true, false, true, false, true, false };

    /* clicked=2 je vybraný -> všechny selected (0, 2, 4) */
    dnd_fill_payload ( &p, 7, MZDSK_FS_CPM, 2, sel, 6 );
    TEST_ASSERT_EQ_INT ( p.count, 3 );
    TEST_ASSERT_EQ_INT ( p.file_indices[0], 0 );
    TEST_ASSERT_EQ_INT ( p.file_indices[1], 2 );
    TEST_ASSERT_EQ_INT ( p.file_indices[2], 4 );

    /* clicked=1 není vybraný -> jen clicked */
    dnd_fill_payload ( &p, 7, MZDSK_FS_CPM, 1, sel, 6 );
    TEST_ASSERT_EQ_INT ( p.count, 1 );
    TEST_ASSERT_EQ_INT ( p.file_indices[0], 1 );
    return 0;
}


/** @brief Multi-file transfer: 2 FSMZ soubory -> prázdný FSMZ. */
static int test_dnd_multi_transfer ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/ms.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/md.dsk", s_tmpdir );

    uint8_t b1[] = { 0xaa };
    uint8_t b2[] = { 0xbb, 0xcc };
    create_fsmz_with_file ( src, "A", b1, sizeof ( b1 ) );
    /* do téhož souboru dopíšeme další MZF */
    {
        /* static: nesmí být na stacku vedle vnější mgr */
        static st_MZDISK_SESSION_MANAGER m; mzdisk_session_manager_init ( &m );
        mzdisk_session_open ( &m, src );
        char mp[600];
        snprintf ( mp, sizeof ( mp ), "%s.2.mzf", src );
        make_mzf_file ( mp, 0x01, "B", b2, sizeof ( b2 ) );
        panel_fsmz_put_file ( &mzdisk_session_get_active ( &m )->disc, mp );
        mzdisk_session_save ( mzdisk_session_get_active ( &m ) );
        mzdisk_session_close_all ( &m );
        remove ( mp );
    }
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 2 );

    /* zavolat dnd_handle_drop přímo s multi-payloadem */
    dnd_init ( &mgr );
    st_DND_FILE_PAYLOAD payload;
    memset ( &payload, 0, sizeof ( payload ) );
    payload.source_session_id = s_src->id;
    payload.fs_type = MZDSK_FS_FSMZ;
    payload.count = 2;
    payload.file_indices[0] = 0;
    payload.file_indices[1] = 1;

    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &payload, s_dst->id, false,
                                        MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 2 );  /* oba zkopírovány */
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 2 );  /* copy - zdroj zachován */
    /* stavový řádek: msgid "DnD Copy" a počty zvlášť (D6), text skládá session */
    TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Copy" );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_done, 2 );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_total, 2 );
    char op_text[128];
    mzdisk_session_last_op_text ( s_dst, op_text, sizeof ( op_text ) );
    TEST_ASSERT_EQ_STR ( op_text, "DnD Copy (2/2) - OK" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief End-to-end multi-select: selected[] -> dnd_fill_payload -> dnd_handle_drop.
 *
 * Simuluje přesně to, co dělá GUI: uživatel označí checkboxem víc souborů
 * (selected[]), pustí drag, payload se naplní přes dnd_fill_payload a drop
 * projde handle_drop. Tento test odhalí potenciální rozpor mezi
 * fill_payload a skutečným chováním drop handleru.
 */
static int test_dnd_multi_select_end_to_end ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/es.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/ed.dsk", s_tmpdir );

    /* vytvořit FSMZ src se 3 soubory */
    uint8_t b1[] = { 1 };
    create_fsmz_with_file ( src, "A", b1, sizeof ( b1 ) );
    {
        static st_MZDISK_SESSION_MANAGER m;
        mzdisk_session_manager_init ( &m );
        mzdisk_session_open ( &m, src );
        char mp[600];
        for ( int k = 0; k < 2; k++ ) {
            snprintf ( mp, sizeof ( mp ), "%s.%d.mzf", src, k );
            uint8_t body[2] = { (uint8_t) ( 0xB0 + k ), 0 };
            const char *n = ( k == 0 ) ? "B" : "C";
            make_mzf_file ( mp, 0x01, n, body, sizeof ( body ) );
            panel_fsmz_put_file ( &mzdisk_session_get_active ( &m )->disc, mp );
            remove ( mp );
        }
        mzdisk_session_save ( mzdisk_session_get_active ( &m ) );
        mzdisk_session_close_all ( &m );
    }
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 3 );

    dnd_init ( &mgr );

    /* Uživatel označí všechny 3 soubory checkboxem */
    s_src->fsmz_data.selected[0] = true;
    s_src->fsmz_data.selected[1] = true;
    s_src->fsmz_data.selected[2] = true;

    /* Drag-startuje z řádku 0 (který je vybrán) */
    st_DND_FILE_PAYLOAD payload;
    dnd_fill_payload ( &payload, s_src->id, MZDSK_FS_FSMZ,
                        0, s_src->fsmz_data.selected,
                        s_src->fsmz_data.file_count );

    /* Ověř, že payload obsahuje všechny 3 */
    TEST_ASSERT_EQ_INT ( payload.count, 3 );
    TEST_ASSERT_EQ_INT ( payload.file_indices[0], 0 );
    TEST_ASSERT_EQ_INT ( payload.file_indices[1], 1 );
    TEST_ASSERT_EQ_INT ( payload.file_indices[2], 2 );

    /* Drop */
    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &payload, s_dst->id, false,
                                        MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );

    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 3 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Cross-FS multi-select: FSMZ -> prázdný CP/M, 3 soubory najednou.
 */
static int test_dnd_multi_select_cross_fs ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/xs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/xd.dsk", s_tmpdir );

    uint8_t b1[] = { 1 };
    create_fsmz_with_file ( src, "AAA", b1, sizeof ( b1 ) );
    {
        static st_MZDISK_SESSION_MANAGER m;
        mzdisk_session_manager_init ( &m );
        mzdisk_session_open ( &m, src );
        char mp[600];
        const char *names[] = { "BBB", "CCC" };
        for ( int k = 0; k < 2; k++ ) {
            snprintf ( mp, sizeof ( mp ), "%s.%d.mzf", src, k );
            uint8_t body[2] = { (uint8_t) ( 0xC0 + k ), 0 };
            make_mzf_file ( mp, 0x01, names[k], body, sizeof ( body ) );
            panel_fsmz_put_file ( &mzdisk_session_get_active ( &m )->disc, mp );
            remove ( mp );
        }
        mzdisk_session_save ( mzdisk_session_get_active ( &m ) );
        mzdisk_session_close_all ( &m );
    }
    create_empty_cpm ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 3 );
    TEST_ASSERT_EQ_INT ( s_dst->detect_result.type, MZDSK_FS_CPM );

    dnd_init ( &mgr );

    /* Vybrat všechny 3 */
    for ( int i = 0; i < 3; i++ ) s_src->fsmz_data.selected[i] = true;

    st_DND_FILE_PAYLOAD payload;
    dnd_fill_payload ( &payload, s_src->id, MZDSK_FS_FSMZ,
                        0, s_src->fsmz_data.selected,
                        s_src->fsmz_data.file_count );
    TEST_ASSERT_EQ_INT ( payload.count, 3 );

    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &payload, s_dst->id, false,
                                        MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );

    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 3 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Multi-select MOVE: všechny vybrané soubory přeneseny a smazány ze zdroje.
 */
static int test_dnd_multi_select_move ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/mvs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/mvd.dsk", s_tmpdir );

    uint8_t b1[] = { 1 };
    create_fsmz_with_file ( src, "ONE", b1, sizeof ( b1 ) );
    {
        static st_MZDISK_SESSION_MANAGER m;
        mzdisk_session_manager_init ( &m );
        mzdisk_session_open ( &m, src );
        char mp[600];
        snprintf ( mp, sizeof ( mp ), "%s.x.mzf", src );
        uint8_t b2[] = { 2 };
        make_mzf_file ( mp, 0x01, "TWO", b2, sizeof ( b2 ) );
        panel_fsmz_put_file ( &mzdisk_session_get_active ( &m )->disc, mp );
        mzdisk_session_save ( mzdisk_session_get_active ( &m ) );
        mzdisk_session_close_all ( &m );
        remove ( mp );
    }
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 2 );

    dnd_init ( &mgr );

    /* Vybrat oba soubory */
    s_src->fsmz_data.selected[0] = true;
    s_src->fsmz_data.selected[1] = true;

    st_DND_FILE_PAYLOAD payload;
    dnd_fill_payload ( &payload, s_src->id, MZDSK_FS_FSMZ,
                        1, s_src->fsmz_data.selected,
                        s_src->fsmz_data.file_count );
    TEST_ASSERT_EQ_INT ( payload.count, 2 );

    /* Move */
    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &payload, s_dst->id, true,
                                        MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );

    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 0 );   /* zdroj prázdný */
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 2 );   /* cíl má oba */

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief CP/M drop se stejným jménem - RENAME přidá ~1 suffix. */
static int test_dnd_cpm_rename_on_conflict ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/rs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/rd.dsk", s_tmpdir );

    uint8_t body[] = { 'A' };
    create_fsmz_with_file ( src, "DUP", body, sizeof ( body ) );
    create_empty_cpm ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    /* první transfer */
    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );

    /* druhý transfer stejného souboru - FILE_EXISTS -> RENAME */
    r = dnd_transfer_file ( s_src, 0, s_dst, false,
                             MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );  /* oba souborky */

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief CP/M drop se stejným jménem - SKIP vrátí OK bez změny. */
static int test_dnd_cpm_skip_on_conflict ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/ss.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/sd.dsk", s_tmpdir );

    uint8_t body[] = { 'A' };
    create_fsmz_with_file ( src, "DUP", body, sizeof ( body ) );
    create_empty_cpm ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    /* první transfer */
    char err[256];
    dnd_transfer_file ( s_src, 0, s_dst, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );

    /* druhý transfer - SKIP */
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_SKIP, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );  /* SKIP = OK but noop */
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );  /* nepřibyl */

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief FSMZ OVERWRITE: druhý put se stejným jménem přepíše původní.
 */
static int test_dnd_fsmz_overwrite_on_conflict ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/os.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/od.dsk", s_tmpdir );

    uint8_t body[] = { 0x42 };
    create_fsmz_with_file ( src, "DUP", body, sizeof ( body ) );
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    /* první transfer - čistý put */
    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 1 );

    /* druhý transfer se stejným jménem - OVERWRITE smaže existující a zapíše */
    r = dnd_transfer_file ( s_src, 0, s_dst, false,
                             MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 1 );  /* stále 1 (přepsáno) */

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief CP/M OVERWRITE: druhý put se stejným jménem přepíše existující.
 */
static int test_dnd_cpm_overwrite_on_conflict ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/cos.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/cod.dsk", s_tmpdir );

    uint8_t body[] = { 0x11 };
    create_fsmz_with_file ( src, "XXX", body, sizeof ( body ) );
    create_empty_cpm ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    /* první put */
    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );

    /* druhý put - OVERWRITE smaže původní a zapíše znovu */
    r = dnd_transfer_file ( s_src, 0, s_dst, false,
                             MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );  /* přepsáno, ne duplikováno */

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Jméno 8.3 s ~N: vložení, zkrácení na 8 znaků a neplatné vstupy. */
static int test_dnd_name83_suffix ( void )
{
    char out[16];
    TEST_ASSERT ( dnd_name83_suffix ( "HELLO", 1, out, sizeof ( out ) ), "HELLO ~1" );
    TEST_ASSERT_EQ_STR ( out, "HELLO~1" );
    TEST_ASSERT ( dnd_name83_suffix ( "LONGNAME", 1, out, sizeof ( out ) ), "LONGNAME ~1" );
    TEST_ASSERT_EQ_STR ( out, "LONGNA~1" );
    TEST_ASSERT ( dnd_name83_suffix ( "LONGNAME", 12, out, sizeof ( out ) ), "LONGNAME ~12" );
    TEST_ASSERT_EQ_STR ( out, "LONGN~12" );
    TEST_ASSERT ( dnd_name83_suffix ( "AB", DND_RENAME_MAX, out, sizeof ( out ) ), "AB ~99" );
    TEST_ASSERT_EQ_STR ( out, "AB~99" );
    /* zkrácená část nekončí mezerou */
    TEST_ASSERT ( dnd_name83_suffix ( "ABCDE FG", 1, out, sizeof ( out ) ), "ABCDE FG ~1" );
    TEST_ASSERT_EQ_STR ( out, "ABCDE~1" );
    TEST_ASSERT ( dnd_name83_suffix ( "", 3, out, sizeof ( out ) ), "empty ~3" );
    TEST_ASSERT_EQ_STR ( out, "~3" );

    TEST_ASSERT ( !dnd_name83_suffix ( "A", 0, out, sizeof ( out ) ), "n = 0" );
    TEST_ASSERT ( !dnd_name83_suffix ( "A", DND_RENAME_MAX + 1, out, sizeof ( out ) ), "n = 100" );
    TEST_ASSERT ( !dnd_name83_suffix ( NULL, 1, out, sizeof ( out ) ), "NULL name" );
    TEST_ASSERT ( !dnd_name83_suffix ( "A", 1, NULL, sizeof ( out ) ), "NULL out" );
    TEST_ASSERT ( !dnd_name83_suffix ( "A", 1, out, 8 ), "out_size 8" );
    return 0;
}


/**
 * @brief CP/M -> CP/M Rename (bug 2026-12-14-001): HELLO.TXT -> HELLO~1.TXT, pak HELLO~2.TXT.
 *
 * Dříve se ~N přidávalo za příponu v MZF hlavičce, CP/M import ho zahodil
 * a všechny pokusy skončily FILE_EXISTS. Přejmenovaný soubor nese data
 * a atribut R/O zdroje, původní soubor cíle zůstane beze změny.
 */
static int test_dnd_cpm_to_cpm_rename ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/ccs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/ccd.dsk", s_tmpdir );

    const uint8_t src_body[] = { 'S', 'R', 'C', 0x1a };
    const uint8_t dst_body[] = { 'D', 'S', 'T', 0x1a };
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_cpm ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( cpm_add_file ( src, "HELLO", "TXT", 0, MZDSK_CPM_ATTR_READ_ONLY,
                        src_body, sizeof ( src_body ) ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );
    if ( cpm_add_file ( dst, "HELLO", "TXT", 0, 0,
                        dst_body, sizeof ( dst_body ) ) != EXIT_SUCCESS ) TEST_FAIL ( "dst file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );
    const int idx = panel_cpm_find ( &s_dst->cpm_data, "HELLO~1", "TXT", 0 );
    TEST_ASSERT ( idx >= 0, "HELLO~1.TXT in target" );
    TEST_ASSERT ( s_dst->cpm_data.files[idx].read_only != 0, "R/O attribute kept" );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO~1", "TXT", 0,
                                                src_body, sizeof ( src_body ) ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO", "TXT", 0,
                                                dst_body, sizeof ( dst_body ) ), 1 );

    r = dnd_transfer_file ( s_src, 0, s_dst, false,
                             MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 3 );
    TEST_ASSERT ( panel_cpm_find ( &s_dst->cpm_data, "HELLO~2", "TXT", 0 ) >= 0,
                  "HELLO~2.TXT in target" );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Ruční scénář bugu 2026-12-14-001: CP/M -> CP/M v režimu Ask, volba Rename.
 *
 * Dotaz ukáže jméno tak, jak ho vidí cílový FS ("HELLO.TXT", ne "HELLO   .TXT"
 * z MZF hlavičky), Rename uloží HELLO~1.TXT a neotevře chybový modál.
 */
static int test_dnd_ask_rename_cpm_to_cpm ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/acs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/acd.dsk", s_tmpdir );

    const uint8_t body[] = { 'H', 'i', 0x1a };
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_cpm ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( cpm_add_file ( src, "HELLO", "TXT", 0, 0, body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( cpm_add_file ( dst, "HELLO", "TXT", 0, 0, body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_src );
    TEST_ASSERT_NOT_NULL ( s_dst );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_CPM;
    p.count = 1;
    p.file_indices[0] = 0;

    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false,
                                        MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_NOT_NULL ( dnd_get_ask_conflict_name () );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "HELLO.TXT" );

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );

    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error dialog after rename" );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );
    TEST_ASSERT ( panel_cpm_find ( &s_dst->cpm_data, "HELLO~1", "TXT", 0 ) >= 0,
                  "HELLO~1.TXT in target" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief FSMZ -> CP/M Rename u jména s 8 znaky: LONGNAME.COM -> LONGNA~1.COM.
 *
 * Obecný MZF (ftype 01h): CP/M import rozdělí jméno na poslední tečce, ~N se
 * musí vejít do 8 znaků jména, jinak by import příponu ~N zkrátil.
 */
static int test_dnd_fsmz_to_cpm_rename_long_name ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/fls.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/fld.dsk", s_tmpdir );

    const uint8_t body[] = { 0xc3, 0x00, 0x01 };
    if ( create_fsmz_with_file ( src, "LONGNAME.COM", body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "create src" );
    if ( create_empty_cpm ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( cpm_add_file ( dst, "LONGNAME", "COM", 0, 0, body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->detect_result.type, MZDSK_FS_FSMZ );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );
    TEST_ASSERT ( panel_cpm_find ( &s_dst->cpm_data, "LONGNA~1", "COM", 0 ) >= 0,
                  "LONGNA~1.COM in target" );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief CP/M Overwrite v user 3 nesmaže stejnojmenný soubor v user 0.
 *
 * Dříve try_overwrite_in_dst() mazal v CP/M vždy user 0: smazal stejnojmenný
 * soubor v user 0, zápis do user 3 pak narazil na existující soubor a přenos
 * skončil chybou FILE_EXISTS.
 */
static int test_dnd_cpm_overwrite_keeps_user ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/cus.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/cud.dsk", s_tmpdir );

    const uint8_t new_body[] = { 'N', 'E', 'W' };
    const uint8_t old_body[] = { 'O', 'L', 'D' };
    const uint8_t u0_body[] = { 'U', '0', '!' };
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_cpm ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( cpm_add_file ( src, "HELLO", "TXT", 3, 0, new_body, sizeof ( new_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( cpm_add_file ( dst, "HELLO", "TXT", 3, 0, old_body, sizeof ( old_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file user 3" );
    if ( cpm_add_file ( dst, "HELLO", "TXT", 0, 0, u0_body, sizeof ( u0_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file user 0" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );

    /* -1 = user zdroje (3) */
    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO", "TXT", 3,
                                                new_body, sizeof ( new_body ) ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO", "TXT", 0,
                                                u0_body, sizeof ( u0_body ) ), 1 );
    TEST_ASSERT ( panel_cpm_find ( &s_dst->cpm_data, "HELLO~1", "TXT", 3 ) < 0,
                  "no HELLO~1.TXT fallback copy" );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief MRS -> MRS Rename: HELLO.TXT -> HELLO~1.TXT (dříve FILE_EXISTS). */
static int test_dnd_mrs_to_mrs_rename ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/mms.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/mmd.dsk", s_tmpdir );

    const uint8_t body[] = { 0x01, 0x02, 0x03 };
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( mrs_add_file ( src, "HELLO", "TXT", body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( mrs_add_file ( dst, "HELLO", "TXT", body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->detect_result.type, MZDSK_FS_MRS );
    TEST_ASSERT_EQ_INT ( s_dst->detect_result.type, MZDSK_FS_MRS );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 2 );
    TEST_ASSERT_NOT_NULL ( mrs_find ( s_dst, "HELLO", "TXT" ) );
    TEST_ASSERT_NOT_NULL ( mrs_find ( s_dst, "HELLO~1", "TXT" ) );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief MRS -> MRS Overwrite: stejné jméno se přepíše daty zdroje, počet souborů se nezmění. */
static int test_dnd_mrs_overwrite_on_conflict ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/mos.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/mod.dsk", s_tmpdir );

    const uint8_t new_body[] = { 0x0a, 0x0b };
    const uint8_t old_body[] = { 0x5a, 0x5b };
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( mrs_add_file ( src, "HELLO", "TXT", new_body, sizeof ( new_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( mrs_add_file ( dst, "HELLO", "TXT", old_body, sizeof ( old_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "HELLO", "TXT",
                                                new_body, sizeof ( new_body ) ), 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief CP/M -> MRS Rename: jméno z CP/M exportu ("HELLO   .TXT") bez výplně,
 *        HELLO~1.TXT místo "HELLO   ~1" nebo FILE_EXISTS.
 */
static int test_dnd_cpm_to_mrs_rename ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/cms.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/cmd.dsk", s_tmpdir );

    const uint8_t body[] = { 'C', 'P', 'M' };
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( cpm_add_file ( src, "HELLO", "TXT", 0, 0, body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( mrs_add_file ( dst, "HELLO", "TXT", body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->detect_result.type, MZDSK_FS_CPM );
    TEST_ASSERT_EQ_INT ( s_dst->detect_result.type, MZDSK_FS_MRS );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 2 );
    TEST_ASSERT_NOT_NULL ( mrs_find ( s_dst, "HELLO~1", "TXT" ) );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief MRS hlídá jedinečnost jen podle jména: HELLO.TXT narazí na HELLO.BIN.
 *
 * Dotaz ukáže kolidující soubor cíle ("HELLO.BIN"), Overwrite ho najde (hledání
 * bez přípony jako fsmrs_write_file()) a nahradí souborem HELLO.TXT. Dříve
 * Overwrite hledal i podle přípony a skončil "File not found".
 */
static int test_dnd_mrs_ask_overwrite_other_ext ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/mes.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/med.dsk", s_tmpdir );

    const uint8_t new_body[] = { 'T', 'X', 'T' };
    const uint8_t old_body[] = { 'B', 'I', 'N' };
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( mrs_add_file ( src, "HELLO", "TXT", new_body, sizeof ( new_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( mrs_add_file ( dst, "HELLO", "BIN", old_body, sizeof ( old_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_src );
    TEST_ASSERT_NOT_NULL ( s_dst );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_MRS;
    p.count = 1;
    p.file_indices[0] = 0;

    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false,
                                        MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_NOT_NULL ( dnd_get_ask_conflict_name () );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "HELLO.BIN" );

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );

    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error dialog after overwrite" );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );
    TEST_ASSERT ( mrs_find ( s_dst, "HELLO", "BIN" ) == NULL, "HELLO.BIN replaced" );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "HELLO", "TXT",
                                                new_body, sizeof ( new_body ) ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief CP/M soubor s R/O do MRS: přípona bez bitu 7 (atribut CP/M), tedy HELLO.TXT.
 *
 * CP/M export (ftype 0x22) nese atributy v bitu 7 přípony; dříve se dostaly
 * do MRS přípony (bajty D4 58 54).
 */
static int test_dnd_cpm_readonly_to_mrs ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/crs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/crd.dsk", s_tmpdir );

    const uint8_t body[] = { 'R', 'O' };
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( cpm_add_file ( src, "HELLO", "TXT", 0, MZDSK_CPM_ATTR_READ_ONLY,
                        body, sizeof ( body ) ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_dst->detect_result.type, MZDSK_FS_MRS );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "HELLO", "TXT", body, sizeof ( body ) ), 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief CP/M v user 3: Rename uloží HELLO~1.TXT v user 3, Ask s Overwrite přepíše
 *        jen soubor v user 3 a stejnojmenný soubor v user 0 nechá.
 */
static int test_dnd_cpm_user3_rename_and_ask_overwrite ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/c3s.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/c3d.dsk", s_tmpdir );

    const uint8_t new_body[] = { 'N', 'E', 'W' };
    const uint8_t old_body[] = { 'O', 'L', 'D' };
    const uint8_t u0_body[] = { 'U', '0', '!' };
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_cpm ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( cpm_add_file ( src, "HELLO", "TXT", 3, 0, new_body, sizeof ( new_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( cpm_add_file ( dst, "HELLO", "TXT", 3, 0, old_body, sizeof ( old_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file user 3" );
    if ( cpm_add_file ( dst, "HELLO", "TXT", 0, 0, u0_body, sizeof ( u0_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file user 0" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_src );
    TEST_ASSERT_NOT_NULL ( s_dst );
    dnd_init ( &mgr );

    /* Rename v user zdroje (-1 = auto) */
    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 3 );
    TEST_ASSERT ( panel_cpm_find ( &s_dst->cpm_data, "HELLO~1", "TXT", 3 ) >= 0,
                  "HELLO~1.TXT in user 3" );

    /* Ask -> Overwrite */
    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_CPM;
    p.count = 1;
    p.file_indices[0] = 0;
    r = dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error dialog after overwrite" );

    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 3 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO", "TXT", 3,
                                                new_body, sizeof ( new_body ) ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO", "TXT", 0,
                                                u0_body, sizeof ( u0_body ) ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Puštění do vlastního okna se ignoruje (OK, disk beze změny, bez modálu).
 *
 * Dříve přesun s Overwrite do stejného okna soubor smazal jako konflikt,
 * zapsal znovu a smazal jako zdroj přesunu: na disku nezůstalo nic.
 */
static int test_dnd_same_window_drop_ignored ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/sw.dsk", s_tmpdir );

    const uint8_t body[] = { 'K', 'E', 'E', 'P' };
    if ( create_empty_cpm ( dsk ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( cpm_add_file ( dsk, "HELLO", "TXT", 3, 0, body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dsk ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    TEST_ASSERT_NOT_NULL ( s );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s->id;
    p.fs_type = MZDSK_FS_CPM;
    p.count = 1;
    p.file_indices[0] = 0;

    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s->id, true, MZDSK_EXPORT_DUP_OVERWRITE, -1,
                                        err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( s->is_dirty, 0 );
    TEST_ASSERT ( !s->error_dialog.open, "no error dialog" );
    mzdisk_session_reload_panels ( s );
    TEST_ASSERT_EQ_INT ( s->cpm_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "HELLO", "TXT", 3, body, sizeof ( body ) ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief ASK flow: první konflikt suspendne, user_chose_ask(OVERWRITE)
 *        přepíše a pokračuje.
 */
static int test_dnd_ask_overwrite ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/as.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/ad.dsk", s_tmpdir );

    uint8_t body[] = { 0x55 };
    create_fsmz_with_file ( src, "ASK", body, sizeof ( body ) );
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    dnd_init ( &mgr );

    /* Nejdřív naplníme cíl souborem (bez ASK, standardní put). */
    char err[256];
    dnd_transfer_file ( s_src, 0, s_dst, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 1 );

    /* Druhý drop s ASK mode na stejný soubor */
    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_FSMZ;
    p.count = 1;
    p.file_indices[0] = 0;

    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false,
                                        MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );  /* ASK suspended = OK (pending) */
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_INT ( dnd_get_ask_remaining_count (), 1 );
    TEST_ASSERT_NOT_NULL ( dnd_get_ask_conflict_name () );

    /* User klikne Overwrite (apply_all=true = propagovat na zbytek). */
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, true );

    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 1 );  /* přepsáno, ne duplikováno */

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief ASK Cancel_all: pending se zruší, cíl beze změny pro zbytek.
 */
static int test_dnd_ask_cancel_all ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/cas.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/cad.dsk", s_tmpdir );

    uint8_t body[] = { 0x77 };
    create_fsmz_with_file ( src, "CNC", body, sizeof ( body ) );
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    dnd_init ( &mgr );

    /* Napřed naplnit cíl */
    char err[256];
    dnd_transfer_file ( s_src, 0, s_dst, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );

    /* ASK drop - dojde ke konfliktu */
    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_FSMZ;
    p.count = 1;
    p.file_indices[0] = 0;
    dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );

    /* Cancel - nová API (dříve reprezentováno MZDSK_EXPORT_DUP_ASK). */
    dnd_cancel_ask ();
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );

    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 1 );  /* beze změny */

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Cíl dotazu: bez dotazu 0, při čekajícím dotazu id cílové session,
 *        po dnd_cancel_ask() opět 0.
 */
static int test_dnd_ask_target_session_id ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/ts.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/td.dsk", s_tmpdir );

    uint8_t body[] = { 0x31 };
    create_fsmz_with_file ( src, "TGT", body, sizeof ( body ) );
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    dnd_init ( &mgr );
    TEST_ASSERT_EQ_INT ( (int) dnd_get_ask_target_session_id (), 0 );

    /* naplnit cíl, aby další drop narazil na konflikt */
    char err[256];
    dnd_transfer_file ( s_src, 0, s_dst, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );

    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_FSMZ;
    p.count = 1;
    p.file_indices[0] = 0;
    dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_INT ( (int) dnd_get_ask_target_session_id (), (int) s_dst->id );

    dnd_cancel_ask ();
    TEST_ASSERT_EQ_INT ( (int) dnd_get_ask_target_session_id (), 0 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Cílová session čekajícího ASK dotazu zanikla: getter dotaz zruší
 *        (dnd_cancel_ask()) a vrátí 0.
 *
 * Bez zrušení by dotaz visel navždy (modál kreslí jen okno cíle)
 * a dočasný MZF by zůstal na disku.
 */
static int test_dnd_ask_orphan_target_cancels ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/os.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/od.dsk", s_tmpdir );

    uint8_t body[] = { 0x42 };
    create_fsmz_with_file ( src, "ORP", body, sizeof ( body ) );
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    dnd_init ( &mgr );

    char err[256];
    dnd_transfer_file ( s_src, 0, s_dst, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );

    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_FSMZ;
    p.count = 1;
    p.file_indices[0] = 0;
    dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    const int pending_before = dnd_has_pending_ask ();

    /* cíl zanikne (zavřené okno) dřív, než uživatel odpoví */
    mzdisk_session_close_by_id ( &mgr, 2 );
    const uint64_t target = dnd_get_ask_target_session_id ();
    const int pending_after = dnd_has_pending_ask ();

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );

    TEST_ASSERT_EQ_INT ( pending_before, 1 );
    TEST_ASSERT_EQ_INT ( (int) target, 0 );
    TEST_ASSERT_EQ_INT ( pending_after, 0 );
    return 0;
}


/**
 * @brief ASK s Apply to all: dva konfliktní soubory, Rename s apply_all
 *        vyřeší oba bez dalšího dotazu a cíl má o 2 soubory víc.
 */
static int test_dnd_ask_rename_apply_all ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/rs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/rd.dsk", s_tmpdir );

    uint8_t b1[] = { 0xa1 };
    uint8_t b2[] = { 0xb2, 0xc3 };
    create_fsmz_with_file ( src, "AA", b1, sizeof ( b1 ) );
    {
        /* druhý soubor do zdroje; static kvůli velikosti manageru na stacku */
        static st_MZDISK_SESSION_MANAGER m;
        mzdisk_session_manager_init ( &m );
        mzdisk_session_open ( &m, src );
        char mp[600];
        snprintf ( mp, sizeof ( mp ), "%s.2.mzf", src );
        make_mzf_file ( mp, 0x01, "BB", b2, sizeof ( b2 ) );
        panel_fsmz_put_file ( &mzdisk_session_get_active ( &m )->disc, mp );
        mzdisk_session_save ( mzdisk_session_get_active ( &m ) );
        mzdisk_session_close_all ( &m );
        remove ( mp );
    }
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 2 );

    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_FSMZ;
    p.count = 2;
    p.file_indices[0] = 0;
    p.file_indices[1] = 1;

    /* první drop bez konfliktu naplní cíl oběma soubory */
    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false,
                                        MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 2 );

    /* druhý drop v ASK režimu - oba soubory jsou v konfliktu */
    r = dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_INT ( dnd_get_ask_remaining_count (), 2 );

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, true );

    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 4 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error dialog after successful rename" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Zrušení dotazu po úspěšné položce: last_op cíle "DnD Copy cancelled (1/2) - FAILED".
 *
 * Cíl předem obsahuje jen BB. Drop AA a BB v režimu ASK přenese AA
 * (ok_count 1) a u BB se zeptá; dnd_cancel_ask() pak zapíše do cíle
 * msgid "DnD Copy cancelled" s počty 1/2 a neotevře chybový modál (D6).
 */
static int test_dnd_ask_cancel_after_ok_last_op ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/cos.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/cod.dsk", s_tmpdir );

    uint8_t b1[] = { 0xa1 };
    uint8_t b2[] = { 0xb2, 0xc3 };
    create_fsmz_with_file ( src, "AA", b1, sizeof ( b1 ) );
    {
        /* druhý soubor do zdroje; static kvůli velikosti manageru na stacku */
        static st_MZDISK_SESSION_MANAGER m;
        mzdisk_session_manager_init ( &m );
        mzdisk_session_open ( &m, src );
        char mp[600];
        snprintf ( mp, sizeof ( mp ), "%s.2.mzf", src );
        make_mzf_file ( mp, 0x01, "BB", b2, sizeof ( b2 ) );
        panel_fsmz_put_file ( &mzdisk_session_get_active ( &m )->disc, mp );
        mzdisk_session_save ( mzdisk_session_get_active ( &m ) );
        mzdisk_session_close_all ( &m );
        remove ( mp );
    }
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 2 );

    dnd_init ( &mgr );

    /* cíl dostane jen BB (index 1), aby v ASK dropu kolidovala až druhá položka */
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_transfer_file ( s_src, 1, s_dst, false, MZDSK_EXPORT_DUP_RENAME, -1,
                                             err, sizeof ( err ) ), MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 1 );

    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_FSMZ;
    p.count = 2;
    p.file_indices[0] = 0;
    p.file_indices[1] = 1;
    (void) dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );

    dnd_cancel_ask ();
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 2 );  /* AA přeneseno, reload proběhl */
    TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Copy cancelled" );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_done, 1 );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_total, 2 );
    char op_text[128];
    mzdisk_session_last_op_text ( s_dst, op_text, sizeof ( op_text ) );
    TEST_ASSERT_EQ_STR ( op_text, "DnD Copy cancelled (1/2) - FAILED" );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error dialog after cancel" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Neúspěšný přenos (index mimo rozsah) přes dnd_handle_drop otevře
 *        chybový modál cílové session.
 */
static int test_dnd_failure_sets_error_dialog ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/fs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/fd.dsk", s_tmpdir );

    uint8_t body[] = { 1, 2, 3 };
    create_fsmz_with_file ( src, "A", body, sizeof ( body ) );
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "error dialog closed before drop" );

    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_FSMZ;
    p.count = 1;
    p.file_indices[0] = 99;     /* index mimo rozsah - přenos selže */

    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false,
                                        MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_NEQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT ( s_dst->error_dialog.open, "error dialog must be open" );
    TEST_ASSERT_NOT_NULL ( s_dst->error_dialog.title_msgid );
    TEST_ASSERT_EQ_STR ( s_dst->error_dialog.title_msgid, "Drag and drop failed" );
    TEST_ASSERT_NULL ( s_dst->error_dialog.reason_msgid );
    TEST_ASSERT ( s_dst->error_dialog.reason_text[0] != '\0', "reason text must be filled" );
    TEST_ASSERT ( strstr ( s_dst->error_dialog.reason_text, "Invalid parameter" ) != NULL,
                  "reason text must contain the error reason" );
    TEST_ASSERT_EQ_INT ( s_dst->error_dialog.file[0], '\0' );
    TEST_ASSERT_NOT_NULL ( s_dst->error_dialog.note_msgid );
    TEST_ASSERT ( !s_src->error_dialog.open, "source session gets no error dialog" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Testovací funkce úlohy pro DnD testy: nic nemění, vrátí MZDSK_RES_OK. */
static en_MZDSK_RES dnd_noop_job ( st_MZDSK_DISC *disc, const void *args,
                                   mzdisk_bg_log_fn_t log, void *log_data )
{
    (void) disc;
    (void) args;
    (void) log;
    (void) log_data;
    return MZDSK_RES_OK;
}


/**
 * @brief Tělo testů odmítnutí DnD nad zaneprázdněnou session.
 *
 * Otevře zdroj (FSMZ s jedním souborem) a cíl (prázdný FSMZ), na zdroji
 * nebo cíli spustí úlohu s ručním backendem a pustí drop. Drop musí
 * skončit MZDSK_RES_INVALID_PARAM před iterací: počty souborů beze změny,
 * žádný chybový modál a err_msg je text PANEL_DIR_BUSY_ACTION_TIP (jedna
 * definice textu zaneprázdnění). Úklid i při selhání.
 *
 * @param busy_target true = úloha běží na cíli, false = na zdroji.
 * @return 0 = OK, 1 = selhání.
 */
static int dnd_busy_case ( bool busy_target )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bd.dsk", s_tmpdir );
    uint8_t body[] = { 1, 2, 3 };
    create_fsmz_with_file ( src, "A", body, sizeof ( body ) );
    create_empty_fsmz ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    dnd_init ( &mgr );
    tb_install ( false );

    int rc = 1;
    st_MZDISK_SESSION *busy = busy_target ? s_dst : s_src;
    if ( s_src && s_dst
         && mzdisk_bg_job_start ( &busy->job, MZDISK_MAINT_OP_DEFRAG, dnd_noop_job, &busy->disc, NULL, 0 ) ) {
        st_DND_FILE_PAYLOAD p;
        memset ( &p, 0, sizeof ( p ) );
        p.source_session_id = s_src->id;
        p.fs_type = MZDSK_FS_FSMZ;
        p.count = 1;
        p.file_indices[0] = 0;

        char err[256];
        en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
        rc = 0;
        if ( r != MZDSK_RES_INVALID_PARAM ) { printf ( "\n    drop result %d\n", (int) r ); rc = 1; }
        if ( s_src->fsmz_data.file_count != 1 || s_dst->fsmz_data.file_count != 0 ) {
            printf ( "\n    file counts %d %d\n", s_src->fsmz_data.file_count, s_dst->fsmz_data.file_count );
            rc = 1;
        }
        if ( s_src->error_dialog.open || s_dst->error_dialog.open ) { printf ( "\n    error dialog open\n" ); rc = 1; }
        if ( s_dst->is_dirty || s_src->is_dirty ) { printf ( "\n    dirty\n" ); rc = 1; }
        if ( err[0] == '\0' ) { printf ( "\n    err_msg empty\n" ); rc = 1; }
        /* text odmítnutí je sdílená konstanta bubliny zaneprázdnění (PANEL_DIR_BUSY_ACTION_TIP) */
        if ( strcmp ( err, "Not available while the disk is being defragmented." ) != 0 ) {
            printf ( "\n    err_msg '%s'\n", err );
            rc = 1;
        }
    }

    tb_run_all ();
    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    mzdisk_bg_set_backend ( NULL );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return rc;
}


/** @brief Drop do zaneprázdněného cíle se odmítne (INVALID_PARAM, bez změn, bez modálu). */
static int test_dnd_refuses_busy_target ( void )
{
    return dnd_busy_case ( true );
}


/** @brief Drop ze zaneprázdněného zdroje se odmítne (INVALID_PARAM, bez změn, bez modálu). */
static int test_dnd_refuses_busy_source ( void )
{
    return dnd_busy_case ( false );
}


/* ===================================================================
 *  Overwrite na plný disk (bug 2026-12-14-002)
 * =================================================================== */


/** @brief Velikost nového souboru, který se po smazání starého na plný disk nevejde. */
#define FULL_NEW_LEN 8192


/**
 * @brief Připraví CP/M zdroj s velkým HELLO.TXT a plný CP/M cíl s malým HELLO.TXT.
 *
 * Cíl: HELLO.TXT (1 bajt 0x5A, user 0) a FILLER.BIN přes zbytek volného místa,
 * takže nový soubor (FULL_NEW_LEN bajtů 0xA5) se nevejde ani po smazání starého.
 */
static int cpm_full_pair ( const char *src, const char *dst )
{
    static uint8_t new_body[FULL_NEW_LEN];
    const uint8_t old_body[] = { 0x5a };
    memset ( new_body, 0xa5, sizeof ( new_body ) );
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    if ( create_empty_cpm ( dst ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    if ( cpm_add_file ( src, "HELLO", "TXT", 0, 0, new_body, sizeof ( new_body ) ) != EXIT_SUCCESS )
        return EXIT_FAILURE;
    if ( cpm_add_file ( dst, "HELLO", "TXT", 0, 0, old_body, sizeof ( old_body ) ) != EXIT_SUCCESS )
        return EXIT_FAILURE;
    return cpm_fill_disk ( dst );
}


/**
 * @brief Overwrite CP/M na plný disk: chyba "Disc full", starý soubor i volné
 *        místo zůstanou, cíl není dirty.
 */
static int test_dnd_cpm_overwrite_full_keeps_old ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/cfs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/cfd.dsk", s_tmpdir );
    if ( cpm_full_pair ( src, dst ) != EXIT_SUCCESS ) TEST_FAIL ( "fixture" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );

    const uint8_t old_body[] = { 0x5a };
    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_DISK_FULL );
    TEST_ASSERT_EQ_INT ( s_dst->is_dirty, 0 );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO", "TXT", 0,
                                                old_body, sizeof ( old_body ) ), 1 );
    TEST_ASSERT_EQ_INT ( (int) mzdsk_cpm_free_space ( &s_dst->disc, &s_dst->cpm_data.dpb ), 0 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Overwrite MRS na plný disk: chyba, starý soubor zůstane a konfigurace
 *        MRS v paměti (FAT, počty) odpovídá disku.
 */
static int test_dnd_mrs_overwrite_full_keeps_old ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/mfs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/mfd.dsk", s_tmpdir );

    static uint8_t new_body[FULL_NEW_LEN];
    const uint8_t old_body[] = { 0x5a, 0x5b };
    memset ( new_body, 0xa5, sizeof ( new_body ) );
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( mrs_add_file ( src, "HELLO", "TXT", new_body, sizeof ( new_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( mrs_add_file ( dst, "HELLO", "TXT", old_body, sizeof ( old_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file" );
    if ( mrs_fill_disk ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "fill dst" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    const int used_before = s_dst->detect_result.mrs_config.used_files;

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_NEQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_dst->is_dirty, 0 );
    TEST_ASSERT_EQ_INT ( s_dst->detect_result.mrs_config.free_blocks, 0 );
    TEST_ASSERT_EQ_INT ( s_dst->detect_result.mrs_config.used_files, used_before );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "HELLO", "TXT",
                                                old_body, sizeof ( old_body ) ), 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Dotaz Ask a volba Overwrite na plný CP/M disk: položka selže,
 *        starý soubor zůstane.
 */
static int test_dnd_ask_overwrite_full_keeps_old ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/afs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/afd.dsk", s_tmpdir );
    if ( cpm_full_pair ( src, dst ) != EXIT_SUCCESS ) TEST_FAIL ( "fixture" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = MZDSK_FS_CPM;
    p.count = 1;
    p.file_indices[0] = 0;

    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false,
                                        MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );

    const uint8_t old_body[] = { 0x5a };
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO", "TXT", 0,
                                                old_body, sizeof ( old_body ) ), 1 );
    TEST_ASSERT_EQ_INT ( s_dst->error_dialog.open, 1 );
    TEST_ASSERT_EQ_INT ( s_dst->is_dirty, 0 );
    TEST_ASSERT_EQ_INT ( (int) mzdsk_cpm_free_space ( &s_dst->disc, &s_dst->cpm_data.dpb ), 0 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Přesun (move) s Overwrite na plný CP/M disk: zápis selže, zdroj se
 *        nesmaže a starý soubor cíle zůstane.
 */
static int test_dnd_move_overwrite_full_keeps_source ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/vfs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/vfd.dsk", s_tmpdir );
    if ( cpm_full_pair ( src, dst ) != EXIT_SUCCESS ) TEST_FAIL ( "fixture" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    static uint8_t new_body[FULL_NEW_LEN];
    memset ( new_body, 0xa5, sizeof ( new_body ) );
    const uint8_t old_body[] = { 0x5a };
    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, true,
                                          MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_DISK_FULL );
    TEST_ASSERT_EQ_INT ( s_src->is_dirty, 0 );
    TEST_ASSERT_EQ_INT ( s_dst->is_dirty, 0 );
    mzdisk_session_reload_panels ( s_src );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_src, "HELLO", "TXT", 0,
                                                new_body, sizeof ( new_body ) ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO", "TXT", 0,
                                                old_body, sizeof ( old_body ) ), 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Bug 2026-04-22-001: kopie MRS -> MRS zachová jméno s malými písmeny
 *        a znakem "+" ("util+.DAT"), bajty fname i ext v cíli jsou stejné jako ve zdroji.
 */
static int test_dnd_mrs_to_mrs_lowercase_name ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/mls.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/mld.dsk", s_tmpdir );

    const uint8_t body[] = { 0x01, 0x02, 0x03 };
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( mrs_add_file ( src, "util+", "DAT", body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );
    /* před opravou byly v cíli kódy Sharp MZ ASCII: A5 96 A6 B8 2B ("+.DAT" v seznamu) */
    TEST_ASSERT_NOT_NULL ( mrs_find ( s_dst, "util+", "DAT" ) );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "util+", "DAT", body, sizeof ( body ) ), 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief FSMZ -> MRS: jméno "util+.DAT" v Sharp MZ ASCII (malá písmena jako kódy
 *        0xA5 0x96 0xA6 0xB8) uloží na MRS jako ASCII "util+.DAT" (bug 2026-04-22-001).
 */
static int test_dnd_fsmz_to_mrs_lowercase_name ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/fls.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/fld.dsk", s_tmpdir );

    const uint8_t body[] = { 0x31, 0x32 };
    if ( create_fsmz_with_file ( src, "\xA5\x96\xA6\xB8+.DAT", body, sizeof ( body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );
    TEST_ASSERT_NOT_NULL ( mrs_find ( s_dst, "util+", "DAT" ) );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief MRS -> MRS Overwrite souboru "util+.DAT": konflikt se najde pod stejným
 *        jménem a soubor se přepíše (žádná kopie navíc).
 */
static int test_dnd_mrs_overwrite_lowercase_name ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/mos2.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/mod2.dsk", s_tmpdir );

    const uint8_t new_body[] = { 0x0a, 0x0b };
    const uint8_t old_body[] = { 0x5a, 0x5b };
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS ) TEST_FAIL ( "create src" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create dst" );
    if ( mrs_add_file ( src, "util+", "DAT", new_body, sizeof ( new_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( mrs_add_file ( dst, "util+", "DAT", old_body, sizeof ( old_body ) ) != EXIT_SUCCESS )
        TEST_FAIL ( "dst file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false,
                                          MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "util+", "DAT",
                                                new_body, sizeof ( new_body ) ), 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/* ===================================================================
 *  Put: import souborů z počítače (dnd_import_files, bug 2026-12-14-013)
 * =================================================================== */


/**
 * @brief Zapíše surový soubor v počítači.
 * @return 0 = OK.
 */
static int imp_write_raw ( const char *path, const uint8_t *data, size_t len )
{
    FILE *f = fopen ( path, "wb" );
    if ( !f ) return 1;
    const size_t w = fwrite ( data, 1, len, f );
    fclose ( f );
    return ( w == len ) ? 0 : 1;
}


/**
 * @brief Přečte celý soubor v počítači do bufferu.
 * @return Počet bajtů, -1 při chybě.
 */
static long imp_read_all ( const char *path, uint8_t *buf, size_t size )
{
    FILE *f = fopen ( path, "rb" );
    if ( !f ) return -1;
    const size_t n = fread ( buf, 1, size, f );
    fclose ( f );
    return (long) n;
}


/**
 * @brief Tělo souboru FSMZ s indexem idx (Get MZF do dočasného souboru, bez 128 B hlavičky).
 * @return Délka těla, -1 při chybě.
 */
static long imp_fsmz_body ( st_MZDISK_SESSION *s, int idx, uint8_t *buf, size_t size )
{
    char path[600];
    snprintf ( path, sizeof ( path ), "%s/imp_get.mzf", s_tmpdir );
    if ( idx < 0 || idx >= (int) s->fsmz_data.file_count ) return -1;
    if ( panel_fsmz_get_file ( &s->disc, &s->fsmz_data.files[idx], path ) != MZDSK_RES_OK ) return -1;
    static uint8_t raw[70000];
    const long n = imp_read_all ( path, raw, sizeof ( raw ) );
    remove ( path );
    if ( n < 128 || (size_t) ( n - 128 ) > size ) return -1;
    memcpy ( buf, raw + 128, (size_t) ( n - 128 ) );
    return n - 128;
}


/** @brief Položka importu daného druhu. */
static st_DND_IMPORT_ITEM imp_item ( en_DND_IMPORT_KIND kind, const char *path, const char *name, const char *ext )
{
    st_DND_IMPORT_ITEM it;
    memset ( &it, 0, sizeof ( it ) );
    it.kind = kind;
    snprintf ( it.path, sizeof ( it.path ), "%s", path );
    if ( name ) snprintf ( it.name, sizeof ( it.name ), "%s", name );
    if ( ext ) snprintf ( it.ext, sizeof ( it.ext ), "%s", ext );
    it.fstrt = 0x1200;
    it.fexec = 0x1200;
    return it;
}


/**
 * @brief FSMZ Put MZF: nový soubor se zapíše, stejné jméno vyvolá dotaz se jménem na disku,
 *        Rename přidá ~1 a soubor v počítači se nezmění.
 */
static int test_import_fsmz_ask_rename_keeps_host_file ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char dsk[512], mzf[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/ifr.dsk", s_tmpdir );
    snprintf ( mzf, sizeof ( mzf ), "%s/DEMO.mzf", s_tmpdir );
    create_empty_fsmz ( dsk );
    const uint8_t body[] = { 1, 2, 3, 4 };
    TEST_ASSERT_EQ_INT ( make_mzf_file ( mzf, 0x01, "DEMO", body, sizeof ( body ) ), EXIT_SUCCESS );
    static uint8_t before[256], after[256];
    const long before_n = imp_read_all ( mzf, before, sizeof ( before ) );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, dsk );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    dnd_init ( &mgr );

    st_DND_IMPORT_ITEM it = imp_item ( DND_IMPORT_MZF, mzf, NULL, NULL );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( (int) s->fsmz_data.file_count, 1 );
    TEST_ASSERT ( s->is_dirty, "dirty after put" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Put" );

    /* stejné jméno: dotaz se jménem na disku, ne jménem souboru v počítači */
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_INT ( (int) dnd_get_ask_target_session_id (), (int) s->id );
    TEST_ASSERT_EQ_INT ( dnd_get_ask_remaining_count (), 1 );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "DEMO" );
    /* další Put během dotazu se odmítne */
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ),
                         MZDSK_RES_INVALID_PARAM );
    s->error_dialog.open = false;

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s->fsmz_data.file_count, 2 );
    TEST_ASSERT ( !s->error_dialog.open, "no error after rename" );
    /* přípona ~1 v Sharp MZ ASCII: vlnovka je 0x94, ne ASCII 0x7E (bug 2026-12-15-001) */
    const uint8_t want_fname[] = { 'D', 'E', 'M', 'O', 0x94, '1', 0x0d };
    TEST_ASSERT ( memcmp ( s->fsmz_data.files[1].mz_fname, want_fname, sizeof ( want_fname ) ) == 0,
                  "renamed FSMZ name is DEMO 0x94 '1' in Sharp MZ ASCII" );
    TEST_ASSERT_EQ_STR ( s->fsmz_data.files[1].name, "DEMO~1" );
    const long after_n = imp_read_all ( mzf, after, sizeof ( after ) );
    TEST_ASSERT_EQ_INT ( (int) after_n, (int) before_n );
    TEST_ASSERT ( memcmp ( before, after, (size_t) before_n ) == 0, "host MZF unchanged by rename" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk ); remove ( mzf ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief FSMZ Put MZF: Cancel v dotazu nic nezapíše, Overwrite nahradí obsah, soubor zůstane jeden. */
static int test_import_fsmz_ask_cancel_then_overwrite ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char dsk[512], a[512], b[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/ifo.dsk", s_tmpdir );
    snprintf ( a, sizeof ( a ), "%s/a.mzf", s_tmpdir );
    snprintf ( b, sizeof ( b ), "%s/b.mzf", s_tmpdir );
    create_empty_fsmz ( dsk );
    const uint8_t old_body[] = { 0x11, 0x11 };
    const uint8_t new_body[] = { 0x22, 0x22, 0x22 };
    make_mzf_file ( a, 0x01, "PROG", old_body, sizeof ( old_body ) );
    make_mzf_file ( b, 0x01, "PROG", new_body, sizeof ( new_body ) );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, dsk );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    dnd_init ( &mgr );
    char err[256];
    st_DND_IMPORT_ITEM ia = imp_item ( DND_IMPORT_MZF, a, NULL, NULL );
    st_DND_IMPORT_ITEM ib = imp_item ( DND_IMPORT_MZF, b, NULL, NULL );
    dnd_import_files ( s->id, &ia, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) );

    dnd_import_files ( s->id, &ib, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    dnd_cancel_ask ();
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s->fsmz_data.file_count, 1 );
    uint8_t buf[64];
    TEST_ASSERT_EQ_INT ( (int) imp_fsmz_body ( s, 0, buf, sizeof ( buf ) ), 2 );

    dnd_import_files ( s->id, &ib, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
    TEST_ASSERT_EQ_INT ( (int) s->fsmz_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( (int) imp_fsmz_body ( s, 0, buf, sizeof ( buf ) ), 3 );
    TEST_ASSERT ( memcmp ( buf, new_body, sizeof ( new_body ) ) == 0, "overwritten body" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk ); remove ( a ); remove ( b ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief CP/M surový Put se zadaným jménem: Overwrite, Rename ~1 a Skip podle režimu, v cílovém user. */
static int test_import_cpm_raw_named_modes ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char dsk[512], ra[512], rb[512], rc[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/icr.dsk", s_tmpdir );
    snprintf ( ra, sizeof ( ra ), "%s/notes1.txt", s_tmpdir );
    snprintf ( rb, sizeof ( rb ), "%s/notes2.txt", s_tmpdir );
    snprintf ( rc, sizeof ( rc ), "%s/notes3.txt", s_tmpdir );
    create_empty_cpm ( dsk );
    const uint8_t da[] = "AAAA", db[] = "BBBB", dc[] = "CCCC";
    imp_write_raw ( ra, da, 4 );
    imp_write_raw ( rb, db, 4 );
    imp_write_raw ( rc, dc, 4 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, dsk );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    dnd_init ( &mgr );
    char err[256];
    st_DND_IMPORT_ITEM it = imp_item ( DND_IMPORT_RAW_NAMED, ra, "NOTES", "TXT" );
    it.cpm_user = 3;
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "NOTES", "TXT", 3, da, 4 ), 1 );

    snprintf ( it.path, sizeof ( it.path ), "%s", rb );
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_OVERWRITE, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "NOTES", "TXT", 3, db, 4 ), 1 );

    snprintf ( it.path, sizeof ( it.path ), "%s", rc );
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_RENAME, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "NOTES~1", "TXT", 3, dc, 4 ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "NOTES", "TXT", 3, db, 4 ), 1 );

    snprintf ( it.path, sizeof ( it.path ), "%s", ra );
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_SKIP, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "NOTES", "TXT", 3, db, 4 ), 1 );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );

    /* dotaz u zadaného jména ukáže jméno na disku */
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "NOTES.TXT" );
    dnd_cancel_ask ();

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk ); remove ( ra ); remove ( rb ); remove ( rc ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief MRS surový Put se zadaným jménem a adresami: dotaz a Overwrite nahradí obsah. */
static int test_import_mrs_raw_named_ask_overwrite ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char dsk[512], ra[512], rb[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/imr.dsk", s_tmpdir );
    snprintf ( ra, sizeof ( ra ), "%s/p1.bin", s_tmpdir );
    snprintf ( rb, sizeof ( rb ), "%s/p2.bin", s_tmpdir );
    if ( create_empty_mrs ( dsk ) != EXIT_SUCCESS ) TEST_FAIL ( "mrs image" );
    const uint8_t da[] = { 0xA1, 0xA2 }, db[] = { 0xB1, 0xB2, 0xB3 };
    imp_write_raw ( ra, da, sizeof ( da ) );
    imp_write_raw ( rb, db, sizeof ( db ) );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, dsk );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_MRS );
    dnd_init ( &mgr );
    char err[256];
    st_DND_IMPORT_ITEM it = imp_item ( DND_IMPORT_RAW_NAMED, ra, "PROG", "BIN" );
    it.fstrt = 0x2000;
    it.fexec = 0x2003;
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s, "PROG", "BIN", da, sizeof ( da ) ), 1 );
    const st_FSMRS_DIR_ITEM *item = mrs_find ( s, "PROG", "BIN" );
    TEST_ASSERT_NOT_NULL ( item );
    TEST_ASSERT_EQ_INT ( item->fstrt, 0x2000 );

    snprintf ( it.path, sizeof ( it.path ), "%s", rb );
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "PROG.BIN" );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s, "PROG", "BIN", db, sizeof ( db ) ), 1 );
    TEST_ASSERT ( !s->error_dialog.open, "no error after overwrite" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk ); remove ( ra ); remove ( rb ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Hromadný Put s dotazem: Rename s Apply to all vyřeší i další konflikt bez dotazu. */
static int test_import_multi_ask_apply_all ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char dsk[512], r1[512], r2[512], r3[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/ima.dsk", s_tmpdir );
    snprintf ( r1, sizeof ( r1 ), "%s/one.txt", s_tmpdir );
    snprintf ( r2, sizeof ( r2 ), "%s/two.txt", s_tmpdir );
    snprintf ( r3, sizeof ( r3 ), "%s/new.txt", s_tmpdir );
    create_empty_cpm ( dsk );
    const uint8_t d[] = "XY";
    imp_write_raw ( r1, d, 2 );
    imp_write_raw ( r2, d, 2 );
    imp_write_raw ( r3, d, 2 );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, dsk );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    dnd_init ( &mgr );
    char err[256];
    st_DND_IMPORT_ITEM items[3] = { imp_item ( DND_IMPORT_RAW_NAMED, r1, "ONE", "TXT" ),
                                    imp_item ( DND_IMPORT_RAW_NAMED, r2, "TWO", "TXT" ),
                                    imp_item ( DND_IMPORT_RAW_NAMED, r3, "NEW", "TXT" ) };
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, items, 2, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );

    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, items, 3, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_INT ( dnd_get_ask_remaining_count (), 3 );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "ONE.TXT" );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, true );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "ONE~1", "TXT", 0, d, 2 ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "TWO~1", "TXT", 0, d, 2 ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "NEW", "TXT", 0, d, 2 ), 1 );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_INT ( s->last_op_done, 3 );
    TEST_ASSERT_EQ_INT ( s->last_op_total, 3 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk ); remove ( r1 ); remove ( r2 ); remove ( r3 ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Odmítnutí a chyby: jméno zadané pro FSMZ se odmítne s chybovým modálem bez zápisu,
 *        nečitelný soubor v počítači skončí "Put failed" a stavem FAILED.
 */
static int test_import_refusal_and_failure ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char dsk[512], missing[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/ief.dsk", s_tmpdir );
    snprintf ( missing, sizeof ( missing ), "%s/missing.mzf", s_tmpdir );
    create_empty_fsmz ( dsk );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, dsk );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    dnd_init ( &mgr );
    char err[256];

    st_DND_IMPORT_ITEM named = imp_item ( DND_IMPORT_RAW_NAMED, dsk, "X", "" );
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &named, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ),
                         MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT ( s->error_dialog.open, "refusal opens error dialog" );
    TEST_ASSERT_EQ_STR ( s->error_dialog.title_msgid, "Put failed" );
    TEST_ASSERT_EQ_INT ( (int) s->fsmz_data.file_count, 0 );
    TEST_ASSERT ( !s->is_dirty, "refusal writes nothing" );
    s->error_dialog.open = false;
    TEST_ASSERT_EQ_INT ( dnd_import_files ( 0, &named, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ),
                         MZDSK_RES_INVALID_PARAM );

    st_DND_IMPORT_ITEM gone = imp_item ( DND_IMPORT_MZF, missing, NULL, NULL );
    TEST_ASSERT_NEQ_INT ( dnd_import_files ( s->id, &gone, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT ( s->error_dialog.open, "failure opens error dialog" );
    TEST_ASSERT_EQ_STR ( s->error_dialog.title_msgid, "Put failed" );
    /* jediný soubor: modál jmenuje soubor v počítači, bez poznámky o přenesených souborech */
    TEST_ASSERT_EQ_STR ( s->error_dialog.file, "missing.mzf" );
    TEST_ASSERT_NULL ( s->error_dialog.note_msgid );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk ); rmdir ( s_tmpdir );
    return 0;
}



/**
 * @brief Zrušení dotazu po selhané položce: chyba se neztratí (modál "Put failed",
 *        stav "Put cancelled" FAILED), nic dalšího se nezapíše.
 */
static int test_import_cancel_reports_earlier_failure ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char dsk[512], missing[512], dup[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/icf.dsk", s_tmpdir );
    snprintf ( missing, sizeof ( missing ), "%s/missing.mzf", s_tmpdir );
    snprintf ( dup, sizeof ( dup ), "%s/dup.mzf", s_tmpdir );
    create_empty_fsmz ( dsk );
    const uint8_t body[] = { 7, 7 };
    make_mzf_file ( dup, 0x01, "DUP", body, sizeof ( body ) );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, dsk );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    dnd_init ( &mgr );
    char err[256];
    st_DND_IMPORT_ITEM first = imp_item ( DND_IMPORT_MZF, dup, NULL, NULL );
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &first, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );

    st_DND_IMPORT_ITEM items[2] = { imp_item ( DND_IMPORT_MZF, missing, NULL, NULL ),
                                    imp_item ( DND_IMPORT_MZF, dup, NULL, NULL ) };
    TEST_ASSERT_NEQ_INT ( dnd_import_files ( s->id, items, 2, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ),
                          MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT ( !s->error_dialog.open, "no error modal while asking" );
    dnd_cancel_ask ();
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( s->error_dialog.open, "cancel reports the earlier failure" );
    TEST_ASSERT_EQ_STR ( s->error_dialog.title_msgid, "Put failed" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Put cancelled" );
    TEST_ASSERT_EQ_INT ( (int) s->fsmz_data.file_count, 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk ); remove ( dup ); rmdir ( s_tmpdir );
    return 0;
}



/* ===================================================================
 *  Quick Disk: přetažení mezi QD a disketami (etapa A, úkol 11)
 * =================================================================== */


/**
 * @brief QD na QD: celá hlavička (bajty 12h a 13h, celý komentář 38 B) a tělo beze změny,
 *        soubor za posledním souborem cíle, zdroj beze změny.
 */
static int test_dnd_qd_to_qd_full_header ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/qsrc.mzq", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/qdst.mzq", s_tmpdir );

    /* zdroj: jeden soubor s bajty extra a plným komentářem (jen přes celou hlavičku QD) */
    st_QD_FILE_HEADER h;
    memset ( &h, 0, sizeof ( h ) );
    h.ftype = 0x05;
    memset ( h.fname, MZDSK_QD_NAME_TERMINATOR, sizeof ( h.fname ) );
    memcpy ( h.fname, "PROG", 4 );
    h.fsize = 5;
    h.fstrt = 0x2000;
    h.fexec = 0x2010;
    h.extra[0] = 0xAB;
    h.extra[1] = 0xCD;
    for ( int i = 0; i < (int) sizeof ( h.cmnt ); i++ ) h.cmnt[i] = (uint8_t) ( 0x41 + i % 26 );
    const uint8_t body[5] = { 0x10, 0x20, 0x30, 0x40, 0x50 };
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "src doc" );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_put_entry ( &doc, &h, body, sizeof ( body ) ), MZDSK_QD_OK );
    TEST_ASSERT ( fx_qd_write ( &doc, src ), "src write" );
    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT_EQ_INT ( qd_write_image ( dst, 1 ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT ( s_src && s_src->media == MZDISK_MEDIA_QD, "src QD" );
    TEST_ASSERT ( s_dst && s_dst->media == MZDISK_MEDIA_QD, "dst QD" );
    dnd_init ( &mgr );

    const uint32_t src_rev = s_src->qd->revision;
    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload_qd ( &p, s_src->id, src_rev, 0, NULL, s_src->qd_dir.file_count );
    TEST_ASSERT ( p.source_qd, "payload marks QD source" );
    TEST_ASSERT_EQ_INT ( (int) p.source_revision, (int) src_rev );
    TEST_ASSERT_EQ_INT ( p.count, 1 );

    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error" );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 2 );
    TEST_ASSERT_EQ_INT ( s_dst->qd_dir.file_count, 2 );
    TEST_ASSERT ( s_dst->is_dirty, "target dirty" );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Copy" );

    st_QD_FILE_HEADER g;
    uint8_t *gb = NULL;
    uint32_t glen = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( s_dst->qd, 1, &g, &gb, &glen ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( g.ftype, 0x05 );
    TEST_ASSERT ( memcmp ( g.fname, h.fname, sizeof ( h.fname ) ) == 0, "name" );
    TEST_ASSERT_EQ_INT ( g.fsize, 5 );
    TEST_ASSERT_EQ_INT ( g.fstrt, 0x2000 );
    TEST_ASSERT_EQ_INT ( g.fexec, 0x2010 );
    TEST_ASSERT_EQ_INT ( g.extra[0], 0xAB );
    TEST_ASSERT_EQ_INT ( g.extra[1], 0xCD );
    TEST_ASSERT ( memcmp ( g.cmnt, h.cmnt, sizeof ( h.cmnt ) ) == 0, "full comment" );
    TEST_ASSERT_EQ_INT ( (int) glen, 5 );
    TEST_ASSERT ( memcmp ( gb, body, sizeof ( body ) ) == 0, "body" );
    free ( gb );

    /* zdroj beze změny */
    TEST_ASSERT_EQ_INT ( (int) s_src->qd->revision, (int) src_rev );
    TEST_ASSERT ( !s_src->is_dirty, "source untouched" );
    TEST_ASSERT_EQ_INT ( (int) s_src->qd->dir.n_entries, 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief QD na QD s více soubory: pořadí zdroje, každá kolize zvlášť (Ask, Auto rename "~1"),
 *        Skip nic nezapíše ani neoznačí disk za změněný, Cancel zastaví zbytek.
 */
static int test_dnd_qd_to_qd_collisions_in_order ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/qcs.mzq", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/qcd.mzq", s_tmpdir );
    TEST_ASSERT_EQ_INT ( qd_write_image ( src, 3 ), EXIT_SUCCESS );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "dst doc" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "FILE1", 10, 9 ), MZDSK_QD_OK );
    TEST_ASSERT ( fx_qd_write ( &doc, dst ), "dst write" );
    mzdsk_qd_doc_free ( &doc );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_src );
    TEST_ASSERT_NOT_NULL ( s_dst );
    dnd_init ( &mgr );

    bool sel[3] = { true, true, true };
    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload_qd ( &p, s_src->id, s_src->qd->revision, 1, sel, 3 );
    TEST_ASSERT_EQ_INT ( p.count, 3 );

    /* Ask: FILE0 prošel, FILE1 koliduje */
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_INT ( (int) dnd_get_ask_target_session_id (), (int) s_dst->id );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "FILE1" );
    TEST_ASSERT_EQ_INT ( dnd_get_ask_remaining_count (), 2 );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 2 );

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 4 );
    TEST_ASSERT_EQ_INT ( qd_name_is ( s_dst->qd->dir.entries[0].hdr.fname, "FILE1" ), 1 );
    TEST_ASSERT_EQ_INT ( qd_name_is ( s_dst->qd->dir.entries[1].hdr.fname, "FILE0" ), 1 );
    const uint8_t renamed[] = { 'F', 'I', 'L', 'E', '1', 0x94, '1', 0x0D };
    TEST_ASSERT ( memcmp ( s_dst->qd->dir.entries[2].hdr.fname, renamed, sizeof ( renamed ) ) == 0, "FILE1~1" );
    TEST_ASSERT_EQ_INT ( qd_name_is ( s_dst->qd->dir.entries[3].hdr.fname, "FILE2" ), 1 );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Copy" );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_done, 3 );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_total, 3 );
    TEST_ASSERT_EQ_INT ( s_dst->qd_dir.file_count, 4 );

    /* znovu: FILE0 koliduje, Skip nic nezapíše, FILE1 Cancel zastaví FILE2 */
    const uint32_t rev = s_dst->qd->revision;
    s_dst->is_dirty = false;
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "FILE0" );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_SKIP, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "FILE1" );
    dnd_cancel_ask ();
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 4 );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->revision, (int) rev );
    TEST_ASSERT ( !s_dst->is_dirty, "Skip and Cancel write nothing" );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_FAILED );
    TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Copy cancelled" );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_done, 1 );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_total, 3 );

    TEST_ASSERT ( !s_src->is_dirty, "source untouched" );
    TEST_ASSERT_EQ_INT ( (int) s_src->qd->dir.n_entries, 3 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Cíl QD v režimu Overwrite: kolidující soubor se nahradí na svém místě (QD na QD s celou
 *        hlavičkou, FSMZ na QD přes MZF), stejně i volba Replace v dotazu; nevejdoucí se soubor nic nezmění.
 */
static int test_dnd_qd_overwrite_replaces ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512], fs[512];
    snprintf ( src, sizeof ( src ), "%s/ors.mzq", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/ord.qdf", s_tmpdir );
    snprintf ( fs, sizeof ( fs ), "%s/orf.dsk", s_tmpdir );

    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "src doc" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "FILE1", 40, 77 ), MZDSK_QD_OK );
    st_QD_FILE_HEADER h = doc.dir.entries[0].hdr;
    h.ftype = 0x05;
    h.extra[0] = 0xAB;
    memset ( h.cmnt, 'C', sizeof ( h.cmnt ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 0, &h ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "FILE2", 45000, 5 ), MZDSK_QD_OK );
    TEST_ASSERT ( fx_qd_write ( &doc, src ), "src write" );
    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 3 ), "dst doc" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "BIG", 45000, 1 ), MZDSK_QD_OK );
    TEST_ASSERT ( fx_qd_write ( &doc, dst ), "dst write" );
    mzdsk_qd_doc_free ( &doc );
    uint8_t body[60];
    qd_fx_body ( body, sizeof ( body ), 31 );
    TEST_ASSERT_EQ_INT ( create_fsmz_with_file ( fs, "FILE0", body, sizeof ( body ) ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, fs ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    st_MZDISK_SESSION *s_fs = mzdisk_session_get_by_id ( &mgr, 3 );
    TEST_ASSERT ( s_src && s_dst && s_fs, "sessions" );
    dnd_init ( &mgr );
    char err[256];
    st_DND_FILE_PAYLOAD p;

    /* QD -> QD: bez dotazu, stejný index, stejný počet, celá hlavička zdroje */
    dnd_fill_payload_qd ( &p, s_src->id, s_src->qd->revision, 0, NULL, 2 );
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 4 );
    TEST_ASSERT ( qd_entry_is ( s_dst, 0, "FILE0", 100, 0 ), "FILE0 kept" );
    TEST_ASSERT ( qd_entry_is ( s_dst, 1, "FILE1", 40, 77 ), "FILE1 replaced" );
    TEST_ASSERT ( qd_entry_is ( s_dst, 2, "FILE2", 100, 2 ), "FILE2 kept" );
    TEST_ASSERT_EQ_INT ( s_dst->qd->dir.entries[1].hdr.ftype, 0x05 );
    TEST_ASSERT_EQ_INT ( s_dst->qd->dir.entries[1].hdr.extra[0], 0xAB );
    TEST_ASSERT_EQ_INT ( s_dst->qd->dir.entries[1].hdr.cmnt[37], 'C' );
    TEST_ASSERT ( s_dst->is_dirty, "dirty" );
    TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Copy" );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_OK );

    /* FSMZ -> QD přes MZF: dotaz nabídne Replace, volba nahradí na místě */
    dnd_fill_payload ( &p, s_fs->id, MZDSK_FS_FSMZ, 0, NULL, 1 );
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT ( dnd_get_ask_can_overwrite (), "Replace offered" );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 4 );
    TEST_ASSERT ( qd_entry_is ( s_dst, 0, "FILE0", 60, 31 ), "FILE0 replaced" );

    /* soubor se nevejde: chyba s důvodem, cíl beze změny */
    const uint32_t rev = s_dst->qd->revision;
    s_dst->is_dirty = false;
    dnd_fill_payload_qd ( &p, s_src->id, s_src->qd->revision, 1, NULL, 2 );
    TEST_ASSERT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) )
                  != MZDSK_RES_OK, "no space" );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->revision, (int) rev );
    TEST_ASSERT ( !s_dst->is_dirty, "not dirty" );
    TEST_ASSERT ( s_dst->error_dialog.open && strstr ( s_dst->error_dialog.reason_text, "space" ), "reason" );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_FAILED );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); remove ( fs ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Cíl QD v režimu Overwrite: dva soubory CP/M stejného jména (user 0 a 1); první nahradí
 *        soubor, který na QD byl, druhý se uloží jako ~1 (bug 2026-12-16-004). Totéž u Put z počítače.
 */
static int test_dnd_qd_overwrite_same_batch ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/obs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/obd.mzq", s_tmpdir );
    uint8_t b0[128], b1[128];
    qd_fx_body ( b0, sizeof ( b0 ), 50 );
    qd_fx_body ( b1, sizeof ( b1 ), 60 );
    TEST_ASSERT_EQ_INT ( create_empty_cpm ( src ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( cpm_add_file ( src, "SAME", "TXT", 0, 0, b0, sizeof ( b0 ) ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( cpm_add_file ( src, "SAME", "TXT", 1, 0, b1, sizeof ( b1 ) ), EXIT_SUCCESS );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "dst doc" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "SAME    .TXT", 10, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "LAST", 10, 2 ), MZDSK_QD_OK );
    TEST_ASSERT ( fx_qd_write ( &doc, dst ), "dst write" );
    mzdsk_qd_doc_free ( &doc );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT ( s_src && s_dst, "sessions" );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 2 );
    dnd_init ( &mgr );
    bool sel[2] = { true, true };
    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload ( &p, s_src->id, MZDSK_FS_CPM, 0, sel, 2 );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 3 );
    TEST_ASSERT ( qd_entry_is ( s_dst, 0, "SAME    .TXT", 128, 50 ), "first file replaced the old one" );
    TEST_ASSERT ( qd_entry_is ( s_dst, 1, "LAST", 10, 2 ), "LAST kept" );
    TEST_ASSERT ( qd_entry_is ( s_dst, 2, "SAME    .TXT\x94" "1", 128, 60 ), "second file has ~1" );
    TEST_ASSERT_EQ_INT ( s_dst->last_op_done, 2 );

    /* Put dvou MZF téhož jména: první nahradí LAST, druhý se uloží vedle */
    st_DND_IMPORT_ITEM it[2];
    memset ( it, 0, sizeof ( it ) );
    for ( int i = 0; i < 2; i++ ) {
        it[i].kind = DND_IMPORT_MZF;
        snprintf ( it[i].path, sizeof ( it[i].path ), "%s/put%d.mzf", s_tmpdir, i );
        TEST_ASSERT_EQ_INT ( panel_qd_get_file ( s_dst->qd, 1, it[i].path ), MZDSK_QD_OK );
    }
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s_dst->id, it, 2, MZDSK_EXPORT_DUP_OVERWRITE, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 4 );
    TEST_ASSERT ( qd_entry_is ( s_dst, 1, "LAST", 10, 2 ), "LAST replaced by the same data" );
    TEST_ASSERT ( qd_entry_is ( s_dst, 3, "LAST\x94" "1", 10, 2 ), "LAST~1" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( it[0].path ); remove ( it[1].path );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Cíl QD se dvěma soubory kolidujícího jména: i Overwrite se zeptá, bez Replace; po volbě bez
 *        Apply to all platí Overwrite dál. Totéž u Put z počítače.
 */
static int test_dnd_qd_overwrite_ambiguous_asks ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512], mzf[512];
    snprintf ( src, sizeof ( src ), "%s/oas.mzq", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/oad.mzq", s_tmpdir );
    snprintf ( mzf, sizeof ( mzf ), "%s/file0.mzf", s_tmpdir );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "src doc" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "FILE0", 20, 90 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "FILE2", 21, 91 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( panel_qd_get_file ( &doc, 0, mzf ), MZDSK_QD_OK );
    TEST_ASSERT ( fx_qd_write ( &doc, src ), "src write" );
    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT ( fx_qd_make_dup_names ( &doc ), "dst doc" );
    TEST_ASSERT ( fx_qd_write ( &doc, dst ), "dst write" );
    mzdsk_qd_doc_free ( &doc );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT ( s_src && s_dst, "sessions" );
    dnd_init ( &mgr );
    bool sel[2] = { true, true };
    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload_qd ( &p, s_src->id, s_src->qd->revision, 0, sel, 2 );
    char err[256];
    const uint32_t rev = s_dst->qd->revision;
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT ( !dnd_get_ask_can_overwrite (), "no Replace" );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "FILE0" );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->revision, (int) rev );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_SKIP, false );
    /* FILE2 má jediný soubor: Overwrite platí dál, bez dalšího dotazu */
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 3 );
    TEST_ASSERT ( qd_entry_is ( s_dst, 0, "FILE0", 100, 0 ) && qd_entry_is ( s_dst, 1, "FILE0", 100, 1 ), "kept" );
    TEST_ASSERT ( qd_entry_is ( s_dst, 2, "FILE2", 21, 91 ), "FILE2 replaced" );

    st_DND_IMPORT_ITEM it;
    memset ( &it, 0, sizeof ( it ) );
    it.kind = DND_IMPORT_MZF;
    snprintf ( it.path, sizeof ( it.path ), "%s", mzf );
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s_dst->id, &it, 1, MZDSK_EXPORT_DUP_OVERWRITE, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT ( !dnd_get_ask_can_overwrite (), "no Replace in Put" );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 4 );
    TEST_ASSERT ( qd_entry_is ( s_dst, 3, "FILE0\x94" "1", 20, 90 ), "FILE0~1" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); remove ( mzf ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief QD na FSMZ přes MZF: jméno, typ, adresy a tělo souboru.
 */
static int test_dnd_qd_to_fsmz_mzf ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/qfs.mzq", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/qfd.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( qd_write_image ( src, 1 ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( create_empty_fsmz ( dst ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_src );
    TEST_ASSERT_NOT_NULL ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->detect_result.type, MZDSK_FS_FSMZ );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload_qd ( &p, s_src->id, s_src->qd->revision, 0, NULL, s_src->qd_dir.file_count );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error" );
    TEST_ASSERT_EQ_INT ( (int) s_dst->fsmz_data.file_count, 1 );
    TEST_ASSERT_EQ_STR ( s_dst->fsmz_data.files[0].name, "FILE0" );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.files[0].ftype, 0x01 );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.files[0].size, 100 );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.files[0].start_addr, 0x1200 );
    uint8_t want[100], got[200];
    qd_fx_body ( want, 100, 0 );
    TEST_ASSERT_EQ_INT ( (int) imp_fsmz_body ( s_dst, 0, got, sizeof ( got ) ), 100 );
    TEST_ASSERT ( memcmp ( got, want, 100 ) == 0, "body" );
    TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Copy" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief QD na CP/M: jméno 8.3 z dosavadního převodu MZF ("HELLO.TXT" -> HELLO.TXT v user 0).
 */
static int test_dnd_qd_to_cpm_name83 ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/qcps.mzq", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/qcpd.dsk", s_tmpdir );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "src doc" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "HELLO.TXT", 20, 3 ), MZDSK_QD_OK );
    TEST_ASSERT ( fx_qd_write ( &doc, src ), "src write" );
    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT_EQ_INT ( create_empty_cpm ( dst ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_src );
    TEST_ASSERT_NOT_NULL ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->detect_result.type, MZDSK_FS_CPM );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload_qd ( &p, s_src->id, s_src->qd->revision, 0, NULL, s_src->qd_dir.file_count );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    uint8_t want[20];
    qd_fx_body ( want, sizeof ( want ), 3 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "HELLO", "TXT", 0, want, sizeof ( want ) ), 1 );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief CP/M na QD: jméno z hlavičky exportovaného MZF ("HELLO   .TXT", typ 22h), tělo souboru.
 */
static int test_dnd_cpm_to_qd_name ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/cqs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/cqd.mzq", s_tmpdir );
    const uint8_t body[] = { 'C', 'P', 'M', '!' };
    TEST_ASSERT_EQ_INT ( create_empty_cpm ( src ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( cpm_add_file ( src, "HELLO", "TXT", 0, 0, body, sizeof ( body ) ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( qd_write_image ( dst, 0 ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, src ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dst ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_src );
    TEST_ASSERT ( s_dst && s_dst->media == MZDISK_MEDIA_QD, "dst QD" );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload ( &p, s_src->id, MZDSK_FS_CPM, 0, NULL, s_src->cpm_data.file_count );
    TEST_ASSERT ( !p.source_qd, "disk source" );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error" );
    TEST_ASSERT_EQ_INT ( (int) s_dst->qd->dir.n_entries, 1 );
    TEST_ASSERT_EQ_INT ( qd_name_is ( s_dst->qd->dir.entries[0].hdr.fname, "HELLO   .TXT" ), 1 );
    TEST_ASSERT_EQ_INT ( s_dst->qd->dir.entries[0].hdr.ftype, 0x22 );
    st_QD_FILE_HEADER g;
    uint8_t *gb = NULL;
    uint32_t glen = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( s_dst->qd, 0, &g, &gb, &glen ), MZDSK_QD_OK );
    TEST_ASSERT ( glen >= sizeof ( body ) && memcmp ( gb, body, sizeof ( body ) ) == 0, "body" );
    free ( gb );
    TEST_ASSERT ( s_dst->is_dirty, "target dirty" );
    TEST_ASSERT_EQ_INT ( s_dst->qd_dir.file_count, 1 );
    TEST_ASSERT ( !s_src->is_dirty, "source untouched" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Zdroj QD se mezi tahem a puštěním změnil (jiná revize, jiné médium): odmítnutí bez změny
 *        s přeloženým důvodem v chybovém modálu cíle.
 */
static int test_dnd_qd_source_changed_refused ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char qd[512], fs[512], fs2[512];
    snprintf ( qd, sizeof ( qd ), "%s/sq.mzq", s_tmpdir );
    snprintf ( fs, sizeof ( fs ), "%s/sf.dsk", s_tmpdir );
    snprintf ( fs2, sizeof ( fs2 ), "%s/sf2.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( qd_write_image ( qd, 2 ), EXIT_SUCCESS );
    TEST_ASSERT_EQ_INT ( create_empty_fsmz ( fs ), EXIT_SUCCESS );
    const uint8_t body[] = { 1, 2 };
    TEST_ASSERT_EQ_INT ( create_fsmz_with_file ( fs2, "OTHER", body, sizeof ( body ) ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, qd ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, fs ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_qd = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_fs = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_qd );
    TEST_ASSERT_NOT_NULL ( s_fs );
    dnd_init ( &mgr );

    /* tah začal nad revizí R, zdroj se pak změnil (R+1) */
    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload_qd ( &p, s_qd->id, s_qd->qd->revision, 0, NULL, s_qd->qd_dir.file_count );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( s_qd->qd, "NEWONE", 10, 1 ), MZDSK_QD_OK );
    TEST_ASSERT ( s_qd->qd->revision != p.source_revision, "source changed" );

    char err[256];
    TEST_ASSERT ( dnd_handle_drop ( &p, s_fs->id, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) )
                  != MZDSK_RES_OK, "refused" );
    TEST_ASSERT ( err[0] != '\0', "English reason" );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s_fs->is_dirty, "target untouched" );
    mzdisk_session_reload_panels ( s_fs );
    TEST_ASSERT_EQ_INT ( (int) s_fs->fsmz_data.file_count, 0 );
    TEST_ASSERT ( s_fs->error_dialog.open, "error modal on target" );
    TEST_ASSERT_EQ_STR ( s_fs->error_dialog.title_msgid, "Drag and drop failed" );
    TEST_ASSERT_EQ_STR ( s_fs->error_dialog.reason_msgid, DND_SOURCE_CHANGED_REASON );
    mzdisk_dlg_error_clear ( &s_fs->error_dialog );

    /* okno zdroje mezitím načetlo disketu: payload QD už neplatí */
    dnd_fill_payload_qd ( &p, s_qd->id, s_qd->qd->revision, 0, NULL, 1 );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s_qd, fs2 ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_qd->media, MZDISK_MEDIA_DSK );
    TEST_ASSERT ( dnd_handle_drop ( &p, s_fs->id, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) )
                  != MZDSK_RES_OK, "refused after media change" );
    mzdisk_session_reload_panels ( s_fs );
    TEST_ASSERT_EQ_INT ( (int) s_fs->fsmz_data.file_count, 0 );
    TEST_ASSERT_EQ_STR ( s_fs->error_dialog.reason_msgid, DND_SOURCE_CHANGED_REASON );
    mzdisk_dlg_error_clear ( &s_fs->error_dialog );

    /* obráceně: payload diskety, okno zdroje mezitím načetlo Quick Disk */
    st_DND_FILE_PAYLOAD d;
    dnd_fill_payload ( &d, s_qd->id, MZDSK_FS_FSMZ, 0, NULL, (int) s_qd->fsmz_data.file_count );
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s_qd, qd ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_qd->media, MZDISK_MEDIA_QD );
    TEST_ASSERT ( dnd_handle_drop ( &d, s_fs->id, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) )
                  != MZDSK_RES_OK, "refused after media change to QD" );
    mzdisk_session_reload_panels ( s_fs );
    TEST_ASSERT_EQ_INT ( (int) s_fs->fsmz_data.file_count, 0 );
    TEST_ASSERT_EQ_STR ( s_fs->error_dialog.reason_msgid, DND_SOURCE_CHANGED_REASON );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( qd ); remove ( fs ); remove ( fs2 ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Cíl QD s nálezy: odmítnutí před jakoukoli změnou s důvodem bubliny panelu (PANEL_QD_NOT_CLEAN_TIP).
 */
static int test_dnd_qd_target_not_clean_refused ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char qd[512], fs[512];
    snprintf ( qd, sizeof ( qd ), "%s/nq.mzq", s_tmpdir );
    snprintf ( fs, sizeof ( fs ), "%s/nf.dsk", s_tmpdir );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_protected ( &doc ), "unclean doc" );
    TEST_ASSERT ( fx_qd_write ( &doc, qd ), "write" );
    mzdsk_qd_doc_free ( &doc );
    const uint8_t body[] = { 9, 8, 7 };
    TEST_ASSERT_EQ_INT ( create_fsmz_with_file ( fs, "HELLO", body, sizeof ( body ) ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, fs ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, qd ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_fs = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_qd = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_fs );
    TEST_ASSERT ( s_qd && s_qd->media == MZDISK_MEDIA_QD, "dst QD" );
    TEST_ASSERT ( !mzdsk_qd_doc_is_clean ( s_qd->qd ), "unclean" );
    dnd_init ( &mgr );

    const uint32_t rev = s_qd->qd->revision;
    const uint32_t size = s_qd->qd->img.size;
    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload ( &p, s_fs->id, MZDSK_FS_FSMZ, 0, NULL, (int) s_fs->fsmz_data.file_count );
    char err[256];
    TEST_ASSERT ( dnd_handle_drop ( &p, s_qd->id, false, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) )
                  != MZDSK_RES_OK, "refused" );
    TEST_ASSERT_EQ_STR ( err, "This image has findings; only reading and copies are allowed." );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s_qd->qd->revision, (int) rev );
    TEST_ASSERT_EQ_INT ( (int) s_qd->qd->img.size, (int) size );
    TEST_ASSERT ( !s_qd->is_dirty, "target untouched" );
    TEST_ASSERT ( s_qd->error_dialog.open, "error modal" );
    TEST_ASSERT_EQ_STR ( s_qd->error_dialog.title_msgid, "Drag and drop failed" );
    TEST_ASSERT_EQ_STR ( s_qd->error_dialog.reason_msgid, PANEL_QD_NOT_CLEAN_TIP );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( qd ); remove ( fs ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Puštění do okna QD s otevřeným Rename a Properties: změna revize dialogy zavře,
 *        takže se nepoužijí na zastaralý řádek (nález M1 úkolu 7).
 */
static int test_dnd_qd_drop_closes_target_dialogs ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char qd[512], fs[512];
    snprintf ( qd, sizeof ( qd ), "%s/dq.mzq", s_tmpdir );
    snprintf ( fs, sizeof ( fs ), "%s/df.dsk", s_tmpdir );
    TEST_ASSERT_EQ_INT ( qd_write_image ( qd, 1 ), EXIT_SUCCESS );
    const uint8_t body[] = { 4, 5, 6 };
    TEST_ASSERT_EQ_INT ( create_fsmz_with_file ( fs, "HELLO", body, sizeof ( body ) ), EXIT_SUCCESS );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, fs ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, qd ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s_fs = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_qd = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_NOT_NULL ( s_fs );
    TEST_ASSERT_NOT_NULL ( s_qd );
    dnd_init ( &mgr );

    TEST_ASSERT ( panel_qd_rename_open ( &s_qd->qd_dir, 0, false ), "rename open" );
    TEST_ASSERT ( panel_qd_props_open ( &s_qd->qd_dir, 0, MZDSK_NAME_CHARSET_EU_UTF8 ), "props open" );

    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload ( &p, s_fs->id, MZDSK_FS_FSMZ, 0, NULL, (int) s_fs->fsmz_data.file_count );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_qd->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( (int) s_qd->qd->dir.n_entries, 2 );
    TEST_ASSERT ( !s_qd->qd_dir.dlg.pending_rename, "rename closed" );
    TEST_ASSERT_EQ_INT ( s_qd->qd_dir.dlg.rename_index, -1 );
    TEST_ASSERT ( !s_qd->qd_dir.dlg.props.open, "properties closed" );
    TEST_ASSERT_EQ_INT ( s_qd->qd_dir.dlg.props.row, -1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( qd ); remove ( fs ); rmdir ( s_tmpdir );
    return 0;
}

/* ===================================================================
 *  Kolize jmen uvnitř jedné dávky (bug 2026-12-16-004)
 * =================================================================== */


/**
 * @brief Otevře dvojici disků jako session 1 (zdroj) a 2 (cíl) a připraví drag and drop.
 *
 * @param mgr  Správce session (inicializuje se).
 * @param src  Cesta zdrojového DSK.
 * @param dst  Cesta cílového DSK.
 * @param[out] s_src Zdrojová session.
 * @param[out] s_dst Cílová session.
 * @return 1 = obě session mají načtený disk.
 */
static int batch_open_pair ( st_MZDISK_SESSION_MANAGER *mgr, const char *src, const char *dst,
                             st_MZDISK_SESSION **s_src, st_MZDISK_SESSION **s_dst )
{
    mzdisk_session_manager_init ( mgr );
    if ( mzdisk_session_open ( mgr, src ) != MZDSK_RES_OK ) return 0;
    if ( mzdisk_session_open ( mgr, dst ) != MZDSK_RES_OK ) return 0;
    *s_src = mzdisk_session_get_by_id ( mgr, 1 );
    *s_dst = mzdisk_session_get_by_id ( mgr, 2 );
    dnd_init ( mgr );
    return ( *s_src && *s_dst ) ? 1 : 0;
}


/** @brief Payload s prvními @p count soubory zdroje v pořadí panelu. */
static st_DND_FILE_PAYLOAD batch_payload ( const st_MZDISK_SESSION *s_src, int count )
{
    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = s_src->id;
    p.fs_type = s_src->detect_result.type;
    p.count = count;
    for ( int i = 0; i < count; i++ ) p.file_indices[i] = i;
    return p;
}


/**
 * @brief Přesun FSMZ -> CP/M s Overwrite, dvě dlouhá jména dají stejné 8.3: starý soubor
 *        cíle se přepíše, druhý soubor dávky se uloží jako ~1 (nesmí přepsat první).
 */
static int test_dnd_batch_move_same83_cpm ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512], mzf[600];
    snprintf ( src, sizeof ( src ), "%s/b8s.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/b8d.dsk", s_tmpdir );
    snprintf ( mzf, sizeof ( mzf ), "%s/b8.mzf", s_tmpdir );
    const uint8_t b1[] = { 0x11 }, b2[] = { 0x22 }, old[] = { 0x5a };
    create_fsmz_with_file ( src, "LONGNAME1", b1, sizeof ( b1 ) );
    {
        static st_MZDISK_SESSION_MANAGER m;
        mzdisk_session_manager_init ( &m );
        mzdisk_session_open ( &m, src );
        make_mzf_file ( mzf, 0x01, "LONGNAME2", b2, sizeof ( b2 ) );
        panel_fsmz_put_file ( &mzdisk_session_get_active ( &m )->disc, mzf );
        mzdisk_session_save ( mzdisk_session_get_active ( &m ) );
        mzdisk_session_close_all ( &m );
        remove ( mzf );
    }
    create_empty_cpm ( dst );
    if ( cpm_add_file ( dst, "LONGNAME", "", 0, 0, old, sizeof ( old ) ) != EXIT_SUCCESS ) TEST_FAIL ( "target file" );

    static st_MZDISK_SESSION_MANAGER mgr;
    st_MZDISK_SESSION *s_src, *s_dst;
    if ( !batch_open_pair ( &mgr, src, dst, &s_src, &s_dst ) ) TEST_FAIL ( "open" );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 2 );

    const st_DND_FILE_PAYLOAD p = batch_payload ( s_src, 2 );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, true, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_src->fsmz_data.file_count, 0 );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "LONGNAME", "", 0, b1, sizeof ( b1 ) ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "LONGNA~1", "", 0, b2, sizeof ( b2 ) ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Přesun CP/M -> MRS s Overwrite: HELLO.TXT a HELLO.BIN kolidují v MRS jménem, oba zůstanou;
 *        jméno HELLO~1 vzniklé v dávce nepřepíše ani další soubor HELLO~1.DOC ze zdroje.
 */
static int test_dnd_batch_move_mrs_other_ext ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bms.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bmd.dsk", s_tmpdir );
    const uint8_t b1[] = { 0x11 }, b2[] = { 0x22 }, b3[] = { 0x33 };
    create_empty_cpm ( src );
    if ( cpm_add_file ( src, "HELLO", "TXT", 0, 0, b1, sizeof ( b1 ) ) != EXIT_SUCCESS ||
         cpm_add_file ( src, "HELLO", "BIN", 0, 0, b2, sizeof ( b2 ) ) != EXIT_SUCCESS ||
         cpm_add_file ( src, "HELLO~1", "DOC", 0, 0, b3, sizeof ( b3 ) ) != EXIT_SUCCESS ) TEST_FAIL ( "source files" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "target" );

    static st_MZDISK_SESSION_MANAGER mgr;
    st_MZDISK_SESSION *s_src, *s_dst;
    if ( !batch_open_pair ( &mgr, src, dst, &s_src, &s_dst ) ) TEST_FAIL ( "open" );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 3 );

    const st_DND_FILE_PAYLOAD p = batch_payload ( s_src, 3 );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, true, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 0 );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 3 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "HELLO", "TXT", b1, sizeof ( b1 ) ), 1 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "HELLO~1", "BIN", b2, sizeof ( b2 ) ), 1 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "HELLO~~1", "DOC", b3, sizeof ( b3 ) ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Přesun CP/M -> FSMZ s Overwrite: stejné jméno v user 0 a 1 dá v FSMZ dva soubory. */
static int test_dnd_batch_move_users_to_fsmz ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bus.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bud.dsk", s_tmpdir );
    const uint8_t b1[] = { 0x11 }, b2[] = { 0x22 };
    create_empty_cpm ( src );
    if ( cpm_add_file ( src, "SAME", "TXT", 0, 0, b1, sizeof ( b1 ) ) != EXIT_SUCCESS ||
         cpm_add_file ( src, "SAME", "TXT", 1, 0, b2, sizeof ( b2 ) ) != EXIT_SUCCESS ) TEST_FAIL ( "source files" );
    if ( create_empty_fsmz ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "target" );

    static st_MZDISK_SESSION_MANAGER mgr;
    st_MZDISK_SESSION *s_src, *s_dst;
    if ( !batch_open_pair ( &mgr, src, dst, &s_src, &s_dst ) ) TEST_FAIL ( "open" );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 2 );

    const st_DND_FILE_PAYLOAD p = batch_payload ( s_src, 2 );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, true, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 0 );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 2 );
    /* druhé jméno je první s ~1 na konci */
    TEST_ASSERT ( strcmp ( s_dst->fsmz_data.files[0].name, s_dst->fsmz_data.files[1].name ) != 0, "different names" );
    TEST_ASSERT ( strstr ( s_dst->fsmz_data.files[1].name, "1" ) != NULL, "renamed with ~1" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Volba Overwrite s Apply to all v dotazu: soubor dávky se nepřepíše (uloží se ~1)
 *        a režim Overwrite platí dál i pro soubory, které v cíli byly před dávkou.
 */
static int test_dnd_batch_ask_overwrite_all ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bas.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bad.dsk", s_tmpdir );
    const uint8_t b1[] = { 0x11 }, b2[] = { 0x22 }, b3[] = { 0x33 }, old[] = { 0x5a };
    create_empty_cpm ( src );
    if ( cpm_add_file ( src, "HELLO", "TXT", 0, 0, b1, sizeof ( b1 ) ) != EXIT_SUCCESS ||
         cpm_add_file ( src, "HELLO", "BIN", 0, 0, b2, sizeof ( b2 ) ) != EXIT_SUCCESS ||
         cpm_add_file ( src, "ZED", "TXT", 0, 0, b3, sizeof ( b3 ) ) != EXIT_SUCCESS ) TEST_FAIL ( "source files" );
    if ( create_empty_mrs ( dst ) != EXIT_SUCCESS ||
         mrs_add_file ( dst, "ZED", "OLD", old, sizeof ( old ) ) != EXIT_SUCCESS ) TEST_FAIL ( "target" );

    static st_MZDISK_SESSION_MANAGER mgr;
    st_MZDISK_SESSION *s_src, *s_dst;
    if ( !batch_open_pair ( &mgr, src, dst, &s_src, &s_dst ) ) TEST_FAIL ( "open" );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 3 );

    const st_DND_FILE_PAYLOAD p = batch_payload ( s_src, 3 );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, true, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );   /* HELLO.BIN narazil na HELLO.TXT z téže dávky */
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, true );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );

    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 0 );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 3 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "HELLO", "TXT", b1, sizeof ( b1 ) ), 1 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "HELLO~1", "BIN", b2, sizeof ( b2 ) ), 1 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "ZED", "TXT", b3, sizeof ( b3 ) ), 1 );
    TEST_ASSERT ( mrs_find ( s_dst, "ZED", "OLD" ) == NULL, "old file overwritten" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Put dvou souborů se stejným jménem z různých složek s Overwrite: oba zůstanou; další
 *        Put (nová dávka) soubor předchozí dávky normálně přepíše.
 */
static int test_import_batch_same_name ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk[512], ra[512], rb[512];
    snprintf ( dsk, sizeof ( dsk ), "%s/ibs.dsk", s_tmpdir );
    snprintf ( ra, sizeof ( ra ), "%s/a.bin", s_tmpdir );
    snprintf ( rb, sizeof ( rb ), "%s/b.bin", s_tmpdir );
    create_empty_cpm ( dsk );
    const uint8_t da[] = { 0xA1 }, db[] = { 0xB1 };
    imp_write_raw ( ra, da, sizeof ( da ) );
    imp_write_raw ( rb, db, sizeof ( db ) );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, dsk );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    dnd_init ( &mgr );
    char err[256];
    /* CP/M porovnává jména bez ohledu na velikost písmen */
    st_DND_IMPORT_ITEM items[2] = { imp_item ( DND_IMPORT_RAW_NAMED, ra, "DUP", "BIN" ),
                                    imp_item ( DND_IMPORT_RAW_NAMED, rb, "dup", "bin" ) };
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, items, 2, MZDSK_EXPORT_DUP_OVERWRITE, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->cpm_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "DUP", "BIN", 0, da, sizeof ( da ) ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "DUP~1", "BIN", 0, db, sizeof ( db ) ), 1 );

    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &items[1], 1, MZDSK_EXPORT_DUP_OVERWRITE, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->cpm_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "DUP", "BIN", 0, db, sizeof ( db ) ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk ); remove ( ra ); remove ( rb ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief CP/M -> CP/M s Overwrite, stejné jméno v user 0 a 1: do zvoleného usera se druhý soubor
 *        uloží jako ~1, při ponechání userů (auto) zůstanou obě jména.
 */
static int test_dnd_batch_cpm_users ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/cus.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/cud.dsk", s_tmpdir );
    const uint8_t b1[] = { 0x11 }, b2[] = { 0x22 };
    create_empty_cpm ( src );
    if ( cpm_add_file ( src, "SAME", "TXT", 0, 0, b1, sizeof ( b1 ) ) != EXIT_SUCCESS ||
         cpm_add_file ( src, "SAME", "TXT", 1, 0, b2, sizeof ( b2 ) ) != EXIT_SUCCESS ) TEST_FAIL ( "source files" );
    create_empty_cpm ( dst );

    static st_MZDISK_SESSION_MANAGER mgr;
    st_MZDISK_SESSION *s_src, *s_dst;
    if ( !batch_open_pair ( &mgr, src, dst, &s_src, &s_dst ) ) TEST_FAIL ( "open" );
    const st_DND_FILE_PAYLOAD p = batch_payload ( s_src, 2 );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_OVERWRITE, 3, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "SAME", "TXT", 3, b1, sizeof ( b1 ) ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "SAME~1", "TXT", 3, b2, sizeof ( b2 ) ), 1 );

    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 4 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "SAME", "TXT", 0, b1, sizeof ( b1 ) ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "SAME", "TXT", 1, b2, sizeof ( b2 ) ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Put tří souborů stejného jména v režimu Ask, Overwrite bez Apply to all: evidence
 *        dávky přežije dva dotazy po sobě; drop během dotazu se odmítne a dávku nezruší.
 */
static int test_import_batch_two_asks ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char dsk[512], other[512], raw[3][512];
    snprintf ( dsk, sizeof ( dsk ), "%s/i2a.dsk", s_tmpdir );
    snprintf ( other, sizeof ( other ), "%s/i2o.dsk", s_tmpdir );
    create_empty_cpm ( dsk );
    create_empty_cpm ( other );
    const uint8_t body[3][1] = { { 0xA1 }, { 0xB1 }, { 0xC1 } };
    if ( cpm_add_file ( other, "X", "TXT", 0, 0, body[0], 1 ) != EXIT_SUCCESS ) TEST_FAIL ( "other file" );
    st_DND_IMPORT_ITEM items[3];
    for ( int i = 0; i < 3; i++ ) {
        snprintf ( raw[i], sizeof ( raw[i] ), "%s/%d.bin", s_tmpdir, i );
        imp_write_raw ( raw[i], body[i], 1 );
        items[i] = imp_item ( DND_IMPORT_RAW_NAMED, raw[i], "DUP", "BIN" );
    }

    static st_MZDISK_SESSION_MANAGER mgr;
    st_MZDISK_SESSION *s, *s_other;
    if ( !batch_open_pair ( &mgr, dsk, other, &s, &s_other ) ) TEST_FAIL ( "open" );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, items, 3, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );

    const st_DND_FILE_PAYLOAD p = batch_payload ( s_other, 1 );
    TEST_ASSERT_EQ_INT ( dnd_handle_drop ( &p, s->id, true, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) ),
                         MZDSK_RES_INVALID_PARAM );
    TEST_ASSERT_EQ_INT ( s_other->cpm_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( s->cpm_data.file_count, 3 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "DUP", "BIN", 0, body[0], 1 ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "DUP~1", "BIN", 0, body[1], 1 ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s, "DUP~2", "BIN", 0, body[2], 1 ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    for ( int i = 0; i < 3; i++ ) remove ( raw[i] );
    remove ( dsk ); remove ( other ); rmdir ( s_tmpdir );
    return 0;
}



/* ===================================================================
 *  Soubory delší než tělo MZF (65535 B) mezi CP/M a MRS
 *  (hlášení z macOS 2026-12-28: CPACK.BIN z MRS na MRS "Invalid parameter")
 * =================================================================== */

/** @brief Délka velkého souboru v testech: víc než MZF_MAX_BODY_SIZE. */
#define BIG_LEN 100000u

/** @brief Naplní buffer vzorem velkého souboru (každý bajt jiný v rámci 251). */
static void big_body ( uint8_t *out, uint32_t len, uint8_t seed )
{
    for ( uint32_t i = 0; i < len; i++ ) out[i] = (uint8_t) ( i % 251u + seed );
}


/**
 * @brief Zapíše na MRS disk v DSK souboru soubor se zadanými adresami.
 * @return EXIT_SUCCESS / EXIT_FAILURE.
 */
static int mrs_add_file_at ( const char *dsk_path, const char *name, const char *ext, uint16_t fstrt,
                             uint16_t fexec, const uint8_t *body, uint32_t len )
{
    static st_MZDISK_SESSION_MANAGER m;
    mzdisk_session_manager_init ( &m );
    if ( mzdisk_session_open ( &m, dsk_path ) != MZDSK_RES_OK ) return EXIT_FAILURE;
    st_MZDISK_SESSION *s = mzdisk_session_get_active ( &m );
    en_MZDSK_RES r = MZDSK_RES_FORMAT_ERROR;
    if ( s->detect_result.type == MZDSK_FS_MRS ) {
        uint8_t fname[8], fext[3];
        mrs_pad ( name, fname, 8 );
        mrs_pad ( ext, fext, 3 );
        r = fsmrs_write_file ( &s->detect_result.mrs_config, fname, fext, fstrt, fexec, body, len );
    }
    if ( r == MZDSK_RES_OK ) r = mzdisk_session_save ( s );
    mzdisk_session_close_all ( &m );
    return ( r == MZDSK_RES_OK ) ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Ověří celý soubor MRS: prvních @p len bajtů je vzor, adresy souhlasí.
 * @return 1 = shoda; 0 = soubor chybí nebo se liší.
 */
static int mrs_big_is ( st_MZDISK_SESSION *s, const char *name, const char *ext, uint32_t len, uint8_t seed,
                        uint16_t fstrt, uint16_t fexec )
{
    st_FSMRS_DIR_ITEM *item = mrs_find ( s, name, ext );
    if ( !item || item->fstrt != fstrt || item->fexec != fexec ) return 0;
    const uint32_t size = (uint32_t) item->bsize * FSMRS_SECTOR_SIZE;
    if ( size < len ) return 0;
    uint8_t *got = malloc ( size ), *want = malloc ( len );
    int ok = got && want && fsmrs_read_file ( &s->detect_result.mrs_config, item, got, size ) == MZDSK_RES_OK;
    if ( ok ) {
        big_body ( want, len, seed );
        ok = memcmp ( got, want, len ) == 0;
    }
    free ( got );
    free ( want );
    return ok ? 1 : 0;
}


/**
 * @brief Ověří celý soubor CP/M: aspoň @p len bajtů, prvních @p len je vzor.
 * @return 1 = shoda; 0 = soubor chybí nebo se liší.
 */
static int cpm_big_is ( st_MZDISK_SESSION *s, const char *name, const char *ext, uint8_t user, uint32_t len,
                        uint8_t seed )
{
    const uint32_t cap = 256u * 1024u;
    uint8_t *got = malloc ( cap ), *want = malloc ( len );
    uint32_t n = 0;
    int ok = got && want
             && mzdsk_cpm_read_file ( &s->disc, &s->cpm_data.dpb, name, ext, user, got, cap, &n ) == MZDSK_RES_OK
             && n >= len;
    if ( ok ) {
        big_body ( want, len, seed );
        ok = memcmp ( got, want, len ) == 0;
    }
    free ( got );
    free ( want );
    return ok ? 1 : 0;
}


/** @brief Payload jednoho souboru zdroje. */
static st_DND_FILE_PAYLOAD big_payload ( const st_MZDISK_SESSION *src, int idx )
{
    st_DND_FILE_PAYLOAD p;
    memset ( &p, 0, sizeof ( p ) );
    p.source_session_id = src->id;
    p.fs_type = src->detect_result.type;
    p.count = 1;
    p.file_indices[0] = idx;
    return p;
}


/** @brief MRS -> MRS: soubor delší než MZF se zkopíruje celý i s adresami (výchozí Ask bez kolize). */
static int test_dnd_big_mrs_to_mrs_copy ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bms.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bmd.dsk", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 3 );
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS || create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( mrs_add_file_at ( src, "CPACK", "BIN", 0xE800, 0x0000, body, BIG_LEN ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p = big_payload ( s_src, 0 );
    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error dialog" );
    TEST_ASSERT ( s_dst->is_dirty, "target dirty" );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( mrs_big_is ( s_dst, "CPACK", "BIN", BIG_LEN, 3, 0xE800, 0x0000 ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief MRS -> MRS s kolizí jména: dotaz Ask ukáže jméno, Rename uloží CPACK~1.BIN celý. */
static int test_dnd_big_mrs_ask_rename ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bas.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bad.dsk", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 7 );
    const uint8_t small[] = { 1, 2, 3 };
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS || create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( mrs_add_file_at ( src, "CPACK", "BIN", 0xE800, 0x1234, body, BIG_LEN ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );
    if ( mrs_add_file ( dst, "CPACK", "BIN", small, sizeof ( small ) ) != EXIT_SUCCESS ) TEST_FAIL ( "dst file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p = big_payload ( s_src, 0 );
    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "CPACK.BIN" );

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error dialog" );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( mrs_file_starts_with ( s_dst, "CPACK", "BIN", small, sizeof ( small ) ), 1 );
    TEST_ASSERT_EQ_INT ( mrs_big_is ( s_dst, "CPACK~1", "BIN", BIG_LEN, 7, 0xE800, 0x1234 ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief MRS -> MRS Overwrite: velký soubor nahradí malý stejného jména. */
static int test_dnd_big_mrs_overwrite ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bos.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bod.dsk", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 11 );
    const uint8_t small[] = { 9, 9 };
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS || create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( mrs_add_file_at ( src, "CPACK", "BIN", 0xE800, 0x0000, body, BIG_LEN ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );
    if ( mrs_add_file ( dst, "CPACK", "BIN", small, sizeof ( small ) ) != EXIT_SUCCESS ) TEST_FAIL ( "dst file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( mrs_big_is ( s_dst, "CPACK", "BIN", BIG_LEN, 11, 0xE800, 0x0000 ), 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief CP/M -> CP/M přesun velkého souboru: user a atributy zdroje zůstanou, zdroj se smaže. */
static int test_dnd_big_cpm_to_cpm_move ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bcs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bcd.dsk", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 5 );
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS || create_empty_cpm ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( cpm_add_file ( src, "BIGDATA", "DAT", 3, MZDSK_CPM_ATTR_READ_ONLY | MZDSK_CPM_ATTR_SYSTEM,
                        body, BIG_LEN ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 1 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, true, MZDSK_EXPORT_DUP_RENAME, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_src );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_src->cpm_data.file_count, 0 );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( cpm_big_is ( s_dst, "BIGDATA", "DAT", 3, BIG_LEN, 5 ), 1 );
    uint8_t attrs = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_cpm_get_attributes ( &s_dst->disc, &s_dst->cpm_data.dpb, "BIGDATA", "DAT", 3, &attrs ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( attrs, MZDSK_CPM_ATTR_READ_ONLY | MZDSK_CPM_ATTR_SYSTEM );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief MRS -> CP/M: velký soubor se zkopíruje pod jménem ze zdroje do zvoleného usera. */
static int test_dnd_big_mrs_to_cpm_copy ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bxs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bxd.dsk", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 13 );
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS || create_empty_cpm ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( mrs_add_file_at ( src, "CPACK", "BIN", 0xE800, 0x0000, body, BIG_LEN ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false, MZDSK_EXPORT_DUP_RENAME, 2, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( cpm_big_is ( s_dst, "CPACK", "BIN", 2, BIG_LEN, 13 ), 1 );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Velký soubor MRS na FSMZ: cíl ho neuloží, chybový modál nese srozumitelný důvod, ne "Invalid parameter". */
static int test_dnd_big_to_fsmz_reason ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bfs.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bfd.dsk", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 1 );
    if ( create_empty_mrs ( src ) != EXIT_SUCCESS || create_empty_fsmz ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( mrs_add_file_at ( src, "CPACK", "BIN", 0xE800, 0x0000, body, BIG_LEN ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p = big_payload ( s_src, 0 );
    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_NEQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT ( s_dst->error_dialog.open, "error dialog must be open" );
    TEST_ASSERT ( strstr ( s_dst->error_dialog.reason_text, DND_TOO_LONG_REASON ) != NULL,
                  "reason says the file is too long for this disk" );
    TEST_ASSERT ( strstr ( s_dst->error_dialog.reason_text, "Invalid parameter" ) == NULL, "no generic reason" );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->fsmz_data.file_count, 0 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief Put surového souboru delšího než 65535 B z počítače: MRS i CP/M ho zapíšou celý (dřív INVALID_PARAM). */
static int test_import_big_raw_mrs_cpm ( void )
{
    if ( setup_tmpdir () ) TEST_FAIL ( "tmpdir" );
    char dm[512], dc[512], raw[512];
    snprintf ( dm, sizeof ( dm ), "%s/ibm.dsk", s_tmpdir );
    snprintf ( dc, sizeof ( dc ), "%s/ibc.dsk", s_tmpdir );
    snprintf ( raw, sizeof ( raw ), "%s/big.bin", s_tmpdir );
    if ( create_empty_mrs ( dm ) != EXIT_SUCCESS || create_empty_cpm ( dc ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 17 );
    imp_write_raw ( raw, body, BIG_LEN );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, dm );
    mzdisk_session_open ( &mgr, dc );
    st_MZDISK_SESSION *s_m = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_c = mzdisk_session_get_by_id ( &mgr, 2 );
    dnd_init ( &mgr );
    char err[256];
    st_DND_IMPORT_ITEM it = imp_item ( DND_IMPORT_RAW_NAMED, raw, "BIG", "BIN" );
    it.fstrt = 0xE800;
    it.fexec = 0x0000;
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s_m->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT ( !s_m->error_dialog.open, "no error dialog (MRS)" );
    TEST_ASSERT_EQ_INT ( mrs_big_is ( s_m, "BIG", "BIN", BIG_LEN, 17, 0xE800, 0x0000 ), 1 );
    it.cpm_user = 1;
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s_c->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT ( !s_c->error_dialog.open, "no error dialog (CP/M)" );
    TEST_ASSERT_EQ_INT ( cpm_big_is ( s_c, "BIG", "BIN", 1, BIG_LEN, 17 ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dm ); remove ( dc ); remove ( raw ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief CP/M -> MRS: velký soubor s atributem R/O se uloží celý jako BIGDATA.DAT (bez bitu 7 v příponě)
 *        s adresami 0100h jako export CP/M do MZF.
 */
static int test_dnd_big_cpm_to_mrs_copy ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bys.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/byd.dsk", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 19 );
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS || create_empty_mrs ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( cpm_add_file ( src, "BIGDATA", "DAT", 0, MZDSK_CPM_ATTR_READ_ONLY, body, BIG_LEN ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p = big_payload ( s_src, 0 );
    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error dialog" );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->mrs_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( mrs_big_is ( s_dst, "BIGDATA", "DAT", BIG_LEN, 19, 0x0100, 0x0100 ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief CP/M -> CP/M s kolizí jména: dotaz ukáže "BIGDATA.DAT", Rename uloží celý soubor jako BIGDAT~1.DAT
 *        (~N se vejde do 8 znaků jména), malý soubor zůstane.
 */
static int test_dnd_big_cpm_ask_rename ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bks.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bkd.dsk", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 23 );
    const uint8_t small[] = { 'S', 'M', 'A', 'L', 'L' };
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS || create_empty_cpm ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( cpm_add_file ( src, "BIGDATA", "DAT", 0, 0, body, BIG_LEN ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );
    if ( cpm_add_file ( dst, "BIGDATA", "DAT", 0, 0, small, sizeof ( small ) ) != EXIT_SUCCESS ) TEST_FAIL ( "dst file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p = big_payload ( s_src, 0 );
    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_dst->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "BIGDATA.DAT" );

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s_dst->error_dialog.open, "no error dialog" );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 2 );
    TEST_ASSERT_EQ_INT ( cpm_file_starts_with ( s_dst, "BIGDATA", "DAT", 0, small, sizeof ( small ) ), 1 );
    TEST_ASSERT_EQ_INT ( cpm_big_is ( s_dst, "BIGDAT~1", "DAT", 0, BIG_LEN, 23 ), 1 );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/** @brief CP/M -> CP/M Overwrite: velký soubor s atributem SYS nahradí malý soubor stejného jména i s atributem. */
static int test_dnd_big_cpm_overwrite ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dst[512];
    snprintf ( src, sizeof ( src ), "%s/bws.dsk", s_tmpdir );
    snprintf ( dst, sizeof ( dst ), "%s/bwd.dsk", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 29 );
    const uint8_t small[] = { 'O', 'L', 'D' };
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS || create_empty_cpm ( dst ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    if ( cpm_add_file ( src, "BIGDATA", "DAT", 0, MZDSK_CPM_ATTR_SYSTEM, body, BIG_LEN ) != EXIT_SUCCESS )
        TEST_FAIL ( "src file" );
    if ( cpm_add_file ( dst, "BIGDATA", "DAT", 0, 0, small, sizeof ( small ) ) != EXIT_SUCCESS ) TEST_FAIL ( "dst file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dst );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_dst = mzdisk_session_get_by_id ( &mgr, 2 );

    char err[256];
    en_MZDSK_RES r = dnd_transfer_file ( s_src, 0, s_dst, false, MZDSK_EXPORT_DUP_OVERWRITE, -1, err, sizeof ( err ) );
    TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
    mzdisk_session_reload_panels ( s_dst );
    TEST_ASSERT_EQ_INT ( s_dst->cpm_data.file_count, 1 );
    TEST_ASSERT_EQ_INT ( cpm_big_is ( s_dst, "BIGDATA", "DAT", 0, BIG_LEN, 29 ), 1 );
    uint8_t attrs = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_cpm_get_attributes ( &s_dst->disc, &s_dst->cpm_data.dpb, "BIGDATA", "DAT", 0, &attrs ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( attrs, MZDSK_CPM_ATTR_SYSTEM );

    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dst ); rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Velký soubor CP/M na disk MZ-BASIC i na Quick Disk: drop selže s důvodem DND_TOO_LONG_REASON,
 *        cíl beze změny (FSMZ bez souboru, revize Quick Disku stejná).
 */
static int test_dnd_big_cpm_to_fsmz_qd_reason ( void )
{
    if ( setup_tmpdir() ) TEST_FAIL ( "tmpdir" );
    char src[512], dfs[512], dqd[512];
    snprintf ( src, sizeof ( src ), "%s/bzs.dsk", s_tmpdir );
    snprintf ( dfs, sizeof ( dfs ), "%s/bzf.dsk", s_tmpdir );
    snprintf ( dqd, sizeof ( dqd ), "%s/bzq.qdf", s_tmpdir );
    uint8_t *body = malloc ( BIG_LEN );
    TEST_ASSERT_NOT_NULL ( body );
    big_body ( body, BIG_LEN, 31 );
    if ( create_empty_cpm ( src ) != EXIT_SUCCESS || create_empty_fsmz ( dfs ) != EXIT_SUCCESS ) TEST_FAIL ( "create" );
    TEST_ASSERT_EQ_INT ( qd_write_image ( dqd, 1 ), EXIT_SUCCESS );
    if ( cpm_add_file ( src, "BIGDATA", "DAT", 0, 0, body, BIG_LEN ) != EXIT_SUCCESS ) TEST_FAIL ( "src file" );
    free ( body );

    static st_MZDISK_SESSION_MANAGER mgr;
    mzdisk_session_manager_init ( &mgr );
    mzdisk_session_open ( &mgr, src );
    mzdisk_session_open ( &mgr, dfs );
    mzdisk_session_open ( &mgr, dqd );
    st_MZDISK_SESSION *s_src = mzdisk_session_get_by_id ( &mgr, 1 );
    st_MZDISK_SESSION *s_fs = mzdisk_session_get_by_id ( &mgr, 2 );
    st_MZDISK_SESSION *s_qd = mzdisk_session_get_by_id ( &mgr, 3 );
    TEST_ASSERT_NOT_NULL ( s_qd );
    TEST_ASSERT_NOT_NULL ( s_qd->qd );
    dnd_init ( &mgr );

    st_DND_FILE_PAYLOAD p = big_payload ( s_src, 0 );
    char err[256];
    en_MZDSK_RES r = dnd_handle_drop ( &p, s_fs->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_NEQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT ( s_fs->error_dialog.open, "FSMZ: error dialog must be open" );
    TEST_ASSERT ( strstr ( s_fs->error_dialog.reason_text, DND_TOO_LONG_REASON ) != NULL, "FSMZ: too long reason" );
    mzdisk_session_reload_panels ( s_fs );
    TEST_ASSERT_EQ_INT ( s_fs->fsmz_data.file_count, 0 );

    const uint32_t rev = s_qd->qd->revision;
    p = big_payload ( s_src, 0 );
    r = dnd_handle_drop ( &p, s_qd->id, false, MZDSK_EXPORT_DUP_ASK, -1, err, sizeof ( err ) );
    TEST_ASSERT_NEQ_INT ( r, MZDSK_RES_OK );
    TEST_ASSERT ( s_qd->error_dialog.open, "QD: error dialog must be open" );
    TEST_ASSERT ( strstr ( s_qd->error_dialog.reason_text, DND_TOO_LONG_REASON ) != NULL, "QD: too long reason" );
    TEST_ASSERT_EQ_INT ( (int) s_qd->qd->revision, (int) rev );
    TEST_ASSERT ( !s_qd->is_dirty, "QD: not dirty" );

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( src ); remove ( dfs ); remove ( dqd ); rmdir ( s_tmpdir );
    return 0;
}

int main ( void )
{
    memory_driver_init();
    TEST_INIT();

    RUN_TEST ( test_dnd_null_args );
    RUN_TEST ( test_dnd_fsmz_to_fsmz_copy );
    RUN_TEST ( test_dnd_fsmz_to_fsmz_move );
    RUN_TEST ( test_dnd_fsmz_to_cpm_copy );
    RUN_TEST ( test_dnd_invalid_index );
    RUN_TEST ( test_dnd_fill_payload_single );
    RUN_TEST ( test_dnd_fill_payload_multi );
    RUN_TEST ( test_dnd_multi_transfer );
    RUN_TEST ( test_dnd_multi_select_end_to_end );
    RUN_TEST ( test_dnd_multi_select_cross_fs );
    RUN_TEST ( test_dnd_multi_select_move );
    RUN_TEST ( test_dnd_cpm_rename_on_conflict );
    RUN_TEST ( test_dnd_cpm_skip_on_conflict );
    RUN_TEST ( test_dnd_fsmz_overwrite_on_conflict );
    RUN_TEST ( test_dnd_cpm_overwrite_on_conflict );
    RUN_TEST ( test_dnd_name83_suffix );
    RUN_TEST ( test_dnd_cpm_to_cpm_rename );
    RUN_TEST ( test_dnd_ask_rename_cpm_to_cpm );
    RUN_TEST ( test_dnd_fsmz_to_cpm_rename_long_name );
    RUN_TEST ( test_dnd_cpm_overwrite_keeps_user );
    RUN_TEST ( test_dnd_mrs_to_mrs_rename );
    RUN_TEST ( test_dnd_mrs_overwrite_on_conflict );
    RUN_TEST ( test_dnd_cpm_to_mrs_rename );
    RUN_TEST ( test_dnd_mrs_ask_overwrite_other_ext );
    RUN_TEST ( test_dnd_cpm_readonly_to_mrs );
    RUN_TEST ( test_dnd_cpm_user3_rename_and_ask_overwrite );
    RUN_TEST ( test_dnd_same_window_drop_ignored );
    RUN_TEST ( test_dnd_ask_overwrite );
    RUN_TEST ( test_dnd_ask_cancel_all );
    RUN_TEST ( test_dnd_ask_cancel_after_ok_last_op );
    RUN_TEST ( test_dnd_ask_target_session_id );
    RUN_TEST ( test_dnd_ask_orphan_target_cancels );
    RUN_TEST ( test_dnd_ask_rename_apply_all );
    RUN_TEST ( test_dnd_failure_sets_error_dialog );
    RUN_TEST ( test_dnd_refuses_busy_target );
    RUN_TEST ( test_dnd_refuses_busy_source );
    RUN_TEST ( test_dnd_cpm_overwrite_full_keeps_old );
    RUN_TEST ( test_dnd_mrs_overwrite_full_keeps_old );
    RUN_TEST ( test_dnd_ask_overwrite_full_keeps_old );
    RUN_TEST ( test_dnd_move_overwrite_full_keeps_source );
    RUN_TEST ( test_dnd_mrs_to_mrs_lowercase_name );
    RUN_TEST ( test_dnd_fsmz_to_mrs_lowercase_name );
    RUN_TEST ( test_dnd_mrs_overwrite_lowercase_name );
    RUN_TEST ( test_import_fsmz_ask_rename_keeps_host_file );
    RUN_TEST ( test_import_fsmz_ask_cancel_then_overwrite );
    RUN_TEST ( test_import_cpm_raw_named_modes );
    RUN_TEST ( test_import_mrs_raw_named_ask_overwrite );
    RUN_TEST ( test_import_multi_ask_apply_all );
    RUN_TEST ( test_dnd_batch_move_same83_cpm );
    RUN_TEST ( test_dnd_batch_move_mrs_other_ext );
    RUN_TEST ( test_dnd_batch_move_users_to_fsmz );
    RUN_TEST ( test_dnd_batch_ask_overwrite_all );
    RUN_TEST ( test_import_batch_same_name );
    RUN_TEST ( test_dnd_batch_cpm_users );
    RUN_TEST ( test_import_batch_two_asks );
    RUN_TEST ( test_import_refusal_and_failure );
    RUN_TEST ( test_import_cancel_reports_earlier_failure );
    RUN_TEST ( test_dnd_qd_to_qd_full_header );
    RUN_TEST ( test_dnd_qd_to_qd_collisions_in_order );
    RUN_TEST ( test_dnd_qd_overwrite_replaces );
    RUN_TEST ( test_dnd_qd_overwrite_same_batch );
    RUN_TEST ( test_dnd_qd_overwrite_ambiguous_asks );
    RUN_TEST ( test_dnd_qd_to_fsmz_mzf );
    RUN_TEST ( test_dnd_qd_to_cpm_name83 );
    RUN_TEST ( test_dnd_cpm_to_qd_name );
    RUN_TEST ( test_dnd_qd_source_changed_refused );
    RUN_TEST ( test_dnd_qd_target_not_clean_refused );
    RUN_TEST ( test_dnd_qd_drop_closes_target_dialogs );
    RUN_TEST ( test_dnd_big_mrs_to_mrs_copy );
    RUN_TEST ( test_dnd_big_mrs_ask_rename );
    RUN_TEST ( test_dnd_big_mrs_overwrite );
    RUN_TEST ( test_dnd_big_cpm_to_cpm_move );
    RUN_TEST ( test_dnd_big_mrs_to_cpm_copy );
    RUN_TEST ( test_dnd_big_to_fsmz_reason );
    RUN_TEST ( test_import_big_raw_mrs_cpm );
    RUN_TEST ( test_dnd_big_cpm_to_mrs_copy );
    RUN_TEST ( test_dnd_big_cpm_ask_rename );
    RUN_TEST ( test_dnd_big_cpm_overwrite );
    RUN_TEST ( test_dnd_big_cpm_to_fsmz_qd_reason );

    TEST_SUMMARY();
}
