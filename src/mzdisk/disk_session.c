/**
 * @file disk_session.c
 * @brief Implementace správy diskových sessions pro mzdisk GUI.
 *
 * Řeší otevírání DSK souborů do paměti (memory driver), auto-detekci
 * filesystému, ukládání změn a zavírání. Obraz Quick Disku (QDF, MZQ) se
 * rozpozná při načtení (mzdsk_qd_probe()) a drží ho dokument mzdsk_qd
 * (st_MZDISK_SESSION::qd); větev QD nevolá DSK knihovny.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "disk_session.h"
#include "app.h"
#include "config.h"
#include "fs_utf8.h"
#include "i18n.h"
#include "libs/mzdsk_qd/mzdsk_qd_fs.h"
#include "libs/dsk/dsk_tools.h"


/**
 * @brief Extrahuje název souboru z cesty pro zobrazení v tabu.
 *
 * Hledá poslední oddělovač cesty ('/' nebo '\\') a vrací řetězec za ním.
 * Pokud oddělovač nenajde, vrátí celou cestu.
 *
 * @param filepath Plná cesta k souboru.
 * @return Ukazatel do filepath na začátek názvu souboru.
 */
static const char* extract_filename ( const char *filepath )
{
    const char *name = filepath;
    const char *p = filepath;

    while ( *p ) {
        if ( *p == '/' || *p == '\\' ) {
            name = p + 1;
        }
        p++;
    }

    return name;
}


/**
 * @brief Důvod odmítnutí Save As a Save Copy As Quick Disku do jiného formátu (msgid).
 *
 * Jiný formát (QDF a MZQ navzájem, DSK) vyrábí až Convert copy (úkol Maintenance QD).
 */
#define SESSION_QD_OTHER_FORMAT_MSGID \
    N_ ( "The file extension does not match the image format. Use Convert copy to save in another format." )


/**
 * @brief Vrátí příponu posledního úseku cesty (za poslední tečkou) nebo "".
 *
 * @param path Cesta (oddělovače '/' i '\\').
 * @return Ukazatel do @p path za tečku; "" bez přípony.
 */
static const char *path_extension ( const char *path )
{
    const char *name = extract_filename ( path );
    const char *dot = strrchr ( name, '.' );
    return dot ? dot + 1 : "";
}


/**
 * @brief Porovná řetězce ASCII bez ohledu na velikost písmen.
 *
 * @param a První řetězec.
 * @param b Druhý řetězec.
 * @return true při shodě.
 */
static bool ascii_iequal ( const char *a, const char *b )
{
    while ( *a && *b ) {
        char ca = *a++, cb = *b++;
        if ( ca >= 'A' && ca <= 'Z' ) ca = (char) ( ca - 'A' + 'a' );
        if ( cb >= 'A' && cb <= 'Z' ) cb = (char) ( cb - 'A' + 'a' );
        if ( ca != cb ) return false;
    }
    return *a == *b;
}


/**
 * @brief Uvolní dokument Quick Disku session a přestane vést jeho obnovovací kopii.
 *
 * @param session Session (nesmí být NULL).
 * @post `qd == NULL`, `qd_rescue` nulová (soubor kopie zůstane na disku),
 *       `qd_rescue_target` a `qd_save_error` prázdné, modely Info a Directory QD
 *       nenačtené (dialogy Directory zavřené), model Maintenance QD vynulovaný
 *       (připravený převod uvolněný, výsledky zahozené), modely Track a Hexdump QD
 *       vynulované (pole modelu Track uvolněná).
 *       `media` nemění (nastaví volající).
 */
static void session_qd_release ( st_MZDISK_SESSION *session )
{
    if ( session->qd ) {
        mzdsk_qd_doc_free ( session->qd );
        free ( session->qd );
        session->qd = NULL;
    }
    generic_driver_rescue_forget ( &session->qd_rescue );
    session->qd_rescue_target[0] = '\0';
    session->qd_save_error[0] = '\0';
    panel_qd_info_load ( &session->qd_info, NULL );
    panel_qd_load ( &session->qd_dir, NULL );
    panel_qd_dlg_release ( &session->qd_dir );
    panel_qd_maint_reset ( &session->qd_maint );
    panel_qd_track_reset ( &session->qd_track );
    panel_qd_hex_reset ( &session->qd_hex );
}


/**
 * @brief Nastaví display_name session s Quick Diskem: "jméno (QDF)" nebo "jméno (MZQ)".
 *
 * @param session Session s médiem QD.
 */
static void session_qd_display_name ( st_MZDISK_SESSION *session )
{
    snprintf ( session->display_name, sizeof ( session->display_name ), "%s (%s)",
               extract_filename ( session->filepath ), mzdisk_session_qd_format_str ( session ) );
}


/**
 * @brief Zapíše obraz Quick Disku session do souboru bezpečným uložením.
 *
 * Obnovovací kopie se vede jen pro jeden cíl: při zápisu jinam se dřívější
 * kopie přestane vést (soubor zůstane). Popis selhání "<fáze>[: <strerror>]"
 * dostane `qd_save_error` (jako mzdsk_disc_save()). Cesta v UTF-8 se zapíše
 * pod správným jménem i na Windows (mzdsk_qd_save_image() jde přes široké API).
 *
 * @param session Session s médiem QD.
 * @param path    Cílová cesta.
 * @param flags   GENERIC_DRIVER_SAVE_FLAGS_NONE pro Save otevřeného souboru
 *                (cíl musí existovat: zmizelý soubor se potichu nevytvoří,
 *                uložení skončí ORIG_OPEN s úplnou obnovovací kopií),
 *                GENERIC_DRIVER_SAVE_CREATE_MISSING pro Save As a Save Copy As.
 * @return MZDSK_RES_OK, nebo MZDSK_RES_DSK_ERROR (I/O; detail v qd_save_error,
 *         kopie mzdisk_session_rescue_path()).
 * @post Dokument, cesta session a dirty beze změny.
 */
static en_MZDSK_RES session_qd_write ( st_MZDISK_SESSION *session, const char *path, unsigned flags )
{
    session->qd_save_error[0] = '\0';
    if ( session->qd_rescue_target[0] != '\0' && strcmp ( session->qd_rescue_target, path ) != 0 ) {
        generic_driver_rescue_forget ( &session->qd_rescue );
        session->qd_rescue_target[0] = '\0';
    }

    const en_MZDSK_QD_RES r = mzdsk_qd_save_image ( &session->qd->img, path, flags, &session->qd_rescue );
    if ( r == MZDSK_QD_OK ) {
        session->qd_rescue_target[0] = '\0';
        return MZDSK_RES_OK;
    }

    const char *phase = generic_driver_save_phase_name ( session->qd_rescue.fail_phase );
    if ( session->qd_rescue.fail_errno != 0 ) {
        snprintf ( session->qd_save_error, sizeof ( session->qd_save_error ), "%s: %s", phase,
                   strerror ( session->qd_rescue.fail_errno ) );
    } else {
        snprintf ( session->qd_save_error, sizeof ( session->qd_save_error ), "%s", phase );
    }
    if ( session->qd_rescue.path != NULL && session->qd_rescue_target[0] == '\0' ) {
        snprintf ( session->qd_rescue_target, sizeof ( session->qd_rescue_target ), "%s", path );
    }
    return MZDSK_RES_DSK_ERROR;
}


/**
 * @brief Převede chybu modelu Quick Disku na kód session a důvod do media_error.
 *
 * @param session Session.
 * @param r       Chyba modelu.
 * @return MZDSK_RES_DSK_ERROR pro MZDSK_QD_ERR_IO (soubor nejde číst ani
 *         zapsat), jinak MZDSK_RES_FORMAT_ERROR.
 * @post `media_error` = mzdisk_dlg_qd_res_reason ( r ).
 */
static en_MZDSK_RES session_qd_fail ( st_MZDISK_SESSION *session, en_MZDSK_QD_RES r )
{
    session->media_error = mzdisk_dlg_qd_res_reason ( r );
    return ( r == MZDSK_QD_ERR_IO ) ? MZDSK_RES_DSK_ERROR : MZDSK_RES_FORMAT_ERROR;
}


/**
 * @brief Přečte začátek souboru (nejvýš MZDSK_QD_LOAD_MAX + 1 bajtů) pro rozpoznání média.
 *
 * @param path      Cesta (UTF-8).
 * @param[out] size Počet přečtených bajtů.
 * @return Buffer (vlastní volající, free()), nebo NULL, když soubor nejde otevřít
 *         nebo číst (prázdný soubor dá buffer s *size 0).
 */
static uint8_t *read_probe_data ( const char *path, uint32_t *size )
{
    *size = 0;
    FILE *f = mzdisk_fs_fopen ( path, "rb" );
    if ( !f ) return NULL;
    const size_t cap = (size_t) MZDSK_QD_LOAD_MAX + 1;
    uint8_t *buf = malloc ( cap );
    if ( !buf ) {
        fclose ( f );
        return NULL;
    }
    const size_t n = fread ( buf, 1, cap, f );
    const bool err = ferror ( f ) != 0;
    fclose ( f );
    if ( err ) {
        free ( buf );
        return NULL;
    }
    *size = (uint32_t) n;
    return buf;
}


/**
 * @brief Načte obraz Quick Disku do session (větev QD mzdisk_session_load()).
 *
 * Dokument vznikne mimo session; teprve po úspěchu se uvolní dosavadní médium
 * (DSK i QD) a session přejde do LOADED QD.
 *
 * @param session Session (otevřená, ne zaneprázdněná).
 * @param path    Stabilní kopie cesty.
 * @param format  Formát z mzdsk_qd_probe() (QD_FORMAT_QDF nebo QD_FORMAT_MZQ).
 * @param data    Obsah souboru.
 * @param size    Délka obsahu (nejvýš MZDSK_QD_LOAD_MAX).
 * @return MZDSK_RES_OK; jinak kód z session_qd_fail() a dosavadní médium beze změny.
 * @post Při úspěchu: media QD, qd platný dokument, has_disk false, dirty false,
 *       model Hexdumpu vynulovaný (bez editace a čekajícího #41), `detect_result`
 *       vynulovaný (type MZDSK_FS_UNKNOWN, žádná pravidla dosavadního DSK),
 *       model Info QD naplněný, active_tab Directory (čitelný výpis se soubory,
 *       nebo čistý obraz) nebo Track (nálezy bez souborů, výpis nejde otevřít).
 */
static en_MZDSK_RES session_load_qd ( st_MZDISK_SESSION *session, const char *path, en_QD_FORMAT format,
                                      const uint8_t *data, uint32_t size )
{
    st_MZDSK_QD_DOC *doc = calloc ( 1, sizeof ( *doc ) );
    if ( !doc ) return session_qd_fail ( session, MZDSK_QD_ERR_IO );
    const en_MZDSK_QD_RES r = mzdsk_qd_doc_from_buffer ( doc, format, data, size );
    if ( r != MZDSK_QD_OK ) {
        free ( doc );
        return session_qd_fail ( session, r );
    }

    /* uspělo: uklidit dosavadní médium */
    if ( session->has_disk ) {
        mzdsk_disc_close ( &session->disc );
        session->has_disk = false;
    }
    session_qd_release ( session );
    /* výsledek detekce FS patřil dosavadnímu DSK (MRS kopie FAT a adresáře, odkaz na zavřený
       disc): vynulovat, aby kód podle detect_result.type u QD nikdy nevzal pravidla CP/M, MRS
       nebo FSMZ (dotaz kolize při Put, review úkolu 7 I1) */
    memset ( &session->detect_result, 0, sizeof ( session->detect_result ) );
    session->detect_result.type = MZDSK_FS_UNKNOWN;

    memcpy ( session->filepath, path, sizeof ( session->filepath ) );
    session->qd = doc;
    session->media = MZDISK_MEDIA_QD;
    session->is_dirty = false;
    mzdisk_fs_print_init ( &session->file_print );
    mzdisk_fs_print_add ( &session->file_print, data, size );
    session->file_print_valid = true;
    session->save_changed = false;
    session->save_ask = MZDISK_SAVE_ASK_NONE;
    session->views_stale = false;
    panel_qd_info_load ( &session->qd_info, doc );
    panel_qd_load ( &session->qd_dir, doc );
    /* model Hexdumpu patřil dosavadnímu DSK: bez editace, aby dotaz #41 (Save, Close, Exit)
       u Quick Disku nikdy nečekal na neviditelnou editaci (model nemá alokace) */
    memset ( &session->hexdump_data, 0, sizeof ( session->hexdump_data ) );
    session->pending_hex_open_path[0] = '\0';
    session->pending_hex_close = false;
    session->active_tab = ( doc->dir_ok && ( doc->dir.n_entries > 0 || mzdsk_qd_doc_is_clean ( doc ) ) )
                          ? MZDISK_TAB_FS_DIR : MZDISK_TAB_BLOCK_MAP;
    panel_raw_io_init ( &session->raw_io_data );
    session->last_save_error[0] = '\0';
    mzdisk_bg_job_clear ( &session->job );
    session_qd_display_name ( session );
    return MZDSK_RES_OK;
}


void mzdisk_session_manager_init ( st_MZDISK_SESSION_MANAGER *mgr )
{
    if ( mgr == NULL ) return;  /* audit L-25: defenzivní NULL kontrola */

    memset ( mgr, 0, sizeof ( *mgr ) );
    mgr->active_id = 0;
    mgr->next_id = 1;  /* 0 je rezervované jako "neplatné id" */
}


/**
 * @brief Registrovaný callback uvolnění stavu vázaného na disk session; NULL = žádný.
 *
 * Nastavuje mzdisk_session_set_release_hook(), volá session_release().
 */
static mzdisk_session_release_cb_t s_release_hook = NULL;


void mzdisk_session_set_release_hook ( mzdisk_session_release_cb_t cb )
{
    s_release_hook = cb;
}


/**
 * @brief Zavolá registrovaný callback uvolnění pro session, která ztrácí nebo mění disk.
 *
 * @param session Session; NULL = nic. Bez registrovaného callbacku nic.
 */
static void session_release ( st_MZDISK_SESSION *session )
{
    if ( session && s_release_hook ) s_release_hook ( session );
}


/**
 * @brief Najde session podle id - interní helper, vrací slot index.
 *
 * @param mgr Session manager.
 * @param id Hledané id (0 = nic, vrací -1).
 * @return Index slotu v sessions[], nebo -1 pokud id neexistuje nebo je 0.
 */
static int find_slot_by_id ( const st_MZDISK_SESSION_MANAGER *mgr, uint64_t id )
{
    if ( id == 0 ) return -1;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( mgr->sessions[i].is_open && mgr->sessions[i].id == id ) {
            return i;
        }
    }
    return -1;
}


/**
 * @brief Najde první volný slot v poli sessions.
 *
 * @param mgr Session manager.
 * @return Index volného slotu, nebo -1 pokud jsou všechny obsazené.
 */
static int find_free_slot ( st_MZDISK_SESSION_MANAGER *mgr )
{
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( !mgr->sessions[i].is_open ) {
            return i;
        }
    }
    return -1;
}


/**
 * @brief Uvede slot do výchozího stavu EMPTY (okno bez disku) se zadanou identitou.
 *
 * Společný základ mzdisk_session_create_empty() a mzdisk_session_close_disk_by_id()
 * (bug 2026-12-10-001): celou strukturu vynuluje a nastaví výchozí hodnoty, které
 * nulová struktura nedává (filtr CP/M user -1, kotvy výběru adresářů, Raw I/O,
 * čísla poslední operace -1, zavřený chybový modál, úloha IDLE).
 *
 * @param session Slot; jeho dosavadní obsah se zahodí.
 * @param id Id session (nenulové).
 * @param is_primary true = session hlavního okna.
 * @param window_number Uživatelské číslo okna (primární 0).
 *
 * @pre Slot nedrží otevřený disk ani zdroje úlohy (mutex): volající je uvolnil
 *      (mzdsk_disc_close(), mzdisk_bg_job_destroy()), nebo je slot volný.
 * @post session->is_open == true, has_disk == false, id, is_primary a window_number
 *       podle parametrů. Manager (count, active_id) nemění.
 */
static void session_init_empty ( st_MZDISK_SESSION *session, uint64_t id, bool is_primary, int window_number )
{
    memset ( session, 0, sizeof ( *session ) );
    session->id = id;

    session->is_open = true;
    session->has_disk = false;
    session->is_dirty = false;
    session->active_tab = MZDISK_TAB_INFO;
    session->is_primary = is_primary;
    session->window_number = window_number;

    session->window_open = true;
    session->pending_close = false;
    session->pending_reload = false;
    session->pending_open_path[0] = '\0';
    session->pending_hex_open_path[0] = '\0';
    session->pending_hex_close = false;
    /* žádný panel se ještě nekreslil: první mzdisk_session_take_tab_switch() nehlásí přepnutí */
    session->shown_tab = -1;
    session->last_save_error[0] = '\0';
    /* poslední operace: žádná, čísla "bez čísla" (memset by dal 0) */
    session->last_op_count = -1;
    session->last_op_done = -1;
    session->last_op_total = -1;
    /* nová session nesmí zdědit chybový modál předchozí session ve slotu */
    mzdisk_dlg_error_clear ( &session->error_dialog );
    /* úloha na pozadí: IDLE, mutex se vytvoří až při prvním startu */
    mzdisk_bg_job_init ( &session->job );
    session->busy_notice_open = false;

    /* EMPTY stav - bez souboru, zobrazí se welcome screen; display_name je
       msgid, texty modálů ho překládají (mzdisk_save_flow_file_name()) */
    session->filepath[0] = '\0';
    snprintf ( session->display_name, sizeof ( session->display_name ),
               "%s", N_ ( "New Window" ) );

    /* CP/M filter user: -1 = all (memset 0 by jinak znamenalo "jen user 0"). */
    session->cpm_data.filter_user = -1;

    /* adresářový model: kotva výběru -1 (nulová struktura by znamenala kotvu na řádku 0) */
    panel_dir_init ( &session->fsmz_data.dir );
    panel_dir_init ( &session->cpm_data.dir );
    panel_dir_init ( &session->mrs_data.dir );

    /* Raw I/O: výchozí stav (Put "Whole file" zaškrtnuté, okno zavřené);
       memset výše by jinak nechal put_whole_file = false (bug 2026-12-10-008). */
    panel_raw_io_init ( &session->raw_io_data );
}


st_MZDISK_SESSION* mzdisk_session_create_empty ( st_MZDISK_SESSION_MANAGER *mgr,
                                                  bool allow_primary )
{
    if ( !mgr ) return NULL;

    int slot = find_free_slot ( mgr );
    if ( slot < 0 ) return NULL;

    /* zjistit, zda je už nějaká primární session */
    bool has_primary = false;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( mgr->sessions[i].is_open && mgr->sessions[i].is_primary ) {
            has_primary = true;
            break;
        }
    }

    st_MZDISK_SESSION *session = &mgr->sessions[slot];

    /* přidělit monotónní id */
    if ( mgr->next_id == 0 ) mgr->next_id = 1;  /* obrana proti wrap na 0 */
    const uint64_t id = mgr->next_id++;
    /* primární jen pokud volající to povolí A žádná primární ještě není. */
    const bool is_primary = ( allow_primary && !has_primary );

    /* Uživatelské číslo okna: primární = 0, detached = nejnižší volné
       v rozsahu 1..MZDISK_MAX_SESSIONS-1 (vzhledem k aktuálně otevřeným).
       Vlastní slot je zatím volný, takže se při vyhledávání nepočítá. */
    int window_number = 0;
    if ( !is_primary ) {
        bool used[MZDISK_MAX_SESSIONS] = { false };
        for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
            st_MZDISK_SESSION *o = &mgr->sessions[i];
            if ( o == session ) continue;
            if ( !o->is_open ) continue;
            if ( o->window_number >= 0 && o->window_number < MZDISK_MAX_SESSIONS ) {
                used[o->window_number] = true;
            }
        }
        /* 0 je rezervované pro primární i kdyby teď žádná nebyla. */
        int wn = 1;
        while ( wn < MZDISK_MAX_SESSIONS && used[wn] ) wn++;
        if ( wn >= MZDISK_MAX_SESSIONS ) wn = MZDISK_MAX_SESSIONS - 1;  /* fallback */
        window_number = wn;
    }

    session_init_empty ( session, id, is_primary, window_number );

    mgr->active_id = session->id;
    mgr->count++;

    return session;
}


/**
 * @brief Spočítá otisk obrazu diskety v paměti.
 * @param d Disk otevřený do paměti.
 * @param p Výstup; při false se nezmění.
 * @return true = otisk platí; false = disk nemá paměťový handler s daty.
 */
static bool disc_print ( const st_MZDSK_DISC *d, st_MZDISK_FS_PRINT *p )
{
    const st_HANDLER *h = d->handler;
    if ( !h || h->type != HANDLER_TYPE_MEMORY || !h->spec.memspec.ptr ) return false;
    mzdisk_fs_print_init ( p );
    mzdisk_fs_print_add ( p, h->spec.memspec.ptr, h->spec.memspec.size );
    return true;
}


en_MZDSK_RES mzdisk_session_load ( st_MZDISK_SESSION *session, const char *filepath )
{
    if ( !session || !session->is_open || !filepath ) return MZDSK_RES_DSK_ERROR;
    /* disk patří běžící úloze: nic neměnit, ani dialogy neuvolňovat */
    if ( mzdisk_session_is_busy ( session ) ) return MZDSK_RES_INVALID_PARAM;

    /* dialogy panelů vázané na dosavadní disk session zahodit (i když načtení selže) */
    session_release ( session );

    /* Stabilní kopie cesty: filepath může být dočasný řetězec volajícího
       (ImGuiFileDialog) nebo přímo session->filepath (Reload). */
    char path[MZDISK_MAX_PATH];
    strncpy ( path, filepath, sizeof ( path ) - 1 );
    path[sizeof ( path ) - 1] = '\0';
    session->media_error = NULL;

    /* Rozpoznání média: Quick Disk podle obsahu a přípony, jinak DSK
       (i hlavička DSK pod příponou .mzq/.qdf jde cestou DSK). */
    uint32_t psize = 0;
    uint8_t *pdata = read_probe_data ( path, &psize );
    /* otisk souboru z přečtených bajtů, ne z obrazu v paměti: u useknutého DSK ho čtení hlaviček
       chybějících stop prodlouží a Save by soubor pokládalo za změněný */
    st_MZDISK_FS_PRINT print;
    bool print_valid = false;
    if ( pdata ) {
        const bool over = ( psize > MZDSK_QD_LOAD_MAX );
        const en_MZDSK_QD_PROBE probe = mzdsk_qd_probe ( pdata, over ? 64u : psize, path );
        if ( probe != MZDSK_QD_PROBE_NONE ) {
            en_MZDSK_RES qres;
            if ( over ) {
                qres = session_qd_fail ( session, MZDSK_QD_ERR_LIMIT );
            } else if ( probe == MZDSK_QD_PROBE_UNKNOWN ) {
                qres = session_qd_fail ( session, MZDSK_QD_ERR_NOT_QD );
            } else {
                qres = session_load_qd ( session, path,
                                         ( probe == MZDSK_QD_PROBE_QDF ) ? QD_FORMAT_QDF : QD_FORMAT_MZQ,
                                         pdata, psize );
            }
            free ( pdata );
            return qres;
        }
        if ( !over ) {
            mzdisk_fs_print_init ( &print );
            mzdisk_fs_print_add ( &print, pdata, psize );
            print_valid = true;
        }
        free ( pdata );
    } else {
        /* soubor nejde číst: s příponou Quick Disku hlásit chybu QD, jinak DSK */
        const char *ext = path_extension ( path );
        if ( ascii_iequal ( ext, "qdf" ) || ascii_iequal ( ext, "mzq" ) ) {
            return session_qd_fail ( session, MZDSK_QD_ERR_IO );
        }
    }

    /* nad stropem read_probe_data() se soubor pro otisk přečte zvlášť (před otevřením: změna
       mezi oběma čteními vede nejvýš k dotazu navíc) */
    if ( !print_valid ) print_valid = mzdisk_fs_print_file ( path, &print );

    /* Nový disk otevřít mimo session (memory driver). Při chybě zůstává
       dosavadní disk session nedotčený - včetně neuložené paměťové kopie
       (bug 2026-12-10-007). */
    st_MZDSK_DISC new_disc;
    en_MZDSK_RES res = mzdsk_disc_open_memory ( &new_disc, path, FILE_DRIVER_OPMODE_RW );
    if ( res != MZDSK_RES_OK ) {
        return res;
    }

    /* Otevření uspělo - teprve teď uklidit starý disk (nebo Quick Disk) a nový přesunout do session. */
    if ( session->has_disk ) {
        mzdsk_disc_close ( &session->disc );
        session->has_disk = false;
        session->is_dirty = false;
    }
    session_qd_release ( session );
    memcpy ( session->filepath, path, sizeof ( session->filepath ) );
    session->disc = new_disc;
    /* Odkazy, které mzdsk_disc_open_memory() nastavil na new_disc a lokální
       path, přesměrovat do session: sector_info_cb dostává samotný disk,
       filename musí přežít load (disk drží jen ukazatel). */
    session->disc.sector_info_cb_data = &session->disc;
    session->disc.filename = session->filepath;
    session->file_print_valid = print_valid;
    if ( print_valid ) session->file_print = print;
    session->save_changed = false;
    session->save_ask = MZDISK_SAVE_ASK_NONE;

    /* auto-detekce filesystému */
    mzdsk_detect_filesystem ( &session->disc, &session->detect_result );

    /* naplnit panelová data */
    /* výběr v mapě patřil předchozímu disku: klíč (jméno, user) by mohl
       trefit jiný soubor se stejným jménem (reload_panels ho zachovává) */
    panel_map_clear_selection ( &session->map_data );
    /* mapa před Info: Info bere obsazenost z modelu mapy (D5) */
    panel_map_load ( &session->map_data, &session->disc, &session->detect_result );
    panel_info_load ( &session->info_data, &session->disc, &session->detect_result, &session->map_data );
    panel_hexdump_init ( &session->hexdump_data, &session->disc );
    /* MRS a P-CP/M80 10x512 mají invertovaná data všech stop, ne jen 16x256 (bug 2026-12-14-006) */
    const bool all_inv = mzdsk_detect_all_tracks_inverted ( &session->detect_result );
    panel_hexdump_set_fs_inversion ( &session->hexdump_data, &session->disc, all_inv );
    /* stav ovládání Boot Sectoru (zaškrtávátko, modály) patřil předchozímu disku;
       reload_panels a přepočet pohledů ho naopak zachovávají */
    memset ( &session->boot_data.ui, 0, sizeof ( session->boot_data.ui ) );
    panel_geometry_load ( &session->geometry_data, &session->disc );
    panel_geometry_apply_fs_inversion ( &session->geometry_data, all_inv );
    panel_boot_load ( &session->boot_data, &session->disc, &session->detect_result );

    /* FS-specifická data */
    if ( session->detect_result.type == MZDSK_FS_FSMZ ) {
        panel_fsmz_load ( &session->fsmz_data, &session->disc );
    }
    if ( session->detect_result.type == MZDSK_FS_CPM ) {
        panel_cpm_load ( &session->cpm_data, &session->disc, &session->detect_result );
    }
    if ( session->detect_result.type == MZDSK_FS_MRS ) {
        panel_mrs_load ( &session->mrs_data, &session->detect_result );
    }

    /* nový disk: filtr adresáře a kotva výběru se nepřenášejí z dosavadního disku
       (reload_panels filtr zachovává, load ne) */
    panel_dir_init ( &session->fsmz_data.dir );
    panel_dir_init ( &session->cpm_data.dir );
    panel_dir_init ( &session->mrs_data.dir );

    /* editace geometrie */
    panel_geom_edit_init ( &session->geom_edit_data, &session->disc );
    /* předvyplnění formulářů z geometrie nového disku (sel_track 0) */
    panel_geom_edit_after_reload ( &session->geom_edit_data, &session->geometry_data );

    /* Raw I/O: okno otevřené nad předchozím diskem zavřít a stav vrátit na
       výchozí - jeho rozsah (max_track, block_config, start_sector) patří
       staré geometrii a Put by zapsal na neplatnou pozici (bug 2026-12-10-008). */
    panel_raw_io_init ( &session->raw_io_data );

    session->has_disk = true;
    session->media = MZDISK_MEDIA_DSK;
    session->is_dirty = false;
    /* mapa a Info jsou spočítané z právě načteného disku */
    session->views_stale = false;
    session->last_save_error[0] = '\0';
    /* výsledek údržby (log, řádek výsledku) patřil předchozímu disku */
    mzdisk_bg_job_clear ( &session->job );

    const char *name = extract_filename ( session->filepath );
    snprintf ( session->display_name, sizeof ( session->display_name ),
               "%s (%s)", name, mzdisk_session_fs_type_str_detail ( &session->detect_result ) );

    return MZDSK_RES_OK;
}


en_MZDSK_RES mzdisk_session_reload ( st_MZDISK_SESSION *session )
{
    if ( !session || !session->is_open || !mzdisk_session_has_media ( session ) ) return MZDSK_RES_INVALID_PARAM;
    const bool was_qd = ( session->media == MZDISK_MEDIA_QD );
    const int tab = session->active_tab;
    const en_MZDSK_RES res = mzdisk_session_load ( session, session->filepath );
    if ( res == MZDSK_RES_OK && was_qd && session->media == MZDISK_MEDIA_QD ) session->active_tab = tab;
    return res;
}


en_MZDSK_RES mzdisk_session_open ( st_MZDISK_SESSION_MANAGER *mgr, const char *filepath )
{
    /* Open Disk smí naplnit primární slot, pokud zatím žádný není
     * (kompat s původní single-window sémantikou mzdisk_session_open). */
    st_MZDISK_SESSION *session = mzdisk_session_create_empty ( mgr, true );
    if ( !session ) return MZDSK_RES_NO_SPACE;

    en_MZDSK_RES res = mzdisk_session_load ( session, filepath );
    if ( res != MZDSK_RES_OK ) {
        /* load selhal - uvolnit vytvořený slot */
        session->is_open = false;
        session->id = 0;
        mgr->count--;
        mgr->active_id = 0;
        return res;
    }
    return MZDSK_RES_OK;
}


bool mzdisk_session_print_image ( const st_MZDISK_SESSION *s, st_MZDISK_FS_PRINT *p )
{
    if ( !s ) return false;
    if ( s->media == MZDISK_MEDIA_QD && s->qd ) {
        if ( !s->qd->img.data ) return false;
        mzdisk_fs_print_init ( p );
        mzdisk_fs_print_add ( p, s->qd->img.data, s->qd->img.size );
        return true;
    }
    return s->has_disk && disc_print ( &s->disc, p );
}


/**
 * @brief Zapamatuje si po úspěšném uložení otisk zapsaného obrazu jako otisk souboru okna.
 *
 * Otisk se bere z paměti (soubor se znovu nečte), takže zápis jiného programu
 * hned po uložení nezakryje.
 *
 * @param s Session s médiem, jehož obraz se právě celý zapsal do filepath.
 */
static void session_note_saved ( st_MZDISK_SESSION *s )
{
    s->file_print_valid = mzdisk_session_print_image ( s, &s->file_print );
}


/**
 * @brief Zjistí, zda se soubor okna na disku liší od zapamatovaného otisku.
 *
 * Nejdřív se porovná velikost: soubor jiné velikosti se nečte (mohl by být
 * velký a čte se ve vlákně UI).
 *
 * @param s Session s médiem.
 * @return true = soubor má jinou velikost, nebo jde přečíst a jeho obsah je
 *         jiný; false i bez otisku, u chybějícího souboru a u nečitelného
 *         souboru stejné velikosti (chybu ohlásí uložení).
 */
static bool session_file_changed ( const st_MZDISK_SESSION *s )
{
    long long size = 0;
    if ( !s->file_print_valid || !mzdisk_fs_stat ( s->filepath, NULL, NULL, &size ) ) return false;
    if ( (uint64_t) size != s->file_print.size ) return true;
    st_MZDISK_FS_PRINT now;
    return mzdisk_fs_print_file ( s->filepath, &now ) && !mzdisk_fs_print_equal ( &now, &s->file_print );
}


/**
 * @brief Společná část mzdisk_session_save() a mzdisk_session_save_overwrite().
 * @param session   Session (smí být NULL).
 * @param overwrite true = soubor změněný na disku přepsat bez kontroly.
 * @return Viz mzdisk_session_save().
 */
static en_MZDSK_RES session_save_own ( st_MZDISK_SESSION *session, bool overwrite )
{
    if ( !session ) return MZDSK_RES_INVALID_PARAM;
    session->save_changed = false;
    if ( mzdisk_session_is_busy ( session ) ) return MZDSK_RES_INVALID_PARAM;
    session->media_error = NULL;
    if ( !overwrite && session_file_changed ( session ) ) {
        session->save_changed = true;
        session->media_error = mzdisk_dlg_file_changed_reason ();
        return MZDSK_RES_INVALID_PARAM;
    }
    const bool qd = ( session->media == MZDISK_MEDIA_QD );
    const en_MZDSK_RES res = qd ? session_qd_write ( session, session->filepath, GENERIC_DRIVER_SAVE_FLAGS_NONE )
                                : mzdsk_disc_save ( &session->disc );
    if ( res != MZDSK_RES_OK ) return res;
    session->is_dirty = false;
    session_note_saved ( session );
    if ( qd ) panel_qd_info_load ( &session->qd_info, session->qd );
    return MZDSK_RES_OK;
}


en_MZDSK_RES mzdisk_session_save ( st_MZDISK_SESSION *session )
{
    return session_save_own ( session, false );
}


en_MZDSK_RES mzdisk_session_save_overwrite ( st_MZDISK_SESSION *session )
{
    return session_save_own ( session, true );
}


bool mzdisk_session_save_refused ( const st_MZDISK_SESSION *s )
{
    return s && s->save_changed;
}


en_MZDSK_RES mzdisk_session_save_as ( const st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *session,
                                      const char *filepath )
{
    if ( !session || !mzdisk_session_has_media ( session ) || !filepath || filepath[0] == '\0' ) {
        return MZDSK_RES_UNKNOWN_ERROR;
    }
    if ( mzdisk_session_is_busy ( session ) ) return MZDSK_RES_INVALID_PARAM;
    session->media_error = NULL;
    session->save_changed = false;

    /* soubor jiného okna: jeho pozdější Save by uložené změny tiše přepsal (bug 2026-12-16-007) */
    const en_MZDISK_TARGET check = mzdisk_session_check_target ( mgr, session, filepath );
    if ( check == MZDISK_TARGET_OPEN_ELSEWHERE ) {
        session->media_error = mzdisk_dlg_target_reason ( check );
        return MZDSK_RES_INVALID_PARAM;
    }

    /* zapisovat přes dočasnou kopii cesty; session zatím drží původní */
    char path[MZDISK_MAX_PATH];
    strncpy ( path, filepath, sizeof ( path ) - 1 );
    path[sizeof ( path ) - 1] = '\0';

    if ( session->media == MZDISK_MEDIA_QD ) {
        if ( !panel_qd_maint_target_ext_ok ( path, session->qd->img.format ) ) {
            session->media_error = SESSION_QD_OTHER_FORMAT_MSGID;
            return MZDSK_RES_FORMAT_ERROR;
        }
        const en_MZDSK_RES qres = session_qd_write ( session, path, GENERIC_DRIVER_SAVE_CREATE_MISSING );
        if ( qres != MZDSK_RES_OK ) return qres;
        memcpy ( session->filepath, path, sizeof ( session->filepath ) );
        session->is_dirty = false;
        session_note_saved ( session );
        panel_qd_info_load ( &session->qd_info, session->qd );
        session_qd_display_name ( session );
        return MZDSK_RES_OK;
    }

    session->disc.filename = path;
    en_MZDSK_RES res = mzdsk_disc_save ( &session->disc );
    session->disc.filename = session->filepath;
    if ( res != MZDSK_RES_OK ) {
        return res;
    }

    memcpy ( session->filepath, path, sizeof ( session->filepath ) );
    session->is_dirty = false;
    session_note_saved ( session );
    snprintf ( session->display_name, sizeof ( session->display_name ), "%s (%s)",
               extract_filename ( session->filepath ),
               mzdisk_session_fs_type_str_detail ( &session->detect_result ) );
    return MZDSK_RES_OK;
}


/**
 * @brief Zjistí, zda cesta vede na soubor okna.
 * @param s    Session; bez média nebo bez cesty = false.
 * @param path Cesta (neprázdná).
 * @return true = tentýž soubor (cesta nebo identita souboru).
 */
static bool session_owns_path ( const st_MZDISK_SESSION *s, const char *path )
{
    if ( !mzdisk_session_has_media ( s ) || s->filepath[0] == '\0' ) return false;
    /* textové porovnání drží i pro soubor, který mezitím zmizel z disku */
    return mzdisk_fs_paths_same ( path, s->filepath ) || mzdsk_qd_fs_same_target ( path, s->filepath );
}


/**
 * @brief Zjistí, zda má soubor otevřený jiné okno než @p s (na soubor okna @p s se nedívá).
 * @param mgr  Správce session; NULL = false.
 * @param s    Vlastní okno; NULL = každé okno je jiné.
 * @param path Cesta (neprázdná).
 * @return true = soubor drží jiné okno.
 */
static bool path_open_elsewhere ( const st_MZDISK_SESSION_MANAGER *mgr, const st_MZDISK_SESSION *s, const char *path )
{
    if ( !mgr ) return false;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        const st_MZDISK_SESSION *o = &mgr->sessions[i];
        if ( o != s && session_owns_path ( o, path ) ) return true;
    }
    return false;
}


en_MZDISK_TARGET mzdisk_session_check_target ( const st_MZDISK_SESSION_MANAGER *mgr, const st_MZDISK_SESSION *s,
                                               const char *path )
{
    if ( !path || path[0] == '\0' ) return MZDISK_TARGET_OK;
    if ( session_owns_path ( s, path ) ) return MZDISK_TARGET_IS_SOURCE;
    return path_open_elsewhere ( mgr, s, path ) ? MZDISK_TARGET_OPEN_ELSEWHERE : MZDISK_TARGET_OK;
}


st_MZDISK_SESSION *mzdisk_session_find_by_file ( st_MZDISK_SESSION_MANAGER *mgr, const char *path )
{
    if ( !mgr || !path || path[0] == '\0' ) return NULL;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( session_owns_path ( &mgr->sessions[i], path ) ) return &mgr->sessions[i];
    }
    return NULL;
}


st_MZDISK_SESSION *mzdisk_session_find_empty ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t prefer_id )
{
    if ( !mgr ) return NULL;
    st_MZDISK_SESSION *first[3] = {
        prefer_id ? mzdisk_session_get_by_id ( mgr, prefer_id ) : NULL,
        mzdisk_session_get_active ( mgr ),
        mzdisk_session_get_primary ( mgr )
    };
    for ( int i = 0; i < 3 + MZDISK_MAX_SESSIONS; i++ ) {
        st_MZDISK_SESSION *s = ( i < 3 ) ? first[i] : &mgr->sessions[i - 3];
        if ( s && s->is_open && !mzdisk_session_has_media ( s ) ) return s;
    }
    return NULL;
}


st_MZDISK_SESSION *mzdisk_session_new_disk_window ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id )
{
    if ( !mgr ) return NULL;
    st_MZDISK_SESSION *s = mzdisk_session_get_by_id ( mgr, id );
    if ( !s ) s = mzdisk_session_get_primary ( mgr );
    return ( s && mzdisk_session_is_busy ( s ) ) ? NULL : s;
}


/**
 * @brief Zda má okno neuložené změny: změněný dokument, nebo neuloženou editaci Hexdumpu (DSK i Quick Disk).
 * @param s Session; NULL = false.
 * @return true = zahozením obsahu okna by se něco ztratilo.
 */
static bool session_has_unsaved ( const st_MZDISK_SESSION *s )
{
    if ( !s || !mzdisk_session_has_media ( s ) ) return false;
    if ( s->is_dirty ) return true;
    if ( s->media == MZDISK_MEDIA_QD ) return panel_qd_hex_edit_dirty ( &s->qd_hex );
    return s->hexdump_data.edit_mode && s->hexdump_data.edit_dirty;
}


en_MZDISK_TARGET mzdisk_session_check_new_disk ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id, const char *path )
{
    if ( !path || path[0] == '\0' ) return MZDISK_TARGET_OK;
    const st_MZDISK_SESSION *own = mzdisk_session_new_disk_window ( mgr, id );
    if ( path_open_elsewhere ( mgr, own, path ) ) return MZDISK_TARGET_OPEN_ELSEWHERE;
    /* vlastní soubor nový disk ve vlastním okně nahradí; na neuložené změny by se okno zeptalo
     * až nad přepsaným souborem (bug 2026-12-17-001) */
    return ( session_has_unsaved ( own ) && session_owns_path ( own, path ) ) ? MZDISK_TARGET_UNSAVED : MZDISK_TARGET_OK;
}


en_MZDSK_RES mzdisk_session_save_copy_as ( const st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *s, const char *path )
{
    if ( !s || !mzdisk_session_has_media ( s ) || !path || path[0] == '\0' ) return MZDSK_RES_UNKNOWN_ERROR;
    if ( mzdisk_session_is_busy ( s ) ) return MZDSK_RES_INVALID_PARAM;
    s->media_error = NULL;

    /* kopie do vlastního souboru by přepsala originál mimo Save, do cizího okna jeho zdroj */
    const en_MZDISK_TARGET check = mzdisk_session_check_target ( mgr, s, path );
    if ( check != MZDISK_TARGET_OK ) {
        s->media_error = mzdisk_dlg_target_reason ( check );
        return MZDSK_RES_INVALID_PARAM;
    }

    char target[MZDISK_MAX_PATH];
    strncpy ( target, path, sizeof ( target ) - 1 );
    target[sizeof ( target ) - 1] = '\0';

    if ( s->media == MZDISK_MEDIA_QD ) {
        if ( !panel_qd_maint_target_ext_ok ( target, s->qd->img.format ) ) {
            s->media_error = SESSION_QD_OTHER_FORMAT_MSGID;
            return MZDSK_RES_FORMAT_ERROR;
        }
        return session_qd_write ( s, target, GENERIC_DRIVER_SAVE_CREATE_MISSING );
    }

    /* DSK: uložit přes dočasně přesměrovaný filename, cesta session zůstane */
    s->disc.filename = target;
    const en_MZDSK_RES res = mzdsk_disc_save ( &s->disc );
    s->disc.filename = s->filepath;
    return res;
}


bool mzdisk_session_close_by_id ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id )
{
    if ( !mgr ) return false;
    int slot = find_slot_by_id ( mgr, id );
    if ( slot < 0 ) return false;

    st_MZDISK_SESSION *session = &mgr->sessions[slot];

    /* bug 2026-12-10-006: disk se nesmí zavřít pod pracovním vláknem úlohy */
    if ( mzdisk_session_is_busy ( session ) ) return false;

    /* dialogy panelů vázané na session zahodit dřív, než slot recykluje jiná session */
    session_release ( session );

    if ( session->has_disk ) {
        mzdsk_disc_close ( &session->disc );
    }
    session_qd_release ( session );
    session->media = MZDISK_MEDIA_EMPTY;
    mzdisk_bg_job_clear ( &session->job );
    mzdisk_bg_job_destroy ( &session->job );
    session->busy_notice_open = false;
    session->is_open = false;
    session->has_disk = false;
    session->is_dirty = false;
    session->is_primary = false;
    session->window_open = false;
    session->id = 0;
    mgr->count--;

    /* pokud jsme zavřeli aktivní session, najít jinou otevřenou */
    if ( mgr->active_id == id ) {
        mgr->active_id = 0;
        for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
            if ( mgr->sessions[i].is_open ) {
                mgr->active_id = mgr->sessions[i].id;
                break;
            }
        }
    }
    return true;
}


bool mzdisk_session_close_disk_by_id ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id )
{
    if ( !mgr ) return false;
    st_MZDISK_SESSION *session = mzdisk_session_get_by_id ( mgr, id );
    if ( !session ) return false;

    /* detached okno: Close Disk zavírá celé okno jako dřív */
    if ( !session->is_primary ) return mzdisk_session_close_by_id ( mgr, id );

    /* bug 2026-12-10-006: disk se nesmí zavřít pod pracovním vláknem úlohy */
    if ( mzdisk_session_is_busy ( session ) ) return false;

    /* hlavní okno (bug 2026-12-10-001): zavřít jen disk, session zůstane
       primární se stejným id a číslem okna ve stavu EMPTY */
    session_release ( session );
    if ( session->has_disk ) {
        mzdsk_disc_close ( &session->disc );
    }
    session_qd_release ( session );
    mzdisk_bg_job_clear ( &session->job );
    mzdisk_bg_job_destroy ( &session->job );
    session_init_empty ( session, id, true, 0 );

    /* akce přišla z hlavního okna: to zůstává aktivní */
    mgr->active_id = id;
    return true;
}


void mzdisk_session_close_all ( st_MZDISK_SESSION_MANAGER *mgr )
{
    /* bug 2026-12-10-006: nejdřív sloučit běžící úlohy, disk se nesmí
       zavřít pod pracovním vláknem (blokuje do konce defragmentace) */
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( mgr->sessions[i].is_open ) {
            mzdisk_bg_job_wait ( &mgr->sessions[i].job );
        }
    }
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( mgr->sessions[i].is_open ) {
            session_release ( &mgr->sessions[i] );
            if ( mgr->sessions[i].has_disk ) {
                mzdsk_disc_close ( &mgr->sessions[i].disc );
            }
            session_qd_release ( &mgr->sessions[i] );
            mgr->sessions[i].media = MZDISK_MEDIA_EMPTY;
            mzdisk_bg_job_clear ( &mgr->sessions[i].job );
            mzdisk_bg_job_destroy ( &mgr->sessions[i].job );
            mgr->sessions[i].busy_notice_open = false;
            mgr->sessions[i].is_open = false;
            mgr->sessions[i].has_disk = false;
            mgr->sessions[i].is_dirty = false;
            mgr->sessions[i].is_primary = false;
            mgr->sessions[i].window_open = false;
            mgr->sessions[i].id = 0;
        }
    }
    mgr->count = 0;
    mgr->active_id = 0;
}


st_MZDISK_SESSION* mzdisk_session_get_active ( st_MZDISK_SESSION_MANAGER *mgr )
{
    int slot = find_slot_by_id ( mgr, mgr->active_id );
    if ( slot < 0 ) return NULL;
    return &mgr->sessions[slot];
}


st_MZDISK_SESSION* mzdisk_session_get_by_id ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id )
{
    int slot = find_slot_by_id ( mgr, id );
    if ( slot < 0 ) return NULL;
    return &mgr->sessions[slot];
}


st_MZDISK_SESSION* mzdisk_session_get_primary ( st_MZDISK_SESSION_MANAGER *mgr )
{
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( mgr->sessions[i].is_open && mgr->sessions[i].is_primary ) {
            return &mgr->sessions[i];
        }
    }
    return NULL;
}


void mzdisk_session_set_active_by_id ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id )
{
    if ( find_slot_by_id ( mgr, id ) >= 0 ) {
        mgr->active_id = id;
    }
}


bool mzdisk_session_take_tab_switch ( st_MZDISK_SESSION *s )
{
    if ( !s ) return false;
    const bool switched = ( s->shown_tab >= 0 && s->shown_tab != s->active_tab );
    s->shown_tab = s->active_tab;
    return switched;
}


void mzdisk_session_reload_panels ( st_MZDISK_SESSION *session )
{
    if ( !session || !session->is_open ) return;
    /* disk patří běžící úloze; panely obnoví mzdisk_session_poll_job() po jejím konci */
    if ( mzdisk_session_is_busy ( session ) ) return;

    /* 0. Dialogy panelů vázané na dosavadní obsah disku zahodit (FS se mohl změnit) */
    session_release ( session );

    /* Quick Disk: modely Info a Directory a jméno okna (DSK knihovny se nevolají) */
    if ( session->media == MZDISK_MEDIA_QD ) {
        panel_qd_load ( &session->qd_dir, session->qd );
        panel_qd_info_load ( &session->qd_info, session->qd );
        session_qd_display_name ( session );
        return;
    }
    if ( !session->has_disk ) return;

    /* 1. Obnovit tracks_rules z aktuálního stavu obrazu */
    if ( session->disc.tracks_rules ) {
        dsk_tools_destroy_track_rules ( session->disc.tracks_rules );
        session->disc.tracks_rules = NULL;
    }
    session->disc.tracks_rules = dsk_tools_get_tracks_rules ( session->disc.handler );

    /* 2. Obnovit identifikaci formátu */
    if ( session->disc.tracks_rules ) {
        session->disc.format = dsk_tools_identformat_from_tracks_rules (
            session->disc.tracks_rules );
    } else {
        session->disc.format = DSK_TOOLS_IDENTFORMAT_UNKNOWN;
    }

    /* 3. Znovu detekovat filesystém */
    mzdsk_detect_filesystem ( &session->disc, &session->detect_result );

    /* 4. Reload všech panelů (mapa před Info: Info bere obsazenost z modelu mapy) */
    panel_map_load ( &session->map_data, &session->disc, &session->detect_result );
    panel_info_load ( &session->info_data, &session->disc, &session->detect_result, &session->map_data );
    session->views_stale = false;
    /* neuložená editace hexu zůstává s odloženým přepočtem a pruhem M3, bez dotazu (M4 D6) */
    panel_hexdump_reload ( &session->hexdump_data, &session->disc );
    const bool all_inv = mzdsk_detect_all_tracks_inverted ( &session->detect_result );
    panel_hexdump_set_fs_inversion ( &session->hexdump_data, &session->disc, all_inv );
    panel_geometry_load ( &session->geometry_data, &session->disc );
    panel_geometry_apply_fs_inversion ( &session->geometry_data, all_inv );
    panel_boot_load ( &session->boot_data, &session->disc, &session->detect_result );

    /* FS-specifická data */
    if ( session->detect_result.type == MZDSK_FS_FSMZ ) {
        panel_fsmz_load ( &session->fsmz_data, &session->disc );
    }
    if ( session->detect_result.type == MZDSK_FS_CPM ) {
        panel_cpm_load ( &session->cpm_data, &session->disc, &session->detect_result );
    }
    if ( session->detect_result.type == MZDSK_FS_MRS ) {
        panel_mrs_load ( &session->mrs_data, &session->detect_result );
    }

    /* 5. Aktualizovat editaci geometrie: ořez výběru stopy a předvyplnění
     * Change Track, Append a Shrink z nové geometrie; otevřený modál Append
     * nebo Shrink si rozepsané hodnoty nechá, otevřené potvrzení Change Track
     * nebo Write Sector IDs se zavře. Výsledková zpráva (result_msg)
     * zůstává zachována. */
    panel_geom_edit_after_reload ( &session->geom_edit_data, &session->geometry_data );

    /* 5a. Reset Raw I/O okna: po Shrink/Append Tracks by zde zůstal
     * zastaralý max_track, block_config a start_sector. Pokud by uživatel
     * neotevřel Raw I/O znovu, jeho Put by se provedl na neplatnou
     * pozici staré geometrie. Audit H-21. */
    panel_raw_io_init ( &session->raw_io_data );

    /* 6. Aktualizovat display_name (FS typ se mohl změnit) */
    const char *name = extract_filename ( session->filepath );
    snprintf ( session->display_name, sizeof ( session->display_name ),
               "%s (%s)", name,
               mzdisk_session_fs_type_str_detail ( &session->detect_result ) );
}


const char* mzdisk_session_fs_type_str ( en_MZDSK_FS_TYPE type )
{
    switch ( type ) {
        case MZDSK_FS_FSMZ:        return "FSMZ";
        case MZDSK_FS_CPM:         return "CP/M";
        case MZDSK_FS_MRS:         return "MRS";
        case MZDSK_FS_BOOT_ONLY:   return N_ ( "Boot only" );
        case MZDSK_FS_UNKNOWN:
        default:                    return N_ ( "Unknown" );
    }
}


const char* mzdisk_session_fs_type_str_detail ( const st_MZDSK_DETECT_RESULT *result )
{
    if ( !result ) return N_ ( "Unknown" );

    switch ( result->type ) {
        case MZDSK_FS_FSMZ:        return "FSMZ";
        case MZDSK_FS_CPM:
            switch ( result->cpm_format ) {
                case MZDSK_CPM_FORMAT_HD:     return "CP/M HD";
                case MZDSK_CPM_FORMAT_PCPM80:
                case MZDSK_CPM_FORMAT_PCPM80_10: return "P-CP/M80";
                default:                      return "CP/M SD";
            }
        case MZDSK_FS_MRS:         return "MRS";
        case MZDSK_FS_BOOT_ONLY:   return N_ ( "Boot only" );
        case MZDSK_FS_UNKNOWN:
        default:                    return N_ ( "Unknown" );
    }
}


void mzdisk_session_set_last_op ( st_MZDISK_SESSION *session, en_LAST_OP_STATUS status, const char *msgid )
{
    mzdisk_session_set_last_op_count ( session, status, msgid, -1, -1, -1 );
}


void mzdisk_session_set_last_op_count ( st_MZDISK_SESSION *session, en_LAST_OP_STATUS status,
                                        const char *msgid, int count, int done, int total )
{
    if ( !session || !msgid ) return;
    session->last_op_status = status;
    strncpy ( session->last_op_msg, msgid, sizeof ( session->last_op_msg ) - 1 );
    session->last_op_msg[sizeof ( session->last_op_msg ) - 1] = '\0';
    session->last_op_count = count;
    session->last_op_count_kind = LAST_OP_COUNT_FILES_WITH_ERRORS;
    session->last_op_done = done;
    session->last_op_total = total;
    session->last_op_seq++;
}


void mzdisk_session_set_last_op_findings ( st_MZDISK_SESSION *session, const char *msgid, int count )
{
    if ( !session || !msgid ) return;
    mzdisk_session_set_last_op_count ( session, LAST_OP_WARN, msgid, count, -1, -1 );
    session->last_op_count_kind = LAST_OP_COUNT_FINDINGS;
}


int mzdisk_session_load_findings ( const st_MZDISK_SESSION *session )
{
    if ( !session || !session->has_disk || !session->info_data.is_loaded ) return 0;
    return ( session->info_data.unformatted_tracks > 0 ) ? 1 : 0;
}


void mzdisk_session_set_last_op_loaded ( st_MZDISK_SESSION *session, const char *msgid )
{
    if ( !session || !msgid ) return;
    const int findings = mzdisk_session_load_findings ( session );
    if ( findings > 0 ) {
        mzdisk_session_set_last_op_findings ( session, msgid, findings );
    } else {
        mzdisk_session_set_last_op ( session, LAST_OP_OK, msgid );
    }
}


void mzdisk_session_last_op_text ( const st_MZDISK_SESSION *session, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !session ) return;

    /* gettext("") by vrátil hlavičku katalogu, prázdný název proto nepřekládat */
    const char *op = ( session->last_op_msg[0] != '\0' ) ? _ ( session->last_op_msg ) : "";
    switch ( session->last_op_status ) {
        case LAST_OP_OK:
        case LAST_OP_FAILED: {
            const char *res = ( session->last_op_status == LAST_OP_OK ) ? _ ( "OK" ) : _ ( "FAILED" );
            if ( session->last_op_done >= 0 && session->last_op_total >= 0 ) {
                snprintf ( buf, size, "%s (%d/%d) - %s", op, session->last_op_done,
                           session->last_op_total, res );
            } else {
                snprintf ( buf, size, "%s - %s", op, res );
            }
            break;
        }
        case LAST_OP_WARN: {
            const int n = ( session->last_op_count > 0 ) ? session->last_op_count : 0;
            char found[96];
            if ( session->last_op_count_kind == LAST_OP_COUNT_FINDINGS ) {
                snprintf ( found, sizeof ( found ), ngettext ( "%d finding", "%d findings", (unsigned long) n ), n );
            } else {
                snprintf ( found, sizeof ( found ),
                           ngettext ( "%d file with errors", "%d files with errors", (unsigned long) n ), n );
            }
            snprintf ( buf, size, "%s - %s", op, found );
            break;
        }
        case LAST_OP_NONE:
        default:
            break;
    }
}


bool mzdisk_session_show_in_dir ( st_MZDISK_SESSION *s )
{
    if ( !s || !s->has_disk || !s->map_data.has_selection ) return false;

    const st_PANEL_MAP_FILE_KEY *k = &s->map_data.selection;
    bool found;
    switch ( s->detect_result.type ) {
        case MZDSK_FS_FSMZ: found = panel_fsmz_reveal ( &s->fsmz_data, k->id ); break;
        case MZDSK_FS_CPM:  found = panel_cpm_reveal ( &s->cpm_data, k->user, k->name ); break;
        case MZDSK_FS_MRS:  found = panel_mrs_reveal ( &s->mrs_data, k->id ); break;
        default:            return false;
    }

    /* bez znovunačtení adresáře: reload by zahodil Check, hromadný Get i dialogy */
    if ( !found ) {
        mzdisk_session_set_last_op ( s, LAST_OP_FAILED, N_ ( "File not found in the directory listing" ) );
    }
    s->active_tab = MZDISK_TAB_FS_DIR;
    return found;
}


bool mzdisk_session_hex_request ( st_MZDISK_SESSION *s, en_HEXDUMP_PENDING kind )
{
    if ( !s ) return false;
    bool waits = false;
    if ( s->media == MZDISK_MEDIA_QD ) {
        en_PANEL_QD_HEX_PENDING qk;
        switch ( kind ) {
            case HEXDUMP_PENDING_OPEN:   qk = PANEL_QD_HEX_PENDING_OPEN; break;
            case HEXDUMP_PENDING_RELOAD: qk = PANEL_QD_HEX_PENDING_RELOAD; break;
            case HEXDUMP_PENDING_CLOSE:  qk = PANEL_QD_HEX_PENDING_CLOSE; break;
            case HEXDUMP_PENDING_EXIT:   qk = PANEL_QD_HEX_PENDING_EXIT; break;
            default: return false;
        }
        waits = panel_qd_hex_request ( &s->qd_hex, qk, -1 );
    } else if ( s->has_disk ) {
        /* zavření a ukončení čekající akci jiného druhu nepřepíšou (bug 2026-12-13-002) */
        const bool keeps = kind == HEXDUMP_PENDING_CLOSE || kind == HEXDUMP_PENDING_EXIT;
        waits = ( keeps && s->hexdump_data.pending != HEXDUMP_PENDING_NONE )
                || panel_hexdump_request_replace ( &s->hexdump_data, kind );
    }
    if ( waits ) s->active_tab = MZDISK_TAB_HEXDUMP;
    return waits;
}


bool mzdisk_session_hex_open_waits ( const st_MZDISK_SESSION *s )
{
    if ( !s ) return false;
    if ( s->media == MZDISK_MEDIA_QD ) return s->qd_hex.pending == PANEL_QD_HEX_PENDING_OPEN;
    return s->hexdump_data.pending == HEXDUMP_PENDING_OPEN;
}


bool mzdisk_session_request_tab ( st_MZDISK_SESSION *s, int tab )
{
    if ( !s ) return false;
    if ( s->media == MZDISK_MEDIA_QD && tab != MZDISK_TAB_HEXDUMP
         && panel_qd_hex_request ( &s->qd_hex, PANEL_QD_HEX_PENDING_TAB, tab ) ) {
        s->active_tab = MZDISK_TAB_HEXDUMP;
        return false;
    }
    s->active_tab = tab;
    return true;
}


void mzdisk_session_note_write ( st_MZDISK_SESSION *session )
{
    if ( !session ) return;
    session->is_dirty = true;
    panel_cpm_check_invalidate ( &session->cpm_data );
    /* pohledy (Block Map, Info, Boot Sector, Hexdump) se přepočítají při příštím zobrazení (bug 2026-12-11-001, D5) */
    session->views_stale = true;
    /* Quick Disk: Info (volné místo) hned z dokumentu, pohledy DSK se nepočítají */
    if ( session->media == MZDISK_MEDIA_QD ) panel_qd_info_load ( &session->qd_info, session->qd );
}


bool mzdisk_session_views_frame ( st_MZDISK_SESSION *s, bool views_visible )
{
    if ( !s || !s->is_open || !s->has_disk ) return false;

    if ( !views_visible ) {
        /* zápis adresářového panelu session nevidí: přepočet při příštím zobrazení */
        s->views_stale = true;
        return false;
    }

    /* během úlohy patří disk pracovnímu vláknu; příznak počká na poll_job */
    if ( mzdisk_session_is_busy ( s ) ) return false;

    if ( !s->views_stale ) {
        /* odložený přepočet Hexdumpu se dožene, jakmile editace nemá změny */
        if ( s->hexdump_data.refresh_pending ) panel_hexdump_refresh ( &s->hexdump_data, &s->disc );
        return false;
    }

    /* mapa před Info: Info bere obsazenost z modelu mapy (D5) */
    panel_map_load ( &s->map_data, &s->disc, &s->detect_result );
    panel_info_load ( &s->info_data, &s->disc, &s->detect_result, &s->map_data );
    panel_boot_load ( &s->boot_data, &s->disc, &s->detect_result );
    panel_hexdump_refresh ( &s->hexdump_data, &s->disc );
    s->views_stale = false;
    return true;
}


void mzdisk_session_format_window_title ( const st_MZDISK_SESSION *session,
                                           char *buf, size_t size )
{
    if ( buf == NULL || size == 0 ) return;

    /* Prefix bez session: aplikace s verzí. */
    if ( session == NULL ) {
        snprintf ( buf, size, "mzdisk v%s", MZDISK_VERSION );
        return;
    }

    /* Primární má jen "mzdisk vX.Y.Z" (bez #0), detached má "mzdisk #N". */
    char prefix[64];
    if ( session->is_primary ) {
        snprintf ( prefix, sizeof ( prefix ), "mzdisk v%s", MZDISK_VERSION );
    } else {
        snprintf ( prefix, sizeof ( prefix ), "mzdisk #%d",
                   session->window_number );
    }

    /* Médium: prefix + " - name.dsk", Quick Disk navíc formát " (QDF)". Bez média jen prefix. */
    if ( mzdisk_session_has_media ( session ) && session->filepath[0] != '\0' ) {
        const char *name = extract_filename ( session->filepath );
        if ( session->media == MZDISK_MEDIA_QD ) {
            snprintf ( buf, size, "%s - %s (%s)", prefix, name, mzdisk_session_qd_format_str ( session ) );
        } else {
            snprintf ( buf, size, "%s - %s", prefix, name );
        }
    } else {
        snprintf ( buf, size, "%s", prefix );
    }
}


bool mzdisk_session_has_fs_panels ( const st_MZDISK_SESSION *s )
{
    /* FS panely DSK; Quick Disk má vlastní sloty (mzdisk_frame_tab_available_media()) */
    if ( s == NULL || !s->has_disk ) return false;
    switch ( s->detect_result.type ) {
        case MZDSK_FS_FSMZ: return s->fsmz_data.is_loaded;
        case MZDSK_FS_CPM:  return s->cpm_data.is_loaded;
        case MZDSK_FS_MRS:  return s->mrs_data.is_loaded;
        default:            return false;
    }
}


bool mzdisk_session_has_media ( const st_MZDISK_SESSION *s )
{
    return s != NULL && s->is_open && s->media != MZDISK_MEDIA_EMPTY;
}


const char *mzdisk_session_media_error ( const st_MZDISK_SESSION *s )
{
    return s ? s->media_error : NULL;
}


const char *mzdisk_session_qd_format_str ( const st_MZDISK_SESSION *s )
{
    if ( !s || s->media != MZDISK_MEDIA_QD || !s->qd ) return "";
    return ( s->qd->img.format == QD_FORMAT_QDF ) ? "QDF" : "MZQ";
}


const char *mzdisk_session_save_error_detail ( const st_MZDISK_SESSION *s )
{
    if ( !s ) return "";
    if ( s->media == MZDISK_MEDIA_QD ) return s->qd_save_error;
    return mzdsk_disc_save_error_detail ( &s->disc );
}


const char *mzdisk_session_rescue_path ( const st_MZDISK_SESSION *s )
{
    if ( !s ) return NULL;
    if ( s->media == MZDISK_MEDIA_QD ) return generic_driver_rescue_path ( &s->qd_rescue );
    return mzdsk_disc_rescue_path ( &s->disc );
}


bool mzdisk_session_rescue_is_current ( const st_MZDISK_SESSION *s )
{
    if ( !s ) return false;
    if ( s->media == MZDISK_MEDIA_QD ) {
        return s->qd_rescue.path != NULL && s->qd_rescue.fail_phase >= GENERIC_DRIVER_SAVE_PHASE_ORIG_OPEN
               && s->qd_rescue.fail_phase < GENERIC_DRIVER_SAVE_PHASE_COUNT;
    }
    return mzdsk_disc_rescue_is_current ( &s->disc );
}


void mzdisk_session_request_pending_open ( st_MZDISK_SESSION *s, const char *path )
{
    if ( !s || !path || path[0] == '\0' ) return;
    strncpy ( s->pending_open_path, path, sizeof ( s->pending_open_path ) - 1 );
    s->pending_open_path[sizeof ( s->pending_open_path ) - 1] = '\0';
    s->pending_close = false;
}


void mzdisk_session_request_pending_close ( st_MZDISK_SESSION *s )
{
    if ( !s ) return;
    s->pending_close = true;
    s->pending_open_path[0] = '\0';
}


void mzdisk_session_cancel_pending ( st_MZDISK_SESSION *s )
{
    if ( !s ) return;
    s->pending_close = false;
    s->pending_open_path[0] = '\0';
}


en_MZDISK_PENDING_ACTION mzdisk_session_take_pending ( st_MZDISK_SESSION *s, char *path, size_t path_size )
{
    if ( !s ) return MZDISK_PENDING_NONE;

    en_MZDISK_PENDING_ACTION action = MZDISK_PENDING_NONE;
    if ( s->pending_open_path[0] != '\0' ) {
        action = MZDISK_PENDING_OPEN;
        if ( path && path_size > 0 ) {
            strncpy ( path, s->pending_open_path, path_size - 1 );
            path[path_size - 1] = '\0';
        }
    } else if ( s->pending_close ) {
        action = MZDISK_PENDING_CLOSE;
    }
    mzdisk_session_cancel_pending ( s );
    return action;
}


bool mzdisk_session_unsaved_waits ( const st_MZDISK_SESSION *s )
{
    return s && s->save_ask == MZDISK_SAVE_ASK_NONE && ( s->pending_close || s->pending_open_path[0] != '\0' );
}


en_MZDISK_SAVE_STEP mzdisk_session_save_or_ask ( const st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *s,
                                                 en_MZDISK_SAVE_ASK why, en_MZDSK_RES *res )
{
    const en_MZDSK_RES r = mzdisk_session_save ( s );
    if ( res ) *res = r;
    if ( r == MZDSK_RES_OK ) return MZDISK_SAVE_STEP_SAVED;
    if ( !mzdisk_session_save_refused ( s ) ) return MZDISK_SAVE_STEP_FAILED;
    s->save_ask = why;
    s->save_ask_elsewhere = path_open_elsewhere ( mgr, s, s->filepath );
    s->last_save_error[0] = '\0';
    return MZDISK_SAVE_STEP_ASKED;
}


st_MZDISK_SESSION *mzdisk_session_save_ask_first ( st_MZDISK_SESSION_MANAGER *mgr )
{
    for ( int i = 0; mgr && i < MZDISK_MAX_SESSIONS; i++ ) {
        st_MZDISK_SESSION *s = &mgr->sessions[i];
        if ( s->is_open && s->save_ask != MZDISK_SAVE_ASK_NONE ) return s;
    }
    return NULL;
}


st_MZDISK_SAVE_ANSWERED mzdisk_session_save_answer ( st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *s,
                                                     en_MZDISK_SAVE_ANSWER answer )
{
    st_MZDISK_SAVE_ANSWERED out;
    memset ( &out, 0, sizeof ( out ) );
    out.res = MZDSK_RES_OK;
    out.why = s ? (en_MZDISK_SAVE_ASK) s->save_ask : MZDISK_SAVE_ASK_NONE;
    if ( out.why == MZDISK_SAVE_ASK_NONE ) return out;
    s->save_ask = MZDISK_SAVE_ASK_NONE;

    if ( answer == MZDISK_SAVE_ANSWER_OVERWRITE ) {
        out.tried = true;
        out.res = mzdisk_session_save_overwrite ( s );
        out.run_pending = ( out.res == MZDSK_RES_OK && ( s->pending_close || s->pending_open_path[0] != '\0' ) );
        return out;
    }

    out.open_save_as = ( answer == MZDISK_SAVE_ANSWER_SAVE_AS );
    mzdisk_session_cancel_pending ( s );
    if ( out.why == MZDISK_SAVE_ASK_EXIT ) {
        out.cancel_exit = true;
        for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
            st_MZDISK_SESSION *o = &mgr->sessions[i];
            if ( o->save_ask == MZDISK_SAVE_ASK_EXIT ) o->save_ask = MZDISK_SAVE_ASK_NONE;
        }
    }
    return out;
}


/* Argumenty funkcí úloh se kopírují do pevného bufferu úlohy. */
_Static_assert ( sizeof ( st_PANEL_FSMZ_DEFRAG_ARGS ) <= MZDISK_BG_JOB_ARGS_MAX, "FSMZ defrag args" );
_Static_assert ( sizeof ( st_PANEL_CPM_DEFRAG_ARGS ) <= MZDISK_BG_JOB_ARGS_MAX, "CP/M defrag args" );
_Static_assert ( sizeof ( st_PANEL_MRS_DEFRAG_ARGS ) <= MZDISK_BG_JOB_ARGS_MAX, "MRS defrag args" );


bool mzdisk_session_is_busy ( st_MZDISK_SESSION *s )
{
    if ( !s ) return false;
    return mzdisk_bg_job_is_running ( &s->job );
}


bool mzdisk_session_any_busy ( st_MZDISK_SESSION_MANAGER *mgr )
{
    if ( !mgr ) return false;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( mgr->sessions[i].is_open && mzdisk_session_is_busy ( &mgr->sessions[i] ) ) return true;
    }
    return false;
}


bool mzdisk_session_exit_must_wait ( st_MZDISK_SESSION_MANAGER *mgr )
{
    if ( mzdisk_session_any_busy ( mgr ) || mzdisk_session_save_ask_first ( mgr ) ) return true;
    for ( int i = 0; mgr && i < MZDISK_MAX_SESSIONS; i++ ) {
        const st_MZDISK_SESSION *s = &mgr->sessions[i];
        if ( !s->is_open ) continue;
        if ( s->media == MZDISK_MEDIA_QD ? s->qd_hex.pending != PANEL_QD_HEX_PENDING_NONE
                                         : s->hexdump_data.pending != HEXDUMP_PENDING_NONE ) return true;
    }
    return false;
}


bool mzdisk_session_start_defrag ( st_MZDISK_SESSION *s )
{
    if ( !s || !s->is_open || !s->has_disk ) return false;
    if ( mzdisk_session_is_busy ( s ) ) return false;

    mzdisk_bg_job_fn_t fn = NULL;
    st_PANEL_FSMZ_DEFRAG_ARGS fsmz_args;
    st_PANEL_CPM_DEFRAG_ARGS cpm_args;
    st_PANEL_MRS_DEFRAG_ARGS mrs_args;
    const void *args = NULL;
    size_t args_size = 0;

    switch ( s->detect_result.type ) {
        case MZDSK_FS_FSMZ:
            memset ( &fsmz_args, 0, sizeof ( fsmz_args ) );
            /* počet položek adresáře FSMZ (63), ne kapacita tabulky panelu */
            fsmz_args.dir_items = FSMZ_MAX_DIR_ITEMS;
            fn = panel_fsmz_defrag_job;
            args = &fsmz_args;
            args_size = sizeof ( fsmz_args );
            break;
        case MZDSK_FS_CPM:
            memset ( &cpm_args, 0, sizeof ( cpm_args ) );
            cpm_args.dpb = s->detect_result.cpm_dpb;
            fn = panel_cpm_defrag_job;
            args = &cpm_args;
            args_size = sizeof ( cpm_args );
            break;
        case MZDSK_FS_MRS:
            memset ( &mrs_args, 0, sizeof ( mrs_args ) );
            mrs_args.fat_block = s->detect_result.mrs_config.fat_block;
            fn = panel_mrs_defrag_job;
            args = &mrs_args;
            args_size = sizeof ( mrs_args );
            break;
        default:
            return false;
    }

    /* Raw I/O čte disk: okno zavřít dřív, než ho převezme pracovní vlákno */
    panel_raw_io_init ( &s->raw_io_data );

    return mzdisk_bg_job_start ( &s->job, MZDISK_MAINT_OP_DEFRAG, fn, &s->disc, args, args_size );
}


bool mzdisk_session_poll_job ( st_MZDISK_SESSION *s )
{
    if ( !s || !s->is_open ) return false;

    const bool merged = mzdisk_bg_job_poll ( &s->job );
    if ( merged ) {
        /* i neúspěšná úloha mohla obraz částečně změnit */
        s->is_dirty = true;
        mzdisk_session_reload_panels ( s );
    }

    /* Úloha neběží: stav a výsledek čte jen UI vlákno, zámek netřeba. */
    if ( !mzdisk_bg_job_is_running ( &s->job )
         && s->job.state == MZDISK_BG_DONE && !s->job.reported ) {
        const bool failed = ( s->job.result != MZDSK_RES_OK );
        mzdisk_session_set_last_op ( s, failed ? LAST_OP_FAILED : LAST_OP_OK,
                                     mzdisk_maint_op_name ( s->job.op ) );
        s->job.reported = true;
        /* neúspěšný Repair nebo Format mohl obraz částečně přepsat (defragmentaci
           pokrylo sloučení výše); reload_panels výsledek údržby nemaže */
        if ( failed && ( s->job.op == MZDISK_MAINT_OP_REPAIR || s->job.op == MZDISK_MAINT_OP_FORMAT ) ) {
            s->is_dirty = true;
            mzdisk_session_reload_panels ( s );
        }
    }
    return merged;
}
