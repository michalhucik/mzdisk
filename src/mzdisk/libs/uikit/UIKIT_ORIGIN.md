# Původ modulu uikit

Sdílený UI modul převzatý z emulátoru mz800new (`src/ui-imgui/uikit/`).

- Zdrojový repozitář: `~/projects/mz800new`
- Zdrojový commit (master): `250c013de`
- Převzato: 2026-12-17 (předtím 2026-12-13 z `cd3709557`, první převzetí 2026-12-09 z `e17d2b792`)

## Pravidlo

**Kanonická kopie je emulátor.** Změny sdílených souborů (tokeny, měřítko,
téma, widgety) se dělají v emulátoru a do mzdisku se přenášejí kopií a
opakováním úprav z tabulky níže. Lokální úprava v mzdisku je dovolená jen
tam, kde je uvedena jako odchylka; jiná lokální změna se musí vrátit do
emulátoru. Hodnoty tokenů (`ui_tokens.h`: základní písmo 16 logických px,
ruční měřítko 75 až 150 %, výchozí 100 %) musí zůstat shodné s emulátorem.

## Soubory a úpravy

| Soubor | Úpravy proti emulátoru |
|---|---|
| `ui_tokens.h` | jen cesta include (`mzdisk/libs/imgui/imgui.h`) |
| `ui_scale.h/.cpp` | include cesty; komentář o ukládání ručního měřítka upraven pro mzdisk (soubor `ui_scale_cfg.h` se nekopíruje; mzdisk měřítko ukládá sám jako `ui_scale_percent` v `[settings]` souboru `mzdisk.ini`, `config.c`); komentář stále zmiňuje `ui_scale_cfg.h` jako příklad z emulátoru |
| `ui_theme.h/.cpp` | jen include cesty |
| `ui_fonts.h/.cpp` | include cesty; data písma ikon IGFD z `mzdisk/libs/igfd/CustomFont.cpp/.h`; načítání sady písem přes `ui_font_load_overlay_set()` místo `overlay_style_load_fonts()`; bez glib (`g_build_filename`, `g_file_test`, `g_free` nahrazeno `std::string` a `stat()`) |
| `ui_window.h/.cpp` | include cesty; odstraněn `auto_layout` (viz odchylky) |
| `ui_form.h/.cpp` | include cesty; `g_utf8_strup`/`g_free` -> `ui_utf8_strup`/`free` |
| `ui_widgets.h/.cpp` | include cesty (`mzdisk/i18n.h`, `IconsLucide.h` z uikit); `g_utf8_strup`, `g_utf8_find_prev_char`, `g_free` -> `ui_utf8_strup`, vlastní zkrácení na hranici znaku, `free` |
| `ui_table_tool.h/.cpp` | include cesty; `g_ascii_tolower` -> místní `ut_ascii_tolower`, `g_utf8_casefold` -> `ui_utf8_casefold`, `g_strlcpy` -> `ui_strlcpy` |
| `IconsLucide.h` | beze změny (z `src/ui-imgui/overlay/res/`), licence v `IconFontCppHeaders-licence.txt` |
| `ui_font_loader.h/.cpp` | NOVÝ soubor: část `overlay_style.cpp` (`overlay_style_add_shared_font` -> `ui_font_add_shared`, `overlay_style_load_fonts` -> `ui_font_load_overlay_set`, `overlay_style_fonts_loaded` -> `ui_font_overlay_set`, sdílená paměť souborů písem); bez glib (`fopen`/`stat`/`malloc`) a bez částí overlay menu |
| `ui_utf8.h/.cpp` | NOVÝ soubor: náhrada použitých funkcí glib (`ui_utf8_strup`, `ui_utf8_casefold`, `ui_strlcpy`) |

Nekopírováno: `ui_chip.*` a `ui_scale_cfg.*`. Zbývající soubory na ně nemají
žádný odkaz (kontrola `grep ui_chip\|ui_scale_cfg`: jediný zbytek je zmínka
v komentáři `ui_scale.h`, viz tabulka).

## Převzetí z `250c013de` (2026-12-17)

Změny emulátoru `cd3709557..250c013de` v kopírovaných souborech (oba návrhy
poslal mzdisk, přeneseny jako patch, odchylky z tabulky výše zůstaly):

- `6370138b5`: `ui_table_tool.cpp/.h`, vypnutý přepínač lišty má barvu textu
  jako tlačítko (`UI_COL_TEXT`), tlumená vypadala jako zakázaný prvek.
- `250c013de`: `ui_widgets.cpp/.h` přidává `ui_slider_float_step()`, posuvník,
  jehož hodnota jde jen po násobcích kroku. Používá ho UI scale v Settings.

## Převzetí z `cd3709557` (2026-12-13)

Změny emulátoru `e17d2b792..cd3709557` v kopírovaných souborech (přeneseny
trojcestným sloučením na kopii mzdisku; odchylky z tabulky výše zůstaly
řádek po řádku stejné, `diff` každého souboru proti `cd3709557` obsahuje
jen je):

- `96e4cf2b8` (ImGui 1.92.9b): `ui_theme.cpp/.h` zapisuje
  `ImGuiCol_CheckboxSelectedBg` (`UI_COL_RAISED`) a `SeparatorSize`
  (stejně jako tloušťky okrajů); `ui_widgets.cpp/.h` přidává
  `ui_draw_sampler_nearest_begin()` a `ui_draw_sampler_nearest_end()`.
- `241bc339f`: `AddRect` v `ui_form.cpp`, `ui_table_tool.cpp`
  a `ui_widgets.cpp` v pořadí argumentů ImGui 1.92.8 (tloušťka před příznaky).
- `9d0550e9c`: jen Doxygen `ui_viewports_sync_order()` v `ui_window.h`.
- `3fa866510`: `ui_table_tool.cpp/.h` přidává `ui_statusline_led_toggles()`,
  `st_UI_STATUSLINE_TOGGLE` a makra `UI_STATUSLINE_TOGGLE*`.

Převzaté API, které mzdisk nepoužívá: `ui_statusline_led_toggles()`
(s typem a makry výše), `ui_draw_sampler_nearest_begin()`/`_end()` (textury
mzdisku jsou `GL_LINEAR`, výchozí sampler backendu je také lineární)
a `ui_viewports_sync_order()` (beze změny kódu, jen dokumentace).

Zastaralé API ImGui: `ui_fonts.cpp` volá `ImFontAtlas::GetGlyphRangesJapanese()`,
které s `IMGUI_DISABLE_OBSOLETE_FUNCTIONS` neexistuje. Shodně s emulátorem
(`devdoc/imgui-patches/prehled_zmen.md`, oddíl 5.5) se ponechává; mzdisk
tento symbol nedefinuje. Případná náhrada patří nejdřív do emulátoru.

## Odchylky chování

1. **UTF-8 velká a malá písmena (glib -> `ui_utf8.cpp`).** `ui_utf8_strup()`
   a `ui_utf8_casefold()` mapují ASCII, Latin-1 Supplement a Latin Extended-A
   (čeština, slovenština, polština, němčina bez "ß"); ostatní znaky (řečtina,
   cyrilice, ...) a neplatné bajty zůstávají beze změny. Glib převádí "ß" na
   "SS" (změna délky); mzdisk ne, délka výsledku v bajtech je vždy shodná se
   vstupem. Casefold je převod na malá písmena, ne plný Unicode casefold.
2. **Zkrácení v `ui_text_upper()`.** Jen náhrada glib funkce
   `g_utf8_find_prev_char()` vlastním cyklem (ustoupí na začátek znaku od
   pozice `size - 1`), chování je shodné včetně neplatného UTF-8: když se
   nenajde úvodní bajt, glib vrací NULL, emulátor z toho udělá `n = 0` a
   cyklus se zastaví také na `n == 0`.
3. **Bez `auto_layout` v `ui_window.cpp`.** `UI_WINDOW_PLACE_PORTRAIT` a
   `UI_WINDOW_PLACE_NEAR_MOUSE` se v mzdisku chovají shodně: první umístění
   okna (jen `ImGuiCond_FirstUseEver`) je střed hlavního viewportu.
   `UI_WINDOW_PLACE_HINT_W/H` zůstávají definované, ale nepoužívají se.
4. **Načítání písem bez glib.** `ui_font_file_data()` čte soubory přes
   `fopen` a `ui_fonts.cpp`/`ui_font_loader.cpp` ověřují existenci přes
   `stat()`; porovnání cest na Windows nerozlišuje velikost písmen ASCII
   (v emulátoru podmíněno `G_OS_WIN32`, zde `_WIN32`).
5. **Cesty s jiným než ASCII na Windows.** Glib (`g_file_test`,
   `g_file_get_contents`) bere cesty v UTF-8 (široké WinAPI); `stat()` a
   `fopen()` používají ANSI kódovou stránku, takže cesta s ne-ASCII znaky
   na Windows selže. mzdisk dnes používá relativní `./ui_resources/...`.
6. **Počítadlo `ui_font_test_file_loads()`.** Emulátor zvyšuje
   `s_font_file_loads` i po načtení prázdného souboru; kopie jen po úspěšném
   načtení (prázdný soubor se nepočítá). Počítadlo slouží jen testům.
