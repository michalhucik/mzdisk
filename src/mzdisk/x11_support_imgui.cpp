/**
 * @file x11_support_imgui.cpp
 * @brief Běhová část oprav oken v Linuxu a BSD (viz x11_support_imgui.h a x11_support.h).
 *
 * Převzato z emulátoru mz800new: sdl3_backend_video_driver_apply() (5d3220493) a
 * x11_mouse_fix.cpp (e52b39d47). Odchylky: mzdisk nemá běh bez okna (pravidlo headless
 * odpadá) ani vývojový vypínač MZ800EMU_X11_MOUSE_FIX.
 *
 * @par Licence:
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <cstdio>
#include <cstring>

#include <SDL3/SDL.h>

#include "libs/imgui/imgui.h"
#include "libs/imgui/imgui_internal.h"
#include "libs/imgui/backends/imgui_impl_sdl3.h"

#include "x11_support.h"
#include "x11_support_imgui.h"

/* čísla tlačítek čistého modulu musí sedět se SDL */
static_assert ( MZDISK_X11_SDL_BUTTON_LEFT == SDL_BUTTON_LEFT, "SDL_BUTTON_LEFT" );
static_assert ( MZDISK_X11_SDL_BUTTON_MIDDLE == SDL_BUTTON_MIDDLE, "SDL_BUTTON_MIDDLE" );
static_assert ( MZDISK_X11_SDL_BUTTON_RIGHT == SDL_BUTTON_RIGHT, "SDL_BUTTON_RIGHT" );
static_assert ( MZDISK_X11_SDL_BUTTON_X1 == SDL_BUTTON_X1, "SDL_BUTTON_X1" );
static_assert ( MZDISK_X11_SDL_BUTTON_X2 == SDL_BUTTON_X2, "SDL_BUTTON_X2" );
static_assert ( MZDISK_X11_SDL_BUTTON_MASK ( SDL_BUTTON_X2 ) == SDL_BUTTON_MASK ( SDL_BUTTON_X2 ),
                "SDL_BUTTON_MASK" );

/* bity stran modifikátorů a kódy kláves čistého modulu musí sedět se SDL */
static_assert ( MZDISK_X11_KMOD_LSHIFT == SDL_KMOD_LSHIFT && MZDISK_X11_KMOD_RSHIFT == SDL_KMOD_RSHIFT, "KMOD_SHIFT" );
static_assert ( MZDISK_X11_KMOD_LCTRL == SDL_KMOD_LCTRL && MZDISK_X11_KMOD_RCTRL == SDL_KMOD_RCTRL, "KMOD_CTRL" );
static_assert ( MZDISK_X11_KMOD_LALT == SDL_KMOD_LALT && MZDISK_X11_KMOD_RALT == SDL_KMOD_RALT, "KMOD_ALT" );
static_assert ( MZDISK_X11_KMOD_LGUI == SDL_KMOD_LGUI && MZDISK_X11_KMOD_RGUI == SDL_KMOD_RGUI, "KMOD_GUI" );
static_assert ( MZDISK_X11_SCANCODE_LCTRL == SDL_SCANCODE_LCTRL && SDL_SCANCODE_LSHIFT == 225 && SDL_SCANCODE_LALT == 226
                    && SDL_SCANCODE_LGUI == 227 && SDL_SCANCODE_RCTRL == 228 && SDL_SCANCODE_RSHIFT == 229
                    && SDL_SCANCODE_RALT == 230 && SDL_SCANCODE_RGUI == 231,
                "SDL_SCANCODE modifiers" );

/** @brief true = cíl je Linux (ne Android) nebo BSD, kde SDL3 volí mezi x11 a wayland. */
#if ( defined( __linux__ ) && !defined( __ANDROID__ ) ) || defined( __FreeBSD__ ) || defined( __OpenBSD__ ) \
    || defined( __NetBSD__ ) || defined( __DragonFly__ )
static const bool s_unix_desktop = true;
#else
static const bool s_unix_desktop = false;
#endif

/** @brief Bit n = tlačítko ImGui n je podle událostí SDL stisknuté. */
static unsigned s_buttons_down = 0;

/** @brief -1 = ještě nerozhodnuto, 0 = opravy pro X11 neplatí, 1 = platí. */
static int s_mouse_fix_active = -1;

/** @brief Strany modifikátorů držené podle klávesových událostí (bity MZDISK_X11_KMOD_*, mzdisk_x11_key_mods_fix()). */
static uint16_t s_mods_held = 0;

/** @brief Hlídání polohy jednoho okna viewportu (mzdisk_x11_viewport_pos_fix_new_frame()). */
struct st_POS_WATCH_ENTRY {
    ImGuiID id;                     /**< ID viewportu. */
    st_MZDISK_X11_POS_WATCH watch;  /**< Stav hlídání. */
};

/** @brief Hlídaná okna viewportů mimo hlavní; položky zaniklých viewportů se odeberou každý snímek. */
static ImVector<st_POS_WATCH_ENTRY> s_pos_watch;


/**
 * @brief true, když je proměnná prostředí nastavená a neprázdná.
 * @param name Jméno proměnné.
 * @return true = proměnná existuje a není prázdná.
 */
static bool env_set ( const char *name )
{
    const char *v = SDL_getenv ( name );
    return v != nullptr && v[0] != '\0';
}


const char *mzdisk_video_driver_apply ( const char *requested )
{
    const char *hint_now = SDL_GetHint ( SDL_HINT_VIDEO_DRIVER );
    const bool already = ( hint_now != nullptr && hint_now[0] != '\0' ) || env_set ( "SDL_VIDEODRIVER" );

    const st_MZDISK_VIDEO_DRIVER_CHOICE choice =
        mzdisk_video_driver_choose ( requested, s_unix_desktop, already, env_set ( "DISPLAY" ) );

    if ( choice.hint != nullptr ) {
        if ( !SDL_SetHintWithPriority ( SDL_HINT_VIDEO_DRIVER, choice.hint,
                                        choice.override_env ? SDL_HINT_OVERRIDE : SDL_HINT_NORMAL ) ) {
            fprintf ( stderr, "Warning: cannot set SDL video driver hint '%s': %s\n", choice.hint,
                      SDL_GetError () );
        }
    }
    return choice.override_env ? choice.hint : nullptr;
}


/**
 * @brief Rozhodne jednou za běh, zda opravy pro X11 platí (mzdisk_x11_mouse_fix_wanted()): tah oken, modifikátory
 *        při puštění klávesy a poloha oken viewportů.
 * @pre Po SDL_Init() a s aktuálním kontextem ImGui.
 */
static bool mouse_fix_is_active ( void )
{
    if ( s_mouse_fix_active < 0 ) {
        const ImGuiIO &io = ImGui::GetIO ();
        s_mouse_fix_active = mzdisk_x11_mouse_fix_wanted (
                                 s_unix_desktop, SDL_GetCurrentVideoDriver (),
                                 ( io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable ) != 0,
                                 ( io.BackendFlags & ImGuiBackendFlags_PlatformHasViewports ) != 0 )
                                 ? 1 : 0;
    }
    return s_mouse_fix_active == 1;
}


void mzdisk_x11_mouse_fix_event ( const SDL_Event *event )
{
    if ( event->type != SDL_EVENT_MOUSE_BUTTON_DOWN && event->type != SDL_EVENT_MOUSE_BUTTON_UP ) return;
    const int n = mzdisk_x11_mouse_imgui_button ( event->button.button );
    if ( n < 0 ) return;
    if ( event->type == SDL_EVENT_MOUSE_BUTTON_DOWN ) {
        s_buttons_down |= ( 1u << n );
    } else {
        s_buttons_down &= ~( 1u << n );
    }
}


/**
 * @brief Doplní do ImGui modifikátory, které SDL hlásí jako držené (SDL_GetModState()). Žádný neruší.
 *
 * Backend bere modifikátory z pole mod události klávesy. Po kliku do neaktivního okna s drženým Ctrl ho starší
 * SDL pošle v události nulový, ačkoli SDL_GetModState() Ctrl hlásí, a Ctrl+tah by kopíroval místo přesunu
 * (bug 2026-12-17-008). Rušit podle SDL_GetModState() se nesmí: v SDL 3.4.4 je po změně okna pod myší chvíli
 * nulový, i když je klávesa držená. Puštění hlásí všechny ověřené verze událostí.
 */
static void add_held_modifiers ( void )
{
    const SDL_Keymod mods = SDL_GetModState ();
    ImGuiIO &io = ImGui::GetIO ();
    if ( mods & SDL_KMOD_CTRL ) io.AddKeyEvent ( ImGuiMod_Ctrl, true );
    if ( mods & SDL_KMOD_SHIFT ) io.AddKeyEvent ( ImGuiMod_Shift, true );
    if ( mods & SDL_KMOD_ALT ) io.AddKeyEvent ( ImGuiMod_Alt, true );
    if ( mods & SDL_KMOD_GUI ) io.AddKeyEvent ( ImGuiMod_Super, true );
}


void mzdisk_x11_mouse_fix_new_frame ( SDL_Window *main_window )
{
    if ( s_buttons_down == 0 || main_window == nullptr || !mouse_fix_is_active () ) return;
    add_held_modifiers ();
    if ( SDL_GetWindowRelativeMouseMode ( main_window ) ) return;

    float gx = 0.0f, gy = 0.0f;
    const SDL_MouseButtonFlags global_state = SDL_GetGlobalMouseState ( &gx, &gy );

    /* Umělé události jdou za hlavní okno: backend k poloze v okně přičte polohu okna
     * (SDL_GetWindowPosition), takže do ImGui dojde globální poloha. */
    int wx = 0, wy = 0;
    SDL_GetWindowPosition ( main_window, &wx, &wy );
    const SDL_WindowID wid = SDL_GetWindowID ( main_window );
    const Uint64 now = SDL_GetTicksNS ();

    SDL_Event ev;
    memset ( &ev, 0, sizeof ( ev ) );
    ev.type = SDL_EVENT_MOUSE_MOTION;
    ev.motion.timestamp = now;
    ev.motion.windowID = wid;
    ev.motion.which = 0;
    ev.motion.state = global_state;
    ev.motion.x = gx - (float) wx;
    ev.motion.y = gy - (float) wy;
    ImGui_ImplSDL3_ProcessEvent ( &ev );

    const unsigned released = mzdisk_x11_mouse_released ( s_buttons_down, global_state );
    for ( int n = 0; n < MZDISK_X11_MOUSE_BUTTONS; n++ ) {
        if ( !( released & ( 1u << n ) ) ) continue;
        memset ( &ev, 0, sizeof ( ev ) );
        ev.type = SDL_EVENT_MOUSE_BUTTON_UP;
        ev.button.timestamp = now;
        ev.button.windowID = wid;
        ev.button.which = 0;
        ev.button.button = (Uint8) mzdisk_x11_mouse_sdl_button ( n );
        ev.button.down = false;
        ev.button.clicks = 1;
        ev.button.x = gx - (float) wx;
        ev.button.y = gy - (float) wy;
        ImGui_ImplSDL3_ProcessEvent ( &ev );
        s_buttons_down &= ~( 1u << n );
    }
}


void mzdisk_x11_key_up_fix_event ( SDL_Event *event, SDL_Window *main_window )
{
    if ( event->type != SDL_EVENT_KEY_UP ) return;
    const bool known = ImGui::FindViewportByPlatformHandle ( (void *) (intptr_t) event->key.windowID ) != nullptr;
    event->key.windowID = mzdisk_x11_key_up_window ( event->key.windowID, known, SDL_GetWindowID ( main_window ) );
}


void mzdisk_x11_key_mods_fix_event ( SDL_Event *event )
{
    if ( event->type != SDL_EVENT_KEY_DOWN && event->type != SDL_EVENT_KEY_UP ) return;
    if ( !mouse_fix_is_active () ) return;
    event->key.mod = (SDL_Keymod) mzdisk_x11_key_mods_fix ( &s_mods_held, (uint32_t) event->key.scancode,
                                                            event->key.down, (uint16_t) event->key.mod );
}


void mzdisk_x11_viewport_pos_fix_new_frame ( void )
{
    if ( !mouse_fix_is_active () ) return;
    ImGuiContext &g = *GImGui;

    ImVector<st_POS_WATCH_ENTRY> next;
    for ( int i = 1; i < g.Viewports.Size; i++ ) {
        ImGuiViewportP *vp = g.Viewports[i];
        if ( !vp->PlatformWindowCreated || vp->LastPlatformPos.x == FLT_MAX ) continue;
        st_POS_WATCH_ENTRY e;
        e.id = vp->ID;
        memset ( &e.watch, 0, sizeof ( e.watch ) );
        for ( const st_POS_WATCH_ENTRY &old : s_pos_watch ) {
            if ( old.id == vp->ID ) e.watch = old.watch;
        }

        SDL_Window *win = SDL_GetWindowFromID ( (SDL_WindowID) (intptr_t) vp->PlatformHandle );
        const bool skip = win == nullptr || vp->PlatformRequestMove || ( vp->Flags & ImGuiViewportFlags_IsMinimized )
                          || ( SDL_GetWindowFlags ( win ) & ( SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED ) );
        int x = 0, y = 0;
        if ( skip || !SDL_GetWindowPosition ( win, &x, &y ) ) {
            memset ( &e.watch, 0, sizeof ( e.watch ) );
        } else if ( mzdisk_x11_pos_watch ( &e.watch, (int) vp->LastPlatformPos.x, (int) vp->LastPlatformPos.y, x, y ) ) {
            /* ImGui v NewFrame() převezme polohu od platformy (Platform_GetWindowPos), jako po SDL_EVENT_WINDOW_MOVED */
            vp->PlatformRequestMove = true;
        }
        next.push_back ( e );
    }
    s_pos_watch.swap ( next );
}
