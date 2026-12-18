/**
 * @file panel_bulk_get_imgui.h
 * @brief Dotaz "soubor existuje" hromadného Get společný panelům adresáře (ImGui, C++).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_BULK_GET_IMGUI_H
#define MZDISK_PANEL_BULK_GET_IMGUI_H

#include "panels/panel_bulk_get.h"


/**
 * @brief Vykreslí dotaz Cancel / Skip / Rename / Overwrite a po volbě pokračuje v Get.
 *
 * Volá se každý snímek, i když se na nic nečeká (požadavek ImGui na modály).
 * Cancel a Esc ukončí zbytek, už uložené soubory zůstávají.
 *
 * @param id  Stabilní ID modálu bez "###", jiné pro každý panel.
 * @param b   Stav hromadného Get.
 * @param src Zdroj nad stejným adresářem jako při startu.
 * @return true = v tomto snímku Get skončil, volající zavolá panel_bulk_get_finish().
 * @pre Uvnitř okna panelu, UI vlákno.
 */
bool panel_bulk_get_ask ( const char *id, st_PANEL_BULK_GET *b, const st_PANEL_BULK_GET_SRC *src );

#endif /* MZDISK_PANEL_BULK_GET_IMGUI_H */
