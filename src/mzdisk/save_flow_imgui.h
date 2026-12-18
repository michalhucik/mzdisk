/**
 * @file save_flow_imgui.h
 * @brief Dotazy při ukládání více oken: neuložené změny, soubor změněný na disku a seznam disků při ukončení (C++).
 *
 * Pořadí modálů, které vedou od Save, zavření okna a ukončení aplikace
 * k zápisu souboru, vyčleněné z app_imgui.cpp, aby šlo testovat bez SDL
 * (tests/gui/test_save_flow_imgui.cpp). Co se zapíše, rozhoduje
 * disk_session.c (mzdisk_session_save_or_ask(), mzdisk_session_save_answer()),
 * vzhled a klávesy modálů dialogs_imgui.cpp; tady je jen jejich spojení.
 * Co potřebuje SDL, souborový dialog nebo nastavení, dělá aplikace přes
 * ukazatele na funkce ve st_MZDISK_SAVE_FLOW.
 *
 * @par Vlákna
 * Jen UI vlákno, uvnitř snímku ImGui. Modul nemá vlastní statický stav.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_SAVE_FLOW_IMGUI_H
#define MZDISK_SAVE_FLOW_IMGUI_H

#ifndef __cplusplus
#error "save_flow_imgui.h je jen pro C++"
#endif

#include "disk_session.h"


/**
 * @brief Stav ukončení aplikace a akce, které za modul dělá aplikace.
 *
 * @par Vlastnictví a životnost:
 * Nic nevlastní; `mgr` a funkce musí platit po celou dobu používání.
 *
 * @par Invarianty:
 * Všechny ukazatele jsou nenulové.
 */
typedef struct st_MZDISK_SAVE_FLOW {
    st_MZDISK_SESSION_MANAGER *mgr;                 /**< Správce session. */
    bool pending_exit;                              /**< Ukončení čeká na rozhodnutí o neuložených discích; nastavuje ho aplikace (request_exit()). */
    bool raise_errors;                              /**< Chybové modály oken vznikly zrušením ukončení: ukazují se postupně a okno se před otevřením svého přenese do popředí; spravuje modul, začíná false. */
    uint64_t error_id;                              /**< Session, jejíž chyba je při raise_errors na řadě; 0 = žádná. Spravuje modul, začíná 0. */
    int errors_frame;                               /**< Snímek, ve kterém raise_errors vzniklo: okno se přenáší až v dalším. Spravuje modul, začíná 0. */
    void (*raise_window) ( st_MZDISK_SESSION *s );  /**< Přenese okno session do popředí; NULL session = nic. */
    void (*open_save_as) ( st_MZDISK_SESSION *s );  /**< Otevře dialog Save As session. */
    void (*apply_pending) ( st_MZDISK_SESSION *s ); /**< Provede odloženou akci (Open, zavření okna); session tím může zaniknout. */
} st_MZDISK_SAVE_FLOW;


/**
 * @brief Jméno souboru disku session bez adresáře (pro texty modálů).
 *
 * @param s Session; NULL = "".
 * @return Ukazatel do s->filepath za poslední '/' nebo '\\'; při prázdné
 *         cestě přeložené s->display_name (msgid "New Window", `_()`).
 *         Platí, dokud se session ani jazyk nezmění.
 */
const char *mzdisk_save_flow_file_name ( const st_MZDISK_SESSION *s );


/**
 * @brief Ohlásí neúspěšné uložení disku: stderr a chybový modál session.
 *
 * Při `MZDSK_RES_DSK_ERROR` doplní důvod o detail knihovny
 * (mzdisk_session_save_error_detail()) a o cestu obnovovací kopie
 * (mzdisk_session_rescue_path(); věta podle mzdisk_session_rescue_is_current()),
 * složené mzdisk_dlg_save_failure_text(); stderr print_save_error_stderr();
 * ostatní kódy nechají detail a cestu být (knihovna je při nich nenuluje,
 * mohou patřit staršímu pokusu). Důvod session (mzdisk_session_media_error(),
 * např. Quick Disk do jiného formátu nebo kopie do vlastního souboru) se
 * ukáže jako msgid (mzdisk_dlg_error_set_reason()).
 *
 * @param s       Session, jejíž disk se ukládal.
 * @param res     Kód chyby.
 * @param op_name Jméno operace pro last_op jako msgid (N_ ( "Save" ), N_ ( "Save As" ));
 *                ukládá se nepřeložené, překládá ho stavový řádek při kreslení.
 * @param file    Cesta, do které se ukládalo (řádek File modálu); NULL =
 *                cesta session (Save). Save As předává cílovou cestu, protože
 *                session si při chybě ponechává původní.
 * @param note    Věta pod řádky modálu (msgid); NULL = "The disk stays open
 *                with unsaved changes." (Save, Save As).
 * @post s->error_dialog je otevřený ("Save failed"), last_op FAILED.
 */
void mzdisk_save_flow_report_error ( st_MZDISK_SESSION *s, en_MZDSK_RES res, const char *op_name,
                                     const char *file = NULL, const char *note = NULL );


/**
 * @brief Modály uložení v okně session: neuložené změny (#2) a soubor změněný na disku.
 *
 * - #2 (pending_close nebo pending_open_path): Cancel zruší odloženou
 *   akci, Don't Save ji provede bez uložení, Save uloží a pak ji provede;
 *   chyba uložení zůstane v patičce modálu (last_save_error). Když se
 *   soubor na disku změnil, modál ustoupí dotazu a vrátí se, jen když
 *   uložení po Overwrite selže.
 * - Soubor změněný na disku (bug 2026-12-17-002): kreslí se jen v okně,
 *   které je na řadě (mzdisk_session_save_ask_first()), takže při Save All
 *   před ukončením se okna ptají postupně. Co odpověď znamená, rozhoduje
 *   mzdisk_session_save_answer(); tady se jen provede:
 *   - Overwrite: uloženo -> odložená akce pokračuje a ukončení jde dál
 *     (další tázané okno, seznam zbylých disků nebo konec); chyba samotného
 *     Save -> chybový modál, jinak text do modálu neuložených změn, který
 *     se vrátí,
 *   - Save As...: otevře dialog Save As, odložená akce i ukončení se ruší,
 *   - Cancel: nic se neuloží, odložená akce i ukončení se ruší.
 *   Chyby uložení jiných oken, které měl ukázat seznam při ukončení, se po
 *   zrušeném ukončení ukážou chybovým modálem jejich oken (i s cestou
 *   obnovovací kopie).
 *
 * @param f Stav; nesmí být NULL.
 * @param s Session okna; nesmí být NULL.
 * @pre Uvnitř okna session, UI vlákno.
 * @post Session mohla být zavřena (apply_pending); volající ověří s->is_open.
 */
void mzdisk_save_flow_session_modals ( st_MZDISK_SAVE_FLOW *f, st_MZDISK_SESSION *s );


/**
 * @brief Modál neuložených změn při ukončení aplikace (#3, buňka E se seznamem disků).
 *
 * Při pending_exit:
 *   - žádná dirty session -> rovnou konec (running = false),
 *   - jinak modál se seznamem jmen souborů dirty disků a chybou
 *     posledního uložení pod každým z nich:
 *     Save All uloží všechny; když vše projde, aplikace skončí, jinak
 *     modál zůstane s chybami u disků, které selhaly. Disky, jejichž
 *     soubor se od načtení změnil, se neuloží: modál ustoupí a okna se
 *     postupně zeptají (mzdisk_save_flow_session_modals()); Cancel nebo Save As...
 *     v kterémkoli z nich ukončení zruší, po Overwrite ve všech aplikace
 *     skončí (nebo se modál vrátí s disky, které se uložit nepodařilo).
 *     Discard All ukončí aplikaci bez uložení.
 *     Cancel ukončení zruší a smaže chyby uložení.
 *
 * @param f       Stav; nesmí být NULL.
 * @param running Příznak běhu hlavní smyčky (false = konec).
 * @pre Uvnitř ##MainWindow (modál stojí nad hlavním oknem), UI vlákno.
 */
void mzdisk_save_flow_exit_modal ( st_MZDISK_SAVE_FLOW *f, bool *running );


/**
 * @brief Chybový modál session (s->error_dialog).
 *
 * Chyby po zrušeném ukončení (raise_errors) patří víc oknům najednou:
 * modály se ukazují postupně, okno na řadě (error_id) se nejdřív přenese do
 * popředí (až jsou ostatní modály včetně Save As zavřené) a modál otevře až v příštím snímku (fokus okna by otevřený modál zavřel).
 *
 * @param f Stav; nesmí být NULL.
 * @param s Session okna; nesmí být NULL.
 * @pre Uvnitř okna session, UI vlákno.
 */
void mzdisk_save_flow_error_modal ( st_MZDISK_SAVE_FLOW *f, st_MZDISK_SESSION *s );


#endif /* MZDISK_SAVE_FLOW_IMGUI_H */
