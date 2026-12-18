/**
 * @file panel_qd_maint_imgui.h
 * @brief ImGui render panelu Maintenance Quick Disku (karty Check, Convert copy, Format a jejich modály).
 *
 * Tenká zobrazovací vrstva nad modelem panel_qd_maint.h a sdílenými kartami
 * údržby (panel_maint_imgui.h). Výsledek snímku (zápis, operace pro stavový
 * řádek, přepnutí panelu, otevření převedené kopie) vrací
 * st_PANEL_QD_MAINT_FRAME, aby ho rám okna zapsal do session.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_MAINT_IMGUI_H
#define MZDISK_PANEL_QD_MAINT_IMGUI_H

#include <stdbool.h>
#include <stdint.h>

#include "panels/panel_qd_maint.h"

#ifdef __cplusplus
extern "C" {
#endif

#include "config.h"
#include "dialogs.h"
#include "disk_session.h"


/**
 * @brief Výsledek jednoho snímku panelu Maintenance Quick Disku.
 *
 * Invarianty: `wrote` může být true jen s `op_msgid` (Format, Compact);
 * `show_tab` je -1 nebo hodnota en_MZDISK_TAB; `hex_offset` je UINT32_MAX nebo
 * offset v souboru obrazu; `open_path` ukazuje do modelu
 * (panel_qd_maint_take_open_new()) a platí jen do další změny modelu.
 */
typedef struct st_PANEL_QD_MAINT_FRAME {
    bool wrote;             /**< Format nebo Compact změnil dokument; rám volá mzdisk_session_note_write() a přenačte panely QD. */
    const char *op_msgid;   /**< Dokončená operace pro stavový řádek (msgid "Check", "Convert copy", "Compact", "Format" a panel_qd_maint_copy_name()); NULL = žádná. */
    int tone;               /**< en_PANEL_QD_MAINT_TONE výsledku `op_msgid` (panel_qd_maint.h). */
    int count;              /**< Počet nálezů pro PANEL_QD_MAINT_TONE_WARN (Check); jinak 0. */
    int show_tab;           /**< Požadavek na přepnutí panelu (Show on track = MZDISK_TAB_BLOCK_MAP); -1 = žádný. */
    uint32_t hex_offset;    /**< Požadavek Show in Hexdump na offset v souboru obrazu (rám volá panel_qd_hex_reveal() a přepne panel); UINT32_MAX = žádný. */
    const char *open_path;  /**< Požadavek "Open in new window" na uloženou kopii; NULL = žádný. */
} st_PANEL_QD_MAINT_FRAME;


/**
 * @brief Vykreslí panel Maintenance Quick Disku a zpracuje jeho akce.
 *
 * Karty pod sebou ve vnořeném okně s posuvníkem (panel_maint_card_begin()):
 * - Check: tlačítko Check; výsledek aktuální revize jako řádek výsledku
 *   (zeleně bez nálezů, jantarově s nálezy, červeně chyba spuštění), seznam
 *   nálezů a odkaz Show on track (přepne na slot Track); výsledek starší
 *   revize jen větou, že se obraz od kontroly změnil. Tón operace pro
 *   stavový řádek dává panel_qd_maint_check_tone() (s nálezy WARN a počet).
 * - Convert copy: tlačítko otevře modál se zprávou převodu (řádky
 *   panel_qd_maint_convert_rows(), věta o CRC a mezerách, zaškrtávátko
 *   souhlasu jen při needs_accept); Save As... (zakázané bez souhlasu)
 *   otevře souborový dialog "QdConvDlg-<id>" s příponou cílového formátu
 *   a potvrzením přepisu existujícího souboru. Odmítnutý cíl (stejná cesta,
 *   přípona, chyba zápisu) nechá převod připravený a znovu otevře zprávu
 *   (výběr jiného cíle bez nové přípravy a bez nového souhlasu); zastaralý
 *   převod (dokument se mezitím změnil) model zahodí a chybový modál řekne,
 *   ať se Convert copy spustí znovu; Cancel souborového dialogu převod
 *   zahodí. Výsledek a po úspěchu tlačítko Open in new window.
 * - Compact: čistý obraz potvrzením s předpovědí na místě (destruktivní
 *   tlačítko, jen když se zahodí data); s nálezy Compact copy... (modál
 *   s předpovědí a souhlasem s přesunem chráněných bloků); když to nejde, tlačítko
 *   je zakázané, karta uvede důvod a odkaz Recover... (stopa bez bloků
 *   odkaz nemá, důvod vede na Format).
 * - Recover: dialog s nalezenými soubory (zaškrtnutí, Move up, Move down,
 *   formát), přeskočenými bloky a Show in Hexdump; bez nalezených souborů
 *   místo jejich tabulky věta a jediné tlačítko Close.
 * - Expert: Fix CRC... bloku vybraného v panelu Track a Set count... jako řádky
 *   panel_maint_card_row(); bez vybraného bloku odkaz Select in Track.
 *   Compact copy, Recover a Expert ukládají do jiného souboru společným
 *   dialogem "QdMaintDlg-<id>"; cíl otevřený v některém okně odmítne
 *   mzdisk_session_check_target() těsně před zápisem a po odmítnutém cíli se
 *   modál operace znovu otevře jako u převodu.
 * - Format: tlačítko otevře potvrzení mzdisk_dlg_confirm_list() se
 *   ztrátami (panel_qd_maint_format_items()); výsledek v kartě.
 *
 * Chyby převodu (bez bloků, stejná cesta, uložení) jdou do chybového modálu
 * session.
 *
 * @param d                Model panelu; nesmí být NULL.
 * @param doc              Dokument Quick Disku session; NULL = věta "No Quick Disk data.".
 * @param mgr              Správce session (kontrola cíle převodu proti ostatním oknům).
 * @param s                Session panelu (cesta dokumentu, klíče souborových dialogů podle `id`, blok vybraný v `qd_track`); nesmí být NULL.
 * @param cfg              Konfigurace (kódování jmen, adresář dialogu).
 * @param busy             true = session je zaneprázdněná (tlačítka zakázaná).
 * @param err              Chybový modál session.
 * @return Výsledek snímku (viz st_PANEL_QD_MAINT_FRAME).
 * @pre Uvnitř okna plochy panelu, UI vlákno.
 * @post Zásobníky stylů a vnořených oken jsou vyvážené.
 */
st_PANEL_QD_MAINT_FRAME panel_qd_maint_render ( st_PANEL_QD_MAINT_DATA *d, st_MZDSK_QD_DOC *doc,
                                                const st_MZDISK_SESSION_MANAGER *mgr, const st_MZDISK_SESSION *s,
                                                st_MZDISK_CONFIG *cfg, bool busy, st_MZDISK_ERROR_DIALOG *err );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_QD_MAINT_IMGUI_H */
