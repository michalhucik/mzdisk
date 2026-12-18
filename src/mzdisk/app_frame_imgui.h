/**
 * @file app_frame_imgui.h
 * @brief Render rámu aplikace přes ImGui (C++): levý navigační sloupec
 *        s kartou disku a šířka sloupce.
 *
 * Logika položek, dostupnosti a šířky je v čistém C (app_frame.h); tento
 * modul ji jen kreslí. Hlavička je jen pro C++ (volá ji app_imgui.cpp).
 *
 * @par Vlákna
 * Jen UI vlákno, uvnitř snímku ImGui.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_APP_FRAME_IMGUI_H
#define MZDISK_APP_FRAME_IMGUI_H

#ifndef __cplusplus
#error "app_frame_imgui.h je jen pro C++"
#endif

struct st_MZDISK_SESSION;


/**
 * @brief Šířka navigačního sloupce v px pro aktuální jazyk a měřítko UI.
 *
 * Změří přeložené popisky všech položek (písmo UI_FONT_BASE) a popisky
 * skupin verzálkami (písmo UI_FONT_SMALL) stejným písmem a velikostí, jakými
 * se kreslí, převede je na logické px a předá mzdisk_frame_nav_width().
 * Měří se při každém volání (11 krátkých textů), bez mezipaměti.
 *
 * @return ui_px(max(200, nejširší popisek + 60)) v px.
 * @pre Uvnitř snímku ImGui (CalcTextSize potřebuje platné písmo).
 */
float mzdisk_frame_nav_width_px ( void );


/**
 * @brief Vykreslí levý navigační sloupec session s kartou disku.
 *
 * Sloupec má šířku mzdisk_frame_nav_width_px() a výšku zbývající plochy
 * okna, plochu UI_COL_CARD a vpravo dělicí linku (ui_group_panel_begin()).
 * Nahoře je karta disku (jméno souboru zkrácené uprostřed, tečka
 * neuložených změn, čip typu FS a velikost), pod ní skupiny Disk, Data
 * a Filesystem s položkami (ikona, popisek; stavy normální, najetí,
 * vybraný). Bez FS panelů má skupina Filesystem místo položek text
 * "No filesystem recognized". Quick Disk (s->media == MZDISK_MEDIA_QD) má
 * čip "Quick Disk QDF|MZQ", jen položky dostupné pro QD
 * (mzdisk_frame_tab_available_media(): Info, Track, Hexdump, Directory,
 * Maintenance) a skupinu "Files" (mzdisk_frame_group_label_media()).
 * Vybraná je položka mzdisk_frame_resolve_tab_media(s->active_tab, s->media,
 * mzdisk_session_has_fs_panels(s)).
 *
 * Další prvek volající položí vpravo od sloupce přes ImGui::SameLine().
 *
 * @param s Session s načteným médiem (DSK nebo Quick Disk).
 * @return Záložka (en_MZDISK_TAB), na kterou uživatel v tomto snímku klikl
 *         (vždy dostupná), jinak -1. s->active_tab funkce NEmění, nastavuje
 *         ho volající.
 * @pre Uvnitř okna; s != NULL a mzdisk_session_has_media(s).
 * @post Zásobníky stylů, barev, písem a vnořených oken jsou vyvážené.
 */
int mzdisk_frame_render_nav ( struct st_MZDISK_SESSION *s );


/**
 * @brief Vynutí vzhled najetí na položku navigace (jen režim snímků).
 *
 * Položka panelu tab se pak kreslí v každém snímku jako při najetí myší
 * (plocha UI_COL_RAISED; vybraná položka zůstává vybraná), bez ohledu na
 * polohu myši. Chování (klik, bublina, fokus) se nemění. Bez volání
 * zůstává výchozí -1, tedy žádné vynucení.
 *
 * @param tab en_MZDISK_TAB položky, nebo -1 = vynucení vypnout.
 * @post Platí pro všechny další volání mzdisk_frame_render_nav() ve všech
 *       oknech (režim snímků má jedinou session).
 */
void mzdisk_frame_set_shot_hover_tab ( int tab );

#endif /* MZDISK_APP_FRAME_IMGUI_H */
