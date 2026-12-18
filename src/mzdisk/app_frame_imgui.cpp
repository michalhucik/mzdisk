/**
 * @file app_frame_imgui.cpp
 * @brief Render levého navigačního sloupce s kartou disku (viz app_frame_imgui.h).
 *
 * Sloupec staví na levém panelu uikit (ui_group_panel_begin(),
 * ui_group_panel_caption(), ui_group_panel_end()); řádek položky s ikonou
 * a karta disku v uikit nejsou, kreslí se zde z tokenů ui_tokens.h
 * a rozměrů ui_table_tool.h. Vzhled řádku (vybraný: UI_COL_SELECTED
 * s akcentním pruhem vlevo, najetí: UI_COL_RAISED, fokus klávesnice:
 * rámeček navigace ImGui) vychází z ui_group_panel_row() s odchylkami
 * podle zadání D1: akcentní pruh má šířku 3 px (NAV_ACCENT_BAR_W)
 * a nevybraný řádek má text i ikonu vedlejší barvou.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <cmath>
#include <cstdio>

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/uikit/ui_fonts.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_widgets.h"

extern "C" {
#include "app_frame.h"
#include "config.h"
#include "disk_session.h"
#include "i18n.h"
}

#include "app_frame_imgui.h"


/** @brief Vnitřní okraj navigačního sloupce (kolem karty a řádků) v logických px. */
#define NAV_PAD 8.0f

/** @brief Svislá mezera pod kartou disku a mezi skupinami v logických px. */
#define NAV_GROUP_SPACING UI_ROW_GAP

/** @brief Šířka akcentního pruhu vybrané položky v logických px. */
#define NAV_ACCENT_BAR_W 3.0f

/** @brief Strana čtverce ikony položky v logických px. */
#define NAV_ICON_SIZE 16.0f

/** @brief Mezera mezi ikonou a popiskem položky v logických px. */
#define NAV_ICON_GAP UI_ROW_GAP

/** @brief Průměr tečky neuložených změn za jménem souboru v logických px. */
#define NAV_DIRTY_DOT 6.0f

/** @brief Mezera mezi jménem souboru a tečkou neuložených změn v logických px. */
#define NAV_DIRTY_GAP 6.0f

/** @brief Svislá mezera mezi řádky karty disku v logických px. */
#define NAV_CARD_ROW_GAP 4.0f

/** @brief Svislý vnitřní okraj čipu typu FS v logických px. */
#define NAV_CHIP_PAD_Y 2.0f

/** @brief Zaoblení čipu typu FS v logických px. */
#define NAV_CHIP_RADIUS 4.0f

/** @brief Velikost bufferu pro popisek skupiny převedený na verzálky. */
#define NAV_UPPER_MAX 128

/**
 * @brief Velikost písma popisku položky navigace a textu "No filesystem recognized" (ImGui px).
 *
 * UI_FONT_BASE (16 px ImGui = 13,2 px em Inter) místo UI_GROUP_NAME_FONT (13 px ImGui
 * = 10,7 px em) - ruling V1 posudku výsledku D1 (Michal 2026-12-10, DECISIONS.md).
 * Stejnou velikostí se popisky měří pro šířku sloupce (nav_width_logical()).
 */
#define NAV_LABEL_FONT UI_FONT_BASE


/**
 * @brief Položka navigace s vynuceným vzhledem najetí (en_MZDISK_TAB), -1 = žádná.
 *
 * Nastavuje jen mzdisk_frame_set_shot_hover_tab() z režimu snímků.
 */
static int s_shot_hover_tab = -1;


void mzdisk_frame_set_shot_hover_tab ( int tab )
{
    s_shot_hover_tab = tab;
}


/**
 * @brief Šířka navigačního sloupce v logických px pro aktuální jazyk.
 *
 * Měří popisky obou médií (DSK a Quick Disk: "Track", skupina "Files"),
 * aby se šířka sloupce při záměně média neměnila.
 * Popisky položek se měří písmem NAV_LABEL_FONT, popisky skupin verzálkami
 * písmem UI_FONT_SMALL (stejně, jak se kreslí); šířky se převedou na logické px
 * dělením měřítkem UI.
 *
 * @return Výsledek mzdisk_frame_nav_width() nad změřenými popisky.
 * @pre Uvnitř snímku ImGui.
 */
static float nav_width_logical ( void )
{
    const st_MZDISK_NAV_ITEM *items = NULL;
    const int n_items = mzdisk_frame_nav_items ( &items );
    float widths[MZDISK_TAB_COUNT + 2 * MZDISK_NAV_GROUP_COUNT + 1];
    int count = 0;
    const float scale = ui_scale_get ();
    const float inv = ( scale > 0.0f ) ? 1.0f / scale : 1.0f;

    ImGui::PushFont ( NULL, NAV_LABEL_FONT );
    for ( int i = 0; i < n_items && count < MZDISK_TAB_COUNT; i++ ) {
        widths[count++] = ImGui::CalcTextSize ( _ ( items[i].label ) ).x * inv;
    }
    widths[count++] = ImGui::CalcTextSize ( _ ( mzdisk_frame_nav_label ( MZDISK_TAB_BLOCK_MAP, MZDISK_MEDIA_QD ) ) ).x
                      * inv;
    ImGui::PopFont ();

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    for ( int g = 0; g < MZDISK_NAV_GROUP_COUNT; g++ ) {
        char upper[NAV_UPPER_MAX];
        ui_text_upper ( upper, (int) sizeof ( upper ), _ ( mzdisk_frame_group_label ( g ) ) );
        widths[count++] = ImGui::CalcTextSize ( upper ).x * inv;
        ui_text_upper ( upper, (int) sizeof ( upper ), _ ( mzdisk_frame_group_label_media ( g, MZDISK_MEDIA_QD ) ) );
        widths[count++] = ImGui::CalcTextSize ( upper ).x * inv;
    }
    ImGui::PopFont ();

    return mzdisk_frame_nav_width ( widths, count );
}


float mzdisk_frame_nav_width_px ( void )
{
    return ui_px ( nav_width_logical () );
}


/**
 * @brief Vykreslí kartu disku v horní části navigace.
 *
 * Karta je vnořené okno s okrajem UI_COL_BORDER, zaoblením UI_RADIUS_CARD,
 * výplní okna (UI_COL_PANEL) a vnitřním okrajem NAV_PAD. Řádek 1: jméno
 * souboru neproporcionálním písmem, zkrácené uprostřed (ui_path_text())
 * na šířku karty bez místa pro tečku; tečka UI_COL_AMBER jen při
 * s->is_dirty. Řádek 2: čip s typem FS (mzdisk_session_fs_type_str_detail()
 * přeložený `_()`: "Boot only" a "Unknown" jsou msgid, jména FS projdou beze změny;
 * plocha UI_COL_RAISED, UI_FONT_SMALL, vedlejší barva) a velikost
 * "%u KB" z info_data.total_size_bytes zaokrouhlená mzdisk_frame_size_kb()
 * (stejně jako panel Info a souhrn okna Create New Disk, K19).
 * Quick Disk: čip "Quick Disk QDF" nebo "Quick Disk MZQ" a velikost souboru
 * obrazu (qd_info.file_size) stejným převodem na KB.
 *
 * @param s       Session s načteným médiem (DSK nebo Quick Disk).
 * @param width   Šířka karty v px.
 * @pre Uvnitř otevřeného ui_group_panel_begin() (ItemSpacing 0).
 * @post Kurzor je pod kartou.
 */
static void render_disk_card ( const st_MZDISK_SESSION *s, float width )
{
    const float pad = ui_px ( NAV_PAD );

    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( pad, pad ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildRounding, ui_px ( UI_RADIUS_CARD ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildBorderSize, ui_border_px () );
    ImGui::PushStyleColor ( ImGuiCol_ChildBg, ui_col ( UI_COL_PANEL ) );
    ImGui::PushStyleColor ( ImGuiCol_Border, ui_col ( UI_COL_BORDER ) );

    if ( ImGui::BeginChild ( "##nav_card", ImVec2 ( width, 0.0f ),
                             ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY
                             | ImGuiChildFlags_AlwaysUseWindowPadding,
                             ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse ) ) {
        ImDrawList *dl = ImGui::GetWindowDrawList ();
        const float inner_w = ImGui::GetContentRegionAvail ().x;
        const float dot = ui_px ( NAV_DIRTY_DOT );
        const float dot_gap = ui_px ( NAV_DIRTY_GAP );

        /* řádek 1: jméno souboru, místo pro tečku je rezervované vždy,
         * aby se zkrácení jména neměnilo s příznakem neuložených změn */
        const char *name = mzdisk_frame_split_path ( s->filepath, NULL, 0 );
        ui_path_text ( name, inner_w - dot - dot_gap );
        if ( s->is_dirty ) {
            const ImVec2 r_min = ImGui::GetItemRectMin ();
            const ImVec2 r_max = ImGui::GetItemRectMax ();
            dl->AddCircleFilled ( ImVec2 ( r_max.x + dot_gap + dot * 0.5f, ( r_min.y + r_max.y ) * 0.5f ),
                                  dot * 0.5f, ui_col ( UI_COL_AMBER ) );
        }

        ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( NAV_CARD_ROW_GAP ) ) );

        /* řádek 2: čip typu FS a velikost disku */
        char size_text[48];
        char qd_text[64];
        const char *fs_text;
        if ( s->media == MZDISK_MEDIA_QD ) {
            snprintf ( size_text, sizeof ( size_text ), "%u %s",
                       (unsigned) mzdisk_frame_size_kb ( s->qd_info.file_size ), _ ( "KB" ) );
            snprintf ( qd_text, sizeof ( qd_text ), "%s %s", _ ( "Quick Disk" ), mzdisk_session_qd_format_str ( s ) );
            fs_text = qd_text;
        } else {
            snprintf ( size_text, sizeof ( size_text ), "%u %s",
                       (unsigned) mzdisk_frame_size_kb ( s->info_data.total_size_bytes ), _ ( "KB" ) );
            fs_text = _ ( mzdisk_session_fs_type_str_detail ( &s->detect_result ) );
        }

        ImGui::PushFont ( NULL, UI_FONT_SMALL );
        const ImVec2 fs_ts = ImGui::CalcTextSize ( fs_text );
        const ImVec2 sz_ts = ImGui::CalcTextSize ( size_text );
        const float chip_pad_x = ui_px ( UI_CHIP_PAD_X );
        const float chip_pad_y = ui_px ( NAV_CHIP_PAD_Y );
        const float chip_w = fs_ts.x + 2.0f * chip_pad_x;
        const float chip_h = fs_ts.y + 2.0f * chip_pad_y;
        const ImVec2 p = ImGui::GetCursorScreenPos ();
        const ImU32 col_sec = ui_col ( UI_COL_TEXT_SECONDARY );

        dl->AddRectFilled ( p, ImVec2 ( p.x + chip_w, p.y + chip_h ), ui_col ( UI_COL_RAISED ),
                            ui_px ( NAV_CHIP_RADIUS ) );
        dl->AddText ( ImVec2 ( p.x + chip_pad_x, p.y + chip_pad_y ), col_sec, fs_text );
        const float size_x = p.x + chip_w + ui_px ( UI_ROW_GAP );
        dl->AddText ( ImVec2 ( size_x, p.y + chip_pad_y ), col_sec, size_text );
        ImGui::PopFont ();

        ImGui::Dummy ( ImVec2 ( size_x + sz_ts.x - p.x, chip_h ) );
    }
    ImGui::EndChild ();

    ImGui::PopStyleColor ( 2 );
    ImGui::PopStyleVar ( 3 );
}


/**
 * @brief Řádek položky navigace: ikona a popisek, stavy normální, najetí a vybraný.
 *
 * Výška UI_GROUP_ROW_H; ikona NAV_ICON_SIZE z písma ikon odsazená
 * UI_GROUP_PAD_X a popisek písmem NAV_LABEL_FONT jsou svisle vystředěné
 * v řádku. Vybraný řádek má
 * plochu UI_COL_SELECTED, akcentní pruh UI_COL_ACCENT šířky NAV_ACCENT_BAR_W
 * vlevo a hlavní barvu textu; nevybraný při najetí plochu UI_COL_RAISED;
 * nevybraný text i ikona mají vedlejší barvu. Řádek s fokusem klávesnice
 * dostane rámeček navigace (ImGui::RenderNavCursor()). Popisek se nezkracuje.
 *
 * @param id       ImGui ID řádku (jedinečné v okně).
 * @param icon     UTF-8 kód ikony (ICON_LC_*); bez písma ikon se ikona vynechá.
 * @param label    Přeložený popisek.
 * @param width    Šířka řádku v px.
 * @param selected true = řádek je vybraný.
 * @param force_hover true = kreslit jako při najetí i bez myši (režim snímků,
 *                    viz mzdisk_frame_set_shot_hover_tab()).
 * @return true = uživatel na řádek klikl.
 * @pre Uvnitř okna.
 * @post Kurzor je pod řádkem; poslední položkou ImGui je řádek.
 */
static bool nav_row ( const char *id, const char *icon, const char *label, float width, bool selected,
                      bool force_hover )
{
    const float row_h = ui_px ( UI_GROUP_ROW_H );
    const ImVec2 p = ImGui::GetCursorScreenPos ();
    const bool clicked = ImGui::InvisibleButton ( id, ImVec2 ( width, row_h ) );
    const bool hovered = ImGui::IsItemHovered () || force_hover;
    ImDrawList *dl = ImGui::GetWindowDrawList ();
    const ImVec2 q ( p.x + width, p.y + row_h );

    if ( selected ) {
        dl->AddRectFilled ( p, q, ui_col ( UI_COL_SELECTED ) );
        dl->AddRectFilled ( p, ImVec2 ( p.x + ui_px ( NAV_ACCENT_BAR_W ), q.y ), ui_col ( UI_COL_ACCENT ) );
    } else if ( hovered ) {
        dl->AddRectFilled ( p, q, ui_col ( UI_COL_RAISED ) );
    }

    const ImU32 col = ui_col ( selected ? UI_COL_TEXT : UI_COL_TEXT_SECONDARY );
    const float icon_sz = ui_px ( NAV_ICON_SIZE );
    const float icon_x = p.x + ui_px ( UI_GROUP_PAD_X );
    ui_draw_icon ( dl, ImVec2 ( icon_x, floorf ( p.y + ( row_h - icon_sz ) * 0.5f ) ), icon_sz, icon, col );

    ImGui::PushFont ( NULL, NAV_LABEL_FONT );
    const float text_y = floorf ( p.y + ( row_h - ImGui::GetFontSize () ) * 0.5f );
    dl->AddText ( ImVec2 ( icon_x + icon_sz + ui_px ( NAV_ICON_GAP ), text_y ), col, label );
    ImGui::PopFont ();

    /* fokus klávesnice (jako ui_group_panel_row()); kreslí se jen u řádku s fokusem navigace */
    ImGui::RenderNavCursor ( ImRect ( p, q ), ImGui::GetItemID () );

    return clicked;
}


/**
 * @brief Text "No filesystem recognized" místo položek skupiny Filesystem.
 *
 * Písmo NAV_LABEL_FONT, vedlejší barva, odsazení jako ikona položky
 * (UI_GROUP_PAD_X), svisle vystředěný v řádku výšky UI_GROUP_ROW_H.
 * Text širší než řádek se zalomí (do šířky sloupce se nezapočítává).
 *
 * @param width Šířka řádku v px.
 * @pre Uvnitř okna.
 * @post Kurzor je pod textem.
 */
static void nav_no_fs_row ( float width )
{
    const float row_h = ui_px ( UI_GROUP_ROW_H );
    const float pad_x = ui_px ( UI_GROUP_PAD_X );
    const float x0 = ImGui::GetCursorPosX ();

    ImGui::PushFont ( NULL, NAV_LABEL_FONT );
    const float top = floorf ( ( row_h - ImGui::GetFontSize () ) * 0.5f );
    ImGui::Dummy ( ImVec2 ( 0.0f, top ) );
    ImGui::SetCursorPosX ( x0 + pad_x );
    ImGui::PushTextWrapPos ( x0 + width - pad_x );
    ImGui::PushStyleColor ( ImGuiCol_Text, ui_col ( UI_COL_TEXT_SECONDARY ) );
    ImGui::TextUnformatted ( _ ( "No filesystem recognized" ) );
    ImGui::PopStyleColor ();
    ImGui::PopTextWrapPos ();
    ImGui::Dummy ( ImVec2 ( 0.0f, top ) );
    ImGui::PopFont ();
    ImGui::SetCursorPosX ( x0 );
}


int mzdisk_frame_render_nav ( st_MZDISK_SESSION *s )
{
    if ( !s ) return -1;

    const bool fs_panels = mzdisk_session_has_fs_panels ( s );
    const en_MZDISK_MEDIA media = s->media;
    const int active = mzdisk_frame_resolve_tab_media ( s->active_tab, media, fs_panels );
    const st_MZDISK_NAV_ITEM *items = NULL;
    const int n_items = mzdisk_frame_nav_items ( &items );
    int clicked = -1;

    /* plocha sloupce UI_COL_CARD; ChildBg se čte jen při otevření okna */
    ImGui::PushStyleColor ( ImGuiCol_ChildBg, ui_col ( UI_COL_CARD ) );
    const bool open = ui_group_panel_begin ( "##nav", nav_width_logical () );
    ImGui::PopStyleColor ();

    if ( open ) {
        const float pad = ui_px ( NAV_PAD );
        ImGui::Indent ( pad );
        ImGui::Dummy ( ImVec2 ( 0.0f, pad ) );

        /* šířka obsahu: bez pravého okraje a dělicí linky */
        const float inner_w = ImGui::GetContentRegionAvail ().x - pad - ui_border_px ();

        render_disk_card ( s, inner_w );

        for ( int g = 0; g < MZDISK_NAV_GROUP_COUNT; g++ ) {
            ImGui::Dummy ( ImVec2 ( 0.0f, ui_px ( NAV_GROUP_SPACING ) ) );
            ui_group_panel_caption ( _ ( mzdisk_frame_group_label_media ( g, media ) ) );

            if ( g == MZDISK_NAV_GROUP_FS && !fs_panels && media != MZDISK_MEDIA_QD ) {
                nav_no_fs_row ( inner_w );
                continue;
            }
            for ( int i = 0; i < n_items; i++ ) {
                if ( items[i].group != g ) continue;
                /* Quick Disk: položky bez panelu QD (Geometry, Boot Sector) se nekreslí */
                if ( media == MZDISK_MEDIA_QD && !mzdisk_frame_tab_available_media ( items[i].tab, media, fs_panels ) ) {
                    continue;
                }
                char id[32];
                snprintf ( id, sizeof ( id ), "##nav_item%d", items[i].tab );
                if ( nav_row ( id, mzdisk_frame_nav_icon ( items[i].tab, media ),
                               _ ( mzdisk_frame_nav_label ( items[i].tab, media ) ), inner_w,
                               items[i].tab == active, items[i].tab == s_shot_hover_tab )
                     && mzdisk_frame_tab_available_media ( items[i].tab, media, fs_panels ) ) {
                    clicked = items[i].tab;
                }
            }
        }

        ImGui::Unindent ( pad );
    }
    ui_group_panel_end ();

    return clicked;
}
