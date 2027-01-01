/**
 * @file disk_session.h
 * @brief Správa otevřených diskových obrazů v mzdisk GUI.
 *
 * Zapouzdřuje médium okna (disketa DSK: st_MZDSK_DISC + výsledek
 * auto-detekce, nebo Quick Disk: dokument st_MZDSK_QD_DOC) a GUI metadata
 * (dirty flag, cesta k souboru, režim práce). Umožňuje mít otevřených
 * více disků současně a přepínat mezi nimi.
 *
 * Životní cyklus session:
 *   mzdisk_session_open() -> práce s diskem -> mzdisk_session_save()
 *   -> mzdisk_session_close_by_id() (okno), nebo mzdisk_session_close_disk_by_id()
 *   (Close Disk: hlavní okno zůstane s prázdnou session)
 *
 * Všechny disky se implicitně otevírají do paměti (DSK memory driver,
 * Quick Disk celý obraz v dokumentu mzdsk_qd).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_DISK_SESSION_H
#define MZDISK_DISK_SESSION_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "panels/panel_info.h"
#include "panels/panel_map.h"
#include "panels/panel_hexdump.h"
#include "panels/panel_fsmz.h"
#include "panels/panel_cpm.h"
#include "panels/panel_mrs.h"
#include "panels/panel_geometry.h"
#include "panels/panel_boot.h"
#include "panels/panel_raw_io.h"
#include "panels/panel_qd_info.h"
#include "panels/panel_qd.h"
#include "panels/panel_qd_maint.h"
#include "panels/panel_qd_track.h"
#include "panels/panel_qd_hex.h"
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "libs/generic_driver/generic_driver.h"
#include "media.h"
#include "dialogs.h"
#include "fs_utf8.h"
#include "bg_job.h"


/** @brief Maximální počet současně otevřených disků. */
#define MZDISK_MAX_SESSIONS 16

/** @brief Maximální délka cesty k souboru. */
#define MZDISK_MAX_PATH 1024


/**
 * @brief Stav poslední operace nad session (audit L-19).
 *
 * Typ pro `st_MZDISK_SESSION::last_op_status`. Nahrazuje dřívější
 * `int` s volnými hodnotami 0/1/2 za silně typovaný enum - zamezí
 * záměně a čtení kódu je samo-popisné. Text stavového řádku skládá
 * mzdisk_session_last_op_text(), druh a tón mzdisk_frame_status_kind().
 */
typedef enum en_LAST_OP_STATUS {
    LAST_OP_NONE   = 0,   /**< Žádná operace dosud neproběhla (prázdný text). */
    LAST_OP_OK     = 1,   /**< Operace proběhla úspěšně ("<op> - OK", zeleně). */
    LAST_OP_FAILED = 2,   /**< Operace selhala nebo nedoběhla ("<op> - FAILED", červeně). */
    LAST_OP_WARN   = 3,   /**< Operace doběhla s nálezy: last_op_count položek druhu last_op_count_kind (Check Extents, D6: "<op> - N files with errors"; Check Quick Disku: "<op> - N findings"), jantarově. */
} en_LAST_OP_STATUS;


/**
 * @brief Druh počtu ve stavu LAST_OP_WARN (`st_MZDISK_SESSION::last_op_count_kind`).
 */
typedef enum en_LAST_OP_COUNT_KIND {
    LAST_OP_COUNT_FILES_WITH_ERRORS = 0,    /**< Soubory s chybou ("%d file with errors"; Check Extents CP/M). */
    LAST_OP_COUNT_FINDINGS          = 1     /**< Nálezy ("%d finding"; Check Quick Disku). */
} en_LAST_OP_COUNT_KIND;


/**
 * @brief Proč okno čeká na dotaz "soubor se na disku změnil" (`st_MZDISK_SESSION::save_ask`).
 *
 * Nastaví ho mzdisk_session_save_or_ask(), vyřídí mzdisk_session_save_answer().
 */
typedef enum en_MZDISK_SAVE_ASK {
    MZDISK_SAVE_ASK_NONE = 0,   /**< Žádný dotaz nečeká. */
    MZDISK_SAVE_ASK_SAVE,       /**< Samotné Save (nabídka, lišta, Ctrl+S, po dotazu Hexdumpu). */
    MZDISK_SAVE_ASK_PENDING,    /**< Save z modálu neuložených změn; odložená akce (pending_close, pending_open_path) čeká na odpověď. */
    MZDISK_SAVE_ASK_EXIT        /**< Save All při ukončení aplikace; čekat může víc oken najednou, ptají se postupně. */
} en_MZDISK_SAVE_ASK;


/**
 * @brief Jedna otevřená disková session (jedno "okno" mzdisk GUI).
 *
 * Zapouzdřuje disk (st_MZDSK_DISC), výsledek auto-detekce filesystému
 * a GUI metadata potřebná pro zobrazení a správu.
 *
 * Session může být ve stavech:
 *   - EMPTY - is_open == true, media == MZDISK_MEDIA_EMPTY: okno existuje,
 *     médium není načtené, v content area je welcome screen.
 *   - LOADED DSK - is_open == true, media == MZDISK_MEDIA_DSK, has_disk == true:
 *     disketa je načtená, panely DSK obsahují data.
 *   - LOADED QD - is_open == true, media == MZDISK_MEDIA_QD, has_disk == false,
 *     qd != NULL: obraz Quick Disku je načtený (panely QD, etapa A).
 * is_open == false znamená, že slot je volný.
 *
 * @par Invarianty:
 * - has_disk == ( media == MZDISK_MEDIA_DSK ); qd != NULL právě když media == MZDISK_MEDIA_QD.
 *   Místa platná pro každé médium se ptají mzdisk_session_has_media(), místa jen pro DSK
 *   has_disk (soupis devdocs/quick-disk/soupis-has-disk.md).
 * - Pokud has_disk == true, pak disc je platně otevřený a detect_result je naplněný;
 *   u media == QD má detect_result type MZDSK_FS_UNKNOWN (session_load_qd() ho nuluje).
 * - Větev QD nevolá dsk_tools_*, mzdsk_detect_* ani sektorový Hexdump; disc je u QD nevyužitý.
 * - Pokud is_open == false, obsah ostatních členů je nedefinovaný.
 * - has_disk == true implikuje is_open == true.
 * - is_dirty == true znamená, že v paměti jsou neuložené změny (jen s médiem, mzdisk_session_has_media()).
 * - id != 0 pokud is_open == true (monotónní id přidělené při vzniku session).
 * - Dokud mzdisk_bg_job_is_running(&job), disk (disc) patří pracovnímu
 *   vláknu úlohy: session ho nezavře, nenačte jiný, neuloží ani neobnoví
 *   panely a UI na něm nedělá sektorové I/O.
 * - Nejvýš jedna odložená akce modálu neuložených změn: pending_close a
 *   neprázdný pending_open_path současně neplatí, pokud se nastavují přes
 *   mzdisk_session_request_pending_open() / mzdisk_session_request_pending_close().
 * - file_print platí jen při file_print_valid a popisuje soubor filepath na
 *   disku, ne obraz v paměti (ten se úpravami mění).
 */
typedef struct st_MZDISK_SESSION {
    uint64_t id;                                /**< Stabilní identifikátor session (0 = neplatné). */
    int window_number;                          /**< Uživatelsky viditelné číslo okna: 0 = primární, 1..MZDISK_MAX_SESSIONS-1 = detached (první volné). */
    bool is_open;                               /**< Slot obsazený - okno session existuje. */
    bool has_disk;                              /**< DSK je načtený (LOADED DSK); platí has_disk == ( media == MZDISK_MEDIA_DSK ). */
    en_MZDISK_MEDIA media;                      /**< Druh načteného média (EMPTY, DSK, QD). */
    st_MZDSK_QD_DOC *qd;                        /**< Dokument Quick Disku (vlastní session, alokovaný při načtení QD, uvolní ho zavření nebo načtení jiného média); NULL právě když media != MZDISK_MEDIA_QD. */
    st_GENERIC_DRIVER_RESCUE qd_rescue;         /**< Obnovovací kopie posledního neúspěšného uložení QD (mzdsk_qd_save_image()); vede se pro cíl qd_rescue_target, nekopírovat strukturou. */
    char qd_rescue_target[MZDISK_MAX_PATH];     /**< Cíl uložení QD, ke kterému patří qd_rescue ("" = žádný); při uložení jinam se kopie přestane vést (generic_driver_rescue_forget()). */
    char qd_save_error[160];                    /**< Popis posledního selhání uložení QD "<fáze>[: <strerror>]" (jako mzdsk_disc_save_error_detail()); "" = žádné. */
    const char *media_error;                    /**< Nepřeložený důvod poslední neúspěšné operace s médiem, kterou nepopíše en_MZDSK_RES (msgid se statickou životností, např. "Not a Quick Disk image"); NULL = žádný. Nuluje ho každé načtení a uložení. */
    st_PANEL_QD_INFO_DATA qd_info;              /**< Model panelu Info Quick Disku (naplněný při načtení a uložení QD). */
    st_PANEL_QD_DATA qd_dir;                    /**< Model panelu Directory Quick Disku (naplněný při načtení QD, po úpravě a přenačtení panelů). */
    st_PANEL_QD_MAINT_DATA qd_maint;            /**< Model panelu Maintenance Quick Disku (výsledky Check, Convert copy, Compact, Recover, Expert a Format; připravený převod, kopii a nálezy Recover vlastní model). Vynuluje ho načtení a zavření média (session_qd_release()); výsledek Check platí jen pro revizi dokumentu, při které vznikl. */
    st_PANEL_QD_TRACK_DATA qd_track;            /**< Model panelu Track Quick Disku (bloky, úseky, výběr, zvětšení; vlastní alokace). Naplní se při kreslení a znovu jen při změně revize nebo dokumentu; vynuluje a uvolní ho načtení a zavření média (session_qd_release()). */
    st_PANEL_QD_HEX_DATA qd_hex;                /**< Model panelu Hexdump Quick Disku (kurzor, volba offsetů, Go to, hledání a editace kopie; snímek editace vlastní model). Naplní se při kreslení; vynuluje a uvolní ho načtení a zavření média (session_qd_release()), neuloženou editaci předtím chrání mzdisk_session_hex_request() a mzdisk_session_request_tab(). */
    bool is_dirty;                              /**< V paměti jsou neuložené změny (platí jen s médiem). */
    int active_tab;                             /**< Aktivní panel session (en_MZDISK_TAB); nastavuje se při vzniku na MZDISK_TAB_INFO; načtení DSK jej nemění, načtení QD vybere Directory (platný výpis) nebo Track (nálezy bez souborů). */
    bool is_primary;                            /**< Session se renderuje v hlavním okně (ne detached). */
    bool window_open;                           /**< Detached ImGui okno: uživatel neklikl křížek. */
    bool pending_close;                         /**< Session čeká na potvrzení zavření (dirty); vylučuje se s pending_open_path (mzdisk_session_request_pending_close()). */
    bool pending_reload;                        /**< Session čeká na potvrzení reloadu (dirty). */
    char pending_open_path[MZDISK_MAX_PATH];    /**< Cesta k souboru čekajícímu na otevření (po unsaved dialogu); neprázdná vylučuje pending_close (mzdisk_session_request_pending_open()). */
    char pending_hex_open_path[MZDISK_MAX_PATH]; /**< Cesta Open (i Open Recent) čekající na modál #41 neuložené editace Hexdumpu (M4 D6); "" = nic. Nastavuje se po mzdisk_session_hex_request() s HEXDUMP_PENDING_OPEN (u Quick Disku čeká qd_hex.pending); rám ji po Write (u Quick Disku Save copy) nebo Discard otevře a vymaže. Po Cancel či neúspěšném zápisu zůstane neprázdná až do začátku dalšího snímku render_session_frame(), který ji vymaže, když mzdisk_session_hex_open_waits() vrátí false; čte se jen při replace_request == 1, takže zpožděné vymazání nevadí. */
    bool pending_hex_close;                     /**< Write nebo Discard v #41 Hexdumpu uvolnil čekající zavření disku nebo okna (bug 2026-12-13-002); rám ho provede na konci snímku session (render_session_frame()) a vynuluje. */
    int shown_tab;                              /**< Panel (en_MZDISK_TAB) kreslený v minulém snímku podle active_tab, -1 = žádný (nová session); mění ho jen mzdisk_session_take_tab_switch() (M7 D6). */
    char last_save_error[MZDISK_DLG_REASON_MAX + 64];   /**< Chyba posledního pokusu o Save v unsaved dialogu (prázdné = žádná); místo pro "Save failed: " a text z mzdisk_dlg_save_failure_text() včetně celé cesty kopie. */
    st_MZDISK_FS_PRINT file_print;              /**< Otisk bajtů souboru filepath (ne obrazu v paměti, který knihovna u useknutého DSK zvětší), jak ho okno naposled načetlo (Open, Reload) nebo úspěšně zapsalo (Save, Save As); neúspěšné uložení ani kopie ho nemění. */
    bool file_print_valid;                      /**< file_print platí; false = Save změnu souboru nepozná a ukládá rovnou. */
    bool save_changed;                          /**< Poslední mzdisk_session_save() nic nezapsalo, protože se soubor liší od file_print (mzdisk_session_save_refused()). */
    int save_ask;                               /**< en_MZDISK_SAVE_ASK: dotaz na přepsání změněného souboru čeká na odpověď (mzdisk_session_save_answer()). */
    bool save_ask_elsewhere;                    /**< Při položení dotazu měl tentýž soubor otevřený i jiné okno (věta modálu). */
    st_MZDSK_DISC disc;                         /**< Diskový obraz (z mzdsk_global). */
    st_MZDSK_DETECT_RESULT detect_result;       /**< Výsledek auto-detekce FS. */
    char filepath[MZDISK_MAX_PATH];             /**< Absolutní cesta k souboru média (DSK nebo QDF/MZQ). */
    char display_name[256];                     /**< Krátký název session: s DSK "jméno.dsk (typ FS)", s QD "jméno.qdf (QDF)" nebo "(MZQ)", bez média msgid "New Window" (N_()), který texty modálů překládají při kreslení. */
    st_PANEL_INFO_DATA info_data;               /**< Data pro informační panel. */
    st_PANEL_MAP_DATA map_data;                 /**< Data pro blokovou mapu. */
    st_PANEL_HEXDUMP_DATA hexdump_data;         /**< Data pro hexdump viewer. */
    st_PANEL_FSMZ_DATA fsmz_data;               /**< Data pro FSMZ directory. */
    st_PANEL_CPM_DATA cpm_data;                 /**< Data pro CP/M directory. */
    st_PANEL_MRS_DATA mrs_data;                 /**< Data pro MRS directory. */
    st_PANEL_GEOMETRY_DATA geometry_data;        /**< Data pro geometrickou mapu. */
    st_PANEL_BOOT_DATA boot_data;               /**< Data pro boot sector viewer. */
    st_PANEL_RAW_IO_DATA raw_io_data;           /**< Data pro Raw I/O okno. */
    st_PANEL_GEOM_EDIT_DATA geom_edit_data;     /**< Data pro editaci geometrie. */
    en_LAST_OP_STATUS last_op_status;           /**< Stav poslední operace - viz en_LAST_OP_STATUS. */
    char last_op_msg[128];                      /**< Název poslední operace jako nepřeložený msgid (např. "Save", "Put"); překládá ho až mzdisk_session_last_op_text(). */
    int last_op_count;                          /**< Počet nálezů pro LAST_OP_WARN (druh v last_op_count_kind); -1 = bez čísla. */
    int last_op_count_kind;                     /**< en_LAST_OP_COUNT_KIND počtu last_op_count; mzdisk_session_set_last_op_count() nastaví soubory s chybou, mzdisk_session_set_last_op_findings() nálezy. */
    int last_op_done;                           /**< Hotové položky operace nad více položkami (např. DnD 2 ze 3); -1 = bez čísla. */
    int last_op_total;                          /**< Všechny položky operace; -1 = bez čísla. Text "(done/total)" jen při obou >= 0. */
    uint32_t last_op_seq;                       /**< Pořadí nastavení stavu: každé mzdisk_session_set_last_op_count() ho zvýší (přetečení nevadí, porovnává se jen rovnost); podle něj rám pozná, že panel během snímku nastavil výsledek sám (check_panel_last_op() v app_imgui.cpp). */
    st_MZDISK_ERROR_DIALOG error_dialog;        /**< Chybový modál session (nejvýš jeden, novější chyba přepíše otevřenou); při vzniku session zavřený. */
    st_MZDISK_BG_JOB job;                       /**< Úloha údržby na pozadí (defragmentace) a výsledek poslední operace údržby; běží-li, session je zaneprázdněná (mzdisk_session_is_busy()). */
    bool busy_notice_open;                      /**< Otevřený modál "okno nejde zavřít během defragmentace" (zavření okna nebo Ctrl+W nad zaneprázdněnou session). */
    bool views_stale;                           /**< Pohledy (map_data, info_data, boot_data, hexdump_data) nemusí odpovídat disku (zápis přes mzdisk_session_note_write(), snímek bez zobrazeného pohledu, mzdisk_frame_tab_is_view()); přepočítá je mzdisk_session_views_frame(), false po load a reload_panels (bug 2026-12-11-001, D5). */
} st_MZDISK_SESSION;


/**
 * @brief Správce všech otevřených sessions.
 *
 * Drží pole sessions a id aktivní session. Aktivní session je ta, na kterou
 * cílí globální akce (menu, toolbar, zkratky). Session se identifikuje přes
 * stabilní id - slot v poli sessions[] se recykluje po close+open a není
 * proto stabilním klíčem.
 *
 * @par Invarianty:
 * - active_id == 0 pokud žádná session není otevřená.
 * - active_id != 0 implikuje existenci otevřené session s tím id.
 * - next_id > 0 (monotónní counter, startuje od 1).
 */
typedef struct st_MZDISK_SESSION_MANAGER {
    st_MZDISK_SESSION sessions[MZDISK_MAX_SESSIONS];   /**< Pole slotů sessions. */
    uint64_t active_id;                                  /**< Id aktivní session (0 = žádná). */
    uint64_t next_id;                                    /**< Generátor id pro další session_open. */
    int count;                                           /**< Počet otevřených sessions. */
} st_MZDISK_SESSION_MANAGER;


/**
 * @brief Inicializuje session manager.
 *
 * Vynuluje všechny sessions a nastaví active_id na 0, next_id na 1.
 *
 * @param mgr Ukazatel na session manager.
 *
 * @pre mgr != NULL.
 * @post Všechny sessions jsou zavřené, active_id == 0, next_id == 1, count == 0.
 */
extern void mzdisk_session_manager_init ( st_MZDISK_SESSION_MANAGER *mgr );


/**
 * @brief Callback uvolnění stavu vázaného na disk session (dialogy panelů).
 *
 * Volá se, když session ztrácí nebo mění disk: mzdisk_session_close_by_id(),
 * mzdisk_session_close_disk_by_id(),
 * mzdisk_session_close_all() (pro každou otevřenou session),
 * mzdisk_session_load() (na začátku, ještě se starým diskem, i když načtení
 * pak selže a disk zůstane) a mzdisk_session_reload_panels(). Aplikace v něm uvolní
 * stav dialogů panelů session (`data->dlg`) přes `panel_*_dlg_release()`,
 * aby se zastaralé potvrzení neotevřelo nad jiným diskem ve stejném slotu.
 *
 * @param session Session, která ztrácí nebo mění disk; platná po dobu volání
 *                (disk ještě není zavřený).
 */
typedef void ( *mzdisk_session_release_cb_t ) ( st_MZDISK_SESSION *session );


/**
 * @brief Zaregistruje callback uvolnění stavu vázaného na disk session.
 *
 * Jeden callback pro celý proces (sdílí všechny session managery);
 * nové volání předchozí nahradí.
 *
 * @param cb Callback; NULL = žádný (výchozí stav, testy bez GUI).
 * @pre Volá se z UI vlákna (callback běží v témže vlákně jako operace session).
 * @post Operace session uvedené u mzdisk_session_release_cb_t volají `cb`.
 */
extern void mzdisk_session_set_release_hook ( mzdisk_session_release_cb_t cb );


/**
 * @brief Vytvoří prázdnou session (okno bez disku).
 *
 * Alokuje volný slot, přidělí id (mgr->next_id) a nastaví session do EMPTY
 * stavu: is_open = true, has_disk = false.
 *
 * Parametr allow_primary řídí, zda se nová session může stát primární:
 *   - true + žádná primární neexistuje → nová je primární (renderuje se
 *     v hlavním okně).
 *   - true + primární existuje → nová je detached (vlastní ImGui okno).
 *   - false → nová je vždy detached, i kdyby primární zatím nebyla.
 *
 * Typické použití:
 *   - Inicializace hlavního okna při startu aplikace: allow_primary = true.
 *   - File > New Window (nové detached okno): allow_primary = false.
 *
 * Nová session se stane aktivní (active_id = s->id).
 *
 * @param mgr Session manager.
 * @param allow_primary Povolit, aby se nová session stala primární.
 * @return Ukazatel na vytvořenou session, nebo NULL při MZDISK_MAX_SESSIONS.
 *
 * @pre mgr != NULL.
 * @post Při úspěchu: is_open = true, has_disk = false, window_open = true,
 *       id != 0, active_id = s->id, error_dialog zavřený a prázdný,
 *       raw_io_data ve výchozím stavu panel_raw_io_init() (okno zavřené,
 *       put_whole_file = true).
 */
extern st_MZDISK_SESSION* mzdisk_session_create_empty ( st_MZDISK_SESSION_MANAGER *mgr,
                                                         bool allow_primary );


/**
 * @brief Načte médium (DSK nebo obraz Quick Disku) do existující session.
 *
 * Druh média určí mzdisk_qd_probe() nad obsahem souboru (nejvýš
 * MZDSK_QD_LOAD_MAX + 1 bajtů) a příponou: QDF nebo MZQ jde větví Quick
 * Disku, NONE (i hlavička DSK pod `.mzq`/`.qdf`) cestou DSK. Soubor, který
 * nejde číst, jde s příponou `.qdf`/`.mzq` větví QD (chyba I/O), jinak
 * cestou DSK.
 *
 * Větev Quick Disku: dokument vznikne mimo session (mzdsk_qd_doc_from_buffer());
 * po úspěchu se uvolní dosavadní DSK i QD, media = MZDISK_MEDIA_QD, has_disk
 * false, model Info QD se naplní a aktivní panel je Directory (čitelný výpis
 * se soubory nebo čistý obraz), jinak Track. Chyba QD nastaví důvod
 * mzdisk_session_media_error() (msgid z mzdisk_dlg_qd_res_reason(), např.
 * "Not a Quick Disk image" pro `.mzq`, který obrazem není) a vrátí
 * MZDSK_RES_FORMAT_ERROR (obsah, velikost nad limit) nebo MZDSK_RES_DSK_ERROR
 * (soubor nejde číst); dosavadní médium zůstane.
 *
 * Větev DSK: nový DSK nejprve otevře do dočasné struktury mimo session. Teprve
 * když otevření uspěje, zavře dosavadní disk session (bez uložení -
 * volající musí zajistit případný save), přesune nový disk do session,
 * provede auto-detekci a naplní panel data. Neúspěšné otevření tak
 * dosavadní disk (i s neuloženými změnami) nezahodí.
 *
 * Úspěšný load vrací stav Raw I/O na výchozí (panel_raw_io_init()), tedy
 * okno Raw I/O otevřené nad předchozím diskem zavře: jeho rozsah patřil
 * staré geometrii.
 * Výběr v Block Map zruší (panel_map_clear_selection()) i při načtení
 * téhož souboru; přepočet mapy bez načtení (mzdisk_session_reload_panels(),
 * mzdisk_session_views_frame()) výběr naopak zachová. Stav ovládání Boot
 * Sectoru (`boot_data.ui`: zaškrtávátko Mini mode, modály a jejich vstup)
 * vynuluje; přepočet ho zachová.
 *
 * Model Hexdumpu znovu inicializuje (panel_hexdump_init()), takže
 * neuloženou editaci hexu zahodí bez dotazu (i při Reload téhož souboru).
 * Volající v GUI ji proto chrání dřív: Open, Open Recent a Reload nejdřív
 * volají panel_hexdump_request_replace() a s neuloženou editací čekají
 * na modál #41 (M4 dávky D6, open_disk_in_session() a Reload v liště
 * v app_imgui.cpp).
 *
 * Po detekci FS předá inverzi stop podle FS (MRS a P-CP/M80 10x512 celý disk)
 * Hexdumpu (panel_hexdump_set_fs_inversion(), v režimu Auto přepočte invert)
 * a Geometry (panel_geometry_apply_fs_inversion()); bug 2026-12-14-006.
 *
 * Session musí být existující (is_open = true). Typicky se volá:
 *   1. Po mzdisk_session_create_empty() pro prvotní načtení.
 *   2. Nad existující session pro záměnu disku (File > Open).
 *
 * @param session Existující session (is_open = true).
 * @param filepath Cesta k souboru média; může ukazovat i na session->filepath
 *                 (Reload) nebo na dočasný řetězec - funkce si cestu zkopíruje.
 * @return MZDSK_RES_OK při úspěchu,
 *         MZDSK_RES_DSK_ERROR při chybě otevření (soubor chybí nebo není platný DSK,
 *         obraz QD nejde číst),
 *         MZDSK_RES_FORMAT_ERROR pro soubor Quick Disku, který obrazem není nebo je
 *         příliš velký (důvod v mzdisk_session_media_error()),
 *         MZDSK_RES_UNKNOWN_ERROR při selhání alokace,
 *         MZDSK_RES_INVALID_PARAM pro zaneprázdněnou session (běží úloha;
 *         nic se nezmění a callback uvolnění se nevolá).
 *
 * @pre session != NULL, session->is_open == true, filepath != NULL.
 * @post Na začátku se vynuluje mzdisk_session_media_error(); nastaví ho jen chyba větve QD.
 * @post Při úspěchu DSK: media = MZDISK_MEDIA_DSK, qd == NULL, has_disk = true, disc a detect_result naplněné,
 *       panel data inicializovaná, is_dirty = false, views_stale = false, filepath a
 *       display_name podle nového souboru, disc.filename ukazuje na
 *       session->filepath a disc.sector_info_cb_data na session->disc;
 *       výsledek údržby předchozího disku je zahozený (job ve stavu IDLE).
 * @post Při úspěchu QD: media = MZDISK_MEDIA_QD, qd platný, has_disk = false,
 *       is_dirty = false, detect_result vynulovaný (MZDSK_FS_UNKNOWN), filepath podle
 *       souboru, display_name "jméno (QDF|MZQ)".
 * @post Při úspěchu: file_print je otisk načteného obsahu, save_ask == MZDISK_SAVE_ASK_NONE;
 *       při chybě se nemění.
 * @post Při chybě: médium (disk i dokument QD), media, has_disk, is_dirty, filepath,
 *       display_name i panel data zůstávají beze změny (session s diskem disk drží,
 *       EMPTY session zůstává EMPTY). Ohlášení chyby je na volajícím.
 * @note Na začátku volá callback uvolnění (mzdisk_session_set_release_hook()),
 *       i když načtení pak selže: dialogy panelů se zavřou, disk zůstane.
 */
extern en_MZDSK_RES mzdisk_session_load ( st_MZDISK_SESSION *session, const char *filepath );


/**
 * @brief Znovu načte médium session z jejího souboru (Reload) a nechá zobrazený panel.
 *
 * Volá mzdisk_session_load() s cestou session, neuložené změny tedy zahodí bez
 * dotazu (ptá se volající). Načtení Quick Disku jinak vybírá panel podle
 * obsahu; při Reload Quick Disku zůstane ten, na kterém uživatel je. Když
 * soubor mezitím změnil druh média, platí panel z mzdisk_session_load().
 *
 * @param session Session s médiem.
 * @return Návratová hodnota mzdisk_session_load(); MZDSK_RES_INVALID_PARAM i pro
 *         NULL, neotevřenou session a session bez média.
 * @post Při chybě médium, neuložené změny i active_tab beze změny.
 * @note Vedlejší efekty jako u mzdisk_session_load() (i callback uvolnění).
 */
extern en_MZDSK_RES mzdisk_session_reload ( st_MZDISK_SESSION *session );


/**
 * @brief Otevře DSK soubor jako novou session (compat wrapper).
 *
 * Kombinuje mzdisk_session_create_empty + mzdisk_session_load do jednoho
 * volání. Zachovává původní sémantiku: při úspěchu je nová session otevřená,
 * aktivní a LOADED (has_disk = true).
 *
 * @param mgr Session manager.
 * @param filepath Cesta k DSK souboru.
 * @return MZDSK_RES_OK při úspěchu,
 *         MZDSK_RES_DSK_ERROR při chybě otevření,
 *         MZDSK_RES_NO_SPACE pokud je dosažen limit MZDISK_MAX_SESSIONS.
 *
 * @pre mgr != NULL, filepath != NULL a ukazuje na existující soubor.
 * @post Při úspěchu: nová session je otevřená, je aktivní (active_id == s->id),
 *       has_disk == true, detect_result je naplněný, id != 0.
 *       Při chybě: stav manageru se nemění.
 */
extern en_MZDSK_RES mzdisk_session_open ( st_MZDISK_SESSION_MANAGER *mgr, const char *filepath );


/**
 * @brief Spočítá otisk obrazu session v paměti (disketa i Quick Disk).
 *
 * @param[in]  s Session (smí být NULL).
 * @param[out] p Otisk; nesmí být NULL, při false se nezmění.
 * @return true = otisk platí; false = session obraz v paměti nemá.
 */
extern bool mzdisk_session_print_image ( const st_MZDISK_SESSION *s, st_MZDISK_FS_PRINT *p );


/**
 * @brief Uloží změny aktivní session na disk.
 *
 * Soubor, který se od načtení nebo posledního uložení změnil (obsah se liší
 * od file_print: jiné okno, jiný program), nepřepíše (bug 2026-12-17-002):
 * vrátí MZDSK_RES_INVALID_PARAM, mzdisk_session_save_refused() dá true
 * a mzdisk_session_media_error() větu mzdisk_dlg_file_changed_reason().
 * Přepis po souhlasu uživatele dělá jen mzdisk_session_save_overwrite(),
 * dotaz v GUI mzdisk_session_save_or_ask(). Když soubor neexistuje nebo
 * nejde přečíst (a má zapamatovanou velikost), ukládá se bez kontroly
 * a případnou chybu ohlásí uložení.
 * Mezi kontrolou a zápisem může soubor změnit jiný program; to funkce nepozná.
 *
 * Zapíše paměťový obraz zpět do původního souboru (DSK přes mzdsk_disc_save(),
 * Quick Disk přes mzdsk_qd_save_image() s obnovovací kopií session `qd_rescue`
 * bez CREATE_MISSING: soubor, který mezitím zmizel, se nevytvoří znovu
 * a uložení skončí MZDSK_RES_DSK_ERROR s úplnou kopií).
 * Po úspěšném uložení nastaví is_dirty na false. Popis selhání zápisu
 * a obnovovací kopii vrací mzdisk_session_save_error_detail(),
 * mzdisk_session_rescue_path() a mzdisk_session_rescue_is_current() pro obě média.
 *
 * @param session Ukazatel na session k uložení.
 * @return MZDSK_RES_OK při úspěchu,
 *         MZDSK_RES_WRITE_PROTECTED pokud je disk chráněn proti zápisu,
 *         MZDSK_RES_DSK_ERROR při chybě zápisu,
 *         MZDSK_RES_INVALID_PARAM pro NULL, zaneprázdněnou session (běží úloha)
 *         a soubor změněný na disku (mzdisk_session_save_refused()); nic se
 *         nezapíše, is_dirty beze změny.
 *
 * @pre session->is_open == true.
 * @post Při úspěchu: is_dirty == false, soubor na disku odpovídá paměti,
 *       file_print je jeho otisk.
 * @post Při chybě: file_print beze změny. Zapsala-li se část souboru, další
 *       Save se proto zeptá.
 */
extern en_MZDSK_RES mzdisk_session_save ( st_MZDISK_SESSION *session );


/**
 * @brief Uloží změny session i přes soubor změněný na disku.
 *
 * Totéž co mzdisk_session_save() bez kontroly file_print. Volá se jen po
 * výslovném souhlasu uživatele (Overwrite v mzdisk_dlg_file_changed()).
 *
 * @param session Session; NULL = MZDSK_RES_INVALID_PARAM.
 * @return Jako mzdisk_session_save(); MZDSK_RES_INVALID_PARAM jen pro NULL
 *         nebo zaneprázdněnou session.
 * @post Jako mzdisk_session_save(); mzdisk_session_save_refused() dá false.
 */
extern en_MZDSK_RES mzdisk_session_save_overwrite ( st_MZDISK_SESSION *session );


/**
 * @brief Zjistí, zda poslední Save nic nezapsalo kvůli souboru změněnému na disku.
 *
 * @param s Session (smí být NULL).
 * @return true = poslední mzdisk_session_save() soubor odmítlo přepsat.
 */
extern bool mzdisk_session_save_refused ( const st_MZDISK_SESSION *s );


/**
 * @brief Uloží médium session do jiného souboru (Save As).
 *
 * Soubor otevřený v jiném okně (DSK i Quick Disk) těsně před zápisem odmítne
 * (bug 2026-12-16-007): pozdější Save toho okna by uložené změny tiše
 * přepsal. Vlastní soubor okna je povolený (totéž co Save), i když ho má
 * otevřený i jiné okno.
 *
 * Quick Disk se ukládá jen ve stejném formátu: cíl s příponou druhého
 * formátu (`.qdf` pro MZQ, `.mzq` pro QDF) nebo `.dsk` se odmítne
 * (MZDSK_RES_FORMAT_ERROR, mzdisk_session_media_error() obsahuje
 * "Use Convert copy"); jiná přípona projde.
 *
 * Paměťový obraz zapíše do @p filepath. Cestu session (filepath,
 * disc.filename) a display_name přepíše teprve po úspěšném zápisu; při
 * chybě session dál ukazuje na původní soubor a neuložené změny zůstávají.
 * Seznam posledních souborů neřeší - to je věc volajícího (jen při úspěchu).
 *
 * @param mgr Správce session (kvůli ostatním oknům); NULL = ostatní okna se nekontrolují.
 * @param session Session s médiem (mzdisk_session_has_media()).
 * @param filepath Cílová cesta; kopíruje se (oříznutí na MZDISK_MAX_PATH - 1 bajtů).
 * @return MZDSK_RES_OK při úspěchu,
 *         MZDSK_RES_WRITE_PROTECTED pokud je disk chráněn proti zápisu,
 *         MZDSK_RES_DSK_ERROR při chybě zápisu,
 *         MZDSK_RES_FORMAT_ERROR pro Quick Disk do cíle jiného formátu (nic se nezapíše),
 *         MZDSK_RES_UNKNOWN_ERROR pro neplatné argumenty nebo session bez média,
 *         MZDSK_RES_INVALID_PARAM pro soubor otevřený v jiném okně (důvod
 *         mzdisk_session_media_error()) a pro zaneprázdněnou session (běží
 *         úloha, bez důvodu); nic se nezapíše ani nezmění.
 *
 * @pre session != NULL s médiem, filepath != NULL a neprázdná.
 * @note Změnu cílového souboru na disku nekontroluje: přepis existujícího
 *       souboru potvrzuje uživatel v souborovém dialogu.
 * @post Při úspěchu: file_print je otisk uloženého souboru, při chybě beze změny.
 * @post Při úspěchu: filepath == @p filepath, u DSK disc.filename == session->filepath,
 *       display_name podle nového souboru, is_dirty == false.
 * @post Při chybě: filepath, disc.filename, display_name i is_dirty beze změny.
 */
extern en_MZDSK_RES mzdisk_session_save_as ( const st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *session,
                                             const char *filepath );


/**
 * @brief Uloží kopii média session do jiného souboru (Save Copy As), okno zůstává u původního.
 *
 * DSK zapíše přes mzdsk_disc_save() s dočasně přesměrovaným `disc.filename`,
 * Quick Disk přes mzdsk_qd_save_image() (CREATE_MISSING). Cíl stejný jako
 * soubor okna nebo soubor otevřený v jiném okně (mzdisk_session_check_target())
 * se odmítne s důvodem mzdisk_dlg_target_reason();
 * Quick Disk do cíle jiného formátu jako u mzdisk_session_save_as().
 *
 * @param mgr  Správce session (ostatní okna); NULL = hlídá se jen vlastní soubor.
 * @param s    Session s médiem.
 * @param path Cílová cesta (kopíruje se).
 * @return MZDSK_RES_OK; MZDSK_RES_DSK_ERROR (zápis selhal, detail
 *         mzdisk_session_save_error_detail()); MZDSK_RES_WRITE_PROTECTED (DSK);
 *         MZDSK_RES_FORMAT_ERROR (QD jiného formátu) a MZDSK_RES_INVALID_PARAM
 *         (soubor otevřený v tomto nebo jiném okně, zaneprázdněná session) s důvodem v
 *         mzdisk_session_media_error() (zaneprázdněná session bez důvodu);
 *         MZDSK_RES_UNKNOWN_ERROR pro neplatné argumenty nebo session bez média.
 * @post filepath, display_name, is_dirty, file_print a `disc.filename` (== filepath) se nikdy nemění.
 */
extern en_MZDSK_RES mzdisk_session_save_copy_as ( const st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *s,
                                                  const char *path );


/**
 * @brief Ověří, že cíl zápisu není soubor žádného otevřeného okna (RB7).
 *
 * Volá se těsně před zápisem každého výstupu, který nemá přepsat otevřený
 * soubor (Save Copy As, Convert copy, Get a export MZT Quick Disku; Save As
 * odmítá jen MZDISK_TARGET_OPEN_ELSEWHERE). Porovná
 * cíl se souborem okna @p s a pak se soubory ostatních otevřených oken
 * s médiem, DSK i Quick Disk. Tentýž soubor je stejná cesta
 * (mzdisk_fs_paths_same(), na Windows bez ohledu na velikost písmen), nebo
 * stejný cíl podle mzdsk_qd_fs_same_target(), který pozná i `..`, pevný
 * a symbolický odkaz. Cíl, který ještě neexistuje, je v pořádku.
 *
 * @param mgr  Správce session; NULL = kontroluje se jen @p s.
 * @param s    Session, ze které se zapisuje; NULL = každé okno je "jiné".
 * @param path Cílová cesta (UTF-8); NULL nebo "" = MZDISK_TARGET_OK (neplatný cíl odmítne zápis).
 * @return MZDISK_TARGET_OK, MZDISK_TARGET_IS_SOURCE (má přednost) nebo MZDISK_TARGET_OPEN_ELSEWHERE.
 * @note Existující soubory se jen krátce otevřou kvůli identitě; nic se nemění.
 */
extern en_MZDISK_TARGET mzdisk_session_check_target ( const st_MZDISK_SESSION_MANAGER *mgr, const st_MZDISK_SESSION *s,
                                                      const char *path );


/**
 * @brief Najde okno, které má daný soubor otevřený (spuštění se souborem, puštění souboru do okna).
 *
 * Tentýž soubor se pozná stejně jako v mzdisk_session_check_target().
 *
 * @param mgr  Správce session; NULL = NULL.
 * @param path Cesta (UTF-8); NULL nebo "" = NULL.
 * @return Session s médiem ze souboru, nebo NULL.
 */
extern st_MZDISK_SESSION *mzdisk_session_find_by_file ( st_MZDISK_SESSION_MANAGER *mgr, const char *path );


/**
 * @brief Najde prázdné okno, do kterého jde bez dotazu otevřít soubor.
 * @param mgr       Správce session; NULL = NULL.
 * @param prefer_id Id okna s předností; 0 = žádné. Pak má přednost aktivní okno a primární session.
 * @return Otevřená session bez média, nebo NULL.
 */
extern st_MZDISK_SESSION *mzdisk_session_find_empty ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t prefer_id );


/**
 * @brief Okno, do kterého se otevře disk vytvořený v New Disk ("vlastní" okno New Disk).
 *
 * Okno, ze kterého byl New Disk vyvolaný; když už neexistuje (nebo New Disk
 * vyvolalo hlavní okno bez session), primární session. Zaneprázdněné okno
 * (běží úloha) disk nevymění, nový disk proto půjde do nového okna a vlastní
 * okno není žádné. Stejné rozhodnutí používá rám při otevření hotového disku
 * i kontrola cíle mzdisk_session_check_new_disk().
 *
 * @param mgr Správce session; NULL = NULL.
 * @param id  Id okna, které New Disk vyvolalo; 0 = žádné.
 * @return Session, nebo NULL (nový disk potřebuje nové okno).
 */
extern st_MZDISK_SESSION *mzdisk_session_new_disk_window ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id );


/**
 * @brief Ověří, že New Disk nepřepíše soubor otevřený v jiném okně ani vlastní soubor s neuloženými změnami
 *        (bugy 2026-12-16-007 a 2026-12-17-001).
 *
 * Soubor vlastního okna (mzdisk_session_new_disk_window()) přepsat jde, nový
 * disk ho v tom okně nahradí. Má-li ale okno neuložené změny dokumentu nebo
 * neuloženou editaci Hexdumpu (DSK i Quick Disk), cíl se odmítne: okno by se
 * na ně zeptalo až při otevření nového disku, kdy je starý soubor přepsaný.
 * Má-li tentýž soubor otevřený i další okno, cíl se odmítne, protože to okno
 * by dál drželo starý obsah.
 *
 * @param mgr  Správce session; NULL = MZDISK_TARGET_OK.
 * @param id   Id okna, které New Disk vyvolalo; 0 = žádné.
 * @param path Cesta nového souboru (UTF-8); NULL nebo "" = MZDISK_TARGET_OK.
 * @return MZDISK_TARGET_OK, MZDISK_TARGET_OPEN_ELSEWHERE (má přednost) nebo MZDISK_TARGET_UNSAVED.
 * @note Session ani soubory se nemění.
 */
extern en_MZDISK_TARGET mzdisk_session_check_new_disk ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id, const char *path );


/**
 * @brief Zjistí, zda má session načtené médium (DSK nebo Quick Disk).
 *
 * Náhrada `has_disk` pro místa platná pro každé médium (soupis
 * devdocs/quick-disk/soupis-has-disk.md); místa jen pro DSK dál čtou has_disk.
 *
 * @param s Session (smí být NULL).
 * @return true pro otevřenou session s media != MZDISK_MEDIA_EMPTY.
 */
extern bool mzdisk_session_has_media ( const st_MZDISK_SESSION *s );


/**
 * @brief Důvod poslední neúspěšné operace s médiem, který nepopíše en_MZDSK_RES.
 *
 * Nastavují ho mzdisk_session_load() (chyba Quick Disku), mzdisk_session_save()
 * (soubor změněný na disku), mzdisk_session_save_as() a mzdisk_session_save_copy_as() (jiný formát, stejný
 * soubor); každá z nich ho na začátku vynuluje.
 *
 * @param s Session (smí být NULL).
 * @return Nepřeložený msgid se statickou životností (překládá volající přes `_()`),
 *         nebo NULL = důvod dává kód en_MZDSK_RES.
 */
extern const char *mzdisk_session_media_error ( const st_MZDISK_SESSION *s );


/**
 * @brief Jméno formátu obrazu Quick Disku session ("QDF" nebo "MZQ").
 *
 * @param s Session (smí být NULL).
 * @return "QDF" nebo "MZQ" (nepřekládá se); "" bez média QD.
 */
extern const char *mzdisk_session_qd_format_str ( const st_MZDISK_SESSION *s );


/**
 * @brief Popis selhání posledního uložení média "<fáze>[: <strerror>]".
 *
 * @param s Session (smí být NULL).
 * @return DSK: mzdsk_disc_save_error_detail(); QD: `qd_save_error`; "" pro NULL
 *         nebo bez selhání. Řetězec vlastní session, platí do dalšího uložení.
 */
extern const char *mzdisk_session_save_error_detail ( const st_MZDISK_SESSION *s );


/**
 * @brief Cesta obnovovací kopie posledního neúspěšného uložení média.
 *
 * @param s Session (smí být NULL).
 * @return DSK: mzdsk_disc_rescue_path(); QD: generic_driver_rescue_path() kopie
 *         `qd_rescue`; NULL = kopie se nevede. Platí do dalšího uložení nebo zavření.
 */
extern const char *mzdisk_session_rescue_path ( const st_MZDISK_SESSION *s );


/**
 * @brief Zjistí, zda vedená obnovovací kopie obsahuje obraz z posledního uložení.
 *
 * @param s Session (smí být NULL).
 * @return DSK: mzdsk_disc_rescue_is_current(); QD: kopie se vede a poslední
 *         zápis selhal ve fázi ORIG_*; jinak false.
 */
extern bool mzdisk_session_rescue_is_current ( const st_MZDISK_SESSION *s );


/**
 * @brief Zavře session podle id a uvolní její zdroje.
 *
 * Neuloží změny - volající musí případně zavolat mzdisk_session_save() předem.
 * Pokud je zavíraná session aktivní, vybere jinou otevřenou jako aktivní,
 * nebo nastaví active_id na 0.
 *
 * Pokud je zavíraná session primární (is_primary == true), primární status
 * se po zavření uvolní - nová primární bude nastavena až při dalším
 * mzdisk_session_open. Close Disk v GUI proto volá mzdisk_session_close_disk_by_id(),
 * která primární session ponechá (bug 2026-12-10-001).
 *
 * Zaneprázdněnou session (běží úloha, bug 2026-12-10-006) nezavře:
 * vrátí false a nic nezmění (ani callback uvolnění nevolá).
 *
 * @param mgr Session manager.
 * @param id Id session k zavření.
 * @return true = session byla otevřená a je zavřená;
 *         false = nic se nezavřelo: session je zaneprázdněná, id neexistuje
 *         (včetně 0 a už zavřené session) nebo mgr == NULL.
 *
 * @pre UI vlákno.
 * @post Při true: session s daným id je zavřená, zdroje
 *       uvolněny (včetně mutexu úlohy), active_id a count aktualizovány.
 * @note Před zavřením disku volá callback uvolnění (mzdisk_session_set_release_hook()).
 */
extern bool mzdisk_session_close_by_id ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id );


/**
 * @brief Close Disk: zavře disk okna; hlavní okno si ponechá prázdnou session.
 *
 * Pro detached session totéž co mzdisk_session_close_by_id() (zavře celé okno).
 * Pro primární session zavře jen disk a session uvede do stavu EMPTY se stejným
 * id, is_primary == true a číslem okna 0, takže hlavní okno dál má cíl pro Open,
 * Open Recent i New Disk (bug 2026-12-10-001). Stav vázaný na disk (panely,
 * výběr, poslední operace, výsledek úlohy, chybový modál, aktivní panel) se
 * vrátí na výchozí jako u nové session.
 *
 * Neuloží změny - volající musí případně zavolat mzdisk_session_save() předem.
 * Zaneprázdněnou session (běží úloha, bug 2026-12-10-006) nezavře: vrátí false
 * a nic nezmění (ani callback uvolnění nevolá).
 *
 * @param mgr Session manager.
 * @param id Id session.
 * @return true = disk (u detached celé okno) je zavřený;
 *         false = nic se nezměnilo: session je zaneprázdněná, id neexistuje
 *         (včetně 0) nebo mgr == NULL.
 *
 * @pre UI vlákno.
 * @post Při true u primární: session s @p id je otevřená, primární, has_disk == false,
 *       media == MZDISK_MEDIA_EMPTY, qd == NULL (dokument Quick Disku uvolněn), filepath "",
 *       is_dirty == false, active_id == @p id, count beze změny, mutex úlohy uvolněn.
 * @post Při true u detached: jako mzdisk_session_close_by_id().
 * @note Před zavřením disku volá callback uvolnění (mzdisk_session_set_release_hook()),
 *       i když primární session disk nemá.
 */
extern bool mzdisk_session_close_disk_by_id ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id );


/**
 * @brief Zavře všechny otevřené sessions.
 *
 * Neuloží změny - volající musí případně uložit předem. Běžící úlohy
 * nejdřív sloučí (mzdisk_bg_job_wait(), blokuje do jejich konce), aby se
 * disk nezavřel pod pracovním vláknem.
 *
 * @param mgr Session manager.
 *
 * @pre mgr != NULL, UI vlákno.
 * @post Všechny sessions jsou zavřené, count == 0, active_id == 0, žádná úloha neběží.
 * @note Pro každou otevřenou session volá callback uvolnění (mzdisk_session_set_release_hook()).
 */
extern void mzdisk_session_close_all ( st_MZDISK_SESSION_MANAGER *mgr );


/**
 * @brief Vrátí ukazatel na aktivní session (nebo NULL pokud žádná není).
 *
 * @param mgr Session manager.
 * @return Ukazatel na aktivní session, nebo NULL.
 */
extern st_MZDISK_SESSION* mzdisk_session_get_active ( st_MZDISK_SESSION_MANAGER *mgr );


/**
 * @brief Najde session podle id.
 *
 * @param mgr Session manager.
 * @param id Hledané id.
 * @return Ukazatel na otevřenou session s daným id, nebo NULL.
 */
extern st_MZDISK_SESSION* mzdisk_session_get_by_id ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id );


/**
 * @brief Vrátí ukazatel na primární session (renderuje se embedded v hlavním okně).
 *
 * @param mgr Session manager.
 * @return Ukazatel na primární session, nebo NULL pokud žádná není.
 */
extern st_MZDISK_SESSION* mzdisk_session_get_primary ( st_MZDISK_SESSION_MANAGER *mgr );


/**
 * @brief Nastaví aktivní session dle id.
 *
 * @param mgr Session manager.
 * @param id Id session (musí být otevřená).
 *
 * @post Pokud id odpovídá otevřené session, mgr->active_id = id.
 *       Jinak beze změny.
 */
extern void mzdisk_session_set_active_by_id ( st_MZDISK_SESSION_MANAGER *mgr, uint64_t id );


/**
 * @brief Znovu načte metadata disku a všechna panelová data.
 *
 * Použije se po operacích, které mění geometrii disku
 * (change-track, append-tracks, shrink). Refreshuje tracks_rules,
 * format, FS detekci a všechny panel data. Mapa se načte před Info
 * (Info bere obsazenost z modelu mapy, panel_info_load()).
 *
 * Hexdump se obnoví přes panel_hexdump_reload(): bez neuložené editace
 * jako panel_hexdump_init(), s neuloženou editací hexu ji ponechá
 * (pozice, data, kurzor), vezme limity nové geometrie a nastaví
 * refresh_pending; panel pak pod lištou ukáže pruh odloženého přepočtu.
 * Uživatele se neptá (rozhodnutí M4 dávky D6 potvrzené Michalem: dotaz #41
 * patří jen k Open, Open Recent a Reload, které disk nahrazují).
 * Inverzi stop podle nové detekce FS předá Hexdumpu
 * (panel_hexdump_set_fs_inversion(), ruční režim inverze zachová) a Geometry
 * (panel_geometry_apply_fs_inversion()); bug 2026-12-14-006.
 *
 * Session s Quick Diskem jen přenačte modely Info a Directory QD a display_name (DSK
 * knihovny nevolá); session bez média nechá beze změny.
 *
 * @param session Aktivní session.
 *
 * Nad zaneprázdněnou session (běží úloha) nedělá nic - ani callback
 * uvolnění nevolá; panely obnoví mzdisk_session_poll_job() po skončení úlohy.
 *
 * @pre session != NULL, session->is_open == true, disc platný, UI vlákno.
 * @post Všechna panelová data odpovídají aktuálnímu stavu disku a views_stale == false
 *       (pokud session nebyla zaneprázdněná; jinak se nemění nic). Výjimka:
 *       Hexdump s neuloženou editací drží data editace a má refresh_pending.
 * @note Na začátku volá callback uvolnění (mzdisk_session_set_release_hook()).
 */
extern void mzdisk_session_reload_panels ( st_MZDISK_SESSION *session );


/**
 * @brief Zjistí jednou po změně active_tab, že session přepnula panel (M7 D6).
 *
 * Porovná active_tab s panelem minulého snímku (shown_tab) a shown_tab
 * srovná. Rám okna (render_session_frame()) podle výsledku zavře souborové
 * dialogy panelů session, které by jinak osiřely (IGFD je singleton a jeho
 * dialog kreslí jen panel, který ho otevřel).
 *
 * @param s Session; NULL = false.
 * @return true = active_tab se od minulého volání změnil (jen jednou na změnu);
 *         false = beze změny nebo první volání nové session (shown_tab -1).
 * @post s->shown_tab == s->active_tab.
 */
extern bool mzdisk_session_take_tab_switch ( st_MZDISK_SESSION *s );


/**
 * @brief Zjistí, zda je session zaneprázdněná (běží její úloha na pozadí).
 *
 * @param s Session; NULL = false.
 * @return true, dokud úloha neprošla mzdisk_session_poll_job() (stav RUNNING nebo FINISHED).
 * @pre UI vlákno.
 */
extern bool mzdisk_session_is_busy ( st_MZDISK_SESSION *s );


/**
 * @brief Zjistí, zda je zaneprázdněná kterákoli otevřená session.
 *
 * @param mgr Session manager; NULL = false.
 * @return true, pokud aspoň jedna otevřená session je zaneprázdněná.
 * @pre UI vlákno.
 */
extern bool mzdisk_session_any_busy ( st_MZDISK_SESSION_MANAGER *mgr );


/**
 * @brief Má ukončení po "Exit When Done" ještě počkat?
 *
 * Čeká, dokud běží úloha některé session nebo některé okno čeká na odpověď,
 * zda přepsat soubor změněný na disku (mzdisk_session_save_ask_first()), nebo
 * na dotaz na neuloženou editaci Hexdumpu (#41): ukončení by se během dotazu
 * neprovedlo a uživatelova volba by se ztratila.
 *
 * @param mgr Session manager; NULL = false.
 * @return true = zkusit znovu v dalším snímku; false = ukončení se smí spustit.
 */
extern bool mzdisk_session_exit_must_wait ( st_MZDISK_SESSION_MANAGER *mgr );


/**
 * @brief Spustí defragmentaci disku session jako úlohu na pozadí.
 *
 * Podle detekovaného FS zvolí funkci úlohy a argumenty (FSMZ:
 * panel_fsmz_defrag_job() s FSMZ_MAX_DIR_ITEMS položkami adresáře,
 * CP/M: panel_cpm_defrag_job() s DPB z detekce, MRS: panel_mrs_defrag_job()
 * s blokem FAT z konfigurace MRS). Před startem vrátí Raw I/O na výchozí
 * stav (panel_raw_io_init(), okno zavřené), protože Raw I/O čte disk.
 *
 * Bez backendu vláken (testy) nebo při selhání vytvoření vlákna proběhne
 * defragmentace synchronně; výsledek pak stejně převezme
 * mzdisk_session_poll_job().
 *
 * @param s Session s diskem; NULL = false.
 * @return true = úloha spuštěná (session je zaneprázdněná až do
 *         mzdisk_session_poll_job()); false = session bez disku, FS bez
 *         defragmentace, nebo úloha už běží.
 * @pre UI vlákno.
 * @post Při true: mzdisk_session_is_busy(s) == true, raw_io_data ve výchozím stavu.
 */
extern bool mzdisk_session_start_defrag ( st_MZDISK_SESSION *s );


/**
 * @brief Převezme skončenou úlohu session a ohlásí výsledek údržby.
 *
 * Volá se každý snímek pro každou otevřenou session (i bez vykresleného
 * panelu Maintenance). Když úloha skončila, sloučí vlákno, nastaví
 * is_dirty (i při chybě - obraz se mohl částečně změnit) a obnoví panely
 * (mzdisk_session_reload_panels()). Pokud úloha neběží a její výsledek
 * (DONE, i z mzdisk_bg_job_set_result()) ještě nebyl ohlášený, zapíše ho
 * jednou do last_op (OK / FAILED s názvem z mzdisk_maint_op_name()).
 * Neúspěšná synchronní údržba (Repair DINFO, Format File Area) mohla před
 * chybou obraz částečně přepsat: při jejím ohlášení nastaví is_dirty
 * a obnoví panely stejně jako po defragmentaci. Úspěšnou synchronní
 * údržbu označí a znovu načte panel, který ji provedl.
 *
 * @param s Session; NULL = false.
 * @return true = v tomto volání se sloučila skončená úloha.
 * @pre UI vlákno.
 * @post Po skončení úlohy: !mzdisk_session_is_busy(s), job.reported == true.
 * @post Po ohlášení neúspěšného Repair nebo Format: is_dirty == true.
 */
extern bool mzdisk_session_poll_job ( st_MZDISK_SESSION *s );


/**
 * @brief Vrátí textový popis detekovaného filesystému.
 *
 * Jména FS ("FSMZ", "CP/M", "MRS") jsou vlastní jména bez značky; "Boot only"
 * a "Unknown" jsou msgid (N_()). Volající, který text zobrazuje, ho překládá
 * `_()` (vlastní jména projdou gettextem beze změny).
 *
 * @param type Typ filesystému z auto-detekce.
 * @return Statický nepřeložený řetězec (např. "FSMZ", "CP/M", "MRS", "Unknown").
 */
extern const char* mzdisk_session_fs_type_str ( en_MZDSK_FS_TYPE type );


/**
 * @brief Vrátí detailní textový popis filesystému včetně CP/M varianty.
 *
 * Pro CP/M rozlišuje SD a HD podle cpm_format v detect_result.
 * Pro ostatní FS typy vrací stejný řetězec jako mzdisk_session_fs_type_str()
 * (msgid "Boot only" a "Unknown", ostatní vlastní jména; čip karty disku
 * ho překládá `_()` při kreslení).
 *
 * @param result Výsledek auto-detekce FS.
 * @return Statický nepřeložený řetězec (např. "FSMZ", "CP/M SD", "CP/M HD", "P-CP/M80", "MRS", "Unknown").
 *
 * @pre result != NULL.
 */
extern const char* mzdisk_session_fs_type_str_detail ( const st_MZDSK_DETECT_RESULT *result );


/**
 * @brief Zjistí, zda session zobrazuje FS-specifické panely (Directory, Maintenance).
 *
 * Podmínka odpovídá renderu FS záložek: typ FS je FSMZ, CP/M nebo MRS a
 * odpovídající panelová data (fsmz_data / cpm_data / mrs_data) jsou načtená.
 *
 * @param s Session (smí být NULL).
 * @return true pokud jsou FS panely dostupné; false pro NULL, EMPTY session,
 *         session s Quick Diskem (has_disk false) nebo disk bez rozpoznaného FS.
 */
extern bool mzdisk_session_has_fs_panels ( const st_MZDISK_SESSION *s );


/**
 * @brief Odložená akce session, čekající na modál neuložených změn.
 *
 * Vrací ji mzdisk_session_take_pending(); po Save / Don't Save se
 * provede právě jedna.
 */
typedef enum en_MZDISK_PENDING_ACTION {
    MZDISK_PENDING_NONE = 0,    /**< Žádná akce nečeká. */
    MZDISK_PENDING_OPEN,        /**< Načíst jiný disk do session (pending_open_path). */
    MZDISK_PENDING_CLOSE        /**< Zavření po dotazu (pending_close, Close Disk nebo křížek detached okna): detached okno se zavře celé, hlavní okno přijde jen o disk. */
} en_MZDISK_PENDING_ACTION;


/**
 * @brief Odloží otevření jiného disku do session až po modálu neuložených změn.
 *
 * Nastaví pending_open_path a zruší případné čekající zavření okna:
 * platí vždy jen novější požadavek, aby po Save / Don't Save neproběhly
 * obě akce (načtení disku a pak zavření okna).
 *
 * @param s    Session; NULL = nic.
 * @param path Cesta k DSK; NULL nebo "" = nic. Kopíruje se (oříznutí na
 *             MZDISK_MAX_PATH - 1 bajtů).
 * @post s->pending_open_path == path, s->pending_close == false.
 */
extern void mzdisk_session_request_pending_open ( st_MZDISK_SESSION *s, const char *path );


/**
 * @brief Odloží zavření okna session až po modálu neuložených změn.
 *
 * Nastaví pending_close a zruší případné čekající otevření jiného disku
 * (platí novější požadavek - viz mzdisk_session_request_pending_open()).
 *
 * @param s Session; NULL = nic.
 * @post s->pending_close == true, s->pending_open_path je prázdná.
 */
extern void mzdisk_session_request_pending_close ( st_MZDISK_SESSION *s );


/**
 * @brief Zruší odloženou akci (Cancel v modálu neuložených změn).
 *
 * @param s Session; NULL = nic.
 * @post s->pending_close == false, s->pending_open_path je prázdná.
 */
extern void mzdisk_session_cancel_pending ( st_MZDISK_SESSION *s );


/**
 * @brief Vyzvedne odloženou akci session a oba příznaky vynuluje.
 *
 * Pokud jsou (např. přímým zápisem do struktury) nastavené oba příznaky,
 * přednost má otevření disku - stejně jako v dřívějším apply_pending_action().
 *
 * @param s         Session; NULL = MZDISK_PENDING_NONE.
 * @param path      Výstup cesty pro MZDISK_PENDING_OPEN; NULL = cestu nevracet.
 *                  Pro jiné výsledky se nemění.
 * @param path_size Velikost bufferu @p path (včetně koncové nuly).
 * @return Akce, která se má provést; MZDISK_PENDING_NONE = nic nečeká.
 * @post s->pending_close == false, s->pending_open_path je prázdná.
 */
extern en_MZDISK_PENDING_ACTION mzdisk_session_take_pending ( st_MZDISK_SESSION *s, char *path, size_t path_size );


/**
 * @brief Zjistí, zda má okno ukázat modál neuložených změn (Cancel / Don't Save / Save).
 *
 * @param s Session (smí být NULL).
 * @return true = čeká odložená akce a nečeká dotaz na změněný soubor, který
 *         má přednost (oba modály nikdy nejsou otevřené najednou).
 */
extern bool mzdisk_session_unsaved_waits ( const st_MZDISK_SESSION *s );


/**
 * @brief Výsledek mzdisk_session_save_or_ask().
 */
typedef enum en_MZDISK_SAVE_STEP {
    MZDISK_SAVE_STEP_SAVED = 0, /**< Uloženo. */
    MZDISK_SAVE_STEP_FAILED,    /**< Uložení selhalo; ohlásí ho volající. */
    MZDISK_SAVE_STEP_ASKED      /**< Nic se nezapsalo, okno čeká na odpověď na dotaz (save_ask). */
} en_MZDISK_SAVE_STEP;


/**
 * @brief Uloží session a při souboru změněném na disku položí dotaz.
 *
 * Společná cesta všech uložení okna v GUI kromě Save As a kopií.
 *
 * @param mgr Správce session (věta o jiném okně); NULL = ostatní okna se nehledají.
 * @param s   Session s médiem.
 * @param why Odkud uložení přišlo (en_MZDISK_SAVE_ASK kromě NONE); určuje,
 *            co udělá odpověď.
 * @param[out] res Výsledek mzdisk_session_save(); smí být NULL.
 * @return en_MZDISK_SAVE_STEP.
 * @post Při MZDISK_SAVE_STEP_ASKED: save_ask == @p why, last_save_error "",
 *       soubor, dirty i odložená akce beze změny. Jinak save_ask beze změny.
 */
extern en_MZDISK_SAVE_STEP mzdisk_session_save_or_ask ( const st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *s,
                                                        en_MZDISK_SAVE_ASK why, en_MZDSK_RES *res );


/**
 * @brief Najde okno, jehož dotaz na změněný soubor je na řadě.
 *
 * @param mgr Správce session (smí být NULL).
 * @return První session (podle slotu) se save_ask jiným než NONE; NULL = nic nečeká.
 */
extern st_MZDISK_SESSION *mzdisk_session_save_ask_first ( st_MZDISK_SESSION_MANAGER *mgr );


/**
 * @brief Odpověď na dotaz "soubor se na disku změnil".
 */
typedef enum en_MZDISK_SAVE_ANSWER {
    MZDISK_SAVE_ANSWER_CANCEL = 0,  /**< Neuložit. */
    MZDISK_SAVE_ANSWER_SAVE_AS,     /**< Neuložit sem, otevřít dialog Save As. */
    MZDISK_SAVE_ANSWER_OVERWRITE    /**< Přepsat změněný soubor. */
} en_MZDISK_SAVE_ANSWER;


/**
 * @brief Co má volající udělat po odpovědi (mzdisk_session_save_answer()).
 *
 * @par Invarianty:
 * `run_pending`, `cancel_exit` a `open_save_as` při `tried == true`: jen
 * `run_pending`, a to jen po úspěšném uložení.
 */
typedef struct st_MZDISK_SAVE_ANSWERED {
    en_MZDISK_SAVE_ASK why; /**< Odkud dotaz přišel (NONE = žádný nečekal, nic se nestalo). */
    bool tried;             /**< Overwrite se pokusil uložit; výsledek je v `res`. */
    en_MZDSK_RES res;       /**< Výsledek mzdisk_session_save_overwrite() při `tried`, jinak MZDSK_RES_OK. */
    bool run_pending;       /**< Provést odloženou akci (mzdisk_session_take_pending()). */
    bool cancel_exit;       /**< Zrušit ukončení aplikace. */
    bool open_save_as;      /**< Otevřít dialog Save As této session. */
} st_MZDISK_SAVE_ANSWERED;


/**
 * @brief Vyřídí odpověď na dotaz "soubor se na disku změnil".
 *
 * - Overwrite uloží. Po úspěchu odložená akce pokračuje; po chybě zůstane
 *   čekat, takže se vrátí modál neuložených změn (u ukončení seznam disků).
 *   Odložená akce se bere taková, jaká je při odpovědi: zavření okna, o které
 *   uživatel požádal až během dotazu, se vyřídí stejně.
 * - Cancel a Save As nic nezapíšou a odloženou akci zruší. U dotazu
 *   z ukončení zruší ukončení i dotazy ostatních oken. Chyby uložení
 *   ostatních oken (last_save_error) nechá být: seznam je ještě neukázal,
 *   ohlásí je volající (save_flow_imgui.cpp).
 *
 * @param mgr    Správce session (zrušení dotazů ostatních oken při ukončení); nesmí být NULL.
 * @param s      Session s čekajícím dotazem; NULL nebo bez dotazu = nic.
 * @param answer Odpověď uživatele.
 * @return Co má volající udělat dál.
 * @post s->save_ask == MZDISK_SAVE_ASK_NONE.
 */
extern st_MZDISK_SAVE_ANSWERED mzdisk_session_save_answer ( st_MZDISK_SESSION_MANAGER *mgr, st_MZDISK_SESSION *s,
                                                            en_MZDISK_SAVE_ANSWER answer );


/**
 * @brief Vygeneruje titulek OS/ImGui okna pro session.
 *
 * Formát:
 * - Primární session bez média:  "mzdisk vX.Y.Z"
 * - Primární session s médiem:   "mzdisk vX.Y.Z - name.dsk" (Quick Disk "name.qdf (QDF)",
 *                                "name.mzq (MZQ)": jméno souboru a formát)
 * - Detached session bez média:  "mzdisk #NN"
 * - Detached session s médiem:   "mzdisk #NN - name.dsk" (Quick Disk jako u primární)
 *
 * kde NN je `session->id` (monotónní counter, 1..).
 *
 * Používá se jak pro SDL_SetWindowTitle hlavního okna, tak pro prefix
 * ImGui Begin titulku detached okna (plus stabilní `###mzdisk-session-...`
 * suffix pro ImGui ID).
 *
 * @param[in]  session Session (smí být NULL → vrátí "mzdisk vX.Y.Z").
 * @param[out] buf     Výstupní buffer (min ~280 B).
 * @param      size    Velikost bufferu.
 */
extern void mzdisk_session_format_window_title (
    const st_MZDISK_SESSION *session, char *buf, size_t size );


/**
 * @brief Nastaví stav poslední operace pro zobrazení ve statusbaru.
 *
 * Totéž co mzdisk_session_set_last_op_count() se všemi čísly -1 (text
 * bez počtu nálezů a bez "(done/total)").
 *
 * @param session Session, do které se stav zapisuje; NULL = bez efektu.
 * @param status  Stav operace (en_LAST_OP_STATUS).
 * @param msgid   Název operace jako nepřeložený msgid (např. "Save"); ukládá
 *                se nepřeložený (zkopíruje se, delší se ořízne na 127 bajtů),
 *                překládá ho až mzdisk_session_last_op_text() při kreslení.
 *                NULL = bez efektu.
 *
 * @post session->last_op_status a session->last_op_msg jsou nastaveny,
 *       last_op_count, last_op_done a last_op_total jsou -1, last_op_seq je
 *       o jedna vyšší.
 */
extern void mzdisk_session_set_last_op ( st_MZDISK_SESSION *session, en_LAST_OP_STATUS status, const char *msgid );


/**
 * @brief Nastaví stav poslední operace i s čísly pro stavový řádek.
 *
 * @param session Session, do které se stav zapisuje; NULL = bez efektu.
 * @param status  Stav operace (en_LAST_OP_STATUS).
 * @param msgid   Název operace jako nepřeložený msgid (zkopíruje se, delší
 *                se ořízne na 127 bajtů); NULL = bez efektu.
 * @param count   Počet nálezů pro LAST_OP_WARN (souborů s chybou); -1 = bez čísla.
 * @param done    Hotové položky operace nad více položkami; -1 = bez čísla.
 * @param total   Všechny položky operace; -1 = bez čísla.
 *
 * @post session->last_op_status, last_op_msg, last_op_count, last_op_done
 *       a last_op_total jsou nastaveny (čísla se ukládají beze změny),
 *       last_op_count_kind je LAST_OP_COUNT_FILES_WITH_ERRORS,
 *       session->last_op_seq je o jedna vyšší.
 */
extern void mzdisk_session_set_last_op_count ( st_MZDISK_SESSION *session, en_LAST_OP_STATUS status,
                                               const char *msgid, int count, int done, int total );


/**
 * @brief Nastaví stav poslední operace "doběhla s nálezy" s počtem nálezů (Check Quick Disku).
 *
 * Stavový řádek pak ukáže jantarově "<op> - N finding(s)" v množném čísle
 * podle počtu (mzdisk_session_last_op_text()); ukládá se msgid a počet,
 * překládá se při kreslení.
 *
 * @param session Session; NULL = bez efektu.
 * @param msgid   Název operace jako nepřeložený msgid (zkopíruje se, delší
 *                se ořízne na 127 bajtů); NULL = bez efektu.
 * @param count   Počet nálezů (záporný se vypíše jako 0).
 *
 * @post last_op_status = LAST_OP_WARN, last_op_count = @p count,
 *       last_op_count_kind = LAST_OP_COUNT_FINDINGS, last_op_done
 *       a last_op_total -1, last_op_seq o jedna vyšší.
 */
extern void mzdisk_session_set_last_op_findings ( st_MZDISK_SESSION *session, const char *msgid, int count );


/**
 * @brief Počet nálezů, se kterými se načetlo médium okna.
 *
 * Nález je vlastnost obrazu, kterou okno čte tolerantně a na kterou má
 * uživatele upozornit. Dnes jediný: hlavička DSK uvádí na konci stopy
 * označené jako neformátované, které v souboru nejsou
 * (st_PANEL_INFO_DATA::unformatted_tracks, bug 2027-01-01-001); podrobnosti
 * ukazuje karta GEOMETRY panelu Info.
 *
 * @param session Session; NULL, bez disku DSK nebo s Quick Diskem vrací 0.
 * @return Počet nálezů (0 = načteno bez výhrad).
 */
extern int mzdisk_session_load_findings ( const st_MZDISK_SESSION *session );


/**
 * @brief Nastaví stav poslední operace po úspěšném načtení média (Open, Reload).
 *
 * Bez nálezů "<op> - OK" (LAST_OP_OK), s nálezy jantarově "<op> - N finding(s)"
 * (mzdisk_session_set_last_op_findings()), aby tolerantně načtený obraz
 * nezapadl.
 *
 * @param session Session s právě načteným médiem; NULL = bez efektu.
 * @param msgid   Název operace jako nepřeložený msgid (N_("Open"), N_("Reload")); NULL = bez efektu.
 *
 * @post last_op_status je LAST_OP_OK nebo LAST_OP_WARN podle
 *       mzdisk_session_load_findings(), last_op_seq o jedna vyšší.
 */
extern void mzdisk_session_set_last_op_loaded ( st_MZDISK_SESSION *session, const char *msgid );


/**
 * @brief Složí přeložený text levé části stavového řádku z poslední operace.
 *
 * Název operace se překládá `_(last_op_msg)`; všechna místa GUI ukládají
 * msgid (N_() u zdroje, D6), jména FS ("FSMZ", "CP/M", "MRS") a "Raw I/O"
 * jsou vlastní jména bez značky a gettextem projdou beze změny; prázdný
 * název se nepřekládá (gettext("") by vrátil hlavičku katalogu).
 * - LAST_OP_OK a LAST_OP_FAILED: "<op> - OK" nebo "<op> - FAILED"
 *   (`_("OK")`, `_("FAILED")`); při `last_op_done >= 0 && last_op_total >= 0`
 *   "<op> (done/total) - OK" (resp. FAILED);
 * - LAST_OP_WARN: "<op> - " a podle `last_op_count_kind` `ngettext("%d file
 *   with errors", "%d files with errors", last_op_count)`, nebo `ngettext("%d
 *   finding", "%d findings", last_op_count)`; záporný počet se vypíše jako 0;
 * - LAST_OP_NONE a neznámá hodnota: prázdný řetězec.
 *
 * @param session Session; NULL = prázdný řetězec.
 * @param buf     Výstupní buffer; NULL = bez efektu.
 * @param size    Velikost @p buf v bajtech; 0 = bez efektu.
 *
 * @post Při platném @p buf a `size > 0` je v @p buf ukončený řetězec; co se
 *       nevejde, se ořízne bez přetečení (snprintf; ořez může rozdělit znak UTF-8).
 * @note Volá gettext: jen z UI vlákna jako ostatní texty renderu.
 */
extern void mzdisk_session_last_op_text ( const st_MZDISK_SESSION *session, char *buf, size_t size );


/**
 * @brief Zaznamená zápis na disk panelem, který po zápisu nenačítá panely znovu.
 *
 * Nastaví `is_dirty`, zahodí výsledek Check Extents CP/M
 * (panel_cpm_check_invalidate(), K16), protože zápis mohl změnit
 * kontrolované extenty, a označí Block Map a Info jako zastaralé
 * a s nimi i Boot Sector a Hexdump (`views_stale`, bug 2026-12-11-001,
 * D5); přepočítá je příští mzdisk_session_views_frame() se zobrazeným
 * pohledem (mzdisk_frame_tab_is_view()). Volají ji místa
 * render_active_panel() a rámu okna pro Boot Sector, Hexdump a Raw I/O:
 * panel dostane lokální příznak zápisu místo `&session->is_dirty` a při
 * jeho nastavení se zavolá tato funkce. Zápisy, které končí
 * mzdisk_session_reload_panels() nebo panel_cpm_load(), ji nepotřebují
 * (výsledek Check nuluje znovunačtení, pohledy obnoví reload_panels
 * nebo přepnutí panelu).
 *
 * Session s Quick Diskem navíc znovu naplní model Info QD (volné místo,
 * nálezy) z dokumentu; model Directory QD obnovují úpravy panelu samy.
 *
 * @param session Session s načteným médiem (DSK nebo QD); NULL = nic.
 * @post `session->is_dirty == true`, `session->cpm_data.check.done == false`,
 *       `session->views_stale == true`; výsledek úlohy údržby
 *       (`session->job`) se nemění (M3).
 */
extern void mzdisk_session_note_write ( st_MZDISK_SESSION *session );


/**
 * @brief Snímkový přepočet pohledů po zápisu na disk (bug 2026-12-11-001, dávka D5).
 *
 * Volá ji rám každý snímek pro každou vykreslovanou session s diskem.
 * Je-li @p views_visible false (aktivní panel není pohled, viz
 * mzdisk_frame_tab_is_view()), jen nastaví `views_stale`: zápisy
 * adresářových panelů session nevidí (panel_X_load() svého panelu), takže
 * přepnutí na pohled je spolehlivý společný bod přepočtu. Je-li
 * @p views_visible true, `views_stale` nastavený a session není
 * zaneprázdněná, přepočítá v tomto pořadí panel_map_load() (výběr v mapě
 * zůstane, je-li soubor dál na disku), panel_info_load() nad novou mapou,
 * panel_boot_load() a panel_hexdump_refresh() (Hexdump drží pozici
 * a kurzor; při neuložené editaci se jeho přepočet odloží,
 * `hexdump_data.refresh_pending`) a příznak shodí. Bez `views_stale`
 * dožene odložený přepočet Hexdumpu (refresh_pending), jakmile editace
 * nemá změny (Revert, Write, konec editace). Během úlohy session se disk
 * nečte a příznak čeká.
 *
 * @param s             Session; NULL, bez disku nebo zavřená = false bez změny.
 * @param views_visible true = aktivní panel session je pohled (Info, Block Map,
 *                      Boot Sector, Hexdump; mzdisk_frame_tab_is_view()).
 * @return true = v tomto volání proběhl přepočet pohledů (views_stale); jinak
 *         false (i když se jen dohnal odložený přepočet Hexdumpu).
 * @pre UI vlákno.
 * @post Při true: `s->views_stale == false`, map_data, info_data a boot_data
 *       odpovídají disku; hexdump_data také, pokud nebyla neuložená editace.
 * @post Při views_visible == false (session s diskem): `s->views_stale == true`.
 * @note Vedlejší efekt přepočtu: čtení sektorů disku (cache disku);
 *       panel_boot_load() zachová stav ovládání Boot Sectoru (`boot_data.ui`),
 *       otevřený modál a jeho rozepsaný vstup přepočet nezavře (D5 úkol 5).
 */
extern bool mzdisk_session_views_frame ( st_MZDISK_SESSION *s, bool views_visible );


/**
 * @brief "Show in Directory" z Block Map: vybere soubor z výběru mapy v adresáři a přepne na Directory.
 *
 * Klíč vybraného souboru mapy (`map_data.selection`) předá podle typu FS
 * funkci panel_fsmz_reveal() (slot adresáře), panel_cpm_reveal() (user
 * a jméno "NAME.EXT") nebo panel_mrs_reveal() (file_id). Adresářový panel
 * se znovu nenačítá: nenajde-li reveal soubor (data adresáře jsou starší
 * než mapa, např. po zápisu z Hexdumpu), zapíše do stavového řádku
 * LAST_OP_FAILED s hláškou "File not found in the directory listing"
 * (uloženou jako msgid N_(), překládá ji mzdisk_session_last_op_text() při
 * kreslení) a stejně přepne na Directory. Výsledek Check CP/M,
 * rozpracovaný hromadný Get, dialogy, filtr ani výběr adresáře pak
 * zůstanou beze změny.
 *
 * @param s Session s načteným diskem; NULL = false.
 * @return true = soubor nalezen a vybraný v adresáři; false = bez výběru
 *         v mapě, FS bez adresáře, nebo soubor v datech adresáře chybí.
 * @pre UI vlákno; session není zaneprázdněná (mapa se během úlohy nekreslí).
 * @post Při true: `active_tab == MZDISK_TAB_FS_DIR`, filtr adresáře zrušený
 *       (u CP/M `filter_user` = user souboru), vybraný jen soubor z mapy,
 *       `dir.scroll_to_selected` nastavený. Při nenalezeném souboru:
 *       `active_tab == MZDISK_TAB_FS_DIR`, `last_op_status == LAST_OP_FAILED`.
 *       Bez výběru v mapě nebo bez FS s adresářem se nic nemění.
 * @note Vedlejší efekty: filtr a výběr adresářového panelu, `active_tab`,
 *       `last_op_status` a `last_op_msg`.
 */
extern bool mzdisk_session_show_in_dir ( st_MZDISK_SESSION *s );


/**
 * @brief Ohlásí akci, která by ztratila neuloženou editaci Hexdumpu (DSK i Quick Disk).
 *
 * U DSK panel_hexdump_request_replace() (dotaz #41 Write / Discard), u Quick
 * Disku panel_qd_hex_request() (Save copy / Discard). Zavření a ukončení už
 * čekající akci nepřepíšou.
 *
 * @param s    Session; NULL nebo bez média = false.
 * @param kind HEXDUMP_PENDING_OPEN, _RELOAD, _CLOSE nebo _EXIT; jiná hodnota = false.
 * @return true = akci teď neprovádět: session přešla na Hexdump, rozhodne dotaz panelu
 *         a rám akci zopakuje po uvolnění; false = akce smí pokračovat.
 * @post Při OPEN a true volající uloží cestu do `pending_hex_open_path`.
 *       Editace Quick Disku beze změn se při false ukončí.
 */
extern bool mzdisk_session_hex_request ( st_MZDISK_SESSION *s, en_HEXDUMP_PENDING kind );


/**
 * @brief Zda na dotaz neuložené editace Hexdumpu čeká Open (platnost `pending_hex_open_path`).
 * @param s Session; NULL = false.
 * @return true = čeká.
 */
extern bool mzdisk_session_hex_open_waits ( const st_MZDISK_SESSION *s );


/**
 * @brief Přepne panel na přání uživatele (Ctrl+číslice, klik v navigaci, menu View).
 *
 * Opuštění Hexdumpu Quick Disku s neuloženou editací kopie čeká na dotaz
 * panelu (RB8 plánu etapy B); po Save copy nebo Discard panel přepne rám.
 * Hexdump disket editaci při přepnutí panelu drží, proto se neptá.
 *
 * @param s   Session; NULL = false.
 * @param tab Cílový panel (en_MZDISK_TAB), dostupný pro médium.
 * @return true = `active_tab == tab`; false = přepnutí čeká, `active_tab` je Hexdump.
 */
extern bool mzdisk_session_request_tab ( st_MZDISK_SESSION *s, int tab );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_DISK_SESSION_H */
