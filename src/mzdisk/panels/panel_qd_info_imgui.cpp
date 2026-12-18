/**
 * @file panel_qd_info_imgui.cpp
 * @brief ImGui render panelu Info Quick Disku: souhrn a karty IMAGE, FREE SPACE a FINDINGS.
 *
 * Vzhled karet (plocha UI_COL_CARD, okraj UI_COL_BORDER, řádky 24 px,
 * popisky oddílů přes panel_map_draw_caption()) přebírá panel Info disket
 * (panel_info_imgui.cpp). Data a texty počítá panel_qd_info.c; tento soubor
 * jen kreslí. Rozměry v logických px přes ui_px().
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <cmath>
#include <cstdio>

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/IconsLucide.h"

#include "panels/panel_qd_info_imgui.h"
#include "panels/panel_info.h"
#include "panels/panel_map_imgui.h"
#include "i18n.h"


/** @brief Výška řádku karty v logických px (jako panel Info). */
#define QD_INFO_ROW_H 24.0f

/** @brief Zaoblení karty v logických px. */
#define QD_INFO_CARD_ROUNDING 6.0f

/** @brief Mezera za nejdelším popiskem před sloupcem hodnot v logických px. */
#define QD_INFO_LABEL_EXTRA 24.0f

/** @brief Mezera mezi popiskem oddílu a obsahem karty v logických px. */
#define QD_INFO_CAPTION_GAP 8.0f

/** @brief Mezera mezi popiskem oddílu a linkou v logických px. */
#define QD_INFO_CAPTION_LINE_GAP 8.0f

/** @brief Mezera mezi jménem média a formátem v souhrnu v logických px. */
#define QD_INFO_NAME_GAP 8.0f

/** @brief Velikost ikony nálezu v logických px. */
#define QD_INFO_ICON 14.0f

/** @brief Mezera mezi ikonou nálezu a textem v logických px. */
#define QD_INFO_ICON_GAP 8.0f


/**
 * @brief Svislá mezera v logických px.
 * @param logical Výška v logických px.
 */
static void vgap ( float logical )
{
    ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( logical ) ) );
}


/**
 * @brief Svislá poloha textu aktuálního písma vystředěného v řádku výšky QD_INFO_ROW_H.
 * @param row_y Horní hrana řádku (px obrazovky).
 * @return y textu (zaokrouhleno dolů).
 */
static float row_text_y ( float row_y )
{
    return floorf ( row_y + ( ui_px ( QD_INFO_ROW_H ) - ImGui::GetFontSize () ) * 0.5f );
}


/**
 * @brief Otevře kartu: dětské okno šířky @p w s výškou podle obsahu.
 * @param id ID dítěte.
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
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildRounding, ui_px ( QD_INFO_CARD_ROUNDING ) );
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
 * @brief Popisek oddílu karty verzálkami a linka k pravému okraji (jako panel Info).
 * @param text Přeložený popisek.
 * @post Kurzor je pod popiskem a mezerou QD_INFO_CAPTION_GAP.
 */
static void card_caption ( const char *text )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float tw = panel_map_draw_caption ( dl, p, text );
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const float lh = ImGui::GetTextLineHeight ();
    ImGui::PopFont ();
    const float lx = p.x + tw + ui_px ( QD_INFO_CAPTION_LINE_GAP );
    const float ly = floorf ( p.y + lh * 0.5f );
    if ( lx < p.x + w ) {
        dl->AddLine ( ImVec2 ( lx, ly ), ImVec2 ( p.x + w, ly ), ui_col ( UI_COL_BORDER ), ui_border_px () );
    }
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, lh ) );
    vgap ( QD_INFO_CAPTION_GAP );
}


/**
 * @brief Řádek karty: popisek vedlejší barvou a hodnota neproporcionálně na x @p value_x.
 * @param label   Přeložený popisek.
 * @param value   Hodnota.
 * @param value_x Odsazení hodnoty od levé hrany obsahu karty (px).
 * @post Kurzor je pod řádkem.
 */
static void info_row ( const char *label, const char *value, float value_x )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const float y = row_text_y ( o.y );
    dl->AddText ( ImVec2 ( o.x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), label );
    {
        UiMonoFontScope mono;
        dl->AddText ( ImVec2 ( floorf ( o.x + value_x ), y ), ui_col ( UI_COL_TEXT ), value );
    }
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, ui_px ( QD_INFO_ROW_H ) ) );
}


/**
 * @brief Zalomený text vedlejší barvou přes šířku karty.
 * @param text Přeložený text.
 */
static void note_text ( const char *text )
{
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::PushTextWrapPos ( 0.0f );
    ImGui::TextUnformatted ( text );
    ImGui::PopTextWrapPos ();
    ImGui::PopStyleColor ();
}


/**
 * @brief Sloupec hodnot karty: nejdelší přeložený popisek a QD_INFO_LABEL_EXTRA.
 * @param labels Popisky (msgid).
 * @param n      Počet popisků.
 * @return Odsazení sloupce hodnot v px.
 */
static float label_column ( const char *const *labels, int n )
{
    float w = 0.0f;
    for ( int i = 0; i < n; i++ ) {
        const float lw = ImGui::CalcTextSize ( _ ( labels[i] ) ).x;
        if ( lw > w ) w = lw;
    }
    return ceilf ( w + ui_px ( QD_INFO_LABEL_EXTRA ) );
}


/**
 * @brief Řádek souhrnu: "Quick Disk" hlavní barvou a formát vedlejší barvou.
 * @param d Model.
 */
static void render_summary ( const st_PANEL_QD_INFO_DATA *d )
{
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 o = ImGui::GetCursorScreenPos ();
    const float avail = floorf ( ImGui::GetContentRegionAvail ().x );
    const float y = row_text_y ( o.y );
    const char *name = _ ( "Quick Disk" );
    char fmt[PANEL_QD_INFO_VALUE_MAX];
    panel_qd_info_row_value ( d, PANEL_QD_INFO_ROW_FORMAT, fmt, sizeof ( fmt ) );
    dl->AddText ( ImVec2 ( o.x, y ), ui_col ( UI_COL_TEXT ), name );
    const float x = o.x + ImGui::CalcTextSize ( name ).x + ui_px ( QD_INFO_NAME_GAP );
    dl->AddText ( ImVec2 ( x, y ), ui_col ( UI_COL_TEXT_SECONDARY ), fmt );
    ImGui::Dummy ( ImVec2 ( avail > 1.0f ? avail : 1.0f, ui_px ( QD_INFO_ROW_H ) ) );
}


/**
 * @brief Karta IMAGE: všechny řádky en_PANEL_QD_INFO_ROW (formát i v souhrnu).
 * @param d Model.
 * @param w Šířka karty v px.
 */
static void render_image_card ( const st_PANEL_QD_INFO_DATA *d, float w )
{
    card_begin ( "##qd_info_card_image", w );
    card_caption ( _ ( "Image" ) );
    const char *labels[PANEL_QD_INFO_ROW_COUNT];
    for ( int r = 0; r < PANEL_QD_INFO_ROW_COUNT; r++ ) labels[r] = panel_qd_info_row_label ( r );
    const float col = label_column ( labels, PANEL_QD_INFO_ROW_COUNT );
    for ( int r = 0; r < PANEL_QD_INFO_ROW_COUNT; r++ ) {
        char value[PANEL_QD_INFO_VALUE_MAX];
        panel_qd_info_row_value ( d, r, value, sizeof ( value ) );
        info_row ( _ ( labels[r] ), value, col );
    }
    card_end ();
}


/**
 * @brief Karta FREE SPACE: řádky en_PANEL_QD_SPACE_ROW, bez platného místa i věta důvodu.
 * @param d Model.
 * @param w Šířka karty v px.
 */
static void render_space_card ( const st_PANEL_QD_INFO_DATA *d, float w )
{
    card_begin ( "##qd_info_card_space", w );
    card_caption ( _ ( "Free space" ) );
    const char *labels[PANEL_QD_SPACE_ROW_COUNT];
    for ( int r = 0; r < PANEL_QD_SPACE_ROW_COUNT; r++ ) labels[r] = panel_qd_info_space_label ( r );
    const float col = label_column ( labels, PANEL_QD_SPACE_ROW_COUNT );
    for ( int r = 0; r < PANEL_QD_SPACE_ROW_COUNT; r++ ) {
        char value[PANEL_QD_INFO_VALUE_MAX];
        panel_qd_info_space_value ( d, r, value, sizeof ( value ) );
        info_row ( _ ( labels[r] ), value, col );
    }
    const char *reason = panel_qd_info_space_reason ( d );
    if ( reason ) {
        vgap ( UI_ROW_GAP );
        note_text ( _ ( reason ) );
    }
    card_end ();
}


/**
 * @brief Karta FINDINGS: nálezy s ikonou upozornění (UI_COL_AMBER), bez nálezů věta "No findings.".
 * @param d Model.
 * @param w Šířka karty v px.
 */
static void render_findings_card ( const st_PANEL_QD_INFO_DATA *d, float w )
{
    card_begin ( "##qd_info_card_findings", w );
    card_caption ( _ ( "Findings" ) );
    if ( d->n_findings == 0 ) {
        ImDrawList *dl = ImGui::GetWindowDrawList ();
        const ImVec2 o = ImGui::GetCursorScreenPos ();
        const float isz = ui_px ( QD_INFO_ICON );
        const float rh = ui_px ( QD_INFO_ROW_H );
        ui_draw_icon ( dl, ImVec2 ( o.x, floorf ( o.y + ( rh - isz ) * 0.5f ) ), isz, ICON_LC_CIRCLE_CHECK,
                       ui_col ( UI_COL_GREEN ) );
        dl->AddText ( ImVec2 ( o.x + isz + ui_px ( QD_INFO_ICON_GAP ), row_text_y ( o.y ) ),
                      ui_col ( UI_COL_TEXT_SECONDARY ), _ ( "No findings." ) );
        ImGui::Dummy ( ImVec2 ( 1.0f, rh ) );
    }
    for ( int i = 0; i < d->n_findings; i++ ) {
        char text[PANEL_QD_INFO_VALUE_MAX * 2];
        panel_qd_info_finding_text ( d, i, text, sizeof ( text ) );
        ImDrawList *dl = ImGui::GetWindowDrawList ();
        const ImVec2 o = ImGui::GetCursorScreenPos ();
        const float isz = ui_px ( QD_INFO_ICON );
        const float rh = ui_px ( QD_INFO_ROW_H );
        const float tx = isz + ui_px ( QD_INFO_ICON_GAP );
        ui_draw_icon ( dl, ImVec2 ( o.x, floorf ( o.y + ( rh - isz ) * 0.5f ) ), isz, ICON_LC_TRIANGLE_ALERT,
                       ui_col ( UI_COL_AMBER ) );
        /* text zalomený vedle ikony; první řádek svisle v ose ikony */
        const float x0 = ImGui::GetCursorPosX ();
        ImGui::SetCursorPosY ( ImGui::GetCursorPosY () + ( row_text_y ( o.y ) - o.y ) );
        ImGui::SetCursorPosX ( x0 + tx );
        ImGui::PushTextWrapPos ( 0.0f );
        ImGui::TextUnformatted ( text );
        ImGui::PopTextWrapPos ();
        ImGui::SetCursorPosX ( x0 );
        vgap ( 4.0f );
    }
    card_end ();
}


extern "C" void panel_qd_info_render ( const st_PANEL_QD_INFO_DATA *d )
{
    if ( !d || !d->is_loaded ) {
        ImGui::TextDisabled ( "%s", _ ( "No disk information available." ) );
        return;
    }

    ImGui::BeginChild ( "##qd_info_scroll", ImVec2 ( 0.0f, 0.0f ), ImGuiChildFlags_None, ImGuiWindowFlags_None );
    ImGui::PushStyleVar ( ImGuiStyleVar_ItemSpacing, ImVec2 ( ui_px ( UI_ROW_GAP ), 0.0f ) );

    render_summary ( d );
    vgap ( UI_GROUP_GAP );

    const float avail = floorf ( ImGui::GetContentRegionAvail ().x );
    const float gap = ui_px ( UI_GROUP_GAP );
    if ( avail >= ui_px ( PANEL_INFO_TWO_COL_MIN_W ) ) {
        const float cw = floorf ( ( avail - gap ) * 0.5f );
        ImGui::BeginGroup ();
        render_image_card ( d, cw );
        vgap ( UI_GROUP_GAP );
        render_space_card ( d, cw );
        ImGui::EndGroup ();
        ImGui::SameLine ( 0.0f, gap );
        ImGui::BeginGroup ();
        render_findings_card ( d, avail - cw - gap );
        ImGui::EndGroup ();
    } else {
        render_image_card ( d, avail );
        vgap ( UI_GROUP_GAP );
        render_space_card ( d, avail );
        vgap ( UI_GROUP_GAP );
        render_findings_card ( d, avail );
    }

    ImGui::PopStyleVar ();
    ImGui::EndChild ();
}

