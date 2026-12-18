/**
 * @file panel_geometry_imgui.h
 * @brief Testovací přístup k rozvržení render vrstvy Geometry (panel_geometry_imgui.cpp).
 *
 * Render panelu (panel_geometry_render()) je deklarovaný v panel_geometry.h.
 * Tady je jen záznam polohy tlačítek formuláře stopy, důvodů jejich zákazu
 * a řádku výsledku pro headless testy `test_gui_panel_geometry_imgui`.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_GEOMETRY_IMGUI_H
#define MZDISK_PANEL_GEOMETRY_IMGUI_H

#include "libs/imgui/imgui.h"


/**
 * @brief Svislé rozvržení formuláře vybrané stopy v naposledy nakresleném snímku (jen pro testy).
 *
 * Rozsahy jsou (horní, spodní hrana) v px obrazovky; (0, 0) = prvek se nekreslil.
 *
 * @par Invarianty:
 * - frame je ImGui::GetFrameCount() snímku, ve kterém se formulář kreslil, -1 = ještě nikdy.
 * - Prvek je vidět bez posunu právě tehdy, když jeho rozsah leží ve view.
 */
typedef struct st_PANEL_GEOMETRY_TEST_FORM {
    int frame;          /**< Snímek, ve kterém se formulář kreslil (-1 = ještě nikdy). */
    ImVec2 view;        /**< Viditelná část sloupce úprav. */
    ImVec2 ct_button;   /**< Tlačítko Change Track. */
    ImVec2 ct_reason;   /**< Důvod zákazu Change Track. */
    ImVec2 ids_button;  /**< Tlačítko Write Sector IDs. */
    ImVec2 ids_reason;  /**< Důvod zákazu Write Sector IDs. */
    ImVec2 result;      /**< Text řádku výsledku. */
} st_PANEL_GEOMETRY_TEST_FORM;


/**
 * @brief [test] Rozvržení formuláře naposledy nakresleného snímku panel_geometry_render().
 * @return Kopie záznamu (frame == -1, dokud se formulář nekreslil).
 * @pre UI vlákno.
 */
st_PANEL_GEOMETRY_TEST_FORM panel_geometry_imgui_test_form ( void );

#endif /* MZDISK_PANEL_GEOMETRY_IMGUI_H */
