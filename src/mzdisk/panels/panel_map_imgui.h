/**
 * @file panel_map_imgui.h
 * @brief Sdílené pomůcky render vrstvy Block Map v ImGui: barvy PANEL_MAP_COL_*, šrafa, popisek oddílu a pruh segmentů.
 *
 * Barvy D4 jsou v panel_map.h jako 0xRRGGBB (čisté C, bez ImGui). Převod na
 * ImU32 pro ImDrawList je tady jednou pro Block Map (panel_map_imgui.cpp),
 * Geometry (panel_geometry_imgui.cpp) a Info (panel_info_imgui.cpp), aby se
 * kód nekopíroval; šrafu, prostrkaný popisek oddílu a pruh segmentů
 * implementuje panel_map_imgui.cpp a Info je přebírá (D5, K03); prázdný
 * stav panel_map_empty_state() přebírá Boot Sector (V07 D5).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_MAP_IMGUI_H
#define MZDISK_PANEL_MAP_IMGUI_H

#include <stdint.h>

#include "libs/imgui/imgui.h"


/**
 * @brief Převede barvu 0xRRGGBB (PANEL_MAP_COL_*, panel_map_palette) na ImU32 s danou průhledností.
 *
 * @param rgb   Barva 0xRRGGBB (horní bajt se ignoruje).
 * @param alpha Krytí 0.0 až 1.0 (zaokrouhlí se na 0 až 255).
 * @return Barva pro ImDrawList (bez tokenů uikit a bez úpravy zakázaného stavu).
 */
static inline ImU32 panel_map_rgb ( uint32_t rgb, float alpha = 1.0f )
{
    const ImU32 r = ( rgb >> 16 ) & 0xFFu;
    const ImU32 g = ( rgb >> 8 ) & 0xFFu;
    const ImU32 b = rgb & 0xFFu;
    const ImU32 a = (ImU32) ( alpha * 255.0f + 0.5f ) & 0xFFu;
    return ( r << IM_COL32_R_SHIFT ) | ( g << IM_COL32_G_SHIFT ) | ( b << IM_COL32_B_SHIFT ) | ( a << IM_COL32_A_SHIFT );
}


/**
 * @brief Nakreslí šrafu: podklad PANEL_MAP_COL_HATCH_BG a šikmé čáry PANEL_MAP_COL_HATCH oříznuté obdélníkem.
 *
 * Šrafa buňky "Over area" a "Not on disk" Block Map, segmentu a čtverečku
 * System a Reserved v Info (K03: jedna funkce pro oba panely). Rozestup
 * čar 4 logické px, tloušťka ui_border_px().
 *
 * @param dl Seznam kreslení.
 * @param a  Levý horní roh (px obrazovky).
 * @param b  Pravý dolní roh (px obrazovky).
 * @pre Uvnitř snímku ImGui; dl je seznam kreslení aktuálního okna.
 * @note Vedlejší efekt: dočasně vloží a odebere ořezový obdélník @p a .. @p b.
 */
void panel_map_draw_hatch ( ImDrawList *dl, ImVec2 a, ImVec2 b );


/**
 * @brief Nakreslí popisek oddílu verzálkami s proložením písmen (UI_FONT_SMALL, vedlejší barva), bez posunu kurzoru.
 *
 * Proložení (R06 finální opravné vlny D4) kreslí znak po znaku stejně jako
 * ui_form_section() v uikit: za každým znakem posun o šířku znaku
 * + velikost písma x UI_FORM_SECTION_TRACKING. Uikit veřejnou funkci pro
 * prostrkaný text mimo formulář nemá (ui_form_section() vyžaduje otevřený
 * formulář), proto ji sdílí Block Map a karty Info odtud.
 *
 * @param dl   Seznam kreslení.
 * @param pos  Levý horní roh textu (px obrazovky).
 * @param text Přeložený popisek (převede se na verzálky); NULL = prázdný.
 * @return Šířka nakresleného textu v px (zaokrouhlená nahoru).
 * @pre Uvnitř snímku ImGui.
 * @post Písmo a kurzor okna se nemění (žádná položka ImGui).
 */
float panel_map_draw_caption ( ImDrawList *dl, ImVec2 pos, const char *text );


/**
 * @brief Jeden segment pruhu pro panel_map_draw_segment_bar() (rozvržení Block Map, obsazenost Info).
 *
 * @par Invarianty:
 * - width >= 0; segment se šířkou 0 se nekreslí a nemůže být pod myší.
 *
 * @par Vlastnictví:
 * - text patří volajícímu a musí platit po dobu volání kreslení.
 */
typedef struct st_PANEL_MAP_BAR_SEG {
    float width;        /**< Šířka v px (panel_map_bar_widths()). */
    bool hatch;         /**< true = šrafa panel_map_draw_hatch() místo plné barvy. */
    ImU32 fill;         /**< Plná barva segmentu (bez šrafy). */
    const char *text;   /**< Přeložený text na střed segmentu; NULL = bez textu. */
    ImU32 text_col;     /**< Barva textu. */
} st_PANEL_MAP_BAR_SEG;


/**
 * @brief Nakreslí pruh segmentů: plochy nebo šrafy zleva doprava, texty na střed, okraj UI_COL_BORDER; vrátí segment pod myší.
 *
 * Levé hrany segmentů se zaokrouhlují dolů, pravá hrana posledního
 * nakresleného segmentu je přesně @p o.x + @p w. Text (UI_FONT_SMALL) se
 * kreslí jen do segmentu širokého aspoň @p text_min_w, do kterého se vejde
 * i s vodorovným odsazením 4 logické px na každé straně. Segment pod myší
 * se hledá jen při @p hover_ok (okno volajícího pod myší).
 *
 * @param dl         Seznam kreslení.
 * @param o          Levý horní roh pruhu (px obrazovky).
 * @param w          Šířka pruhu v px (součet šířek segmentů).
 * @param h          Výška pruhu v px.
 * @param segs       Segmenty zleva doprava.
 * @param n          Počet segmentů.
 * @param text_min_w Nejmenší šířka segmentu s textem v px (0 = bez omezení).
 * @param hover_ok   true = hledat segment pod myší.
 * @return Index segmentu pod myší, nebo -1.
 * @pre Uvnitř snímku ImGui; dl je seznam kreslení aktuálního okna.
 * @post Kurzor okna se nemění (žádná položka ImGui); bublinu kreslí volající.
 */
int panel_map_draw_segment_bar ( ImDrawList *dl, ImVec2 o, float w, float h, const st_PANEL_MAP_BAR_SEG *segs, int n,
                                 float text_min_w, bool hover_ok );


/**
 * @brief Prázdný stav panelu uprostřed zbylé plochy: ikona 32 px a věta 16 px vedlejší barvou (R05 D4, V07 D5).
 *
 * Jako ui_empty_state_ex() (ikona UI_EMPTY_ICON vedlejší barvou, pod ní
 * mezera 8 logických px), ale věta má písmo UI_FONT_BASE (16 px) a vedlejší
 * barvu jako "Click a block or a file." a prázdný stav D3; uikit dává větě
 * hlavní barvu a 14 px. Věta se nezalamuje. Sdílí ho Block Map a Boot
 * Sector (prázdný stav podle zadání `d5-boot.spec.md`).
 *
 * @param icon Kód ikony (ICON_LC_*); NULL = bez ikony.
 * @param text Přeložená věta.
 * @pre Uvnitř okna; kreslí do celé zbylé plochy obsahu.
 * @post Kurzor je pod blokem (Dummy přes celou zbylou plochu).
 */
void panel_map_empty_state ( const char *icon, const char *text );

#endif /* MZDISK_PANEL_MAP_IMGUI_H */
