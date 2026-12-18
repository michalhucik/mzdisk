/**
 * @file test_panel_qd_maint_imgui.cpp
 * @brief Headless testy render vrstvy Maintenance Quick Disku (panel_qd_maint_render()).
 *
 * Ověřuje, co model sám nepokryje: modál Recover s dlouhými seznamy je
 * i s patičkou uvnitř okna 853x533 (en, cs, de) a v en uvnitř okna 640x480,
 * přepínač formátu v něm nepřekrývá tlačítka pořadí v žádném jazyce,
 * bez nalezených souborů má Close (Enter i Esc ho zavřou, i když jsou v něm přeskočené bloky)
 * a tlačítka všech karet včetně řádků karty Expert končí v jedné svislici.
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_panel_qd_imgui.cpp); dokumenty jsou v paměti (gui/fx_qd.h).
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
#include "mzdisk/libs/uikit/ui_tokens.h"
#include "mzdisk/libs/uikit/ui_widgets.h"

extern "C" {
#include "panels/panel_qd_maint.h"
#include "config.h"
#include "dialogs.h"
#include "disk_session.h"
#include "libs/generic_driver/memory_driver.h"
#include "gui/fx_qd.h"
}

#include "dialogs_imgui.h"
#include "panels/panel_qd_maint_imgui.h"
#include "test_lang.h"

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/**
 * @brief Náhrada buňky jména z panel_fsmz_imgui.cpp (text jmen testy nekontrolují).
 * @param mz_name Jméno v Sharp MZ ASCII.
 * @param charset Nepoužito.
 */
extern "C" void panel_fsmz_name_cell_raw ( const char *mz_name, int charset )
{
    (void) charset;
    ImGui::TextUnformatted ( mz_name );
}


/** @brief Dokument testu. */
static st_MZDSK_QD_DOC s_doc;

/** @brief Model panelu. */
static st_PANEL_QD_MAINT_DATA s_d;

/** @brief Session předaná renderu (jen cesta, id a výběr bloku v panelu Track). */
static st_MZDISK_SESSION s_session;

/** @brief Správce session bez otevřených oken. */
static st_MZDISK_SESSION_MANAGER s_mgr;

/** @brief Konfigurace předaná renderu (výchozí hodnoty, testy ji neukládají). */
static st_MZDISK_CONFIG s_cfg;

/** @brief Chybový modál session předaný renderu. */
static st_MZDISK_ERROR_DIALOG s_err;


/** @brief Poloha myši v dalších snímcích (mimo prvky, pokud ji test nezmění). */
static ImVec2 s_mouse ( 1.0f, 1.0f );


/** @brief Některý snímek od vynulování chtěl otevřít Hexdump (Show in Hexdump). */
static bool s_hex_offset_seen = false;


/**
 * @brief Headless kontext ImGui dané velikosti a vynulovaný model; úklid i při selhání assertu.
 */
struct st_TEST_CTX {
    ImGuiContext *ctx;  /**< Kontext ImGui. */

    st_TEST_CTX ( float w, float h ) : ctx ( ImGui::CreateContext () )
    {
        ImGuiIO &io = ImGui::GetIO ();
        io.DisplaySize = ImVec2 ( w, h );
        io.IniFilename = NULL;
        io.ConfigMacOSXBehaviors = false;    /* na macOS by ImGui prohodila Ctrl a Cmd */
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        (void) ui_fonts_load ( io.Fonts, MZDISK_TEST_UI_RES_DIR );
        ui_scale_set_monitor ( 1.0f );
        ui_scale_set_user_percent ( 100 );
        ui_scale_apply_to_imgui ();
        unsigned char *pixels = NULL;
        int tw = 0, th = 0;
        io.Fonts->GetTexDataAsRGBA32 ( &pixels, &tw, &th );

        memset ( &s_err, 0, sizeof ( s_err ) );
        memset ( &s_doc, 0, sizeof ( s_doc ) );
        memset ( &s_d, 0, sizeof ( s_d ) );
        memset ( &s_session, 0, sizeof ( s_session ) );
        panel_qd_track_reset ( &s_session.qd_track );
        s_session.id = 1;
        mzdisk_config_init ( &s_cfg );
    }

    ~st_TEST_CTX ()
    {
        panel_qd_maint_reset ( &s_d );
        mzdsk_qd_doc_free ( &s_doc );
        ImGui::DestroyContext ( ctx );
    }

    st_TEST_CTX ( const st_TEST_CTX & ) = delete;
    st_TEST_CTX &operator= ( const st_TEST_CTX & ) = delete;
};


/**
 * @brief Jeden snímek panelu přes celé okno s případným stiskem klávesy, myš je na s_mouse.
 * @param key Klávesa stisknutá v tomto snímku (ImGuiKey_None = žádná).
 */
static void maint_frame ( ImGuiKey key )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    io.AddMousePosEvent ( s_mouse.x, s_mouse.y );
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, true );
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 0.0f, 0.0f ) );
    ImGui::SetNextWindowSize ( io.DisplaySize );
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDecoration );
    const st_PANEL_QD_MAINT_FRAME fr = panel_qd_maint_render ( &s_d, &s_doc, &s_mgr, &s_session, &s_cfg, false, &s_err );
    if ( fr.hex_offset != UINT32_MAX ) s_hex_offset_seen = true;
    ImGui::End ();
    ImGui::Render ();
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, false );
}


/** @brief Několik snímků bez vstupu (otevření modálu, ustálení velikosti, uvolnění kláves). */
static void settle ( void )
{
    for ( int i = 0; i < 6; i++ ) maint_frame ( ImGuiKey_None );
}


/**
 * @brief Najde zobrazený modál podle části jména.
 * @param part Část jména okna.
 * @return Okno, nebo NULL.
 */
static ImGuiWindow *find_modal ( const char *part )
{
    for ( ImGuiWindow *w : GImGui->Windows ) {
        if ( w->Active && ( w->Flags & ImGuiWindowFlags_Modal ) && strstr ( w->Name, part ) ) return w;
    }
    return NULL;
}


/**
 * @brief Vytvoří QDF s 20 soubory, u tří z nich s poškozenou délkou těla (dlouhé oba seznamy Recover).
 * @return true při úspěchu.
 */
static bool make_damaged ( void )
{
    if ( !fx_qd_make_doc ( &s_doc, true, 20 ) ) return false;
    uint32_t at[3];
    for ( int k = 0; k < 3; k++ ) at[k] = s_doc.dir.layout.blocks[4 + 6 * k].marker_offset;
    for ( int k = 0; k < 3; k++ ) qd_image_track ( &s_doc.img, NULL )[at[k] + 3] ^= 0x7F;
    return mzdsk_qd_doc_refresh ( &s_doc ) == MZDSK_QD_OK;
}


/**
 * @brief Otevře Recover v okně dané velikosti a ověří, že je modál celý uvnitř a nic se neposouvá.
 * @param w    Šířka okna aplikace.
 * @param h    Výška okna aplikace.
 * @param what Popis případu pro hlášku.
 * @return 0 = v pořádku, 1 = selhání (assert).
 */
static int check_recover_inside ( float w, float h, const char *what )
{
    st_TEST_CTX t ( w, h );
    TEST_ASSERT ( make_damaged (), "damaged image" );
    settle ();
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &s_d, &s_doc ), MZDSK_QD_OK );
    TEST_ASSERT ( s_d.recover.n > 8 && s_d.recover.rec.n_skip > 3, "both lists are long" );
    settle ();
    const ImGuiWindow *modal = find_modal ( "qd_recover" );
    TEST_ASSERT_NOT_NULL ( modal );
    const ImRect r = modal->Rect ();
    if ( r.Max.x > w || r.Max.y > h || r.Min.x < 0.0f || r.Min.y < 0.0f ) {
        fprintf ( stderr, "    %s: %.0f,%.0f - %.0f,%.0f\n", what, r.Min.x, r.Min.y, r.Max.x, r.Max.y );
    }
    TEST_ASSERT ( r.Min.x >= 0.0f && r.Min.y >= 0.0f && r.Max.x <= w && r.Max.y <= h, "modal inside the window" );
    TEST_ASSERT ( modal->ScrollMax.x <= 0.0f && modal->ScrollMax.y <= 0.0f, "footer visible without scrolling" );
    return 0;
}


/** @brief Recover s dlouhými seznamy: patička uvnitř okna 853 x 533 v en, cs a de, v en i uvnitř 640 x 480 (N03). */
static int test_qd_recover_fits_window ( void )
{
    st_TEST_LANG_GUARD guard;
    static const char *langs[] = { "en", "cs", "de" };
    for ( unsigned k = 0; k < sizeof ( langs ) / sizeof ( langs[0] ); k++ ) {
        if ( !test_use_lang ( langs[k] ) ) {
            printf ( "(%s .mo missing, skipped) ", langs[k] );
            continue;
        }
        TEST_ASSERT_EQ_INT ( check_recover_inside ( 853.0f, 533.0f, langs[k] ), 0 );
    }
    TEST_ASSERT ( test_use_lang ( "en" ), "en" );
    TEST_ASSERT_EQ_INT ( check_recover_inside ( 640.0f, 480.0f, "640 x 480" ), 0 );
    return 0;
}


/**
 * @brief Najde myší plochy, na kterých dva prvky modálu reagují (krok 6 px).
 * @param r    Obdélník modálu.
 * @param ids  ID obou prvků.
 * @param area Výstup: plochy; převrácený obdélník (Min > Max), když prvek nikde nereaguje.
 */
static void hover_areas ( const ImRect &r, const ImGuiID ids[2], ImRect area[2] )
{
    for ( int i = 0; i < 2; i++ ) area[i] = ImRect ( FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX );
    for ( float y = r.Min.y + 2.0f; y < r.Max.y; y += 6.0f ) {
        for ( float x = r.Min.x + 2.0f; x < r.Max.x; x += 6.0f ) {
            s_mouse = ImVec2 ( x, y );
            maint_frame ( ImGuiKey_None );
            for ( int i = 0; i < 2; i++ ) {
                if ( GImGui->HoveredId == ids[i] ) area[i].Add ( s_mouse );
            }
        }
    }
    s_mouse = ImVec2 ( 1.0f, 1.0f );
}


/** @brief Recover s krátkými jmény (úzký modál): přepínač formátu nepřekrývá Move down, ať se vejde vedle něj, nebo ne. */
static int test_qd_recover_format_clear_of_buttons ( void )
{
    st_TEST_LANG_GUARD guard;
    static const char *langs[] = { "en", "cs", "de", "es", "fr", "it", "ja", "nl", "pl", "sk", "uk" };
    for ( unsigned k = 0; k < sizeof ( langs ) / sizeof ( langs[0] ); k++ ) {
        if ( !test_use_lang ( langs[k] ) ) {
            printf ( "(%s .mo missing, skipped) ", langs[k] );
            continue;
        }
        st_TEST_CTX t ( 1280.0f, 800.0f );
        TEST_ASSERT ( fx_qd_make_doc ( &s_doc, true, 4 ), "clean image" );
        settle ();
        TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &s_d, &s_doc ), MZDSK_QD_OK );
        settle ();
        ImGuiWindow *modal = find_modal ( "qd_recover" );
        TEST_ASSERT_NOT_NULL ( modal );
        const ImRect r = modal->Rect ();
        /* prvky formuláře mají ID pod ID formuláře (ui_form_begin()) */
        const ImGuiID form = modal->GetID ( "qd_recover" );
        const ImGuiID ids[2] = { ImHashStr ( _L ( "Move down##qd_order" ), 0, form ),
                                 ImHashStr ( "##qd_recover_format", 0, form ) };
        ImRect area[2];
        hover_areas ( r, ids, area );
        const ImRect &down = area[0], &fmt = area[1];
        TEST_ASSERT ( down.Min.x <= down.Max.x, "Move down found" );
        TEST_ASSERT ( fmt.Min.x <= fmt.Max.x, "format switch found" );
        if ( !( fmt.Min.y > down.Max.y || fmt.Min.x > down.Max.x ) ) {
            fprintf ( stderr, "    %s: format %.0f,%.0f, Move down to %.0f,%.0f\n", langs[k], fmt.Min.x, fmt.Min.y,
                      down.Max.x, down.Max.y );
        }
        TEST_ASSERT ( fmt.Min.y > down.Max.y || fmt.Min.x > down.Max.x, "format switch clear of Move down" );
        TEST_ASSERT ( r.Max.y <= 800.0f && modal->ScrollMax.y <= 0.0f, "footer visible" );
    }
    return 0;
}


/** @brief Recover bez souborů (Blank): jediné tlačítko Close, Enter i Esc modál zavřou a nic se nepřipraví k uložení (P13). */
static int test_qd_recover_empty_closes ( void )
{
    static const ImGuiKey keys[] = { ImGuiKey_Enter, ImGuiKey_Escape };
    for ( unsigned k = 0; k < 2; k++ ) {
        st_TEST_CTX t ( 1280.0f, 800.0f );
        TEST_ASSERT_EQ_INT ( mzdsk_qd_create ( &s_doc, QD_FORMAT_QDF, true ), MZDSK_QD_OK );
        settle ();
        TEST_ASSERT ( s_d.blank, "no blocks" );
        TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &s_d, &s_doc ), MZDSK_QD_OK );
        TEST_ASSERT_EQ_INT ( s_d.recover.n, 0 );
        settle ();
        const ImGuiWindow *modal = find_modal ( "qd_recover" );
        TEST_ASSERT_NOT_NULL ( modal );
        TEST_ASSERT ( modal->Size.x < 400.0f && modal->Size.y < 200.0f, "only the sentence and the button" );
        maint_frame ( keys[k] );
        settle ();
        TEST_ASSERT ( !s_d.copy_open[PANEL_QD_MAINT_COPY_RECOVER] && !find_modal ( "qd_recover" ), "closed" );
        TEST_ASSERT ( !s_d.copy_ready && !s_err.open, "nothing to save, no error" );
    }
    return 0;
}


/**
 * @brief Recover bez souborů, ale s přeskočeným blokem a viditelným kurzorem navigace: Enter zavře modál, nespustí Show in Hexdump.
 */
static int test_qd_recover_skipped_enter_closes ( void )
{
    st_TEST_CTX t ( 1280.0f, 800.0f );
    TEST_ASSERT ( fx_qd_make_doc ( &s_doc, true, 1 ), "doc" );
    /* poškozená délka hlavičky jediného souboru */
    qd_image_track ( &s_doc.img, NULL )[s_doc.dir.layout.blocks[1].marker_offset + 3] ^= 0x7F;
    TEST_ASSERT_EQ_INT ( mzdsk_qd_doc_refresh ( &s_doc ), MZDSK_QD_OK );
    settle ();
    TEST_ASSERT_EQ_INT ( panel_qd_maint_recover_open ( &s_d, &s_doc ), MZDSK_QD_OK );
    TEST_ASSERT_EQ_INT ( s_d.recover.n, 0 );
    TEST_ASSERT ( s_d.recover.rec.n_skip > 0, "a skipped block" );
    ImGui::SetNavCursorVisible ( true );
    settle ();
    TEST_ASSERT_NOT_NULL ( find_modal ( "qd_recover" ) );
    s_hex_offset_seen = false;
    maint_frame ( ImGuiKey_Enter );
    settle ();
    TEST_ASSERT ( !s_d.copy_open[PANEL_QD_MAINT_COPY_RECOVER] && !find_modal ( "qd_recover" ), "closed" );
    TEST_ASSERT ( !s_hex_offset_seen, "Enter does not open the Hexdump" );
    return 0;
}


/** @brief Pravé hrany tlačítek všech karet i řádků Fix CRC a Set count leží v jedné svislici (P14). */
static int test_qd_maint_buttons_aligned ( void )
{
    st_TEST_CTX t ( 1280.0f, 1200.0f );
    TEST_ASSERT ( fx_qd_make_doc ( &s_doc, true, 2 ), "doc" );
    settle ();
    /* tlačítko karty: pravá hrana obsahu; ukazatel těsně uvnitř hrany je nad tlačítkem, 1 px za ní ne */
    ImGuiWindow *expert = NULL;
    for ( ImGuiWindow *w : GImGui->Windows ) {
        if ( w->Active && strstr ( w->Name, "qd_maint_expert" ) ) expert = w;
    }
    TEST_ASSERT_NOT_NULL ( expert );
    const float right = expert->ContentRegionRect.Max.x;
    int buttons = 0;
    for ( ImGuiWindow *w : GImGui->Windows ) {
        if ( !w->Active || w->ParentWindow != expert->ParentWindow ) continue;
        TEST_ASSERT ( w->ContentRegionRect.Max.x == right, "same right edge of all cards" );
        ImGuiID last = 0;
        for ( float y = w->Pos.y + 1.0f; y < w->Pos.y + w->Size.y; y += 8.0f ) {
            ImGuiIO &io = ImGui::GetIO ();
            io.AddMousePosEvent ( right - 2.0f, y );
            ImGui::NewFrame ();
            ImGui::SetNextWindowPos ( ImVec2 ( 0.0f, 0.0f ) );
            ImGui::SetNextWindowSize ( io.DisplaySize );
            ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoDecoration );
            (void) panel_qd_maint_render ( &s_d, &s_doc, &s_mgr, &s_session, &s_cfg, false, &s_err );
            ImGui::End ();
            ImGui::Render ();
            const ImGuiID id = GImGui->HoveredId;
            if ( id && id != last ) buttons++;
            last = id;
        }
    }
    /* Check, Convert, Compact, Recover, Format a Set count (Fix CRC je bez vybraného bloku zakázané) */
    TEST_ASSERT_EQ_INT ( buttons, 6 );
    return 0;
}


int main ( void )
{
    memory_driver_init ();
    TEST_INIT ();
    RUN_TEST ( test_qd_recover_fits_window );
    RUN_TEST ( test_qd_recover_format_clear_of_buttons );
    RUN_TEST ( test_qd_recover_empty_closes );
    RUN_TEST ( test_qd_recover_skipped_enter_closes );
    RUN_TEST ( test_qd_maint_buttons_aligned );
    TEST_SUMMARY ();
}
