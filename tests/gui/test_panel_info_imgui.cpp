/**
 * @file test_panel_info_imgui.cpp
 * @brief Headless testy render vrstvy Info (panel_info_render()): karty podle stavu disku, busy a úzké okno.
 *
 * Ověřuje přítomnost a nepřítomnost pojmenovaných dětských oken (ruling
 * N15): pruh `##info_bar`, karty `##info_card_geometry`, `##info_card_fs`
 * a `##info_card_boot` pro FSMZ, CP/M, MRS, Boot only a disk bez FS;
 * zakázané "Show in Boot Sector" při úloze session (klik nevrátí akci,
 * pruh upozornění posune karty dolů); jeden sloupec karet v úzkém okně;
 * společný třetí sloupec karty FILESYSTEM (velikosti a výklad DPB, V06).
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_panel_map_imgui.cpp). Model Info se plní ze skutečného disku
 * v paměti (gui/fx_disk.h) v pořadí session: panel_map_load() před
 * panel_info_load(). Každý snímek kreslí okno "panel" na (100, 100)
 * velikosti plochy panelu při 1280 x 800 (1047 x 682), nebo užší.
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
#include "mzdisk/libs/uikit/ui_scale.h"
#include "mzdisk/libs/uikit/ui_table_tool.h"

#include "panels/mzname_display_imgui.h"

extern "C" {
#include "panels/panel_info.h"
#include "panels/panel_map.h"
#include "panels/panel_fsmz.h"
#include "gui/fx_disk.h"
}

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/** @brief Šířka plochy panelu při okně 1280 x 800 (dva sloupce karet). */
#define TEST_PANEL_W 1047.0f

/** @brief Výška plochy panelu při okně 1280 x 800. */
#define TEST_PANEL_H 682.0f

/** @brief Šířka úzkého panelu (pod PANEL_INFO_TWO_COL_MIN_W, jeden sloupec karet). */
#define TEST_NARROW_W 700.0f

/** @brief Počet snímků, po kterých je rozvržení ustálené (AutoResizeY dětí). */
#define TEST_SETTLE_FRAMES 3


/**
 * @brief Náhrada buňky jména FSMZ z panel_fsmz_imgui.cpp (panel_map_imgui.cpp na ni odkazuje, Info ji nevolá).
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
 * @brief Náhrada převodu jména FSMZ z panel_fsmz.c (panel_map_imgui.cpp na něj odkazuje, Info ho nevolá).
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


/** @brief Model mapy (velký, proto statický). */
static st_PANEL_MAP_DATA s_map;

/** @brief Model Info kreslený testy. */
static st_PANEL_INFO_DATA s_info;


/**
 * @brief Naplní s_info z disku daného druhu (mapa před Info jako session) a disk zavře.
 *
 * @param kind Druh disku.
 * @return 0 = OK; 1 = přípravek selhal.
 * @post Model je nezávislý na disku (render disk nečte).
 */
static int load_info ( en_FX_KIND kind )
{
    static st_FX fx;
    memset ( &fx, 0, sizeof ( fx ) );
    memset ( &s_map, 0, sizeof ( s_map ) );
    memset ( &s_info, 0, sizeof ( s_info ) );
    int rc = 1;
    if ( fx_open ( &fx, kind ) == 0 ) {
        panel_map_load ( &s_map, &fx.disc, &fx.detect );
        panel_info_load ( &s_info, &fx.disc, &fx.detect, &s_map );
        rc = s_info.is_loaded ? 0 : 1;
    } else {
        printf ( "\n    FAIL: fixture %d\n", (int) kind );
    }
    fx_close ( &fx );
    return rc;
}


/**
 * @brief Vytvoří headless kontext ImGui jako aplikace: písma uikit, měřítko 1,0.
 * @return Nový kontext (aktuální); zruší ho st_TEST_CTX.
 */
static ImGuiContext *ctx_create ( void )
{
    ImGuiContext *ctx = ImGui::CreateContext ();
    ImGuiIO &io = ImGui::GetIO ();
    io.DisplaySize = ImVec2 ( 1280.0f, 800.0f );
    io.IniFilename = NULL;
    io.ConfigMacOSXBehaviors = false;    /* na macOS by ImGui prohodila Ctrl a Cmd */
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
 * @brief Jeden snímek s oknem "panel" šířky @p w, ve kterém kreslí Info.
 *
 * @param w    Šířka okna panelu.
 * @param busy Příznak úlohy session předaný renderu.
 * @return Výsledek panel_info_render() v tomto snímku.
 */
static en_PANEL_INFO_ACTION info_frame ( float w, bool busy )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( w, TEST_PANEL_H ) );
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
    const en_PANEL_INFO_ACTION r = panel_info_render ( &s_info, NULL, busy );
    ImGui::End ();
    ImGui::Render ();
    return r;
}


/**
 * @brief Ustálí rozvržení (TEST_SETTLE_FRAMES snímků).
 * @param w    Šířka okna panelu.
 * @param busy Příznak úlohy session.
 */
static void settle ( float w, bool busy )
{
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) (void) info_frame ( w, busy );
}


/**
 * @brief Najde dětské okno kreslené v posledním snímku, jehož jméno obsahuje @p part.
 *
 * @param part Část jména (ID dítěte, např. "##info_card_fs").
 * @return Okno, nebo NULL (neexistuje nebo se v posledním snímku nekreslilo).
 */
static ImGuiWindow *find_child ( const char *part )
{
    ImGuiContext &g = *GImGui;
    for ( int i = 0; i < g.Windows.Size; i++ ) {
        ImGuiWindow *w = g.Windows[i];
        if ( w->Active && strstr ( w->Name, part ) ) return w;
    }
    return NULL;
}


/**
 * @brief Ověří přítomnost pruhu a karet po ustálení pro model v s_info.
 *
 * @param bar  Očekávaný pruh `##info_bar`.
 * @param fs   Očekávaná karta `##info_card_fs`.
 * @param boot Očekávaná karta `##info_card_boot`.
 * @return 0 = OK, 1 = nesouhlasí.
 */
static int expect_cards ( bool bar, bool fs, bool boot )
{
    st_TEST_CTX ctx;
    settle ( TEST_PANEL_W, false );
    TEST_ASSERT ( find_child ( "##info_scroll" ) != NULL, "scroll area" );
    TEST_ASSERT ( find_child ( "##info_card_geometry" ) != NULL, "geometry card always" );
    TEST_ASSERT_EQ_INT ( find_child ( "##info_bar" ) != NULL, bar );
    TEST_ASSERT_EQ_INT ( find_child ( "##info_card_fs" ) != NULL, fs );
    TEST_ASSERT_EQ_INT ( find_child ( "##info_card_boot" ) != NULL, boot );
    ctx.destroy ();
    return 0;
}


/** @brief FSMZ, CP/M, MRS: pruh a tři karty; Boot only: GEOMETRY a BOOTSTRAP; disk bez FS: jen GEOMETRY. */
static int test_info_render_all_states ( void )
{
    TEST_ASSERT_EQ_INT ( load_info ( FX_FSMZ ), 0 );
    TEST_ASSERT_EQ_INT ( expect_cards ( true, true, true ), 0 );
    /* nesouhlasný čítač DINFO jen přidá upozornění do karty FILESYSTEM */
    s_info.fsmz_dinfo_mismatch = true;
    TEST_ASSERT_EQ_INT ( expect_cards ( true, true, true ), 0 );

    TEST_ASSERT_EQ_INT ( load_info ( FX_CPM_SD ), 0 );
    TEST_ASSERT_EQ_INT ( expect_cards ( true, true, true ), 0 );

    TEST_ASSERT_EQ_INT ( load_info ( FX_MRS ), 0 );
    TEST_ASSERT_EQ_INT ( expect_cards ( true, true, true ), 0 );

    TEST_ASSERT_EQ_INT ( load_info ( FX_BOOT_ONLY ), 0 );
    TEST_ASSERT_EQ_INT ( expect_cards ( false, false, true ), 0 );

    TEST_ASSERT_EQ_INT ( load_info ( FX_NO_FS ), 0 );
    TEST_ASSERT_EQ_INT ( expect_cards ( false, false, false ), 0 );

    /* nečitelný FS: karta FILESYSTEM zůstává (věta "Not readable."), pruh bez obsazenosti zmizí */
    TEST_ASSERT_EQ_INT ( load_info ( FX_CPM_SD ), 0 );
    s_info.fs_unreadable = true;
    s_info.has_usage = false;
    TEST_ASSERT_EQ_INT ( expect_cards ( false, true, true ), 0 );
    return 0;
}


/**
 * @brief Klik na "Show in Boot Sector" ve třech snímcích (najetí, stisk, uvolnění).
 *
 * @param busy Příznak úlohy session.
 * @param btn_y Výstup: horní hrana tlačítka (px obrazovky).
 * @return Akce, kterou vrátil některý ze snímků (SHOW_BOOT má přednost).
 */
static en_PANEL_INFO_ACTION click_show_boot ( bool busy, float *btn_y )
{
    ImGuiIO &io = ImGui::GetIO ();
    settle ( TEST_PANEL_W, busy );
    const ImVec4 r = ui_test_rect ( "info.show_boot" );
    *btn_y = r.y;
    const ImVec2 c ( ( r.x + r.z ) * 0.5f, ( r.y + r.w ) * 0.5f );
    en_PANEL_INFO_ACTION res = PANEL_INFO_ACTION_NONE;
    io.AddMousePosEvent ( c.x, c.y );
    if ( info_frame ( TEST_PANEL_W, busy ) == PANEL_INFO_ACTION_SHOW_BOOT ) res = PANEL_INFO_ACTION_SHOW_BOOT;
    io.AddMouseButtonEvent ( 0, true );
    if ( info_frame ( TEST_PANEL_W, busy ) == PANEL_INFO_ACTION_SHOW_BOOT ) res = PANEL_INFO_ACTION_SHOW_BOOT;
    io.AddMouseButtonEvent ( 0, false );
    if ( info_frame ( TEST_PANEL_W, busy ) == PANEL_INFO_ACTION_SHOW_BOOT ) res = PANEL_INFO_ACTION_SHOW_BOOT;
    if ( info_frame ( TEST_PANEL_W, busy ) == PANEL_INFO_ACTION_SHOW_BOOT ) res = PANEL_INFO_ACTION_SHOW_BOOT;
    return res;
}


/** @brief Busy: klik na zakázané tlačítko nevrátí akci, pruh upozornění posune karty dolů; bez busy klik vrátí SHOW_BOOT. */
static int test_info_busy_no_action ( void )
{
    TEST_ASSERT_EQ_INT ( load_info ( FX_CPM_SD ), 0 );

    float y_idle = 0.0f, y_busy = 0.0f, geo_idle = 0.0f, geo_busy = 0.0f;
    {
        st_TEST_CTX ctx;
        TEST_ASSERT_EQ_INT ( click_show_boot ( false, &y_idle ), PANEL_INFO_ACTION_SHOW_BOOT );
        ImGuiWindow *geo = find_child ( "##info_card_geometry" );
        TEST_ASSERT ( geo != NULL, "geometry card idle" );
        geo_idle = geo->Pos.y;
        ctx.destroy ();
    }
    {
        st_TEST_CTX ctx;
        TEST_ASSERT_EQ_INT ( click_show_boot ( true, &y_busy ), PANEL_INFO_ACTION_NONE );
        ImGuiWindow *geo = find_child ( "##info_card_geometry" );
        TEST_ASSERT ( geo != NULL, "geometry card busy" );
        geo_busy = geo->Pos.y;
        TEST_ASSERT ( find_child ( "##info_card_boot" ) != NULL, "boot card stays while busy" );
        ctx.destroy ();
    }
    TEST_ASSERT ( y_busy > y_idle, "button moved down by the notice bar" );
    TEST_ASSERT ( geo_busy > geo_idle, "cards below the notice bar" );
    return 0;
}


/**
 * @brief Změří nejširší text neproporcionálním písmem karty (počty bloků obsazenosti a hodnoty DPB).
 * @param with_dpb true = započítat i hodnoty DPB modelu (CP/M).
 * @return Šířka v px.
 */
static float widest_value_w ( bool with_dpb )
{
    st_PANEL_INFO_USAGE_ROW u[PANEL_INFO_MAX_USAGE_ROWS];
    const int nu = panel_info_usage_rows ( &s_info, u );
    st_PANEL_INFO_DPB_ROW dpb[PANEL_INFO_DPB_ROWS];
    const int nd = with_dpb ? panel_info_dpb_rows ( &s_info.cpm_dpb, dpb ) : 0;
    float w = 0.0f;
    ImGui::NewFrame ();
    {
        UiMonoFontScope mono;
        char num[24];
        for ( int i = 0; i < nu; i++ ) {
            snprintf ( num, sizeof ( num ), "%d", u[i].blocks );
            const float x = ImGui::CalcTextSize ( num ).x;
            if ( x > w ) w = x;
        }
        for ( int i = 0; i < nd; i++ ) {
            const float x = ImGui::CalcTextSize ( dpb[i].value ).x;
            if ( x > w ) w = x;
        }
    }
    ImGui::EndFrame ();
    return w;
}


/**
 * @brief V06: velikosti řádků obsazenosti ("2 KB") a výklad polí DPB stojí v jednom třetím sloupci.
 *
 * Třetí sloupec je jeden (render ho drží v jediném poli) a leží o stejnou
 * mezeru za nejširší hodnotou karty jako u FSMZ bez DPB, kde ho určují jen
 * počty bloků: na CP/M se tedy počítá i z hodnot DPB (dříve měl výklad DPB
 * vlastní sloupec o 8 px dál než "KB").
 */
static int test_info_fs_third_column_shared ( void )
{
    float gap = 0.0f;
    {
        TEST_ASSERT_EQ_INT ( load_info ( FX_FSMZ ), 0 );
        st_TEST_CTX ctx;
        settle ( TEST_PANEL_W, false );
        float value_x = -1.0f, third_x = -1.0f;
        panel_info_render_test_columns ( &value_x, &third_x );
        TEST_ASSERT ( value_x > 0.0f && third_x > value_x, "FSMZ columns measured" );
        gap = third_x - ( value_x + widest_value_w ( false ) );
        ctx.destroy ();
    }
    TEST_ASSERT_EQ_INT ( load_info ( FX_CPM_SD ), 0 );
    st_TEST_CTX ctx;
    settle ( TEST_PANEL_W, false );
    float value_x = -1.0f, third_x = -1.0f;
    panel_info_render_test_columns ( &value_x, &third_x );
    const float need = value_x + widest_value_w ( true ) + gap;
    char msg[160];
    snprintf ( msg, sizeof ( msg ), "third column %.1f, widest value incl. DPB + gap %.1f (gap %.1f)", (double) third_x,
               (double) need, (double) gap );
    TEST_ASSERT ( fabsf ( third_x - need ) <= 1.0f, msg );
    ctx.destroy ();
    return 0;
}


/** @brief Pod PANEL_INFO_TWO_COL_MIN_W jsou karty pod sebou (GEOMETRY, FILESYSTEM, BOOTSTRAP) a obsah je vyšší. */
static int test_info_narrow_one_column ( void )
{
    TEST_ASSERT_EQ_INT ( load_info ( FX_CPM_SD ), 0 );

    float wide_h = 0.0f;
    {
        st_TEST_CTX ctx;
        settle ( TEST_PANEL_W, false );
        ImGuiWindow *geo = find_child ( "##info_card_geometry" );
        ImGuiWindow *fs = find_child ( "##info_card_fs" );
        ImGuiWindow *scroll = find_child ( "##info_scroll" );
        TEST_ASSERT ( geo && fs && scroll, "wide: cards present" );
        TEST_ASSERT ( fs->Pos.x > geo->Pos.x, "wide: filesystem in the right column" );
        TEST_ASSERT ( fabsf ( fs->Pos.y - geo->Pos.y ) < 1.0f, "wide: columns start at the same y" );
        wide_h = scroll->ContentSize.y;
        ctx.destroy ();
    }
    {
        st_TEST_CTX ctx;
        settle ( TEST_NARROW_W, false );
        ImGuiWindow *geo = find_child ( "##info_card_geometry" );
        ImGuiWindow *fs = find_child ( "##info_card_fs" );
        ImGuiWindow *boot = find_child ( "##info_card_boot" );
        ImGuiWindow *scroll = find_child ( "##info_scroll" );
        TEST_ASSERT ( geo && fs && boot && scroll, "narrow: cards present" );
        TEST_ASSERT ( fabsf ( fs->Pos.x - geo->Pos.x ) < 1.0f, "narrow: one column" );
        TEST_ASSERT ( fs->Pos.y > geo->Pos.y, "narrow: filesystem below geometry" );
        TEST_ASSERT ( boot->Pos.y > fs->Pos.y, "narrow: bootstrap last" );
        TEST_ASSERT ( scroll->ContentSize.y > wide_h, "narrow: taller content" );
        ctx.destroy ();
    }
    return 0;
}


/**
 * @brief T2 M5: bublina zkráceného řádku jména bootstrapu převádí jméno stejně jako řádek karty.
 *
 * Model s originálním jménem v Sharp MZ ASCII (bajty 0xA1 a 0xC5 se v sadě
 * JP převádějí jinak než v záložním ASCII jménu) a záložním jménem
 * "Aa?": bublina pro JP UTF-8 i EU UTF-8 je mzname_display_convert()
 * jména v tomtéž kódování, mezera a typ, a pro JP se liší od záložního jména.
 */
static int test_info_boot_tip_uses_charset ( void )
{
    static st_PANEL_INFO_DATA d;
    memset ( &d, 0, sizeof ( d ) );
    const uint8_t mz[3] = { 0x41, 0xA1, 0xC5 };
    memcpy ( d.mz_boot_name, mz, sizeof ( mz ) );
    d.mz_boot_name_len = 3;
    snprintf ( d.boot_name, sizeof ( d.boot_name ), "%s", "Aa?" );
    d.boot_type_msgid = "Normal";

    const int charsets[2] = { MZDSK_NAME_CHARSET_JP_UTF8, MZDSK_NAME_CHARSET_EU_UTF8 };
    for ( int i = 0; i < 2; i++ ) {
        char conv[96], expect[128], tip[128];
        mzname_display_convert ( d.mz_boot_name, d.mz_boot_name_len, conv, (int) sizeof ( conv ), charsets[i] );
        snprintf ( expect, sizeof ( expect ), "%s Normal", conv );
        panel_info_boot_tip_text ( &d, charsets[i], tip, sizeof ( tip ) );
        TEST_ASSERT_EQ_STR ( tip, expect );
        if ( charsets[i] == MZDSK_NAME_CHARSET_JP_UTF8 ) {
            TEST_ASSERT ( strcmp ( conv, d.boot_name ) != 0, "JP conversion differs from the ASCII fallback" );
        }
    }

    char tip[8];
    panel_info_boot_tip_text ( NULL, MZDSK_NAME_CHARSET_EU_UTF8, tip, sizeof ( tip ) );
    TEST_ASSERT_EQ_STR ( tip, "" );
    return 0;
}


int main ( void )
{
    memory_driver_init ();
    TEST_INIT ();

    RUN_TEST ( test_info_render_all_states );
    RUN_TEST ( test_info_busy_no_action );
    RUN_TEST ( test_info_narrow_one_column );
    RUN_TEST ( test_info_fs_third_column_shared );
    RUN_TEST ( test_info_boot_tip_uses_charset );

    TEST_SUMMARY ();
}
