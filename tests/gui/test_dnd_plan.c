/**
 * @file test_dnd_plan.c
 * @brief Testy přesunu souborů s Quick Diskem (Ctrl+drop): směry, ztráta údajů, kolize, přerušení a návrat.
 *
 * Přesuny jdou produkční cestou dnd_handle_drop() s odpověďmi přes
 * dnd_user_chose_ask(), dnd_user_chose_loss() a dnd_cancel_ask(). "Beze
 * změny" znamená stejné bajty obrazu, výpis, revizi i dirty obou oken jako
 * před tahem (snap_take(), snap_same()), ne jen návratový kód.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>

#include "test_framework.h"
#include "disk_session.h"
#include "dragdrop.h"
#include "dragdrop_internal.h"
#include "dnd_plan.h"
#include "config.h"
#include "dialogs.h"
#include "i18n.h"
#include "bg_job_test_backend.h"
#include "fx_qd.h"
#include "fx_dnd.h"
#include "panels/panel_dir.h"
#include "panels/panel_fsmz.h"
#include "panels/panel_cpm.h"
#include "panels/panel_mrs.h"
#include "panels/panel_qd.h"


/** @brief Médium okna v testu. */
typedef enum en_M {
    M_QD = 0,   /**< Quick Disk MZQ. */
    M_QDF,      /**< Quick Disk QDF (s CRC). */
    M_FSMZ,     /**< Disketa FSMZ 40 stop. */
    M_CPM,      /**< Disketa CP/M SD. */
    M_MRS,      /**< Disketa MRS. */
} en_M;


/** @brief Soubor vložený do okna; údaje, které médium nedrží, se ignorují. */
typedef struct st_SPEC {
    const char *name;   /**< Jméno (u CP/M a MRS bez přípony). */
    const char *ext;    /**< Přípona CP/M a MRS. */
    uint32_t len;       /**< Délka těla (bajt i = i * 7 + seed). */
    uint8_t seed;       /**< Semínko těla. */
    uint8_t type;       /**< Typ (FSMZ, Quick Disk). */
    uint16_t start;     /**< Start (FSMZ, Quick Disk, MRS). */
    uint16_t exec;      /**< Exec (FSMZ, Quick Disk, MRS). */
    uint8_t extra0;     /**< Bajt 12h hlavičky Quick Disku. */
    uint8_t extra1;     /**< Bajt 13h hlavičky Quick Disku. */
    const char *cmnt;   /**< Komentář (Quick Disk), NULL = nuly. */
    bool locked;        /**< Zámek FSMZ. */
    uint8_t attrs;      /**< Atributy CP/M. */
    uint8_t user;       /**< CP/M user. */
} st_SPEC;


/** @brief Obsah okna pro porovnání "beze změny". */
typedef struct st_SNAP {
    size_t size;        /**< Velikost obrazu. */
    uint64_t image;     /**< Hash bajtů obrazu. */
    uint64_t list;      /**< Hash výpisu (modely panelů, u MRS i FAT a adresář v paměti). */
    uint32_t revision;  /**< Revize Quick Disku. */
    bool dirty;         /**< Neuložené změny. */
} st_SNAP;


static st_MZDISK_SESSION_MANAGER s_mgr;     /**< Manager testu (static kvůli velikosti). */
static char s_path[2][512];                 /**< Cesty obrazů zdroje a cíle. */
static st_MZDISK_SESSION *s_src;            /**< Okno zdroje (id 1). */
static st_MZDISK_SESSION *s_dst;            /**< Okno cíle (id 2). */
static char s_err[256];                     /**< Hláška posledního dropu. */


/** @brief FNV-1a 64 přes další bajty. */
static uint64_t fnv ( uint64_t h, const void *data, size_t n )
{
    const uint8_t *p = (const uint8_t *) data;
    for ( size_t i = 0; i < n; i++ ) h = ( h ^ p[i] ) * 1099511628211ULL;
    return h;
}


/** @brief Vrátí bajty obrazu okna (Quick Disk i paměťový obraz diskety). */
static uint8_t *image_of ( st_MZDISK_SESSION *s, size_t *size )
{
    if ( s->media == MZDISK_MEDIA_QD ) {
        *size = s->qd->img.size;
        return s->qd->img.data;
    }
    *size = s->disc.handler->spec.memspec.size;
    return s->disc.handler->spec.memspec.ptr;
}


/** @brief Zaznamená obsah okna. */
static st_SNAP snap_take ( st_MZDISK_SESSION *s )
{
    st_SNAP n;
    memset ( &n, 0, sizeof ( n ) );
    const uint8_t *img = image_of ( s, &n.size );
    n.image = fnv ( 1, img, n.size );
    n.dirty = s->is_dirty;
    uint64_t h = 1;
    if ( s->media == MZDISK_MEDIA_QD ) {
        n.revision = s->qd->revision;
        h = fnv ( h, &s->qd_dir.file_count, sizeof ( s->qd_dir.file_count ) );
        h = fnv ( h, &s->qd->dir.n_entries, sizeof ( s->qd->dir.n_entries ) );
        for ( uint32_t i = 0; i < s->qd->dir.n_entries; i++ ) {
            h = fnv ( h, &s->qd->dir.entries[i].hdr, sizeof ( s->qd->dir.entries[i].hdr ) );
        }
    } else {
        h = fnv ( h, &s->fsmz_data.file_count, sizeof ( s->fsmz_data.file_count ) );
        h = fnv ( h, s->fsmz_data.files, sizeof ( s->fsmz_data.files ) );
        h = fnv ( h, &s->cpm_data.file_count, sizeof ( s->cpm_data.file_count ) );
        h = fnv ( h, s->cpm_data.files, sizeof ( s->cpm_data.files ) );
        h = fnv ( h, &s->mrs_data.file_count, sizeof ( s->mrs_data.file_count ) );
        h = fnv ( h, s->mrs_data.files, sizeof ( s->mrs_data.files ) );
        h = fnv ( h, &s->detect_result.mrs_config, sizeof ( s->detect_result.mrs_config ) );
    }
    n.list = h;
    return n;
}


/** @brief Porovná okno se záznamem a u rozdílu vypíše, co se liší. @return 1 = beze změny. */
static int snap_same ( st_MZDISK_SESSION *s, const st_SNAP *was )
{
    const st_SNAP now = snap_take ( s );
    if ( now.size == was->size && now.image == was->image && now.list == was->list
         && now.revision == was->revision && now.dirty == was->dirty ) return 1;
    printf ( "\n    window %d changed: image %d list %d revision %d dirty %d", (int) s->id,
             now.size != was->size || now.image != was->image, now.list != was->list, now.revision != was->revision,
             now.dirty != was->dirty );
    return 0;
}


/** @brief Vytvoří prázdný obraz média. */
static int make_image ( en_M m, const char *path )
{
    if ( m == M_FSMZ ) return create_empty_fsmz ( path );
    if ( m == M_CPM ) return create_empty_cpm ( path );
    if ( m == M_MRS ) return create_empty_mrs ( path );
    st_MZDSK_QD_DOC doc;
    const bool ok = fx_qd_make_doc ( &doc, m == M_QDF, 0 ) && fx_qd_write ( &doc, path );
    mzdsk_qd_doc_free ( &doc );
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}


/** @brief Otevře prázdný zdroj (id 1) a cíl (id 2). @return 1 = obě okna mají médium. */
static int open_pair ( en_M src, en_M dst )
{
    static const char *const ext[] = { "mzq", "qdf", "dsk", "dsk", "dsk" };
    if ( setup_tmpdir () ) return 0;
    snprintf ( s_path[0], sizeof ( s_path[0] ), "%s/src.%s", s_tmpdir, ext[src] );
    snprintf ( s_path[1], sizeof ( s_path[1] ), "%s/dst.%s", s_tmpdir, ext[dst] );
    if ( make_image ( src, s_path[0] ) != EXIT_SUCCESS || make_image ( dst, s_path[1] ) != EXIT_SUCCESS ) return 0;
    mzdisk_session_manager_init ( &s_mgr );
    if ( mzdisk_session_open ( &s_mgr, s_path[0] ) != MZDSK_RES_OK ) return 0;
    if ( mzdisk_session_open ( &s_mgr, s_path[1] ) != MZDSK_RES_OK ) return 0;
    s_src = mzdisk_session_get_by_id ( &s_mgr, 1 );
    s_dst = mzdisk_session_get_by_id ( &s_mgr, 2 );
    dnd_init ( &s_mgr );
    dnd_plan_test_hook ( NULL );
    mzdsk_qd_test_corrupt_after_op ( UINT32_MAX );
    return s_src && s_dst && mzdisk_session_has_media ( s_src ) && mzdisk_session_has_media ( s_dst );
}


/** @brief Zavře okna a uklidí soubory testu. */
static void close_pair ( void )
{
    dnd_plan_test_hook ( NULL );
    dnd_init ( NULL );
    mzdisk_session_close_all ( &s_mgr );
    remove ( s_path[0] );
    remove ( s_path[1] );
    rmdir ( s_tmpdir );
}


/** @brief Vloží soubor do okna přímo knihovnou média. @return 1 = zapsáno. */
static int add ( st_MZDISK_SESSION *s, st_SPEC f )
{
    uint8_t *body = (uint8_t *) malloc ( f.len ? f.len : 1 );
    if ( !body ) return 0;
    qd_fx_body ( body, f.len, f.seed );
    int ok = 0;
    if ( s->media == MZDISK_MEDIA_QD ) {
        st_QD_FILE_HEADER h;
        memset ( &h, 0, sizeof ( h ) );
        h.ftype = f.type;
        memset ( h.fname, MZDSK_QD_NAME_TERMINATOR, sizeof ( h.fname ) );
        memcpy ( h.fname, f.name, strlen ( f.name ) );
        h.extra[0] = f.extra0;
        h.extra[1] = f.extra1;
        h.fsize = (uint16_t) f.len;
        h.fstrt = f.start;
        h.fexec = f.exec;
        if ( f.cmnt ) memcpy ( h.cmnt, f.cmnt, strlen ( f.cmnt ) );
        ok = mzdsk_qd_put_entry ( s->qd, &h, body, f.len ) == MZDSK_QD_OK;
    } else if ( s->detect_result.type == MZDSK_FS_FSMZ ) {
        char path[600];
        snprintf ( path, sizeof ( path ), "%s/add.mzf", s_tmpdir );
        st_MZF_HEADER h;
        memset ( &h, 0, sizeof ( h ) );
        h.ftype = f.type;
        memset ( MZF_UINT8_FNAME ( h.fname ), 0x0D, MZF_FILE_NAME_LENGTH );
        memcpy ( MZF_UINT8_FNAME ( h.fname ), f.name, strlen ( f.name ) );
        h.fsize = (uint16_t) f.len;
        h.fstrt = f.start;
        h.fexec = f.exec;
        FILE *fp = fopen ( path, "wb" );
        if ( fp ) {
            ok = fwrite ( &h, sizeof ( h ), 1, fp ) == 1 && fwrite ( body, 1, f.len, fp ) == f.len;
            fclose ( fp );
        }
        ok = ok && panel_fsmz_put_file ( &s->disc, path ) == MZDSK_RES_OK;
        remove ( path );
        if ( ok && f.locked ) {
            panel_fsmz_load ( &s->fsmz_data, &s->disc );
            ok = panel_fsmz_lock_file ( &s->disc, &s->fsmz_data.files[s->fsmz_data.file_count - 1], true ) == MZDSK_RES_OK;
        }
    } else if ( s->detect_result.type == MZDSK_FS_CPM ) {
        const st_MZDSK_CPM_DPB *dpb = &s->cpm_data.dpb;
        ok = mzdsk_cpm_write_file ( &s->disc, dpb, f.name, f.ext, f.user, body, f.len ) == MZDSK_RES_OK;
        if ( ok && f.attrs ) {
            ok = mzdsk_cpm_set_attributes ( &s->disc, dpb, f.name, f.ext, f.user, f.attrs ) == MZDSK_RES_OK;
        }
    } else if ( s->detect_result.type == MZDSK_FS_MRS ) {
        uint8_t fname[8], fext[3];
        mrs_pad ( f.name, fname, 8 );
        mrs_pad ( f.ext, fext, 3 );
        ok = fsmrs_write_file ( &s->detect_result.mrs_config, fname, fext, f.start, f.exec, body, f.len ) == MZDSK_RES_OK;
    }
    free ( body );
    return ok;
}


/** @brief Přenačte panely obou oken a označí je za uložená (stav před tahem). */
static void settle ( void )
{
    st_MZDISK_SESSION *w[2] = { s_src, s_dst };
    for ( int i = 0; i < 2; i++ ) {
        mzdisk_session_reload_panels ( w[i] );
        w[i]->is_dirty = false;
        w[i]->last_op_status = LAST_OP_NONE;
        w[i]->last_op_msg[0] = '\0';
        mzdisk_dlg_error_clear ( &w[i]->error_dialog );
    }
}


/** @brief Počet souborů v modelu adresáře okna. */
static int files ( const st_MZDISK_SESSION *s )
{
    if ( s->media == MZDISK_MEDIA_QD ) return (int) s->qd->dir.n_entries;
    if ( s->detect_result.type == MZDSK_FS_FSMZ ) return (int) s->fsmz_data.file_count;
    if ( s->detect_result.type == MZDSK_FS_CPM ) return s->cpm_data.file_count;
    return s->mrs_data.file_count;
}


/** @brief Počet souborů okna, jejichž tělo začíná obsahem se semínkem @p seed v délce @p len. */
static int with_body ( st_MZDISK_SESSION *s, uint32_t len, uint8_t seed )
{
    char path[600];
    snprintf ( path, sizeof ( path ), "%s/body.mzf", s_tmpdir );
    int n = 0;
    for ( int i = 0; i < files ( s ); i++ ) {
        if ( dnd_get_to_mzf ( s, i, path ) != MZDSK_RES_OK ) continue;
        FILE *f = fopen ( path, "rb" );
        if ( !f ) continue;
        fseek ( f, sizeof ( st_MZF_HEADER ), SEEK_SET );
        uint32_t k = 0;
        while ( k < len && fgetc ( f ) == (uint8_t) ( k * 7 + seed ) ) k++;
        fclose ( f );
        if ( k == len ) n++;
    }
    remove ( path );
    return n;
}


/** @brief Pustí prvních @p count souborů zdroje do cíle; @p move = s Ctrl (přesun), jinak kopie. */
static en_MZDSK_RES drop_files ( int count, int mode, bool move )
{
    bool sel[PANEL_DIR_MAX_ROWS] = { false };
    for ( int i = 0; i < count; i++ ) sel[i] = true;
    st_DND_FILE_PAYLOAD p;
    if ( s_src->media == MZDISK_MEDIA_QD ) {
        dnd_fill_payload_qd ( &p, s_src->id, s_src->qd->revision, 0, sel, files ( s_src ) );
    } else {
        dnd_fill_payload ( &p, s_src->id, s_src->detect_result.type, 0, sel, files ( s_src ) );
    }
    return dnd_handle_drop ( &p, s_dst->id, move, mode, -1, s_err, sizeof ( s_err ) );
}


/** @brief drop_files() s Ctrl (přesun). */
static en_MZDSK_RES drop_move ( int count, int mode )
{
    return drop_files ( count, mode, true );
}


/** @brief Zda čeká dotaz ztráty v okně cíle. */
static int loss_waits ( void )
{
    return dnd_get_loss_target_session_id () == s_dst->id && dnd_get_loss_plan () != NULL
           && dnd_get_ask_target_session_id () == 0;
}


/** @brief Zda čeká dotaz kolize v okně cíle. */
static int conflict_waits ( void )
{
    return dnd_get_ask_target_session_id () == s_dst->id && dnd_get_loss_target_session_id () == 0;
}


/**
 * @brief Soubor, který přesun mezi Quick Diskem a médiem @p other přenese beze ztráty.
 * @param other Disketa na druhé straně, nebo Quick Disk.
 * @param name  Jméno.
 * @param len   Délka těla.
 * @param seed  Semínko těla.
 */
static st_SPEC plain ( en_M other, const char *name, uint32_t len, uint8_t seed )
{
    const bool cpm = ( other == M_CPM );
    st_SPEC f = { name, "DAT", len, seed, cpm ? 0x22 : 0x01, cpm ? 0x0100 : 0x1200, cpm ? 0x0100 : 0x1234,
                  0, 0, NULL, false, 0, 0 };
    return f;
}


/* ===================================================================
 *  Směry
 * =================================================================== */


/** @brief QD na QD (MZQ i QDF): celých 64 B hlavičky, zdroj bez přesunutých, obě okna dirty, bez dotazu. */
static int test_dnd_qd_move_qd_to_qd ( void )
{
    for ( int qdf = 0; qdf < 2; qdf++ ) {
        TEST_ASSERT ( open_pair ( qdf ? M_QDF : M_QD, qdf ? M_QD : M_QDF ), "open" );
        const st_SPEC rich = { "PROG", "", 300, 11, 0x05, 0x2000, 0x2010, 0xAB, 0xCD, "COMMENT OF THIRTY EIGHT BYTES IN TOTAL",
                               false, 0, 0 };
        TEST_ASSERT ( add ( s_src, rich ) && add ( s_src, plain ( M_QD, "SECOND", 200, 22 ) )
                      && add ( s_src, plain ( M_QD, "STAYS", 100, 33 ) ) && add ( s_dst, plain ( M_QD, "OLD", 50, 44 ) ), "files" );
        settle ();
        st_QD_FILE_HEADER want, got;
        uint8_t *b1 = NULL, *b2 = NULL;
        uint32_t l1 = 0, l2 = 0;
        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( s_src->qd, 0, &want, &b1, &l1 ), MZDSK_QD_OK );

        TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT_EQ_INT ( files ( s_src ), 1 );
        TEST_ASSERT_EQ_INT ( files ( s_dst ), 3 );
        TEST_ASSERT_EQ_INT ( s_src->qd_dir.file_count, 1 );
        TEST_ASSERT_EQ_INT ( s_dst->qd_dir.file_count, 3 );
        TEST_ASSERT_EQ_INT ( with_body ( s_src, 100, 33 ), 1 );
        TEST_ASSERT_EQ_INT ( qd_entry_is ( s_dst, 0, "OLD", 50, 44 ), 1 );
        TEST_ASSERT_EQ_INT ( qd_entry_is ( s_dst, 1, "PROG", 300, 11 ), 1 );
        TEST_ASSERT_EQ_INT ( qd_entry_is ( s_dst, 2, "SECOND", 200, 22 ), 1 );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_get_entry ( s_dst->qd, 1, &got, &b2, &l2 ), MZDSK_QD_OK );
        TEST_ASSERT ( memcmp ( &want, &got, sizeof ( want ) ) == 0, "header with bytes 12h, 13h and comment" );
        TEST_ASSERT ( l1 == l2 && memcmp ( b1, b2, l1 ) == 0, "body" );
        free ( b1 );
        free ( b2 );
        TEST_ASSERT ( s_src->is_dirty && s_dst->is_dirty, "both dirty" );
        TEST_ASSERT ( !s_dst->error_dialog.open && !s_src->error_dialog.open, "no error" );
        TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_OK );
        TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Move" );
        TEST_ASSERT_EQ_INT ( s_dst->last_op_done, 2 );
        TEST_ASSERT_EQ_INT ( s_dst->last_op_total, 2 );
        TEST_ASSERT_EQ_STR ( s_src->last_op_msg, "DnD Move" );
        TEST_ASSERT ( mzdsk_qd_doc_is_clean ( s_src->qd ) && mzdsk_qd_doc_is_clean ( s_dst->qd ), "both clean" );
        close_pair ();
    }
    return 0;
}


/** @brief Přesun dvou ze tří souborů mezi Quick Diskem a disketou @p m oběma směry. */
static int dir_case ( en_M m )
{
    for ( int back = 0; back < 2; back++ ) {
        TEST_ASSERT ( back ? open_pair ( m, M_QDF ) : open_pair ( M_QD, m ), "open" );
        TEST_ASSERT ( add ( s_src, plain ( m, "ONE", 300, 11 ) ) && add ( s_src, plain ( m, "TWO", 700, 22 ) )
                      && add ( s_src, plain ( m, "THREE", 100, 33 ) ), "files" );
        settle ();
        TEST_ASSERT_EQ_INT ( files ( s_src ), 3 );
        TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT_EQ_INT ( files ( s_src ), 1 );
        TEST_ASSERT_EQ_INT ( with_body ( s_src, 100, 33 ), 1 );
        TEST_ASSERT_EQ_INT ( files ( s_dst ), 2 );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 300, 11 ), 1 );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 700, 22 ), 1 );
        TEST_ASSERT ( s_src->is_dirty && s_dst->is_dirty, "both dirty" );
        TEST_ASSERT ( !s_dst->error_dialog.open, "no error" );
        TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Move" );
        TEST_ASSERT_EQ_STR ( s_src->last_op_msg, "DnD Move" );
        /* panely odpovídají disku: nové načtení nic nezmění */
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        mzdisk_session_reload_panels ( s_src );
        mzdisk_session_reload_panels ( s_dst );
        TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "panels were reloaded" );
        close_pair ();
    }
    return 0;
}


/** @brief Quick Disk a FSMZ oběma směry. */
static int test_dnd_qd_move_fsmz ( void ) { return dir_case ( M_FSMZ ); }
/** @brief Quick Disk a CP/M oběma směry. */
static int test_dnd_qd_move_cpm ( void ) { return dir_case ( M_CPM ); }
/** @brief Quick Disk a MRS oběma směry. */
static int test_dnd_qd_move_mrs ( void ) { return dir_case ( M_MRS ); }


/* ===================================================================
 *  Ztráta údajů
 * =================================================================== */


/** @brief Údaje souboru přečtené přímo z média (nezávisle na dnd_plan.c). */
typedef struct st_REAL {
    uint8_t extra[2];   /**< Bajty 12h a 13h (Quick Disk). */
    uint8_t cmnt[38];   /**< Komentář (Quick Disk). */
    uint8_t type;       /**< Typ. */
    uint16_t start;     /**< Start. */
    uint16_t exec;      /**< Exec. */
    bool locked;        /**< Zámek. */
    uint8_t attrs;      /**< Atributy (CP/M z adresáře, jinde bit 7 jména typu 22h). */
    uint8_t user;       /**< CP/M user. */
} st_REAL;


/** @brief Přečte údaje prvního souboru okna. */
static st_REAL real_of ( st_MZDISK_SESSION *s )
{
    st_REAL r;
    memset ( &r, 0, sizeof ( r ) );
    if ( s->media == MZDISK_MEDIA_QD ) {
        const st_QD_FILE_HEADER *h = &s->qd->dir.entries[0].hdr;
        memcpy ( r.extra, h->extra, 2 );
        memcpy ( r.cmnt, h->cmnt, 38 );
        r.type = h->ftype;
        r.start = h->fstrt;
        r.exec = h->fexec;
        if ( h->ftype == 0x22 ) {
            r.attrs = (uint8_t) ( ( h->fname[9] & 0x80 ? MZDSK_CPM_ATTR_READ_ONLY : 0 )
                                  | ( h->fname[10] & 0x80 ? MZDSK_CPM_ATTR_SYSTEM : 0 )
                                  | ( h->fname[11] & 0x80 ? MZDSK_CPM_ATTR_ARCHIVED : 0 ) );
        }
    } else if ( s->detect_result.type == MZDSK_FS_FSMZ ) {
        r.type = s->fsmz_data.files[0].ftype;
        r.start = s->fsmz_data.files[0].start_addr;
        r.exec = s->fsmz_data.files[0].exec_addr;
        r.locked = s->fsmz_data.files[0].locked;
    } else if ( s->detect_result.type == MZDSK_FS_CPM ) {
        const st_MZDSK_CPM_FILE_INFO_EX *f = &s->cpm_data.files[0];
        r.attrs = (uint8_t) ( ( f->read_only ? MZDSK_CPM_ATTR_READ_ONLY : 0 ) | ( f->system ? MZDSK_CPM_ATTR_SYSTEM : 0 )
                              | ( f->archived ? MZDSK_CPM_ATTR_ARCHIVED : 0 ) );
        r.user = f->user;
    } else {
        r.start = s->mrs_data.files[0].start_addr;
        r.exec = s->mrs_data.files[0].exec_addr;
    }
    return r;
}


/** @brief Maska en_DND_LOSS rozdílů dvou čtení téhož média. */
static uint32_t real_diff ( const st_REAL *a, const st_REAL *b )
{
    uint32_t d = 0;
    if ( memcmp ( a->extra, b->extra, 2 ) != 0 ) d |= DND_LOSS_EXTRA;
    if ( memcmp ( a->cmnt, b->cmnt, 38 ) != 0 ) d |= DND_LOSS_COMMENT;
    if ( a->type != b->type ) d |= DND_LOSS_TYPE;
    if ( a->start != b->start ) d |= DND_LOSS_START;
    if ( a->exec != b->exec ) d |= DND_LOSS_EXEC;
    if ( a->locked != b->locked ) d |= DND_LOSS_LOCK;
    if ( a->attrs != b->attrs ) d |= DND_LOSS_ATTRS;
    if ( a->user != b->user ) d |= DND_LOSS_USER;
    return d;
}


/**
 * @brief Pošle soubor na druhé médium a zpět a vrátí, co se cestou změnilo.
 *
 * Zdroj se vyexportuje do MZF a zapíše do cíle, cíl se vyexportuje a zapíše
 * do vyprázdněného zdroje (nové okno stejného média).
 *
 * @param src       Médium zdroje.
 * @param dst       Médium cíle.
 * @param f         Soubor.
 * @param[out] said Maska z dnd_item_loss() před přenosem.
 * @return Maska skutečných rozdílů, UINT32_MAX = chyba přenosu.
 */
static uint32_t round_trip ( en_M src, en_M dst, st_SPEC f, uint32_t *said )
{
    char mzf[600];
    uint32_t out = UINT32_MAX;
    if ( !open_pair ( src, dst ) || !add ( s_src, f ) ) return out;
    settle ();
    *said = dnd_item_loss ( s_src, 0, s_dst );
    const st_REAL before = real_of ( s_src );
    snprintf ( mzf, sizeof ( mzf ), "%s/rt.mzf", s_tmpdir );
    if ( dnd_get_to_mzf ( s_src, 0, mzf ) == MZDSK_RES_OK && dnd_put_mzf ( s_dst, mzf, 0 ) == MZDSK_RES_OK ) {
        mzdisk_session_reload_panels ( s_dst );
        /* zdroj znovu prázdný: načíst původní soubor obrazu */
        if ( files ( s_dst ) == 1 && mzdisk_session_load ( s_src, s_path[0] ) == MZDSK_RES_OK
             && dnd_get_to_mzf ( s_dst, 0, mzf ) == MZDSK_RES_OK && dnd_put_mzf ( s_src, mzf, 0 ) == MZDSK_RES_OK ) {
            mzdisk_session_reload_panels ( s_src );
            const st_REAL after = real_of ( s_src );
            if ( files ( s_src ) == 1 && with_body ( s_src, f.len, f.seed ) == 1 ) out = real_diff ( &before, &after );
        }
    }
    remove ( mzf );
    close_pair ();
    return out;
}


/** @brief dnd_item_loss() odpovídá skutečnému zpětnému čtení (soubor s vyplněnými údaji tam a zpět). */
static int test_dnd_loss_matches_roundtrip ( void )
{
    const char *const cmnt = "A COMMENT";
    const uint32_t qd_only = DND_LOSS_EXTRA | DND_LOSS_COMMENT;
    const uint32_t addr = DND_LOSS_START | DND_LOSS_EXEC;
    const uint8_t ro_sys = MZDSK_CPM_ATTR_READ_ONLY | MZDSK_CPM_ATTR_SYSTEM;
    const st_SPEC full = { "FULL", "DAT", 256, 5, 0x03, 0x2000, 0x2010, 0xAB, 0xCD, cmnt, false, 0, 0 };
    /* jméno s atributy v bitu 7 přípony jako export CP/M (SYS) */
    const st_SPEC cpm22 = { "ATTR    .D\xC1\x54", "", 256, 6, 0x22, 0x0100, 0x0100, 0, 0, NULL, false, 0, 0 };
    const st_SPEC zero = { "ZERO", "", 256, 7, 0x22, 0, 0, 0, 0, NULL, false, 0, 0 };
    const st_SPEC on_fsmz = { "LOCKED", "", 256, 8, 0x05, 0x3000, 0x3010, 0, 0, NULL, true, 0, 0 };
    const st_SPEC on_cpm = { "USER", "DAT", 256, 9, 0, 0, 0, 0, 0, NULL, false, ro_sys, 5 };
    const st_SPEC on_mrs = { "ADDR", "DAT", 512, 10, 0, 0x4000, 0x4010, 0, 0, NULL, false, 0, 0 };
    const st_SPEC plain1 = { "PLAIN", "", 256, 12, 0x01, 0x1200, 0x1200, 0, 0, NULL, false, 0, 0 };
    const struct {
        const char *what;   /* popis řádku tabulky */
        en_M src, dst;
        const st_SPEC *f;
        uint32_t want;      /* očekávaná ztráta */
    } rows[] = {
        { "QD to FSMZ, all fields", M_QD, M_FSMZ, &full, qd_only },
        { "QD to CP/M, all fields", M_QD, M_CPM, &full, qd_only | DND_LOSS_TYPE | addr },
        { "QD to MRS, all fields", M_QD, M_MRS, &full, qd_only | DND_LOSS_TYPE },
        { "QD to FSMZ, type 22h with attributes", M_QD, M_FSMZ, &cpm22, 0 },
        { "QD to CP/M, type 22h with attributes", M_QD, M_CPM, &cpm22, 0 },
        { "QD to MRS, type 22h with attributes", M_QD, M_MRS, &cpm22, DND_LOSS_TYPE | DND_LOSS_ATTRS },
        { "QD to CP/M, type 22h at 0000h", M_QD, M_CPM, &zero, addr },
        { "QD to MRS, type 01h", M_QD, M_MRS, &plain1, 0 },
        { "FSMZ to QD, locked", M_FSMZ, M_QD, &on_fsmz, DND_LOSS_LOCK },
        { "CP/M to QD, user 5 and attributes", M_CPM, M_QD, &on_cpm, DND_LOSS_USER },
        { "MRS to QD, addresses", M_MRS, M_QD, &on_mrs, 0 },
        { "FSMZ to QDF, locked", M_FSMZ, M_QDF, &on_fsmz, DND_LOSS_LOCK },
    };
    int bad = 0;
    for ( size_t i = 0; i < sizeof ( rows ) / sizeof ( rows[0] ); i++ ) {
        uint32_t said = 0;
        const uint32_t real = round_trip ( rows[i].src, rows[i].dst, *rows[i].f, &said );
        if ( real != rows[i].want || said != rows[i].want ) {
            printf ( "\n    %s: read back %02x, dnd_item_loss %02x, expected %02x", rows[i].what, (unsigned) real,
                     (unsigned) said, (unsigned) rows[i].want );
            bad++;
        }
    }
    TEST_ASSERT_EQ_INT ( bad, 0 );

    /* Quick Disk na Quick Disk přenáší celou hlavičku */
    TEST_ASSERT ( open_pair ( M_QD, M_QDF ) && add ( s_src, full ), "open" );
    settle ();
    TEST_ASSERT_EQ_UINT ( dnd_item_loss ( s_src, 0, s_dst ), 0 );
    TEST_ASSERT_EQ_UINT ( dnd_item_loss ( s_src, 99, s_dst ), 0 );
    close_pair ();
    return 0;
}


/** @brief Dotaz ztráty: nic se nezapíše před odpovědí; Cancel beze změny, Copy nechá zdroj, Move anyway smaže. */
static int test_dnd_qd_move_loss_asks ( void )
{
    const st_SPEC rich = { "RICH", "", 300, 11, 0x03, 0x2000, 0x2010, 1, 2, "NOTE", false, 0, 0 };
    for ( int answer = 0; answer < 3; answer++ ) {
        TEST_ASSERT ( open_pair ( M_QD, M_CPM ), "open" );
        TEST_ASSERT ( add ( s_src, rich ) && add ( s_src, plain ( M_CPM, "PLAIN", 200, 22 ) ), "files" );
        settle ();
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        TEST_ASSERT ( loss_waits () && dnd_has_pending_ask (), "one loss question" );
        TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "nothing written before the answer" );
        const st_DND_PLAN *plan = dnd_get_loss_plan ();
        TEST_ASSERT_EQ_INT ( plan->count, 2 );
        TEST_ASSERT_NULL ( plan->copy_only_reason );
        TEST_ASSERT_EQ_STR ( plan->items[0].source_name, "RICH" );
        TEST_ASSERT_EQ_UINT ( plan->items[0].loss, DND_LOSS_EXTRA | DND_LOSS_COMMENT | DND_LOSS_TYPE | DND_LOSS_START
                                                   | DND_LOSS_EXEC );
        TEST_ASSERT_EQ_UINT ( plan->items[1].loss, 0 );
        /* dotaz ukazuje počet dotčených z celku, přeskočené soubory se nepočítají (P15) */
        int total = -1;
        TEST_ASSERT_EQ_INT ( dnd_plan_loss_count ( plan, &total ), 1 );
        TEST_ASSERT_EQ_INT ( total, 2 );
        st_DND_PLAN skipped = *plan;
        skipped.items[1].action = DND_PLAN_ACT_SKIP;
        TEST_ASSERT_EQ_INT ( dnd_plan_loss_count ( &skipped, &total ), 1 );
        TEST_ASSERT_EQ_INT ( total, 1 );
        TEST_ASSERT_EQ_INT ( dnd_plan_loss_count ( NULL, &total ), 0 );
        TEST_ASSERT_EQ_INT ( total, 0 );
        char text[160];
        dnd_loss_text ( plan->items[0].loss, text, sizeof ( text ) );
        TEST_ASSERT_EQ_STR ( text, "bytes 12h and 13h, comment, type, start address, exec address" );
        dnd_loss_text ( 0, text, sizeof ( text ) );
        TEST_ASSERT_EQ_STR ( text, "" );

        if ( answer == 0 ) {
            dnd_cancel_ask ();
            TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "cancel changes nothing" );
            TEST_ASSERT ( !s_dst->error_dialog.open, "no error after cancel" );
        } else {
            dnd_user_chose_loss ( answer == 2 );
            TEST_ASSERT_EQ_INT ( files ( s_dst ), 2 );
            TEST_ASSERT_EQ_INT ( with_body ( s_dst, 300, 11 ), 1 );
            TEST_ASSERT_EQ_INT ( with_body ( s_dst, 200, 22 ), 1 );
            TEST_ASSERT ( s_dst->is_dirty, "target dirty" );
            TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_OK );
            TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, answer == 2 ? "DnD Move" : "DnD Copy" );
            if ( answer == 1 ) TEST_ASSERT ( snap_same ( s_src, &a ), "copy keeps the source" );
            if ( answer == 2 ) TEST_ASSERT ( files ( s_src ) == 0 && s_src->is_dirty, "move removes the source" );
        }
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        close_pair ();
    }
    return 0;
}


/** @brief Beze ztráty (i se zkrácením jména na 8.3) se dotaz neukáže; přeskočená položka se ztrátou ho nevyvolá. */
static int test_dnd_qd_move_no_loss_no_question ( void )
{
    TEST_ASSERT ( open_pair ( M_QD, M_MRS ), "open" );
    TEST_ASSERT ( add ( s_src, plain ( M_MRS, "LONGNAMEOFFILE", 300, 11 ) ), "file" );
    settle ();
    TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( files ( s_src ), 0 );
    TEST_ASSERT_EQ_INT ( with_body ( s_dst, 300, 11 ), 1 );
    close_pair ();

    TEST_ASSERT ( open_pair ( M_QD, M_FSMZ ), "open" );
    const st_SPEC rich = { "SAME", "", 300, 11, 0x01, 0x2000, 0x2010, 0, 0, "NOTE", false, 0, 0 };
    TEST_ASSERT ( add ( s_src, rich ) && add ( s_src, plain ( M_FSMZ, "OTHER", 200, 22 ) )
                  && add ( s_dst, plain ( M_FSMZ, "SAME", 50, 44 ) ), "files" );
    settle ();
    TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_SKIP ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( qd_entry_is ( s_src, 0, "SAME", 300, 11 ), 1 );
    TEST_ASSERT_EQ_INT ( files ( s_src ), 1 );
    TEST_ASSERT_EQ_INT ( files ( s_dst ), 2 );
    close_pair ();
    return 0;
}


/** @brief Ze zdroje nejde mazat (QD s nálezy, zamčený soubor FSMZ): jen Copy a Cancel s důvodem. */
static int test_dnd_qd_move_copy_only ( void )
{
    /* Quick Disk s nálezem: neznámý bajt za posledním souborem */
    TEST_ASSERT ( open_pair ( M_QD, M_FSMZ ), "open" );
    TEST_ASSERT ( add ( s_src, plain ( M_FSMZ, "FILE", 300, 11 ) ), "file" );
    s_src->qd->img.data[s_src->qd->img.size - 50] ^= 0x5A;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( s_src->qd ), MZDSK_QD_OK );
    TEST_ASSERT ( s_src->qd->dir_ok && !mzdsk_qd_doc_is_clean ( s_src->qd ), "readable with findings" );
    settle ();
    st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
    TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
    TEST_ASSERT ( loss_waits (), "question although nothing is lost" );
    TEST_ASSERT_EQ_UINT ( dnd_get_loss_plan ()->items[0].loss, 0 );
    TEST_ASSERT_NOT_NULL ( dnd_get_loss_plan ()->copy_only_reason );
    TEST_ASSERT_EQ_STR ( dnd_get_loss_plan ()->copy_only_reason,
                         "The source Quick Disk has findings, so its files cannot be removed." );
    dnd_user_chose_loss ( true );
    TEST_ASSERT ( loss_waits (), "Move anyway is refused" );
    TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "refused answer changes nothing" );
    dnd_user_chose_loss ( false );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( snap_same ( s_src, &a ), "source kept" );
    TEST_ASSERT_EQ_INT ( with_body ( s_dst, 300, 11 ), 1 );
    TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Copy" );
    close_pair ();

    /* zamčený soubor FSMZ vedle nezamčeného */
    TEST_ASSERT ( open_pair ( M_FSMZ, M_QD ), "open" );
    st_SPEC locked = plain ( M_FSMZ, "LOCKED", 300, 11 );
    locked.locked = true;
    TEST_ASSERT ( add ( s_src, plain ( M_FSMZ, "FREE", 200, 22 ) ) && add ( s_src, locked ), "files" );
    settle ();
    a = snap_take ( s_src );
    b = snap_take ( s_dst );
    TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
    TEST_ASSERT ( loss_waits (), "question" );
    TEST_ASSERT_EQ_STR ( dnd_get_loss_plan ()->copy_only_reason,
                         "The source contains a locked file, so the files cannot be removed." );
    TEST_ASSERT_EQ_UINT ( dnd_get_loss_plan ()->items[1].loss, DND_LOSS_LOCK );
    dnd_cancel_ask ();
    TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "cancel" );
    TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
    dnd_user_chose_loss ( false );
    TEST_ASSERT ( snap_same ( s_src, &a ), "source kept" );
    TEST_ASSERT_EQ_INT ( files ( s_dst ), 2 );
    /* jen nezamčený soubor: obyčejný přesun */
    TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_RENAME ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT_EQ_INT ( files ( s_src ), 1 );
    close_pair ();
    return 0;
}


/* ===================================================================
 *  Kolize
 * =================================================================== */


/** @brief Skip (režim i odpověď v dotazu) zdroj nikdy nemaže; všechno přeskočené nemění nic. */
static int test_dnd_qd_move_skip_keeps_source ( void )
{
    static const en_M targets[] = { M_QDF, M_FSMZ, M_MRS };
    for ( size_t t = 0; t < sizeof ( targets ) / sizeof ( targets[0] ); t++ ) {
        for ( int ask = 0; ask < 2; ask++ ) {
            TEST_ASSERT ( open_pair ( M_QD, targets[t] ), "open" );
            TEST_ASSERT ( add ( s_src, plain ( M_QD, "SAME", 300, 11 ) ) && add ( s_src, plain ( M_QD, "OTHER", 200, 22 ) )
                          && add ( s_dst, plain ( M_QD, "SAME", 50, 44 ) ), "files" );
            settle ();
            const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
            TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_SKIP ), MZDSK_RES_OK );
            TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "all skipped" );

            TEST_ASSERT_EQ_INT ( drop_move ( 2, ask ? MZDSK_EXPORT_DUP_ASK : MZDSK_EXPORT_DUP_SKIP ), MZDSK_RES_OK );
            if ( ask ) {
                TEST_ASSERT ( conflict_waits (), "conflict question" );
                TEST_ASSERT_EQ_INT ( dnd_get_ask_remaining_count (), 2 );
                TEST_ASSERT ( dnd_get_ask_can_overwrite (), "one file of that name" );
                TEST_ASSERT ( strncmp ( dnd_get_ask_conflict_name (), "SAME", 4 ) == 0, "name" );
                TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "nothing written while asking" );
                dnd_user_chose_ask ( MZDSK_EXPORT_DUP_SKIP, false );
            }
            TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
            TEST_ASSERT_EQ_INT ( files ( s_src ), 1 );
            TEST_ASSERT_EQ_INT ( with_body ( s_src, 300, 11 ), 1 );
            TEST_ASSERT_EQ_INT ( files ( s_dst ), 2 );
            TEST_ASSERT_EQ_INT ( with_body ( s_dst, 50, 44 ), 1 );
            TEST_ASSERT_EQ_INT ( with_body ( s_dst, 200, 22 ), 1 );
            close_pair ();
        }
    }
    return 0;
}


/** @brief Dvě jména zdroje dají v cíli stejné jméno: oba soubory jsou v cíli (~1) a pak teprve smazané (bug 2026-12-16-004). */
static int test_dnd_qd_move_same_name_in_batch ( void )
{
    for ( int mode = 0; mode < 3; mode++ ) {
        TEST_ASSERT ( open_pair ( M_QD, M_MRS ), "open" );
        TEST_ASSERT ( add ( s_src, plain ( M_MRS, "LONGNAMEAAA", 300, 11 ) )
                      && add ( s_src, plain ( M_MRS, "LONGNAMEBBB", 200, 22 ) )
                      && add ( s_dst, plain ( M_MRS, "LONGNAME", 100, 44 ) ), "files" );
        settle ();
        TEST_ASSERT_EQ_INT ( drop_move ( 2, mode == 0 ? MZDSK_EXPORT_DUP_OVERWRITE
                                                      : ( mode == 1 ? MZDSK_EXPORT_DUP_ASK : MZDSK_EXPORT_DUP_RENAME ) ),
                             MZDSK_RES_OK );
        if ( mode == 1 ) {
            TEST_ASSERT ( conflict_waits (), "first conflict" );
            dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
            TEST_ASSERT ( conflict_waits (), "conflict with the file of the same batch" );
            TEST_ASSERT_EQ_INT ( files ( s_src ), 2 );
            dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
        }
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT ( !s_dst->error_dialog.open, "no error" );
        TEST_ASSERT_EQ_INT ( files ( s_src ), 0 );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 300, 11 ), 1 );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 200, 22 ), 1 );
        /* Overwrite nahradí jen soubor, který v cíli byl před přesunem */
        TEST_ASSERT_EQ_INT ( files ( s_dst ), mode == 2 ? 3 : 2 );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 100, 44 ), mode == 2 ? 1 : 0 );
        close_pair ();
    }
    return 0;
}


/** @brief Nahrazení v cíli: u Quick Disku na místě se zachovaným jménem a pořadím, u disket smazání a zápis. */
static int test_dnd_qd_move_replace ( void )
{
    static const en_M targets[] = { M_QDF, M_FSMZ, M_MRS, M_CPM };
    for ( size_t t = 0; t < sizeof ( targets ) / sizeof ( targets[0] ); t++ ) {
        const en_M m = targets[t];
        TEST_ASSERT ( open_pair ( M_QD, m ), "open" );
        /* jméno typu 22h má pevný tvar 8.3 (export CP/M), aby v cíli dalo SAME.DAT */
        TEST_ASSERT ( add ( s_src, plain ( m, m == M_CPM ? "SAME    .DAT" : "SAME", 300, 11 ) )
                      && add ( s_dst, plain ( m, "SAME", 50, 44 ) )
                      && add ( s_dst, plain ( m, "LAST", 60, 55 ) ), "files" );
        settle ();
        TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_OVERWRITE ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT ( !s_dst->error_dialog.open, "no error" );
        TEST_ASSERT_EQ_INT ( files ( s_src ), 0 );
        TEST_ASSERT_EQ_INT ( files ( s_dst ), 2 );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 300, 11 ), 1 );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 50, 44 ), 0 );
        if ( m == M_QDF ) TEST_ASSERT_EQ_INT ( qd_entry_is ( s_dst, 0, "SAME", 300, 11 ), 1 );
        close_pair ();
    }

    /* víc souborů kolidujícího jména na Quick Disku: dotaz bez Replace i v režimu Overwrite (RB2) */
    TEST_ASSERT ( open_pair ( M_QD, M_QD ), "open" );
    TEST_ASSERT ( add ( s_src, plain ( M_QD, "FILE0", 300, 11 ) ), "file" );
    mzdsk_qd_doc_free ( s_dst->qd );
    TEST_ASSERT ( fx_qd_make_dup_names ( s_dst->qd ), "duplicate names" );
    settle ();
    TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_OVERWRITE ), MZDSK_RES_OK );
    TEST_ASSERT ( conflict_waits () && !dnd_get_ask_can_overwrite (), "asks without Replace" );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );
    TEST_ASSERT_EQ_INT ( files ( s_src ), 0 );
    TEST_ASSERT_EQ_INT ( qd_entry_is ( s_dst, 3, "FILE0\x94" "1", 300, 11 ), 1 );
    close_pair ();
    return 0;
}


/** @brief Auto rename souboru s atributy CP/M: atributy dojdou do cíle (QD na CP/M) a přesun projde i opačně. */
static int test_dnd_qd_move_rename_attributes ( void )
{
    for ( int back = 0; back < 2; back++ ) {
        TEST_ASSERT ( back ? open_pair ( M_CPM, M_QD ) : open_pair ( M_QD, M_CPM ), "open" );
        st_SPEC f = plain ( M_CPM, back ? "ATTR" : "ATTR    .D\xC1\x54", 300, 11 );
        f.attrs = back ? ( MZDSK_CPM_ATTR_READ_ONLY | MZDSK_CPM_ATTR_SYSTEM ) : 0;
        if ( back ) f.ext = "DAT";
        st_SPEC old = plain ( M_CPM, back ? "ATTR    .D\xC1\x54" : "ATTR", 50, 44 );
        TEST_ASSERT ( add ( s_src, f ) && add ( s_dst, old ), "files" );
        settle ();
        TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_RENAME ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT ( files ( s_src ) == 0 && files ( s_dst ) == 2, "moved" );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 300, 11 ), 1 );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 50, 44 ), 1 );
        if ( !back ) {
            int hits = 0;
            for ( int i = 0; i < s_dst->cpm_data.file_count; i++ ) {
                const st_MZDSK_CPM_FILE_INFO_EX *c = &s_dst->cpm_data.files[i];
                if ( strcmp ( c->filename, "ATTR~1" ) == 0 && c->system && !c->read_only ) hits++;
            }
            TEST_ASSERT_EQ_INT ( hits, 1 );
        }
        close_pair ();
    }
    return 0;
}


/* ===================================================================
 *  Přerušení
 * =================================================================== */


/** @brief Připraví přesun QD na CP/M, který po kolizi (Rename) čeká na dotaz ztráty. @return 1 = čeká. */
static int wait_for_loss ( en_M src, en_M dst )
{
    if ( !open_pair ( src, dst ) ) return 0;
    st_SPEC f = { "SAME", "DAT", 300, 11, 0x03, 0x2000, 0x2010, 1, 2, "NOTE", false, 0, 5 };
    st_SPEC g = { "OTHER", "DAT", 200, 22, 0x03, 0x2000, 0x2010, 1, 2, "NOTE", false, 0, 5 };
    if ( !add ( s_src, f ) || !add ( s_src, g ) ) return 0;
    f.len = 50;
    f.seed = 44;
    f.ext = "";
    f.user = 0;
    f.name = ( src == M_CPM ) ? "SAME    .DAT" : "SAME";
    if ( !add ( s_dst, f ) ) return 0;
    settle ();
    if ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ) != MZDSK_RES_OK || !conflict_waits () ) return 0;
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );
    return loss_waits ();
}


/** @brief Cancel v dotazu kolize i po zodpovězených kolizích v dotazu ztráty nic nezmění. */
static int test_dnd_qd_move_cancel_after_answers ( void )
{
    TEST_ASSERT ( wait_for_loss ( M_QD, M_CPM ), "loss question after a conflict" );
    dnd_cancel_ask ();
    settle ();
    const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
    TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
    dnd_user_chose_ask ( MZDSK_EXPORT_DUP_OVERWRITE, false );
    TEST_ASSERT ( loss_waits (), "loss question" );
    dnd_cancel_ask ();
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "cancel of the loss question" );
    TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
    TEST_ASSERT ( conflict_waits (), "conflict question" );
    dnd_cancel_ask ();
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "cancel of the conflict question" );
    TEST_ASSERT ( !s_dst->error_dialog.open && !s_src->error_dialog.open, "no error modal" );
    /* po zrušení jde začít nový přesun */
    TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_RENAME ), MZDSK_RES_OK );
    dnd_user_chose_loss ( true );
    TEST_ASSERT_EQ_INT ( files ( s_src ), 0 );
    TEST_ASSERT_EQ_INT ( files ( s_dst ), 3 );
    close_pair ();
    return 0;
}


/** @brief Okno zdroje nebo cíle se během dotazu zavře: druhé okno zůstane beze změny a dotaz nevisí. */
static int test_dnd_qd_move_window_closed ( void )
{
    for ( int conflict = 0; conflict < 2; conflict++ ) {
        /* zdroj */
        TEST_ASSERT ( wait_for_loss ( M_QD, M_CPM ), "loss question" );
        if ( conflict ) {
            dnd_cancel_ask ();
            TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
            TEST_ASSERT ( conflict_waits (), "conflict question" );
        }
        const st_SNAP b = snap_take ( s_dst );
        mzdisk_session_close_by_id ( &s_mgr, s_src->id );
        if ( conflict ) dnd_user_chose_ask ( MZDSK_EXPORT_DUP_RENAME, false );
        TEST_ASSERT ( loss_waits (), "plan does not need the source window" );
        dnd_user_chose_loss ( true );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT ( snap_same ( s_dst, &b ), "target unchanged" );
        TEST_ASSERT ( s_dst->error_dialog.open, "the user learns why nothing happened" );
        close_pair ();

        /* cíl */
        TEST_ASSERT ( wait_for_loss ( M_QD, M_CPM ), "loss question" );
        if ( conflict ) {
            dnd_cancel_ask ();
            TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        }
        const st_SNAP a = snap_take ( s_src );
        mzdisk_session_close_by_id ( &s_mgr, s_dst->id );
        TEST_ASSERT ( dnd_has_pending_ask (), "still pending" );
        TEST_ASSERT ( dnd_get_ask_target_session_id () == 0 && dnd_get_loss_target_session_id () == 0, "no window to ask in" );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT ( snap_same ( s_src, &a ), "source unchanged" );
        close_pair ();
    }
    return 0;
}


/** @brief Quick Disk (zdroj i cíl) se během dotazu změní: odmítnutí s důvodem podle strany, cizí úprava zůstane. */
static int test_dnd_qd_move_revision_changed ( void )
{
    for ( int target = 0; target < 2; target++ ) {
        TEST_ASSERT ( target ? wait_for_loss ( M_CPM, M_QD ) : wait_for_loss ( M_QD, M_CPM ), "loss question" );
        st_MZDISK_SESSION *qd = target ? s_dst : s_src;
        TEST_ASSERT_EQ_INT ( fx_qd_put ( qd->qd, "FOREIGN", 70, 77 ), MZDSK_QD_OK );
        mzdisk_session_reload_panels ( qd );
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        dnd_user_chose_loss ( true );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "nothing but the foreign change" );
        TEST_ASSERT_EQ_INT ( with_body ( qd, 70, 77 ), 1 );
        TEST_ASSERT ( s_dst->error_dialog.open, "error modal" );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.title_msgid, "Drag and drop failed" );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, target ? DND_TARGET_CHANGED_REASON : DND_SOURCE_CHANGED_REASON );
        close_pair ();
    }

    /* okno zdroje načetlo jiný obraz se stejnou revizí: rozhoduje i obsah */
    TEST_ASSERT ( wait_for_loss ( M_QD, M_CPM ), "loss question" );
    const uint32_t rev = s_src->qd->revision;
    mzdsk_qd_doc_free ( s_src->qd );
    TEST_ASSERT ( fx_qd_make_doc ( s_src->qd, false, 2 ), "other image" );
    s_src->qd->revision = rev;
    mzdisk_session_reload_panels ( s_src );
    const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
    dnd_user_chose_loss ( true );
    TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "other image untouched" );
    TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, DND_SOURCE_CHANGED_REASON );
    close_pair ();
    return 0;
}


/** @brief Disketa (cíl i zdroj) se během dotazu změní: odmítnutí s důvodem podle strany, u obou změn s důvodem zdroje; cizí úprava zůstane. */
static int test_dnd_qd_move_dsk_changed ( void )
{
    for ( int source = 0; source < 2; source++ ) {
        TEST_ASSERT ( source ? wait_for_loss ( M_CPM, M_QD ) : wait_for_loss ( M_QD, M_CPM ), "loss question" );
        st_MZDISK_SESSION *dsk = source ? s_src : s_dst;
        TEST_ASSERT ( add ( dsk, plain ( M_CPM, "FOREIGN", 70, 77 ) ), "foreign write" );
        mzdisk_session_note_write ( dsk );
        mzdisk_session_reload_panels ( dsk );
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        dnd_user_chose_loss ( true );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "nothing but the foreign change" );
        TEST_ASSERT_EQ_INT ( with_body ( dsk, 70, 77 ), 1 );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, source ? DND_SOURCE_CHANGED_REASON : DND_TARGET_CHANGED_REASON );
        close_pair ();
    }

    /* změní se obě strany: ohlásí se zdroj */
    TEST_ASSERT ( wait_for_loss ( M_QD, M_CPM ), "loss question" );
    TEST_ASSERT_EQ_INT ( fx_qd_put ( s_src->qd, "FOREIGN", 70, 77 ), MZDSK_QD_OK );
    TEST_ASSERT ( add ( s_dst, plain ( M_CPM, "FOREIGN", 70, 77 ) ), "foreign write" );
    mzdisk_session_reload_panels ( s_src );
    mzdisk_session_reload_panels ( s_dst );
    const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
    dnd_user_chose_loss ( true );
    TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "both foreign changes stay" );
    TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, DND_SOURCE_CHANGED_REASON );
    close_pair ();
    return 0;
}


/** @brief Úloha bez práce pro zaneprázdněné okno. */
static en_MZDSK_RES noop_job ( st_MZDSK_DISC *disc, const void *args, void ( *log_cb ) ( const char *, void * ),
                               void *log_ud )
{
    (void) disc;
    (void) args;
    (void) log_cb;
    (void) log_ud;
    return MZDSK_RES_OK;
}


/** @brief Defragmentace spuštěná během dotazu: přesun se odmítne a disk úlohy zůstane netknutý. */
static int test_dnd_qd_move_busy_refused ( void )
{
    TEST_ASSERT ( wait_for_loss ( M_QD, M_CPM ), "loss question" );
    tb_install ( false );
    const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
    TEST_ASSERT ( mzdisk_bg_job_start ( &s_dst->job, MZDISK_MAINT_OP_DEFRAG, noop_job, &s_dst->disc, NULL, 0 ), "job" );
    dnd_user_chose_loss ( true );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "unchanged" );
    TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, PANEL_DIR_BUSY_ACTION_TIP );
    tb_run_all ();
    close_pair ();
    return 0;
}


/* ===================================================================
 *  Návrat po chybě
 * =================================================================== */


/** @brief Zaplní cíl tak, aby se vešel malý soubor (200 B), ale ne velký (40 000 B). */
static int fill_target ( st_MZDISK_SESSION *s )
{
    if ( s->media == MZDISK_MEDIA_QD ) return add ( s, plain ( M_QD, "FILLER", 60000, 99 ) );
    if ( s->detect_result.type == MZDSK_FS_FSMZ ) {
        int n = 0;
        char name[8];
        do {
            snprintf ( name, sizeof ( name ), "F%d", n );
        } while ( add ( s, plain ( M_FSMZ, name, 20000, 99 ) ) && ++n < 20 );
        return n > 0 && n < 20;
    }
    uint32_t len;
    if ( s->detect_result.type == MZDSK_FS_CPM ) len = mzdsk_cpm_free_space ( &s->disc, &s->cpm_data.dpb );
    else len = (uint32_t) s->detect_result.mrs_config.free_blocks * FSMRS_SECTOR_SIZE;
    return len > 20000 && add ( s, plain ( M_MRS, "FILLER", len - 10240, 99 ) );
}


/** @brief Místo jen na první ze dvou souborů: obě okna jako před tahem, modál jmenuje soubor, který se nevešel. */
static int test_dnd_qd_move_partial_rolls_back ( void )
{
    static const en_M pairs[][2] = {
        { M_FSMZ, M_QD }, { M_CPM, M_QDF }, { M_MRS, M_QD }, { M_QD, M_QDF }, { M_QD, M_FSMZ }, { M_QD, M_CPM }, { M_QD, M_MRS }
    };
    for ( size_t i = 0; i < sizeof ( pairs ) / sizeof ( pairs[0] ); i++ ) {
        const en_M m = ( pairs[i][0] == M_QD ) ? pairs[i][1] : pairs[i][0];
        TEST_ASSERT ( open_pair ( pairs[i][0], pairs[i][1] ), "open" );
        TEST_ASSERT ( add ( s_src, plain ( m, "SMALL", 200, 11 ) ) && add ( s_src, plain ( m, "BIG", 40000, 22 ) ), "source" );
        TEST_ASSERT ( fill_target ( s_dst ), "fill" );
        settle ();
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( files ( s_src ), 1 );    /* samotný malý soubor se vejde */
        close_pair ();

        TEST_ASSERT ( open_pair ( pairs[i][0], pairs[i][1] ), "open" );
        TEST_ASSERT ( add ( s_src, plain ( m, "SMALL", 200, 11 ) ) && add ( s_src, plain ( m, "BIG", 40000, 22 ) ), "source" );
        TEST_ASSERT ( fill_target ( s_dst ), "fill" );
        settle ();
        TEST_ASSERT ( snap_take ( s_src ).image == a.image && snap_take ( s_dst ).image == b.image, "same start" );
        const st_SNAP a2 = snap_take ( s_src ), b2 = snap_take ( s_dst );
        TEST_ASSERT_NEQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT ( snap_same ( s_src, &a2 ) && snap_same ( s_dst, &b2 ), "both windows as before" );
        TEST_ASSERT ( s_dst->error_dialog.open && !s_src->error_dialog.open, "modal in the target" );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.title_msgid, "Drag and drop failed" );
        TEST_ASSERT ( strncmp ( s_dst->error_dialog.file, "BIG", 3 ) == 0, "the modal names the file" );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.note_msgid, "No file was transferred. Both disks are unchanged." );
        TEST_ASSERT_EQ_INT ( s_dst->last_op_status, LAST_OP_FAILED );
        TEST_ASSERT_EQ_STR ( s_dst->last_op_msg, "DnD Move" );
        TEST_ASSERT_EQ_INT ( s_dst->last_op_done, 0 );
        TEST_ASSERT_EQ_INT ( s_dst->last_op_total, 2 );
        TEST_ASSERT ( s_err[0] != '\0', "English message" );
        /* panely i paměť FS odpovídají vrácenému obrazu a okna dál fungují */
        mzdisk_session_reload_panels ( s_src );
        mzdisk_session_reload_panels ( s_dst );
        TEST_ASSERT ( snap_same ( s_src, &a2 ) && snap_same ( s_dst, &b2 ), "reload after the rollback" );
        TEST_ASSERT_EQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        TEST_ASSERT_EQ_INT ( with_body ( s_dst, 200, 11 ), 1 );
        close_pair ();
    }
    return 0;
}


static int s_fail_delete = -1;      /**< Mazání položky diskety s tímto pořadím selže (hook_fail_delete()). */
static int s_deleted = 0;           /**< Kolik mazání háček propustil. */

/** @brief Háček: selže mazání položky s_fail_delete. */
static bool hook_fail_delete ( en_DND_PLAN_TEST_POINT point, int item, st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst )
{
    (void) src;
    (void) dst;
    if ( point != DND_PLAN_TEST_DELETE ) return true;
    if ( item == s_fail_delete ) return false;
    s_deleted++;
    return true;
}


/** @brief Háček: po zápisech poškodí příští úpravu Quick Disku, tedy mazání zdroje. */
static bool hook_corrupt_qd_delete ( en_DND_PLAN_TEST_POINT point, int item, st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst )
{
    (void) item;
    (void) src;
    (void) dst;
    if ( point == DND_PLAN_TEST_WRITTEN ) mzdsk_qd_test_corrupt_after_op ( 5 );
    return true;
}


/** @brief Selhání mazání ve zdroji (druhý a poslední soubor, Quick Disk s poškozeným výsledkem) vrátí obě okna. */
static int test_dnd_qd_move_delete_fails_rolls_back ( void )
{
    static const en_M disks[] = { M_FSMZ, M_CPM, M_MRS };
    for ( size_t d = 0; d < sizeof ( disks ) / sizeof ( disks[0] ); d++ ) {
        for ( int which = 1; which <= 2; which++ ) {
            TEST_ASSERT ( open_pair ( disks[d], M_QD ), "open" );
            TEST_ASSERT ( add ( s_src, plain ( disks[d], "AAA", 300, 11 ) ) && add ( s_src, plain ( disks[d], "BBB", 200, 22 ) )
                          && add ( s_src, plain ( disks[d], "CCC", 100, 33 ) ), "files" );
            settle ();
            const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
            s_fail_delete = which;
            s_deleted = 0;
            dnd_plan_test_hook ( hook_fail_delete );
            TEST_ASSERT_NEQ_INT ( drop_move ( 3, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
            dnd_plan_test_hook ( NULL );
            TEST_ASSERT_EQ_INT ( s_deleted, which );
            TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "both windows as before" );
            TEST_ASSERT ( s_dst->error_dialog.open, "error modal" );
            TEST_ASSERT ( strncmp ( s_dst->error_dialog.file, which == 1 ? "BBB" : "CCC", 3 ) == 0, "failed file" );
            mzdisk_session_reload_panels ( s_src );
            TEST_ASSERT ( snap_same ( s_src, &a ), "reload after the rollback" );
            /* bez háčku tentýž přesun projde */
            TEST_ASSERT_EQ_INT ( drop_move ( 3, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
            TEST_ASSERT ( files ( s_src ) == 0 && files ( s_dst ) == 3, "move works afterwards" );
            close_pair ();
        }
    }

    static const en_M targets[] = { M_FSMZ, M_CPM, M_MRS, M_QDF };
    for ( size_t t = 0; t < sizeof ( targets ) / sizeof ( targets[0] ); t++ ) {
        TEST_ASSERT ( open_pair ( M_QD, targets[t] ), "open" );
        TEST_ASSERT ( add ( s_src, plain ( targets[t], "AAA", 300, 11 ) ) && add ( s_src, plain ( targets[t], "BBB", 200, 22 ) ), "files" );
        settle ();
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        dnd_plan_test_hook ( hook_corrupt_qd_delete );
        TEST_ASSERT_NEQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        dnd_plan_test_hook ( NULL );
        TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "both windows as before" );
        TEST_ASSERT ( s_dst->error_dialog.open, "error modal" );
        TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        TEST_ASSERT ( files ( s_src ) == 0 && files ( s_dst ) == 2, "move works afterwards" );
        close_pair ();
    }
    return 0;
}


/** @brief Háček: po zápisech změní v obrazu cíle jeden bajt těla souboru se semínkem 11 (přímo i invertovaně). */
static bool hook_damage_target ( en_DND_PLAN_TEST_POINT point, int item, st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst )
{
    (void) item;
    (void) src;
    if ( point != DND_PLAN_TEST_WRITTEN ) return true;
    size_t size = 0;
    uint8_t *img = image_of ( dst, &size );
    for ( int inv = 0; inv < 2; inv++ ) {
        uint8_t want[64];
        qd_fx_body ( want, sizeof ( want ), 11 );
        for ( size_t i = 0; inv && i < sizeof ( want ); i++ ) want[i] ^= 0xFF;
        for ( size_t i = 0; i + sizeof ( want ) < size; i++ ) {
            if ( memcmp ( img + i, want, sizeof ( want ) ) == 0 ) {
                img[i + 40] ^= 0x01;
                return true;
            }
        }
    }
    return true;
}


/** @brief Zapsaný soubor se po přečtení liší od zdroje: obě okna se vrátí a zdroj se nemaže. */
static int test_dnd_qd_move_verify_fails_rolls_back ( void )
{
    static const en_M pairs[][2] = { { M_FSMZ, M_QD }, { M_QD, M_QD }, { M_QD, M_FSMZ }, { M_QD, M_CPM }, { M_QD, M_MRS } };
    for ( size_t i = 0; i < sizeof ( pairs ) / sizeof ( pairs[0] ); i++ ) {
        const en_M m = ( pairs[i][0] == M_QD ) ? pairs[i][1] : pairs[i][0];
        TEST_ASSERT ( open_pair ( pairs[i][0], pairs[i][1] ), "open" );
        TEST_ASSERT ( add ( s_src, plain ( m, "AAA", 300, 11 ) ) && add ( s_src, plain ( m, "BBB", 200, 22 ) ), "files" );
        settle ();
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        dnd_plan_test_hook ( hook_damage_target );
        TEST_ASSERT_NEQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        dnd_plan_test_hook ( NULL );
        TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "both windows as before" );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, "The written file does not match the source." );
        TEST_ASSERT ( strncmp ( s_dst->error_dialog.file, "AAA", 3 ) == 0, "damaged file" );
        close_pair ();
    }
    return 0;
}


static bool s_hit_fat = false;      /**< Háček hook_damage_mrs_meta(): false = adresář, true = FAT. */

/** @brief Háček: po zápisech poškodí v obrazu cíle MRS jen adresář, nebo jen FAT; paměť FS zůstane správná. */
static bool hook_damage_mrs_meta ( en_DND_PLAN_TEST_POINT point, int item, st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst )
{
    (void) item;
    (void) src;
    if ( point != DND_PLAN_TEST_WRITTEN ) return true;
    const st_FSMRS_CONFIG *c = &dst->detect_result.mrs_config;
    uint8_t sector[FSMRS_SECTOR_SIZE];
    const uint16_t block = s_hit_fat ? c->fat_block : c->dir_block;
    if ( fsmrs_read_block ( &dst->disc, block, sector ) != MZDSK_RES_OK ) return false;
    if ( s_hit_fat ) {
        sector[c->data_block] = FSMRS_FAT_FREE ^ 0xFF;  /* první datový blok prvního souboru jako volný */
    } else {
        memset ( sector, 0x20 ^ 0xFF, sizeof ( sector ) );
    }
    return fsmrs_write_block ( &dst->disc, block, sector ) == MZDSK_RES_OK;
}


/** @brief Adresář nebo FAT cíle MRS se na disk nezapsaly správně: přesun se vrátí a zdroj zůstane. */
static int test_dnd_qd_move_mrs_reads_disk ( void )
{
    for ( int fat = 0; fat < 2; fat++ ) {
        TEST_ASSERT ( open_pair ( M_QD, M_MRS ) && add ( s_src, plain ( M_MRS, "AAA", 300, 11 ) ), "open" );
        settle ();
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        s_hit_fat = fat != 0;
        dnd_plan_test_hook ( hook_damage_mrs_meta );
        TEST_ASSERT_NEQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        dnd_plan_test_hook ( NULL );
        TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "both windows as before" );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, "The written file does not match the source." );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.file, "AAA" );
        close_pair ();
    }
    return 0;
}


/** @brief Co cíl nebo zpětné čtení nezvládne, odmítne už plán: bez dotazu ztrát, se jménem souboru a vlastní větou. */
static int test_dnd_qd_move_refused_by_plan ( void )
{
    const char *const cpm_empty = "An empty file cannot be written to a CP/M disk.";
    const char *const cpm_long = "The file is too long to be moved to this disk (at most 65408 bytes). Copy it instead.";
    const char *const mrs_long = "The file is too long to be moved to this disk (at most 65024 bytes). Copy it instead.";
    const char *const fsmz_00 = "A file of type 00h cannot be stored on an MZ-BASIC disk.";
    const char *const fsmz_04 = "The length of a type 04h file must be a multiple of 32 bytes on an MZ-BASIC disk.";
    const struct {
        en_M dst;
        uint8_t type;
        uint32_t len;
        const char *reason;     /* NULL = přesun projde */
    } rows[] = {
        { M_CPM, 0x22, 0, cpm_empty }, { M_CPM, 0x01, 0, cpm_empty }, { M_CPM, 0x22, 1, NULL },
        { M_CPM, 0x22, 65408, NULL }, { M_CPM, 0x22, 65409, cpm_long }, { M_CPM, 0x01, 65535, cpm_long },
        { M_MRS, 0x01, 0, NULL }, { M_MRS, 0x01, 65024, NULL }, { M_MRS, 0x01, 65025, mrs_long },
        { M_FSMZ, 0x00, 300, fsmz_00 }, { M_FSMZ, 0x00, 0, fsmz_00 }, { M_FSMZ, 0x04, 300, fsmz_04 },
        { M_FSMZ, 0x04, 320, NULL }, { M_FSMZ, 0x04, 0, NULL }, { M_FSMZ, 0x01, 0, NULL }, { M_FSMZ, 0x01, 65535, NULL },
        { M_FSMZ, 0x03, 65535, NULL }, { M_QD, 0x00, 0, NULL }, { M_QD, 0x04, 65535, NULL },
    };
    for ( size_t i = 0; i < sizeof ( rows ) / sizeof ( rows[0] ); i++ ) {
        TEST_ASSERT ( open_pair ( M_QDF, rows[i].dst ), "open" );
        st_SPEC f = plain ( rows[i].dst, "ODD", rows[i].len, 11 );
        f.type = rows[i].type;
        TEST_ASSERT ( add ( s_src, f ), "file" );
        settle ();
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        const en_MZDSK_RES r = drop_move ( 1, MZDSK_EXPORT_DUP_ASK );
        if ( r != ( rows[i].reason ? MZDSK_RES_INVALID_PARAM : MZDSK_RES_OK ) ) {
            printf ( "\n    row %d: result %d, %s", (int) i, (int) r, s_err );
        }
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        if ( rows[i].reason ) {
            TEST_ASSERT_EQ_INT ( r, MZDSK_RES_INVALID_PARAM );
            TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, rows[i].reason );
            TEST_ASSERT_EQ_STR ( s_dst->error_dialog.file, "ODD" );
            TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "nothing changed" );
        } else {
            TEST_ASSERT_EQ_INT ( r, MZDSK_RES_OK );
            TEST_ASSERT_EQ_INT ( files ( s_src ), 0 );
            TEST_ASSERT_EQ_INT ( files ( s_dst ), 1 );
            TEST_ASSERT_EQ_INT ( with_body ( s_dst, rows[i].len, 11 ), 1 );
        }
        close_pair ();
    }

    /* přeskočený nezapsatelný soubor plán nezastaví, přejmenovaný ano */
    for ( int skip = 0; skip < 2; skip++ ) {
        /* obecný MZF "SAME.DAT" je na CP/M soubor SAME.DAT */
        st_SPEC empty = plain ( M_CPM, "SAME.DAT", 0, 11 );
        empty.type = 0x01;
        TEST_ASSERT ( open_pair ( M_QD, M_CPM ) && add ( s_src, empty ) && add ( s_src, plain ( M_CPM, "OTHER", 200, 22 ) )
                      && add ( s_dst, plain ( M_CPM, "SAME", 50, 44 ) ), "open" );
        settle ();
        TEST_ASSERT_EQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        TEST_ASSERT ( conflict_waits (), "the empty file may still be skipped" );
        dnd_user_chose_ask ( skip ? MZDSK_EXPORT_DUP_SKIP : MZDSK_EXPORT_DUP_RENAME, false );
        TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
        TEST_ASSERT_EQ_INT ( s_dst->error_dialog.open, !skip );
        if ( !skip ) TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, cpm_empty );
        TEST_ASSERT_EQ_INT ( files ( s_src ), skip ? 1 : 2 );
        TEST_ASSERT_EQ_INT ( files ( s_dst ), skip ? 2 : 1 );
        close_pair ();
    }
    return 0;
}


/**
 * @brief Soubor, který je na přesun moc dlouhý ("Copy it instead."), jde opravdu zkopírovat a data v cíli sedí.
 *
 * Zpět přes MZF ho přečíst nejde (zaokrouhlená délka přesáhne MZF), proto se
 * data čtou přímo z FS cíle.
 */
static int test_dnd_qd_long_file_can_be_copied ( void )
{
    static const en_M disks[] = { M_CPM, M_MRS };
    static uint8_t got[1u << 20];  /* knihovna CP/M chce místo na všechny bloky disku */
    for ( size_t i = 0; i < sizeof ( disks ) / sizeof ( disks[0] ); i++ ) {
        st_SPEC f = plain ( disks[i], "LONG", MZF_MAX_BODY_SIZE, 11 );
        TEST_ASSERT ( open_pair ( M_QDF, disks[i] ) && add ( s_src, f ), "open" );
        settle ();
        const st_SNAP a = snap_take ( s_src );
        TEST_ASSERT_EQ_INT ( drop_files ( 1, MZDSK_EXPORT_DUP_ASK, false ), MZDSK_RES_OK );
        TEST_ASSERT ( !s_dst->error_dialog.open && dnd_has_pending_ask () == 0, "no error, no question" );
        TEST_ASSERT ( snap_same ( s_src, &a ), "source unchanged" );
        TEST_ASSERT_EQ_INT ( files ( s_dst ), 1 );
        memset ( got, 0, sizeof ( got ) );
        if ( disks[i] == M_CPM ) {
            const st_MZDSK_CPM_FILE_INFO_EX *c = &s_dst->cpm_data.files[0];
            uint32_t size = 0;
            TEST_ASSERT_EQ_INT ( mzdsk_cpm_read_file ( &s_dst->disc, &s_dst->cpm_data.dpb, c->filename, c->extension, c->user,
                                                       got, sizeof ( got ), &size ), MZDSK_RES_OK );
            TEST_ASSERT_EQ_INT ( (int) size, 65536 );
        } else {
            st_FSMRS_CONFIG *cfg = &s_dst->detect_result.mrs_config;
            const st_FSMRS_DIR_ITEM *item = fsmrs_search_file_by_id ( cfg, s_dst->mrs_data.files[0].file_id );
            TEST_ASSERT_NOT_NULL ( item );
            TEST_ASSERT_EQ_INT ( fsmrs_read_file ( cfg, item, got, sizeof ( got ) ), MZDSK_RES_OK );
        }
        uint32_t k = 0;
        while ( k < MZF_MAX_BODY_SIZE && got[k] == (uint8_t) ( k * 7 + 11 ) ) k++;
        TEST_ASSERT_EQ_INT ( (int) k, MZF_MAX_BODY_SIZE );
        close_pair ();
    }
    return 0;
}


/** @brief Soubor diskety delší než tělo MZF: chyba plánu uvede jméno z výpisu zdroje a důvod. */
static int test_dnd_qd_move_unreadable_source_is_named ( void )
{
    static const en_M disks[] = { M_CPM, M_MRS };
    for ( size_t i = 0; i < sizeof ( disks ) / sizeof ( disks[0] ); i++ ) {
        TEST_ASSERT ( open_pair ( disks[i], M_QDF ) && add ( s_src, plain ( disks[i], "FINE", 200, 22 ) )
                      && add ( s_src, plain ( disks[i], "HUGE", 70000, 11 ) ), "open" );
        settle ();
        const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
        TEST_ASSERT_NEQ_INT ( drop_move ( 2, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
        TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "nothing changed" );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.file, "HUGE.DAT" );
        TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid,
                             "The file is longer than 65535 bytes, which is the limit of one Quick Disk file." );
        close_pair ();
    }
    return 0;
}


/** @brief Dva soubory stejného jména ve zdroji FSMZ: mazání podle jména by smazalo ten druhý, přesun se proto vrátí. */
static int test_dnd_qd_move_duplicate_source_name ( void )
{
    TEST_ASSERT ( open_pair ( M_FSMZ, M_QD ), "open" );
    TEST_ASSERT ( add ( s_src, plain ( M_FSMZ, "TWINA", 300, 11 ) ) && add ( s_src, plain ( M_FSMZ, "TWINB", 200, 22 ) ), "files" );
    size_t size = 0;
    uint8_t *img = image_of ( s_src, &size );
    const uint8_t from[5] = { 'T' ^ 0xFF, 'W' ^ 0xFF, 'I' ^ 0xFF, 'N' ^ 0xFF, 'B' ^ 0xFF };
    for ( size_t i = 0; i + sizeof ( from ) < size; i++ ) {
        if ( memcmp ( img + i, from, sizeof ( from ) ) == 0 ) img[i + 4] = 'A' ^ 0xFF;
    }
    settle ();
    TEST_ASSERT ( strcmp ( s_src->fsmz_data.files[0].name, s_src->fsmz_data.files[1].name ) == 0, "same names" );
    const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload ( &p, s_src->id, MZDSK_FS_FSMZ, 1, NULL, files ( s_src ) );
    TEST_ASSERT_NEQ_INT ( dnd_handle_drop ( &p, s_dst->id, true, MZDSK_EXPORT_DUP_ASK, -1, s_err, sizeof ( s_err ) ), MZDSK_RES_OK );
    TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "the other file is not lost" );
    TEST_ASSERT_EQ_STR ( s_dst->error_dialog.reason_msgid, "The files could not be removed from the source." );
    close_pair ();
    return 0;
}


/** @brief Neplatný index souboru a druhý drop během dotazu: odmítnutí beze změny, čekající plán zůstane. */
static int test_dnd_qd_move_refusals ( void )
{
    TEST_ASSERT ( open_pair ( M_QD, M_FSMZ ), "open" );
    TEST_ASSERT ( add ( s_src, plain ( M_FSMZ, "AAA", 300, 11 ) ), "file" );
    settle ();
    const st_SNAP a = snap_take ( s_src ), b = snap_take ( s_dst );
    st_DND_FILE_PAYLOAD p;
    dnd_fill_payload_qd ( &p, s_src->id, s_src->qd->revision, 0, NULL, files ( s_src ) );
    p.file_indices[0] = 99;
    TEST_ASSERT_NEQ_INT ( dnd_handle_drop ( &p, s_dst->id, true, MZDSK_EXPORT_DUP_ASK, -1, s_err, sizeof ( s_err ) ), MZDSK_RES_OK );
    TEST_ASSERT ( snap_same ( s_src, &a ) && snap_same ( s_dst, &b ), "bad index" );
    TEST_ASSERT ( s_dst->error_dialog.open, "error modal" );
    TEST_ASSERT_EQ_INT ( dnd_has_pending_ask (), 0 );
    close_pair ();

    TEST_ASSERT ( wait_for_loss ( M_QD, M_CPM ), "loss question" );
    TEST_ASSERT_NEQ_INT ( drop_move ( 1, MZDSK_EXPORT_DUP_ASK ), MZDSK_RES_OK );
    TEST_ASSERT ( loss_waits (), "the first plan still waits" );
    dnd_cancel_ask ();

    /* rozhraní plánu bez běžícího plánu */
    st_DND_PLAN idle;
    memset ( &idle, 0, sizeof ( idle ) );
    TEST_ASSERT_EQ_INT ( dnd_plan_next_question ( &idle ), DND_PLAN_Q_NONE );
    TEST_ASSERT ( !dnd_plan_answer ( &idle, DND_PLAN_ANS_COPY, false ), "no question" );
    TEST_ASSERT_EQ_INT ( dnd_plan_execute ( &idle, s_err, sizeof ( s_err ) ), MZDSK_RES_INVALID_PARAM );
    dnd_plan_cancel ( &idle );
    dnd_user_chose_loss ( true );
    TEST_ASSERT_NULL ( dnd_get_loss_plan () );
    close_pair ();
    return 0;
}


/** @brief Spustí všechny testy souboru. */
int main ( void )
{
    memory_driver_init ();
    TEST_INIT ();
    RUN_TEST ( test_dnd_qd_move_qd_to_qd );
    RUN_TEST ( test_dnd_qd_move_fsmz );
    RUN_TEST ( test_dnd_qd_move_cpm );
    RUN_TEST ( test_dnd_qd_move_mrs );
    RUN_TEST ( test_dnd_loss_matches_roundtrip );
    RUN_TEST ( test_dnd_qd_move_loss_asks );
    RUN_TEST ( test_dnd_qd_move_no_loss_no_question );
    RUN_TEST ( test_dnd_qd_move_copy_only );
    RUN_TEST ( test_dnd_qd_move_skip_keeps_source );
    RUN_TEST ( test_dnd_qd_move_same_name_in_batch );
    RUN_TEST ( test_dnd_qd_move_replace );
    RUN_TEST ( test_dnd_qd_move_rename_attributes );
    RUN_TEST ( test_dnd_qd_move_cancel_after_answers );
    RUN_TEST ( test_dnd_qd_move_window_closed );
    RUN_TEST ( test_dnd_qd_move_revision_changed );
    RUN_TEST ( test_dnd_qd_move_dsk_changed );
    RUN_TEST ( test_dnd_qd_move_busy_refused );
    RUN_TEST ( test_dnd_qd_move_partial_rolls_back );
    RUN_TEST ( test_dnd_qd_move_delete_fails_rolls_back );
    RUN_TEST ( test_dnd_qd_move_verify_fails_rolls_back );
    RUN_TEST ( test_dnd_qd_move_mrs_reads_disk );
    RUN_TEST ( test_dnd_qd_move_refused_by_plan );
    RUN_TEST ( test_dnd_qd_long_file_can_be_copied );
    RUN_TEST ( test_dnd_qd_move_unreadable_source_is_named );
    RUN_TEST ( test_dnd_qd_move_duplicate_source_name );
    RUN_TEST ( test_dnd_qd_move_refusals );
    TEST_SUMMARY ();
}
