/**
 * @file panel_qd_maint.h
 * @brief Panel Maintenance pro Quick Disk: model karet Check, Convert copy, Compact, Recover, Expert a Format (čisté C).
 *
 * Karty podle návrhu `devdocs/quick-disk/design.md` (oddíly Bezpečnost
 * úprav a Výchozí volby), studie `devdocs/quick-disk/studie/03-gui.md`
 * (E6, řádky Check, Convert, Compact / Format) a rozhodnutí RB3, RB4 a RB7
 * v `devdocs/quick-disk/plan-etapa-b.md`:
 *
 * - **Check** ukáže počty a nálezy dokumentu (snímek modelu Info QD
 *   st_PANEL_QD_INFO_DATA v okamžiku kontroly). Dokument nemění, takže se
 *   nemění ani dirty session. Výsledek platí jen pro revizi dokumentu, při
 *   které vznikl (panel_qd_maint_check_current()).
 * - **Convert copy** převede obraz do druhého formátu (mzdsk_qd_convert())
 *   do paměti modelu, ukáže celou zprávu (panel_qd_maint_convert_rows())
 *   a teprve pak ho uloží do jiného souboru (panel_qd_maint_convert_save()).
 *   Souhlas se ztrátou je potřeba jen při `needs_accept`; cíl rovný
 *   zdrojové cestě se odmítne (MZDSK_QD_ERR_SAME_PATH). Zdrojový dokument
 *   se nemění (ani dirty, ani cesta session).
 * - **Compact** setřese soubory k sobě: čistý obraz na místě po potvrzení
 *   s předpovědí (panel_qd_maint_compact_run()), obraz s nálezy jen do nového
 *   souboru. Když to nejde, karta řekne proč a odkáže na Recover.
 * - **Recover** najde čitelné soubory i při porušeném počtu nebo délkách
 *   a uloží vybrané ve zvoleném pořadí a formátu do nového obrazu;
 *   přeskočené bloky vypíše s důvodem.
 * - **Expert** přepočítá CRC bloku vybraného v panelu Track (jen QDF) nebo
 *   změní počet bloků.
 * - Compact copy, Recover a Expert drží jednu připravenou kopii (`copy_*`)
 *   a ukládá ji společná panel_qd_maint_save_copy(). Připravená kopie platí
 *   jen pro revizi dokumentu, ze které vznikla, a dokument nikdy nemění.
 * - **Format** smí nad jakýmkoli obrazem (destruktivní příkaz); potvrzení
 *   vyjmenuje ztracené soubory, data za počtem a změnu délky souboru nebo
 *   hlavičky QDF podle rozhodnutí R-E (panel_qd_maint_format_items(),
 *   panel_qd_maint_format_predict()). Stejný obsah vypisuje CLI
 *   (`src/tools/mzdsk-qd/mzdsk_qd_tool.c`, příkazy `format` a `convert`).
 *
 * Výsledek Formatu a Convert drží model (ne úloha session st_MZDISK_BG_JOB):
 * výsledek úlohy nese en_MZDSK_RES a karta po selhání radí "Reload DSK image",
 * protože obraz DSK mohl být přepsán napůl. Úprava Quick Disku při selhání
 * dokument nemění (mzdsk_qd_format()), takže by ta rada byla nepravdivá.
 *
 * Texty jsou anglické msgid; funkce, které vracejí hotový text, ho překládají
 * `_()` při volání.
 *
 * Architektura panel-split:
 *   panel_qd_maint.h/.c          - model a operace (testy test_gui_panel_qd_maint)
 *   panel_qd_maint_imgui.cpp/.h  - render karet a modálů přes ImGui
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_MAINT_H
#define MZDISK_PANEL_QD_MAINT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "libs/generic_driver/generic_driver.h"
#include "media.h"
#include "panels/panel_dir.h"
#include "panels/panel_qd_info.h"
#include "panels/panel_qd_track.h"


/** @brief Doporučená velikost bufferu jedné položky potvrzení Formatu a hodnoty řádku zprávy převodu. */
#define PANEL_QD_MAINT_LINE_MAX 192

/**
 * @brief Nejvíc položek potvrzení Formatu.
 *
 * Soubory (nejvýš PANEL_QD_MAX_FILES, výpis s neplatným počtem může mít víc
 * než QD_DIR_FILES_MAX) a nejvýš pět dalších řádků (chráněné bloky, bloky
 * s vadným koncem za počtem, neznámé bajty, délka, hlavička).
 */
#define PANEL_QD_MAINT_ITEMS_MAX ( PANEL_DIR_MAX_ROWS + 6 )

/** @brief Velikost bufferu cesty cíle převodu (shodná s MZDISK_MAX_PATH session). */
#define PANEL_QD_MAINT_PATH_MAX 1024

/** @brief Nejvíc řádků zprávy převodu (panel_qd_maint_convert_rows()). */
#define PANEL_QD_MAINT_CONV_ROWS 16

/** @brief Nejvíc řádků zprávy Compact (panel_qd_maint_compact_rows()). */
#define PANEL_QD_MAINT_COMPACT_ROWS 8

/** @brief Nejvíc řádků zprávy expertního zásahu (panel_qd_maint_crc_rows(), panel_qd_maint_count_rows()). */
#define PANEL_QD_MAINT_EXPERT_ROWS 8

/** @brief Velikost bufferu pole nového počtu bloků (Set count). */
#define PANEL_QD_MAINT_COUNT_TEXT_MAX 16


/**
 * @brief Stav karty Check.
 */
typedef enum en_PANEL_QD_MAINT_CHECK {
    PANEL_QD_MAINT_CHECK_NONE = 0,  /**< Check ještě neproběhl (nebo patří starší revizi, panel_qd_maint_check_current()). */
    PANEL_QD_MAINT_CHECK_CLEAN,     /**< Obraz je čistý (žádný nález, výpis jde číst). */
    PANEL_QD_MAINT_CHECK_FINDINGS,  /**< Obraz má nálezy (seznam v `check.findings`). */
    PANEL_QD_MAINT_CHECK_ERROR      /**< Kontrolu nešlo spustit (dokument bez dat); to není nález. */
} en_PANEL_QD_MAINT_CHECK;


/**
 * @brief Tón výsledku operace pro stavový řádek session.
 *
 * Rám ho převádí na en_LAST_OP_STATUS: OK -> LAST_OP_OK, WARN -> LAST_OP_WARN
 * s počtem nálezů (mzdisk_session_set_last_op_findings()), FAILED -> LAST_OP_FAILED.
 */
typedef enum en_PANEL_QD_MAINT_TONE {
    PANEL_QD_MAINT_TONE_OK = 0,     /**< Operace proběhla bez nálezů (LAST_OP_OK). */
    PANEL_QD_MAINT_TONE_WARN,       /**< Check doběhl s nálezy (LAST_OP_WARN, "<op> - N findings", jantarově). */
    PANEL_QD_MAINT_TONE_FAILED      /**< Operace selhala nebo nešla spustit (LAST_OP_FAILED). */
} en_PANEL_QD_MAINT_TONE;


/**
 * @brief Výsledek poslední operace karty (Convert copy, Format).
 */
typedef enum en_PANEL_QD_MAINT_RESULT {
    PANEL_QD_MAINT_RESULT_NONE = 0, /**< Operace v této session ještě neproběhla. */
    PANEL_QD_MAINT_RESULT_OK,       /**< Operace proběhla. */
    PANEL_QD_MAINT_RESULT_FAILED    /**< Operace selhala (kód v `*_res`). */
} en_PANEL_QD_MAINT_RESULT;


/**
 * @brief Kopie, kterou karty Compact, Recover a Expert ukládají do jiného souboru.
 */
typedef enum en_PANEL_QD_MAINT_COPY {
    PANEL_QD_MAINT_COPY_COMPACT = 0,    /**< Compact copy (mzdsk_qd_compact_to()). */
    PANEL_QD_MAINT_COPY_RECOVER,        /**< Recover (mzdsk_qd_recover_build()). */
    PANEL_QD_MAINT_COPY_FIX_CRC,        /**< Fix CRC (mzdsk_qd_fix_crc()). */
    PANEL_QD_MAINT_COPY_SET_COUNT,      /**< Set count (mzdsk_qd_set_count()). */
    PANEL_QD_MAINT_COPY_OPS             /**< Počet operací (není operace). */
} en_PANEL_QD_MAINT_COPY;


/**
 * @brief Co karta Compact s dokumentem smí (panel_qd_maint_compact_mode()).
 */
typedef enum en_PANEL_QD_MAINT_COMPACT {
    PANEL_QD_MAINT_COMPACT_BLOCKED = 0, /**< Nejde setřást ani do kopie; důvod dá panel_qd_maint_compact_reason(). */
    PANEL_QD_MAINT_COMPACT_IN_PLACE,    /**< Čistý obraz: úprava dokumentu po potvrzení. */
    PANEL_QD_MAINT_COMPACT_COPY         /**< Obraz s nálezy: jen do nového souboru. */
} en_PANEL_QD_MAINT_COMPACT;


/**
 * @brief Výsledek posledního uložení kopie jedné operace (en_PANEL_QD_MAINT_COPY).
 *
 * Invarianty: ostatní položky platí jen s `result` jiným než NONE; `reason`
 * je NULL nebo msgid se statickou životností; `open_new` jen s `result` OK.
 */
typedef struct st_PANEL_QD_MAINT_SAVED {
    int result;                             /**< en_PANEL_QD_MAINT_RESULT. */
    en_MZDSK_QD_RES res;                    /**< Kód posledního pokusu (i neúspěšné přípravy). */
    const char *reason;                     /**< Důvod neúspěchu (msgid); NULL = mzdisk_dlg_qd_res_reason() podle `res`. */
    int format;                             /**< en_QD_FORMAT uložené kopie. */
    char path[PANEL_QD_MAINT_PATH_MAX];     /**< Cíl posledního pokusu (UTF-8); "" = k uložení nedošlo. */
    char save_error[160];                   /**< Detail selhání zápisu "<fáze>[: <strerror>]"; "" = žádný. */
    char rescue[PANEL_QD_MAINT_PATH_MAX];   /**< Obnovovací kopie po selhání zápisu (zůstane na disku); "" = žádná. */
    bool open_new;                          /**< Požadavek "Open in new window" na `path` (panel_qd_maint_take_open_new()). */
} st_PANEL_QD_MAINT_SAVED;


/**
 * @brief Dialog Recover: nalezené soubory, výběr, pořadí a přeskočené bloky.
 *
 * Invarianty při `ready`: `order` je permutace 0 až `n` - 1 (n = `rec.n_cand`);
 * `pick` a `same` mají `n` položek podle čísla kandidáta; `sel` je řádek
 * seznamu (pozice v `order`) nebo -1 bez kandidátů; `skip_sel` je index do
 * `rec.skip` nebo -1; `n_picked` a `same_picked` odpovídají `pick`.
 *
 * Vlastnictví: `rec`, `order`, `pick` a `same` patří modelu, uvolní je
 * panel_qd_maint_recover_discard().
 */
typedef struct st_PANEL_QD_MAINT_RECOVER {
    bool ready;                 /**< Záchranný rozbor proběhl. */
    uint32_t revision;          /**< Revize dokumentu, ze které vznikl. */
    uint32_t track_base;        /**< Začátek stopy v souboru obrazu (QDF 16, MZQ 0): offsety kandidátů jsou ve stopě. */
    st_MZDSK_QD_RECOVER rec;    /**< Výsledek mzdsk_qd_recover_scan(). */
    int n;                      /**< Počet nalezených souborů. */
    int *order;                 /**< Čísla kandidátů v pořadí nového obrazu. */
    bool *pick;                 /**< Kandidát je vybraný. */
    int *same;                  /**< Nejnižší číslo kandidáta stejného jména (sám sebe, když je jméno první). */
    int n_picked;               /**< Počet vybraných. */
    bool same_picked;           /**< Mezi vybranými jsou aspoň dva soubory stejného jména. */
    int sel;                    /**< Vybraný řádek seznamu. */
    int skip_sel;               /**< Vybraný přeskočený blok. */
    int format;                 /**< en_QD_FORMAT nového obrazu (výchozí formát zdroje). */
    const char *error;          /**< Důvod neúspěchu posledního sestavení (msgid); změna výběru ho zruší. */
} st_PANEL_QD_MAINT_RECOVER;


/**
 * @brief Řádek zprávy převodu, Compact nebo Expert: popisek (msgid), hodnota a příznak ztráty.
 *
 * Vlastnictví: `label` je statický msgid (překládá render), `value` je
 * hotový text (čísla a formáty se nepřekládají; "yes"/"no" překládá
 * panel_qd_maint_convert_rows() při volání).
 */
typedef struct st_PANEL_QD_MAINT_ROW {
    const char *label;                      /**< Popisek řádku jako msgid (N_()). */
    char value[PANEL_QD_MAINT_LINE_MAX];    /**< Hodnota řádku (UTF-8). */
    bool loss;                              /**< Skutečná ztráta dat (nenulová): render hodnotu zvýrazní; řádek ztráty s nulou ne. */
} st_PANEL_QD_MAINT_ROW;


/**
 * @brief Model panelu Maintenance Quick Disku (jeden na session, člen `qd_maint`).
 *
 * Invarianty:
 * - `conv_ready` = `conv_img` obsahuje výsledek mzdsk_qd_convert() pro
 *   revizi `conv_revision` zdrojového dokumentu; jinak je `conv_img`
 *   vynulovaný (žádná alokace);
 * - `conv_accept` může být true jen s `conv_ready` a `conv_info.needs_accept`;
 * - `check_state` jiný než NONE platí pro revizi `check_revision`;
 * - `conv_path` je cesta posledního úspěšného převodu jen při
 *   `conv_result == PANEL_QD_MAINT_RESULT_OK`, jinak cíl posledního pokusu nebo "";
 * - `conv_reason` je NULL, nebo msgid důvodu, který rozhodl model (zastaralý
 *   převod, přípona cíle); platí s `conv_result == PANEL_QD_MAINT_RESULT_FAILED`;
 * - `conv_reopen` může být true jen s `conv_ready` (zahození převodu ho shodí);
 * - `copy_ready` = `copy_img` je výsledek operace `copy_op` nad revizí
 *   `copy_revision` dokumentu; jinak je `copy_img` vynulovaný;
 * - `copy_reopen` může být true jen s `copy_ready`;
 * - `state_*` platí, jen když je `state_doc` aktuální dokument a souhlasí
 *   `state_data` i `state_revision` (panel_qd_maint_state_load()).
 *
 * Vlastnictví: `conv_img.data` patří modelu, uvolní ho
 * panel_qd_maint_convert_discard() a panel_qd_maint_reset(); `copy_img.data`
 * panel_qd_maint_copy_discard(), dialog Recover panel_qd_maint_recover_discard(),
 * obojí i panel_qd_maint_reset(). Strukturu proto nekopírovat přiřazením.
 */
typedef struct st_PANEL_QD_MAINT_DATA {
    /* Check */
    int check_state;                        /**< en_PANEL_QD_MAINT_CHECK. */
    uint32_t check_revision;                /**< Revize dokumentu, ke které patří výsledek Check. */
    st_PANEL_QD_INFO_DATA check;            /**< Snímek počtů a nálezů v okamžiku kontroly. */

    /* Convert copy */
    bool conv_open;                         /**< Modál se zprávou převodu je otevřený (`*open` vrstvy dialogů). */
    bool conv_ready;                        /**< `conv_img` obsahuje připravený převod. */
    en_MZDSK_QD_RES conv_prep_res;          /**< Výsledek posledního panel_qd_maint_convert_prepare(). */
    int conv_from;                          /**< en_QD_FORMAT zdroje připraveného převodu. */
    int conv_to;                            /**< en_QD_FORMAT cíle připraveného převodu. */
    uint32_t conv_revision;                 /**< Revize zdroje, ze které převod vznikl. */
    st_QD_IMAGE conv_img;                   /**< Výsledek převodu (vlastní model). */
    st_MZDSK_QD_CONV conv_info;             /**< Zpráva převodu (ztráty, needs_accept). */
    bool conv_accept;                       /**< Uživatel přijal ztrátu (zaškrtávátko; jen při needs_accept). */
    int conv_result;                        /**< en_PANEL_QD_MAINT_RESULT posledního uložení převodu (render sem zapíše i převod, který nešlo připravit). */
    en_MZDSK_QD_RES conv_res;               /**< Kód posledního uložení nebo neúspěšné přípravy převodu (platí s conv_result FAILED). */
    char conv_path[PANEL_QD_MAINT_PATH_MAX];    /**< Cíl posledního uložení převodu (UTF-8). */
    char conv_save_error[160];              /**< Detail selhání uložení "<fáze>[: <strerror>]"; "" = žádný. */
    const char *conv_reason;                /**< Důvod odmítnutí, který rozhodl model (msgid se statickou životností, přednost před mzdisk_dlg_qd_res_reason()); NULL = žádný. */
    char conv_rescue[PANEL_QD_MAINT_PATH_MAX];  /**< Obnovovací kopie po selhání uložení (soubor zůstane na disku); "" = žádná. */
    bool conv_open_new;                     /**< Požadavek "Open in new window" na `conv_path` (bere ho rám, panel_qd_maint_take_open_new()). */
    bool conv_reopen;                       /**< Zpráva převodu se má znovu otevřít, až nebude otevřený chybový modál (panel_qd_maint_convert_reopen_poll()); jen s `conv_ready`. */

    /* Stav dokumentu pro karty Compact a Expert (počítá se jednou na revizi) */
    const void *state_doc;                  /**< Dokument, ze kterého stav vznikl (jen porovnání); NULL = žádný. */
    const uint8_t *state_data;              /**< Data obrazu dokumentu (jen porovnání). */
    uint32_t state_revision;                /**< Revize dokumentu. */
    en_MZDSK_QD_COMPACT_STATE compact_state;    /**< mzdsk_qd_compact_check(). */
    uint32_t compact_block;                 /**< Číslo bloku, který stav způsobil; UINT32_MAX = žádný. */
    int compact_mode;                       /**< en_PANEL_QD_MAINT_COMPACT. */
    bool has_count;                         /**< Stopa má blok počtu, který jde změnit (Set count). */
    bool blank;                             /**< Stopa nemá žádný blok (Blank): není co zachránit, karty radí Format, ne Recover. */

    /* Připravená kopie karet Compact, Recover a Expert */
    bool copy_open[PANEL_QD_MAINT_COPY_OPS];    /**< Modál operace je otevřený (`*open` vrstvy dialogů). */
    bool copy_ready;                        /**< `copy_img` obsahuje připravenou kopii. */
    int copy_op;                            /**< en_PANEL_QD_MAINT_COPY připravené nebo poslední kopie. */
    uint32_t copy_revision;                 /**< Revize dokumentu, ze které kopie vznikla. */
    st_QD_IMAGE copy_img;                   /**< Připravená kopie (vlastní model). */
    bool copy_reopen;                       /**< Modál operace se má znovu otevřít po zavření chybového modálu. */
    st_PANEL_QD_MAINT_SAVED saved[PANEL_QD_MAINT_COPY_OPS]; /**< Výsledky uložení podle operace. */

    /* Compact */
    bool compact_open;                      /**< Potvrzení Compact na místě je otevřené. */
    bool compact_keep;                      /**< Uživatel souhlasí se zachováním a přesunem chráněných bloků ("I accept that protected blocks may move"). */
    bool compact_ready;                     /**< Předpověď `compact_rep` a `compact_free_*` platí (po provedení false). */
    uint32_t compact_revision;              /**< Revize dokumentu, pro kterou platí `compact_rep`. */
    st_MZDSK_QD_COMPACT compact_rep;        /**< Předpověď, po provedení zpráva. */
    uint32_t compact_unknown;               /**< Kolik ze zahozených bajtů mimo bloky jsou neznámá data (nález UNKNOWN_DATA); čistý obraz 0. */
    bool compact_free_ok;                   /**< Volné místo před i po je známé. */
    uint32_t compact_free_old;              /**< Volné místo před Compact (B). */
    uint32_t compact_free_new;              /**< Volné místo po Compact (B). */
    int compact_result;                     /**< en_PANEL_QD_MAINT_RESULT posledního Compact na místě. */
    bool compact_done_free_ok;              /**< Volné místo posledního provedeného Compact je známé (předpověď dalšího ho nemění). */
    uint32_t compact_done_free_old;         /**< Volné místo před posledním provedeným Compact (B). */
    uint32_t compact_done_free_new;         /**< Volné místo po posledním provedeném Compact (B). */
    const char *compact_error;              /**< Důvod neúspěchu na místě (msgid; s compact_result FAILED). */

    /* Recover */
    st_PANEL_QD_MAINT_RECOVER recover;      /**< Dialog Recover (přežije Show in Hexdump). */

    /* Expert */
    uint32_t crc_block;                     /**< Blok posledního Fix CRC (od 0). */
    uint16_t crc_stored;                    /**< CRC uložené v dokumentu. */
    uint16_t crc_computed;                  /**< Spočítané CRC zapsané do kopie. */
    char count_text[PANEL_QD_MAINT_COUNT_TEXT_MAX]; /**< Text pole nového počtu. */
    uint32_t count_old;                     /**< Počet v dokumentu (i neplatný). */
    uint32_t count_after;                   /**< Bloky na stopě za blokem počtu. */
    st_MZDSK_QD_COUNT_FIX count_rep;        /**< Zpráva o změně počtu (platí s `copy_ready`). */
    en_MZDSK_QD_RES count_res;              /**< Výsledek posledního panel_qd_maint_count_update(). */

    /* Format */
    bool format_open;                       /**< Potvrzení Formatu je otevřené (`*open` vrstvy dialogů). */
    int format_result;                      /**< en_PANEL_QD_MAINT_RESULT posledního Formatu. */
    en_MZDSK_QD_RES format_res;             /**< Kód posledního Formatu (platí s format_result FAILED). */
    uint32_t format_old_size;               /**< Délka obrazu před posledním úspěšným Formatem. */
    uint32_t format_new_size;               /**< Délka obrazu po posledním úspěšném Formatu. */
    bool format_hdr_reset;                  /**< Poslední úspěšný Format vrátil rezervu hlavičky QDF na standardní. */
} st_PANEL_QD_MAINT_DATA;


/**
 * @brief Uvolní připravený převod a vynuluje celý model.
 *
 * @param d Model; NULL = nic. Vynulovaný model je platný.
 * @post Model je vynulovaný (žádná alokace, žádný výsledek, modály zavřené).
 */
extern void panel_qd_maint_reset ( st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Zavře modály karty a zahodí připravený převod (uvolnění dialogů session).
 *
 * Výsledky operací zůstávají. Volá se při zániku nebo
 * výměně obsahu session (háček uvolnění dialogů, přenačtení panelů).
 *
 * @param d Model; NULL = nic.
 * @post `conv_open`, `format_open`, `conv_ready`, `conv_accept`, `conv_reopen` a `conv_open_new` jsou false;
 *       připravená kopie i dialog Recover jsou uvolněné a žádný jejich modál není otevřený.
 */
extern void panel_qd_maint_dlg_release ( st_PANEL_QD_MAINT_DATA *d );


/* ------------------------------------------------------------------------
 * Check
 * ------------------------------------------------------------------------ */


/**
 * @brief Spustí Check: zaznamená počty a nálezy dokumentu.
 *
 * Bere hodnoty z dokumentu (výpis, nálezy a volné místo se v dokumentu
 * obnovují při každé změně bajtů, mzdsk_qd_doc_refresh()); dokument se
 * nemění, takže se nemění dirty session ani revize.
 *
 * @param d   Model; NULL = nic (vrací ERROR).
 * @param doc Dokument; NULL nebo bez dat = PANEL_QD_MAINT_CHECK_ERROR (chyba spuštění, ne nález).
 * @return Nový stav (en_PANEL_QD_MAINT_CHECK): CLEAN, FINDINGS, nebo ERROR.
 * @post `check_revision` = `doc->revision` (při dokumentu s daty).
 */
extern int panel_qd_maint_check ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Zjistí, zda výsledek Check patří aktuální revizi dokumentu.
 *
 * @param d   Model.
 * @param doc Dokument.
 * @return true = Check proběhl (stav jiný než NONE) a revize souhlasí; false jinak (i NULL argument).
 */
extern bool panel_qd_maint_check_current ( const st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Tón výsledku Check pro stavový řádek a počet nálezů.
 *
 * CLEAN = PANEL_QD_MAINT_TONE_OK; FINDINGS = PANEL_QD_MAINT_TONE_WARN
 * s počtem řádků nálezů (`check.n_findings`); ERROR, NONE a NULL =
 * PANEL_QD_MAINT_TONE_FAILED.
 *
 * @param d     Model.
 * @param count Výstup: počet nálezů (0 mimo WARN); smí být NULL.
 * @return en_PANEL_QD_MAINT_TONE.
 */
extern int panel_qd_maint_check_tone ( const st_PANEL_QD_MAINT_DATA *d, int *count );


/**
 * @brief Souhrnná věta výsledku Check, přeložená při volání.
 *
 * CLEAN: "No findings: %s files, %s blocks."; FINDINGS: "%d finding: %s files,
 * %s blocks." v množném čísle podle počtu (ngettext)
 * (počty "Unknown" bez výpisu); ERROR: "Check could not run: the image has no data.";
 * NONE: prázdný text.
 *
 * @param d    Model.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_check_summary ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/* ------------------------------------------------------------------------
 * Convert copy
 * ------------------------------------------------------------------------ */


/**
 * @brief Cílový formát převodu: vždy druhý formát než má dokument.
 * @param doc Dokument.
 * @return QD_FORMAT_MZQ pro QDF, QD_FORMAT_QDF pro MZQ; QD_FORMAT_UNKNOWN pro NULL nebo neznámý formát.
 */
extern en_QD_FORMAT panel_qd_maint_convert_target ( const st_MZDSK_QD_DOC *doc );


/**
 * @brief Přípona souboru formátu (".qdf", ".mzq"); jiný formát "".
 * @param format en_QD_FORMAT.
 * @return Statický řetězec.
 */
extern const char *panel_qd_maint_format_ext ( int format );


/**
 * @brief Zjistí, zda přípona cílového souboru odpovídá formátu obrazu Quick Disku.
 *
 * Přípona `.qdf` patří QDF, `.mzq` MZQ (bez ohledu na velikost písmen);
 * `.dsk` ani přípona druhého formátu se nepřijme. Jiná nebo žádná přípona
 * projde: obsah souboru formát určí sám (mzdsk_qd_probe()). Stejné pravidlo
 * používá Save Copy As session (mzdisk_session_save_copy_as()) i cíl převodu.
 *
 * @param path   Cílová cesta (UTF-8); NULL = false.
 * @param format Formát obrazu (en_QD_FORMAT).
 * @return true = cíl smí dostat obraz v tomto formátu.
 */
extern bool panel_qd_maint_target_ext_ok ( const char *path, int format );


/**
 * @brief Připraví převod do druhého formátu (mzdsk_qd_convert()) a zahodí dřívější.
 *
 * Výsledek drží model až do uložení nebo zahození. Zdrojový dokument se
 * nemění. `conv_accept` se vynuluje (souhlas se dává ke konkrétní zprávě).
 *
 * @param d   Model; nesmí být NULL.
 * @param doc Zdrojový dokument (i s nálezy a neuloženými změnami).
 * @return MZDSK_QD_OK (zpráva v `conv_info`, výsledek v `conv_img`);
 *         MZDSK_QD_ERR_NO_BLOCKS (zdroj bez bloků, převod se odmítá);
 *         MZDSK_QD_ERR_LIB (`conv_info.lib_err`; i NULL `doc` nebo neznámý formát).
 * @post `conv_prep_res` = návratová hodnota; `conv_ready` jen při MZDSK_QD_OK;
 *       `conv_reason` je NULL.
 */
extern en_MZDSK_QD_RES panel_qd_maint_convert_prepare ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Uvolní připravený převod (Cancel modálu, zánik session).
 * @param d Model; NULL = nic.
 * @post `conv_ready`, `conv_accept` a `conv_reopen` false, `conv_img` vynulovaný.
 */
extern void panel_qd_maint_convert_discard ( st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Odloží znovuotevření zprávy převodu po odmítnutém cíli (bug 2026-12-16-001).
 *
 * Zprávu nejde otevřít hned: fronta modálů (mzdisk_dlg_modal_busy()) pustí
 * modál, který se otevře první, a zprávu kreslí panel dřív než chybový modál
 * session na konci okna. Zpráva by tak chybu předběhla a ta by se ukázala až
 * po jejím zavření. Otevření proto provede panel_qd_maint_convert_reopen_poll().
 *
 * @param d Model; NULL = nic.
 * @post `conv_reopen` = `conv_ready` (bez připraveného převodu se nic neodkládá).
 */
extern void panel_qd_maint_convert_reopen_later ( st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Provede odložené znovuotevření zprávy převodu, pokud ho nic neblokuje.
 *
 * Volá se každý snímek před kreslením zprávy.
 *
 * @param d       Model; NULL = nic.
 * @param blocked true = chybový modál session je ještě otevřený (čekat).
 * @return true = zpráva se právě otevřela (`conv_open` nastaven); jinak false.
 * @post Po true je `conv_reopen` false a `conv_open` true; bez `conv_ready`
 *       se `conv_reopen` shodí a nic se neotevře.
 */
extern bool panel_qd_maint_convert_reopen_poll ( st_PANEL_QD_MAINT_DATA *d, bool blocked );


/**
 * @brief Zjistí, zda připravený převod potřebuje souhlas se ztrátou (zaškrtávátko v modálu).
 * @param d Model.
 * @return true = `conv_ready` a `conv_info.needs_accept`.
 */
extern bool panel_qd_maint_convert_needs_accept ( const st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Zjistí, zda smí uživatel připravený převod uložit (povolení tlačítka Save As...).
 * @param d Model.
 * @return true = `conv_ready` a (bez `needs_accept`, nebo `conv_accept`).
 */
extern bool panel_qd_maint_convert_can_save ( const st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Sestaví řádky celé zprávy převodu (jako `mzdsk-qd convert`).
 *
 * Vždy: "Conversion" ("QDF -> MZQ"), "Blocks in", "Blocks out", "Result
 * size"; jen nenulové: "Truncated block dropped (in the count)", "Truncated
 * block dropped (after the count)", "Bad tails made valid", "Bad tails after
 * the count", "Raw blocks (unknown marker)", "Unknown bytes dropped",
 * "Non-zero bytes outside blocks (not converted)", "Block layout" ("Differs
 * from the source"); vždy "Data loss" ("Yes, needs your consent" /
 * "No", přeložené při volání). Větu o CRC a mezerách vrací
 * panel_qd_maint_convert_note(). Zahozené bloky, neznámé bajty a "Data loss"
 * se souhlasem mají `loss`.
 *
 * @param d    Model.
 * @param rows Výstup; nesmí být NULL.
 * @param max  Kapacita @p rows (stačí PANEL_QD_MAINT_CONV_ROWS).
 * @return Počet řádků; 0 bez připraveného převodu.
 */
extern int panel_qd_maint_convert_rows ( const st_PANEL_QD_MAINT_DATA *d, st_PANEL_QD_MAINT_ROW *rows, int max );


/**
 * @brief Věta zprávy převodu o CRC, mezerách a polohách bloků (msgid).
 * @return "CRCs, gaps and block positions follow from the target format; this is not a loss."
 */
extern const char *panel_qd_maint_convert_note ( void );


/**
 * @brief Uloží připravený převod do jiného souboru.
 *
 * Pořadí kontrol: bez připraveného převodu MZDSK_QD_ERR_LIB; převod
 * připravený pro jinou revizi dokumentu (dokument se mezitím změnil, nebo
 * @p doc je NULL) MZDSK_QD_ERR_LIB s důvodem "The image changed after the
 * conversion was prepared. Run Convert copy again." a převod se zahodí
 * (zastaralý výsledek se nikdy neuloží ani nepřestaví potichu); prázdný cíl
 * MZDSK_QD_ERR_IO; cíl, který je souborem tohoto nebo jiného okna (@p target)
 * MZDSK_QD_ERR_SAME_PATH, u jiného okna s důvodem mzdisk_dlg_target_reason() v `conv_reason`; přípona cíle jiná než cílový formát
 * (panel_qd_maint_target_ext_ok()) MZDSK_QD_ERR_NAME s důvodem v
 * `conv_reason`; potřebný a nedaný souhlas MZDSK_QD_ERR_LOSS; jinak mzdsk_qd_save_image()
 * s GENERIC_DRIVER_SAVE_CREATE_MISSING (existující cíl už potvrdil
 * souborový dialog). Obnovovací kopii po selhání model nevede: její cestu
 * uloží do `conv_rescue` a soubor nechá na disku.
 *
 * @param d        Model; nesmí být NULL.
 * @param doc      Zdrojový dokument (kvůli revizi); NULL = zastaralý převod.
 * @param target   Výsledek mzdisk_session_check_target() pro @p out_path, zjištěný těsně před voláním.
 * @param out_path Cíl (UTF-8); NULL nebo "" = MZDSK_QD_ERR_IO.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_SAME_PATH; MZDSK_QD_ERR_NAME (přípona);
 *         MZDSK_QD_ERR_LOSS; MZDSK_QD_ERR_IO (detail v `conv_save_error`);
 *         MZDSK_QD_ERR_LIB (nic připraveno, nebo zastaralý převod s `conv_reason`).
 * @post `conv_result`, `conv_res`, `conv_reason` a `conv_path` popisují pokus.
 *       Při MZDSK_QD_OK a u zastaralého převodu se připravený převod uvolní;
 *       při SAME_PATH, NAME, LOSS a IO zůstane připravený (uživatel může
 *       zvolit jiný cíl nebo dát souhlas). Zdrojový dokument ani session se nemění.
 */
extern en_MZDSK_QD_RES panel_qd_maint_convert_save ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc,
                                                     en_MZDISK_TARGET target, const char *out_path );


/**
 * @brief Věta výsledku posledního uložení převodu, přeložená při volání.
 *
 * OK: "Saved a %s copy: %s" (formát, cesta); FAILED: "Convert copy failed: "
 * + důvod (`conv_reason`, jinak mzdisk_dlg_qd_res_reason()), případně " (detail)" a po selhání uložení
 * s obnovovací kopií řádky "A complete copy of the converted image was saved
 * to:" a cesta; NONE: prázdný text.
 *
 * @param d    Model.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_convert_result_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/**
 * @brief Důvod selhání posledního uložení převodu bez úvodu "Convert copy failed: " (text chybového modálu).
 *
 * Stejný obsah jako panel_qd_maint_convert_result_text() při FAILED bez úvodní
 * věty, kterou chybový modál nese v titulku: důvod (`conv_reason`, jinak
 * mzdisk_dlg_qd_res_reason()), případně " (detail)" a řádky obnovovací kopie.
 * Jindy (OK, NONE) prázdný text.
 *
 * @param d    Model.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_convert_failure_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/**
 * @brief Vezme požadavek "Open in new window" (jednorázově).
 *
 * Bere požadavek Convert copy i kopií karet Compact, Recover a Expert (`saved[].open_new`).
 *
 * @param d Model.
 * @return Cesta uložené kopie (platí do další změny modelu), nebo NULL bez požadavku.
 * @post Vrácený požadavek je shozený.
 */
extern const char *panel_qd_maint_take_open_new ( st_PANEL_QD_MAINT_DATA *d );


/* ------------------------------------------------------------------------
 * Připravená kopie (Compact copy, Recover, Fix CRC, Set count)
 * ------------------------------------------------------------------------ */


/**
 * @brief Zahodí připravenou kopii (Cancel modálu, zánik session).
 * @param d Model; NULL = nic.
 * @post `copy_ready` a `copy_reopen` false, `copy_img` vynulovaný. Dialog Recover zůstává.
 */
extern void panel_qd_maint_copy_discard ( st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Uloží obraz do jiného souboru než dokument a popíše pokus (společné jádro všech uložených kopií).
 *
 * Pořadí kontrol: obraz bez dat MZDSK_QD_ERR_LIB; cíl otevřený v některém okně
 * (@p target) MZDSK_QD_ERR_SAME_PATH s důvodem mzdisk_dlg_target_reason(); prázdný
 * cíl MZDSK_QD_ERR_IO; soubor dokumentu i přes jiný zápis cesty nebo odkaz
 * (mzdsk_qd_fs_same_target()) MZDSK_QD_ERR_SAME_PATH; přípona jiná než formát obrazu
 * (panel_qd_maint_target_ext_ok()) MZDSK_QD_ERR_NAME; jinak mzdsk_qd_save_image()
 * s GENERIC_DRIVER_SAVE_CREATE_MISSING (přepis už potvrdil souborový dialog).
 *
 * @param img      Obraz; nemění se.
 * @param target   Výsledek mzdisk_session_check_target() zjištěný těsně před voláním.
 * @param path     Cíl (UTF-8).
 * @param doc_path Soubor dokumentu; NULL nebo "" = dokument soubor nemá.
 * @param s        Výstup: popis pokusu; nesmí být NULL.
 * @return MZDSK_QD_OK nebo kód podle pořadí výše.
 */
extern en_MZDSK_QD_RES panel_qd_maint_write_copy ( const st_QD_IMAGE *img, en_MZDISK_TARGET target, const char *path,
                                                   const char *doc_path, st_PANEL_QD_MAINT_SAVED *s );


/**
 * @brief Text důvodu neúspěšného uložení kopie: důvod, detail zápisu a cesta obnovovací kopie (přeložené).
 * @param s    Popis pokusu; NULL nebo úspěch = prázdný text.
 * @param buf  Výstup.
 * @param size Velikost @p buf.
 */
extern void panel_qd_maint_saved_failure_text ( const st_PANEL_QD_MAINT_SAVED *s, char *buf, size_t size );


/**
 * @brief Navržené jméno kopie: jméno zdroje bez cesty a přípony, doplněk a přípona.
 * @param src_path Cesta zdroje (UTF-8, oddělovače '/' i '\'); bez jména platí "copy".
 * @param suffix   Doplněk ("-edited"); "" nebo NULL = žádný.
 * @param ext      Přípona s tečkou.
 * @param out      Výstup.
 * @param size     Velikost @p out.
 */
extern void panel_qd_maint_copy_file_name ( const char *src_path, const char *suffix, const char *ext, char *out, size_t size );


/**
 * @brief Uloží připravenou kopii do jiného souboru než dokument (RB7).
 *
 * Pořadí kontrol: bez připravené kopie MZDSK_QD_ERR_LIB; kopie z jiné revize
 * (nebo @p doc NULL) MZDSK_QD_ERR_LIB s důvodem a kopie se zahodí; Compact copy bez
 * souhlasu s přesunem chráněných bloků MZDSK_QD_ERR_LOSS; prázdný cíl
 * MZDSK_QD_ERR_IO; cíl je soubor dokumentu i přes jiný zápis cesty nebo odkaz
 * (mzdsk_qd_fs_same_target()) MZDSK_QD_ERR_SAME_PATH; přípona jiná než formát
 * kopie (panel_qd_maint_target_ext_ok()) MZDSK_QD_ERR_NAME; jinak
 * mzdsk_qd_save_image() s GENERIC_DRIVER_SAVE_CREATE_MISSING (existující cíl
 * už potvrdil souborový dialog). Soubor otevřený v jiném okně funkce nezná:
 * ověří ho volající těsně předtím (mzdisk_session_check_target(),
 * panel_qd_maint_copy_refuse()).
 *
 * @param d        Model; nesmí být NULL.
 * @param doc      Zdrojový dokument (kvůli revizi); nemění se.
 * @param img      Kopie k uložení (`&d->copy_img`).
 * @param path     Cíl (UTF-8).
 * @param doc_path Soubor dokumentu; NULL nebo "" = dokument ještě soubor nemá.
 * @return MZDSK_QD_OK nebo kód podle pořadí výše.
 * @post `saved[copy_op]` popisuje pokus. Při MZDSK_QD_OK a u zastaralé kopie
 *       se kopie uvolní (po úspěchu i dialog Recover); jinak zůstane
 *       připravená pro jiný cíl.
 */
extern en_MZDSK_QD_RES panel_qd_maint_save_copy ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc,
                                                  const st_QD_IMAGE *img, const char *path, const char *doc_path );


/**
 * @brief Zaznamená cíl, který odmítl rám (soubor otevřený v některém okně).
 * @param d      Model; nesmí být NULL.
 * @param target Výsledek mzdisk_session_check_target(), jiný než MZDISK_TARGET_OK.
 * @param path   Odmítnutý cíl.
 * @return MZDSK_QD_ERR_SAME_PATH.
 * @post `saved[copy_op]` nese důvod mzdisk_dlg_target_reason(); kopie zůstává připravená.
 */
extern en_MZDSK_QD_RES panel_qd_maint_copy_refuse ( st_PANEL_QD_MAINT_DATA *d, en_MZDISK_TARGET target, const char *path );


/**
 * @brief Odloží znovuotevření modálu operace po odmítnutém cíli (jako panel_qd_maint_convert_reopen_later()).
 * @param d Model; NULL = nic.
 * @post `copy_reopen` = `copy_ready`.
 */
extern void panel_qd_maint_copy_reopen_later ( st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Provede odložené znovuotevření modálu operace `copy_op`, pokud ho nic neblokuje.
 * @param d       Model; NULL = nic.
 * @param blocked true = chybový modál session je ještě otevřený (čekat).
 * @return true = modál se právě otevřel.
 */
extern bool panel_qd_maint_copy_reopen_poll ( st_PANEL_QD_MAINT_DATA *d, bool blocked );


/**
 * @brief Název operace pro stavový řádek.
 * @param op en_PANEL_QD_MAINT_COPY.
 * @return Msgid "Compact copy", "Recover", "Fix CRC", "Set count"; jinak "".
 */
extern const char *panel_qd_maint_copy_name ( int op );


/**
 * @brief Titulek chyby operace.
 * @param op en_PANEL_QD_MAINT_COPY.
 * @return Msgid "Compact copy failed", "Recover failed", "Fix CRC failed", "Set count failed"; jinak "".
 */
extern const char *panel_qd_maint_copy_fail_title ( int op );


/**
 * @brief Přípona navrženého jména souboru kopie ("-compact", "-recovered", "-crc", "-count"), aby nebylo jménem zdroje.
 * @param op en_PANEL_QD_MAINT_COPY.
 * @return Statický řetězec; jinak "".
 */
extern const char *panel_qd_maint_copy_suffix ( int op );


/**
 * @brief Věta výsledku posledního uložení kopie, přeložená při volání.
 *
 * OK: "Saved a %s copy: %s"; FAILED: titulek panel_qd_maint_copy_fail_title()
 * a panel_qd_maint_copy_failure_text(); NONE: prázdný text.
 *
 * @param d    Model.
 * @param op   en_PANEL_QD_MAINT_COPY.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_copy_result_text ( const st_PANEL_QD_MAINT_DATA *d, int op, char *buf, size_t size );


/**
 * @brief Důvod selhání posledního uložení kopie bez titulku (text chybového modálu).
 * @param d    Model.
 * @param op   en_PANEL_QD_MAINT_COPY.
 * @param buf  Výstup; nesmí být NULL. Mimo FAILED prázdný text.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_copy_failure_text ( const st_PANEL_QD_MAINT_DATA *d, int op, char *buf, size_t size );


/* ------------------------------------------------------------------------
 * Compact
 * ------------------------------------------------------------------------ */


/**
 * @brief Zjistí stav dokumentu pro karty Compact a Expert; počítá se jen při změně dokumentu nebo revize.
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument; NULL nebo bez dat = BLOCKED a bez bloku počtu.
 * @post `compact_state`, `compact_block`, `compact_mode` a `has_count` patří dokumentu.
 */
extern void panel_qd_maint_state_load ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Popis stavu Compact jako msgid: GUI kopie mzdsk_qd_compact_state_string() (shodu hlídá test).
 * @param st Stav.
 * @return Statický msgid; neplatný stav "Unknown state".
 */
extern const char *panel_qd_maint_compact_state_label ( en_MZDSK_QD_COMPACT_STATE st );


/**
 * @brief Důvod, proč nejde setřást ani kopie, přeložený při volání.
 *
 * Popis stavu, u bloku " (block N)" (od 0), a věta s odkazem na Recover;
 * u obrazu bez bloků jen věta s odkazem na Format. Když Compact jde (i jen do kopie), prázdný text.
 *
 * @param d    Model po panel_qd_maint_state_load().
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_compact_reason ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/**
 * @brief Připraví Compact: předpověď, a u obrazu s nálezy i kopii.
 *
 * Předpověď dělá mzdsk_qd_compact_to() do nového obrazu. Čistý obraz výsledek
 * zahodí (provede ho až panel_qd_maint_compact_run()), jinak zůstane jako
 * připravená kopie. Chráněné bloky se v ní vždy zachovají, souhlas
 * (`compact_keep`) se vynuluje a bez něj kopii uložit nejde
 * (panel_qd_maint_compact_copy_error()).
 *
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument; nemění se.
 * @return MZDSK_QD_OK; jinak chyba mzdsk_qd_compact_to() zapsaná i do výsledku
 *         karty (`compact_result` nebo `saved[COMPACT]`).
 */
extern en_MZDSK_QD_RES panel_qd_maint_compact_prepare ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Řádky předpovědi Compact.
 *
 * "Image size" a, když je známé, "Free space" (před a po), vždy bajty mimo bloky: u čistého obrazu
 * "Remains of formatting (dropped bytes)", jinak "Non-zero bytes outside blocks (dropped)", a "Unknown bytes among them" a "Blocks after the count (dropped)";
 * s chráněnými bloky "Protected blocks
 * kept" a "First protected block" (offset prvního v souboru obrazu, starý a nový).
 * Řádky "Unknown bytes among them" a "Blocks after the count (dropped)" mají
 * při nenulové hodnotě `loss`.
 *
 * @param d    Model po panel_qd_maint_compact_prepare().
 * @param rows Výstup; nesmí být NULL.
 * @param max  Kapacita (stačí PANEL_QD_MAINT_COMPACT_ROWS).
 * @return Počet řádků.
 */
extern int panel_qd_maint_compact_rows ( const st_PANEL_QD_MAINT_DATA *d, st_PANEL_QD_MAINT_ROW *rows, int max );


/**
 * @brief Upozornění předpovědi na zahozená neznámá data mimo bloky (msgid).
 *
 * Rozbor neuzná každý blok, takže neznámá data mimo bloky mohou být i celý
 * chráněný blok; `dropped_blocks` ho neukáže. Zbytek vzoru po formátování
 * (i stovky bajtů až desítky KB na čistém obrazu) upozornění nedává.
 *
 * @param d Model po panel_qd_maint_compact_prepare().
 * @return Msgid věty, nebo NULL bez neznámých dat.
 */
extern const char *panel_qd_maint_compact_warning ( const st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Zjistí, zda Compact zahodí data, ne jen zbytek vzoru (potvrzení je pak destruktivní).
 * @param d Model po panel_qd_maint_compact_prepare().
 * @return true = zahodí neznámé bajty mimo bloky nebo bloky za počtem.
 */
extern bool panel_qd_maint_compact_drops ( const st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Úvodní text potvrzení Compact a dialogu Compact copy, přeložený při volání (věty na řádcích).
 *
 * Compact na místě začíná tím, že se změní otevřený obraz a soubor až po Save.
 * Dál že soubory zůstanou, bez ztráty dat i vysvětlení zbytků formátování (jen
 * Compact na místě) a při stejném volném místě "No free space is gained.".
 *
 * @param d    Model po panel_qd_maint_compact_prepare().
 * @param buf  Výstup; nesmí být NULL. Bez předpovědi prázdný text.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_compact_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/**
 * @brief Poznámka nad souhlasem s přesunem chráněných bloků v Compact copy, přeložená při volání.
 *
 * Říká, že se poloha může změnit; když první chráněný blok podle předpovědi
 * zůstává na místě, dodá to, aby neodporovala řádku "First protected block".
 *
 * @param d    Model po panel_qd_maint_compact_prepare().
 * @param buf  Výstup; nesmí být NULL. Bez chráněných bloků prázdný text.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_compact_protected_note ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/**
 * @brief Proč zatím nejde uložit Compact copy.
 * @param d Model.
 * @return Msgid (chybí souhlas, že se chráněné bloky mohou přesunout), nebo NULL = smí se uložit.
 */
extern const char *panel_qd_maint_compact_copy_error ( const st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Provede Compact čistého dokumentu na místě (mzdsk_qd_compact()).
 * @param d   Model s platnou předpovědí (panel_qd_maint_compact_prepare()); nesmí být NULL.
 * @param doc Dokument.
 * @return MZDSK_QD_OK (revize o 1 vyšší, volající označí session jako
 *         změněnou); MZDSK_QD_ERR_LIB, když se dokument od předpovědi změnil;
 *         jinak chyba knihovny. Při chybě je dokument beze změny.
 * @post `compact_result`, `compact_error`, po úspěchu `compact_done_free_*`; výsledek dřívější kopie
 *       (`saved[COMPACT]`) se zapomene.
 */
extern en_MZDSK_QD_RES panel_qd_maint_compact_run ( st_PANEL_QD_MAINT_DATA *d, st_MZDSK_QD_DOC *doc );


/**
 * @brief Věta výsledku posledního provedeného Compact na místě, přeložená při volání; bez výsledku prázdný text.
 *
 * Zrušené potvrzení dalšího Compact ji nemění (`compact_done_free_*`).
 *
 * @param d    Model.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_compact_result_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/* ------------------------------------------------------------------------
 * Recover
 * ------------------------------------------------------------------------ */


/**
 * @brief Otevře dialog Recover: záchranný rozbor, nebo dosavadní výběr nad touž revizí.
 *
 * Nový rozbor vybere všechny nalezené soubory v pořadí na stopě a formát zdroje.
 *
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument; nemění se.
 * @return MZDSK_QD_OK (i bez nalezených souborů; dialog pak ukáže přeskočené bloky);
 *         MZDSK_QD_ERR_LIB zapsaná i do `saved[RECOVER]` (dialog se neotevře).
 */
extern en_MZDSK_QD_RES panel_qd_maint_recover_open ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Uvolní výsledek záchranného rozboru i výběr a zavře dialog.
 * @param d Model; NULL = nic.
 */
extern void panel_qd_maint_recover_discard ( st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Vybere nebo vynechá nalezený soubor.
 * @param d    Model s rozborem.
 * @param cand Číslo kandidáta (od 0).
 * @param on   true = vybrat.
 * @post `n_picked` a `same_picked` odpovídají výběru, `error` je NULL.
 */
extern void panel_qd_maint_recover_pick ( st_PANEL_QD_MAINT_DATA *d, int cand, bool on );


/**
 * @brief Posune vybraný řádek seznamu o jedno místo.
 * @param d     Model s rozborem.
 * @param delta -1 = výš, 1 = níž.
 * @return true = pořadí se změnilo (`sel` jde za souborem).
 */
extern bool panel_qd_maint_recover_move ( st_PANEL_QD_MAINT_DATA *d, int delta );


/**
 * @brief Offset nalezeného souboru v souboru obrazu: začátek bloku hlavičky i se synchronizací.
 *
 * Stejný bod jako offset přeskočeného bloku, Export block a `mzdsk-qd blocks`.
 *
 * @param d    Model s rozborem.
 * @param cand Číslo kandidáta (od 0).
 * @return Offset; mimo rozsah 0.
 */
extern uint32_t panel_qd_maint_recover_offset ( const st_PANEL_QD_MAINT_DATA *d, int cand );


/**
 * @brief Poznámka k nalezenému souboru, přeložená při volání: "found by search", nebo "after the count", a "same name as N" (N od 1).
 * @param d    Model s rozborem.
 * @param cand Číslo kandidáta (od 0).
 * @param buf  Výstup; nesmí být NULL. Bez poznámky prázdný text.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_recover_note ( const st_PANEL_QD_MAINT_DATA *d, int cand, char *buf, size_t size );


/**
 * @brief Proč nejde obraz z vybraných souborů uložit.
 * @param d Model.
 * @return Msgid "No files to recover were found.", "Select at least one file.",
 *         důvod posledního neúspěšného sestavení, nebo NULL = smí se sestavit.
 */
extern const char *panel_qd_maint_recover_error ( const st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Důvod přeskočení bloku jako msgid: GUI kopie mzdsk_qd_skip_string() (shodu hlídá test).
 * @param reason Důvod.
 * @return Statický msgid.
 */
extern const char *panel_qd_maint_skip_label ( en_MZDSK_QD_SKIP reason );


/**
 * @brief Text sloupce Reason u přeskočeného bloku, přeložený při volání.
 *
 * Opakovaná hlavička místo důvodu uvede číslo nalezeného souboru, se kterým
 * se shoduje ("same header as file 3"); u hlavičky jiného ztraceného souboru
 * "same header as another skipped block".
 *
 * @param s    Řádek seznamu; nesmí být NULL.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_skip_reason ( const st_MZDSK_QD_SKIPPED *s, char *buf, size_t size );


/**
 * @brief Text sloupce Name u přeskočeného bloku, jehož soubor není znám, přeložený při volání.
 * @param lost Stav vlastníka (st_MZDSK_QD_SKIPPED::lost).
 * @return "not certain" (tělo za hlavičkou s jinou délkou), "-" (soubor nejde určit); NULL = jméno je
 *         přečtené z hlavičky (i opakované), kreslí se `fname`.
 */
extern const char *panel_qd_maint_skip_owner_label ( en_MZDSK_QD_LOST lost );


/**
 * @brief Souhrn dialogu Recover, přeložený při volání: kolik souborů zachránit jde, kolik prokazatelně ne a zda mohou chybět další.
 *
 * Nula ztracených se uvede, jen když žádný přeskočený blok nemá neznámý
 * obsah (`n_unsure` 0), podle počtu nechybějí bloky a mimo nalezené soubory
 * nejsou neznámé bajty (`n_missing` a `n_unknown` 0). Jinak souhrn jednou
 * větou řekne, že další soubory mohou chybět, být v přeskočených blocích, nebo
 * obojí, a známý počet ztracených uvede jako dolní mez.
 *
 * @param d    Model s rozborem; bez něj prázdný text.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 * @return true = něco se ztratí nebo mohlo ztratit (souhrn se kreslí jako varování).
 */
extern bool panel_qd_maint_recover_summary ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/**
 * @brief Sestaví z vybraných souborů připravenou kopii (mzdsk_qd_recover_build()).
 * @param d   Model s rozborem; nesmí být NULL.
 * @param doc Dokument; nemění se.
 * @return MZDSK_QD_OK (`copy_ready`, operace RECOVER); MZDSK_QD_ERR_NO_BLOCKS (nic vybraného);
 *         MZDSK_QD_ERR_LIMIT s důvodem "The selected files do not fit on one Quick Disk.";
 *         MZDSK_QD_ERR_LIB, když se dokument od rozboru změnil; jinak chyba knihovny.
 * @post Při chybě je důvod v `recover.error` a dialog zůstává otevřený.
 */
extern en_MZDSK_QD_RES panel_qd_maint_recover_build ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc );


/* ------------------------------------------------------------------------
 * Expert
 * ------------------------------------------------------------------------ */


/**
 * @brief Blok vybraný v panelu Track.
 * @param track Model panelu Track.
 * @param doc   Dokument.
 * @return Číslo bloku od 0, nebo -1 (nic vybraného, nebo model patří jinému obsahu dokumentu).
 */
extern int panel_qd_maint_crc_selected ( const st_PANEL_QD_TRACK_DATA *track, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Důvod, proč stopa nemá použitelný blok počtu (Set count a Fix CRC bloku 0).
 * @param d Model po panel_qd_maint_state_load().
 * @return Msgid: u obrazu bez bloků odkaz na Format, jinak na Recover.
 */
extern const char *panel_qd_maint_no_count_reason ( const st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Proč je Fix CRC zakázané.
 * @param d     Model po panel_qd_maint_state_load().
 * @param track Model panelu Track.
 * @param doc   Dokument.
 * @return Msgid (obraz MZQ, obraz bez bloků, nevybraný blok, první blok není blok počtu, blok bez konce ve stopě,
 *         CRC už sedí), nebo NULL = povolené.
 */
extern const char *panel_qd_maint_crc_reason ( const st_PANEL_QD_MAINT_DATA *d, const st_PANEL_QD_TRACK_DATA *track,
                                               const st_MZDSK_QD_DOC *doc );


/**
 * @brief Připraví kopii s přepočítaným CRC bloku (mzdsk_qd_fix_crc()).
 * @param d     Model; nesmí být NULL.
 * @param doc   Dokument; nemění se.
 * @param block Číslo bloku od 0.
 * @return MZDSK_QD_OK (`copy_ready`, `crc_*`); jinak chyba knihovny zapsaná do
 *         `saved[FIX_CRC]`, u bloku 0, který není blokem počtu, s vlastním důvodem.
 */
extern en_MZDSK_QD_RES panel_qd_maint_crc_prepare ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc, uint32_t block );


/**
 * @brief Řádky zprávy Fix CRC: "Block", "Stored CRC", "Computed CRC" a "CRC file offset" (přepsané bajty, ne začátek bloku).
 * @param d    Model po panel_qd_maint_crc_prepare().
 * @param doc  Dokument.
 * @param rows Výstup; nesmí být NULL.
 * @param max  Kapacita (stačí PANEL_QD_MAINT_EXPERT_ROWS).
 * @return Počet řádků; 0 bez připravené kopie.
 */
extern int panel_qd_maint_crc_rows ( const st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc,
                                     st_PANEL_QD_MAINT_ROW *rows, int max );


/**
 * @brief Otevře dialog Set count s dosavadním počtem v poli.
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument; nemění se.
 * @return MZDSK_QD_OK (dialog otevřený, i když je dosavadní počet neplatný);
 *         MZDSK_QD_ERR_NO_BLOCKS zapsaná do `saved[SET_COUNT]` (stopa nemá blok počtu, cesta je Recover).
 */
extern en_MZDSK_QD_RES panel_qd_maint_count_open ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Přepočítá připravenou kopii podle `count_text` (po každé úpravě pole).
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument; nemění se.
 * @return MZDSK_QD_OK (`copy_ready`, `count_rep`); MZDSK_QD_ERR_INDEX (neplatné číslo, lichý nebo
 *         příliš velký počet); jinak chyba mzdsk_qd_set_count().
 */
extern en_MZDSK_QD_RES panel_qd_maint_count_update ( st_PANEL_QD_MAINT_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Nejvyšší povolený počet bloků: sudý, do QD_COUNT_MAX a nejvýš bloky na stopě.
 * @param d Model po panel_qd_maint_count_open().
 * @return Počet.
 */
extern uint32_t panel_qd_maint_count_max ( const st_PANEL_QD_MAINT_DATA *d );


/**
 * @brief Pravidlo pro nový počet pod polem dialogu Set count, přeložené při volání ("Even number, at most N.").
 * @param d    Model po panel_qd_maint_count_open().
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_count_rule ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/**
 * @brief Proč nejde Set count uložit, přeložené při volání.
 *
 * Nepovolený počet dostane větu s nejvyšší povolenou hodnotou. Dosavadní počet
 * (stav po otevření, i když je neplatný) větu nemá, uživatel nic špatně nezadal;
 * uložit ho nejde, leda by se opravilo CRC bloku počtu. Když uložit jde, prázdný text.
 *
 * @param d    Model.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 * @return true = smí se uložit.
 */
extern bool panel_qd_maint_count_error ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


/**
 * @brief Řádky zprávy Set count: "Current count", "Blocks that can be counted" (všechny kromě bloku počtu) a "What changes".
 *
 * "What changes" vyjmenuje bloky, které do počtu přibyly nebo z něj vypadly
 * (čísla od 0 jako v panelu Track); započítají-li se tytéž bloky, vlastní věta
 * řekne, že se mění jen počet nebo jen CRC bloku počtu. Dosavadní počet bez
 * opravy CRC má "Nothing, this is the current count" (vysvětluje zakázané
 * uložení), neplatný nový počet "-" (důvod dá panel_qd_maint_count_error()).
 *
 * @param d    Model po panel_qd_maint_count_open().
 * @param rows Výstup; nesmí být NULL.
 * @param max  Kapacita (stačí PANEL_QD_MAINT_EXPERT_ROWS).
 * @return Počet řádků.
 */
extern int panel_qd_maint_count_rows ( const st_PANEL_QD_MAINT_DATA *d, st_PANEL_QD_MAINT_ROW *rows, int max );


/* ------------------------------------------------------------------------
 * Format
 * ------------------------------------------------------------------------ */


/**
 * @brief Předpoví délku obrazu a vrácení hlavičky QDF po mzdsk_qd_format() (rozhodnutí R-E).
 *
 * MZQ: délka nad QD_MZQ_MAX_SIZE nebo pod QD_MZQ_FORMATTED_SIZE se změní na
 * QD_MZQ_FORMATTED_SIZE, jinak zůstane. QDF: vždy QD_QDF_FILE_SIZE;
 * rezerva hlavičky (bajty QD_QDF_SIGNATURE_SIZE až QD_QDF_HEADER_SIZE - 1)
 * jiná než QD_QDF_RESERVED_BYTE se vrátí na standardní.
 *
 * @param doc       Dokument s daty.
 * @param new_size  Výstup: délka po Formatu (smí být NULL).
 * @param hdr_reset Výstup: rezerva hlavičky QDF se změní (smí být NULL).
 * @return true = změní se délka souboru nebo hlavička (potvrzení to musí říct); false i pro NULL nebo dokument bez dat.
 */
extern bool panel_qd_maint_format_predict ( const st_MZDSK_QD_DOC *doc, uint32_t *new_size, bool *hdr_reset );


/**
 * @brief Položky potvrzení Formatu, přeložené při volání.
 *
 * V pořadí: ztracené soubory "N: JMÉNO (B bytes)" (N od 1, jméno v sadě
 * podle @p jp, vadná hlavička "?"), nebo "No files" (platný výpis bez
 * souborů), nebo "All data (the file listing cannot be read)"; pak data za
 * počtem: "%u protected block after the count", "%u block with a bad CRC
 * after the count"; "%u unknown byte outside blocks" (vše v množném čísle
 * podle počtu přes ngettext); podle
 * panel_qd_maint_format_predict() "File length changes: %u -> %u bytes"
 * a "Header reserve bytes are reset to standard". Položky nad @p max se
 * vynechají (poslední položka pak je "... and %u more").
 *
 * @param doc   Dokument; NULL = 0 položek.
 * @param jp    true = japonská varianta Sharp MZ ASCII pro jména.
 * @param items Výstup: pole @p max bufferů po PANEL_QD_MAINT_LINE_MAX bajtech; nesmí být NULL.
 * @param max   Kapacita (aspoň 2).
 * @return Počet položek.
 */
extern int panel_qd_maint_format_items ( const st_MZDSK_QD_DOC *doc, bool jp, char ( *items )[PANEL_QD_MAINT_LINE_MAX],
                                         int max );


/**
 * @brief Provede Format dokumentu (mzdsk_qd_format()) a zaznamená výsledek.
 *
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument s daty (i s nálezy).
 * @return MZDSK_QD_OK, nebo chyba mzdsk_qd_format() (dokument pak zůstal beze změny).
 * @post `format_result` a `format_res`; při úspěchu `format_old_size`,
 *       `format_new_size`, `format_hdr_reset` a revize dokumentu o 1 vyšší
 *       (volající označí session jako změněnou a přenačte modely QD).
 */
extern en_MZDSK_QD_RES panel_qd_maint_format_run ( st_PANEL_QD_MAINT_DATA *d, st_MZDSK_QD_DOC *doc );


/**
 * @brief Věta výsledku posledního Formatu, přeložená při volání.
 *
 * OK: "Formatted." a podle změn " File length changed: %u -> %u bytes."
 * a " Header reserve bytes reset to standard."; FAILED: "Format failed: "
 * + důvod + " The image was not changed."; NONE: prázdný text.
 *
 * @param d    Model.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_maint_format_result_text ( const st_PANEL_QD_MAINT_DATA *d, char *buf, size_t size );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_QD_MAINT_H */
