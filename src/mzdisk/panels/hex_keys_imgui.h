/**
 * @file hex_keys_imgui.h
 * @brief Společný vstup hexdumpů (disket i Quick Disku): klávesy snímku a vodorovný posuv za kurzorem, C++.
 *
 * Logiku kláves mají modely (panel_hexdump_handle_keys(),
 * panel_qd_hex_handle_keys()); tady se jen převádí vstup ImGui na
 * st_HEXDUMP_KEYS, aby oba panely braly klávesy a znaky stejně. Stejně tak
 * cílový posuv počítá panel_hexdump_scroll_x() a tady se jen pozná změna
 * kurzoru a posuv se předá oknu řádků.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_HEX_KEYS_IMGUI_H
#define MZDISK_HEX_KEYS_IMGUI_H

#include "panels/panel_hexdump.h"


/**
 * @brief Sebere klávesy snímku do st_HEXDUMP_KEYS (logiku má model panelu).
 *
 * Navigační klávesy, Tab, Esc, Ctrl+Enter, PgUp a PgDn podle
 * ImGui::IsKeyPressed (s opakováním). `nibble` z kláves 0-9, A-F
 * a numerické klávesnice bez ohledu na modifikátory (model ho při Ctrl
 * nebo Alt ignoruje). `ch` vybere panel_hexdump_ascii_char() jen ze
 * znakové fronty (io.InputQueueCharacters, respektuje rozložení i AltGr,
 * audit L-21): kód klávesy se pro ASCII sloupec nepoužívá, protože klávesa
 * a její znak nechodí vždy ve stejném snímku (opakování ImGui a OS, pohyb
 * myši v dávce událostí) a míchání zdrojů psalo znaky navíc nebo `2` místo
 * `ě` (bugy 2026-12-14-010 a -011).
 * Znakovou frontu SDL3 plní jen se zapnutým textovým vstupem okna; ten
 * během editace ASCII sloupce zapíná rám (`wants_text_input` výsledku snímku panelu,
 * bug 2026-12-10-002).
 *
 * @param[out] k Klávesy snímku (přepíše se celé).
 * @pre Uvnitř okna panelu po NewFrame.
 */
void hex_keys_collect ( st_HEXDUMP_KEYS *k );


/**
 * @brief Tab v textovém poli panelu pole dokončí (hodnota se převezme jako po kliku jinam).
 *
 * Prvky hexdumpů jsou mimo navigaci ImGui (ImGuiItemFlags_NoNav), Tab proto nemá kam přejít a ImGui pole nechá
 * aktivní (bug 2026-12-17-019). Pole je neaktivní až od příštího snímku, tentýž Tab proto nepřepne sloupec editace.
 *
 * @pre Uvnitř okna panelu, po vykreslení všech jeho polí i po obsluze kláves.
 */
void hex_keys_tab_ends_field ( void );


/**
 * @brief Kurzor hexdumpu pro vodorovný posuv (hex_view_follow_x()).
 */
typedef struct st_HEX_VIEW_CURSOR {
    uint32_t pos;                   /**< Pozice kurzoru v datech (méně než 2^26). */
    bool ascii;                     /**< Kurzor patří sloupci znaků (klik i v prohlížení, v editaci se tam píše). */
    bool low_nibble;                /**< Kurzor je na druhé číslici bajtu. */
    bool edit;                      /**< Běží editace. */
    bool clicked;                   /**< Kurzor v tomto snímku přesunul klik: pohled se nehne, stav se jen zapamatuje. */
    st_PANEL_HEXDUMP_SPAN cell_hex; /**< Buňka bajtu (px od levé hrany neposunutého rámu). */
    st_PANEL_HEXDUMP_SPAN cell_asc; /**< Buňka znaku. */
} st_HEX_VIEW_CURSOR;


/**
 * @brief Posune okno řádků vodorovně ke kurzoru, když se kurzor od minulého snímku změnil.
 *
 * Změna je jiná pozice, číslice, sloupec, zapnutí nebo konec editace a objevení
 * vodorovného posuvníku; minulý stav drží úložiště okna řádků. Beze změny zůstává
 * posuv, který uživatel nastavil myší. Klik pohledem nehne ani k uříznuté buňce
 * (druhý klik na totéž místo by jinak vybral sousední bajt), dojede až první další
 * změna nebo @p force.
 *
 * @param c     Kurzor.
 * @param fit   Rozměry pohledu (panel_hexdump_view_fit()).
 * @param force true = dojet ke kurzoru, i když se nezměnil (Go to, hledání, klávesa pohybu, zapsaný znak); při kliku neplatí.
 * @pre Uvnitř dětského okna řádků, po obsluze kliku.
 * @post Nový posuv platí od příštího snímku (ImGui::SetScrollX()).
 */
void hex_view_follow_x ( const st_HEX_VIEW_CURSOR *c, const st_PANEL_HEXDUMP_VIEW_FIT *fit, bool force );


#endif /* MZDISK_HEX_KEYS_IMGUI_H */
