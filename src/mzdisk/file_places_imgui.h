/**
 * @file file_places_imgui.h
 * @brief Synchronizace záložek, Recent a rozbalení skupin Places mezi konfigurací a IGFD (C++).
 *
 * Tenká vrstva nad singletonem ImGuiFileDialog (IGFD) a čistě C logikou
 * dir_memory.h. Jednou za snímek (mzdisk_places_frame()) přenáší oběma
 * směry tři druhy dat:
 *  - záložky: skupina Bookmarks (placesBookmarksGroupName) <-> pole
 *    bookmarks a bookmark_count v st_MZDISK_CONFIG,
 *  - Recent: pole recent_dirs -> needitovatelná skupina Recent
 *    (ICON_IGFD_FOLDER_OPEN " " + _("Recent"), pořadí 5),
 *  - rozbalení skupin Bookmarks, Recent a Devices (GroupStruct::opened)
 *    <-> places_bookmarks_open, places_recent_open, places_devices_open.
 *
 * Synchronizace běží "proti naposledy známému" (rozhodnutí R4 plánu):
 * vrstva drží kopii stavu IGFD a kopii stavu konfigurace po poslední
 * synchronizaci. Rozdíl v IGFD je změna uživatele a jde do konfigurace
 * (záložky jen při otevřeném dialogu, příznaky kdykoli); rozdíl
 * v konfiguraci je změna zvenku (Reset Settings, jiná instance) a jde do
 * IGFD (záložky a Recent jen při zavřeném dialogu, příznaky kdykoli).
 * Změna uživatele má přednost před současnou změnou konfigurace.
 *
 * Výsledek OK dialogu se zapíše do Recent (mzdisk_dirs_recent_push()
 * s GetCurrentPath()). Aby se neztratil ani u zřetězených dialogů (jeden
 * se zavře a další otevře ve stejném snímku), volá se před každým
 * OpenDialog() mzdisk_places_before_open() (rozhodnutí R3 plánu).
 *
 * Vše jen z UI vlákna a mimo ImGuiFileDialog::Display().
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_FILE_PLACES_IMGUI_H
#define MZDISK_FILE_PLACES_IMGUI_H

#include <stdbool.h>

extern "C" {
#include "config.h"
}


/**
 * @brief Volá se těsně před každým ImGuiFileDialog::OpenDialog().
 *
 * Předá stav dialogu automatu mzdisk_dlg_track_before_open(). Když se
 * předchozí sledovaný dialog v tomto snímku zavřel a ještě nebyl vyzvednut
 * (zřetězené dialogy), vyzvedne jeho výsledek hned: při IsOk() si
 * zapamatuje GetCurrentPath(). Zapamatovaný adresář zapíše do konfigurace
 * až nejbližší mzdisk_places_frame(), který také ohlásí uložení.
 *
 * Je-li dialog už otevřený (OpenDialog() pak nic neotevře), nedělá nic.
 *
 * @pre UI vlákno, mimo ImGuiFileDialog::Display().
 * @post Sledování je ve stavu "požadováno" (MZDISK_DLG_TRACK_REQUESTED),
 *       pokud dialog nebyl otevřený.
 * @note Vedlejší efekt: mění jen vnitřní stav vrstvy, konfiguraci ani IGFD ne.
 */
void mzdisk_places_before_open ( void );


/**
 * @brief Jednou za snímek synchronizuje konfiguraci a skupiny Places v IGFD.
 *
 * Pořadí kroků:
 *  1. První volání načte záložky, Recent a příznaky rozbalení z @p cfg do
 *     IGFD (skupina Recent vznikne zde) a vezme obě kopie stavu.
 *  2. mzdisk_dlg_track_frame(): když se sledovaný dialog zavřel s IsOk(),
 *     zapíše GetCurrentPath() do Recent (mzdisk_dirs_recent_push());
 *     totéž pro výsledek vyzvednutý v mzdisk_places_before_open().
 *  3. Změny v IGFD proti kopii IGFD do @p cfg: záložky jen při otevřeném
 *     dialogu (nebo v prvním snímku po jeho zavření, aby se neztratila
 *     úprava z posledního snímku dialogu) přes mzdisk_dirs_bookmarks_assign();
 *     příznaky opened kdykoli. Dokud uživatel přejmenovává záložku (dialog je
 *     otevřený a skupina Bookmarks má selectedPlaceForEdition >= 0; IGFD píše
 *     jméno při každém znaku), se záložky neberou; vezmou se jednou po konci
 *     editace nebo v prvním snímku po zavření dialogu. Odmítnutá záložka
 *     (rejected > 0; prázdná cesta, příliš dlouhá cesta nebo víc než 32 záložek)
 *     zůstane v IGFD do restartu nebo do příští změny záložek z jiné instance
 *     (kdy se IGFD přenačte z konfigurace) a na stderr se vypíše varování.
 *  4. Změny v @p cfg proti kopii konfigurace do IGFD: příznaky kdykoli,
 *     záložky a Recent jen při zavřeném dialogu (jinak se odloží do jeho
 *     zavření). Položky změněné v kroku 3 se v tomto snímku nepřepisují.
 *  5. Přestavba skupiny Recent, když se seznam Recent změnil.
 *
 * @param cfg Konfigurace aplikace (čte a při změně uživatelem mění
 *            recent_dirs, bookmarks a places_*_open). NULL = nic, false.
 * @return true, když kroky 2 nebo 3 změnily @p cfg (volající má uložit
 *         mzdisk.ini); false, když se @p cfg nezměnil nebo se jen
 *         převzala změna konfigurace do IGFD.
 * @pre UI vlákno, mimo ImGuiFileDialog::Display() (v hlavní smyčce mimo
 *      ImGui::NewFrame() a ImGui::Render()).
 * @post Kopie stavu IGFD a konfigurace odpovídají stavu po synchronizaci
 *       (kromě odložených změn konfigurace při otevřeném dialogu).
 * @note Vedlejší efekt: mění skupiny Places singletonu IGFD a při
 *       rejected > 0 píše na stderr.
 */
bool mzdisk_places_frame ( st_MZDISK_CONFIG *cfg );


/**
 * @brief Vrátí vnitřní stav vrstvy na počáteční (jen testy).
 *
 * Zapomene kopie stavu, sledování dialogu a odložený výsledek a odebere
 * z IGFD skupinu Recent; další mzdisk_places_frame() se chová jako první
 * volání. Záložky ve skupině Bookmarks ani otevřený dialog neruší (první
 * volání záložky přepíše z konfigurace).
 *
 * @pre UI vlákno, mimo ImGuiFileDialog::Display().
 */
void mzdisk_places_reset_for_tests ( void );


#endif /* MZDISK_FILE_PLACES_IMGUI_H */
