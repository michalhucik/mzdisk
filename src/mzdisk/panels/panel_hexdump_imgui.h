/**
 * @file panel_hexdump_imgui.h
 * @brief Testovací přístup k rozvržení render vrstvy Hexdumpu (panel_hexdump_imgui.cpp).
 *
 * Render panelu (panel_hexdump_render()) je deklarovaný v panel_hexdump.h.
 * Tady jsou jen funkce pro headless testy `test_gui_panel_hexdump_imgui`
 * (pre-flight D5 N14, N15): obdélníky prvků lišty naposledy nakresleného
 * snímku, aby test ověřil, že se lišta vejde (nic neořízne ani neskryje)
 * a přepínač inspektoru zůstane celý v okně, pruh odloženého přepočtu
 * pod lištou (M3 D6), řádek "Char" inspektoru a kurzor editace (obrys
 * a indikátor aktivního nibblu) a pravá strana pohledu (ASCII sloupec
 * a posuvník).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_HEXDUMP_IMGUI_H
#define MZDISK_PANEL_HEXDUMP_IMGUI_H

#include "libs/imgui/imgui.h"


/**
 * @brief Rozvržení lišty Hexdumpu v naposledy nakresleném snímku (jen pro testy).
 *
 * @par Invarianty:
 * - Hodnoty jsou v px obrazovky; frame je ImGui::GetFrameCount() snímku, ve kterém se lišta kreslila.
 */
typedef struct st_PANEL_HEXDUMP_TEST_TOOLBAR {
    int frame;              /**< Snímek, ve kterém se lišta kreslila (-1 = ještě nikdy). */
    int level;              /**< Počet uplatněných kroků zkracování (0 až 4, panel_dir_toolbar_level()). */
    bool info_in_tip;       /**< Text pozice je v bublině stepperu (krok 3 pořadí N1), na liště se nekreslí. */
    int rows;               /**< Počet řádků lišty (1, nebo 2 se zalomenou akční skupinou). */
    int controls;           /**< Počet nakreslených funkčních prvků (segment, steppery, Edit, Get, Put, Revert, Write, přepínač). */
    float items_max_x;      /**< Největší pravá hrana všech prvků lišty (obou řádků). */
    float left_end_x;       /**< Pravá hrana posledního prvku levé skupiny prvního řádku. */
    float right_start_x;    /**< Levá hrana prvního prvku pravé skupiny. */
    ImVec4 toggle_rect;     /**< Obdélník přepínače inspektoru (x0, y0, x1, y1). */
    float window_right_x;   /**< Pravá hrana obsahu okna, do kterého se lišta kreslila. */
    float edit_x;           /**< Levá hrana přepínače Edit (V01: stejná v prohlížení i editaci). */
    float get_x;            /**< Levá hrana tlačítka Get. */
    float put_x;            /**< Levá hrana tlačítka Put. */
    bool toggle_on;         /**< Přepínač inspektoru kreslený jako zapnutý (V03: skutečný stav). */
    bool toggle_enabled;    /**< Přepínač inspektoru povolený (V03: v úzkém okně zakázaný). */
    bool refresh_notice;    /**< Pod lištou se kreslil pruh odloženého přepočtu (M3 D6: editace se změnou a refresh_pending). */
    float bottom_y;         /**< Spodní hrana lišty (spodní hrana posledního řádku okna před ui_gap() s PANEL_TOOLBAR_BODY_GAP; od ní ui_gap() měří mezeru). */
} st_PANEL_HEXDUMP_TEST_TOOLBAR;


/**
 * @brief [test] Rozvržení lišty naposledy nakresleného snímku panel_hexdump_render().
 * @return Kopie záznamu (frame == -1, dokud se lišta nekreslila).
 * @pre UI vlákno.
 */
st_PANEL_HEXDUMP_TEST_TOOLBAR panel_hexdump_imgui_test_toolbar ( void );


/**
 * @brief Řádek "Char" inspektoru v naposledy nakresleném snímku (jen pro testy, V09 posudku D5).
 *
 * @par Invarianty:
 * - frame je ImGui::GetFrameCount() snímku, ve kterém se inspektor kreslil, -1 = ještě nikdy.
 * - text je nakreslený text hodnoty (UTF-8, zkrácený na velikost pole), col jeho barva.
 */
typedef struct st_PANEL_HEXDUMP_TEST_CHAR_ROW {
    int frame;              /**< Snímek, ve kterém se řádek kreslil (-1 = ještě nikdy). */
    char text[48];          /**< Nakreslený text hodnoty řádku Char. */
    ImU32 col;              /**< Barva textu hodnoty. */
} st_PANEL_HEXDUMP_TEST_CHAR_ROW;


/**
 * @brief [test] Řádek "Char" inspektoru naposledy nakresleného snímku panel_hexdump_render().
 * @return Kopie záznamu (frame == -1, dokud se inspektor nekreslil).
 * @pre UI vlákno.
 */
st_PANEL_HEXDUMP_TEST_CHAR_ROW panel_hexdump_imgui_test_char_row ( void );


/**
 * @brief Kurzor editace v hex sloupci v naposledy nakresleném snímku (jen pro testy, V02 posudku D5).
 *
 * @par Invarianty:
 * - frame je ImGui::GetFrameCount() snímku, ve kterém se kurzor editace v hex sloupci kreslil, -1 = ještě nikdy.
 * - Obdélníky jsou v px obrazovky (x0, y0, x1, y1); outline je obdélník předaný AddRect() s tloušťkou line_w
 *   (tah leží na středu hrany posunuté o 0,5 px dovnitř), nibble je indikátor aktivní číslice.
 * - underline se nuluje při každém záznamu obrysu; nenulové je jen u změněného bajtu pod kurzorem
 *   (jantarové podtržení kreslené po obrysu, rozhodnutí D6 k V02).
 */
typedef struct st_PANEL_HEXDUMP_TEST_CURSOR {
    int frame;              /**< Snímek, ve kterém se kurzor editace kreslil (-1 = ještě nikdy). */
    ImVec4 outline;         /**< Obdélník obrysu buňky bajtu. */
    float line_w;           /**< Tloušťka obrysu v px. */
    ImVec4 nibble;          /**< Obdélník indikátoru aktivního nibblu. */
    ImVec4 digit;           /**< Buňka aktivní číslice (x od levé hrany číslice, šířka jedna číslice, výška řádku). */
    ImVec4 underline;       /**< Jantarové podtržení pod kurzorem (číslice bajtu, spodní hrana obrysu); nulové = nekresleno (bajt beze změny). */
} st_PANEL_HEXDUMP_TEST_CURSOR;


/**
 * @brief [test] Kurzor editace v hex sloupci naposledy nakresleného snímku panel_hexdump_render().
 * @return Kopie záznamu (frame == -1, dokud se kurzor editace nekreslil).
 * @pre UI vlákno.
 */
st_PANEL_HEXDUMP_TEST_CURSOR panel_hexdump_imgui_test_cursor ( void );


/**
 * @brief Pravá strana a vodorovný posuv hex pohledu v naposledy nakresleném snímku (jen pro testy, V08 posudku D5).
 *
 * Stejný záznam vrací i Hexdump Quick Disku (panel_qd_hex_imgui_test_view()).
 *
 * @par Invarianty:
 * - frame je ImGui::GetFrameCount() snímku, ve kterém se kreslily řádky s daty, -1 = ještě nikdy.
 * - X jsou v px obrazovky se započteným posuvem; scrollbar_x < 0, když řádky posuvník nemají.
 * - Buňka kurzoru je vidět, když její rozsah leží v [view_x0, view_x1].
 */
typedef struct st_PANEL_HEXDUMP_TEST_VIEW {
    int frame;              /**< Snímek, ve kterém se kreslily řádky s daty (-1 = ještě nikdy). */
    float ascii_end_x;      /**< Pravá hrana 16. buňky ASCII sloupce. */
    float scrollbar_x;      /**< Levá hrana posuvníku řádků; -1 = bez posuvníku. */
    float frame_right_x;    /**< Pravá hrana rámu pohledu. */
    bool hscroll;           /**< Řádky mají vodorovný posuvník. */
    float scroll_x;         /**< Vodorovný posuv snímku. */
    float view_x0;          /**< Levá hrana viditelné části řádků. */
    float view_x1;          /**< Pravá hrana viditelné části řádků (bez posuvníku). */
    float view_y1;          /**< Spodní hrana viditelné části řádků (bez vodorovného posuvníku). */
    float row0_y;           /**< Horní hrana prvního řádku dat. */
    float head_ascii_x;     /**< X popisku "ASCII" v záhlaví. */
    float ascii_x;          /**< Levá hrana první buňky ASCII sloupce. */
    ImVec2 cell_hex;        /**< Levá a pravá hrana buňky kurzoru v hex sloupci. */
    ImVec2 cell_asc;        /**< Levá a pravá hrana buňky kurzoru v ASCII sloupci. */
} st_PANEL_HEXDUMP_TEST_VIEW;


/**
 * @brief [test] Pravá strana hex pohledu naposledy nakresleného snímku panel_hexdump_render().
 * @return Kopie záznamu (frame == -1, dokud se řádky s daty nekreslily).
 * @pre UI vlákno.
 */
st_PANEL_HEXDUMP_TEST_VIEW panel_hexdump_imgui_test_view ( void );

#endif /* MZDISK_PANEL_HEXDUMP_IMGUI_H */
