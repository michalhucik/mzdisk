/**
 * @file panel_qd_info_imgui.h
 * @brief ImGui render panelu Info Quick Disku: souhrn a karty IMAGE, FREE SPACE a FINDINGS.
 *
 * Tenká zobrazovací vrstva nad modelem panel_qd_info.h; texty a čísla
 * skládá panel_qd_info.c.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_INFO_IMGUI_H
#define MZDISK_PANEL_QD_INFO_IMGUI_H

#include "panels/panel_qd_info.h"

#ifdef __cplusplus
extern "C" {
#endif


/**
 * @brief Vykreslí panel Info Quick Disku.
 *
 * Řádek souhrnu ("Quick Disk" a formát), pod ním karty IMAGE (řádky
 * en_PANEL_QD_INFO_ROW), FREE SPACE (řádky en_PANEL_QD_SPACE_ROW, bez platného
 * místa s větou důvodu panel_qd_info_space_reason()) a FINDINGS (nálezy
 * panel_qd_info_finding_text() s ikonou upozornění, bez nálezů "No findings.").
 * Na ploše aspoň PANEL_INFO_TWO_COL_MIN_W logických px jsou karty ve dvou
 * sloupcích (vlevo IMAGE a FREE SPACE, vpravo FINDINGS), jinak pod sebou;
 * celek je v posuvné ploše `##qd_info_scroll`.
 *
 * @param d Model; NULL nebo nenačtený = věta "No disk information available.".
 * @pre Uvnitř okna plochy panelu, snímek ImGui.
 * @post Zásobníky stylů a vnořených oken jsou vyvážené; model se nemění.
 */
void panel_qd_info_render ( const st_PANEL_QD_INFO_DATA *d );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_QD_INFO_IMGUI_H */
