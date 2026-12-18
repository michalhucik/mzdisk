/**
 * @file panel_fsmz.h
 * @brief FSMZ filesystem panel - adresářový listing, souborové operace a Maintenance tab.
 *
 * Zobrazuje obsah FSMZ adresáře (MZ-BASIC disk) - názvy souborů,
 * typy, velikosti, adresy a alokační bloky. Poskytuje operace
 * Get (export do MZF) a Put (import z MZF).
 *
 * Maintenance tab: Repair (přepočet DINFO), Defrag (defragmentace),
 * Format File Area (vyčistí adresář a bitmapu, zachová bootstrap).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_FSMZ_H
#define MZDISK_PANEL_FSMZ_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "config.h"
#include "media.h"
#include "panels/panel_dir.h"
#include "panels/panel_bulk_get.h"
#include "bg_job.h"


/** @brief Maximální počet souborů v FSMZ adresáři. */
#define PANEL_FSMZ_MAX_FILES 128


/**
 * @brief Jedna položka FSMZ adresáře (pro zobrazení v GUI).
 *
 * Obsahuje jak zobrazitelné (ASCII) jméno, tak originální Sharp MZ
 * jméno potřebné pro souborové operace (get/put/delete).
 */
typedef struct st_PANEL_FSMZ_FILE {
    uint8_t index;              /**< Pozice v adresáři (0-based). */
    uint8_t ftype;              /**< Souborový typ (01=OBJ, 02=BTX, 03=BSD, 05=BRD). */
    char name[20];              /**< Název souboru (ASCII, konvertovaný z Sharp MZ). */
    uint8_t mz_fname[FSMZ_FNAME_LENGTH]; /**< Originální jméno v Sharp MZ ASCII. */
    uint16_t size;              /**< Velikost v bajtech. */
    uint16_t start_addr;        /**< Startovací adresa (Z80). */
    uint16_t exec_addr;         /**< Spouštěcí adresa (Z80). */
    uint16_t block;             /**< Počáteční alokační blok. */
    bool locked;                /**< Příznak uzamčení. */
} st_PANEL_FSMZ_FILE;


/**
 * @brief Stav dialogů FSMZ panelu (Delete, Rename, Attributes, potvrzení údržby, výsledek údržby)
 *        a rozpracovaná pole hlavičky v detailu.
 *
 * Součást `st_PANEL_FSMZ_DATA`, takže každá session (okno) má vlastní dialogy
 * a modál se kreslí v okně, jehož panel ho vyvolal. Příznaky `pending_*`
 * a `attr_open` řídí otevření příslušného modálu (true = otevřený). Načtení
 * disku (`panel_fsmz_load`) stav zachová, jen zneplatní `hdr` (indexy souborů
 * se mohly posunout); `panel_fsmz_dlg_release` ho vynuluje.
 *
 * Invarianty: `rename_index` je -1 nebo index do `files[]` platný v době
 * otevření dialogu; `attr_locked` je
 * PANEL_DIR_TRI_KEEP, _SET nebo _CLEAR; `hdr.file_idx` je -1 nebo index do
 * `files[]` posledního načtení (pole 0 Type, 1 Start, 2 Exec).
 */
typedef struct st_PANEL_FSMZ_DLG {
    bool pending_delete;        /**< Modál Delete je otevřený. */
    bool pending_rename;        /**< Modál Rename je otevřený. */
    int rename_index;           /**< Index přejmenovávaného souboru v `files[]`; -1 = žádný. */
    char rename_buf[20];        /**< Buffer nového jména v modálu Rename. */
    bool pending_repair;        /**< Čeká potvrzení Repair DINFO. */
    bool pending_defrag;        /**< Čeká potvrzení Defragmentace. */
    bool pending_format;        /**< Čeká potvrzení Format File Area. */
    bool attr_open;             /**< Modál Attributes je otevřený. */
    int attr_locked;            /**< Volba Locked v modálu Attributes (PANEL_DIR_TRI_*). */
    st_PANEL_DIR_HDR_EDIT hdr;  /**< Rozpracovaná pole Type, Start, Exec v detailu jednoho souboru. */
} st_PANEL_FSMZ_DLG;


/**
 * @brief Datový model FSMZ directory panelu.
 *
 * Invarianty: `selected[i]` je true jen pro `i < file_count` a jen pro řádky
 * zobrazené filtrem (viz panel_dir.h); `dir.row_count` odpovídá `file_count`
 * po posledním panel_fsmz_dir_update().
 */
typedef struct st_PANEL_FSMZ_DATA {
    bool is_loaded;                             /**< Data jsou naplněna. */
    int file_count;                             /**< Počet nalezených souborů. */
    st_PANEL_FSMZ_FILE files[PANEL_FSMZ_MAX_FILES]; /**< Pole souborů. */
    bool selected[PANEL_FSMZ_MAX_FILES];        /**< Multiselect: true = soubor je vybraný (jen zobrazené řádky). */
    st_PANEL_DIR_STATE dir;                     /**< Filtr, viditelnost řádků a kotva výběru. */
    st_PANEL_FSMZ_DLG dlg;                      /**< Stav dialogů tohoto panelu. */
    bool has_error;                             /**< Příznak pro zobrazení chybového popupu. */
    char error_msg[PANEL_BULK_GET_ERR_MAX];     /**< Text chybové hlášky (i souhrn hromadného Get). */
    st_PANEL_BULK_GET bulk_get;                 /**< Rozpracovaný hromadný Get MZF; načtení a zavření dialogů ho ukončí. */
} st_PANEL_FSMZ_DATA;


/**
 * @brief Naplní datový model FSMZ adresáře z otevřeného disku.
 *
 * Zachová `dir.filter`, `dir.detail_narrow_on` a `dlg` (v něm jen zneplatní
 * rozpracovaná pole hlavičky, `dlg.hdr.file_idx = -1`); výběr, viditelnost
 * řádků a kotvu vynuluje.
 *
 * @param data Výstupní datový model.
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @post `is_loaded == true`, `selected[]` nulové, `dir.anchor == -1`;
 *       viditelnost řádků se přepočítá až v panel_fsmz_dir_update().
 */
extern void panel_fsmz_load ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc );


/**
 * @brief Exportuje soubor z FSMZ disku jako MZF soubor.
 *
 * Přečte data podle rozložení souboru (fsmz_read_file_by_position(): datový
 * soubor BASICu 03h po řetězu bez odkazů, 04h jako záznamy 1 až fsize po
 * 32 B, ostatní souvisle), vytvoří MZF hlavičku s délkou přečtených dat
 * a uloží kompletní MZF soubor (128B hlavička + tělo) na lokální disk.
 *
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @param file Položka adresáře k exportu (pozice v adresáři = index + 1).
 * @param mzf_path Cesta k výstupnímu MZF souboru.
 * @return MZDSK_RES_OK při úspěchu; MZDSK_RES_BUFFER_SMALL, když se data
 *         souboru 04h nevejdou do MZF (víc než 65535 B); jinak chybový kód.
 *
 * @pre disc je platně otevřený, file odpovídá existující položce.
 */
extern en_MZDSK_RES panel_fsmz_get_file ( st_MZDSK_DISC *disc, const st_PANEL_FSMZ_FILE *file, const char *mzf_path );


/**
 * @brief Importuje MZF soubor na FSMZ disk.
 *
 * Načte MZF soubor z lokálního disku, přečte hlavičku a tělo
 * a zapíše soubor do FSMZ filesystému přes fsmz_write_file(): typ 03h jako
 * řetěz bloků s odkazy, typ 04h jako index s úseky (tělo jsou záznamy po
 * 32 B, jinak MZDSK_RES_INVALID_PARAM), ostatní souvisle.
 *
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @param mzf_path Cesta ke vstupnímu MZF souboru.
 * @return MZDSK_RES_OK při úspěchu,
 *         MZDSK_RES_FILE_EXIST pokud soubor již existuje,
 *         MZDSK_RES_DISC_FULL / MZDSK_RES_NO_SPACE při nedostatku místa,
 *         jinak chybový kód.
 *
 * @pre disc je platně otevřený FSMZ disk.
 */
extern en_MZDSK_RES panel_fsmz_put_file ( st_MZDSK_DISC *disc, const char *mzf_path );


/**
 * @brief Smaže soubor z FSMZ disku.
 *
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @param file Položka adresáře ke smazání.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_fsmz_delete_file ( st_MZDSK_DISC *disc, const st_PANEL_FSMZ_FILE *file );


/**
 * @brief Přejmenuje soubor na FSMZ disku.
 *
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @param file Položka adresáře k přejmenování.
 * @param new_ascii_name Nové jméno v ASCII.
 * @return MZDSK_RES_OK při úspěchu,
 *         MZDSK_RES_FILE_EXISTS pokud nové jméno již existuje,
 *         jinak chybový kód.
 */
extern en_MZDSK_RES panel_fsmz_rename_file ( st_MZDSK_DISC *disc, const st_PANEL_FSMZ_FILE *file, const char *new_ascii_name );


/**
 * @brief Nastaví příznak uzamčení souboru na FSMZ disku.
 *
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @param file Položka adresáře.
 * @param locked true = zamknout, false = odemknout.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_fsmz_lock_file ( st_MZDSK_DISC *disc, const st_PANEL_FSMZ_FILE *file, bool locked );


/**
 * @brief Aktualizuje STRT, EXEC a ftype directory položky souboru.
 *
 * Wrapper nad fsmz_set_addr - provádí jen metadata update, data souboru
 * zůstávají beze změny. Ctí lock flag (force=0).
 *
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @param file Položka určující cílový soubor (použije mz_fname).
 * @param fstrt Nová start address (0x0000-0xFFFF).
 * @param fexec Nová exec address (0x0000-0xFFFF).
 * @param ftype Nový typ souboru (0x01-0xFF; 0x00 není povolené).
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_FILE_LOCKED pokud je
 *         soubor uzamčen, jinak chybový kód.
 */
extern en_MZDSK_RES panel_fsmz_set_addr ( st_MZDSK_DISC *disc,
                                           const st_PANEL_FSMZ_FILE *file,
                                           uint16_t fstrt, uint16_t fexec,
                                           uint8_t ftype );


/**
 * @brief Vrátí textový popis souborového typu FSMZ.
 *
 * Zkratky odpovídají tabulce typů v ROM MZ-800 a volbě --ftype nástroje
 * mzdsk-cpm.
 *
 * @param ftype Kód typu (0x01=OBJ, 0x02=BTX, 0x03=BSD, 0x04=BRD, 0x05=RB).
 * @return Statický řetězec se zkratkou typu; pro neznámý kód "???".
 *         Nikdy nevrací NULL, volající řetězec neuvolňuje.
 */
extern const char* panel_fsmz_type_str ( uint8_t ftype );


/**
 * @brief Počet volných položek adresáře FSMZ (souhrnný řádek panelu).
 *
 * @param data Datový model po panel_fsmz_load().
 * @return FSMZ_MAX_DIR_ITEMS - `file_count`, nejméně 0.
 */
extern int panel_fsmz_free_entries ( const st_PANEL_FSMZ_DATA *data );


/**
 * @brief Je kód platným typem souboru FSMZ pro zápis do hlavičky?
 *
 * Typ 0x00 označuje smazanou položku, proto ho knihovna (fsmz_set_addr přes
 * panel_fsmz_set_addr()) odmítá; hodnoty nad 0xFF se do bajtu nevejdou.
 *
 * @param ftype Kód typu.
 * @return true pro 0x01 až 0xFF.
 */
extern bool panel_fsmz_type_valid ( unsigned int ftype );


/**
 * @brief Zapíše jedno pole hlavičky souboru z detailu (Type, Start nebo Exec).
 *
 * Ostatní dvě pole zapíše s hodnotami souboru beze změny (přes
 * panel_fsmz_set_addr(), tedy s ohledem na zámek). Po úspěchu adresář
 * znovu načte (panel_fsmz_load()); když se počet souborů nezměnil, obnoví
 * stav adresáře (filtr, viditelnost, kotvu) a vybere jen soubor
 * `file_idx` (pozice souboru v adresáři se zápisem nemění).
 *
 * @param data Datový model po panel_fsmz_load() a panel_fsmz_dir_update().
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @param file_idx Index souboru v `files[]`.
 * @param field Pole: 0 Type, 1 Start, 2 Exec.
 * @param value Nová hodnota pole.
 * @return MZDSK_RES_OK při úspěchu; MZDSK_RES_INVALID_PARAM při neplatném
 *         `file_idx`, `field`, Type mimo panel_fsmz_type_valid() nebo
 *         adrese nad 0xFFFF (bez zápisu a bez nového načtení);
 *         MZDSK_RES_FILE_LOCKED u zamčeného souboru; jinak chyba knihovny.
 * @post Při chybě se `data` nemění.
 */
extern en_MZDSK_RES panel_fsmz_commit_header ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, int file_idx,
                                               int field, unsigned int value );


/**
 * @brief Nastaví nebo zruší zámek u vybraných zobrazených souborů (modál Attributes).
 *
 * PANEL_DIR_TRI_KEEP nic nezapíše. U SET/CLEAR přeskočí soubory, které
 * už v cílovém stavu jsou, ostatní zapíše přes panel_fsmz_lock_file().
 * Když něco zapsala, adresář znovu načte a obnoví stav adresáře i výběr
 * (indexy souborů se změnou zámku nemění).
 *
 * Selhání jednoho souboru nezastaví ostatní. Každý soubor, u kterého zápis
 * selhal, dostane v @p err vlastní řádek "JMÉNO: <důvod>" (jméno z `files[].name`
 * před novým načtením, důvod z mzdisk_dlg_res_reason() přeložený přes `_()`);
 * řádky odděluje '\n' (za posledním nic). Tvar odpovídá chybě Attributes CP/M
 * (bez části "(user N)", FSMZ usery nemá).
 *
 * @param data Datový model (precondition: `selected` je podmnožinou zobrazených).
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @param tri PANEL_DIR_TRI_KEEP, PANEL_DIR_TRI_SET nebo PANEL_DIR_TRI_CLEAR.
 * @param first_err Výstup: první chyba zápisu, nebo MZDSK_RES_OK; může být NULL.
 * @param err      Buffer na řádky chyb; NULL = bez textu chyb.
 * @param err_size Velikost @p err v bajtech; <= 0 = bez textu chyb.
 * @return Počet úspěšně zapsaných souborů (pro příznak neuložených změn).
 * @post Při platném @p err a `err_size > 0` je v @p err ukončený řetězec
 *       (prázdný = žádná chyba); co se nevejde, se zkrátí po celých znacích
 *       UTF-8 (mzdisk_dlg_append_file_error(), mzdisk_dlg_append_line()).
 */
extern int panel_fsmz_lock_selected ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, int tri, en_MZDSK_RES *first_err,
                                      char *err, int err_size );


/**
 * @brief Vykreslí FSMZ directory panel (ImGui rendering) podle sdíleného vzoru adresáře.
 *
 * Lišta Get MZF / Put MZF | Delete / Rename | Attributes..., vpravo
 * kódování jmen, filtr a přepínač detailu; tabulka souborů, souhrnný řádek
 * a sloupec detailu (pole hlavičky a zámek se zapíší hned). Zápis, který
 * něco změnil, nastaví *is_dirty = true.
 *
 * @param data Datový model.
 * @param disc Otevřený disk.
 * @param is_dirty Ukazatel na dirty flag session.
 * @param cfg Konfigurace aplikace (adresáře Get/Put, kódování jmen, detail).
 * @param owner_session_id Id session (klíče souborových dialogů, drag&drop); 0 = bez drag&drop.
 * @param busy true = session vykonává úlohu (defragmentace): pruh pod lištou,
 *        akce, detail, drag&drop a dvojklik zakázané; filtr a výběr fungují.
 * @param check Kontrola cíle Get proti otevřeným oknům (RB7); NULL = bez kontroly.
 */
extern void panel_fsmz_render ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                uint64_t owner_session_id, bool busy, mzdisk_target_check_cb check );


/**
 * @brief Argumenty funkce úlohy panel_fsmz_defrag_job() (kopíruje je mzdisk_bg_job_start()).
 *
 * Invariant: sizeof <= MZDISK_BG_JOB_ARGS_MAX (hlídá _Static_assert v disk_session.c).
 */
typedef struct st_PANEL_FSMZ_DEFRAG_ARGS {
    uint8_t dir_items; /**< Počet položek adresáře FSMZ (FSMZ_MAX_DIR_ITEMS; nejvýš FSMZ_IPLDISK_MAX_DIR_ITEMS). */
} st_PANEL_FSMZ_DEFRAG_ARGS;


/**
 * @brief Funkce úlohy session: defragmentace FSMZ (mzdisk_bg_job_fn_t).
 *
 * Zkopíruje argumenty (zarovnání bufferu úlohy není zaručené) a zavolá
 * fsmz_tool_defrag() se zadaným log callbackem.
 *
 * @param disc     Otevřený FSMZ disk (paměťový handler). NULL = chyba.
 * @param args     st_PANEL_FSMZ_DEFRAG_ARGS. NULL = chyba.
 * @param log      Log callback knihovny (zprávy průběhu); může být NULL.
 * @param log_data Data log callbacku.
 * @return Výsledek fsmz_tool_defrag(), nebo MZDSK_RES_INVALID_PARAM pro NULL vstup.
 *
 * @pre Volá ji pracovní vlákno úlohy (nebo UI vlákno při synchronním běhu);
 *      UI vlákno mezitím na disk nesahá (session je zaneprázdněná).
 * @post Při chybě může být obraz disku částečně změněný.
 * @par Vedlejší efekty: přepisuje souborovou oblast, adresář a DINFO disku.
 */
extern en_MZDSK_RES panel_fsmz_defrag_job ( st_MZDSK_DISC *disc, const void *args,
                                            mzdisk_bg_log_fn_t log, void *log_data );


/**
 * @brief Vykreslí FSMZ Maintenance tab (ImGui rendering).
 *
 * Poskytuje operace údržby FSMZ disku:
 * - Repair: přepočet DINFO bitmapy z adresáře a bootstrapu
 * - Defrag: po potvrzení vrátí true; defragmentaci spustí volající jako
 *   úlohu session (mzdisk_session_start_defrag()). Průběh a výsledek
 *   karta čte z @p job (log a řádek výsledku).
 * - Format (File Area): vyčistí adresář a bitmapu, zachová bootstrap
 *
 * Operace jsou karty pod sebou (panel_maint_imgui.h, koncept d3-maint-v2).
 * Každá operace má potvrzovací dialog s popisem důsledků.
 * Repair a Format po potvrzení proběhnou hned a výsledek zapíší do @p job
 * (mzdisk_bg_job_set_result(); stavový řádek ho převezme přes
 * mzdisk_session_poll_job()); při úspěchu nastaví *is_dirty a panel
 * znovu načte. Výsledek ukazuje jen karta operace `job->op` (modál
 * výsledku není, K06). Během úlohy
 * (@p busy) jsou tlačítka všech karet zakázaná, karta defragmentace ukazuje
 * průběh a log.
 *
 * @param data Datový model (pro reload po operacích).
 * @param disc Otevřený disk. Nesmí být NULL.
 * @param is_dirty Dirty flag (nastavuje se při modifikaci disku).
 * @param job Úloha session: čte se stav a log, Repair a Format do ní zapíší výsledek. Nesmí být NULL.
 * @param busy true = úloha session běží.
 * @return true = uživatel potvrdil defragmentaci (volající ji má spustit).
 * @pre UI vlákno.
 */
extern bool panel_fsmz_maintenance_render ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, bool *is_dirty,
                                            st_MZDISK_BG_JOB *job, bool busy );


/**
 * @brief Vynuluje stav dialogů FSMZ panelu (`data->dlg`).
 *
 * Volá se, když session ztrácí nebo mění disk (zavření, načtení jiného
 * disku, nové načtení panelů), aby se zastaralé potvrzení neotevřelo nad
 * jiným diskem ve stejném slotu session. Ostatní panely (jiná okna) se
 * nedotknou. Úlohu session (defragmentaci) nevolá: session ji během běhu
 * k uvolnění nepustí. `dir.filter` zůstane.
 *
 * @param data Datový model panelu session; NULL = nic.
 * @pre UI vlákno.
 * @post Žádný dialog tohoto panelu nečeká, `dlg.rename_index == -1`,
 *       `dlg.hdr.file_idx == -1`, `dlg.attr_locked == PANEL_DIR_TRI_KEEP`.
 */
extern void panel_fsmz_dlg_release ( st_PANEL_FSMZ_DATA *data );


/**
 * @brief Převede jméno souboru na UTF-8 podle režimu kódování (pro filtr a jména v dialozích).
 *
 * Režimy `*_EU_*` (UTF8, ASCII, CG1, CG2) používají sadu SHARPMZ_CHARSET_EU,
 * režimy `*_JP_*` sadu SHARPMZ_CHARSET_JP, tedy i v CG a ASCII režimu
 * (CG režim jen mění vykreslení, ne text, ve kterém se hledá).
 *
 * @param f Položka adresáře (použije se `mz_fname`).
 * @param charset Režim kódování (en_MZDSK_NAME_CHARSET).
 * @param out Výstupní buffer, vždy ukončený nulou (pokud out_size > 0).
 * @param out_size Velikost bufferu; doporučeno alespoň 80.
 */
extern void panel_fsmz_name_utf8 ( const st_PANEL_FSMZ_FILE *f, int charset, char *out, int out_size );


/**
 * @brief Převede surové jméno Sharp MZ ASCII na UTF-8 podle režimu kódování (jako panel_fsmz_name_utf8()).
 *
 * Pro jména bez položky adresáře (klíč souboru Block Map,
 * st_PANEL_MAP_FILE_KEY::name). Jméno končí nulou, terminátorem 0x0D,
 * znakem pod 0x20 nebo po FSMZ_FNAME_LENGTH bajtech.
 *
 * @param mz_name  Surové bajty jména; NULL = prázdný výsledek.
 * @param charset  Režim kódování (en_MZDSK_NAME_CHARSET).
 * @param out      Výstupní buffer, vždy ukončený nulou (pokud out_size > 0).
 * @param out_size Velikost bufferu; doporučeno alespoň 80.
 */
extern void panel_fsmz_mzname_utf8 ( const char *mz_name, int charset, char *out, int out_size );


/**
 * @brief Přepočítá viditelnost řádků podle filtru jména (`dir.filter`) a odvybere skryté.
 *
 * Volá se každý snímek před vykreslením tabulky. Jméno se porovnává
 * v UTF-8 podle `charset` (viz panel_fsmz_name_utf8()).
 *
 * @param data Datový model.
 * @param charset Režim kódování jmen (en_MZDSK_NAME_CHARSET).
 * @post Vybrané řádky jsou podmnožinou zobrazených.
 */
extern void panel_fsmz_dir_update ( st_PANEL_FSMZ_DATA *data, int charset );


/**
 * @brief Ukáže a vybere soubor podle slotu adresáře ("Show in Directory" z Block Map).
 *
 * Najde soubor s `files[i].index == slot` (slot = dir.position - 2, stejný
 * klíč jako st_PANEL_MAP_FILE_KEY::id u FSMZ). Vymaže filtr jména,
 * přepočítá viditelnost (prázdný filtr ukáže všechny řádky v každém
 * kódování), vybere jen tento soubor (panel_dir_select_only(), kotva na
 * něm) a nastaví `dir.scroll_to_selected`, aby tabulka v příštím snímku
 * posunula řádek do pohledu.
 *
 * @param data Datový model po panel_fsmz_load(); NULL = false.
 * @param slot Slot souboru v adresáři (0-based).
 * @return true = soubor nalezen a vybraný; false = slot v datech panelu
 *         není (záporný, smazaný, nebo data starší než disk); pak se
 *         filtr, výběr ani příznak posunu nemění.
 * @post Při true: `dir.filter` je prázdný, vybraný je právě nalezený
 *       zobrazený řádek, invariant "vybrané jsou zobrazené" drží.
 */
extern bool panel_fsmz_reveal ( st_PANEL_FSMZ_DATA *data, int slot );


/**
 * @brief Vykreslí buňku jména souboru FSMZ z mapy bloků v kódování adresáře (ImGui, panel_fsmz_imgui.cpp).
 *
 * Stejné zobrazení jako sloupec Name adresáře FSMZ: text podle režimu
 * `charset`, v CG režimu glyfy CG-ROM po jednom oříznuté hranou buňky.
 *
 * @param mz_name Surové bajty jména v Sharp MZ ASCII ukončené nulou
 *                (st_PANEL_MAP_FILE_KEY::name u FSMZ); NULL = prázdná buňka.
 * @param charset Režim kódování jmen (en_MZDSK_NAME_CHARSET, konfigurace fsmz_name_charset).
 * @pre Uvnitř buňky otevřené tabulky nástroje (ui_tool_table_*), UI vlákno.
 */
extern void panel_fsmz_name_cell_raw ( const char *mz_name, int charset );


/**
 * @brief Smaže všechny vybrané soubory z disku (od posledního k prvnímu).
 *
 * Nereloaduje adresář: po volání je nutné zavolat panel_fsmz_load().
 * Úspěšně smazané řádky se odvyberou, řádky, které se smazat nepodařilo,
 * zůstanou vybrané.
 * Každý soubor, který se smazat nepodařilo, dostane v @p err vlastní řádek
 * "JMÉNO: <důvod>\n" s důvodem své chyby (mzdisk_dlg_res_reason() přeložený
 * přes `_()`), v pořadí mazání (od posledního souboru k prvnímu).
 *
 * @param data Datový model (precondition: `selected` je podmnožinou zobrazených).
 * @param disc Otevřený disk s FSMZ filesystémem.
 * @param first_err Výstup: první chyba, nebo MZDSK_RES_OK; může být NULL.
 * @param err      Buffer na řádky chyb; NULL = bez textu chyb.
 * @param err_size Velikost @p err v bajtech; <= 0 = bez textu chyb.
 * @return Počet souborů, které se smazat nepodařilo (0 = vše v pořádku).
 * @post Při platném @p err a `err_size > 0` je v @p err ukončený řetězec
 *       (prázdný = žádná chyba); co se nevejde, se zkrátí po celých znacích
 *       UTF-8 (mzdisk_dlg_append_file_error(), mzdisk_dlg_append_line()).
 */
extern int panel_fsmz_delete_selected ( st_PANEL_FSMZ_DATA *data, st_MZDSK_DISC *disc, en_MZDSK_RES *first_err,
                                        char *err, int err_size );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_FSMZ_H */
