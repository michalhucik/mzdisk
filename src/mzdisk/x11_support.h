/**
 * @file x11_support.h
 * @brief Čistá rozhodnutí pro okna v Linuxu a BSD: volba ovladače videa SDL a opravy oken ImGui pod X11
 *        (tah, klávesy, poloha oken; bez SDL a bez ImGui, testovatelné).
 *
 * Převzato z emulátoru mz800new (commity 5d3220493 "sdlapp: v Linuxu si řekni o ovladač videa
 * x11 kvůli oknům nástrojů" a e52b39d47 "ui: oprav tah oken nástrojů pod X11 podle globálního
 * stavu myši"), kde bylo chování změřené v GNOME 50 (Wayland, XWayland).
 *
 * Důvod: backend ImGui pro SDL3 (imgui_impl_sdl3.cpp) zapíná viewporty, tedy samostatná okna
 * systému (v mzdisku odpojená okna disků a modály mimo hlavní okno), jen u ovladačů windows,
 * cocoa a x11. SDL3 na kompozitoru s protokolem wp_fifo_manager_v1 (např. GNOME 50) volí
 * Wayland a okna by zůstala uvězněná v hlavním okně. Pod X11 (XWayland) zase SDL při tahu okna
 * ImGui přestane posílat pohyby myši a ztratí puštění tlačítka, když kurzor vyjede z okna.
 *
 * Běhová část (nastavení nápovědy SDL, umělé události myši) je v x11_support_imgui.cpp.
 * Testy: tests/gui/test_x11_support.c (binárka test_gui_x11_support).
 */

#ifndef MZDISK_X11_SUPPORT_H
#define MZDISK_X11_SUPPORT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Ovladač videa vyžádaný v režimu auto v Linuxu a BSD (X11 přes XWayland, záloha Wayland). */
#define MZDISK_VIDEO_DRIVER_AUTO_UNIX "x11,wayland"

/**
 * @brief Čísla tlačítek myši SDL3 (SDL_BUTTON_LEFT ... SDL_BUTTON_X2 ze SDL_mouse.h).
 *
 * Modul je bez SDL, proto má hodnoty vlastní; shodu se SDL hlídá static_assert
 * v x11_support_imgui.cpp.
 */
#define MZDISK_X11_SDL_BUTTON_LEFT   1  /**< Levé tlačítko (SDL_BUTTON_LEFT). */
#define MZDISK_X11_SDL_BUTTON_MIDDLE 2  /**< Prostřední tlačítko (SDL_BUTTON_MIDDLE). */
#define MZDISK_X11_SDL_BUTTON_RIGHT  3  /**< Pravé tlačítko (SDL_BUTTON_RIGHT). */
#define MZDISK_X11_SDL_BUTTON_X1     4  /**< Boční tlačítko X1 (SDL_BUTTON_X1). */
#define MZDISK_X11_SDL_BUTTON_X2     5  /**< Boční tlačítko X2 (SDL_BUTTON_X2). */

/**
 * @brief Bit tlačítka ve stavu tlačítek SDL (jako SDL_BUTTON_MASK).
 * @param X Číslo tlačítka SDL 1 až 5; jiná hodnota dá nesmyslnou masku (makro nekontroluje).
 */
#define MZDISK_X11_SDL_BUTTON_MASK( X ) ( 1u << ( ( X ) - 1 ) )

/** @brief Počet tlačítek myši, která backend ImGui pro SDL3 sleduje (levé, pravé, prostřední, X1, X2). */
#define MZDISK_X11_MOUSE_BUTTONS 5


/**
 * @brief Rozhodnutí, o jaký ovladač videa SDL požádat (výsledek mzdisk_video_driver_choose()).
 *
 * Invariant: override_env je true jen při hint != NULL.
 * Vlastnictví: hint je buď řetězec předaný volajícím (platí, dokud platí jeho zdroj),
 * nebo statická konstanta MZDISK_VIDEO_DRIVER_AUTO_UNIX.
 */
typedef struct st_MZDISK_VIDEO_DRIVER_CHOICE {
    const char *hint;   /**< Hodnota pro SDL_HINT_VIDEO_DRIVER; NULL = nic nenastavovat, rozhodne SDL. */
    bool override_env;  /**< true = nastavit s prioritou SDL_HINT_OVERRIDE (přebije proměnnou prostředí). */
} st_MZDISK_VIDEO_DRIVER_CHOICE;


/**
 * @brief Rozhodne, o jaký ovladač videa SDL požádat (čistá funkce, bez SDL a bez prostředí).
 *
 * Pravidla v tomto pořadí (jako emulátor, bez pravidla pro běh bez okna, který mzdisk nemá):
 *  1. @p requested zadané, neprázdné a jiné než "auto": vrátí ho s override_env = true
 *     (výslovná volba `--video-driver` vyhrává i nad proměnnou prostředí, na každé platformě),
 *  2. jiná platforma než Linux / BSD (@p unix_desktop = false): nic,
 *  3. ovladač už zvolený jinak (proměnná prostředí SDL_VIDEO_DRIVER / SDL_VIDEODRIVER nebo
 *     dřívější SDL_SetHint()): nic,
 *  4. bez X serveru (proměnná DISPLAY nenastavená): nic, X11 by stejně nešlo,
 *  5. jinak MZDISK_VIDEO_DRIVER_AUTO_UNIX bez override (Wayland jako záloha, když XWayland
 *     nenastartuje).
 *
 * @param requested          Hodnota volby `--video-driver`; NULL nebo "" = nezadaná (jako "auto").
 * @param unix_desktop       true = Linux nebo BSD.
 * @param driver_already_set true = ovladač už určuje proměnná prostředí nebo dřív nastavená nápověda.
 * @param x11_display_set    true = proměnná DISPLAY je neprázdná.
 * @return Rozhodnutí; bez vedlejších efektů.
 */
extern st_MZDISK_VIDEO_DRIVER_CHOICE mzdisk_video_driver_choose ( const char *requested, bool unix_desktop,
                                                                  bool driver_already_set, bool x11_display_set );


/**
 * @brief Index tlačítka ImGui pro tlačítko SDL (stejné mapování jako imgui_impl_sdl3.cpp).
 * @param sdl_button Číslo tlačítka SDL (MZDISK_X11_SDL_BUTTON_*).
 * @return 0 (levé), 1 (pravé), 2 (prostřední), 3 (X1), 4 (X2), nebo -1 pro tlačítko, které
 *         backend nesleduje.
 */
extern int mzdisk_x11_mouse_imgui_button ( unsigned sdl_button );


/**
 * @brief Tlačítko SDL pro index tlačítka ImGui (opak mzdisk_x11_mouse_imgui_button()).
 * @param imgui_button Index tlačítka ImGui 0 až MZDISK_X11_MOUSE_BUTTONS - 1.
 * @return Číslo tlačítka SDL (MZDISK_X11_SDL_BUTTON_*), nebo 0 pro index mimo rozsah.
 */
extern unsigned mzdisk_x11_mouse_sdl_button ( int imgui_button );


/**
 * @brief Tlačítka, která aplikace drží za stisknutá, ale globální stav myši je hlásí jako puštěná.
 *
 * @param tracked_mask Bit n = tlačítko ImGui n je podle událostí SDL stisknuté (bity 0 až 4).
 * @param global_state Stav tlačítek z SDL_GetGlobalMouseState() (bity MZDISK_X11_SDL_BUTTON_MASK).
 * @return Maska tlačítek ImGui (bit n = tlačítko n), pro která je třeba poslat puštění;
 *         tlačítko stisknuté jen podle globálního stavu (stisk mimo okna aplikace) se nehlásí.
 */
extern unsigned mzdisk_x11_mouse_released ( unsigned tracked_mask, uint32_t global_state );


/**
 * @brief Rozhodne, zda platí oprava tahu oken ImGui pod X11.
 *
 * @param unix_desktop           true = Linux nebo BSD.
 * @param video_driver           Jméno aktuálního ovladače SDL (SDL_GetCurrentVideoDriver()); smí být NULL.
 * @param viewports_enabled      true = ImGuiConfigFlags_ViewportsEnable je zapnuté.
 * @param platform_has_viewports true = backend hlásí ImGuiBackendFlags_PlatformHasViewports.
 * @return true jen při Linuxu/BSD, ovladači přesně "x11" a zapnutých i podporovaných viewportech.
 */
extern bool mzdisk_x11_mouse_fix_wanted ( bool unix_desktop, const char *video_driver,
                                          bool viewports_enabled, bool platform_has_viewports );


/**
 * @brief Okno, kterému patří puštění klávesy (pod X11 může přijít s ID už zrušeného okna).
 *
 * Modál mimo hlavní okno má vlastní okno systému. Zavře-li ho stisk klávesy (Enter, Esc), okno zanikne dřív,
 * než X server přesune klávesnici jinam, a SDL ohlásí puštění s ID zrušeného okna. Backend ImGui událost
 * neznámého okna zahodí, klávesu má dál za drženou a její příští stisk nezabere (bug 2026-12-17-007).
 *
 * @param event_window ID okna z události SDL_EVENT_KEY_UP.
 * @param window_known true = okno události patří některému viewportu ImGui.
 * @param main_window  ID hlavního okna aplikace (existuje po celý běh).
 * @return @p event_window, nebo @p main_window, když okno události už neexistuje.
 */
extern uint32_t mzdisk_x11_key_up_window ( uint32_t event_window, bool window_known, uint32_t main_window );


/**
 * @brief Bity stran modifikátorů v poli mod událostí klávesnice (hodnoty SDL_KMOD_* ze SDL_keycode.h).
 *
 * Modul je bez SDL, proto má hodnoty vlastní; shodu se SDL hlídá static_assert v x11_support_imgui.cpp.
 */
#define MZDISK_X11_KMOD_LSHIFT 0x0001u  /**< Levý Shift (SDL_KMOD_LSHIFT). */
#define MZDISK_X11_KMOD_RSHIFT 0x0002u  /**< Pravý Shift (SDL_KMOD_RSHIFT). */
#define MZDISK_X11_KMOD_LCTRL  0x0040u  /**< Levý Ctrl (SDL_KMOD_LCTRL). */
#define MZDISK_X11_KMOD_RCTRL  0x0080u  /**< Pravý Ctrl (SDL_KMOD_RCTRL). */
#define MZDISK_X11_KMOD_LALT   0x0100u  /**< Levý Alt (SDL_KMOD_LALT). */
#define MZDISK_X11_KMOD_RALT   0x0200u  /**< Pravý Alt (SDL_KMOD_RALT). */
#define MZDISK_X11_KMOD_LGUI   0x0400u  /**< Levá klávesa Super (SDL_KMOD_LGUI). */
#define MZDISK_X11_KMOD_RGUI   0x0800u  /**< Pravá klávesa Super (SDL_KMOD_RGUI). */

/** @brief Kód klávesy levého Ctrl (SDL_SCANCODE_LCTRL); modifikátory mají kódy 224 až 231 v pořadí LCTRL, LSHIFT,
 *         LALT, LGUI, RCTRL, RSHIFT, RALT, RGUI. */
#define MZDISK_X11_SCANCODE_LCTRL 224u


/**
 * @brief Opraví pole mod události klávesnice podle modifikátorů, které jsou podle událostí opravdu držené.
 *
 * Pod X11 (SDL 3.4.2) může puštění modifikátoru nést v mod stranu, kterou nikdo nestiskl: Ctrl+O otevře souborový
 * dialog jako nové okno ještě s drženým Ctrl, SDL po změně fokusu srovná modifikátory podle XKB na obě strany a puštění
 * levého Ctrl pak hlásí mod = SDL_KMOD_RCTRL. Backend ImGui bere modifikátory jen z mod klávesových událostí, takže by
 * držel Ctrl až do další klávesy a klik by byl Ctrl+klik (bug 2026-12-18-003).
 *
 * Stav @p held se vede z událostí v jejich pořadí (stisk a puštění kláves 224 až 231), ne z SDL_GetKeyboardState():
 * ten platí pro okamžik načtení fronty, rychlé Ctrl+O v jednom snímku by jinak o Ctrl přišlo. Opravuje se jen
 * puštění modifikátoru a jen jeho dvojice stran (Ctrl, Shift, Alt nebo Super): strana, jejíž klávesa podle @p held
 * není držená, se z mod odebere. Jiné události a jiné bity (Caps, Num, Scroll, AltGr = MODE, LEVEL5) beze změny,
 * takže zachycené modifikátory (StickyKeys) přijdou dál se stiskem další klávesy.
 *
 * @param held     Bity MZDISK_X11_KMOD_* držených stran (stav mezi voláními, začíná nulou); aktualizuje se.
 * @param scancode Kód klávesy události (SDL_Scancode).
 * @param down     true = stisk (i opakovaný), false = puštění.
 * @param mod      Pole mod události.
 * @return Opravené mod; mimo puštění modifikátoru @p mod beze změny.
 */
extern uint16_t mzdisk_x11_key_mods_fix ( uint16_t *held, uint32_t scancode, bool down, uint16_t mod );


/** @brief Kolik snímků po sobě musí poloha okna od SDL nesouhlasit s polohou chtěnou ImGui, než ji ImGui převezme. */
#define MZDISK_X11_POS_STABLE_FRAMES 3u


/**
 * @brief Stav hlídání polohy jednoho okna viewportu (mzdisk_x11_pos_watch()); vynulovaný = začátek.
 */
typedef struct st_MZDISK_X11_POS_WATCH {
    int want_x;         /**< Poloha, kterou ImGui naposledy chtěla (minulý snímek). */
    int want_y;         /**< Poloha, kterou ImGui naposledy chtěla (minulý snímek). */
    int os_x;           /**< Poloha okna podle SDL (minulý snímek). */
    int os_y;           /**< Poloha okna podle SDL (minulý snímek). */
    unsigned frames;    /**< Počet snímků po sobě se stejným nesouladem. */
} st_MZDISK_X11_POS_WATCH;


/**
 * @brief Rozhodne, zda má ImGui převzít polohu okna od SDL, protože okno stojí jinde, než ImGui chce.
 *
 * Pod X11 SDL 3.4.2 polohu okna mění jen podle ConfigureNotify a událost SDL_EVENT_WINDOW_MOVED pošle jen při změně.
 * Okno mimo plochu GNOME (mutter) posune zpět; chce-li ho ImGui znovu mimo plochu, mutter ho nechá stát, nic nepřijde
 * a ImGui počítá kliky podle polohy, kde okno není (bug 2026-12-18-001). Nesoulad se proto bere jako skutečný, až když
 * obě polohy stojí MZDISK_X11_POS_STABLE_FRAMES snímků po sobě: přesun, o který ImGui právě žádá (tah okna, srovnání
 * u okraje), SDL ohlásí se zpožděním několika snímků a změna kterékoli polohy počítání začne znovu.
 *
 * @param w      Stav okna; aktualizuje se.
 * @param want_x Poloha, kterou ImGui naposledy předala oknu (ImGuiViewport::LastPlatformPos).
 * @param want_y Poloha, kterou ImGui naposledy předala oknu.
 * @param os_x   Poloha okna podle SDL_GetWindowPosition().
 * @param os_y   Poloha okna podle SDL_GetWindowPosition().
 * @return true = ImGui má polohu převzít (pak počítání začíná znovu); false = nic nedělat.
 */
extern bool mzdisk_x11_pos_watch ( st_MZDISK_X11_POS_WATCH *w, int want_x, int want_y, int os_x, int os_y );

#ifdef __cplusplus
}
#endif

#endif /* MZDISK_X11_SUPPORT_H */
