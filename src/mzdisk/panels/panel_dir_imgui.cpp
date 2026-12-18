/**
 * @file panel_dir_imgui.cpp
 * @brief Sdílený render vzoru adresáře: klávesy, klik do řádku, sloupec detailu, souhrnný řádek a pruh zaneprázdnění.
 *
 * Viz panel_dir_imgui.h. Vzhled jen z tokenů uikit (`UI_COL_*`, ui_px()),
 * rozměry podle konceptu `d3-dir.spec.md` (sloupec detailu 240 px,
 * odsazení 16 px, souhrnný řádek 24 px, písmo UI_FONT_SMALL).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"

#include <cmath>
#include <cstdio>

extern "C" {
#include "panels/panel_dir.h"
#include "app_frame.h"
#include "i18n.h"
}

#include "panels/panel_dir_imgui.h"
#include "dialogs_imgui.h"
#include "libs/uikit/ui_tokens.h"
#include "libs/uikit/ui_scale.h"
#include "libs/uikit/ui_form.h"
#include "libs/uikit/ui_widgets.h"
#include "libs/uikit/ui_table_tool.h"
#include "libs/uikit/IconsLucide.h"



bool panel_keys_focus_ok ( ImGuiFocusedFlags focus_flags )
{
    /* modál vrstvy dialogů (otevřený nebo čekající ve frontě) a jakýkoli popup */
    if ( mzdisk_dlg_modal_busy () ) return false;
    if ( ImGui::IsPopupOpen ( nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel ) ) return false;
    /* jen okno, které má fokus (dvě okna se stejným FS si klávesy nepřeberou) */
    return ImGui::IsWindowFocused ( focus_flags );
}


bool panel_keys_allowed ( ImGuiFocusedFlags focus_flags )
{
    /* aktivní prvek (pole filtru, combo, hex pole detailu) dostane klávesu sám */
    if ( ImGui::IsAnyItemActive () ) return false;
    if ( ImGui::GetIO ().WantTextInput ) return false;
    return panel_keys_focus_ok ( focus_flags );
}


void panel_keys_claim ( ImGuiID owner_id, const ImGuiKey *keys, int n )
{
    if ( owner_id == 0 || !keys || ImGui::GetIO ().NavVisible ) return;
    for ( int i = 0; i < n; i++ ) ImGui::SetKeyOwner ( keys[i], owner_id );
}


bool panel_keys_claim_nav ( const char *str_id, bool confirm )
{
    const ImGuiID id = ImGui::GetID ( str_id );
    bool resumed = false;
    if ( panel_keys_focus_ok ( ImGuiFocusedFlags_RootAndChildWindows ) ) {
        const int frame = ImGui::GetFrameCount ();
        int *last = ImGui::GetStateStorage ()->GetIntRef ( id, 0 );
        resumed = *last != frame - 1;
        *last = frame;
    }
    if ( !panel_keys_allowed ( ImGuiFocusedFlags_RootAndChildWindows ) ) return false;
    if ( resumed && ImGui::GetIO ().NavVisible ) ImGui::SetNavCursorVisible ( false );
    static const ImGuiKey keys[] = { ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow,
                                     ImGuiKey_PageUp, ImGuiKey_PageDown, ImGuiKey_Home, ImGuiKey_End,
                                     ImGuiKey_Tab, ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Escape };
    const int n_confirm = 4;    /* poslední klávesy pole */
    const int n = (int) ( sizeof ( keys ) / sizeof ( keys[0] ) );
    panel_keys_claim ( id, keys, confirm ? n : n - n_confirm );
    return true;
}


en_PANEL_DIR_KEY panel_dir_imgui_key ( bool busy )
{
    if ( busy ) return PANEL_DIR_KEY_NONE;
    if ( !panel_keys_allowed ( ImGuiFocusedFlags_RootAndChildWindows ) ) return PANEL_DIR_KEY_NONE;
    const ImGuiIO &io = ImGui::GetIO ();

    if ( ImGui::IsKeyPressed ( ImGuiKey_Delete, false ) ) return PANEL_DIR_KEY_DELETE;
    if ( ImGui::IsKeyPressed ( ImGuiKey_F2, false ) ) return PANEL_DIR_KEY_RENAME;
    if ( ImGui::IsKeyPressed ( ImGuiKey_A, false ) && mzdisk_frame_is_shortcut_chord ( io.KeyCtrl, io.KeyAlt ) ) {
        return PANEL_DIR_KEY_SELECT_ALL;
    }
    return PANEL_DIR_KEY_NONE;
}


void panel_dir_imgui_row_click ( st_PANEL_DIR_STATE *st, bool *selected, int row )
{
    const ImGuiIO &io = ImGui::GetIO ();
    en_PANEL_DIR_CLICK kind = PANEL_DIR_CLICK_PLAIN;
    if ( io.KeyShift ) {
        kind = PANEL_DIR_CLICK_SHIFT;
    } else if ( io.KeyCtrl ) {
        kind = PANEL_DIR_CLICK_CTRL;
    }
    panel_dir_click ( st, selected, row, kind );
}


void panel_dir_imgui_scroll_row ( st_PANEL_DIR_STATE *st, int row )
{
    if ( !st->scroll_to_selected || row != st->anchor ) return;
    ImGui::SetScrollHereY ( 0.5f );
    st->scroll_to_selected = false;
}


bool panel_dir_imgui_detail_begin ( const char *id )
{
    const float pad = ui_px ( UI_WINDOW_PAD );
    ImGui::PushStyleColor ( ImGuiCol_ChildBg, ui_col ( UI_COL_CARD ) );
    ImGui::PushStyleColor ( ImGuiCol_Border, ui_col ( UI_COL_BORDER ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( pad, pad ) );
    ImGui::PushStyleVar ( ImGuiStyleVar_ChildBorderSize, ui_border_px () );
    /* sloupec končí nad souhrnným řádkem (tabulka a detail sahají ke stejné hraně) */
    float h = floorf ( ImGui::GetContentRegionAvail ().y - ui_px ( PANEL_DIR_SUMMARY_H ) );
    if ( h < ui_px ( UI_CONTROL_H ) ) h = ui_px ( UI_CONTROL_H );
    const bool visible = ImGui::BeginChild ( id, ImVec2 ( ui_px ( PANEL_DIR_DETAIL_W ), h ),
                                             ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                                             ImGuiWindowFlags_None );
    ImGui::PopStyleVar ( 2 );
    ImGui::PopStyleColor ( 2 );
    return visible;
}


void panel_dir_imgui_detail_end ( void )
{
    ImGui::EndChild ();
}


void panel_dir_imgui_detail_empty ( void )
{
    ImGuiWindow *window = ImGui::GetCurrentWindow ();
    if ( window->SkipItems ) return;
    const char *text = _ ( "No file selected" );
    ImDrawList *dl = window->DrawList;
    const float side = ui_px ( UI_EMPTY_ICON );
    const float gap = ui_px ( UI_ROW_GAP );
    const ImVec2 avail = ImGui::GetContentRegionAvail ();
    const ImVec2 pos = window->DC.CursorPos;

    /* nahoře ve sloupci (koncept d3-states C, D): ikona a pod ní text, obojí od levé hrany */
    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    const ImVec2 ts = ImGui::CalcTextSize ( text, NULL, false );
    float ty = pos.y;
    if ( ui_draw_icon ( dl, ImVec2 ( pos.x, pos.y ), side, ICON_LC_FILE, ui_col ( UI_COL_TEXT_SECONDARY ) ) ) {
        ty = pos.y + side + gap;
    }
    dl->AddText ( ImVec2 ( pos.x, ty ), ui_col ( UI_COL_TEXT_SECONDARY ), text );
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( avail.x > 1.0f ? avail.x : 1.0f, ( ty - pos.y ) + ts.y ) );
}


void panel_dir_imgui_summary ( int selected_count, const char *fs_info )
{
    ImGuiWindow *window = ImGui::GetCurrentWindow ();
    if ( window->SkipItems ) return;
    const float h = ui_px ( PANEL_DIR_SUMMARY_H );
    const float w = floorf ( ImGui::GetContentRegionAvail ().x );
    const ImVec2 pos ( floorf ( window->DC.CursorPos.x ), floorf ( window->DC.CursorPos.y ) );
    ImDrawList *dl = window->DrawList;
    const ImU32 col = ui_col ( UI_COL_TEXT_SECONDARY );

    ImGui::PushFont ( NULL, UI_FONT_SMALL );
    char left[64] = "";
    if ( selected_count > 0 ) {
        snprintf ( left, sizeof ( left ), ngettext ( "%d selected", "%d selected", selected_count ), selected_count );
        const ImVec2 ts = ImGui::CalcTextSize ( left, NULL, false );
        dl->AddText ( ImVec2 ( pos.x, floorf ( pos.y + ( h - ts.y ) * 0.5f ) ), col, left );
    }
    if ( fs_info && *fs_info ) {
        const ImVec2 ts = ImGui::CalcTextSize ( fs_info, NULL, false );
        dl->AddText ( ImVec2 ( floorf ( pos.x + w - ts.x ), floorf ( pos.y + ( h - ts.y ) * 0.5f ) ), col, fs_info );
    }
    ImGui::PopFont ();
    ImGui::Dummy ( ImVec2 ( w > 1.0f ? w : 1.0f, h ) );
}


void panel_dir_imgui_busy_notice ( const char *id )
{
    /* msgid shodné s pruhem panelů, které čtou disk (busy_notice_bar v app_imgui.cpp) */
    (void) ui_notice_bar ( id, _ ( "Defragmentation in progress. The disk cannot be read or changed until it finishes." ),
                           NULL, NULL );
}


bool panel_dir_imgui_hdr_field ( const char *id, st_PANEL_DIR_HDR_EDIT *e, int file_idx, int field, int digits,
                                 bool discard )
{
    if ( !id || !e || field < 0 || field > 2 ) return false;
    (void) ui_hex_field ( id, &e->value[field], digits );
    if ( discard ) {
        /* stisk řádku tabulky nebo přepnutí souboru: pole mohlo při deaktivaci zapsat text psaný
         * u předchozího souboru; hodnota zůstane z disku a nic se nezapíše */
        panel_dir_hdr_revert ( e, field );
        return false;
    }
    if ( !ImGui::IsItemDeactivatedAfterEdit () ) return false;
    return panel_dir_hdr_take ( e, file_idx, field );
}
