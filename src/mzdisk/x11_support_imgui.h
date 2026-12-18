/**
 * @file x11_support_imgui.h
 * @brief Běhová část oprav oken v Linuxu a BSD: nápověda ovladače videa SDL před SDL_Init()
 *        a opravy tahu oken ImGui a puštění klávesy pod X11 (rozhodnutí v x11_support.h).
 *
 * Oprava tahu (emulátor mz800new, e52b39d47; změřeno pod XWaylandem v GNOME 50): když kurzor
 * při tahu okna ImGui vyjede z okna (okno se posouvá o snímek později než myš), SDL s ovladačem
 * x11 přestane posílat SDL_EVENT_MOUSE_MOTION a ztratí i SDL_EVENT_MOUSE_BUTTON_UP. Backend ImGui
 * při stisknutém tlačítku globální stav myši nečte, takže okno při tahu stojí a UI se chová,
 * jako by tlačítko zůstalo stisknuté. Dokud je některé tlačítko stisknuté, předá proto oprava
 * každý snímek backendu umělou událost pohybu s polohou z SDL_GetGlobalMouseState() a umělé
 * puštění tlačítka, které globální stav hlásí jako puštěné. Jde přes ImGui_ImplSDL3_ProcessEvent(),
 * takže backend drží svůj stav tlačítek (zachycení myši) v souladu; duplicitní puštění, když
 * skutečná událost dorazí později, ImGui zahodí sám (ImGuiIO::AddMouseButtonEvent).
 *
 * Vendorovaný backend ImGui se nemění. Jen UI vlákno.
 */

#ifndef MZDISK_X11_SUPPORT_IMGUI_H
#define MZDISK_X11_SUPPORT_IMGUI_H

#include <SDL3/SDL.h>

/**
 * @brief Před SDL_Init() požádá SDL o ovladač videa podle mzdisk_video_driver_choose().
 *
 * Zjistí platformu (Linux/BSD), zda ovladač už určuje prostředí (SDL_GetHint() vrací i hodnotu
 * proměnné SDL_VIDEO_DRIVER; starší SDL_VIDEODRIVER se čte zvlášť) a zda je nastavená proměnná
 * DISPLAY, a nastaví SDL_HINT_VIDEO_DRIVER s prioritou normal, u výslovné volby override.
 *
 * @param requested Hodnota volby `--video-driver`; NULL nebo "" = nezadaná (auto).
 * @return Výslovně zadaný ovladač (hodnota jiná než auto), jinak NULL; pro hlášení chyby SDL_Init().
 *         Ukazatel je @p requested, platí stejně dlouho.
 *
 * @pre Před SDL_Init(), hlavní vlákno.
 * @post Nápověda SDL může být nastavená; selhání nastavení vypíše varování na stderr.
 */
const char *mzdisk_video_driver_apply ( const char *requested );

/**
 * @brief Sleduje stisky a puštění tlačítek myši pro opravu tahu pod X11.
 *
 * Volat pro každou událost SDL předanou ImGui_ImplSDL3_ProcessEvent(). Jiné události
 * a tlačítka, která backend nesleduje, ignoruje.
 *
 * @param event Událost SDL (nesmí být NULL).
 */
void mzdisk_x11_mouse_fix_event ( const SDL_Event *event );

/**
 * @brief Doplní polohu myši, puštění tlačítek a držené modifikátory (jen když oprava platí).
 *
 * Polohu a tlačítka bere z globálního stavu myši. Modifikátory (Ctrl, Shift, Alt, Super) jen doplňuje podle
 * SDL_GetModState(), nikdy neruší: po kliku do neaktivního okna s drženým Ctrl by o něm ImGui se starší SDL
 * nevěděl (bug 2026-12-17-008).
 *
 * Volat po ImGui_ImplSDL3_NewFrame() a před ImGui::NewFrame(), s aktuálním kontextem ImGui.
 * Bez stisknutého tlačítka nebo bez okna nic nedělá (kontext ImGui pak není potřeba). Zda oprava
 * platí, rozhodne při prvním stisknutém tlačítku jednou za běh mzdisk_x11_mouse_fix_wanted().
 *
 * @param main_window Hlavní okno aplikace (viewport ImGui; vůči němu se počítá poloha umělých
 *        událostí); smí být NULL.
 */
void mzdisk_x11_mouse_fix_new_frame ( SDL_Window *main_window );

/**
 * @brief Puštění klávesy ve zrušeném okně přesměruje na hlavní okno (mzdisk_x11_key_up_window()).
 *
 * Volat pro každou událost SDL před ImGui_ImplSDL3_ProcessEvent(), s aktuálním kontextem ImGui. Mění jen
 * SDL_EVENT_KEY_UP okna, které ImGui nezná. Na ovladači videa nezávisí: chyba byla zjištěná pod X11, jinde
 * přesměrování nevadí (zda tam puštění zrušeného okna chodí, je [neověřeno]).
 *
 * @param event       Událost SDL (nesmí být NULL); může se změnit event->key.windowID.
 * @param main_window Hlavní okno aplikace (nesmí být NULL).
 */
void mzdisk_x11_key_up_fix_event ( SDL_Event *event, SDL_Window *main_window );

/**
 * @brief Odebere z mod puštění modifikátoru stranu, jejíž klávesa není držená (mzdisk_x11_key_mods_fix()).
 *
 * Volat pro každou událost SDL před ImGui_ImplSDL3_ProcessEvent(), s aktuálním kontextem ImGui. Platí jen tam, kde
 * oprava tahu (Linux/BSD, ovladač x11, viewporty): po Ctrl+O se souborovým dialogem v novém okně SDL 3.4.2 hlásí při
 * puštění levého Ctrl pravý Ctrl a ImGui by Ctrl držel do další klávesy (bug 2026-12-18-003). Modifikátory nikdy
 * nepřidává, doplňování podle SDL_GetModState() při drženém tlačítku myši (bug 2026-12-17-008) zůstává.
 *
 * @param event Událost SDL (nesmí být NULL); u puštění modifikátoru se může změnit event->key.mod.
 */
void mzdisk_x11_key_mods_fix_event ( SDL_Event *event );

/**
 * @brief Okno viewportu, které stojí jinde, než ImGui chce, nechá ImGui převzít skutečnou polohu (mzdisk_x11_pos_watch()).
 *
 * GNOME (mutter) vrátí okno mimo plochu zpět na plochu; chce-li ho ImGui znovu mimo plochu, okno se nepohne, SDL 3.4.2
 * nepošle SDL_EVENT_WINDOW_MOVED a ImGui by kliky v okně počítala posunuté (Settings u levého okraje, bug 2026-12-18-001).
 * Každý snímek porovná u oken viewportů mimo hlavní ImGuiViewportP::LastPlatformPos s SDL_GetWindowPosition();
 * nesoulad, který stojí MZDISK_X11_POS_STABLE_FRAMES snímků, předá ImGui jako PlatformRequestMove, jako by přišla
 * událost přesunu. Platí jen tam, kde oprava tahu (Linux/BSD, ovladač x11, viewporty).
 *
 * @pre Po zpracování událostí snímku, před ImGui::NewFrame(), s aktuálním kontextem ImGui.
 */
void mzdisk_x11_viewport_pos_fix_new_frame ( void );

#endif /* MZDISK_X11_SUPPORT_IMGUI_H */
