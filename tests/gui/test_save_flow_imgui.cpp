/**
 * @file test_save_flow_imgui.cpp
 * @brief Headless testy dotazů při ukládání více oken (save_flow_imgui.cpp): pořadí, klávesnice, myš, chyby.
 *
 * Nad skutečnými session a soubory DSK projde Save All při ukončení
 * a zavření více oken s neuloženými změnami, když soubory mezitím změnil
 * jiný program (bug 2026-12-17-002, recenze C1, I1, I2). Kontroluje se
 * obsah souborů na disku, ne jen návratové hodnoty.
 *
 * Snímek kreslí okna ve stejném pořadí jako aplikace: hlavní okno (modály
 * primární session, pak seznam při ukončení) a po něm odpojená okna. Okna
 * stojí na stejném místě, aby se modály překrývaly jako nad jedním oknem.
 * Přenesení okna (fokus ImGui bez okna systému), dialog Save As a odloženou
 * akci nahrazují funkce testu.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "test_framework.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/imgui/imgui_internal.h"
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/ui_form.h"
#include "mzdisk/libs/uikit/ui_scale.h"
#include "mzdisk/libs/uikit/ui_table_tool.h"
#include "mzdisk/libs/uikit/ui_tokens.h"

extern "C" {
#include "dialogs.h"
#include "fs_utf8.h"
#include "gui/fx_disk.h"
}
#include "dialogs_imgui.h"
#include "i18n.h"
#include "save_flow_imgui.h"

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/** @brief Nejvýš oken v jednom testu. */
#define FLOW_MAX 3

/** @brief Počet snímků přes 0,5 s, po kterou je Overwrite po otevření dotazu zakázané. */
#define FLOW_GUARD_FRAMES 40


/**
 * @brief Jeden běh: okna se soubory, stav ukončení a co modul po aplikaci chtěl.
 *
 * Konstruktor vytvoří kontext ImGui, destruktor zavře session, smaže
 * soubory (i obnovovací kopie) a kontext zruší, takže uklidí i po selhání
 * assertu.
 */
struct st_FLOW {
    ImGuiContext *ctx;                      /**< Kontext ImGui. */
    char dir[TEST_TMP_PATH_MAX];            /**< Dočasný adresář. */
    char path[FLOW_MAX][512];               /**< Soubory oken. */
    char rescue[FLOW_MAX][MZDISK_MAX_PATH]; /**< Obnovovací kopie ke smazání; "" = žádná. */
    st_MZDISK_FS_PRINT foreign[FLOW_MAX];   /**< Otisk souboru před ukládáním (u změněného obsah jiného programu). */
    uint64_t id[FLOW_MAX];                  /**< Id oken (zavřené okno se už nenajde). */
    int count;                              /**< Počet oken. */
    st_MZDISK_SAVE_FLOW flow;               /**< Testovaný stav. */
    bool running;                           /**< Příznak běhu aplikace. */

    st_FLOW ();
    ~st_FLOW ();
    st_FLOW ( const st_FLOW & ) = delete;
    st_FLOW &operator= ( const st_FLOW & ) = delete;
};

/** @brief Správce session testů (velká struktura mimo zásobník). */
static st_MZDISK_SESSION_MANAGER s_mgr;

/** @brief Id session, pro kterou modul naposled otevřel Save As; 0 = žádná. */
static uint64_t s_save_as_id;

/** @brief Id session, kterou modul naposled přenesl do popředí; 0 = žádná. */
static uint64_t s_raised_id;


/** @brief Id odpojeného okna, které ve svém příštím snímku dostane fokus (g_raise_session_id aplikace); 0 = žádné. */
static uint64_t s_focus_id;

/** @brief Počet přenesení okna. */
static int s_raise_count;


/** @brief Přenesení okna jako raise_session_window(), bez okna systému. @param s Session; NULL = nic. */
static void flow_raise ( st_MZDISK_SESSION *s )
{
    if ( !s ) return;
    s_raised_id = s->id;
    s_raise_count++;
    if ( !s->is_primary ) s_focus_id = s->id;
}


/** @brief Náhradní modál Save As má být otevřený (kreslí ho flow_frame() až po všech oknech jako aplikace). */
static bool s_save_as_open;


/** @brief Náhrada dialogu Save As: zapamatuje si session a otevře modál. @param s Session. */
static void flow_save_as ( st_MZDISK_SESSION *s )
{
    s_save_as_id = s->id;
    s_save_as_open = true;
}


/** @brief Odložená akce jako v aplikaci, testy používají jen zavření okna. @param s Session. */
static void flow_apply_pending ( st_MZDISK_SESSION *s )
{
    char path[MZDISK_MAX_PATH];
    if ( mzdisk_session_take_pending ( s, path, sizeof ( path ) ) == MZDISK_PENDING_CLOSE )
        mzdisk_session_close_disk_by_id ( &s_mgr, s->id );
}


st_FLOW::st_FLOW () : count ( 0 ), running ( true )
{
    ctx = ImGui::CreateContext ();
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

    memset ( path, 0, sizeof ( path ) );
    memset ( rescue, 0, sizeof ( rescue ) );
    memset ( id, 0, sizeof ( id ) );
    dir[0] = '\0';
    mzdisk_session_manager_init ( &s_mgr );
    flow = { &s_mgr, false, false, 0, 0, flow_raise, flow_save_as, flow_apply_pending };
    s_save_as_id = 0;
    s_save_as_open = false;
    s_raised_id = 0;
    s_focus_id = 0;
    s_raise_count = 0;
}


st_FLOW::~st_FLOW ()
{
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    mzdisk_session_close_all ( &s_mgr );
    for ( int i = 0; i < FLOW_MAX; i++ ) {
        if ( path[i][0] ) remove ( path[i] );
        if ( rescue[i][0] ) remove ( rescue[i] );
    }
    if ( dir[0] ) rmdir ( dir );
    ImGui::DestroyContext ( ctx );
}


/** @brief Session okna @p i. @param t Běh. @param i Pořadí okna. @return Session; NULL = okno je zavřené. */
static st_MZDISK_SESSION *flow_win ( const st_FLOW &t, int i )
{
    return mzdisk_session_get_by_id ( &s_mgr, t.id[i] );
}


/** @brief Otisk souboru na disku. @param file Cesta. @return Otisk; nuly = soubor nejde přečíst. */
static st_MZDISK_FS_PRINT flow_print ( const char *file )
{
    st_MZDISK_FS_PRINT p = { 0, 0 };
    (void) mzdisk_fs_print_file ( file, &p );
    return p;
}


/** @brief Soubor okna @p i je takový jako před ukládáním. @param t Běh. @param i Okno. @return true = beze změny. */
static bool flow_untouched ( const st_FLOW &t, int i )
{
    const st_MZDISK_FS_PRINT now = flow_print ( t.path[i] );
    return mzdisk_fs_print_equal ( &now, &t.foreign[i] );
}


/**
 * @brief Otevře @p n oken s neuloženou změnou; první je primární.
 * @param t       Běh.
 * @param n       Počet oken (nejvýš FLOW_MAX).
 * @param changed Bitová maska oken, jejichž soubor potom změnil jiný program.
 * @return true = připraveno.
 */
static bool flow_open ( st_FLOW &t, int n, unsigned changed )
{
    if ( !test_make_tmpdir ( t.dir, sizeof ( t.dir ), "flow" ) ) return false;
    for ( int i = 0; i < n; i++ ) {
        snprintf ( t.path[i], sizeof ( t.path[i] ), "%s/disk%d.dsk", t.dir, i );
        if ( fx_write_image ( t.path[i], FX_CPM_SD ) != EXIT_SUCCESS ) return false;
        if ( mzdisk_session_open ( &s_mgr, t.path[i] ) != MZDSK_RES_OK ) return false;
        st_MZDISK_SESSION *s = mzdisk_session_get_active ( &s_mgr );
        t.id[i] = s->id;
        st_HANDLER *h = s->disc.handler;
        h->spec.memspec.ptr[h->spec.memspec.size - 1] = (uint8_t) ( 0x10 + i );
        s->is_dirty = true;
        if ( changed & ( 1u << i ) ) {
            FILE *f = fopen ( t.path[i], "r+b" );
            if ( !f ) return false;
            const bool ok = fseek ( f, -1, SEEK_END ) == 0 && fputc ( 0x77, f ) != EOF;
            if ( fclose ( f ) != 0 || !ok ) return false;
        }
        t.foreign[i] = flow_print ( t.path[i] );
    }
    t.count = n;
    return true;
}


/** @brief Modály okna session jako render_session_modals() aplikace. @param t Běh. @param s Session; NULL = nic. */
static void flow_session_modals ( st_FLOW &t, st_MZDISK_SESSION *s )
{
    if ( !s ) return;
    mzdisk_save_flow_session_modals ( &t.flow, s );
    if ( s->is_open ) mzdisk_save_flow_error_modal ( &t.flow, s );
}


/**
 * @brief Jeden snímek aplikace: hlavní okno se seznamem při ukončení, pak odpojená okna.
 * @param t  Běh.
 * @param dt Doba od minulého snímku v s (io.DeltaTime).
 */
static void flow_frame ( st_FLOW &t, float dt = 1.0f / 60.0f )
{
    ImGui::GetIO ().DeltaTime = dt;
    ImGui::NewFrame ();
    auto window = [&] ( const char *name ) {
        ImGui::SetNextWindowPos ( ImVec2 ( 300.0f, 100.0f ) );
        ImGui::SetNextWindowSize ( ImVec2 ( 600.0f, 500.0f ) );
        ImGui::Begin ( name, NULL, ImGuiWindowFlags_NoSavedSettings );
    };
    window ( "##MainWindow" );
    flow_session_modals ( t, mzdisk_session_get_primary ( &s_mgr ) );
    mzdisk_save_flow_exit_modal ( &t.flow, &t.running );
    ImGui::End ();
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        st_MZDISK_SESSION *s = &s_mgr.sessions[i];
        if ( !s->is_open || s->is_primary ) continue;
        char name[64];
        snprintf ( name, sizeof ( name ), "window###session-%d", (int) s->id );
        window ( name );
        /* fokus okna zavře modál, který nad ním už je otevřený: modál se smí otevřít až po něm */
        if ( s_focus_id == s->id ) {
            s_focus_id = 0;
            ImGui::SetWindowFocus ();
        }
        flow_session_modals ( t, s );
        ImGui::End ();
    }
    if ( s_save_as_open && !ImGui::IsPopupOpen ( "Save Disk As" ) ) ImGui::OpenPopup ( "Save Disk As" );
    if ( ImGui::BeginPopupModal ( "Save Disk As" ) ) {
        ImGui::TextUnformatted ( "files" );
        if ( !s_save_as_open ) ImGui::CloseCurrentPopup ();
        ImGui::EndPopup ();
    }
    ImGui::Render ();
}


/** @brief Několik snímků bez vstupu. @param t Běh. @param n Počet. */
static void flow_idle ( st_FLOW &t, int n )
{
    for ( int i = 0; i < n; i++ ) flow_frame ( t );
}


/** @brief Stiskne klávesu jako člověk (drží se tři snímky). @param t Běh. @param key Klávesa. */
static void flow_key ( st_FLOW &t, ImGuiKey key )
{
    ImGui::GetIO ().AddKeyEvent ( key, true );
    flow_idle ( t, 3 );
    ImGui::GetIO ().AddKeyEvent ( key, false );
    flow_idle ( t, 2 );
}


/**
 * @brief Najde střed tlačítka patičky otevřeného modálu (tři stejně široká tlačítka).
 * @param idx Pořadí tlačítka zleva (0 až 2).
 * @return Střed v souřadnicích ImGui; (-1, -1) = žádný modál není.
 */
static ImVec2 flow_button ( int idx )
{
    const ImGuiWindow *w = ImGui::GetTopMostPopupModal ();
    if ( !w ) return ImVec2 ( -1.0f, -1.0f );
    const float bw = ( w->Size.x - 2.0f * ui_px ( UI_WINDOW_PAD ) ) / 3.0f;
    return ImVec2 ( w->Pos.x + ui_px ( UI_WINDOW_PAD ) + bw * ( (float) idx + 0.5f ),
                    w->Pos.y + w->Size.y - ui_px ( UI_WINDOW_PAD ) - ui_px ( UI_CONTROL_H ) * 0.5f );
}


/** @brief Klik levým tlačítkem (tři snímky dole, dva nahoře). @param t Běh. @param pos Místo. */
static void flow_click ( st_FLOW &t, ImVec2 pos )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.AddMousePosEvent ( pos.x, pos.y );
    io.AddMouseButtonEvent ( 0, true );
    flow_idle ( t, 3 );
    io.AddMouseButtonEvent ( 0, false );
    flow_idle ( t, 2 );
}


/** @brief Titulek otevřeného modálu začíná textem @p title. @param title Text. @return true = ano. */
static bool flow_modal_is ( const char *title )
{
    const ImGuiWindow *w = ImGui::GetTopMostPopupModal ();
    return w && strncmp ( w->Name, title, strlen ( title ) ) == 0;
}


/** @brief Fokus navigace má Cancel otevřeného modálu. @return true = ano. */
static bool flow_focus_is_cancel ( void )
{
    const ImGuiWindow *w = ImGui::GetTopMostPopupModal ();
    if ( !w ) return false;
    return GImGui->NavId == ImHashStr ( _L ( "Cancel" ), 0, ImHashStr ( "##ui_dialog_footer", 0, w->ID ) );
}


/** @brief Počet oken, která čekají na odpověď na dotaz. @return Počet. */
static int flow_asking ( void )
{
    int n = 0;
    for ( int i = 0; i < MZDISK_MAX_SESSIONS; i++ ) {
        if ( s_mgr.sessions[i].is_open && s_mgr.sessions[i].save_ask != MZDISK_SAVE_ASK_NONE ) n++;
    }
    return n;
}


/** @brief Ukončení a Save All klávesou Enter, pak počká na konec ochranné doby dotazu. @param t Běh. */
static void flow_exit_save_all ( st_FLOW &t )
{
    t.flow.pending_exit = true;
    flow_idle ( t, 5 );
    flow_key ( t, ImGuiKey_Enter );
    flow_idle ( t, FLOW_GUARD_FRAMES );
}


/** @brief V dotazu dvakrát šipka vpravo na Overwrite a @p key. @param t Běh. @param key Klávesa. */
static void flow_overwrite_key ( st_FLOW &t, ImGuiKey key )
{
    flow_key ( t, ImGuiKey_RightArrow );
    flow_key ( t, ImGuiKey_RightArrow );
    flow_key ( t, key );
    flow_idle ( t, FLOW_GUARD_FRAMES );
}


/**
 * @brief Save All se třemi změněnými soubory: každá klávesa přepíše jen soubor svého okna (C1).
 * @param key Klávesa, kterou se potvrzuje Overwrite.
 * @return 0 = OK.
 */
static int exit_by_key ( ImGuiKey key )
{
    st_FLOW t;
    TEST_ASSERT ( flow_open ( t, 3, 7u ), "fixture" );
    flow_exit_save_all ( t );
    for ( int i = 0; i < 3; i++ ) {
        TEST_ASSERT ( t.running, "aplikace běží, dokud se ptá" );
        TEST_ASSERT_EQ_INT ( flow_asking (), 3 - i );
        TEST_ASSERT ( flow_modal_is ( "File changed on disk" ), "dotaz je vidět" );
        TEST_ASSERT ( mzdisk_session_save_ask_first ( &s_mgr ) == flow_win ( t, i ), "na řadě je další okno" );
        TEST_ASSERT_EQ_INT ( (int) s_raised_id, (int) t.id[i] );
        TEST_ASSERT ( flow_focus_is_cancel (), "nový dotaz má fokus na Cancel" );
        for ( int j = i; j < 3; j++ ) TEST_ASSERT ( flow_untouched ( t, j ), "soubor dalšího okna beze změny" );
        flow_overwrite_key ( t, key );
        TEST_ASSERT ( !flow_untouched ( t, i ) && !flow_win ( t, i )->is_dirty, "soubor okna přepsaný" );
    }
    TEST_ASSERT ( !t.running, "po posledním dotazu aplikace skončí" );
    return 0;
}

/** @brief C1 mezerníkem. */
static int test_flow_exit_space_answers_one_window ( void )
{
    return exit_by_key ( ImGuiKey_Space );
}

/** @brief C1 Enterem. */
static int test_flow_exit_enter_answers_one_window ( void )
{
    return exit_by_key ( ImGuiKey_Enter );
}


/**
 * @brief Dvojklik na Save All nepotvrdí Overwrite, pozdější klik ano; jedno až tři okna (I1).
 *
 * Oba kliky dvojkliku míří na stejné místo, druhý asi 0,1 s po prvním. Další
 * dvojklik na Overwrite přepíše jen první soubor, ne i soubor dalšího okna.
 */
static int test_flow_double_click_save_all ( void )
{
    const int gap = 4;
    for ( int n = 1; n <= 3; n++ ) {
        st_FLOW t;
        TEST_ASSERT ( flow_open ( t, n, 7u ), "fixture" );
        t.flow.pending_exit = true;
        flow_idle ( t, 5 );
        TEST_ASSERT ( flow_modal_is ( "Unsaved Changes" ), "seznam disků" );
        const ImVec2 pos = flow_button ( 2 );
        flow_click ( t, pos );
        flow_idle ( t, gap );
        flow_click ( t, pos );
        flow_idle ( t, FLOW_GUARD_FRAMES );
        for ( int i = 0; i < n; i++ ) TEST_ASSERT ( flow_untouched ( t, i ), "dvojklik nic nepřepsal" );
        TEST_ASSERT ( flow_modal_is ( "File changed on disk" ), "dotaz čeká" );
        TEST_ASSERT_EQ_INT ( flow_asking (), n );

        const ImVec2 over = flow_button ( 2 );
        flow_click ( t, over );
        flow_idle ( t, gap );
        flow_click ( t, over );
        flow_idle ( t, FLOW_GUARD_FRAMES );
        TEST_ASSERT ( !flow_untouched ( t, 0 ), "Overwrite po půl sekundě platí" );
        for ( int i = 1; i < n; i++ ) TEST_ASSERT ( flow_untouched ( t, i ), "další okno se ptá znovu" );
        TEST_ASSERT_EQ_INT ( flow_asking (), n - 1 );
        TEST_ASSERT_EQ_INT ( t.running, n > 1 );
    }
    return 0;
}


/**
 * @brief Dvojklik na Save All, mezi kliky jeden snímek delší než 0,5 s: Overwrite se nepotvrdí (re-review N1).
 *
 * Zaseknutý snímek se zkouší na každém místě mezi kliky i jako snímek, který
 * druhý klik už nese (kliknutí během záseku čeká ve frontě vstupu).
 */
static int test_flow_double_click_with_stall ( void )
{
    const int gap = 4;
    int bad = 0;
    for ( int stall = 0; stall <= gap; stall++ ) {
        st_FLOW t;
        TEST_ASSERT ( flow_open ( t, 1, 1u ), "fixture" );
        t.flow.pending_exit = true;
        flow_idle ( t, 5 );
        const ImVec2 pos = flow_button ( 2 );
        flow_click ( t, pos );
        for ( int i = 0; i < gap; i++ ) flow_frame ( t, i == stall ? 0.6f : 1.0f / 60.0f );
        ImGuiIO &io = ImGui::GetIO ();
        io.AddMouseButtonEvent ( 0, true );
        flow_frame ( t, stall == gap ? 0.6f : 1.0f / 60.0f );
        io.AddMouseButtonEvent ( 0, false );
        flow_idle ( t, 3 );
        if ( !flow_untouched ( t, 0 ) ) {
            printf ( "    stall in frame %d: file overwritten\n", stall );
            bad++;
            continue;
        }
        TEST_ASSERT ( flow_modal_is ( "File changed on disk" ), "dotaz čeká" );
        flow_idle ( t, FLOW_GUARD_FRAMES );
        flow_click ( t, flow_button ( 2 ) );
        TEST_ASSERT ( !flow_untouched ( t, 0 ), "Overwrite po ochranné době platí" );
    }
    TEST_ASSERT_EQ_INT ( bad, 0 );
    return 0;
}


/** @brief Cancel uprostřed řady (klávesou i myší) zruší ukončení: první soubor zůstane přepsaný, další beze změny. */
static int test_flow_cancel_in_the_middle ( void )
{
    for ( int mouse = 0; mouse < 2; mouse++ ) {
        st_FLOW t;
        TEST_ASSERT ( flow_open ( t, 3, 7u ), "fixture" );
        flow_exit_save_all ( t );
        if ( mouse ) {
            flow_click ( t, flow_button ( 2 ) );
            flow_idle ( t, 5 );
            flow_click ( t, flow_button ( 0 ) );
        } else {
            flow_overwrite_key ( t, ImGuiKey_Space );
            flow_key ( t, ImGuiKey_Enter );
        }
        flow_idle ( t, FLOW_GUARD_FRAMES );
        TEST_ASSERT ( t.running && !t.flow.pending_exit, "ukončení je zrušené" );
        TEST_ASSERT_EQ_INT ( flow_asking (), 0 );
        TEST_ASSERT ( !mzdisk_dlg_modal_busy (), "žádný další modál" );
        TEST_ASSERT ( !flow_untouched ( t, 0 ) && !flow_win ( t, 0 )->is_dirty, "první okno uložené" );
        for ( int i = 1; i < 3; i++ ) {
            TEST_ASSERT ( flow_untouched ( t, i ) && flow_win ( t, i )->is_dirty, "další okna beze změny" );
            TEST_ASSERT ( !flow_win ( t, i )->error_dialog.open, "bez chyby" );
        }
    }
    return 0;
}


/**
 * @brief Chyba zápisu a Cancel nebo Save As v dotazu jiného okna: chyba se ukáže i s cestou kopie (I2).
 *
 * Okno 0 selže při Save All (soubor nikdo nezměnil), okno 1 se zeptá. Ve
 * třetí variantě selže až Overwrite okna 0 a zruší se dotaz okna 1.
 */
static int test_flow_error_survives_cancel ( void )
{
    for ( int variant = 0; variant < 3; variant++ ) {
        st_FLOW t;
        TEST_ASSERT ( flow_open ( t, 2, variant == 2 ? 3u : 2u ), "fixture" );
        generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, 1 );
        flow_exit_save_all ( t );
        if ( variant == 2 ) flow_overwrite_key ( t, ImGuiKey_Space );
        st_MZDISK_SESSION *bad = flow_win ( t, 0 );
        const char *rescue = mzdisk_session_rescue_path ( bad );
        TEST_ASSERT_NOT_NULL ( rescue );
        snprintf ( t.rescue[0], sizeof ( t.rescue[0] ), "%s", rescue );
        TEST_ASSERT ( mzdisk_session_save_ask_first ( &s_mgr ) == flow_win ( t, 1 ), "ptá se druhé okno" );

        if ( variant == 1 ) flow_key ( t, ImGuiKey_RightArrow );
        flow_key ( t, ImGuiKey_Enter );
        TEST_ASSERT ( !t.flow.pending_exit, "ukončení je zrušené" );
        TEST_ASSERT_EQ_INT ( (int) s_save_as_id, variant == 1 ? (int) t.id[1] : 0 );
        flow_idle ( t, 5 );
        if ( variant == 1 ) {
            /* chyba počká, až uživatel dokončí Save As; okno se do té doby nepřenáší */
            TEST_ASSERT ( flow_modal_is ( "Save Disk As" ), "dialog Save As je otevřený" );
            TEST_ASSERT_EQ_INT ( (int) s_raised_id, (int) t.id[1] );
            s_save_as_open = false;
            flow_idle ( t, 5 );
        }
        TEST_ASSERT ( bad->error_dialog.open && flow_modal_is ( "Save failed" ), "chybový modál okna, které selhalo" );
        TEST_ASSERT ( strstr ( bad->error_dialog.reason_text, rescue ) != NULL, "modál má cestu obnovovací kopie" );
        TEST_ASSERT ( strncmp ( bad->error_dialog.reason_text, "Save failed", 11 ) != 0, "důvod neopakuje titulek" );
        TEST_ASSERT_EQ_STR ( bad->error_dialog.file, t.path[0] );
        TEST_ASSERT_EQ_INT ( (int) s_raised_id, (int) t.id[0] );
        TEST_ASSERT ( !flow_win ( t, 1 )->error_dialog.open, "druhé okno chybu nemá" );
        TEST_ASSERT ( flow_untouched ( t, 1 ), "soubor druhého okna beze změny" );
        /* Enter chybu zavře, stará chyba se nevrací do dalšího seznamu */
        flow_key ( t, ImGuiKey_Enter );
        TEST_ASSERT ( !bad->error_dialog.open && !mzdisk_dlg_modal_busy (), "chyba zavřená" );
        TEST_ASSERT_EQ_STR ( bad->last_save_error, "" );
    }
    return 0;
}


/** @brief Chyby dvou oken najednou: po Cancel třetího se ukážou postupně, každá ve svém přeneseném okně. */
static int test_flow_errors_of_two_windows ( void )
{
    st_FLOW t;
    TEST_ASSERT ( flow_open ( t, 3, 4u ), "fixture" );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE, -1 );
    flow_exit_save_all ( t );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    s_raise_count = 0;
    flow_key ( t, ImGuiKey_Enter );
    for ( int i = 0; i < 2; i++ ) {
        flow_idle ( t, 10 );
        TEST_ASSERT ( flow_modal_is ( "Save failed" ), "chybový modál" );
        const ImGuiWindow *w = ImGui::GetTopMostPopupModal ();
        TEST_ASSERT ( w->Hidden == false && GImGui->NavWindow == w, "modál stojí a má fokus" );
        TEST_ASSERT_EQ_INT ( (int) s_raised_id, (int) t.id[i] );
        TEST_ASSERT ( flow_win ( t, i )->error_dialog.open, "chyba okna" );
        flow_key ( t, ImGuiKey_Enter );
        TEST_ASSERT ( !flow_win ( t, i )->error_dialog.open, "Enter zavřel jen jednu" );
        TEST_ASSERT_EQ_INT ( flow_win ( t, 1 )->error_dialog.open, i == 0 );
    }
    TEST_ASSERT_EQ_INT ( s_raise_count, 2 );
    TEST_ASSERT ( t.running && !mzdisk_dlg_modal_busy (), "nic dalšího" );
    return 0;
}


/** @brief Chyba zápisu po Overwrite uprostřed řady: další okno se zeptá a nakonec se vrátí seznam jen s chybným diskem. */
static int test_flow_error_in_the_middle ( void )
{
    st_FLOW t;
    TEST_ASSERT ( flow_open ( t, 3, 7u ), "fixture" );
    flow_exit_save_all ( t );
    flow_overwrite_key ( t, ImGuiKey_Space );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE, -1 );
    flow_overwrite_key ( t, ImGuiKey_Space );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_NONE, 0 );
    TEST_ASSERT ( flow_untouched ( t, 1 ) && flow_win ( t, 1 )->is_dirty, "druhé okno neuložené" );
    TEST_ASSERT ( mzdisk_session_save_ask_first ( &s_mgr ) == flow_win ( t, 2 ), "ptá se třetí okno" );
    TEST_ASSERT ( flow_focus_is_cancel (), "fokus na Cancel" );
    flow_overwrite_key ( t, ImGuiKey_Space );
    TEST_ASSERT ( t.running && t.flow.pending_exit, "ukončení čeká" );
    TEST_ASSERT ( flow_modal_is ( "Unsaved Changes" ), "vrátil se seznam" );
    TEST_ASSERT_EQ_INT ( (int) s_raised_id, (int) t.id[0] );
    TEST_ASSERT ( flow_win ( t, 1 )->last_save_error[0] != '\0', "seznam má chybu druhého okna" );
    TEST_ASSERT ( !flow_win ( t, 0 )->is_dirty && !flow_win ( t, 2 )->is_dirty, "ostatní uložená" );
    /* Cancel seznamu chybu zobrazil, dál ji už nehlásí */
    flow_key ( t, ImGuiKey_Escape );
    flow_idle ( t, 5 );
    TEST_ASSERT ( !flow_win ( t, 1 )->error_dialog.open && !mzdisk_dlg_modal_busy (), "bez dalšího hlášení" );
    return 0;
}


/** @brief Okno, které zmizí uprostřed svého dotazu, frontu nezastaví: zeptá se další okno a ukončení doběhne. */
static int test_flow_window_closed_while_asking ( void )
{
    st_FLOW t;
    TEST_ASSERT ( flow_open ( t, 3, 7u ), "fixture" );
    flow_exit_save_all ( t );
    flow_overwrite_key ( t, ImGuiKey_Space );
    TEST_ASSERT ( mzdisk_session_save_ask_first ( &s_mgr ) == flow_win ( t, 1 ), "ptá se druhé okno" );
    mzdisk_session_close_by_id ( &s_mgr, t.id[1] );
    flow_idle ( t, FLOW_GUARD_FRAMES );
    TEST_ASSERT_NULL ( flow_win ( t, 1 ) );
    TEST_ASSERT ( flow_untouched ( t, 1 ), "soubor zavřeného okna beze změny" );
    TEST_ASSERT ( flow_modal_is ( "File changed on disk" ) && flow_focus_is_cancel (), "dotaz třetího okna" );
    TEST_ASSERT ( t.running && flow_untouched ( t, 2 ), "nic se nepřepsalo" );
    flow_overwrite_key ( t, ImGuiKey_Enter );
    TEST_ASSERT ( !flow_untouched ( t, 2 ) && !t.running, "ukončení doběhlo" );
    return 0;
}


/**
 * @brief Save As v dotazu okna, po kterém se v témže snímku kreslí okno s chybou uložení (I2).
 *
 * Přenesení okna s chybou ještě v tomto snímku by fokusem zavřelo právě otevřený dialog Save As.
 */
static int test_flow_save_as_before_error_window ( void )
{
    st_FLOW t;
    TEST_ASSERT ( flow_open ( t, 2, 1u ), "fixture" );
    generic_driver_test_save_fault ( GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE, 1 );
    flow_exit_save_all ( t );
    TEST_ASSERT ( mzdisk_session_save_ask_first ( &s_mgr ) == flow_win ( t, 0 ), "ptá se první okno" );
    TEST_ASSERT_NOT_NULL ( mzdisk_session_rescue_path ( flow_win ( t, 1 ) ) );
    snprintf ( t.rescue[0], sizeof ( t.rescue[0] ), "%s", mzdisk_session_rescue_path ( flow_win ( t, 1 ) ) );
    s_raise_count = 0;
    flow_key ( t, ImGuiKey_RightArrow );
    flow_key ( t, ImGuiKey_Enter );
    flow_idle ( t, 5 );
    TEST_ASSERT_EQ_INT ( (int) s_save_as_id, (int) t.id[0] );
    TEST_ASSERT ( flow_modal_is ( "Save Disk As" ), "dialog Save As je otevřený" );
    TEST_ASSERT_EQ_INT ( s_raise_count, 0 );
    s_save_as_open = false;
    flow_idle ( t, 5 );
    TEST_ASSERT_EQ_INT ( s_raise_count, 1 );
    TEST_ASSERT_EQ_INT ( (int) s_raised_id, (int) t.id[1] );
    TEST_ASSERT ( flow_win ( t, 1 )->error_dialog.open && flow_modal_is ( "Save failed" ), "chybový modál druhého okna" );
    return 0;
}


/**
 * @brief Zavření dvou oken s neuloženými změnami: klávesa v modálu prvního nerozhodne modál druhého.
 *
 * Varianta 0: Don't Save; varianta 1: Save, dotaz na změněný soubor a Overwrite,
 * po kterém se první okno zavře.
 */
static int test_flow_close_two_windows ( void )
{
    for ( int variant = 0; variant < 2; variant++ ) {
        st_FLOW t;
        TEST_ASSERT ( flow_open ( t, 3, 7u ), "fixture" );
        mzdisk_session_request_pending_close ( flow_win ( t, 1 ) );
        mzdisk_session_request_pending_close ( flow_win ( t, 2 ) );
        flow_idle ( t, 5 );
        TEST_ASSERT ( flow_modal_is ( "Unsaved Changes" ), "modál prvního okna" );
        if ( variant == 0 ) {
            flow_key ( t, ImGuiKey_LeftArrow );
            flow_key ( t, ImGuiKey_Space );
        } else {
            flow_key ( t, ImGuiKey_Enter );
            flow_idle ( t, FLOW_GUARD_FRAMES );
            /* modál druhého okna a dotaz prvního: pořadí určuje fronta, žádný nesmí nic přepsat sám */
            TEST_ASSERT ( flow_untouched ( t, 1 ) && flow_untouched ( t, 2 ), "nic se nepřepsalo" );
            TEST_ASSERT_EQ_INT ( flow_asking (), 1 );
            if ( flow_modal_is ( "Unsaved Changes" ) ) {
                /* Cancel zavření druhého okna uvolní dotaz prvního */
                flow_key ( t, ImGuiKey_Escape );
                flow_idle ( t, FLOW_GUARD_FRAMES );
            }
            TEST_ASSERT ( flow_modal_is ( "File changed on disk" ), "dotaz prvního okna" );
            flow_overwrite_key ( t, ImGuiKey_Space );
        }
        flow_idle ( t, 5 );
        TEST_ASSERT_NULL ( flow_win ( t, 1 ) );
        TEST_ASSERT_NOT_NULL ( flow_win ( t, 2 ) );
        TEST_ASSERT ( flow_win ( t, 2 )->is_dirty && flow_untouched ( t, 2 ), "druhé okno se nerozhodlo samo" );
        TEST_ASSERT_EQ_INT ( flow_untouched ( t, 1 ), variant == 0 );
    }
    return 0;
}


int main ( void )
{
    memory_driver_init ();
    RUN_TEST ( test_flow_exit_space_answers_one_window );
    RUN_TEST ( test_flow_exit_enter_answers_one_window );
    RUN_TEST ( test_flow_double_click_save_all );
    RUN_TEST ( test_flow_double_click_with_stall );
    RUN_TEST ( test_flow_cancel_in_the_middle );
    RUN_TEST ( test_flow_error_survives_cancel );
    RUN_TEST ( test_flow_errors_of_two_windows );
    RUN_TEST ( test_flow_save_as_before_error_window );
    RUN_TEST ( test_flow_error_in_the_middle );
    RUN_TEST ( test_flow_window_closed_while_asking );
    RUN_TEST ( test_flow_close_two_windows );
    TEST_SUMMARY ();
}
