/**
 * @file test_uikit.cpp
 * @brief Headless testy sdíleného UI modulu uikit (měřítko, barvy tématu, písma, UTF-8 pomocné funkce,
 *        posuvník s krokem a přepínač lišty).
 *
 * Testy běží bez okna a bez rendereru: vytvářejí kontext ImGui v paměti
 * a nevolají žádný backend. Cesta k písmům je v makru MZDISK_TEST_UI_RES_DIR
 * (nastavuje tests/CMakeLists.txt).
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "test_framework.h"

#include "mzdisk/libs/imgui/imgui.h"
#include "mzdisk/libs/uikit/ui_font_loader.h"
#include "mzdisk/libs/uikit/ui_fonts.h"
#include "mzdisk/libs/uikit/IconsLucide.h"
#include "mzdisk/libs/uikit/ui_scale.h"
#include "mzdisk/libs/uikit/ui_table_tool.h"
#include "mzdisk/libs/uikit/ui_theme.h"
#include "mzdisk/libs/uikit/ui_tokens.h"
#include "mzdisk/libs/uikit/ui_utf8.h"
#include "mzdisk/libs/uikit/ui_widgets.h"

#ifndef MZDISK_TEST_UI_RES_DIR
#error "MZDISK_TEST_UI_RES_DIR musí určit adresář ui_resources/imgui"
#endif

/** @brief Porovnání čísel s malou tolerancí. */
static bool near_f ( float a, float b )
{
    return fabsf ( a - b ) < 0.0001f;
}


/** @brief ui_scale_compute: kombinace měřítka monitoru a ručního měřítka včetně ořezu a neplatných vstupů. */
static int test_scale_compute ( void )
{
    TEST_ASSERT ( near_f ( ui_scale_compute ( 1.0f, 100 ), 1.0f ), "1.0 / 100" );
    TEST_ASSERT ( near_f ( ui_scale_compute ( 1.75f, 100 ), 1.75f ), "1.75 / 100" );
    TEST_ASSERT ( near_f ( ui_scale_compute ( 1.0f, 200 ), 1.5f ), "200 se ořízne na 150" );
    TEST_ASSERT ( near_f ( ui_scale_compute ( 0.0f, 100 ), 1.0f ), "0.0 monitor -> 1.0" );
    TEST_ASSERT ( near_f ( ui_scale_compute ( NAN, 100 ), 1.0f ), "NAN monitor -> 1.0" );
    TEST_ASSERT ( near_f ( ui_scale_compute ( 1.0f, 10 ), 0.75f ), "10 se ořízne na 75" );
    return 0;
}


/** @brief ui_px: zaokrouhlení na celé pixely se znaménkem a minimem 1 px pro nenulové vstupy. */
static int test_px_rounding ( void )
{
    ui_scale_set_monitor ( 1.75f );
    ui_scale_set_user_percent ( 100 );
    TEST_ASSERT_EQ_INT ( (int) ui_px ( 16.0f ), 28 );
    TEST_ASSERT ( ui_px ( 1.0f ) >= 1.0f, "ui_px(1) >= 1" );
    TEST_ASSERT ( ui_px ( 0.0f ) == 0.0f, "ui_px(0) == 0" );
    TEST_ASSERT_EQ_INT ( (int) ui_px ( -8.0f ), -14 );
    ui_scale_set_monitor ( 1.0f );
    return 0;
}


/** @brief ui_theme_fill_colors zapíše každý slot (nezůstane sentinel) a nastaví očekávané barvy. */
static int test_theme_colors ( void )
{
    ImVec4 colors[ImGuiCol_COUNT];
    for ( int i = 0; i < ImGuiCol_COUNT; i++ ) {
        colors[i] = ImVec4 ( -1.0f, -1.0f, -1.0f, -1.0f );
    }
    ui_theme_fill_colors ( colors );
    for ( int i = 0; i < ImGuiCol_COUNT; i++ ) {
        const bool untouched = colors[i].x == -1.0f && colors[i].y == -1.0f
                               && colors[i].z == -1.0f && colors[i].w == -1.0f;
        TEST_ASSERT ( !untouched, "slot barvy musí být zapsán" );
    }

    const ImVec4 panel = ImGui::ColorConvertU32ToFloat4 ( UI_COL_PANEL );
    const ImVec4 text = ImGui::ColorConvertU32ToFloat4 ( UI_COL_TEXT );
    const ImVec4 &bg = colors[ImGuiCol_WindowBg];
    const ImVec4 &tx = colors[ImGuiCol_Text];
    TEST_ASSERT ( near_f ( bg.x, panel.x ) && near_f ( bg.y, panel.y ) && near_f ( bg.z, panel.z ), "WindowBg == UI_COL_PANEL" );
    TEST_ASSERT ( near_f ( tx.x, text.x ) && near_f ( tx.y, text.y ) && near_f ( tx.z, text.z ), "Text == UI_COL_TEXT" );
    /* nezávislá kontrola proti hex hodnotám z tokenů: #111113 a #EDEEF0 */
    TEST_ASSERT_EQ_INT ( (int) ( bg.x * 255.0f + 0.5f ), 0x11 );
    TEST_ASSERT_EQ_INT ( (int) ( bg.z * 255.0f + 0.5f ), 0x13 );
    TEST_ASSERT_EQ_INT ( (int) ( tx.x * 255.0f + 0.5f ), 0xED );
    TEST_ASSERT_EQ_INT ( (int) ( tx.z * 255.0f + 0.5f ), 0xF0 );
    return 0;
}


/** @brief ui_fonts_load: s platným adresářem načte všechna písma, s neexistujícím vrátí false a atlas má záložní písmo. */
static int test_fonts_load ( void )
{
    {
        ImGuiContext *ctx = ImGui::CreateContext ();
        TEST_ASSERT_NOT_NULL ( ctx );
        const bool ok = ui_fonts_load ( ImGui::GetIO ().Fonts, MZDISK_TEST_UI_RES_DIR );
        TEST_ASSERT ( ok, "ui_fonts_load s platným adresářem" );
        TEST_ASSERT_NOT_NULL ( ui_font_mono () );
        TEST_ASSERT_NOT_NULL ( ui_font_icons () );
        TEST_ASSERT_NOT_NULL ( ui_font_bold () );
        ImGui::DestroyContext ( ctx );
    }
    {
        ImGuiContext *ctx = ImGui::CreateContext ();
        TEST_ASSERT_NOT_NULL ( ctx );
        const bool ok = ui_fonts_load ( ImGui::GetIO ().Fonts, MZDISK_TEST_UI_RES_DIR "/neexistuje" );
        TEST_ASSERT ( !ok, "ui_fonts_load s neexistujícím adresářem" );
        TEST_ASSERT ( ImGui::GetIO ().Fonts->Fonts.Size >= 1, "atlas má aspoň vestavěné písmo" );
        ImGui::DestroyContext ( ctx );
    }
    return 0;
}


/** @brief Při měřítku monitoru 1,75 a 100 % je po NewFrame velikost písma 28 px. */
static int test_font_size_at_175 ( void )
{
    ImGuiContext *ctx = ImGui::CreateContext ();
    TEST_ASSERT_NOT_NULL ( ctx );
    ImGuiIO &io = ImGui::GetIO ();
    io.DisplaySize = ImVec2 ( 1280.0f, 720.0f );
    io.IniFilename = NULL;
    io.ConfigMacOSXBehaviors = false;    /* na macOS by ImGui prohodila Ctrl a Cmd */
    TEST_ASSERT ( ui_fonts_load ( io.Fonts, MZDISK_TEST_UI_RES_DIR ), "písma načtena" );

    ui_scale_set_monitor ( 1.75f );
    ui_scale_set_user_percent ( 100 );
    ui_scale_apply_to_imgui ();

    /* bez rendereru atlas sestaví uživatel (backend s texturami tu není) */
    unsigned char *pixels = NULL;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32 ( &pixels, &w, &h );
    ImGui::NewFrame ();
    const float fs = ImGui::GetFontSize ();
    ImGui::EndFrame ();
    ImGui::DestroyContext ( ctx );
    ui_scale_set_monitor ( 1.0f );
    TEST_ASSERT ( near_f ( fs, 28.0f ), "GetFontSize() == 28" );
    return 0;
}


/** @brief ui_utf8_strup / ui_utf8_casefold: ASCII, česká diakritika, ostatní znaky beze změny. */
static int test_utf8_case ( void )
{
    char *u = ui_utf8_strup ( "p\xC5\x99\xC3\xADli\xC5\xA1 \xC5\xBElu\xC5\xA5ou\xC4\x8D" "k\xC3\xBD k\xC5\xAF\xC5\x88 abc1" );
    TEST_ASSERT_NOT_NULL ( u );
    /* PŘÍLIŠ ŽLUŤOUČKÝ KŮŇ ABC1 */
    TEST_ASSERT_EQ_STR ( u, "P\xC5\x98\xC3\x8DLI\xC5\xA0 \xC5\xBDLU\xC5\xA4OU\xC4\x8C" "K\xC3\x9D K\xC5\xAE\xC5\x87 ABC1" );
    free ( u );

    char *l = ui_utf8_casefold ( "P\xC5\x98\xC3\x8DLI\xC5\xA0 ABC" );
    TEST_ASSERT_NOT_NULL ( l );
    TEST_ASSERT_EQ_STR ( l, "p\xC5\x99\xC3\xADli\xC5\xA1 abc" );
    free ( l );

    /* cyrilice a neplatné bajty se nemění, délka se zachovává */
    char *c = ui_utf8_strup ( "\xD0\xB0\xFF" "a" );
    TEST_ASSERT_NOT_NULL ( c );
    TEST_ASSERT_EQ_STR ( c, "\xD0\xB0\xFF" "A" );
    free ( c );
    return 0;
}


/** @brief ui_strlcpy: ořez, ukončení nulou a návratová hodnota. */
static int test_strlcpy ( void )
{
    char buf[4];
    TEST_ASSERT_EQ_INT ( (int) ui_strlcpy ( buf, "abcdef", sizeof ( buf ) ), 6 );
    TEST_ASSERT_EQ_STR ( buf, "abc" );
    TEST_ASSERT_EQ_INT ( (int) ui_strlcpy ( buf, "ab", sizeof ( buf ) ), 2 );
    TEST_ASSERT_EQ_STR ( buf, "ab" );
    return 0;
}


/**
 * @brief Připraví kontext ImGui s písmy a měřítkem 1 pro testy, které kreslí prvky.
 * @return Kontext, volající ho zruší přes ImGui::DestroyContext().
 */
static ImGuiContext* widget_context ( void )
{
    ImGuiContext *ctx = ImGui::CreateContext ();
    ImGuiIO &io = ImGui::GetIO ();
    io.DisplaySize = ImVec2 ( 800.0f, 600.0f );
    io.DeltaTime = 1.0f / 60.0f;
    io.IniFilename = NULL;
    io.ConfigMacOSXBehaviors = false;    /* na macOS by ImGui prohodila Ctrl a Cmd */
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    ui_fonts_load ( io.Fonts, MZDISK_TEST_UI_RES_DIR );
    ui_scale_set_monitor ( 1.0f );
    ui_scale_set_user_percent ( 100 );
    ui_scale_apply_to_imgui ();
    unsigned char *pixels = NULL;
    int w = 0, h = 0;
    io.Fonts->GetTexDataAsRGBA32 ( &pixels, &w, &h );
    return ctx;
}


/** @brief Jeden snímek: okno přes celou plochu a v něm prvky z @p draw. */
template<typename T> static void widget_frame ( const T &draw )
{
    ImGui::NewFrame ();
    ImGui::SetNextWindowPos ( ImVec2 ( 0.0f, 0.0f ) );
    ImGui::SetNextWindowSize ( ImVec2 ( 800.0f, 600.0f ) );
    ImGui::Begin ( "t", NULL, ImGuiWindowFlags_NoDecoration );
    draw ();
    ImGui::End ();
    ImGui::Render ();
}


/**
 * @brief Posuvník měřítka (75 až 150 po 5): tažení ukazuje a vrací jen násobky 5, šipka jde o krok i z hodnoty mimo krok.
 */
static int test_slider_step ( void )
{
    ImGuiContext *ctx = widget_context ();
    float value = 103.0f;
    ImVec4 track ( 0.0f, 0.0f, 0.0f, 0.0f );
    auto draw = [&] () {
        ImGui::SetNextItemWidth ( 400.0f );
        ui_slider_float_step ( "s", &value, 75.0f, 150.0f, 5.0f, "%.0f %%", 100.0f );
        ui_widgets_test_slider_rects ( &track, NULL );
    };
    widget_frame ( draw );
    widget_frame ( draw );
    TEST_ASSERT ( value == 103.0f, "bez uživatele se hodnota nemění" );

    ImGuiIO &io = ImGui::GetIO ();
    const float y = ( track.y + track.w ) * 0.5f;
    io.AddMousePosEvent ( track.x + 8.0f, y );
    widget_frame ( draw );
    io.AddMouseButtonEvent ( 0, true );
    widget_frame ( draw );
    bool steps_ok = true;
    int changes = 0;
    float last = value;
    for ( int i = 0; i <= 60; i++ ) {
        io.AddMousePosEvent ( track.x + 8.0f + ( track.z - track.x - 16.0f ) * (float) i / 60.0f, y );
        widget_frame ( draw );
        widget_frame ( draw );
        if ( fmodf ( value, 5.0f ) != 0.0f || value < last ) steps_ok = false;
        if ( value != last ) changes++;
        last = value;
    }
    io.AddMouseButtonEvent ( 0, false );
    widget_frame ( draw );
    widget_frame ( draw );
    const float dragged = value;

    value = 103.0f;
    io.AddKeyEvent ( ImGuiKey_RightArrow, true );
    widget_frame ( draw );
    io.AddKeyEvent ( ImGuiKey_RightArrow, false );
    widget_frame ( draw );
    const float arrow = value;
    ImGui::DestroyContext ( ctx );

    TEST_ASSERT ( steps_ok, "tažení dává jen rostoucí násobky 5" );
    TEST_ASSERT_EQ_INT ( changes, 15 );
    TEST_ASSERT_EQ_INT ( (int) dragged, 150 );
    TEST_ASSERT_EQ_INT ( (int) arrow, 105 );
    return 0;
}


/** @brief Vypnutý přepínač lišty má popisek v barvě běžného textu, ne v tlumené (vypadal by jako zakázaný). */
static int test_toggle_off_text_color ( void )
{
    ImGuiContext *ctx = widget_context ();
    bool off = false;
    int text = 0, dim = 0, accent = 0;
    auto draw = [&] () {
        ImDrawList *dl = ImGui::GetWindowDrawList ();
        const int from = dl->VtxBuffer.Size;
        ui_toggle_button_sized ( "Find##t", ICON_LC_LIST, &off, NULL, 0.0f, 0.0f );
        text = dim = accent = 0;
        for ( int i = from; i < dl->VtxBuffer.Size; i++ ) {
            const ImU32 c = dl->VtxBuffer[i].col;
            if ( c == ImGui::GetColorU32 ( UI_COL_TEXT ) ) text++;
            if ( c == ImGui::GetColorU32 ( UI_COL_TEXT_SECONDARY ) ) dim++;
            if ( c == ImGui::GetColorU32 ( UI_COL_ACCENT ) ) accent++;
        }
    };
    widget_frame ( draw );
    widget_frame ( draw );
    ImGui::DestroyContext ( ctx );
    TEST_ASSERT ( text > 0, "popisek má barvu textu" );
    TEST_ASSERT_EQ_INT ( dim, 0 );
    TEST_ASSERT_EQ_INT ( accent, 0 );
    return 0;
}


int main ( void )
{
    RUN_TEST ( test_scale_compute );
    RUN_TEST ( test_px_rounding );
    RUN_TEST ( test_theme_colors );
    RUN_TEST ( test_fonts_load );
    RUN_TEST ( test_font_size_at_175 );
    RUN_TEST ( test_utf8_case );
    RUN_TEST ( test_strlcpy );
    RUN_TEST ( test_slider_step );
    RUN_TEST ( test_toggle_off_text_color );
    TEST_SUMMARY();
}
