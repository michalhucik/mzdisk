/**
 * @file panel_bulk_get.h
 * @brief Hromadný Get (export víc souborů do složky) společný panelům adresáře CP/M, FSMZ, MRS a Quick Disku.
 *
 * Čistá C logika bez ImGui: postup po vybraných souborech, řešení existujícího
 * cíle podle nastavení (Rename, Overwrite, Skip, Ask), přerušení dotazem
 * a pokračování po odpovědi, sběr chyb. Jména a vlastní zápis dodává panel
 * funkcemi v st_PANEL_BULK_GET_SRC. Dotaz kreslí panel_bulk_get_imgui.cpp.
 *
 * Export, který narazí na soubor otevřený v některém okně, musí odmítnout sama
 * funkce zápisu panelu (rozhodnutí RB7, bug 2026-12-17-003); pro diskety k tomu
 * slouží panel_get_target_reason().
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_BULK_GET_H
#define MZDISK_PANEL_BULK_GET_H

#include <stdbool.h>
#include <stdint.h>

#include "media.h"
#include "panels/panel_dir.h"

#ifdef __cplusplus
extern "C" {
#endif


/** @brief Nejdelší cesta cíle a složky v bajtech UTF-8 včetně nuly. */
#define PANEL_BULK_GET_PATH_MAX 2048

/** @brief Velikost bufferu pro jméno cílového souboru (nejdelší je jméno Quick Disku v UTF-8 s příponou). */
#define PANEL_BULK_GET_NAME_MAX 96

/** @brief Velikost textu chyb i souhrnu v bajtech včetně nuly. */
#define PANEL_BULK_GET_ERR_MAX 2048


/**
 * @brief Jméno cílového souboru v počítači.
 * @param ctx  Kontext panelu.
 * @param idx  Index souboru v adresáři panelu.
 * @param out  Výstup UTF-8 včetně přípony; znaky, které jméno v počítači nesmí mít, nahradí společný postup.
 * @param size Velikost @p out (PANEL_BULK_GET_NAME_MAX).
 */
typedef void ( *panel_bulk_get_name_cb ) ( void *ctx, int idx, char *out, int size );

/**
 * @brief Zapíše soubor adresáře do počítače.
 *
 * Volá ho jen panel_bulk_get_one(), která předtím přes `check` ověří, že cíl
 * není soubor žádného okna. Quick Disk cíl ověřuje sám (`check` NULL), jeho
 * kontrolu sdílí i ostatní zápisy panelu.
 *
 * @param ctx  Kontext panelu.
 * @param idx  Index souboru v adresáři panelu.
 * @param path Cílová cesta (UTF-8); existující soubor se přepíše.
 * @return NULL = zapsáno; jinak nepřeložený důvod (msgid) se statickou životností.
 */
typedef const char *( *panel_bulk_get_write_cb ) ( void *ctx, int idx, const char *path );


/**
 * @brief Odkud hromadný Get bere soubory. Platí jen během volání, nic nevlastní.
 */
typedef struct st_PANEL_BULK_GET_SRC {
    int count;                      /**< Počet řádků adresáře. */
    const bool *selected;           /**< Výběr; `count` prvků. */
    int dup_mode;                   /**< Režim existujícího cíle (en_MZDSK_EXPORT_DUP_MODE, i ASK). */
    panel_bulk_get_name_cb name;    /**< Jméno cílového souboru. */
    panel_bulk_get_write_cb write;  /**< Zápis souboru. */
    void *ctx;                      /**< Kontext obou funkcí. */
    mzdisk_target_check_cb check;   /**< Kontrola cíle proti otevřeným oknům (RB7); NULL = ověřuje `write`, nebo test bez oken. */
    uint64_t session_id;            /**< Okno, ze kterého se zapisuje. */
} st_PANEL_BULK_GET_SRC;


/**
 * @brief Stav rozpracovaného hromadného Get.
 *
 * Nulová struktura = nic neběží. Invarianty: `ask_pending` jen při `active`;
 * při `ask_pending` je `conflict_idx` index vybraného souboru a `conflict_path`
 * jeho cíl. Indexy patří k adresáři, nad kterým Get začal: načtení panelu
 * a zavření média musí stav vynulovat.
 */
typedef struct st_PANEL_BULK_GET {
    bool active;                                /**< Get běží nebo čeká na odpověď. */
    bool ask_pending;                           /**< Čeká se na odpověď dotazu "soubor existuje" (řídí modál). */
    bool apply_all;                             /**< Zaškrtnuté "Apply to all remaining files" v dotazu. */
    bool cancelled;                             /**< Zbytek zrušil uživatel v dotazu. */
    int next_idx;                               /**< Index, od kterého se pokračuje. */
    int override_mode;                          /**< Odpověď pro všechny další kolize (en_MZDSK_EXPORT_DUP_MODE), -1 = žádná. */
    int conflict_idx;                           /**< Index souboru, na který se dotaz ptá. */
    char conflict_path[PANEL_BULK_GET_PATH_MAX];/**< Existující cíl. */
    char dirpath[PANEL_BULK_GET_PATH_MAX];      /**< Cílová složka. */
    int ok_count;                               /**< Počet zapsaných souborů. */
    int failed_count;                           /**< Počet souborů, které se zapsat nepodařilo. */
    int err_len;                                /**< Délka textu v `errors`. */
    char errors[PANEL_BULK_GET_ERR_MAX];        /**< Řádky "jméno: důvod\n" (přeložené). */
    int written_count;                          /**< Počet klíčů ve `written`. */
    uint64_t written[PANEL_DIR_MAX_ROWS][2];    /**< Klíče souborů zapsaných tímto Get; Overwrite je nepřepíše. */
} st_PANEL_BULK_GET;


/**
 * @brief Začne hromadný Get a zpracuje soubory do prvního dotazu nebo do konce.
 * @param b       Stav; předchozí obsah se zahodí.
 * @param src     Zdroj.
 * @param dirpath Cílová složka (UTF-8). Prázdný text = chyba volajícího: nic se nezapíše a každý
 *                vybraný soubor se ohlásí jako neúspěšný, jinak by soubory skončily v pracovním
 *                adresáři programu (bug 2026-12-17-011).
 * @return true = hotovo, volající zavolá panel_bulk_get_finish(); false = čeká se na odpověď (`ask_pending`).
 */
extern bool panel_bulk_get_start ( st_PANEL_BULK_GET *b, const st_PANEL_BULK_GET_SRC *src, const char *dirpath );


/**
 * @brief Vyřídí soubor z dotazu podle odpovědi a pokračuje dalšími soubory.
 *
 * Overwrite souboru, který vznikl tímtéž Get (dva soubory stejného jména,
 * např. CP/M v různých userech), se uloží pod jménem s ~N jako u Put
 * (bug 2026-12-16-004).
 *
 * @param b         Stav; bez čekajícího dotazu se nic nestane.
 * @param src       Zdroj nad stejným adresářem jako při startu.
 * @param mode      MZDSK_EXPORT_DUP_OVERWRITE, _RENAME nebo _SKIP; jiná hodnota = zrušit zbytek.
 * @param apply_all true = stejně vyřídit i všechny další kolize.
 * @return Jako panel_bulk_get_start(); bez čekajícího dotazu false.
 */
extern bool panel_bulk_get_answer ( st_PANEL_BULK_GET *b, const st_PANEL_BULK_GET_SRC *src, int mode, bool apply_all );


/**
 * @brief Ukončí hromadný Get a při chybách složí souhrn "popisek: N OK, M failed:" a řádky chyb.
 * @param b     Stav.
 * @param label Přeložený popisek souhrnu; NULL = souhrn bez popisku.
 * @param out   Výstup; mění se jen při chybách. NULL = bez souhrnu.
 * @param size  Velikost @p out.
 * @return Počet souborů, které se zapsat nepodařilo.
 * @post `active` i `ask_pending` jsou false, počty a `cancelled` zůstávají.
 */
extern int panel_bulk_get_finish ( st_PANEL_BULK_GET *b, const char *label, char *out, int size );


/**
 * @brief Zapíše jeden soubor, pokud cíl není soubor žádného okna (RB7).
 *
 * Jediné místo, přes které Get z adresářů zapisuje: hromadný Get i Get
 * jednoho souboru do cesty ze souborového dialogu.
 *
 * @param src  Zdroj.
 * @param idx  Index souboru v adresáři panelu.
 * @param path Cíl (UTF-8); existující soubor se přepíše, přepis už potvrdil volající.
 * @return NULL = zapsáno; jinak msgid důvodu.
 */
extern const char *panel_bulk_get_one ( const st_PANEL_BULK_GET_SRC *src, int idx, const char *path );


/**
 * @brief Důvod, proč se do cíle nesmí zapsat, protože ho má otevřený některé okno (RB7).
 * @param check      Kontrola cíle od rámu; NULL = bez kontroly (testy bez správce session).
 * @param session_id Okno, ze kterého se zapisuje.
 * @param path       Cílová cesta (UTF-8).
 * @return NULL = smí se zapsat; jinak msgid z mzdisk_dlg_target_reason().
 */
extern const char *panel_get_target_reason ( mzdisk_target_check_cb check, uint64_t session_id, const char *path );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_BULK_GET_H */
