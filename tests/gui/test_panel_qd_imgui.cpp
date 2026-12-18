/**
 * @file test_panel_qd_imgui.cpp
 * @brief Headless testy render vrstvy Directory Quick Disku (panel_qd_render()): modály nabídky More.
 *
 * Ověřuje, co model sám nepokryje: Alt+šipky v Change order posunou soubor
 * a holé šipky jen výběr, i s viditelným kurzorem navigace, modál se vejde i s tlačítky
 * do okna 853x533, Enter zapíše
 * pořadí (Apply bez změny je zakázané) a po otevření je vybraný řádek vidět; formulář Put raw data přidá soubor
 * Enterem; import MZT hlásí stavovému řádku počty a při samém Skip
 * nenastaví zápis; potvrzení Replace nemá na Enter akci (Enter = Cancel).
 * Tah řádku ukazuje u kurzoru "Copy:" a s Ctrl "Move:".
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_panel_boot_imgui.cpp); dokumenty jsou v paměti (gui/fx_qd.h), soubory
 * v dočasném adresáři.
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
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/ui_scale.h"
#include "mzdisk/libs/uikit/ui_table_tool.h"

extern "C" {
#include "panels/panel_qd.h"
#include "config.h"
#include "dialogs.h"
#include "dragdrop.h"
#include "fs_utf8.h"
#include "libs/generic_driver/memory_driver.h"
#include "gui/fx_qd.h"
}

#include "dialogs_imgui.h"
#include "panels/panel_qd_imgui.h"
#include "test_lang.h"

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/**
 * @brief Náhrada buňky jména z panel_fsmz_imgui.cpp (text jmen testy nekontrolují).
 * @param mz_name Nepoužito.
 * @param charset Nepoužito.
 */
extern "C" void panel_fsmz_name_cell_raw ( const char *mz_name, int charset )
{
    (void) mz_name;
    (void) charset;
    ImGui::TextUnformatted ( "name" );
}


/** @brief Dokument testu. */
static st_MZDSK_QD_DOC s_doc;

/** @brief Model adresáře. */
static st_PANEL_QD_DATA s_qd;

/** @brief Konfigurace předaná renderu (výchozí hodnoty, testy ji neukládají). */
static st_MZDISK_CONFIG s_cfg;

/** @brief Chybový modál session předaný renderu. */
static st_MZDISK_ERROR_DIALOG s_err;


/**
 * @brief Headless kontext ImGui, dokument FILE0 až FILE2 v MZQ a model; úklid i při selhání assertu.
 */
struct st_TEST_CTX {
    ImGuiContext *ctx;  /**< Kontext ImGui. */
    bool ok;            /**< Dokument a model jsou připravené. */

    st_TEST_CTX () : ctx ( ImGui::CreateContext () ), ok ( false )
    {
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
        memset ( &s_qd, 0, sizeof ( s_qd ) );
        panel_qd_dlg_release ( &s_qd );
        mzdisk_config_init ( &s_cfg );
        ok = fx_qd_make_doc ( &s_doc, false, 3 );
        if ( ok ) {
            panel_qd_load ( &s_qd, &s_doc );
            panel_qd_dir_update ( &s_qd, s_cfg.fsmz_name_charset );
        }
    }

    ~st_TEST_CTX ()
    {
        panel_qd_dlg_release ( &s_qd );
        mzdsk_qd_doc_free ( &s_doc );
        ImGui::DestroyContext ( ctx );
    }

    st_TEST_CTX ( const st_TEST_CTX & ) = delete;
    st_TEST_CTX &operator= ( const st_TEST_CTX & ) = delete;
};


/**
 * @brief Jeden snímek panelu s případným stiskem klávesy.
 * @param key Klávesa stisknutá v tomto snímku (ImGuiKey_None = žádná).
 * @param alt true = s držením Alt.
 * @return Výsledek panel_qd_render().
 */
static st_PANEL_QD_FRAME qd_frame ( ImGuiKey key, bool alt = false )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    io.AddMousePosEvent ( 5.0f, 5.0f );
    if ( alt ) io.AddKeyEvent ( ImGuiMod_Alt, true );
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, true );
    ImGui::NewFrame ();
    /* menší okno aplikace vyplní panel celé, jako hlavní okno, nad které modál patří */
    const bool low = io.DisplaySize.x < 1280.0f;
    ImGui::SetNextWindowPos ( low ? ImVec2 ( 0.0f, 0.0f ) : ImVec2 ( 100.0f, 50.0f ) );
    ImGui::SetNextWindowSize ( low ? io.DisplaySize : ImVec2 ( 1047.0f, 682.0f ) );
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
    const st_PANEL_QD_FRAME fr = panel_qd_render ( &s_qd, &s_doc, NULL, &s_cfg, NULL, NULL, 1, false, &s_err );
    ImGui::End ();
    ImGui::Render ();
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, false );
    if ( alt ) io.AddKeyEvent ( ImGuiMod_Alt, false );
    return fr;
}


/** @brief Několik snímků bez vstupu (otevření modálu, uvolnění kláves). */
static void settle ( void )
{
    for ( int i = 0; i < 3; i++ ) (void) qd_frame ( ImGuiKey_None );
}


/** @brief Porovná jméno i-tého souboru dokumentu s ASCII textem. */
static bool name_is ( uint32_t i, const char *name )
{
    char utf8[64];
    mzdsk_qd_name_to_utf8 ( s_doc.dir.entries[i].hdr.fname, false, utf8, sizeof ( utf8 ) );
    return strcmp ( utf8, name ) == 0;
}


/**
 * @brief Jeden snímek panelu s myší a Ctrl; vykreslený text včetně náhledu tahu zachytí log ImGui.
 * @param pos  Poloha myši.
 * @param down Levé tlačítko stisknuté.
 * @param ctrl Držený Ctrl.
 * @param text Výstup: text snímku; smí být NULL.
 * @param size Velikost @p text.
 */
static void qd_mouse_frame ( ImVec2 pos, bool down, bool ctrl, char *text, size_t size )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    io.AddMousePosEvent ( pos.x, pos.y );
    io.AddMouseButtonEvent ( ImGuiMouseButton_Left, down );
    io.AddKeyEvent ( ImGuiMod_Ctrl, ctrl );
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 50.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( 1047.0f, 682.0f ) );
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
    ImGui::LogToBuffer ();
    (void) panel_qd_render ( &s_qd, &s_doc, NULL, &s_cfg, NULL, NULL, 1, false, &s_err );
    if ( text ) snprintf ( text, size, "%s", GImGui->LogBuffer.c_str () );
    ImGui::LogFinish ();
    ImGui::End ();
    ImGui::Render ();
}


/** @brief Tah řádku: u kurzoru je "Copy:", s Ctrl "Move:" jako u adresářů disket, i u více vybraných souborů. */
static int test_qd_drag_label_follows_ctrl ( void )
{
    static char txt[16384];
    for ( int many = 0; many < 2; many++ ) {
        st_TEST_CTX t;
        TEST_ASSERT ( t.ok, "document" );
        settle ();
        if ( many ) panel_dir_select_all ( &s_qd.dir, s_qd.selected, true );

        /* řádky tabulky: první poloha, ze které tah opravdu začne */
        float y = 90.0f;
        for ( ; y < 250.0f && !ImGui::IsDragDropActive (); y += 10.0f ) {
            qd_mouse_frame ( ImVec2 ( 400.0f, y ), false, false, NULL, 0 );
            qd_mouse_frame ( ImVec2 ( 400.0f, y ), true, false, NULL, 0 );
            qd_mouse_frame ( ImVec2 ( 440.0f, y ), true, false, NULL, 0 );
            if ( ImGui::IsDragDropActive () ) break;
            qd_mouse_frame ( ImVec2 ( 440.0f, y ), false, false, NULL, 0 );
        }
        TEST_ASSERT ( ImGui::IsDragDropActive (), "the drag started" );

        qd_mouse_frame ( ImVec2 ( 441.0f, y ), true, false, txt, sizeof ( txt ) );
        TEST_ASSERT ( strstr ( txt, many ? "Copy: 3 files" : "Copy: FILE" ) && !strstr ( txt, "Move:" ), "copy" );
        qd_mouse_frame ( ImVec2 ( 442.0f, y ), true, true, txt, sizeof ( txt ) );
        TEST_ASSERT ( strstr ( txt, many ? "Move: 3 files" : "Move: FILE" ) && !strstr ( txt, "Copy:" ), "move" );
        qd_mouse_frame ( ImVec2 ( 443.0f, y ), true, false, txt, sizeof ( txt ) );
        TEST_ASSERT ( strstr ( txt, "Copy:" ) != NULL, "back to copy" );
        qd_mouse_frame ( ImVec2 ( 5.0f, 5.0f ), false, false, NULL, 0 );
    }
    return 0;
}


/** @brief Change order: šipky mění výběr, Alt+šipky pořadí (i s viditelným kurzorem navigace), Enter = Apply. */
static int test_qd_order_modal_keys ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    const uint32_t rev = s_doc.revision;
    settle ();
    TEST_ASSERT ( panel_qd_order_open ( &s_qd ), "order opens" );
    settle ();

    /* bez změny je Apply zakázané: Enter nic nezapíše a modál zůstane */
    st_PANEL_QD_FRAME fr = qd_frame ( ImGuiKey_Enter );
    TEST_ASSERT ( !fr.op_msgid && s_qd.dlg.order.open, "Enter without a change does nothing" );
    settle ();

    (void) qd_frame ( ImGuiKey_DownArrow );
    settle ();
    TEST_ASSERT_EQ_INT ( s_qd.dlg.order.sel, 1 );
    TEST_ASSERT ( !panel_qd_order_changed ( &s_qd ), "a plain arrow only selects" );

    ImGui::SetNavCursorVisible ( true );
    const ImGuiID nav = GImGui->NavId;
    (void) qd_frame ( ImGuiKey_DownArrow, true );
    settle ();
    TEST_ASSERT_EQ_INT ( s_qd.dlg.order.sel, 2 );
    TEST_ASSERT_EQ_INT ( s_qd.dlg.order.order[2], 1 );
    TEST_ASSERT ( GImGui->NavId == nav, "the arrow does not move the keyboard focus" );
    TEST_ASSERT_EQ_INT ( (int) s_doc.revision, (int) rev );

    /* s viditelným kurzorem by Enter patřil prvku pod ním (pravidlo všech dialogů) */
    ImGui::SetNavCursorVisible ( false );
    fr = qd_frame ( ImGuiKey_Enter );
    TEST_ASSERT ( fr.op_msgid && strcmp ( fr.op_msgid, "Change order" ) == 0, "Enter applies" );
    TEST_ASSERT ( fr.ok && fr.wrote, "written" );
    TEST_ASSERT ( !s_qd.dlg.order.open, "closed" );
    TEST_ASSERT ( name_is ( 0, "FILE0" ) && name_is ( 1, "FILE2" ) && name_is ( 2, "FILE1" ), "new order" );
    return 0;
}


/**
 * @brief Change order s víc než 12 soubory: po otevření je vybraný řádek vidět, další snímky ruční posun nepřebijí.
 */
static int test_qd_order_scrolls_to_selected ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "context" );
    mzdsk_qd_doc_free ( &s_doc );
    TEST_ASSERT ( fx_qd_make_doc ( &s_doc, false, 20 ), "20 files" );
    panel_qd_load ( &s_qd, &s_doc );
    panel_qd_dir_update ( &s_qd, s_cfg.fsmz_name_charset );
    settle ();
    panel_dir_click ( &s_qd.dir, s_qd.selected, 15, PANEL_DIR_CLICK_PLAIN );
    TEST_ASSERT ( panel_qd_order_open ( &s_qd ), "order opens" );
    settle ();
    settle ();

    /* jediné podokno seznamu s posunem; ostatní okna modálu se neposouvají */
    ImGuiWindow *list = NULL;
    for ( int i = 0; i < GImGui->Windows.Size; i++ ) {
        ImGuiWindow *w = GImGui->Windows[i];
        if ( w->Active && strstr ( w->Name, "qd_order" ) && w->ScrollMax.y > 0.0f ) list = w;
    }
    TEST_ASSERT_NOT_NULL ( list );
    const float row_h = ui_px ( UI_TOOL_ROW_H );
    const float top = 15.0f * row_h;
    TEST_ASSERT ( list->Scroll.y <= top, "the selected row is not above the list" );
    TEST_ASSERT ( top + row_h <= list->Scroll.y + list->InnerRect.GetHeight (), "the selected row is not below the list" );

    ImGui::SetScrollY ( list, 0.0f );
    settle ();
    TEST_ASSERT ( list->Scroll.y == 0.0f, "no more scrolling without a change" );
    return 0;
}


/** @brief Posudek etapy B, P09: v okně 853 x 533 je Change order s 20 soubory celý uvnitř, v en, cs a de i po chybě zápisu. */
static int test_qd_order_fits_low_window ( void )
{
    static const char *langs[] = { "en", "cs", "de" };
    for ( unsigned k = 0; k < sizeof ( langs ) / sizeof ( langs[0] ); k++ ) {
        st_TEST_LANG_GUARD guard;
        if ( !test_use_lang ( langs[k] ) ) {
            printf ( "(%s .mo missing, skipped) ", langs[k] );
            continue;
        }
        st_TEST_CTX t;
        ImGui::GetIO ().DisplaySize = ImVec2 ( 853.0f, 533.0f );
        mzdsk_qd_doc_free ( &s_doc );
        TEST_ASSERT ( fx_qd_make_doc ( &s_doc, false, 20 ), "20 files" );
        panel_qd_load ( &s_qd, &s_doc );
        panel_qd_dir_update ( &s_qd, s_cfg.fsmz_name_charset );
        settle ();
        TEST_ASSERT ( panel_qd_order_open ( &s_qd ), "order opens" );
        for ( int error = 0; error < 2; error++ ) {
            s_qd.dlg.order.error = error ? "The image was not changed." : NULL;
            settle ();
            settle ();
            ImGuiWindow *modal = NULL;
            for ( ImGuiWindow *w : GImGui->Windows ) {
                if ( w->Active && ( w->Flags & ImGuiWindowFlags_Modal ) && strstr ( w->Name, "qd_order" ) ) modal = w;
            }
            TEST_ASSERT_NOT_NULL ( modal );
            const ImRect m = modal->Rect ();
            if ( m.Max.y > 533.0f ) {
                fprintf ( stderr, "    %s, error %d: modal %.0f - %.0f\n", langs[k], error, m.Min.y, m.Max.y );
            }
            TEST_ASSERT ( m.Min.x >= 0.0f && m.Min.y >= 0.0f && m.Max.x <= 853.0f && m.Max.y <= 533.0f, "modal inside the window" );
            TEST_ASSERT ( modal->ScrollMax.y <= 0.0f, "buttons visible without scrolling" );
        }
    }
    return 0;
}


/** @brief Put raw data: Enter potvrdí platný formulář, neplatný ho nechá otevřený beze změny dokumentu. */
static int test_qd_raw_modal_submits ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    char dir[256], path[512];
    TEST_ASSERT ( test_make_tmpdir ( dir, sizeof ( dir ), "pqi" ) != NULL, "tmpdir" );
    snprintf ( path, sizeof ( path ), "%s/RAW.BIN", dir );
    FILE *f = mzdisk_fs_fopen ( path, "wb" );
    TEST_ASSERT ( f && fwrite ( "0123456789", 10, 1, f ) == 1 && fclose ( f ) == 0, "raw file" );

    settle ();
    TEST_ASSERT ( panel_qd_raw_open ( &s_qd, path ), "form opens" );
    snprintf ( s_qd.dlg.raw.type, sizeof ( s_qd.dlg.raw.type ), "%s", "100h" );
    settle ();
    st_PANEL_QD_FRAME fr = qd_frame ( ImGuiKey_Enter );
    TEST_ASSERT ( !fr.op_msgid && s_qd.dlg.raw.open && s_doc.dir.n_entries == 3, "invalid type is not submitted" );
    settle ();
    snprintf ( s_qd.dlg.raw.type, sizeof ( s_qd.dlg.raw.type ), "%s", "2" );
    settle ();
    fr = qd_frame ( ImGuiKey_Enter );
    TEST_ASSERT ( fr.op_msgid && fr.ok && fr.wrote, "submitted" );
    TEST_ASSERT_EQ_INT ( (int) s_doc.dir.n_entries, 4 );
    TEST_ASSERT_EQ_INT ( s_doc.dir.entries[3].hdr.ftype, 2 );
    TEST_ASSERT ( name_is ( 3, "RAW" ) && !s_qd.dlg.raw.open, "added and closed" );
    (void) mzdisk_fs_remove ( path );
    (void) rmdir ( dir );
    return 0;
}


/** @brief Import MZT: samé Skip = OK s počtem 0/3 bez zápisu, Auto rename = 3/3 se zápisem. */
static int test_qd_mzt_import_counts ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    char dir[256], path[512];
    TEST_ASSERT ( test_make_tmpdir ( dir, sizeof ( dir ), "pqi" ) != NULL, "tmpdir" );
    snprintf ( path, sizeof ( path ), "%s/all.mzt", dir );
    const uint32_t all[3] = { 0, 1, 2 };
    TEST_ASSERT_EQ_INT ( mzdsk_qd_export_mzt ( &s_doc, all, 3, path, NULL ), MZDSK_QD_OK );
    settle ();

    for ( int pass = 0; pass < 2; pass++ ) {
        TEST_ASSERT_EQ_INT ( panel_qd_mzt_begin ( &s_qd, &s_doc, path ), MZDSK_QD_OK );
        settle ();
        TEST_ASSERT ( s_qd.dlg.mzt && s_qd.dlg.mzt->asking, "the first record asks" );
        TEST_ASSERT ( panel_qd_mzt_choose ( &s_qd, pass ? MZDSK_QD_ITEM_RENAME : MZDSK_QD_ITEM_SKIP, true ), "choice" );
        const st_PANEL_QD_FRAME fr = qd_frame ( ImGuiKey_None );
        TEST_ASSERT ( fr.op_msgid && strcmp ( fr.op_msgid, "Import MZT" ) == 0 && fr.ok, "finished" );
        TEST_ASSERT_EQ_INT ( fr.op_done, pass ? 3 : 0 );
        TEST_ASSERT_EQ_INT ( fr.op_total, 3 );
        TEST_ASSERT_EQ_INT ( fr.wrote, pass == 1 );
        TEST_ASSERT_EQ_INT ( (int) s_doc.dir.n_entries, pass ? 6 : 3 );
        TEST_ASSERT ( !s_qd.dlg.mzt && !s_err.open, "released, no error" );
        settle ();
    }
    (void) mzdisk_fs_remove ( path );
    (void) rmdir ( dir );
    return 0;
}


/** @brief Replace: Enter v potvrzení je Cancel, dokument se nemění a řádek se zapomene. */
static int test_qd_replace_enter_cancels ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    char dir[256], path[512];
    TEST_ASSERT ( test_make_tmpdir ( dir, sizeof ( dir ), "pqi" ) != NULL, "tmpdir" );
    snprintf ( path, sizeof ( path ), "%s/one.mzf", dir );
    const uint32_t one = 2;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_export_mzt ( &s_doc, &one, 1, path, NULL ), MZDSK_QD_OK );
    const uint32_t rev = s_doc.revision;
    settle ();
    s_qd.dlg.replace.row = 1;
    TEST_ASSERT_EQ_INT ( panel_qd_replace_prepare ( &s_qd, path ), MZDSK_QD_OK );
    settle ();
    TEST_ASSERT ( s_qd.dlg.replace.open, "confirmation waits" );
    const st_PANEL_QD_FRAME fr = qd_frame ( ImGuiKey_Enter );
    TEST_ASSERT ( !fr.op_msgid && !s_qd.dlg.replace.open, "Enter cancels" );
    TEST_ASSERT_EQ_INT ( s_qd.dlg.replace.row, -1 );
    TEST_ASSERT_EQ_INT ( (int) s_doc.revision, (int) rev );
    (void) mzdisk_fs_remove ( path );
    (void) rmdir ( dir );
    return 0;
}


/**
 * @brief Hromadný Get v režimu Ask (bug 2026-12-17-006): dotaz se kreslí, Skip nechá existující soubor
 *        a další se zapíše, Esc zbytek zruší.
 */
static int test_qd_bulk_get_ask_modal ( void )
{
    st_TEST_CTX t;
    TEST_ASSERT ( t.ok, "document" );
    char dir[256], a[512], b[512];
    TEST_ASSERT ( test_make_tmpdir ( dir, sizeof ( dir ), "pqg" ) != NULL, "tmpdir" );
    settle ();
    char name[PANEL_BULK_GET_NAME_MAX];
    panel_qd_host_file_name ( &s_qd.files[0], false, name, sizeof ( name ) );
    snprintf ( a, sizeof ( a ), "%s/%s", dir, name );
    panel_qd_host_file_name ( &s_qd.files[1], false, name, sizeof ( name ) );
    snprintf ( b, sizeof ( b ), "%s/%s", dir, name );
    FILE *f = mzdisk_fs_fopen ( a, "wb" );
    TEST_ASSERT ( f != NULL, "old file" );
    fclose ( f );

    s_cfg.export_dup_mode = MZDSK_EXPORT_DUP_ASK;
    s_qd.selected[0] = s_qd.selected[1] = true;
    for ( int round = 0; round < 2; round++ ) {
        /* stav, ve kterém Get čeká na první soubor */
        st_PANEL_BULK_GET *g = &s_qd.bulk_get;
        memset ( g, 0, sizeof ( *g ) );
        g->active = g->ask_pending = true;
        g->override_mode = -1;
        snprintf ( g->dirpath, sizeof ( g->dirpath ), "%s", dir );
        snprintf ( g->conflict_path, sizeof ( g->conflict_path ), "%s", a );
        settle ();
        TEST_ASSERT ( g->active && g->ask_pending, "question waits" );
        st_PANEL_QD_FRAME fr;
        if ( round == 0 ) {
            fr = qd_frame ( ImGuiKey_Escape );
        } else {
            (void) qd_frame ( ImGuiKey_RightArrow );
            settle ();
            fr = qd_frame ( ImGuiKey_Enter );
            for ( int i = 0; i < 3 && !fr.op_msgid; i++ ) fr = qd_frame ( ImGuiKey_None );
        }
        TEST_ASSERT ( !g->active && !g->ask_pending, "finished" );
        /* zrušený Get nic nezapsal, neohlásí se jako úspěch */
        if ( round == 0 ) TEST_ASSERT ( !fr.op_msgid, "cancelled Get is not reported" );
        else TEST_ASSERT ( fr.op_msgid && fr.ok && !fr.wrote, "Get reported" );
        long long sec, nsec, size = -1;
        TEST_ASSERT ( mzdisk_fs_stat ( a, &sec, &nsec, &size ) && size == 0, "existing file untouched" );
        TEST_ASSERT_EQ_INT ( mzdisk_fs_stat ( b, &sec, &nsec, &size ) ? 1 : 0, round );
    }
    s_cfg.export_dup_mode = MZDSK_EXPORT_DUP_RENAME;
    (void) mzdisk_fs_remove ( a );
    (void) mzdisk_fs_remove ( b );
    (void) rmdir ( dir );
    return 0;
}


int main ( void )
{
    /* MZF pro Replace se čte přes paměťový driver */
    memory_driver_init ();
    TEST_INIT ();

    RUN_TEST ( test_qd_drag_label_follows_ctrl );
    RUN_TEST ( test_qd_order_modal_keys );
    RUN_TEST ( test_qd_order_scrolls_to_selected );
    RUN_TEST ( test_qd_order_fits_low_window );
    RUN_TEST ( test_qd_raw_modal_submits );
    RUN_TEST ( test_qd_mzt_import_counts );
    RUN_TEST ( test_qd_replace_enter_cancels );
    RUN_TEST ( test_qd_bulk_get_ask_modal );

    TEST_SUMMARY ();
}
