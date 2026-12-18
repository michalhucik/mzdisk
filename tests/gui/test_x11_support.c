/**
 * @file test_x11_support.c
 * @brief Testy čistých rozhodnutí oken v Linuxu (x11_support): volba ovladače videa SDL
 *        a pomocné funkce opravy tahu oken ImGui pod X11.
 *
 * Samotné nastavení ovladače a umělé události myši (x11_support_imgui.cpp) jde ověřit
 * jen ručně v okně X11 (Linux, XWayland).
 */

#include <string.h>
#include "test_framework.h"
#include "x11_support.h"


/** @brief Výslovná volba jiná než "auto" vyhrává vždy a jde do SDL s prioritou override. */
static int test_video_driver_explicit ( void )
{
    st_MZDISK_VIDEO_DRIVER_CHOICE c;

    c = mzdisk_video_driver_choose ( "wayland", true, false, true );
    TEST_ASSERT ( c.hint != NULL && strcmp ( c.hint, "wayland" ) == 0, "explicit wayland" );
    TEST_ASSERT ( c.override_env, "explicit overrides env" );

    /* i mimo Linux a bez DISPLAY (výslovná volba se nepřezkoumává) */
    c = mzdisk_video_driver_choose ( "x11", false, true, false );
    TEST_ASSERT ( c.hint != NULL && strcmp ( c.hint, "x11" ) == 0, "explicit x11 anywhere" );
    TEST_ASSERT ( c.override_env, "explicit override 2" );

    /* seznam se předává doslova */
    c = mzdisk_video_driver_choose ( "wayland,x11", true, false, true );
    TEST_ASSERT ( c.hint != NULL && strcmp ( c.hint, "wayland,x11" ) == 0, "explicit list" );
    return 0;
}


/** @brief Auto (NULL, prázdné nebo "auto") v Linuxu s DISPLAY a bez jiné volby = "x11,wayland" bez override. */
static int test_video_driver_auto_unix ( void )
{
    st_MZDISK_VIDEO_DRIVER_CHOICE c;

    c = mzdisk_video_driver_choose ( NULL, true, false, true );
    TEST_ASSERT ( c.hint != NULL && strcmp ( c.hint, "x11,wayland" ) == 0, "auto NULL" );
    TEST_ASSERT ( !c.override_env, "auto no override" );

    c = mzdisk_video_driver_choose ( "", true, false, true );
    TEST_ASSERT ( c.hint != NULL && strcmp ( c.hint, "x11,wayland" ) == 0, "auto empty" );

    c = mzdisk_video_driver_choose ( "auto", true, false, true );
    TEST_ASSERT ( c.hint != NULL && strcmp ( c.hint, "x11,wayland" ) == 0, "auto word" );
    TEST_ASSERT ( !c.override_env, "auto word no override" );
    return 0;
}


/** @brief Auto nic nenastaví mimo Linux/BSD, když ovladač už určuje prostředí, a bez DISPLAY. */
static int test_video_driver_auto_nothing ( void )
{
    st_MZDISK_VIDEO_DRIVER_CHOICE c;

    c = mzdisk_video_driver_choose ( NULL, false, false, true );
    TEST_ASSERT ( c.hint == NULL && !c.override_env, "not unix" );

    c = mzdisk_video_driver_choose ( "auto", true, true, true );
    TEST_ASSERT ( c.hint == NULL && !c.override_env, "driver already set" );

    c = mzdisk_video_driver_choose ( NULL, true, false, false );
    TEST_ASSERT ( c.hint == NULL && !c.override_env, "no DISPLAY" );
    return 0;
}


/** @brief Mapování tlačítek SDL na indexy ImGui: levé 0, pravé 1, prostřední 2, X1 3, X2 4, jiné -1. */
static int test_mouse_button_mapping ( void )
{
    TEST_ASSERT_EQ_INT ( mzdisk_x11_mouse_imgui_button ( MZDISK_X11_SDL_BUTTON_LEFT ), 0 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_mouse_imgui_button ( MZDISK_X11_SDL_BUTTON_RIGHT ), 1 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_mouse_imgui_button ( MZDISK_X11_SDL_BUTTON_MIDDLE ), 2 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_mouse_imgui_button ( MZDISK_X11_SDL_BUTTON_X1 ), 3 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_mouse_imgui_button ( MZDISK_X11_SDL_BUTTON_X2 ), 4 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_mouse_imgui_button ( 0 ), -1 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_mouse_imgui_button ( 6 ), -1 );
    /* opačný směr, oba směry se skládají na identitu */
    for ( int n = 0; n < MZDISK_X11_MOUSE_BUTTONS; n++ ) {
        TEST_ASSERT_EQ_INT ( mzdisk_x11_mouse_imgui_button ( mzdisk_x11_mouse_sdl_button ( n ) ), n );
    }
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_sdl_button ( -1 ), 0 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_sdl_button ( MZDISK_X11_MOUSE_BUTTONS ), 0 );
    return 0;
}


/** @brief Puštění se posílá jen pro tlačítka, která držíme a globální stav je hlásí puštěná. */
static int test_mouse_released ( void )
{
    const uint32_t left = MZDISK_X11_SDL_BUTTON_MASK ( MZDISK_X11_SDL_BUTTON_LEFT );
    const uint32_t right = MZDISK_X11_SDL_BUTTON_MASK ( MZDISK_X11_SDL_BUTTON_RIGHT );

    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_released ( 0u, 0 ), 0 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_released ( 1u, left ), 0 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_released ( 1u, 0 ), 1 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_released ( 1u, right ), 1 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_released ( 3u, left ), 2 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_released ( 3u, left | right ), 0 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_released ( 0x1Fu, 0 ), 0x1F );
    /* tlačítko držené jen podle globálního stavu (stisk mimo naše okna) nás nezajímá */
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_mouse_released ( 0u, left | right ), 0 );
    return 0;
}


/** @brief Oprava platí jen v Linuxu/BSD s ovladačem "x11" a se zapnutými a podporovanými viewporty. */
static int test_mouse_fix_wanted ( void )
{
    TEST_ASSERT ( mzdisk_x11_mouse_fix_wanted ( true, "x11", true, true ), "x11 linux" );
    TEST_ASSERT ( !mzdisk_x11_mouse_fix_wanted ( false, "x11", true, true ), "not unix" );
    TEST_ASSERT ( !mzdisk_x11_mouse_fix_wanted ( true, "wayland", true, true ), "wayland" );
    TEST_ASSERT ( !mzdisk_x11_mouse_fix_wanted ( true, NULL, true, true ), "no driver" );
    TEST_ASSERT ( !mzdisk_x11_mouse_fix_wanted ( true, "x11", false, true ), "viewports off" );
    TEST_ASSERT ( !mzdisk_x11_mouse_fix_wanted ( true, "x11", true, false ), "backend without viewports" );
    return 0;
}


/** @brief Puštění klávesy ve zrušeném okně patří hlavnímu oknu, v existujícím zůstane (bug 2026-12-17-007). */
static int test_key_up_window ( void )
{
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_key_up_window ( 5, true, 3 ), 5 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_key_up_window ( 3, true, 3 ), 3 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_key_up_window ( 5, false, 3 ), 3 );
    TEST_ASSERT_EQ_INT ( (int) mzdisk_x11_key_up_window ( 0, false, 3 ), 3 );
    return 0;
}


/**
 * @brief Puštění levého Ctrl s nedrženým pravým Ctrl v mod: pravý se odebere (bug 2026-12-18-003).
 *
 * Sekvence ze záznamu událostí SDL 3.4.2 v GNOME: stisk LCTRL, stisk a puštění O (Ctrl+O), opakované stisky LCTRL
 * po změně fokusu, puštění LCTRL s mod = RCTRL.
 */
static int test_key_mods_ctrl_o_focus_change ( void )
{
    uint16_t held = 0;
    const uint32_t lctrl = 224, rctrl = 228, key_o = 18;

    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, lctrl, true, 0x40 ), 0x40 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, key_o, true, 0x40 ), 0x40 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, key_o, false, 0x40 ), 0x40 );
    /* SDL při ztrátě fokusu pustí držené klávesy a po získání je znovu stiskne */
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, lctrl, false, 0x00 ), 0x00 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, lctrl, true, 0x40 ), 0x40 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, lctrl, true, 0x40 ), 0x40 );
    /* skutečné puštění: SDL hlásí pravý Ctrl, nikdo ho nedrží */
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, lctrl, false, 0x80 ), 0x00 );
    TEST_ASSERT_EQ_INT ( held, 0 );
    /* skutečně držený pravý Ctrl zůstane */
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, rctrl, true, 0x80 ), 0x80 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, lctrl, true, 0xC0 ), 0xC0 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, lctrl, false, 0x80 ), 0x80 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, rctrl, false, 0x00 ), 0x00 );
    return 0;
}


/** @brief Oprava se týká jen puštění modifikátoru a jeho dvojice stran; jiné bity a události beze změny. */
static int test_key_mods_scope ( void )
{
    uint16_t held = 0;
    const uint32_t lshift = 225, ralt = 230, key_a = 4;

    /* stisk jiné klávesy s modifikátorem bez stisku (zachycený StickyKeys): beze změny */
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, key_a, true, 0x40 ), 0x40 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, key_a, false, 0x40 ), 0x40 );
    /* puštění Shiftu neodebere Ctrl ani zamčené klávesy (Num 0x1000, Caps 0x2000, MODE 0x4000) */
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, lshift, true, 0x7001 ), 0x7001 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, lshift, false, 0x70C3 ), 0x70C0 );
    /* AltGr (RALT s MODE): puštění odebere jen strany Altu */
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, ralt, true, 0x4200 ), 0x4200 );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, ralt, false, 0x4300 ), 0x4000 );
    /* kódy mimo 224 až 231 stav nemění */
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, 223, false, 0xFFFF ), 0xFFFF );
    TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, 232, false, 0xFFFF ), 0xFFFF );
    TEST_ASSERT_EQ_INT ( held, 0 );
    /* všech osm kódů: stisk nastaví svou stranu, puštění ji odebere */
    for ( uint32_t sc = 224; sc < 232; sc++ ) {
        TEST_ASSERT_EQ_INT ( mzdisk_x11_key_mods_fix ( &held, sc, true, 0 ), 0 );
    }
    TEST_ASSERT_EQ_INT ( held, 0x0FC3 );
    for ( uint32_t sc = 224; sc < 232; sc++ ) {
        (void) mzdisk_x11_key_mods_fix ( &held, sc, false, 0 );
    }
    TEST_ASSERT_EQ_INT ( held, 0 );
    return 0;
}


/** @brief Okno, které mutter vrátil na plochu: ImGui chce x = -286, okno stojí na 0 (bug 2026-12-18-001). */
static int test_pos_watch_clamped_window ( void )
{
    st_MZDISK_X11_POS_WATCH w;
    memset ( &w, 0, sizeof ( w ) );
    for ( unsigned i = 1; i < MZDISK_X11_POS_STABLE_FRAMES; i++ ) {
        TEST_ASSERT ( !mzdisk_x11_pos_watch ( &w, -286, 233, 0, 232 ), "not yet" );
    }
    TEST_ASSERT ( mzdisk_x11_pos_watch ( &w, -286, 233, 0, 232 ), "take OS position" );
    /* po převzetí ImGui chce 0, 232: souhlasí */
    TEST_ASSERT ( !mzdisk_x11_pos_watch ( &w, 0, 232, 0, 232 ), "agrees" );
    TEST_ASSERT_EQ_INT ( (int) w.frames, 0 );
    /* nesoulad, který trvá dál, se po převzetí počítá znovu */
    for ( unsigned i = 1; i < MZDISK_X11_POS_STABLE_FRAMES; i++ ) {
        TEST_ASSERT ( !mzdisk_x11_pos_watch ( &w, 5, 5, 0, 0 ), "again not yet" );
    }
    TEST_ASSERT ( mzdisk_x11_pos_watch ( &w, 5, 5, 0, 0 ), "again" );
    return 0;
}


/** @brief Přesun, o který ImGui žádá (tah okna), SDL ohlásí později: pohyb kterékoli polohy počítání nuluje. */
static int test_pos_watch_moving_window ( void )
{
    st_MZDISK_X11_POS_WATCH w;
    memset ( &w, 0, sizeof ( w ) );
    /* tah: ImGui chce každý snímek novou polohu, SDL je o snímek pozadu */
    for ( int i = 0; i < 20; i++ ) {
        TEST_ASSERT ( !mzdisk_x11_pos_watch ( &w, 100 + 10 * ( i + 1 ), 50, 100 + 10 * i, 50 ), "drag" );
    }
    /* ImGui stojí, SDL se dorovná do dvou snímků */
    TEST_ASSERT ( !mzdisk_x11_pos_watch ( &w, 400, 50, 300, 50 ), "lag 1" );
    TEST_ASSERT ( !mzdisk_x11_pos_watch ( &w, 400, 50, 350, 50 ), "lag 2" );
    TEST_ASSERT ( !mzdisk_x11_pos_watch ( &w, 400, 50, 400, 50 ), "arrived" );
    /* rozdíl jen v y se počítá také */
    memset ( &w, 0, sizeof ( w ) );
    for ( unsigned i = 1; i < MZDISK_X11_POS_STABLE_FRAMES; i++ ) {
        TEST_ASSERT ( !mzdisk_x11_pos_watch ( &w, 10, 0, 10, 27 ), "y not yet" );
    }
    TEST_ASSERT ( mzdisk_x11_pos_watch ( &w, 10, 0, 10, 27 ), "y" );
    return 0;
}


int main ( void )
{
    TEST_INIT();
    RUN_TEST ( test_video_driver_explicit );
    RUN_TEST ( test_video_driver_auto_unix );
    RUN_TEST ( test_video_driver_auto_nothing );
    RUN_TEST ( test_mouse_button_mapping );
    RUN_TEST ( test_mouse_released );
    RUN_TEST ( test_mouse_fix_wanted );
    RUN_TEST ( test_key_up_window );
    RUN_TEST ( test_key_mods_ctrl_o_focus_change );
    RUN_TEST ( test_key_mods_scope );
    RUN_TEST ( test_pos_watch_clamped_window );
    RUN_TEST ( test_pos_watch_moving_window );
    TEST_SUMMARY();
}
