/**
 * @file test_panel_qd_hex_imgui.cpp
 * @brief Headless testy render vrstvy Hexdumpu Quick Disku (panel_qd_hex_render()): hledání, editace a dotaz na neuloženou kopii.
 *
 * Ověřuje, co model sám nepokryje: Ctrl+F dá fokus poli hledání a F3
 * posune kurzor na další nález i s aktivním polem; v editaci nespouští
 * znakové klávesy zkratky a Ctrl+F nic nezapíše; Esc se změnou otevře dotaz,
 * jehož Cancel editaci nechá; Save copy otevře
 * souborový dialog a jeho zrušení čekající akci zruší; lišta a řádek hledání
 * se v žádném jazyce nekreslí mimo panel ani v úzkém okně; v úzkém okně
 * vodorovný posuv dojede na poslední znak a jde za kurzorem, ale klik jím
 * nehne; stránka PgUp a PgDn má jen celé viditelné řádky; inspektor se ukáže,
 * jen když se vedle něj vejdou celé řádky.
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_panel_qd_imgui.cpp); dokument je v paměti (gui/fx_qd.h).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "test_framework.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/imgui/imgui_internal.h"
#include "mzdisk/libs/igfd/ImGuiFileDialog.h"
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/ui_scale.h"

extern "C" {
#include "app.h"
#include "config.h"
#include "dialogs.h"
#include "disk_session.h"
#include "libs/generic_driver/memory_driver.h"
#include "gui/fx_qd.h"
}

#include "dialogs_imgui.h"
#include "panels/panel_qd_hex_imgui.h"
#include "gui/test_lang.h"

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/**
 * @brief Náhrada buňky jména z panel_fsmz_imgui.cpp (volá ji jen Block Map, tady se nekreslí).
 * @param mz_name Nepoužito.
 * @param charset Nepoužito.
 */
extern "C" void panel_fsmz_name_cell_raw ( const char *mz_name, int charset )
{
    (void) mz_name;
    (void) charset;
}


/** @brief Dokument testu. */
static st_MZDSK_QD_DOC s_doc;

/** @brief Session předaná renderu (jen id a cesta). */
static st_MZDISK_SESSION s_sess;

/** @brief Konfigurace předaná renderu (výchozí hodnoty, testy ji neukládají). */
static st_MZDISK_CONFIG s_cfg;

/** @brief Chybový modál session předaný renderu. */
static st_MZDISK_ERROR_DIALOG s_err;

/** @brief Model panelu. */
static st_PANEL_QD_HEX_DATA s_hex;

/** @brief Šířka okna panelu ve snímku (1047 = okno 1280 x 800, 543 = okno široké 760). */
static float s_width = 1047.0f;

/** @brief Výška okna panelu ve snímku. */
static float s_height = 682.0f;

/** @brief Poloha myši ve snímku (výchozí mimo panel). */
static ImVec2 s_mouse ( 5.0f, 5.0f );

/** @brief Stisk levého tlačítka v příštím snímku; snímek ho uvolní a shodí. */
static bool s_click = false;

/** @brief Kolečko myši v příštím snímku (kladné = nahoru, se Shiftem doleva); snímek ho shodí. */
static float s_wheel = 0.0f;


/**
 * @brief Headless kontext ImGui, dokument se třemi soubory v QDF a model; úklid i při selhání assertu.
 */
struct st_TEST_CTX {
    ImGuiContext *ctx;  /**< Kontext ImGui. */
    bool ok;            /**< Dokument a model jsou připravené. */

    st_TEST_CTX () : ctx ( ImGui::CreateContext () ), ok ( false )
    {
        s_width = 1047.0f;
        s_height = 682.0f;
        s_mouse = ImVec2 ( 5.0f, 5.0f );
        ImGuiIO &io = ImGui::GetIO ();
        io.DisplaySize = ImVec2 ( 1280.0f, 800.0f );
        io.IniFilename = NULL;
        io.ConfigMacOSXBehaviors = false;    /* na macOS by ImGui prohodila Ctrl a Cmd */
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        (void) ui_fonts_load ( io.Fonts, MZDISK_TEST_UI_RES_DIR );
        ui_scale_set_monitor ( 1.0f );
        ui_scale_set_user_percent ( 100 );
        ui_scale_apply_to_imgui ();
        unsigned char *pixels = NULL;
        int w = 0, h = 0;
        io.Fonts->GetTexDataAsRGBA32 ( &pixels, &w, &h );

        memset ( &s_err, 0, sizeof ( s_err ) );
        memset ( &s_doc, 0, sizeof ( s_doc ) );
        memset ( &s_hex, 0, sizeof ( s_hex ) );
        memset ( &s_sess, 0, sizeof ( s_sess ) );
        panel_qd_hex_reset ( &s_hex );
        s_sess.id = 1;
        snprintf ( s_sess.filepath, sizeof ( s_sess.filepath ), "%s", "C:/disks/game.qdf" );
        mzdisk_config_init ( &s_cfg );
        ok = fx_qd_make_doc ( &s_doc, true, 3 );
        if ( ok ) (void) panel_qd_hex_load ( &s_hex, &s_doc );
    }

    ~st_TEST_CTX ()
    {
        ImGuiFileDialog::Instance ()->Close ();
        panel_qd_hex_reset ( &s_hex );
        mzdsk_qd_doc_free ( &s_doc );
        ImGui::DestroyContext ( ctx );
    }

    st_TEST_CTX ( const st_TEST_CTX & ) = delete;
    st_TEST_CTX &operator= ( const st_TEST_CTX & ) = delete;
};


/**
 * @brief Jeden snímek panelu s případným stiskem klávesy a napsaným znakem.
 * @param key Klávesa stisknutá v tomto snímku (ImGuiKey_None = žádná).
 * @param mod Modifikátor držený s klávesou (ImGuiMod_None = žádný).
 * @param ch  Znak ve znakové frontě; 0 = žádný.
 * @return Výsledek panel_qd_hex_render().
 */
static st_PANEL_QD_HEX_FRAME hex_frame ( ImGuiKey key, ImGuiKey mod = ImGuiKey_None, unsigned ch = 0 )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    io.AddMousePosEvent ( s_mouse.x, s_mouse.y );
    if ( s_click ) io.AddMouseButtonEvent ( ImGuiMouseButton_Left, true );
    if ( s_wheel != 0.0f ) io.AddMouseWheelEvent ( 0.0f, s_wheel );
    if ( mod != ImGuiKey_None ) io.AddKeyEvent ( mod, true );
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, true );
    if ( ch ) io.AddInputCharacter ( ch );
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 50.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( s_width, s_height ) );
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
    const st_PANEL_QD_HEX_FRAME fr = panel_qd_hex_render ( &s_hex, &s_doc, false, NULL, &s_sess, &s_cfg, &s_err );
    ImGui::End ();
    ImGui::Render ();
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, false );
    if ( mod != ImGuiKey_None ) io.AddKeyEvent ( mod, false );
    if ( s_click ) io.AddMouseButtonEvent ( ImGuiMouseButton_Left, false );
    s_click = false;
    s_wheel = 0.0f;
    return fr;
}


/** @brief Několik snímků bez vstupu (otevření modálu, uvolnění kláves). */
static void settle ( void )
{
    for ( int i = 0; i < 3; i++ ) (void) hex_frame ( ImGuiKey_None );
}


/** @brief Offset prvního výskytu dvou bajtů ve snímku obrazu od daného místa; UINT32_MAX = není. */
static uint32_t find2 ( uint32_t from, uint8_t a, uint8_t b )
{
    for ( uint32_t i = from; i + 1 < s_doc.img.size; i++ ) {
        if ( s_doc.img.data[i] == a && s_doc.img.data[i + 1] == b ) return i;
    }
    return UINT32_MAX;
}


/**
 * @brief Zda je vidět okno, jehož titulek (text před "##") je daný.
 * @param title Titulek.
 * @return true = okno se v posledním snímku kreslilo.
 */
static bool window_titled ( const char *title )
{
    const size_t n = strlen ( title );
    for ( int i = 0; i < GImGui->Windows.Size; i++ ) {
        const ImGuiWindow *w = GImGui->Windows[i];
        if ( w->WasActive && strncmp ( w->Name, title, n ) == 0 && w->Name[n] == '#' ) return true;
    }
    return false;
}


/** @brief Ctrl+F dá fokus poli, F3 a Shift+F3 posouvají kurzor po nálezech i z pole, Esc řádek zavře a vzor nechá. */
static int test_qd_hex_keys_search ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    settle ();
    TEST_ASSERT ( !s_hex.find_open && !ImGui::IsAnyItemActive (), "closed at start" );
    (void) hex_frame ( ImGuiKey_F, ImGuiMod_Ctrl );
    settle ();
    TEST_ASSERT ( s_hex.find_open, "row opened" );
    TEST_ASSERT ( ImGui::GetIO ().WantTextInput && ImGui::IsAnyItemActive (), "the field has the focus" );

    /* jména souborů v obrazu: "FILE" */
    const char *typed = "\"FI\"";
    for ( const char *p = typed; *p; p++ ) (void) hex_frame ( ImGuiKey_None, ImGuiKey_None, (unsigned) *p );
    settle ();
    TEST_ASSERT_EQ_STR ( s_hex.find_buf, typed );
    const uint32_t h0 = find2 ( 0, 'F', 'I' );
    const uint32_t h1 = find2 ( h0 + 1, 'F', 'I' );
    TEST_ASSERT ( h0 != UINT32_MAX && h1 != UINT32_MAX, "two names" );

    (void) hex_frame ( ImGuiKey_F3 );
    settle ();
    TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, (int) h0 );
    (void) hex_frame ( ImGuiKey_Enter );
    settle ();
    TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, (int) h1 );
    TEST_ASSERT ( ImGui::IsAnyItemActive (), "Enter keeps the field active" );
    (void) hex_frame ( ImGuiKey_F3, ImGuiMod_Shift );
    settle ();
    TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, (int) h0 );

    (void) hex_frame ( ImGuiKey_Escape );
    settle ();
    TEST_ASSERT ( !s_hex.find_open && !ImGui::IsAnyItemActive (), "Esc closes the row" );
    TEST_ASSERT_EQ_STR ( s_hex.find_buf, typed );
    (void) hex_frame ( ImGuiKey_F3 );
    settle ();
    TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, (int) h1 );
    TEST_ASSERT ( !s_hex.find_open, "a hit does not open the row" );
    return 0;
}


/** @brief Klávesy editace: číslice píšou, Ctrl+F jen otevře hledání, Enter nestiskne tlačítko, sloupec znaků chce textový vstup. */
static int test_qd_hex_edit_keys_render ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    settle ();
    TEST_ASSERT ( panel_qd_hex_edit_begin ( &s_hex, &s_doc ), "edit" );
    panel_qd_hex_set_cursor ( &s_hex, 64 );
    s_hex.edit_data[64] = s_hex.edit_orig[64] = 0x00;
    settle ();

    ImGui::SetNavCursorVisible ( true );
    st_PANEL_QD_HEX_FRAME fr = hex_frame ( ImGuiKey_F );
    TEST_ASSERT ( !fr.wants_text_input, "hex column" );
    settle ();
    (void) hex_frame ( ImGuiKey_3 );
    settle ();
    TEST_ASSERT_EQ_INT ( s_hex.edit_data[64], 0xF3 );
    TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, 65 );
    (void) hex_frame ( ImGuiKey_Enter );
    settle ();
    TEST_ASSERT ( s_hex.edit_mode && !s_hex.find_open && !s_hex.export_open, "Enter presses no button" );

    (void) hex_frame ( ImGuiKey_F, ImGuiMod_Ctrl );
    settle ();
    TEST_ASSERT ( s_hex.find_open && s_hex.edit_changed == 1, "Ctrl+F writes nothing" );
    (void) hex_frame ( ImGuiKey_Escape );
    settle ();
    TEST_ASSERT ( s_hex.edit_mode && s_hex.pending == PANEL_QD_HEX_PENDING_NONE, "Esc in the field only closes the row" );

    (void) hex_frame ( ImGuiKey_Tab );
    fr = hex_frame ( ImGuiKey_None );
    TEST_ASSERT ( fr.wants_text_input, "character column" );
    (void) hex_frame ( ImGuiKey_A, ImGuiKey_None, 'A' );
    settle ();
    TEST_ASSERT_EQ_INT ( s_hex.edit_data[65], 'A' );
    TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, 66 );
    return 0;
}


/** @brief Dotaz na neuloženou kopii: Cancel editaci nechá, Save copy otevře dialog s vlastním titulkem, jeho zrušení akci zruší. */
static int test_qd_hex_unsaved_modal ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    settle ();
    TEST_ASSERT ( panel_qd_hex_edit_begin ( &s_hex, &s_doc ), "edit" );
    TEST_ASSERT ( panel_qd_hex_edit_set_byte ( &s_hex, 40, (uint8_t) ~s_doc.img.data[40] ), "change" );
    settle ();

    TEST_ASSERT ( panel_qd_hex_request ( &s_hex, PANEL_QD_HEX_PENDING_TAB, MZDISK_TAB_FS_DIR ), "waits" );
    settle ();
    TEST_ASSERT ( mzdisk_dlg_modal_busy (), "question is open" );
    st_PANEL_QD_HEX_FRAME fr = hex_frame ( ImGuiKey_Escape );
    TEST_ASSERT_EQ_INT ( fr.released, PANEL_QD_HEX_PENDING_NONE );
    settle ();
    TEST_ASSERT ( s_hex.pending == PANEL_QD_HEX_PENDING_NONE && panel_qd_hex_edit_dirty ( &s_hex ), "Cancel keeps the edit" );
    TEST_ASSERT ( !mzdisk_dlg_modal_busy (), "closed" );

    /* Enter = Save copy: souborový dialog s klíčem session; zrušení dialogu akci zruší */
    TEST_ASSERT ( panel_qd_hex_request ( &s_hex, PANEL_QD_HEX_PENDING_EXIT, -1 ), "waits 2" );
    settle ();
    ImGui::SetNavCursorVisible ( false );
    (void) hex_frame ( ImGuiKey_Enter );
    TEST_ASSERT ( s_hex.saving && s_hex.pending == PANEL_QD_HEX_PENDING_EXIT, "the action waits for the file dialog" );
    TEST_ASSERT ( ImGuiFileDialog::Instance ()->IsOpened ( "QdHexCopyDlg-1" ), "file dialog" );
    settle ();
    TEST_ASSERT ( s_hex.saving, "still open" );
    /* jiný titulek než File > Save Copy As, které ukládá obraz bez editace */
    TEST_ASSERT ( window_titled ( "Save edited copy as" ) && !window_titled ( "Save Copy As" ), "own title" );
    ImGuiFileDialog::Instance ()->Close ();
    fr = hex_frame ( ImGuiKey_None );
    TEST_ASSERT_EQ_INT ( fr.released, PANEL_QD_HEX_PENDING_NONE );
    settle ();
    TEST_ASSERT ( !s_hex.saving && s_hex.pending == PANEL_QD_HEX_PENDING_NONE && panel_qd_hex_edit_dirty ( &s_hex ), "kept" );

    /* Reload: jen Discard a Cancel, Enter = Cancel */
    TEST_ASSERT ( panel_qd_hex_request ( &s_hex, PANEL_QD_HEX_PENDING_RELOAD, -1 ), "waits 3" );
    settle ();
    fr = hex_frame ( ImGuiKey_Enter );
    TEST_ASSERT ( fr.released == PANEL_QD_HEX_PENDING_NONE && !s_hex.saving && s_hex.edit_mode, "Enter = Cancel" );
    settle ();
    TEST_ASSERT ( s_hex.pending == PANEL_QD_HEX_PENDING_NONE, "cancelled" );
    TEST_ASSERT ( s_doc.img.data[40] == s_hex.edit_orig[40], "the document never changes" );
    return 0;
}


/**
 * @brief Vrcholy lišty a řádku hledání (nad záhlavím pohledu) vpravo od okna panelu.
 * @return Počet vrcholů mimo; -1 = okno panelu nebo pohledu chybí.
 */
static int toolbar_outside ( void )
{
    ImGuiWindow *panel = ImGui::FindWindowByName ( "panel" );
    ImGuiWindow *rows = NULL;
    for ( int i = 0; i < GImGui->Windows.Size; i++ ) {
        if ( GImGui->Windows[i]->Active && strstr ( GImGui->Windows[i]->Name, "qd_hex_rows" ) ) rows = GImGui->Windows[i];
    }
    if ( !panel || !rows ) return -1;
    const float bottom = rows->Pos.y - ui_px ( PANEL_HEXDUMP_HEADER_H ) - 4.0f;
    int bad = 0;
    for ( int i = 0; i < panel->DrawList->VtxBuffer.Size; i++ ) {
        const ImVec2 p = panel->DrawList->VtxBuffer[i].pos;
        if ( p.y < bottom && p.x > panel->Pos.x + panel->Size.x + 1.5f ) bad++;
    }
    return bad;
}


/** @brief Lišta s editací i řádek hledání se vejdou do panelu v úzkém i běžném okně ve všech jazycích. */
static int test_qd_hex_toolbar_fits ( void )
{
    static const char *const langs[] = { "en", "cs", "de", "es", "fr", "it", "ja", "nl", "pl", "sk", "uk" };
    int rc = 0;
    for ( size_t l = 0; l < sizeof ( langs ) / sizeof ( langs[0] ) && rc == 0; l++ ) {
        if ( !test_use_lang ( langs[l] ) ) {
            printf ( "    (%s: no .mo, skipped)\n", langs[l] );
            continue;
        }
        st_TEST_CTX t;
        if ( !t.ok || !panel_qd_hex_edit_begin ( &s_hex, &s_doc ) || !panel_qd_hex_edit_set_byte ( &s_hex, 3, 0x7F ) ) rc = 1;
        snprintf ( s_hex.find_buf, sizeof ( s_hex.find_buf ), "%s", "123" );
        (void) panel_qd_hex_find_next ( &s_hex, &s_doc, false, false );
        static const float widths[] = { 1047.0f, 800.0f, 543.0f, 360.0f };
        for ( int i = 0; i < 4 && rc == 0; i++ ) {
            s_width = widths[i];
            settle ();
            const int bad = toolbar_outside ();
            if ( bad != 0 ) {
                printf ( "    %s, width %.0f: %d vertices outside\n", langs[l], (double) widths[i], bad );
                rc = 1;
            }
        }
        s_width = 1047.0f;
    }
    test_lang_restore ();
    return rc;
}


/** @brief Zda je rozsah buňky celý ve viditelné části řádků. */
static bool span_visible ( const st_PANEL_HEXDUMP_TEST_VIEW &v, ImVec2 cell )
{
    return cell.x >= v.view_x0 - 0.01f && cell.y <= v.view_x1 + 0.01f;
}


/** @brief Stisk klávesy, ustálení a pohled posledního snímku. */
static st_PANEL_HEXDUMP_TEST_VIEW step ( ImGuiKey key, ImGuiKey mod = ImGuiKey_None )
{
    (void) hex_frame ( key, mod );
    settle ();
    return panel_qd_hex_imgui_test_view ();
}


/**
 * @brief Shift+kolečko doprava nad řádky; Shift je stisknutý už před kolečkem, myš zůstane nad řádky.
 * @param n Počet kroků kolečka.
 * @return Pohled po posledním kroku.
 */
static st_PANEL_HEXDUMP_TEST_VIEW shift_wheel_right ( int n )
{
    const st_PANEL_HEXDUMP_TEST_VIEW v = panel_qd_hex_imgui_test_view ();
    s_mouse = ImVec2 ( v.view_x0 + 20.0f, v.row0_y + 40.0f );
    ImGui::GetIO ().AddKeyEvent ( ImGuiMod_Shift, true );
    settle ();
    for ( int i = 0; i < n; i++ ) {
        s_wheel = -1.0f;
        settle ();
    }
    ImGui::GetIO ().AddKeyEvent ( ImGuiMod_Shift, false );
    return step ( ImGuiKey_None );
}


/**
 * @brief Vodorovný posuv v ploše šířky @p w: myš, klik ve znacích, Go to, hledání a klávesy editace.
 * @param w Šířka okna panelu.
 */
static int check_narrow_scroll ( float w )
{
    s_width = w;
    s_hex.cursor = 0;
    s_hex.cursor_in_ascii = false;
    settle ();
    st_PANEL_HEXDUMP_TEST_VIEW v = panel_qd_hex_imgui_test_view ();
    TEST_ASSERT ( v.hscroll && v.scroll_x == 0.0f && v.ascii_end_x > v.view_x1, "narrow view has a horizontal scrollbar" );
    TEST_ASSERT ( v.frame_right_x <= ImGui::FindWindowByName ( "panel" )->ContentRegionRect.Max.x + 0.5f, "frame inside the panel" );

    /* myš: na poslední znak řádku, záhlaví jede s řádky */
    v = shift_wheel_right ( 30 );
    TEST_ASSERT ( v.ascii_end_x <= v.view_x1, "the last character can be reached" );
    TEST_ASSERT ( v.scroll_x > 0.0f && v.head_ascii_x == v.ascii_x, "the header scrolls with the rows" );

    /* klik na poslední znak řádku 1 v prohlížení: kurzor tam, pohled se nehne ani v dalších snímcích */
    const float sx = v.scroll_x;
    s_mouse = ImVec2 ( v.ascii_end_x - 4.0f, v.row0_y + 27.0f );
    settle ();
    s_click = true;
    v = step ( ImGuiKey_None );
    TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, 31 );
    TEST_ASSERT ( v.scroll_x == sx && span_visible ( v, v.cell_asc ), "click does not move the view" );
    /* jako v Hexdumpu disket drží pohled po kliku do znaků znaky i bez editace */
    v = step ( ImGuiKey_LeftArrow );
    TEST_ASSERT ( s_hex.cursor == 30 && s_hex.cursor_in_ascii && span_visible ( v, v.cell_asc ), "arrow: stays at the characters" );
    s_mouse = ImVec2 ( 5.0f, 5.0f );

    /* Go to na pozici, kde kurzor už je: bajt je vidět, i když ho uživatel odroloval */
    s_hex.cursor = 16;
    s_hex.cursor_in_ascii = false;
    settle ();
    v = shift_wheel_right ( 30 );
    TEST_ASSERT ( w > 400.0f || !span_visible ( v, v.cell_hex ), "scrolled away" );
    const float away = v.scroll_x;
    snprintf ( s_hex.goto_buf, sizeof ( s_hex.goto_buf ), "%s", "16" );
    ImGui::ActivateItemByID ( ImGui::FindWindowByName ( "panel" )->GetID ( "##qd_hex_goto" ) );
    settle ();
    TEST_ASSERT ( ImGui::IsAnyItemActive (), "the Go to field has the focus" );
    v = step ( ImGuiKey_Enter );
    TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, 16 );
    TEST_ASSERT ( v.scroll_x < away && span_visible ( v, v.cell_hex ), "Go to: the byte is visible" );
    ImGui::ClearActiveID ();
    s_mouse = ImVec2 ( 5.0f, 5.0f );
    panel_qd_hex_find_show ( &s_hex );
    snprintf ( s_hex.find_buf, sizeof ( s_hex.find_buf ), "%s", "\"FILE\"" );
    for ( int i = 0; i < 3; i++ ) {
        v = step ( ImGuiKey_F3 );
        TEST_ASSERT ( s_hex.hit_len > 0 && span_visible ( v, v.cell_hex ), "F3: the match is visible" );
    }
    panel_qd_hex_find_hide ( &s_hex );
    settle ();

    /* editace: vidět musí být sloupec, do kterého se píše */
    TEST_ASSERT ( panel_qd_hex_edit_begin ( &s_hex, &s_doc ), "edit" );
    ImGui::ClearActiveID ();
    s_hex.cursor = 0;
    s_hex.cursor_in_ascii = false;
    v = step ( ImGuiKey_Tab );
    TEST_ASSERT ( s_hex.cursor_in_ascii && span_visible ( v, v.cell_asc ), "Tab: the edited character is visible" );
    v = step ( ImGuiKey_End );
    TEST_ASSERT ( s_hex.cursor % 16 == 15 && span_visible ( v, v.cell_asc ), "End: the last character is visible" );
    v = step ( ImGuiKey_Tab );
    TEST_ASSERT ( !s_hex.cursor_in_ascii && span_visible ( v, v.cell_hex ), "Tab: the edited byte is visible" );
    v = step ( ImGuiKey_Home );
    TEST_ASSERT ( s_hex.cursor % 16 == 0 && span_visible ( v, v.cell_hex ), "Home: the edited byte is visible" );
    for ( int i = 0; i < 16; i++ ) {
        v = step ( ImGuiKey_RightArrow );
        TEST_ASSERT ( span_visible ( v, v.cell_hex ), "arrow: the edited byte is visible" );
    }
    panel_qd_hex_edit_discard ( &s_hex );
    return 0;
}


/** @brief Úzké okno: vodorovný posuv dojede na poslední znak a jde za kurzorem (543 px = okno 760 px, 180 px = jen jeden sloupec). */
static int test_qd_hex_narrow_horizontal_scroll ( void )
{
    const float old = s_width;
    int res = 0;
    {
        st_TEST_CTX t;
        res = !t.ok || check_narrow_scroll ( 543.0f ) || check_narrow_scroll ( 180.0f );
        s_width = old;
        s_mouse = ImVec2 ( 5.0f, 5.0f );
    }
    return res;
}


/**
 * @brief Podokno panelu podle části jména.
 * @param part Část jména okna.
 * @return Okno kreslené v posledním snímku; NULL = není.
 */
static ImGuiWindow *find_child ( const char *part )
{
    for ( int i = 0; i < GImGui->Windows.Size; i++ ) {
        if ( strstr ( GImGui->Windows[i]->Name, part ) && GImGui->Windows[i]->Active ) return GImGui->Windows[i];
    }
    return NULL;
}


/**
 * @brief Nastaví vodorovný posuv tak, aby okraj pohledu půlil buňku kurzoru.
 * @param ascii true = buňka ve sloupci znaků, jinak v hex sloupci.
 * @param right true = půlí ji pravý okraj, jinak levý.
 * @param[out] v Pohled po posunu.
 * @return true = nastaveno; false = takový posuv v této šířce není.
 */
static bool cut_cursor_cell ( bool ascii, bool right, st_PANEL_HEXDUMP_TEST_VIEW *v )
{
    ImGuiWindow *rows = find_child ( "##qd_hex_rows" );
    *v = panel_qd_hex_imgui_test_view ();
    const ImVec2 cell = ascii ? v->cell_asc : v->cell_hex;
    const float to = floorf ( v->scroll_x + ( cell.x + cell.y ) * 0.5f - ( right ? v->view_x1 : v->view_x0 ) );
    if ( !rows || to < 0.0f || to > rows->ScrollMax.x ) return false;
    ImGui::SetScrollX ( rows, to );
    *v = step ( ImGuiKey_None );
    return v->scroll_x == to && !span_visible ( *v, ascii ? v->cell_asc : v->cell_hex );
}


/**
 * @brief Dva kliky na uříznutou buňku a psaní hned po nich, pro oba sloupce a obě hrany.
 * @param w    Šířka okna panelu.
 * @param last true = poslední bajt obrazu (zápis znaku kurzorem nepohne).
 * @param[out] n_cut Počet vyzkoušených kombinací.
 */
static int check_cut_clicks ( float w, bool last, int *n_cut )
{
    for ( int i = 0; i < 4; i++ ) {
        const bool ascii = ( i & 1 ) != 0, right = ( i & 2 ) != 0;
        st_TEST_CTX t;
        TEST_ASSERT ( t.ok, "document" );
        s_width = w;
        TEST_ASSERT ( panel_qd_hex_edit_begin ( &s_hex, &s_doc ), "edit" );
        settle ();
        for ( int col = 15; col >= 0; col-- ) {
            const uint32_t pos = last ? s_hex.file_size - 1 : 16u + (uint32_t) col;
            panel_qd_hex_set_cursor ( &s_hex, pos );
            s_hex.cursor_in_ascii = ascii;
            settle ();
            st_PANEL_HEXDUMP_TEST_VIEW v;
            if ( !cut_cursor_cell ( ascii, right, &v ) ) {
                if ( last ) break;
                continue;
            }
            ( *n_cut )++;
            char msg[160];
            snprintf ( msg, sizeof ( msg ), "width %.0f, column %u, %s, %s edge", (double) w, (unsigned) ( pos % 16 ),
                       ascii ? "ASCII" : "hex", right ? "right" : "left" );
            const float sx = v.scroll_x;
            s_hex.cursor = pos - 16;    /* bez scroll_to_cursor, svislý posuv zůstane */
            settle ();
            ImGui::SetScrollX ( find_child ( "##qd_hex_rows" ), sx );
            s_mouse = ImVec2 ( right ? v.view_x1 - 2.0f : v.view_x0 + 2.0f,
                               v.row0_y + 18.0f * (float) ( pos / PANEL_QD_HEX_COLS ) + 9.0f );
            settle ();
            for ( int k = 0; k < 2; k++ ) {
                s_click = true;
                v = step ( ImGuiKey_None );
                TEST_ASSERT ( s_hex.cursor == pos && s_hex.cursor_in_ascii == ascii, msg );
                TEST_ASSERT ( v.scroll_x == sx, "a click on a cut cell does not move the view" );
            }
            (void) hex_frame ( ImGuiKey_7, ImGuiKey_None, '7' );
            v = step ( ImGuiKey_None );
            TEST_ASSERT ( s_hex.edit_changed == 1, "typed" );
            TEST_ASSERT ( span_visible ( v, ascii ? v.cell_asc : v.cell_hex ), "typing right after the click brings the cell back" );
            if ( last ) TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, (int) pos );
            break;
        }
    }
    return 0;
}


/** @brief Klik pohledem nehne: uříznutá buňka po druhém kliku zůstane vybraná, psaní k ní dojede; klik na bajt neodjede ke znakům. */
static int test_qd_hex_narrow_click_keeps_view ( void )
{
    int n = 0;
    if ( check_cut_clicks ( 543.0f, false, &n ) ) return 1;
    TEST_ASSERT ( n >= 2, "some cells are cut at 543 px" );
    /* 130 px: plocha užší než sloupec znaků, jinak levý okraj znak neuřízne */
    n = 0;
    if ( check_cut_clicks ( 130.0f, false, &n ) ) return 1;
    TEST_ASSERT_EQ_INT ( n, 4 );
    n = 0;
    if ( check_cut_clicks ( 130.0f, true, &n ) ) return 1;
    TEST_ASSERT_EQ_INT ( n, 3 );     /* levý okraj poslední znak řádku neuřízne, posuv tam končí */

    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    s_width = 543.0f;
    settle ();
    st_PANEL_HEXDUMP_TEST_VIEW v = panel_qd_hex_imgui_test_view ();
    s_mouse = ImVec2 ( ( v.cell_hex.x + v.cell_hex.y ) * 0.5f + PANEL_HEXDUMP_BYTE_PITCH * 15.0f + PANEL_HEXDUMP_GROUP_GAP, v.row0_y + 27.0f );
    settle ();
    s_click = true;
    v = step ( ImGuiKey_None );
    TEST_ASSERT_EQ_INT ( (int) s_hex.cursor, 31 );
    TEST_ASSERT ( v.scroll_x == 0.0f && !span_visible ( v, v.cell_asc ), "a click on a byte does not scroll to the characters" );
    return 0;
}


/** @brief PgUp a PgDn posunou kurzor o počet celých viditelných řádků, s vodorovným posuvníkem i bez něj, v každé výšce. */
static int test_qd_hex_page_rows ( void )
{
    const float widths[2] = { 543.0f, 1047.0f };
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    for ( int i = 0; i < 2; i++ ) {
        s_width = widths[i];
        for ( int h = 0; h < 18; h++ ) {
            s_height = 682.0f - (float) h;
            s_hex.cursor = 0;
            s_hex.scroll_to_cursor = true;
            settle ();
            const st_PANEL_HEXDUMP_TEST_VIEW v = panel_qd_hex_imgui_test_view ();
            const int rows = (int) ( ( v.view_y1 - v.row0_y ) / 18.0f );
            char msg[160];
            snprintf ( msg, sizeof ( msg ), "%.0f x %.0f: %d whole rows", (double) s_width, (double) s_height, rows );
            TEST_ASSERT ( v.hscroll == ( i == 0 ) && rows > 3, msg );
            (void) step ( ImGuiKey_PageDown );
            (void) step ( ImGuiKey_PageDown );
            TEST_ASSERT ( (int) s_hex.cursor == 2 * rows * 16, msg );
            (void) step ( ImGuiKey_PageUp );
            TEST_ASSERT ( (int) s_hex.cursor == rows * 16, msg );
        }
    }
    return 0;
}


/** @brief Nejužší okno s inspektorem a 24 px nad ním: řádky jsou celé, bez vodorovného posuvníku a s mezerou před inspektorem. */
static int test_qd_hex_inspector_threshold ( void )
{
    const float scales[4][2] = { { 1.0f, 100.0f }, { 1.25f, 75.0f }, { 1.75f, 75.0f }, { 1.5f, 100.0f } };  /* 1; 0,9375; 1,3125; 1,5 */
    for ( int i = 0; i < 4; i++ ) {
        st_TEST_CTX t;
        TEST_ASSERT ( t.ok, "document" );
        ui_scale_set_monitor ( scales[i][0] );
        ui_scale_set_user_percent ( (int) scales[i][1] );
        ui_scale_apply_to_imgui ();
        const ImGuiWindow *insp = NULL;
        for ( s_width = floorf ( ui_px ( 890.0f ) ); s_width < ui_px ( 1047.0f ); s_width += 1.0f ) {
            settle ();
            insp = find_child ( "##qd_hex_inspector" );
            if ( insp ) break;
        }
        TEST_ASSERT ( insp != NULL, "inspector shown in some width" );
        for ( int k = 0; k < 24; k++, s_width += 1.0f ) {
            settle ();
            const st_PANEL_HEXDUMP_TEST_VIEW v = panel_qd_hex_imgui_test_view ();
            char msg[160];
            snprintf ( msg, sizeof ( msg ), "scale %.4f, window %.0f: hscroll %d, frame right %.1f, inspector left %.1f",
                       (double) ui_scale_get (), (double) s_width, v.hscroll ? 1 : 0, (double) v.frame_right_x, (double) insp->Pos.x );
            TEST_ASSERT ( insp->Active && v.scrollbar_x >= 0.0f, "inspector and the row scrollbar are drawn" );
            TEST_ASSERT ( !v.hscroll && v.ascii_end_x <= v.view_x1 && insp->Pos.x - v.frame_right_x >= ui_px ( 8.0f ), msg );
        }
    }
    ui_scale_set_monitor ( 1.0f );
    ui_scale_set_user_percent ( 100 );
    return 0;
}


/** @brief Široké okno: bez vodorovného posuvníku, Shift+kolečko pohledem nehne. */
static int test_qd_hex_wide_no_horizontal_scroll ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    settle ();
    st_PANEL_HEXDUMP_TEST_VIEW v = panel_qd_hex_imgui_test_view ();
    TEST_ASSERT ( v.scrollbar_x > 0.0f, "rows scroll" );
    v = shift_wheel_right ( 3 );
    s_mouse = ImVec2 ( 5.0f, 5.0f );
    const ImGuiWindow *rows = find_child ( "##qd_hex_rows" );
    TEST_ASSERT_NOT_NULL ( rows );
    TEST_ASSERT ( !v.hscroll && rows->Scroll.x == 0.0f && rows->ScrollMax.x == 0.0f && v.ascii_end_x <= v.view_x1,
                  "wide view does not scroll sideways" );
    return 0;
}


int main ( void )
{
    TEST_INIT ();
    memory_driver_init ();
    RUN_TEST ( test_qd_hex_keys_search );
    RUN_TEST ( test_qd_hex_edit_keys_render );
    RUN_TEST ( test_qd_hex_unsaved_modal );
    RUN_TEST ( test_qd_hex_toolbar_fits );
    RUN_TEST ( test_qd_hex_narrow_horizontal_scroll );
    RUN_TEST ( test_qd_hex_narrow_click_keeps_view );
    RUN_TEST ( test_qd_hex_page_rows );
    RUN_TEST ( test_qd_hex_inspector_threshold );
    RUN_TEST ( test_qd_hex_wide_no_horizontal_scroll );
    TEST_SUMMARY ();
}
