/**
 * @file panel_qd_hex_imgui.h
 * @brief ImGui render panelu Hexdump Quick Disku: lišta, hledání, pohled 16 B na řádek, inspektor, export rozsahu a editace kopie.
 *
 * Tenká zobrazovací vrstva nad modelem panel_qd_hex.h ve vizuálním stylu
 * Hexdumpu disket (`panel_hexdump_imgui.cpp`: rozměry PANEL_HEXDUMP_*,
 * záhlaví, zebra, kurzor výplní akcentu, inspektor 280 px). Dokument panel
 * nemění; zapisuje jen do souborů, které uživatel vybere (Save copy, Export
 * range). Akci uvolněnou dotazem na neuloženou editaci provede rám okna.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_HEX_IMGUI_H
#define MZDISK_PANEL_QD_HEX_IMGUI_H

#include <stdbool.h>

#include "panels/panel_hexdump_imgui.h"
#include "panels/panel_qd_hex.h"
#include "config.h"
#include "dialogs.h"
#include "disk_session.h"

#ifdef __cplusplus
extern "C" {
#endif


/**
 * @brief Výsledek jednoho snímku panelu Hexdump Quick Disku.
 *
 * Invarianty: `op_msgid` je NULL nebo msgid se statickou životností;
 * `released` jiné než NONE jen ve snímku, kdy uživatel dotaz na neuloženou
 * editaci vyřídil (Discard, úspěšné Save copy), editace už v tu chvíli neběží.
 */
typedef struct st_PANEL_QD_HEX_FRAME {
    const char *op_msgid;       /**< Operace tohoto snímku pro stavový řádek (msgid); NULL = žádná. */
    bool ok;                    /**< Operace se povedla (platí s `op_msgid`). */
    bool wants_text_input;      /**< Editace ve sloupci znaků: rám zapne textový vstup SDL. */
    int released;               /**< Akce, kterou má rám teď provést (en_PANEL_QD_HEX_PENDING: TAB, OPEN, RELOAD, CLOSE, EXIT); NONE = žádná. */
    int released_tab;           /**< Cílový panel při PANEL_QD_HEX_PENDING_TAB, jinak -1. */
} st_PANEL_QD_HEX_FRAME;


/**
 * @brief Vykreslí panel Hexdump Quick Disku a zpracuje jeho ovládání.
 *
 * Model se znovu naplní, jen když neodpovídá dokumentu (panel_qd_hex_load()).
 * Lišta: volba offsetů Track / File, Edit copy, Find, Export range, pole Go to
 * s tlačítkem a v editaci značka Modified a Save copy; když se nevejde,
 * zalomí se do dalších řádků. Pod ní řádek hledání (Ctrl+F) a pruh, že kopie
 * vychází z dřívějšího stavu dokumentu. Pohled (v úzké ploše s vodorovným
 * posuvníkem, který jde za kurzorem) ukazuje celý soubor obrazu nebo v editaci jeho upravovaný snímek, znaky Sharp MZ ASCII v sadě podle
 * @p name_jp, zvýrazněný nález a změněné bajty. Inspektor vpravo od šířky
 * PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W.
 *
 * Klávesy (bez aktivního prvku, mimo modál): pohyb a editace podle
 * panel_qd_hex_handle_keys(); Ctrl+F, F3 a Shift+F3 i s fokusem v poli.
 * Souborové dialogy mají klíče "QdHexCopyDlg-<id>" a "QdHexRangeDlg-<id>".
 *
 * @param d       Model; nesmí být NULL.
 * @param doc     Dokument Quick Disku session; NULL = věta "No Quick Disk data.".
 * @param name_jp true = znaky v japonské sadě Sharp MZ.
 * @param mgr     Manažer session (kontrola cíle zápisu proti ostatním oknům).
 * @param s       Session panelu (cesta obrazu, id); nesmí být NULL.
 * @param cfg     Konfigurace (adresář dialogu, po potvrzení se uloží); nesmí být NULL.
 * @param err     Chybový modál session; NULL = chyba jen ve stavovém řádku.
 * @return Výsledek snímku.
 * @pre Uvnitř okna plochy panelu, UI vlákno.
 * @post Zásobníky stylů a vnořených oken jsou vyvážené; dokument se nemění.
 */
st_PANEL_QD_HEX_FRAME panel_qd_hex_render ( st_PANEL_QD_HEX_DATA *d, const st_MZDSK_QD_DOC *doc, bool name_jp,
                                            st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *s,
                                            st_MZDISK_CONFIG *cfg, st_MZDISK_ERROR_DIALOG *err );


#ifdef __cplusplus
}

/**
 * @brief [test] Vodorovný posuv a kurzor pohledu naposledy nakresleného snímku panel_qd_hex_render().
 * @return Kopie záznamu (frame == -1, dokud se řádky nekreslily).
 * @pre UI vlákno.
 */
st_PANEL_HEXDUMP_TEST_VIEW panel_qd_hex_imgui_test_view ( void );
#endif

#endif /* MZDISK_PANEL_QD_HEX_IMGUI_H */
