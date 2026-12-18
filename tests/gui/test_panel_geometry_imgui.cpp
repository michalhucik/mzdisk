/**
 * @file test_panel_geometry_imgui.cpp
 * @brief Headless testy render vrstvy Geometry (panel_geometry_render()) a řádku výsledku panel_maint_result_line().
 *
 * Ověřuje šipky tabulky stop (jen s fokusem tabulky a bez modálu, přes
 * řádky skupin stejných stop K09), stav během úlohy session (busy: formulář
 * se nekreslí, pending_* se shodí), že řádek výsledku mimo kartu se nakreslí
 * pro úspěch i chybu a že se souhrn lišty v úzkém okně (760 px) zkrátí
 * výpustkou s celým textem v bublině, místo aby přetekl pravou hranou.
 * V okně 900 x 600 (en, cs, de) je důvod zakázané úpravy stopy vidět bez posunu
 * hned pod tlačítkem a po neúspěchu formulář dojede na řádek výsledku.
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_panel_map_imgui.cpp). Geometrie se skládá ručně (make_data(): 10 různých
 * stop 9 x 512 B; make_data_groups(): 20 stop CP/M SD se skupinou 2-19) bez disku; panel_geometry_render() dostane disc NULL. Každý
 * snímek kreslí okno "panel" na (100, 100) velikosti plochy panelu při
 * 1280 x 800 (1047 x 682), v prvním snímku mu dá fokus. Klávesa i tlačítko
 * myši se stisknou před snímkem a uvolní po něm; klávesa přichází až po
 * TEST_SETTLE_FRAMES snímcích, aby se ustálil fokus okna i otevřený modál.
 */

#include <math.h>
#include <string.h>
#include <stdio.h>

#include "test_framework.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/imgui/imgui_internal.h"
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/ui_form.h"
#include "mzdisk/libs/uikit/ui_scale.h"
#include "mzdisk/libs/uikit/ui_table_tool.h"
#include "mzdisk/libs/uikit/ui_tokens.h"
#include "mzdisk/libs/uikit/ui_widgets.h"

#include "dialogs.h"
#include "dialogs_imgui.h"
#include "panels/panel_geometry_imgui.h"
#include "panels/panel_maint_imgui.h"

extern "C" {
#include "panels/panel_geometry.h"
}

/* přepínač jazyka (test_use_lang(), st_TEST_LANG_GUARD) a kontrola MZDISK_TEST_LOCALE_DIR */
#include "gui/test_lang.h"

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/** @brief Počet snímků bez klávesy před stiskem (fokus okna, otevření modálu). */
#define TEST_SETTLE_FRAMES 3

/** @brief Bod uvnitř tabulky stop (sloupce TRACK a SIDE, některý řádek stopy) v souřadnicích obrazovky. */
#define TEST_TABLE_X 160.0f

/** @brief Svislá souřadnice bodu v tabulce stop (pod lištou a záhlavím tabulky). */
#define TEST_TABLE_Y 300.0f


/** @brief Geometrie testu (velká, proto statická). */
static st_PANEL_GEOMETRY_DATA s_geom;

/** @brief Editační model testu. */
static st_PANEL_GEOM_EDIT_DATA s_edit;


/**
 * @brief Složí geometrii bez disku: 10 stop, 2 strany, 9 x 512 B; výběr stopa 0.
 *
 * ID sektorů jsou na každé stopě posunuté (stopa t začíná ID t + 1), takže
 * žádné dvě sousední stopy nejsou stejné a tabulka má 10 řádků bez skupin (K09).
 *
 * @post s_edit.sel_track == 0, pending_* false.
 */
static void make_data ( void )
{
    memset ( &s_geom, 0, sizeof ( s_geom ) );
    s_geom.is_loaded = true;
    s_geom.sides = 2;
    s_geom.total_tracks = 10;
    s_geom.max_sectors = 9;
    for ( int t = 0; t < 10; t++ ) {
        s_geom.tracks[t].sectors = 9;
        s_geom.tracks[t].sector_size = 512;
        s_geom.tracks[t].filler = 0xE5;
        for ( int i = 0; i < 9; i++ ) {
            s_geom.tracks[t].sector_ids[i] = (uint8_t) ( t + i + 1 );
            s_geom.tracks[t].sector_sizes[i] = 512;
        }
    }
    /* výběr stopy 0 jako po panel_geom_edit_init() (memset); -1 by přenačtení nechalo bez výběru */
    memset ( &s_edit, 0, sizeof ( s_edit ) );
    panel_geom_edit_after_reload ( &s_edit, &s_geom );
}


/**
 * @brief Složí geometrii CP/M SD bez disku: 20 stop, 2 strany; stopa 1 je 16 x 256 B inv, ostatní 9 x 512 B s ID 1..9.
 *
 * Řádky tabulky: {0,1}, {1,1}, {2,18} (skupina sbalená po after_reload).
 *
 * @post s_edit.sel_track == 0, group_open[] celé false.
 */
static void make_data_groups ( void )
{
    memset ( &s_geom, 0, sizeof ( s_geom ) );
    s_geom.is_loaded = true;
    s_geom.sides = 2;
    s_geom.total_tracks = 20;
    s_geom.max_sectors = 16;
    for ( int t = 0; t < 20; t++ ) {
        st_PANEL_GEOMETRY_TRACK *tr = &s_geom.tracks[t];
        const bool boot = ( t == 1 );
        tr->sectors = boot ? 16 : 9;
        tr->sector_size = boot ? 256 : 512;
        tr->is_inverted = boot;
        tr->filler = boot ? 0xFF : 0xE5;
        for ( int i = 0; i < tr->sectors; i++ ) {
            tr->sector_ids[i] = (uint8_t) ( i + 1 );
            tr->sector_sizes[i] = tr->sector_size;
        }
    }
    /* výběr stopy 0 jako po panel_geom_edit_init() (memset); -1 by přenačtení nechalo bez výběru */
    memset ( &s_edit, 0, sizeof ( s_edit ) );
    panel_geom_edit_after_reload ( &s_edit, &s_geom );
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
 * @brief Vstup jednoho snímku testu.
 */
typedef struct st_FRAME_IN {
    bool first;     /**< První snímek testu (okno "panel" dostane fokus). */
    ImGuiKey key;   /**< Klávesa stisknutá v tomto snímku; ImGuiKey_None = žádná. */
    bool click;     /**< Stisk levého tlačítka myši v bodě tabulky (uvolní se po snímku). */
    bool busy;      /**< Parametr busy pro panel_geometry_render(). */
} st_FRAME_IN;


/**
 * @brief Jeden snímek s oknem "panel": kreslí extra a pak panel Geometry.
 *
 * @param in    Vstup snímku.
 * @param extra Tělo kreslené v okně před panelem (modál).
 */
template <typename F> static void geom_frame ( const st_FRAME_IN &in, F extra )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    io.AddMousePosEvent ( TEST_TABLE_X, TEST_TABLE_Y );
    if ( in.key != ImGuiKey_None ) io.AddKeyEvent ( in.key, true );
    if ( in.click ) io.AddMouseButtonEvent ( ImGuiMouseButton_Left, true );
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( 1047.0f, 682.0f ) );
    if ( in.first ) ImGui::SetNextWindowFocus ();
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
    extra ( in.first );
    bool dirty = false, reload = false;
    panel_geometry_render ( &s_geom, &s_edit, NULL, in.busy, &dirty, &reload );
    ImGui::End ();
    ImGui::Render ();
    if ( in.key != ImGuiKey_None ) io.AddKeyEvent ( in.key, false );
    if ( in.click ) io.AddMouseButtonEvent ( ImGuiMouseButton_Left, false );
}


/** @brief Snímek bez dalšího obsahu okna. */
static void geom_frame ( const st_FRAME_IN &in )
{
    geom_frame ( in, [] ( bool ) {} );
}


/**
 * @brief Ustálí okno a klikne do tabulky stop (tabulka dostane fokus a vybere řádek pod myší).
 * @return sel_track po kliknutí.
 */
static int focus_table ( void )
{
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame ( { i == 0, ImGuiKey_None, false, false } );
    geom_frame ( { false, ImGuiKey_None, true, false } );
    geom_frame ( { false, ImGuiKey_None, false, false } );
    return s_edit.sel_track;
}


/**
 * @brief Najde dětské okno, jehož jméno obsahuje @p part (ImGui skládá "rodič/jméno_ID").
 * @param part Část jména.
 * @return Okno nebo NULL.
 */
static ImGuiWindow *find_child ( const char *part )
{
    ImGuiContext &g = *GImGui;
    for ( int i = 0; i < g.Windows.Size; i++ ) {
        if ( strstr ( g.Windows[i]->Name, part ) ) return g.Windows[i];
    }
    return NULL;
}


/** @brief Klik do tabulky vybere řádek, šipka dolů posune výběr o stopu, nahoru zpět. */
static int test_geom_keys_focused_table_move_selection ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    const int s = focus_table ();
    TEST_ASSERT ( s >= 0 && s < 9, "click selected a row in the table" );
    geom_frame ( { false, ImGuiKey_DownArrow, false, false } );
    TEST_ASSERT_EQ_INT ( s_edit.sel_track, s + 1 );
    geom_frame ( { false, ImGuiKey_None, false, false } );
    geom_frame ( { false, ImGuiKey_UpArrow, false, false } );
    TEST_ASSERT_EQ_INT ( s_edit.sel_track, s );
    ctx.destroy ();
    return 0;
}


/** @brief Fokus má okno panelu, ne tabulka (bez kliknutí): šipka výběr nemění. */
static int test_geom_keys_unfocused_table ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame ( { i == 0, ImGuiKey_None, false, false } );
    geom_frame ( { false, ImGuiKey_DownArrow, false, false } );
    ctx.destroy ();
    TEST_ASSERT_EQ_INT ( s_edit.sel_track, 0 );
    return 0;
}


/** @brief Bez fokusu tabulky šipky a Enter nestisknou tlačítko nad panelem (bug 2026-12-17-024). */
static int test_geom_keys_not_to_toolbar ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    static int pressed;
    pressed = 0;
    auto toolbar = [] ( bool ) { if ( ImGui::Button ( "Open" ) ) pressed++; };
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame ( { i == 0, ImGuiKey_None, false, false }, toolbar );
    geom_frame ( { false, ImGuiKey_DownArrow, false, false }, toolbar );
    geom_frame ( { false, ImGuiKey_None, false, false }, toolbar );
    geom_frame ( { false, ImGuiKey_Enter, false, false }, toolbar );
    for ( int i = 0; i < 3; i++ ) geom_frame ( { false, ImGuiKey_None, false, false }, toolbar );
    TEST_ASSERT_EQ_INT ( pressed, 0 );
    TEST_ASSERT_EQ_INT ( s_edit.sel_track, 0 );
    return 0;
}


/** @brief S otevřeným modálem vrstvy dialogů šipka výběr stopy nemění. */
static int test_geom_keys_ignored_in_modal ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    const int s = focus_table ();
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
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame ( { false, ImGuiKey_None, false, false }, modal );
    geom_frame ( { false, ImGuiKey_DownArrow, false, false }, modal );
    TEST_ASSERT ( still_open, "modal is open" );
    ctx.destroy ();
    TEST_ASSERT_EQ_INT ( s_edit.sel_track, s );
    return 0;
}


/** @brief busy: sloupec úprav nemá formulář (jen pruh), pending_* se shodí a žádný modál se neotevře. */
static int test_geom_busy_hides_form ( void )
{
    st_TEST_CTX ctx;
    make_data ();
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame ( { i == 0, ImGuiKey_None, false, false } );
    ImGuiWindow *w = find_child ( "##geom_edit" );
    TEST_ASSERT_NOT_NULL ( w );
    const float form_h = w->ContentSize.y;

    s_edit.pending_ct = true;
    s_edit.pending_at = true;
    s_edit.pending_sh = true;
    s_edit.pending_si = true;
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame ( { false, ImGuiKey_None, false, true } );
    w = find_child ( "##geom_edit" );
    TEST_ASSERT_NOT_NULL ( w );
    const float busy_h = w->ContentSize.y;
    const int popups = GImGui->OpenPopupStack.Size;
    ctx.destroy ();

    char msg[96];
    snprintf ( msg, sizeof ( msg ), "busy column %.0f px, form %.0f px", (double) busy_h, (double) form_h );
    TEST_ASSERT ( form_h > 200.0f && busy_h < form_h / 3.0f, msg );
    TEST_ASSERT ( !s_edit.pending_ct && !s_edit.pending_at && !s_edit.pending_sh && !s_edit.pending_si,
                  "pending cleared while busy" );
    TEST_ASSERT_EQ_INT ( popups, 0 );
    return 0;
}


/**
 * @brief Výška obsahu posuvného okna tabulky stop (roste s počtem kreslených řádků).
 * @return ContentSize.y okna tabulky "geom_tracks_tbl", nebo -1 když okno neexistuje.
 */
static float table_content_h ( void )
{
    ImGuiWindow *w = find_child ( "geom_tracks_tbl" );
    return w ? w->ContentSize.y : -1.0f;
}


/** @brief K09: šipka dolů ze stopy 1 vybere první stopu sbalené skupiny 2-19 a skupinu rozbalí (tabulka má o 18 řádků víc). */
static int test_geom_keys_over_rows ( void )
{
    st_TEST_CTX ctx;
    make_data_groups ();
    TEST_ASSERT ( !s_edit.group_open[2], "group collapsed after reload" );
    /* klik do tabulky (pod řádky) jí dá fokus */
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame ( { i == 0, ImGuiKey_None, false, false } );
    geom_frame ( { false, ImGuiKey_None, true, false } );
    geom_frame ( { false, ImGuiKey_None, false, false } );
    panel_geom_edit_select_track ( &s_edit, &s_geom, 1 );
    geom_frame ( { false, ImGuiKey_None, false, false } );
    geom_frame ( { false, ImGuiKey_None, false, false } );
    const float h_closed = table_content_h ();

    geom_frame ( { false, ImGuiKey_DownArrow, false, false } );
    const int sel = s_edit.sel_track;
    const bool open = s_edit.group_open[2];
    geom_frame ( { false, ImGuiKey_None, false, false } );
    geom_frame ( { false, ImGuiKey_None, false, false } );
    const float h_open = table_content_h ();
    const float row_h = ui_px ( UI_TOOL_ROW_H );
    ctx.destroy ();

    TEST_ASSERT_EQ_INT ( sel, 2 );
    TEST_ASSERT ( open, "down arrow opened the group" );
    char msg[96];
    snprintf ( msg, sizeof ( msg ), "table content %.0f px -> %.0f px (18 rows of %.0f px)", (double) h_closed,
               (double) h_open, (double) row_h );
    TEST_ASSERT ( h_closed > 0.0f && fabsf ( ( h_open - h_closed ) - 18.0f * row_h ) < 2.0f, msg );
    return 0;
}


/**
 * @brief Šířka okna panelu, která v testu dává souhrnu lišty stejné místo jako aplikace při šířce okna 760 px.
 *
 * Aplikace (snímek `cpmsd.dsk` 760 x 700 při 1,0 před opravou): levá skupina
 * lišty x 217..521 (tlačítka s ikonami), pravý okraj obsahu x 742 (souhrn při
 * 1280 px končí na x 1261, okno o 520 px užší), souhrnu zbývá
 * 742 - 522 - 16 = 204 px a souhrn "160 tracks  2 sides  80 per side" má
 * 232 px. V tomto headless kontextu jsou tlačítka bez ikon (levá skupina
 * x 108..366, změřeno z vrcholů kresby); okno 494 px dává pravý okraj obsahu
 * 100 + 494 - 8 = 586, tedy stejných 204 px pro souhrn. Proč headless
 * kontext ikonu nenajde, není ověřeno [neověřeno].
 */
#define TEST_PANEL_W_760 494.0f

/** @brief Výška plochy panelu při okně 760 x 700 (682 px plochy při 800 px výšky okna). */
#define TEST_PANEL_H_700 582.0f


/**
 * @brief Snímek okna "panel" dané velikosti s myší v daném bodě (souhrn lišty v úzkém okně).
 *
 * @param w     Šířka okna panelu.
 * @param h     Výška okna panelu.
 * @param mouse Poloha myši (souřadnice obrazovky).
 * @param first První snímek (okno dostane fokus).
 */
static void geom_frame_sized ( float w, float h, ImVec2 mouse, bool first )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    io.AddMousePosEvent ( mouse.x, mouse.y );
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( w, h ) );
    if ( first ) ImGui::SetNextWindowFocus ();
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
    bool dirty = false, reload = false;
    panel_geometry_render ( &s_geom, &s_edit, NULL, false, &dirty, &reload );
    ImGui::End ();
    ImGui::Render ();
}


/**
 * @brief Pravá hrana kresby v řádku lišty panelu (nejvyšší x vrcholů seznamu kreslení okna v pásu lišty).
 *
 * Písmo ImGui vynechá jen znaky celé za ořezem; znak přes pravou hranu má
 * vrcholy za ní, takže přetečení souhrnu je vidět jako x za okrajem obsahu.
 *
 * @param w Okno panelu po snímku.
 * @return Nejvyšší x vrcholu v pásu y lišty; 0 = v pásu nic.
 */
static float toolbar_row_max_x ( const ImGuiWindow *w )
{
    const float y0 = w->ContentRegionRect.Min.y;
    const float y1 = y0 + ui_px ( UI_CONTROL_H );
    float mx = 0.0f;
    const ImDrawList *dl = w->DrawList;
    for ( int i = 0; i < dl->VtxBuffer.Size; i++ ) {
        const ImVec2 p = dl->VtxBuffer[i].pos;
        if ( p.y >= y0 && p.y <= y1 && p.x > mx ) mx = p.x;
    }
    return mx;
}


/**
 * @brief Souhrn lišty při šířce okna 760 px nepřesáhne pravý okraj; celý text je v bublině (D4 úkol 4).
 *
 * Geometrie 160 stop (CP/M SD jako `cpmsd.dsk`, souhrn "160 tracks  2 sides
 * 80 per side"). Měří pravou hranu kresby v pásu lišty (toolbar_row_max_x())
 * proti pravé hraně plochy obsahu. Při 1047 px (okno 1280)
 * zůstane souhrn celý a končí na pravém okraji, bez bubliny.
 */
static int test_geom_summary_fits_760 ( void )
{
    st_TEST_CTX ctx;
    make_data_groups ();
    for ( int t = 20; t < 160; t++ ) s_geom.tracks[t] = s_geom.tracks[2];
    s_geom.total_tracks = 160;
    panel_geom_edit_after_reload ( &s_edit, &s_geom );

    const ImVec2 away ( 5.0f, 5.0f );
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame_sized ( TEST_PANEL_W_760, TEST_PANEL_H_700, away, i == 0 );
    ImGuiWindow *w = ImGui::FindWindowByName ( "panel" );
    TEST_ASSERT_NOT_NULL ( w );
    const float right = w->ContentRegionRect.Max.x;
    const float row_x = toolbar_row_max_x ( w );
    char msg[128];
    snprintf ( msg, sizeof ( msg ), "toolbar drawing ends at %.1f, content edge %.1f", (double) row_x, (double) right );
    TEST_ASSERT ( row_x > 0.0f && row_x <= right + 0.5f, msg );

    /* bublina nad zkráceným souhrnem (vpravo na liště) ukáže celý text */
    const ImVec2 over ( right - 4.0f, w->ContentRegionRect.Min.y + ui_px ( UI_CONTROL_H ) * 0.5f );
    const char *tip = NULL;
    for ( int i = 0; i < 90 && !tip; i++ ) {
        geom_frame_sized ( TEST_PANEL_W_760, TEST_PANEL_H_700, over, false );
        tip = ui_widgets_test_tooltip_text ();
    }
    TEST_ASSERT_NOT_NULL ( tip );
    TEST_ASSERT_EQ_STR ( tip, "160 tracks  2 sides  80 per side" );

    /* široké okno: celý souhrn, pravý okraj, bez bubliny */
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame_sized ( 1047.0f, 682.0f, away, false );
    w = ImGui::FindWindowByName ( "panel" );
    const float wide_x = toolbar_row_max_x ( w );
    snprintf ( msg, sizeof ( msg ), "wide: summary ends at %.1f, edge %.1f", (double) wide_x,
               (double) w->ContentRegionRect.Max.x );
    TEST_ASSERT ( wide_x <= w->ContentRegionRect.Max.x + 0.5f && wide_x > w->ContentRegionRect.Max.x - 4.0f, msg );
    tip = NULL;
    const ImVec2 over_wide ( w->ContentRegionRect.Max.x - 4.0f, over.y );
    for ( int i = 0; i < 90 && !tip; i++ ) {
        geom_frame_sized ( 1047.0f, 682.0f, over_wide, false );
        tip = ui_widgets_test_tooltip_text ();
    }
    TEST_ASSERT ( tip == NULL, "wide: no tooltip" );
    return 0;
}


/** @brief Šířka okna panelu při okně aplikace 900 x 600 (1280 px = 1047 px panelu). */
#define TEST_PANEL_W_900 667.0f

/** @brief Výška okna panelu při okně aplikace 900 x 600 (800 px = 682 px panelu). */
#define TEST_PANEL_H_600 482.0f


/** @brief Ustálí panel v okně 900 x 600 a vrátí rozvržení formuláře posledního snímku. */
static st_PANEL_GEOMETRY_TEST_FORM form_900x600 ( void )
{
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ )
        geom_frame_sized ( TEST_PANEL_W_900, TEST_PANEL_H_600, ImVec2 ( 5.0f, 5.0f ), i == 0 );
    return panel_geometry_imgui_test_form ();
}


/** @brief Zda je prvek nakreslený a celý ve viditelné části formuláře. */
static bool form_visible ( const st_PANEL_GEOMETRY_TEST_FORM &f, ImVec2 item )
{
    return item.y > item.x && item.x >= f.view.x - 0.01f && item.y <= f.view.y + 0.01f;
}


/**
 * @brief Důvod zakázané úpravy v okně 900 x 600 leží hned pod tlačítkem a neposouvá oddíl pod ním (en, cs, de).
 *
 * Stavy Change Track: beze změny (vidět bez posunu ve všech jazycích), vlastní
 * mapa s málo ID; Write Sector IDs: stopa bez sektorů. V cs a de je formulář
 * pod tabulkou a v posledních dvou stavech leží tlačítko i důvod pod hranou
 * panelu, proto se tam ověřuje jen poloha důvodu vůči tlačítku.
 */
static int test_geom_reason_visible_900x600 ( void )
{
    static const char *const langs[3] = { "en", "cs", "de" };
    st_TEST_LANG_GUARD guard;
    char msg[128];
    for ( int l = 0; l < 3; l++ ) {
        if ( !test_use_lang ( langs[l] ) ) {
            printf ( "\n    language %s skipped (no .mo, run make gui)", langs[l] );
            continue;
        }
        st_TEST_CTX ctx;
        make_data_groups ();
        st_PANEL_GEOMETRY_TEST_FORM f = form_900x600 ();
        snprintf ( msg, sizeof ( msg ), "%s: unchanged: reason %.0f..%.0f in view %.0f..%.0f, button ends %.0f", langs[l],
                   (double) f.ct_reason.x, (double) f.ct_reason.y, (double) f.view.x, (double) f.view.y, (double) f.ct_button.y );
        TEST_ASSERT ( form_visible ( f, f.ct_reason ) && form_visible ( f, f.ct_button ), msg );
        TEST_ASSERT ( fabsf ( f.ct_reason.x - f.ct_button.y - UI_FORM_HINT_GAP ) < 1.0f, msg );
        const float below = f.ids_button.x;

        /* platná změna: bez důvodu, oddíl SECTOR IDS zůstane na místě */
        s_edit.ct_sectors = 8;
        f = form_900x600 ();
        TEST_ASSERT ( f.ct_reason.y == 0.0f, "valid change has no reason" );
        TEST_ASSERT ( fabsf ( f.ids_button.x - below ) < 0.5f, "the section below does not move" );

        /* vlastní mapa s málo ID (řádek mapy navíc) */
        s_edit.ct_order_idx = 3;
        snprintf ( s_edit.ct_custom_map, sizeof ( s_edit.ct_custom_map ), "%s", "1,2" );
        f = form_900x600 ();
        snprintf ( msg, sizeof ( msg ), "%s: bad map: reason %.0f..%.0f in view %.0f..%.0f", langs[l],
                   (double) f.ct_reason.x, (double) f.ct_reason.y, (double) f.view.x, (double) f.view.y );
        TEST_ASSERT ( l != 0 || form_visible ( f, f.ct_reason ), msg );
        TEST_ASSERT ( fabsf ( f.ct_reason.x - f.ct_button.y - UI_FORM_HINT_GAP ) < 1.0f, msg );

        /* stopa bez sektorů */
        s_geom.tracks[0].sectors = 0;
        panel_geom_edit_after_reload ( &s_edit, &s_geom );
        f = form_900x600 ();
        snprintf ( msg, sizeof ( msg ), "%s: no sectors: reason %.0f..%.0f in view %.0f..%.0f", langs[l],
                   (double) f.ids_reason.x, (double) f.ids_reason.y, (double) f.view.x, (double) f.view.y );
        TEST_ASSERT ( l != 0 || form_visible ( f, f.ids_reason ), msg );
        TEST_ASSERT ( fabsf ( f.ids_reason.x - f.ids_button.y - UI_FORM_HINT_GAP ) < 1.0f, msg );
    }
    return 0;
}


/** @brief Neúspěch operace potvrzené v modálu posune formulář jednou na řádek výsledku; úspěch ani další snímky ho neposouvají. */
static int test_geom_failure_scrolls_to_result ( void )
{
    st_TEST_CTX ctx;
    make_data_groups ();
    s_edit.show_result = true;
    s_edit.is_error = true;
    snprintf ( s_edit.result_msg, sizeof ( s_edit.result_msg ), "%s", "Change track 0 failed" );
    st_PANEL_GEOMETRY_TEST_FORM f = form_900x600 ();
    TEST_ASSERT ( f.result.y > f.view.y, "the result line is below the panel edge" );
    s_edit.scroll_to_result = true;
    f = form_900x600 ();
    TEST_ASSERT ( !s_edit.scroll_to_result && form_visible ( f, f.result ), "the result line is visible after a failure" );

    /* uživatel odroluje zpátky: další snímky ho nechají */
    ImGuiWindow *form = find_child ( "##geom_edit" );
    TEST_ASSERT_NOT_NULL ( form );
    ImGui::SetScrollY ( form, 0.0f );
    f = form_900x600 ();
    TEST_ASSERT ( form->Scroll.y == 0.0f, "the form is not scrolled again" );

    /* o posun žádá neúspěch operace (disc NULL = panel_geom_edit_change_track() selže) */
    s_edit.ct_sectors = 8;
    s_edit.pending_ct = true;
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) geom_frame ( { i == 0, ImGuiKey_None, false, false } );
    bool asked = false;
    static const ImGuiKey keys[2] = { ImGuiKey_Tab, ImGuiKey_Space };
    for ( int k = 0; k < 2; k++ ) {
        geom_frame ( { false, keys[k], false, false } );
        asked = asked || s_edit.scroll_to_result;
        for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) {
            geom_frame ( { false, ImGuiKey_None, false, false } );
            asked = asked || s_edit.scroll_to_result;
        }
    }
    TEST_ASSERT ( !s_edit.pending_ct && s_edit.last_op != NULL, "Change was confirmed" );
    TEST_ASSERT ( asked, "a failed operation asks for the scroll" );
    return 0;
}


/** @brief panel_maint_result_line() se nakreslí pro úspěch i chybu, panel_maint_result_tone() i pro nálezy (WARN, D6); každý posune kurzor, NULL nic nekreslí. */
static int test_maint_result_line_smoke ( void )
{
    st_TEST_CTX ctx;
    float y0 = 0.0f, y1 = 0.0f, y2 = 0.0f, y3 = 0.0f, y4 = 0.0f;
    for ( int f = 0; f < 2; f++ ) {
        ImGuiIO &io = ImGui::GetIO ();
        io.DeltaTime = 1.0f / 60.0f;
        ImGui::NewFrame ();
        ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
        ImGui::SetNextWindowSize ( ImVec2 ( 400.0f, 300.0f ) );
        ImGui::Begin ( "result", NULL, ImGuiWindowFlags_NoSavedSettings );
        y0 = ImGui::GetCursorPosY ();
        panel_maint_result_line ( true, "Sector IDs written to track 0." );
        y1 = ImGui::GetCursorPosY ();
        panel_maint_result_line ( false, "Shrink to 159 tracks failed because the count must be even on two sides." );
        y2 = ImGui::GetCursorPosY ();
        panel_maint_result_line ( true, NULL );
        y3 = ImGui::GetCursorPosY ();
        panel_maint_result_tone ( UI_STATUS_WARN, "2 files with errors" );
        y4 = ImGui::GetCursorPosY ();
        ImGui::End ();
        ImGui::Render ();
    }
    ctx.destroy ();
    TEST_ASSERT ( y1 > y0, "ok line advances cursor" );
    TEST_ASSERT ( y2 > y1, "error line advances cursor" );
    TEST_ASSERT ( y3 == y2, "NULL text draws nothing" );
    TEST_ASSERT ( y4 > y3, "warn line advances cursor" );
    return 0;
}


int main ( void )
{
    TEST_INIT ();

    RUN_TEST ( test_geom_keys_focused_table_move_selection );
    RUN_TEST ( test_geom_keys_unfocused_table );
    RUN_TEST ( test_geom_keys_not_to_toolbar );
    RUN_TEST ( test_geom_keys_ignored_in_modal );
    RUN_TEST ( test_geom_busy_hides_form );
    RUN_TEST ( test_geom_keys_over_rows );
    RUN_TEST ( test_maint_result_line_smoke );
    RUN_TEST ( test_geom_summary_fits_760 );
    RUN_TEST ( test_geom_reason_visible_900x600 );
    RUN_TEST ( test_geom_failure_scrolls_to_result );

    TEST_SUMMARY ();
}
