/**
 * @file panel_cpm.h
 * @brief CP/M filesystem panel - adresářový listing, souborové operace a Maintenance tab.
 *
 * Directory: obsah CP/M 2.2 adresáře (uživatel, název, přípona, velikost,
 * atributy R/O/SYS/ARC), operace Get/Put, Delete, Rename a hromadné atributy.
 * Mapu bloků s vlastníky souborů (dřívější vnořená záložka Alloc Map) kreslí
 * od dávky D4 sdílená Block Map (panel_map.h), DPB a sloty adresáře Info.
 *
 * Maintenance tab: Check (kontrola konzistence extentů),
 * Defrag (defragmentace souborové oblasti s progress callbackem),
 * Format File Area (vymaže adresář, zachová system tracks).
 *
 * Datový model (st_PANEL_CPM_DATA) obsahuje adresářový listing, kopii DPB,
 * stav filtru, výběru a dialogů.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_CPM_H
#define MZDISK_PANEL_CPM_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "libs/mzdsk_cpm/mzdsk_cpm_mzf.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "config.h"
#include "media.h"
#include "panels/panel_dir.h"
#include "panels/panel_bulk_get.h"
#include "bg_job.h"


/** @brief Maximální počet souborů v CP/M adresáři. */
#define PANEL_CPM_MAX_FILES 256


/**
 * @brief Parametry MZF exportu z CP/M.
 *
 * Obsahuje uživatelsky nastavitelné hodnoty pro MZF hlavičku. Výchozí
 * hodnoty odpovídají konvenci utility SOKODI CMT.COM pro CP/M export
 * (typ 0x22, load/exec 0x0100, zapnuté kódování atributů).
 *
 * @par Invarianty:
 * - ftype ∈ <0, 255>.
 * - exec_addr, strt_addr ∈ <0, 65535>.
 */
typedef struct st_PANEL_CPM_MZF_EXPORT {
    int ftype;                  /**< MZF ftype (0x00-0xFF, výchozí 0x22). */
    int exec_addr;              /**< Exec adresa (0-0xFFFF, výchozí 0x0100). */
    int strt_addr;              /**< Load adresa (0-0xFFFF, výchozí 0x0100). */
    bool encode_attrs;          /**< Kódovat CP/M atributy do fname (výchozí true, platí jen pro ftype 0x22). */
    bool show_opts;             /**< Modál options je otevřený (řídí ho vrstva dialogů, po Export.. nebo Cancel false). */
    bool open_file_dlg;         /**< Po potvrzení options otevřít file dialog. */
} st_PANEL_CPM_MZF_EXPORT;


/**
 * @brief Stav hromadného Get a Get MZF panelu CP/M.
 *
 * `shared_buf` vlastní tato struktura (malloc/free), drží ho jen rozpracovaný
 * Get surových dat.
 */
typedef struct st_PANEL_CPM_BULK_GET {
    st_PANEL_BULK_GET run;      /**< Sdílený postup (panel_bulk_get.h). */
    bool is_mzf;                /**< false = surová data, true = MZF. */
    uint8_t *shared_buf;        /**< Surová data: společný buffer čtení; NULL = každý soubor si alokuje vlastní. */
    uint32_t shared_buf_size;   /**< Velikost shared_buf. */
    st_PANEL_CPM_MZF_EXPORT mzf_opts; /**< MZF: kopie voleb exportu (volby v modelu se mohou mezitím změnit). */
} st_PANEL_CPM_BULK_GET;


/**
 * @brief Stav dialogu "Put file as..." (volba cílového jména, uživatele a znakové sady).
 *
 * Součást `st_PANEL_CPM_DLG`. Dialog je otevřený, dokud je `open == true`;
 * `src_path` je zdrojový soubor na hostiteli.
 */
typedef struct st_PANEL_CPM_PUT_AS {
    bool open;                  /**< Modál je otevřený (řídí ho vrstva dialogů, po OK nebo Cancel false). */
    bool is_mzf;                /**< true = put --mzf, false = raw put. */
    char src_path[1024];        /**< Cesta ke zdrojovému souboru. */
    char target_buf[16];        /**< Editované cílové jméno NAME.EXT. */
    bool auto_truncate;         /**< Povolit zkrácení při > 8.3. */
    en_MZDSK_NAMEVAL last_err;  /**< Výsledek poslední validace jména. */
    char bad_char;              /**< První zakázaný znak pro BAD_CHAR. */
    en_MZF_NAME_ENCODING charset; /**< Varianta Sharp MZ pro derivaci jména z MZF hlavičky. */
    bool refocus_name;          /**< true = v příštím snímku zaostřit pole jména a označit celý text. */
    int target_user;            /**< Cílový CP/M user (0-15); nastavuje se při otevření dialogu. */
} st_PANEL_CPM_PUT_AS;


/**
 * @brief Stav formuláře Attributes... (hromadná změna usera a atributů vybraných souborů).
 *
 * Součást `st_PANEL_CPM_DLG`. Pole `ro`, `sys`, `arc` jsou en_PANEL_DIR_TRI
 * (Keep / Set / Clear); `user` je -1 (Keep) nebo cílový user 0-15.
 * Invariant: při otevření formuláře jsou všechna pole Keep.
 */
typedef struct st_PANEL_CPM_ATTR_FORM {
    bool open;                  /**< Modál je otevřený (řídí ho vrstva dialogů, po Apply nebo Cancel false). */
    int user;                   /**< Cílový user 0-15; -1 = ponechat usera každého souboru. */
    int ro;                     /**< Read-only: en_PANEL_DIR_TRI. */
    int sys;                    /**< System: en_PANEL_DIR_TRI. */
    int arc;                    /**< Archive: en_PANEL_DIR_TRI. */
} st_PANEL_CPM_ATTR_FORM;


/**
 * @brief Stav dialogů CP/M panelu (Delete, Rename, Put file as..., Attributes..., potvrzení a výsledek údržby).
 *
 * Součást `st_PANEL_CPM_DATA`, takže každá session (okno) má vlastní dialogy
 * a modál se kreslí v okně, jehož panel ho vyvolal. Načtení disku
 * (`panel_cpm_load`) stav zachová, `panel_cpm_dlg_release` ho vynuluje.
 *
 * Invarianty: `rename_index` je -1 nebo index do `files[]` platný v době
 * otevření dialogu. Výsledek operací údržby není v dialozích (K06): drží ho
 * úloha session (`st_MZDISK_SESSION::job`, bg_job.h).
 */
typedef struct st_PANEL_CPM_DLG {
    bool pending_delete;        /**< Modál Delete je otevřený. */
    bool pending_rename;        /**< Modál Rename je otevřený. */
    int rename_index;           /**< Index přejmenovávaného souboru v `files[]`; -1 = žádný. */
    char rename_buf[13];        /**< Buffer nového jména NAME.EXT v modálu Rename. */
    st_PANEL_CPM_PUT_AS put_as; /**< Stav dialogu Put file as.... */
    bool pending_defrag;        /**< Čeká potvrzení Defragmentace. */
    bool pending_format;        /**< Čeká potvrzení Format File Area. */
    st_PANEL_CPM_ATTR_FORM attr; /**< Stav formuláře Attributes.... */
} st_PANEL_CPM_DLG;


/**
 * @brief Výsledek poslední kontroly extentů (Maintenance > Check).
 *
 * Patří k načtenému obsahu disku, takže ho každý zápis na disk zahodí (K16):
 * zápisy, které končí znovunačtením přes `panel_cpm_load` (cpm_reload
 * adresáře po Put, Delete, Rename a atributech; mzdisk_session_reload_panels()
 * po DnD, defragmentaci a úpravách v Geometry; úspěšný Format), ho nulují tím
 * načtením; ostatní ho zahodí panel_cpm_check_invalidate() (Boot Sector,
 * Hexdump a Raw I/O přes mzdisk_session_note_write(), každý pokus o Format
 * včetně neúspěšného). Výsledek operací údržby (Repair, Defrag, Format) sem
 * nepatří, drží ho úloha session (`st_MZDISK_SESSION::job`).
 * Invarianty: `log` je vždy ukončený nulou a `log_len < sizeof ( log )`;
 * `report_pending` implikuje `done`.
 */
typedef struct st_PANEL_CPM_CHECK {
    bool done;                  /**< Výsledek kontroly je k dispozici. */
    bool report_pending;        /**< Výsledek ještě nešel do stavového řádku (panel_cpm_check_take_report()); jen s `done`. */
    int errors;                 /**< Počet souborů s chybou. */
    int log_len;                /**< Délka textu v `log`. */
    char log[4096];             /**< Log kontroly (anglicky, řádek na chybný soubor a souhrn). */
} st_PANEL_CPM_CHECK;


/**
 * @brief Datový model CP/M directory panelu.
 *
 * Obsahuje adresářový listing, kopii DPB, stav filtru, výběru a dialogů.
 *
 * @par Invarianty:
 * - `selected[i]` je true jen pro `i < file_count` a jen pro řádky zobrazené
 *   filtry (`dir.filter`, `filter_user`; viz panel_dir.h)
 */
typedef struct st_PANEL_CPM_DATA {
    bool is_loaded;                                         /**< Data jsou naplněna. */
    int file_count;                                         /**< Počet souborů. */
    st_MZDSK_CPM_FILE_INFO_EX files[PANEL_CPM_MAX_FILES];  /**< Pole souborů. */
    bool selected[PANEL_CPM_MAX_FILES];                     /**< Multiselect (jen zobrazené řádky). */
    st_PANEL_DIR_STATE dir;                                 /**< Filtr jména, viditelnost řádků a kotva výběru. */
    st_PANEL_CPM_DLG dlg;                                   /**< Stav dialogů tohoto panelu. */
    st_PANEL_CPM_CHECK check;                               /**< Výsledek kontroly extentů; každý zápis na disk ho zahodí (panel_cpm_load() nebo panel_cpm_check_invalidate(), K16). */
    char preset_name[32];                                   /**< Název CP/M presetu. */
    st_MZDSK_CPM_DPB dpb;                                  /**< Kopie DPB pro souborové operace. */
    en_MZDSK_CPM_FORMAT cpm_format;                         /**< CP/M preset formát (pro reload). */
    bool has_error;                                         /**< Příznak chybového popupu. */
    char error_msg[2048];                                   /**< Text chybové hlášky (větší buffer pro bulk
                                                                 Get/Put/Era, kde se kolektují hlášky per-soubor). */
    st_PANEL_CPM_MZF_EXPORT mzf_export;                     /**< Parametry MZF exportu. */
    st_PANEL_CPM_BULK_GET bulk_get;                         /**< Stav resumovatelného bulk Get/Get MZF exportu (ASK mód). */
    int filter_user;                                        /**< Aktivní filtr user oblasti: -1 = all, 0-15 = jen daný user. */
} st_PANEL_CPM_DATA;


/**
 * @brief Naplní datový model CP/M adresáře z otevřeného disku.
 *
 * Načte rozšířený directory listing (soubory s atributy a extenty)
 * a sanitizuje jména cpm_names_sanitize() (znaky mimo 0x20-0x7E nahradí
 * mezerou, shodně s klíčem souboru Block Map).
 *
 * Zachová `dir.filter`, `dir.detail_narrow_on` (dočasný detail úzkého
 * okna končí jen rozšířením okna), `filter_user` a `dlg`; výběr, viditelnost řádků,
 * kotvu a výsledek kontroly (`check`) vynuluje. Rozpracovaný hromadný Get
 * ukončí: sdílený buffer `bulk_get.shared_buf` uvolní (`free`) před
 * vynulováním modelu, takže neunikne.
 *
 * @param data Výstupní datový model. Nesmí být NULL.
 * @param disc Otevřený disk. Nesmí být NULL.
 * @param detect Výsledek auto-detekce (obsahuje DPB a formát). Nesmí být NULL.
 *
 * @pre disc != NULL && disc->handler != NULL
 * @pre `data` je vynulovaný nebo dřív načtený (`bulk_get.shared_buf` je NULL nebo z malloc).
 * @post data->is_loaded == true při úspěchu
 *
 * @par Vedlejší efekty:
 * - Čte sektory z disku (directory bloky).
 * - Zachovává has_error/error_msg přes reload (pro error popup).
 */
extern void panel_cpm_load ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect );


/**
 * @brief Exportuje soubor z CP/M disku jako raw binárku.
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param file Položka adresáře k exportu.
 * @param output_path Cesta k výstupnímu souboru.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_cpm_get_file ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                          const st_MZDSK_CPM_FILE_INFO_EX *file, const char *output_path );


/**
 * @brief Vrátí požadovanou velikost bufferu pro export souboru CP/M.
 *
 * @param dpb Disk Parameter Block. Nesmí být NULL.
 * @return Minimální velikost bufferu v bajtech (dsm+1) * block_size, nebo 0 při dpb == NULL.
 */
extern uint32_t panel_cpm_get_file_buffer_size ( const st_MZDSK_CPM_DPB *dpb );


/**
 * @brief Exportuje soubor z CP/M disku jako raw binárku s preallokovaným bufferem.
 *
 * Varianta `panel_cpm_get_file` pro bulk export - volající alokuje
 * buffer jednou (`panel_cpm_get_file_buffer_size`) a reusuje ho
 * napříč iteracemi. Předejde opakované malloc/free ~1.1 MB bufferu
 * per soubor (audit M-36).
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param file Položka adresáře k exportu.
 * @param output_path Cesta k výstupnímu souboru.
 * @param buffer Preallokovaný buffer o minimální velikosti panel_cpm_get_file_buffer_size(dpb).
 * @param buf_size Skutečná velikost bufferu.
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_UNKNOWN_ERROR při NULL argumentech
 *         nebo buf_size < požadovaná velikost, jinak chybový kód.
 */
extern en_MZDSK_RES panel_cpm_get_file_with_buffer ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                                      const st_MZDSK_CPM_FILE_INFO_EX *file,
                                                      const char *output_path,
                                                      uint8_t *buffer, uint32_t buf_size );


/**
 * @brief Exportuje soubor z CP/M disku jako MZF s výchozími hodnotami.
 *
 * Přečte soubor, zakóduje do MZF rámce s výchozími parametry
 * (ftype=0x22, load/exec=0x0100, kódování atributů) a uloží
 * jako .mzf soubor.
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param file Položka adresáře k exportu.
 * @param output_path Cesta k výstupnímu MZF souboru.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_cpm_get_file_mzf ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                               const st_MZDSK_CPM_FILE_INFO_EX *file, const char *output_path );


/**
 * @brief Exportuje soubor z CP/M disku jako MZF s rozšířenými volbami.
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param file Položka adresáře k exportu.
 * @param output_path Cesta k výstupnímu MZF souboru.
 * @param opts Parametry exportu (ftype, exec_addr, strt_addr, encode_attrs).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_cpm_get_file_mzf_ex ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                                  const st_MZDSK_CPM_FILE_INFO_EX *file,
                                                  const char *output_path,
                                                  const st_PANEL_CPM_MZF_EXPORT *opts );


/**
 * @brief Inicializuje MZF export parametry na výchozí hodnoty.
 *
 * @param opts Struktura k inicializaci.
 * @post ftype=0x22, exec_addr=0x0100, strt_addr=0x0100, encode_attrs=true.
 */
extern void panel_cpm_mzf_export_init ( st_PANEL_CPM_MZF_EXPORT *opts );


/**
 * @brief Importuje soubor na CP/M disk (raw binárka).
 *
 * Délka souboru není omezená tělem MZF: soubor delší než kapacita disku
 * ((dsm + 1) * block_size) vrátí MZDSK_RES_DISK_FULL bez zápisu, stejně jako
 * `mzdsk-cpm put`; volné místo hlídá knihovna.
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param input_path Cesta ke vstupnímu souboru.
 * @param cpm_name Jméno CP/M souboru (max 8 znaků).
 * @param cpm_ext Přípona CP/M souboru (max 3 znaky).
 * @param user Číslo uživatele (0-15).
 * @return MZDSK_RES_OK při úspěchu; MZDSK_RES_DSK_ERROR, když soubor nejde otevřít
 *         nebo přečíst; MZDSK_RES_DISK_FULL podle popisu výše; jinak chyba knihovny.
 */
extern en_MZDSK_RES panel_cpm_put_file ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                          const char *input_path,
                                          const char *cpm_name, const char *cpm_ext, uint8_t user );


/**
 * @brief Importuje MZF soubor na CP/M disk do zadané user oblasti.
 *
 * Dekóduje MZF rámec, extrahuje jméno, příponu, data a (pro ftype 0x22)
 * také atributy. Zapíše soubor a nastaví atributy. Pole fstrt a fexec
 * se pro CP/M import nepoužívají.
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param mzf_path Cesta k MZF souboru.
 * @param user Cílové číslo uživatele (0-15).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_cpm_put_file_mzf ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                               const char *mzf_path, uint8_t user );


/**
 * @brief Importuje MZF soubor na CP/M disk s přepsáním cílového jména a user.
 *
 * Varianta `panel_cpm_put_file_mzf` s volitelným override jména a přípony,
 * které jsou už předvalidované volajícím (typicky GUI dialog, který
 * validuje vstup v reálném čase pomocí `mzdsk_validate_83_name`).
 *
 * Pokud je `override_name` == NULL, použije se jméno z MZF hlavičky
 * (identické chování jako `panel_cpm_put_file_mzf`).
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param mzf_path Cesta k MZF souboru.
 * @param override_name Cílové jméno bez paddingu (max 8 znaků + NUL),
 *                      nebo NULL pro jméno z MZF hlavičky.
 * @param override_ext  Cílová přípona bez paddingu (max 3 znaky + NUL),
 *                      nebo NULL. Pokud je override_name zadán a override_ext
 *                      NULL, přípona je prázdná.
 * @param user Cílové číslo uživatele (0-15).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 *
 * @note Backend neprovádí validaci znaků ani zkracování - jméno musí
 *       být předvalidované. Pokud je neplatné, zápis může selhat
 *       v knihovně `mzdsk_cpm_write_file`.
 */
extern en_MZDSK_RES panel_cpm_put_file_mzf_ex ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                                  const char *mzf_path,
                                                  const char *override_name,
                                                  const char *override_ext,
                                                  uint8_t user );


/**
 * @brief Smaže soubor z CP/M disku.
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param file Položka adresáře ke smazání.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_cpm_delete_file ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                             const st_MZDSK_CPM_FILE_INFO_EX *file );


/**
 * @brief Přejmenuje soubor na CP/M disku.
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param file Položka adresáře k přejmenování.
 * @param new_name Nové jméno (max 8 znaků).
 * @param new_ext Nová přípona (max 3 znaky).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_cpm_rename_file ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                             const st_MZDSK_CPM_FILE_INFO_EX *file,
                                             const char *new_name, const char *new_ext );


/**
 * @brief Nastaví atributy souboru na CP/M disku.
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param file Položka adresáře.
 * @param attributes Kombinace en_MZDSK_CPM_ATTR (bitový OR).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_cpm_set_attrs ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                           const st_MZDSK_CPM_FILE_INFO_EX *file, uint8_t attributes );


/**
 * @brief Změní user number existujícího souboru.
 *
 * Wrapper nad `mzdsk_cpm_set_user`. Přepíše user byte na všech extentech
 * souboru. Před modifikací ověří, že v cílové user oblasti neexistuje
 * soubor stejného jména.
 *
 * @param disc Otevřený disk.
 * @param dpb Disk Parameter Block.
 * @param file Položka adresáře (zdrojový user se bere z file->user).
 * @param new_user Nový user number (0-15).
 * @return MZDSK_RES_OK / FILE_EXISTS / FILE_NOT_FOUND / INVALID_PARAM.
 */
extern en_MZDSK_RES panel_cpm_set_user ( st_MZDSK_DISC *disc, const st_MZDSK_CPM_DPB *dpb,
                                          const st_MZDSK_CPM_FILE_INFO_EX *file, uint8_t new_user );


/**
 * @brief Najde soubor v načteném adresáři podle jména, přípony a usera.
 *
 * Porovnání je přesné (jména v `files[]` jsou bez mezer na konci, jak je
 * vrací knihovna mzdsk_cpm). Slouží k obnovení výběru po operaci, která
 * znovu načetla adresář (indexy v `files[]` se mohou změnit).
 *
 * @param data Datový model (načtený přes panel_cpm_load()).
 * @param name Jméno bez přípony; NULL = nenalezeno.
 * @param ext  Přípona; NULL = nenalezeno.
 * @param user CP/M user 0-15.
 * @return Index do `files[]`, nebo -1, pokud soubor neexistuje.
 */
extern int panel_cpm_find ( const st_PANEL_CPM_DATA *data, const char *name, const char *ext, int user );


/**
 * @brief Použije formulář Attributes... na všechny vybrané (zobrazené) soubory.
 *
 * U každého vybraného souboru nejdřív nastaví atributy (stávající bity
 * R/O, SYS, ARC upravené panel_dir_tri_apply() podle `f->ro`, `f->sys`,
 * `f->arc`; zapisuje jen při změně), potom usera přes panel_cpm_set_user()
 * (jen `f->user >= 0` a jiný než dnešní user souboru). Selhání jednoho
 * souboru nezastaví ostatní; řádky chyb "JMÉNO.EXT (user N): <důvod>"
 * (jméno sanitizované cpm_names_key_name(), user přes přeložený msgid
 * "%s (user %d)", důvod z mzdisk_dlg_res_reason() přes gettext; stejný tvar
 * jména jako chyba Delete, mzdisk_dlg_append_file_error()) se připojí do
 * `err` oddělené novým řádkem. Nakonec znovu načte adresář (panel_cpm_load()
 * a panel_cpm_dir_update()) a vybere znovu soubory, které operaci přežily
 * (podle jména, přípony a výsledného usera).
 *
 * @param data     Datový model; výběr určuje dotčené soubory.
 * @param disc     Otevřený disk.
 * @param f        Formulář (pole en_PANEL_DIR_TRI, user -1 = Keep).
 * @param writes   Výstup: počet úspěšných zápisů na disk (zápis atributů a změna usera se počítají
 *                 zvlášť; Set/Clear, které bity nemění, a stejný user se nezapisují ani nepočítají);
 *                 > 0 = disk je změněný a volající má nastavit příznak neuložených změn. Smí být NULL.
 * @param err      Buffer na chyby (vždy ukončený nulou); smí být NULL při `err_size <= 0`.
 * @param err_size Velikost `err`.
 * @return Počet souborů, u kterých některý zápis selhal (0 = vše v pořádku).
 * @pre Disk je CP/M a `data` je načtená z tohoto disku.
 * @post `*writes > 0`: disk je změněný (i když selhaly všechny soubory). `*writes == 0`: žádný zápis
 *       neuspěl; disk je beze změny, když každý zápis selhal chybou, kterou knihovna
 *       (mzdsk_cpm_set_attributes(), mzdsk_cpm_set_user()) hlásí před prvním zápisem:
 *       MZDSK_RES_INVALID_PARAM, MZDSK_RES_FILE_EXISTS (kolize jména v cílovém userovi),
 *       MZDSK_RES_FILE_NOT_FOUND a MZDSK_RES_DSK_ERROR při čtení adresáře. Test
 *       test_gui_cpm_attr_form_fail_keeps_disk ověřuje jen MZDSK_RES_FILE_EXISTS
 *       a MZDSK_RES_FILE_NOT_FOUND (INVALID_PARAM z formuláře nevznikne, user je 0-15).
 *       Výjimka - chyba při zápisu (MZDSK_RES_DSK_ERROR, MZDSK_RES_UNKNOWN_ERROR při selhání malloc
 *       bufferu bloku v cpm_write_dir_entry()) může nechat disk částečně změněný: knihovna
 *       přepisuje položky adresáře (extenty) po jedné a při chybě skončí, takže extenty zapsané
 *       dřív zůstanou změněné; navíc mzdsk_cpm_write_block() zapisuje adresářový blok po sektorech,
 *       takže při chybě čtení nebo zápisu pozdějšího sektoru bloku může být na disku už změněná
 *       i položka, při jejímž zápisu chyba nastala - i u souboru s jediným extentem. `*writes`
 *       se přitom nezvýší, volající tedy nenastaví příznak neuložených změn (zjištěno čtením
 *       knihovny, testem neověřeno). Adresář v `data` odpovídá disku.
 */
extern int panel_cpm_apply_attr_form ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc,
                                       const st_PANEL_CPM_ATTR_FORM *f, int *writes, char *err, int err_size );


/**
 * @brief Vykreslí CP/M adresář (ImGui rendering) podle sdíleného vzoru adresáře.
 *
 * Sdílený vzor adresáře (D3) - lišta akcí s filtrem jména, userem
 * a přepínačem detailu, tabulka s výběrem (klik, Ctrl, Shift,
 * zaškrtávátka, Ctrl+A), kontextové menu, dvojklik = Get, drag and drop,
 * souhrnný řádek a sloupec detailu vpravo. Po panel_cpm_reveal() posune
 * tabulka vybraný řádek do pohledu (`dir.scroll_to_selected`).
 *
 * Modály (Delete, Rename, Attributes..., chyba) a souborové dialogy se
 * kreslí na úrovni okna za obsahem.
 *
 * @param data Datový model. Nesmí být NULL.
 * @param disc Otevřený disk (pro souborové operace). Nesmí být NULL.
 * @param is_dirty Dirty flag (nastavuje se při modifikaci disku). Nesmí být NULL.
 * @param cfg Konfigurace (last_get_dir, last_put_dir, dir_detail_visible). Nesmí být NULL.
 * @param owner_session_id Id session, která panel vlastní (drag and drop, klíče souborových dialogů).
 * @param busy true = disk session je zaneprázdněný (defragmentace): akce, které disk čtou
 *             nebo mění, jsou zakázané, pod lištou je pruh zaneprázdnění; filtr a user fungují.
 * @param check Kontrola cíle Get proti otevřeným oknům (RB7); NULL = bez kontroly.
 */
extern void panel_cpm_render ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc,
                                bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                uint64_t owner_session_id, bool busy, mzdisk_target_check_cb check );


/**
 * @brief Argumenty funkce úlohy panel_cpm_defrag_job() (kopíruje je mzdisk_bg_job_start()).
 *
 * Invariant: sizeof <= MZDISK_BG_JOB_ARGS_MAX (hlídá _Static_assert v disk_session.c).
 */
typedef struct st_PANEL_CPM_DEFRAG_ARGS {
    st_MZDSK_CPM_DPB dpb; /**< DPB disku (kopie z výsledku detekce). */
} st_PANEL_CPM_DEFRAG_ARGS;


/**
 * @brief Funkce úlohy session: defragmentace CP/M (mzdisk_bg_job_fn_t).
 *
 * Zkopíruje argumenty (zarovnání bufferu úlohy není zaručené) a zavolá
 * mzdsk_cpm_defrag() se zadaným log callbackem.
 *
 * @param disc     Otevřený CP/M disk (paměťový handler). NULL = chyba.
 * @param args     st_PANEL_CPM_DEFRAG_ARGS. NULL = chyba.
 * @param log      Log callback knihovny (zprávy průběhu); může být NULL.
 * @param log_data Data log callbacku.
 * @return Výsledek mzdsk_cpm_defrag(), nebo MZDSK_RES_INVALID_PARAM pro NULL vstup.
 *
 * @pre Volá ji pracovní vlákno úlohy (nebo UI vlákno při synchronním běhu);
 *      UI vlákno mezitím na disk nesahá (session je zaneprázdněná).
 * @post Při chybě může být obraz disku částečně změněný.
 * @par Vedlejší efekty: přepisuje datovou oblast a adresář disku.
 */
extern en_MZDSK_RES panel_cpm_defrag_job ( st_MZDSK_DISC *disc, const void *args,
                                           mzdisk_bg_log_fn_t log, void *log_data );


/**
 * @brief Vykreslí CP/M Maintenance tab (ImGui rendering).
 *
 * Poskytuje operace údržby CP/M disku:
 * - Check: read-only kontrola konzistence extentů všech souborů
 * - Defrag: po potvrzení vrátí true; defragmentaci spustí volající jako
 *   úlohu session (mzdisk_session_start_defrag()). Průběh a výsledek
 *   karta čte z @p job (log a řádek výsledku).
 * - Format (File Area): vymaže adresář (0xE5), zachová system tracks
 *
 * Operace jsou karty pod sebou (panel_maint_imgui.h, koncept d3-maint-v2).
 * Kromě Check má každá operace potvrzovací dialog s popisem důsledků.
 * Format po potvrzení proběhne hned a výsledek zapíše do @p job
 * (mzdisk_bg_job_set_result(); stavový řádek ho převezme přes
 * mzdisk_session_poll_job()); každý pokus zahodí výsledek Check
 * (panel_cpm_check_invalidate(), K16), při úspěchu navíc nastaví *is_dirty
 * a panel znovu načte.
 * Výsledek ukazuje jen karta operace `job->op` (modál
 * výsledku není, K06). Během úlohy
 * (@p busy) jsou tlačítka všech karet zakázaná, karta defragmentace ukazuje
 * průběh a log a výsledek Check se neukazuje.
 *
 * @param data Datový model (pro reload po operacích a seznam souborů pro Check).
 * @param disc Otevřený disk. Nesmí být NULL.
 * @param detect Výsledek auto-detekce (obsahuje DPB). Nesmí být NULL.
 * @param is_dirty Dirty flag (nastavuje se při modifikaci disku).
 * @param job Úloha session: čte se stav a log, Format do ní zapíše výsledek. Nesmí být NULL.
 * @param busy true = úloha session běží.
 * @return true = uživatel potvrdil defragmentaci (volající ji má spustit).
 * @pre UI vlákno.
 */
extern bool panel_cpm_maintenance_render ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc,
                                           st_MZDSK_DETECT_RESULT *detect, bool *is_dirty,
                                           st_MZDISK_BG_JOB *job, bool busy );


/**
 * @brief Vynuluje stav dialogů CP/M panelu (`data->dlg`) a ukončí rozpracovaný hromadný Get.
 *
 * Volá se, když session ztrácí nebo mění disk (zavření, načtení jiného
 * disku, nové načtení panelů), aby se zastaralé potvrzení neotevřelo nad
 * jiným diskem ve stejném slotu session. Ostatní panely (jiná okna) se
 * nedotknou. Rozpracovaný hromadný Get (`bulk_get`) se ukončí: sdílený
 * buffer se uvolní (`free`) a operace se označí za neaktivní. Úlohu
 * session (defragmentaci) nevolá: session ji během běhu k uvolnění
 * nepustí. `dir.filter` a `filter_user` zůstanou.
 *
 * @param data Datový model panelu session; NULL = nic.
 * @pre UI vlákno.
 * @post Žádný dialog tohoto panelu nečeká, `dlg.rename_index == -1`,
 *       `bulk_get.run.active == false` a `bulk_get.shared_buf == NULL`.
 */
extern void panel_cpm_dlg_release ( st_PANEL_CPM_DATA *data );


/**
 * @brief Přepočítá viditelnost řádků podle filtru jména a uživatele a odvybere skryté.
 *
 * Řádek je zobrazený, když jeho jméno "NAME.EXT" vyhovuje `dir.filter`
 * (panel_dir_name_match()) a (`filter_user < 0` nebo `user == filter_user`).
 * Volá se každý snímek před vykreslením tabulky.
 *
 * @param data Datový model.
 * @post Vybrané řádky jsou podmnožinou zobrazených.
 */
extern void panel_cpm_dir_update ( st_PANEL_CPM_DATA *data );


/**
 * @brief Ukáže a vybere soubor podle usera a jména ("Show in Directory" z Block Map).
 *
 * Najde soubor s `user` a jménem "NAME.EXT" (bez tečky při prázdné
 * příponě, tvar z cpm_names_key_name(), shodný se st_PANEL_MAP_FILE_KEY::name
 * u CP/M; jména sanitizuje cpm_names_sanitize() v obou modelech). Vymaže
 * filtr jména, nastaví `filter_user` na usera souboru, přepočítá
 * viditelnost (panel_cpm_dir_update()), vybere jen tento soubor
 * (panel_dir_select_only(), kotva na něm) a nastaví
 * `dir.scroll_to_selected`, aby tabulka v příštím snímku posunula řádek
 * do pohledu.
 *
 * @param data Datový model po panel_cpm_load(); NULL = false.
 * @param user User souboru 0-15 (jiná hodnota = false).
 * @param name Jméno "NAME.EXT", např. "ARC.COM"; NULL = false.
 * @return true = soubor nalezen a vybraný; false = soubor v datech panelu
 *         není; pak se filtr, `filter_user`, výběr ani příznak posunu nemění.
 * @post Při true: `dir.filter` je prázdný, `filter_user == user`, vybraný je
 *       právě nalezený zobrazený řádek, invariant "vybrané jsou zobrazené" drží.
 */
extern bool panel_cpm_reveal ( st_PANEL_CPM_DATA *data, int user, const char *name );


/**
 * @brief Smaže všechny vybrané soubory z disku (od posledního k prvnímu).
 *
 * Nereloaduje adresář: po volání je nutné zavolat panel_cpm_load().
 * Úspěšně smazané řádky se odvyberou, řádky, které se smazat nepodařilo,
 * zůstanou vybrané.
 * Každý soubor, který se smazat nepodařilo, dostane v @p err vlastní řádek
 * "JMÉNO.EXT (user N): <důvod>\n" s důvodem své chyby (mzdisk_dlg_res_reason()
 * přeložený přes `_()`), v pořadí mazání (od posledního souboru k prvnímu).
 * Jméno má stejný tvar jako chyba Attributes (sanitizované cpm_names_key_name(),
 * user přes msgid "%s (user %d)"), protože adresář s filtrem "All users" může
 * mít stejné jméno ve více userech; řádek skládá mzdisk_dlg_append_file_error().
 *
 * @param data Datový model (precondition: `selected` je podmnožinou zobrazených).
 * @param disc Otevřený disk s CP/M filesystémem.
 * @param first_err Výstup: první chyba, nebo MZDSK_RES_OK; může být NULL.
 * @param err      Buffer na řádky chyb; NULL = bez textu chyb.
 * @param err_size Velikost @p err v bajtech; <= 0 = bez textu chyb.
 * @return Počet souborů, které se smazat nepodařilo (0 = vše v pořádku).
 * @post Při platném @p err a `err_size > 0` je v @p err ukončený řetězec
 *       (prázdný = žádná chyba); co se nevejde, se zkrátí po celých znacích
 *       UTF-8 (mzdisk_dlg_append_file_error(), mzdisk_dlg_append_line()).
 */
extern int panel_cpm_delete_selected ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc, en_MZDSK_RES *first_err,
                                       char *err, int err_size );


/**
 * @brief Zkontroluje extenty všech souborů a výsledek uloží do `data->check`.
 *
 * Read-only operace nad diskem. Log je anglicky: řádek "NAME.EXT (Un): ..."
 * pro každý chybný soubor a souhrn "--- N file(s) checked, K OK, E error(s) ---".
 * Předchozí výsledek se zahodí.
 *
 * @param data Datový model (zdroj souborů a DPB; zapisuje se jen `check`).
 * @param disc Otevřený disk s CP/M filesystémem.
 * @post `check.done == true`, `check.errors` je počet chybných souborů,
 *       `check.report_pending == true` (výsledek čeká na stavový řádek).
 */
extern void panel_cpm_check_extents ( st_PANEL_CPM_DATA *data, st_MZDSK_DISC *disc );


/**
 * @brief Název kontroly extentů pro stavový řádek: nepřeložený msgid (last_op_msg).
 *
 * Rovná se nadpisu karty na kartě Maintenance (posudek N4 D3), jako názvy
 * ostatních operací údržby z mzdisk_maint_op_name(). Session ho ukládá
 * nepřeložený (mzdisk_session_set_last_op_count()) a překládá ho až
 * mzdisk_session_last_op_text() při kreslení stavového řádku (D6). Značka
 * N_() (z panel_dir.h) drží msgid v katalogu i bez nadpisu karty, takže
 * přejmenování nadpisu překlad stavového řádku nerozbije. Makro se rozvine
 * na řetězcový literál (N_() nepřekládá).
 */
#define PANEL_CPM_CHECK_OP_NAME N_ ( "Check Extents" )


/**
 * @brief Převezme výsledek kontroly extentů pro stavový řádek, nejvýš jednou na kontrolu.
 *
 * Rám okna ji volá po vykreslení karty Maintenance a při true zapíše do
 * stavového řádku session (PANEL_CPM_CHECK_OP_NAME) "Check Extents - OK"
 * (LAST_OP_OK, žádný soubor s chybou) nebo "Check Extents - N files with
 * errors" (LAST_OP_WARN s počtem @p errors, jantarově jako výsledek karty).
 * Kontrola s nálezy tedy není FAILED: LAST_OP_FAILED je vyhrazený pro
 * kontrolu, která nedoběhla. panel_cpm_check_extents() ale vždy doběhne
 * (chybu čtení souboru počítá jako soubor s chybou) a karta Check se bez
 * načtených dat panelu nekreslí, takže FAILED u Check dnes nenastává.
 * Výsledek zahozený před převzetím (panel_cpm_check_invalidate(),
 * panel_cpm_load()) se nehlásí.
 *
 * @param data   Datový model; NULL = false.
 * @param errors Výstup: počet souborů s chybou extentů (`check.errors`,
 *               0 = vše v pořádku); smí být NULL. Při false se nemění.
 * @return true = je čerstvý výsledek k ohlášení (jen jednou po panel_cpm_check_extents()).
 * @post `check.report_pending == false`; `check.done` a log se nemění (karta je ukazuje dál).
 */
extern bool panel_cpm_check_take_report ( st_PANEL_CPM_DATA *data, int *errors );


/**
 * @brief Zahodí výsledek kontroly extentů (zápis na disk ho zneplatnil, K16).
 *
 * Volá se při každém zápisu na disk, který nekončí panel_cpm_load():
 * zápisy panelů Boot Sector, Hexdump a Raw I/O (přes
 * mzdisk_session_note_write()) a každý pokus o Format File Area, i neúspěšný
 * (mohl disk částečně změnit). Zbytek datového modelu se nemění.
 *
 * @param data Datový model; NULL = nic.
 * @post `data->check.done == false`, `errors == 0`, `log` je prázdný řetězec.
 */
extern void panel_cpm_check_invalidate ( st_PANEL_CPM_DATA *data );


/**
 * @brief Text velikosti souboru pro adresář CP/M (tabulka, nebo detail a souhrn výběru).
 *
 * Pravidlo (DECISIONS D3, posudek N1):
 * - tabulka (`exact == false`): od 1024 B celé KB zaokrouhlené dolů
 *   ("1 KB" pro 1792 B, jako před D3 a koncept d3-dir), jinak "N B";
 * - detail jednoho souboru a souhrn výběru (`exact == true`): vždy přesné
 *   bajty "N B" (jako detail FSMZ a MRS), aby si KB a bajty v jednom
 *   textu neodporovaly.
 * Jednotky "KB" a "B" se nepřekládají (jako dřív).
 *
 * @param size     Velikost v bajtech.
 * @param exact    true = přesné bajty; false = text buňky tabulky.
 * @param out      Výstupní buffer; NULL = nic.
 * @param out_size Velikost @p out v bajtech; <= 0 = nic.
 * @post Při platném @p out je výstup ukončený nulou (při malém bufferu zkrácený).
 */
extern void panel_cpm_size_text ( uint64_t size, bool exact, char *out, int out_size );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_CPM_H */
