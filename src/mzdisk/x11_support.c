/**
 * @file x11_support.c
 * @brief Čistá rozhodnutí pro okna v Linuxu a BSD (viz x11_support.h).
 *
 * @par Licence:
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */

#include <string.h>

#include "x11_support.h"


/** @brief Tlačítka SDL v pořadí indexů ImGui (jako imgui_impl_sdl3.cpp: levé, pravé, prostřední, X1, X2). */
static const unsigned s_sdl_buttons[MZDISK_X11_MOUSE_BUTTONS] = {
    MZDISK_X11_SDL_BUTTON_LEFT, MZDISK_X11_SDL_BUTTON_RIGHT, MZDISK_X11_SDL_BUTTON_MIDDLE,
    MZDISK_X11_SDL_BUTTON_X1, MZDISK_X11_SDL_BUTTON_X2
};


st_MZDISK_VIDEO_DRIVER_CHOICE mzdisk_video_driver_choose ( const char *requested, bool unix_desktop,
                                                           bool driver_already_set, bool x11_display_set )
{
    st_MZDISK_VIDEO_DRIVER_CHOICE choice = { NULL, false };

    if ( requested != NULL && requested[0] != '\0' && strcmp ( requested, "auto" ) != 0 ) {
        choice.hint = requested;
        choice.override_env = true;
        return choice;
    }
    if ( !unix_desktop || driver_already_set || !x11_display_set ) return choice;

    choice.hint = MZDISK_VIDEO_DRIVER_AUTO_UNIX;
    return choice;
}


int mzdisk_x11_mouse_imgui_button ( unsigned sdl_button )
{
    for ( int n = 0; n < MZDISK_X11_MOUSE_BUTTONS; n++ ) {
        if ( s_sdl_buttons[n] == sdl_button ) return n;
    }
    return -1;
}


unsigned mzdisk_x11_mouse_sdl_button ( int imgui_button )
{
    if ( imgui_button < 0 || imgui_button >= MZDISK_X11_MOUSE_BUTTONS ) return 0;
    return s_sdl_buttons[imgui_button];
}


unsigned mzdisk_x11_mouse_released ( unsigned tracked_mask, uint32_t global_state )
{
    unsigned released = 0;
    for ( int n = 0; n < MZDISK_X11_MOUSE_BUTTONS; n++ ) {
        if ( ( tracked_mask & ( 1u << n ) )
             && !( global_state & MZDISK_X11_SDL_BUTTON_MASK ( s_sdl_buttons[n] ) ) ) {
            released |= ( 1u << n );
        }
    }
    return released;
}


bool mzdisk_x11_mouse_fix_wanted ( bool unix_desktop, const char *video_driver,
                                   bool viewports_enabled, bool platform_has_viewports )
{
    return unix_desktop && video_driver != NULL && strcmp ( video_driver, "x11" ) == 0
           && viewports_enabled && platform_has_viewports;
}


uint32_t mzdisk_x11_key_up_window ( uint32_t event_window, bool window_known, uint32_t main_window )
{
    return window_known ? event_window : main_window;
}


/** @brief Strana modifikátoru pro kódy kláves 224 až 231 (LCTRL, LSHIFT, LALT, LGUI, RCTRL, RSHIFT, RALT, RGUI). */
static const uint16_t s_mod_side[8] = {
    MZDISK_X11_KMOD_LCTRL, MZDISK_X11_KMOD_LSHIFT, MZDISK_X11_KMOD_LALT, MZDISK_X11_KMOD_LGUI,
    MZDISK_X11_KMOD_RCTRL, MZDISK_X11_KMOD_RSHIFT, MZDISK_X11_KMOD_RALT, MZDISK_X11_KMOD_RGUI
};


uint16_t mzdisk_x11_key_mods_fix ( uint16_t *held, uint32_t scancode, bool down, uint16_t mod )
{
    if ( scancode < MZDISK_X11_SCANCODE_LCTRL || scancode >= MZDISK_X11_SCANCODE_LCTRL + 8u ) return mod;
    const unsigned i = scancode - MZDISK_X11_SCANCODE_LCTRL;
    const uint16_t side = s_mod_side[i];
    /* obě strany téhož modifikátoru: index levé (0 až 3) a pravé (4 až 7) se liší o 4 */
    const uint16_t pair = (uint16_t) ( s_mod_side[i % 4u] | s_mod_side[i % 4u + 4u] );

    if ( down ) {
        *held = (uint16_t) ( *held | side );
        return mod;
    }
    *held = (uint16_t) ( *held & ~side );
    return (uint16_t) ( mod & ~( pair & ~*held ) );
}


bool mzdisk_x11_pos_watch ( st_MZDISK_X11_POS_WATCH *w, int want_x, int want_y, int os_x, int os_y )
{
    if ( want_x == os_x && want_y == os_y ) {
        w->frames = 0;
    } else if ( w->frames > 0 && want_x == w->want_x && want_y == w->want_y && os_x == w->os_x && os_y == w->os_y ) {
        w->frames++;
    } else {
        w->frames = 1;
    }
    w->want_x = want_x;
    w->want_y = want_y;
    w->os_x = os_x;
    w->os_y = os_y;
    if ( w->frames < MZDISK_X11_POS_STABLE_FRAMES ) return false;
    w->frames = 0;
    return true;
}
