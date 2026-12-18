/**
 * @file test_panel_qd.c
 * @brief Testy panelu Directory pro Quick Disk (panel_qd.c) a Put do Quick Disku (dnd_import_files()) bez ImGui.
 *
 * Obrazy vytváří fx_qd.h knihovnou mzdsk_qd v paměti, obraz s poškozenou
 * položkou skládá zapisovač knihovny qd. Testy Put přes session zapisují
 * obraz a MZF do dočasného adresáře (test_make_tmpdir()). Texty se ověřují
 * v anglických msgid (test nenastavuje katalog překladů).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "test_framework.h"

#include "panels/panel_qd.h"
#include "disk_session.h"
#include "dragdrop.h"
#include "config.h"
#include "fx_qd.h"
#include "fs_utf8.h"
#include "i18n.h"
#include "libs/generic_driver/memory_driver.h"
#include "libs/mzdsk_tools/mzdsk_tools.h"


/** @brief Dočasný adresář testů Put (test_make_tmpdir()). */
static char s_tmpdir[256];


/**
 * @brief Text buňky tabulky v evropské sadě.
 * @param d   Model.
 * @param r   Řádek.
 * @param col Sloupec (en_PANEL_QD_COL).
 * @return Statický buffer (platí do dalšího volání).
 */
static const char *cell ( const st_PANEL_QD_DATA *d, int r, int col )
{
    static char buf[PANEL_QD_CELL_MAX];
    panel_qd_cell_text ( d, r, col, false, buf, sizeof ( buf ) );
    return buf;
}


/**
 * @brief Vytvoří MZQ se dvěma soubory, z nichž druhý má velikost v hlavičce jinou než tělo, a za nimi chráněný blok.
 *
 * Soubor 1 ("GOOD", 10 B) je v pořádku, soubor 2 ("BAD") má v hlavičce
 * 20 B a tělo 10 B (QD_DIR_F_SIZE_MISMATCH). Chráněný blok za rozsahem
 * počtu dává nález MZDSK_QD_F_PROTECTED, takže obraz není čistý.
 *
 * @param doc Výstup; vynulovaný nebo uvolněný dokument.
 * @return true = dokument vznikl se dvěma položkami výpisu.
 */
static bool make_damaged ( st_MZDSK_QD_DOC *doc )
{
    memset ( doc, 0, sizeof ( *doc ) );
    st_QD_WRITER w;
    if ( qd_writer_begin ( &w, QD_FORMAT_MZQ, 0 ) != QD_OK ) return false;
    qd_writer_count ( &w, QD_MARKER, 4 );

    uint8_t hbytes[QD_HEADER_SIZE];
    uint8_t body[10];
    for ( int i = 0; i < 10; i++ ) body[i] = (uint8_t) ( 0x30 + i );

    st_QD_FILE_HEADER h;
    memset ( &h, 0, sizeof ( h ) );
    h.ftype = 0x01;
    memset ( h.fname, 0x0D, sizeof ( h.fname ) );
    memcpy ( h.fname, "GOOD", 4 );
    h.fsize = 10;
    h.fstrt = 0x1200;
    h.fexec = 0x1234;
    qd_file_header_encode ( &h, hbytes );
    qd_writer_block ( &w, QD_MARKER, QD_FLAG_HEADER, hbytes, QD_HEADER_SIZE );
    qd_writer_block ( &w, QD_MARKER, QD_FLAG_BODY, body, sizeof ( body ) );

    memset ( h.fname, 0x0D, sizeof ( h.fname ) );
    memcpy ( h.fname, "BAD", 3 );
    h.fsize = 20;
    qd_file_header_encode ( &h, hbytes );
    qd_writer_block ( &w, QD_MARKER, QD_FLAG_HEADER, hbytes, QD_HEADER_SIZE );
    qd_writer_block ( &w, QD_MARKER, QD_FLAG_BODY, body, sizeof ( body ) );

    static const uint8_t prot[6] = { 0x07, 0x03, 0x00, 0x01, 0x02, 0x03 };
    qd_writer_raw ( &w, QD_MARKER, prot, sizeof ( prot ) );

    st_QD_IMAGE img;
    if ( qd_writer_finish ( &w, 4000, &img ) != QD_OK ) return false;
    const en_MZDSK_QD_RES res = mzdsk_qd_doc_from_buffer ( doc, QD_FORMAT_MZQ, img.data, img.size );
    qd_image_free ( &img );
    return res == MZDSK_QD_OK && doc->dir_ok && doc->dir.n_entries == 2;
}


/**
 * @brief Zapíše soubor MZF s ASCII jménem a tělem 16 B.
 * @param path Cesta.
 * @param name Jméno (nejvýš 16 znaků).
 * @return true = zapsáno.
 */
static bool make_mzf ( const char *path, const char *name )
{
    st_MZF_HEADER hdr;
    memset ( &hdr, 0, sizeof ( hdr ) );
    hdr.ftype = 0x01;
    memset ( hdr.fname.name, MZF_FNAME_TERMINATOR, sizeof ( hdr.fname.name ) );
    memcpy ( hdr.fname.name, name, strlen ( name ) );
    hdr.fname.terminator = MZF_FNAME_TERMINATOR;
    hdr.fsize = 16;
    hdr.fstrt = 0x1200;
    hdr.fexec = 0x1200;
    uint8_t body[16];
    for ( int i = 0; i < 16; i++ ) body[i] = (uint8_t) i;
    FILE *f = fopen ( path, "wb" );
    if ( !f ) return false;
    const bool ok = fwrite ( &hdr, sizeof ( hdr ), 1, f ) == 1 && fwrite ( body, 1, sizeof ( body ), f ) == sizeof ( body );
    fclose ( f );
    return ok;
}


/**
 * @brief Připraví obraz MZQ se dvěma soubory v dočasném adresáři a otevře ho v session.
 * @param mgr  Správce session (statický, kvůli velikosti).
 * @param qd   Výstup: cesta k obrazu.
 * @param mzf  Výstup: cesta k MZF se jménem "FILE0" (kolize).
 * @return Session s obrazem, nebo NULL.
 */
static st_MZDISK_SESSION *open_qd_session ( st_MZDISK_SESSION_MANAGER *mgr, char *qd, char *mzf )
{
    if ( !test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqd" ) ) return NULL;
    snprintf ( qd, 512, "%s/disk.mzq", s_tmpdir );
    snprintf ( mzf, 512, "%s/file0.mzf", s_tmpdir );
    st_MZDSK_QD_DOC doc;
    const bool made = fx_qd_make_doc ( &doc, false, 2 ) && fx_qd_write ( &doc, qd );
    mzdsk_qd_doc_free ( &doc );
    if ( !made || !make_mzf ( mzf, "FILE0" ) ) return NULL;

    mzdisk_session_manager_init ( mgr );
    if ( mzdisk_session_open ( mgr, qd ) != MZDSK_RES_OK ) return NULL;
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( mgr, 1 );
    if ( !s || s->media != MZDISK_MEDIA_QD || !s->qd ) return NULL;
    dnd_init ( mgr );
    return s;
}


/**
 * @brief Uklidí session a dočasné soubory testu Put.
 * @param mgr Správce session.
 * @param qd  Cesta k obrazu.
 * @param mzf Cesta k MZF.
 */
static void close_qd_session ( st_MZDISK_SESSION_MANAGER *mgr, const char *qd, const char *mzf )
{
    dnd_init ( NULL );
    mzdisk_session_close_all ( mgr );
    remove ( qd );
    remove ( mzf );
    rmdir ( s_tmpdir );
}


/**
 * @brief Řádky: čísla od 1, adresy hex, bloky od 0 a stav poškozené položky z příznaků výpisu.
 */
static int test_panel_qd_rows ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 2 ), "doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT ( d.is_loaded, "loaded" );
    TEST_ASSERT ( d.clean, "clean" );
    TEST_ASSERT_EQ_INT ( d.file_count, 2 );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_NUM ), "1" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_NUM ), "2" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_NAME ), "FILE0" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_NAME ), "FILE1" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_TYPE ), "01h" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_BYTES ), "100" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_START ), "1200h" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_EXEC ), "1200h" );
    /* blok 0 je počet: soubor 1 = bloky 1 a 2, soubor 2 = bloky 3 a 4 */
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_BLOCKS ), "1 / 2" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_BLOCKS ), "3 / 4" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_STATUS ), "OK" );
    TEST_ASSERT_EQ_INT ( (int) d.revision, (int) doc.revision );
    mzdsk_qd_doc_free ( &doc );

    TEST_ASSERT ( make_damaged ( &doc ), "damaged doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT_EQ_INT ( d.file_count, 2 );
    TEST_ASSERT ( !d.clean, "image with findings is not clean" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_EXEC ), "1234h" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_STATUS ), "OK" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_NAME ), "BAD" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_BYTES ), "20" );
    TEST_ASSERT ( ( d.files[1].flags & QD_DIR_F_SIZE_MISMATCH ) != 0, "size mismatch flag" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_STATUS ), "Size mismatch" );
    /* mimo rozsah: prázdný text */
    TEST_ASSERT_EQ_STR ( cell ( &d, 5, PANEL_QD_COL_NAME ), "" );

    /* více příznaků: první podle pořadí hodnot a počet ostatních */
    char buf[PANEL_QD_CELL_MAX];
    panel_qd_status_text ( QD_DIR_F_BODY_KIND | QD_DIR_F_SIZE_MISMATCH, buf, sizeof ( buf ) );
    TEST_ASSERT_EQ_STR ( buf, "Unusual body flag (+1)" );
    /* vadná hlavička: pole hlavičky se nedomýšlejí */
    d.files[1].flags = QD_DIR_F_HEADER_KIND;
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_NAME ), "?" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_START ), "?" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_STATUS ), "Not a header block" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Obraz s nálezy: úpravy zakázané s důvodem, Get jen pro nepoškozené položky.
 */
static int test_panel_qd_actions_not_clean ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( make_damaged ( &doc ), "damaged doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    const char *reason = NULL;

    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_PUT, false, &reason ), "put disabled" );
    TEST_ASSERT_EQ_STR ( reason, PANEL_QD_NOT_CLEAN_TIP );
    TEST_ASSERT_EQ_STR ( reason, "This image has findings; only reading and copies are allowed." );

    panel_dir_select_only ( &d.dir, d.selected, 0 );
    TEST_ASSERT ( panel_qd_action_enabled ( &d, PANEL_QD_ACT_GET, false, &reason ), "get of a good entry" );
    TEST_ASSERT_NULL ( reason );
    const int edits[3] = { PANEL_QD_ACT_RENAME, PANEL_QD_ACT_DELETE, PANEL_QD_ACT_PROPERTIES };
    for ( int i = 0; i < 3; i++ ) {
        reason = NULL;
        TEST_ASSERT ( !panel_qd_action_enabled ( &d, edits[i], false, &reason ), "edit disabled" );
        TEST_ASSERT_EQ_STR ( reason, PANEL_QD_NOT_CLEAN_TIP );
    }

    /* poškozená položka ve výběru: Get nejde */
    panel_dir_select_only ( &d.dir, d.selected, 1 );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_GET, false, &reason ), "get of damaged entry" );
    TEST_ASSERT ( reason != NULL, "reason for damaged entry" );
    mzdsk_qd_doc_free ( &doc );

    /* čistý obraz: úpravy podle výběru, bez výběru důvod NULL, zaneprázdnění zakáže vše */
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 3 ), "doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT ( panel_qd_action_enabled ( &d, PANEL_QD_ACT_PUT, false, &reason ), "put on clean" );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_GET, false, &reason ), "get without selection" );
    TEST_ASSERT_NULL ( reason );
    panel_dir_select_all ( &d.dir, d.selected, true );
    TEST_ASSERT ( panel_qd_action_enabled ( &d, PANEL_QD_ACT_DELETE, false, NULL ), "delete multi" );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_RENAME, false, NULL ), "rename needs one" );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_PROPERTIES, false, NULL ), "properties needs one" );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_PUT, true, &reason ), "busy" );
    TEST_ASSERT_EQ_STR ( reason, PANEL_DIR_BUSY_ACTION_TIP );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Put s kolizí jména: dotaz bez Overwrite, Auto rename zapíše "FILE0~1" (vlnovka 94h), Skip nic.
 */
static int test_panel_qd_put_collision_auto_rename ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    char qd[512], mzf[512];
    st_MZDISK_SESSION *s = open_qd_session ( &mgr, qd, mzf );
    TEST_ASSERT ( s != NULL, "session" );
    TEST_ASSERT_EQ_INT ( s->qd_dir.file_count, 2 );

    /* model: bez auto_rename kolize, s ním první volné jméno */
    const uint32_t rev = s->qd->revision;
    char name[PANEL_QD_NAME_UTF8_MAX];
    TEST_ASSERT_EQ_INT ( panel_qd_put_mzf_file ( s->qd, mzf, false, name, sizeof ( name ) ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT_EQ_STR ( name, "FILE0" );
    TEST_ASSERT_EQ_INT ( (int) s->qd->revision, (int) rev );

    /* session: Put z počítače se dotáže (režim Ask) a Rename = Auto rename */
    st_DND_IMPORT_ITEM it;
    memset ( &it, 0, sizeof ( it ) );
    it.kind = DND_IMPORT_MZF;
    snprintf ( it.path, sizeof ( it.path ), "%s", mzf );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT_EQ_INT ( (int) dnd_get_ask_target_session_id (), (int) s->id );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), "FILE0" );
    TEST_ASSERT_EQ_INT ( (int) s->qd->revision, (int) rev );

    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( !s->error_dialog.open, "no error after auto rename" );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, 3 );
    TEST_ASSERT_EQ_INT ( s->qd_dir.file_count, 3 );
    const uint8_t want[] = { 'F', 'I', 'L', 'E', '0', 0x94, '1', 0x0D };
    TEST_ASSERT ( memcmp ( s->qd_dir.files[2].hdr.fname, want, sizeof ( want ) ) == 0, "FILE0 0x94 '1'" );
    TEST_ASSERT ( s->is_dirty, "dirty after put" );
    TEST_ASSERT_EQ_INT ( s->last_op_status, LAST_OP_OK );
    TEST_ASSERT_EQ_STR ( s->last_op_msg, "Put" );
    TEST_ASSERT ( s->qd->revision != rev, "revision moved" );
    TEST_ASSERT_EQ_INT ( (int) s->qd_dir.revision, (int) s->qd->revision );

    /* Skip: nic se nezapíše */
    const uint32_t rev2 = s->qd->revision;
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_SKIP, false );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, 3 );
    TEST_ASSERT_EQ_INT ( (int) s->qd->revision, (int) rev2 );

    /* model přímo: auto_rename vybere další volné jméno ~2 */
    TEST_ASSERT_EQ_INT ( panel_qd_put_mzf_file ( s->qd, mzf, true, NULL, 0 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, 4 );
    const uint8_t want2[] = { 'F', 'I', 'L', 'E', '0', 0x94, '2', 0x0D };
    TEST_ASSERT ( memcmp ( s->qd->dir.entries[3].hdr.fname, want2, sizeof ( want2 ) ) == 0, "FILE0 0x94 '2'" );

    close_qd_session ( &mgr, qd, mzf );
    return 0;
}


/**
 * @brief Put do Quick Disku: režim kolize platí beze změny, Ask nabídne Replace, Cancel nic nezapíše,
 *        Overwrite nahradí soubor na jeho místě; obraz s nálezy Put odmítne.
 */
static int test_panel_qd_put_overwrite_replaces ( void )
{
    TEST_ASSERT_EQ_INT ( panel_qd_dup_mode ( MZDSK_EXPORT_DUP_OVERWRITE ), MZDSK_EXPORT_DUP_OVERWRITE );
    TEST_ASSERT_EQ_INT ( panel_qd_dup_mode ( MZDSK_EXPORT_DUP_ASK ), MZDSK_EXPORT_DUP_ASK );
    TEST_ASSERT_EQ_INT ( panel_qd_dup_mode ( MZDSK_EXPORT_DUP_RENAME ), MZDSK_EXPORT_DUP_RENAME );
    TEST_ASSERT_EQ_INT ( panel_qd_dup_mode ( MZDSK_EXPORT_DUP_SKIP ), MZDSK_EXPORT_DUP_SKIP );

    static st_MZDISK_SESSION_MANAGER mgr;
    char qd[512], mzf[512];
    st_MZDISK_SESSION *s = open_qd_session ( &mgr, qd, mzf );
    TEST_ASSERT ( s != NULL, "session" );
    const uint32_t rev = s->qd->revision;

    st_DND_IMPORT_ITEM it;
    memset ( &it, 0, sizeof ( it ) );
    it.kind = DND_IMPORT_MZF;
    snprintf ( it.path, sizeof ( it.path ), "%s", mzf );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    TEST_ASSERT ( dnd_get_ask_can_overwrite (), "Replace offered" );
    TEST_ASSERT_EQ_INT ( (int) s->qd->revision, (int) rev );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, 2 );

    dnd_cancel_ask ();
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s->qd->revision, (int) rev );
    TEST_ASSERT ( !s->is_dirty, "cancel writes nothing" );

    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_OVERWRITE, err, sizeof ( err ) ),
                         MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, 2 );
    TEST_ASSERT_EQ_STR ( cell ( &s->qd_dir, 0, PANEL_QD_COL_NAME ), "FILE0" );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.entries[0].body_size, 16 );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.entries[1].body_size, 100 );
    TEST_ASSERT ( s->is_dirty, "dirty" );

    /* obraz s nálezy: Put odmítne předem s chybovým modálem a nic nezapíše */
    st_MZDSK_QD_DOC bad;
    TEST_ASSERT ( make_damaged ( &bad ), "damaged doc" );
    mzdsk_qd_doc_free ( s->qd );
    *s->qd = bad;
    panel_qd_load ( &s->qd_dir, s->qd );
    TEST_ASSERT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ) != MZDSK_RES_OK,
                  "put into unclean image refused" );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( (int) s->qd->dir.n_entries, 2 );
    TEST_ASSERT ( s->error_dialog.open, "error modal" );

    close_qd_session ( &mgr, qd, mzf );
    return 0;
}


/**
 * @brief Delete více souborů jednou operací; výběr přejde na nejbližší přeživší řádek.
 */
static int test_panel_qd_delete_selection_keeps_nearest ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 5 ), "doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );

    /* bez výběru nic */
    const uint32_t rev0 = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_delete_selected ( &d, &doc, MZDSK_NAME_CHARSET_EU_UTF8 ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev0 );

    /* smazat FILE1 a FILE2: vybraný bude FILE3 (místo prvního smazaného) */
    panel_dir_click ( &d.dir, d.selected, 1, PANEL_DIR_CLICK_PLAIN );
    panel_dir_click ( &d.dir, d.selected, 2, PANEL_DIR_CLICK_CTRL );
    TEST_ASSERT_EQ_INT ( panel_qd_delete_selected ( &d, &doc, MZDSK_NAME_CHARSET_EU_UTF8 ), MZDSK_QD_OK );
    TEST_ASSERT ( doc.revision != rev0, "revision moved" );
    TEST_ASSERT_EQ_INT ( d.file_count, 3 );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_NAME ), "FILE3" );
    TEST_ASSERT_EQ_INT ( panel_qd_count_selected ( &d ), 1 );
    TEST_ASSERT ( d.selected[1], "FILE3 selected" );
    TEST_ASSERT_EQ_INT ( d.dir.anchor, 1 );

    /* smazat poslední: vybraný bude nový poslední */
    panel_dir_select_only ( &d.dir, d.selected, 2 );
    TEST_ASSERT_EQ_INT ( panel_qd_delete_selected ( &d, &doc, MZDSK_NAME_CHARSET_EU_UTF8 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( d.file_count, 2 );
    TEST_ASSERT ( d.selected[1] && !d.selected[0], "last remaining selected" );

    /* s filtrem: smazaný FILE0 skrytý soused za ním se přeskočí na nejbližší zobrazený */
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "OTHER", 10, 1 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "FILE9", 10, 2 ), MZDSK_QD_OK );
    panel_qd_load ( &d, &doc );
    snprintf ( d.dir.filter, sizeof ( d.dir.filter ), "FILE" );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    /* soubory: FILE0, FILE3, OTHER, FILE9; vidět FILE0, FILE3, FILE9 */
    panel_dir_select_only ( &d.dir, d.selected, 1 );
    TEST_ASSERT_EQ_INT ( panel_qd_delete_selected ( &d, &doc, MZDSK_NAME_CHARSET_EU_UTF8 ), MZDSK_QD_OK );
    /* zbylé: FILE0, OTHER (skrytý), FILE9 -> vybraný FILE9 (řádek 2) */
    TEST_ASSERT_EQ_INT ( d.file_count, 3 );
    TEST_ASSERT ( d.selected[2] && !d.selected[1] && !d.selected[0], "nearest visible after" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Rename ponechá výběr na témže čísle; neplatné jméno nic nezmění.
 */
static int test_panel_qd_rename_keeps_selection ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 3 ), "doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_only ( &d.dir, d.selected, 1 );

    TEST_ASSERT_EQ_INT ( panel_qd_rename ( &d, &doc, 1, "NEWNAME", MZDSK_NAME_CHARSET_EU_UTF8 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_NAME ), "NEWNAME" );
    TEST_ASSERT_EQ_INT ( panel_qd_count_selected ( &d ), 1 );
    TEST_ASSERT ( d.selected[1], "same number selected" );
    TEST_ASSERT_EQ_INT ( d.dir.anchor, 1 );

    /* neplatné jméno: příliš dlouhé, prázdné, existující */
    const uint32_t rev = doc.revision;
    TEST_ASSERT ( panel_qd_name_invalid_reason ( "ABCDEFGHIJKLMNOPQ", false ) != NULL, "too long" );
    TEST_ASSERT ( panel_qd_name_invalid_reason ( "", false ) != NULL, "empty" );
    TEST_ASSERT_NULL ( panel_qd_name_invalid_reason ( "OK NAME", false ) );
    TEST_ASSERT_EQ_INT ( panel_qd_rename ( &d, &doc, 1, "ABCDEFGHIJKLMNOPQ", MZDSK_NAME_CHARSET_EU_UTF8 ),
                         MZDSK_QD_ERR_NAME );
    TEST_ASSERT_EQ_INT ( panel_qd_rename ( &d, &doc, 1, "FILE0", MZDSK_NAME_CHARSET_EU_UTF8 ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_NAME ), "NEWNAME" );
    TEST_ASSERT ( d.selected[1], "selection kept after failure" );
    TEST_ASSERT_EQ_INT ( panel_qd_rename ( &d, &doc, 7, "X", MZDSK_NAME_CHARSET_EU_UTF8 ), MZDSK_QD_ERR_INDEX );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Show in Directory z Track: panel_qd_reveal() vymaže filtr, vybere jen soubor a požádá o posun.
 */
static int test_panel_qd_reveal_clears_filter ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 3 ), "doc" );
    panel_qd_load ( &d, &doc );
    snprintf ( d.dir.filter, sizeof ( d.dir.filter ), "%s", "FILE0" );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_only ( &d.dir, d.selected, 0 );

    TEST_ASSERT ( panel_qd_reveal ( &d, 2, MZDSK_NAME_CHARSET_EU_UTF8 ), "file 2 found" );
    TEST_ASSERT_EQ_STR ( d.dir.filter, "" );
    TEST_ASSERT_EQ_INT ( panel_qd_count_selected ( &d ), 1 );
    TEST_ASSERT ( d.selected[2], "file 2 selected" );
    TEST_ASSERT_EQ_INT ( d.dir.anchor, 2 );
    TEST_ASSERT ( d.dir.scroll_to_selected, "scroll requested" );

    /* neexistující soubor: nic se nemění */
    d.dir.scroll_to_selected = false;
    TEST_ASSERT ( !panel_qd_reveal ( &d, 3, MZDSK_NAME_CHARSET_EU_UTF8 ), "no file 3" );
    TEST_ASSERT ( !panel_qd_reveal ( &d, -1, MZDSK_NAME_CHARSET_EU_UTF8 ), "negative" );
    TEST_ASSERT ( !panel_qd_reveal ( NULL, 0, MZDSK_NAME_CHARSET_EU_UTF8 ), "NULL" );
    TEST_ASSERT ( d.selected[2], "selection kept" );
    TEST_ASSERT ( !d.dir.scroll_to_selected, "no scroll" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Properties: velikost a extra jen ke čtení, zápis změní adresy a komentář, ne velikost.
 */
static int test_panel_qd_properties_fsize_readonly ( void )
{
    TEST_ASSERT ( !panel_qd_prop_editable ( PANEL_QD_PROP_SIZE ), "size read-only" );
    TEST_ASSERT ( !panel_qd_prop_editable ( PANEL_QD_PROP_EXTRA ), "extra read-only" );
    TEST_ASSERT ( panel_qd_prop_editable ( PANEL_QD_PROP_NAME ), "name" );
    TEST_ASSERT ( panel_qd_prop_editable ( PANEL_QD_PROP_TYPE ), "type" );
    TEST_ASSERT ( panel_qd_prop_editable ( PANEL_QD_PROP_START ), "start" );
    TEST_ASSERT ( panel_qd_prop_editable ( PANEL_QD_PROP_EXEC ), "exec" );
    TEST_ASSERT ( panel_qd_prop_editable ( PANEL_QD_PROP_COMMENT ), "comment" );
    TEST_ASSERT ( !panel_qd_prop_editable ( PANEL_QD_PROP_COUNT ), "out of range" );

    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 2 ), "doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_only ( &d.dir, d.selected, 0 );

    TEST_ASSERT ( panel_qd_props_open ( &d, 0, MZDSK_NAME_CHARSET_EU_UTF8 ), "open" );
    TEST_ASSERT_EQ_STR ( d.dlg.props.name, "FILE0" );
    TEST_ASSERT_EQ_INT ( (int) d.dlg.props.fsize, 100 );
    TEST_ASSERT_EQ_INT ( (int) d.dlg.props.hdr.value[1], 0x1200 );
    TEST_ASSERT ( !panel_qd_props_changed ( &d ), "nothing changed yet" );

    /* velikost ve formuláři se nezapíše (Properties tělo nemění) */
    d.dlg.props.fsize = 50;
    d.dlg.props.hdr.value[0] = 0x05;
    d.dlg.props.hdr.value[1] = 0x2000;
    d.dlg.props.hdr.value[2] = 0x2010;
    snprintf ( d.dlg.props.cmnt, sizeof ( d.dlg.props.cmnt ), "HELLO" );
    TEST_ASSERT ( panel_qd_props_changed ( &d ), "changed" );
    TEST_ASSERT_NULL ( panel_qd_props_invalid_reason ( &d ) );
    const uint32_t rev = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_props_apply ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( doc.revision != rev, "revision moved" );
    TEST_ASSERT ( !d.dlg.props.open, "form closed" );
    TEST_ASSERT ( d.selected[0], "still selected" );

    st_QD_FILE_HEADER h;
    uint8_t *hbody = NULL;
    uint32_t hlen = 0;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( &doc, 0, &h, &hbody, &hlen ), MZDSK_QD_OK );
    free ( hbody );
    TEST_ASSERT_EQ_INT ( (int) hlen, 100 );
    TEST_ASSERT_EQ_INT ( (int) h.fsize, 100 );
    TEST_ASSERT_EQ_INT ( (int) h.ftype, 0x05 );
    TEST_ASSERT_EQ_INT ( (int) h.fstrt, 0x2000 );
    TEST_ASSERT_EQ_INT ( (int) h.fexec, 0x2010 );
    TEST_ASSERT ( memcmp ( h.cmnt, "HELLO", 5 ) == 0, "comment" );
    TEST_ASSERT_EQ_INT ( (int) h.cmnt[5], 0 );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_START ), "2000h" );

    /* neplatné hodnoty: zápis se odmítne a formulář zůstane otevřený */
    TEST_ASSERT ( panel_qd_props_open ( &d, 0, MZDSK_NAME_CHARSET_EU_UTF8 ), "reopen" );
    d.dlg.props.hdr.value[1] = 0x10000;
    TEST_ASSERT ( panel_qd_props_invalid_reason ( &d ) != NULL, "address over FFFFh" );
    TEST_ASSERT_EQ_INT ( panel_qd_props_apply ( &d, &doc ), MZDSK_QD_ERR_NAME );
    TEST_ASSERT ( d.dlg.props.open, "form stays open" );
    d.dlg.props.hdr.value[1] = 0x2000;
    snprintf ( d.dlg.props.cmnt, sizeof ( d.dlg.props.cmnt ), "%s", "0123456789012345678901234567890123456789" );
    TEST_ASSERT ( panel_qd_props_invalid_reason ( &d ) != NULL, "comment over 38 chars" );
    snprintf ( d.dlg.props.cmnt, sizeof ( d.dlg.props.cmnt ), "HELLO" );
    snprintf ( d.dlg.props.name, sizeof ( d.dlg.props.name ), "FILE1" );
    TEST_ASSERT_EQ_INT ( panel_qd_props_apply ( &d, &doc ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT ( d.dlg.props.open, "form stays open after collision" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_NAME ), "FILE0" );

    /* vadná hlavička: formulář se neotevře */
    d.files[1].flags = QD_DIR_F_HEADER_KIND;
    TEST_ASSERT ( !panel_qd_props_open ( &d, 1, MZDSK_NAME_CHARSET_EU_UTF8 ), "no props for bad header" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Prázdné stavy tabulky, souhrn a Get do souboru MZF.
 */
static int test_panel_qd_empty_states_and_get ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 0 ), "empty doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT_EQ_INT ( panel_qd_empty_state ( &d ), PANEL_QD_EMPTY_NO_FILES );
    mzdsk_qd_doc_free ( &doc );

    TEST_ASSERT ( fx_qd_make_protected ( &doc ), "protected doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT_EQ_INT ( panel_qd_empty_state ( &d ), PANEL_QD_EMPTY_EXTRA_BLOCKS );
    mzdsk_qd_doc_free ( &doc );

    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 2 ), "doc" );
    panel_qd_load ( &d, &doc );
    snprintf ( d.dir.filter, sizeof ( d.dir.filter ), "zzz" );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT_EQ_INT ( panel_qd_empty_state ( &d ), PANEL_QD_EMPTY_NO_MATCHES );
    d.dir.filter[0] = '\0';
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT_EQ_INT ( panel_qd_empty_state ( &d ), PANEL_QD_EMPTY_NONE );

    /* bez platného dokumentu: žádný počet */
    panel_qd_load ( &d, NULL );
    TEST_ASSERT_EQ_INT ( panel_qd_empty_state ( &d ), PANEL_QD_EMPTY_NO_COUNT );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );

    /* jméno souboru v počítači */
    char host[128];
    panel_qd_host_file_name ( &d.files[0], false, host, sizeof ( host ) );
    TEST_ASSERT_EQ_STR ( host, "FILE0.mzf" );
    st_PANEL_QD_FILE f = d.files[0];
    memset ( f.hdr.fname, 0x0D, sizeof ( f.hdr.fname ) );
    memcpy ( f.hdr.fname, "A/B:C", 5 );
    panel_qd_host_file_name ( &f, false, host, sizeof ( host ) );
    TEST_ASSERT_EQ_STR ( host, "A_B_C.mzf" );

    /* Get: MZF s hlavičkou z QD a tělem; cizí `<cíl>.qdtmp` zůstane beze změny (finální review I2) */
    char dir[256], path[512], foreign[600];
    TEST_ASSERT ( test_make_tmpdir ( dir, sizeof ( dir ), "pqdget" ) != NULL, "tmpdir" );
    snprintf ( path, sizeof ( path ), "%s/FILE1.mzf", dir );
    snprintf ( foreign, sizeof ( foreign ), "%s.qdtmp", path );
    FILE *ff = fopen ( foreign, "wb" );
    TEST_ASSERT ( ff != NULL, "foreign temporary-like file" );
    fputs ( "FOREIGN", ff );
    fclose ( ff );
    TEST_ASSERT_EQ_INT ( panel_qd_get_file ( &doc, 1, path ), MZDSK_QD_OK );
    uint32_t fsz = 0;
    uint8_t *fdata = fx_qd_read_file ( foreign, &fsz );
    TEST_ASSERT ( fdata != NULL && fsz == 7 && memcmp ( fdata, "FOREIGN", 7 ) == 0, "foreign .qdtmp unchanged" );
    free ( fdata );
    remove ( foreign );
    uint32_t size = 0;
    uint8_t *data = fx_qd_read_file ( path, &size );
    TEST_ASSERT ( data != NULL, "read back" );
    TEST_ASSERT_EQ_INT ( (int) size, 128 + 100 );
    TEST_ASSERT_EQ_INT ( (int) data[0], 0x01 );
    TEST_ASSERT ( memcmp ( data + 1, "FILE1", 5 ) == 0, "name" );
    TEST_ASSERT_EQ_INT ( (int) data[1 + 5], 0x0D );
    TEST_ASSERT_EQ_INT ( (int) ( data[0x12] | ( data[0x13] << 8 ) ), 100 );
    TEST_ASSERT_EQ_INT ( (int) ( data[0x14] | ( data[0x15] << 8 ) ), 0x1200 );
    TEST_ASSERT_EQ_INT ( (int) data[128], (int) (uint8_t) ( 0 * 7 + 1 ) );
    free ( data );
    remove ( path );
    rmdir ( dir );

    /* souhrn z modelu Info */
    static st_PANEL_QD_INFO_DATA info;
    panel_qd_info_load ( &info, &doc );
    char sum[256];
    panel_qd_summary_text ( &info, sum, sizeof ( sum ) );
    TEST_ASSERT ( strstr ( sum, "Free" ) != NULL, "summary has free space" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Vytvoří prázdný disk CP/M SD v souboru (jako test_dragdrop.c).
 * @param path Cesta k DSK.
 * @return true = soubor vznikl.
 */
static bool make_cpm_dsk ( const char *path )
{
    st_HANDLER h;
    memset ( &h, 0, sizeof ( h ) );
    h.driver = &g_memory_driver_realloc;
    h.spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h.spec.memspec.size = 1;
    h.type = HANDLER_TYPE_MEMORY;
    h.status = HANDLER_STATUS_READY;
    if ( !h.spec.memspec.ptr ) return false;
    if ( mzdsk_tools_format_cpm_sd ( &h, 160, 2 ) != EXIT_SUCCESS ) {
        free ( h.spec.memspec.ptr );
        return false;
    }
    FILE *f = fopen ( path, "wb" );
    const bool ok = f && fwrite ( h.spec.memspec.ptr, 1, h.spec.memspec.size, f ) == h.spec.memspec.size;
    if ( f ) fclose ( f );
    free ( h.spec.memspec.ptr );
    return ok;
}


/**
 * @brief Dotaz kolize na Quick Disku v okně, které předtím drželo CP/M: jméno QD (16 znaků, sada panelu), ne 8.3 (review I1, M2).
 *
 * session_load_qd() vynuluje detect_result a dnd_conflict_name() rozhoduje
 * podle média QD dřív než podle detect_result. Jméno se převádí v sadě,
 * kterou naposledy použil panel (`qd_dir.name_jp`).
 */
static int test_panel_qd_conflict_name_after_dsk ( void )
{
    static st_MZDISK_SESSION_MANAGER mgr;
    char dsk[512], qd[512], mzf[512];
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqdcn" ) != NULL, "tmpdir" );
    snprintf ( dsk, sizeof ( dsk ), "%s/cpm.dsk", s_tmpdir );
    snprintf ( qd, sizeof ( qd ), "%s/disk.mzq", s_tmpdir );
    snprintf ( mzf, sizeof ( mzf ), "%s/long.mzf", s_tmpdir );
    TEST_ASSERT ( make_cpm_dsk ( dsk ), "cpm dsk" );
    st_MZDSK_QD_DOC doc;
    const bool made = fx_qd_make_doc ( &doc, false, 1 ) && fx_qd_write ( &doc, qd );
    mzdsk_qd_doc_free ( &doc );
    TEST_ASSERT ( made, "qd image" );

    /* první znak, jehož evropská a japonská podoba se liší */
    uint8_t diff = 0;
    char eu[16], jpn[16];
    for ( int b = 0x80; b <= 0xFF && diff == 0; b++ ) {
        uint8_t n[MZDSK_QD_NAME_SIZE];
        memset ( n, MZDSK_QD_NAME_TERMINATOR, sizeof ( n ) );
        n[0] = (uint8_t) b;
        mzdsk_qd_name_to_utf8 ( n, false, eu, sizeof ( eu ) );
        mzdsk_qd_name_to_utf8 ( n, true, jpn, sizeof ( jpn ) );
        if ( eu[0] != '\0' && jpn[0] != '\0' && strcmp ( eu, jpn ) != 0 ) diff = (uint8_t) b;
    }
    TEST_ASSERT ( diff != 0, "EU/JP differ somewhere" );
    char long_name[17];
    snprintf ( long_name, sizeof ( long_name ), "LONGNAME12345%c", (char) diff );
    TEST_ASSERT ( make_mzf ( mzf, long_name ), "mzf" );

    mzdisk_session_manager_init ( &mgr );
    TEST_ASSERT_EQ_INT ( mzdisk_session_open ( &mgr, dsk ), MZDSK_RES_OK );
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( &mgr, 1 );
    TEST_ASSERT ( s != NULL, "session" );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_CPM );
    dnd_init ( &mgr );

    /* stejné okno: CP/M nahradí Quick Disk */
    TEST_ASSERT_EQ_INT ( mzdisk_session_load ( s, qd ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( s->media, MZDISK_MEDIA_QD );
    TEST_ASSERT_EQ_INT ( s->detect_result.type, MZDSK_FS_UNKNOWN );

    st_DND_IMPORT_ITEM it;
    memset ( &it, 0, sizeof ( it ) );
    it.kind = DND_IMPORT_MZF;
    snprintf ( it.path, sizeof ( it.path ), "%s", mzf );
    char err[256];
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );

    /* druhý Put stejného souboru: dotaz se jménem QD v japonské sadě panelu */
    panel_qd_dir_update ( &s->qd_dir, MZDSK_NAME_CHARSET_JP_UTF8 );
    TEST_ASSERT ( s->qd_dir.name_jp, "panel charset JP" );
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 1 );
    char want[64];
    snprintf ( want, sizeof ( want ), "LONGNAME12345%s", jpn );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), want );
    dnd_cancel_ask ();

    /* evropská sada panelu: evropská podoba */
    panel_qd_dir_update ( &s->qd_dir, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT_EQ_INT ( dnd_import_files ( s->id, &it, 1, MZDSK_EXPORT_DUP_ASK, err, sizeof ( err ) ), MZDSK_RES_OK );
    snprintf ( want, sizeof ( want ), "LONGNAME12345%s", eu );
    TEST_ASSERT_EQ_STR ( dnd_get_ask_conflict_name (), want );
    dnd_cancel_ask ();

    dnd_init ( NULL );
    mzdisk_session_close_all ( &mgr );
    remove ( dsk );
    remove ( qd );
    remove ( mzf );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Rename s kolizí jména: modál zůstane otevřený s chybou, dokud se jméno nezmění (review M3).
 */
static int test_panel_qd_rename_error_keeps_dialog ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    panel_qd_dlg_release ( &d );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );

    /* rozpracovaný hromadný Get končí načtením (indexy by mohly patřit jiným souborům) i zavřením dialogů */
    d.bulk_get.active = d.bulk_get.ask_pending = true;
    panel_qd_load ( &d, &doc );
    TEST_ASSERT ( !d.bulk_get.active && !d.bulk_get.ask_pending, "Get ended by load" );
    d.bulk_get.active = d.bulk_get.ask_pending = true;
    panel_qd_dlg_release ( &d );
    TEST_ASSERT ( !d.bulk_get.active && !d.bulk_get.ask_pending, "Get ended by release" );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );

    TEST_ASSERT ( panel_qd_rename_open ( &d, 1, false ), "open" );
    TEST_ASSERT ( d.dlg.pending_rename, "pending" );
    TEST_ASSERT_EQ_STR ( d.dlg.rename_buf, "FILE1" );
    TEST_ASSERT_NULL ( panel_qd_rename_error ( &d, false ) );

    /* modál při potvrzení zavřel: kolize ho znovu otevře s chybou */
    const uint32_t rev = doc.revision;
    snprintf ( d.dlg.rename_buf, sizeof ( d.dlg.rename_buf ), "FILE0" );
    d.dlg.pending_rename = false;
    TEST_ASSERT_EQ_INT ( panel_qd_rename_submit ( &d, &doc, MZDSK_NAME_CHARSET_EU_UTF8 ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT ( d.dlg.pending_rename, "dialog stays open" );
    TEST_ASSERT_EQ_INT ( d.dlg.rename_index, 1 );
    TEST_ASSERT_EQ_STR ( d.dlg.rename_buf, "FILE0" );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );
    TEST_ASSERT ( panel_qd_rename_error ( &d, false ) != NULL, "error shown" );
    TEST_ASSERT_EQ_STR ( panel_qd_rename_error ( &d, false ),
                         panel_qd_res_reason ( MZDSK_QD_ERR_EXISTS, doc.lib_err ) );

    /* jiné jméno chybu skryje a zápis projde */
    snprintf ( d.dlg.rename_buf, sizeof ( d.dlg.rename_buf ), "OTHER" );
    TEST_ASSERT_NULL ( panel_qd_rename_error ( &d, false ) );
    TEST_ASSERT_EQ_INT ( panel_qd_rename_submit ( &d, &doc, MZDSK_NAME_CHARSET_EU_UTF8 ), MZDSK_QD_OK );
    TEST_ASSERT ( !d.dlg.pending_rename, "closed after success" );
    TEST_ASSERT_EQ_INT ( d.dlg.rename_index, -1 );
    TEST_ASSERT_NULL ( d.dlg.rename_error );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_NAME ), "OTHER" );

    /* validace má přednost: prázdné jméno */
    TEST_ASSERT ( panel_qd_rename_open ( &d, 0, false ), "reopen" );
    d.dlg.rename_buf[0] = '\0';
    TEST_ASSERT ( panel_qd_rename_error ( &d, false ) != NULL, "empty name" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Properties s kolizí jména: formulář zůstane otevřený s chybou knihovny a hodnotami (review M3).
 */
static int test_panel_qd_props_error_keeps_form ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    panel_qd_dlg_release ( &d );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );

    TEST_ASSERT ( panel_qd_props_open ( &d, 0, MZDSK_NAME_CHARSET_EU_UTF8 ), "open" );
    TEST_ASSERT_NULL ( d.dlg.props.error );
    snprintf ( d.dlg.props.name, sizeof ( d.dlg.props.name ), "FILE1" );
    d.dlg.props.hdr.value[1] = 0x3000;
    snprintf ( d.dlg.props.cmnt, sizeof ( d.dlg.props.cmnt ), "KEEP ME" );
    /* modál při potvrzení zavřel */
    d.dlg.props.open = false;
    const uint32_t rev = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_props_apply ( &d, &doc ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT ( d.dlg.props.open, "form reopened" );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );
    TEST_ASSERT_EQ_STR ( d.dlg.props.name, "FILE1" );
    TEST_ASSERT_EQ_STR ( d.dlg.props.cmnt, "KEEP ME" );
    TEST_ASSERT_EQ_INT ( (int) d.dlg.props.hdr.value[1], 0x3000 );
    TEST_ASSERT_EQ_STR ( panel_qd_props_error ( &d ), panel_qd_res_reason ( MZDSK_QD_ERR_EXISTS, doc.lib_err ) );

    /* validace má přednost před chybou zápisu */
    snprintf ( d.dlg.props.cmnt, sizeof ( d.dlg.props.cmnt ), "%s", "0123456789012345678901234567890123456789" );
    TEST_ASSERT_EQ_STR ( panel_qd_props_error ( &d ), panel_qd_props_invalid_reason ( &d ) );

    /* oprava jména: zápis projde, chyba zmizí, formulář se zavře */
    snprintf ( d.dlg.props.cmnt, sizeof ( d.dlg.props.cmnt ), "KEEP ME" );
    snprintf ( d.dlg.props.name, sizeof ( d.dlg.props.name ), "RENAMED" );
    TEST_ASSERT_EQ_INT ( panel_qd_props_apply ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( !d.dlg.props.open, "closed" );
    TEST_ASSERT_NULL ( d.dlg.props.error );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_NAME ), "RENAMED" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 0, PANEL_QD_COL_START ), "3000h" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Načtení modelu s jinou revizí dokumentu zavře dialogy (Rename, Properties, Delete);
 *        se stejnou revizí je ponechá (nález M1 úkolu 7, přetažení do okna, úkol 11).
 */
static int test_panel_qd_load_new_revision_closes_dialogs ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    panel_qd_dlg_release ( &d );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, false, 2 ), "doc" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );

    TEST_ASSERT ( panel_qd_rename_open ( &d, 1, false ), "rename" );
    TEST_ASSERT ( panel_qd_props_open ( &d, 1, MZDSK_NAME_CHARSET_EU_UTF8 ), "props" );
    d.dlg.pending_delete = true;

    /* stejná revize (např. přenačtení panelů bez úpravy): dialogy zůstanou */
    panel_qd_load ( &d, &doc );
    TEST_ASSERT ( d.dlg.pending_rename, "rename kept" );
    TEST_ASSERT_EQ_INT ( d.dlg.rename_index, 1 );
    TEST_ASSERT ( d.dlg.props.open, "props kept" );
    TEST_ASSERT ( d.dlg.pending_delete, "delete kept" );

    /* úprava mimo panel (přetažení, Put): index dialogu může ukazovat na jiný soubor */
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "NEW", 10, 1 ), MZDSK_QD_OK );
    panel_qd_load ( &d, &doc );
    TEST_ASSERT ( !d.dlg.pending_rename, "rename closed" );
    TEST_ASSERT_EQ_INT ( d.dlg.rename_index, -1 );
    TEST_ASSERT ( !d.dlg.props.open, "props closed" );
    TEST_ASSERT_EQ_INT ( d.dlg.props.row, -1 );
    TEST_ASSERT ( !d.dlg.pending_delete, "delete closed" );
    TEST_ASSERT_EQ_INT ( d.file_count, 3 );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Dokument s modelem: FILE0 až FILE<n-1> v MZQ nebo QDF, viditelnost přepočtená.
 * @param d   Model (vynuluje se).
 * @param doc Dokument.
 * @param qdf true = QDF.
 * @param n   Počet souborů.
 * @return true = připraveno.
 */
static bool open_model ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, bool qdf, int n )
{
    memset ( d, 0, sizeof ( *d ) );
    panel_qd_dlg_release ( d );
    if ( !fx_qd_make_doc ( doc, qdf, n ) ) return false;
    panel_qd_load ( d, doc );
    panel_qd_dir_update ( d, MZDSK_NAME_CHARSET_EU_UTF8 );
    return true;
}


/** @brief Jeden záznam zkušebního MZT. */
typedef struct st_TEST_REC {
    const char *name;       /**< jméno v ASCII (nejvýš 16 znaků) */
    uint32_t len;           /**< délka těla */
    uint8_t seed;           /**< bajt i těla je i * 7 + seed (jako fx_qd_put()) */
    bool long_comment;      /**< nenulový bajt komentáře za 38. pozicí */
} st_TEST_REC;


/**
 * @brief Zapíše MZF záznamy za sebou (jeden = MZF, víc = MZT) do souboru s cestou v UTF-8.
 *
 * Záznam CMTSPEED bez těla dostane typ 00h (hlavička rychlosti UniCMT), ostatní 01h.
 *
 * @param path Cesta.
 * @param rec  Záznamy.
 * @param n    Počet.
 * @return true = zapsáno.
 */
static bool write_mzt ( const char *path, const st_TEST_REC *rec, int n )
{
    FILE *f = mzdisk_fs_fopen ( path, "wb" );
    if ( !f ) return false;
    bool ok = true;
    for ( int k = 0; k < n && ok; k++ ) {
        uint8_t h[128];
        memset ( h, 0, sizeof ( h ) );
        h[0] = ( rec[k].len == 0 && strcmp ( rec[k].name, "CMTSPEED" ) == 0 ) ? 0x00 : 0x01;
        memset ( h + 1, 0x0D, 17 );
        memcpy ( h + 1, rec[k].name, strlen ( rec[k].name ) );
        h[0x12] = (uint8_t) ( rec[k].len & 0xFF );
        h[0x13] = (uint8_t) ( rec[k].len >> 8 );
        h[0x15] = 0x20;
        h[0x17] = 0x30;
        if ( rec[k].long_comment ) h[0x18 + 50] = 'X';
        ok = fwrite ( h, sizeof ( h ), 1, f ) == 1;
        for ( uint32_t i = 0; i < rec[k].len && ok; i++ ) ok = fputc ( (uint8_t) ( i * 7 + rec[k].seed ), f ) != EOF;
    }
    return fclose ( f ) == 0 && ok;
}


/**
 * @brief Ověří soubor na disku: jméno (ASCII), délku a tělo z fx_qd_put() / write_mzt().
 * @param doc   Dokument.
 * @param index Pořadí od 0.
 * @param name  Očekávané jméno.
 * @param len   Očekávaná délka.
 * @param seed  Semínko těla.
 * @return true = shoda.
 */
static bool entry_is ( const st_MZDSK_QD_DOC *doc, uint32_t index, const char *name, uint32_t len, uint8_t seed )
{
    st_QD_FILE_HEADER h;
    uint8_t *body = NULL;
    uint32_t n = 0;
    if ( mzdsk_qd_get_entry ( doc, index, &h, &body, &n ) != MZDSK_QD_OK ) return false;
    const size_t nl = strlen ( name );
    bool ok = memcmp ( h.fname, name, nl ) == 0 && ( nl == 16 || h.fname[nl] == 0x0D ) && n == len;
    for ( uint32_t i = 0; i < n && ok; i++ ) ok = body[i] == (uint8_t) ( i * 7 + seed );
    free ( body );
    return ok;
}


/**
 * @brief Povolení akcí nabídky More: Replace jen s jedním vybraným souborem, Change order od dvou souborů,
 *        obraz s nálezy dovolí jen Export MZT.
 */
static int test_qd_more_actions_enabled ( void )
{
    static st_PANEL_QD_DATA d;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( open_model ( &d, &doc, false, 2 ), "model" );
    const char *why = NULL;
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_REPLACE, false, &why ), "no selection" );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_EXPORT_MZT, false, &why ), "no selection" );
    TEST_ASSERT ( panel_qd_action_enabled ( &d, PANEL_QD_ACT_ORDER, false, &why ), "order" );
    TEST_ASSERT ( panel_qd_action_enabled ( &d, PANEL_QD_ACT_PUT_RAW, false, &why ), "raw" );
    TEST_ASSERT ( panel_qd_action_enabled ( &d, PANEL_QD_ACT_IMPORT_MZT, false, &why ), "import" );
    panel_dir_select_only ( &d.dir, d.selected, 1 );
    TEST_ASSERT ( panel_qd_action_enabled ( &d, PANEL_QD_ACT_REPLACE, false, &why ), "one selected" );
    TEST_ASSERT ( panel_qd_action_enabled ( &d, PANEL_QD_ACT_EXPORT_MZT, false, &why ), "one selected" );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_ORDER, true, &why ), "busy" );
    TEST_ASSERT_EQ_STR ( why, PANEL_DIR_BUSY_ACTION_TIP );
    panel_dir_select_all ( &d.dir, d.selected, true );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_REPLACE, false, &why ), "two selected" );
    mzdsk_qd_doc_free ( &doc );

    TEST_ASSERT ( open_model ( &d, &doc, false, 1 ), "model" );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_ORDER, false, &why ), "one file" );
    TEST_ASSERT ( !panel_qd_order_open ( &d ), "order dialog refused" );
    mzdsk_qd_doc_free ( &doc );

    /* obraz s nálezy: GOOD v pořádku, BAD poškozený */
    memset ( &d, 0, sizeof ( d ) );
    TEST_ASSERT ( make_damaged ( &doc ), "damaged" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_only ( &d.dir, d.selected, 0 );
    static const int edits[4] = { PANEL_QD_ACT_REPLACE, PANEL_QD_ACT_ORDER, PANEL_QD_ACT_PUT_RAW,
                                  PANEL_QD_ACT_IMPORT_MZT };
    for ( int i = 0; i < 4; i++ ) {
        TEST_ASSERT ( !panel_qd_action_enabled ( &d, edits[i], false, &why ), "not clean" );
        TEST_ASSERT_EQ_STR ( why, PANEL_QD_NOT_CLEAN_TIP );
    }
    TEST_ASSERT ( panel_qd_action_enabled ( &d, PANEL_QD_ACT_EXPORT_MZT, false, &why ), "export of a good file" );
    panel_dir_select_only ( &d.dir, d.selected, 1 );
    TEST_ASSERT ( !panel_qd_action_enabled ( &d, PANEL_QD_ACT_EXPORT_MZT, false, &why ), "damaged file" );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Change order: posun drží vybraný soubor a zastaví se na kraji, Apply dá stejné bajty jako
 *        mzdsk_qd_reorder() a výběr adresáře jde za svými soubory; chyba nechá modál otevřený.
 */
static int test_qd_order_move_and_apply ( void )
{
    static st_PANEL_QD_DATA d;
    st_MZDSK_QD_DOC doc, want;
    TEST_ASSERT ( open_model ( &d, &doc, true, 4 ), "model" );
    memset ( &want, 0, sizeof ( want ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &want ), MZDSK_QD_OK );
    const uint32_t rev = doc.revision;

    /* filtr pořadí neomezuje: dialog má všechny soubory */
    snprintf ( d.dir.filter, sizeof ( d.dir.filter ), "FILE3" );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_select_only ( &d.dir, d.selected, 3 );
    TEST_ASSERT ( panel_qd_order_open ( &d ), "open" );
    TEST_ASSERT_EQ_INT ( d.dlg.order.n, 4 );
    TEST_ASSERT_EQ_INT ( d.dlg.order.sel, 3 );
    TEST_ASSERT ( !panel_qd_order_changed ( &d ), "unchanged" );

    TEST_ASSERT ( !panel_qd_order_move ( &d, 1 ), "already last" );
    TEST_ASSERT ( panel_qd_order_move ( &d, -1 ), "up" );
    TEST_ASSERT ( panel_qd_order_move ( &d, -1 ), "up" );
    TEST_ASSERT_EQ_INT ( d.dlg.order.sel, 1 );
    const int moved[4] = { 0, 3, 1, 2 };
    TEST_ASSERT ( memcmp ( d.dlg.order.order, moved, sizeof ( moved ) ) == 0, "FILE3 is second" );
    TEST_ASSERT ( panel_qd_order_changed ( &d ), "changed" );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );

    /* výběr dvou souborů včetně přesunutého */
    d.dir.filter[0] = '\0';
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    panel_dir_click ( &d.dir, d.selected, 0, PANEL_DIR_CLICK_CTRL );

    /* chyba zápisu: modál zůstane s důvodem */
    mzdsk_qd_test_corrupt_after_op ( doc.dir.layout.blocks[doc.dir.entries[0].body_block].payload_offset + 10 );
    const en_MZDSK_QD_RES bad = panel_qd_order_apply ( &d, &doc );
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    TEST_ASSERT ( bad != MZDSK_QD_OK, "failure" );
    TEST_ASSERT ( d.dlg.order.open && d.dlg.order.error, "dialog stays open with a reason" );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );

    TEST_ASSERT_EQ_INT ( panel_qd_order_apply ( &d, &doc ), MZDSK_QD_OK );
    const uint32_t perm[4] = { 0, 3, 1, 2 };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_reorder ( &want, perm, 4 ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) doc.img.size, (int) want.img.size );
    TEST_ASSERT ( memcmp ( doc.img.data, want.img.data, want.img.size ) == 0, "same bytes as mzdsk_qd_reorder" );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev + 1 );
    TEST_ASSERT ( !d.dlg.order.open, "dialog closed" );
    TEST_ASSERT_EQ_STR ( cell ( &d, 1, PANEL_QD_COL_NAME ), "FILE3" );
    TEST_ASSERT ( d.selected[0] && d.selected[1] && !d.selected[2] && !d.selected[3], "selection follows the files" );
    mzdsk_qd_doc_free ( &doc );
    mzdsk_qd_doc_free ( &want );
    return 0;
}


/** @brief Change order beze změny (i po posunu tam a zpět): Apply zakázané a dokument ani revize se nemění. */
static int test_qd_order_apply_no_change ( void )
{
    static st_PANEL_QD_DATA d;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( open_model ( &d, &doc, false, 3 ), "model" );
    const uint32_t rev = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_order_apply ( &d, &doc ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT ( panel_qd_order_open ( &d ), "open" );
    TEST_ASSERT_EQ_INT ( d.dlg.order.sel, 0 );
    TEST_ASSERT ( !panel_qd_order_changed ( &d ), "nothing to apply" );
    TEST_ASSERT ( panel_qd_order_move ( &d, 1 ), "down" );
    TEST_ASSERT ( panel_qd_order_changed ( &d ), "changed" );
    TEST_ASSERT ( panel_qd_order_move ( &d, -1 ), "back" );
    TEST_ASSERT ( !panel_qd_order_changed ( &d ), "nothing to apply again" );
    TEST_ASSERT_EQ_INT ( panel_qd_order_apply ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Put raw data: prázdné jméno, typ 100h, adresa 10000h, záporné číslo a 65 536 B dají důvod
 *        a dokument se nezmění.
 */
static int test_qd_put_raw_validation ( void )
{
    uint32_t v = 7;
    TEST_ASSERT ( panel_qd_parse_number ( "0FFh", 0xFF, &v ) && v == 255, "0FFh" );
    TEST_ASSERT ( panel_qd_parse_number ( " 0x1200 ", 0xFFFF, &v ) && v == 0x1200, "0x" );
    TEST_ASSERT ( panel_qd_parse_number ( "10", 0xFF, &v ) && v == 10, "decimal" );
    static const char *const bad[] = { "", " ", "-1", "+1", "FF", "0x", "h", "12 3", "100h", "256", "1.5",
                                       "99999999999999999999", "0x100000001h", "0x100000001" };
    v = 7;
    for ( size_t i = 0; i < sizeof ( bad ) / sizeof ( bad[0] ); i++ ) {
        TEST_ASSERT ( !panel_qd_parse_number ( bad[i], 0xFF, &v ), bad[i] );
    }
    TEST_ASSERT_EQ_INT ( (int) v, 7 );

    static st_PANEL_QD_DATA d;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( open_model ( &d, &doc, false, 1 ), "model" );
    const uint32_t rev = doc.revision;
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqr" ) != NULL, "tmpdir" );
    char small_file[512], big[512], none[512];
    snprintf ( small_file, sizeof ( small_file ), "%s/small.bin", s_tmpdir );
    snprintf ( big, sizeof ( big ), "%s/big.bin", s_tmpdir );
    snprintf ( none, sizeof ( none ), "%s/none.bin", s_tmpdir );
    FILE *f = fopen ( small_file, "wb" );
    TEST_ASSERT ( f && fputc ( 1, f ) != EOF && fclose ( f ) == 0, "small file" );
    f = fopen ( big, "wb" );
    TEST_ASSERT_NOT_NULL ( f );
    for ( int i = 0; i < 65536; i++ ) fputc ( i & 0xFF, f );
    TEST_ASSERT_EQ_INT ( fclose ( f ), 0 );

    const struct {
        const char *path, *name, *type, *start, *exec;
        long long size;
        en_MZDSK_QD_RES res;
    } c[] = {
        { small_file, "", "01h", "1200h", "1200h", 1, MZDSK_QD_ERR_NAME },
        { small_file, "12345678901234567", "01h", "1200h", "1200h", 1, MZDSK_QD_ERR_NAME },
        { small_file, "RAW", "100h", "1200h", "1200h", 1, MZDSK_QD_ERR_NAME },
        { small_file, "RAW", "01h", "10000h", "1200h", 1, MZDSK_QD_ERR_NAME },
        { small_file, "RAW", "01h", "1200h", "-1", 1, MZDSK_QD_ERR_NAME },
        { big, "RAW", "01h", "1200h", "1200h", 65536, MZDSK_QD_ERR_LIMIT },
        { none, "RAW", "01h", "1200h", "1200h", -1, MZDSK_QD_ERR_IO },
    };
    for ( size_t i = 0; i < sizeof ( c ) / sizeof ( c[0] ); i++ ) {
        TEST_ASSERT_NOT_NULL ( panel_qd_put_raw_invalid_reason ( c[i].name, false, c[i].type, c[i].start, c[i].exec,
                                                                 c[i].size ) );
        TEST_ASSERT_EQ_INT ( panel_qd_put_raw ( &d, &doc, c[i].path, c[i].name, c[i].type, c[i].start, c[i].exec ),
                             c[i].res );
        TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );
        TEST_ASSERT_EQ_INT ( (int) doc.dir.n_entries, 1 );
    }
    TEST_ASSERT_NULL ( panel_qd_put_raw_invalid_reason ( "RAW", false, "1", "1200h", "0x1200", 65535 ) );
    TEST_ASSERT_NULL ( panel_qd_put_raw_invalid_reason ( "RAW", false, "255", "0", "65535", 0 ) );

    mzdsk_qd_doc_free ( &doc );
    remove ( small_file );
    remove ( big );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Put raw data: výchozí hodnoty formuláře, kolize jména nechá formulář otevřený s hodnotami,
 *        úspěch přidá soubor za poslední a vybere ho (cesta s diakritikou).
 */
static int test_qd_put_raw_adds_file ( void )
{
    static st_PANEL_QD_DATA d;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( open_model ( &d, &doc, true, 2 ), "model" );
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqa" ) != NULL, "tmpdir" );
    char path[512], odd[512];
    snprintf ( path, sizeof ( path ), "%s/FILE1.bin", s_tmpdir );
    snprintf ( odd, sizeof ( odd ), "%s/\xC5\xBElut\xC3\xBD.bin", s_tmpdir );
    const char *const both[2] = { path, odd };
    for ( int k = 0; k < 2; k++ ) {
        FILE *f = mzdisk_fs_fopen ( both[k], "wb" );
        TEST_ASSERT_NOT_NULL ( f );
        for ( int i = 0; i < 300; i++ ) fputc ( (uint8_t) ( i * 7 + 5 ), f );
        TEST_ASSERT_EQ_INT ( fclose ( f ), 0 );
    }

    TEST_ASSERT ( panel_qd_raw_open ( &d, path ), "form" );
    TEST_ASSERT ( d.dlg.raw.open, "open" );
    TEST_ASSERT_EQ_STR ( d.dlg.raw.name, "FILE1" );
    TEST_ASSERT_EQ_STR ( d.dlg.raw.type, "01h" );
    TEST_ASSERT_EQ_STR ( d.dlg.raw.start, "1200h" );
    TEST_ASSERT_EQ_STR ( d.dlg.raw.exec, "1200h" );
    TEST_ASSERT_EQ_INT ( (int) d.dlg.raw.size, 300 );
    TEST_ASSERT_NULL ( panel_qd_raw_error ( &d ) );

    /* kolize jména: modál při potvrzení zavřel, chyba ho znovu otevře */
    const uint32_t rev = doc.revision;
    d.dlg.raw.open = false;
    TEST_ASSERT_EQ_INT ( panel_qd_raw_submit ( &d, &doc ), MZDSK_QD_ERR_EXISTS );
    TEST_ASSERT ( d.dlg.raw.open, "form stays open" );
    TEST_ASSERT_EQ_STR ( panel_qd_raw_error ( &d ), panel_qd_res_reason ( MZDSK_QD_ERR_EXISTS, doc.lib_err ) );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );

    TEST_ASSERT ( panel_qd_raw_open ( &d, odd ), "form" );
    TEST_ASSERT_NULL ( d.dlg.raw.error );
    snprintf ( d.dlg.raw.name, sizeof ( d.dlg.raw.name ), "RAW DATA" );
    snprintf ( d.dlg.raw.type, sizeof ( d.dlg.raw.type ), "0x0B" );
    snprintf ( d.dlg.raw.start, sizeof ( d.dlg.raw.start ), "8192" );
    snprintf ( d.dlg.raw.exec, sizeof ( d.dlg.raw.exec ), "0" );
    TEST_ASSERT_EQ_INT ( panel_qd_raw_submit ( &d, &doc ), MZDSK_QD_OK );
    TEST_ASSERT ( !d.dlg.raw.open, "form closed" );
    TEST_ASSERT_EQ_INT ( (int) doc.dir.n_entries, 3 );
    TEST_ASSERT ( entry_is ( &doc, 2, "RAW DATA", 300, 5 ), "file" );
    TEST_ASSERT_EQ_INT ( doc.dir.entries[2].hdr.ftype, 0x0B );
    TEST_ASSERT_EQ_INT ( doc.dir.entries[2].hdr.fstrt, 0x2000 );
    TEST_ASSERT_EQ_INT ( doc.dir.entries[2].hdr.fexec, 0 );
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &d.dir, d.selected ), 2 );

    mzdsk_qd_doc_free ( &doc );
    remove ( path );
    mzdisk_fs_remove ( odd );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Replace: jinak pojmenovaný MZF, jméno a pořadí zůstanou; u dvou souborů stejného jména se
 *        nahradí vybraný index; vadný MZF nic nezmění.
 */
static int test_qd_replace_file_keeps_name ( void )
{
    i18n_crt_utf8 ();   /* jako GUI: cesty v UTF-8 i pro úzké funkce CRT */
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    panel_qd_dlg_release ( &d );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_dup_names ( &doc ), "two files of one name" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqx" ) != NULL, "tmpdir" );
    char mzf[512], bad[512];
    snprintf ( mzf, sizeof ( mzf ), "%s/n\xC3\xA1hrada.mzf", s_tmpdir );
    snprintf ( bad, sizeof ( bad ), "%s/bad.mzf", s_tmpdir );
    const st_TEST_REC rec = { "OTHER NAME", 500, 9, false };
    TEST_ASSERT ( write_mzt ( mzf, &rec, 1 ), "mzf" );
    FILE *f = fopen ( bad, "wb" );
    TEST_ASSERT ( f && fputc ( 1, f ) != EOF && fclose ( f ) == 0, "bad mzf" );

    /* potvrzení: nová délka z MZF; vadný soubor ani chybějící řádek potvrzení neotevře */
    TEST_ASSERT_EQ_INT ( panel_qd_replace_prepare ( &d, mzf ), MZDSK_QD_ERR_INDEX );
    d.dlg.replace.row = 1;
    TEST_ASSERT_EQ_INT ( panel_qd_replace_prepare ( &d, bad ), MZDSK_QD_ERR_IO );
    TEST_ASSERT ( !d.dlg.replace.open, "not open" );
    TEST_ASSERT_EQ_INT ( panel_qd_replace_prepare ( &d, mzf ), MZDSK_QD_OK );
    TEST_ASSERT ( d.dlg.replace.open, "open" );
    TEST_ASSERT_EQ_INT ( (int) d.dlg.replace.new_size, 500 );

    const uint32_t rev = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_replace_file ( &d, &doc, 1, bad ), MZDSK_QD_ERR_IO );
    TEST_ASSERT_EQ_INT ( panel_qd_replace_file ( &d, &doc, 3, mzf ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );
    TEST_ASSERT_EQ_INT ( panel_qd_replace_file ( &d, &doc, 1, mzf ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev + 1 );
    TEST_ASSERT_EQ_INT ( (int) doc.dir.n_entries, 3 );
    TEST_ASSERT ( entry_is ( &doc, 0, "FILE0", 100, 0 ), "first FILE0 kept" );
    TEST_ASSERT ( entry_is ( &doc, 1, "FILE0", 500, 9 ), "second FILE0 replaced" );
    TEST_ASSERT ( entry_is ( &doc, 2, "FILE2", 100, 2 ), "FILE2 kept" );
    TEST_ASSERT_EQ_INT ( doc.dir.entries[1].hdr.fstrt, 0x2000 );
    TEST_ASSERT_EQ_INT ( panel_dir_single_selected ( &d.dir, d.selected ), 1 );
    TEST_ASSERT ( !d.dlg.replace.open, "confirmation closed" );

    mzdsk_qd_doc_free ( &doc );
    mzdisk_fs_remove ( mzf );
    remove ( bad );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Zjistí, zda jsou bajty a revize dokumentu shodné s předlohou.
 * @param doc  Dokument.
 * @param orig Předloha (kopie).
 * @param rev  Očekávaná revize dokumentu.
 * @return true = beze změny.
 */
static bool doc_same ( const st_MZDSK_QD_DOC *doc, const st_MZDSK_QD_DOC *orig, uint32_t rev )
{
    return doc->revision == rev && doc->img.size == orig->img.size
           && memcmp ( doc->img.data, orig->img.data, orig->img.size ) == 0;
}


/**
 * @brief Import MZT (3 záznamy, kolize u druhého): před volbou, po Cancel, při málo místa i při jiné
 *        revizi se dokument nemění; Skip vloží dva; samé Skip nemění ani revizi; hlášení ztrát.
 */
static int test_qd_import_mzt_atomic ( void )
{
    static st_PANEL_QD_DATA d;
    st_MZDSK_QD_DOC doc, orig;
    TEST_ASSERT ( open_model ( &d, &doc, true, 2 ), "model" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "BIG", 20000, 3 ), MZDSK_QD_OK );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    memset ( &orig, 0, sizeof ( orig ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_clone ( &doc, &orig ), MZDSK_QD_OK );
    const uint32_t rev0 = doc.revision;
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqm" ) != NULL, "tmpdir" );
    char mzt[512], big[512], bad[512];
    snprintf ( mzt, sizeof ( mzt ), "%s/d\xC4\x9B" "dictv\xC3\xAD.mzt", s_tmpdir );
    snprintf ( big, sizeof ( big ), "%s/big.mzt", s_tmpdir );
    snprintf ( bad, sizeof ( bad ), "%s/bad.mzt", s_tmpdir );
    const st_TEST_REC r3[4] = { { "NEW1", 50, 11, true }, { "FILE1", 60, 12, false }, { "CMTSPEED", 0, 0, false },
                                { "NEW3", 70, 13, false } };
    const st_TEST_REC rb[3] = { { "NEW1", 50, 11, false }, { "FILE1", 60, 12, false }, { "HUGE", 65000, 13, false } };
    TEST_ASSERT ( write_mzt ( mzt, r3, 4 ) && write_mzt ( big, rb, 3 ), "mzt files" );
    FILE *f = fopen ( bad, "wb" );
    TEST_ASSERT ( f && fputc ( 1, f ) != EOF && fclose ( f ) == 0, "bad mzt" );
    st_PANEL_QD_MZT_RESULT out;

    TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &d, &doc, bad ), MZDSK_QD_ERR_FORMAT );
    TEST_ASSERT_NULL ( d.dlg.mzt );
    TEST_ASSERT ( !panel_qd_mzt_next_collision ( &d ), "no import" );
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_commit ( &d, &doc, &out ), MZDSK_QD_ERR_LIB );

    /* dotaz u druhého záznamu; před volbou ani po Cancel se nic nezmění */
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &d, &doc, mzt ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) d.dlg.mzt->rec.n, 3 );
    TEST_ASSERT ( panel_qd_mzt_next_collision ( &d ), "collision" );
    TEST_ASSERT ( panel_qd_mzt_next_collision ( &d ), "still asking" );
    TEST_ASSERT_EQ_INT ( (int) d.dlg.mzt->pos, 1 );
    TEST_ASSERT ( memcmp ( d.dlg.mzt->name, "FILE1", 5 ) == 0, "name" );
    TEST_ASSERT ( d.dlg.mzt->can_replace, "Replace offered" );
    TEST_ASSERT ( doc_same ( &doc, &orig, rev0 ), "unchanged before the choice" );
    TEST_ASSERT ( !panel_qd_mzt_choose ( &d, MZDSK_QD_ITEM_PUT, false ), "PUT is not a choice" );
    panel_qd_mzt_cancel ( &d );
    TEST_ASSERT_NULL ( d.dlg.mzt );
    TEST_ASSERT ( doc_same ( &doc, &orig, rev0 ), "unchanged after Cancel" );

    /* málo místa u třetího: nevloží se nic */
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &d, &doc, big ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_mzt_next_collision ( &d ), "collision" );
    TEST_ASSERT ( panel_qd_mzt_choose ( &d, MZDSK_QD_ITEM_RENAME, false ), "rename" );
    TEST_ASSERT ( !panel_qd_mzt_next_collision ( &d ), "no more questions" );
    TEST_ASSERT ( panel_qd_mzt_commit ( &d, &doc, &out ) != MZDSK_QD_OK, "no space" );
    TEST_ASSERT_EQ_INT ( out.failed_record, 3 );
    TEST_ASSERT ( memcmp ( out.failed_name, "HUGE", 4 ) == 0, "failed name" );
    TEST_ASSERT ( out.reason && strstr ( out.reason, "space" ), "reason" );
    TEST_ASSERT_EQ_INT ( (int) ( out.added + out.replaced + out.skipped ), 0 );
    TEST_ASSERT ( doc_same ( &doc, &orig, rev0 ), "nothing added" );
    TEST_ASSERT_NULL ( d.dlg.mzt );

    /* Skip u kolize: NEW1 a NEW3 přibudou */
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &d, &doc, mzt ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_mzt_next_collision ( &d ), "collision" );
    TEST_ASSERT ( panel_qd_mzt_choose ( &d, MZDSK_QD_ITEM_SKIP, true ), "skip" );
    TEST_ASSERT ( !panel_qd_mzt_next_collision ( &d ), "decided" );
    TEST_ASSERT ( doc_same ( &doc, &orig, rev0 ), "unchanged before commit" );
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_commit ( &d, &doc, &out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev0 + 1 );
    TEST_ASSERT_EQ_INT ( (int) doc.dir.n_entries, 5 );
    TEST_ASSERT ( entry_is ( &doc, 1, "FILE1", 100, 1 ), "FILE1 kept" );
    TEST_ASSERT ( entry_is ( &doc, 3, "NEW1", 50, 11 ) && entry_is ( &doc, 4, "NEW3", 70, 13 ), "two added" );
    TEST_ASSERT_EQ_INT ( (int) out.total, 3 );
    TEST_ASSERT_EQ_INT ( (int) out.added, 2 );
    TEST_ASSERT_EQ_INT ( (int) out.skipped, 1 );
    TEST_ASSERT_EQ_INT ( (int) out.skipped_speed, 1 );
    TEST_ASSERT_EQ_INT ( (int) out.lost_comment, 1 );
    TEST_ASSERT_EQ_INT ( d.file_count, 5 );
    panel_qd_note_import ( &d, &out );
    TEST_ASSERT ( d.dlg.note_open, "losses reported" );
    TEST_ASSERT ( strstr ( d.dlg.note, "CMTSPEED" ) && strstr ( d.dlg.note, "comment" ), "both losses" );

    /* všechny záznamy už na disku jsou: Skip pro všechny nezmění nic, ani revizi */
    const uint32_t rev = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &d, &doc, mzt ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_mzt_next_collision ( &d ), "collision at the first record" );
    TEST_ASSERT_EQ_INT ( (int) d.dlg.mzt->pos, 0 );
    TEST_ASSERT ( panel_qd_mzt_choose ( &d, MZDSK_QD_ITEM_SKIP, true ), "skip all" );
    TEST_ASSERT ( !panel_qd_mzt_next_collision ( &d ), "decided" );
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_commit ( &d, &doc, &out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev );
    TEST_ASSERT_EQ_INT ( (int) ( out.added + out.replaced ), 0 );
    TEST_ASSERT_EQ_INT ( (int) out.skipped, 3 );

    /* dokument se během dotazu změnil: import se odmítne */
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &d, &doc, mzt ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_mzt_next_collision ( &d ), "collision" );
    TEST_ASSERT ( panel_qd_mzt_choose ( &d, MZDSK_QD_ITEM_RENAME, true ), "rename all" );
    TEST_ASSERT ( !panel_qd_mzt_next_collision ( &d ), "decided" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "OUTSIDE", 10, 1 ), MZDSK_QD_OK );
    const uint32_t rev2 = doc.revision;
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_commit ( &d, &doc, &out ), MZDSK_QD_ERR_VERIFY );
    TEST_ASSERT_NOT_NULL ( out.reason );
    TEST_ASSERT_EQ_INT ( (int) doc.revision, (int) rev2 );
    TEST_ASSERT_EQ_INT ( (int) doc.dir.n_entries, 6 );
    TEST_ASSERT_NULL ( d.dlg.mzt );

    /* načtení modelu s jinou revizí rozpracovaný import zahodí */
    panel_qd_load ( &d, &doc );
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &d, &doc, mzt ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( &doc, "AGAIN", 10, 1 ), MZDSK_QD_OK );
    panel_qd_load ( &d, &doc );
    TEST_ASSERT_NULL ( d.dlg.mzt );

    mzdsk_qd_doc_free ( &doc );
    mzdsk_qd_doc_free ( &orig );
    mzdisk_fs_remove ( mzt );
    remove ( big );
    remove ( bad );
    rmdir ( s_tmpdir );
    return 0;
}


/**
 * @brief Import MZT s Replace pro všechny: soubor zapsaný importem se nepřepíše (~1), u dvou souborů
 *        stejného jména se i tak zeptá, bez Replace.
 */
static int test_qd_import_mzt_replace_rules ( void )
{
    static st_PANEL_QD_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    panel_qd_dlg_release ( &d );
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_dup_names ( &doc ), "two files of one name" );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqn" ) != NULL, "tmpdir" );
    char mzt[512];
    snprintf ( mzt, sizeof ( mzt ), "%s/in.mzt", s_tmpdir );
    const st_TEST_REC r[4] = { { "FILE2", 40, 21, false }, { "FILE2", 41, 22, false }, { "FILE0", 42, 23, false },
                               { "FILE2", 43, 24, false } };
    TEST_ASSERT ( write_mzt ( mzt, r, 4 ), "mzt" );

    TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &d, &doc, mzt ), MZDSK_QD_OK );
    TEST_ASSERT ( panel_qd_mzt_next_collision ( &d ), "FILE2" );
    TEST_ASSERT ( d.dlg.mzt->can_replace, "Replace offered" );
    TEST_ASSERT ( panel_qd_mzt_choose ( &d, MZDSK_QD_ITEM_REPLACE, true ), "replace all" );
    /* druhý FILE2 (první zapsal import) se přejmenuje bez dotazu, FILE0 je nejednoznačný */
    TEST_ASSERT ( panel_qd_mzt_next_collision ( &d ), "FILE0 asks again" );
    TEST_ASSERT_EQ_INT ( (int) d.dlg.mzt->pos, 2 );
    TEST_ASSERT ( !d.dlg.mzt->can_replace, "no Replace" );
    TEST_ASSERT ( !panel_qd_mzt_choose ( &d, MZDSK_QD_ITEM_REPLACE, false ), "Replace refused" );
    TEST_ASSERT ( panel_qd_mzt_choose ( &d, MZDSK_QD_ITEM_RENAME, false ), "rename" );
    /* volba pro všechny platí dál */
    TEST_ASSERT ( !panel_qd_mzt_next_collision ( &d ), "decided" );
    st_PANEL_QD_MZT_RESULT out;
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_commit ( &d, &doc, &out ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) out.replaced, 1 );
    TEST_ASSERT_EQ_INT ( (int) out.added, 3 );
    TEST_ASSERT_EQ_INT ( (int) doc.dir.n_entries, 6 );
    TEST_ASSERT ( entry_is ( &doc, 0, "FILE0", 100, 0 ) && entry_is ( &doc, 1, "FILE0", 100, 1 ), "FILE0 kept" );
    TEST_ASSERT ( entry_is ( &doc, 2, "FILE2", 40, 21 ), "FILE2 replaced in place" );
    TEST_ASSERT ( entry_is ( &doc, 3, "FILE2\x94" "1", 41, 22 ), "FILE2~1" );
    TEST_ASSERT ( entry_is ( &doc, 4, "FILE0\x94" "1", 42, 23 ), "FILE0~1" );
    TEST_ASSERT ( entry_is ( &doc, 5, "FILE2\x94" "2", 43, 24 ), "FILE2~2" );

    mzdsk_qd_doc_free ( &doc );
    remove ( mzt );
    rmdir ( s_tmpdir );
    return 0;
}


/** @brief Get: odmítnutý cíl nic nezapíše a existující soubor nechá, povolený ho přepíše. */
static int test_qd_get_checked_target ( void )
{
    static st_PANEL_QD_DATA d;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( open_model ( &d, &doc, false, 2 ), "model" );
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqg" ) != NULL, "tmpdir" );
    char out[512];
    snprintf ( out, sizeof ( out ), "%s/v\xC3\xBDstup.mzf", s_tmpdir );
    FILE *f = mzdisk_fs_fopen ( out, "wb" );
    TEST_ASSERT ( f && fwrite ( "KEEP", 4, 1, f ) == 1 && fclose ( f ) == 0, "existing file" );

    const en_MZDISK_TARGET refused[2] = { MZDISK_TARGET_IS_SOURCE, MZDISK_TARGET_OPEN_ELSEWHERE };
    for ( int i = 0; i < 2; i++ ) {
        TEST_ASSERT_EQ_INT ( panel_qd_get_file_checked ( &doc, 0, refused[i], out ), MZDSK_QD_ERR_SAME_PATH );
        uint32_t size = 0;
        uint8_t *data = fx_qd_read_file ( out, &size );
        const bool kept = data && size == 4 && memcmp ( data, "KEEP", 4 ) == 0;
        free ( data );
        TEST_ASSERT ( kept, "refused target is untouched" );
    }
    TEST_ASSERT_EQ_INT ( panel_qd_get_file_checked ( &doc, 0, MZDISK_TARGET_OK, out ), MZDSK_QD_OK );
    uint32_t size = 0;
    uint8_t *data = fx_qd_read_file ( out, &size );
    free ( data );
    TEST_ASSERT_EQ_INT ( (int) size, 128 + 100 );
    (void) mzdisk_fs_remove ( out );
    (void) rmdir ( s_tmpdir );
    mzdsk_qd_doc_free ( &doc );
    return 0;
}


/**
 * @brief Export MZT: vybrané soubory v pořadí disku, odmítnutý cíl nic nezapíše, ztráta bajtů 12h a 13h
 *        se ohlásí, jméno souboru podle výběru.
 */
static int test_qd_export_mzt ( void )
{
    static st_PANEL_QD_DATA d;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( open_model ( &d, &doc, false, 3 ), "model" );
    st_QD_FILE_HEADER h = doc.dir.entries[2].hdr;
    h.extra[0] = 0xAB;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_set_header ( &doc, 2, &h ), MZDSK_QD_OK );
    panel_qd_load ( &d, &doc );
    panel_qd_dir_update ( &d, MZDSK_NAME_CHARSET_EU_UTF8 );
    TEST_ASSERT ( test_make_tmpdir ( s_tmpdir, sizeof ( s_tmpdir ), "pqe" ) != NULL, "tmpdir" );
    char out[512], name[128];
    snprintf ( out, sizeof ( out ), "%s/v\xC3\xBDstup.mzt", s_tmpdir );

    uint32_t n = 7, lost = 7;
    TEST_ASSERT_EQ_INT ( panel_qd_export_mzt ( &d, &doc, MZDISK_TARGET_OK, out, &n, &lost ), MZDSK_QD_ERR_INDEX );
    TEST_ASSERT_EQ_INT ( (int) ( n + lost ), 0 );
    panel_dir_click ( &d.dir, d.selected, 2, PANEL_DIR_CLICK_CTRL );
    panel_qd_mzt_file_name ( &d, "C:/disks/games.mzq", name, sizeof ( name ) );
    TEST_ASSERT_EQ_STR ( name, "FILE2.mzt" );
    panel_dir_click ( &d.dir, d.selected, 0, PANEL_DIR_CLICK_CTRL );
    panel_qd_mzt_file_name ( &d, "C:/disks/games.mzq", name, sizeof ( name ) );
    TEST_ASSERT_EQ_STR ( name, "games.mzt" );
    panel_qd_mzt_file_name ( &d, NULL, name, sizeof ( name ) );
    TEST_ASSERT_EQ_STR ( name, "files.mzt" );

    TEST_ASSERT_EQ_INT ( panel_qd_export_mzt ( &d, &doc, MZDISK_TARGET_OPEN_ELSEWHERE, out, &n, &lost ),
                         MZDSK_QD_ERR_SAME_PATH );
    uint32_t size = 0;
    FILE *f = mzdisk_fs_fopen ( out, "rb" );
    TEST_ASSERT ( f == NULL, "nothing written" );
    TEST_ASSERT_EQ_INT ( panel_qd_export_mzt ( &d, &doc, MZDISK_TARGET_OK, out, &n, &lost ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) n, 2 );
    TEST_ASSERT_EQ_INT ( (int) lost, 1 );
    f = mzdisk_fs_fopen ( out, "rb" );
    TEST_ASSERT_NOT_NULL ( f );
    while ( fgetc ( f ) != EOF ) size++;
    fclose ( f );
    TEST_ASSERT_EQ_INT ( (int) size, 2 * ( 128 + 100 ) );
    panel_qd_note_export ( &d, 0 );
    TEST_ASSERT ( !d.dlg.note_open, "nothing to report" );
    panel_qd_note_export ( &d, lost );
    TEST_ASSERT ( d.dlg.note_open && strstr ( d.dlg.note, "12h" ), "loss reported" );

    /* zpět na prázdný disk: FILE0 a FILE2 v pořadí disku */
    st_MZDSK_QD_DOC back;
    static st_PANEL_QD_DATA b;
    TEST_ASSERT ( open_model ( &b, &back, false, 0 ), "empty" );
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &b, &back, out ), MZDSK_QD_OK );
    TEST_ASSERT ( !panel_qd_mzt_next_collision ( &b ), "no collision" );
    st_PANEL_QD_MZT_RESULT r;
    TEST_ASSERT_EQ_INT ( panel_qd_mzt_commit ( &b, &back, &r ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( (int) r.added, 2 );
    TEST_ASSERT ( entry_is ( &back, 0, "FILE0", 100, 0 ) && entry_is ( &back, 1, "FILE2", 100, 2 ), "round trip" );

    mzdsk_qd_doc_free ( &back );
    mzdsk_qd_doc_free ( &doc );
    mzdisk_fs_remove ( out );
    rmdir ( s_tmpdir );
    return 0;
}


int main ( void )
{
    TEST_INIT ();
    memory_driver_init ();
    RUN_TEST ( test_panel_qd_rows );
    RUN_TEST ( test_panel_qd_actions_not_clean );
    RUN_TEST ( test_panel_qd_put_collision_auto_rename );
    RUN_TEST ( test_panel_qd_put_overwrite_replaces );
    RUN_TEST ( test_panel_qd_delete_selection_keeps_nearest );
    RUN_TEST ( test_panel_qd_rename_keeps_selection );
    RUN_TEST ( test_panel_qd_reveal_clears_filter );
    RUN_TEST ( test_panel_qd_properties_fsize_readonly );
    RUN_TEST ( test_panel_qd_empty_states_and_get );
    RUN_TEST ( test_panel_qd_conflict_name_after_dsk );
    RUN_TEST ( test_panel_qd_rename_error_keeps_dialog );
    RUN_TEST ( test_panel_qd_props_error_keeps_form );
    RUN_TEST ( test_panel_qd_load_new_revision_closes_dialogs );
    RUN_TEST ( test_qd_more_actions_enabled );
    RUN_TEST ( test_qd_order_move_and_apply );
    RUN_TEST ( test_qd_order_apply_no_change );
    RUN_TEST ( test_qd_put_raw_validation );
    RUN_TEST ( test_qd_put_raw_adds_file );
    RUN_TEST ( test_qd_replace_file_keeps_name );
    RUN_TEST ( test_qd_import_mzt_atomic );
    RUN_TEST ( test_qd_import_mzt_replace_rules );
    RUN_TEST ( test_qd_get_checked_target );
    RUN_TEST ( test_qd_export_mzt );
    TEST_SUMMARY ();
}
