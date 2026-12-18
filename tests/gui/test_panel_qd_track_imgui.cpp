/**
 * @file test_panel_qd_track_imgui.cpp
 * @brief Headless testy render vrstvy panelu Track Quick Disku (panel_qd_track_render()): úzké okno, detail, stavy.
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_panel_map_imgui.cpp). Dokumenty vznikají v paměti přes gui/fx_qd.h.
 * Každý snímek kreslí okno "panel" na (100, 100) zadané velikosti; plocha
 * panelu při 1280 x 800 je 1047 x 682, při šířce okna 760 je 543 x 682.
 *
 * "Nic mimo okno" se ověřuje nad seznamy kreslení okna panelu a všech jeho
 * vnořených oken: obal vrcholů každého příkazu (bez ořezu, takže se projeví
 * i geometrie, kterou by ořezový obdélník skryl) musí ležet uvnitř okna
 * panelu s tolerancí 1,5 px na vyhlazení okraje pozadí okna.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include <stdio.h>
#include <float.h>

#include "test_framework.h"
#include "fx_qd.h"
#include "test_lang.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/imgui/imgui_internal.h"
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/ui_scale.h"
#include "mzdisk/libs/uikit/ui_table_tool.h"
#include "mzdisk/libs/uikit/ui_tokens.h"

#include "panels/panel_qd_track_imgui.h"
#include "config.h"

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/**
 * @brief Náhrada buňky jména FSMZ z panel_fsmz_imgui.cpp (panel_map_imgui.cpp na ni jen odkazuje).
 * @param mz_name Nepoužito.
 * @param charset Nepoužito.
 */
extern "C" void panel_fsmz_name_cell_raw ( const char *mz_name, int charset )
{
    (void) mz_name;
    (void) charset;
}


/**
 * @brief Náhrada převodu jména FSMZ z panel_fsmz.c (panel_map_imgui.cpp na ni jen odkazuje).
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


/** @brief Model panelu testu (alokace uvolní panel_qd_track_reset()). */
static st_PANEL_QD_TRACK_DATA s_d;

/** @brief Model Info testu (počet a text nálezů). */
static st_PANEL_QD_INFO_DATA s_info;


/**
 * @brief Vytvoří headless kontext ImGui jako aplikace: písma uikit, měřítko 1,0.
 * @return Nový kontext (aktuální).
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
 * @brief Jeden snímek s oknem "panel" dané velikosti a panelem Track.
 * @param doc Dokument.
 * @param w   Šířka okna panelu.
 * @param h   Výška okna panelu.
 * @return Výsledek panel_qd_track_render().
 */
static st_PANEL_QD_TRACK_FRAME track_frame ( const st_MZDSK_QD_DOC *doc, float w, float h )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( w, h ) );
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar );
    const st_PANEL_QD_TRACK_FRAME f = panel_qd_track_render ( &s_d, doc, &s_info, false );
    ImGui::End ();
    ImGui::Render ();
    return f;
}


/**
 * @brief Ověří, že nic z okna panelu a jeho vnořených oken není nakreslené mimo okno panelu.
 * @param panel Okno panelu.
 * @return Počet příkazů kreslení, jejichž obal vrcholů přesahuje okno (0 = v pořádku).
 */
static int count_outside ( ImGuiWindow *panel )
{
    ImGuiContext &g = *ImGui::GetCurrentContext ();
    const ImRect pr = panel->Rect ();
    int bad = 0;
    for ( int wi = 0; wi < g.Windows.Size; wi++ ) {
        ImGuiWindow *w = g.Windows[wi];
        if ( !w->Active || w->RootWindow != panel ) continue;
        ImDrawList *dl = w->DrawList;
        for ( int ci = 0; ci < dl->CmdBuffer.Size; ci++ ) {
            const ImDrawCmd &cmd = dl->CmdBuffer[ci];
            if ( cmd.ElemCount == 0 || cmd.UserCallback ) continue;
            ImRect bb ( FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX );
            for ( unsigned e = 0; e < cmd.ElemCount; e++ ) {
                const ImDrawVert &v = dl->VtxBuffer[cmd.VtxOffset + dl->IdxBuffer[cmd.IdxOffset + e]];
                bb.Add ( v.pos );
            }
            if ( bb.Min.x >= bb.Max.x || bb.Min.y >= bb.Max.y ) continue;
            if ( bb.Min.x < pr.Min.x - 1.5f || bb.Min.y < pr.Min.y - 1.5f || bb.Max.x > pr.Max.x + 1.5f
                 || bb.Max.y > pr.Max.y + 1.5f ) {
                fprintf ( stderr, "    outside: window %s cmd %d bb (%.1f,%.1f)-(%.1f,%.1f) panel (%.1f,%.1f)-(%.1f,%.1f)\n",
                          w->Name, ci, bb.Min.x, bb.Min.y, bb.Max.x, bb.Max.y, pr.Min.x, pr.Min.y, pr.Max.x, pr.Max.y );
                bad++;
            }
        }
    }
    return bad;
}


/**
 * @brief Najde aktivní vnořené okno panelu, jehož jméno obsahuje @p part.
 * @param panel Okno panelu.
 * @param part  Část jména (ID vnořeného okna).
 * @return Okno, nebo NULL.
 */
static ImGuiWindow *find_child ( ImGuiWindow *panel, const char *part )
{
    ImGuiContext &g = *ImGui::GetCurrentContext ();
    for ( int wi = 0; wi < g.Windows.Size; wi++ ) {
        ImGuiWindow *w = g.Windows[wi];
        if ( w->Active && w->RootWindow == panel && w != panel && strstr ( w->Name, part ) ) return w;
    }
    return NULL;
}


/**
 * @brief Hledá tlačítko Open Maintenance klikáním po svislici v tabulce panelu (stav B).
 *
 * Kliká (stisk a puštění ve dvou snímcích) v levé části vnořeného okna
 * tabulky po 4 px shora dolů, dokud snímek nevrátí `show_tab ==
 * MZDISK_TAB_FS_MAINT`.
 *
 * @param doc   Dokument.
 * @param panel Okno panelu.
 * @return true = klik na tlačítko přepnul na Maintenance.
 */
static bool click_finds_open_maintenance ( const st_MZDSK_QD_DOC *doc, ImGuiWindow *panel )
{
    ImGuiWindow *table = find_child ( panel, "qd_trk_table" );
    if ( !table ) return false;
    const float x = table->Pos.x + 24.0f;
    const float y0 = table->Pos.y;
    const float y1 = table->Pos.y + table->Size.y;
    ImGuiIO &io = ImGui::GetIO ();
    bool found = false;
    for ( float y = y0 + 2.0f; y < y1 && !found; y += 4.0f ) {
        io.AddMousePosEvent ( x, y );
        io.AddMouseButtonEvent ( ImGuiMouseButton_Left, true );
        st_PANEL_QD_TRACK_FRAME f = track_frame ( doc, 1047.0f, 682.0f );
        found = f.show_tab == MZDISK_TAB_FS_MAINT;
        io.AddMouseButtonEvent ( ImGuiMouseButton_Left, false );
        f = track_frame ( doc, 1047.0f, 682.0f );
        found = found || f.show_tab == MZDISK_TAB_FS_MAINT;
    }
    io.AddMousePosEvent ( -FLT_MAX, -FLT_MAX );
    (void) track_frame ( doc, 1047.0f, 682.0f );
    return found;
}


/** @brief Úzké okno (760 px): nic mimo okno, detail jako řádek pod tabulkou, tabulka aspoň 5 řádků, vybraný blok. */
static int test_qd_track_render_narrow ( void )
{
    st_TEST_CTX tc;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "QDF" );
    panel_qd_info_load ( &s_info, &doc );
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 543.0f, 682.0f );
    panel_qd_track_select ( &s_d, 2 );
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 543.0f, 682.0f );
    ImGuiWindow *panel = ImGui::FindWindowByName ( "panel" );
    TEST_ASSERT_NOT_NULL ( panel );
    TEST_ASSERT_EQ_INT ( count_outside ( panel ), 0 );
    ImGuiWindow *table = find_child ( panel, "qd_trk_table" );
    ImGuiWindow *strip = find_child ( panel, "qd_trk_strip" );
    TEST_ASSERT_NOT_NULL ( table );
    TEST_ASSERT_NOT_NULL ( strip );
    TEST_ASSERT ( find_child ( panel, "qd_trk_detail" ) == NULL, "no side detail" );
    TEST_ASSERT ( table->Size.y >= 6.0f * 28.0f, "table: header and at least 5 rows" );
    TEST_ASSERT ( strip->Pos.y >= table->Pos.y + table->Size.y - 0.5f, "detail row below the table" );

    /* rozbalený detail také nic nepřesáhne */
    s_d.detail_open = true;
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 543.0f, 682.0f );
    TEST_ASSERT_EQ_INT ( count_outside ( panel ), 0 );
    s_d.detail_open = false;

    /* se seznamem úseků a zvětšením */
    panel_qd_track_set_list_gaps ( &s_d, true );
    panel_qd_track_zoom_to_selection ( &s_d );
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 543.0f, 682.0f );
    TEST_ASSERT_EQ_INT ( count_outside ( panel ), 0 );

    tc.destroy ();
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/** @brief Šířka sloupce Kind právě kreslené tabulky bloků (6 sloupců), nebo 0. */
static float kind_column_width ( void )
{
    ImGuiContext &g = *ImGui::GetCurrentContext ();
    for ( int i = 0; i < g.Tables.GetMapSize (); i++ ) {
        ImGuiTable *t = g.Tables.TryGetMapData ( i );
        if ( t && t->LastFrameActive == g.FrameCount && t->ColumnsCount == 6 ) return t->Columns[1].WidthGiven;
    }
    return 0.0f;
}


/** @brief Zapnutí výpisu úseků až za běhu rozšíří sloupec Kind, popisky úseků se nezkracují (bug 2026-12-17-010). */
static int test_qd_track_gap_kinds_fit ( void )
{
    st_TEST_CTX tc;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "QDF" );
    panel_qd_info_load ( &s_info, &doc );
    panel_qd_track_load ( &s_d, &doc );
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 1047.0f, 682.0f );
    const float narrow = kind_column_width ();
    TEST_ASSERT ( narrow > 0.0f, "table found" );

    panel_qd_track_set_list_gaps ( &s_d, true );
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 1047.0f, 682.0f );
    const float need = ImGui::CalcTextSize ( "Pattern remainder" ).x;
    TEST_ASSERT ( narrow < need, "the label needs a wider column" );
    TEST_ASSERT ( kind_column_width () >= need, "Pattern remainder fits" );

    panel_qd_track_set_list_gaps ( &s_d, false );
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 1047.0f, 682.0f );
    TEST_ASSERT ( kind_column_width () == narrow, "narrow again" );
    tc.destroy ();
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/** @brief Široké okno: detail vpravo vedle tabulky, nic mimo okno; obraz bez bloků a chráněný blok také. */
static int test_qd_track_render_wide_states ( void )
{
    st_TEST_CTX tc;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "QDF" );
    panel_qd_info_load ( &s_info, &doc );
    panel_qd_track_load ( &s_d, &doc );
    panel_qd_track_select ( &s_d, 2 );
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 1047.0f, 682.0f );
    ImGuiWindow *panel = ImGui::FindWindowByName ( "panel" );
    TEST_ASSERT_NOT_NULL ( panel );
    TEST_ASSERT_EQ_INT ( count_outside ( panel ), 0 );
    ImGuiWindow *table = find_child ( panel, "qd_trk_table" );
    ImGuiWindow *detail = find_child ( panel, "qd_trk_detail" );
    TEST_ASSERT_NOT_NULL ( table );
    TEST_ASSERT_NOT_NULL ( detail );
    TEST_ASSERT ( detail->Pos.x >= table->Pos.x + table->Size.x, "detail right of the table" );
    TEST_ASSERT ( detail->Size.x >= 299.0f && detail->Size.x <= 301.0f, "detail 300 px" );
    mzdsk_qd_doc_free ( &doc );

    /* chráněný blok za počtem (stav A) */
    TEST_ASSERT ( fx_qd_make_protected ( &doc ), "protected" );
    panel_qd_info_load ( &s_info, &doc );
    for ( int i = 0; i < 2; i++ ) (void) track_frame ( &doc, 1047.0f, 682.0f );
    panel_qd_track_select ( &s_d, 1 );
    for ( int i = 0; i < 2; i++ ) (void) track_frame ( &doc, 1047.0f, 682.0f );
    TEST_ASSERT_EQ_INT ( count_outside ( panel ), 0 );

    /* zastaralý model Info (jiná revize): panel ho nepřepočítává (model zůstane), kreslí bez čipu a pruhu (M4 review úkolu 10) */
    s_info.revision = doc.revision + 1;
    for ( int i = 0; i < 2; i++ ) (void) track_frame ( &doc, 1047.0f, 682.0f );
    TEST_ASSERT_EQ_INT ( count_outside ( panel ), 0 );
    TEST_ASSERT_EQ_UINT ( s_info.revision, doc.revision + 1 );
    mzdsk_qd_doc_free ( &doc );

    /* obraz bez bloků (stav B): detail se nekreslí */
    memset ( &doc, 0, sizeof ( doc ) );
    TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &doc, QD_FORMAT_QDF, true ), MZDSK_QD_OK );
    panel_qd_info_load ( &s_info, &doc );
    st_PANEL_QD_TRACK_FRAME f = { -1, UINT32_MAX, -1, -1 };
    for ( int i = 0; i < 3; i++ ) f = track_frame ( &doc, 1047.0f, 682.0f );
    TEST_ASSERT_EQ_INT ( f.show_tab, -1 );
    TEST_ASSERT_EQ_UINT ( f.hex_offset, UINT32_MAX );
    TEST_ASSERT_EQ_INT ( f.reveal_file, -1 );
    TEST_ASSERT ( find_child ( panel, "qd_trk_detail" ) == NULL, "no detail without blocks" );
    TEST_ASSERT ( click_finds_open_maintenance ( &doc, panel ), "Open Maintenance in state B" );

    /* stav B i se zapnutým výpisem úseků (řádek End): věta a Open Maintenance zůstanou (M3 review úkolu 10) */
    panel_qd_track_set_list_gaps ( &s_d, true );
    for ( int i = 0; i < 3; i++ ) f = track_frame ( &doc, 1047.0f, 682.0f );
    TEST_ASSERT ( s_d.n_rows > 0, "End row listed" );
    TEST_ASSERT_EQ_INT ( count_outside ( panel ), 0 );
    TEST_ASSERT ( click_finds_open_maintenance ( &doc, panel ), "Open Maintenance with listed gaps" );
    panel_qd_track_set_list_gaps ( &s_d, false );
    mzdsk_qd_doc_free ( &doc );

    tc.destroy ();
    panel_qd_track_reset ( &s_d );
    return 0;
}


/** @brief false = snímky track_frame_toolbar() kreslí jen tlačítko (jiný panel okna), Track ne. */
static bool s_track_shown = true;


/**
 * @brief Jeden snímek s navigovatelným tlačítkem (lišta s Open) a pod ním panelem Track.
 *
 * Napodobuje lištu okna session jen v tom, na čem chyba stojí: tlačítko je
 * navigovatelné, nemá výchozí fokus navigace (ImGuiItemFlags_NoNavDefaultFocus
 * jako ui_toolbar_begin()) a náhrada výchozího fokusu (ne pohybu) se zahodí
 * (jako uw_drop_nav_fallback()). V aplikaci je lišta ve vlastním vnořeném okně
 * ##Toolbar a panel v ##Content/##Panel; test dává oba do jednoho okna, protože
 * ověřuje vlastnictví kláves, které na rozložení oken nezávisí. Šipka bez
 * položky navigace by bez opravy přenesla navigaci na tlačítko (bug 2026-12-16-003).
 * S `s_track_shown == false` se kreslí jen tlačítko (aktivní je jiný panel).
 *
 * @param doc     Dokument.
 * @param pressed Výstup: tlačítko se v tomto snímku stisklo (může být NULL).
 * @return Výsledek panel_qd_track_render() (bez panelu prázdný snímek).
 */
static st_PANEL_QD_TRACK_FRAME track_frame_toolbar ( const st_MZDSK_QD_DOC *doc, bool *pressed )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( 1047.0f, 682.0f ) );
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar );
    ImGui::PushItemFlag ( ImGuiItemFlags_NoNavDefaultFocus, true );
    const bool p = ImGui::Button ( "Open" );
    ImGui::PopItemFlag ();
    if ( pressed ) *pressed = p;
    ImGuiContext &g = *GImGui;
    const bool drop = g.NavInitRequest && !g.NavInitRequestFromMove && g.NavWindow == g.CurrentWindow;
    st_PANEL_QD_TRACK_FRAME f = { -1, UINT32_MAX, -1, -1 };
    if ( s_track_shown ) f = panel_qd_track_render ( &s_d, doc, &s_info, false );
    if ( drop && g.NavInitRequest && !g.NavInitRequestFromMove ) g.NavInitResult.ID = 0;
    ImGui::End ();
    ImGui::Render ();
    return f;
}


/**
 * @brief Stisk a puštění klávesy přes dva snímky track_frame_toolbar().
 * @param doc     Dokument.
 * @param key     Klávesa.
 * @param pressed Výstup: tlačítko nad panelem se stisklo v některém ze snímků.
 * @return Výsledek snímku se stiskem, nebo snímku s puštěním, pokud ten nese hex_offset.
 */
static st_PANEL_QD_TRACK_FRAME key_tap ( const st_MZDSK_QD_DOC *doc, ImGuiKey key, bool *pressed )
{
    ImGuiIO &io = ImGui::GetIO ();
    bool p1 = false, p2 = false;
    io.AddKeyEvent ( key, true );
    st_PANEL_QD_TRACK_FRAME f = track_frame_toolbar ( doc, &p1 );
    io.AddKeyEvent ( key, false );
    const st_PANEL_QD_TRACK_FRAME f2 = track_frame_toolbar ( doc, &p2 );
    if ( f2.hex_offset != UINT32_MAX ) f = f2;
    if ( pressed ) *pressed = p1 || p2;
    return f;
}


/**
 * @brief Ověří, že Down posune výběr z bloku 2 na 3 a Enter vrátí View bytes bloku 3, bez stisku tlačítka.
 * @param doc Dokument (panel s vybraným blokem 2).
 * @return 0 = v pořádku, 1 = selhání (assert).
 */
static int down_enter_reach_panel ( const st_MZDSK_QD_DOC *doc )
{
    bool pressed = false;
    (void) key_tap ( doc, ImGuiKey_DownArrow, &pressed );
    TEST_ASSERT_EQ_INT ( s_d.sel, 3 );
    TEST_ASSERT ( !pressed, "Down does not press the toolbar button" );
    const st_PANEL_QD_TRACK_FRAME f = key_tap ( doc, ImGuiKey_Enter, &pressed );
    TEST_ASSERT ( !pressed, "Enter does not press the toolbar button" );
    TEST_ASSERT_EQ_UINT ( f.hex_offset, panel_qd_track_marker_file_offset ( &s_d, 3 ) );
    return 0;
}


/**
 * @brief Bug 2026-12-16-003: šipky a Enter bez kliknutí obsluhuje panel, ne navigace ImGui.
 *
 * Tři cesty: (a) Down a Enter bez položky navigace, End, Home, PgDn a PgUp
 * posouvají výběr; (b) nejdřív šipka vpravo
 * (panel ji nepoužívá, ale nesmí spustit navigaci) a pak Down a Enter; (c) kurzor
 * navigace viditelný na tlačítku z jiného panelu (Tab mimo Track), pak přepnutí
 * na Track: panel kurzor schová a Down a Enter patří jemu. Nakonec Tab uvnitř
 * Track: s viditelným kurzorem klávesy patří navigaci, Enter stiskne tlačítko
 * a kurzor po stisku zůstane (krátce aktivní prvek není přerušení).
 */
static int test_qd_track_keys_own_nav ( void )
{
    st_TEST_CTX tc;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "QDF" );
    panel_qd_info_load ( &s_info, &doc );
    s_track_shown = true;
    for ( int i = 0; i < 3; i++ ) (void) track_frame_toolbar ( &doc, NULL );

    /* (a) */
    panel_qd_track_select ( &s_d, 2 );
    for ( int i = 0; i < 2; i++ ) (void) track_frame_toolbar ( &doc, NULL );
    TEST_ASSERT_EQ_UINT ( GImGui->NavId, 0 );
    TEST_ASSERT_EQ_INT ( down_enter_reach_panel ( &doc ), 0 );
    TEST_ASSERT_EQ_UINT ( GImGui->NavId, 0 );
    bool pressed = false;
    /* End, Home, PgDn a PgUp posouvají výběr (tabulka 1047 x 682 pojme všechny bloky: stránka dojde na konec) */
    const int last = (int) s_d.n_blocks - 1;
    TEST_ASSERT ( last >= 3, "at least 4 blocks" );
    (void) key_tap ( &doc, ImGuiKey_End, &pressed );
    TEST_ASSERT_EQ_INT ( s_d.sel, last );
    (void) key_tap ( &doc, ImGuiKey_Home, &pressed );
    TEST_ASSERT_EQ_INT ( s_d.sel, 0 );
    (void) key_tap ( &doc, ImGuiKey_PageDown, &pressed );
    TEST_ASSERT_EQ_INT ( s_d.sel, last );
    (void) key_tap ( &doc, ImGuiKey_PageUp, &pressed );
    TEST_ASSERT_EQ_INT ( s_d.sel, 0 );
    TEST_ASSERT ( !pressed, "page keys do not press the toolbar button" );
    TEST_ASSERT_EQ_UINT ( GImGui->NavId, 0 );
    (void) key_tap ( &doc, ImGuiKey_Escape, &pressed );
    TEST_ASSERT_EQ_INT ( s_d.sel, -1 );

    /* (b) */
    panel_qd_track_select ( &s_d, 2 );
    (void) key_tap ( &doc, ImGuiKey_RightArrow, &pressed );
    TEST_ASSERT ( !pressed, "Right does not press the toolbar button" );
    TEST_ASSERT_EQ_UINT ( GImGui->NavId, 0 );
    TEST_ASSERT_EQ_INT ( down_enter_reach_panel ( &doc ), 0 );

    /* (c) jiný panel: Tab dá navigaci na tlačítko s viditelným kurzorem */
    s_track_shown = false;
    (void) key_tap ( &doc, ImGuiKey_Tab, &pressed );
    (void) track_frame_toolbar ( &doc, NULL );
    TEST_ASSERT ( GImGui->NavId != 0 && GImGui->NavCursorVisible, "nav cursor on the button" );
    s_track_shown = true;
    panel_qd_track_select ( &s_d, 2 );
    for ( int i = 0; i < 2; i++ ) (void) track_frame_toolbar ( &doc, NULL );
    TEST_ASSERT ( !GImGui->NavCursorVisible, "stale nav cursor hidden when Track appears" );
    TEST_ASSERT_EQ_INT ( down_enter_reach_panel ( &doc ), 0 );

    /* Tab uvnitř Track: kurzor navigace je záměr uživatele, Enter patří tlačítku */
    (void) key_tap ( &doc, ImGuiKey_Tab, &pressed );
    (void) track_frame_toolbar ( &doc, NULL );
    TEST_ASSERT ( GImGui->NavId != 0 && GImGui->NavCursorVisible, "Tab shows the nav cursor" );
    bool enter_pressed = false;
    const st_PANEL_QD_TRACK_FRAME f = key_tap ( &doc, ImGuiKey_Enter, &enter_pressed );
    TEST_ASSERT ( enter_pressed, "Enter presses the focused button" );
    TEST_ASSERT_EQ_UINT ( f.hex_offset, UINT32_MAX );
    (void) track_frame_toolbar ( &doc, NULL );
    TEST_ASSERT ( GImGui->NavCursorVisible, "pressing the button keeps the Tab cursor" );

    tc.destroy ();
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/**
 * @brief Bug 2026-12-16-002: v nízkém okně jsou akce detailu dosažitelné (detail se dá posunout).
 *
 * Blok s vlastníkem má 11 řádků údajů a dvě tlačítka; v okně 1047 x 420 se
 * detail nevejde a musí mít svislý posuvník (dřív ImGuiWindowFlags_NoScrollbar).
 */
static int test_qd_track_detail_low_window ( void )
{
    st_TEST_CTX tc;
    st_MZDSK_QD_DOC doc;
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 2 ), "QDF" );
    panel_qd_info_load ( &s_info, &doc );
    panel_qd_track_load ( &s_d, &doc );
    panel_qd_track_select ( &s_d, 2 );
    TEST_ASSERT ( s_d.blocks[2].owner >= 0, "block with an owner" );
    for ( int i = 0; i < 4; i++ ) (void) track_frame ( &doc, 1047.0f, 420.0f );
    ImGuiWindow *panel = ImGui::FindWindowByName ( "panel" );
    TEST_ASSERT_NOT_NULL ( panel );
    ImGuiWindow *detail = find_child ( panel, "qd_trk_detail" );
    TEST_ASSERT_NOT_NULL ( detail );
    TEST_ASSERT ( detail->ContentSize.y > detail->Size.y, "content taller than the detail (test premise)" );
    TEST_ASSERT ( detail->ScrollbarY, "detail has a vertical scrollbar" );
    TEST_ASSERT_EQ_INT ( count_outside ( panel ), 0 );

    /* vysoké okno: vše se vejde, posuvník není */
    for ( int i = 0; i < 4; i++ ) (void) track_frame ( &doc, 1047.0f, 900.0f );
    TEST_ASSERT ( !detail->ScrollbarY, "no scrollbar when the detail fits" );

    tc.destroy ();
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


/**
 * @brief Jeden snímek s panelem Track v nízkém okně: okraj plochy panelu jako v aplikaci (UI_WINDOW_PAD).
 * @param doc Dokument.
 * @param w   Šířka okna panelu v logických px.
 * @param h   Výška okna panelu v logických px.
 */
static void track_frame_low ( const st_MZDSK_QD_DOC *doc, float w, float h )
{
    ImGui::PushStyleVar ( ImGuiStyleVar_WindowPadding, ImVec2 ( ui_px ( UI_WINDOW_PAD ), ui_px ( UI_WINDOW_PAD ) ) );
    (void) track_frame ( doc, ui_px ( w ), ui_px ( h ) );
    ImGui::PopStyleVar ();
}


/**
 * @brief Ověří, že řádek vybraného bloku leží celý v ploše panelu a tabulka má aspoň dva řádky.
 * @param what Popis případu pro hlášku.
 * @return 0 = v pořádku, 1 = selhání (assert).
 */
static int check_strip_inside ( const char *what )
{
    ImGuiWindow *panel = ImGui::FindWindowByName ( "panel" );
    TEST_ASSERT_NOT_NULL ( panel );
    ImGuiWindow *table = find_child ( panel, "qd_trk_table" );
    ImGuiWindow *strip = find_child ( panel, "qd_trk_strip" );
    TEST_ASSERT_NOT_NULL ( table );
    TEST_ASSERT_NOT_NULL ( strip );
    const ImRect in = panel->InnerRect;
    const ImRect r = strip->Rect ();
    const float clip_bottom = strip->InnerClipRect.Max.y;
    if ( !in.Contains ( r ) || clip_bottom < r.Max.y - 0.5f || table->Size.y < 3.0f * ui_px ( UI_TOOL_ROW_H ) ) {
        fprintf ( stderr, "    %s: strip %.1f-%.1f clip %.1f panel %.1f-%.1f table %.1f\n", what, r.Min.y, r.Max.y,
                  clip_bottom, in.Min.y, in.Max.y, table->Size.y );
    }
    TEST_ASSERT ( in.Contains ( r ), "selected block row inside the panel" );
    TEST_ASSERT ( clip_bottom >= r.Max.y - 0.5f, "selected block row not clipped" );
    TEST_ASSERT ( strip->Size.y >= ui_px ( UI_CONTROL_H ), "buttons fit the row" );
    TEST_ASSERT ( table->Size.y >= 3.0f * ui_px ( UI_TOOL_ROW_H ), "header and at least 2 rows" );
    return 0;
}


/**
 * @brief Posudek etapy B, P01: v okně 853 x 533 logických px je řádek vybraného bloku celý v panelu.
 *
 * Plocha panelu je pak 652 x 444 logických px (bez navigace, lišty
 * a stavového řádku). S nálezem (pruh nad mapou) i bez něj, při měřítku 1,0
 * i 1,5, v en, cs, de a fr; bez posuvníku panelu. Totéž v okně 640 x 480
 * (nález N05: tlačítka zvětšení jen s ikonou, ne na druhém řádku). V ještě nižším okně
 * s rozbaleným detailem se obsah panelu posouvá, takže řádek zůstane
 * dosažitelný.
 */
static int test_qd_track_low_window_keeps_actions ( void )
{
    st_TEST_LANG_GUARD guard;
    st_TEST_CTX tc;
    static const char *langs[] = { "en", "cs", "de", "fr" };
    static const float scales[] = { 1.0f, 1.5f };
    for ( int finding = 0; finding < 2; finding++ ) {
        st_MZDSK_QD_DOC doc;
        TEST_ASSERT ( finding ? fx_qd_make_protected ( &doc ) : fx_qd_make_doc ( &doc, true, 4 ), "doc" );
        panel_qd_info_load ( &s_info, &doc );
        TEST_ASSERT_EQ_INT ( s_info.clean ? 0 : 1, finding );
        (void) panel_qd_track_load ( &s_d, &doc );
        TEST_ASSERT ( panel_qd_track_select ( &s_d, 1 ), "select" );
        for ( unsigned k = 0; k < sizeof ( langs ) / sizeof ( langs[0] ); k++ ) {
            if ( !test_use_lang ( langs[k] ) ) {
                printf ( "(%s .mo missing, skipped) ", langs[k] );
                continue;
            }
            for ( unsigned z = 0; z < sizeof ( scales ) / sizeof ( scales[0] ); z++ ) {
                char what[64];
                snprintf ( what, sizeof ( what ), "%s, scale %.1f, %s", langs[k], scales[z], finding ? "finding" : "clean" );
                ui_scale_set_monitor ( scales[z] );
                ui_scale_apply_to_imgui ();
                ImGui::GetIO ().DisplaySize = ImVec2 ( 1280.0f * scales[z], 800.0f * scales[z] );
                s_d.detail_open = false;
                for ( int i = 0; i < 4; i++ ) track_frame_low ( &doc, 652.0f, 444.0f );
                TEST_ASSERT_EQ_INT ( check_strip_inside ( what ), 0 );
                ImGuiWindow *body = find_child ( ImGui::FindWindowByName ( "panel" ), "qd_trk_body" );
                TEST_ASSERT_NOT_NULL ( body );
                TEST_ASSERT ( !body->ScrollbarY, "no panel scrollbar at 853 x 533" );

                /* okno 640 x 480 s nálezem i bez: plocha panelu 439 x 390 bez titulku testovacího okna, řádek i s tlačítky bez posunu (N05) */
                const float title_h = ImGui::FindWindowByName ( "panel" )->TitleBarHeight / scales[z];
                for ( int i = 0; i < 4; i++ ) track_frame_low ( &doc, 439.0f, 390.0f + title_h );
                if ( strcmp ( langs[k], "de" ) != 0 ) {
                    /* německý popisek zaškrtávátka je tak dlouhý, že se zalomí i ikony: tam řádek zůstane dosažitelný posunem */
                    TEST_ASSERT_EQ_INT ( check_strip_inside ( what ), 0 );
                    TEST_ASSERT ( !body->ScrollbarY, "no panel scrollbar at 640 x 480" );
                }

                /* nižší okno a rozbalený detail: posuvník, po posunu na konec je řádek celý vidět */
                s_d.detail_open = true;
                for ( int i = 0; i < 4; i++ ) track_frame_low ( &doc, 652.0f, 360.0f );
                TEST_ASSERT ( body->ScrollbarY && body->ScrollMax.y > 0.0f, "low panel scrolls" );
                ImGui::SetScrollY ( body, body->ScrollMax.y );
                for ( int i = 0; i < 2; i++ ) track_frame_low ( &doc, 652.0f, 360.0f );
                TEST_ASSERT_EQ_INT ( check_strip_inside ( what ), 0 );
                ImGui::SetScrollY ( body, 0.0f );
                s_d.detail_open = false;
            }
        }
        test_lang_restore ();
        mzdsk_qd_doc_free ( &doc );
        panel_qd_track_reset ( &s_d );
    }
    ui_scale_set_monitor ( 1.0f );
    tc.destroy ();
    return 0;
}


/** @brief Export block: formulář potvrzený Enterem vrátí rámu vybraný blok, blok bez dat s volbou Data only potvrdit nejde. */
static int test_qd_track_export_modal ( void )
{
    st_TEST_CTX tc;
    st_MZDSK_QD_DOC doc;
    memset ( &s_d, 0, sizeof ( s_d ) );
    TEST_ASSERT ( fx_qd_make_doc ( &doc, true, 1 ), "doc" );
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 1047.0f, 682.0f );
    TEST_ASSERT ( panel_qd_track_select ( &s_d, 2 ), "block 2" );
    s_d.export_open = true;
    for ( int i = 0; i < 3; i++ ) {
        TEST_ASSERT_EQ_INT ( track_frame ( &doc, 1047.0f, 682.0f ).export_block, -1 );
    }
    ImGuiIO &io = ImGui::GetIO ();
    ImGui::SetNavCursorVisible ( false );
    io.AddKeyEvent ( ImGuiKey_Enter, true );
    const st_PANEL_QD_TRACK_FRAME f = track_frame ( &doc, 1047.0f, 682.0f );
    io.AddKeyEvent ( ImGuiKey_Enter, false );
    TEST_ASSERT_EQ_INT ( f.export_block, 2 );
    TEST_ASSERT_EQ_INT ( (int) f.hex_offset, (int) UINT32_MAX );
    TEST_ASSERT ( !s_d.export_open && s_d.export_block == 2, "closed" );

    s_d.blocks[2].b.payload_size = 0;
    s_d.export_body = true;
    s_d.export_open = true;
    for ( int i = 0; i < 3; i++ ) (void) track_frame ( &doc, 1047.0f, 682.0f );
    io.AddKeyEvent ( ImGuiKey_Enter, true );
    TEST_ASSERT_EQ_INT ( track_frame ( &doc, 1047.0f, 682.0f ).export_block, -1 );
    io.AddKeyEvent ( ImGuiKey_Enter, false );
    TEST_ASSERT ( s_d.export_open, "stays open" );
    tc.destroy ();
    mzdsk_qd_doc_free ( &doc );
    panel_qd_track_reset ( &s_d );
    return 0;
}


int main ( void )
{
    TEST_INIT ();
    RUN_TEST ( test_qd_track_render_narrow );
    RUN_TEST ( test_qd_track_render_wide_states );
    RUN_TEST ( test_qd_track_gap_kinds_fit );
    RUN_TEST ( test_qd_track_keys_own_nav );
    RUN_TEST ( test_qd_track_detail_low_window );
    RUN_TEST ( test_qd_track_low_window_keeps_actions );
    RUN_TEST ( test_qd_track_export_modal );
    TEST_SUMMARY ();
}
