/**
 * @file panel_boot_imgui.h
 * @brief Testovací přístup k rozvržení render vrstvy Boot Sector (panel_boot_imgui.cpp).
 *
 * Render panelu (panel_boot_render()) je deklarovaný v panel_boot.h. Tady
 * je jen záznam naposledy nakresleného snímku pro headless testy
 * `test_gui_panel_boot_imgui` (zadání `d5-boot.spec.md`, Ke stavbě): zda se
 * kreslila lišta, úroveň jejího zkracování, odsazení sloupce hodnot v každé
 * kartě (společný sloupec), zákaz karty BOTTOM BOOTSTRAP a rozvržení karet.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_BOOT_IMGUI_H
#define MZDISK_PANEL_BOOT_IMGUI_H

#include <stdbool.h>
#include <stdint.h>


/** @brief Karty panelu Boot Sector (index do st_PANEL_BOOT_TEST_LAYOUT::value_dx). */
typedef enum en_PANEL_BOOT_TEST_CARD {
    PANEL_BOOT_TEST_CARD_IPLPRO = 0,    /**< IPLPRO HEADER. */
    PANEL_BOOT_TEST_CARD_DINFO,         /**< DINFO (jen FS FSMZ). */
    PANEL_BOOT_TEST_CARD_SYSTRACKS,     /**< SYSTEM TRACKS (jen CP/M). */
    PANEL_BOOT_TEST_CARD_BOTTOM,        /**< BOTTOM BOOTSTRAP. */
    PANEL_BOOT_TEST_CARD_COUNT          /**< Počet karet. */
} en_PANEL_BOOT_TEST_CARD;


/**
 * @brief Rozvržení panelu Boot Sector v naposledy nakresleném snímku (jen pro testy).
 *
 * @par Invarianty:
 * - frame je ImGui::GetFrameCount() posledního volání panel_boot_render() (-1 = nikdy).
 * - toolbar == true právě tehdy, když se v posledním snímku kreslila lišta.
 * - value_dx[k] < 0 = karta k se v tom snímku nekreslila s řádky hodnot.
 */
typedef struct st_PANEL_BOOT_TEST_LAYOUT {
    int frame;                                  /**< Snímek posledního volání renderu. */
    bool toolbar;                               /**< V posledním snímku se kreslila lišta (bez dat ne). */
    int level;                                  /**< Úroveň zkracování lišty (0 až 3, panel_boot_toolbar_plan()). */
    int rows;                                   /**< Řádky lišty (1, nebo 2 při zalomení Rename, Set a Clear). */
    float toolbar_max_x;                        /**< Největší pravá hrana tlačítka lišty (px obrazovky). */
    float content_right_x;                      /**< Pravá hrana plochy lišty (px obrazovky). */
    int toolbar_items;                          /**< Počet nakreslených tlačítek lišty (Get, Put, Rename, Set, Clear = 5). */
    float value_dx[PANEL_BOOT_TEST_CARD_COUNT]; /**< x sloupce hodnot od levé hrany obsahu karty (px); -1 = bez řádků. */
    bool bottom_disabled;                       /**< Karta BOTTOM BOOTSTRAP je zakázaná (K20). */
    uint32_t bottom_label_col;                  /**< Barva popisku zaškrtávátka Mini mode (UI_COL_TEXT, v zakázané kartě UI_COL_TEXT_DISABLED); 0 = nekreslilo se. */
    bool stacked;                               /**< Karty pod sebou (plocha užší než PANEL_BOOT_NARROW_W nebo pravý sloupec pod minimem). */
    float combo_w;                              /**< Šířka comba kódování jména (px); 0 = nekreslilo se. */
    float combo_room;                           /**< Místo od levé hrany comba po pravou hranu obsahu karty IPLPRO (px). */
    int label_lines_max;                        /**< Nejvíc řádků jednoho popisku řádku karty v snímku (zalomení v úzké ploše, D6); 0 = žádný popisek. */
} st_PANEL_BOOT_TEST_LAYOUT;


/**
 * @brief [test] Rozvržení naposledy nakresleného snímku panel_boot_render().
 * @return Kopie záznamu (frame == -1, dokud se panel nekreslil).
 * @pre UI vlákno.
 */
st_PANEL_BOOT_TEST_LAYOUT panel_boot_imgui_test_layout ( void );

#endif /* MZDISK_PANEL_BOOT_IMGUI_H */
