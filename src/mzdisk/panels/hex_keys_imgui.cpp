/**
 * @file hex_keys_imgui.cpp
 * @brief Společný vstup hexdumpů (klávesy snímku, vodorovný posuv za kurzorem) - viz hex_keys_imgui.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"

#include <cstring>

#include "panels/hex_keys_imgui.h"
#include "libs/uikit/ui_scale.h"


/** @brief Okraj kolem buňky kurzoru po vodorovném posunutí pohledu (logické px). */
#define HEX_FOLLOW_MARGIN 8.0f


void hex_keys_collect ( st_HEXDUMP_KEYS *k )
{
    ImGuiIO &io = ImGui::GetIO ();
    memset ( k, 0, sizeof ( *k ) );
    k->nibble = -1;

    k->ctrl = io.KeyCtrl;
    k->alt = io.KeyAlt;
    k->left = ImGui::IsKeyPressed ( ImGuiKey_LeftArrow );
    k->right = ImGui::IsKeyPressed ( ImGuiKey_RightArrow );
    k->up = ImGui::IsKeyPressed ( ImGuiKey_UpArrow );
    k->down = ImGui::IsKeyPressed ( ImGuiKey_DownArrow );
    k->home = ImGui::IsKeyPressed ( ImGuiKey_Home );
    k->end = ImGui::IsKeyPressed ( ImGuiKey_End );
    k->tab = ImGui::IsKeyPressed ( ImGuiKey_Tab );
    k->escape = ImGui::IsKeyPressed ( ImGuiKey_Escape );
    k->page_up = ImGui::IsKeyPressed ( ImGuiKey_PageUp );
    k->page_down = ImGui::IsKeyPressed ( ImGuiKey_PageDown );
    k->ctrl_enter = io.KeyCtrl && !io.KeyAlt &&
                    ( ImGui::IsKeyPressed ( ImGuiKey_Enter ) || ImGui::IsKeyPressed ( ImGuiKey_KeypadEnter ) );

    /* hex číslice (včetně numerické klávesnice) */
    static const struct { ImGuiKey key; int nibble; } hex_keys[] = {
        { ImGuiKey_0, 0 }, { ImGuiKey_1, 1 }, { ImGuiKey_2, 2 }, { ImGuiKey_3, 3 },
        { ImGuiKey_4, 4 }, { ImGuiKey_5, 5 }, { ImGuiKey_6, 6 }, { ImGuiKey_7, 7 },
        { ImGuiKey_8, 8 }, { ImGuiKey_9, 9 }, { ImGuiKey_A, 10 }, { ImGuiKey_B, 11 },
        { ImGuiKey_C, 12 }, { ImGuiKey_D, 13 }, { ImGuiKey_E, 14 }, { ImGuiKey_F, 15 },
        { ImGuiKey_Keypad0, 0 }, { ImGuiKey_Keypad1, 1 }, { ImGuiKey_Keypad2, 2 },
        { ImGuiKey_Keypad3, 3 }, { ImGuiKey_Keypad4, 4 }, { ImGuiKey_Keypad5, 5 },
        { ImGuiKey_Keypad6, 6 }, { ImGuiKey_Keypad7, 7 }, { ImGuiKey_Keypad8, 8 },
        { ImGuiKey_Keypad9, 9 },
    };
    for ( int i = 0; i < (int) ( sizeof ( hex_keys ) / sizeof ( hex_keys[0] ) ); i++ ) {
        if ( ImGui::IsKeyPressed ( hex_keys[i].key ) ) {
            k->nibble = hex_keys[i].nibble;
            break; /* jen jedna klávesa za snímek */
        }
    }

    /* napsaný znak pro ASCII sloupec: jen znaková fronta (panel_hexdump_ascii_char()) */
    uint32_t chars[16];
    int n = 0;
    for ( int ci = 0; ci < io.InputQueueCharacters.Size && n < 16; ci++ ) {
        chars[n++] = (uint32_t) io.InputQueueCharacters[ci];
    }
    k->ch = panel_hexdump_ascii_char ( chars, n );
}


void hex_keys_tab_ends_field ( void )
{
    const ImGuiContext &g = *GImGui;
    if ( g.ActiveId == 0 || g.ActiveId != g.InputTextState.ID || !g.ActiveIdWindow ) return;
    if ( g.ActiveIdWindow->RootWindow != ImGui::GetCurrentWindowRead ()->RootWindow ) return;
    if ( ImGui::IsKeyPressed ( ImGuiKey_Tab, false ) ) ImGui::ClearActiveID ();
}


void hex_view_follow_x ( const st_HEX_VIEW_CURSOR *c, const st_PANEL_HEXDUMP_VIEW_FIT *fit, bool force )
{
    const int state = (int) ( ( c->pos << 4 ) | ( c->ascii ? 1u : 0u ) | ( c->low_nibble ? 2u : 0u ) | ( c->edit ? 4u : 0u )
                              | ( fit->hscroll ? 8u : 0u ) );
    ImGuiStorage *st = ImGui::GetStateStorage ();
    const ImGuiID id = ImGui::GetID ( "##hex_cursor" );
    if ( !force && !c->clicked && st->GetInt ( id, -1 ) == state ) return;
    st->SetInt ( id, state );
    /* po kliku se pohled nehne ani k uříznuté buňce: druhý klik na totéž místo by vybral sousední bajt */
    if ( c->clicked || !fit->hscroll ) return;

    const st_PANEL_HEXDUMP_SPAN cell = c->ascii ? c->cell_asc : c->cell_hex;
    const st_PANEL_HEXDUMP_SPAN pair = c->ascii ? c->cell_hex : c->cell_asc;
    const float sx = ImGui::GetScrollX ();
    const float to = panel_hexdump_scroll_x ( sx, fit->view_w, fit->content_w, ui_px ( HEX_FOLLOW_MARGIN ), cell, pair );
    if ( to != sx ) ImGui::SetScrollX ( to );
}
