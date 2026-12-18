/**
 * @file save_flow_imgui.cpp
 * @brief Implementace dotazů při ukládání více oken (save_flow_imgui.h).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "save_flow_imgui.h"

#include <cstdio>
#include <cstring>

#include "libs/uikit/ui_table_tool.h"

#include "dialogs.h"
#include "dialogs_imgui.h"
#include "i18n.h"


const char *mzdisk_save_flow_file_name ( const st_MZDISK_SESSION *s )
{
    if ( !s ) return "";
    if ( s->filepath[0] == '\0' ) return _ ( s->display_name );
    const char *name = strrchr ( s->filepath, '/' );
    const char *bs = strrchr ( s->filepath, '\\' );
    if ( bs && ( !name || bs > name ) ) name = bs;
    return name ? name + 1 : s->filepath;
}


/**
 * @brief Vypíše neúspěšné uložení disku na stderr (důvod, detail a cesta obnovovací kopie).
 *
 * Formát odpovídá CLI: `Error saving disk: <důvod>[: <detail>]` a je-li
 * obnovovací kopie, druhý řádek s cestou; věta podle
 * mzdisk_session_rescue_is_current() (aktuální kopie, nebo starší kopie bez
 * posledních změn). Detail a cesta se berou jen pro `MZDSK_RES_DSK_ERROR`
 * (u ostatních kódů mohou patřit staršímu pokusu); platí pro DSK i Quick Disk
 * (mzdisk_session_save_error_detail(), mzdisk_session_rescue_path()). Důvod
 * session (mzdisk_session_media_error()) má přednost před kódem.
 *
 * @param s   Session, jejíž disk se ukládal (nesmí být NULL).
 * @param res Kód chyby z mzdisk_session_save() / mzdisk_session_save_as().
 */
static void print_save_error_stderr ( const st_MZDISK_SESSION *s, en_MZDSK_RES res )
{
    const char *media_reason = mzdisk_session_media_error ( s );
    if ( media_reason ) {
        fprintf ( stderr, "Error saving disk: %s\n", media_reason );
        return;
    }
    if ( res != MZDSK_RES_DSK_ERROR ) {
        fprintf ( stderr, "Error saving disk: %s\n", mzdsk_get_error ( res ) );
        return;
    }
    const char *detail = mzdisk_session_save_error_detail ( s );
    const char *rescue = mzdisk_session_rescue_path ( s );
    fprintf ( stderr, "Error saving disk: %s%s%s\n", mzdsk_get_error ( res ),
              ( detail && detail[0] ) ? ": " : "", detail ? detail : "" );
    if ( rescue ) {
        if ( mzdisk_session_rescue_is_current ( s ) ) {
            fprintf ( stderr, "A complete copy of the modified image was saved to: %s\n", rescue );
        } else {
            fprintf ( stderr, "A complete copy from an earlier failed save (without the latest changes) is at: %s\n",
                      rescue );
        }
    }
}


void mzdisk_save_flow_report_error ( st_MZDISK_SESSION *s, en_MZDSK_RES res, const char *op_name,
                                     const char *file, const char *note )
{
    const char *target = file ? file : s->filepath;
    const char *note_msgid = note ? note : N_ ( "The disk stays open with unsaved changes." );
    print_save_error_stderr ( s, res );
    mzdisk_session_set_last_op ( s, LAST_OP_FAILED, op_name );
    const char *media_reason = mzdisk_session_media_error ( s );
    if ( media_reason ) {
        mzdisk_dlg_error_set_reason ( &s->error_dialog, N_ ( "Save failed" ), target, media_reason, note_msgid );
        return;
    }
    if ( res == MZDSK_RES_DSK_ERROR ) {
        char text[MZDISK_DLG_REASON_MAX];
        mzdisk_dlg_save_failure_text ( text, sizeof ( text ), res,
                                       mzdisk_session_save_error_detail ( s ),
                                       mzdisk_session_rescue_path ( s ),
                                       mzdisk_session_rescue_is_current ( s ) );
        mzdisk_dlg_error_set_text ( &s->error_dialog, N_ ( "Save failed" ), target, text, note_msgid );
        return;
    }
    mzdisk_dlg_error_set_res ( &s->error_dialog, N_ ( "Save failed" ), target, res, note_msgid );
}


/**
 * @brief Spočítá okna s neuloženým médiem.
 * @param mgr Správce session.
 * @return Počet oken.
 */
static int count_dirty_sessions ( const st_MZDISK_SESSION_MANAGER *mgr )
{
    int n = 0;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( mzdisk_session_has_media ( &mgr->sessions[i] ) && mgr->sessions[i].is_dirty ) n++;
    }
    return n;
}


/**
 * @brief Zapíše výsledek uložení z modálu neuložených změn do last_save_error a stavového řádku.
 *
 * Chyba se neukazuje chybovým modálem, ale v patičce modálu, ze kterého
 * uložení vyšlo (modál zůstane otevřený a uživatel může zvolit jinou akci).
 * Při `MZDSK_RES_DSK_ERROR` text nese i detail knihovny a cestu obnovovací
 * kopie (mzdisk_dlg_save_failure_text()); na stderr jde stejný detail
 * a cesta kopie jako u mzdisk_save_flow_report_error() (print_save_error_stderr()).
 *
 * @param s   Session s otevřeným diskem.
 * @param res Výsledek uložení; při chybě text v s->last_save_error a last_op FAILED.
 */
static void note_modal_save_result ( st_MZDISK_SESSION *s, en_MZDSK_RES res )
{
    if ( res != MZDSK_RES_OK ) {
        print_save_error_stderr ( s, res );
        mzdisk_session_set_last_op ( s, LAST_OP_FAILED, N_ ( "Save" ) );
        char text[MZDISK_DLG_REASON_MAX];
        const bool dsk_err = ( res == MZDSK_RES_DSK_ERROR );
        mzdisk_dlg_save_failure_text ( text, sizeof ( text ), res,
                                       dsk_err ? mzdisk_session_save_error_detail ( s ) : NULL,
                                       dsk_err ? mzdisk_session_rescue_path ( s ) : NULL,
                                       dsk_err && mzdisk_session_rescue_is_current ( s ) );
        snprintf ( s->last_save_error, sizeof ( s->last_save_error ), "%s: %s", _ ( "Save failed" ), text );
        return;
    }
    mzdisk_session_set_last_op ( s, LAST_OP_OK, N_ ( "Save" ) );
    s->last_save_error[0] = '\0';
}


/**
 * @brief Uloží disk session z modálu neuložených změn (#2 nebo #3).
 *
 * @param f   Stav (správce session).
 * @param s   Session s otevřeným diskem.
 * @param why MZDISK_SAVE_ASK_PENDING (#2) nebo MZDISK_SAVE_ASK_EXIT (#3).
 * @return MZDISK_SAVE_STEP_SAVED; MZDISK_SAVE_STEP_FAILED = chyba
 *         (note_modal_save_result()); MZDISK_SAVE_STEP_ASKED = soubor se na
 *         disku změnil, dotaz otevře changed_modal().
 */
static en_MZDISK_SAVE_STEP save_from_unsaved_modal ( const st_MZDISK_SAVE_FLOW *f, st_MZDISK_SESSION *s,
                                                    en_MZDISK_SAVE_ASK why )
{
    en_MZDSK_RES res = MZDSK_RES_OK;
    const en_MZDISK_SAVE_STEP step = mzdisk_session_save_or_ask ( f->mgr, s, why, &res );
    if ( step != MZDISK_SAVE_STEP_ASKED ) note_modal_save_result ( s, res );
    return step;
}


/**
 * @brief Chyby uložení, které měl ukázat seznam při ukončení, převede do chybových modálů jejich oken.
 *
 * Volá se, když dotaz na změněný soubor ukončení zrušil (Cancel, Save As...):
 * dotaz má přednost před seznamem, takže chyby ostatních oken (i s cestou
 * obnovovací kopie) ještě nikdo neviděl. Okno, které samo čeká v modálu
 * neuložených změn, má chybu v jeho patičce a nechá si ji.
 *
 * @param f Stav.
 * @post U převedených oken je last_save_error "", error_dialog otevřený, raise_errors true
 *       a errors_frame je tento snímek.
 */
static void move_errors_to_windows ( st_MZDISK_SAVE_FLOW *f )
{
    /* last_save_error začíná titulkem modálu (note_modal_save_result()) */
    char prefix[128];
    snprintf ( prefix, sizeof ( prefix ), "%s: ", _ ( "Save failed" ) );
    const size_t len = strlen ( prefix );
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        st_MZDISK_SESSION *s = &f->mgr->sessions[i];
        if ( !mzdisk_session_has_media ( s ) || s->last_save_error[0] == '\0' ) continue;
        if ( mzdisk_session_unsaved_waits ( s ) ) continue;
        const char *text = s->last_save_error;
        if ( strncmp ( text, prefix, len ) == 0 ) text += len;
        mzdisk_dlg_error_set_text ( &s->error_dialog, N_ ( "Save failed" ), s->filepath, text,
                                    N_ ( "The disk stays open with unsaved changes." ) );
        s->last_save_error[0] = '\0';
        f->raise_errors = true;
        f->errors_frame = ImGui::GetFrameCount ();
    }
}


/**
 * @brief Dotaz, zda přepsat soubor, který se na disku od načtení změnil (mzdisk_save_flow_session_modals()).
 *
 * ID modálu obsahuje id session, takže dotazy dvou oken nemají společné okno
 * ImGui ani tlačítka (recenze C1; druhá pojistka je ve vrstvě dialogů).
 *
 * @param f Stav.
 * @param s Session okna; nesmí být NULL.
 * @pre Uvnitř okna session, UI vlákno.
 * @post Session mohla být zavřena (apply_pending); volající ověří s->is_open.
 */
static void changed_modal ( st_MZDISK_SAVE_FLOW *f, st_MZDISK_SESSION *s )
{
    char id[48];
    snprintf ( id, sizeof ( id ), "file_changed_%llu", (unsigned long long) s->id );
    bool open = ( mzdisk_session_save_ask_first ( f->mgr ) == s );
    const int r = mzdisk_dlg_file_changed ( id, &open, mzdisk_save_flow_file_name ( s ),
                                            s->save_ask_elsewhere );
    if ( r == MZDISK_DLG_CHANGED_PENDING ) return;

    const en_MZDISK_SAVE_ANSWER answer = ( r == MZDISK_DLG_CHANGED_OVERWRITE ) ? MZDISK_SAVE_ANSWER_OVERWRITE
                                         : ( r == MZDISK_DLG_CHANGED_SAVE_AS ) ? MZDISK_SAVE_ANSWER_SAVE_AS
                                                                               : MZDISK_SAVE_ANSWER_CANCEL;
    const st_MZDISK_SAVE_ANSWERED a = mzdisk_session_save_answer ( f->mgr, s, answer );
    if ( a.cancel_exit ) {
        f->pending_exit = false;
        move_errors_to_windows ( f );
    }
    if ( a.tried ) {
        if ( a.res != MZDSK_RES_OK && a.why == MZDISK_SAVE_ASK_SAVE ) {
            mzdisk_save_flow_report_error ( s, a.res, N_ ( "Save" ) );
        } else {
            note_modal_save_result ( s, a.res );
        }
    }
    /* ukončení pokračuje: další tázané okno, nebo hlavní okno se seznamem zbylých disků */
    if ( a.why == MZDISK_SAVE_ASK_EXIT && !a.cancel_exit ) {
        st_MZDISK_SESSION *next = mzdisk_session_save_ask_first ( f->mgr );
        f->raise_window ( next ? next : mzdisk_session_get_primary ( f->mgr ) );
    }
    if ( a.open_save_as ) f->open_save_as ( s );
    if ( a.run_pending ) f->apply_pending ( s );
}


void mzdisk_save_flow_session_modals ( st_MZDISK_SAVE_FLOW *f, st_MZDISK_SESSION *s )
{
    char text[MZDISK_MAX_PATH + 128];

    /* #2 neuložené změny před zavřením disku nebo otevřením jiného */
    bool unsaved_open = mzdisk_session_unsaved_waits ( s );
    snprintf ( text, sizeof ( text ), _ ( "Disk \"%s\" has unsaved changes." ), mzdisk_save_flow_file_name ( s ) );
    const int ur = mzdisk_dlg_unsaved ( "session_unsaved", &unsaved_open, _ ( "Unsaved Changes" ), text, NULL, NULL,
                                        0, _L ( "Don't Save" ), _L ( "Save" ), s->last_save_error );
    if ( ur == MZDISK_DLG_UNSAVED_CANCEL ) {
        mzdisk_session_cancel_pending ( s );
        s->last_save_error[0] = '\0';
    } else if ( ur == MZDISK_DLG_UNSAVED_DISCARD || ur == MZDISK_DLG_UNSAVED_SAVE ) {
        if ( ur == MZDISK_DLG_UNSAVED_DISCARD
             || save_from_unsaved_modal ( f, s, MZDISK_SAVE_ASK_PENDING ) == MZDISK_SAVE_STEP_SAVED ) {
            s->last_save_error[0] = '\0';
            /* Save nechává modál otevřený: zavřít ho dřív, než akce session případně zruší */
            if ( ur == MZDISK_DLG_UNSAVED_SAVE ) {
                unsaved_open = false;
                (void) mzdisk_dlg_unsaved ( "session_unsaved", &unsaved_open, _ ( "Unsaved Changes" ), text, NULL,
                                            NULL, 0, _L ( "Don't Save" ), _L ( "Save" ), NULL );
            }
            f->apply_pending ( s );
            if ( !s->is_open ) return;
        }
    }

    changed_modal ( f, s );
}


void mzdisk_save_flow_exit_modal ( st_MZDISK_SAVE_FLOW *f, bool *running )
{
    if ( f->pending_exit && count_dirty_sessions ( f->mgr ) == 0 ) {
        /* Nic k uložení - exit může proběhnout. */
        f->pending_exit = false;
        *running = false;
    }

    const char *items[MZDISK_MAX_SESSIONS];
    const char *errors[MZDISK_MAX_SESSIONS];
    int n = 0;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        st_MZDISK_SESSION *s = &f->mgr->sessions[i];
        if ( !mzdisk_session_has_media ( s ) || !s->is_dirty ) continue;
        items[n] = mzdisk_save_flow_file_name ( s );
        errors[n] = s->last_save_error;
        n++;
    }

    bool open = f->pending_exit && !mzdisk_session_save_ask_first ( f->mgr );
    const int r = mzdisk_dlg_unsaved ( "exit_unsaved", &open, _ ( "Unsaved Changes" ),
                                       _ ( "These disks have unsaved changes:" ), items, errors, n,
                                       _L ( "Discard All" ), _L ( "Save All" ), NULL );
    if ( r == MZDISK_DLG_UNSAVED_CANCEL ) {
        /* chyby uložení už nejsou relevantní */
        for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) f->mgr->sessions[i].last_save_error[0] = '\0';
        f->pending_exit = false;
    } else if ( r == MZDISK_DLG_UNSAVED_DISCARD ) {
        f->pending_exit = false;
        *running = false;
    } else if ( r == MZDISK_DLG_UNSAVED_SAVE ) {
        bool all_ok = true;
        for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
            st_MZDISK_SESSION *s = &f->mgr->sessions[i];
            if ( !mzdisk_session_has_media ( s ) || !s->is_dirty ) continue;
            if ( save_from_unsaved_modal ( f, s, MZDISK_SAVE_ASK_EXIT ) != MZDISK_SAVE_STEP_SAVED ) all_ok = false;
        }
        f->raise_window ( mzdisk_session_save_ask_first ( f->mgr ) );
        if ( all_ok ) {
            f->pending_exit = false;
            *running = false;
        }
    }
}


void mzdisk_save_flow_error_modal ( st_MZDISK_SAVE_FLOW *f, st_MZDISK_SESSION *s )
{
    if ( f->raise_errors && s->error_dialog.open ) {
        const st_MZDISK_SESSION *turn = f->error_id ? mzdisk_session_get_by_id ( f->mgr, f->error_id ) : NULL;
        if ( !turn || !turn->error_dialog.open ) {
            /* dialog Save As z téhož dotazu se otevře až na konci snímku, fokus jiného okna by ho zavřel */
            if ( f->errors_frame == ImGui::GetFrameCount () || mzdisk_dlg_modal_busy () ) return;
            /* nejdřív okno dopředu a modál až v příštím snímku: fokus okna by otevřený modál zavřel */
            f->error_id = s->id;
            f->raise_window ( s );
            return;
        }
        if ( turn != s ) return;
    }
    (void) mzdisk_dlg_error ( "session_error", &s->error_dialog );
    if ( !f->raise_errors ) return;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( f->mgr->sessions[i].is_open && f->mgr->sessions[i].error_dialog.open ) return;
    }
    f->raise_errors = false;
    f->error_id = 0;
}
