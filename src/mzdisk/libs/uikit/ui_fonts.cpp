/**
 * @file   ui_fonts.cpp
 * @brief  Písma UI: naplnění atlasu ImGui písmy Inter, JetBrains Mono a Lucide pro všechna okna i overlay menu.
 *
 * Kontrakty jsou v ui_fonts.h.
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

#include <stdio.h>
#include <sys/stat.h>

#include <string>

#include "mzdisk/libs/imgui/imgui.h"

#include "mzdisk/libs/igfd/CustomFont.cpp" /* data písma ikon výběru souborů (static) */
#include "mzdisk/libs/igfd/CustomFont.h"
#include "mzdisk/libs/uikit/ui_font_loader.h"
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/ui_tokens.h"

/** @brief Neproporcionální písmo; NULL = nenačteno. */
static ImFont *s_mono = NULL;
/** @brief Tučnější písmo; NULL = nenačteno. */
static ImFont *s_bold = NULL;
/** @brief Písmo ikon Lucide; NULL = nenačteno. */
static ImFont *s_icons = NULL;

/**
 * @brief Rozsahy zálohy DroidSans: latinka včetně Latin Extended-A a B a cyrilice.
 *
 * Stejné rozsahy mělo základní písmo, dokud jím byl DroidSans. Rozsahy
 * v tomto souboru (GlyphRanges) glyfy zdroje neomezují; uplatní se jen
 * u rendereru bez dynamických textur, který glyfy připravuje předem.
 */
static const ImWchar s_fallback_ranges[] = {0x0020, 0x024F, 0x0400, 0x04FF, 0};

/** @brief Rozsah ikon výběru souborů (IGFD). */
static const ImWchar s_igfd_ranges[] = {ICON_MIN_IGFD, ICON_MAX_IGFD, 0};

/**
 * @brief Rozsahy glyfů mzglyphs.ttf.
 *
 * U+E000 je ikona kazety, U+E100 až U+E4FF čtyři znakové sady CG-ROM po
 * 256 znacích (E1xx = EU1, E2xx = EU2, E3xx = JP1, E4xx = JP2).
 */
static const ImWchar s_mzglyphs_ranges[] = {0xE000, 0xE000, 0xE100, 0xE4FF, 0};

/**
 * @brief Je cesta běžný soubor?
 *
 * ImFontAtlas::AddFontFromFileTTF() při chybějícím souboru hlásí chybu
 * uživatele ImGui, která v sestavení se zapnutými asserty ukončí proces;
 * existence se proto ověřuje předem.
 *
 * @param path Cesta nebo NULL.
 * @return true = soubor existuje.
 */
static bool ui_fonts_file_exists(const char *path)
{
    struct stat st;
    return path && stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/**
 * @brief Složí cestu ze dvou nebo tří částí oddělených '/'.
 * @param a První část (neprázdná).
 * @param b Druhá část.
 * @param c Třetí část nebo NULL.
 * @return Složená cesta.
 */
static std::string ui_fonts_join(const std::string &a, const char *b, const char *c = NULL)
{
    std::string p = a;
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p += '/';
    p += b;
    if (c) {
        p += '/';
        p += c;
    }
    return p;
}

/**
 * @brief Sloučí do písma glyfy mzglyphs.ttf, pokud soubor existuje.
 * @param atlas Atlas písem.
 * @param dst   Cílové písmo.
 * @param path  Cesta souboru mzglyphs.ttf nebo NULL.
 */
static void ui_fonts_merge_mzglyphs(ImFontAtlas *atlas, ImFont *dst, const char *path)
{
    if (!dst || !ui_fonts_file_exists(path)) return;
    ImFontConfig cfg;
    cfg.MergeMode = true;
    cfg.DstFont = dst;
    cfg.PixelSnapH = true;
    /* velikost sloučeného zdroje se bere poměrem k referenční velikosti prvního zdroje písma */
    atlas->AddFontFromFileTTF(path, UI_FONT_BASE * UI_FONTS_MZGLYPHS_RATIO, &cfg, s_mzglyphs_ranges);
}

bool ui_fonts_load(ImFontAtlas *atlas, const char *res_dir)
{
    s_mono = NULL;
    s_bold = NULL;
    s_icons = NULL;
    if (!atlas) {
        ui_font_load_overlay_set(NULL, NULL);
        return false;
    }

    /* prázdná cesta = adresář nezadán (ui_font_load_overlay_set() a ui_fonts_file_exists() ji odmítnou) */
    const std::string res(res_dir ? res_dir : "");
    const std::string font_dir = res_dir ? ui_fonts_join(res, "fonts") : std::string();
    const std::string base_path = res_dir ? ui_fonts_join(font_dir, UI_FONTS_BASE_FILE) : std::string();
    const std::string cjk_path = res_dir ? ui_fonts_join(font_dir, "NotoSansJP-Regular.ttf") : std::string();
    const std::string droid_path = res_dir ? ui_fonts_join(font_dir, "DroidSans.ttf") : std::string();
    const std::string mzglyphs_path = res_dir ? ui_fonts_join(res, "symbols", "mzglyphs.ttf") : std::string();

    /* Bez Inter by prvním písmem atlasu bylo některé z dalších písem; základ pak dělá vestavěné písmo. Bitmapová
     * varianta jako dosud (AddFontDefault() by volila podle měřítka písma nastaveného v okamžiku volání). */
    const bool have_base = ui_fonts_file_exists(base_path.c_str());
    if (!have_base) {
        ImFontConfig builtin_cfg;
        builtin_cfg.SizePixels = UI_FONT_BASE;
        atlas->AddFontDefaultBitmap(&builtin_cfg);
    }

    /* Inter Regular (s japonskými znaky), Inter SemiBold, JetBrains Mono a ikony Lucide; Inter je v prázdném atlasu první */
    ui_font_load_overlay_set(atlas, font_dir.c_str());
    ImFont *ui = NULL;
    ui_font_overlay_set(&ui, &s_bold, &s_mono, &s_icons);
    ImFont *base = atlas->Fonts[0];
    IM_ASSERT(!have_base || base == ui);

    /* vestavěné písmo japonské znaky od ui_font_load_overlay_set() nedostalo */
    if (!have_base && ui_fonts_file_exists(cjk_path.c_str())) {
        ImFontConfig cjk_cfg;
        cjk_cfg.MergeMode = true;
        cjk_cfg.DstFont = base;
        cjk_cfg.OversampleH = 2;
        cjk_cfg.OversampleV = 1;
        cjk_cfg.PixelSnapH = true;
        if (!ui_font_add_shared(atlas, cjk_path.c_str(), UI_FONT_BASE, &cjk_cfg, atlas->GetGlyphRangesJapanese())) {
            atlas->AddFontFromFileTTF(cjk_path.c_str(), UI_FONT_BASE, &cjk_cfg, atlas->GetGlyphRangesJapanese());
        }
    }

    { /* ikony výběru souborů */
        ImFontConfig cfg;
        cfg.MergeMode = true;
        cfg.DstFont = base;
        cfg.PixelSnapH = true;
        atlas->AddFontFromMemoryCompressedBase85TTF(FONT_ICON_BUFFER_NAME_IGFD, UI_FONT_BASE, &cfg, s_igfd_ranges);
    }

    /* znaky Sharp do základního i neproporcionálního písma (pohled paměti je umí kreslit oběma) */
    ui_fonts_merge_mzglyphs(atlas, base, mzglyphs_path.c_str());
    ui_fonts_merge_mzglyphs(atlas, s_mono, mzglyphs_path.c_str());

    /* záloha za znaky, které základní písmo nemá: poslední zdroj, uplatní se jen tam, kde dřívější zdroje glyf nemají */
    if (ui_fonts_file_exists(droid_path.c_str())) {
        ImFontConfig cfg;
        cfg.MergeMode = true;
        cfg.DstFont = base;
        cfg.OversampleH = 3;
        cfg.OversampleV = 3;
        cfg.PixelSnapH = true;
        atlas->AddFontFromFileTTF(droid_path.c_str(), UI_FONT_BASE, &cfg, s_fallback_ranges);
    }

    return have_base;
}

ImFont *ui_font_text(void)
{
    if (!ImGui::GetCurrentContext()) return NULL;
    ImGuiIO &io = ImGui::GetIO();
    if (io.FontDefault) return io.FontDefault;
    return (io.Fonts && io.Fonts->Fonts.Size > 0) ? io.Fonts->Fonts[0] : NULL;
}

ImFont *ui_font_mono(void)
{
    return s_mono;
}

ImFont *ui_font_bold(void)
{
    return s_bold;
}

ImFont *ui_font_icons(void)
{
    return s_icons;
}
