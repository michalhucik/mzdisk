/**
 * @file panel_info_imgui.cpp
 * @brief ImGui render panelu Info podle konceptu D5: souhrn, pruh obsazenosti a karty GEOMETRY, BOOTSTRAP a FILESYSTEM.
 *
 * Rozvržení podle `devdocs/mzdisk/10-redesign/concepts/d5-info.spec.md`
 * a `d5-info-states.spec.md`: řádek souhrnu (FS, varianta, bloky, velikost
 * bloku), pruh obsazenosti `##info_bar` (jen s obsazeností), pod ním karty
 * ve dvou sloupcích (vlevo GEOMETRY a BOOTSTRAP, vpravo FILESYSTEM), při
 * ploše užší než PANEL_INFO_TWO_COL_MIN_W pod sebou v pořadí GEOMETRY,
 * FILESYSTEM, BOOTSTRAP; celek je v posuvné ploše `##info_scroll`.
 *
 * Data (řádky obsazenosti, LAYOUT, sloty, popisky karet, procenta,
 * velikosti, bubliny) počítá panel_info.c; tento soubor jen kreslí.
 * Barvy jsou tokeny uikit UI_COL_* a konstanty Block Map PANEL_MAP_COL_*
 * (ruling N6), šrafa panel_map_draw_hatch() (K03). Rozměry v logických px
 * přes ui_px().
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"

extern "C" {
#include "panels/panel_info.h"
#include "panels/panel_map.h"
#include "app_frame.h"
#include "config.h"
#include "i18n.h"
}

#include "panels/panel_map_imgui.h"
#include "panels/panel_dir_imgui.h"
#include "panels/mzname_display_imgui.h"


/** @brief Výška řádku souhrnu, řádku karty a řádku bootstrapu (logické px). */
#define INFO_ROW_H 24.0f

/** @brief Mezera mezi dvojicemi souhrnu a mezi dvojicemi DIRECTORY SLOTS (logické px). */
#define INFO_PAIR_GAP 24.0f

/** @brief Mezera mezi číslem a slovem souhrnu ("351" "blocks"), jako souhrn Block Map (logické px). */
#define INFO_WORD_GAP 6.0f

/** @brief Mezera mezi jménem FS a variantou v souhrnu a mezi popiskem a hodnotou dvojice slotů (logické px). */
#define INFO_NAME_GAP 8.0f

/** @brief Výška pruhu obsazenosti (logické px). */
#define INFO_BAR_H 20.0f

/** @brief Nejmenší šířka segmentu pruhu s nenulovým počtem bloků (logické px). */
#define INFO_BAR_SEG_MIN 4.0f

/** @brief Nejmenší šířka segmentu, do kterého se kreslí text "Used 61 %" (logické px, zadání). */
#define INFO_BAR_TEXT_MIN_W 48.0f

/** @brief Zaoblení rohů karty (logické px, `d5-info.spec.md`: 6 px). */
#define INFO_CARD_ROUNDING 6.0f

/** @brief Přídavek k nejdelšímu popisku karty: sloupec hodnot (logické px, Pravidla zadání). */
#define INFO_LABEL_EXTRA 24.0f

/** @brief Mezera mezi koncem hodnoty a dalším sloupcem (velikost, výklad DPB) (logické px). */
#define INFO_COL_GAP 24.0f

/** @brief Strana čtverečku legendy (logické px). */
#define INFO_SWATCH 12.0f

/** @brief Mezera mezi čtverečkem legendy a popiskem a mezi hodnotou a ikonou circle-help (logické px). */
#define INFO_SWATCH_GAP 8.0f

/** @brief Mezera pod popiskem oddílu karty (logické px). */
#define INFO_CAPTION_GAP 8.0f

/** @brief Mezera mezi popiskem oddílu a linkou za ním (logické px). */
#define INFO_CAPTION_LINE_GAP 8.0f

/** @brief Mezera mezi jménem a typem bootstrapu a mezi textem a tlačítkem (logické px). */
#define INFO_BOOT_GAP 16.0f

/** @brief Velikost písma hodnot tabulky pravidel stop (logické px, zadání: JetBrains Mono 14 px). */
#define INFO_TABLE_FONT 14.0f

/** @brief Počet sloupců tabulky pravidel stop. */
#define INFO_RULE_COLS 5

/** @brief Velikost bufferu textu řádku (hodnoty, bubliny pruhu). */
#define INFO_TEXT_MAX 320


/* ===================================================================
 *  Pomocné kreslení
 * =================================================================== */


/**
 * @brief Svislá mezera daná v logických px (při svislé mezeře prvků 0).
 * @param logical Výška v logických px.
 */
static void vgap ( float logical )
{
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( logical ) ) );
}


/**
 * @brief Svislá poloha textu aktuálního písma vystředěného v řádku výšky INFO_ROW_H.
 * @param row_y Horní hrana řádku (px obrazovky).
 * @return y textu (zaokrouhleno dolů).
 */
static float row_text_y ( float row_y )
{
    return floorf ( row_y + ( ui_px ( INFO_ROW_H ) - ImGui::GetFontSize () ) * 0.5f );
}


/**
 * @brief Šířka textu neproporcionálním písmem uikit (aktuální velikost).
 * @param text Text.
 * @return Šířka v px.
 */
static float mono_w ( const char *text )
{
    UiMonoFontScope mono;
    return ImGui::CalcTextSize ( text ).x;
}


/**
 * @brief Nakreslí text neproporcionálním písmem do seznamu kreslení.
 * @param dl  Seznam kreslení.
 * @param pos Levý horní roh.
 * @param col Barva (ImU32).
 * @param text Text.
 */
static void mono_text ( ImDrawList *dl, ImVec2 pos, ImU32 col, const char *text )
{
    UiMonoFontScope mono;
    dl->AddText ( pos, col, text );
}


/**
 * @brief Nakreslí text zkrácený výpustkou na šířku do @p max_x aktuálním písmem.
 *
 * @param dl    Seznam kreslení.
 * @param pos   Levý horní roh textu.
 * @param max_x Pravá hranice (px obrazovky).
 * @param col   Barva (ImU32).
 * @param text  Text.
 * @return true = text se zkrátil.
 */
static bool text_ellipsis ( ImDrawList *dl, ImVec2 pos, float max_x, ImU32 col, const char *text )
{
    const ImVec2 ts = ImGui::CalcTextSize ( text );
    if ( pos.x + ts.x <= max_x ) {
        dl->AddText ( pos, col, text );
        return false;
    }
    if ( max_x <= pos.x ) return true;
    ImGui::PushStyleColor ( ImGuiCol_Text, col );
    ImGui::RenderTextEllipsis ( dl, pos, ImVec2 ( max_x, pos.y + ts.y ), max_x, text, NULL, &ts );
    ImGui::PopStyleColor ();
    return true;
}


/**
 * @brief Nakreslí čtvereček legendy řádku obsazenosti (segmenty pruhu kreslí panel_map_draw_segment_bar()).
 *
 * @param dl     Seznam kreslení.
 * @param a      Levý horní roh.
 * @param b      Pravý dolní roh.
 * @param swatch Způsob kreslení: šrafa s obrysem, plný PANEL_MAP_COL_FILES nebo PANEL_MAP_COL_BAD, Free dutý obrys.
 *
 * Šrafa (System area, Reserved) má stejný 1px obrys PANEL_MAP_COL_FREE_OUTLINE
 * jako Free (V05 posudku D5): samotná šrafa má proti ploše karty jen 1,54:1
 * a čtvereček by bez obrysu neměl viditelný tvar 12 x 12 px.
 */
static void draw_swatch ( ImDrawList *dl, ImVec2 a, ImVec2 b, en_PANEL_INFO_SWATCH swatch )
{
    switch ( swatch ) {
        case PANEL_INFO_SWATCH_HATCH:
            panel_map_draw_hatch ( dl, a, b );
            dl->AddRect ( a, b, panel_map_rgb ( PANEL_MAP_COL_FREE_OUTLINE ), 0.0f, ui_border_px () );
            break;
        case PANEL_INFO_SWATCH_USED:
            dl->AddRectFilled ( a, b, panel_map_rgb ( PANEL_MAP_COL_FILES ) );
            break;
        case PANEL_INFO_SWATCH_BAD:
            dl->AddRectFilled ( a, b, panel_map_rgb ( PANEL_MAP_COL_BAD ) );
            break;
        case PANEL_INFO_SWATCH_FREE:
        default:
            dl->AddRect ( a, b, panel_map_rgb ( PANEL_MAP_COL_FREE_OUTLINE ), 0.0f, ui_border_px () );
            break;
    }
}


/**
 * @brief Ikona circle-help 16 px vedlejší barvou s bublinou při najetí myší.
 *
 * @param pos Levý horní roh čtverce ikony.
 * @param tip Přeložený text bubliny.
 */
static void help_icon ( ImVec2 pos, const char *tip )
{
    const float side = ui_px ( UI_ICON_SIZE );
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    if ( !ui_draw_icon ( dl, pos, side, ICON_LC_CIRCLE_HELP, ui_col ( UI_COL_TEXT_SECONDARY ) ) ) {
        dl->AddText ( pos, ui_col ( UI_COL_TEXT_SECONDARY ), "?" );
    }
    if ( tip && *tip && ImGui::IsWindowHovered ()
         && ImGui::IsMouseHoveringRect ( pos, ImVec2 ( pos.x + side, pos.y + side ) ) ) {
        ui_tooltip_show ( tip );
    }
}


/**
 * @brief Bublina nad obdélníkem řádku, je-li nad ním myš (okno karty pod myší).
 *
 * @param a   Levý horní roh.
 * @param b   Pravý dolní roh.
 * @param tip Přeložený text; NULL nebo prázdný = nic.
 */
static void row_tooltip ( ImVec2 a, ImVec2 b, const char *tip )
{
    if ( tip && *tip && ImGui::IsWindowHovered () && ImGui::IsMouseHoveringRect ( a, b ) ) ui_tooltip_show ( tip );
}


/* ===================================================================
 *  Karta: rámeček, popisek oddílu, řádek
 * =================================================================== */


/**
 * @brief Otevře kartu: dětské okno šířky @p w s výškou podle obsahu, plocha UI_COL_CARD, okraj UI_COL_BORDER, odsazení 16 px.
 *
 * @param id ID dítěte (jméno okna pro testy, např. "##info_card_fs").
 * @param w  Šířka v px.
 * @post Volající MUSÍ zavolat card_end(); uvnitř platí svislá mezera prvků 0.
 */
static void card_begin ( const char *id, float w )
{
    const float pad = ui_px ( UI_WINDOW_PAD );
    ImGui::PushStyleColor ( ImGuiCol_ChildBg, UI_COL_CARD );
    ImGui::PushStyleColor ( ImGuiCol_Border, UI_COL_BORDER );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( pad, pad ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildBorderSize, ui_border_px () );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildRounding, ui_px ( INFO_CARD_ROUNDING ) );
    (void) ImGui::BeginChild ( id, ImVec2 ( w > 1.0f ? w : 1.0f, 0.0f ),
                               ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY
                               | ImGuiChildFlags_AlwaysUseWindowPadding,
                               ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    ImGui::PopStyleVar ( 3 );
    ImGui::PopStyleColor ( 2 );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );
}


/**
 * @brief Uzavře kartu otevřenou card_begin().
 */
static void card_end ( void )
{
    ImGui::PopStyleVar ();
    ImGui::EndChild ();
}


/**
 * @brief Popisek oddílu karty: verzálky prostrkané (panel_map_draw_caption()), za ním linka UI_COL_BORDER k pravému okraji.
 *
 * @param text  Přeložený popisek.
 * @param first false = před popiskem mezera UI_GROUP_GAP (pododdíl).
 * @post Kurzor je pod popiskem a mezerou INFO_CAPTION_GAP.
 */
static void card_caption ( const char *text, bool first )
{
    if ( !first ) vgap ( UI_GROUP_GAP );
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float tw = panel_map_draw_caption ( dl, p, text );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float lh = ImGui::GetTextLineHeight ();
    ImGui::PopFont ();
    const float lx = p.x + tw + ui_px ( INFO_CAPTION_LINE_GAP );
    const float ly = floorf ( p.y + lh * 0.5f );
    if ( lx < p.x + w ) {
        dl->AddLine ( ImVec2 ( lx, ly ), ImVec2 ( p.x + w, ly ), ui_col ( UI_COL_BORDER ), ui_border_px () );
    }
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, lh ) );
    vgap ( INFO_CAPTION_GAP );
}


/**
 * @brief Řádek karty 24 px: popisek (vedlejší barva) a hodnota neproporcionálně hlavní barvou na x @p value_x.
 *
 * @param label   Přeložený popisek (Inter); NULL = bez popisku.
 * @param value   Hodnota (JetBrains Mono).
 * @param value_x Odsazení hodnoty od levé hrany obsahu karty (px).
 * @return Obdélník řádku (Min = levý horní roh, Max = pravý dolní).
 * @post Kurzor je pod řádkem.
 */
static ImRect info_row ( const char *label, const char *value, float value_x )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float y = row_text_y ( o.y );
    if ( label ) dl->AddText ( ImVec2 ( o.x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), label );
    if ( value ) mono_text ( dl, ImVec2 ( floorf ( o.x + value_x ), y ), ui_col ( UI_COL_TEXT ), value );
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, ui_px ( INFO_ROW_H ) ) );
    return ImRect ( o, ImVec2 ( o.x + w, o.y + ui_px ( INFO_ROW_H ) ) );
}


/**
 * @brief Jedna věta "Not readable." vedlejší barvou na řádku karty (chyba čtení při načtení).
 */
static void not_readable_row ( void )
{
    info_row ( _ ( "Not readable." ), NULL, 0.0f );
}


/* ===================================================================
 *  Souhrn a pruh
 * =================================================================== */


/**
 * @brief Jméno FS pro souhrn: FSMZ, CP/M, MRS (vlastní jména, nepřekládají se) a "Boot only".
 * @param t Typ FS.
 * @return Text; NULL pro disk bez rozpoznaného FS.
 */
static const char *fs_name ( en_MZDSK_FS_TYPE t )
{
    switch ( t ) {
        case MZDSK_FS_FSMZ:      return "FSMZ";
        case MZDSK_FS_CPM:       return "CP/M";
        case MZDSK_FS_MRS:       return "MRS";
        case MZDSK_FS_BOOT_ONLY: return _ ( "Boot only" );
        default:                 return NULL;
    }
}


/**
 * @brief Řádek souhrnu: jméno FS primárně a varianta vedlejší barvou, pak "N blocks" a "S per block".
 *
 * Boot only: "Boot only" a věta "No filesystem recognized outside the boot
 * track.", disk bez FS jen "No filesystem recognized" vedlejší barvou. Čísla
 * jen s obsazeností; nevejdou-li se za jméno, jdou na druhý řádek 24 px
 * (dlouhý překlad).
 *
 * @param d Model.
 * @post Kurzor je pod souhrnem (jeden nebo dva řádky INFO_ROW_H).
 */
static void render_summary ( const st_PANEL_INFO_DATA *d )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float avail = floorf ( ImGui::GetContentRegionAvail ().x );
    const float h = ui_px ( INFO_ROW_H );

    const char *name = fs_name ( d->fs_type );
    const char *variant = NULL;
    if ( d->fs_type == MZDSK_FS_BOOT_ONLY ) {
        variant = _ ( "No filesystem recognized outside the boot track." );
    } else if ( !name ) {
        variant = _ ( "No filesystem recognized" );
    } else if ( d->variant_msgid ) {
        variant = _ ( d->variant_msgid );
    }

    float x = o.x;
    const float y = row_text_y ( o.y );
    if ( name ) {
        dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT ), name );
        x += ImGui::CalcTextSize ( name ).x + ui_px ( INFO_NAME_GAP );
    }
    if ( variant ) {
        dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), variant );
        x += ImGui::CalcTextSize ( variant ).x;
    } else if ( name ) {
        x -= ui_px ( INFO_NAME_GAP );
    }

    int rows = 1;
    if ( d->has_usage ) {
        char num[24], size[32];
        snprintf ( num, sizeof ( num ), "%d", d->usage.total );
        panel_info_size_text ( d->block_size, size, sizeof ( size ) );
        const char *w_blocks = ngettext ( "block", "blocks", (unsigned long) d->usage.total );
        const char *w_per = _ ( "per block" );
        const float word = ui_px ( INFO_WORD_GAP );
        const float pair = ui_px ( INFO_PAIR_GAP );
        const float nums_w = mono_w ( num ) + word + ImGui::CalcTextSize ( w_blocks ).x + pair
                             + mono_w ( size ) + word + ImGui::CalcTextSize ( w_per ).x;
        float nx = x + pair;
        float ny = y;
        if ( nx + nums_w > o.x + avail ) {
            /* dlouhý překlad: čísla na druhý řádek */
            nx = o.x;
            ny = row_text_y ( o.y + h );
            rows = 2;
        }
        mono_text ( dl, ImVec2 ( nx, ny ), ui_col ( UI_COL_TEXT ), num );
        nx += mono_w ( num ) + word;
        dl->AddText ( ImVec2 ( nx, ny ), ui_col ( UI_COL_TEXT_SECONDARY ), w_blocks );
        nx += ImGui::CalcTextSize ( w_blocks ).x + pair;
        mono_text ( dl, ImVec2 ( nx, ny ), ui_col ( UI_COL_TEXT ), size );
        nx += mono_w ( size ) + word;
        dl->AddText ( ImVec2 ( nx, ny ), ui_col ( UI_COL_TEXT_SECONDARY ), w_per );
    }
    ImGui::Dummy ( ImVec2 ( avail > 1.0f ? avail : 1.0f, h * (float) rows ) );
}


/**
 * @brief Pruh obsazenosti přes celou šířku v dětském okně `##info_bar`: segmenty v poměru bloků, texty Used a Free, bublina.
 *
 * Šířky počítá panel_map_bar_widths() (segment s nenulovým počtem má
 * nejméně INFO_BAR_SEG_MIN, Reserved FSMZ; přebytek se ubere nejširšímu),
 * kreslí panel_map_draw_segment_bar() sdílený s pruhem Block Map. Šrafa
 * System area, Used PANEL_MAP_COL_FILES, Free PANEL_MAP_COL_BAR_FREE, Bad
 * PANEL_MAP_COL_BAD. Text segmentu je formát řádku modelu (bar_fmt:
 * "Used 61 %" v PANEL_MAP_COL_BAR_TEXT, "Free 39 %" vedlejší barvou;
 * řádek s bar_fmt == NULL text nemá) jen v segmentu širokém aspoň
 * INFO_BAR_TEXT_MIN_W, do kterého se vejde. Bublina segmentu pod myší:
 * název, bloky, velikost a procenta (K09: procenta jen tady a v bublině).
 * Texty se skládají z celých formátovacích msgid ("Used %d %%", "Free %d %%",
 * "%s, %s, %d %%"), ne z přeložených útržků.
 *
 * @param rows Řádky obsazenosti (panel_info_usage_rows()).
 * @param n    Počet řádků (> 0).
 * @post Kurzor je pod pruhem (výška INFO_BAR_H).
 */
static void render_bar ( const st_PANEL_INFO_USAGE_ROW *rows, int n )
{
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float h = ui_px ( INFO_BAR_H );
    ImGui::BeginChild ( "##info_bar", ImVec2 ( w > 1.0f ? w : 1.0f, h ), ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse );
    uint64_t sizes[PANEL_INFO_MAX_USAGE_ROWS];
    float seg_w[PANEL_INFO_MAX_USAGE_ROWS];
    for ( int i = 0; i < n; i++ ) sizes[i] = ( rows[i].blocks > 0 ) ? (uint64_t) rows[i].blocks : 0;
    panel_map_bar_widths ( sizes, n, w, ui_px ( INFO_BAR_SEG_MIN ), seg_w );

    st_PANEL_MAP_BAR_SEG segs[PANEL_INFO_MAX_USAGE_ROWS];
    char texts[PANEL_INFO_MAX_USAGE_ROWS][64];
    for ( int i = 0; i < n; i++ ) {
        const en_PANEL_INFO_SWATCH sw = rows[i].swatch;
        const bool used = ( sw == PANEL_INFO_SWATCH_USED );
        segs[i].width = seg_w[i];
        segs[i].hatch = ( sw == PANEL_INFO_SWATCH_HATCH );
        segs[i].fill = used ? panel_map_rgb ( PANEL_MAP_COL_FILES )
                     : ( sw == PANEL_INFO_SWATCH_BAD ) ? panel_map_rgb ( PANEL_MAP_COL_BAD )
                     : panel_map_rgb ( PANEL_MAP_COL_BAR_FREE );
        segs[i].text = NULL;
        /* barva textu podle výplně segmentu (kontrast), text sám podle řádku modelu (T7a M2) */
        segs[i].text_col = used ? panel_map_rgb ( PANEL_MAP_COL_BAR_TEXT ) : ui_col ( UI_COL_TEXT_SECONDARY );
        if ( rows[i].bar_fmt ) {
            snprintf ( texts[i], sizeof ( texts[i] ), _ ( rows[i].bar_fmt ), rows[i].pct );
            segs[i].text = texts[i];
        }
    }
    const int hovered = panel_map_draw_segment_bar ( ImGui::GetWindowDrawList (), ImGui::GetWindowPos (), w, h, segs, n,
                                                     ui_px ( INFO_BAR_TEXT_MIN_W ), ImGui::IsWindowHovered () );

    if ( hovered >= 0 ) {
        const st_PANEL_INFO_USAGE_ROW *r = &rows[hovered];
        /* tip = popisek řádku + '\n' + detail, proto má místo na dva texty */
        char blocks[64], size[32], detail[INFO_TEXT_MAX], tip[2 * INFO_TEXT_MAX];
        snprintf ( blocks, sizeof ( blocks ), ngettext ( "%d block", "%d blocks", (unsigned long) r->blocks ), r->blocks );
        panel_info_size_text ( r->bytes, size, sizeof ( size ) );
        /* bloky, velikost, procenta: oddělovače a mezera před % v překladu */
        snprintf ( detail, sizeof ( detail ), _ ( "%s, %s, %d %%" ), blocks, size, r->pct );
        snprintf ( tip, sizeof ( tip ), "%s\n%s", _ ( r->label ), detail );
        ui_tooltip_show ( tip );
    }
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, h ) );
    ImGui::EndChild ();
}


/* ===================================================================
 *  Karta GEOMETRY
 * =================================================================== */


/**
 * @brief Šířka sloupce popisků karty: nejdelší přeložený popisek z panel_info_card_labels() + INFO_LABEL_EXTRA.
 *
 * @param d    Model.
 * @param card Karta.
 * @return Odsazení sloupce hodnot od levé hrany obsahu karty (px).
 */
static float label_column ( const st_PANEL_INFO_DATA *d, en_PANEL_INFO_CARD card )
{
    const char *labels[PANEL_INFO_MAX_CARD_LABELS];
    const int n = panel_info_card_labels ( d, card, labels, PANEL_INFO_MAX_CARD_LABELS );
    float w = 0.0f;
    for ( int i = 0; i < n; i++ ) {
        const float lw = ImGui::CalcTextSize ( _ ( labels[i] ) ).x;
        if ( lw > w ) w = lw;
    }
    return ceilf ( w + ui_px ( INFO_LABEL_EXTRA ) );
}


/**
 * @brief Záhlaví tabulky pravidel stop: titulky verzálkami (UI_FONT_SMALL), přetékající zkrácené výpustkou s bublinou.
 *
 * Sloupce mají jména "##..." (ui_tool_table_headers() kreslí jen plochu
 * a chování záhlaví), text kreslí tato funkce do pracovní šířky sloupce.
 * Každý titulek se kreslí po ImGui::TableSetColumnIndex(), tedy do kanálu
 * kreslení a ořezu svého sloupce (jinak by ho tabulka při slučování kanálů
 * ořízla).
 *
 * @param titles Přeložené titulky INFO_RULE_COLS sloupců.
 * @pre Uvnitř otevřené tabulky nástroje po ui_tool_table_headers() (aktuální je řádek záhlaví).
 */
static void rule_headers ( const char *const *titles )
{
    ImGuiTable *table = ImGui::GetCurrentTable ();
    if ( !table ) return;
    const float row_y = table->RowPosY1;
    const float row_h = ui_px ( UI_TOOL_ROW_H );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float ty = floorf ( row_y + ( row_h - ImGui::GetFontSize () ) * 0.5f );
    for ( int c = 0; c < INFO_RULE_COLS && c < table->ColumnsCount; c++ ) {
        if ( !ImGui::TableSetColumnIndex ( c ) ) continue;
        const ImGuiTableColumn *col = &table->Columns[c];
        char upper[96];
        ui_text_upper ( upper, (int) sizeof ( upper ), titles[c] );
        const bool cut = text_ellipsis ( ImGui::GetWindowDrawList (), ImVec2 ( col->WorkMinX, ty ), col->WorkMaxX,
                                         ui_col ( UI_COL_TEXT_SECONDARY ), upper );
        if ( cut ) {
            row_tooltip ( ImVec2 ( col->MinX, row_y ), ImVec2 ( col->MaxX, row_y + row_h ), titles[c] );
        }
    }
    ImGui::PopFont ();
}


/**
 * @brief Tabulka pravidel stop (TRACKS, COUNT, SECTORS, SECTOR SIZE, DATA), výška podle řádků, bez posuvu.
 *
 * Hodnoty JetBrains Mono INFO_TABLE_FONT vlevo; "normal" vedlejší barvou,
 * "inverted" barvou invertované stopy PANEL_MAP_COL_BOOTSTRAP (`#FFA057`).
 *
 * @param d Model (rule_count > 0).
 */
static void render_rules ( const st_PANEL_INFO_DATA *d )
{
    if ( !ui_tool_table_begin_ex ( "##info_rules", INFO_RULE_COLS, ImGuiTableFlags_NoSavedSettings, false ) ) return;
    static const char *const ids[INFO_RULE_COLS] = { "##tracks", "##count", "##sectors", "##ssize", "##data" };
    for ( int c = 0; c < INFO_RULE_COLS; c++ ) {
        ImGui::TableSetupColumn ( ids[c], ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_NoResize );
    }
    ui_tool_table_headers ();
    const char *titles[INFO_RULE_COLS] = { _ ( "Tracks" ), _ ( "Count" ), _ ( "Sectors" ), _ ( "Sector size" ), _ ( "Data" ) };
    rule_headers ( titles );

    ImGui::PushFont ( NULL, INFO_TABLE_FONT );
    for ( int i = 0; i < d->rule_count; i++ ) {
        const st_PANEL_INFO_TRACK_RULE *r = &d->rules[i];
        char buf[32];
        ui_tool_table_row ( false );
        if ( r->count_tracks == 1 ) {
            snprintf ( buf, sizeof ( buf ), "%u", (unsigned) r->from_track );
        } else {
            snprintf ( buf, sizeof ( buf ), "%u-%u", (unsigned) r->from_track,
                       (unsigned) ( r->from_track + r->count_tracks - 1 ) );
        }
        ui_tool_cell_static ( buf, UI_COL_TEXT, true, false );
        ImGui::TableSetColumnIndex ( 1 );
        snprintf ( buf, sizeof ( buf ), "%u", (unsigned) r->count_tracks );
        ui_tool_cell_static ( buf, UI_COL_TEXT, true, false );
        ImGui::TableSetColumnIndex ( 2 );
        snprintf ( buf, sizeof ( buf ), "%u", (unsigned) r->sectors );
        ui_tool_cell_static ( buf, UI_COL_TEXT, true, false );
        ImGui::TableSetColumnIndex ( 3 );
        snprintf ( buf, sizeof ( buf ), _ ( "%u B" ), (unsigned) r->sector_size );
        ui_tool_cell_static ( buf, UI_COL_TEXT, true, false );
        ImGui::TableSetColumnIndex ( 4 );
        if ( r->is_inverted ) {
            ui_tool_cell_static ( _ ( "inverted" ), panel_map_rgb ( PANEL_MAP_COL_BOOTSTRAP ), true, false );
        } else {
            ui_tool_cell_static ( _ ( "normal" ), UI_COL_TEXT_SECONDARY, true, false );
        }
    }
    ImGui::PopFont ();
    ui_tool_table_end ();
}


/**
 * @brief Jantarové upozornění v kartě: ikona triangle-alert a věta zalomená na šířku karty.
 *
 * @param text Už přeložený text upozornění.
 */
static void card_warning ( const char *text )
{
    vgap ( UI_ROW_GAP );
    const float side = ui_px ( UI_ICON_SIZE );
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float line_h = ImGui::GetTextLineHeight ();
    (void) ui_draw_icon ( ImGui::GetWindowDrawList (), ImVec2 ( p.x, floorf ( p.y + ( line_h - side ) * 0.5f ) ), side,
                          ICON_LC_TRIANGLE_ALERT, ui_col ( UI_COL_AMBER ) );
    ImGui::Dummy ( ImVec2 ( side, line_h ) );
    ImGui::SameLine ( 0.0f, ui_px ( INFO_SWATCH_GAP ) );
    ImGui::PushTextWrapPos ( 0.0f );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_AMBER ) );
    ImGui::TextUnformatted ( text );
    ImGui::PopStyleColor ();
    ImGui::PopTextWrapPos ();
}


/**
 * @brief Jantarové upozornění na stopy, které hlavička obrazu uvádí navíc jako neformátované (bug 2027-01-01-001).
 *
 * @param d Model s unformatted_tracks > 0.
 */
static void unformatted_warning ( const st_PANEL_INFO_DATA *d )
{
    char text[INFO_TEXT_MAX];
    snprintf ( text, sizeof ( text ),
               _ ( "The image header lists %d tracks, but only %d are in the file. The other %d are marked as unformatted and are left out." ),
               (int) d->total_tracks + (int) d->unformatted_tracks, (int) d->total_tracks,
               (int) d->unformatted_tracks );
    card_warning ( text );
}


/**
 * @brief Karta GEOMETRY: Total tracks, Sides, Total size, upozornění na neformátované stopy z hlavičky a tabulka pravidel stop.
 *
 * @param d Model.
 * @param w Šířka karty v px.
 */
static void render_geometry_card ( const st_PANEL_INFO_DATA *d, float w )
{
    card_begin ( "##info_card_geometry", w );
    card_caption ( _ ( "Geometry" ), true );
    const float col = label_column ( d, PANEL_INFO_CARD_GEOMETRY );
    char buf[32];
    snprintf ( buf, sizeof ( buf ), "%u", (unsigned) d->total_tracks );
    info_row ( _ ( "Total tracks" ), buf, col );
    snprintf ( buf, sizeof ( buf ), "%u", (unsigned) d->sides );
    info_row ( _ ( "Sides" ), buf, col );
    /* KB zaokrouhlené na nejbližší, stejně jako karta disku a Create (K19) */
    snprintf ( buf, sizeof ( buf ), _ ( "%u KB" ), (unsigned) mzdisk_frame_size_kb ( d->total_size_bytes ) );
    info_row ( _ ( "Total size" ), buf, col );
    if ( d->unformatted_tracks > 0 ) unformatted_warning ( d );
    if ( d->rule_count > 0 ) {
        vgap ( UI_ROW_GAP );
        render_rules ( d );
    }
    card_end ();
}


/* ===================================================================
 *  Karta BOOTSTRAP
 * =================================================================== */


/**
 * @brief Složí text bubliny bootstrapu z už převedeného jména: "jméno typ" (typ přeložený, nebo prázdný).
 *
 * @param d    Model s platným bootstrapem (boot_type_msgid).
 * @param name Jméno převedené mzname_display_convert() (nulou ukončené).
 * @param buf  Výstupní buffer.
 * @param size Velikost bufferu (>= 1); delší text se zkrátí.
 */
static void boot_tip_compose ( const st_PANEL_INFO_DATA *d, const char *name, char *buf, size_t size )
{
    const char *type = d->boot_type_msgid ? _ ( d->boot_type_msgid ) : "";
    snprintf ( buf, size, "%s %s", name, type );
}


/**
 * @brief První řádek platného bootstrapu: jméno (JetBrains Mono, kódování @p charset) a typ (vedlejší barva).
 *
 * Vejde-li se vše do @p text_w, kreslí jméno mzname_display_text() a typ
 * za mezerou INFO_BOOT_GAP. Jinak dostane jméno nejvýš místo bez typu
 * (nejméně polovinu šířky) a obojí se zkrátí výpustkou (CG glyfy jen
 * ořízne), celé jméno a typ jsou v bublině řádku (stejný text jako
 * panel_info_boot_tip_text(); jméno se v této větvi převádí jednou pro řádek
 * i bublinu).
 *
 * @param d       Model s platným bootstrapem.
 * @param charset Kódování jména (en_MZDSK_NAME_CHARSET).
 * @param o       Levý horní roh řádku.
 * @param text_w  Šířka pro text (do mezery před tlačítkem).
 */
static void boot_name_row ( const st_PANEL_INFO_DATA *d, int charset, ImVec2 o, float text_w )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const char *type = d->boot_type_msgid ? _ ( d->boot_type_msgid ) : "";
    const float gap = ui_px ( INFO_BOOT_GAP );
    const float name_w = mzname_display_width ( d->mz_boot_name, d->mz_boot_name_len, charset );
    const float type_w = ImGui::CalcTextSize ( type ).x;
    const float y = row_text_y ( o.y );
    const ImVec2 row_max ( o.x + text_w, o.y + ui_px ( INFO_ROW_H ) );

    if ( name_w + gap + type_w <= text_w ) {
        ImGui::SetCursorScreenPos ( ImVec2 ( o.x, y ) );
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT ) );
        mzname_display_text ( d->mz_boot_name, d->mz_boot_name_len, charset );
        ImGui::PopStyleColor ();
        dl->AddText ( ImVec2 ( floorf ( o.x + name_w + gap ), y ), ui_col ( UI_COL_TEXT_SECONDARY ), type );
        return;
    }

    float name_max = text_w - gap - type_w;
    if ( name_max < text_w * 0.5f ) name_max = text_w * 0.5f;
    const bool cg = ( charset >= MZDSK_NAME_CHARSET_EU_CG1 );
    /* jméno se převádí jednou za snímek: pro zkrácený text řádku i pro bublinu (M6 review) */
    char name[96];
    mzname_display_convert ( d->mz_boot_name, d->mz_boot_name_len, name, (int) sizeof ( name ), charset );
    if ( cg ) {
        ImGui::PushClipRect ( o, ImVec2 ( o.x + name_max, row_max.y ), true );
        ImGui::SetCursorScreenPos ( ImVec2 ( o.x, y ) );
        ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT ) );
        mzname_display_text ( d->mz_boot_name, d->mz_boot_name_len, charset );
        ImGui::PopStyleColor ();
        ImGui::PopClipRect ();
    } else {
        UiMonoFontScope mono;
        (void) text_ellipsis ( dl, ImVec2 ( o.x, y ), o.x + name_max, ui_col ( UI_COL_TEXT ), name );
    }
    const float tx = o.x + ( name_w < name_max ? name_w : name_max ) + gap;
    (void) text_ellipsis ( dl, ImVec2 ( floorf ( tx ), y ), row_max.x, ui_col ( UI_COL_TEXT_SECONDARY ), type );

    /* stejný text jako panel_info_boot_tip_text(), ze stejného převedeného jména */
    char tip[INFO_TEXT_MAX];
    boot_tip_compose ( d, name, tip, sizeof ( tip ) );
    row_tooltip ( o, row_max, tip );
}


/*
 * Definice je tady, ne v panel_info.c: převod jména mzname_display_convert()
 * je C++ (mzname_display_imgui.cpp). Viz Doxygen v panel_info.h.
 */
extern "C" void panel_info_boot_tip_text ( const st_PANEL_INFO_DATA *d, int charset, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    buf[0] = '\0';
    if ( !d ) return;
    /* tentýž převod jako řádek karty (T2 M5), ne záložní ASCII jméno boot_name */
    char name[96];
    mzname_display_convert ( d->mz_boot_name, d->mz_boot_name_len, name, (int) sizeof ( name ), charset );
    boot_tip_compose ( d, name, buf, size );
}


/**
 * @brief Karta BOOTSTRAP: dva řádky po 24 px vlevo a tlačítko "Show in Boot Sector" vpravo svisle na střed (K06).
 *
 * Platný bootstrap: jméno a typ; "N blocks (B)". Neplatná hlavička: "No
 * bootstrap" a "Invalid IPLPRO header" (UI_FONT_SMALL). Nečitelný blok 0:
 * "Not readable.". Texty se zkracují výpustkou před tlačítkem, tlačítko se
 * nepřesouvá. Při úloze session je tlačítko zakázané s bublinou důvodu
 * (ImGuiHoveredFlags_AllowWhenDisabled).
 *
 * @param d       Model s has_boot_card.
 * @param charset Kódování jména (en_MZDSK_NAME_CHARSET).
 * @param w       Šířka karty v px.
 * @param busy    true = session má běžící úlohu.
 * @return true = uživatel stiskl tlačítko (jen bez busy).
 * @note [test] Tlačítko nese značku ui_test_mark() "info.show_boot".
 */
static bool render_boot_card ( const st_PANEL_INFO_DATA *d, int charset, float w, bool busy )
{
    card_begin ( "##info_card_boot", w );
    card_caption ( _ ( "Bootstrap" ), true );

    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float iw = floorf ( ImGui::GetContentRegionAvail ().x );
    const float row_h = ui_px ( INFO_ROW_H );
    const float block_h = 2.0f * row_h;
    const char *label = _L ( "Show in Boot Sector" );
    const float btn_w = ui_button_icon_fit_width ( label, ICON_LC_ARROW_RIGHT );
    float text_w = iw - btn_w - ui_px ( INFO_BOOT_GAP );
    if ( text_w < 1.0f ) text_w = 1.0f;
    const ImVec2 row2 ( o.x, o.y + row_h );

    if ( d->boot_unreadable ) {
        (void) text_ellipsis ( dl, ImVec2 ( o.x, row_text_y ( o.y ) ), o.x + text_w, ui_col ( UI_COL_TEXT_SECONDARY ),
                               _ ( "Not readable." ) );
    } else if ( !d->boot_valid ) {
        (void) text_ellipsis ( dl, ImVec2 ( o.x, row_text_y ( o.y ) ), o.x + text_w, ui_col ( UI_COL_TEXT_SECONDARY ),
                               _ ( "No bootstrap" ) );
        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        (void) text_ellipsis ( dl, ImVec2 ( o.x, row_text_y ( row2.y ) ), o.x + text_w, ui_col ( UI_COL_TEXT_SECONDARY ),
                               _ ( "Invalid IPLPRO header" ) );
        ImGui::PopFont ();
    } else {
        boot_name_row ( d, charset, o, text_w );
        char size[96];
        snprintf ( size, sizeof ( size ),
                   ngettext ( "%u block (%u B)", "%u blocks (%u B)", (unsigned long) d->boot_blocks ),
                   (unsigned) d->boot_blocks, (unsigned) d->boot_size_bytes );
        bool cut;
        {
            UiMonoFontScope mono;
            cut = text_ellipsis ( dl, ImVec2 ( o.x, row_text_y ( row2.y ) ), o.x + text_w,
                                  ui_col ( UI_COL_TEXT_SECONDARY ), size );
        }
        if ( cut ) row_tooltip ( row2, ImVec2 ( o.x + text_w, row2.y + row_h ), size );
    }

    /* tlačítko vpravo, svisle na střed obou řádků; nikdy se nepřesouvá */
    ImGui::SetCursorScreenPos ( ImVec2 ( floorf ( o.x + iw - btn_w ),
                                         floorf ( o.y + ( block_h - ui_px ( UI_CONTROL_H ) ) * 0.5f ) ) );
    ImGui::BeginDisabled ( busy );
    const bool pressed = ui_button_icon ( label, ICON_LC_ARROW_RIGHT, UI_BUTTON_DEFAULT, btn_w );
    ImGui::EndDisabled ();
    ui_test_mark ( "info.show_boot" );
    if ( busy && ImGui::IsItemHovered ( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) ) {
        ui_tooltip_show ( _ ( PANEL_DIR_BUSY_ACTION_TIP ) );
    }

    ImGui::SetCursorScreenPos ( o );
    ImGui::Dummy ( ImVec2 ( iw > 1.0f ? iw : 1.0f, block_h ) );
    card_end ();
    return pressed && !busy;
}


/* ===================================================================
 *  Karta FILESYSTEM
 * =================================================================== */


/**
 * @brief Sloupce karty FILESYSTEM spočítané před kreslením ze všech jejích oddílů.
 *
 * @par Invarianty:
 * - value_x je společné x hodnot řádků obsazenosti, LAYOUT a DPB (od levé hrany obsahu karty).
 * - third_x je společné x velikostí řádků obsazenosti a výkladu polí DPB (V06 posudku D5)
 *   a leží za nejširším počtem bloků i nejširší hodnotou DPB.
 */
typedef struct st_INFO_FS_COLS {
    float value_x;      /**< Sloupec hodnot: nejširší popisek (u obsazenosti se čtverečkem legendy) + INFO_LABEL_EXTRA. */
    float third_x;      /**< Třetí sloupec: velikosti řádků obsazenosti ("430 KB") i výklad polí DPB. */
} st_INFO_FS_COLS;


/** @brief [test] Sloupce karty FILESYSTEM z posledního snímku (-1 před prvním), viz panel_info_render_test_columns(). */
static st_INFO_FS_COLS s_test_cols = { -1.0f, -1.0f };


/**
 * @brief Spočítá sloupce karty FILESYSTEM (popisky přes panel_info_card_labels()).
 *
 * První popisky jsou řádky obsazenosti (měří se Inter se čtverečkem
 * legendy), u CP/M následují jména polí DPB (JetBrains Mono), u FSMZ a MRS
 * popisky LAYOUT (Inter). Třetí sloupec (velikosti obsazenosti, výklad DPB)
 * je jeden a začíná INFO_COL_GAP za nejširším počtem bloků i hodnotou DPB.
 *
 * @param d     Model.
 * @param usage Řádky obsazenosti.
 * @param nu    Počet řádků obsazenosti.
 * @param dpb   Řádky DPB (jen CP/M), nebo NULL.
 * @param ndpb  Počet řádků DPB.
 * @return Sloupce v px.
 */
static st_INFO_FS_COLS fs_columns ( const st_PANEL_INFO_DATA *d, const st_PANEL_INFO_USAGE_ROW *usage, int nu,
                                    const st_PANEL_INFO_DPB_ROW *dpb, int ndpb )
{
    st_INFO_FS_COLS c = { 0.0f, 0.0f };
    const char *labels[PANEL_INFO_MAX_CARD_LABELS];
    const int n = panel_info_card_labels ( d, PANEL_INFO_CARD_FILESYSTEM, labels, PANEL_INFO_MAX_CARD_LABELS );
    const float swatch = ui_px ( INFO_SWATCH ) + ui_px ( INFO_SWATCH_GAP );
    const bool cpm = ( d->fs_type == MZDSK_FS_CPM );
    float lw = 0.0f;
    for ( int i = 0; i < n; i++ ) {
        float w;
        if ( i < nu ) {
            w = swatch + ImGui::CalcTextSize ( _ ( labels[i] ) ).x;
        } else if ( cpm ) {
            w = mono_w ( labels[i] );
        } else {
            w = ImGui::CalcTextSize ( _ ( labels[i] ) ).x;
        }
        if ( w > lw ) lw = w;
    }
    c.value_x = ceilf ( lw + ui_px ( INFO_LABEL_EXTRA ) );

    /* třetí sloupec jeden pro velikosti obsazenosti i výklad DPB (V06): za nejširším z obou druhů hodnot */
    float vw = 0.0f;
    for ( int i = 0; i < nu; i++ ) {
        char num[24];
        snprintf ( num, sizeof ( num ), "%d", usage[i].blocks );
        const float w = mono_w ( num );
        if ( w > vw ) vw = w;
    }
    for ( int i = 0; i < ndpb; i++ ) {
        const float w = mono_w ( dpb[i].value );
        if ( w > vw ) vw = w;
    }
    c.third_x = ceilf ( c.value_x + vw + ui_px ( INFO_COL_GAP ) );
    return c;
}


/**
 * @brief Řádek obsazenosti: čtvereček legendy, popisek, počet bloků, velikost, u Reserved ikona circle-help; bublina řádku.
 *
 * @param r    Řádek (panel_info_usage_rows()).
 * @param cols Sloupce karty.
 */
static void usage_row ( const st_PANEL_INFO_USAGE_ROW *r, const st_INFO_FS_COLS *cols )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float row_h = ui_px ( INFO_ROW_H );
    const float sw = ui_px ( INFO_SWATCH );
    const float sy = floorf ( o.y + ( row_h - sw ) * 0.5f );
    draw_swatch ( dl, ImVec2 ( o.x, sy ), ImVec2 ( o.x + sw, sy + sw ), r->swatch );

    const float y = row_text_y ( o.y );
    dl->AddText ( ImVec2 ( o.x + sw + ui_px ( INFO_SWATCH_GAP ), y ), ui_col ( UI_COL_TEXT_SECONDARY ), _ ( r->label ) );
    char num[24], size[32];
    snprintf ( num, sizeof ( num ), "%d", r->blocks );
    panel_info_size_text ( r->bytes, size, sizeof ( size ) );
    mono_text ( dl, ImVec2 ( floorf ( o.x + cols->value_x ), y ), ui_col ( UI_COL_TEXT ), num );
    mono_text ( dl, ImVec2 ( floorf ( o.x + cols->third_x ), y ), ui_col ( UI_COL_TEXT_SECONDARY ), size );
    if ( r->help_icon ) {
        const float side = ui_px ( UI_ICON_SIZE );
        help_icon ( ImVec2 ( floorf ( o.x + cols->third_x + mono_w ( size ) + ui_px ( INFO_SWATCH_GAP ) ),
                             floorf ( o.y + ( row_h - side ) * 0.5f ) ), r->tip );
    }
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, row_h ) );
    row_tooltip ( o, ImVec2 ( o.x + w, o.y + row_h ), r->tip );
}


/**
 * @brief Jantarové upozornění na nesouhlasný čítač DINFO (K01).
 *
 * @param d Model s fsmz_dinfo_mismatch.
 */
static void dinfo_warning ( const st_PANEL_INFO_DATA *d )
{
    char text[INFO_TEXT_MAX];
    snprintf ( text, sizeof ( text ),
               _ ( "The DINFO used counter is %d, the bitmap gives %d. Repair in Maintenance fixes it." ),
               d->fsmz_dinfo_used, d->fsmz_bitmap_used );
    card_warning ( text );
}


/**
 * @brief Pododdíl DISK PARAMETER BLOCK: deset řádků pole (mono vedlejší), hodnota (mono hlavní) a výklad (Inter vedlejší).
 *
 * @param rows Řádky DPB.
 * @param n    Počet řádků.
 * @param cols Sloupce karty.
 */
static void dpb_rows ( const st_PANEL_INFO_DPB_ROW *rows, int n, const st_INFO_FS_COLS *cols )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    for ( int i = 0; i < n; i++ ) {
        const ImVec2 o = ImGui::GetCursorScreenPos ();
        const float y = row_text_y ( o.y );
        mono_text ( dl, ImVec2 ( o.x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), rows[i].field );
        mono_text ( dl, ImVec2 ( floorf ( o.x + cols->value_x ), y ), ui_col ( UI_COL_TEXT ), rows[i].value );
        if ( rows[i].meaning[0] ) {
            dl->AddText ( ImVec2 ( floorf ( o.x + cols->third_x ), y ), ui_col ( UI_COL_TEXT_SECONDARY ), rows[i].meaning );
        }
        const float w = floorf ( ImGui::GetContentRegionAvail ().x );
        ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, ui_px ( INFO_ROW_H ) ) );
    }
}


/**
 * @brief Pododdíl LAYOUT: řádky "blocks N-M", u řádku s bublinou ikona circle-help za hodnotou.
 *
 * @param rows Řádky (panel_info_layout_rows()).
 * @param n    Počet řádků.
 * @param cols Sloupce karty.
 */
static void layout_rows ( const st_PANEL_INFO_LAYOUT_ROW *rows, int n, const st_INFO_FS_COLS *cols )
{
    for ( int i = 0; i < n; i++ ) {
        char value[64];
        snprintf ( value, sizeof ( value ), _ ( "blocks %d-%d" ), rows[i].first, rows[i].last );
        const ImRect rr = info_row ( _ ( rows[i].label ), value, cols->value_x );
        if ( rows[i].tip[0] ) {
            const float side = ui_px ( UI_ICON_SIZE );
            help_icon ( ImVec2 ( floorf ( rr.Min.x + cols->value_x + mono_w ( value ) + ui_px ( INFO_SWATCH_GAP ) ),
                                 floorf ( rr.Min.y + ( rr.GetHeight () - side ) * 0.5f ) ), rows[i].tip );
        }
    }
}


/**
 * @brief Pododdíl DIRECTORY SLOTS: dvojice popisek a hodnota po INFO_PAIR_GAP; nevejdou-li se, dvě na řádek.
 *
 * @param pairs Dvojice (panel_info_slot_pairs()).
 * @param n     Počet dvojic.
 */
static void slot_pairs ( const st_PANEL_INFO_SLOT_PAIR *pairs, int n )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const float iw = floorf ( ImGui::GetContentRegionAvail ().x );
    const float inner = ui_px ( INFO_NAME_GAP );
    const float pair_gap = ui_px ( INFO_PAIR_GAP );
    char values[PANEL_INFO_MAX_SLOT_PAIRS][16];
    float pw[PANEL_INFO_MAX_SLOT_PAIRS];
    float total = 0.0f;
    for ( int i = 0; i < n; i++ ) {
        snprintf ( values[i], sizeof ( values[i] ), "%d", pairs[i].value );
        pw[i] = ImGui::CalcTextSize ( _ ( pairs[i].label ) ).x + inner + mono_w ( values[i] );
        total += pw[i] + ( i > 0 ? pair_gap : 0.0f );
    }
    const int per_row = ( total <= iw ) ? n : 2;
    const float row_h = ui_px ( INFO_ROW_H );
    for ( int start = 0; start < n; start += per_row ) {
        const ImVec2 o = ImGui::GetCursorScreenPos ();
        const float y = row_text_y ( o.y );
        float x = o.x;
        for ( int i = start; i < n && i < start + per_row; i++ ) {
            const char *label = _ ( pairs[i].label );
            dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), label );
            const float vx = x + ImGui::CalcTextSize ( label ).x + inner;
            mono_text ( dl, ImVec2 ( floorf ( vx ), y ), ui_col ( UI_COL_TEXT ), values[i] );
            if ( pairs[i].tip ) row_tooltip ( ImVec2 ( x, o.y ), ImVec2 ( x + pw[i], o.y + row_h ), _ ( pairs[i].tip ) );
            x += pw[i] + pair_gap;
        }
        ImGui::Dummy ( ImVec2 ( iw > 1.0f ? iw : 1.0f, row_h ) );
    }
}


/**
 * @brief Karta FILESYSTEM: obsazenost, upozornění DINFO, DPB (CP/M) nebo LAYOUT (FSMZ, MRS), DIRECTORY SLOTS.
 *
 * Nečitelný FS ukáže jen "Not readable.". Sloupce hodnot se počítají ze
 * všech oddílů karty před kreslením (fs_columns()).
 *
 * @param d Model (FSMZ, CP/M nebo MRS).
 * @param w Šířka karty v px.
 */
static void render_fs_card ( const st_PANEL_INFO_DATA *d, float w )
{
    card_begin ( "##info_card_fs", w );
    card_caption ( _ ( "Filesystem" ), true );

    if ( d->fs_unreadable || !d->has_usage ) {
        not_readable_row ();
        card_end ();
        return;
    }

    st_PANEL_INFO_USAGE_ROW usage[PANEL_INFO_MAX_USAGE_ROWS];
    const int nu = panel_info_usage_rows ( d, usage );
    st_PANEL_INFO_DPB_ROW dpb[PANEL_INFO_DPB_ROWS];
    const int ndpb = ( d->fs_type == MZDSK_FS_CPM && d->has_cpm_dpb ) ? panel_info_dpb_rows ( &d->cpm_dpb, dpb ) : 0;
    st_PANEL_INFO_LAYOUT_ROW layout[PANEL_INFO_MAX_LAYOUT_ROWS];
    const int nl = panel_info_layout_rows ( d, layout );
    st_PANEL_INFO_SLOT_PAIR pairs[PANEL_INFO_MAX_SLOT_PAIRS];
    const int np = panel_info_slot_pairs ( d, pairs );
    const st_INFO_FS_COLS cols = fs_columns ( d, usage, nu, dpb, ndpb );
    s_test_cols = cols;

    for ( int i = 0; i < nu; i++ ) usage_row ( &usage[i], &cols );
    if ( d->fs_type == MZDSK_FS_FSMZ && d->fsmz_dinfo_mismatch ) dinfo_warning ( d );

    if ( ndpb > 0 ) {
        card_caption ( _ ( "Disk Parameter Block" ), false );
        dpb_rows ( dpb, ndpb, &cols );
    } else if ( nl > 0 ) {
        card_caption ( _ ( "Layout" ), false );
        layout_rows ( layout, nl, &cols );
    }
    if ( np > 0 ) {
        card_caption ( _ ( "Directory slots" ), false );
        slot_pairs ( pairs, np );
    }
    card_end ();
}


/* ===================================================================
 *  Karty ve sloupcích a vstupní bod
 * =================================================================== */


/**
 * @brief Karty: dva sloupce (vlevo GEOMETRY a BOOTSTRAP, vpravo FILESYSTEM) od PANEL_INFO_TWO_COL_MIN_W, jinak pod sebou.
 *
 * @param d       Model.
 * @param charset Kódování jména bootstrapu.
 * @param busy    true = session má běžící úlohu.
 * @return true = stisknuto "Show in Boot Sector".
 * @post Kurzor je pod nejnižší kartou.
 */
static bool render_cards ( const st_PANEL_INFO_DATA *d, int charset, bool busy )
{
    const float avail = floorf ( ImGui::GetContentRegionAvail ().x );
    const float gap = ui_px ( UI_GROUP_GAP );
    const bool has_fs = ( d->fs_type == MZDSK_FS_FSMZ || d->fs_type == MZDSK_FS_CPM || d->fs_type == MZDSK_FS_MRS );
    bool show_boot = false;

    if ( avail >= ui_px ( (float) PANEL_INFO_TWO_COL_MIN_W ) ) {
        const float col_w = floorf ( ( avail - gap ) * 0.5f );
        const ImVec2 o = ImGui::GetCursorScreenPos ();
        render_geometry_card ( d, col_w );
        if ( d->has_boot_card ) {
            vgap ( UI_GROUP_GAP );
            show_boot = render_boot_card ( d, charset, col_w, busy );
        }
        float bottom = ImGui::GetCursorScreenPos ().y;
        if ( has_fs ) {
            ImGui::SetCursorScreenPos ( ImVec2 ( o.x + col_w + gap, o.y ) );
            render_fs_card ( d, avail - col_w - gap );
            const float rb = ImGui::GetCursorScreenPos ().y;
            if ( rb > bottom ) bottom = rb;
        }
        ImGui::SetCursorScreenPos ( ImVec2 ( o.x, bottom ) );
        ImGui::Dummy ( ImVec2 ( 1.0f, 1.0f ) );
        return show_boot;
    }

    render_geometry_card ( d, avail );
    if ( has_fs ) {
        vgap ( UI_GROUP_GAP );
        render_fs_card ( d, avail );
    }
    if ( d->has_boot_card ) {
        vgap ( UI_GROUP_GAP );
        show_boot = render_boot_card ( d, charset, avail, busy );
    }
    return show_boot;
}


extern "C" en_PANEL_INFO_ACTION panel_info_render ( const st_PANEL_INFO_DATA *data, const st_MZDISK_CONFIG *cfg, bool busy )
{
    if ( !data || !data->is_loaded ) {
        ImGui::TextDisabled ( "%s", _ ( "No disk information available." ) );
        return PANEL_INFO_ACTION_NONE;
    }
    const int charset = cfg ? cfg->boot_name_charset : MZDSK_NAME_CHARSET_EU_UTF8;

    /* posuvná plocha: v úzkém okně (karty pod sebou) se obsah svisle posouvá */
    ImGui::BeginChild ( "##info_scroll", ImVec2 ( 0.0f, 0.0f ), ImGuiChildFlags_None, ImGuiWindowFlags_None );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );

    if ( busy ) {
        (void) ui_notice_bar ( "info_busy",
                               _ ( "Defragmentation in progress. The disk cannot be read or changed until it finishes." ),
                               NULL, NULL );
        vgap ( UI_ROW_GAP );
    }
    render_summary ( data );
    if ( data->has_usage ) {
        st_PANEL_INFO_USAGE_ROW rows[PANEL_INFO_MAX_USAGE_ROWS];
        const int n = panel_info_usage_rows ( data, rows );
        if ( n > 0 ) {
            vgap ( UI_ROW_GAP );
            render_bar ( rows, n );
        }
    }
    vgap ( UI_GROUP_GAP );
    const bool show_boot = render_cards ( data, charset, busy );

    ImGui::PopStyleVar ();
    ImGui::EndChild ();
    return show_boot ? PANEL_INFO_ACTION_SHOW_BOOT : PANEL_INFO_ACTION_NONE;
}


extern "C" void panel_info_render_test_columns ( float *value_x, float *third_x )
{
    if ( value_x ) *value_x = s_test_cols.value_x;
    if ( third_x ) *third_x = s_test_cols.third_x;
}
