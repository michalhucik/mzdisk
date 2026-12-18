/**
 * @file test_panel_boot_imgui.cpp
 * @brief Headless testy render vrstvy Boot Sector (panel_boot_render()): karty, sloupec hodnot, lišta, F2 a Delete.
 *
 * Ověřuje přítomnost a nepřítomnost pojmenovaných dětských oken (ruling
 * N15): plocha `##boot_scroll` a karty `##boot_card_iplpro`,
 * `##boot_card_dinfo` (jen FS FSMZ), `##boot_card_systracks` (jen CP/M)
 * a `##boot_card_bottom`; prázdný stav bez lišty pro disk bez boot stopy;
 * společný sloupec hodnot všech karet; zakázanou kartu BOTTOM BOOTSTRAP
 * s platnou IPLPRO a aktivní bez ní (K20); karty pod sebou v úzké ploše;
 * zkracování lišty; F2 otevře Rename, Delete nic (K22), v modálu klávesy
 * panel ignoruje; dvě operace po sobě a operace s chybou hlásí op_done
 * a ok ve svém snímku (Review Focus 4); okno 640 px ve všech 11 jazycích
 * bez vodorovného posuvníku s popisky karet nejvýš na dva řádky (D6;
 * překlady z locale/ po `make gui`, chybějící .mo = poznámka a přeskočení);
 * po přepnutí panelu se zavře jen souborový dialog panelu dané session
 * (mzdisk_file_dialogs_close_panel(), M7 D6).
 *
 * Testy běží bez okna a bez rendereru (kontext ImGui v paměti, vzor
 * test_panel_info_imgui.cpp). Model se plní ze skutečného disku v paměti
 * (gui/fx_disk.h), disk zůstává otevřený po celý test (render ho předává
 * operacím). Každý snímek kreslí okno "panel" na (100, 100).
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
#include "mzdisk/libs/uikit/ui_tokens.h"

extern "C" {
#include "panels/panel_boot.h"
#include "config.h"
#include "dialogs.h"
#include "gui/fx_disk.h"
}

#include "dialogs_imgui.h"
#include "panels/panel_boot_imgui.h"
#include "file_dialogs_imgui.h"
#include "libs/igfd/ImGuiFileDialog.h"

/* přepínač jazyka (test_use_lang(), st_TEST_LANG_GUARD) a kontrola MZDISK_TEST_LOCALE_DIR */
#include "gui/test_lang.h"

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif


/** @brief Šířka plochy panelu při okně 1280 x 800 (dva sloupce karet). */
#define TEST_PANEL_W 1047.0f

/** @brief Výška plochy panelu při okně 1280 x 800. */
#define TEST_PANEL_H 682.0f

/** @brief Šířka úzké plochy (pod PANEL_BOOT_NARROW_W, karty pod sebou). */
#define TEST_NARROW_W 700.0f

/** @brief Šířka plochy, ve které se lišta zkrátí (Set a Rename jen ikony). */
#define TEST_TOOLBAR_W 300.0f

/** @brief Šířka plochy, ve které se lišta nevejde ani po všech krocích a zalomí se (ruling úzké lišty D5). */
#define TEST_WRAP_W 170.0f

/** @brief Šířka plochy panelu při okně 640 px (1280 - 1047 = 233 px navigace a okrajů; T5 F1). */
#define TEST_W640 407.0f

/** @brief Nízká plocha panelu: karty se nevejdou na výšku, plocha má svislý posuvník (jako okno 640 x 700; T5 F1). */
#define TEST_H_SHORT 400.0f

/** @brief Výška okna panelu pro boot_frame() (výchozí TEST_PANEL_H; test T5 F1 ji mění). */
static float s_panel_h = TEST_PANEL_H;

/** @brief Počet snímků, po kterých je rozvržení ustálené (AutoResizeY dětí). */
#define TEST_SETTLE_FRAMES 3

/** @brief Poloha myši mimo panel (nic pod ní). */
static const ImVec2 TEST_MOUSE_AWAY ( 5.0f, 5.0f );


/**
 * @brief Náhrada buňky jména FSMZ z panel_fsmz_imgui.cpp (panel_map_imgui.cpp na ni odkazuje, Boot ji nevolá).
 * @param mz_name Nepoužito.
 * @param charset Nepoužito.
 */
extern "C" void panel_fsmz_name_cell_raw ( const char *mz_name, int charset )
{
    (void) mz_name;
    (void) charset;
}


/**
 * @brief Náhrada převodu jména FSMZ z panel_fsmz.c (panel_map_imgui.cpp na něj odkazuje, Boot ho nevolá).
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


/** @brief Disk testu (otevřený po dobu kontextu). */
static st_FX s_fx;

/** @brief Model Boot Sector kreslený testy. */
static st_PANEL_BOOT_DATA s_boot;

/** @brief Konfigurace předaná renderu (výchozí hodnoty, testy ji neukládají). */
static st_MZDISK_CONFIG s_cfg;

/** @brief Chybový modál session předaný renderu. */
static st_MZDISK_ERROR_DIALOG s_err;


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
 * @brief Headless kontext ImGui a otevřený disk testu s úklidem i při selhání assertu.
 *
 * @invariant ctx == NULL právě po destroy(); disk se zavře v destruktoru.
 */
struct st_TEST_CTX {
    ImGuiContext *ctx; /**< Kontext z ctx_create(); NULL = už zrušený. */
    bool disk_ok;      /**< Disk se otevřel a model se naplnil. */

    /**
     * @brief Vytvoří kontext, otevře disk daného druhu a naplní model.
     * @param kind Druh disku.
     */
    explicit st_TEST_CTX ( en_FX_KIND kind ) : ctx ( ctx_create () ), disk_ok ( false )
    {
        memset ( &s_err, 0, sizeof ( s_err ) );
        memset ( &s_fx, 0, sizeof ( s_fx ) );
        memset ( &s_boot, 0, sizeof ( s_boot ) );
        mzdisk_config_init ( &s_cfg );
        disk_ok = ( fx_open ( &s_fx, kind ) == 0 );
        if ( disk_ok ) panel_boot_load ( &s_boot, &s_fx.disc, &s_fx.detect );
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
 * @brief Jeden snímek s oknem "panel" šířky @p w: nejdřív @p extra, pak panel Boot Sector.
 *
 * @param w     Šířka okna panelu.
 * @param key   Klávesa stisknutá v tomto snímku (ImGuiKey_None = žádná).
 * @param first true = okno panelu dostane fokus.
 * @param extra Tělo kreslené v okně před panelem (modál).
 * @return Výsledek panel_boot_render().
 */
template <typename F> static st_PANEL_BOOT_FRAME boot_frame ( float w, ImGuiKey key, bool first, F extra )
{
    ImGuiIO &io = ImGui::GetIO ();
    io.DeltaTime = 1.0f / 60.0f;
    io.AddMousePosEvent ( TEST_MOUSE_AWAY.x, TEST_MOUSE_AWAY.y );
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, true );
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 100.0f, 100.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( w, s_panel_h ) );
    if ( first ) ImGui::SetNextWindowFocus ();
    ImGui::Begin ( "panel", NULL, ImGuiWindowFlags_NoSavedSettings );
    extra ();
    const st_PANEL_BOOT_FRAME fr = panel_boot_render ( &s_boot, &s_fx.disc, &s_fx.detect, &s_cfg, 1, false, &s_err, NULL );
    ImGui::End ();
    ImGui::Render ();
    if ( key != ImGuiKey_None ) io.AddKeyEvent ( key, false );
    return fr;
}


/**
 * @brief Snímek bez dalšího obsahu okna.
 * @param w     Šířka okna panelu.
 * @param key   Klávesa snímku.
 * @param first Fokus okna panelu.
 * @return Výsledek panel_boot_render().
 */
static st_PANEL_BOOT_FRAME boot_frame ( float w, ImGuiKey key, bool first )
{
    return boot_frame ( w, key, first, [] () {} );
}


/**
 * @brief Ustálí rozvržení (TEST_SETTLE_FRAMES snímků, v prvním fokus panelu).
 * @param w Šířka okna panelu.
 */
static void settle ( float w )
{
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) (void) boot_frame ( w, ImGuiKey_None, i == 0 );
}


/**
 * @brief Najde dětské okno kreslené v posledním snímku, jehož jméno obsahuje @p part.
 * @param part Část jména (ID dítěte, např. "##boot_card_dinfo").
 * @return Okno, nebo NULL.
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
 * @brief Ověří lištu a karty po ustálení pro disk daného druhu.
 *
 * @param kind      Druh disku.
 * @param dinfo     Očekávaná karta DINFO.
 * @param systracks Očekávaná karta SYSTEM TRACKS.
 * @return 0 = OK, 1 = nesouhlasí.
 */
static int expect_cards ( en_FX_KIND kind, bool dinfo, bool systracks )
{
    st_TEST_CTX ctx ( kind );
    TEST_ASSERT ( ctx.disk_ok && s_boot.is_loaded, "disk opened, boot data loaded" );
    settle ( TEST_PANEL_W );
    const st_PANEL_BOOT_TEST_LAYOUT l = panel_boot_imgui_test_layout ();
    TEST_ASSERT ( l.toolbar, "toolbar drawn" );
    TEST_ASSERT ( find_child ( "##boot_scroll" ) != NULL, "scroll area" );
    TEST_ASSERT ( find_child ( "##boot_card_iplpro" ) != NULL, "IPLPRO card always" );
    TEST_ASSERT ( find_child ( "##boot_card_bottom" ) != NULL, "BOTTOM BOOTSTRAP card always" );
    TEST_ASSERT_EQ_INT ( find_child ( "##boot_card_dinfo" ) != NULL, dinfo );
    TEST_ASSERT_EQ_INT ( find_child ( "##boot_card_systracks" ) != NULL, systracks );
    ctx.destroy ();
    return 0;
}


/** @brief FSMZ: DINFO bez SYSTEM TRACKS; CP/M: SYSTEM TRACKS bez DINFO; MRS a Boot only: jen IPLPRO a BOTTOM. */
static int test_boot_render_states ( void )
{
    TEST_ASSERT_EQ_INT ( expect_cards ( FX_FSMZ, true, false ), 0 );
    TEST_ASSERT_EQ_INT ( expect_cards ( FX_CPM_SD, false, true ), 0 );
    TEST_ASSERT_EQ_INT ( expect_cards ( FX_MRS, false, false ), 0 );
    TEST_ASSERT_EQ_INT ( expect_cards ( FX_BOOT_ONLY, false, false ), 0 );
    return 0;
}


/** @brief Disk bez boot stopy: prázdný stav bez lišty a bez karet. */
static int test_boot_render_empty_state ( void )
{
    st_TEST_CTX ctx ( FX_NO_FS );
    TEST_ASSERT ( ctx.disk_ok, "disk opened" );
    TEST_ASSERT ( !s_boot.is_loaded, "no boot data" );
    settle ( TEST_PANEL_W );
    const st_PANEL_BOOT_TEST_LAYOUT l = panel_boot_imgui_test_layout ();
    TEST_ASSERT ( l.frame >= 0, "panel rendered" );
    TEST_ASSERT ( !l.toolbar, "no toolbar in the empty state" );
    TEST_ASSERT ( find_child ( "##boot_scroll" ) == NULL, "no scroll area" );
    TEST_ASSERT ( find_child ( "##boot_card_iplpro" ) == NULL, "no IPLPRO card" );
    TEST_ASSERT ( find_child ( "##boot_card_bottom" ) == NULL, "no BOTTOM card" );
    ctx.destroy ();
    return 0;
}


/** @brief Hodnoty IPLPRO, DINFO i BOTTOM BOOTSTRAP začínají na stejném x od levé hrany obsahu karty. */
static int test_boot_values_shared_column ( void )
{
    st_TEST_CTX ctx ( FX_FSMZ );
    TEST_ASSERT ( ctx.disk_ok, "disk opened" );
    /* platná hlavička: karta IPLPRO kreslí řádky hodnot */
    s_boot.has_iplpro = true;
    s_boot.iplpro_valid = true;
    s_boot.boot_type_msgid = "Normal";
    settle ( TEST_PANEL_W );
    const st_PANEL_BOOT_TEST_LAYOUT l = panel_boot_imgui_test_layout ();
    TEST_ASSERT ( l.value_dx[PANEL_BOOT_TEST_CARD_IPLPRO] > 0.0f, "IPLPRO rows drawn" );
    TEST_ASSERT ( fabsf ( l.value_dx[PANEL_BOOT_TEST_CARD_IPLPRO] - l.value_dx[PANEL_BOOT_TEST_CARD_DINFO] ) < 0.5f,
                  "IPLPRO and DINFO share the value column" );
    TEST_ASSERT ( fabsf ( l.value_dx[PANEL_BOOT_TEST_CARD_IPLPRO] - l.value_dx[PANEL_BOOT_TEST_CARD_BOTTOM] ) < 0.5f,
                  "IPLPRO and BOTTOM share the value column" );
    TEST_ASSERT ( l.value_dx[PANEL_BOOT_TEST_CARD_SYSTRACKS] < 0.0f, "no SYSTEM TRACKS on FSMZ" );
    ctx.destroy ();
    return 0;
}


/** @brief Karta BOTTOM BOOTSTRAP je zakázaná s platnou IPLPRO (K20) a aktivní bez ní (čerstvý FSMZ, Boot only). */
static int test_boot_bottom_card_disabled ( void )
{
    {
        st_TEST_CTX ctx ( FX_FSMZ );
        TEST_ASSERT ( ctx.disk_ok, "disk opened" );
        TEST_ASSERT ( !s_boot.iplpro_valid, "fresh FSMZ has no bootstrap" );
        settle ( TEST_PANEL_W );
        TEST_ASSERT ( !panel_boot_imgui_test_layout ().bottom_disabled, "enabled without a bootstrap" );
        TEST_ASSERT ( panel_boot_imgui_test_layout ().bottom_label_col == UI_COL_TEXT, "enabled checkbox label" );
        s_boot.iplpro_valid = true;
        settle ( TEST_PANEL_W );
        TEST_ASSERT ( panel_boot_imgui_test_layout ().bottom_disabled, "disabled with a valid IPLPRO" );
        /* K20: tokeny zakázaného stavu, ne jen průhlednost */
        TEST_ASSERT ( panel_boot_imgui_test_layout ().bottom_label_col == UI_COL_TEXT_DISABLED,
                      "disabled checkbox label in UI_COL_TEXT_DISABLED" );
        ctx.destroy ();
    }
    {
        st_TEST_CTX ctx ( FX_BOOT_ONLY );
        TEST_ASSERT ( ctx.disk_ok, "disk opened" );
        s_boot.iplpro_valid = false;
        settle ( TEST_PANEL_W );
        TEST_ASSERT ( !panel_boot_imgui_test_layout ().bottom_disabled, "Boot only: enabled" );
        ctx.destroy ();
    }
    return 0;
}


/** @brief Pod PANEL_BOOT_NARROW_W jsou karty pod sebou (BOTTOM pod levým sloupcem); široká plocha má dva sloupce. */
static int test_boot_narrow_stacked ( void )
{
    {
        st_TEST_CTX ctx ( FX_FSMZ );
        settle ( TEST_PANEL_W );
        ImGuiWindow *ipl = find_child ( "##boot_card_iplpro" );
        ImGuiWindow *bot = find_child ( "##boot_card_bottom" );
        TEST_ASSERT ( ipl && bot, "wide: cards present" );
        TEST_ASSERT ( !panel_boot_imgui_test_layout ().stacked, "wide: two columns" );
        TEST_ASSERT ( bot->Pos.x > ipl->Pos.x, "wide: BOTTOM in the right column" );
        TEST_ASSERT ( fabsf ( bot->Pos.y - ipl->Pos.y ) < 1.0f, "wide: columns start at the same y" );
        ctx.destroy ();
    }
    {
        st_TEST_CTX ctx ( FX_FSMZ );
        settle ( TEST_NARROW_W );
        ImGuiWindow *ipl = find_child ( "##boot_card_iplpro" );
        ImGuiWindow *din = find_child ( "##boot_card_dinfo" );
        ImGuiWindow *bot = find_child ( "##boot_card_bottom" );
        TEST_ASSERT ( ipl && din && bot, "narrow: cards present" );
        TEST_ASSERT ( panel_boot_imgui_test_layout ().stacked, "narrow: stacked" );
        TEST_ASSERT ( fabsf ( bot->Pos.x - ipl->Pos.x ) < 1.0f, "narrow: one column" );
        TEST_ASSERT ( bot->Pos.y > din->Pos.y, "narrow: BOTTOM below DINFO" );
        ctx.destroy ();
    }
    return 0;
}


/**
 * @brief Ověří, že plocha karet Boot Sector nemá vodorovný posuvník, karta BOTTOM BOOTSTRAP je celá vidět
 *        a combo kódování jména zabere zbytek řádku (nejvýš 220 px).
 *
 * @param w Šířka okna panelu.
 * @param h Výška okna panelu.
 * @return 0 = OK, 1 = selhání.
 */
static int expect_no_hscroll ( float w, float h )
{
    s_panel_h = h;
    settle ( w );
    s_panel_h = TEST_PANEL_H;
    ImGuiWindow *sc = find_child ( "##boot_scroll" );
    ImGuiWindow *bot = find_child ( "##boot_card_bottom" );
    TEST_ASSERT ( sc && bot, "scroll area and BOTTOM card" );
    char msg[160];
    snprintf ( msg, sizeof ( msg ), "w %.0f h %.0f: ScrollMaxX %.1f, BOTTOM right %.1f, area right %.1f", (double) w,
               (double) h, (double) sc->ScrollMax.x, (double) ( bot->Pos.x + bot->Size.x ),
               (double) sc->InnerRect.Max.x );
    TEST_ASSERT ( sc->ScrollMax.x <= 0.0f, msg );
    TEST_ASSERT ( !sc->ScrollbarX, msg );
    TEST_ASSERT ( bot->Pos.x + bot->Size.x <= sc->InnerRect.Max.x + 0.5f, msg );
    /* combo zabere celý zbytek řádku (nejvýš 220 px), ne méně */
    const st_PANEL_BOOT_TEST_LAYOUT l = panel_boot_imgui_test_layout ();
    snprintf ( msg, sizeof ( msg ), "combo %.1f, room %.1f", (double) l.combo_w, (double) l.combo_room );
    TEST_ASSERT ( l.combo_w > 0.0f, msg );
    TEST_ASSERT ( fabsf ( l.combo_w - 220.0f ) < 0.5f || fabsf ( l.combo_w - l.combo_room ) < 1.0f, msg );
    return 0;
}


/**
 * @brief T5 F1: v okně 640 px (plocha 407 px) nemá Boot Sector vodorovný posuvník, ani když se karty nevejdou
 *        na výšku (svislý posuvník, jako okno 640 x 700); zaškrtávátko karty BOTTOM BOOTSTRAP je celé vidět.
 */
static int test_boot_640_no_hscroll ( void )
{
    st_TEST_CTX ctx ( FX_FSMZ );
    TEST_ASSERT ( ctx.disk_ok && s_boot.is_loaded, "disk opened" );
    /* platná hlavička IPLPRO: karta má řádek s combem kódování jména */
    s_boot.has_iplpro = true;
    s_boot.iplpro_valid = true;
    if ( expect_no_hscroll ( TEST_W640, TEST_PANEL_H ) ) return 1;
    if ( expect_no_hscroll ( TEST_W640, TEST_H_SHORT ) ) return 1;
    TEST_ASSERT ( find_child ( "##boot_scroll" )->ScrollbarY, "short area: vertical scrollbar" );
    ctx.destroy ();
    return 0;
}


/**
 * @brief Karty Boot Sector v okně 640 px v jednom jazyce: bez vodorovného posuvníku a popisky nejvýš na @p max_lines řádků.
 *
 * @param kind      Druh disku (FSMZ: karta DINFO, CP/M: SYSTEM TRACKS).
 * @param lang      Kód jazyka (jen pro zprávu; jazyk nastavil volající).
 * @param max_lines Nejvíc řádků jednoho popisku.
 * @param lines     Výstup: nejvíc řádků popisku v snímku (s_test.label_lines_max).
 * @return 0 = OK, 1 = selhání.
 */
static int boot_640_in_lang ( en_FX_KIND kind, const char *lang, int max_lines, int *lines )
{
    st_TEST_CTX ctx ( kind );
    TEST_ASSERT ( ctx.disk_ok && s_boot.is_loaded, "disk opened" );
    /* platná hlavička IPLPRO: karta má všechny řádky včetně Name a Name encoding */
    s_boot.has_iplpro = true;
    s_boot.iplpro_valid = true;
    s_boot.boot_type_msgid = "Normal";
    /* zalomené popisky prodlouží karty pod výšku plochy: svislý posuvník se ukáže o snímek později a ScrollMax.x
       ImGui počítá z obsahu předchozího snímku, takže rozvržení se ustálí až po TEST_SETTLE_FRAMES + 1
       snímcích (es: v třetím snímku ještě ScrollMax.x 12 px = šířka svislého posuvníku) */
    settle ( TEST_W640 );
    if ( expect_no_hscroll ( TEST_W640, TEST_PANEL_H ) ) {
        printf ( "\n    language %s, disk kind %d", lang, (int) kind );
        return 1;
    }
    const st_PANEL_BOOT_TEST_LAYOUT l = panel_boot_imgui_test_layout ();
    char msg[160];
    snprintf ( msg, sizeof ( msg ), "%s (disk kind %d): label lines %d, at most %d", lang, (int) kind,
               l.label_lines_max, max_lines );
    TEST_ASSERT ( l.stacked, "640 px: cards stacked" );
    TEST_ASSERT ( l.label_lines_max >= 1 && l.label_lines_max <= max_lines, msg );
    /* společný sloupec hodnot všech kreslených karet platí i se zalomenými popisky */
    float ref = -1.0f;
    for ( int k = 0; k < PANEL_BOOT_TEST_CARD_COUNT; k++ ) {
        if ( l.value_dx[k] < 0.0f ) continue;
        if ( ref < 0.0f ) ref = l.value_dx[k];
        snprintf ( msg, sizeof ( msg ), "%s: card %d value column %.1f, first %.1f", lang, k, (double) l.value_dx[k],
                   (double) ref );
        TEST_ASSERT ( fabsf ( l.value_dx[k] - ref ) < 0.5f, msg );
    }
    *lines = l.label_lines_max;
    ctx.destroy ();
    return 0;
}


/**
 * @brief Rozhodnutí D6 "Boot Sector v okně 640 px": ve všech 11 jazycích GUI bez vodorovného posuvníku, popisky
 *        karet zalomené nejvýš na dva řádky, v en bez zalomení; sloupec hodnot společný všem kartám.
 *
 * Disky FSMZ (karta DINFO) i CP/M SD (SYSTEM TRACKS). Překlady bere z locale/
 * (`make gui`); jazyk bez .mo se přeskočí s poznámkou na výstupu (CI bez GUI).
 * Strážce st_TEST_LANG_GUARD vrátí "en" i po selhání (pre-flight D6 M6).
 */
static int test_boot_640_no_hscroll_all_langs ( void )
{
    static const char *langs[] = { "cs", "de", "es", "fr", "it", "ja", "nl", "pl", "sk", "uk" };
    static const en_FX_KIND kinds[] = { FX_FSMZ, FX_CPM_SD };
    st_TEST_LANG_GUARD guard;
    for ( unsigned i = 0; i < sizeof ( langs ) / sizeof ( langs[0] ); i++ ) {
        if ( !test_use_lang ( langs[i] ) ) {
            printf ( "\n    note: %s translation not available, skipped", langs[i] );
            continue;
        }
        int worst = 0;
        for ( unsigned k = 0; k < sizeof ( kinds ) / sizeof ( kinds[0] ); k++ ) {
            int lines = 0;
            if ( boot_640_in_lang ( kinds[k], langs[i], 2, &lines ) ) return 1;
            if ( lines > worst ) worst = lines;
        }
        printf ( "\n    %s: label lines at most %d", langs[i], worst );
    }
    TEST_ASSERT ( test_use_lang ( "en" ), "back to untranslated texts" );
    for ( unsigned k = 0; k < sizeof ( kinds ) / sizeof ( kinds[0] ); k++ ) {
        int lines = 0;
        if ( boot_640_in_lang ( kinds[k], "en", 1, &lines ) ) return 1;
    }
    return 0;
}


/** @brief Široká plocha: lišta celá (úroveň 0); úzká: Set a Rename jen ikony (úroveň aspoň 1). */
static int test_boot_toolbar_shortens ( void )
{
    st_TEST_CTX ctx ( FX_FSMZ );
    settle ( TEST_PANEL_W );
    TEST_ASSERT_EQ_INT ( panel_boot_imgui_test_layout ().level, 0 );
    settle ( TEST_TOOLBAR_W );
    TEST_ASSERT ( panel_boot_imgui_test_layout ().level >= 1, "narrow toolbar shortened" );
    ctx.destroy ();
    return 0;
}


/** @brief Ruling úzké lišty D5: v široké ploše jeden řádek, v úzké dva; všech 5 tlačítek leží celé v ploše. */
static int test_boot_toolbar_wraps_narrow ( void )
{
    st_TEST_CTX ctx ( FX_FSMZ );
    settle ( TEST_PANEL_W );
    st_PANEL_BOOT_TEST_LAYOUT l = panel_boot_imgui_test_layout ();
    TEST_ASSERT_EQ_INT ( l.rows, 1 );
    TEST_ASSERT_EQ_INT ( l.toolbar_items, 5 );

    settle ( TEST_WRAP_W );
    l = panel_boot_imgui_test_layout ();
    TEST_ASSERT_EQ_INT ( l.rows, 2 );
    TEST_ASSERT_EQ_INT ( l.level, 3 );
    TEST_ASSERT_EQ_INT ( l.toolbar_items, 5 );
    TEST_ASSERT ( l.toolbar_max_x <= l.content_right_x + 0.5f, "every toolbar button inside the window" );
    ctx.destroy ();
    return 0;
}


/** @brief F2 s platnou IPLPRO otevře Rename s předvyplněným jménem; bez platné IPLPRO nic. */
static int test_boot_f2_opens_rename ( void )
{
    st_TEST_CTX ctx ( FX_FSMZ );
    TEST_ASSERT ( ctx.disk_ok, "disk opened" );
    settle ( TEST_PANEL_W );
    (void) boot_frame ( TEST_PANEL_W, ImGuiKey_F2, false );
    TEST_ASSERT ( !s_boot.ui.show_rename, "no rename without a bootstrap" );

    s_boot.has_iplpro = true;
    s_boot.iplpro_valid = true;
    snprintf ( s_boot.name, sizeof ( s_boot.name ), "%s", "BOOTNAME" );
    settle ( TEST_PANEL_W );
    (void) boot_frame ( TEST_PANEL_W, ImGuiKey_F2, false );
    TEST_ASSERT ( s_boot.ui.show_rename, "F2 opens rename" );
    TEST_ASSERT_EQ_STR ( s_boot.ui.rename_buf, "BOOTNAME" );
    ctx.destroy ();
    return 0;
}


/** @brief Delete nedělá nic (K22): žádný modál Clear, žádná operace. */
static int test_boot_delete_noop ( void )
{
    st_TEST_CTX ctx ( FX_FSMZ );
    TEST_ASSERT ( ctx.disk_ok, "disk opened" );
    s_boot.has_iplpro = true;
    s_boot.iplpro_valid = true;
    settle ( TEST_PANEL_W );
    const st_PANEL_BOOT_FRAME fr = boot_frame ( TEST_PANEL_W, ImGuiKey_Delete, false );
    (void) boot_frame ( TEST_PANEL_W, ImGuiKey_None, false );
    TEST_ASSERT ( !fr.op_done, "no operation" );
    TEST_ASSERT ( !s_boot.ui.show_clear_confirm, "no clear modal" );
    TEST_ASSERT ( !s_boot.ui.show_rename && !s_boot.ui.show_set, "no other modal" );
    ctx.destroy ();
    return 0;
}


/** @brief S otevřeným modálem vrstvy dialogů F2 Rename neotevře. */
static int test_boot_keys_ignored_in_modal ( void )
{
    st_TEST_CTX ctx ( FX_FSMZ );
    TEST_ASSERT ( ctx.disk_ok, "disk opened" );
    s_boot.has_iplpro = true;
    s_boot.iplpro_valid = true;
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
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) (void) boot_frame ( TEST_PANEL_W, ImGuiKey_None, i == 0, modal );
    (void) boot_frame ( TEST_PANEL_W, ImGuiKey_F2, false, modal );
    ctx.destroy ();
    TEST_ASSERT ( still_open, "modal is open" );
    TEST_ASSERT ( !s_boot.ui.show_rename, "F2 ignored under a modal" );
    return 0;
}


/**
 * @brief Potvrdí otevřený modál Rename klávesou Enter s novým jménem a vrátí výsledek snímku s Enterem.
 *
 * F2 otevře Rename (panel_boot_begin_rename() předvyplní jméno), další
 * snímek modál zobrazí a pole aktivuje; jméno se nastaví před aktivací pole,
 * Enter ho potvrdí (mzdisk_dlg_rename(), EnterReturnsTrue).
 *
 * @param name Nové jméno (ASCII).
 * @return Výsledek snímku, ve kterém se stiskl Enter.
 */
static st_PANEL_BOOT_FRAME rename_via_modal ( const char *name )
{
    (void) boot_frame ( TEST_PANEL_W, ImGuiKey_F2, false );
    snprintf ( s_boot.ui.rename_buf, sizeof ( s_boot.ui.rename_buf ), "%s", name );
    for ( int i = 0; i < TEST_SETTLE_FRAMES; i++ ) (void) boot_frame ( TEST_PANEL_W, ImGuiKey_None, false );
    return boot_frame ( TEST_PANEL_W, ImGuiKey_Enter, false );
}


/**
 * @brief Review Focus 4 (final M5): dvě operace po sobě a operace s chybou hlásí op_done a ok ve svém snímku.
 *
 * Rename dvakrát za sebou: každý snímek s potvrzením má op_done, ok a wrote,
 * snímek mezi nimi op_done nemá a jméno na disku odpovídá druhé operaci.
 * Třetí Rename na disku jen pro čtení selže: op_done, !ok a chybový modál.
 * Get (souborový dialog IGFD) headless potvrdit nejde; jde stejnou cestou
 * run_op() jako Rename [Get headless neověřeno].
 */
static int test_boot_frame_reports_second_op ( void )
{
    st_TEST_CTX ctx ( FX_FSMZ );
    TEST_ASSERT ( ctx.disk_ok, "disk opened" );

    st_FSMZ_IPLPRO_BLOCK ipl;
    memset ( &ipl, 0, sizeof ( ipl ) );
    ipl.ftype = 0x03;
    memcpy ( ipl.iplpro, "IPLPRO", 6 );
    memset ( ipl.fname, FSMZ_FNAME_TERMINATOR, sizeof ( ipl.fname ) );
    memcpy ( ipl.fname, "BOOT", 4 );
    ipl.fsize = 512;
    ipl.fstrt = 0x1200;
    ipl.fexec = 0x1200;
    ipl.block = 1;
    TEST_ASSERT_EQ_INT ( fs_mz_write_iplpro ( &s_fx.disc, &ipl ), MZDSK_RES_OK );
    panel_boot_load ( &s_boot, &s_fx.disc, &s_fx.detect );
    TEST_ASSERT ( s_boot.iplpro_valid, "valid bootstrap" );
    settle ( TEST_PANEL_W );

    st_PANEL_BOOT_FRAME fr = rename_via_modal ( "FIRST" );
    TEST_ASSERT ( fr.op_done, "first rename: op_done" );
    TEST_ASSERT ( fr.ok, "first rename: ok" );
    TEST_ASSERT ( fr.wrote, "first rename: wrote" );
    TEST_ASSERT_EQ_STR ( s_boot.name, "FIRST" );

    fr = boot_frame ( TEST_PANEL_W, ImGuiKey_None, false );
    TEST_ASSERT ( !fr.op_done && !fr.wrote, "no operation in the frame between" );

    fr = rename_via_modal ( "SECOND" );
    TEST_ASSERT ( fr.op_done, "second rename: op_done" );
    TEST_ASSERT ( fr.ok, "second rename: ok" );
    TEST_ASSERT ( fr.wrote, "second rename: wrote" );
    st_FSMZ_IPLPRO_BLOCK back;
    TEST_ASSERT_EQ_INT ( fsmz_read_iplpro ( &s_fx.disc, &back ), MZDSK_RES_OK );
    TEST_ASSERT ( memcmp ( back.fname, "SECOND", 6 ) == 0, "second name on disk" );
    TEST_ASSERT_EQ_STR ( s_boot.name, "SECOND" );

    /* třetí operace selže: disk jen pro čtení */
    generic_driver_set_handler_readonly_status ( s_fx.disc.handler, 1 );
    memset ( &s_err, 0, sizeof ( s_err ) );
    fr = rename_via_modal ( "THIRD" );
    generic_driver_set_handler_readonly_status ( s_fx.disc.handler, 0 );
    TEST_ASSERT ( fr.op_done, "failed rename: op_done" );
    TEST_ASSERT ( !fr.ok, "failed rename: not ok" );
    TEST_ASSERT ( s_err.open, "error modal open" );
    TEST_ASSERT_EQ_STR ( s_boot.name, "SECOND" );

    ctx.destroy ();
    return 0;
}


/**
 * @brief M7 D6: po přepnutí panelu se zavře jen souborový dialog panelu dané session.
 *
 * IGFD je singleton a OpenDialog() při otevřeném dialogu nic neudělá
 * (ImGuiFileDialog.cpp, OpenDialog: "if already opened, quit"), proto se
 * mezi částmi testu dialog zavírá ručně (M2 preflightu D6). Výsledky se
 * sbírají a dialog se zavře před asserty, aby singleton nezůstal otevřený.
 */
static int test_boot_dialog_closed_after_panel_switch ( void )
{
    st_TEST_CTX ctx ( FX_FSMZ );
    TEST_ASSERT ( ctx.disk_ok, "disk opened" );
    settle ( TEST_PANEL_W );
    ImGuiFileDialog *fd = ImGuiFileDialog::Instance ();
    IGFD::FileDialogConfig cfg;
    cfg.path = ".";

    /* dialog panelu session 7: přepnutí panelu ho zavře */
    fd->OpenDialog ( "BootGetDlg-7", "Export", ".mzf", cfg );
    (void) boot_frame ( TEST_PANEL_W, ImGuiKey_None, false );
    const bool boot_opened = fd->IsOpened ( "BootGetDlg-7" );
    const bool closed7 = mzdisk_file_dialogs_close_panel ( 7 );
    const bool none_after = !fd->IsOpened ();

    /* singleton je volný: jiný dialog jde otevřít */
    fd->OpenDialog ( "CpmGetDlg-7", "Export", ".mzf", cfg );
    const bool cpm_opened = fd->IsOpened ( "CpmGetDlg-7" );
    fd->Close ();

    /* dialog jiné session zůstane */
    fd->OpenDialog ( "BootGetDlg-8", "Export", ".mzf", cfg );
    const bool other_opened = fd->IsOpened ( "BootGetDlg-8" );
    const bool closed_other = mzdisk_file_dialogs_close_panel ( 7 );
    const bool other_kept = fd->IsOpened ( "BootGetDlg-8" );
    fd->Close ();

    /* okno Raw I/O stejné session zůstane (kreslí se nezávisle na panelu) */
    fd->OpenDialog ( "RawIOFileDlg-7", "Raw", ".bin", cfg );
    const bool closed_raw = mzdisk_file_dialogs_close_panel ( 7 );
    const bool raw_kept = fd->IsOpened ( "RawIOFileDlg-7" );
    fd->Close ();

    ctx.destroy ();
    TEST_ASSERT ( boot_opened, "BootGetDlg-7 opened" );
    TEST_ASSERT ( closed7, "panel dialog of session 7 closed" );
    TEST_ASSERT ( none_after, "no dialog open after close" );
    TEST_ASSERT ( cpm_opened, "another dialog can open" );
    TEST_ASSERT ( other_opened, "BootGetDlg-8 opened" );
    TEST_ASSERT ( !closed_other, "dialog of session 8 not closed" );
    TEST_ASSERT ( other_kept, "BootGetDlg-8 still open" );
    TEST_ASSERT ( !closed_raw, "Raw I/O dialog not closed" );
    TEST_ASSERT ( raw_kept, "RawIOFileDlg-7 still open" );
    return 0;
}



/**
 * @brief Výběr dialogu Put bere i jméno napsané v poli File Name (bug 2026-12-15-002).
 *
 * mzdisk_file_dialog_pick(): bez vybraného řádku napsané jméno, přepsané jméno
 * přebije jeden i víc vybraných řádků, "N files Selected", prázdné pole a "0 files Selected" výběr nemění, jméno s cestou
 * má jako klíč jen jméno souboru.
 */
static int test_file_dialog_pick_typed_name ( void )
{
    std::map<std::string, std::string> none;
    std::map<std::string, std::string> one;
    one["A.MZF"] = "C:/d/A.MZF";
    std::map<std::string, std::string> two = one;
    two["B.MZF"] = "C:/d/B.MZF";

    std::map<std::string, std::string> r = mzdisk_file_dialog_pick ( none, "DEMO.mzf", "C:/d/DEMO.mzf" );
    TEST_ASSERT_EQ_INT ( (int) r.size (), 1 );
    TEST_ASSERT_EQ_STR ( r["DEMO.mzf"].c_str (), "C:/d/DEMO.mzf" );

    r = mzdisk_file_dialog_pick ( none, "", "C:/d/" );
    TEST_ASSERT_EQ_INT ( (int) r.size (), 0 );

    r = mzdisk_file_dialog_pick ( one, "A.MZF", "C:/d/A.MZF" );
    TEST_ASSERT_EQ_INT ( (int) r.size (), 1 );
    TEST_ASSERT_EQ_STR ( r["A.MZF"].c_str (), "C:/d/A.MZF" );

    r = mzdisk_file_dialog_pick ( one, "OTHER.MZF", "C:/d/OTHER.MZF" );
    TEST_ASSERT_EQ_INT ( (int) r.size (), 1 );
    TEST_ASSERT ( r.count ( "OTHER.MZF" ) == 1, "typed name replaces the single selected row" );

    r = mzdisk_file_dialog_pick ( two, "2 files Selected", "C:/d/2 files Selected" );
    TEST_ASSERT_EQ_INT ( (int) r.size (), 2 );
    TEST_ASSERT ( r.count ( "A.MZF" ) == 1 && r.count ( "B.MZF" ) == 1, "multi-select unchanged" );

    r = mzdisk_file_dialog_pick ( two, "X.MZF", "C:/d/X.MZF" );
    TEST_ASSERT_EQ_INT ( (int) r.size (), 1 );
    TEST_ASSERT ( r.count ( "X.MZF" ) == 1, "typed name replaces a multi-select" );

    r = mzdisk_file_dialog_pick ( none, "0 files Selected", "C:/d/0 files Selected" );
    TEST_ASSERT_EQ_INT ( (int) r.size (), 0 );

    r = mzdisk_file_dialog_pick ( none, "C:\\x\\NOTES.TXT", "C:\\x\\NOTES.TXT" );
    TEST_ASSERT_EQ_INT ( (int) r.size (), 1 );
    TEST_ASSERT_EQ_STR ( r["NOTES.TXT"].c_str (), "C:\\x\\NOTES.TXT" );
    return 0;
}

int main ( void )
{
    memory_driver_init ();
    TEST_INIT ();

    RUN_TEST ( test_boot_render_states );
    RUN_TEST ( test_boot_render_empty_state );
    RUN_TEST ( test_boot_values_shared_column );
    RUN_TEST ( test_boot_bottom_card_disabled );
    RUN_TEST ( test_boot_narrow_stacked );
    RUN_TEST ( test_boot_640_no_hscroll );
    RUN_TEST ( test_boot_640_no_hscroll_all_langs );
    RUN_TEST ( test_boot_toolbar_shortens );
    RUN_TEST ( test_boot_toolbar_wraps_narrow );
    RUN_TEST ( test_boot_f2_opens_rename );
    RUN_TEST ( test_boot_delete_noop );
    RUN_TEST ( test_boot_keys_ignored_in_modal );
    RUN_TEST ( test_boot_frame_reports_second_op );
    RUN_TEST ( test_boot_dialog_closed_after_panel_switch );
    RUN_TEST ( test_file_dialog_pick_typed_name );

    TEST_SUMMARY ();
}
