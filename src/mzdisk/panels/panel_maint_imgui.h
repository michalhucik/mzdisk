/**
 * @file panel_maint_imgui.h
 * @brief Sdílený render stránky Maintenance (karta operace, výsledek, log, neurčitý průběh) pro FSMZ, CP/M a MRS.
 *
 * Tenká zobrazovací vrstva podle konceptu `d3-maint-v2.png` a
 * `d3-maint.spec.md` (dávka D3): karty pod sebou přes šířku obsahu
 * s mezerou 16 px, plocha UI_COL_CARD, okraj UI_COL_BORDER, odsazení 16 px;
 * vlevo nadpis (Inter 16 px regular, hlavní barva) a popis vedlejší barvou
 * zalomený do 75 % šířky, vpravo nahoře běžné tlačítko 28 px
 * (UI_BUTTON_DEFAULT, i Format File Area - K11). Výsledek a průběh jsou pod
 * popisem přes šířku karty. Barvy jen z tokenů uikit, rozměry v logických
 * px přes ui_px(). Funkce se volají uvnitř okna panelu mezi
 * ImGui::NewFrame() a ImGui::Render(), jen z UI vlákna.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_MAINT_IMGUI_H
#define MZDISK_PANEL_MAINT_IMGUI_H

#include "bg_job.h"
#include "libs/uikit/ui_widgets.h"


/** @brief Nejvýš řádků logu viditelných bez posuvníku (delší log se posouvá). */
#define PANEL_MAINT_LOG_MAX_LINES 6

/** @brief Podíl šířky karty, do kterého se zalamuje popis operace. */
#define PANEL_MAINT_DESC_FRAC 0.75f

/** @brief Výška pruhu neurčitého průběhu (logické px). */
#define PANEL_MAINT_PROGRESS_H 6.0f

/** @brief Velikost písma logu (JetBrains Mono, logické px). */
#define PANEL_MAINT_LOG_FONT 14.0f


/**
 * @brief Otevře kartu operace údržby: nadpis, popis a tlačítko vpravo nahoře.
 *
 * Karta je dětské okno přes celou šířku obsahu s výškou podle obsahu
 * (ImGuiChildFlags_AutoResizeY; výška se ustálí v příštím snímku). Před
 * kartou je mezera UI_GROUP_GAP od předchozího prvku (na začátku obsahu
 * okna žádná). Popis se zalamuje do PANEL_MAINT_DESC_FRAC šířky karty, nejvýš
 * k mezeře před tlačítkem. Za návratem je kurzor pod popisem (nejméně pod
 * tlačítkem), připravený pro panel_maint_result(), panel_maint_progress()
 * a panel_maint_log().
 *
 * @param id      ID dětského okna karty (unikátní v okně panelu).
 * @param title   Nadpis karty (už přeložený).
 * @param desc    Popis operace (už přeložený); NULL nebo "" = bez popisu.
 * @param button  Popisek tlačítka ve tvaru z _L() (část od "##" je ID); NULL = karta bez tlačítka v záhlaví.
 * @param enabled false = tlačítko zakázané (zaneprázdněné okno): výplň beze
 *                změny, okraj UI_COL_BORDER, text UI_COL_TEXT_DISABLED
 *                (spec d3-busy; ne ztlumení alfou BeginDisabled).
 * @return true = tlačítko bylo v tomto snímku stisknuto (jen když je povolené).
 * @pre Uvnitř okna panelu; @p title není NULL.
 * @post Volající MUSÍ zavolat panel_maint_card_end() (i když karta není vidět).
 */
bool panel_maint_card_begin ( const char *id, const char *title, const char *desc, const char *button,
                              bool enabled );


/**
 * @brief Řádek karty jako její záhlaví: nadpis a popis vlevo, tlačítko vpravo nahoře (karta s víc akcemi).
 *
 * Kreslí ho i panel_maint_card_begin(), pravé hrany tlačítek záhlaví i řádků
 * proto leží v jedné svislici. Mezeru nad řádkem určuje volající (ui_gap()).
 *
 * @param title   Nadpis (už přeložený).
 * @param desc    Popis (už přeložený); NULL nebo "" = bez popisu.
 * @param button  Popisek tlačítka ve tvaru z _L(); NULL = bez tlačítka.
 * @param enabled false = tlačítko zakázané jako u panel_maint_card_begin().
 * @return true = tlačítko bylo v tomto snímku stisknuto (jen když je povolené).
 * @pre Uvnitř karty na začátku řádku; @p title není NULL.
 * @post Kurzor je pod popisem, nejméně pod tlačítkem.
 */
bool panel_maint_card_row ( const char *title, const char *desc, const char *button, bool enabled );


/**
 * @brief Uzavře kartu otevřenou panel_maint_card_begin().
 *
 * @pre Předcházelo párové panel_maint_card_begin().
 */
void panel_maint_card_end ( void );


/**
 * @brief Řádek výsledku operace: ikona a věta (úspěch zeleně, chyba červeně).
 *
 * Úspěch ikonou circle-check a barvou UI_COL_GREEN_TEXT, chyba ikonou
 * circle-x a barvou UI_COL_RED_TEXT; ikona 16 px před textem s mezerou
 * UI_ROW_GAP, text zalomený do šířky karty. Chybí-li písmo ikon, kreslí se
 * jen text (místo ikony se vyhradí). Před řádkem je mezera UI_ROW_GAP.
 *
 * Kreslí panel_maint_result_line() po mezeře UI_ROW_GAP. Pro výsledek
 * s nálezy (jantarově) volá karta ui_gap ( UI_ROW_GAP ) a
 * panel_maint_result_tone() s UI_STATUS_WARN (Check Extents, D6).
 *
 * @param ok   true = úspěch, false = chyba.
 * @param text Věta výsledku (už přeložená); NULL = nic.
 * @pre Uvnitř karty (mezi panel_maint_card_begin() a panel_maint_card_end()).
 */
void panel_maint_result ( bool ok, const char *text );


/**
 * @brief Řádek výsledku operace s tónem: ikona a věta bez mezery nad řádkem (D6).
 *
 * Společný řádek pro panel_maint_result() i panel_maint_result_line():
 * UI_STATUS_OK ikonou circle-check a barvou UI_COL_GREEN_TEXT,
 * UI_STATUS_WARN ikonou triangle-alert a barvou UI_COL_AMBER (operace
 * doběhla s nálezy), ostatní hodnoty (UI_STATUS_ERROR i neočekávané
 * UI_STATUS_IDLE, UI_STATUS_REC) jako chyba ikonou circle-x a barvou
 * UI_COL_RED_TEXT. Ikona 16 px před textem s mezerou UI_ROW_GAP; chybí-li
 * písmo ikon, místo ikony se jen vyhradí. Řádek začíná na kurzoru (mezeru
 * nad ním určuje volající, viz L3 preflightu D6), text se zalamuje
 * k pravému okraji obsahu okna a další řádky začínají pod začátkem prvního.
 *
 * @param tone Tón výsledku (en_UI_STATUS).
 * @param text Věta výsledku (už přeložená); NULL = nic.
 * @pre Uvnitř okna, v běžném toku shora dolů, UI vlákno.
 * @post Kurzor je pod řádkem výsledku.
 */
void panel_maint_result_tone ( en_UI_STATUS tone, const char *text );


/**
 * @brief Řádek výsledku operace mimo kartu (zobecněný panel_maint_result(), K10 dávky D4).
 *
 * Volá panel_maint_result_tone() s UI_STATUS_OK nebo UI_STATUS_ERROR.
 * Tytéž barvy a ikony jako panel_maint_result(): úspěch circle-check
 * a UI_COL_GREEN_TEXT, chyba circle-x a UI_COL_RED_TEXT, ikona 16 px před
 * textem s mezerou UI_ROW_GAP. Řádek začíná na kurzoru (levou hranu, např.
 * hranu polí formuláře, i mezeru nad řádkem určuje volající), text se
 * zalamuje k pravému okraji obsahu okna a další řádky začínají pod
 * začátkem prvního.
 *
 * @param ok   true = úspěch, false = chyba.
 * @param text Věta výsledku (už přeložená); NULL = nic.
 * @pre Uvnitř okna, v běžném toku shora dolů, UI vlákno.
 * @post Kurzor je pod řádkem výsledku.
 */
void panel_maint_result_line ( bool ok, const char *text );


/**
 * @brief Rámeček s logem (anglický technický výpis, K20).
 *
 * JetBrains Mono PANEL_MAINT_LOG_FONT px vedlejší barvou, plocha
 * UI_COL_PANEL, okraj UI_COL_BORDER, odsazení 8 px; výška podle počtu
 * řádků, nejvýš PANEL_MAINT_LOG_MAX_LINES s posuvníkem. Když se délka
 * textu od minulého snímku změní (nový řádek běžící úlohy), posune se na
 * konec. Před rámečkem je mezera UI_ROW_GAP. Prázdný text nekreslí nic.
 *
 * @param id   ID dětského okna logu (unikátní v kartě).
 * @param text Text logu (řádky oddělené '\n'); NULL nebo "" = nic.
 * @pre Uvnitř karty.
 * @note Vedlejší efekt: délku textu si pamatuje v úložišti stavu okna karty (ImGuiStorage).
 */
void panel_maint_log ( const char *id, const char *text );


/**
 * @brief Neurčitý pruh průběhu výšky PANEL_MAINT_PROGRESS_H přes šířku karty (K05, bez procent).
 *
 * ImGui::ProgressBar se zápornou hodnotou -ImGui::GetTime() (pohybující
 * se úsek, imgui_widgets.cpp ProgressBar), podklad UI_COL_RAISED, úsek
 * UI_COL_ACCENT, bez textu. Před pruhem je mezera UI_ROW_GAP.
 *
 * @pre Uvnitř karty.
 */
void panel_maint_progress ( void );


/**
 * @brief Obsah karty operace @p op podle úlohy session: průběh, nebo výsledek a log.
 *
 * - Úloha běží (`busy`) a patří operaci @p op: řádek "Defragmentation in
 *   progress..." hlavní barvou, neurčitý pruh jako panel_maint_progress()
 *   (úloha režimu snímků `job->shot` má pevnou fázi: úsek 40 až 60 % šířky)
 *   a log úlohy (kopie pod mutexem, mzdisk_bg_job_copy_log()).
 * - Úloha neběží a mzdisk_maint_card_result() pro @p op vrátí true (stav
 *   DONE, `job->op == op`): panel_maint_result() s jejím msgid, u selhání
 *   + ": " + přeložený důvod mzdisk_dlg_res_reason() a na dalším řádku věta, že
 *   obraz mohl být částečně změněn a tlačítko lišty "Reload DSK image" vrátí poslední uložený stav
 *   (session ho po selhání označí jako neuložený), pod ním log úlohy
 *   (jen neprázdný; Repair a Format log nemají).
 * - Jinak nic (výsledek patří kartě jiné operace, nebo žádný není).
 *
 * @param job    Úloha session; NULL = nic.
 * @param op     Operace karty.
 * @param busy   true = úloha session běží (mzdisk_session_is_busy()).
 * @param log_id ID dětského okna logu (unikátní v kartě).
 * @pre Uvnitř karty, UI vlákno.
 */
void panel_maint_job_view ( st_MZDISK_BG_JOB *job, en_MZDISK_MAINT_OP op, bool busy, const char *log_id );


#endif /* MZDISK_PANEL_MAINT_IMGUI_H */
