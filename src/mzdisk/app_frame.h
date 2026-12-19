/**
 * @file app_frame.h
 * @brief Čistá logika rámu aplikace (bez ImGui): položky navigace, dostupnost
 *        a rozlišení aktivního panelu, rozdělení cesty, šířka navigace,
 *        rozpoznání akordu zkratky a druh obsahu stavového řádku.
 *
 * Render navigace a prázdného stavu používá tyto funkce; logika je oddělená,
 * aby šla testovat bez ImGui a SDL3 (viz tests/gui/test_app_frame.c).
 */

#ifndef MZDISK_APP_FRAME_H
#define MZDISK_APP_FRAME_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "media.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Výška pásu lišty rámu okna session v logických px (pod menu lištou).
 *
 * Rovná se UI_CONTROL_H + 2 x FRAME_TOOLBAR_PAD_Y v app_imgui.cpp (shodu
 * hlídá static_assert tamtéž). Okno Create New Disk podle ní určuje
 * nejvyšší dovolenou horní hranu, když se pod 12 % výšky nevejde
 * (panel_create_window_top()).
 */
#define MZDISK_FRAME_TOOLBAR_H 40.0f

/**
 * @brief Skupiny položek navigace.
 */
typedef enum en_MZDISK_NAV_GROUP {
    MZDISK_NAV_GROUP_DISK = 0,  /**< Skupina "Disk" (Info, Geometry, Boot Sector). */
    MZDISK_NAV_GROUP_DATA,      /**< Skupina "Data" (Block Map, Hexdump). */
    MZDISK_NAV_GROUP_FS,        /**< Skupina "Filesystem" (Directory, Maintenance); jen pro disk s FS panely. */
    MZDISK_NAV_GROUP_COUNT      /**< Počet skupin (sentinel). */
} en_MZDISK_NAV_GROUP;

/**
 * @brief Druh obsahu levé části stavového řádku rámu okna.
 *
 * Výsledek mzdisk_frame_status_kind(); text skládá
 * mzdisk_session_last_op_text(), tón render (render_statusline()
 * v app_imgui.cpp).
 */
typedef enum en_MZDISK_FRAME_STATUS {
    MZDISK_FRAME_STATUS_NO_DISK = 0, /**< Bez disku: "No disk loaded", vpravo nic. */
    MZDISK_FRAME_STATUS_IDLE,        /**< Disk bez výsledku operace: prázdný text, vpravo počet stop. */
    MZDISK_FRAME_STATUS_OP_OK,       /**< "<op> - OK" (tón UI_STATUS_OK, zeleně); vpravo počet stop. */
    MZDISK_FRAME_STATUS_OP_FAILED,   /**< "<op> - FAILED" (tón UI_STATUS_ERROR, červeně); vpravo počet stop jen s diskem. */
    MZDISK_FRAME_STATUS_OP_WARN      /**< Operace s nálezy, "<op> - N files with errors" (tón UI_STATUS_WARN, UI_COL_AMBER); jen s diskem, vpravo počet stop. */
} en_MZDISK_FRAME_STATUS;

/**
 * @brief Jedna položka navigace.
 *
 * Řetězce jsou statické (neuvolňují se). Popisek je značený N_() a překládá
 * se až při renderu; ikona je UTF-8 kód glyfu Lucide.
 */
typedef struct st_MZDISK_NAV_ITEM {
    int tab;                /**< Záložka (en_MZDISK_TAB). */
    int group;              /**< Skupina (en_MZDISK_NAV_GROUP). */
    const char *label;      /**< Anglický popisek (zdroj pro překlad). */
    const char *icon;       /**< UTF-8 kód ikony (ICON_LC_*). */
} st_MZDISK_NAV_ITEM;

/**
 * @brief Vrátí seznam všech položek navigace v zobrazovaném pořadí.
 *
 * Pořadí je zároveň pořadí zkratek Ctrl+1 až Ctrl+7 (mzdisk_frame_tab_for_digit()).
 * Položka už není indexovaná tabem: MZDISK_TAB_GEOMETRY_EDIT položku nemá
 * (Geometry Edit je od D4 součástí panelu Geometry), takže index položky
 * od Boot Sector dál je o jedna menší než její tab.
 *
 * @param[out] items Ukazatel na statické pole položek (smí být NULL).
 * @return Počet položek (7): Info, Geometry, Boot Sector, Block Map, Hexdump,
 *         Directory, Maintenance.
 */
extern int mzdisk_frame_nav_items ( const st_MZDISK_NAV_ITEM **items );

/**
 * @brief Vrátí anglický popisek skupiny navigace (značený N_()).
 *
 * @param group Skupina (en_MZDISK_NAV_GROUP).
 * @return Popisek, nebo "" pro neplatnou skupinu.
 */
extern const char *mzdisk_frame_group_label ( int group );

/**
 * @brief Zjistí, zda je záložka dostupná.
 *
 * @param tab Záložka (en_MZDISK_TAB).
 * @param fs_panels true pokud má session FS panely (viz mzdisk_session_has_fs_panels).
 * @return true pro platnou záložku s položkou navigace; FS_DIR a FS_MAINT jen
 *         při fs_panels == true; false pro MZDISK_TAB_GEOMETRY_EDIT (není
 *         samostatný panel) a pro tab mimo rozsah.
 */
extern bool mzdisk_frame_tab_available ( int tab, bool fs_panels );

/**
 * @brief Zjistí, zda panel při vykreslení čte sektory disku.
 *
 * Během úlohy session (defragmentace) se takový panel nevykreslí a místo
 * obsahu se ukáže pruh upozornění: sektorové I/O z UI vlákna by se
 * souběžně s pracovním vláknem dotklo cache disku (`disc->cache`).
 *
 * @param tab Záložka (en_MZDISK_TAB).
 * @return true pro HEXDUMP, BLOCK_MAP a BOOT_SECTOR; false pro ostatní
 *         (GEOMETRY kreslí jen data z načtení a během úlohy sám nahradí
 *         sloupec úprav pruhem) a pro tab mimo rozsah.
 */
extern bool mzdisk_frame_tab_reads_disk ( int tab );

/**
 * @brief Zjistí, zda je panel pohledem, který se po zápisu na disk obnovuje.
 *
 * Pohledy kreslí data spočítaná z disku a samy po cizím zápisu (Hexdump,
 * Raw I/O, adresář, Boot Sector) nevědí, že zastaraly. Rám předá výsledek
 * mzdisk_session_views_frame(): při zobrazeném pohledu a `views_stale` se
 * přepočítají Block Map, Info, Boot Sector a Hexdump (dávka D5).
 *
 * @param tab Záložka (en_MZDISK_TAB).
 * @return true pro INFO, BLOCK_MAP, BOOT_SECTOR a HEXDUMP; false pro
 *         ostatní (Geometry se obnovuje reload_panels, adresář a údržba
 *         panel_X_load() svého panelu) a pro tab mimo rozsah.
 */
extern bool mzdisk_frame_tab_is_view ( int tab );

/**
 * @brief Převede požadovanou záložku na platnou.
 *
 * Hodnota MZDISK_TAB_GEOMETRY_EDIT (active_tab ze starší verze, alias
 * `--shot-tab geometry-edit`) se převede na sloučený panel Geometry.
 *
 * @param requested Požadovaná záložka (může být i neplatná).
 * @param fs_panels true pokud má session FS panely.
 * @return MZDISK_TAB_GEOMETRY pro MZDISK_TAB_GEOMETRY_EDIT; requested, je-li
 *         dostupná; jinak MZDISK_TAB_INFO.
 */
extern int mzdisk_frame_resolve_tab ( int requested, bool fs_panels );

/**
 * @brief Mapuje číslici klávesové zkratky na záložku.
 *
 * @param digit Číslice 1..7 (pořadí položek mzdisk_frame_nav_items()).
 * @return Záložka položky navigace digit - 1 (5 = Hexdump, 6 = Directory,
 *         7 = Maintenance); pro jinou číslici -1.
 */
extern int mzdisk_frame_tab_for_digit ( int digit );

/**
 * @brief Zjistí, zda je záložka dostupná pro médium okna.
 *
 * Quick Disk (etapa A, R5 plánu) používá sloty INFO, BLOCK_MAP (panel Track),
 * HEXDUMP, FS_DIR (Directory) a FS_MAINT (Maintenance) bez ohledu na
 * @p fs_panels: výpis souborů má každý obraz. Geometry, Boot Sector (a tím
 * i Raw I/O a Defrag) u QD nejsou. Hodnoty enum a klíče v mzdisk.ini se nemění.
 *
 * @param tab       Záložka (en_MZDISK_TAB).
 * @param media     Médium okna (en_MZDISK_MEDIA).
 * @param fs_panels Session s DSK má FS panely (platí jen pro MZDISK_MEDIA_DSK).
 * @return DSK: mzdisk_frame_tab_available ( tab, fs_panels ); QD: true jen pro
 *         uvedených 5 slotů; EMPTY a neznámé médium: false.
 */
extern bool mzdisk_frame_tab_available_media ( int tab, en_MZDISK_MEDIA media, bool fs_panels );

/**
 * @brief Převede požadovanou záložku na platnou pro médium okna.
 *
 * @param requested Požadovaná záložka (může být i neplatná).
 * @param media     Médium okna.
 * @param fs_panels Session s DSK má FS panely.
 * @return DSK: mzdisk_frame_resolve_tab ( requested, fs_panels ); jinak
 *         requested, je-li dostupná (mzdisk_frame_tab_available_media()),
 *         jinak MZDISK_TAB_INFO (u QD i pro Geometry Edit).
 */
extern int mzdisk_frame_resolve_tab_media ( int requested, en_MZDISK_MEDIA media, bool fs_panels );

/**
 * @brief Mapuje číslici zkratky Ctrl+číslice na záložku dostupnou pro médium.
 *
 * Číslo zůstává pořadím položky navigace (zkratky se nepřečíslovávají),
 * u QD tedy Ctrl+1 Info, Ctrl+4 Track, Ctrl+5 Hexdump, Ctrl+6 Directory,
 * Ctrl+7 Maintenance; Ctrl+2 a Ctrl+3 nic.
 *
 * @param digit     Číslice 1..7.
 * @param media     Médium okna.
 * @param fs_panels Session s DSK má FS panely.
 * @return Záložka mzdisk_frame_tab_for_digit ( digit ), je-li pro médium
 *         dostupná; jinak -1.
 */
extern int mzdisk_frame_tab_for_digit_media ( int digit, en_MZDISK_MEDIA media, bool fs_panels );

/**
 * @brief Popisek položky navigace (a menu View) pro médium okna jako msgid.
 *
 * @param tab   Záložka (en_MZDISK_TAB).
 * @param media Médium okna.
 * @return Popisek položky (st_MZDISK_NAV_ITEM::label); u QD slot BLOCK_MAP
 *         "Track"; "" pro záložku bez položky (Geometry Edit, mimo rozsah).
 */
extern const char *mzdisk_frame_nav_label ( int tab, en_MZDISK_MEDIA media );

/**
 * @brief Ikona položky navigace (a menu View) pro médium okna.
 *
 * U Quick Disku má slot BLOCK_MAP (Track) ikonu Lucide "activity" (U+E038,
 * vodorovná osa), jinou než mřížka Block Map; ostatní sloty ikonu své položky.
 *
 * @param tab   Záložka (en_MZDISK_TAB).
 * @param media Médium okna.
 * @return UTF-8 kód ikony (statický řetězec); "" pro záložku bez položky.
 */
extern const char *mzdisk_frame_nav_icon ( int tab, en_MZDISK_MEDIA media );

/**
 * @brief Popisek skupiny navigace pro médium okna jako msgid.
 *
 * @param group Skupina (en_MZDISK_NAV_GROUP).
 * @param media Médium okna.
 * @return mzdisk_frame_group_label ( group ); u QD skupina
 *         MZDISK_NAV_GROUP_FS "Files" (studie 03-gui).
 */
extern const char *mzdisk_frame_group_label_media ( int group, en_MZDISK_MEDIA media );

/**
 * @brief Spočítá šířku navigačního panelu.
 *
 * Vzorec K08 nezávisí na velikosti písma; šířky musí být změřené písmem a velikostí,
 * kterými se popisky kreslí (GUI: položky UI_FONT_BASE, skupiny verzálkami UI_FONT_SMALL,
 * viz mzdisk_frame_nav_width_px() v app_frame_imgui.h).
 *
 * @param label_widths_logical Šířky popisků v logických px (smí být NULL při count == 0).
 * @param count Počet popisků.
 * @return max(200, nejširší popisek + 60) v logických px; 200 pro count <= 0.
 */
extern float mzdisk_frame_nav_width ( const float *label_widths_logical, int count );

/**
 * @brief Rozdělí cestu na adresář a jméno souboru.
 *
 * Oddělovač je poslední '/' nebo '\\'. Adresář se zkopíruje bez oddělovače,
 * vždy ukončený nulou a zkrácený na dir_size - 1 znaků.
 *
 * @param path Cesta (NULL se chová jako "").
 * @param[out] dir Buffer pro adresář; při NULL nebo dir_size == 0 se nezapisuje.
 * @param dir_size Velikost bufferu dir.
 * @return Ukazatel na začátek jména souboru uvnitř path ("" pro NULL path).
 */
extern const char *mzdisk_frame_split_path ( const char *path, char *dir, size_t dir_size );

/**
 * @brief Počet zobrazených řádků nedávných souborů.
 *
 * @param recent_count Počet nedávných souborů.
 * @return min(6, max(0, recent_count)).
 */
extern int mzdisk_frame_recent_rows ( int recent_count );

/**
 * @brief Rozvržení sloupce prázdného stavu: horní odsazení a výška oblasti Nedávných.
 *
 * Když se sloupec (odsazení + ostatní obsah + všechny řádky + dolní okraj) vejde
 * do okna, odsazení zůstane výchozí a oblast má výšku všech řádků (bez posuvníku).
 * Jinak se nejprve zmenšuje odsazení, nejvýš na pad_px; když se ani pak nevejde,
 * dostane oblast zbytek win_h - pad_px - pad_px - other_h, nejméně však
 * min(rows, 2) řádků, a seznam se posouvá posuvníkem. Čistá funkce bez stavu.
 *
 * @param win_h Výška okna těla v px.
 * @param top_px Výchozí horní odsazení (win_h * EMPTY_TOP_FRAC).
 * @param pad_px Nejmenší odsazení shora a dolní okraj (UI_WINDOW_PAD v px).
 * @param other_h Výška sloupce bez řádků Nedávných v px.
 * @param row_h Výška jednoho řádku v px.
 * @param rows Počet řádků Nedávných; hodnota <= 0 dává výšku oblasti 0.
 * @param[out] top_out Výsledné horní odsazení; nesmí být NULL.
 * @param[out] list_h_out Výsledná výška oblasti Nedávných; nesmí být NULL.
 * @post pad_px <= *top_out <= top_px (je-li top_px >= pad_px) a
 *       *list_h_out <= rows * row_h.
 */
extern void mzdisk_frame_empty_fit ( float win_h, float top_px, float pad_px, float other_h,
                                     float row_h, int rows, float *top_out, float *list_h_out );

/**
 * @brief Zjistí, zda stav modifikátorů tvoří akord klávesové zkratky Ctrl+klávesa.
 *
 * Zkratkou je jen Ctrl bez Alt. Na Windows posílá AltGr (pravý Alt na
 * rozloženích jako cs, de, pl) stejné modifikátory jako Ctrl+Alt a slouží
 * k psaní znaků (např. @ # $ { } [ ] | ~ a zpětné lomítko); proto Ctrl+Alt
 * zkratkou není, jinak by AltGr+písmeno vyvolalo zkratku Ctrl+písmeno
 * (např. Ctrl+Q = Exit, Ctrl+W = Close) a AltGr+číslice přepnulo panel.
 * Shift se nevyhodnocuje (rozlišují ho jednotlivé zkratky).
 * Stejné pravidlo používá ImGui pro ignorování znaků v InputText
 * ((io.KeyCtrl && !io.KeyAlt) v imgui_widgets.cpp).
 *
 * @param ctrl Stisknutý Ctrl (io.KeyCtrl).
 * @param alt  Stisknutý Alt (io.KeyAlt).
 * @return true právě při ctrl && !alt.
 */
extern bool mzdisk_frame_is_shortcut_chord ( bool ctrl, bool alt );

/**
 * @brief Určí druh obsahu levé části stavového řádku.
 *
 * S diskem se ukazuje výsledek poslední operace (LAST_OP_NONE = prázdný
 * text). Bez disku se ukazuje "No disk loaded", kromě selhané operace
 * (typicky neúspěšné otevření disku z RECENT nebo File > Open v okně bez
 * disku), aby uživatel dostal zpětnou vazbu i bez načteného disku. Úspěch
 * ani výsledek s nálezy (LAST_OP_WARN) se bez disku nezobrazuje (taková
 * session nevzniká; stav by byl zastaralý). S diskem: LAST_OP_OK ->
 * MZDISK_FRAME_STATUS_OP_OK, LAST_OP_WARN -> MZDISK_FRAME_STATUS_OP_WARN,
 * LAST_OP_FAILED -> MZDISK_FRAME_STATUS_OP_FAILED.
 *
 * @param has_disk       Session má načtené médium, DSK nebo Quick Disk
 *                       (mzdisk_session_has_media(); NULL session = false).
 * @param last_op_status Hodnota en_LAST_OP_STATUS (neznámá hodnota se chová
 *                       jako LAST_OP_NONE).
 * @return Hodnota en_MZDISK_FRAME_STATUS.
 */
extern int mzdisk_frame_status_kind ( bool has_disk, int last_op_status );

/**
 * @brief Převede velikost v bajtech na celé KB zaokrouhlené na nejbližší (K19).
 *
 * Jediné místo převodu pro kartu disku v navigaci, panel Info a souhrn
 * okna Create New Disk, aby tytéž bajty dávaly všude stejné číslo
 * (dřív karta a Info useknuly 736768 B na 719 KB a Create zaokrouhlil
 * na 720 KB, bug 2026-12-10-005). Polovina KB (512 B) se zaokrouhlí nahoru.
 *
 * @param bytes Velikost v bajtech.
 * @return (bytes + 512) / 1024, oříznuté na UINT32_MAX.
 */
extern uint32_t mzdisk_frame_size_kb ( uint64_t bytes );

/**
 * @brief Patří klíč souborového dialogu IGFD panelu dané session (M7 D6)?
 *
 * Panely Boot Sector, CP/M, FSMZ, MRS a Directory a Maintenance Quick Disku otevírají dialogy s klíčem
 * "<P>Dlg-<id>" (P je BootGet, BootPut, CpmGet, CpmPut, CpmGetMzf,
 * CpmPutMzf, FsmzGet, FsmzPut, MrsGet, MrsPut, MrsGetRaw, MrsPutRaw, QdGet, QdPut nebo QdConv;
 * id je session->id desítkově, viz klíče v panel_*_imgui.cpp). Tyto
 * dialogy kreslí jen jejich panel, takže po přepnutí panelu osiří; rám je
 * zavírá (mzdisk_file_dialogs_close_panel()). Dialogy rámu a Raw I/O
 * (RawIOFileDlg-<id>, OpenDiskDlg, SaveAsDiskDlg) sem nepatří: kreslí se
 * nezávisle na aktivním panelu.
 *
 * @param key        Klíč dialogu (IGFD GetOpenedKey()); NULL = false.
 * @param session_id Id session.
 * @return true = klíč má tvar "<P>Dlg-<id>" se známou předponou P,
 *         id jsou jen desítkové číslice (aspoň jedna, bez dalších znaků)
 *         a rovná se @p session_id; jinak false.
 */
extern bool mzdisk_frame_dialog_key_is_panel ( const char *key, uint64_t session_id );

/**
 * @brief Má se hlavní okno po startu jednou vynést nad spouštěcí konzoli?
 *
 * Spuštění z konzole na Windows nechá okno pod ní (konzole drží popředí);
 * rám ho proto po prvním vykresleném snímku vynese (app_window_raise_once()
 * v app_imgui.cpp, postup převzatý ze zardozu ZAR-194/195). Režim snímků
 * okno nikdy nevynáší, aby automatizace nebrala uživateli popředí; totéž
 * vypne proměnná prostředí MZDISK_NO_WINDOW_RAISE.
 *
 * @param shot_mode true = režim snímků (--shot-*).
 * @param env_no_raise Hodnota MZDISK_NO_WINDOW_RAISE (getenv), NULL = nenastavená.
 * @return true = vynést; false v režimu snímků nebo když je @p env_no_raise
 *         neprázdné a jiné než "0" (hodnota "0" vynesení vědomě ponechá).
 */
extern bool mzdisk_frame_window_raise_wanted ( bool shot_mode, const char *env_no_raise );

/** @brief Pauza po snímku v ms, když je hlavní okno minimalizované a jiné okno vidět (asi 60 snímků za sekundu). */
#define MZDISK_FRAME_DELAY_OTHER_MS   16

/** @brief Pauza po snímku v ms, když jsou minimalizovaná všechna okna. */
#define MZDISK_FRAME_DELAY_HIDDEN_MS  100

/**
 * @brief Jak dlouho má hlavní smyčka po snímku čekat, když neukazuje hlavní okno (bug 2026-12-19-005).
 *
 * Tempo jinak dává výměna bufferů hlavního okna (VSync). Minimalizované okno se nekreslí, ale snímky běžet musí:
 * kreslí se v nich odpojená okna, přebírají skončené úlohy a otevírají dotazy při ukončení.
 *
 * @param main_minimized Hlavní okno je minimalizované (v režimu snímků předej false, minimalizaci ignoruje).
 * @param other_visible  Některé další okno programu je vidět.
 * @return 0 = hlavní okno je vidět, tempo dá výměna bufferů; jinak počet milisekund.
 */
extern unsigned mzdisk_frame_minimized_delay_ms ( bool main_minimized, bool other_visible );

/**
 * @brief Je po vynesení okna potřeba nechat SDL znovu vyhodnotit klávesový fokus?
 *
 * SDL 3.4 na Windows při vynesení s SDL_HINT_FORCE_RAISEWINDOW zahodí
 * WM_ACTIVATE a WM_SETFOCUS, protože přijdou dřív, než GetForegroundWindow()
 * okno vrací: okno je v popředí, ale SDL o fokusu neví a klávesy chodí
 * s ID okna 0 (změřeno v zardozu, ZAR-195). Rám pak oknu pošle jednu
 * WM_SETFOCUS.
 *
 * @param os_foreground_is_window Systém hlásí okno v popředí.
 * @param sdl_keyboard_focus_is_window SDL okno považuje za okno s klávesovým fokusem.
 * @return true právě tehdy, když je okno v popředí systému a SDL o jeho fokusu neví.
 */
extern bool mzdisk_frame_focus_resync_needed ( bool os_foreground_is_window, bool sdl_keyboard_focus_is_window );

/**
 * @brief Co udělat s textovým vstupem SDL v tomto snímku (mzdisk_frame_text_input_action()).
 */
typedef enum en_MZDISK_FRAME_TEXT_INPUT {
    MZDISK_FRAME_TEXT_INPUT_KEEP = 0,   /**< Nic neměnit. */
    MZDISK_FRAME_TEXT_INPUT_START,      /**< Zapnout textový vstup na okně s klávesovým fokusem a převzít ho. */
    MZDISK_FRAME_TEXT_INPUT_STOP,       /**< Vypnout textový vstup, který rám dřív zapnul, a pustit ho. */
} en_MZDISK_FRAME_TEXT_INPUT;

/**
 * @brief Rozhodne o textovém vstupu SDL pro editaci ASCII sloupce Hexdumpu (bug 2026-12-10-002).
 *
 * SDL3 doručuje znaky (SDL_EVENT_TEXT_INPUT, tedy io.InputQueueCharacters) jen při zapnutém
 * textovém vstupu okna; backend ImGui ho zapíná jen pro aktivní InputText. Znaky psané přes
 * AltGr (@ # $ { } [ ] na rozloženích cs, de, pl) Hexdump bere jen ze znakové fronty, proto ho
 * rám během editace zapíná sám. Nejde přes ImGuiPlatformImeData.WantTextInput: to by nastavilo
 * io.WantTextInput, které vypne zkratky aplikace (Ctrl+S, Ctrl+1..7) i směrování zkratek ImGui.
 *
 * Pravidla: vstup zapnutý rámem na okně bez fokusu se vypne (příští snímek ho zapne na okně
 * s fokusem); při want se zapne na okně s fokusem, pokud tam ještě neběží; bez want se vstup
 * zapnutý rámem vypne, ledaže ho právě potřebuje InputText ImGui; vstupu, který zapnul backend,
 * se rám nedotkne.
 *
 * @param want             Hexdump v tomto snímku edituje ASCII sloupec a smí brát klávesy.
 * @param has_focus        Některé okno aplikace má klávesový fokus SDL.
 * @param focus_active     Na okně s fokusem je textový vstup zapnutý (kýmkoli).
 * @param owned            Rám drží textový vstup, který sám zapnul.
 * @param owned_is_focus   Okno s rámem zapnutým vstupem je okno s fokusem.
 * @param imgui_text_input io.WantTextInput (aktivní InputText ImGui).
 * @return Akce pro tento snímek.
 */
extern en_MZDISK_FRAME_TEXT_INPUT mzdisk_frame_text_input_action ( bool want, bool has_focus, bool focus_active,
                                                                   bool owned, bool owned_is_focus,
                                                                   bool imgui_text_input );

/** @brief Nejvýš kolik procent využitelné plochy displeje zabere výchozí hlavní okno. */
#define MZDISK_FRAME_WINDOW_USABLE_PCT 90

/**
 * @brief Počáteční velikost hlavního okna podle měřítka displeje.
 *
 * Obsah okna se kreslí v měřítku displeje (ui_scale_set_monitor() se
 * SDL_GetWindowDisplayScale()), velikost okna ale SDL bere v souřadnicích
 * okna. Bez přepočtu by okno na displeji s měřítkem 2,0 (Linux pod XWaylandem
 * s Xft.dpi 192) mělo jen polovinu zamýšlené logické velikosti. Výchozí
 * rozměr se proto násobí měřítkem a ořízne na MZDISK_FRAME_WINDOW_USABLE_PCT %
 * využitelné plochy displeje (rezerva na rám, titulek a posun po vytvoření).
 * Režim snímků počítá velikost okna sám (z --shot-size) a funkci nevolá.
 *
 * Velikost okna i měřítko UI jsou v souřadnicích okna, hustota pixelů do nich nepatří. Okno
 * se SDL_WINDOW_HIGH_PIXEL_DENSITY (macOS) ji má v SDL_GetWindowDisplayScale() navíc, aplikace ji
 * proto dělí (app_monitor_scale() v app_imgui.cpp). Výsledek se pak rovná content scale displeje,
 * ze kterého volající bere @p scale.
 *
 * @param base_w Výchozí šířka v logických px (MZDISK_DEFAULT_WINDOW_WIDTH), > 0.
 * @param base_h Výchozí výška v logických px (MZDISK_DEFAULT_WINDOW_HEIGHT), > 0.
 * @param scale Měřítko UI z monitoru (--ui-dpi-scale, jinak
 *              SDL_GetDisplayContentScale()); hodnota mimo UI_SCALE_MONITOR_MIN
 *              až UI_SCALE_MONITOR_MAX, NaN nebo nekonečno se bere jako 1,0
 *              (stejně jako ui_scale_set_monitor()).
 * @param usable_w Šířka využitelné plochy displeje v souřadnicích okna;
 *                 <= 0 = neznámá, šířka se neořezává.
 * @param usable_h Výška využitelné plochy displeje; <= 0 = neznámá.
 * @param[out] out_w Šířka okna v souřadnicích okna (nesmí být NULL).
 * @param[out] out_h Výška okna v souřadnicích okna (nesmí být NULL).
 * @post *out_w = base_w * scale zaokrouhlené na celé px, nejvýš
 *       usable_w * MZDISK_FRAME_WINDOW_USABLE_PCT / 100 (je-li plocha známá);
 *       obdobně *out_h. Oba rozměry jsou aspoň 1.
 */
extern void mzdisk_frame_initial_window_size ( int base_w, int base_h, float scale,
                                               int usable_w, int usable_h, int *out_w, int *out_h );

/**
 * @brief Poloha okna na jedné ose omezená tak, aby okno i s rámem leželo ve využitelné ploše.
 *
 * Rám po vytvoření posune hlavní okno o náhodný offset, aby okna více instancí
 * neležela přesně na sobě (audit L-20). Bez omezení by okno blízké velikosti
 * plochy přesáhlo její okraj a titulek mohl skončit mimo obrazovku.
 *
 * @param pos Požadovaná poloha klientské oblasti v souřadnicích okna.
 * @param len Rozměr klientské oblasti na této ose.
 * @param border_lo Rám před klientskou oblastí (vlevo, nahoře s titulkem); záporný = 0.
 * @param border_hi Rám za klientskou oblastí (vpravo, dole); záporný = 0.
 * @param usable_pos Začátek využitelné plochy displeje.
 * @param usable_len Délka využitelné plochy; <= 0 = neznámá, @p pos se vrátí beze změny.
 * @return Poloha v rozsahu usable_pos + border_lo až
 *         usable_pos + usable_len - len - border_hi. Když se okno s rámem
 *         nevejde, usable_pos + border_lo (titulek a levý okraj zůstanou vidět).
 */
extern int mzdisk_frame_clamp_window_axis ( int pos, int len, int border_lo, int border_hi,
                                            int usable_pos, int usable_len );

/**
 * @brief Počáteční poloha a rozměr dalšího okna disku na jedné ose.
 *
 * Nové okno je stejně velké jako hlavní, nejvýš MZDISK_FRAME_WINDOW_USABLE_PCT % plochy (hlavní přes celou obrazovku by jinak
 * zakrylo úplně), a posunuté o @p offset tak, aby celé zůstalo na ploše.
 *
 * @param main_pos Začátek hlavního okna na této ose.
 * @param main_len Rozměr hlavního okna; <= 0 (minimalizované) = použije se @p default_len.
 * @param default_len Výchozí rozměr okna, > 0.
 * @param work_pos Začátek plochy: využitelná plocha monitoru, bez samostatných oken systému (Wayland) vnitřek hlavního okna.
 * @param work_len Délka plochy; <= 0 = neznámá, rozměr ani poloha se neomezují.
 * @param offset Posun proti hlavnímu oknu.
 * @param[out] pos Poloha nového okna (nesmí být NULL).
 * @param[out] len Rozměr nového okna, aspoň 1 (nesmí být NULL).
 */
extern void mzdisk_frame_new_window_axis ( int main_pos, int main_len, int default_len, int work_pos, int work_len,
                                           int offset, int *pos, int *len );

#ifdef __cplusplus
}
#endif

#endif /* MZDISK_APP_FRAME_H */
