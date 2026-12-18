/**
 * @file   ui_font_loader.cpp
 * @brief  Načítání písem UI do atlasu ImGui (kontrakty v ui_font_loader.h).
 *
 * Převzato z emulátoru (overlay_style.cpp), bez glib a bez částí overlay menu.
 *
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
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <string>

#include "mzdisk/libs/uikit/ui_font_loader.h"
#include "mzdisk/libs/uikit/ui_utf8.h"

/** @brief Velikost, se kterou se písma přidávají do atlasu (skutečná velikost se volí při PushFont()). */
#define UIFL_FONT_LOAD_SIZE 16.0f
/** @brief Jméno souboru s japonskými znaky slučovaného do písem. */
#define UIFL_FONT_CJK_FILE "NotoSansJP-Regular.ttf"
/** @brief Největší počet souborů písem držených ve sdílené paměti (s_font_data). */
#define UIFL_FONT_DATA_MAX 8

/**
 * @brief Obsah souboru písma načtený jednou a sdílený všemi zdroji písem, které ho používají.
 *
 * Invarianty: path.empty() <=> záznam je volný; u obsazeného záznamu jsou
 * data nenulová a size > 0. Paměť se drží do konce procesu.
 */
typedef struct st_UIFL_FONT_DATA {
    std::string path; /**< cesta souboru (klíč záznamu) */
    char *data;       /**< obsah souboru (malloc); vlastní ho záznam */
    size_t size;      /**< velikost obsahu v bajtech */
} st_UIFL_FONT_DATA;

/** @brief Soubory písem ve sdílené paměti. */
static st_UIFL_FONT_DATA s_font_data[UIFL_FONT_DATA_MAX];
/** @brief Počet čtení souboru písma z disku od startu procesu. */
static int s_font_file_loads = 0;

/** @brief Inter Regular; NULL = nenačteno. */
static ImFont *s_font_ui = NULL;
/** @brief Inter SemiBold; NULL = nenačteno. */
static ImFont *s_font_bold = NULL;
/** @brief JetBrains Mono; NULL = nenačteno. */
static ImFont *s_font_mono = NULL;
/** @brief Ikony Lucide; NULL = nenačteno. */
static ImFont *s_font_icons = NULL;

/**
 * @brief Soukromá oblast Unicode, kterou písma textu nesmějí obsadit.
 *
 * Inter má v soukromé oblasti vlastní glyfy na kódových bodech, kam aplikace
 * slučuje znaky Sharp (mzglyphs.ttf) a ikony výběru souborů; první zdroj
 * písma má přednost, takže by je bez vyloučení zakryl.
 */
static const ImWchar s_private_use_ranges[] = {0xE000, 0xF8FF, 0};

/**
 * @brief Kódové body pod soukromou oblastí Unicode, které se neberou do písma ikon.
 *
 * lucide.ttf má mimo soukromou oblast pomocné glyfy písmen a číslic.
 */
static const ImWchar s_icon_exclude_ranges[] = {0x0001, 0xDFFF, 0};

/**
 * @brief Je cesta běžný soubor?
 * @param path Cesta.
 * @return true = existuje a je to běžný soubor.
 */
static bool uifl_is_file(const std::string &path)
{
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

/**
 * @brief Je cesta adresář?
 * @param path Cesta.
 * @return true = existuje a je to adresář.
 */
static bool uifl_is_dir(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
}

/**
 * @brief Složí cestu z adresáře a jména souboru.
 * @param dir  Adresář.
 * @param file Jméno souboru.
 * @return Cesta s oddělovačem '/'.
 */
static std::string uifl_join(const char *dir, const char *file)
{
    std::string p(dir);
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p += '/';
    return p + file;
}

/**
 * @brief Přidá do atlasu písmo ze souboru v adresáři, pokud soubor existuje.
 * @param atlas      Atlas písem.
 * @param dir        Adresář písem.
 * @param file       Jméno souboru.
 * @param merge      true = sloučit do naposledy přidaného písma.
 * @param no_private true = nebrat glyfy soukromé oblasti Unicode.
 * @param shared     true = obsah souboru sdílet (ui_font_add_shared()); false = obsah vlastní atlas.
 * @return Přidané písmo (při sloučení cílové); NULL = soubor chybí nebo ho nejde načíst.
 */
static ImFont *uifl_add_font_file(ImFontAtlas *atlas, const char *dir, const char *file, bool merge, bool no_private, bool shared)
{
    const std::string path = uifl_join(dir, file);
    ImFont *font = NULL;
    ImFontConfig cfg;
    cfg.MergeMode = merge;
    if (no_private) cfg.GlyphExcludeRanges = s_private_use_ranges;
    if (shared) {
        font = ui_font_add_shared(atlas, path.c_str(), UIFL_FONT_LOAD_SIZE, &cfg, NULL);
    } else if (uifl_is_file(path)) {
        /* chybějící soubor by v AddFontFromFileTTF() skončil chybou uživatele ImGui */
        font = atlas->AddFontFromFileTTF(path.c_str(), UIFL_FONT_LOAD_SIZE, &cfg);
    }
    return font;
}

/**
 * @brief Označují dvě cesty týž soubor písma?
 *
 * Porovnává texty cest: '/' a '\\' jsou stejné, na Windows se nerozlišuje
 * velikost písmen ASCII. Různé zápisy téže cesty nerozpozná (soubor se pak
 * načte dvakrát).
 *
 * @param a První cesta.
 * @param b Druhá cesta.
 * @return true = cesty jsou stejné.
 */
static bool uifl_path_equal(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char ca = (*a == '\\') ? '/' : *a;
        char cb = (*b == '\\') ? '/' : *b;
#ifdef _WIN32
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca + 0x20);
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb + 0x20);
#endif
        if (ca != cb) return false;
    }
    return *a == *b;
}

const void *ui_font_file_data(const char *path, int *size)
{
    if (size) *size = 0;
    if (!path || !*path) return NULL;
    int free_slot = -1;
    for (int i = 0; i < UIFL_FONT_DATA_MAX; i++) {
        if (s_font_data[i].path.empty()) {
            if (free_slot < 0) free_slot = i;
            continue;
        }
        if (uifl_path_equal(s_font_data[i].path.c_str(), path)) {
            if (size) *size = (int)s_font_data[i].size;
            return s_font_data[i].data;
        }
    }
    /* chybějící soubor se neeviduje: příští volání ho zkusí znovu */
    if (free_slot < 0 || !uifl_is_file(path)) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    char *data = NULL;
    long len = -1;
    if (fseek(f, 0, SEEK_END) == 0) len = ftell(f);
    if (len > 0 && len < 0x7FFFFFFFL && fseek(f, 0, SEEK_SET) == 0) {
        data = (char *)malloc((size_t)len);
        if (data && fread(data, 1, (size_t)len, f) != (size_t)len) {
            free(data);
            data = NULL;
        }
    }
    fclose(f);
    if (!data) return NULL;
    s_font_file_loads++;
    s_font_data[free_slot].path = path;
    s_font_data[free_slot].data = data;
    s_font_data[free_slot].size = (size_t)len;
    if (size) *size = (int)len;
    return data;
}

int ui_font_test_file_loads(void)
{
    return s_font_file_loads;
}

ImFont *ui_font_add_shared(ImFontAtlas *atlas, const char *path, float size_pixels, const ImFontConfig *cfg, const ImWchar *glyph_ranges)
{
    if (!atlas) return NULL;
    int size = 0;
    const void *data = ui_font_file_data(path, &size);
    if (!data) return NULL;
    ImFontConfig font_cfg = cfg ? *cfg : ImFontConfig();
    font_cfg.FontDataOwnedByAtlas = false;
    if (font_cfg.Name[0] == '\0') {
        /* jméno zdroje jako u ImFontAtlas::AddFontFromFileTTF(): jméno souboru bez cesty */
        const char *p = path + strlen(path);
        while (p > path && p[-1] != '/' && p[-1] != '\\') p--;
        ui_strlcpy(font_cfg.Name, p, sizeof(font_cfg.Name));
    }
    /* atlas obsah jen čte; ukazatel bez const vyžaduje jeho rozhraní */
    return atlas->AddFontFromMemoryTTF((void *)data, size, size_pixels, &font_cfg, glyph_ranges);
}

bool ui_font_load_overlay_set(ImFontAtlas *atlas, const char *font_dir)
{
    s_font_ui = NULL;
    s_font_bold = NULL;
    s_font_mono = NULL;
    s_font_icons = NULL;
    if (!atlas || !font_dir || !uifl_is_dir(font_dir)) return false;

    /* japonské znaky se slučují do více písem: obsah souboru jednou pro všechna (NotoSansJP má 16 MB) */
    s_font_ui = uifl_add_font_file(atlas, font_dir, "Inter-Regular.ttf", false, true, false);
    if (s_font_ui) uifl_add_font_file(atlas, font_dir, UIFL_FONT_CJK_FILE, true, true, true);
    s_font_bold = uifl_add_font_file(atlas, font_dir, "Inter-SemiBold.ttf", false, true, false);
    if (s_font_bold) uifl_add_font_file(atlas, font_dir, UIFL_FONT_CJK_FILE, true, true, true);
    s_font_mono = uifl_add_font_file(atlas, font_dir, "JetBrainsMono-Regular.ttf", false, true, false);
    if (s_font_mono) uifl_add_font_file(atlas, font_dir, UIFL_FONT_CJK_FILE, true, true, true);

    /* ikony jako samostatné písmo: do písem textu se neslučují, na jejich kódových bodech má aplikace znaky Sharp */
    {
        const std::string path = uifl_join(font_dir, "lucide.ttf");
        ImFontConfig cfg;
        cfg.GlyphExcludeRanges = s_icon_exclude_ranges;
        s_font_icons = ui_font_add_shared(atlas, path.c_str(), UIFL_FONT_LOAD_SIZE, &cfg, NULL);
    }
    return s_font_ui && s_font_bold && s_font_mono && s_font_icons;
}

bool ui_font_overlay_set(ImFont **ui, ImFont **bold, ImFont **mono, ImFont **icons)
{
    if (ui) *ui = s_font_ui;
    if (bold) *bold = s_font_bold;
    if (mono) *mono = s_font_mono;
    if (icons) *icons = s_font_icons;
    return s_font_ui && s_font_bold && s_font_mono && s_font_icons;
}
