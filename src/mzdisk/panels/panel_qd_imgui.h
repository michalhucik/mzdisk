/**
 * @file panel_qd_imgui.h
 * @brief ImGui render panelu Directory Quick Disku (lišta, tabulka, detail, modály a souborové dialogy).
 *
 * Tenká zobrazovací vrstva nad modelem panel_qd.h podle sdíleného vzoru
 * adresáře (panel_dir_imgui.h). Úpravy volají funkce modelu; výsledek
 * snímku (zápis, operace pro stavový řádek, požadavek na přepnutí panelu)
 * vrací st_PANEL_QD_FRAME, aby ho rám okna zapsal do session.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_IMGUI_H
#define MZDISK_PANEL_QD_IMGUI_H

#include <stdbool.h>
#include <stdint.h>

#include "panels/panel_qd.h"
#include "panels/panel_qd_info.h"

#ifdef __cplusplus
extern "C" {
#endif

#include "config.h"
#include "dialogs.h"
#include "disk_session.h"


/**
 * @brief Výsledek jednoho snímku panelu Directory Quick Disku.
 *
 * Invarianty: `wrote` může být true jen s `op_msgid` (úprava dokumentu je
 * vždy operace); `show_tab` je -1 nebo hodnota en_MZDISK_TAB.
 */
typedef struct st_PANEL_QD_FRAME {
    bool wrote;             /**< Úprava změnila dokument (Rename, Delete, Properties a úpravy z nabídky More); rám volá mzdisk_session_note_write(). */
    const char *op_msgid;   /**< Dokončená operace pro stavový řádek (msgid "Rename", "Delete", "Properties", "Get", "Replace", "Change order", "Put raw data", "Import MZT", "Export MZT"); NULL = žádná. */
    bool ok;                /**< Výsledek operace `op_msgid` (false = selhala; chybu už nastavil chybový modál). */
    int op_done;            /**< Hotové položky operace (Import MZT: přidané a nahrazené soubory); -1 = bez čísla. */
    int op_total;           /**< Všechny položky operace (Import MZT: soubory v MZT); -1 = bez čísla. */
    int show_tab;           /**< Požadavek na přepnutí panelu (en_MZDISK_TAB: Info z pruhu nálezů, Track z prázdného stavu); -1 = žádný. */
} st_PANEL_QD_FRAME;


/**
 * @brief Vykreslí panel Directory Quick Disku a zpracuje jeho akce.
 *
 * Model se znovu naplní, když neodpovídá revizi dokumentu (Put přes import,
 * uložení, Reload). Lišta Put, Get | Rename, Delete | Properties, More (zakázané
 * akce s bublinou důvodu z panel_qd_action_enabled()), vpravo kódování jmen
 * (`cfg->fsmz_name_charset`, jako FSMZ), filtr a přepínač detailu. Obraz
 * s nálezy má pod lištou pruh PANEL_QD_NOT_CLEAN_TIP s akcí Show Info.
 * Tabulka ve fyzickém pořadí se sloupci en_PANEL_QD_COL (v úzkém okně se
 * skrývají Blocks, Exec, Start), prázdné stavy en_PANEL_QD_EMPTY, souhrn
 * volného místa a vpravo detail vybraného souboru (jen ke čtení). Klávesy
 * Delete, F2 a Ctrl+A podle panel_dir_imgui_key(). Get nepřepíše soubor
 * otevřený v žádném okně (RB7). Put jde přes
 * dnd_import_files() (dotaz Skip / Auto rename / Replace / Cancel kreslí rám session).
 * Nabídka More: Replace (potvrzení s délkami), Change order (modál se všemi
 * soubory, Alt+šipky), Put raw data (formulář hlavičky), Import MZT (dotazy
 * na kolize předem, pak jedna úprava; výsledek s počty) a Export MZT (kontrola
 * cíle jako Get).
 * Přetažení mezi okny (mimo zaneprázdněnou session): řádek je zdroj
 * (dnd_fill_payload_qd() s revizí dokumentu), plocha tabulky
 * cíl (dnd_handle_drop() s režimem `cfg->dnd_dup_mode`, Ctrl+drop = přesun);
 * drop může přenačíst panely session (i tento model).
 *
 * @param d                Model panelu; nesmí být NULL.
 * @param doc              Dokument Quick Disku session; NULL = věta "No Quick Disk data.".
 * @param info             Model Info (souhrn volného místa); smí být NULL.
 * @param cfg              Konfigurace (kódování jmen, detail, cesty dialogů).
 * @param mgr              Správce session (kontrola cíle Get mzdisk_session_check_target()); smí být NULL.
 * @param s                Session panelu (tatáž kontrola); smí být NULL.
 * @param owner_session_id Id session (klíče souborových dialogů, cíl Put a drag and drop; 0 = přetažení vypnuté).
 * @param busy             true = session je zaneprázdněná (akce zakázané).
 * @param err              Chybový modál session (chyby Delete, Get, Replace a MZT; Rename, Properties, Change order a Put raw data ukazují chybu ve formuláři).
 * @return Výsledek snímku (viz st_PANEL_QD_FRAME).
 * @pre Uvnitř okna plochy panelu, UI vlákno.
 * @post Zásobníky stylů a vnořených oken jsou vyvážené.
 */
st_PANEL_QD_FRAME panel_qd_render ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, const st_PANEL_QD_INFO_DATA *info,
                                    st_MZDISK_CONFIG *cfg, const st_MZDISK_SESSION_MANAGER *mgr,
                                    const st_MZDISK_SESSION *s, uint64_t owner_session_id, bool busy,
                                    st_MZDISK_ERROR_DIALOG *err );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_QD_IMGUI_H */
