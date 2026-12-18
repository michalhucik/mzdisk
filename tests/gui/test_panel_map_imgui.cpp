/**
 * @file test_panel_map_imgui.cpp
 * @brief Headless testy render vrstvy Block Map (panel_map_render()): klávesy výběru a "Show in Directory".
 *
 * Šipky nahoru a dolů mění vybraný soubor, Enter vrátí
 * PANEL_MAP_ACTION_SHOW_IN_DIR, Esc výběr zruší; s otevřeným modálem
 * vrstvy dialogů klávesy nefungují.
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_panel_dir_imgui.cpp). Model mapy se skládá ručně (CP/M, 40 bloků,
 * tři soubory) bez disku; panel_map_render() dostane disc NULL. Každý
 * snímek kreslí okno "panel" na (100, 100) velikosti plochy panelu při
 * 1280 x 800 (1047 x 682), v prvním snímku mu dá fokus. Klávesa se stiskne
 * před snímkem a uvolní po něm (io.AddKeyEvent) a přichází až po
 * TEST_SETTLE_FRAMES snímcích, aby se ustálil fokus okna i otevřený modál.
 */

#include <string.h>
#include <stdio.h>

#include "test_framework.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/imgui/imgui_internal.h"
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/ui_form.h"
#include "mzdisk/libs/uikit/ui_scale.h"

#include "dialogs.h"
#include "dialogs_imgui.h"

extern "C" {
#include "panels/panel_map.h"
#include "panels/panel_fsmz.h"
}

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/** @brief Počet snímků bez klávesy před stiskem (fokus okna, otevření modálu). */
#define TEST_SETTLE_FRAMES 3


/**
 * @brief Náhrada buňky jména FSMZ z panel_fsmz_imgui.cpp (test kreslí jen CP/M, render ji nevolá).
 *
 * Test nelinkuje FSMZ panel (souborové dialogy, drag and drop);
 * panel_map_imgui.cpp na funkci jen odkazuje.
 *
 * @param mz_name Nepoužito.
 * @param charset Nepoužito.
 */
extern "C" void panel_fsmz_name_cell_raw ( const char *mz_name, int charset )
{
    (void) mz_name;
    (void) charset;
}


/**
 * @brief Náhrada převodu jména FSMZ z panel_fsmz.c (test kreslí jen CP/M, render ji nevolá).
 *
 * @param mz_name  Nepoužito.
 * @param charset  Nepoužito.
 * @param out      Výstup (prázdný řetězec).
 * @param out_size Velikost výstupu.
 */
extern "C" void panel_fsmz_mzname_utf8 ( const char *mz_name, int charset, char *out, int out_size )
{
    (void) mz_name;
    (void) charset;
    if ( out && out_size > 0 ) out[0] = '\0';
}


/** @brief Model mapy testu (velký, proto statický). */
static st_PANEL_MAP_DATA s_data;


/**
 * @brief Složí model CP/M: 40 bloků, bloky 0-1 adresář, A.COM 2-4, B.COM 5-6, C.COM 7, zbytek volný.
 * @post Bez výběru (sel_file == -1).
 */
static void make_data ( void )
{
    memset ( &s_data, 0, sizeof ( s_data ) );
    s_data.is_loaded = true;
    s_data.fs_type = MZDSK_FS_CPM;
    s_data.block_count = 40;
    s_data.block_size = 2048;
    s_data.system_tracks = 4;
    for ( int b = 0; b < s_data.block_count; b++ ) {
        s_data.blocks[b] = MAP_BLOCK_FREE;
        s_data.owner[b] = PANEL_MAP_OWNER_NONE;
    }
    s_data.blocks[0] = MAP_BLOCK_DIR;
    s_data.blocks[1] = MAP_BLOCK_DIR;
    const char *names[3] = { "A.COM", "B.COM", "C.COM" };
    const int first[3] = { 2, 5, 7 };
    const int len[3] = { 3, 2, 1 };
    for ( int f = 0; f < 3; f++ ) {
        st_PANEL_MAP_FILE *pf = &s_data.files[f];
        snprintf ( pf->key.name, sizeof ( pf->key.name ), "%s", names[f] );
        pf->key.user = 0;
        pf->key.id = -1;
        pf->blocks = len[f];
        pf->fragments = 1;
        pf->first_block = first[f];
        pf->color = f;
        for ( int b = first[f]; b < first[f] + len[f]; b++ ) {
            s_data.blocks[b] = MAP_BLOCK_FILE;
            s_data.owner[b] = (int16_t) f;
        }
    }
    s_data.file_total = 3;
    s_data.counts[MAP_BLOCK_DIR] = 2;
    s_data.counts[MAP_BLOCK_FILE] = 6;
    s_data.counts[MAP_BLOCK_FREE] = 32;
    panel_map_clear_selection ( &s_data );
}


/**
 * @brief Vytvoří headless kontext ImGui jako aplikace: písma uikit, měřítko 1,0, navigace klávesnicí.
 * @return Nový kontext (aktuální); zruší ho st_TEST_CTX.
 */
static ImGuiContext *ctx_create ( void )
{
    ImGuiContext *ctx = ImGui::CreateContext ();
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
    return ctx;
}


/**
 * @brief Headless kontext ImGui testu s úklidem i při selhání assertu.
 *
 * @invariant ctx == NULL právě po destroy().
 */
struct st_TEST_CTX {
    ImGuiContext *ctx; /**< Kontext z ctx_create(); NULL = už zrušený. */

    /** @brief Vytvoří kontext (stane se aktuálním). */
    st_TEST_CTX () : ctx ( ctx_create () ) {}

    /** @brief Zruší kontext, pokud ještě existuje. */
    ~st_TEST_CTX () { destroy (); }

    /** @brief Zruší kontext; opakované volání nic nedělá. */
    void destroy ( void )
    {
        if ( ctx ) {
            ImGui::DestroyContext ( ctx );
            ctx = NULL;
        }
    }

    st_TEST_CTX ( const st_TEST_CTX & ) = delete;
    st_TEST_CTX &operator= ( const st_TEST_CTX & ) = delete;
};


/**
 * @brief Jeden snímek s oknem "panel" (v prvním snímku dostane fokus); kreslí extra a mapu.
 *
 * @param first true = první snímek testu (okno dostane fokus).
 * @param key   Klávesa stisknutá v tomto snímku; ImGuiKey_None = žádná.
 * @param extra Tělo kreslené v okně před mapou (modál).
 * @return Výsledek panel_map_render() v tomto snímku.
 */
template <typename F> static en_PANEL_MAP_ACTION map_frame ( bool first, ImGuiKey key, F extra )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, true );
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( 1047.0f, 682.0f ) );
    if ( first ) ImGui::SetNextWindowFocus ();
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
    extra ( first );
    const en_PANEL_MAP_ACTION r = panel_map_render ( &s_data, NULL, 0 );
    ImGui::End ();
    ImGui::Render ();
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, false );
    return r;
}


/**
 * @brief Ustálí okno (TEST_SETTLE_FRAMES snímků bez klávesy), pak jeden snímek se stiskem.
 * @param key   Klávesa.
 * @param extra Tělo kreslené v okně před mapou.
 * @return Výsledek panel_map_render() ve snímku se stiskem.
 */
template <typename F> static en_PANEL_MAP_ACTION press ( ImGuiKey key, F extra )
{
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) (void) map_frame ( i == 0, ImGuiKey_None, extra );
    return map_frame ( false, key, extra );
}


/** @brief Stisk klávesy bez dalšího obsahu okna. */
static en_PANEL_MAP_ACTION press ( ImGuiKey key )
{
    return press ( key, [] ( bool ) {} );
}


/** @brief Po přepnutí panelu klávesou šipky a Enter nestisknou tlačítko nad mapou (bug 2026-12-17-024). */
static int test_map_keys_not_to_toolbar ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    static int pressed;
    pressed = 0;
    auto toolbar = [] ( bool ) { if ( ImGui::Button ( "Open" ) ) pressed++; };
    (void) press ( ImGuiKey_DownArrow, toolbar );
    (void) map_frame ( false, ImGuiKey_None, toolbar );
    const en_PANEL_MAP_ACTION r = map_frame ( false, ImGuiKey_Enter, toolbar );
    for ( int i = 0; i < 3; i++ ) (void) map_frame ( false, ImGuiKey_None, toolbar );
    TEST_ASSERT_EQ_INT ( s_data.sel_file, 0 );
    TEST_ASSERT_EQ_INT ( r, PANEL_MAP_ACTION_SHOW_IN_DIR );
    TEST_ASSERT_EQ_INT ( pressed, 0 );
    return 0;
}


/** @brief Šipka dolů bez výběru vybere první soubor, další dolů druhý, nahoru zpět první. */
static int test_map_keys_arrows_change_selection ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    const en_PANEL_MAP_ACTION r = press ( ImGuiKey_DownArrow );
    TEST_ASSERT_EQ_INT ( r, PANEL_MAP_ACTION_NONE );
    TEST_ASSERT_EQ_INT ( s_data.sel_file, 0 );
    /* uvolnění klávesy se zpracuje v samostatném snímku (fronta vstupu ImGui) */
    (void) map_frame ( false, ImGuiKey_None, [] ( bool ) {} );
    (void) map_frame ( false, ImGuiKey_DownArrow, [] ( bool ) {} );
    TEST_ASSERT_EQ_INT ( s_data.sel_file, 1 );
    TEST_ASSERT_EQ_INT ( s_data.sel_block, 5 );
    (void) map_frame ( false, ImGuiKey_None, [] ( bool ) {} );
    (void) map_frame ( false, ImGuiKey_UpArrow, [] ( bool ) {} );
    TEST_ASSERT_EQ_INT ( s_data.sel_file, 0 );
    ctx.destroy ();
    return 0;
}


/** @brief Enter s vybraným souborem vrátí SHOW_IN_DIR a výběr nezmění; bez výběru NONE. */
static int test_map_enter_returns_show_in_dir ( void )
{
    {
        st_TEST_CTX ctx;
        make_data ();
        TEST_ASSERT ( panel_map_select_file ( &s_data, 1 ), "select B.COM" );
        const en_PANEL_MAP_ACTION r = press ( ImGuiKey_Enter );
        TEST_ASSERT_EQ_INT ( r, PANEL_MAP_ACTION_SHOW_IN_DIR );
        TEST_ASSERT ( s_data.has_selection, "selection kept" );
        TEST_ASSERT_EQ_STR ( s_data.selection.name, "B.COM" );
        ctx.destroy ();
    }
    {
        st_TEST_CTX ctx;
        make_data ();
        const en_PANEL_MAP_ACTION r = press ( ImGuiKey_Enter );
        TEST_ASSERT_EQ_INT ( r, PANEL_MAP_ACTION_NONE );
        ctx.destroy ();
    }
    return 0;
}


/** @brief Esc zruší výběr souboru. */
static int test_map_esc_clears_selection ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    TEST_ASSERT ( panel_map_select_file ( &s_data, 2 ), "select C.COM" );
    const en_PANEL_MAP_ACTION r = press ( ImGuiKey_Escape );
    TEST_ASSERT_EQ_INT ( r, PANEL_MAP_ACTION_NONE );
    TEST_ASSERT ( !s_data.has_selection, "cleared" );
    TEST_ASSERT_EQ_INT ( s_data.sel_file, -1 );
    ctx.destroy ();
    return 0;
}


/** @brief S otevřeným modálem (potvrzení vrstvy dialogů) šipky, Enter ani Esc výběr nemění. */
static int test_map_keys_ignored_in_modal ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    TEST_ASSERT ( panel_map_select_file ( &s_data, 1 ), "select B.COM" );
    static bool open;
    open = true;
    st_MZDISK_DLG_CONFIRM c;
    memset ( &c, 0, sizeof ( c ) );
    c.title = "Delete";
    c.text = "Delete files?";
    c.confirm_label = "Delete##test_del";
    c.destructive = true;
    bool still_open = false;
    auto modal = [&] ( bool ) {
        (void) mzdisk_dlg_confirm ( "del", &open, &c );
        still_open = open;
    };
    en_PANEL_MAP_ACTION r = press ( ImGuiKey_DownArrow, modal );
    TEST_ASSERT ( still_open, "modal is open" );
    TEST_ASSERT_EQ_INT ( r, PANEL_MAP_ACTION_NONE );
    TEST_ASSERT_EQ_INT ( s_data.sel_file, 1 );

    /* Esc patří modálu (zruší ho), výběr mapy zůstane */
    (void) map_frame ( false, ImGuiKey_None, modal );
    TEST_ASSERT ( still_open, "modal is open before Esc" );
    r = map_frame ( false, ImGuiKey_Escape, modal );
    TEST_ASSERT_EQ_INT ( r, PANEL_MAP_ACTION_NONE );
    TEST_ASSERT ( s_data.has_selection, "selection kept after Esc" );
    TEST_ASSERT_EQ_INT ( s_data.sel_file, 1 );

    /* Enter: modál znovu otevřený (Enter v potvrzení = Cancel) */
    open = true;
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) (void) map_frame ( false, ImGuiKey_None, modal );
    TEST_ASSERT ( still_open, "modal is open before Enter" );
    r = map_frame ( false, ImGuiKey_Enter, modal );
    TEST_ASSERT_EQ_INT ( r, PANEL_MAP_ACTION_NONE );
    ctx.destroy ();
    TEST_ASSERT ( s_data.has_selection, "selection kept" );
    TEST_ASSERT_EQ_INT ( s_data.sel_file, 1 );
    return 0;
}


/** @brief Fokus má jiné okno: šipka v okně mapy výběr nemění. */
static int test_map_keys_unfocused_window ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    auto frame = [&] ( bool first, ImGuiKey key ) {
        ImGuiIO &io = ImGui::GetIO ();
        io.DeltaTime = 1.0f / 60.0f;
        if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, true );
        ImGui::NewFrame ();
        ImGui::SetNextWindowPos ( ImVec2 ( 10.0f, 10.0f ) );
        ImGui::SetNextWindowSize ( ImVec2 ( 900.0f, 600.0f ) );
        ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
        (void) panel_map_render ( &s_data, NULL, 0 );
        ImGui::End ();
        ImGui::SetNextWindowPos ( ImVec2 ( 950.0f, 10.0f ) );
        ImGui::SetNextWindowSize ( ImVec2 ( 300.0f, 300.0f ) );
        if ( first ) ImGui::SetNextWindowFocus ();
        ImGui::Begin ( "other", NULL, ImGuiWindowFlags_NoSavedSettings );
        ImGui::End ();
        ImGui::Render ();
        if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, false );
    };
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) frame ( i == 0, ImGuiKey_None );
    frame ( false, ImGuiKey_DownArrow );
    ctx.destroy ();
    TEST_ASSERT ( !s_data.has_selection, "no selection from unfocused window" );
    return 0;
}


int main ( void )
{
    TEST_INIT ();

    RUN_TEST ( test_map_keys_not_to_toolbar );
    RUN_TEST ( test_map_keys_arrows_change_selection );
    RUN_TEST ( test_map_enter_returns_show_in_dir );
    RUN_TEST ( test_map_esc_clears_selection );
    RUN_TEST ( test_map_keys_ignored_in_modal );
    RUN_TEST ( test_map_keys_unfocused_window );

    TEST_SUMMARY ();
}
