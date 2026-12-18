/**
 * @file   ui_font_loader.h
 * @brief  Načítání písem UI do atlasu ImGui: sdílená paměť souborů písem a sada Inter / JetBrains Mono / Lucide.
 *
 * Převzato z emulátoru (overlay_style.cpp: overlay_style_add_shared_font(),
 * overlay_style_load_fonts()), bez glib a bez částí týkajících se overlay menu.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 *
 * Copyright (C) 2026 Michal Hucik <hucik@ordoz.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef MZDISK_UIKIT_UI_FONT_LOADER_H
#define MZDISK_UIKIT_UI_FONT_LOADER_H

#include "mzdisk/libs/imgui/imgui.h"

/**
 * @brief Vrátí obsah souboru písma načtený jednou a sdílený všemi zdroji písem, které ho používají.
 *
 * Soubor se čte z disku při prvním dotazu na danou cestu a drží se v paměti
 * do konce procesu (atlas ImGui data zdroje s FontDataOwnedByAtlas = false
 * nevlastní). Cesty se porovnávají jako text: '/' a '\\' jsou stejné, na
 * Windows se nerozlišuje velikost písmen ASCII. Chybějící soubor se
 * neeviduje, příští volání ho zkusí znovu. Sdílí se nejvýše 8 souborů.
 *
 * @param path Cesta k souboru písma.
 * @param size Výstup: velikost obsahu v bajtech (0 při chybě); smí být NULL.
 * @return Ukazatel na obsah (vlastní ho modul, neuvolňovat); NULL = soubor chybí, je prázdný, příliš velký nebo je plná tabulka.
 */
const void *ui_font_file_data(const char *path, int *size);

/**
 * @brief Počet čtení souboru písma z disku od startu procesu (pro testy sdílení).
 * @return Počet čtení.
 */
int ui_font_test_file_loads(void);

/**
 * @brief Přidá do atlasu písmo ze sdíleného obsahu souboru (ui_font_file_data()).
 *
 * @param atlas        Atlas písem; NULL = vrátí NULL.
 * @param path         Cesta souboru písma.
 * @param size_pixels  Velikost písma v pixelech.
 * @param cfg          Konfigurace zdroje nebo NULL pro výchozí. FontDataOwnedByAtlas se vždy nastaví na false;
 *                     prázdné jméno zdroje se nahradí jménem souboru bez cesty.
 * @param glyph_ranges Rozsahy glyfů nebo NULL.
 * @return Přidané písmo (při MergeMode cílové písmo); NULL = soubor nejde načíst.
 */
ImFont *ui_font_add_shared(ImFontAtlas *atlas, const char *path, float size_pixels, const ImFontConfig *cfg, const ImWchar *glyph_ranges);

/**
 * @brief Naplní atlas sadou písem UI: Inter Regular, Inter SemiBold, JetBrains Mono a ikony Lucide.
 *
 * Do každého z prvních tří písem se slučují japonské znaky z NotoSansJP-Regular.ttf
 * (bez glyfů soukromé oblasti Unicode). Lucide je samostatné písmo bez
 * slučování a bez glyfů pod U+E000. Chybějící soubor se přeskočí. Před
 * načtením se vynulují ukazatele vrácené ui_font_overlay_set().
 *
 * @param atlas    Atlas písem; NULL (nebo neexistující font_dir) = jen vynuluje a vrátí false.
 * @param font_dir Adresář písem (ui_resources/imgui/fonts).
 * @return true = načtena všechna čtyři písma.
 */
bool ui_font_load_overlay_set(ImFontAtlas *atlas, const char *font_dir);

/**
 * @brief Vrátí písma načtená posledním ui_font_load_overlay_set().
 *
 * @param ui    Výstup: Inter Regular nebo NULL; smí být NULL.
 * @param bold  Výstup: Inter SemiBold nebo NULL; smí být NULL.
 * @param mono  Výstup: JetBrains Mono nebo NULL; smí být NULL.
 * @param icons Výstup: Lucide nebo NULL; smí být NULL.
 * @return true = všechna čtyři písma jsou načtená.
 */
bool ui_font_overlay_set(ImFont **ui, ImFont **bold, ImFont **mono, ImFont **icons);

#endif /* MZDISK_UIKIT_UI_FONT_LOADER_H */
