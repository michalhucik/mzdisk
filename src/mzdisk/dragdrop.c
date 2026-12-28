/**
 * @file dragdrop.c
 * @brief Implementace DnD přenosu souborů mezi sessions přes MZF.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "dragdrop.h"
#include "dragdrop_internal.h"
#include "dnd_plan.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

#include "panels/panel_fsmz.h"
#include "panels/panel_cpm.h"
#include "panels/panel_mrs.h"
#include "panels/panel_dir.h"
#include "panels/panel_qd.h"
#include "libs/mzf/mzf.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/mzdsk_cpm/mzdsk_cpm_mzf.h"
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/sharpmz_ascii/sharpmz_ascii.h"
#include "config.h"
#include "dialogs.h"
#include "i18n.h"
#include "fs_utf8.h"


/** @brief Zaregistrovaný session manager (viz dnd_init). */
static st_MZDISK_SESSION_MANAGER *g_dnd_mgr = NULL;


/**
 * @brief Pending stav pro ASK dialog během DnD.
 *
 * Při dup_mode=ASK a prvním konfliktu jmen se iterace zastaví a stav
 * se uloží sem. U cíle Quick Disk se stejně zastaví i Overwrite, když
 * kolidující jméno má víc souborů (RB2, `can_overwrite` false). Stejný stav
 * slouží importu z počítače (`import`), který místo payloadu drží vlastní
 * kopii položek. Dotaz kreslí render_session_modals() v okně cílové session;
 * uživatelská volba přijde do dnd_user_chose_ask(), která iteraci dokončí od
 * uložené pozice.
 */
typedef struct st_DND_ASK_STATE {
    bool pending;                                  /**< true = čeká na user input */
    st_DND_FILE_PAYLOAD payload;                   /**< kopie původního payloadu */
    uint64_t dst_session_id;                        /**< cíl */
    bool is_move;                                   /**< kopie/přesun */
    int next_k;                                     /**< první neprovedený index v payload->file_indices */
    int ok_count;                                   /**< kolik už proběhlo OK */
    int fail_count;                                 /**< kolik selhalo */
    en_MZDSK_RES first_err;                         /**< první chyba před dotazem (MZDSK_RES_OK = zatím žádná); důvod chybového modálu */
    int target_cpm_user;                            /**< cílový CP/M user (-1=auto, 0-15=explicit) */
    char conflict_name[128];                        /**< jméno konfliktního souboru (UTF-8, Sharp MZ → UTF-8 konverze) */
    char pending_tmp[512];                          /**< zachovaný temp MZF soubor (u surového importu prázdný) */
    int pending_src_index;                          /**< index v src panelu pro retry */
    const char *first_reason;                       /**< drag and drop: nepřeložený důvod první chyby z operace Quick Disku (msgid), NULL = důvod z first_err */
    bool import;                                    /**< true = dotaz importu z počítače (dnd_import_files()), payload a src se nepoužijí */
    st_DND_IMPORT_ITEM *items;                      /**< import: vlastněná kopie položek (malloc), uvolní ji dokončení nebo zrušení */
    int item_count;                                 /**< import: počet položek v `items` */
    bool can_overwrite;                             /**< dotaz smí nabídnout přepsání; false = Quick Disk s víc soubory toho jména */
    int resume_mode;                                /**< režim pro zbytek, když uživatel nezvolí Apply to all (režim, ve kterém se dávka zastavila) */
    bool pending_is_raw;                            /**< drag and drop: čekající soubor jde surově bez MZF (dnd_raw_prepare()), `pending_tmp` jsou jeho surová data */
    st_DND_IMPORT_ITEM pending_raw;                 /**< drag and drop: surová položka čekajícího souboru (platí s `pending_is_raw`) */
} st_DND_ASK_STATE;

static st_DND_ASK_STATE g_dnd_ask = { 0 };


/**
 * @brief Přesun s Quick Diskem, který čeká na odpověď v dotazu (dnd_plan.h).
 *
 * Aktivní nejvýš jeden a nikdy zároveň s g_dnd_ask.pending
 * (dnd_handle_drop() ani dnd_import_files() během čekání nový přenos
 * nezačnou). Vlastní data plánu uvolní provedení nebo zrušení.
 */
static st_DND_PLAN g_dnd_plan = { 0 };


/**
 * @brief Nepřeložený důvod chyby operace Quick Disku (msgid), nebo NULL.
 *
 * Operace modelu mzdsk_qd vracejí en_MZDSK_QD_RES, iterace importu a drag and
 * drop počítají s en_MZDSK_RES (dnd_qd_put(), dnd_qd_put_entry(),
 * dnd_get_to_mzf()); konkrétní důvod (např. málo místa) se drží tady pro
 * chybový modál. Zapisuje se jen, když je NULL (první chyba). Import ho nuluje
 * jednou na začátku (dnd_import_files(); během čekajícího dotazu jiný import
 * nezačne), drag and drop před každou položkou (dnd_run_iteration()) a důvod
 * první chyby si uloží zvlášť (st_DND_ASK_STATE::first_reason).
 */
static const char *g_dnd_qd_reason = NULL;


/**
 * @brief Jména souborů, které do cíle zapsala právě běžící dávka (bug 2026-12-16-004).
 *
 * Dávka je jeden drop (dnd_handle_drop()) nebo jeden Put (dnd_import_files())
 * včetně pokračování po dotazu. Overwrite smí nahradit jen soubor, který
 * v cíli byl před dávkou: kdyby přepsal soubor téže dávky (dvě jména zdroje
 * dají v cíli stejné jméno), přenos by o něj přišel a přesun by ho smazal i ve
 * zdroji. Kolidující soubor dávky se proto místo přepisu ukládá jako ~N.
 *
 * Invarianty: `keys` má `cap` položek, platných je prvních `count`; mimo
 * dávku (`active` false) je `keys` NULL a nic se neeviduje.
 * Vlastnictví: `keys` alokuje dnd_batch_note(), uvolňuje dnd_batch_end().
 * Jen hlavní vlákno.
 */
typedef struct st_DND_BATCH {
    bool active;            /**< dávka běží nebo čeká na odpověď v dotazu */
    bool incomplete;        /**< některé jméno se nepodařilo zaznamenat; Overwrite se pak do konce dávky nepoužije */
    st_DND_NAME_KEY *keys;  /**< jména zapsaná dávkou */
    int count;              /**< počet jmen */
    int cap;                /**< velikost `keys` v položkách */
} st_DND_BATCH;

/** @brief Evidence běžící dávky. */
static st_DND_BATCH g_dnd_batch = { 0 };


/**
 * @brief Ukončí dávku a uvolní evidenci jmen (opakované volání je bezpečné).
 */
static void dnd_batch_end ( void )
{
    free ( g_dnd_batch.keys );
    memset ( &g_dnd_batch, 0, sizeof ( g_dnd_batch ) );
}


/**
 * @brief Zahájí novou dávku s prázdnou evidencí (případná předchozí se ukončí).
 */
static void dnd_batch_begin ( void )
{
    dnd_batch_end ();
    g_dnd_batch.active = true;
}


/**
 * @brief Zaznamená jméno zapsané běžící dávkou; mimo dávku nic nedělá.
 *
 * @param key Normalizované jméno, nebo NULL (nepodařilo se zjistit).
 * @post Při @p key NULL nebo selhání alokace je evidence `incomplete`.
 */
static void dnd_batch_note ( const st_DND_NAME_KEY *key )
{
    if ( !g_dnd_batch.active ) return;
    if ( key && g_dnd_batch.count == g_dnd_batch.cap ) {
        const int cap = g_dnd_batch.cap ? g_dnd_batch.cap * 2 : 32;
        st_DND_NAME_KEY *keys = (st_DND_NAME_KEY *) realloc ( g_dnd_batch.keys, sizeof ( *keys ) * (size_t) cap );
        if ( keys ) {
            g_dnd_batch.keys = keys;
            g_dnd_batch.cap = cap;
        } else {
            key = NULL;
        }
    }
    if ( !key ) {
        g_dnd_batch.incomplete = true;
        return;
    }
    g_dnd_batch.keys[g_dnd_batch.count++] = *key;
}


/**
 * @brief Zjistí, zda soubor toho jména zapsala běžící dávka.
 *
 * @param key Normalizované jméno, nebo NULL (nepodařilo se zjistit).
 * @return true = soubor je z dávky, nebo to nejde vyloučit (@p key NULL,
 *         neúplná evidence); mimo dávku vždy false.
 */
static bool dnd_batch_has ( const st_DND_NAME_KEY *key )
{
    if ( !g_dnd_batch.active ) return false;
    if ( !key || g_dnd_batch.incomplete ) return true;
    for ( int i = 0; i < g_dnd_batch.count; i++ ) {
        if ( memcmp ( &g_dnd_batch.keys[i], key, sizeof ( *key ) ) == 0 ) return true;
    }
    return false;
}


bool dnd_session_is_qd ( const st_MZDISK_SESSION *s )
{
    return s && s->media == MZDISK_MEDIA_QD && s->qd != NULL;
}


bool dnd_import_target_ok ( const st_MZDISK_SESSION *s )
{
    return s && ( s->has_disk || dnd_session_is_qd ( s ) );
}


void dnd_qd_name_key ( const uint8_t *name, st_DND_NAME_KEY *key )
{
    memset ( key, 0, sizeof ( *key ) );
    for ( int i = 0; i < MZF_FILE_NAME_LENGTH && name[i] != MZDSK_QD_NAME_TERMINATOR; i++ ) key->name[i] = name[i];
}


/**
 * @brief Zaznamená soubor, který dávka právě zapsala na Quick Disk (přidala nebo nahradila).
 * @param dst   Session s Quick Diskem.
 * @param index Pořadí souboru od 0.
 */
static void dnd_qd_batch_note ( const st_MZDISK_SESSION *dst, uint32_t index )
{
    if ( index >= dst->qd->dir.n_entries ) {
        dnd_batch_note ( NULL );
        return;
    }
    st_DND_NAME_KEY key;
    dnd_qd_name_key ( dst->qd->dir.entries[index].hdr.fname, &key );
    dnd_batch_note ( &key );
}


/**
 * @brief Zapíše MZF do Quick Disku session a převede výsledek na en_MZDSK_RES.
 *
 * Jméno z hlavičky MZF (panel_qd_put_mzf_file(), převod QD_CONV_PLAIN).
 * Kolize jména je MZDSK_RES_FILE_EXISTS (řeší ji dotaz nebo režim jako u
 * ostatních FS); jiná chyba je MZDSK_RES_DSK_ERROR a její důvod se uloží
 * do g_dnd_qd_reason (jen první).
 *
 * @param dst         Session s Quick Diskem.
 * @param mzf_path    Dočasný MZF.
 * @param auto_rename true = při kolizi první volné "jméno~N" (Auto rename).
 * @return MZDSK_RES_OK, MZDSK_RES_FILE_EXISTS nebo MZDSK_RES_DSK_ERROR.
 * @post Při chybě je dokument beze změny (operace modelu mzdsk_qd); po
 *       úspěchu je jméno souboru v evidenci běžící dávky.
 */
static en_MZDSK_RES dnd_qd_put ( st_MZDISK_SESSION *dst, const char *mzf_path, bool auto_rename )
{
    const en_MZDSK_QD_RES q = panel_qd_put_mzf_file ( dst->qd, mzf_path, auto_rename, NULL, 0 );
    if ( q == MZDSK_QD_OK ) {
        dnd_qd_batch_note ( dst, dst->qd->dir.n_entries - 1 );
        return MZDSK_RES_OK;
    }
    if ( q == MZDSK_QD_ERR_EXISTS && !auto_rename ) return MZDSK_RES_FILE_EXISTS;
    if ( !g_dnd_qd_reason ) g_dnd_qd_reason = panel_qd_res_reason ( q, dst->qd->lib_err );
    return MZDSK_RES_DSK_ERROR;
}


/**
 * @brief Zjistí, zda jsou zdroj i cíl Quick Disky (přenos celé hlavičky, ne přes MZF).
 * @param src Zdrojová session, nebo NULL.
 * @param dst Cílová session, nebo NULL.
 * @return true pro dvojici QD a QD.
 */
static bool dnd_qd_pair ( const st_MZDISK_SESSION *src, const st_MZDISK_SESSION *dst )
{
    return dnd_session_is_qd ( src ) && dnd_session_is_qd ( dst );
}


/**
 * @brief Zkopíruje soubor z Quick Disku na Quick Disk s celou hlavičkou (QD na QD).
 *
 * Hlavičku (všech 64 B včetně bajtů 12h a 13h a celých 38 B komentáře) a tělo
 * čte mzdsk_qd_get_entry() ze zdroje, zapisuje mzdsk_qd_put_entry() za
 * poslední soubor cíle. S @p auto_rename se jméno nahradí prvním volným
 * "jméno~N" (mzdsk_qd_name_auto_rename()), ostatní bajty hlavičky zůstanou.
 *
 * @param src         Zdrojová session s Quick Diskem.
 * @param idx         Pořadí souboru ve zdroji od 0.
 * @param dst         Cílová session s Quick Diskem (čistý obraz).
 * @param auto_rename false = kolize jména je MZDSK_RES_FILE_EXISTS; true = Auto rename.
 * @return MZDSK_RES_OK; MZDSK_RES_FILE_EXISTS (kolize bez @p auto_rename);
 *         MZDSK_RES_INVALID_PARAM (index mimo výpis zdroje); jinak
 *         MZDSK_RES_DSK_ERROR s důvodem v g_dnd_qd_reason (první chyba).
 * @post Zdroj se nemění (const operace); při chybě je cíl beze změny (operace modelu),
 *       po úspěchu je jméno souboru v evidenci běžící dávky.
 */
static en_MZDSK_RES dnd_qd_put_entry ( const st_MZDISK_SESSION *src, int idx, st_MZDISK_SESSION *dst,
                                       bool auto_rename )
{
    if ( idx < 0 || !src->qd->dir_ok || (uint32_t) idx >= src->qd->dir.n_entries ) return MZDSK_RES_INVALID_PARAM;
    st_QD_FILE_HEADER hdr;
    uint8_t *body = NULL;
    uint32_t len = 0;
    en_MZDSK_QD_RES q = mzdsk_qd_get_entry ( src->qd, (uint32_t) idx, &hdr, &body, &len );
    if ( q != MZDSK_QD_OK ) {
        if ( !g_dnd_qd_reason ) g_dnd_qd_reason = panel_qd_res_reason ( q, src->qd->lib_err );
        return MZDSK_RES_DSK_ERROR;
    }
    if ( auto_rename ) {
        uint8_t name[MZDSK_QD_NAME_SIZE];
        q = mzdsk_qd_name_auto_rename ( dst->qd, hdr.fname, name );
        if ( q == MZDSK_QD_OK ) memcpy ( hdr.fname, name, sizeof ( hdr.fname ) );
    }
    if ( q == MZDSK_QD_OK ) q = mzdsk_qd_put_entry ( dst->qd, &hdr, body, len );
    free ( body );
    if ( q == MZDSK_QD_OK ) {
        dnd_qd_batch_note ( dst, dst->qd->dir.n_entries - 1 );
        return MZDSK_RES_OK;
    }
    if ( q == MZDSK_QD_ERR_EXISTS && !auto_rename ) return MZDSK_RES_FILE_EXISTS;
    if ( !g_dnd_qd_reason ) g_dnd_qd_reason = panel_qd_res_reason ( q, dst->qd->lib_err );
    return MZDSK_RES_DSK_ERROR;
}


st_MZDISK_SESSION *dnd_session_by_id ( uint64_t id )
{
    return g_dnd_mgr ? mzdisk_session_get_by_id ( g_dnd_mgr, id ) : NULL;
}


void dnd_qd_reason_reset ( void )
{
    g_dnd_qd_reason = NULL;
}


const char *dnd_qd_reason ( void )
{
    return g_dnd_qd_reason;
}


/**
 * @brief Zjistí, zda přesun s Quick Diskem čeká na daný dotaz.
 * @param q Druh dotazu.
 * @return true = plán je aktivní a čeká právě na @p q.
 */
static bool dnd_plan_waits ( en_DND_PLAN_QUESTION q )
{
    return g_dnd_plan.active && dnd_plan_next_question ( &g_dnd_plan ) == q;
}


/**
 * @brief Pokračuje v přesunu s Quick Diskem: čeká na další dotaz, nebo plán provede.
 * @param err_msg      Buffer pro anglickou hlášku, smí být NULL.
 * @param err_msg_size Velikost @p err_msg.
 * @return MZDSK_RES_OK i při odloženém dotazu, jinak výsledek dnd_plan_execute().
 */
static en_MZDSK_RES dnd_plan_continue ( char *err_msg, size_t err_msg_size )
{
    if ( dnd_plan_next_question ( &g_dnd_plan ) != DND_PLAN_Q_NONE ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "Awaiting user choice" );
        return MZDSK_RES_OK;
    }
    return dnd_plan_execute ( &g_dnd_plan, err_msg, err_msg_size );
}


/**
 * @brief Předá plánu odpověď a pokračuje; chyba provedení jde navíc na stderr jako u ostatních přenosů.
 * @param answer    Odpověď.
 * @param apply_all Platí i pro další kolize.
 */
static void dnd_plan_reply ( en_DND_PLAN_ANSWER answer, bool apply_all )
{
    if ( !dnd_plan_answer ( &g_dnd_plan, answer, apply_all ) ) return;
    char err[256] = { 0 };
    if ( dnd_plan_continue ( err, sizeof ( err ) ) != MZDSK_RES_OK ) fprintf ( stderr, "DnD failed: %s\n", err );
}


bool dnd_has_pending_ask ( void )
{
    return g_dnd_ask.pending || g_dnd_plan.active;
}


const char* dnd_get_ask_conflict_name ( void )
{
    if ( dnd_plan_waits ( DND_PLAN_Q_CONFLICT ) ) return g_dnd_plan.items[g_dnd_plan.next].conflict_name;
    return g_dnd_ask.pending ? g_dnd_ask.conflict_name : "";
}


bool dnd_get_ask_can_overwrite ( void )
{
    if ( dnd_plan_waits ( DND_PLAN_Q_CONFLICT ) ) return dnd_plan_can_replace ( &g_dnd_plan );
    return !g_dnd_ask.pending || g_dnd_ask.can_overwrite;
}


int dnd_get_ask_remaining_count ( void )
{
    if ( dnd_plan_waits ( DND_PLAN_Q_CONFLICT ) ) return g_dnd_plan.count - g_dnd_plan.next;
    if ( !g_dnd_ask.pending ) return 0;
    /* Zbývající = zbytek payloadu (u importu položek) od next_k (včetně current). */
    if ( g_dnd_ask.import ) return g_dnd_ask.item_count - g_dnd_ask.next_k;
    return g_dnd_ask.payload.count - g_dnd_ask.next_k;
}


/**
 * @brief Id cíle plánu, který čeká na daný dotaz; zaniklý cíl plán zruší.
 * @param q Druh dotazu.
 * @return Id cílové session, nebo 0.
 */
static uint64_t dnd_plan_target_id ( en_DND_PLAN_QUESTION q )
{
    if ( !g_dnd_plan.active ) return 0;
    /* cíl zanikl (zavřené okno): modál by nikdo nekreslil */
    if ( g_dnd_mgr && !mzdisk_session_get_by_id ( g_dnd_mgr, g_dnd_plan.dst_id ) ) {
        dnd_plan_cancel ( &g_dnd_plan );
        return 0;
    }
    return dnd_plan_waits ( q ) ? g_dnd_plan.dst_id : 0;
}


uint64_t dnd_get_loss_target_session_id ( void )
{
    return dnd_plan_target_id ( DND_PLAN_Q_LOSS );
}


const struct st_DND_PLAN *dnd_get_loss_plan ( void )
{
    return dnd_plan_waits ( DND_PLAN_Q_LOSS ) ? &g_dnd_plan : NULL;
}


void dnd_user_chose_loss ( bool move )
{
    if ( !dnd_plan_waits ( DND_PLAN_Q_LOSS ) ) return;
    dnd_plan_reply ( move ? DND_PLAN_ANS_MOVE : DND_PLAN_ANS_COPY, false );
}


uint64_t dnd_get_ask_target_session_id ( void )
{
    if ( g_dnd_plan.active ) return dnd_plan_target_id ( DND_PLAN_Q_CONFLICT );
    if ( !g_dnd_ask.pending ) return 0;
    /* cíl zanikl (zavřené okno): modál by nikdo nekreslil, dotaz zrušit i s dočasným MZF */
    if ( g_dnd_mgr && !mzdisk_session_get_by_id ( g_dnd_mgr, g_dnd_ask.dst_session_id ) ) {
        dnd_cancel_ask ();
        return 0;
    }
    return g_dnd_ask.dst_session_id;
}


void dnd_init ( st_MZDISK_SESSION_MANAGER *mgr )
{
    g_dnd_mgr = mgr;
    dnd_batch_end ();
    dnd_plan_cancel ( &g_dnd_plan );
}


void dnd_fill_payload ( st_DND_FILE_PAYLOAD *payload,
                        uint64_t session_id,
                        en_MZDSK_FS_TYPE fs_type,
                        int clicked_index,
                        const bool *selected,
                        int file_count )
{
    if ( !payload ) return;
    payload->source_session_id = session_id;
    payload->fs_type = fs_type;
    payload->source_qd = false;
    payload->source_revision = 0;
    payload->count = 0;

    /* Pokud je startovní řádek mezi vybranými, přenášíme celou selekci. */
    bool in_selection = ( selected && clicked_index >= 0 &&
                          clicked_index < file_count && selected[clicked_index] );

    if ( in_selection ) {
        for ( int i = 0; i < file_count && payload->count < DND_MAX_FILES; i++ ) {
            if ( selected[i] ) {
                payload->file_indices[payload->count++] = i;
            }
        }
    } else if ( clicked_index >= 0 ) {
        payload->file_indices[0] = clicked_index;
        payload->count = 1;
    }
}


void dnd_fill_payload_qd ( st_DND_FILE_PAYLOAD *payload, uint64_t session_id, uint32_t revision,
                           int clicked_index, const bool *selected, int file_count )
{
    if ( !payload ) return;
    dnd_fill_payload ( payload, session_id, MZDSK_FS_UNKNOWN, clicked_index, selected, file_count );
    payload->source_qd = true;
    payload->source_revision = revision;
}


/* Forward declaration - implementace v dragdrop.c po dnd_delete_conflict. */
static en_MZDSK_RES dnd_run_iteration (
    st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst,
    const st_DND_FILE_PAYLOAD *payload,
    uint64_t dst_session_id, bool is_move,
    int dup_mode,
    int target_cpm_user,
    int start_k, int ok_count_in, int fail_count_in,
    en_MZDSK_RES first_err_in, const char *first_reason_in,
    char *err_msg, size_t err_msg_size );


/**
 * @brief Zjistí, zda zdroj pořád odpovídá payloadu (médium, u Quick Disku i revize).
 *
 * Payload z diskety (`source_qd` false) platí jen pro session bez Quick Disku,
 * payload z Quick Disku jen pro session s Quick Diskem se stejnou revizí
 * dokumentu jako při zahájení tahu.
 *
 * @param payload Payload tahu.
 * @param src     Zdrojová session (nesmí být NULL).
 * @return true = indexy v payloadu pořád ukazují na tytéž soubory.
 */
static bool dnd_source_matches ( const st_DND_FILE_PAYLOAD *payload, const st_MZDISK_SESSION *src )
{
    const bool src_qd = dnd_session_is_qd ( src );
    if ( payload->source_qd != src_qd ) return false;
    return !src_qd || src->qd->revision == payload->source_revision;
}


en_MZDSK_RES dnd_refuse_drop ( st_MZDISK_SESSION *dst, const char *reason_msgid,
                               char *err_msg, size_t err_msg_size )
{
    if ( err_msg ) snprintf ( err_msg, err_msg_size, "%s", reason_msgid );
    mzdisk_dlg_error_set_reason ( &dst->error_dialog, N_ ( "Drag and drop failed" ), NULL, reason_msgid, NULL );
    return MZDSK_RES_INVALID_PARAM;
}


en_MZDSK_RES dnd_handle_drop (
    const st_DND_FILE_PAYLOAD *payload,
    uint64_t dst_session_id,
    bool is_move,
    int dup_mode,
    int target_cpm_user,
    char *err_msg, size_t err_msg_size )
{
    if ( err_msg && err_msg_size > 0 ) err_msg[0] = '\0';

    if ( !g_dnd_mgr || !payload || dst_session_id == 0 ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "DnD not initialized or invalid drop" );
        return MZDSK_RES_INVALID_PARAM;
    }

    st_MZDISK_SESSION *src = mzdisk_session_get_by_id ( g_dnd_mgr, payload->source_session_id );
    if ( !src ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                  "Source session is no longer available" );
        return MZDSK_RES_INVALID_PARAM;
    }

    st_MZDISK_SESSION *dst = mzdisk_session_get_by_id ( g_dnd_mgr, dst_session_id );
    if ( !dst ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                  "Target session is no longer available" );
        return MZDSK_RES_INVALID_PARAM;
    }

    /* Session s běžící úlohou (defragmentace) disk nepůjčí ani nepřijme:
       disk patří pracovnímu vláknu. Odmítnutí před iterací, bez modálu.
       Text je sdílená konstanta bubliny zaneprázdnění (anglický msgid,
       err_msg je anglická hláška pro stderr, proto bez _()). */
    if ( mzdisk_session_is_busy ( src ) || mzdisk_session_is_busy ( dst ) ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "%s", PANEL_DIR_BUSY_ACTION_TIP );
        return MZDSK_RES_INVALID_PARAM;
    }

    /* Jiný přenos čeká na volbu v dotazu: druhý by přepsal jeho stav i evidenci dávky.
       Z GUI to nenastane (modál blokuje vstup), proto bez modálu. */
    if ( dnd_has_pending_ask () ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "Another transfer is waiting for a choice" );
        return MZDSK_RES_INVALID_PARAM;
    }

    if ( payload->count <= 0 || payload->count > DND_MAX_FILES ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                  "Invalid payload: count out of range (%d)",
                                  payload->count );
        return MZDSK_RES_INVALID_PARAM;
    }

    /* Puštění do vlastního okna (drop cíl je celá plocha tabulky, takže jde
       i omylem) se ignoruje: každý soubor by kolidoval sám se sebou a přesun
       s Overwrite by soubor nejdřív smazal jako konflikt a po zápisu znovu
       jako zdroj přesunu. Drag and drop je určený pro přenos mezi okny. */
    if ( src == dst ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                  "Drop onto the source window ignored" );
        return MZDSK_RES_OK;
    }

    /* Zdroj se od zahájení tahu změnil (jiná revize Quick Disku, jiné médium okna):
       indexy by ukazovaly na jiné soubory, proto nic nekopírovat. */
    if ( !dnd_source_matches ( payload, src ) ) {
        return dnd_refuse_drop ( dst, DND_SOURCE_CHANGED_REASON, err_msg, err_msg_size );
    }

    const bool dst_qd = dnd_session_is_qd ( dst );
    /* cíl Quick Disk s nálezy: úpravy nejdou (design QD, Bezpečnost úprav); text bubliny panelu */
    if ( dst_qd && !mzdsk_qd_doc_is_clean ( dst->qd ) ) {
        return dnd_refuse_drop ( dst, PANEL_QD_NOT_CLEAN_TIP, err_msg, err_msg_size );
    }

    /* Quick Disk: Overwrite je Replace na místě (RB2), režim se nemění */
    if ( dst_qd ) dup_mode = panel_qd_dup_mode ( dup_mode );

    /* Přesun s Quick Diskem (RB10): nejdřív celý plán s dotazy, pak jedno provedení s návratem obou oken */
    if ( is_move && ( payload->source_qd || dst_qd ) ) {
        const en_MZDSK_RES r = dnd_plan_begin ( &g_dnd_plan, payload, dst_session_id, dup_mode, target_cpm_user,
                                                err_msg, err_msg_size );
        return r == MZDSK_RES_OK ? dnd_plan_continue ( err_msg, err_msg_size ) : r;
    }

    /* Iterate. Pro ASK mode může iterace při prvním konfliktu suspendnout. */
    dnd_batch_begin ();
    return dnd_run_iteration ( src, dst, payload, dst_session_id, is_move,
                                dup_mode, target_cpm_user, 0, 0, 0, MZDSK_RES_OK, NULL,
                                err_msg, err_msg_size );
}


bool dnd_make_temp_mzf ( char *out_path, size_t path_size )
{
    return mzdisk_fs_make_temp ( "mzdisk_dnd_", ".mzf", out_path, path_size ) == 0;
}


/**
 * @brief Zjistí, zda je soubor diskety CP/M nebo MRS delší než tělo MZF.
 * @param s   Session.
 * @param idx Index souboru ve výpisu panelu (mimo rozsah = false).
 * @return true = soubor se do MZF nevejde (MZF_MAX_BODY_SIZE); Quick Disk a FSMZ vždy false.
 */
static bool dnd_source_too_long ( const st_MZDISK_SESSION *s, int idx )
{
    if ( dnd_session_is_qd ( s ) || idx < 0 ) return false;
    if ( s->detect_result.type == MZDSK_FS_CPM ) {
        return idx < s->cpm_data.file_count && s->cpm_data.files[idx].size > MZF_MAX_BODY_SIZE;
    }
    if ( s->detect_result.type == MZDSK_FS_MRS ) {
        return idx < s->mrs_data.file_count && s->mrs_data.files[idx].size_bytes > MZF_MAX_BODY_SIZE;
    }
    return false;
}


/**
 * @brief Připraví surový přenos souboru, který se nevejde do MZF, mezi CP/M a MRS.
 *
 * Platí jen, když je zdroj i cíl CP/M nebo MRS (ne Quick Disk) a soubor zdroje
 * je delší než MZF_MAX_BODY_SIZE (dnd_source_too_long()). Pak se data zdroje
 * zapíšou surově do nového dočasného souboru a @p it popíše surovou položku
 * importu (DND_IMPORT_RAW_NAMED), kterou zapisují put_item(), dnd_overwrite()
 * a put_file_renamed() stejně jako Put z počítače:
 *   - jméno a přípona ze zdroje (MRS bez výplně, nejvýš 8 a 3 znaky),
 *   - MRS zdroj: adresy fstrt a fexec souboru,
 *   - CP/M zdroj: atributy R/O, SYS a ARC (`cpm_attrs`, použijí se jen v cíli
 *     CP/M) a adresy 0100h jako u exportu CP/M do MZF (panel_cpm_mzf_export_init()).
 * Cílový CP/M user se do položky nedává, volající ho předá zvlášť
 * (dnd_resolve_cpm_user()).
 *
 * @param src Zdrojová session.
 * @param idx Index souboru ve výpisu zdroje.
 * @param dst Cílová session.
 * @param[out] it  Surová položka; `path` je dočasný soubor s daty (při true a OK).
 * @param[out] res Výsledek přípravy při návratu true: MZDSK_RES_OK, nebo chyba
 *                 dočasného souboru či čtení zdroje (dočasný soubor je pak smazaný).
 * @return true = soubor jde surově (výsledek v @p res); false = obvyklá cesta přes MZF,
 *         @p it a @p res beze změny.
 * @post Při true a MZDSK_RES_OK musí volající soubor `it->path` smazat.
 */
static bool dnd_raw_prepare ( st_MZDISK_SESSION *src, int idx, const st_MZDISK_SESSION *dst,
                              st_DND_IMPORT_ITEM *it, en_MZDSK_RES *res )
{
    if ( dnd_session_is_qd ( dst ) || !dnd_source_too_long ( src, idx ) ) return false;
    if ( dst->detect_result.type != MZDSK_FS_CPM && dst->detect_result.type != MZDSK_FS_MRS ) return false;
    memset ( it, 0, sizeof ( *it ) );
    it->kind = DND_IMPORT_RAW_NAMED;
    if ( mzdisk_fs_make_temp ( "mzdisk_dnd_", ".bin", it->path, sizeof ( it->path ) ) != 0 ) {
        it->path[0] = '\0';
        *res = MZDSK_RES_DSK_ERROR;
        return true;
    }
    if ( src->detect_result.type == MZDSK_FS_CPM ) {
        const st_MZDSK_CPM_FILE_INFO_EX *f = &src->cpm_data.files[idx];
        snprintf ( it->name, sizeof ( it->name ), "%.8s", f->filename );
        snprintf ( it->ext, sizeof ( it->ext ), "%.3s", f->extension );
        it->fstrt = 0x0100;
        it->fexec = 0x0100;
        it->cpm_attrs = (uint8_t) ( ( f->read_only ? MZDSK_CPM_ATTR_READ_ONLY : 0 )
                                    | ( f->system ? MZDSK_CPM_ATTR_SYSTEM : 0 )
                                    | ( f->archived ? MZDSK_CPM_ATTR_ARCHIVED : 0 ) );
        *res = panel_cpm_get_file ( &src->disc, &src->cpm_data.dpb, f, it->path );
    } else {
        const st_PANEL_MRS_FILE *f = &src->mrs_data.files[idx];
        snprintf ( it->name, sizeof ( it->name ), "%.8s", f->name );
        snprintf ( it->ext, sizeof ( it->ext ), "%.3s", f->ext );
        it->fstrt = f->start_addr;
        it->fexec = f->exec_addr;
        *res = panel_mrs_get_file ( &src->detect_result.mrs_config, f, it->path );
    }
    if ( *res != MZDSK_RES_OK ) {
        remove ( it->path );
        it->path[0] = '\0';
    }
    return true;
}


en_MZDSK_RES dnd_get_to_mzf ( st_MZDISK_SESSION *s, int idx, const char *path )
{
    if ( dnd_session_is_qd ( s ) ) {
        if ( idx < 0 || !s->qd->dir_ok || (uint32_t) idx >= s->qd->dir.n_entries ) return MZDSK_RES_INVALID_PARAM;
        const en_MZDSK_QD_RES q = panel_qd_get_file ( s->qd, (uint32_t) idx, path );
        if ( q == MZDSK_QD_OK ) return MZDSK_RES_OK;
        if ( !g_dnd_qd_reason ) g_dnd_qd_reason = panel_qd_res_reason ( q, s->qd->lib_err );
        return MZDSK_RES_DSK_ERROR;
    }
    switch ( s->detect_result.type ) {
        case MZDSK_FS_FSMZ:
            if ( idx < 0 || idx >= (int) s->fsmz_data.file_count ) return MZDSK_RES_INVALID_PARAM;
            return panel_fsmz_get_file ( &s->disc, &s->fsmz_data.files[idx], path );
        case MZDSK_FS_CPM:
            if ( idx < 0 || idx >= s->cpm_data.file_count ) return MZDSK_RES_INVALID_PARAM;
            if ( dnd_source_too_long ( s, idx ) ) {
                if ( !g_dnd_qd_reason ) g_dnd_qd_reason = DND_TOO_LONG_REASON;
                return MZDSK_RES_INVALID_PARAM;
            }
            return panel_cpm_get_file_mzf ( &s->disc, &s->cpm_data.dpb,
                                             &s->cpm_data.files[idx], path );
        case MZDSK_FS_MRS:
            if ( idx < 0 || idx >= s->mrs_data.file_count ) return MZDSK_RES_INVALID_PARAM;
            if ( dnd_source_too_long ( s, idx ) ) {
                if ( !g_dnd_qd_reason ) g_dnd_qd_reason = DND_TOO_LONG_REASON;
                return MZDSK_RES_INVALID_PARAM;
            }
            return panel_mrs_get_file_mzf ( &s->detect_result.mrs_config,
                                             &s->mrs_data.files[idx], path );
        default:
            break;
    }
    return MZDSK_RES_INVALID_PARAM;
}


en_MZDSK_RES dnd_put_mzf ( st_MZDISK_SESSION *s, const char *path,
                           uint8_t cpm_user )
{
    if ( dnd_session_is_qd ( s ) ) return dnd_qd_put ( s, path, false );
    en_MZDSK_RES r = MZDSK_RES_INVALID_PARAM;
    switch ( s->detect_result.type ) {
        case MZDSK_FS_FSMZ:
            r = panel_fsmz_put_file ( &s->disc, path );
            break;
        case MZDSK_FS_CPM:
            r = panel_cpm_put_file_mzf ( &s->disc, &s->cpm_data.dpb, path, cpm_user );
            break;
        case MZDSK_FS_MRS:
            r = panel_mrs_put_file_mzf ( &s->detect_result.mrs_config, path );
            break;
        default:
            break;
    }
    if ( r == MZDSK_RES_OK ) {
        st_DND_NAME_KEY key;
        dnd_batch_note ( dnd_item_name_key ( s, NULL, path, cpm_user, &key ) ? &key : NULL );
    }
    return r;
}


uint8_t dnd_resolve_cpm_user ( int target_cpm_user,
                               st_MZDISK_SESSION *src, int src_index )
{
    if ( target_cpm_user >= 0 && target_cpm_user <= 15 ) {
        return (uint8_t) target_cpm_user;
    }
    /* -1 = auto: pokud zdroj je CP/M, zachovej source user; jinak 0. */
    if ( src != NULL && src->detect_result.type == MZDSK_FS_CPM
         && src_index >= 0 && src_index < src->cpm_data.file_count ) {
        return src->cpm_data.files[src_index].user;
    }
    return 0;
}


en_MZDSK_RES dnd_delete_file ( st_MZDISK_SESSION *s, int idx )
{
    if ( dnd_session_is_qd ( s ) ) return MZDSK_RES_INVALID_PARAM;
    switch ( s->detect_result.type ) {
        case MZDSK_FS_FSMZ:
            if ( idx < 0 || idx >= (int) s->fsmz_data.file_count ) return MZDSK_RES_INVALID_PARAM;
            return panel_fsmz_delete_file ( &s->disc, &s->fsmz_data.files[idx] );
        case MZDSK_FS_CPM:
            if ( idx < 0 || idx >= s->cpm_data.file_count ) return MZDSK_RES_INVALID_PARAM;
            return panel_cpm_delete_file ( &s->disc, &s->cpm_data.dpb,
                                            &s->cpm_data.files[idx] );
        case MZDSK_FS_MRS:
            if ( idx < 0 || idx >= s->mrs_data.file_count ) return MZDSK_RES_INVALID_PARAM;
            return panel_mrs_delete_file ( &s->detect_result.mrs_config,
                                            &s->mrs_data.files[idx] );
        default:
            break;
    }
    return MZDSK_RES_INVALID_PARAM;
}


bool dnd_mzf_name_suffix ( st_MZF_HEADER *hdr, int suffix_n )
{
    /* Najdi délku platného jména (do prvního 0x0d nebo konce). */
    uint8_t *fname = MZF_UINT8_FNAME ( hdr->fname );
    int valid_len = MZF_FILE_NAME_LENGTH;
    for ( int i = 0; i < MZF_FILE_NAME_LENGTH; i++ ) {
        if ( fname[i] == MZF_FNAME_TERMINATOR ) {
            valid_len = i;
            break;
        }
    }

    /* Vytvoř suffix "~N" v Sharp MZ ASCII (vlnovka EU 0x94 + číslice). */
    char suf[8];
    int suf_len = snprintf ( suf, sizeof ( suf ), "~%d", suffix_n );
    if ( suf_len < 1 || suf_len >= (int) sizeof ( suf ) ) return false;
    suf[0] = (char) sharpmz_cnv_to ( (uint8_t) '~' );

    /* Spočítej novou délku - pokud přeteče, ořež původní jméno. */
    int new_valid = valid_len + suf_len;
    if ( new_valid > MZF_FILE_NAME_LENGTH ) {
        valid_len = MZF_FILE_NAME_LENGTH - suf_len;
        if ( valid_len < 0 ) return false;
        new_valid = MZF_FILE_NAME_LENGTH;
    }

    /* Přepiš jméno - vyplň paddingem 0x0d až do konce. */
    uint8_t new_fname[MZF_FILE_NAME_LENGTH];
    memcpy ( new_fname, fname, valid_len );
    memcpy ( new_fname + valid_len, suf, suf_len );
    for ( int i = new_valid; i < MZF_FILE_NAME_LENGTH; i++ ) {
        new_fname[i] = MZF_FNAME_TERMINATOR;
    }
    memcpy ( fname, new_fname, MZF_FILE_NAME_LENGTH );
    return true;
}


bool dnd_mzf_read_header ( const char *mzf_path, st_MZF_HEADER *out )
{
    FILE *f = fopen ( mzf_path, "rb" );
    if ( !f ) return false;
    bool ok = ( fread ( out, sizeof ( *out ), 1, f ) == 1 );
    fclose ( f );
    return ok;
}


bool dnd_mzf_write_header ( const char *mzf_path, const st_MZF_HEADER *hdr )
{
    FILE *f = fopen ( mzf_path, "r+b" );
    if ( !f ) return false;
    fseek ( f, 0, SEEK_SET );
    bool ok = ( fwrite ( hdr, sizeof ( *hdr ), 1, f ) == 1 );
    if ( fclose ( f ) != 0 ) ok = false;
    return ok;
}


/**
 * @brief Převede pole MRS jména doplněné mezerami na řetězec bez koncových mezer.
 *
 * @param field     Pole jména nebo přípony z panel_mrs_mzf_name83() (bez bajtu 0).
 * @param len       Délka pole (8 nebo 3).
 * @param[out] out  Výstup, nejméně @p len + 1 bajtů.
 */
static void mrs_field_to_str ( const uint8_t *field, int len, char *out )
{
    int last = -1;
    for ( int i = 0; i < len; i++ ) {
        out[i] = (char) field[i];
        if ( field[i] != 0x20 ) last = i;
    }
    out[last + 1] = '\0';
}


en_MZDSK_RES dnd_target_name83 ( const st_MZDISK_SESSION *dst, const char *mzf_path,
                                 st_DND_NAME83 *out )
{
    memset ( out, 0, sizeof ( *out ) );

    if ( dst->detect_result.type == MZDSK_FS_MRS ) {
        st_MZF_HEADER hdr;
        if ( !dnd_mzf_read_header ( mzf_path, &hdr ) ) return MZDSK_RES_DSK_ERROR;
        uint8_t fname[8], ext[3];
        panel_mrs_mzf_name83 ( &hdr, fname, ext );
        mrs_field_to_str ( fname, 8, out->name );
        mrs_field_to_str ( ext, 3, out->ext );
        return MZDSK_RES_OK;
    }

    if ( dst->detect_result.type != MZDSK_FS_CPM ) return MZDSK_RES_INVALID_PARAM;

    /* mzdsk_cpm_mzf_decode() ověřuje i velikost těla, proto celý soubor */
    FILE *fp = fopen ( mzf_path, "rb" );
    if ( !fp ) return MZDSK_RES_DSK_ERROR;
    fseek ( fp, 0, SEEK_END );
    long file_size = ftell ( fp );
    fseek ( fp, 0, SEEK_SET );
    if ( file_size < 128 ) { fclose ( fp ); return MZDSK_RES_FORMAT_ERROR; }
    uint8_t *mzf_data = (uint8_t *) malloc ( (size_t) file_size );
    if ( !mzf_data ) { fclose ( fp ); return MZDSK_RES_UNKNOWN_ERROR; }
    size_t rc = fread ( mzf_data, 1, (size_t) file_size, fp );
    fclose ( fp );
    if ( (long) rc != file_size ) { free ( mzf_data ); return MZDSK_RES_DSK_ERROR; }

    uint8_t attrs = 0;
    uint8_t *body = NULL;
    uint32_t body_size = 0;
    en_MZDSK_RES r = mzdsk_cpm_mzf_decode ( mzf_data, (uint32_t) file_size,
                                             out->name, out->ext, &attrs,
                                             NULL, &body, &body_size );
    free ( mzf_data );
    free ( body );
    return r;
}


bool dnd_name83_suffix ( const char *name, int suffix_n, char *out, size_t out_size )
{
    if ( !name || !out || out_size < 9 || suffix_n < 1 || suffix_n > DND_RENAME_MAX ) {
        return false;
    }
    char suf[4];
    int suf_len = snprintf ( suf, sizeof ( suf ), "~%d", suffix_n );
    if ( suf_len < 2 || suf_len >= (int) sizeof ( suf ) ) return false;

    size_t keep = strlen ( name );
    if ( keep > (size_t) ( 8 - suf_len ) ) keep = (size_t) ( 8 - suf_len );
    while ( keep > 0 && name[keep - 1] == ' ' ) keep--;

    memcpy ( out, name, keep );
    memcpy ( out + keep, suf, (size_t) suf_len + 1 );
    return true;
}


/**
 * @brief Jméno 8.3 souboru v cílovém CP/M nebo MRS: zadané položkou importu, jinak z MZF.
 *
 * @param dst      Cílová session (CP/M nebo MRS).
 * @param imp      Položka importu z počítače, nebo NULL (drag and drop).
 * @param mzf_path Cesta k dočasnému MZF (nepoužije se u položky se zadaným jménem).
 * @param[out] out Jméno a přípona bez výplně.
 * @return MZDSK_RES_OK; jinak chyba dnd_target_name83().
 */
static en_MZDSK_RES item_name83 ( const st_MZDISK_SESSION *dst, const st_DND_IMPORT_ITEM *imp,
                                  const char *mzf_path, st_DND_NAME83 *out )
{
    if ( imp && imp->kind != DND_IMPORT_MZF ) {
        memset ( out, 0, sizeof ( *out ) );
        snprintf ( out->name, sizeof ( out->name ), "%s", imp->name );
        snprintf ( out->ext, sizeof ( out->ext ), "%s", imp->ext );
        return MZDSK_RES_OK;
    }
    return dnd_target_name83 ( dst, mzf_path, out );
}


/**
 * @brief Pole jména MRS (8 bajtů s výplní) souboru, který by zápis položky odmítl.
 *
 * @param imp      Položka importu, nebo NULL (drag and drop).
 * @param mzf_path Dočasný MZF (jméno z hlavičky přes panel_mrs_mzf_name83()).
 * @param[out] fname Pole jména MRS.
 * @return false, když nejde přečíst hlavičku MZF.
 */
static bool item_mrs_fname ( const st_DND_IMPORT_ITEM *imp, const char *mzf_path, uint8_t fname[8] )
{
    uint8_t ext[3];
    if ( imp && imp->kind != DND_IMPORT_MZF ) {
        panel_mrs_pad_name83 ( imp->name, imp->ext, fname, ext );
        return true;
    }
    st_MZF_HEADER hdr;
    if ( !dnd_mzf_read_header ( mzf_path, &hdr ) ) return false;
    panel_mrs_mzf_name83 ( &hdr, fname, ext );
    return true;
}


void dnd_name83_key ( en_MZDSK_FS_TYPE type, const char *name, const char *ext, uint8_t cpm_user,
                      st_DND_NAME_KEY *key )
{
    memset ( key, 0, sizeof ( *key ) );
    uint8_t fname[8], fext[3];
    panel_mrs_pad_name83 ( name, ext, fname, fext );
    memcpy ( key->name, fname, sizeof ( fname ) );
    if ( type != MZDSK_FS_CPM ) return;
    memcpy ( key->name + sizeof ( fname ), fext, sizeof ( fext ) );
    for ( size_t i = 0; i < sizeof ( fname ) + sizeof ( fext ); i++ ) {
        key->name[i] = (uint8_t) toupper ( key->name[i] );
    }
    key->user = cpm_user;
}


bool dnd_item_name_key ( const st_MZDISK_SESSION *dst, const st_DND_IMPORT_ITEM *imp, const char *mzf_path,
                         uint8_t cpm_user, st_DND_NAME_KEY *key )
{
    memset ( key, 0, sizeof ( *key ) );
    if ( dnd_session_is_qd ( dst ) ) {
        st_MZF_HEADER hdr;
        if ( !dnd_mzf_read_header ( mzf_path, &hdr ) ) return false;
        dnd_qd_name_key ( MZF_UINT8_FNAME ( hdr.fname ), key );
        return true;
    }
    if ( dst->detect_result.type == MZDSK_FS_FSMZ ) {
        st_MZF_HEADER hdr;
        if ( !dnd_mzf_read_header ( mzf_path, &hdr ) ) return false;
        const uint8_t *fname = MZF_UINT8_FNAME ( hdr.fname );
        for ( int i = 0; i < MZF_FILE_NAME_LENGTH && fname[i] >= 0x20; i++ ) key->name[i] = fname[i];
        return true;
    }
    if ( dst->detect_result.type == MZDSK_FS_CPM ) {
        st_DND_NAME83 n;
        if ( item_name83 ( dst, imp, mzf_path, &n ) != MZDSK_RES_OK ) return false;
        dnd_name83_key ( MZDSK_FS_CPM, n.name, n.ext, cpm_user, key );
        return true;
    }
    if ( dst->detect_result.type == MZDSK_FS_MRS ) return item_mrs_fname ( imp, mzf_path, key->name );
    return false;
}


en_MZDSK_RES dnd_put_item_as ( st_MZDISK_SESSION *dst, const st_DND_IMPORT_ITEM *imp, const char *mzf_path,
                               uint8_t cpm_user, const char *name, const char *ext )
{
    const bool raw = ( imp && imp->kind == DND_IMPORT_RAW_NAMED );
    en_MZDSK_RES r = MZDSK_RES_INVALID_PARAM;
    if ( dst->detect_result.type == MZDSK_FS_CPM ) {
        r = raw ? panel_cpm_put_file ( &dst->disc, &dst->cpm_data.dpb, imp->path, name, ext, cpm_user )
                : panel_cpm_put_file_mzf_ex ( &dst->disc, &dst->cpm_data.dpb, mzf_path, name, ext, cpm_user );
        if ( r == MZDSK_RES_OK && raw && imp->cpm_attrs != 0 ) {
            /* atributy souboru CP/M přeneseného surově (drag and drop bez MZF, dnd_raw_prepare()) */
            r = mzdsk_cpm_set_attributes ( &dst->disc, &dst->cpm_data.dpb, name, ext, cpm_user, imp->cpm_attrs );
        }
    } else if ( dst->detect_result.type == MZDSK_FS_MRS ) {
        r = raw ? panel_mrs_put_file ( &dst->detect_result.mrs_config, imp->path, name, ext, imp->fstrt, imp->fexec )
                : panel_mrs_put_file_mzf_ex ( &dst->detect_result.mrs_config, mzf_path, name, ext );
    }
    if ( r == MZDSK_RES_OK ) {
        st_DND_NAME_KEY key;
        dnd_name83_key ( dst->detect_result.type, name, ext, cpm_user, &key );
        dnd_batch_note ( &key );
    }
    return r;
}


/**
 * @brief První pokus o zápis položky: MZF se jménem z hlavičky, jinak pod zadaným jménem.
 *
 * @param dst      Cílová session.
 * @param imp      Položka importu, nebo NULL (drag and drop: dnd_put_mzf()).
 * @param mzf_path Dočasný MZF (u surové položky se nepoužije).
 * @param cpm_user Cílový CP/M user (0-15).
 * @return Výsledek zápisu, MZDSK_RES_FILE_EXISTS při konfliktu jmen.
 */
static en_MZDSK_RES put_item ( st_MZDISK_SESSION *dst, const st_DND_IMPORT_ITEM *imp, const char *mzf_path,
                               uint8_t cpm_user )
{
    /* Quick Disk: dnd_put_mzf() volá dnd_qd_put() (položky importu do QD jsou jen MZF) */
    if ( !imp || imp->kind == DND_IMPORT_MZF || dnd_session_is_qd ( dst ) ) {
        return dnd_put_mzf ( dst, mzf_path, cpm_user );
    }
    return dnd_put_item_as ( dst, imp, mzf_path, cpm_user, imp->name, imp->ext );
}


en_MZDSK_RES dnd_delete_conflict ( st_MZDISK_SESSION *dst, const char *mzf_path,
                                   uint8_t cpm_user, const st_DND_IMPORT_ITEM *imp )
{
    if ( dst->detect_result.type == MZDSK_FS_FSMZ ) {
        st_MZF_HEADER hdr;
        if ( !dnd_mzf_read_header ( mzf_path, &hdr ) ) return MZDSK_RES_DSK_ERROR;
        uint8_t mz_fname[FSMZ_FNAME_LENGTH];
        /* FSMZ jméno má stejný formát jako MZF fname (Sharp MZ ASCII +
         * 0x0d terminátor). Délky se mohou lišit - kopírujeme min. */
        size_t copy_len = ( FSMZ_FNAME_LENGTH < MZF_FILE_NAME_LENGTH )
                          ? FSMZ_FNAME_LENGTH : MZF_FILE_NAME_LENGTH;
        memcpy ( mz_fname, MZF_UINT8_FNAME ( hdr.fname ), copy_len );
        if ( FSMZ_FNAME_LENGTH > copy_len ) {
            memset ( mz_fname + copy_len, 0x0d, FSMZ_FNAME_LENGTH - copy_len );
        }
        /* force=1: přemazat i uzamčené soubory (OVERWRITE semantics). */
        return fsmz_unlink_file ( &dst->disc, mz_fname, FSMZ_MAX_DIR_ITEMS, 1 );
    }

    if ( dst->detect_result.type == MZDSK_FS_CPM ) {
        st_DND_NAME83 n;
        en_MZDSK_RES r = item_name83 ( dst, imp, mzf_path, &n );
        if ( r != MZDSK_RES_OK ) return r;
        /* stejný user jako následný zápis (put_item()), jinak by se
           v jiném user než 0 nic nesmazalo */
        return mzdsk_cpm_delete_file ( &dst->disc, &dst->cpm_data.dpb,
                                        n.name, n.ext, cpm_user );
    }

    if ( dst->detect_result.type == MZDSK_FS_MRS ) {
        uint8_t fname[8];
        if ( !item_mrs_fname ( imp, mzf_path, fname ) ) return MZDSK_RES_DSK_ERROR;

        /* MRS hlídá jedinečnost jen podle jména (fsmrs_write_file()), proto se
           konflikt hledá bez přípony: HELLO.TXT přepíše i HELLO.BIN */
        st_FSMRS_DIR_ITEM *item = fsmrs_search_file ( &dst->detect_result.mrs_config,
                                                        fname, NULL );
        if ( !item ) return MZDSK_RES_FILE_NOT_FOUND;
        return fsmrs_delete_file ( &dst->detect_result.mrs_config, item );
    }

    return MZDSK_RES_FILE_EXISTS;
}


en_MZDSK_RES dnd_backup_take ( const st_MZDISK_SESSION *dst, st_DND_BACKUP *b )
{
    memset ( b, 0, sizeof ( *b ) );
    const st_HANDLER *h = dst->disc.handler;
    if ( !h || h->type != HANDLER_TYPE_MEMORY || !h->spec.memspec.ptr || h->spec.memspec.size == 0 ) {
        return MZDSK_RES_INVALID_PARAM;
    }
    b->image = (uint8_t *) malloc ( h->spec.memspec.size );
    if ( !b->image ) return MZDSK_RES_UNKNOWN_ERROR;
    memcpy ( b->image, h->spec.memspec.ptr, h->spec.memspec.size );
    b->size = h->spec.memspec.size;
    if ( dst->detect_result.type == MZDSK_FS_MRS ) {
        b->mrs = dst->detect_result.mrs_config;
        b->has_mrs = true;
    }
    return MZDSK_RES_OK;
}


bool dnd_backup_restore ( st_MZDISK_SESSION *dst, const st_DND_BACKUP *b )
{
    st_HANDLER *h = dst->disc.handler;
    if ( !b->image || !h || h->type != HANDLER_TYPE_MEMORY || !h->spec.memspec.ptr ||
         h->spec.memspec.size != b->size ) {
        return false;
    }
    memcpy ( h->spec.memspec.ptr, b->image, b->size );
    if ( b->has_mrs ) dst->detect_result.mrs_config = b->mrs;
    return true;
}


void dnd_backup_free ( st_DND_BACKUP *b )
{
    free ( b->image );
    b->image = NULL;
    b->size = 0;
}


/**
 * @brief Overwrite s návratem: smaže v cíli kolidující soubor a zapíše nový;
 *        když zápis nebo smazání selže, vrátí cíl do původního stavu.
 *
 * Postup: záloha cíle (dnd_backup_take()), dnd_delete_conflict(),
 * put_item() (drag and drop: dnd_put_mzf()). Při jakémkoli neúspěchu se obraz i stav MRS vrátí
 * ze zálohy, takže starý soubor zůstane a po nevejdoucím se novém souboru
 * nezbude zkrácený zbytek (bug 2026-12-14-002).
 *
 * Soubor, který do cíle zapsala tatáž dávka (dnd_batch_has()), se nikdy
 * nepřepíše: výsledek je MZDSK_RES_FILE_EXISTS s @p put_tried false jako u FS
 * bez podpory Overwrite, volající pak položku uloží jako ~N (bug 2026-12-16-004).
 *
 * @param dst      Cílová session.
 * @param mzf_path Cesta k dočasnému MZF; u surové položky importu prázdný řetězec (nepoužije se).
 * @param cpm_user Cílový CP/M user (0-15); pro FSMZ a MRS se nepoužije.
 * @param imp      Položka importu z počítače, nebo NULL (drag and drop); zápis jde přes put_item().
 * @param[out] put_tried true = starý soubor byl smazán a proběhl pokus o zápis
 *             (výsledek je výsledek zápisu); false = k zápisu nedošlo (výsledek
 *             je chyba zálohy nebo dnd_delete_conflict(), např.
 *             MZDSK_RES_FILE_EXISTS pro FS bez podpory Overwrite a pro soubor
 *             téže dávky).
 * @return MZDSK_RES_OK = soubor přepsán; jinak chyba a cíl beze změny
 *         (pokud se obraz nepodařilo vrátit, zapíše se poznámka na stderr).
 *
 * @pre @p dst má načtený disk v paměti (paměťový handler session), soubor
 *      @p mzf_path existuje (kromě surové položky importu, viz @p imp), @p put_tried != NULL.
 * @post Při MZDSK_RES_OK je cíl změněný (volající nastaví dirty); jinak je
 *       obsah cíle stejný jako před voláním.
 */
static en_MZDSK_RES dnd_overwrite_guarded ( st_MZDISK_SESSION *dst, const char *mzf_path,
                                             uint8_t cpm_user, const st_DND_IMPORT_ITEM *imp, bool *put_tried )
{
    *put_tried = false;
    if ( g_dnd_batch.active ) {
        st_DND_NAME_KEY key;
        if ( dnd_batch_has ( dnd_item_name_key ( dst, imp, mzf_path, cpm_user, &key ) ? &key : NULL ) ) {
            return MZDSK_RES_FILE_EXISTS;
        }
    }
    st_DND_BACKUP b;
    en_MZDSK_RES r = dnd_backup_take ( dst, &b );
    if ( r != MZDSK_RES_OK ) return r;

    r = dnd_delete_conflict ( dst, mzf_path, cpm_user, imp );
    if ( r == MZDSK_RES_OK ) {
        *put_tried = true;
        r = put_item ( dst, imp, mzf_path, cpm_user );
    }
    if ( r != MZDSK_RES_OK && !dnd_backup_restore ( dst, &b ) ) {
        fprintf ( stderr, "DnD overwrite: target image size changed, rollback skipped\n" );
    }
    dnd_backup_free ( &b );
    return r;
}


/**
 * @brief Najde na Quick Disku soubory se jménem z hlavičky dočasného MZF.
 * @param dst      Cílová session s Quick Diskem.
 * @param mzf_path Dočasný MZF.
 * @param[out] first Pořadí prvního takového souboru od 0 (bez shody beze změny), smí být NULL.
 * @return Počet souborů; 0 i při chybě čtení MZF.
 */
static int dnd_qd_matches ( const st_MZDISK_SESSION *dst, const char *mzf_path, uint32_t *first )
{
    st_MZF_HEADER hdr;
    if ( !dnd_mzf_read_header ( mzf_path, &hdr ) ) return 0;
    return panel_qd_name_matches ( dst->qd, MZF_UINT8_FNAME ( hdr.fname ), first );
}


/**
 * @brief Zjistí, zda se Overwrite musí zeptat: cíl Quick Disk má víc souborů kolidujícího jména (RB2).
 * @param dst      Cílová session.
 * @param mzf_path Dočasný MZF.
 * @return true jen pro Quick Disk s aspoň dvěma soubory toho jména; jiný cíl vždy false.
 */
static bool dnd_overwrite_ambiguous ( const st_MZDISK_SESSION *dst, const char *mzf_path )
{
    return dnd_session_is_qd ( dst ) && dnd_qd_matches ( dst, mzf_path, NULL ) > 1;
}


/**
 * @brief Overwrite na Quick Disku: nahradí jediný soubor kolidujícího jména na jeho místě (RB2).
 *
 * Quick Disk na Quick Disk nahradí celou hlavičku a tělo (mzdsk_qd_get_entry()
 * a mzdsk_qd_replace_entry()), ostatní zdroje jdou přes MZF
 * (panel_qd_replace_mzf()). Jméno, pořadí ani počet souborů se nemění.
 * Soubor, který zapsala tatáž dávka, se nikdy nepřepíše (bug 2026-12-16-004).
 *
 * @param src      Zdrojová session, nebo NULL (import z počítače).
 * @param src_idx  Index souboru ve zdroji; u importu se nepoužije.
 * @param dst      Cílová session s Quick Diskem.
 * @param mzf_path Dočasný MZF.
 * @param[out] put_tried true = proběhl pokus o nahrazení; false = nejde o jediný
 *                 soubor toho jména, nebo ho zapsala tatáž dávka.
 * @return MZDSK_RES_OK; MZDSK_RES_FILE_EXISTS (@p put_tried false, volající
 *         uloží jako ~N); MZDSK_RES_DSK_ERROR s důvodem v g_dnd_qd_reason.
 * @post Při chybě je cíl beze změny (operace modelu); po úspěchu je jméno v evidenci dávky.
 */
static en_MZDSK_RES dnd_qd_replace ( const st_MZDISK_SESSION *src, int src_idx, st_MZDISK_SESSION *dst,
                                     const char *mzf_path, bool *put_tried )
{
    *put_tried = false;
    st_DND_NAME_KEY key;
    if ( dnd_batch_has ( dnd_item_name_key ( dst, NULL, mzf_path, 0, &key ) ? &key : NULL ) ) return MZDSK_RES_FILE_EXISTS;
    uint32_t index = 0;
    if ( dnd_qd_matches ( dst, mzf_path, &index ) != 1 ) return MZDSK_RES_FILE_EXISTS;

    *put_tried = true;
    en_MZDSK_QD_RES q;
    en_QD_ERROR lib_err;
    if ( dnd_qd_pair ( src, dst ) ) {
        st_QD_FILE_HEADER hdr;
        uint8_t *body = NULL;
        uint32_t len = 0;
        q = mzdsk_qd_get_entry ( src->qd, (uint32_t) src_idx, &hdr, &body, &len );
        lib_err = src->qd->lib_err;
        if ( q == MZDSK_QD_OK ) {
            q = mzdsk_qd_replace_entry ( dst->qd, index, &hdr, body, len );
            lib_err = dst->qd->lib_err;
        }
        free ( body );
    } else {
        q = panel_qd_replace_mzf ( dst->qd, index, mzf_path );
        lib_err = dst->qd->lib_err;
    }
    if ( q == MZDSK_QD_OK ) {
        dnd_qd_batch_note ( dst, index );
        return MZDSK_RES_OK;
    }
    if ( !g_dnd_qd_reason ) g_dnd_qd_reason = panel_qd_res_reason ( q, lib_err );
    return MZDSK_RES_DSK_ERROR;
}


/**
 * @brief Overwrite podle cíle: Quick Disk dnd_qd_replace(), disketa dnd_overwrite_guarded().
 *
 * @param src      Zdrojová session, nebo NULL (import z počítače).
 * @param src_idx  Index souboru ve zdroji (jen Quick Disk na Quick Disk).
 * @param dst      Cílová session.
 * @param mzf_path Dočasný MZF (u surové položky importu prázdný).
 * @param cpm_user Cílový CP/M user (0-15); jen pro cíl CP/M.
 * @param imp      Položka importu, nebo NULL (drag and drop).
 * @param[out] put_tried Viz obě funkce.
 * @return MZDSK_RES_OK = soubor přepsán; jinak chyba a cíl beze změny.
 */
static en_MZDSK_RES dnd_overwrite ( const st_MZDISK_SESSION *src, int src_idx, st_MZDISK_SESSION *dst,
                                    const char *mzf_path, uint8_t cpm_user, const st_DND_IMPORT_ITEM *imp,
                                    bool *put_tried )
{
    if ( dnd_session_is_qd ( dst ) ) return dnd_qd_replace ( src, src_idx, dst, mzf_path, put_tried );
    return dnd_overwrite_guarded ( dst, mzf_path, cpm_user, imp, put_tried );
}


/**
 * @brief Zapíše MZF do cíle pod prvním volným jménem s příponou ~1 až ~99 (Rename).
 *
 * - CP/M a MRS: jméno z dnd_target_name83(), "~N" se vloží před příponu
 *   souboru a jméno se zkrátí na 8 znaků (dnd_name83_suffix(): "HELLO.TXT"
 *   -> "HELLO~1.TXT", "LONGNAME.COM" -> "LONGNA~1.COM"). Zápis jde přes
 *   panel_cpm_put_file_mzf_ex() / panel_mrs_put_file_mzf_ex() s přepsaným
 *   jménem; atributy CP/M se vezmou z MZF. Úprava jména v MZF hlavičce by
 *   tu nepomohla: import CP/M čte u ftype 0x22 jen bajty 0-7 a 9-11 a MRS
 *   zkracuje příponu na 3 znaky, takže "~N" za příponou zmizí.
 * - FSMZ: "~N" za jméno v MZF hlavičce (dnd_mzf_name_suffix()), jméno
 *   FSMZ je přímo jméno z hlavičky. Hlavička MZF se před každým pokusem obnoví.
 *
 * U položky importu se zadaným jménem se ~N vkládá do tohoto jména a surová
 * položka se zapíše ze souboru v počítači (dnd_put_item_as()).
 *
 * @param dst      Cílová session.
 * @param mzf_path Cesta k dočasnému MZF (u FSMZ se mění jeho hlavička).
 * @param cpm_user Cílový CP/M user (0-15); pro FSMZ a MRS se nepoužije.
 * @param imp      Položka importu z počítače, nebo NULL (drag and drop).
 * @return MZDSK_RES_OK po zápisu; MZDSK_RES_FILE_EXISTS, když jsou obsazená
 *         všechna jména ~1 až ~DND_RENAME_MAX; jinak chyba čtení nebo zápisu.
 */
static en_MZDSK_RES put_file_renamed ( st_MZDISK_SESSION *dst, const char *mzf_path,
                                         uint8_t cpm_user, const st_DND_IMPORT_ITEM *imp )
{
    if ( dnd_session_is_qd ( dst ) ) return dnd_qd_put ( dst, mzf_path, true );
    en_MZDSK_RES r = MZDSK_RES_FILE_EXISTS;
    const en_MZDSK_FS_TYPE type = dst->detect_result.type;

    if ( type == MZDSK_FS_CPM || type == MZDSK_FS_MRS ) {
        st_DND_NAME83 base;
        r = item_name83 ( dst, imp, mzf_path, &base );
        if ( r != MZDSK_RES_OK ) return r;
        for ( int n = 1; n <= DND_RENAME_MAX; n++ ) {
            char cand[9];
            if ( !dnd_name83_suffix ( base.name, n, cand, sizeof ( cand ) ) ) {
                return MZDSK_RES_INVALID_PARAM;
            }
            r = dnd_put_item_as ( dst, imp, mzf_path, cpm_user, cand, base.ext );
            if ( r != MZDSK_RES_FILE_EXISTS ) return r;
        }
        return r;
    }

    st_MZF_HEADER orig_hdr;
    if ( !dnd_mzf_read_header ( mzf_path, &orig_hdr ) ) return MZDSK_RES_DSK_ERROR;
    for ( int n = 1; n <= DND_RENAME_MAX; n++ ) {
        /* přejmenování vychází z původní hlavičky, ne z předchozího pokusu */
        st_MZF_HEADER hdr = orig_hdr;
        if ( !dnd_mzf_name_suffix ( &hdr, n ) ) return MZDSK_RES_DSK_ERROR;
        if ( !dnd_mzf_write_header ( mzf_path, &hdr ) ) return MZDSK_RES_DSK_ERROR;
        r = dnd_put_mzf ( dst, mzf_path, cpm_user );
        if ( r != MZDSK_RES_FILE_EXISTS ) return r;
    }
    return r;
}


/**
 * @brief První pokus o zápis přetahovaného souboru do cíle (bez řešení kolize).
 *
 * Quick Disk na Quick Disk: celá hlavička ze zdroje (dnd_qd_put_entry());
 * ostatní dvojice: dočasný MZF přes dnd_put_mzf().
 *
 * @param src      Zdrojová session.
 * @param src_idx  Index souboru ve zdroji.
 * @param dst      Cílová session.
 * @param mzf_path Dočasný MZF se souborem zdroje (u QD na QD jen pro jméno v dotazu).
 * @param cpm_user Cílový CP/M user (0-15); jen pro cíl CP/M.
 * @return Výsledek zápisu, MZDSK_RES_FILE_EXISTS při konfliktu jmen.
 */
static en_MZDSK_RES dnd_put_first ( st_MZDISK_SESSION *src, int src_idx, st_MZDISK_SESSION *dst,
                                    const char *mzf_path, uint8_t cpm_user )
{
    if ( dnd_qd_pair ( src, dst ) ) return dnd_qd_put_entry ( src, src_idx, dst, false );
    return dnd_put_mzf ( dst, mzf_path, cpm_user );
}


/**
 * @brief Zápis přetahovaného souboru pod volným jménem (Rename, u Quick Disku Auto rename).
 *
 * Quick Disk na Quick Disk: dnd_qd_put_entry() s Auto rename ("jméno~N");
 * ostatní dvojice put_file_renamed() (cíl Quick Disk tam jde přes dnd_qd_put()).
 *
 * @param src      Zdrojová session.
 * @param src_idx  Index souboru ve zdroji.
 * @param dst      Cílová session.
 * @param mzf_path Dočasný MZF se souborem zdroje (u FSMZ se mění jeho hlavička).
 * @param cpm_user Cílový CP/M user (0-15); jen pro cíl CP/M.
 * @return MZDSK_RES_OK po zápisu; jinak chyba (viz put_file_renamed(), dnd_qd_put_entry()).
 */
static en_MZDSK_RES dnd_put_renamed ( st_MZDISK_SESSION *src, int src_idx, st_MZDISK_SESSION *dst,
                                      const char *mzf_path, uint8_t cpm_user )
{
    if ( dnd_qd_pair ( src, dst ) ) return dnd_qd_put_entry ( src, src_idx, dst, true );
    return put_file_renamed ( dst, mzf_path, cpm_user, NULL );
}


/**
 * @brief Získá UTF-8 reprezentaci jména z MZF hlavičky na disku.
 *
 * Čte prvních 128 bajtů z mzf_path a extrahuje `fname` (Sharp MZ ASCII),
 * konvertuje každý znak přes sharpmz_to_utf8 (SHARPMZ_CHARSET_EU) pro
 * správné zobrazení malých písmen a akcentovaných znaků v UI dialogech.
 *
 * Bez konverze by malá písmena (které mají v Sharp MZ ASCII hodnoty
 * nad 0x7E) byly filtrovány jako non-printable a zobrazené jako '?'.
 *
 * @param mzf_path Cesta k MZF souboru.
 * @param[out] out Buffer pro výslednou UTF-8 hlášku (1 MZ znak = až 4 B UTF-8).
 * @param out_size Velikost bufferu (doporučeně ≥ 128 B).
 * @return true při úspěchu.
 */
static bool extract_mzf_ascii_name ( const char *mzf_path, char *out, size_t out_size )
{
    if ( !mzf_path || !out || out_size == 0 ) return false;
    st_MZF_HEADER hdr;
    if ( !dnd_mzf_read_header ( mzf_path, &hdr ) ) {
        snprintf ( out, out_size, "?" );
        return false;
    }
    int len = mzf_tools_get_fname_length ( &hdr );
    if ( len > MZF_FILE_NAME_LENGTH ) len = MZF_FILE_NAME_LENGTH;
    const uint8_t *fname = MZF_UINT8_FNAME ( hdr.fname );

    size_t pos = 0;
    out[0] = '\0';
    for ( int i = 0; i < len; i++ ) {
        const char *utf = sharpmz_to_utf8 ( fname[i], SHARPMZ_CHARSET_EU );
        if ( !utf ) continue;
        size_t ulen = strlen ( utf );
        if ( pos + ulen + 1 >= out_size ) break;
        memcpy ( out + pos, utf, ulen );
        pos += ulen;
    }
    out[pos] = '\0';
    return true;
}


/**
 * @brief Jméno konfliktního souboru v cíli Quick Disk, jak ho ukazuje tabulka Directory QD.
 *
 * Jméno z MZF hlavičky (do 0Dh, nejvýš MZDSK_QD_NAME_MAX znaků) je přesně
 * jméno, se kterým Put na Quick Disk koliduje (panel_qd_put_mzf_file()).
 * Převádí ho mzdsk_qd_name_to_utf8() v sadě, kterou naposledy použil panel
 * (`dst->qd_dir.name_jp`), takže dotaz ukáže totéž co tabulka.
 *
 * @param dst      Cílová session s Quick Diskem.
 * @param mzf_path Cesta k dočasnému MZF.
 * @param[out] out Výstup v UTF-8 ("?" při chybě čtení hlavičky).
 * @param out_size Velikost @p out (> 0).
 */
static void dnd_qd_conflict_name ( const st_MZDISK_SESSION *dst, const char *mzf_path, char *out, size_t out_size )
{
    st_MZF_HEADER hdr;
    if ( !mzf_path || !dnd_mzf_read_header ( mzf_path, &hdr ) ) {
        snprintf ( out, out_size, "?" );
        return;
    }
    uint8_t name[MZDSK_QD_NAME_SIZE];
    memset ( name, MZDSK_QD_NAME_TERMINATOR, sizeof ( name ) );
    const uint8_t *fname = MZF_UINT8_FNAME ( hdr.fname );
    for ( int i = 0; i < MZDSK_QD_NAME_MAX && fname[i] != MZDSK_QD_NAME_TERMINATOR; i++ ) name[i] = fname[i];
    mzdsk_qd_name_to_utf8 ( name, dst->qd_dir.name_jp, out, out_size );
}


void dnd_conflict_name ( st_MZDISK_SESSION *dst, const char *mzf_path, const st_DND_IMPORT_ITEM *imp,
                         char *out, size_t out_size )
{
    if ( dnd_session_is_qd ( dst ) ) {
        dnd_qd_conflict_name ( dst, mzf_path, out, out_size );
        return;
    }
    st_DND_NAME83 n;
    if ( ( dst->detect_result.type == MZDSK_FS_CPM || dst->detect_result.type == MZDSK_FS_MRS )
         && item_name83 ( dst, imp, mzf_path, &n ) == MZDSK_RES_OK ) {
        if ( dst->detect_result.type == MZDSK_FS_MRS ) {
            uint8_t fname[8];
            if ( item_mrs_fname ( imp, mzf_path, fname ) ) {
                const st_FSMRS_DIR_ITEM *item =
                    fsmrs_search_file ( &dst->detect_result.mrs_config, fname, NULL );
                if ( item ) mrs_field_to_str ( item->ext, 3, n.ext );
            }
        }
        char shown[sizeof ( n.name ) + sizeof ( n.ext )];
        size_t j = 0;
        for ( size_t i = 0; n.name[i] != '\0'; i++ ) {
            const unsigned char c = (unsigned char) n.name[i];
            shown[j++] = ( c >= 0x20 && c <= 0x7E ) ? (char) c : '?';
        }
        if ( n.ext[0] != '\0' ) {
            shown[j++] = '.';
            for ( size_t i = 0; n.ext[i] != '\0'; i++ ) {
                const unsigned char c = (unsigned char) n.ext[i];
                shown[j++] = ( c >= 0x20 && c <= 0x7E ) ? (char) c : '?';
            }
        }
        shown[j] = '\0';
        snprintf ( out, out_size, "%s", shown );
        return;
    }
    extract_mzf_ascii_name ( mzf_path, out, out_size );
}


/**
 * @brief Provede get + put + (volitelně) delete src pro jeden item.
 *
 * Bez dup_mode logiky - čistě get/put. Při FILE_EXISTS vrátí chybu.
 * Volající rozhodne o dalším postupu (rename/overwrite/skip/ask).
 *
 * @param keep_temp_on_conflict true = při FILE_EXISTS ponechat temp
 *        soubor na disku (pro retry) a vrátit cestu v out_temp.
 * @param[out] out_temp Buffer pro temp cestu (min 512 B). Naplněno
 *        pokud FILE_EXISTS a keep_temp_on_conflict.
 * @param[out] out_conflict Buffer pro jméno konfliktního souboru
 *        (ASCII reprezentace). Naplněno při FILE_EXISTS.
 * @param[out] out_raw Surová položka, když soubor jde bez MZF (dnd_raw_prepare());
 *        `*out_is_raw` pak true a `out_temp` jsou její surová data.
 * @param[out] out_is_raw true = soubor jde surově bez MZF.
 */
static en_MZDSK_RES dnd_try_raw_transfer (
    st_MZDISK_SESSION *src, int src_index,
    st_MZDISK_SESSION *dst,
    bool keep_temp_on_conflict,
    int target_cpm_user,
    char *out_temp, size_t out_temp_size,
    char *out_conflict, size_t out_conflict_size,
    st_DND_IMPORT_ITEM *out_raw, bool *out_is_raw,
    char *err_msg, size_t err_msg_size )
{
    *out_is_raw = false;
    en_MZDSK_RES pr = MZDSK_RES_OK;
    if ( dnd_raw_prepare ( src, src_index, dst, out_raw, &pr ) ) {
        if ( pr != MZDSK_RES_OK ) {
            if ( err_msg ) snprintf ( err_msg, err_msg_size, "Get failed: %s", mzdsk_get_error ( pr ) );
            return pr;
        }
        *out_is_raw = true;
        uint8_t user = dnd_resolve_cpm_user ( target_cpm_user, src, src_index );
        en_MZDSK_RES r = put_item ( dst, out_raw, out_raw->path, user );
        if ( r == MZDSK_RES_FILE_EXISTS && keep_temp_on_conflict ) {
            if ( out_temp && out_temp_size > 0 ) snprintf ( out_temp, out_temp_size, "%s", out_raw->path );
            if ( out_conflict && out_conflict_size > 0 ) {
                dnd_conflict_name ( dst, out_raw->path, out_raw, out_conflict, out_conflict_size );
            }
            return r;
        }
        remove ( out_raw->path );
        return r;
    }
    char tmp_path[512];
    if ( !dnd_make_temp_mzf ( tmp_path, sizeof ( tmp_path ) ) ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "Failed to create temp file" );
        return MZDSK_RES_DSK_ERROR;
    }
    en_MZDSK_RES r = dnd_get_to_mzf ( src, src_index, tmp_path );
    if ( r != MZDSK_RES_OK ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "Get failed: %s",
                                  mzdsk_get_error ( r ) );
        remove ( tmp_path );
        return r;
    }
    uint8_t resolved_user = dnd_resolve_cpm_user ( target_cpm_user, src, src_index );
    r = dnd_put_first ( src, src_index, dst, tmp_path, resolved_user );
    if ( r == MZDSK_RES_FILE_EXISTS && keep_temp_on_conflict ) {
        if ( out_temp && out_temp_size > 0 ) {
            strncpy ( out_temp, tmp_path, out_temp_size - 1 );
            out_temp[out_temp_size - 1] = '\0';
        }
        if ( out_conflict && out_conflict_size > 0 ) {
            dnd_conflict_name ( dst, tmp_path, NULL, out_conflict, out_conflict_size );
        }
        /* Temp zachován - volající si ho odstraní po resume. */
        return r;
    }
    remove ( tmp_path );
    return r;
}


en_MZDSK_RES dnd_transfer_file (
    st_MZDISK_SESSION *src, int src_index,
    st_MZDISK_SESSION *dst,
    bool is_move,
    int dup_mode,
    int target_cpm_user,
    char *err_msg, size_t err_msg_size )
{
    if ( err_msg && err_msg_size > 0 ) err_msg[0] = '\0';

    if ( !src || !dst || !src->is_open || !dst->is_open ||
         !dnd_import_target_ok ( src ) || !dnd_import_target_ok ( dst ) ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                  "Source or target session is not available" );
        return MZDSK_RES_INVALID_PARAM;
    }
    /* přesun s Quick Diskem jde plánem (dnd_plan.h), tady je vždy kopie */
    if ( dnd_session_is_qd ( src ) || dnd_session_is_qd ( dst ) ) is_move = false;

    /* Soubor delší než MZF mezi CP/M a MRS: surová data místo MZF (dnd_raw_prepare()),
       dál stejné cesty jako surová položka importu. */
    st_DND_IMPORT_ITEM raw;
    const st_DND_IMPORT_ITEM *imp = NULL;
    char tmp_path[512];
    en_MZDSK_RES r = MZDSK_RES_OK;
    if ( dnd_raw_prepare ( src, src_index, dst, &raw, &r ) ) {
        if ( r == MZDSK_RES_OK ) {
            imp = &raw;
            snprintf ( tmp_path, sizeof ( tmp_path ), "%s", raw.path );
        }
    } else if ( !dnd_make_temp_mzf ( tmp_path, sizeof ( tmp_path ) ) ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                  "Failed to create temporary file" );
        return MZDSK_RES_DSK_ERROR;
    } else {
        /* Get ze zdroje do temp MZF */
        r = dnd_get_to_mzf ( src, src_index, tmp_path );
        if ( r != MZDSK_RES_OK ) remove ( tmp_path );
    }
    if ( r != MZDSK_RES_OK ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                  "Get from source failed: %s",
                                  mzdsk_get_error ( r ) );
        return r;
    }

    uint8_t resolved_user = dnd_resolve_cpm_user ( target_cpm_user, src, src_index );

    /* Put z temp MZF do cíle. Při FILE_EXISTS aplikuj dup_mode politiku. */
    r = imp ? put_item ( dst, imp, tmp_path, resolved_user )
            : dnd_put_first ( src, src_index, dst, tmp_path, resolved_user );
    if ( r == MZDSK_RES_FILE_EXISTS ) {
        if ( dup_mode == MZDSK_EXPORT_DUP_SKIP ) {
            /* Skip: neuloží se, ale není to chyba - vrátíme OK s msg. */
            if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                      "Skipped: target already has the file" );
            remove ( tmp_path );
            return MZDSK_RES_OK;
        }
        if ( dup_mode == MZDSK_EXPORT_DUP_OVERWRITE ) {
            /* Overwrite: smaž existující soubor v cíli a zapiš nový (Quick Disk:
             * nahraď na místě); při neúspěchu se cíl vrátí do původního stavu
             * (starý soubor zůstane). Když k zápisu nedošlo (FS bez podpory,
             * soubor téže dávky, Quick Disk s víc soubory toho jména,
             * nenalezený soubor, chyba zálohy nebo mazání) nebo zápis stále hlásí FILE_EXISTS,
             * padá na RENAME níže. */
            bool put_tried = false;
            en_MZDSK_RES over = dnd_overwrite ( src, src_index, dst, tmp_path, resolved_user, imp, &put_tried );
            if ( over == MZDSK_RES_OK ) {
                r = MZDSK_RES_OK;
            } else if ( put_tried && over != MZDSK_RES_FILE_EXISTS ) {
                if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                          "Overwrite failed, target file kept: %s",
                                          mzdsk_get_error ( over ) );
                remove ( tmp_path );
                return over;
            }
        }
    }
    if ( r == MZDSK_RES_FILE_EXISTS ) {
        /* RENAME, ASK nebo OVERWRITE fallback: první volné jméno s ~1 .. ~99 (Quick Disk "jméno~N"). */
        r = imp ? put_file_renamed ( dst, tmp_path, resolved_user, imp )
                : dnd_put_renamed ( src, src_index, dst, tmp_path, resolved_user );
        if ( r != MZDSK_RES_OK ) {
            if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                      "Put failed after rename attempts: %s",
                                      mzdsk_get_error ( r ) );
            remove ( tmp_path );
            return r;
        }
    } else if ( r != MZDSK_RES_OK ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                  "Put to target failed: %s",
                                  mzdsk_get_error ( r ) );
        remove ( tmp_path );
        return r;
    }

    /* Úspěch put - cíl je dirty, reload panelu cíle */
    dst->is_dirty = true;

    /* Move: smazat zdroj */
    if ( is_move ) {
        r = dnd_delete_file ( src, src_index );
        if ( r != MZDSK_RES_OK ) {
            if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                      "Copied OK, but delete from source failed: %s",
                                      mzdsk_get_error ( r ) );
            remove ( tmp_path );
            return r;
        }
        src->is_dirty = true;
    }

    remove ( tmp_path );
    return MZDSK_RES_OK;
}


/**
 * @brief Finalizuje drop iteraci - konec dávky (dnd_batch_end()), reload panelů, last_op a chybový modál.
 *
 * Při úspěchu všech položek nastaví last_op OK (cíl, u move i zdroj).
 * Název operace je msgid "DnD Move" nebo "DnD Copy" (N_()); u více položek
 * s počty last_op_done = @p ok_count a last_op_total = počet položek
 * payloadu (mzdisk_session_set_last_op_count(); text skládá a překládá
 * mzdisk_session_last_op_text() při kreslení).
 * Při `fail_count > 0` nastaví last_op FAILED na cíli a otevře chybový
 * modál cílové session (`dst->error_dialog`, titulek "Drag and drop
 * failed") s přeloženým textem "%d of %d files failed: <důvod>" (plurál
 * podle počtu selhaných přes ngettext()), kde
 * důvod je přeložený text první chyby (@p first_reason z operace Quick
 * Disku, jinak mzdisk_dlg_res_reason()).
 * Případná dříve otevřená chyba cíle se přepíše. Výpis jednotlivých
 * chyb na stderr zůstává u volajícího.
 *
 * @param src          Zdrojová session, nebo NULL (zanikla; přenačte se jen cíl).
 * @param dst          Cílová session. Nesmí být NULL.
 * @param payload      Payload dropu (počet položek pro hlášky).
 * @param is_move      true = přesun (reload a last_op i u zdroje).
 * @param ok_count     Počet úspěšně přenesených (i přeskočených) položek.
 * @param fail_count   Počet neúspěšných položek.
 * @param first_err    Kód první chyby; MZDSK_RES_OK při `fail_count > 0`
 *                     se v modálu zobrazí jako "Unknown error".
 * @param first_reason Nepřeložený důvod první chyby (msgid) z operace Quick Disku, nebo NULL.
 * @param err_msg      Buffer pro anglickou hlášku; doplní se jen, je-li prázdný.
 * @param err_msg_size Velikost bufferu err_msg.
 *
 * @return MZDSK_RES_OK při `fail_count == 0`, jinak `first_err`.
 */
static en_MZDSK_RES dnd_finalize_drop (
    st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst,
    const st_DND_FILE_PAYLOAD *payload,
    bool is_move, int ok_count, int fail_count,
    en_MZDSK_RES first_err, const char *first_reason, char *err_msg, size_t err_msg_size )
{
    dnd_batch_end ();
    if ( ok_count > 0 ) {
        mzdisk_session_reload_panels ( dst );
        if ( is_move && src && src != dst ) {
            mzdisk_session_reload_panels ( src );
        }
    }
    /* msgid a počty zvlášť: text "DnD Copy (2/3) - OK" skládá a překládá
       mzdisk_session_last_op_text() při kreslení (D6); jedna položka bez počtů */
    const char *action = is_move ? N_ ( "DnD Move" ) : N_ ( "DnD Copy" );
    const int done = ( payload->count == 1 ) ? -1 : ok_count;
    const int total = ( payload->count == 1 ) ? -1 : payload->count;
    if ( fail_count == 0 ) {
        mzdisk_session_set_last_op_count ( dst, LAST_OP_OK, action, -1, done, total );
        if ( is_move && src && src != dst && ok_count > 0 ) {
            mzdisk_session_set_last_op_count ( src, LAST_OP_OK, action, -1, done, total );
        }
        return MZDSK_RES_OK;
    }
    mzdisk_session_set_last_op_count ( dst, LAST_OP_FAILED, action, -1, done, total );

    /* Chybový modál cíle (DECISIONS D2): důvod se v GUI překládá. */
    en_MZDSK_RES reason_res = ( first_err != MZDSK_RES_OK ) ? first_err : MZDSK_RES_UNKNOWN_ERROR;
    char reason[MZDISK_DLG_REASON_MAX];
    snprintf ( reason, sizeof ( reason ),
               ngettext ( "%d of %d file failed: %s", "%d of %d files failed: %s", (unsigned long) fail_count ),
               fail_count, payload->count,
               first_reason ? _ ( first_reason ) : _ ( mzdisk_dlg_res_reason ( reason_res ) ) );
    mzdisk_dlg_error_set_text ( &dst->error_dialog, N_("Drag and drop failed"), NULL, reason,
                                N_("Files transferred before the error stay on the target disk.") );

    if ( err_msg && err_msg[0] == '\0' ) {
        snprintf ( err_msg, err_msg_size,
                   "%d of %d transfers failed", fail_count, payload->count );
    }
    return first_err;
}


/**
 * @brief Iterace přes payload, zpracování každého souboru s dup_mode
 * logikou. Pro ASK se při prvním konfliktu suspendne (state v g_dnd_ask),
 * pro OVERWRITE jen když má cíl Quick Disk víc souborů kolidujícího jména
 * (dnd_overwrite_ambiguous()).
 *
 * Soubory jdou v pořadí payloadu (pořadí zdroje). Před každou položkou se
 * nuluje g_dnd_qd_reason; důvod první chyby z operace Quick Disku se drží
 * v `first_reason` (do dotazu v st_DND_ASK_STATE::first_reason).
 *
 * @param src           Zdrojová session.
 * @param dst           Cílová session.
 * @param payload       Payload dropu.
 * @param dst_session_id Id cílové session (pro stav dotazu).
 * @param is_move       true = přesun (zdroj se po zápisu maže); s Quick Diskem vždy false (přesun jde plánem, dnd_plan.h).
 * @param dup_mode Initiální dup_mode. Po uživatelově volbě v ASK dialogu
 *                  se volá znovu s konkrétním mode (OVERWRITE/RENAME/SKIP).
 * @param target_cpm_user Cílový CP/M user (-1 = auto).
 * @param start_k Začínající index v payload->file_indices[] (obvykle 0,
 *                  po resume = next_k+1).
 * @param ok_count_in   Dosavadní počet úspěchů.
 * @param fail_count_in Dosavadní počet chyb.
 * @param first_err_in  Dosavadní první chyba.
 * @param first_reason_in Dosavadní důvod první chyby (msgid Quick Disku), nebo NULL.
 * @param err_msg       Buffer pro anglickou hlášku.
 * @param err_msg_size  Velikost @p err_msg.
 * @return MZDSK_RES_OK (i při odloženém dotazu), jinak první chyba (dnd_finalize_drop()).
 */
static en_MZDSK_RES dnd_run_iteration (
    st_MZDISK_SESSION *src, st_MZDISK_SESSION *dst,
    const st_DND_FILE_PAYLOAD *payload,
    uint64_t dst_session_id, bool is_move,
    int dup_mode,
    int target_cpm_user,
    int start_k, int ok_count_in, int fail_count_in,
    en_MZDSK_RES first_err_in, const char *first_reason_in,
    char *err_msg, size_t err_msg_size )
{
    int ok_count = ok_count_in;
    int fail_count = fail_count_in;
    en_MZDSK_RES first_err = first_err_in;
    const char *first_reason = first_reason_in;
    char local_err[256] = {0};

    for ( int k = start_k; k < payload->count; k++ ) {
        int idx = payload->file_indices[k];
        g_dnd_qd_reason = NULL;
        en_MZDSK_RES r;

        if ( dup_mode == MZDSK_EXPORT_DUP_ASK
             || ( dup_mode == MZDSK_EXPORT_DUP_OVERWRITE && dnd_session_is_qd ( dst ) ) ) {
            /* ASK mode (a Overwrite na Quick Disk): zkusit raw transfer, při konfliktu suspendnout. */
            char tmp_path[512] = {0};
            char conflict[128] = {0};
            st_DND_IMPORT_ITEM raw;
            bool is_raw = false;
            r = dnd_try_raw_transfer (
                src, idx, dst, true,
                target_cpm_user,
                tmp_path, sizeof ( tmp_path ),
                conflict, sizeof ( conflict ),
                &raw, &is_raw,
                local_err, sizeof ( local_err ) );

            const bool ambiguous = r == MZDSK_RES_FILE_EXISTS && dnd_overwrite_ambiguous ( dst, tmp_path );
            if ( r == MZDSK_RES_FILE_EXISTS && dup_mode == MZDSK_EXPORT_DUP_OVERWRITE && !ambiguous ) {
                /* jediný soubor toho jména: nahradí se bez dotazu (soubor téže dávky dostane ~N) */
                remove ( tmp_path );
                r = dnd_transfer_file ( src, idx, dst, is_move, dup_mode, target_cpm_user,
                                        local_err, sizeof ( local_err ) );
            } else if ( r == MZDSK_RES_FILE_EXISTS ) {
                /* Suspend: uložit state pro resume po user choice. */
                memset ( &g_dnd_ask, 0, sizeof ( g_dnd_ask ) );
                g_dnd_ask.pending = true;
                g_dnd_ask.payload = *payload;
                g_dnd_ask.dst_session_id = dst_session_id;
                g_dnd_ask.is_move = is_move;
                g_dnd_ask.next_k = k;
                g_dnd_ask.ok_count = ok_count;
                g_dnd_ask.fail_count = fail_count;
                g_dnd_ask.first_err = first_err;
                g_dnd_ask.first_reason = first_reason;
                g_dnd_ask.target_cpm_user = target_cpm_user;
                strncpy ( g_dnd_ask.pending_tmp, tmp_path,
                          sizeof ( g_dnd_ask.pending_tmp ) - 1 );
                strncpy ( g_dnd_ask.conflict_name, conflict,
                          sizeof ( g_dnd_ask.conflict_name ) - 1 );
                g_dnd_ask.pending_src_index = idx;
                g_dnd_ask.can_overwrite = !ambiguous;
                g_dnd_ask.resume_mode = dup_mode;
                g_dnd_ask.pending_is_raw = is_raw;
                if ( is_raw ) g_dnd_ask.pending_raw = raw;
                if ( err_msg ) snprintf ( err_msg, err_msg_size,
                                          "Awaiting user choice for '%s'", conflict );
                return MZDSK_RES_OK;  /* odloženo, dialog to pokračuje */
            } else if ( r == MZDSK_RES_OK ) {
                dst->is_dirty = true;
                if ( is_move ) {
                    en_MZDSK_RES dr = dnd_delete_file ( src, idx );
                    if ( dr != MZDSK_RES_OK ) r = dr;
                    else src->is_dirty = true;
                }
            }
        } else {
            /* Non-ASK: klasický transfer_file s dup_mode logikou uvnitř. */
            r = dnd_transfer_file ( src, idx, dst,
                                    is_move, dup_mode,
                                    target_cpm_user,
                                    local_err, sizeof ( local_err ) );
        }
        if ( r == MZDSK_RES_OK ) ok_count++;
        else {
            fail_count++;
            if ( first_err == MZDSK_RES_OK ) {
                first_err = r;
                first_reason = g_dnd_qd_reason;
            }
            fprintf ( stderr, "DnD item %d failed: %s\n", idx, local_err );
        }
    }

    return dnd_finalize_drop ( src, dst, payload, is_move,
                                ok_count, fail_count, first_err, first_reason,
                                err_msg, err_msg_size );
}


/* ===================================================================
 *  Import souborů z počítače (Put) s řešením konfliktů jmen
 * =================================================================== */


/**
 * @brief Připraví dočasnou kopii MZF položky importu.
 *
 * Soubor MZF se kopíruje, aby Rename (FSMZ mění jméno v hlavičce) ani chyba
 * nezměnily soubor v počítači. Surová položka dočasný soubor nepotřebuje.
 *
 * @param it        Položka importu.
 * @param[out] tmp  Cesta k dočasnému MZF; prázdná u surové položky a při chybě.
 * @param tmp_size  Velikost @p tmp.
 * @return MZDSK_RES_OK; MZDSK_RES_DSK_ERROR, když dočasný soubor nevznikl.
 *
 * @post Při MZDSK_RES_OK a neprázdném @p tmp musí volající soubor smazat.
 */
static en_MZDSK_RES import_prepare ( const st_DND_IMPORT_ITEM *it, char *tmp, size_t tmp_size )
{
    tmp[0] = '\0';
    if ( it->kind == DND_IMPORT_RAW_NAMED ) return MZDSK_RES_OK;
    if ( !dnd_make_temp_mzf ( tmp, tmp_size ) ) {
        tmp[0] = '\0';
        return MZDSK_RES_DSK_ERROR;
    }
    if ( mzdisk_fs_copy_file ( it->path, tmp ) != 0 ) {
        remove ( tmp );
        tmp[0] = '\0';
        return MZDSK_RES_DSK_ERROR;
    }
    return MZDSK_RES_OK;
}


/**
 * @brief Vyřeší konflikt jména jedné položky importu zvoleným režimem.
 *
 * Skip nic nezapíše. Overwrite smaže kolidující soubor a zapíše nový se zálohou
 * cíle (dnd_overwrite(), Quick Disk nahradí soubor na místě); jen když Overwrite pro cíl nejde nebo kolidující
 * soubor zapsala tatáž dávka (k zápisu
 * nedošlo a výsledek je MZDSK_RES_FILE_EXISTS), pokračuje se jako Rename, stejně
 * jako volba Overwrite v dotazu drag and drop (dnd_apply_ask_choice()); jiná chyba
 * zálohy, mazání nebo zápisu se vrátí a cíl zůstane beze změny. Rename a ostatní
 * režimy zapíšou pod prvním volným jménem ~1 až ~99 (put_file_renamed()).
 *
 * @param dst       Cílová session.
 * @param it        Položka importu.
 * @param tmp       Dočasný MZF položky (u surové prázdný).
 * @param mode      MZDSK_EXPORT_DUP_SKIP, _OVERWRITE nebo _RENAME.
 * @param[out] wrote true = na disk se zapisovalo (cíl je změněný).
 * @return MZDSK_RES_OK po zápisu nebo přeskočení; jinak chyba (cíl beze změny
 *         u Overwrite, u Rename podle knihovního zápisu).
 */
static en_MZDSK_RES import_resolve_conflict ( st_MZDISK_SESSION *dst, const st_DND_IMPORT_ITEM *it,
                                              const char *tmp, int mode, bool *wrote )
{
    *wrote = false;
    if ( mode == MZDSK_EXPORT_DUP_SKIP ) return MZDSK_RES_OK;
    if ( mode == MZDSK_EXPORT_DUP_OVERWRITE ) {
        bool put_tried = false;
        const en_MZDSK_RES over = dnd_overwrite ( NULL, -1, dst, tmp, it->cpm_user, it, &put_tried );
        if ( over == MZDSK_RES_OK ) {
            *wrote = true;
            return MZDSK_RES_OK;
        }
        if ( put_tried || over != MZDSK_RES_FILE_EXISTS ) return over;
    }
    const en_MZDSK_RES r = put_file_renamed ( dst, tmp, it->cpm_user, it );
    if ( r == MZDSK_RES_OK ) *wrote = true;
    return r;
}


/**
 * @brief Dokončí import: ukončí dávku (dnd_batch_end()), uvolní položky, přenačte panely, stavový řádek a chybový modál.
 *
 * Bez chyb: "Put - OK" (u více položek s počty), u zrušeného dotazu "Put cancelled
 * (ok/count) - FAILED", jen když se něco zapsalo nebo přeskočilo. S chybami: stav FAILED a chybový
 * modál "Put failed" i u zrušeného dotazu, aby se chyby dřívějších položek neztratily;
 * u jediné položky s jménem souboru v počítači a důvodem, u více s počtem selhaných
 * a poznámkou, že přenesené soubory na disku zůstanou.
 *
 * @param dst        Cílová session, nebo NULL (zanikla; jen se uvolní položky).
 * @param items      Vlastněné položky (free()).
 * @param count      Počet položek importu.
 * @param ok_count   Počet zapsaných a přeskočených položek.
 * @param fail_count Počet neúspěšných položek.
 * @param first_err  Kód první chyby.
 * @param cancelled  true = uživatel dotaz zrušil (zbylé položky se nezpracovaly).
 * @param err_msg    Buffer pro anglickou hlášku (doplní se jen prázdný), smí být NULL.
 * @param err_msg_size Velikost @p err_msg.
 * @return MZDSK_RES_OK bez chyb, jinak @p first_err (MZDSK_RES_UNKNOWN_ERROR, je-li OK).
 */
static en_MZDSK_RES dnd_import_finalize ( st_MZDISK_SESSION *dst, st_DND_IMPORT_ITEM *items, int count,
                                          int ok_count, int fail_count, en_MZDSK_RES first_err, bool cancelled,
                                          char *err_msg, size_t err_msg_size )
{
    dnd_batch_end ();
    const en_MZDSK_RES reason_res = ( first_err != MZDSK_RES_OK ) ? first_err : MZDSK_RES_UNKNOWN_ERROR;
    if ( !dst ) {
        free ( items );
        return ( fail_count == 0 ) ? MZDSK_RES_OK : reason_res;
    }
    if ( ok_count > 0 ) mzdisk_session_reload_panels ( dst );
    /* msgid "Put" a počty zvlášť, text skládá mzdisk_session_last_op_text() při kreslení (D6) */
    const char *op = cancelled ? N_ ( "Put cancelled" ) : N_ ( "Put" );
    const int done = ( count == 1 ) ? -1 : ok_count;
    const int total = ( count == 1 ) ? -1 : count;
    if ( fail_count == 0 ) {
        if ( !cancelled ) {
            mzdisk_session_set_last_op_count ( dst, LAST_OP_OK, op, -1, done, total );
        } else if ( ok_count > 0 ) {
            mzdisk_session_set_last_op_count ( dst, LAST_OP_FAILED, op, -1, done, total );
        }
        free ( items );
        return MZDSK_RES_OK;
    }
    mzdisk_session_set_last_op_count ( dst, LAST_OP_FAILED, op, -1, done, total );
    /* Quick Disk: důvod z operace modelu mzdsk_qd (g_dnd_qd_reason), ne z en_MZDSK_RES */
    const char *qd_reason = dnd_session_is_qd ( dst ) ? g_dnd_qd_reason : NULL;
    if ( count == 1 ) {
        const char *path = items[0].path;
        const char *slash = strrchr ( path, '/' );
        const char *bslash = strrchr ( path, '\\' );
        if ( bslash && ( !slash || bslash > slash ) ) slash = bslash;
        if ( qd_reason ) {
            mzdisk_dlg_error_set_reason ( &dst->error_dialog, N_ ( "Put failed" ), slash ? slash + 1 : path,
                                          qd_reason, NULL );
        } else {
            mzdisk_dlg_error_set_res ( &dst->error_dialog, N_ ( "Put failed" ), slash ? slash + 1 : path,
                                       reason_res, NULL );
        }
    } else {
        char reason[MZDISK_DLG_REASON_MAX];
        snprintf ( reason, sizeof ( reason ),
                   ngettext ( "%d of %d file failed: %s", "%d of %d files failed: %s", (unsigned long) fail_count ),
                   fail_count, count, qd_reason ? _ ( qd_reason ) : _ ( mzdisk_dlg_res_reason ( reason_res ) ) );
        mzdisk_dlg_error_set_text ( &dst->error_dialog, N_ ( "Put failed" ), NULL, reason,
                                    N_ ( "Files transferred before the error stay on the target disk." ) );
    }
    if ( err_msg && err_msg[0] == '\0' ) {
        snprintf ( err_msg, err_msg_size, "%d of %d imports failed", fail_count, count );
    }
    free ( items );
    return reason_res;
}


/**
 * @brief Iterace importu od položky @p start_k; při Ask a konfliktu se zastaví,
 *        při Overwrite jen u nejednoznačného jména na Quick Disku (dnd_overwrite_ambiguous()).
 *
 * @param dst        Cílová session.
 * @param items      Vlastněné položky; při zastavení je převezme g_dnd_ask, jinak je uvolní dokončení.
 * @param count      Počet položek.
 * @param dup_mode   Režim konfliktů pro zbytek importu.
 * @param start_k    První nezpracovaná položka.
 * @param ok_count   Dosavadní počet úspěchů.
 * @param fail_count Dosavadní počet chyb.
 * @param first_err  Dosavadní první chyba.
 * @param err_msg    Buffer pro anglickou hlášku, smí být NULL.
 * @param err_msg_size Velikost @p err_msg.
 * @return Viz dnd_import_files().
 */
static en_MZDSK_RES dnd_import_iteration ( st_MZDISK_SESSION *dst, st_DND_IMPORT_ITEM *items, int count,
                                           int dup_mode, int start_k, int ok_count, int fail_count,
                                           en_MZDSK_RES first_err, char *err_msg, size_t err_msg_size )
{
    for ( int k = start_k; k < count; k++ ) {
        const st_DND_IMPORT_ITEM *it = &items[k];
        char tmp[512];
        bool wrote = false;
        en_MZDSK_RES r = import_prepare ( it, tmp, sizeof ( tmp ) );
        if ( r == MZDSK_RES_OK ) {
            r = put_item ( dst, it, tmp, it->cpm_user );
            if ( r == MZDSK_RES_OK ) {
                wrote = true;
            } else if ( r == MZDSK_RES_FILE_EXISTS
                        && ( dup_mode == MZDSK_EXPORT_DUP_ASK
                             || ( dup_mode == MZDSK_EXPORT_DUP_OVERWRITE && dnd_overwrite_ambiguous ( dst, tmp ) ) ) ) {
                /* dotaz: stav převezme modál session, dočasný MZF zůstane do volby */
                memset ( &g_dnd_ask, 0, sizeof ( g_dnd_ask ) );
                g_dnd_ask.pending = true;
                g_dnd_ask.import = true;
                g_dnd_ask.items = items;
                g_dnd_ask.item_count = count;
                g_dnd_ask.can_overwrite = !dnd_overwrite_ambiguous ( dst, tmp );
                g_dnd_ask.resume_mode = dup_mode;
                g_dnd_ask.dst_session_id = dst->id;
                g_dnd_ask.next_k = k;
                g_dnd_ask.ok_count = ok_count;
                g_dnd_ask.fail_count = fail_count;
                g_dnd_ask.first_err = first_err;
                snprintf ( g_dnd_ask.pending_tmp, sizeof ( g_dnd_ask.pending_tmp ), "%s", tmp );
                dnd_conflict_name ( dst, tmp, it, g_dnd_ask.conflict_name, sizeof ( g_dnd_ask.conflict_name ) );
                if ( err_msg ) snprintf ( err_msg, err_msg_size, "Awaiting user choice for '%s'",
                                          g_dnd_ask.conflict_name );
                return ( fail_count == 0 ) ? MZDSK_RES_OK : first_err;
            } else if ( r == MZDSK_RES_FILE_EXISTS ) {
                r = import_resolve_conflict ( dst, it, tmp, dup_mode, &wrote );
            }
        }
        if ( tmp[0] != '\0' ) remove ( tmp );
        if ( wrote ) dst->is_dirty = true;
        if ( r == MZDSK_RES_OK ) {
            ok_count++;
        } else {
            fail_count++;
            if ( first_err == MZDSK_RES_OK ) first_err = r;
            fprintf ( stderr, "Put item %d failed: %s\n", k, mzdsk_get_error ( r ) );
        }
    }
    return dnd_import_finalize ( dst, items, count, ok_count, fail_count, first_err, false, err_msg, err_msg_size );
}


en_MZDSK_RES dnd_import_files ( uint64_t dst_session_id, const st_DND_IMPORT_ITEM *items, int count,
                                int dup_mode, char *err_msg, size_t err_msg_size )
{
    if ( err_msg && err_msg_size > 0 ) err_msg[0] = '\0';
    st_MZDISK_SESSION *dst = ( g_dnd_mgr && dst_session_id != 0 )
                             ? mzdisk_session_get_by_id ( g_dnd_mgr, dst_session_id ) : NULL;
    if ( !dnd_import_target_ok ( dst ) ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "Target session is not available" );
        return MZDSK_RES_INVALID_PARAM;
    }
    const bool qd = dnd_session_is_qd ( dst );
    const char *refuse = NULL;
    if ( !items || count <= 0 || count > DND_IMPORT_MAX_FILES ) refuse = "Put: invalid number of files";
    else if ( mzdisk_session_is_busy ( dst ) ) refuse = PANEL_DIR_BUSY_ACTION_TIP;
    else if ( dnd_has_pending_ask () ) refuse = "Another transfer is waiting for a choice";
    if ( refuse ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "%s", refuse );
        mzdisk_dlg_error_set_res ( &dst->error_dialog, N_ ( "Put failed" ), NULL, MZDSK_RES_INVALID_PARAM, NULL );
        return MZDSK_RES_INVALID_PARAM;
    }
    if ( qd && !mzdsk_qd_doc_is_clean ( dst->qd ) ) {
        /* obraz s nálezy: úpravy nejdou (design QD, Bezpečnost úprav), nic se nezkouší */
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "%s", mzdsk_qd_res_string ( MZDSK_QD_ERR_NOT_CLEAN ) );
        mzdisk_dlg_error_set_reason ( &dst->error_dialog, N_ ( "Put failed" ), NULL,
                                      mzdisk_dlg_qd_res_reason ( MZDSK_QD_ERR_NOT_CLEAN ), NULL );
        return MZDSK_RES_INVALID_PARAM;
    }
    const en_MZDSK_FS_TYPE type = dst->detect_result.type;
    for ( int k = 0; k < count; k++ ) {
        const bool named = ( items[k].kind != DND_IMPORT_MZF );
        /* Quick Disk jen MZF se jménem z hlavičky */
        const bool fs_ok = qd ? !named
                              : ( type == MZDSK_FS_CPM || type == MZDSK_FS_MRS ) || ( type == MZDSK_FS_FSMZ && !named );
        if ( !fs_ok || items[k].path[0] == '\0' || ( named && items[k].name[0] == '\0' ) ) {
            if ( err_msg ) snprintf ( err_msg, err_msg_size, "Put: unsupported item %d", k );
            mzdisk_dlg_error_set_res ( &dst->error_dialog, N_ ( "Put failed" ), NULL, MZDSK_RES_INVALID_PARAM, NULL );
            return MZDSK_RES_INVALID_PARAM;
        }
    }
    st_DND_IMPORT_ITEM *copy = (st_DND_IMPORT_ITEM *) malloc ( sizeof ( *copy ) * (size_t) count );
    if ( !copy ) {
        if ( err_msg ) snprintf ( err_msg, err_msg_size, "Memory allocation failed" );
        mzdisk_dlg_error_set_res ( &dst->error_dialog, N_ ( "Put failed" ), NULL, MZDSK_RES_INVALID_PARAM, NULL );
        return MZDSK_RES_INVALID_PARAM;
    }
    memcpy ( copy, items, sizeof ( *copy ) * (size_t) count );
    g_dnd_qd_reason = NULL;
    /* Quick Disk: Overwrite je Replace na místě (RB2), režim se nemění */
    if ( qd ) dup_mode = panel_qd_dup_mode ( dup_mode );
    dnd_batch_begin ();
    return dnd_import_iteration ( dst, copy, count, dup_mode, 0, 0, 0, MZDSK_RES_OK, err_msg, err_msg_size );
}


/**
 * @brief Volba v dotazu importu: vyřeší čekající položku a pokračuje dalšími.
 *
 * @param applied_mode MZDSK_EXPORT_DUP_SKIP, _OVERWRITE nebo _RENAME.
 * @param apply_all    true = režim platí i pro další konflikty, jinak režim, ve kterém se import zastavil.
 *
 * @pre g_dnd_ask.pending && g_dnd_ask.import.
 * @post Stav dotazu je vynulovaný (nebo nastavený další konflikt), dočasný MZF smazaný.
 */
static void dnd_import_apply_choice ( int applied_mode, bool apply_all )
{
    st_MZDISK_SESSION *dst = mzdisk_session_get_by_id ( g_dnd_mgr, g_dnd_ask.dst_session_id );
    st_DND_IMPORT_ITEM *items = g_dnd_ask.items;
    const int count = g_dnd_ask.item_count;
    const int k = g_dnd_ask.next_k;
    int ok = g_dnd_ask.ok_count;
    int fail = g_dnd_ask.fail_count;
    en_MZDSK_RES first_err = g_dnd_ask.first_err;
    const int resume_mode = g_dnd_ask.resume_mode;
    char tmp[sizeof ( g_dnd_ask.pending_tmp )];
    snprintf ( tmp, sizeof ( tmp ), "%s", g_dnd_ask.pending_tmp );
    memset ( &g_dnd_ask, 0, sizeof ( g_dnd_ask ) );

    if ( !dnd_import_target_ok ( dst ) ) {
        if ( tmp[0] != '\0' ) remove ( tmp );
        free ( items );
        dnd_batch_end ();
        return;
    }
    bool wrote = false;
    const en_MZDSK_RES r = import_resolve_conflict ( dst, &items[k], tmp, applied_mode, &wrote );
    if ( tmp[0] != '\0' ) remove ( tmp );
    if ( wrote ) dst->is_dirty = true;
    if ( r == MZDSK_RES_OK ) {
        ok++;
    } else {
        fail++;
        if ( first_err == MZDSK_RES_OK ) first_err = r;
        fprintf ( stderr, "Put resume failed: %s\n", mzdsk_get_error ( r ) );
    }
    char err[256] = { 0 };
    (void) dnd_import_iteration ( dst, items, count, apply_all ? applied_mode : resume_mode, k + 1,
                                  ok, fail, first_err, err, sizeof ( err ) );
}


/**
 * @brief Aplikuje uživatelovu volbu na pending item a pokračuje iterace.
 *
 * Volá se z render_session_modals() po kliknutí na tlačítko modálu.
 * Když se zdroj během dotazu změnil (dnd_source_matches()), čekající a zbylé
 * položky selžou s důvodem DND_SOURCE_CHANGED_REASON a drop se dokončí
 * (dnd_finalize_drop()). Cíl Quick Disk: Rename je Auto rename (QD na QD
 * s celou hlavičkou, dnd_put_renamed()), Overwrite nahradí soubor na místě
 * (dnd_qd_replace()). Overwrite nad souborem, který zapsala tatáž dávka, ho
 * nepřepíše a čekající položku uloží jako ~N. Skip nic nezapíše a cíl
 * neoznačí za změněný.
 *
 * @param applied_mode MZDSK_EXPORT_DUP_OVERWRITE / RENAME / SKIP.
 * @param apply_all    true = apply to all remaining (propagovat mode
 *                     do zbytku bez dalšího dotazu); false = jen
 *                     aktuální soubor, zbytek v režimu, ve kterém se
 *                     dávka zastavila (Ask, u Quick Disku i Overwrite).
 */
static void dnd_apply_ask_choice ( int applied_mode, bool apply_all )
{
    if ( g_dnd_plan.active && g_dnd_mgr ) {
        if ( !dnd_plan_waits ( DND_PLAN_Q_CONFLICT ) ) return;
        dnd_plan_reply ( applied_mode == MZDSK_EXPORT_DUP_SKIP ? DND_PLAN_ANS_SKIP
                         : ( applied_mode == MZDSK_EXPORT_DUP_OVERWRITE ? DND_PLAN_ANS_REPLACE : DND_PLAN_ANS_RENAME ),
                         apply_all );
        return;
    }
    if ( !g_dnd_ask.pending || !g_dnd_mgr ) return;
    if ( g_dnd_ask.import ) {
        dnd_import_apply_choice ( applied_mode, apply_all );
        return;
    }

    st_MZDISK_SESSION *src = mzdisk_session_get_by_id ( g_dnd_mgr,
                                                         g_dnd_ask.payload.source_session_id );
    st_MZDISK_SESSION *dst = mzdisk_session_get_by_id ( g_dnd_mgr,
                                                         g_dnd_ask.dst_session_id );

    if ( !src || !dst ) {
        /* Zdroj/cíl zmizel - ukončit drop. */
        remove ( g_dnd_ask.pending_tmp );
        memset ( &g_dnd_ask, 0, sizeof ( g_dnd_ask ) );
        dnd_batch_end ();
        return;
    }

    st_DND_FILE_PAYLOAD payload_copy = g_dnd_ask.payload;
    uint64_t dst_id = g_dnd_ask.dst_session_id;
    bool is_move = g_dnd_ask.is_move;
    int next_start = g_dnd_ask.next_k + 1;
    int remembered_cpm_user = g_dnd_ask.target_cpm_user;
    int ok = g_dnd_ask.ok_count;
    int fail = g_dnd_ask.fail_count;
    en_MZDSK_RES first_err = g_dnd_ask.first_err;
    const char *first_reason = g_dnd_ask.first_reason;
    const int src_index = g_dnd_ask.pending_src_index;
    const int resume_mode = g_dnd_ask.resume_mode;
    const bool pending_is_raw = g_dnd_ask.pending_is_raw;
    const st_DND_IMPORT_ITEM pending_raw = g_dnd_ask.pending_raw;
    const st_DND_IMPORT_ITEM *imp = pending_is_raw ? &pending_raw : NULL;
    char tmp[sizeof ( g_dnd_ask.pending_tmp )];
    snprintf ( tmp, sizeof ( tmp ), "%s", g_dnd_ask.pending_tmp );
    memset ( &g_dnd_ask, 0, sizeof ( g_dnd_ask ) );

    /* Zdroj se během dotazu změnil (revize Quick Disku, médium okna): zbylé položky
       včetně čekající selžou s důvodem DND_SOURCE_CHANGED_REASON, zapsané zůstanou. */
    if ( !dnd_source_matches ( &payload_copy, src ) ) {
        remove ( tmp );
        if ( first_err == MZDSK_RES_OK ) {
            first_err = MZDSK_RES_INVALID_PARAM;
            first_reason = DND_SOURCE_CHANGED_REASON;
        }
        fail += payload_copy.count - ( next_start - 1 );
        (void) dnd_finalize_drop ( src, dst, &payload_copy, is_move, ok, fail, first_err,
                                   first_reason, NULL, 0 );
        return;
    }

    uint8_t ask_user = dnd_resolve_cpm_user ( remembered_cpm_user, src, src_index );
    g_dnd_qd_reason = NULL;
    /* režim pro zbytek s Apply to all: náhradní Rename čekající položky (soubor téže
       dávky, FS bez Overwrite) platí jen pro ni */
    const int rest_mode = applied_mode;

    /* Aplikuj volbu na aktuální pending item. */
    en_MZDSK_RES r = MZDSK_RES_FILE_EXISTS;
    if ( applied_mode == MZDSK_EXPORT_DUP_SKIP ) {
        r = MZDSK_RES_OK;  /* Skip = přeskoč, ale counted jako úspěch (no-op). */
    } else if ( applied_mode == MZDSK_EXPORT_DUP_OVERWRITE ) {
        /* při neúspěchu se cíl vrátí do původního stavu (bug 2026-12-14-002) */
        bool put_tried = false;
        en_MZDSK_RES o = dnd_overwrite ( src, src_index, dst, tmp, ask_user, imp, &put_tried );
        if ( !put_tried && o == MZDSK_RES_FILE_EXISTS ) {
            /* FS bez OVERWRITE, soubor zapsaný touto dávkou nebo víc souborů toho
               jména na Quick Disku - fallback na RENAME. */
            applied_mode = MZDSK_EXPORT_DUP_RENAME;
        } else {
            r = o;
        }
    }
    if ( applied_mode == MZDSK_EXPORT_DUP_RENAME && r == MZDSK_RES_FILE_EXISTS ) {
        r = imp ? put_file_renamed ( dst, tmp, ask_user, imp )
                : dnd_put_renamed ( src, src_index, dst, tmp, ask_user );
    }

    if ( r == MZDSK_RES_OK ) {
        if ( applied_mode != MZDSK_EXPORT_DUP_SKIP ) dst->is_dirty = true;
        if ( is_move && applied_mode != MZDSK_EXPORT_DUP_SKIP ) {
            en_MZDSK_RES dr = dnd_delete_file ( src, src_index );
            if ( dr == MZDSK_RES_OK ) src->is_dirty = true;
            else {
                fail++;
                if ( first_err == MZDSK_RES_OK ) first_err = dr;
            }
        }
        ok++;  /* i SKIP se počítá jako úspěch (no-op) */
    } else {
        fail++;
        if ( first_err == MZDSK_RES_OK ) {
            first_err = r;
            first_reason = g_dnd_qd_reason;
        }
        fprintf ( stderr, "DnD resume failed: %s\n", mzdsk_get_error ( r ) );
    }

    remove ( tmp );

    /* Pokračuj iterace od next_k+1.
       - apply_all = true:  zvolený mode platí i pro zbytek.
       - apply_all = false: režim, ve kterém se dávka zastavila (Ask = při
         další kolizi popup, Overwrite na Quick Disk jen u nejednoznačné). */
    int next_mode = apply_all ? rest_mode : resume_mode;
    char err[256] = {0};
    dnd_run_iteration ( src, dst, &payload_copy, dst_id, is_move,
                         next_mode, remembered_cpm_user,
                         next_start, ok, fail, first_err, first_reason,
                         err, sizeof ( err ) );
}


void dnd_user_chose_ask ( int applied_mode, bool apply_all )
{
    dnd_apply_ask_choice ( applied_mode, apply_all );
}


void dnd_cancel_ask ( void )
{
    /* přesun s Quick Diskem do poslední odpovědi nic nezapsal: stačí plán zahodit */
    if ( g_dnd_plan.active ) {
        dnd_plan_cancel ( &g_dnd_plan );
        return;
    }
    if ( !g_dnd_ask.pending || !g_dnd_mgr ) return;
    if ( g_dnd_ask.import ) {
        /* zrušený import: zapsané soubory zůstanou, "Put cancelled (2/3) - FAILED";
           chyby dřívějších položek ukáže chybový modál jako u doběhlého importu */
        st_MZDISK_SESSION *dst = mzdisk_session_get_by_id ( g_dnd_mgr, g_dnd_ask.dst_session_id );
        if ( !dnd_import_target_ok ( dst ) ) dst = NULL;
        if ( g_dnd_ask.pending_tmp[0] != '\0' ) remove ( g_dnd_ask.pending_tmp );
        st_DND_IMPORT_ITEM *items = g_dnd_ask.items;
        const int count = g_dnd_ask.item_count;
        const int ok = g_dnd_ask.ok_count;
        const int fail = g_dnd_ask.fail_count;
        const en_MZDSK_RES first_err = g_dnd_ask.first_err;
        memset ( &g_dnd_ask, 0, sizeof ( g_dnd_ask ) );
        (void) dnd_import_finalize ( dst, items, count, ok, fail, first_err, true, NULL, 0 );
        return;
    }
    st_MZDISK_SESSION *src = mzdisk_session_get_by_id ( g_dnd_mgr,
                                                         g_dnd_ask.payload.source_session_id );
    st_MZDISK_SESSION *dst = mzdisk_session_get_by_id ( g_dnd_mgr,
                                                         g_dnd_ask.dst_session_id );
    remove ( g_dnd_ask.pending_tmp );
    dnd_batch_end ();
    if ( src && dst && g_dnd_ask.ok_count > 0 ) {
        mzdisk_session_reload_panels ( dst );
        if ( g_dnd_ask.is_move && src != dst ) {
            mzdisk_session_reload_panels ( src );
        }
        /* zrušený drop: "DnD Copy cancelled (2/3) - FAILED" (msgid a počty, D6); chybový modál
           se neotevírá, slovo "cancelled" odliší zrušení od skutečného selhání */
        mzdisk_session_set_last_op_count ( dst, LAST_OP_FAILED,
                                           g_dnd_ask.is_move ? N_ ( "DnD Move cancelled" )
                                                             : N_ ( "DnD Copy cancelled" ),
                                           -1, g_dnd_ask.ok_count, g_dnd_ask.payload.count );
    }
    memset ( &g_dnd_ask, 0, sizeof ( g_dnd_ask ) );
}
