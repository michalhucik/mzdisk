/**
 * @file panel_qd_track_imgui.cpp
 * @brief ImGui render panelu Track Quick Disku podle konceptu v2: souhrn, pruh nálezu, ovládání, mapa stopy, legenda, tabulka bloků a detail.
 *
 * Rozvržení podle `devdocs/quick-disk/concepts/track.spec.md` (v2). Data
 * (bloky, úseky, vlastníci, CRC, výběr, zvětšení, osa) počítá
 * panel_qd_track.c; tento soubor jen kreslí, mění výběr a zvětšení
 * a vrací požadavky na přepnutí panelu. Barvy mapy jsou konstanty
 * PANEL_QD_TRACK_COL_* a paleta souborů Block Map (panel_map_palette,
 * pravidlo R4), ostatní barvy tokeny uikit. Rozměry v logických px přes
 * ui_px(). Prvky panelu nemají klávesovou navigaci ImGui
 * (ImGuiItemFlags_NoNav): šipky, Enter a Esc obsluhuje panel sám a klávesy
 * navigace si přivlastní (track_keys(), bug 2026-12-16-003).
 *
 * Řádek závorky a značek nad pásem má 52 px: řádek závorky (TRK_BRACKET_H)
 * a řádek značek (TRK_MARKS_H), aby se popisek rozsahu počtu, závorka
 * a čísla značek nepřekrývaly (rozhodnutí z review výsledku 2026-12-15,
 * `devdocs/quick-disk/concepts/track.spec.md`, oddíl Mapa stopy).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

extern "C" {
#include "panels/panel_qd_track.h"
#include "panels/panel_qd_info.h"
#include "panels/panel_map.h"
#include "config.h"
#include "i18n.h"
}

#include "dialogs_imgui.h"
#include "panels/panel_qd_track_imgui.h"
#include "panels/panel_dir_imgui.h"
#include "panels/panel_map_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"


/** @brief Výška řádku souhrnu (logické px). */
#define TRK_SUMMARY_H 24.0f

/** @brief Mezera mezi položkami souhrnu (logické px). */
#define TRK_SUMMARY_GAP 24.0f

/** @brief Vodorovný vnitřní okraj čipu stavu (logické px). */
#define TRK_CHIP_PAD_X 8.0f

/** @brief Nejmenší vodorovný odstup značky "Protected" od popisku rozsahu počtu (logické px, kritik Track N2). */
#define TRK_PROT_GAP 16.0f

/** @brief Výška řádku závorky rozsahu počtu a značek "Protected" (logické px). */
#define TRK_BRACKET_H 20.0f

/** @brief Výška řádku značek bloků nad pásem (čárka a číslo, dvě úrovně, logické px). */
#define TRK_MARKS_H 32.0f

/** @brief Výška pásu stopy (logické px). */
#define TRK_BAND_H 32.0f

/** @brief Výška osy pod pásem (logické px). */
#define TRK_AXIS_H 20.0f

/** @brief Délka čárky osy (logické px). */
#define TRK_AXIS_TICK 4.0f

/** @brief Výška řádku legendy (logické px). */
#define TRK_LEGEND_H 20.0f

/** @brief Mezera mezi položkami legendy (logické px). */
#define TRK_LEGEND_GAP 16.0f

/** @brief Mezera mezi vzorkem a popiskem legendy (logické px). */
#define TRK_LEGEND_SWATCH_GAP 6.0f

/** @brief Šířka plného vzorku legendy (logické px). */
#define TRK_SWATCH_W 16.0f

/** @brief Výška plného vzorku legendy (logické px). */
#define TRK_SWATCH_H 8.0f

/** @brief Výška svislé čáry vzorku krátké kategorie (logické px). */
#define TRK_SWATCH_LINE_H 12.0f

/** @brief Šířka čáry vzorku krátké kategorie a nejmenší šířka bloku v pásu (logické px). */
#define TRK_LINE_W 2.0f

/** @brief Délka čárky značky bloku nad pásem (logické px). */
#define TRK_MARK_TICK 8.0f

/** @brief Posun druhé úrovně popisků značek nahoru (logické px). */
#define TRK_MARK_STEP 12.0f

/** @brief Vodorovný okraj čísla uvnitř segmentu: číslo se kreslí, když se vejde i s ním (logické px, celkem 8). */
#define TRK_NUM_PAD 4.0f

/** @brief Nejmenší strana cíle kliknutí na značku (logické px). */
#define TRK_MARK_HIT 16.0f

/** @brief Tolerance kliknutí kolem čáry krátkého bloku (logické px). */
#define TRK_SHORT_HIT 4.0f

/** @brief Délka čárky přerušovaného obrysu chráněného bloku (logické px). */
#define TRK_DASH 4.0f

/** @brief Rozestup čar šrafy vzoru (logické px). */
#define TRK_HATCH_STEP 4.0f

/** @brief Výška sbaleného řádku detailu v úzkém okně (logické px). */
#define TRK_STRIP_H 28.0f

/** @brief Počet řádků rozbaleného detailu v úzkém okně (ve dvou sloupcích). */
#define TRK_STRIP_ROWS 4

/** @brief Nejmenší výška plochy tabulky stopy bez bloků v úzkém panelu: záhlaví, věta a Open Maintenance (logické px). */
#define TRK_EMPTY_MIN_H 144.0f

/** @brief Mezera mezi popiskem oddílu a jeho obsahem (logické px, jako Block Map). */
#define TRK_CAPTION_GAP 4.0f

/** @brief Velikost bufferu textů panelu. */
#define TRK_TEXT 160


/**
 * @brief Poloha bloku v pásu a umístění jeho čísla pro jeden snímek.
 *
 * Invarianty: `xa <= xb`; `visible == false` = blok leží mimo zobrazený
 * rozsah (ostatní členy nejsou platné); `mark_level` je -1 (číslo uvnitř
 * segmentu), 0 nebo 1 (číslo nad pásem v dané úrovni) nebo 2 (jen čárka).
 */
typedef struct st_TRK_GEOM {
    bool visible;       /**< Blok zasahuje do zobrazeného rozsahu. */
    float xa;           /**< Levá hrana segmentu (px, oříznutá na pás). */
    float xb;           /**< Pravá hrana segmentu (px, nejméně xa + TRK_LINE_W). */
    bool narrow;        /**< Segment je užší než TRK_LINE_W (kreslí se čárou). */
    int mark_level;     /**< Umístění čísla (viz invarianty). */
    ImRect mark_hit;    /**< Cíl kliknutí na značku (jen mark_level >= 0). */
    float mark_x;       /**< Levá hrana čísla značky (px). */
} st_TRK_GEOM;


/**
 * @brief Kontext jednoho snímku panelu.
 */
typedef struct st_TRK_CTX {
    st_PANEL_QD_TRACK_DATA *d;          /**< Model. */
    const st_MZDSK_QD_DOC *doc;         /**< Dokument. */
    const st_PANEL_QD_INFO_DATA *info;  /**< Model Info (nálezy). */
    bool jp;                            /**< Jména souborů v japonské sadě. */
    int page_rows;                      /**< Počet celých řádků těla tabulky (krok PgUp a PgDn, aspoň 1); nastaví render_table(). */
    st_PANEL_QD_TRACK_FRAME frame;      /**< Výsledek snímku. */
} st_TRK_CTX;


/**
 * @brief Převod barvy 0xRRGGBB na ImU32.
 * @param rgb Barva.
 * @return Barva s plným krytím.
 */
static ImU32 trk_rgb ( uint32_t rgb )
{
    return panel_map_rgb ( rgb );
}


/**
 * @brief X offsetu stopy v pásu.
 * @param d  Model.
 * @param x0 Levá hrana pásu.
 * @param w  Šířka pásu.
 * @param off Offset ve stopě (smí být mimo zobrazený rozsah).
 * @return X v px (neoříznuté).
 */
static float trk_x ( const st_PANEL_QD_TRACK_DATA *d, float x0, float w, double off )
{
    if ( d->view_len == 0 ) return x0;
    return x0 + (float) ( ( off - (double) d->view_start ) * (double) w / (double) d->view_len );
}


/**
 * @brief Offset stopy pod x v pásu.
 * @param d  Model.
 * @param x0 Levá hrana pásu.
 * @param w  Šířka pásu.
 * @param x  X v px.
 * @return Offset oříznutý na stopu.
 */
static uint32_t trk_off ( const st_PANEL_QD_TRACK_DATA *d, float x0, float w, float x )
{
    if ( w <= 0.0f || d->track_size == 0 ) return 0;
    double off = (double) d->view_start + (double) ( x - x0 ) * (double) d->view_len / (double) w;
    if ( off < 0.0 ) off = 0.0;
    if ( off > (double) ( d->track_size - 1 ) ) off = (double) ( d->track_size - 1 );
    return (uint32_t) off;
}


/**
 * @brief Šrafa vzoru: podklad PANEL_QD_TRACK_COL_PATTERN_BG a šikmé čáry PANEL_QD_TRACK_COL_PATTERN.
 *
 * Čáry se ořezávají výpočtem (ne ořezovým obdélníkem), aby žádný vrchol
 * neležel mimo obdélník.
 *
 * @param dl Seznam kreslení.
 * @param a  Levý horní roh.
 * @param b  Pravý dolní roh.
 */
static void trk_hatch ( ImDrawList *dl, ImVec2 a, ImVec2 b )
{
    if ( b.x <= a.x || b.y <= a.y ) return;
    dl->AddRectFilled ( a, b, trk_rgb ( PANEL_QD_TRACK_COL_PATTERN_BG ) );
    const float h = b.y - a.y;
    const float step = ui_px ( TRK_HATCH_STEP );
    const ImU32 col = trk_rgb ( PANEL_QD_TRACK_COL_PATTERN );
    const float bw = ui_border_px ();
    /* čára z (x, b.y) do (x + h, a.y), sjednocená s ostatními přes absolutní mřížku kroků */
    float start = floorf ( ( a.x - h ) / step ) * step;
    for ( float x = start; x < b.x; x += step ) {
        float x1 = x, y1 = b.y, x2 = x + h, y2 = a.y;
        if ( x1 < a.x ) {
            y1 -= a.x - x1;
            x1 = a.x;
        }
        if ( x2 > b.x ) {
            y2 += x2 - b.x;
            x2 = b.x;
        }
        if ( x2 <= x1 || y1 <= y2 ) continue;
        dl->AddLine ( ImVec2 ( x1, y1 ), ImVec2 ( x2, y2 ), col, bw );
    }
}


/**
 * @brief Přerušovaný obdélníkový obrys (chráněný blok).
 * @param dl  Seznam kreslení.
 * @param a   Levý horní roh obrysu.
 * @param b   Pravý dolní roh obrysu.
 * @param col Barva.
 * @param t   Tloušťka čáry v px.
 */
static void trk_dashed_rect ( ImDrawList *dl, ImVec2 a, ImVec2 b, ImU32 col, float t )
{
    const float dash = ui_px ( TRK_DASH );
    for ( float x = a.x; x < b.x; x += 2.0f * dash ) {
        const float e = ( x + dash < b.x ) ? x + dash : b.x;
        dl->AddRectFilled ( ImVec2 ( x, a.y ), ImVec2 ( e, a.y + t ), col );
        dl->AddRectFilled ( ImVec2 ( x, b.y - t ), ImVec2 ( e, b.y ), col );
    }
    for ( float y = a.y; y < b.y; y += 2.0f * dash ) {
        const float e = ( y + dash < b.y ) ? y + dash : b.y;
        dl->AddRectFilled ( ImVec2 ( a.x, y ), ImVec2 ( a.x + t, e ), col );
        dl->AddRectFilled ( ImVec2 ( b.x - t, y ), ImVec2 ( b.x, e ), col );
    }
}


/**
 * @brief Barva výplně bloku v pásu (soubor barvou palety Block Map podle R4).
 * @param tb Blok.
 * @return Barva 0xRRGGBB.
 */
static uint32_t block_rgb ( const st_PANEL_QD_TRACK_BLOCK *tb )
{
    if ( tb->cat == PANEL_QD_TRACK_CAT_FILE ) return panel_map_palette[tb->color % PANEL_MAP_PALETTE_COUNT];
    return panel_qd_track_cat_rgb ( tb->cat );
}


/**
 * @brief Text souhrnu: běhy číslic JetBrains Mono hlavní barvou, ostatní text vedlejší barvou.
 * @param dl   Seznam kreslení.
 * @param p    Levý horní roh textu.
 * @param text Přeložený a naformátovaný text.
 * @param draw false = jen změřit.
 * @return Šířka textu v px.
 */
static float mixed_text ( ImDrawList *dl, ImVec2 p, const char *text, bool draw )
{
    float x = p.x;
    const char *s = text;
    while ( *s ) {
        const bool digit = ( *s >= '0' && *s <= '9' );
        const char *e = s;
        while ( *e && ( ( *e >= '0' && *e <= '9' ) == digit ) ) e++;
        if ( digit ) {
            UiMonoFontScope mono;
            if ( draw ) dl->AddText ( ImVec2 ( x, p.y ), ui_col ( UI_COL_TEXT ), s, e );
            x += ImGui::CalcTextSize ( s, e ).x;
        } else {
            if ( draw ) dl->AddText ( ImVec2 ( x, p.y ), ui_col ( UI_COL_TEXT_SECONDARY ), s, e );
            x += ImGui::CalcTextSize ( s, e ).x;
        }
        s = e;
    }
    return x - p.x;
}


/**
 * @brief Řádek souhrnu: "Track %u B", počet bloků a souborů, vpravo čip stavu (Clean nebo počet nálezů).
 *
 * Čip se kreslí jen s platným modelem Info (`c->info` není NULL).
 * @param c Kontext.
 * @post Kurzor je pod řádkem (výška TRK_SUMMARY_H).
 */
static void render_summary ( st_TRK_CTX *c )
{
    const st_PANEL_QD_TRACK_DATA *d = c->d;
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float w = ImGui::GetContentRegionAvail ().x;
    const float h = ui_px ( TRK_SUMMARY_H );
    const float y = floorf ( o.y + ( h - ImGui::GetFontSize () ) * 0.5f );

    /* čip vpravo (jen s platným modelem Info; bez něj by "0 findings" lhal) */
    ImVec2 ca ( floorf ( o.x + w ), o.y );
    if ( c->info ) {
        char chip[64];
        const bool clean = c->info->clean;
        const int nf = c->info->n_findings;
        if ( clean ) {
            snprintf ( chip, sizeof ( chip ), "%s", _ ( "Clean" ) );
        } else {
            snprintf ( chip, sizeof ( chip ), ngettext ( "%u finding", "%u findings", (unsigned long) nf ), (unsigned) nf );
        }
        const float cw = ceilf ( ImGui::CalcTextSize ( chip ).x + 2.0f * ui_px ( TRK_CHIP_PAD_X ) );
        ca.x = floorf ( o.x + w - cw );
        dl->AddRectFilled ( ca, ImVec2 ( ca.x + cw, o.y + h ), ui_col ( UI_COL_RAISED ), ui_px ( UI_RADIUS_CONTROL ) );
        dl->AddText ( ImVec2 ( ca.x + ui_px ( TRK_CHIP_PAD_X ), y ),
                      clean ? ui_col ( UI_COL_GREEN_TEXT ) : ui_col ( UI_COL_AMBER ), chip );
    }

    /* položky vlevo, zkrácené, aby nezasáhly do čipu */
    char t[3][TRK_TEXT];
    snprintf ( t[0], sizeof ( t[0] ), _ ( "Track %u B" ), (unsigned) d->track_size );
    snprintf ( t[1], sizeof ( t[1] ), ngettext ( "%u block", "%u blocks", (unsigned long) d->n_blocks ), (unsigned) d->n_blocks );
    snprintf ( t[2], sizeof ( t[2] ), ngettext ( "%u file", "%u files", (unsigned long) d->n_files ), (unsigned) d->n_files );
    float x = o.x;
    const float limit = ca.x - ui_px ( UI_ROW_GAP );
    for ( int i = 0; i < 3; i++ ) {
        const float tw = mixed_text ( dl, ImVec2 ( x, y ), t[i], false );
        if ( x + tw > limit ) break;
        (void) mixed_text ( dl, ImVec2 ( x, y ), t[i], true );
        x += tw + ui_px ( TRK_SUMMARY_GAP );
    }
    ImGui::Dummy ( ImVec2 ( 1.0f, h ) );
}


/**
 * @brief Tlačítko s ikonou, při zákazu s bublinou důvodu.
 * @param label   Popisek (_L()).
 * @param icon    Ikona; NULL = bez ikony.
 * @param enabled Povolené.
 * @param tip     Bublina zakázaného tlačítka; NULL = žádná.
 * @param width   Šířka (<= 0 podle obsahu).
 * @return true = stisknuto a povolené.
 */
static bool trk_button ( const char *label, const char *icon, bool enabled, const char *tip, float width )
{
    ImGui::BeginDisabled ( !enabled );
    const bool pressed = ui_button_icon ( label, icon, UI_BUTTON_DEFAULT, width );
    ImGui::EndDisabled ();
    if ( !enabled && tip && ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) {
        ui_tooltip_show ( tip );
    }
    return pressed && enabled;
}


/**
 * @brief Tlačítko zvětšení mapy, v úzkém panelu jen s ikonou a popiskem v bublině.
 * @param label     Popisek (_L() nebo "text##id").
 * @param icon      Ikona; NULL jen bez @p icon_only.
 * @param icon_only true = čtvercové tlačítko s ikonou.
 * @param enabled   Povolené.
 * @param why       Důvod zakázaného tlačítka (bublina).
 * @param width     Šířka v px.
 * @return true = stisknuto a povolené.
 */
static bool trk_zoom_button ( const char *label, const char *icon, bool icon_only, bool enabled, const char *why, float width )
{
    if ( !icon_only ) return trk_button ( label, icon, enabled, why, width );
    ImGui::PushID ( label );
    ImGui::BeginDisabled ( !enabled );
    const bool pressed = ui_button_icon_sized ( "##zoom", icon, UI_BUTTON_DEFAULT, ImVec2 ( width, width ) );
    ImGui::EndDisabled ();
    ImGui::PopID ();
    if ( ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) {
        const int n = (int) ( ImGui::FindRenderedTextEnd ( label ) - label );
        if ( enabled ) ui_tooltip_showf ( "%.*s", n, label );
        else ui_tooltip_showf ( "%.*s\n%s", n, label, why );
    }
    return pressed && enabled;
}


/**
 * @brief Řádek ovládání: zaškrtávátko výpisu úseků vlevo, Zoom to selection a Whole track vpravo.
 *
 * Když se tlačítka do řádku vedle zaškrtávátka nevejdou, zůstanou jen ikony
 * s bublinou (druhý řádek by v nízkém okně vytlačil řádek vybraného bloku);
 * teprve pak se zalomí do druhého řádku vpravo (panel_dir_toolbar_wrap()).
 *
 * @param c Kontext.
 */
static void render_controls ( st_TRK_CTX *c )
{
    st_PANEL_QD_TRACK_DATA *d = c->d;
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float w = ImGui::GetContentRegionAvail ().x;
    const char *zoom_label = _L ( "Zoom to selection" );
    char whole_label[128];
    snprintf ( whole_label, sizeof ( whole_label ), "%s##qd_trk_whole", C_ ( "Quick Disk track", "Whole track" ) );
    float zw = ui_button_icon_fit_width ( zoom_label, ICON_LC_ZOOM_IN );
    float ww = ui_button_icon_fit_width ( whole_label, NULL );
    const float gap = ui_px ( UI_ROW_GAP );
    const float full_w = zw + gap + ww;
    const float icon_w = ui_px ( UI_CONTROL_H );
    const char *cb_label = _L ( "List gaps and areas outside blocks" );
    const float cb_w = ImGui::CalcTextSize ( cb_label, NULL, true ).x + ui_px ( 28.0f );
    const float saving[1] = { full_w - ( 2.0f * icon_w + gap ) };
    const int step_row[1] = { 2 };
    const st_PANEL_DIR_TB_WRAP plan = panel_dir_toolbar_wrap ( w, cb_w + gap + full_w, saving, step_row,
                                                               1, cb_w, full_w );
    const bool icons = plan.step_on[0];
    if ( icons ) zw = ww = icon_w;
    const float buttons_w = zw + gap + ww;

    bool gaps = d->list_gaps;
    if ( ui_checkbox ( cb_label, &gaps ) ) panel_qd_track_set_list_gaps ( d, gaps );

    const float row_h = ui_px ( UI_CONTROL_H );
    const float by = plan.wrap ? o.y + row_h + gap : o.y;
    ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( o.x + w - buttons_w ), by ) );
    const bool has_sel = d->sel >= 0;
    if ( trk_zoom_button ( zoom_label, ICON_LC_ZOOM_IN, icons, has_sel && d->n_blocks > 0, _ ( "Select a block first." ), zw ) ) {
        (void) panel_qd_track_zoom_to_selection ( d );
    }
    ImGui::SameLine ( 0.0f, gap );
    if ( trk_zoom_button ( whole_label, icons ? ICON_LC_ZOOM_OUT : NULL, icons, panel_qd_track_zoomed ( d ),
                           _ ( "The whole track is shown." ), ww ) ) {
        panel_qd_track_zoom_reset ( d );
    }
    ImGui::SetCursorScreenPos ( ImVec2 ( o.x, by ) );
    ImGui::Dummy ( ImVec2 ( 1.0f, row_h ) );
}


/**
 * @brief Spočítá polohu bloků v pásu a umístění jejich čísel (uvnitř segmentu nebo značkou nad pásem).
 * @param d     Model.
 * @param x0    Levá hrana pásu.
 * @param w     Šířka pásu.
 * @param marks_bottom Spodní hrana řádku značek (= horní hrana pásu).
 * @param geom  Výstup (n_blocks prvků).
 */
static void map_geometry ( const st_PANEL_QD_TRACK_DATA *d, float x0, float w, float marks_bottom, std::vector<st_TRK_GEOM> &geom )
{
    geom.assign ( d->n_blocks, st_TRK_GEOM () );
    const float line_w = ui_px ( TRK_LINE_W );
    const float pad = ui_px ( TRK_NUM_PAD );
    float last_right[2] = { -FLT_MAX, -FLT_MAX };
    ImGui::PushFont ( ui_font_mono (), UI_FONT_SMALL );
    const float th = ImGui::GetFontSize ();
    const float hit = ui_px ( TRK_MARK_HIT );
    for ( uint32_t i = 0; i < d->n_blocks; i++ ) {
        const st_QD_BLOCK *b = &d->blocks[i].b;
        st_TRK_GEOM *g = &geom[i];
        const double s = b->sync_offset;
        const double e = (double) b->end + b->post_sync;
        if ( e <= (double) d->view_start || s >= (double) d->view_start + d->view_len ) {
            g->visible = false;
            continue;
        }
        g->visible = true;
        float xa = trk_x ( d, x0, w, s );
        float xb = trk_x ( d, x0, w, e );
        if ( xa < x0 ) xa = x0;
        if ( xb > x0 + w ) xb = x0 + w;
        g->narrow = ( xb - xa ) < line_w;
        if ( g->narrow ) {
            xb = xa + line_w;
            if ( xb > x0 + w ) {
                xb = x0 + w;
                xa = xb - line_w;
            }
        }
        g->xa = floorf ( xa );
        g->xb = floorf ( xb ) > g->xa ? floorf ( xb ) : g->xa + 1.0f;

        char num[16];
        snprintf ( num, sizeof ( num ), "%u", (unsigned) i );
        const float tw = ImGui::CalcTextSize ( num ).x;
        if ( !g->narrow && tw + 2.0f * pad <= g->xb - g->xa ) {
            g->mark_level = -1;
            continue;
        }
        float cx = floorf ( ( g->xa + g->xb ) * 0.5f );
        float lx = floorf ( cx - tw * 0.5f );
        if ( lx < x0 ) lx = x0;
        if ( lx + tw > x0 + w ) lx = x0 + w - tw;
        g->mark_x = lx;
        int level = 2;
        for ( int l = 0; l < 2; l++ ) {
            if ( lx > last_right[l] + pad ) {
                level = l;
                last_right[l] = lx + tw;
                break;
            }
        }
        g->mark_level = level;
        const float ty = marks_bottom - ui_px ( TRK_MARK_TICK ) - th - ( level == 1 ? ui_px ( TRK_MARK_STEP ) : 0.0f );
        const float hx = ( tw > hit ) ? tw : hit;
        const float top = ( level == 2 ) ? marks_bottom - hit : ty;
        g->mark_hit = ImRect ( ImVec2 ( floorf ( cx - hx * 0.5f ), top ), ImVec2 ( floorf ( cx + hx * 0.5f ), marks_bottom ) );
    }
    ImGui::PopFont ();
}


/**
 * @brief Najde blok pod bodem pásu nebo řádku značek.
 *
 * V pásu: segment pod bodem, jinak nejbližší blok, jehož čára je do
 * TRK_SHORT_HIT px. V řádku značek: cíl kliknutí značky.
 *
 * @param d     Model.
 * @param geom  Poloha bloků.
 * @param m     Bod.
 * @param band  Obdélník pásu.
 * @return Index bloku, nebo -1.
 */
static int map_hit ( const st_PANEL_QD_TRACK_DATA *d, const std::vector<st_TRK_GEOM> &geom, ImVec2 m, const ImRect &band )
{
    if ( band.Contains ( m ) ) {
        int best = -1;
        float best_dist = ui_px ( TRK_SHORT_HIT ) + 0.5f;
        for ( uint32_t i = 0; i < d->n_blocks; i++ ) {
            const st_TRK_GEOM *g = &geom[i];
            if ( !g->visible ) continue;
            if ( m.x >= g->xa && m.x < g->xb ) return (int) i;
            const float dist = ( m.x < g->xa ) ? g->xa - m.x : m.x - g->xb;
            if ( ( g->narrow || g->xb - g->xa < ui_px ( TRK_MARK_HIT ) ) && dist < best_dist ) {
                best_dist = dist;
                best = (int) i;
            }
        }
        return best;
    }
    for ( uint32_t i = 0; i < d->n_blocks; i++ ) {
        const st_TRK_GEOM *g = &geom[i];
        if ( g->visible && g->mark_level >= 0 && g->mark_hit.Contains ( m ) ) return (int) i;
    }
    return -1;
}


/**
 * @brief Úsek mimo bloky pod offsetem.
 * @param d   Model.
 * @param off Offset ve stopě.
 * @return Index úseku, nebo -1.
 */
static int span_at ( const st_PANEL_QD_TRACK_DATA *d, uint32_t off )
{
    for ( uint32_t s = 0; s < d->n_spans; s++ ) {
        if ( off >= d->spans[s].start && off < d->spans[s].start + d->spans[s].len ) return (int) s;
    }
    return -1;
}


/**
 * @brief Bublina bloku: číslo, druh, offset stopy, délka, konec a vlastník.
 * @param c     Kontext.
 * @param block Blok.
 */
static void block_tooltip ( const st_TRK_CTX *c, int block )
{
    const st_PANEL_QD_TRACK_BLOCK *tb = &c->d->blocks[block];
    char owner[PANEL_QD_TRACK_TEXT_MAX];
    panel_qd_track_owner_text ( c->d, block, c->jp, owner, sizeof ( owner ) );
    char off[PANEL_QD_OFFSET_MAX];
    panel_qd_offset_text ( tb->b.sync_offset, off, sizeof ( off ) );
    const uint32_t len = ( tb->b.end + tb->b.post_sync ) - tb->b.sync_offset;
    ui_tooltip_showf ( _ ( "Block %d\nKind: %s\nTrack offset: %s\nLength: %u B\nTail: %s\nOwner: %s" ), block,
                       _ ( panel_qd_track_kind_label ( tb->b.kind ) ), off, (unsigned) len,
                       _ ( panel_qd_track_tail_label ( tb->b.tail ) ), owner );
}


/**
 * @brief Mapa stopy: řádek závorky, řádek značek, pás a osa; výběr klikem, bublina, Ctrl+kolečko a tažení.
 * @param c Kontext.
 * @post Kurzor je pod osou.
 */
static void render_map ( st_TRK_CTX *c )
{
    st_PANEL_QD_TRACK_DATA *d = c->d;
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float x0 = o.x;
    const float bracket_y = o.y;
    const float marks_y = bracket_y + ui_px ( TRK_BRACKET_H );
    const float band_y = marks_y + ui_px ( TRK_MARKS_H );
    const float band_h = ui_px ( TRK_BAND_H );
    const float axis_y = band_y + band_h;
    const float total_h = ui_px ( TRK_BRACKET_H + TRK_MARKS_H + TRK_BAND_H + TRK_AXIS_H );
    const ImRect band ( ImVec2 ( x0, band_y ), ImVec2 ( x0 + w, band_y + band_h ) );
    const float bw = ui_border_px ();

    /* interakce: neviditelná položka přes řádek značek a pás */
    ImGui::SetCursorScreenPos ( ImVec2 ( x0, marks_y ) );
    ImGui::InvisibleButton ( "##qd_trk_band", ImVec2 ( w > 1.0f ? w : 1.0f, band_y + band_h - marks_y ) );
    const bool hovered = ImGui::IsItemHovered ();
    const bool active = ImGui::IsItemActive ();
    ImGuiIO &io = ImGui::GetIO ();

    std::vector<st_TRK_GEOM> geom;
    map_geometry ( d, x0, w, band_y, geom );
    const int hb = hovered ? map_hit ( d, geom, io.MousePos, band ) : -1;

    if ( d->track_size > 0 ) {
        if ( hovered && io.KeyCtrl && io.MouseWheel != 0.0f ) {
            ImGui::SetItemKeyOwner ( ImGuiKey_MouseWheelY );
            const uint32_t anchor = trk_off ( d, x0, w, io.MousePos.x );
            panel_qd_track_zoom_at ( d, anchor, io.MouseWheel > 0.0f ? 0.8 : 1.25 );
            map_geometry ( d, x0, w, band_y, geom );
        }
        if ( ImGui::IsItemActivated () ) d->drag_view_start = d->view_start;
        if ( active && ImGui::IsMouseDragging ( ImGuiMouseButton_Left ) && panel_qd_track_zoomed ( d ) ) {
            const float dx = ImGui::GetMouseDragDelta ( ImGuiMouseButton_Left ).x;
            const int64_t target = (int64_t) d->drag_view_start - (int64_t) llround ( (double) dx * d->view_len / ( w > 1.0f ? w : 1.0f ) );
            panel_qd_track_pan ( d, target - (int64_t) d->view_start );
            map_geometry ( d, x0, w, band_y, geom );
        }
        if ( ImGui::IsItemDeactivated () && io.MouseDragMaxDistanceSqr[0] < io.MouseDragThreshold * io.MouseDragThreshold ) {
            const int b = map_hit ( d, geom, io.MousePos, band );
            (void) panel_qd_track_select ( d, b );
        }
    }

    /* úseky mimo bloky */
    for ( uint32_t s = 0; s < d->n_spans; s++ ) {
        const st_PANEL_QD_TRACK_SPAN *sp = &d->spans[s];
        if ( sp->cat == PANEL_QD_TRACK_CAT_END ) continue;
        float xa = trk_x ( d, x0, w, sp->start );
        float xb = trk_x ( d, x0, w, (double) sp->start + sp->len );
        if ( xb <= x0 || xa >= x0 + w ) continue;
        if ( xa < x0 ) xa = x0;
        if ( xb > x0 + w ) xb = x0 + w;
        const ImVec2 a ( floorf ( xa ), band_y );
        const ImVec2 b ( floorf ( xb ) > floorf ( xa ) ? floorf ( xb ) : floorf ( xa ) + 1.0f, band_y + band_h );
        if ( sp->cat == PANEL_QD_TRACK_CAT_PATTERN ) {
            trk_hatch ( dl, a, b );
        } else {
            dl->AddRectFilled ( a, b, trk_rgb ( panel_qd_track_cat_rgb ( sp->cat ) ) );
        }
    }

    /* bloky */
    const float line_w = ui_px ( TRK_LINE_W );
    ImGui::PushFont ( ui_font_mono (), UI_FONT_SMALL );
    const float th = ImGui::GetFontSize ();
    for ( uint32_t i = 0; i < d->n_blocks; i++ ) {
        const st_TRK_GEOM *g = &geom[i];
        if ( !g->visible ) continue;
        const st_PANEL_QD_TRACK_BLOCK *tb = &d->blocks[i];
        const ImVec2 a ( g->xa, band_y );
        const ImVec2 b ( g->xb, band_y + band_h );
        if ( tb->cat == PANEL_QD_TRACK_CAT_PATTERN && !g->narrow ) {
            trk_hatch ( dl, a, b );
        } else {
            dl->AddRectFilled ( a, b, trk_rgb ( block_rgb ( tb ) ) );
        }
        if ( !g->narrow ) {
            /* synchronizace a značka na začátku, synchronizace za koncem; jen při šířce aspoň 2 px */
            const double parts[2][2] = { { (double) tb->b.sync_offset, (double) tb->b.marker_offset + 1.0 },
                                         { (double) tb->b.end, (double) tb->b.end + tb->b.post_sync } };
            for ( int k = 0; k < 2; k++ ) {
                float sa = trk_x ( d, x0, w, parts[k][0] );
                float sb = trk_x ( d, x0, w, parts[k][1] );
                if ( sa < g->xa ) sa = g->xa;
                if ( sb > g->xb ) sb = g->xb;
                if ( sb - sa >= line_w ) {
                    dl->AddRectFilled ( ImVec2 ( floorf ( sa ), band_y ), ImVec2 ( floorf ( sb ), band_y + band_h ),
                                        trk_rgb ( PANEL_QD_TRACK_COL_SYNC ) );
                }
            }
        }
        char num[16];
        snprintf ( num, sizeof ( num ), "%u", (unsigned) i );
        const float tw = ImGui::CalcTextSize ( num ).x;
        if ( g->mark_level < 0 ) {
            /* číslo: na Other data černé (4,95:1, kritik Track N3), na šrafě vzoru světlé, jinak tmavé */
            unsigned num_col = PANEL_QD_TRACK_COL_TEXT_DARK;
            if ( tb->cat == PANEL_QD_TRACK_CAT_OTHER ) num_col = PANEL_QD_TRACK_COL_TEXT_ON_OTHER;
            else if ( tb->cat == PANEL_QD_TRACK_CAT_PATTERN ) num_col = PANEL_QD_TRACK_COL_TEXT_LIGHT;
            dl->AddText ( ImVec2 ( floorf ( ( g->xa + g->xb - tw ) * 0.5f ), floorf ( band_y + ( band_h - th ) * 0.5f ) ),
                          trk_rgb ( num_col ), num );
        } else {
            const float cx = floorf ( ( g->xa + g->xb ) * 0.5f );
            const float tick = ui_px ( TRK_MARK_TICK );
            dl->AddRectFilled ( ImVec2 ( cx, band_y - tick ), ImVec2 ( cx + bw, band_y ), ui_col ( UI_COL_TEXT_SECONDARY ) );
            if ( g->mark_level <= 1 ) {
                const float ty = band_y - tick - th - ( g->mark_level == 1 ? ui_px ( TRK_MARK_STEP ) : 0.0f );
                dl->AddText ( ImVec2 ( g->mark_x, floorf ( ty ) ), ui_col ( hb == (int) i || d->sel == (int) i ? UI_COL_TEXT : UI_COL_TEXT_SECONDARY ),
                              num );
            }
        }
    }
    ImGui::PopFont ();

    /* konec zápisu */
    if ( d->write_end < d->track_size && d->write_end >= d->view_start && d->write_end <= d->view_start + d->view_len ) {
        const float ex = floorf ( trk_x ( d, x0, w, d->write_end ) );
        if ( ex > x0 && ex < x0 + w ) {
            dl->AddRectFilled ( ImVec2 ( ex, band_y ), ImVec2 ( ex + bw, band_y + band_h ), trk_rgb ( PANEL_QD_TRACK_COL_END ) );
        }
    }

    /* rám pásu */
    dl->AddRect ( band.Min, band.Max, trk_rgb ( PANEL_QD_TRACK_COL_FRAME ), 0.0f, 0, bw );

    /* řádek závorky: nejdřív závorka rozsahu počtu s popiskem (ten se kreslí vždy), pak značky
     * "Protected", které se popisku počtu ani sobě navzájem nepřekryjí (jinak jen obrys) */
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float sh = ImGui::GetFontSize ();
    const float label_pad = ui_px ( TRK_NUM_PAD );
    float count_l = FLT_MAX, count_r = -FLT_MAX;
    if ( d->has_count && d->n_blocks > 0 && d->counted_last != UINT32_MAX ) {
        const st_QD_BLOCK *b0 = &d->blocks[0].b;
        const st_QD_BLOCK *bl = &d->blocks[d->counted_last].b;
        float xa = trk_x ( d, x0, w, b0->sync_offset );
        float xb = trk_x ( d, x0, w, (double) bl->end + bl->post_sync );
        if ( xb > x0 && xa < x0 + w ) {
            if ( xa < x0 ) xa = x0;
            if ( xb > x0 + w ) xb = x0 + w;
            if ( xb - xa < line_w ) xb = xa + line_w;
            xa = floorf ( xa );
            xb = floorf ( xb );
            const ImU32 col = trk_rgb ( PANEL_QD_TRACK_COL_BRACKET );
            const float ly = floorf ( bracket_y + ui_px ( TRK_BRACKET_H ) - ui_px ( 4.0f ) );
            dl->AddRectFilled ( ImVec2 ( xa, ly ), ImVec2 ( xb, ly + bw ), col );
            dl->AddRectFilled ( ImVec2 ( xa, ly ), ImVec2 ( xa + bw, ly + ui_px ( 4.0f ) ), col );
            dl->AddRectFilled ( ImVec2 ( xb - bw, ly ), ImVec2 ( xb, ly + ui_px ( 4.0f ) ), col );
            char cl[64];
            snprintf ( cl, sizeof ( cl ), ngettext ( "Count: %u block", "Count: %u blocks", (unsigned long) d->count ),
                       (unsigned) d->count );
            const float cw = ImGui::CalcTextSize ( cl ).x;
            float cx = floorf ( ( xa + xb - cw ) * 0.5f );
            if ( cx + cw > x0 + w ) cx = x0 + w - cw;
            if ( cx < x0 ) cx = x0;
            dl->AddText ( ImVec2 ( cx, floorf ( ly - ui_px ( 2.0f ) - sh ) ), col, cl );
            count_l = cx;
            count_r = cx + cw;
        }
    }

    /* chráněné bloky: přerušovaný obrys a značka "Protected" v řádku závorky. Značka začíná nejdřív na začátku
     * chráněného bloku (nad ním vystředěná, když je blok širší) a od popisku počtu má aspoň TRK_PROT_GAP;
     * kde to nejde (okraj pásu, jiná značka), zůstane jen obrys (kritik Track N2) */
    const float prot_gap = ui_px ( TRK_PROT_GAP );
    float prot_right = -FLT_MAX;
    for ( uint32_t i = 0; i < d->n_blocks; i++ ) {
        const st_TRK_GEOM *g = &geom[i];
        if ( !g->visible || !d->blocks[i].prot ) continue;
        const float t = line_w;
        trk_dashed_rect ( dl, ImVec2 ( g->xa, band_y ), ImVec2 ( g->xb, band_y + band_h ), trk_rgb ( PANEL_QD_TRACK_COL_PROTECTED ), t );
        const char *pl = _ ( "Protected" );
        const float pw = ImGui::CalcTextSize ( pl ).x;
        const float bx = ceilf ( g->xa );
        float px = floorf ( ( g->xa + g->xb - pw ) * 0.5f );
        if ( px < bx ) px = bx;
        /* blízko popisku počtu: značku posunout za něj s odstupem */
        if ( px < count_r + prot_gap && px + pw > count_l - prot_gap ) px = ceilf ( count_r + prot_gap );
        if ( px + pw > x0 + w ) px = floorf ( x0 + w - pw );
        const bool hits_count = ( px < count_r + prot_gap && px + pw > count_l - prot_gap );
        if ( px >= bx && px > prot_right && !hits_count ) {
            dl->AddText ( ImVec2 ( px, floorf ( bracket_y + ( ui_px ( TRK_BRACKET_H ) - sh ) * 0.5f ) ),
                          trk_rgb ( PANEL_QD_TRACK_COL_PROTECTED ), pl );
            prot_right = px + pw + label_pad;
        }
    }
    ImGui::PopFont ();

    /* výběr a ukazatel */
    if ( d->sel >= 0 && (uint32_t) d->sel < d->n_blocks && geom[d->sel].visible ) {
        const st_TRK_GEOM *g = &geom[d->sel];
        const float ow = 2.0f * bw;
        float ax = g->xa - ow, bx = g->xb + ow;
        if ( ax < x0 ) ax = x0;
        if ( bx > x0 + w ) bx = x0 + w;
        dl->AddRect ( ImVec2 ( ax + ow * 0.5f, band_y - ow * 0.5f ), ImVec2 ( bx - ow * 0.5f, band_y + band_h + ow * 0.5f ),
                      trk_rgb ( PANEL_QD_TRACK_COL_SEL_OUTER ), 0.0f, 0, ow );
        if ( g->xb - g->xa > 2.0f * bw ) {
            dl->AddRect ( ImVec2 ( g->xa + bw * 0.5f, band_y + bw * 0.5f ), ImVec2 ( g->xb - bw * 0.5f, band_y + band_h - bw * 0.5f ),
                          trk_rgb ( PANEL_QD_TRACK_COL_SEL_INNER ), 0.0f, 0, bw );
        }
    }
    if ( hb >= 0 && geom[hb].visible ) {
        const st_TRK_GEOM *g = &geom[hb];
        dl->AddRect ( ImVec2 ( g->xa, band_y ), ImVec2 ( g->xb, band_y + band_h ), trk_rgb ( PANEL_QD_TRACK_COL_HOVER ), 0.0f, 0, bw );
        if ( !active || !ImGui::IsMouseDragging ( ImGuiMouseButton_Left ) ) block_tooltip ( c, hb );
    } else if ( hovered && band.Contains ( io.MousePos ) && d->track_size > 0 ) {
        const int s = span_at ( d, trk_off ( d, x0, w, io.MousePos.x ) );
        if ( s >= 0 ) {
            const st_PANEL_QD_TRACK_SPAN *sp = &d->spans[s];
            char off[PANEL_QD_OFFSET_MAX];
            panel_qd_offset_text ( sp->start, off, sizeof ( off ) );
            ui_tooltip_showf ( _ ( "%s\nTrack offset: %s\nLength: %u B" ), _ ( panel_qd_track_span_label ( sp->cat ) ),
                               off, (unsigned) sp->len );
        }
    }

    /* osa */
    st_PANEL_QD_TRACK_TICK ticks[PANEL_QD_TRACK_AXIS_MAX];
    const int nt = panel_qd_track_axis ( d, ticks );
    /* název osy za prvním popiskem (čísla jsou offsety stopy, ne souboru); v úzkém panelu místo popisků, do kterých
     * zasahuje. Nejde-li vejít ani před poslední popisek, nekreslí se */
    const char *axis_name = _ ( "Track offset" );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float name_w = ImGui::CalcTextSize ( axis_name ).x;
    ImGui::PopFont ();
    const float label_gap = ui_px ( UI_ROW_GAP );
    const float label_y = axis_y + ui_px ( TRK_AXIS_TICK );
    float name_x = x0;
    bool name_shown = false;
    ImGui::PushFont ( ui_font_mono (), UI_FONT_SMALL );
    /* poslední popisek má přednost před vnitřními, do kterých by v úzkém panelu zasáhl */
    const float last_x = nt > 0 ? floorf ( x0 + w - ImGui::CalcTextSize ( ticks[nt - 1].label ).x ) : x0 + w;
    if ( nt > 2 ) {
        name_x = floorf ( x0 + ImGui::CalcTextSize ( ticks[0].label ).x + label_gap );
        name_shown = name_x + name_w + label_gap <= last_x;
    }
    for ( int i = 0; i < nt; i++ ) {
        float tx = floorf ( trk_x ( d, x0, w, ticks[i].offset ) );
        if ( tx > x0 + w - bw ) tx = x0 + w - bw;
        dl->AddRectFilled ( ImVec2 ( tx, axis_y ), ImVec2 ( tx + bw, axis_y + ui_px ( TRK_AXIS_TICK ) ), ui_col ( UI_COL_TEXT_SECONDARY ) );
        const float lw = ImGui::CalcTextSize ( ticks[i].label ).x;
        float lx = floorf ( tx - lw * 0.5f );
        if ( i == 0 || lx < x0 ) lx = x0;
        if ( i == nt - 1 || lx + lw > x0 + w ) lx = floorf ( x0 + w - lw );
        if ( i == 0 ) lx = x0;
        if ( i > 0 && i < nt - 1
             && ( ( name_shown && lx < name_x + name_w + label_gap ) || lx + lw > last_x - label_gap ) ) continue;
        dl->AddText ( ImVec2 ( lx, label_y ), ui_col ( UI_COL_TEXT_SECONDARY ), ticks[i].label );
    }
    ImGui::PopFont ();
    if ( name_shown ) {
        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        dl->AddText ( ImVec2 ( name_x, label_y ), ui_col ( UI_COL_TEXT_SECONDARY ), axis_name );
        ImGui::PopFont ();
    }

    ImGui::SetCursorScreenPos ( o );
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, total_h ) );
}


/**
 * @brief Legenda přítomných kategorií v jednom řádku (zalomí se jen v úzkém okně).
 * @param c    Kontext.
 * @param draw false = jen spočítat výšku, kurzor se neposune.
 * @return Výška legendy v px.
 * @post S @p draw je kurzor pod legendou.
 */
static float render_legend ( const st_TRK_CTX *c, bool draw )
{
    const st_PANEL_QD_TRACK_DATA *d = c->d;
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float w = ImGui::GetContentRegionAvail ().x;
    const float row_h = ui_px ( TRK_LEGEND_H );
    const float sw = ui_px ( TRK_SWATCH_W );
    const float sh = ui_px ( TRK_SWATCH_H );
    const float bw = ui_border_px ();
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float fs = ImGui::GetFontSize ();
    float x = o.x;
    float y = o.y;
    for ( int cat = 0; cat < PANEL_QD_TRACK_CAT_COUNT_; cat++ ) {
        if ( !( d->cats & ( 1u << cat ) ) ) continue;
        const char *label = _ ( panel_qd_track_cat_label ( cat ) );
        const float lw = ImGui::CalcTextSize ( label ).x;
        const float item_w = sw + ui_px ( TRK_LEGEND_SWATCH_GAP ) + lw;
        if ( x > o.x && x + item_w > o.x + w ) {
            x = o.x;
            y += row_h;
        }
        if ( !draw ) {
            x += item_w + ui_px ( TRK_LEGEND_GAP );
            continue;
        }
        const float cy = floorf ( y + row_h * 0.5f );
        const bool short_cat = ( cat == PANEL_QD_TRACK_CAT_SYNC || cat == PANEL_QD_TRACK_CAT_COUNT || cat == PANEL_QD_TRACK_CAT_HEADER );
        if ( short_cat ) {
            const float lh = ui_px ( TRK_SWATCH_LINE_H );
            const float lx = floorf ( x + ( sw - ui_px ( TRK_LINE_W ) ) * 0.5f );
            dl->AddRectFilled ( ImVec2 ( lx, floorf ( cy - lh * 0.5f ) ), ImVec2 ( lx + ui_px ( TRK_LINE_W ), floorf ( cy - lh * 0.5f ) + lh ),
                                trk_rgb ( panel_qd_track_cat_rgb ( cat ) ) );
        } else {
            const ImVec2 a ( x, floorf ( cy - sh * 0.5f ) );
            const ImVec2 b ( x + sw, a.y + sh );
            if ( cat == PANEL_QD_TRACK_CAT_PATTERN ) {
                trk_hatch ( dl, a, b );
            } else if ( cat == PANEL_QD_TRACK_CAT_END ) {
                dl->AddRect ( a, b, trk_rgb ( PANEL_QD_TRACK_COL_END ), 0.0f, 0, bw );
            } else if ( cat == PANEL_QD_TRACK_CAT_FILE ) {
                const float half = floorf ( sw * 0.5f );
                dl->AddRectFilled ( a, ImVec2 ( a.x + half, b.y ), trk_rgb ( panel_map_palette[0] ) );
                dl->AddRectFilled ( ImVec2 ( a.x + half, a.y ), b,
                                    trk_rgb ( panel_map_palette[d->n_files > 1 ? 1 : 0] ) );
            } else {
                dl->AddRectFilled ( a, b, trk_rgb ( panel_qd_track_cat_rgb ( cat ) ) );
            }
        }
        dl->AddText ( ImVec2 ( x + sw + ui_px ( TRK_LEGEND_SWATCH_GAP ), floorf ( cy - fs * 0.5f ) ), ui_col ( UI_COL_TEXT_SECONDARY ), label );
        x += item_w + ui_px ( TRK_LEGEND_GAP );
    }
    ImGui::PopFont ();
    const float h = y - o.y + row_h;
    if ( draw ) ImGui::Dummy ( ImVec2 ( 1.0f, h ) );
    return h;
}


/**
 * @brief Popisek oddílu (prostrkané verzálky jako Block Map) a mezera pod ním.
 * @param text Přeložený popisek.
 */
static void trk_caption ( const char *text )
{
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float w = panel_map_draw_caption ( ImGui::GetWindowDrawList (), p, text );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, ImGui::GetTextLineHeight () ) );
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( TRK_CAPTION_GAP ) ) );
}


/**
 * @brief Výška popisku oddílu trk_caption() včetně mezery (px).
 * @return Výška.
 */
static float trk_caption_h ( void )
{
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float h = ImGui::GetTextLineHeight ();
    ImGui::PopFont ();
    return h + ui_px ( TRK_CAPTION_GAP );
}


/**
 * @brief Šířka sloupce tabulky: nejširší ze záhlaví (verzálky, malé písmo) a vzorků obsahu.
 * @param title   Přeložené záhlaví.
 * @param samples Vzorky obsahu.
 * @param n       Počet vzorků.
 * @param mono    Vzorky neproporcionálním písmem.
 * @return Šířka obsahu sloupce v px.
 */
static float col_width ( const char *title, const char *const *samples, int n, bool mono )
{
    char upper[96];
    ui_text_upper ( upper, (int) sizeof ( upper ), title );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    float w = ImGui::CalcTextSize ( upper ).x;
    ImGui::PopFont ();
    if ( mono ) ImGui::PushFont ( ui_font_mono (), 0.0f );
    for ( int i = 0; i < n; i++ ) {
        const float s = ImGui::CalcTextSize ( samples[i] ).x;
        if ( s > w ) w = s;
    }
    if ( mono ) ImGui::PopFont ();
    return ceilf ( w );
}


/**
 * @brief Tabulka bloků (s volitelnými řádky úseků) v dětském okně dané velikosti; klik vybere, dvojklik otevře Hexdump.
 * @param c Kontext.
 * @param w Šířka v px.
 * @param h Výška v px.
 */
static void render_table ( st_TRK_CTX *c, float w, float h )
{
    st_PANEL_QD_TRACK_DATA *d = c->d;
    /* krok PgUp a PgDn: celé řádky těla pod řádkem záhlaví */
    const int fit_rows = (int) floorf ( h / ui_px ( UI_TOOL_ROW_H ) ) - 1;
    c->page_rows = fit_rows > 1 ? fit_rows : 1;
    ImGui::BeginChild ( "##qd_trk_table", ImVec2 ( w, h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    const char *t_num = "#";
    const char *t_kind = _ ( "Kind" );
    const char *t_off = _ ( "Track offset" );
    const char *t_body = _ ( "Body" );
    const char *t_tail = _ ( "Tail" );
    const char *t_owner = _ ( "Owner" );
    const char *kinds[] = { _ ( "Count" ), _ ( "Header" ), _ ( "Body" ), _ ( "Data" ), _ ( "Pattern" ), _ ( "Raw" ),
                            d->list_gaps ? _ ( "Pattern remainder" ) : "", d->list_gaps ? _ ( "Unknown bytes" ) : "" };
    const char *tails[] = { _ ( "CRC OK" ), _ ( "CRC bad" ), _ ( "Text" ), _ ( "Text bad" ), _ ( "Missing" ) };
    const char *nums[] = { "999" };
    const char *offs[] = { "0x00000" };
    const char *bodies[] = { "99999" };
    /* stav B řídí počet bloků, ne řádků: se zapnutým výpisem úseků má i stopa bez bloků řádky (review úkolu 10, M3) */
    const bool no_blocks = panel_qd_track_no_blocks ( d );
    const bool table_fill = d->n_rows > 0 && !no_blocks;

    /* ID tabulky podle potřebných šířek: ImGui bere počáteční šířku sloupce jen při vzniku tabulky, delší popisky
     * by se po zapnutí výpisu úseků nebo po přepnutí jazyka uřízly (bug 2026-12-17-010) */
    const float kind_w = col_width ( t_kind, kinds, 8, false );
    const float tail_w = col_width ( t_tail, tails, 5, false );
    char table_id[48];
    snprintf ( table_id, sizeof ( table_id ), "qd_trk_blocks_%d_%d", (int) kind_w, (int) tail_w );
    if ( ui_tool_table_begin_ex ( table_id, 6, ImGuiTableFlags_NoSavedSettings, table_fill ) ) {
        ImGui::TableSetupScrollFreeze ( 0, 1 );
        ImGui::TableSetupColumn ( t_num, ImGuiTableColumnFlags_WidthFixed, col_width ( t_num, nums, 1, true ) );
        ImGui::TableSetupColumn ( t_kind, ImGuiTableColumnFlags_WidthFixed, kind_w );
        ImGui::TableSetupColumn ( t_off, ImGuiTableColumnFlags_WidthFixed, col_width ( t_off, offs, 1, true ) );
        ImGui::TableSetupColumn ( t_body, ImGuiTableColumnFlags_WidthFixed, col_width ( t_body, bodies, 1, true ) );
        ImGui::TableSetupColumn ( t_tail, ImGuiTableColumnFlags_WidthFixed, tail_w );
        ImGui::TableSetupColumn ( t_owner, ImGuiTableColumnFlags_WidthStretch );
        ui_tool_table_headers ();

        const float row_h = ui_px ( UI_TOOL_ROW_H );
        const int sel_row = panel_qd_track_row_of_block ( d, d->sel );
        ImGuiListClipper clipper;
        clipper.Begin ( (int) d->n_rows, row_h );
        if ( d->scroll_to_sel && sel_row >= 0 ) clipper.IncludeItemByIndex ( sel_row );
        while ( clipper.Step () ) {
            for ( int r = clipper.DisplayStart; r < clipper.DisplayEnd; r++ ) {
                const st_PANEL_QD_TRACK_ROW *row = &d->rows[r];
                const bool is_block = ( row->kind == PANEL_QD_TRACK_ROW_BLOCK );
                const bool sel = is_block && (int) row->index == d->sel;
                ImGui::PushID ( r );
                ui_tool_table_row ( sel );
                if ( sel && d->scroll_to_sel ) {
                    ImGui::SetScrollHereY ( 0.5f );
                    d->scroll_to_sel = false;
                }
                if ( row->kind == PANEL_QD_TRACK_ROW_DIVIDER ) {
                    ImGui::TableSetColumnIndex ( 1 );
                    const ImVec2 p = ImGui::GetCursorScreenPos ();
                    ImGui::TablePushBackgroundChannel ();
                    /* řádek přes celou šířku bez svislých čar sloupců: kanál pozadí BG2 leží nad čarami
                     * (BG0), proto se nejdřív zakryje výplní pozadí řádku (zebra jako ui_tool_table_begin_ex(),
                     * horní hrana řádku zůstane), pak text a linka (kritik Track N1) */
                    {
                        const ImGuiTable *tbl = ImGui::GetCurrentTable ();
                        const ImU32 row_bg = ( tbl->RowBgColorCounter & 1 ) ? ui_col ( UI_COL_CARD ) : ui_col ( UI_COL_PANEL );
                        ImGui::GetWindowDrawList ()->AddRectFilled (
                            ImVec2 ( tbl->WorkRect.Min.x, tbl->RowPosY1 + ui_border_px () ),
                            ImVec2 ( tbl->WorkRect.Max.x, tbl->RowPosY1 + row_h ), row_bg );
                    }
                    ImGui::PushFont ( NULL, UI_FONT_SMALL );
                    const char *dt = _ ( "After the counted range" );
                    const ImVec2 ts = ImGui::CalcTextSize ( dt );
                    ImDrawList *dl = ImGui::GetWindowDrawList ();
                    const float ty = floorf ( p.y + ( row_h - ts.y ) * 0.5f );
                    dl->AddText ( ImVec2 ( p.x, ty ), ui_col ( UI_COL_TEXT_SECONDARY ), dt );
                    const float lx = p.x + ts.x + ui_px ( UI_ROW_GAP );
                    const float rx = ImGui::GetWindowPos ().x + ImGui::GetWindowWidth () - ui_px ( UI_ROW_GAP );
                    if ( rx > lx ) {
                        dl->AddRectFilled ( ImVec2 ( lx, floorf ( p.y + row_h * 0.5f ) ),
                                            ImVec2 ( rx, floorf ( p.y + row_h * 0.5f ) + ui_border_px () ), ui_col ( UI_COL_BORDER ) );
                    }
                    ImGui::PopFont ();
                    ImGui::TablePopBackgroundChannel ();
                    ImGui::Dummy ( ImVec2 ( 1.0f, row_h ) );
                    ImGui::PopID ();
                    continue;
                }
                ImGui::TableSetColumnIndex ( 0 );
                if ( ImGui::Selectable ( "##row", false,
                                         PANEL_ROW_SELECTABLE_FLAGS | ImGuiSelectableFlags_AllowOverlap
                                         | ImGuiSelectableFlags_AllowDoubleClick, ImVec2 ( 0.0f, row_h ) ) ) {
                    if ( is_block ) {
                        (void) panel_qd_track_select ( d, (int) row->index );
                        d->scroll_to_sel = false;
                        if ( ImGui::IsMouseDoubleClicked ( ImGuiMouseButton_Left ) ) {
                            c->frame.hex_offset = panel_qd_track_marker_file_offset ( d, (int) row->index );
                        }
                    }
                }
                ImGui::SameLine ( 0.0f, 0.0f );
                char buf[PANEL_QD_TRACK_TEXT_MAX];
                const ImU32 main = is_block ? UI_COL_TEXT : UI_COL_TEXT_SECONDARY;
                panel_qd_track_cell ( d, r, PANEL_QD_TRACK_COL_NUM, c->jp, buf, sizeof ( buf ) );
                ui_tool_cell_static ( buf, main, true, true );
                ImGui::TableSetColumnIndex ( 1 );
                panel_qd_track_cell ( d, r, PANEL_QD_TRACK_COL_KIND, c->jp, buf, sizeof ( buf ) );
                ui_tool_cell_static ( buf, main, false, false );
                ImGui::TableSetColumnIndex ( 2 );
                panel_qd_track_cell ( d, r, PANEL_QD_TRACK_COL_OFFSET, c->jp, buf, sizeof ( buf ) );
                ui_tool_cell_static ( buf, main, true, true );
                ImGui::TableSetColumnIndex ( 3 );
                panel_qd_track_cell ( d, r, PANEL_QD_TRACK_COL_BODY, c->jp, buf, sizeof ( buf ) );
                ui_tool_cell_static ( buf, main, true, true );
                if ( is_block ) {
                    ImGui::TableSetColumnIndex ( 4 );
                    panel_qd_track_cell ( d, r, PANEL_QD_TRACK_COL_TAIL, c->jp, buf, sizeof ( buf ) );
                    const bool ok = panel_qd_track_tail_ok ( d->blocks[row->index].b.tail );
                    ui_tool_cell_static ( buf, ok ? UI_COL_GREEN_TEXT : UI_COL_AMBER, false, false );
                    ImGui::TableSetColumnIndex ( 5 );
                    panel_qd_track_cell ( d, r, PANEL_QD_TRACK_COL_OWNER, c->jp, buf, sizeof ( buf ) );
                    ui_tool_cell_static ( buf, UI_COL_TEXT, true, false );
                }
                ImGui::PopID ();
            }
        }
        clipper.End ();
        ui_tool_table_end ();
    }
    if ( no_blocks ) {
        /* stav B: obraz bez bloků (řádky úseků, jsou-li zapnuté, stojí nad větou) */
        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_GROUP_GAP ) ) );
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
        ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + w );
        ImGui::TextUnformatted ( _ ( "No blocks found. Format the disk before adding files." ) );
        ImGui::PopTextWrapPos ();
        ImGui::PopStyleColor ();
        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
        if ( ui_button_icon ( _L ( "Open Maintenance" ), ICON_LC_WRENCH, UI_BUTTON_DEFAULT, 0.0f ) ) {
            c->frame.show_tab = MZDISK_TAB_FS_MAINT;
        }
    }
    d->scroll_to_sel = false;
    ImGui::EndChild ();
}


/**
 * @brief Akce detailu: View bytes (Hexdump na značce), Export block (formulář) a Show in Directory (jen blok s vlastníkem).
 * @param c         Kontext.
 * @param icon_only true = tlačítka jen s ikonou a bublinou (úzké okno).
 * @param width     Šířka tlačítka (jen bez icon_only; <= 0 podle obsahu).
 */
static void detail_actions ( st_TRK_CTX *c, bool icon_only, float width )
{
    st_PANEL_QD_TRACK_DATA *d = c->d;
    const bool has = d->sel >= 0 && (uint32_t) d->sel < d->n_blocks;
    const bool owned = has && d->blocks[d->sel].owner >= 0;
    if ( icon_only ) {
        const float s = ui_px ( UI_CONTROL_H );
        ImGui::BeginDisabled ( !has );
        const bool view = ui_button_icon_sized ( "##qd_trk_view", ICON_LC_BINARY, UI_BUTTON_DEFAULT, ImVec2 ( s, s ) );
        ImGui::EndDisabled ();
        if ( ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) {
            ui_tooltip_show ( _ ( "View bytes" ) );
        }
        if ( view && has ) c->frame.hex_offset = panel_qd_track_marker_file_offset ( d, d->sel );
        ImGui::SameLine ( 0.0f, ui_px ( UI_ROW_GAP ) );
        ImGui::BeginDisabled ( !has );
        const bool save = ui_button_icon_sized ( "##qd_trk_export", ICON_LC_DOWNLOAD, UI_BUTTON_DEFAULT, ImVec2 ( s, s ) );
        ImGui::EndDisabled ();
        if ( ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) {
            ui_tooltip_show ( _ ( "Export block" ) );
        }
        if ( save && has ) d->export_open = true;
        ImGui::SameLine ( 0.0f, ui_px ( UI_ROW_GAP ) );
        ImGui::BeginDisabled ( !owned );
        const bool show = ui_button_icon_sized ( "##qd_trk_show", ICON_LC_ARROW_RIGHT, UI_BUTTON_DEFAULT, ImVec2 ( s, s ) );
        ImGui::EndDisabled ();
        if ( ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) {
            ui_tooltip_show ( owned || !has ? _ ( "Show in Directory" ) : _ ( "This block belongs to no file." ) );
        }
        if ( show && owned ) c->frame.reveal_file = d->blocks[d->sel].owner;
        return;
    }
    if ( trk_button ( _L ( "View bytes" ), ICON_LC_BINARY, has, NULL, width ) ) {
        c->frame.hex_offset = panel_qd_track_marker_file_offset ( d, d->sel );
    }
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
    if ( trk_button ( _L ( "Export block..." ), ICON_LC_DOWNLOAD, has, NULL, width ) ) d->export_open = true;
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
    if ( trk_button ( _L ( "Show in Directory" ), ICON_LC_ARROW_RIGHT, owned, _ ( "This block belongs to no file." ), width ) ) {
        c->frame.reveal_file = d->blocks[d->sel].owner;
    }
}


/**
 * @brief Detail vpravo: oddíl SELECTED BLOCK s řádky ui_info_row(), vysvětlením chráněného bloku a akcemi.
 *
 * Když se obsah do výšky nevejde (nízké okno, blok s vlastníkem má 11 řádků
 * a dvě tlačítka), dostane detail svislý posuvník, aby akce zůstaly dosažitelné
 * (bug 2026-12-16-002); zalomení a šířka tlačítek se pak řídí šířkou bez posuvníku.
 *
 * @param c Kontext.
 * @param w Šířka v px.
 * @param h Výška v px.
 */
static void render_detail ( st_TRK_CTX *c, float w, float h )
{
    st_PANEL_QD_TRACK_DATA *d = c->d;
    ImGui::BeginChild ( "##qd_trk_detail", ImVec2 ( w, h ), ImGuiChildFlags_None, ImGuiWindowFlags_None );
    const float cw = ImGui::GetContentRegionAvail ().x;
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
    trk_caption ( _ ( "Selected block" ) );
    if ( d->sel < 0 || (uint32_t) d->sel >= d->n_blocks ) {
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
        ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + cw );
        ImGui::TextUnformatted ( _ ( "Click a block in the map or the table." ) );
        ImGui::PopTextWrapPos ();
        ImGui::PopStyleColor ();
    } else {
        st_PANEL_QD_TRACK_INFO rows[PANEL_QD_TRACK_DETAIL_ROWS];
        const int n = panel_qd_track_detail ( d, d->sel, c->jp, rows );
        for ( int i = 0; i < n; i++ ) ui_info_row ( _ ( rows[i].label ), rows[i].value, rows[i].mono );
        if ( d->blocks[d->sel].prot ) {
            ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_ROW_GAP ) ) );
            ImGui::PushFont ( NULL, UI_FONT_SMALL );
            ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_AMBER ) );
            ImGui::PushTextWrapPos ( ImGui::GetCursorPosX () + cw );
            ImGui::TextUnformatted ( _ ( "Valid block after the count. The image is read-only until it is formatted or copied." ) );
            ImGui::PopTextWrapPos ();
            ImGui::PopStyleColor ();
            ImGui::PopFont ();
        }
        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( UI_GROUP_GAP ) ) );
        detail_actions ( c, false, cw );
    }
    ImGui::PopStyleVar ();
    ImGui::EndChild ();
}


/**
 * @brief Výška pruhu detailu v úzkém okně (sbalený řádek, nebo s rozbalenými řádky).
 * @param open Rozbalený.
 * @return Výška v px.
 */
static float strip_h ( bool open )
{
    float h = ui_px ( TRK_STRIP_H );
    if ( open ) {
        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        const float row = ceilf ( ImGui::GetFontSize () ) + ui_px ( UI_INFO_ROW_GAP );
        ImGui::PopFont ();
        h += ui_px ( UI_ROW_GAP ) + (float) TRK_STRIP_ROWS * row;
    }
    return ceilf ( h );
}


/**
 * @brief Detail v úzkém okně: řádek se šipkou, popiskem, souhrnem bloku a akcemi jen s ikonou; rozbalený navíc údaje ve dvou sloupcích.
 * @param c Kontext.
 * @param w Šířka v px.
 * @param h Výška v px (strip_h()).
 */
static void render_strip ( st_TRK_CTX *c, float w, float h )
{
    st_PANEL_QD_TRACK_DATA *d = c->d;
    ImGui::BeginChild ( "##qd_trk_strip", ImVec2 ( w, h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float row_h = ui_px ( TRK_STRIP_H );
    const float s = ui_px ( UI_CONTROL_H );
    const float gap = ui_px ( UI_ROW_GAP );
    const bool has = d->sel >= 0 && (uint32_t) d->sel < d->n_blocks;

    /* šipka a popisek oddílu: celá levá část řádku přepíná rozbalení */
    const float actions_w = 3.0f * s + 2.0f * gap;
    const float toggle_w = w - actions_w - gap;
    ImGui::InvisibleButton ( "##qd_trk_strip_toggle", ImVec2 ( toggle_w > 1.0f ? toggle_w : 1.0f, row_h ) );
    if ( ImGui::IsItemClicked ( ImGuiMouseButton_Left ) ) d->detail_open = !d->detail_open;
    const float is = ui_px ( 16.0f );
    (void) ui_draw_icon ( dl, ImVec2 ( o.x, floorf ( o.y + ( row_h - is ) * 0.5f ) ), is,
                          d->detail_open ? ICON_LC_CHEVRON_DOWN : ICON_LC_CHEVRON_RIGHT, ui_col ( UI_COL_TEXT_SECONDARY ) );
    float x = o.x + is + ui_px ( 6.0f );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float cy = floorf ( o.y + ( row_h - ImGui::GetFontSize () ) * 0.5f );
    ImGui::PopFont ();
    x += panel_map_draw_caption ( dl, ImVec2 ( x, cy ), _ ( "Selected block" ) ) + ui_px ( UI_GROUP_GAP );
    const float text_right = o.x + toggle_w;
    const float by = floorf ( o.y + ( row_h - ImGui::GetFontSize () ) * 0.5f );
    dl->PushClipRect ( ImVec2 ( o.x, o.y ), ImVec2 ( text_right, o.y + row_h ), true );
    if ( has ) {
        char num[16], kind[64], owner[PANEL_QD_TRACK_TEXT_MAX];
        snprintf ( num, sizeof ( num ), "%d", d->sel );
        snprintf ( kind, sizeof ( kind ), "%s", _ ( panel_qd_track_kind_label ( d->blocks[d->sel].b.kind ) ) );
        panel_qd_track_owner_text ( d, d->sel, c->jp, owner, sizeof ( owner ) );
        {
            UiMonoFontScope mono;
            dl->AddText ( ImVec2 ( x, by ), ui_col ( UI_COL_TEXT ), num );
            x += ImGui::CalcTextSize ( num ).x + gap;
        }
        dl->AddText ( ImVec2 ( x, by ), ui_col ( UI_COL_TEXT ), kind );
        x += ImGui::CalcTextSize ( kind ).x + gap;
        if ( d->blocks[d->sel].owner >= 0 ) {
            UiMonoFontScope mono;
            dl->AddText ( ImVec2 ( x, by ), ui_col ( UI_COL_TEXT ), owner );
        }
    } else {
        dl->AddText ( ImVec2 ( x, by ), ui_col ( UI_COL_TEXT_SECONDARY ), _ ( "Click a block in the map or the table." ) );
    }
    dl->PopClipRect ();

    ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( o.x + w - actions_w ), o.y ) );
    detail_actions ( c, true, 0.0f );

    if ( d->detail_open && has ) {
        st_PANEL_QD_TRACK_INFO rows[PANEL_QD_TRACK_DETAIL_ROWS];
        int n = panel_qd_track_detail ( d, d->sel, c->jp, rows );
        if ( n > 2 * TRK_STRIP_ROWS ) n = 2 * TRK_STRIP_ROWS;
        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        const float fs = ceilf ( ImGui::GetFontSize () );
        const float pitch = fs + ui_px ( UI_INFO_ROW_GAP );
        float label_w = 0.0f;
        for ( int i = 0; i < n; i++ ) {
            const float lw = ImGui::CalcTextSize ( _ ( rows[i].label ) ).x;
            if ( lw > label_w ) label_w = lw;
        }
        const float col_w = floorf ( ( w - gap ) * 0.5f );
        const float y0 = o.y + row_h + gap;
        for ( int i = 0; i < n; i++ ) {
            const float cx = o.x + (float) ( i / TRK_STRIP_ROWS ) * ( col_w + gap );
            const float ry = y0 + (float) ( i % TRK_STRIP_ROWS ) * pitch;
            dl->PushClipRect ( ImVec2 ( cx, ry ), ImVec2 ( cx + col_w, ry + pitch ), true );
            dl->AddText ( ImVec2 ( cx, ry ), ui_col ( UI_COL_TEXT_SECONDARY ), _ ( rows[i].label ) );
            if ( rows[i].mono ) ImGui::PushFont ( ui_font_mono (), 0.0f );
            dl->AddText ( ImVec2 ( cx + ceilf ( label_w ) + gap, ry ), ui_col ( UI_COL_TEXT ), rows[i].value );
            if ( rows[i].mono ) ImGui::PopFont ();
            dl->PopClipRect ();
        }
        ImGui::PopFont ();
    }
    ImGui::SetCursorScreenPos ( o );
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, h ) );
    ImGui::EndChild ();
}


/**
 * @brief Klávesy panelu: šipky nahoru a dolů mění výběr, PgUp a PgDn o viditelné řádky tabulky,
 *        Home a End první a poslední blok, Enter = View bytes, Esc zruší výběr.
 *
 * Bez opravy by po přepnutí panelu bez kliknutí klávesy vzala navigace ImGui
 * (bug 2026-12-16-003): šipka bez položky navigace přenese navigaci na tlačítko
 * lišty a Enter pak patří jí. Panel proto:
 * - si přivlastní všechny klávesy, kterými navigace hýbe nebo aktivuje
 *   (panel_keys_claim()), i ty, které sám nepoužívá (vlevo, vpravo): jinak by
 *   šipka vpravo navigaci spustila;
 * - v prvním snímku s fokusem bez modálu a popupu (panel_keys_focus_ok()) po
 *   snímku, kdy fokus neměl nebo se panel nekreslil (`keys_frame` není
 *   předchozí snímek), schová viditelný kurzor navigace, který zůstal odjinud:
 *   z jiného panelu, z modálu, nabídky nebo souborového dialogu zavřeného
 *   klávesou. Krátce aktivní prvek (tlačítko lišty stisknuté Enterem) přerušení
 *   není. Kurzor zobrazený Tabem uvnitř Track tak zůstane a klávesy pak patří
 *   navigaci (panel_keys_claim() s io.NavVisible).
 *
 * PgUp a PgDn posunou výběr o tolik bloků, kolik je v tabulce vidět řádků
 * (se seznamem úseků mezi bloky tedy o víc než stránku).
 *
 * Omezení: přivlastnění platí pro navigaci až od dalšího snímku, klávesa
 * stisknutá přesně ve snímku objevení panelu patří ještě navigaci.
 *
 * @param c Kontext.
 */
static void track_keys ( st_TRK_CTX *c )
{
    st_PANEL_QD_TRACK_DATA *d = c->d;
    bool resumed = false;
    if ( panel_keys_focus_ok ( ImGuiFocusedFlags_RootAndChildWindows ) ) {
        const int frame = ImGui::GetFrameCount ();
        resumed = d->keys_frame != frame - 1;
        d->keys_frame = frame;
    }
    if ( !panel_keys_allowed ( ImGuiFocusedFlags_RootAndChildWindows ) ) return;
    if ( resumed && ImGui::GetIO ().NavVisible ) ImGui::SetNavCursorVisible ( false );
    static const ImGuiKey owned[] = { ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow,
                                      ImGuiKey_PageUp, ImGuiKey_PageDown, ImGuiKey_Home, ImGuiKey_End,
                                      ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Escape };
    panel_keys_claim ( ImGui::GetID ( "##qd_trk_keys" ), owned, (int) ( sizeof ( owned ) / sizeof ( owned[0] ) ) );
    if ( ImGui::IsKeyPressed ( ImGuiKey_DownArrow, true ) ) (void) panel_qd_track_select_step ( d, 1 );
    else if ( ImGui::IsKeyPressed ( ImGuiKey_UpArrow, true ) ) (void) panel_qd_track_select_step ( d, -1 );
    else if ( ImGui::IsKeyPressed ( ImGuiKey_PageDown, true ) ) (void) panel_qd_track_select_step ( d, c->page_rows );
    else if ( ImGui::IsKeyPressed ( ImGuiKey_PageUp, true ) ) (void) panel_qd_track_select_step ( d, -c->page_rows );
    else if ( ImGui::IsKeyPressed ( ImGuiKey_Home, false ) && d->n_blocks > 0 ) (void) panel_qd_track_select ( d, 0 );
    else if ( ImGui::IsKeyPressed ( ImGuiKey_End, false ) && d->n_blocks > 0 ) (void) panel_qd_track_select ( d, (int) d->n_blocks - 1 );
    if ( ImGui::IsKeyPressed ( ImGuiKey_Escape, false ) ) (void) panel_qd_track_select ( d, -1 );
    if ( ( ImGui::IsKeyPressed ( ImGuiKey_Enter, false ) || ImGui::IsKeyPressed ( ImGuiKey_KeypadEnter, false ) ) && d->sel >= 0 ) {
        c->frame.hex_offset = panel_qd_track_marker_file_offset ( d, d->sel );
    }
}


/**
 * @brief Formulář Export block: celý blok, nebo jen jeho data; ukáže offset a délku rozsahu.
 *
 * Souborový dialog a zápis dělá rám (`frame.export_block`); blok si model
 * zapamatuje, aby ho změna výběru pod dialogem nevyměnila.
 *
 * @param c Kontext.
 */
static void export_modal ( st_TRK_CTX *c )
{
    st_PANEL_QD_TRACK_DATA *d = c->d;
    if ( !d->export_open ) return;
    if ( d->sel < 0 || (uint32_t) d->sel >= d->n_blocks ) {
        d->export_open = false;
        return;
    }
    const uint32_t block = (uint32_t) d->sel;
    const char *labels[4] = { _ ( "Block" ), _ ( "Content" ), _ ( "File offset" ), _ ( "Length" ) };
    const char *what[2] = { _ ( "Whole block" ), _ ( "Data only" ) };
    const float need = ImMax ( ui_segmented_fit_width ( what, 2 ), ui_px ( 280.0f ) );
    if ( !mzdisk_dlg_form_begin ( "qd_trk_export", &d->export_open, _ ( "Export block" ), labels, 4, need ) ) return;
    char t[96];
    ui_form_row ( labels[0] );
    snprintf ( t, sizeof ( t ), "%u  %s", (unsigned) block, _ ( panel_qd_track_kind_label ( d->blocks[block].b.kind ) ) );
    ImGui::TextUnformatted ( t );
    ui_form_row ( labels[1] );
    int sel = d->export_body ? 1 : 0;
    if ( ui_segmented ( "##qd_trk_export_what", what, 2, &sel ) ) d->export_body = sel == 1;
    ui_form_hint ( d->export_body ? _ ( "Only the data of the block." ) : _ ( "Synchronization, marker, data and checksum." ) );
    uint32_t from = 0, len = 0;
    const bool ok = panel_qd_track_block_range ( d, block, d->export_body, &from, &len );
    ui_form_row ( labels[2] );
    if ( ok ) panel_qd_offset_text ( from, t, sizeof ( t ) );
    else snprintf ( t, sizeof ( t ), "%s", "-" );
    {
        UiMonoFontScope mono;
        ImGui::TextUnformatted ( t );
    }
    ui_form_row ( labels[3] );
    snprintf ( t, sizeof ( t ), "%u B", (unsigned) len );
    {
        UiMonoFontScope mono;
        ImGui::TextUnformatted ( t );
    }
    if ( mzdisk_dlg_form_end ( ok ? NULL : _ ( "The block has no data." ), _L ( "Export..." ), ok, false ) == 1 && ok ) {
        d->export_block = block;
        c->frame.export_block = (int) block;
    }
}


extern "C" st_PANEL_QD_TRACK_FRAME panel_qd_track_render ( st_PANEL_QD_TRACK_DATA *d, const st_MZDSK_QD_DOC *doc,
                                                           const st_PANEL_QD_INFO_DATA *info, bool name_jp )
{
    st_TRK_CTX c;
    c.d = d;
    c.doc = doc;
    c.jp = name_jp;
    c.page_rows = 1;
    c.frame.show_tab = -1;
    c.frame.hex_offset = UINT32_MAX;
    c.frame.reveal_file = -1;
    c.frame.export_block = -1;
    if ( !d ) return c.frame;

    (void) panel_qd_track_load ( d, doc );
    if ( !doc || !d->is_loaded ) {
        ImGui::TextDisabled ( "%s", _ ( "No Quick Disk data." ) );
        return c.frame;
    }
    /* model Info pro čip a pruh nálezu jen platný pro revizi dokumentu; přepočet každý snímek ne (review úkolu 10, M4) */
    if ( info && ( !info->is_loaded || info->revision != doc->revision ) ) info = NULL;
    c.info = info;

    ImGui::PushItemFlag ( ImGuiItemFlags_NoNav, true );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );

    const bool narrow = ImGui::GetContentRegionAvail ().x < ui_px ( PANEL_QD_TRACK_NARROW_BELOW );
    /* plocha panelu posuvník nemá: co se do nízkého úzkého okna nevejde ani s nejmenší tabulkou, posouvá toto okno */
    if ( narrow ) ImGui::BeginChild ( "##qd_trk_body", ImVec2 ( 0.0f, 0.0f ), ImGuiChildFlags_None, ImGuiWindowFlags_None );

    render_summary ( &c );
    ui_gap ( UI_ROW_GAP );
    if ( info && !info->clean && info->n_findings > 0 ) {
        char text[256];
        panel_qd_info_finding_track_text ( info, 0, text, sizeof ( text ) );
        if ( ui_notice_bar ( "qd_trk_notice", text, _L ( "Show in Info" ), ICON_LC_INFO ) ) c.frame.show_tab = MZDISK_TAB_INFO;
        ui_gap ( UI_ROW_GAP );
    }
    render_controls ( &c );
    ui_gap ( UI_ROW_GAP );
    render_map ( &c );
    const bool show_detail = d->n_blocks > 0;
    const float cap_h = trk_caption_h ();
    const float sh = strip_h ( d->detail_open );
    st_PANEL_QD_TRACK_FIT fit = { true, true, 0.0f };
    if ( narrow && show_detail ) {
        fit = panel_qd_track_narrow_fit ( ImGui::GetContentRegionAvail ().y, render_legend ( &c, false ), cap_h,
                                          ceilf ( ui_px ( UI_GROUP_GAP ) + ui_px ( UI_ROW_GAP ) + sh ),
                                          ui_px ( UI_TOOL_ROW_H ), 2.0f * ui_border_px () );
    }
    if ( fit.legend ) (void) render_legend ( &c, true );
    ui_gap ( UI_GROUP_GAP );

    const ImVec2 body = ImGui::GetCursorScreenPos ();
    const ImVec2 avail = ImGui::GetContentRegionAvail ();
    const float body_h = floorf ( avail.y );

    if ( !show_detail ) {
        trk_caption ( _ ( "Blocks" ) );
        /* bez bloků je v tabulce věta a Open Maintenance: v úzkém panelu pro ně místo zůstane vždy (okno se posouvá) */
        const float min_h = narrow ? ui_px ( TRK_EMPTY_MIN_H ) : 1.0f;
        render_table ( &c, floorf ( avail.x ), ImMax ( floorf ( body_h - cap_h ), min_h ) );
    } else if ( narrow ) {
        if ( fit.caption ) trk_caption ( _ ( "Blocks" ) );
        render_table ( &c, floorf ( avail.x ), fit.table_h );
        ui_gap ( UI_ROW_GAP );
        render_strip ( &c, floorf ( avail.x ), sh );
    } else {
        const float side_w = floorf ( ui_px ( PANEL_QD_TRACK_DETAIL_W ) );
        const float gap = ui_px ( UI_GROUP_GAP );
        const float left_w = floorf ( avail.x - side_w - gap );
        trk_caption ( _ ( "Blocks" ) );
        const float th = floorf ( body_h - cap_h );
        render_table ( &c, left_w, th > 1.0f ? th : 1.0f );
        ImGui::SetCursorScreenPos ( ImVec2 ( body.x + left_w + gap, body.y ) );
        render_detail ( &c, side_w, body_h );
    }
    if ( narrow ) ImGui::EndChild ();

    ImGui::PopStyleVar ();
    ImGui::PopItemFlag ();
    track_keys ( &c );
    export_modal ( &c );
    return c.frame;
}
