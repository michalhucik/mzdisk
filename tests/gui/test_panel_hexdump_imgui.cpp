/**
 * @file test_panel_hexdump_imgui.cpp
 * @brief Headless testy render vrstvy Hexdumpu (panel_hexdump_render()): inspektor, klávesy, Write, #41 a lišta.
 *
 * Ověřuje:
 * - výška inspektoru `##hex_inspector` je stejná s platným kurzorem
 *   i při chybě čtení (K11: řádky CURSOR a VALUE se nemění);
 * - úzká plocha (okno 880 px) inspektor nemá, široká (1280 px) ano;
 * - klávesy neplatí pod modálem vrstvy dialogů ani bez fokusu okna;
 * - Ctrl+Enter zapíše editaci na disk (dvakrát po sobě);
 * - Save s neuloženou editací otevře #41 a Discard vrátí save_request (Save Copy As 3);
 * - lišta při ploše okna 880 px v editaci: všech 9 funkčních prvků
 *   nakreslených a v okně (akce na druhém řádku), přepínač inspektoru
 *   celý (pre-flight N14, ruling úzké lišty);
 * - šipky, PgDn a Tab mimo editaci obslouží jen model, navigace ImGui
 *   nedostane fokus (NavId zůstane 0) a sektor se posune jen jednou (M8);
 * - lišta při 1280 px v en: text pozice na liště v prohlížení i editaci
 *   (pořadí zkracování N1 dávky D6), Edit, Get a Put na stejném x;
 * - změněný bajt pod kurzorem editace má jantarové podtržení (V02 D6);
 * - #41 u čekajícího Open (M4 D6): Write zapíše, hlásí wrote, vrátí
 *   replace_request 1 a modál zavře; Discard editaci zahodí bez zápisu;
 * - #41 u čekajícího zavření a ukončení (bug 2026-12-13-002): tři tlačítka,
 *   Write u zavření vrátí replace_request 3, Discard u ukončení 4 bez zápisu;
 * - editace se změnou a odloženým přepočtem má pruh upozornění pod lištou
 *   a mezerou 16 px, bez odloženého přepočtu ne (M3 D6).
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_panel_geometry_imgui.cpp). Disk je skutečný FSMZ v paměti
 * (gui/fx_disk.h). Každý snímek kreslí okno "panel" na (100, 100)
 * velikosti plochy panelu při 1280 x 800 (1047 x 682), nebo užší (plocha
 * panelu při okně 880 px: 647 x 682), v prvním snímku mu dá fokus.
 * Klávesa i tlačítko myši se stisknou před snímkem a uvolní po něm.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include <stdio.h>
#include <math.h>

#include "test_framework.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/imgui/imgui_internal.h"
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/ui_form.h"
#include "mzdisk/libs/uikit/ui_scale.h"
#include "mzdisk/libs/uikit/ui_table_tool.h"
#include "mzdisk/libs/uikit/ui_tokens.h"

#include <locale.h>

#include "i18n.h"
#include "dialogs.h"
#include "dialogs_imgui.h"
#include "panels/panel_hexdump_imgui.h"
#include "panels/panel_dir_imgui.h"

extern "C" {
#include "panels/panel_hexdump.h"
#include "panels/panel_raw_io.h"
#include "libs/dsk/dsk_tools.h"
#include "gui/fx_disk.h"
}

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif

/* přepínač jazyka (test_use_lang()) a kontrola MZDISK_TEST_LOCALE_DIR */
#include "gui/test_lang.h"


/** @brief Počet snímků bez klávesy před stiskem (fokus okna, otevření modálu, šířka pravé skupiny lišty). */
#define TEST_SETTLE_FRAMES 3

/** @brief Šířka plochy panelu při okně 1280 px (logické px). */
#define TEST_PANEL_W_WIDE 1047.0f

/** @brief Šířka plochy panelu při okně 880 px (1280 - 1047 = 233 px rámu aplikace). */
#define TEST_PANEL_W_NARROW 647.0f

/** @brief Výška plochy panelu při okně 800 px. */
#define TEST_PANEL_H 682.0f

/** @brief Výchozí poloha myši: mimo okno panelu (žádná bublina ani klik do pohledu). */
#define TEST_MOUSE_AWAY ImVec2 ( 5.0f, 5.0f )


/**
 * @brief Náhrada buňky jména FSMZ z panel_fsmz.c (Hexdump ji nevolá; panel_map_imgui.cpp, odkud
 *        se bere panel_map_draw_caption() a panel_map_rgb(), na funkci jen odkazuje).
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
 * @brief Náhrada převodu jména FSMZ z panel_fsmz.c (Hexdump ji nevolá, jen odkaz z panel_map_imgui.cpp).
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


/** @brief Disk testu (FSMZ v paměti). */
static st_FX s_fx;

/** @brief Model Hexdumpu testu (velký, proto statický). */
static st_PANEL_HEXDUMP_DATA s_hd;

/** @brief Chybový modál session testu. */
static st_MZDISK_ERROR_DIALOG s_err;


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
 * @brief Headless kontext ImGui a disk testu s úklidem i při selhání assertu.
 *
 * Konstruktor vytvoří kontext, otevře FSMZ disk a inicializuje model
 * Hexdumpu (stopa 0, sektor 1); destruktor obojí uvolní.
 *
 * @invariant ctx == NULL právě po destroy().
 */
struct st_TEST_CTX {
    ImGuiContext *ctx; /**< Kontext z ctx_create(); NULL = už zrušený. */
    bool disk_ok;      /**< Disk se otevřel (fx_open() == 0). */

    /**
     * @brief Vytvoří kontext (stane se aktuálním), otevře disk a model.
     * @param kind Druh disku (výchozí FSMZ).
     */
    explicit st_TEST_CTX ( en_FX_KIND kind = FX_FSMZ ) : ctx ( ctx_create () ), disk_ok ( false )
    {
        memset ( &s_err, 0, sizeof ( s_err ) );
        memset ( &s_fx, 0, sizeof ( s_fx ) );
        disk_ok = ( fx_open ( &s_fx, kind ) == 0 );
        if ( disk_ok ) panel_hexdump_init ( &s_hd, &s_fx.disc );
    }

    /** @brief Zruší kontext a zavře disk. */
    ~st_TEST_CTX () { destroy (); fx_close ( &s_fx ); }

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
 * @brief Vstup jednoho snímku testu.
 */
typedef struct st_FRAME_IN {
    bool first;         /**< První snímek testu (okno "panel" dostane fokus). */
    ImGuiKey key;       /**< Klávesa stisknutá v tomto snímku; ImGuiKey_None = žádná. */
    bool ctrl;          /**< Se stiskem klávesy držet Ctrl. */
    float width;        /**< Šířka okna "panel"; 0 = TEST_PANEL_W_WIDE. */
    ImVec2 mouse;       /**< Poloha myši; x < 0 = TEST_MOUSE_AWAY. */
    bool click;         /**< Stisk levého tlačítka myši v poloze mouse (uvolní se po snímku). */
    bool focus_other;   /**< Fokus dostane jiné okno ("other"), ne panel. */
    float wheel;        /**< Kolečko myši v poloze mouse (kladné = nahoru, se Shiftem doleva); 0 = nic. */
} st_FRAME_IN;


/** @brief Výchozí vstup snímku (bez klávesy, široké okno, myš mimo). */
static st_FRAME_IN in_default ( void )
{
    st_FRAME_IN in;
    in.first = false;
    in.key = ImGuiKey_None;
    in.ctrl = false;
    in.width = 0.0f;
    in.mouse = ImVec2 ( -1.0f, -1.0f );
    in.click = false;
    in.focus_other = false;
    in.wheel = 0.0f;
    return in;
}


/**
 * @brief Jeden snímek s oknem "panel": kreslí extra a pak panel Hexdump.
 *
 * @param in    Vstup snímku.
 * @param extra Tělo kreslené v okně před panelem (modál).
 * @return Výsledek snímku panel_hexdump_render().
 */
template <typename F> static st_PANEL_HEXDUMP_FRAME hex_frame ( const st_FRAME_IN &in, F extra )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    const ImVec2 m = ( in.mouse.x < 0.0f ) ? TEST_MOUSE_AWAY : in.mouse;
    io.AddMousePosEvent ( m.x, m.y );
    if ( in.ctrl ) io.AddKeyEvent ( ImGuiMod_Ctrl, true );
    if ( in.key != ImGuiKey_None ) io.AddKeyEvent ( in.key, true );
    if ( in.click ) io.AddMouseButtonEvent ( ImGuiMouseButton_Left, true );
    if ( in.wheel != 0.0f ) io.AddMouseWheelEvent ( 0.0f, in.wheel );
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( in.width > 0.0f ? in.width : TEST_PANEL_W_WIDE, TEST_PANEL_H ) );
    if ( in.first && !in.focus_other ) ImGui::SetNextWindowFocus ();
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
    extra ();
    const st_PANEL_HEXDUMP_FRAME fr = panel_hexdump_render ( &s_hd, &s_fx.disc, &s_fx.detect, NULL, false, &s_err );
    ImGui::End ();
    if ( in.focus_other ) {
        ImGui::SetNextWindowPos ( ImVec2 ( 1200.0f, 10.0f ) );
        ImGui::SetNextWindowSize ( ImVec2 ( 60.0f, 60.0f ) );
        if ( in.first ) ImGui::SetNextWindowFocus ();
        ImGui::Begin ( "other", NULL, ImGuiWindowFlags_NoSavedSettings );
        ImGui::End ();
    }
    ImGui::Render ();
    if ( in.key != ImGuiKey_None ) io.AddKeyEvent ( in.key, false );
    if ( in.ctrl ) io.AddKeyEvent ( ImGuiMod_Ctrl, false );
    if ( in.click ) io.AddMouseButtonEvent ( ImGuiMouseButton_Left, false );
    return fr;
}


/** @brief Snímek bez dalšího obsahu okna. */
static st_PANEL_HEXDUMP_FRAME hex_frame ( const st_FRAME_IN &in )
{
    return hex_frame ( in, [] () {} );
}


/**
 * @brief Ustálí okno: TEST_SETTLE_FRAMES snímků bez klávesy, v prvním fokus panelu.
 * @param width Šířka okna "panel"; 0 = široké.
 */
static void settle ( float width )
{
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) {
        st_FRAME_IN in = in_default ();
        in.first = ( i == 0 );
        in.width = width;
        (void) hex_frame ( in );
    }
}


/**
 * @brief Snímek se stiskem klávesy a jeden snímek po něm.
 * @param key  Klávesa.
 * @param ctrl Držet Ctrl.
 * @return Výsledek snímku se stiskem.
 */
static st_PANEL_HEXDUMP_FRAME press ( ImGuiKey key, bool ctrl )
{
    st_FRAME_IN in = in_default ();
    in.key = key;
    in.ctrl = ctrl;
    const st_PANEL_HEXDUMP_FRAME fr = hex_frame ( in );
    (void) hex_frame ( in_default () );
    return fr;
}


/**
 * @brief Najde aktivní dětské okno, jehož jméno obsahuje @p part (ImGui skládá "rodič/jméno_ID").
 * @param part Část jména.
 * @return Okno nakreslené v posledním snímku, nebo NULL.
 */
static ImGuiWindow *find_child ( const char *part )
{
    ImGuiContext &g = *GImGui;
    for ( int i = 0; i < g.Windows.Size; i++ ) {
        if ( strstr ( g.Windows[i]->Name, part ) && g.Windows[i]->Active ) return g.Windows[i];
    }
    return NULL;
}


/**
 * @brief Přečte bajt sektoru z disku (druhý model, bez inverze).
 * @param track  Stopa.
 * @param sector Sektor.
 * @param off    Offset v sektoru.
 * @return Bajt, jak je uložený na disku; -1 při chybě čtení.
 */
static int disk_byte ( uint16_t track, uint16_t sector, int off )
{
    static st_PANEL_HEXDUMP_DATA other;
    panel_hexdump_init ( &other, &s_fx.disc );
    st_HEXDUMP_NAV nav;
    memset ( &nav, 0, sizeof ( nav ) );
    nav.kind = HEXDUMP_NAV_GOTO;
    nav.track = track;
    nav.sector = sector;
    (void) panel_hexdump_navigate ( &other, &s_fx.disc, &nav );
    if ( !other.is_loaded || off >= (int) other.data_size ) return -1;
    return other.data[off];
}


/** @brief Výška inspektoru je stejná s platným kurzorem i při chybě čtení (K11). */
static int test_hex_inspector_height_stable ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    ImGuiWindow *w = find_child ( "##hex_inspector" );
    TEST_ASSERT_NOT_NULL ( w );
    const float h_valid = w->ContentSize.y;

    /* chyba čtení: data chybí, kurzor neplatný */
    s_hd.read_error = true;
    s_hd.is_loaded = false;
    s_hd.data_size = 0;
    settle ( 0.0f );
    w = find_child ( "##hex_inspector" );
    TEST_ASSERT_NOT_NULL ( w );
    const float h_error = w->ContentSize.y;
    ctx.destroy ();

    char msg[96];
    snprintf ( msg, sizeof ( msg ), "inspector content %.0f px valid, %.0f px read error", (double) h_valid, (double) h_error );
    TEST_ASSERT ( h_valid > 300.0f && h_valid == h_error, msg );
    return 0;
}


/** @brief Plocha okna 880 px inspektor nemá, 1280 px ano (inspector_on zůstává). */
static int test_hex_inspector_hidden_narrow ( void )
{
    bool wide = false, narrow = false;
    {
        st_TEST_CTX ctx;
        TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
        settle ( TEST_PANEL_W_WIDE );
        wide = find_child ( "##hex_inspector" ) != NULL;
    }
    {
        st_TEST_CTX ctx;
        TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
        settle ( TEST_PANEL_W_NARROW );
        narrow = find_child ( "##hex_inspector" ) != NULL;
    }
    TEST_ASSERT ( wide, "inspector shown at 1280 px" );
    TEST_ASSERT ( !narrow, "inspector hidden at 880 px" );
    TEST_ASSERT ( s_hd.inspector_on, "user choice kept" );
    return 0;
}


/** @brief S otevřeným modálem vrstvy dialogů šipka kurzor nepohne. */
static int test_hex_keys_ignored_in_modal ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    static bool open;
    open = true;
    st_MZDISK_DLG_CONFIRM c;
    memset ( &c, 0, sizeof ( c ) );
    c.title = "Delete";
    c.text = "Delete files?";
    c.confirm_label = "Delete##test_del";
    c.destructive = true;
    bool still_open = false;
    auto modal = [&] () {
        (void) mzdisk_dlg_confirm ( "del", &open, &c );
        still_open = open;
    };
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) {
        st_FRAME_IN in = in_default ();
        in.first = ( i == 0 );
        (void) hex_frame ( in, modal );
    }
    st_FRAME_IN in = in_default ();
    in.key = ImGuiKey_RightArrow;
    (void) hex_frame ( in, modal );
    ctx.destroy ();
    TEST_ASSERT ( still_open, "modal is open" );
    TEST_ASSERT_EQ_INT ( s_hd.cursor_pos, 0 );
    return 0;
}


/** @brief Fokus má jiné okno: šipka kurzor nepohne. */
static int test_hex_keys_unfocused_window ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) {
        st_FRAME_IN in = in_default ();
        in.first = ( i == 0 );
        in.focus_other = true;
        (void) hex_frame ( in );
    }
    st_FRAME_IN in = in_default ();
    in.key = ImGuiKey_RightArrow;
    in.focus_other = true;
    (void) hex_frame ( in );
    ctx.destroy ();
    TEST_ASSERT_EQ_INT ( s_hd.cursor_pos, 0 );
    return 0;
}


/** @brief Ctrl+Enter v editaci zapíše změnu na disk; podruhé znovu (wrote v obou snímcích). */
static int test_hex_ctrl_enter_writes ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    bool wrote[2] = { false, false };
    int on_disk[2] = { -1, -1 };
    uint8_t want[2] = { 0, 0 };
    for ( int round = 0; round < 2; round++ ) {
        panel_hexdump_enter_edit ( &s_hd );
        want[round] = (uint8_t) ( s_hd.data[0x20 + round] ^ 0xA5 );
        s_hd.data[0x20 + round] = want[round];
        s_hd.edit_dirty = true;
        const st_PANEL_HEXDUMP_FRAME fr = press ( ImGuiKey_Enter, true );
        wrote[round] = fr.wrote && !fr.write_failed;
        on_disk[round] = disk_byte ( s_hd.track, s_hd.sector, 0x20 + round );
        (void) panel_hexdump_leave_edit ( &s_hd, &s_fx.disc );
    }
    ctx.destroy ();
    TEST_ASSERT ( wrote[0], "first Ctrl+Enter wrote" );
    TEST_ASSERT ( wrote[1], "second Ctrl+Enter wrote" );
    TEST_ASSERT_EQ_INT ( on_disk[0], want[0] );
    TEST_ASSERT_EQ_INT ( on_disk[1], want[1] );
    return 0;
}


/** @brief Tab v poli Track hodnotu převezme a pole opustí, sloupec editace nepřepne (bug 2026-12-17-019). */
static int test_hex_tab_commits_field ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    panel_hexdump_enter_edit ( &s_hd );
    settle ( 0.0f );
    const int before = s_hd.track;
    /* první textové pole lišty zleva = Track */
    ImGuiWindow *w = ImGui::FindWindowByName ( "panel" );
    TEST_ASSERT ( w != NULL, "panel window" );
    for ( float x = w->Pos.x + 4.0f; x < w->Pos.x + 600.0f && GImGui->ActiveId == 0; x += 8.0f ) {
        st_FRAME_IN in = in_default ();
        in.mouse = ImVec2 ( x, w->Pos.y + w->TitleBarHeight + w->WindowPadding.y + ui_px ( UI_CONTROL_H ) * 0.5f );
        (void) hex_frame ( in );
        if ( GImGui->HoveredId == 0 || GImGui->MouseCursor != ImGuiMouseCursor_TextInput ) continue;
        in.click = true;
        (void) hex_frame ( in );
        (void) hex_frame ( in_default () );
    }
    const bool active = GImGui->ActiveId != 0 && GImGui->InputTextState.ID == GImGui->ActiveId;
    ImGui::GetIO ().AddInputCharacter ( '7' );
    (void) hex_frame ( in_default () );
    const bool ascii = s_hd.cursor_in_ascii;
    (void) press ( ImGuiKey_Tab, false );
    for ( int i = 0; i < 3; i++ ) (void) hex_frame ( in_default () );
    const int after = s_hd.track;
    const bool left = GImGui->ActiveId == 0;
    const bool same_column = s_hd.cursor_in_ascii == ascii;
    ctx.destroy ();
    TEST_ASSERT ( active, "the Track field is active" );
    TEST_ASSERT ( before != 7, "fixture position" );
    TEST_ASSERT_EQ_INT ( after, 7 );
    TEST_ASSERT ( left, "Tab leaves the field" );
    TEST_ASSERT ( same_column, "the same Tab does not switch the column" );
    return 0;
}


/**
 * @brief Najde tlačítko modálu nejvíc vpravo v pruhu patičky (sondováním myší).
 * @param[out] pos Bod nad tlačítkem.
 * @return true = nalezeno.
 * @pre Modál je otevřený a ustálený.
 */
static bool find_footer_right_button ( ImVec2 *pos )
{
    ImGuiWindow *modal = ImGui::GetTopMostPopupModal ();
    if ( !modal ) return false;
    const ImRect r = modal->Rect ();
    for ( float y = r.Max.y - 4.0f; y > r.Max.y - 80.0f; y -= 4.0f ) {
        for ( float x = r.Max.x - 4.0f; x > r.Min.x; x -= 8.0f ) {
            st_FRAME_IN in = in_default ();
            in.mouse = ImVec2 ( x, y );
            (void) hex_frame ( in );
            ImGuiContext &g = *GImGui;
            if ( g.HoveredId != 0 && g.HoveredWindow == modal ) {
                *pos = ImVec2 ( x, y );
                return true;
            }
        }
    }
    return false;
}


/**
 * @brief Save Copy As s neuloženou editací (finální review M1): #41, Discard zahodí editaci a vrátí save_request 3.
 */
static int test_hex_pending_save_copy_discard_requests_copy ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    panel_hexdump_enter_edit ( &s_hd );
    s_hd.data[0x30] = (uint8_t) ( s_hd.data[0x30] ^ 0xFF );
    s_hd.edit_dirty = true;
    const bool asked = panel_hexdump_request_save_copy ( &s_hd );
    settle ( 0.0f );
    const bool modal_open = ImGui::GetTopMostPopupModal () != NULL;
    ImVec2 p ( 0.0f, 0.0f );
    const bool found = find_footer_right_button ( &p );
    int save_request = 0;
    if ( found ) {
        st_FRAME_IN in = in_default ();
        in.mouse = p;
        in.click = true;
        save_request = hex_frame ( in ).save_request;
        if ( save_request == 0 ) save_request = hex_frame ( in_default () ).save_request;
    }
    const bool edit_after = s_hd.edit_mode;
    ctx.destroy ();
    TEST_ASSERT ( asked, "request_save_copy asks while editing" );
    TEST_ASSERT ( modal_open, "#41 open" );
    TEST_ASSERT ( found, "Discard button found" );
    TEST_ASSERT_EQ_INT ( save_request, 3 );
    TEST_ASSERT ( !edit_after, "edit discarded" );
    return 0;
}


/** @brief Save s neuloženou editací: #41, Discard zahodí editaci a vrátí save_request 1. */
static int test_hex_pending_save_discard_requests_save ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    panel_hexdump_enter_edit ( &s_hd );
    s_hd.data[0x30] = (uint8_t) ( s_hd.data[0x30] ^ 0xFF );
    s_hd.edit_dirty = true;
    const bool asked = panel_hexdump_request_save ( &s_hd, false );
    settle ( 0.0f );
    const bool modal_open = ImGui::GetTopMostPopupModal () != NULL;
    ImVec2 p ( 0.0f, 0.0f );
    const bool found = find_footer_right_button ( &p );
    int save_request = 0;
    if ( found ) {
        st_FRAME_IN in = in_default ();
        in.mouse = p;
        in.click = true;
        save_request = hex_frame ( in ).save_request;
        if ( save_request == 0 ) save_request = hex_frame ( in_default () ).save_request;
    }
    const bool edit_after = s_hd.edit_mode;
    ctx.destroy ();
    TEST_ASSERT ( asked, "request_save asks while editing" );
    TEST_ASSERT ( modal_open, "#41 open" );
    TEST_ASSERT ( found, "Discard button found" );
    TEST_ASSERT_EQ_INT ( save_request, 1 );
    TEST_ASSERT ( !edit_after, "edit discarded" );
    return 0;
}


/**
 * @brief Lišta při ploše okna 880 px v editaci: všechny prvky v okně, nic skryté, přepínač celý (N14, ruling úzké lišty).
 *
 * V editaci se změnami má lišta 9 funkčních prvků: segment, 2 steppery,
 * Edit, Revert, Write, Get, Put a přepínač inspektoru.
 */
static int test_hex_toolbar_fits_narrow_edit ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    panel_hexdump_enter_edit ( &s_hd );
    s_hd.data[0x10] = (uint8_t) ( s_hd.data[0x10] ^ 0x5A );
    s_hd.edit_dirty = true;
    settle ( TEST_PANEL_W_NARROW );
    const st_PANEL_HEXDUMP_TEST_TOOLBAR n = panel_hexdump_imgui_test_toolbar ();
    settle ( TEST_PANEL_W_WIDE );
    const st_PANEL_HEXDUMP_TEST_TOOLBAR w = panel_hexdump_imgui_test_toolbar ();
    ctx.destroy ();

    char msg[224];
    snprintf ( msg, sizeof ( msg ), "880: rows %d, controls %d, items max %.0f, toggle %.0f..%.0f, content right %.0f, "
               "left end %.0f, right start %.0f, level %d",
               n.rows, n.controls, (double) n.items_max_x, (double) n.toggle_rect.x, (double) n.toggle_rect.z,
               (double) n.window_right_x, (double) n.left_end_x, (double) n.right_start_x, n.level );
    TEST_ASSERT ( n.frame >= 0, msg );
    TEST_ASSERT ( n.controls == 9, msg );
    TEST_ASSERT ( n.items_max_x <= n.window_right_x + 0.5f, msg );
    TEST_ASSERT ( n.toggle_rect.z <= n.window_right_x + 0.5f, msg );
    TEST_ASSERT ( n.toggle_rect.x >= n.right_start_x - 0.5f, msg );
    TEST_ASSERT ( n.left_end_x <= n.right_start_x - 16.0f + 0.5f, msg );
    TEST_ASSERT ( n.rows == 2 && n.level == 4, msg );
    snprintf ( msg, sizeof ( msg ), "1280: rows %d, controls %d, level %d, left end %.0f, right start %.0f",
               w.rows, w.controls, w.level, (double) w.left_end_x, (double) w.right_start_x );
    TEST_ASSERT ( w.rows == 1 && w.controls == 9 && w.level < 4, msg );
    TEST_ASSERT ( w.toggle_rect.z <= w.window_right_x + 0.5f && w.left_end_x <= w.right_start_x - 16.0f + 0.5f, msg );
    TEST_ASSERT ( w.items_max_x <= w.window_right_x + 0.5f, msg );
    return 0;
}


/**
 * @brief Přejde na stopu a sektor přes model (GOTO).
 * @param track  Stopa.
 * @param sector Sektor.
 * @return Výsledek panel_hexdump_navigate() (false i bez pohybu, tj. cíl je současná pozice).
 */
static bool goto_ts ( int track, int sector )
{
    st_HEXDUMP_NAV nav;
    memset ( &nav, 0, sizeof ( nav ) );
    nav.kind = HEXDUMP_NAV_GOTO;
    nav.track = track;
    nav.sector = sector;
    return panel_hexdump_navigate ( &s_hd, &s_fx.disc, &nav );
}


/**
 * @brief Porovná x Edit, Get a Put dvou záznamů lišty (+-0,5 px) a připíše výsledek do zprávy.
 * @param a    Výchozí záznam.
 * @param b    Porovnávaný záznam.
 * @param what Popis stavu b.
 * @param msg  Výstupní zpráva.
 * @param n    Velikost zprávy.
 * @return true = shodné.
 */
static bool same_tb_x ( const st_PANEL_HEXDUMP_TEST_TOOLBAR &a, const st_PANEL_HEXDUMP_TEST_TOOLBAR &b,
                        const char *what, char *msg, size_t n )
{
    snprintf ( msg, n, "%s: Edit %.1f/%.1f, Get %.1f/%.1f, Put %.1f/%.1f, level %d/%d, rows %d/%d", what,
               (double) a.edit_x, (double) b.edit_x, (double) a.get_x, (double) b.get_x, (double) a.put_x,
               (double) b.put_x, a.level, b.level, a.rows, b.rows );
    return a.edit_x > 0.0f && fabsf ( a.edit_x - b.edit_x ) < 0.5f && fabsf ( a.get_x - b.get_x ) < 0.5f
           && fabsf ( a.put_x - b.put_x ) < 0.5f;
}


/**
 * @brief Lišta v jedné šířce: Edit, Get a Put na stejném x ve stopě 0 i 1, v prohlížení i editaci (V01).
 * @param width     Šířka okna panelu.
 * @param need_info true = text pozice musí být na liště (ne v bublině) v prohlížení i v editaci se změnou (N1 D6).
 * @param level     Výstup (smí být NULL): úroveň zkracování lišty v posledním stavu (stopa 0, editace se změnou).
 * @param info_tip  Výstup (smí být NULL): text pozice v bublině v posledním stavu.
 * @return 0 = OK, 1 = selhání.
 */
static int toolbar_stable_at ( float width, bool need_info, int *level, bool *info_tip )
{
    st_TEST_CTX ctx ( FX_CPM_SD );
    TEST_ASSERT ( ctx.disk_ok, "CP/M SD disk opened" );
    char msg[256];

    /* stopa 0 (9 x 512 B), prohlížení; model začíná na T0/S1 (GOTO na stejné místo vrací false) */
    TEST_ASSERT ( s_hd.track == 0 && s_hd.sector == 1, "track 0" );
    settle ( width );
    const st_PANEL_HEXDUMP_TEST_TOOLBAR base = panel_hexdump_imgui_test_toolbar ();
    const uint16_t sectors0 = s_hd.max_sector;
    if ( need_info ) TEST_ASSERT ( !base.info_in_tip, "position text visible in view" );

    /* stopa 0, sektor 9 (jiná šířka číslice) */
    TEST_ASSERT ( goto_ts ( 0, 9 ), "track 0 sector 9" );
    settle ( width );
    TEST_ASSERT ( same_tb_x ( base, panel_hexdump_imgui_test_toolbar (), "track 0 sector 9", msg, sizeof ( msg ) ), msg );

    /* stopa 1 (boot stopa 16 x 256 B), prohlížení */
    TEST_ASSERT ( goto_ts ( 1, 16 ), "track 1" );
    snprintf ( msg, sizeof ( msg ), "track 0 has %u sectors, track 1 %u", (unsigned) sectors0, (unsigned) s_hd.max_sector );
    TEST_ASSERT ( sectors0 != s_hd.max_sector, msg );
    settle ( width );
    TEST_ASSERT ( same_tb_x ( base, panel_hexdump_imgui_test_toolbar (), "track 1 view", msg, sizeof ( msg ) ), msg );

    /* stopa 1, editace bez změn a se změnou (značka Modified) */
    panel_hexdump_enter_edit ( &s_hd );
    settle ( width );
    TEST_ASSERT ( same_tb_x ( base, panel_hexdump_imgui_test_toolbar (), "track 1 edit", msg, sizeof ( msg ) ), msg );
    s_hd.data[0x10] = (uint8_t) ( s_hd.data[0x10] ^ 0x5A );
    s_hd.edit_dirty = true;
    settle ( width );
    TEST_ASSERT ( same_tb_x ( base, panel_hexdump_imgui_test_toolbar (), "track 1 edit dirty", msg, sizeof ( msg ) ),
                  msg );
    if ( need_info ) TEST_ASSERT ( !panel_hexdump_imgui_test_toolbar ().info_in_tip, "position text visible in edit" );
    panel_hexdump_cancel_edit ( &s_hd );

    /* stopa 0, editace se změnou */
    TEST_ASSERT ( goto_ts ( 0, 1 ), "back to track 0" );
    panel_hexdump_enter_edit ( &s_hd );
    s_hd.data[0x10] = (uint8_t) ( s_hd.data[0x10] ^ 0x5A );
    s_hd.edit_dirty = true;
    settle ( width );
    const st_PANEL_HEXDUMP_TEST_TOOLBAR last = panel_hexdump_imgui_test_toolbar ();
    TEST_ASSERT ( same_tb_x ( base, last, "track 0 edit dirty", msg, sizeof ( msg ) ), msg );
    if ( need_info ) TEST_ASSERT ( !last.info_in_tip, "position text visible in edit with a change" );
    if ( level ) *level = last.level;
    if ( info_tip ) *info_tip = last.info_in_tip;
    ctx.destroy ();
    return 0;
}


/**
 * @brief V01 a N1: Edit, Get a Put mají stejné x v prohlížení i editaci a na stopě 0 i 1 (CP/M SD), v jednom řádku
 *        (okno 1280 px) i se zalomenou lištou (880 px), v en, de a uk (N6 re-review D5).
 *
 * N1 (rozhodnutí D6): v en při okně 1280 px zůstane text pozice na liště
 * v prohlížení i v editaci se změnou. V de a uk to spec nežádá (pre-flight
 * D6 H2): test u nich jen vypíše úroveň zkracování a umístění textu pozice.
 * de a uk potřebují přeložené .mo v locale/ (`make gui`); bez nich (např. CI bez GUI)
 * se jejich část přeskočí s poznámkou na výstupu a test ověří jen en.
 */
static int test_hex_toolbar_stable_edit_view ( void )
{
    static const struct { const char *lang; const char *track; } langs[] = {
        { "de", "Spur" },
        { "uk", "\xD0\x94\xD0\xBE\xD1\x80\xD1\x96\xD0\xB6\xD0\xBA\xD0\xB0" }, /* "Доріжка" */
    };
    st_TEST_LANG_GUARD guard;
    for ( unsigned i = 0; i < sizeof ( langs ) / sizeof ( langs[0] ); i++ ) {
        if ( !test_use_lang ( langs[i].lang ) || strcmp ( _ ( "Track" ), langs[i].track ) != 0 ) {
            printf ( "\n    note: %s translation not available, skipped", langs[i].lang );
            continue;
        }
        int level = -1;
        bool info_tip = false;
        const int wide = toolbar_stable_at ( TEST_PANEL_W_WIDE, false, &level, &info_tip );
        if ( !wide ) {
            printf ( "\n    %s at 1280 px: toolbar level %d, position text %s", langs[i].lang, level,
                     info_tip ? "in tooltip" : "visible" );
        }
        const int narrow = toolbar_stable_at ( TEST_PANEL_W_NARROW, false, NULL, NULL );
        if ( wide || narrow ) {
            printf ( "\n    language %s", langs[i].lang );
            return 1;
        }
    }
    TEST_ASSERT ( test_use_lang ( "en" ), "back to untranslated texts" );
    TEST_ASSERT ( strcmp ( _ ( "Track" ), "Track" ) == 0, "en texts untranslated" );
    TEST_ASSERT_EQ_INT ( toolbar_stable_at ( TEST_PANEL_W_WIDE, true, NULL, NULL ), 0 );
    TEST_ASSERT_EQ_INT ( toolbar_stable_at ( TEST_PANEL_W_NARROW, false, NULL, NULL ), 0 );
    return 0;
}


/**
 * @brief N2: v režimu Block s ID sektoru většími než počet sektorů (193 až 201) stojí Edit, Get a Put na stejném x.
 *
 * Poslední stopa CP/M SD (nejvíc číslic stopy) dostane ID 193..201
 * (3 číslice), model se znovu inicializuje (max_sector_id). Výchozí stav je
 * blok 0 od T0/S1 ("Sector 1"), porovnávaný blok 0 s originem na poslední
 * stopě a S193 ve fyzickém pořadí ("Track 159, Sector 193").
 *
 * @param width Šířka okna panelu.
 * @return 0 = OK, 1 = selhání.
 */
static int toolbar_stable_big_ids_at ( float width )
{
    st_TEST_CTX ctx ( FX_CPM_SD );
    TEST_ASSERT ( ctx.disk_ok, "CP/M SD disk opened" );
    const uint8_t ids[9] = { 193, 194, 195, 196, 197, 198, 199, 200, 201 };
    const uint8_t last = (uint8_t) s_hd.max_track;
    TEST_ASSERT ( last >= 100, "last track has 3 digits" );
    TEST_ASSERT_EQ_INT ( dsk_tools_set_sector_ids ( s_fx.disc.handler, last, ids, 9 ), EXIT_SUCCESS );
    panel_hexdump_init ( &s_hd, &s_fx.disc );
    char msg[256];

    st_HEXDUMP_NAV nav;
    memset ( &nav, 0, sizeof ( nav ) );
    nav.kind = HEXDUMP_NAV_MODE;
    nav.mode = HEXDUMP_ADDR_BLOCK;
    (void) panel_hexdump_navigate ( &s_hd, &s_fx.disc, &nav );
    TEST_ASSERT ( s_hd.addr_mode == HEXDUMP_ADDR_BLOCK, "block mode" );
    settle ( width );
    const st_PANEL_HEXDUMP_TEST_TOOLBAR base = panel_hexdump_imgui_test_toolbar ();

    st_HEXDUMP_BLOCK_CONFIG cfg = s_hd.block_config;
    cfg.origin_track = last;
    cfg.origin_sector = 193;
    cfg.sector_order = HEXDUMP_SECTOR_ORDER_PHYS;
    TEST_ASSERT ( panel_hexdump_set_block_config ( &s_hd, &s_fx.disc, &cfg ), "origin on the last track, S193" );
    uint16_t t = 0, sec = 0;
    TEST_ASSERT ( panel_hexdump_block_to_track_sector ( &s_hd, &s_fx.disc, &t, &sec ), "block 0 on disk" );
    TEST_ASSERT_EQ_INT ( sec, 193 );
    settle ( width );
    TEST_ASSERT ( same_tb_x ( base, panel_hexdump_imgui_test_toolbar (), "block 0 at sector 193", msg, sizeof ( msg ) ),
                  msg );
    ctx.destroy ();
    return 0;
}


/**
 * @brief N2 (M8 review dodatečné vlny): v režimu Track / Sector s ID sektoru 193 až 201 stojí Edit, Get a Put
 *        na stejném x při listování od T0/S1 přes poslední stopu.
 *
 * Disk bez FS (160 stop 9 x 512 B, `FX_NO_FS`), poslední stopa s ID 193..201. Výchozí stav T0/S1
 * ("(1/9, 512 B)"); pak Ctrl+PgDn z předposlední stopy na poslední (sektor s nejnižším ID 193) a PgDn
 * na 194 až 201 ("(201/9, 512 B)").
 *
 * @param width Šířka okna panelu.
 * @return 0 = OK, 1 = selhání.
 */
static int toolbar_stable_big_ids_ts_at ( float width )
{
    /* disk bez FS má všechny stopy 9 x 512 B: rezervu "(16/16, 256 B)" boot stopy CP/M (stejně široká
       jako "(201/9, 512 B)") nemá, takže test opravdu závisí na max_sector_id */
    st_TEST_CTX ctx ( FX_NO_FS );
    TEST_ASSERT ( ctx.disk_ok, "disk without a filesystem opened" );
    const uint8_t ids[9] = { 193, 194, 195, 196, 197, 198, 199, 200, 201 };
    const uint8_t last = (uint8_t) s_hd.max_track;
    TEST_ASSERT_EQ_INT ( dsk_tools_set_sector_ids ( s_fx.disc.handler, last, ids, 9 ), EXIT_SUCCESS );
    panel_hexdump_init ( &s_hd, &s_fx.disc );
    TEST_ASSERT ( s_hd.addr_mode == HEXDUMP_ADDR_TRACK_SECTOR, "track / sector mode" );
    char msg[256];
    settle ( width );
    const st_PANEL_HEXDUMP_TEST_TOOLBAR base = panel_hexdump_imgui_test_toolbar ();

    st_HEXDUMP_NAV nav;
    memset ( &nav, 0, sizeof ( nav ) );
    nav.kind = HEXDUMP_NAV_GOTO;
    nav.track = last - 1;
    nav.sector = 1;
    TEST_ASSERT ( panel_hexdump_navigate ( &s_hd, &s_fx.disc, &nav ), "goto the track before the last" );
    nav.kind = HEXDUMP_NAV_PAGE_TRACK;
    nav.dir = 1;
    TEST_ASSERT ( panel_hexdump_navigate ( &s_hd, &s_fx.disc, &nav ), "Ctrl+PgDn to the last track" );
    TEST_ASSERT_EQ_INT ( s_hd.track, last );
    TEST_ASSERT_EQ_INT ( s_hd.sector, 193 );
    for ( int id = 193; id <= 201; id++ ) {
        TEST_ASSERT_EQ_INT ( s_hd.sector, id );
        settle ( width );
        char what[32];
        snprintf ( what, sizeof ( what ), "sector %d", id );
        TEST_ASSERT ( same_tb_x ( base, panel_hexdump_imgui_test_toolbar (), what, msg, sizeof ( msg ) ), msg );
        if ( id < 201 ) {
            nav.kind = HEXDUMP_NAV_PAGE;
            nav.dir = 1;
            TEST_ASSERT ( panel_hexdump_navigate ( &s_hd, &s_fx.disc, &nav ), "PgDn" );
        }
    }
    ctx.destroy ();
    return 0;
}


/** @brief N2: lišta v režimu Block i Track / Sector stojí i na disku s ID sektoru 193 až 201 (okno 1280 i 880 px). */
static int test_hex_toolbar_stable_big_sector_ids ( void )
{
    TEST_ASSERT_EQ_INT ( toolbar_stable_big_ids_at ( TEST_PANEL_W_WIDE ), 0 );
    TEST_ASSERT_EQ_INT ( toolbar_stable_big_ids_at ( TEST_PANEL_W_NARROW ), 0 );
    TEST_ASSERT_EQ_INT ( toolbar_stable_big_ids_ts_at ( TEST_PANEL_W_WIDE ), 0 );
    TEST_ASSERT_EQ_INT ( toolbar_stable_big_ids_ts_at ( TEST_PANEL_W_NARROW ), 0 );
    return 0;
}


/** @brief V03: v úzkém okně je přepínač inspektoru vypnutý a zakázaný, volba zůstane; v širokém zapnutý. */
static int test_hex_inspector_toggle_effective ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    TEST_ASSERT ( s_hd.inspector_on, "inspector on by default" );
    settle ( TEST_PANEL_W_WIDE );
    st_PANEL_HEXDUMP_TEST_TOOLBAR t = panel_hexdump_imgui_test_toolbar ();
    TEST_ASSERT ( t.toggle_on && t.toggle_enabled, "wide: on and enabled" );
    settle ( TEST_PANEL_W_NARROW );
    t = panel_hexdump_imgui_test_toolbar ();
    TEST_ASSERT ( !t.toggle_on, "narrow: drawn off" );
    TEST_ASSERT ( !t.toggle_enabled, "narrow: disabled" );
    TEST_ASSERT ( s_hd.inspector_on, "user choice kept" );
    settle ( TEST_PANEL_W_WIDE );
    t = panel_hexdump_imgui_test_toolbar ();
    TEST_ASSERT ( t.toggle_on && find_child ( "##hex_inspector" ) != NULL, "wide again: inspector back" );
    ctx.destroy ();
    return 0;
}


/** @brief Mimo editaci šipky, PgDn a Tab obslouží jen model: NavId zůstane 0, sektor se posune jednou (M8). */
static int test_hex_nav_keys_not_doubled ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    (void) press ( ImGuiKey_DownArrow, false );
    const int cur_down = s_hd.cursor_pos;
    const ImGuiID nav_down = GImGui->NavId;
    (void) press ( ImGuiKey_Tab, false );
    const ImGuiID nav_tab = GImGui->NavId;
    const int sector_before = s_hd.sector;
    (void) press ( ImGuiKey_PageDown, false );
    const int sector_after = s_hd.sector;
    const ImGuiID nav_pg = GImGui->NavId;
    ctx.destroy ();
    TEST_ASSERT_EQ_INT ( cur_down, 16 );
    TEST_ASSERT_EQ_INT ( (int) nav_down, 0 );
    TEST_ASSERT_EQ_INT ( (int) nav_tab, 0 );
    TEST_ASSERT_EQ_INT ( sector_after, sector_before + 1 );
    TEST_ASSERT_EQ_INT ( (int) nav_pg, 0 );
    return 0;
}


/**
 * @brief Nakreslí snímek s kurzorem na bajtu s hodnotou @p value a vrátí řádek "Char" inspektoru.
 *
 * Hodnota se zapíše jen do bufferu modelu (data[0], disk se nemění), inverze
 * je vypnutá, takže zobrazená hodnota == @p value.
 *
 * @param value   Zobrazená hodnota bajtu pod kurzorem.
 * @param charset Kódování ASCII sloupce.
 * @return Záznam řádku Char ze snímku.
 */
static st_PANEL_HEXDUMP_TEST_CHAR_ROW char_row_for ( uint8_t value, en_HEXDUMP_CHARSET charset )
{
    s_hd.invert = false;
    s_hd.invert_auto = false;
    s_hd.charset = charset;
    s_hd.data[0] = value;
    s_hd.cursor_pos = 0;
    s_hd.cursor_in_ascii = false;
    (void) hex_frame ( in_default () );
    return panel_hexdump_imgui_test_char_row ();
}


/**
 * @brief V09: kurzor na 0x2D ("-") a na netisknutelném 0xFC dává rozlišitelný řádek Char.
 *
 * Ve všech třech textových kódováních (Raw, ASCII EU a UTF-8 EU) se řádek
 * netisknutelného bajtu liší od řádku bajtu 0x2D textem i barvou: 0x2D je
 * "-" primární barvou, netisknutelný bajt slovo vedlejší barvou (ne "-",
 * které v inspektoru znamená chybějící hodnotu, K11).
 */
static int test_hex_inspector_char_nonprintable ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    TEST_ASSERT ( s_hd.is_loaded && s_hd.data_size > 0, "buffer loaded" );

    const en_HEXDUMP_CHARSET sets[3] = { HEXDUMP_CHARSET_RAW, HEXDUMP_CHARSET_SHARPMZ_EU_ASCII,
                                         HEXDUMP_CHARSET_SHARPMZ_EU_UTF8 };
    for ( int i = 0; i < 3; i++ ) {
        const st_PANEL_HEXDUMP_TEST_CHAR_ROW dash = char_row_for ( 0x2D, sets[i] );
        TEST_ASSERT ( dash.frame >= 0, "char row drawn" );
        TEST_ASSERT_EQ_STR ( dash.text, "-" );
        TEST_ASSERT ( dash.col == ui_col ( UI_COL_TEXT ), "0x2D in primary text" );

        const st_PANEL_HEXDUMP_TEST_CHAR_ROW np = char_row_for ( 0x0D, sets[i] );
        TEST_ASSERT ( strcmp ( np.text, dash.text ) != 0, "non-printable text differs from 0x2D" );
        TEST_ASSERT ( np.col != dash.col, "non-printable colour differs from 0x2D" );
        TEST_ASSERT ( np.col == ui_col ( UI_COL_TEXT_SECONDARY ), "non-printable in secondary text" );
    }

    /* 0xFC z kritéria posudku: v Raw netisknutelný */
    const st_PANEL_HEXDUMP_TEST_CHAR_ROW dash = char_row_for ( 0x2D, HEXDUMP_CHARSET_RAW );
    const st_PANEL_HEXDUMP_TEST_CHAR_ROW fc = char_row_for ( 0xFC, HEXDUMP_CHARSET_RAW );
    TEST_ASSERT ( strcmp ( fc.text, dash.text ) != 0, "0xFC text differs from 0x2D" );
    return 0;
}


/**
 * @brief Ověří, že indikátor aktivního nibblu leží uvnitř obrysu kurzoru s mezerou aspoň 1 px a kryje svou číslici.
 *
 * Vnitřní hrana tahu obrysu je hrana obdélníku posunutá o 0,5 + line_w / 2 px
 * dovnitř (AddRect kreslí tah na středu hrany posunuté o 0,5 px).
 *
 * @param c Záznam kurzoru editace.
 * @return 0 = OK, 1 = selhání.
 */
static int check_nibble_inside ( const st_PANEL_HEXDUMP_TEST_CURSOR &c )
{
    const float inner = 0.5f + c.line_w * 0.5f;
    TEST_ASSERT ( c.nibble.x - ( c.outline.x + inner ) >= 1.0f, "gap >= 1 px left of the indicator" );
    TEST_ASSERT ( ( c.outline.z - inner ) - c.nibble.z >= 1.0f, "gap >= 1 px right of the indicator" );
    TEST_ASSERT ( c.nibble.y - ( c.outline.y + inner ) >= 1.0f, "gap >= 1 px above the indicator" );
    TEST_ASSERT ( ( c.outline.w - inner ) - c.nibble.w >= 1.0f, "gap >= 1 px below the indicator" );
    TEST_ASSERT ( c.nibble.z - c.nibble.x >= c.digit.z - c.digit.x - 3.0f, "indicator about one digit wide" );
    /* indikátor leží pod svou číslicí: jeho střed je v buňce aktivní číslice */
    const float mid = ( c.nibble.x + c.nibble.z ) * 0.5f;
    TEST_ASSERT ( mid > c.digit.x && mid < c.digit.z, "indicator over the active digit" );
    return 0;
}


/**
 * @brief V02: indikátor aktivního nibblu v editaci je uvnitř obrysu kurzoru s mezerou >= 1 px, na horním i dolním
 *        nibblu; změněný bajt pod kurzorem má jantarové podtržení na spodní hraně obrysu (rozhodnutí D6).
 *
 * Dříve leželo podtržení aktivní číslice na spodní hraně obrysu téže barvy
 * (posudek V02: 1,28:1 proti sousedním pixelům). Kontrast indikátoru měří
 * snímek (`--shot-hex edit` a `edit-high`). Jantarové podtržení změněného
 * bajtu se pod kurzorem kreslí po obrysu jen v šířce číslic; nezměněný bajt
 * pod kurzorem podtržení nemá (záznam se nuluje každým snímkem, pre-flight
 * D6 L14).
 */
static int test_hex_edit_nibble_indicator ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    panel_hexdump_enter_edit ( &s_hd );
    TEST_ASSERT ( s_hd.edit_mode, "edit mode" );
    s_hd.cursor_pos = 0x12;
    s_hd.cursor_in_ascii = false;

    s_hd.cursor_high_nibble = true;
    (void) hex_frame ( in_default () );
    const st_PANEL_HEXDUMP_TEST_CURSOR hi = panel_hexdump_imgui_test_cursor ();
    TEST_ASSERT ( hi.frame >= 0, "edit cursor drawn" );
    if ( check_nibble_inside ( hi ) ) return 1;
    TEST_ASSERT ( hi.underline.z <= hi.underline.x, "unchanged byte: no underline under the cursor" );

    s_hd.cursor_high_nibble = false;
    (void) hex_frame ( in_default () );
    const st_PANEL_HEXDUMP_TEST_CURSOR lo = panel_hexdump_imgui_test_cursor ();
    if ( check_nibble_inside ( lo ) ) return 1;
    TEST_ASSERT ( lo.nibble.x > hi.nibble.x, "low nibble indicator right of the high one" );
    TEST_ASSERT ( lo.nibble.x >= hi.nibble.z, "indicators do not overlap" );

    /* změněný bajt pod kurzorem: jantarové podtržení na spodní hraně obrysu, jen pod číslicemi */
    s_hd.data[0x12] = (uint8_t) ( s_hd.data[0x12] ^ 0x5A );
    s_hd.edit_dirty = true;
    (void) hex_frame ( in_default () );
    const st_PANEL_HEXDUMP_TEST_CURSOR ch = panel_hexdump_imgui_test_cursor ();
    if ( check_nibble_inside ( ch ) ) return 1;
    const float adv = ch.digit.z - ch.digit.x;
    TEST_ASSERT ( ch.underline.z > ch.underline.x, "changed byte: underline under the cursor" );
    TEST_ASSERT ( ch.underline.y >= ch.outline.w - ch.line_w - 0.5f, "underline on the bottom edge of the outline" );
    TEST_ASSERT ( ch.underline.w <= ch.outline.w + 0.5f, "underline inside the cell" );
    TEST_ASSERT ( ch.underline.x >= ch.digit.x - adv, "underline starts at the digits" );
    TEST_ASSERT ( ch.underline.z <= ch.digit.x + 2.0f * adv + 0.5f, "underline ends at the digits" );
    TEST_ASSERT ( ch.underline.x > ch.outline.x + ch.line_w, "outline visible left of the underline" );
    TEST_ASSERT ( ch.underline.z < ch.outline.z - ch.line_w, "outline visible right of the underline" );

    /* bajt vrácený na původní hodnotu: podtržení zmizí */
    s_hd.data[0x12] = (uint8_t) ( s_hd.data[0x12] ^ 0x5A );
    (void) hex_frame ( in_default () );
    const st_PANEL_HEXDUMP_TEST_CURSOR back = panel_hexdump_imgui_test_cursor ();
    TEST_ASSERT ( back.underline.z <= back.underline.x, "byte back to original: no underline" );
    return 0;
}


/**
 * @brief V08: v režimu Block (CP/M blok 2048 B, řádky se posouvají) je mezi 16. buňkou ASCII a posuvníkem >= 4 px.
 *
 * Bez posuvníku (FSMZ, sektor 256 B) zůstává rám 8 px za 16. buňkou (spec, K18).
 */
static int test_hex_ascii_scrollbar_gap ( void )
{
    {
        st_TEST_CTX plain_ctx;
        TEST_ASSERT ( plain_ctx.disk_ok, "FSMZ disk opened" );
        settle ( 0.0f );
        const st_PANEL_HEXDUMP_TEST_VIEW plain = panel_hexdump_imgui_test_view ();
        TEST_ASSERT ( plain.frame >= 0, "view drawn" );
        TEST_ASSERT ( plain.scrollbar_x < 0.0f, "256 B sector has no scrollbar" );
        TEST_ASSERT ( fabsf ( plain.frame_right_x - plain.ascii_end_x - 8.0f ) <= 1.0f,
                      "frame ends 8 px after the ASCII column" );
    }

    st_TEST_CTX ctx ( FX_CPM_SD );
    TEST_ASSERT ( ctx.disk_ok, "CP/M disk opened" );
    settle ( 0.0f );

    st_HEXDUMP_BLOCK_CONFIG saved = s_hd.block_config;
    panel_hexdump_preset_cpm ( &s_hd, &s_fx.detect.cpm_dpb );
    const st_HEXDUMP_BLOCK_CONFIG cfg = s_hd.block_config;
    s_hd.block_config = saved;
    (void) panel_hexdump_set_block_config ( &s_hd, &s_fx.disc, &cfg );
    st_HEXDUMP_NAV nav;
    memset ( &nav, 0, sizeof ( nav ) );
    nav.kind = HEXDUMP_NAV_MODE;
    nav.mode = HEXDUMP_ADDR_BLOCK;
    (void) panel_hexdump_navigate ( &s_hd, &s_fx.disc, &nav );
    TEST_ASSERT ( s_hd.data_size > 1024, "block bigger than the view" );
    settle ( 0.0f );
    const st_PANEL_HEXDUMP_TEST_VIEW v = panel_hexdump_imgui_test_view ();
    TEST_ASSERT ( v.scrollbar_x >= 0.0f, "block view has a scrollbar" );
    TEST_ASSERT ( v.scrollbar_x - v.ascii_end_x >= 4.0f, "gap >= 4 px between ASCII and the scrollbar" );
    return 0;
}


/**
 * @brief M5 review dodatečné vlny: na hranici zobrazení inspektoru zůstává mezi rámem pohledu a inspektorem
 *        aspoň 19 px (stav před V08), i když má pohled posuvník (režim Block CP/M).
 *
 * Šířka okna se zvyšuje po 1 px od TEST_PANEL_W_NARROW, dokud se inspektor neukáže; v tomto prvním
 * (nejužším) okně s inspektorem se měří mezera pravá hrana rámu - levá hrana `##hex_inspector`.
 * Před V08 měl rám 601 px a plocha 900 px dávala 900 - 601 - 280 = 19 px; rám rozšířený o posuvník
 * (609 px) by při stejném prahu dal 11 px.
 */
static int test_hex_inspector_gap_at_threshold ( void )
{
    st_TEST_CTX ctx ( FX_CPM_SD );
    TEST_ASSERT ( ctx.disk_ok, "CP/M disk opened" );
    st_HEXDUMP_BLOCK_CONFIG saved = s_hd.block_config;
    panel_hexdump_preset_cpm ( &s_hd, &s_fx.detect.cpm_dpb );
    const st_HEXDUMP_BLOCK_CONFIG cfg = s_hd.block_config;
    s_hd.block_config = saved;
    (void) panel_hexdump_set_block_config ( &s_hd, &s_fx.disc, &cfg );
    st_HEXDUMP_NAV nav;
    memset ( &nav, 0, sizeof ( nav ) );
    nav.kind = HEXDUMP_NAV_MODE;
    nav.mode = HEXDUMP_ADDR_BLOCK;
    (void) panel_hexdump_navigate ( &s_hd, &s_fx.disc, &nav );

    float w = TEST_PANEL_W_NARROW;
    ImGuiWindow *insp = NULL;
    for ( ; w <= TEST_PANEL_W_WIDE && !insp; w += 1.0f ) {
        settle ( w );
        insp = find_child ( "##hex_inspector" );
    }
    TEST_ASSERT ( insp != NULL, "inspector shown in some width" );
    const st_PANEL_HEXDUMP_TEST_VIEW v = panel_hexdump_imgui_test_view ();
    TEST_ASSERT ( v.scrollbar_x >= 0.0f, "block view has a scrollbar" );
    char msg[160];
    snprintf ( msg, sizeof ( msg ), "window %.0f: frame right %.1f, inspector left %.1f", (double) ( w - 1.0f ),
               (double) v.frame_right_x, (double) insp->Pos.x );
    TEST_ASSERT ( insp->Pos.x - v.frame_right_x >= 19.0f, msg );
    return 0;
}


/**
 * @brief Najde n-té tlačítko patičky modálu zprava (sondováním myší po řádku tlačítek).
 * @param nth   Pořadí zprava (1 = nejpravější).
 * @param[out] pos Bod nad tlačítkem.
 * @return true = nalezeno.
 * @pre Modál je otevřený a ustálený.
 */
static bool find_footer_button ( int nth, ImVec2 *pos )
{
    ImGuiWindow *modal = ImGui::GetTopMostPopupModal ();
    if ( !modal ) return false;
    const ImRect r = modal->Rect ();
    for ( float y = r.Max.y - 4.0f; y > r.Max.y - 80.0f; y -= 4.0f ) {
        ImGuiID last = 0;
        int seen = 0;
        for ( float x = r.Max.x - 4.0f; x > r.Min.x; x -= 8.0f ) {
            st_FRAME_IN in = in_default ();
            in.mouse = ImVec2 ( x, y );
            (void) hex_frame ( in );
            ImGuiContext &g = *GImGui;
            if ( g.HoveredId != 0 && g.HoveredWindow == modal && g.HoveredId != last ) {
                last = g.HoveredId;
                if ( ++seen == nth ) {
                    *pos = ImVec2 ( x, y );
                    return true;
                }
            }
        }
        /* řádek tlačítek nalezen, ale tlačítek je méně */
        if ( seen > 0 ) return false;
    }
    return false;
}


/** @brief Výsledek kliku na tlačítko modálu: snímek se stiskem a snímek po něm (stisk platí při uvolnění). */
typedef struct st_CLICK_RESULT {
    int replace_request;    /**< replace_request z jednoho z obou snímků (0 = žádný). */
    bool wrote;             /**< wrote v některém z obou snímků. */
    bool write_failed;      /**< write_failed v některém z obou snímků. */
} st_CLICK_RESULT;


/**
 * @brief Klikne na bod a vrátí sloučený výsledek snímku kliku a snímku po něm.
 * @param p Bod nad tlačítkem.
 * @return Sloučený výsledek.
 */
static st_CLICK_RESULT click_at ( const ImVec2 &p )
{
    st_FRAME_IN in = in_default ();
    in.mouse = p;
    in.click = true;
    const st_PANEL_HEXDUMP_FRAME a = hex_frame ( in );
    const st_PANEL_HEXDUMP_FRAME b = hex_frame ( in_default () );
    st_CLICK_RESULT r;
    r.replace_request = a.replace_request ? a.replace_request : b.replace_request;
    r.wrote = a.wrote || b.wrote;
    r.write_failed = a.write_failed || b.write_failed;
    return r;
}


/** @brief M4 D6: Open s neuloženou editací otevře #41; Write zapíše (wrote), vrátí replace_request 1 a modál zavře. */
static int test_hex_replace_popup_write ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    panel_hexdump_enter_edit ( &s_hd );
    const uint8_t want = (uint8_t) ( s_hd.data[0x30] ^ 0xFF );
    s_hd.data[0x30] = want;
    s_hd.edit_dirty = true;
    const bool asked = panel_hexdump_request_replace ( &s_hd, HEXDUMP_PENDING_OPEN );
    settle ( 0.0f );
    const bool modal_open = ImGui::GetTopMostPopupModal () != NULL;
    ImVec2 p ( 0.0f, 0.0f );
    const bool found = find_footer_button ( 1, &p );
    st_CLICK_RESULT r = { 0, false, false };
    if ( found ) r = click_at ( p );
    (void) hex_frame ( in_default () );
    const bool modal_after = ImGui::GetTopMostPopupModal () != NULL;
    const bool dirty_after = s_hd.edit_dirty;
    const int pending_after = (int) s_hd.pending;
    const int on_disk = disk_byte ( s_hd.track, s_hd.sector, 0x30 );
    ctx.destroy ();
    TEST_ASSERT ( asked, "request_replace asks while editing" );
    TEST_ASSERT ( modal_open, "#41 open" );
    TEST_ASSERT ( found, "Write button found" );
    TEST_ASSERT_EQ_INT ( r.replace_request, 1 );
    TEST_ASSERT ( r.wrote, "frame reports the write (M4)" );
    TEST_ASSERT ( !r.write_failed, "write ok" );
    TEST_ASSERT ( !dirty_after, "edit clean after Write" );
    TEST_ASSERT_EQ_INT ( pending_after, HEXDUMP_PENDING_NONE );
    TEST_ASSERT ( !modal_after, "#41 closed after Write" );
    TEST_ASSERT_EQ_INT ( on_disk, want );
    return 0;
}


/** @brief M4 D6: Discard v #41 u čekajícího Open zahodí editaci a vrátí replace_request 1 bez zápisu. */
static int test_hex_replace_popup_discard ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    const int orig = disk_byte ( s_hd.track, s_hd.sector, 0x30 );
    panel_hexdump_enter_edit ( &s_hd );
    s_hd.data[0x30] = (uint8_t) ( s_hd.data[0x30] ^ 0xFF );
    s_hd.edit_dirty = true;
    const bool asked = panel_hexdump_request_replace ( &s_hd, HEXDUMP_PENDING_OPEN );
    settle ( 0.0f );
    ImVec2 p ( 0.0f, 0.0f );
    const bool found = find_footer_button ( 2, &p );
    st_CLICK_RESULT r = { 0, false, false };
    if ( found ) r = click_at ( p );
    const bool edit_after = s_hd.edit_mode;
    const int on_disk = disk_byte ( s_hd.track, s_hd.sector, 0x30 );
    ctx.destroy ();
    TEST_ASSERT ( asked, "request_replace asks while editing" );
    TEST_ASSERT ( found, "Discard button found" );
    TEST_ASSERT_EQ_INT ( r.replace_request, 1 );
    TEST_ASSERT ( !r.wrote, "Discard writes nothing" );
    TEST_ASSERT ( !edit_after, "edit discarded" );
    TEST_ASSERT_EQ_INT ( on_disk, orig );
    return 0;
}


/**
 * @brief Ruling D6: #41 u Open má tři tlačítka (Cancel, Discard, Write), u Reload jen dvě (Cancel, Discard).
 *
 * Open: třetí tlačítko zprava existuje, Cancel zavře modál bez akce. Reload:
 * třetí tlačítko zprava není, nejpravější je Discard, který editaci zahodí
 * a vrátí replace_request 2 bez zápisu na disk.
 */
static int test_hex_replace_popup_reload_no_write ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    const int orig = disk_byte ( s_hd.track, s_hd.sector, 0x30 );
    panel_hexdump_enter_edit ( &s_hd );
    s_hd.data[0x30] = (uint8_t) ( s_hd.data[0x30] ^ 0xFF );
    s_hd.edit_dirty = true;

    /* Open: Write je (třetí tlačítko zprava = Cancel) */
    const bool asked_open = panel_hexdump_request_replace ( &s_hd, HEXDUMP_PENDING_OPEN );
    settle ( 0.0f );
    ImVec2 p ( 0.0f, 0.0f );
    const bool open_three = find_footer_button ( 3, &p );
    st_CLICK_RESULT rc = { 0, false, false };
    if ( open_three ) rc = click_at ( p );
    settle ( 0.0f );
    const int pending_after_cancel = (int) s_hd.pending;
    const bool open_modal_after_cancel = ImGui::GetTopMostPopupModal () != NULL;

    /* Reload: bez Write, jen Cancel a Discard */
    const bool asked_reload = panel_hexdump_request_replace ( &s_hd, HEXDUMP_PENDING_RELOAD );
    settle ( 0.0f );
    const bool reload_modal = ImGui::GetTopMostPopupModal () != NULL;
    ImVec2 q ( 0.0f, 0.0f );
    const bool reload_three = find_footer_button ( 3, &q );
    const bool reload_two = find_footer_button ( 2, &q );
    const bool reload_right = find_footer_button ( 1, &q );
    st_CLICK_RESULT rd = { 0, false, false };
    if ( reload_right ) rd = click_at ( q );
    const bool edit_after = s_hd.edit_mode;
    const int on_disk = disk_byte ( s_hd.track, s_hd.sector, 0x30 );
    ctx.destroy ();

    TEST_ASSERT ( asked_open, "request_replace OPEN asks while editing" );
    TEST_ASSERT ( open_three, "Open #41 has three buttons (Write present)" );
    TEST_ASSERT_EQ_INT ( rc.replace_request, 0 );
    TEST_ASSERT ( !rc.wrote, "Cancel writes nothing" );
    TEST_ASSERT_EQ_INT ( pending_after_cancel, HEXDUMP_PENDING_NONE );
    TEST_ASSERT ( !open_modal_after_cancel, "Open #41 closed after Cancel" );
    TEST_ASSERT ( asked_reload, "request_replace RELOAD asks while editing" );
    TEST_ASSERT ( reload_modal, "Reload #41 open" );
    TEST_ASSERT ( !reload_three, "Reload #41 has no third button (no Write)" );
    TEST_ASSERT ( reload_two, "Reload #41 has Cancel" );
    TEST_ASSERT ( reload_right, "Reload #41 has Discard" );
    TEST_ASSERT_EQ_INT ( rd.replace_request, 2 );
    TEST_ASSERT ( !rd.wrote, "Reload Discard writes nothing" );
    TEST_ASSERT ( !edit_after, "edit discarded" );
    TEST_ASSERT_EQ_INT ( on_disk, orig );
    return 0;
}


/**
 * @brief Bug 2026-12-13-002: #41 u zavření má tři tlačítka a Write vrátí replace_request 3;
 *        u ukončení Discard zahodí editaci a vrátí replace_request 4 bez zápisu.
 */
static int test_hex_replace_popup_close_exit ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    const int orig = disk_byte ( s_hd.track, s_hd.sector, 0x31 );
    panel_hexdump_enter_edit ( &s_hd );
    const uint8_t want = (uint8_t) ( s_hd.data[0x30] ^ 0xFF );
    s_hd.data[0x30] = want;
    s_hd.edit_dirty = true;

    /* zavření: Cancel, Discard, Write; Write zapíše a uvolní zavření */
    const bool asked_close = panel_hexdump_request_replace ( &s_hd, HEXDUMP_PENDING_CLOSE );
    settle ( 0.0f );
    ImVec2 p ( 0.0f, 0.0f );
    const bool close_three = find_footer_button ( 3, &p );
    const bool close_write = find_footer_button ( 1, &p );
    st_CLICK_RESULT rw = { 0, false, false };
    if ( close_write ) rw = click_at ( p );
    (void) hex_frame ( in_default () );
    const bool modal_after_write = ImGui::GetTopMostPopupModal () != NULL;
    const int written_byte = disk_byte ( s_hd.track, s_hd.sector, 0x30 );

    /* ukončení: nová změna, Discard ji zahodí bez zápisu */
    panel_hexdump_enter_edit ( &s_hd );
    s_hd.data[0x31] = (uint8_t) ( s_hd.data[0x31] ^ 0xFF );
    s_hd.edit_dirty = true;
    const bool asked_exit = panel_hexdump_request_replace ( &s_hd, HEXDUMP_PENDING_EXIT );
    settle ( 0.0f );
    ImVec2 q ( 0.0f, 0.0f );
    const bool exit_three = find_footer_button ( 3, &q );
    const bool exit_discard = find_footer_button ( 2, &q );
    st_CLICK_RESULT rd = { 0, false, false };
    if ( exit_discard ) rd = click_at ( q );
    const bool edit_after = s_hd.edit_mode;
    const int on_disk = disk_byte ( s_hd.track, s_hd.sector, 0x31 );
    ctx.destroy ();

    TEST_ASSERT ( asked_close, "request_replace CLOSE asks while editing" );
    TEST_ASSERT ( close_three, "close #41 has three buttons (Write present)" );
    TEST_ASSERT ( close_write, "close #41 has Write" );
    TEST_ASSERT_EQ_INT ( rw.replace_request, 3 );
    TEST_ASSERT ( rw.wrote, "close Write writes" );
    TEST_ASSERT ( !rw.write_failed, "close Write ok" );
    TEST_ASSERT ( !modal_after_write, "#41 closed after Write" );
    TEST_ASSERT_EQ_INT ( written_byte, want );
    TEST_ASSERT ( asked_exit, "request_replace EXIT asks while editing" );
    TEST_ASSERT ( exit_three, "exit #41 has three buttons (Write present)" );
    TEST_ASSERT ( exit_discard, "exit #41 has Discard" );
    TEST_ASSERT_EQ_INT ( rd.replace_request, 4 );
    TEST_ASSERT ( !rd.wrote, "exit Discard writes nothing" );
    TEST_ASSERT ( !edit_after, "edit discarded" );
    TEST_ASSERT_EQ_INT ( on_disk, orig );
    return 0;
}


/** @brief M3 D6: editace se změnou a odloženým přepočtem má pod lištou a mezerou pruh; bez přepočtu ne. */
static int test_hex_refresh_pending_notice ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 0.0f );
    panel_hexdump_enter_edit ( &s_hd );
    s_hd.data[0x30] = (uint8_t) ( s_hd.data[0x30] ^ 0xFF );
    s_hd.edit_dirty = true;

    settle ( 0.0f );
    const st_PANEL_HEXDUMP_TEST_TOOLBAR before = panel_hexdump_imgui_test_toolbar ();

    s_hd.refresh_pending = true;
    settle ( 0.0f );
    const st_PANEL_HEXDUMP_TEST_TOOLBAR on = panel_hexdump_imgui_test_toolbar ();
    const ImVec4 bar = ui_test_rect ( "ui.notice" );
    const float gap = ui_px ( PANEL_TOOLBAR_BODY_GAP );

    s_hd.refresh_pending = false;
    settle ( 0.0f );
    const st_PANEL_HEXDUMP_TEST_TOOLBAR off = panel_hexdump_imgui_test_toolbar ();
    ctx.destroy ();

    TEST_ASSERT ( !before.refresh_notice, "no bar without refresh_pending" );
    TEST_ASSERT ( on.refresh_notice, "bar with refresh_pending" );
    TEST_ASSERT ( bar.w > bar.y, "bar drawn" );
    TEST_ASSERT ( on.bottom_y > 0.0f, "toolbar bottom recorded" );
    /* pruh začíná pod spodní hranou lišty a mezerou 16 px (D6), ne přes lištu */
    TEST_ASSERT ( bar.y >= on.bottom_y + gap - 0.5f, "bar below toolbar gap" );
    TEST_ASSERT ( bar.y <= on.bottom_y + gap + 0.5f, "bar right below the gap" );
    TEST_ASSERT ( !off.refresh_notice, "bar gone after refresh_pending cleared" );
    return 0;
}


/** @brief Zda je rozsah buňky celý ve viditelné části řádků. */
static bool span_visible ( const st_PANEL_HEXDUMP_TEST_VIEW &v, ImVec2 cell )
{
    return cell.x >= v.view_x0 - 0.01f && cell.y <= v.view_x1 + 0.01f;
}


/**
 * @brief Snímek se vstupem v úzkém okně a dva po něm (posuv platí od dalšího snímku).
 * @param in Vstup; šířka se doplní z @p w, myš zůstane na místě i v dalších snímcích.
 * @param w  Šířka okna "panel".
 * @return Pohled posledního snímku.
 */
static st_PANEL_HEXDUMP_TEST_VIEW narrow_step ( st_FRAME_IN in, float w )
{
    in.width = w;
    (void) hex_frame ( in );
    for ( int i = 0; i < 2; i++ ) {
        st_FRAME_IN idle = in_default ();
        idle.width = w;
        idle.mouse = in.mouse;
        (void) hex_frame ( idle );
    }
    return panel_hexdump_imgui_test_view ();
}


/**
 * @brief Shift+kolečko doprava nad řádky; Shift je stisknutý už před kolečkem.
 * @param v Pohled před posouváním (poloha řádků).
 * @param w Šířka okna "panel".
 * @param n Počet kroků kolečka.
 * @return Pohled po posledním kroku.
 */
static st_PANEL_HEXDUMP_TEST_VIEW shift_wheel_right ( st_PANEL_HEXDUMP_TEST_VIEW v, float w, int n )
{
    st_FRAME_IN in = in_default ();
    in.mouse = ImVec2 ( v.view_x0 + 20.0f, v.row0_y + 40.0f );
    ImGui::GetIO ().AddKeyEvent ( ImGuiMod_Shift, true );
    (void) narrow_step ( in, w );
    in.wheel = -1.0f;
    for ( int i = 0; i < n; i++ ) v = narrow_step ( in, w );
    ImGui::GetIO ().AddKeyEvent ( ImGuiMod_Shift, false );
    in.wheel = 0.0f;
    return narrow_step ( in, w );
}


/** @brief Stisk klávesy v úzkém okně (narrow_step()). */
static st_PANEL_HEXDUMP_TEST_VIEW narrow_key ( ImGuiKey key, float w )
{
    st_FRAME_IN in = in_default ();
    in.key = key;
    return narrow_step ( in, w );
}


/**
 * @brief Vodorovný posuv v ploše šířky @p w: myší na poslední znak a zpět, klávesami za kurzorem v obou sloupcích, klik ve znacích.
 * @param w Šířka okna "panel".
 */
static int check_narrow_scroll ( float w )
{
    char msg[160];
    s_hd.cursor_pos = 0;
    settle ( w );
    st_PANEL_HEXDUMP_TEST_VIEW v = panel_hexdump_imgui_test_view ();
    TEST_ASSERT ( v.hscroll && v.scroll_x == 0.0f, "narrow view has a horizontal scrollbar" );
    TEST_ASSERT ( v.frame_right_x <= ImGui::FindWindowByName ( "panel" )->ContentRegionRect.Max.x + 0.5f, "frame inside the panel" );
    TEST_ASSERT ( v.ascii_end_x > v.view_x1, "the last character is hidden at the start" );

    /* myš: Shift+kolečko doprava až na konec; záhlaví jede s řádky, posuv bez pohybu kurzoru zůstane */
    v = shift_wheel_right ( v, w, 30 );
    snprintf ( msg, sizeof ( msg ), "width %.0f: last character ends at %.1f, view at %.1f", (double) w, (double) v.ascii_end_x,
               (double) v.view_x1 );
    TEST_ASSERT ( v.ascii_end_x <= v.view_x1, msg );
    TEST_ASSERT ( v.scroll_x > 0.0f && fabsf ( v.head_ascii_x - v.ascii_x ) < 0.01f, "the header scrolls with the rows" );
    TEST_ASSERT_EQ_INT ( s_hd.cursor_pos, 0 );

    /* klik na poslední znak řádku 1: kurzor tam, pohled se nehne */
    const float sx = v.scroll_x;
    st_FRAME_IN click = in_default ();
    click.mouse = ImVec2 ( v.ascii_end_x - 4.0f, v.row0_y + 27.0f );
    (void) narrow_step ( click, w );
    click.click = true;
    v = narrow_step ( click, w );
    TEST_ASSERT_EQ_INT ( s_hd.cursor_pos, 31 );
    TEST_ASSERT ( v.scroll_x == sx && span_visible ( v, v.cell_asc ), "click does not move the view" );

    /* Home v prohlížení i editaci znaků: kurzor (znak, do kterého se píše) je vidět */
    panel_hexdump_enter_edit ( &s_hd );
    s_hd.cursor_in_ascii = true;
    v = narrow_key ( ImGuiKey_Home, w );
    TEST_ASSERT ( s_hd.cursor_pos == 16 && span_visible ( v, v.cell_asc ), "Home: the edited character is visible" );
    v = narrow_key ( ImGuiKey_End, w );
    TEST_ASSERT ( s_hd.cursor_pos == 31 && span_visible ( v, v.cell_asc ), "End: the edited character is visible" );
    /* Tab: píše se do hex sloupce, vidět musí být bajt */
    v = narrow_key ( ImGuiKey_Tab, w );
    TEST_ASSERT ( !s_hd.cursor_in_ascii && span_visible ( v, v.cell_hex ), "Tab: the edited byte is visible" );
    for ( int i = 0; i < 16; i++ ) {
        v = narrow_key ( ImGuiKey_RightArrow, w );
        TEST_ASSERT ( span_visible ( v, v.cell_hex ), "arrow: the edited byte is visible" );
    }
    v = narrow_key ( ImGuiKey_Home, w );
    TEST_ASSERT ( span_visible ( v, v.cell_hex ), "Home: the edited byte is visible" );
    for ( int i = 0; i < 2; i++ ) v = narrow_key ( ImGuiKey_Tab, w );
    TEST_ASSERT ( span_visible ( v, v.cell_hex ), "Tab there and back: the edited byte is visible" );
    (void) panel_hexdump_leave_edit ( &s_hd, &s_fx.disc );
    return 0;
}


/**
 * @brief Úzké okno (R233): vodorovný posuv dojede na poslední znak a kurzor zůstává vidět v obou sloupcích editace.
 *
 * 543 px = plocha panelu okna 760 px, 180 px = plocha, do které se bajt a jeho znak najednou nevejdou.
 */
static int test_hex_narrow_horizontal_scroll ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    if ( check_narrow_scroll ( 543.0f ) ) return 1;
    return check_narrow_scroll ( 180.0f );
}


/**
 * @brief Nastaví vodorovný posuv tak, aby okraj pohledu půlil buňku kurzoru.
 * @param w     Šířka okna "panel".
 * @param ascii true = buňka ve sloupci znaků, jinak v hex sloupci.
 * @param right true = půlí ji pravý okraj, jinak levý.
 * @param[out] v Pohled po posunu.
 * @return true = nastaveno; false = takový posuv v této šířce není.
 */
static bool cut_cursor_cell ( float w, bool ascii, bool right, st_PANEL_HEXDUMP_TEST_VIEW *v )
{
    ImGuiWindow *rows = find_child ( "##hex_rows" );
    *v = panel_hexdump_imgui_test_view ();
    const ImVec2 cell = ascii ? v->cell_asc : v->cell_hex;
    const float to = floorf ( v->scroll_x + ( cell.x + cell.y ) * 0.5f - ( right ? v->view_x1 : v->view_x0 ) );
    if ( !rows || to < 0.0f || to > rows->ScrollMax.x ) return false;
    ImGui::SetScrollX ( rows, to );
    *v = narrow_step ( in_default (), w );
    return v->scroll_x == to && !span_visible ( *v, ascii ? v->cell_asc : v->cell_hex );
}


/**
 * @brief Dva kliky na uříznutou buňku a psaní hned po nich, pro oba sloupce a obě hrany.
 * @param w    Šířka okna "panel".
 * @param kind Disk.
 * @param last true = poslední bajt dat (zápis znaku kurzorem nepohne).
 * @param[out] n_cut Počet vyzkoušených kombinací.
 */
static int check_cut_clicks ( float w, en_FX_KIND kind, bool last, int *n_cut )
{
    for ( int i = 0; i < 4; i++ ) {
        const bool ascii = ( i & 1 ) != 0, right = ( i & 2 ) != 0;
        st_TEST_CTX ctx ( kind );
        TEST_ASSERT ( ctx.disk_ok, "disk opened" );
        settle ( w );
        for ( int col = 15; col >= 0; col-- ) {
            const int pos = last ? (int) s_hd.data_size - 1 : 16 + col;
            s_hd.cursor_pos = pos;
            st_FRAME_IN in = in_default ();
            (void) narrow_step ( in, w );
            st_PANEL_HEXDUMP_TEST_VIEW v;
            if ( !cut_cursor_cell ( w, ascii, right, &v ) ) {
                if ( last ) break;
                continue;
            }
            ( *n_cut )++;
            char msg[160];
            snprintf ( msg, sizeof ( msg ), "width %.0f, column %d, %s, %s edge", (double) w, pos % 16, ascii ? "ASCII" : "hex",
                       right ? "right" : "left" );
            const float sx = v.scroll_x;
            panel_hexdump_enter_edit ( &s_hd );
            s_hd.cursor_in_ascii = ascii;
            s_hd.cursor_pos = 0;
            (void) narrow_step ( in, w );
            ImGui::SetScrollX ( find_child ( "##hex_rows" ), sx );
            in.mouse = ImVec2 ( right ? v.view_x1 - 2.0f : v.view_x0 + 2.0f, v.row0_y + 18.0f * (float) ( pos / 16 ) + 9.0f );
            (void) narrow_step ( in, w );
            in.click = true;
            for ( int k = 0; k < 2; k++ ) {
                v = narrow_step ( in, w );
                TEST_ASSERT ( s_hd.cursor_pos == pos && s_hd.cursor_in_ascii == ascii, msg );
                TEST_ASSERT ( v.scroll_x == sx, "a click on a cut cell does not move the view" );
            }
            in.click = false;
            in.key = ImGuiKey_3;
            ImGui::GetIO ().AddInputCharacter ( '3' );
            v = narrow_step ( in, w );
            TEST_ASSERT ( s_hd.edit_dirty, "typed" );
            TEST_ASSERT ( span_visible ( v, ascii ? v.cell_asc : v.cell_hex ), "typing right after the click brings the cell back" );
            if ( last ) TEST_ASSERT_EQ_INT ( s_hd.cursor_pos, pos );
            break;
        }
    }
    return 0;
}


/** @brief Klik pohledem nehne: dva kliky na uříznutou buňku vyberou týž bajt a psaní po nich dojede, i na posledním bajtu. */
static int test_hex_narrow_click_keeps_view ( void )
{
    int n = 0;
    if ( check_cut_clicks ( 543.0f, FX_FSMZ, false, &n ) ) return 1;
    TEST_ASSERT ( n >= 2, "some cells are cut at 543 px" );
    /* 130 px: plocha užší než sloupec znaků, jinak levý okraj znak neuřízne */
    n = 0;
    if ( check_cut_clicks ( 130.0f, FX_FSMZ, false, &n ) ) return 1;
    TEST_ASSERT_EQ_INT ( n, 4 );
    n = 0;
    if ( check_cut_clicks ( 130.0f, FX_FSMZ, true, &n ) ) return 1;
    TEST_ASSERT_EQ_INT ( n, 3 );     /* levý okraj poslední znak řádku neuřízne, posuv tam končí */
    return 0;
}


/** @brief Klik na bajt pohled neodveze ke znakům; klávesa pohybu odrolovaný kurzor ukáže, i když se nepohne. */
static int test_hex_narrow_click_hex_and_edge_key ( void )
{
    st_TEST_CTX ctx;
    TEST_ASSERT ( ctx.disk_ok, "FSMZ disk opened" );
    settle ( 543.0f );
    st_PANEL_HEXDUMP_TEST_VIEW v = panel_hexdump_imgui_test_view ();
    st_FRAME_IN in = in_default ();
    in.mouse = ImVec2 ( ( v.cell_hex.x + v.cell_hex.y ) * 0.5f + PANEL_HEXDUMP_BYTE_PITCH * 15.0f + PANEL_HEXDUMP_GROUP_GAP, v.row0_y + 27.0f );
    (void) narrow_step ( in, 543.0f );
    in.click = true;
    v = narrow_step ( in, 543.0f );
    TEST_ASSERT_EQ_INT ( s_hd.cursor_pos, 31 );
    TEST_ASSERT ( v.scroll_x == 0.0f && !span_visible ( v, v.cell_asc ), "a click on a byte does not scroll to the characters" );

    (void) narrow_key ( ImGuiKey_Home, 180.0f );
    v = shift_wheel_right ( panel_hexdump_imgui_test_view (), 180.0f, 30 );
    TEST_ASSERT ( s_hd.cursor_pos == 16 && !span_visible ( v, v.cell_hex ), "scrolled away" );
    v = narrow_key ( ImGuiKey_Home, 180.0f );
    TEST_ASSERT ( s_hd.cursor_pos == 16 && span_visible ( v, v.cell_hex ), "Home shows the cursor that did not move" );
    return 0;
}


/** @brief Klik na vodorovný posuvník nepřesune kurzor na řádek pod ním a poslední řádek leží nad posuvníkem. */
static int test_hex_narrow_scrollbar_click ( void )
{
    st_TEST_CTX ctx ( FX_CPM_SD );
    TEST_ASSERT ( ctx.disk_ok, "CP/M disk opened" );
    settle ( 543.0f );
    st_PANEL_HEXDUMP_TEST_VIEW v = panel_hexdump_imgui_test_view ();
    TEST_ASSERT ( v.hscroll, "horizontal scrollbar" );
    st_FRAME_IN click = in_default ();
    click.mouse = ImVec2 ( v.view_x0 + 80.0f, v.view_y1 + 4.0f );
    (void) narrow_step ( click, 543.0f );
    click.click = true;
    (void) narrow_step ( click, 543.0f );
    TEST_ASSERT_EQ_INT ( s_hd.cursor_pos, 0 );
    /* Ctrl+End: poslední řádek je celý nad posuvníkem */
    st_FRAME_IN end = in_default ();
    end.key = ImGuiKey_End;
    end.ctrl = true;
    v = narrow_step ( end, 543.0f );
    const float last_y = v.row0_y + 18.0f * (float) ( s_hd.cursor_pos / PANEL_HEXDUMP_COLS + 1 );
    TEST_ASSERT_EQ_INT ( s_hd.cursor_pos, (int) s_hd.data_size - 1 );
    TEST_ASSERT ( last_y <= v.view_y1 + 0.5f, "the last row is above the scrollbar" );
    TEST_ASSERT ( span_visible ( v, v.cell_hex ) && span_visible ( v, v.cell_asc ), "the last byte and character are visible" );
    return 0;
}


/** @brief Široké okno: žádný vodorovný posuvník ani posuv, Shift+kolečko pohledem nehne (s posuvníkem řádků i bez). */
static int test_hex_wide_no_horizontal_scroll ( void )
{
    const en_FX_KIND kinds[2] = { FX_FSMZ, FX_CPM_SD };
    const float widths[2] = { TEST_PANEL_W_NARROW, TEST_PANEL_W_WIDE };
    for ( int k = 0; k < 2; k++ ) {
        st_TEST_CTX ctx ( kinds[k] );
        TEST_ASSERT ( ctx.disk_ok, "disk opened" );
        for ( int i = 0; i < 2; i++ ) {
            settle ( widths[i] );
            st_PANEL_HEXDUMP_TEST_VIEW v = panel_hexdump_imgui_test_view ();
            v = shift_wheel_right ( v, widths[i], 3 );
            ImGuiWindow *rows = find_child ( "##hex_rows" );
            TEST_ASSERT_NOT_NULL ( rows );
            TEST_ASSERT ( !v.hscroll && rows->Scroll.x == 0.0f && rows->ScrollMax.x == 0.0f, "wide view does not scroll sideways" );
            TEST_ASSERT ( v.ascii_end_x <= v.view_x1, "all characters visible" );
        }
    }
    return 0;
}


int main ( void )
{
    memory_driver_init ();
    TEST_INIT ();

    RUN_TEST ( test_hex_inspector_height_stable );
    RUN_TEST ( test_hex_inspector_hidden_narrow );
    RUN_TEST ( test_hex_keys_ignored_in_modal );
    RUN_TEST ( test_hex_keys_unfocused_window );
    RUN_TEST ( test_hex_ctrl_enter_writes );
    RUN_TEST ( test_hex_tab_commits_field );
    RUN_TEST ( test_hex_pending_save_discard_requests_save );
    RUN_TEST ( test_hex_pending_save_copy_discard_requests_copy );
    RUN_TEST ( test_hex_toolbar_fits_narrow_edit );
    RUN_TEST ( test_hex_nav_keys_not_doubled );
    RUN_TEST ( test_hex_toolbar_stable_edit_view );
    RUN_TEST ( test_hex_inspector_toggle_effective );
    RUN_TEST ( test_hex_inspector_char_nonprintable );
    RUN_TEST ( test_hex_edit_nibble_indicator );
    RUN_TEST ( test_hex_ascii_scrollbar_gap );
    RUN_TEST ( test_hex_inspector_gap_at_threshold );
    RUN_TEST ( test_hex_toolbar_stable_big_sector_ids );
    RUN_TEST ( test_hex_replace_popup_write );
    RUN_TEST ( test_hex_replace_popup_discard );
    RUN_TEST ( test_hex_replace_popup_reload_no_write );
    RUN_TEST ( test_hex_replace_popup_close_exit );
    RUN_TEST ( test_hex_refresh_pending_notice );
    RUN_TEST ( test_hex_narrow_horizontal_scroll );
    RUN_TEST ( test_hex_narrow_click_keeps_view );
    RUN_TEST ( test_hex_narrow_click_hex_and_edge_key );
    RUN_TEST ( test_hex_narrow_scrollbar_click );
    RUN_TEST ( test_hex_wide_no_horizontal_scroll );

    TEST_SUMMARY ();
}
