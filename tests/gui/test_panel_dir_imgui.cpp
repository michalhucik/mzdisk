/**
 * @file test_panel_dir_imgui.cpp
 * @brief Headless testy render vrstvy adresáře: klávesy (panel_dir_imgui_key()) a pole hlavičky v detailu (panel_dir_imgui_hdr_field()).
 *
 * Klávesy: Delete, F2 a Ctrl+A jen ve fokusovaném okně bez aktivního prvku.
 * Pole hlavičky: Enter zapíše, Esc vrátí, stisk řádku tabulky kresleného
 * dřív v témže snímku úpravu zahodí, klik na zaškrtávátko za polem pole
 * převezme dřív, než se zaškrtávátko přepne (myš přes io.AddMousePosEvent
 * a io.AddMouseButtonEvent, znaky přes io.AddInputCharacter).
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_dialogs_imgui.cpp). Každý snímek kreslí okno "panel" na (100, 100)
 * velikosti 600x400, v prvním snímku mu dá fokus, a v něm volá
 * panel_dir_imgui_key(). Klávesa se stiskne před snímkem a uvolní po něm
 * (io.AddKeyEvent); přichází až po TEST_SETTLE_FRAMES snímcích, aby se
 * ustálil fokus okna, aktivní pole i otevřený modál.
 */

#include <string.h>

#include "test_framework.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/imgui/imgui_internal.h"
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/ui_form.h"
#include "mzdisk/libs/uikit/ui_scale.h"

#include "dialogs.h"
#include "dialogs_imgui.h"
#include "panels/panel_dir_imgui.h"

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/** @brief Počet snímků bez klávesy před stiskem (fokus okna, aktivace pole, otevření modálu). */
#define TEST_SETTLE_FRAMES 3


/**
 * @brief Vytvoří headless kontext ImGui jako aplikace: písma uikit, měřítko 1,0, navigace klávesnicí.
 * @return Nový kontext (aktuální); zruší ho st_TEST_CTX.
 */
static ImGuiContext *ctx_create ( void )
{
    ImGuiContext *ctx = ImGui::CreateContext ();
    ImGuiIO &io = ImGui::GetIO ();
    io.DisplaySize = ImVec2 ( 1280.0f, 720.0f );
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
 * @brief Jeden snímek: stisk kláves, NewFrame, tělo, Render, uvolnění kláves.
 * @param mod  Modifikátor stisknutý v tomto snímku (ImGuiMod_Ctrl); ImGuiKey_None = žádný.
 * @param key  Klávesa stisknutá v tomto snímku; ImGuiKey_None = žádná.
 * @param body Tělo snímku (kreslí si okna samo).
 */
template <typename F> static void run_frame_raw ( ImGuiKey mod, ImGuiKey key, F body )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    if ( mod != ImGuiKey_None ) io.AddKeyEvent ( mod, true );
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, true );
    ImGui::NewFrame ();
    body ();
    ImGui::Render ();
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, false );
    if ( mod != ImGuiKey_None ) io.AddKeyEvent ( mod, false );
}


/**
 * @brief Jeden snímek s oknem "panel" (v prvním snímku testu dostane fokus), ve kterém běží tělo.
 * @param first true = první snímek testu (okno dostane fokus).
 * @param mod   Modifikátor stisknutý v tomto snímku; ImGuiKey_None = žádný.
 * @param key   Klávesa stisknutá v tomto snímku; ImGuiKey_None = žádná.
 * @param body  Tělo uvnitř okna "panel".
 */
template <typename F> static void run_panel_frame ( bool first, ImGuiKey mod, ImGuiKey key, F body )
{
    run_frame_raw ( mod, key, [&] () {
        ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
        ImGui::SetNextWindowSize ( ImVec2 ( 600.0f, 400.0f ) );
        if ( first ) ImGui::SetNextWindowFocus ();
        ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
        body ();
        ImGui::End ();
    } );
}


/**
 * @brief Nechá ustálit okno (TEST_SETTLE_FRAMES snímků) a pak stiskne klávesu; vrátí výsledek panel_dir_imgui_key().
 * @param mod  Modifikátor; ImGuiKey_None = žádný.
 * @param key  Klávesa.
 * @param busy Předá se do panel_dir_imgui_key().
 * @param extra Tělo kreslené v okně před voláním klávesové funkce (pole, modál).
 * @return Výsledek panel_dir_imgui_key() ve snímku se stiskem.
 */
template <typename F> static en_PANEL_DIR_KEY press_in_panel ( ImGuiKey mod, ImGuiKey key, bool busy, F extra )
{
    en_PANEL_DIR_KEY r = PANEL_DIR_KEY_NONE;
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) {
        run_panel_frame ( i == 0, ImGuiKey_None, ImGuiKey_None, [&] () {
            extra ( i == 0 );
            (void) panel_dir_imgui_key ( busy );
        } );
    }
    run_panel_frame ( false, mod, key, [&] () {
        extra ( false );
        r = panel_dir_imgui_key ( busy );
    } );
    return r;
}


/** @brief Delete ve fokusovaném okně bez aktivního prvku = DELETE. */
static int test_dir_keys_delete_without_active_item ( void )
{
    st_TEST_CTX ctx;
    const en_PANEL_DIR_KEY r = press_in_panel ( ImGuiKey_None, ImGuiKey_Delete, false, [] ( bool ) {} );
    ctx.destroy ();
    TEST_ASSERT_EQ_INT ( r, PANEL_DIR_KEY_DELETE );
    return 0;
}


/** @brief Delete v aktivním textovém poli (filtr) = NONE: soubory se nesmažou. */
static int test_dir_keys_delete_in_input_text ( void )
{
    st_TEST_CTX ctx;
    static char buf[32] = "abc";
    const en_PANEL_DIR_KEY r = press_in_panel ( ImGuiKey_None, ImGuiKey_Delete, false, [] ( bool first ) {
        if ( first ) ImGui::SetKeyboardFocusHere ();
        ImGui::InputText ( "##filter", buf, sizeof ( buf ) );
    } );
    ctx.destroy ();
    TEST_ASSERT_EQ_INT ( r, PANEL_DIR_KEY_NONE );
    return 0;
}


/** @brief Ctrl+A v aktivním textovém poli = NONE (označí text pole, ne soubory). */
static int test_dir_keys_ctrl_a_in_input_text ( void )
{
    st_TEST_CTX ctx;
    static char buf[32] = "abc";
    const en_PANEL_DIR_KEY r = press_in_panel ( ImGuiMod_Ctrl, ImGuiKey_A, false, [] ( bool first ) {
        if ( first ) ImGui::SetKeyboardFocusHere ();
        ImGui::InputText ( "##filter", buf, sizeof ( buf ) );
    } );
    ctx.destroy ();
    TEST_ASSERT_EQ_INT ( r, PANEL_DIR_KEY_NONE );
    return 0;
}


/** @brief S otevřeným modálem (potvrzení vrstvy dialogů) klávesy adresáře nefungují. */
static int test_dir_keys_with_modal_open ( void )
{
    st_TEST_CTX ctx;
    static bool open;
    open = true;
    st_MZDISK_DLG_CONFIRM c;
    memset ( &c, 0, sizeof ( c ) );
    c.title = "Delete";
    c.text = "Delete files?";
    c.confirm_label = "Delete##test_del";
    c.destructive = true;
    bool still_open = false;
    const en_PANEL_DIR_KEY r = press_in_panel ( ImGuiKey_None, ImGuiKey_Delete, false, [&] ( bool ) {
        (void) mzdisk_dlg_confirm ( "del", &open, &c );
        still_open = open;
    } );
    ctx.destroy ();
    TEST_ASSERT ( still_open, "modal is open" );
    TEST_ASSERT_EQ_INT ( r, PANEL_DIR_KEY_NONE );
    return 0;
}


/** @brief Fokus má jiné okno: Delete v okně panelu = NONE. */
static int test_dir_keys_unfocused_window ( void )
{
    st_TEST_CTX ctx;
    en_PANEL_DIR_KEY r = PANEL_DIR_KEY_NONE;
    auto frame = [&] ( bool first, ImGuiKey key ) {
        run_frame_raw ( ImGuiKey_None, key, [&] () {
            ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
            ImGui::SetNextWindowSize ( ImVec2 ( 300.0f, 300.0f ) );
            ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
            r = panel_dir_imgui_key ( false );
            ImGui::End ();
            ImGui::SetNextWindowPos ( ImVec2 ( 600.0f, 100.0f ) );
            ImGui::SetNextWindowSize ( ImVec2 ( 300.0f, 300.0f ) );
            if ( first ) ImGui::SetNextWindowFocus ();
            ImGui::Begin ( "other", NULL, ImGuiWindowFlags_NoSavedSettings );
            ImGui::End ();
        } );
    };
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) frame ( i == 0, ImGuiKey_None );
    frame ( false, ImGuiKey_Delete );
    ctx.destroy ();
    TEST_ASSERT_EQ_INT ( r, PANEL_DIR_KEY_NONE );
    return 0;
}


/**
 * @brief panel_keys_allowed(): rozsah fokusu je parametr (M2).
 *
 * Fokus má okno "panel", brána se volá v jeho dětském okně: s
 * ImGuiFocusedFlags_RootAndChildWindows (adresář, Block Map) projde, s
 * ImGuiFocusedFlags_ChildWindows (tabulka stop Geometry) ne, protože fokus
 * není v dětském okně. S otevřeným popupem neprojde ani jedna.
 */
static int test_keys_allowed_focus_flags ( void )
{
    st_TEST_CTX ctx;
    bool root_ok = false, child_ok = true, popup_ok = true;
    for ( int i = 0; i <= TEST_SETTLE_FRAMES; i++ ) {
        run_panel_frame ( i == 0, ImGuiKey_None, ImGuiKey_None, [&] () {
            ImGui::BeginChild ( "inner", ImVec2 ( 200.0f, 100.0f ) );
            root_ok = panel_keys_allowed ( ImGuiFocusedFlags_RootAndChildWindows );
            child_ok = panel_keys_allowed ( ImGuiFocusedFlags_ChildWindows );
            ImGui::EndChild ();
        } );
    }
    for ( int i = 0; i <= TEST_SETTLE_FRAMES; i++ ) {
        run_panel_frame ( false, ImGuiKey_None, ImGuiKey_None, [&] () {
            if ( i == 0 ) ImGui::OpenPopup ( "pop" );
            if ( ImGui::BeginPopup ( "pop" ) ) ImGui::EndPopup ();
            popup_ok = panel_keys_allowed ( ImGuiFocusedFlags_RootAndChildWindows );
        } );
    }
    ctx.destroy ();
    TEST_ASSERT ( root_ok, "RootAndChildWindows: focused root allows keys in its child" );
    TEST_ASSERT ( !child_ok, "ChildWindows: focus is not in the child" );
    TEST_ASSERT ( !popup_ok, "open popup blocks keys" );
    return 0;
}


/** @brief Zaneprázdněné okno (defragmentace): Delete = NONE. */
static int test_dir_keys_busy ( void )
{
    st_TEST_CTX ctx;
    const en_PANEL_DIR_KEY r = press_in_panel ( ImGuiKey_None, ImGuiKey_Delete, true, [] ( bool ) {} );
    ctx.destroy ();
    TEST_ASSERT_EQ_INT ( r, PANEL_DIR_KEY_NONE );
    return 0;
}


/** @brief F2 = RENAME a Ctrl+A = SELECT_ALL ve fokusovaném okně bez aktivního prvku. */
static int test_dir_keys_f2_and_ctrl_a ( void )
{
    en_PANEL_DIR_KEY r_f2 = PANEL_DIR_KEY_NONE, r_a = PANEL_DIR_KEY_NONE, r_alt = PANEL_DIR_KEY_NONE;
    {
        st_TEST_CTX ctx;
        r_f2 = press_in_panel ( ImGuiKey_None, ImGuiKey_F2, false, [] ( bool ) {} );
    }
    {
        st_TEST_CTX ctx;
        r_a = press_in_panel ( ImGuiMod_Ctrl, ImGuiKey_A, false, [] ( bool ) {} );
    }
    {
        /* samotné A bez Ctrl není zkratka */
        st_TEST_CTX ctx;
        r_alt = press_in_panel ( ImGuiKey_None, ImGuiKey_A, false, [] ( bool ) {} );
    }
    TEST_ASSERT_EQ_INT ( r_f2, PANEL_DIR_KEY_RENAME );
    TEST_ASSERT_EQ_INT ( r_a, PANEL_DIR_KEY_SELECT_ALL );
    TEST_ASSERT_EQ_INT ( r_alt, PANEL_DIR_KEY_NONE );
    return 0;
}


/* =========================================================================
 * Pole hlavičky v detailu (panel_dir_imgui_hdr_field())
 * ========================================================================= */

/** @brief Hodnota pole hlavičky na "disku" v testech pole (orig). */
#define TEST_HDR_ORIG 0x1F00u

/** @brief Hodnota napsaná do pole v testech (text "ABCD"). */
#define TEST_HDR_TYPED 0xABCDu

/** @brief Poloha myši mimo okno panelu (nic pod ní). */
static const ImVec2 TEST_MOUSE_AWAY ( 1200.0f, 700.0f );


/**
 * @brief Výsledek jednoho snímku scénáře pole hlavičky.
 */
typedef struct st_TEST_HDR_FRAME {
    bool row_pressed;  /**< Řádek (Selectable) se v tomto snímku aktivoval (stisk myši). */
    bool ret;          /**< Návratová hodnota panel_dir_imgui_hdr_field(). */
    bool field_active; /**< Textové pole je po snímku aktivní. */
    ImVec2 row_center; /**< Střed řádku v souřadnicích obrazovky. */
} st_TEST_HDR_FRAME;


/**
 * @brief Jeden snímek jako v detailu adresáře: řádek tabulky (Selectable) před polem, pak pole hlavičky.
 *
 * Řádek má stejné příznaky jako tabulka adresáře (AllowOverlap,
 * AllowDoubleClick) a je kreslený v tomtéž snímku dřív než pole; `discard`
 * pole počítá jako render_detail_single(): stisk řádku v tomto snímku nebo
 * jiný soubor než při minulé synchronizaci (`file_idx` 0 je stále týž).
 *
 * @param e           Rozpracovaná pole (synchronizuje se na soubor 0 s TEST_HDR_ORIG).
 * @param id          ID pole (unikátní pro test: statický stav ui_hex_field přežívá kontext).
 * @param first       První snímek testu: okno dostane fokus a pole klávesnicový fokus.
 * @param key         Klávesa stisknutá v tomto snímku; ImGuiKey_None = žádná.
 * @param chars       Znaky napsané v tomto snímku; NULL = žádné.
 * @param mouse_pos   Poloha myši v tomto snímku.
 * @param mouse_btn   Levé tlačítko: -1 beze změny, 1 stisk, 0 uvolnění.
 * @param use_discard false = volající stisk řádku ignoruje (kontrola, že scénář chybu opravdu vyvolá).
 * @return Výsledek snímku.
 */
static st_TEST_HDR_FRAME hdr_frame ( st_PANEL_DIR_HDR_EDIT *e, const char *id, bool first, ImGuiKey key,
                                     const char *chars, ImVec2 mouse_pos, int mouse_btn, bool use_discard )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.AddMousePosEvent ( mouse_pos.x, mouse_pos.y );
    if ( mouse_btn >= 0 ) io.AddMouseButtonEvent ( ImGuiMouseButton_Left, mouse_btn == 1 );
    for ( const char *p = chars; p && *p; p++ ) io.AddInputCharacter ( (unsigned int) (unsigned char) *p );

    st_TEST_HDR_FRAME out = st_TEST_HDR_FRAME ();
    run_panel_frame ( first, ImGuiKey_None, key, [&] () {
        const bool other_file = ( e->file_idx != 0 );
        const unsigned int vals[1] = { TEST_HDR_ORIG };
        panel_dir_hdr_sync ( e, 0, vals, 1 );

        (void) ImGui::Selectable ( "##row", false,
                                   ImGuiSelectableFlags_AllowOverlap | ImGuiSelectableFlags_AllowDoubleClick,
                                   ImVec2 ( 300.0f, 24.0f ) );
        out.row_pressed = ImGui::IsItemActivated ();
        const ImVec2 rmin = ImGui::GetItemRectMin ();
        const ImVec2 rmax = ImGui::GetItemRectMax ();
        out.row_center = ImVec2 ( ( rmin.x + rmax.x ) * 0.5f, ( rmin.y + rmax.y ) * 0.5f );

        if ( first ) ImGui::SetKeyboardFocusHere ();
        const bool discard = use_discard && ( out.row_pressed || other_file );
        out.ret = panel_dir_imgui_hdr_field ( id, e, 0, 0, 4, discard );
        out.field_active = ImGui::IsItemActive ();
    } );
    return out;
}


/**
 * @brief Aktivuje pole a napíše do něj "ABCD"; vrátí počet snímků, ve kterých pole vrátilo true (má být 0).
 *
 * @param e  Rozpracovaná pole.
 * @param id ID pole.
 * @param[out] active_after Pole je po napsání aktivní.
 * @return Počet snímků s návratem true.
 */
static int hdr_focus_and_type ( st_PANEL_DIR_HDR_EDIT *e, const char *id, bool *active_after )
{
    int commits = 0;
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) {
        if ( hdr_frame ( e, id, i == 0, ImGuiKey_None, NULL, TEST_MOUSE_AWAY, -1, true ).ret ) commits++;
    }
    const st_TEST_HDR_FRAME t = hdr_frame ( e, id, false, ImGuiKey_None, "ABCD", TEST_MOUSE_AWAY, -1, true );
    if ( t.ret ) commits++;
    *active_after = t.field_active;
    return commits;
}


/**
 * @brief Psaní do pole a stisk řádku tabulky kresleného dřív v témže snímku: nic se nezapíše, hodnota zůstane z disku.
 *
 * Stisk řádku vezme ActiveId (pole ho pustí přes ActiveIdAllowOverlap
 * z minulého snímku bez stisknutého tlačítka), pole se deaktivuje ještě
 * ve snímku se starým výběrem a ui_hex_field() zapíše napsaný text.
 * Pole s `discard` musí vrátit false a hodnotu `orig`, i ve snímku uvolnění.
 */
static int test_hdr_field_row_press_discards ( void )
{
    st_TEST_CTX ctx;
    st_PANEL_DIR_HDR_EDIT e;
    memset ( &e, 0, sizeof ( e ) );
    e.file_idx = -1;
    bool active = false;
    int commits = hdr_focus_and_type ( &e, "##hdr_press", &active );
    const unsigned int typed = e.value[0];
    /* myš nad řádek (bez stisku), pak stisk a uvolnění */
    const ImVec2 row = hdr_frame ( &e, "##hdr_press", false, ImGuiKey_None, NULL, TEST_MOUSE_AWAY, -1, true ).row_center;
    if ( hdr_frame ( &e, "##hdr_press", false, ImGuiKey_None, NULL, row, -1, true ).ret ) commits++;
    const st_TEST_HDR_FRAME press = hdr_frame ( &e, "##hdr_press", false, ImGuiKey_None, NULL, row, 1, true );
    const unsigned int after_press = e.value[0];
    const st_TEST_HDR_FRAME release = hdr_frame ( &e, "##hdr_press", false, ImGuiKey_None, NULL, row, 0, true );
    ctx.destroy ();

    TEST_ASSERT ( active, "field is active after typing" );
    TEST_ASSERT_EQ_INT ( typed, TEST_HDR_TYPED );
    TEST_ASSERT ( press.row_pressed, "press activated the row" );
    TEST_ASSERT ( !press.field_active, "press deactivated the field" );
    TEST_ASSERT ( !press.ret && !release.ret, "nothing is written" );
    TEST_ASSERT_EQ_INT ( commits, 0 );
    TEST_ASSERT_EQ_INT ( after_press, TEST_HDR_ORIG );
    TEST_ASSERT_EQ_INT ( e.value[0], TEST_HDR_ORIG );
    TEST_ASSERT_EQ_INT ( e.orig[0], TEST_HDR_ORIG );
    return 0;
}


/**
 * @brief Kontrola scénáře: bez `discard` by stisk řádku napsanou hodnotu zapsal (chyba, kterou discard brání).
 *
 * Ověřuje, že headless scénář opravdu vyvolá deaktivaci pole s úpravou
 * ve snímku stisku řádku; jinak by test_hdr_field_row_press_discards
 * prošel i bez ochrany.
 */
static int test_hdr_field_row_press_without_discard_commits ( void )
{
    st_TEST_CTX ctx;
    st_PANEL_DIR_HDR_EDIT e;
    memset ( &e, 0, sizeof ( e ) );
    e.file_idx = -1;
    bool active = false;
    (void) hdr_focus_and_type ( &e, "##hdr_nodiscard", &active );
    const ImVec2 row =
        hdr_frame ( &e, "##hdr_nodiscard", false, ImGuiKey_None, NULL, TEST_MOUSE_AWAY, -1, false ).row_center;
    (void) hdr_frame ( &e, "##hdr_nodiscard", false, ImGuiKey_None, NULL, row, -1, false );
    const st_TEST_HDR_FRAME press = hdr_frame ( &e, "##hdr_nodiscard", false, ImGuiKey_None, NULL, row, 1, false );
    (void) hdr_frame ( &e, "##hdr_nodiscard", false, ImGuiKey_None, NULL, row, 0, false );
    ctx.destroy ();

    TEST_ASSERT ( press.row_pressed, "press activated the row" );
    TEST_ASSERT ( press.ret, "without discard it commits in the press frame" );
    TEST_ASSERT_EQ_INT ( e.orig[0], TEST_HDR_TYPED );
    return 0;
}


/** @brief Psaní a Enter: pole vrátí true s napsanou hodnotou (převzatou do orig). */
static int test_hdr_field_enter_commits ( void )
{
    st_TEST_CTX ctx;
    st_PANEL_DIR_HDR_EDIT e;
    memset ( &e, 0, sizeof ( e ) );
    e.file_idx = -1;
    bool active = false;
    const int commits = hdr_focus_and_type ( &e, "##hdr_enter", &active );
    const st_TEST_HDR_FRAME enter = hdr_frame ( &e, "##hdr_enter", false, ImGuiKey_Enter, NULL, TEST_MOUSE_AWAY, -1,
                                                true );
    const st_TEST_HDR_FRAME next = hdr_frame ( &e, "##hdr_enter", false, ImGuiKey_None, NULL, TEST_MOUSE_AWAY, -1,
                                               true );
    ctx.destroy ();

    TEST_ASSERT ( active, "field is active after typing" );
    TEST_ASSERT_EQ_INT ( commits, 0 );
    TEST_ASSERT ( enter.ret, "Enter commits" );
    TEST_ASSERT ( !enter.field_active, "Enter deactivates the field" );
    TEST_ASSERT ( !next.ret, "next frame does not commit again" );
    TEST_ASSERT_EQ_INT ( e.value[0], TEST_HDR_TYPED );
    TEST_ASSERT_EQ_INT ( e.orig[0], TEST_HDR_TYPED );
    return 0;
}


/** @brief Psaní a Esc: pole vrátí false a hodnotu před úpravou. */
static int test_hdr_field_escape_reverts ( void )
{
    st_TEST_CTX ctx;
    st_PANEL_DIR_HDR_EDIT e;
    memset ( &e, 0, sizeof ( e ) );
    e.file_idx = -1;
    bool active = false;
    int commits = hdr_focus_and_type ( &e, "##hdr_esc", &active );
    const unsigned int typed = e.value[0];
    const st_TEST_HDR_FRAME esc = hdr_frame ( &e, "##hdr_esc", false, ImGuiKey_Escape, NULL, TEST_MOUSE_AWAY, -1,
                                              true );
    if ( hdr_frame ( &e, "##hdr_esc", false, ImGuiKey_None, NULL, TEST_MOUSE_AWAY, -1, true ).ret ) commits++;
    ctx.destroy ();

    TEST_ASSERT ( active, "field is active after typing" );
    TEST_ASSERT_EQ_INT ( typed, TEST_HDR_TYPED );
    TEST_ASSERT ( !esc.ret, "Esc does not commit" );
    TEST_ASSERT ( !esc.field_active, "Esc deactivates the field" );
    TEST_ASSERT_EQ_INT ( commits, 0 );
    TEST_ASSERT_EQ_INT ( e.value[0], TEST_HDR_ORIG );
    TEST_ASSERT_EQ_INT ( e.orig[0], TEST_HDR_ORIG );
    return 0;
}


/**
 * @brief Výsledek jednoho snímku scénáře pole hlavičky a zaškrtávátka kresleného za ním.
 */
typedef struct st_TEST_CHK_FRAME {
    bool ret;          /**< Návratová hodnota panel_dir_imgui_hdr_field(). */
    bool checked;      /**< ui_checkbox() v tomto snímku přepnul hodnotu. */
    ImVec2 chk_center; /**< Střed zaškrtávátka v souřadnicích obrazovky. */
} st_TEST_CHK_FRAME;


/**
 * @brief Jeden snímek jako detail FSMZ: pole hlavičky (soubor 0), pod ním zaškrtávátko Locked.
 *
 * @param e         Rozpracovaná pole (synchronizuje se na soubor 0 s TEST_HDR_ORIG).
 * @param locked    Vstup/výstup: hodnota zaškrtávátka.
 * @param first     První snímek testu: okno dostane fokus a pole klávesnicový fokus.
 * @param chars     Znaky napsané v tomto snímku; NULL = žádné.
 * @param mouse_pos Poloha myši v tomto snímku.
 * @param mouse_btn Levé tlačítko: -1 beze změny, 1 stisk, 0 uvolnění.
 * @return Výsledek snímku.
 */
static st_TEST_CHK_FRAME chk_frame ( st_PANEL_DIR_HDR_EDIT *e, bool *locked, bool first, const char *chars,
                                     ImVec2 mouse_pos, int mouse_btn )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.AddMousePosEvent ( mouse_pos.x, mouse_pos.y );
    if ( mouse_btn >= 0 ) io.AddMouseButtonEvent ( ImGuiMouseButton_Left, mouse_btn == 1 );
    for ( const char *p = chars; p && *p; p++ ) io.AddInputCharacter ( (unsigned int) (unsigned char) *p );

    st_TEST_CHK_FRAME out = st_TEST_CHK_FRAME ();
    run_panel_frame ( first, ImGuiKey_None, ImGuiKey_None, [&] () {
        const unsigned int vals[1] = { TEST_HDR_ORIG };
        panel_dir_hdr_sync ( e, 0, vals, 1 );
        if ( first ) ImGui::SetKeyboardFocusHere ();
        out.ret = panel_dir_imgui_hdr_field ( "##hdr_lock", e, 0, 0, 4, false );
        out.checked = ui_checkbox ( "Locked", locked );
        const ImVec2 cmin = ImGui::GetItemRectMin ();
        const ImVec2 cmax = ImGui::GetItemRectMax ();
        out.chk_center = ImVec2 ( ( cmin.x + cmax.x ) * 0.5f, ( cmin.y + cmax.y ) * 0.5f );
    } );
    return out;
}


/**
 * @brief Psaní do pole a klik na zaškrtávátko kreslené za ním: pole se převezme dřív, než se zaškrtávátko přepne.
 *
 * Textové pole se při stisku myši mimo sebe deaktivuje samo už ve snímku
 * stisku (převzetí s úpravou), ui_checkbox() přepne až ve snímku uvolnění.
 * Detail FSMZ (render_detail_single()) tak zapíše pole hlavičky dřív než
 * zámek a v jednom snímku nikdy nedostane obojí; nález "pole se zapíše
 * až po zámku a skončí chybou file locked" (D3) se tím nepotvrdil.
 */
static int test_hdr_field_commits_before_checkbox ( void )
{
    st_TEST_CTX ctx;
    st_PANEL_DIR_HDR_EDIT e;
    memset ( &e, 0, sizeof ( e ) );
    e.file_idx = -1;
    bool locked = false;
    int commits = 0;
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) {
        if ( chk_frame ( &e, &locked, i == 0, NULL, TEST_MOUSE_AWAY, -1 ).ret ) commits++;
    }
    if ( chk_frame ( &e, &locked, false, "ABCD", TEST_MOUSE_AWAY, -1 ).ret ) commits++;
    const ImVec2 chk = chk_frame ( &e, &locked, false, NULL, TEST_MOUSE_AWAY, -1 ).chk_center;
    if ( chk_frame ( &e, &locked, false, NULL, chk, -1 ).ret ) commits++;
    const st_TEST_CHK_FRAME press = chk_frame ( &e, &locked, false, NULL, chk, 1 );
    const st_TEST_CHK_FRAME release = chk_frame ( &e, &locked, false, NULL, chk, 0 );
    ctx.destroy ();

    TEST_ASSERT_EQ_INT ( commits, 0 );
    TEST_ASSERT ( press.ret, "press frame: field commits" );
    TEST_ASSERT ( !press.checked, "press frame: checkbox not yet" );
    TEST_ASSERT ( !release.ret, "release frame: field does not commit again" );
    TEST_ASSERT ( release.checked, "release frame: checkbox toggles" );
    TEST_ASSERT ( locked, "checkbox is on" );
    TEST_ASSERT_EQ_INT ( e.orig[0], TEST_HDR_TYPED );
    return 0;
}


int main ( void )
{
    RUN_TEST ( test_dir_keys_delete_without_active_item );
    RUN_TEST ( test_dir_keys_delete_in_input_text );
    RUN_TEST ( test_dir_keys_ctrl_a_in_input_text );
    RUN_TEST ( test_dir_keys_with_modal_open );
    RUN_TEST ( test_dir_keys_unfocused_window );
    RUN_TEST ( test_dir_keys_busy );
    RUN_TEST ( test_keys_allowed_focus_flags );
    RUN_TEST ( test_dir_keys_f2_and_ctrl_a );
    RUN_TEST ( test_hdr_field_row_press_discards );
    RUN_TEST ( test_hdr_field_row_press_without_discard_commits );
    RUN_TEST ( test_hdr_field_enter_commits );
    RUN_TEST ( test_hdr_field_escape_reverts );
    RUN_TEST ( test_hdr_field_commits_before_checkbox );
    TEST_SUMMARY();
}
