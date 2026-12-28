/**
 * @file panel_mrs.h
 * @brief MRS filesystem panel - adresářový listing, souborové operace a Maintenance tab.
 *
 * Zobrazuje obsah MRS adresáře - název, přípona, ID, velikost, adresy.
 * Poskytuje operace Get/Put, Delete a Rename. Mapu bloků podle FAT
 * (dřívější vnořená záložka FAT Map) kreslí od dávky D4 sdílená Block Map
 * (panel_map.h).
 *
 * Maintenance tab: Defrag (defragmentace souborové oblasti s progress callbackem),
 * Format File Area (reinicializuje FAT a adresář, zachová systémovou oblast).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_MRS_H
#define MZDISK_PANEL_MRS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "libs/mzdsk_mrs/mzdsk_mrs.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzf/mzf_tools.h"
#include "config.h"
#include "media.h"
#include "panels/panel_dir.h"
#include "panels/panel_bulk_get.h"
#include "bg_job.h"


/** @brief Maximální počet souborů v MRS adresáři. */
#define PANEL_MRS_MAX_FILES 128


/**
 * @brief Jedna položka MRS adresáře (pro zobrazení v GUI).
 */
typedef struct st_PANEL_MRS_FILE {
    uint8_t index;              /**< Pozice v adresáři (0-based). */
    char name[12];              /**< Název souboru (ASCII, bez koncových mezer; mezera uvnitř zůstává jako v CLI, znaky mimo 0x20-0x7E jako mezera). */
    char ext[4];                /**< Přípona (MRS/DAT/RAM/SCR). */
    uint8_t file_id;            /**< ID souboru ve FAT. */
    uint16_t bsize;             /**< Počet bloků. */
    uint32_t size_bytes;        /**< Velikost v bajtech (bsize * 512). */
    uint16_t start_addr;        /**< Start adresa. */
    uint16_t exec_addr;         /**< Exec adresa. */
} st_PANEL_MRS_FILE;


/**
 * @brief Stav dialogu "Put file as..." (volba cílového jména, adres a znakové sady).
 *
 * Součást `st_PANEL_MRS_DLG`. Dialog je otevřený, dokud je `open == true`;
 * `src_path` je zdrojový soubor na hostiteli.
 */
typedef struct st_PANEL_MRS_PUT_AS {
    bool open;                  /**< Modál je otevřený (řídí ho vrstva dialogů, po OK nebo Cancel false). */
    bool is_mzf;                /**< true = put MZF, false = raw put. */
    char src_path[1024];        /**< Cesta ke zdrojovému souboru. */
    char target_buf[16];        /**< Editované cílové jméno NAME.EXT. */
    bool auto_truncate;         /**< Povolit zkrácení při > 8.3. */
    int fstrt;                  /**< STRT pro raw put (MZF put bere adresy z MZF hlavičky). */
    int fexec;                  /**< EXEC pro raw put. */
    en_MZDSK_NAMEVAL last_err;  /**< Výsledek poslední validace jména. */
    char bad_char;              /**< První zakázaný znak pro BAD_CHAR. */
    en_MZF_NAME_ENCODING charset; /**< Varianta Sharp MZ pro derivaci jména z MZF hlavičky. */
    bool refocus_name;          /**< true = v příštím snímku zaostřit pole jména a označit celý text. */
} st_PANEL_MRS_PUT_AS;


/**
 * @brief Stav dialogů MRS panelu (Delete, Rename, Put file as..., potvrzení a výsledek údržby).
 *
 * Součást `st_PANEL_MRS_DATA`, takže každá session (okno) má vlastní dialogy
 * a modál se kreslí v okně, jehož panel ho vyvolal. Načtení disku
 * (`panel_mrs_load`) stav zachová, jen zneplatní `hdr` (indexy souborů se
 * mohly posunout); `panel_mrs_dlg_release` ho vynuluje.
 *
 * Invarianty: `rename_index` je -1 nebo index do `files[]` platný v době
 * otevření dialogu; `hdr.file_idx` je -1
 * nebo index do `files[]` posledního načtení (pole 0 Start, 1 Exec).
 */
typedef struct st_PANEL_MRS_DLG {
    bool pending_delete;        /**< Modál Delete je otevřený. */
    bool pending_rename;        /**< Modál Rename je otevřený. */
    int rename_index;           /**< Index přejmenovávaného souboru v `files[]`; -1 = žádný. */
    char rename_buf[16];        /**< Buffer nového jména NAME.EXT v modálu Rename. */
    st_PANEL_MRS_PUT_AS put_as; /**< Stav dialogu Put file as.... */
    bool pending_defrag;        /**< Čeká potvrzení Defragmentace. */
    bool pending_format;        /**< Čeká potvrzení Format File Area. */
    st_PANEL_DIR_HDR_EDIT hdr;  /**< Rozpracovaná pole Start, Exec v detailu jednoho souboru. */
} st_PANEL_MRS_DLG;


/**
 * @brief Parametry MZF exportu pro MRS (single-file options popup).
 *
 * Při Get MZF (sel_count == 1) se před file dialogem zobrazí options
 * popup s editací jména a adres. Hodnoty se pak použijí v MZF
 * hlavičce namísto hodnot z MRS directory entry.
 */
typedef struct st_PANEL_MRS_MZF_EXPORT {
    char name[18];              /**< Návrh jména ("FNAME.EXT" + NUL). */
    int fstrt;                  /**< Start address (0x0000-0xFFFF). */
    int fexec;                  /**< Exec address (0x0000-0xFFFF). */
    bool show_opts;             /**< Modál options je otevřený (řídí ho vrstva dialogů, po Export.. nebo Cancel false). */
    bool open_file_dlg;         /**< Po potvrzení options otevřít file dialog. */
    int file_idx;               /**< Index souboru v data->files[] (pro single-file export). */
} st_PANEL_MRS_MZF_EXPORT;


/**
 * @brief Stav hromadného Get a Get MZF panelu MRS.
 */
typedef struct st_PANEL_MRS_BULK_GET {
    st_PANEL_BULK_GET run;      /**< Sdílený postup (panel_bulk_get.h). */
    bool is_mzf;                /**< false = surová data, true = MZF. */
} st_PANEL_MRS_BULK_GET;


/**
 * @brief Datový model MRS directory panelu.
 *
 * Obsahuje adresářový listing, počet volných bloků a stav filtru,
 * výběru a dialogů.
 *
 * Invarianty: `selected[i]` je true jen pro `i < file_count` a jen pro řádky
 * zobrazené filtrem (viz panel_dir.h).
 */
typedef struct st_PANEL_MRS_DATA {
    bool is_loaded;                                     /**< Data jsou naplněna. */
    int file_count;                                     /**< Počet souborů. */
    st_PANEL_MRS_FILE files[PANEL_MRS_MAX_FILES];       /**< Pole souborů. */
    bool selected[PANEL_MRS_MAX_FILES];                 /**< Multiselect (jen zobrazené řádky). */
    st_PANEL_DIR_STATE dir;                             /**< Filtr jména, viditelnost řádků a kotva výběru. */
    st_PANEL_MRS_DLG dlg;                               /**< Stav dialogů tohoto panelu. */
    uint16_t free_blocks;                               /**< Volných bloků. */
    bool has_error;                                     /**< Příznak chybového popupu. */
    char error_msg[2048];                               /**< Text chybové hlášky (větší buffer pro bulk
                                                             souhrny per-soubor). */
    st_PANEL_MRS_BULK_GET bulk_get;                     /**< Stav resumovatelného Get/Get MZF exportu (ASK mód). */
    st_PANEL_MRS_MZF_EXPORT mzf_export;                 /**< Parametry MZF single-file export dialogu (jméno, STRT, EXEC). */
} st_PANEL_MRS_DATA;


/**
 * @brief Naplní datový model MRS adresáře.
 *
 * Zachová `dir.filter`, `dir.detail_narrow_on` a `dlg` (v něm jen zneplatní
 * rozpracovaná pole hlavičky, `dlg.hdr.file_idx = -1`); výběr, viditelnost
 * řádků a kotvu vynuluje.
 *
 * @param data Výstupní datový model.
 * @param detect Výsledek auto-detekce (obsahuje mrs_config).
 */
extern void panel_mrs_load ( st_PANEL_MRS_DATA *data, st_MZDSK_DETECT_RESULT *detect );


/**
 * @brief Exportuje soubor z MRS disku jako raw binárku.
 *
 * @param config MRS konfigurace.
 * @param file Položka adresáře k exportu.
 * @param output_path Cesta k výstupnímu souboru.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_mrs_get_file ( st_FSMRS_CONFIG *config,
                                          const st_PANEL_MRS_FILE *file, const char *output_path );


/**
 * @brief Exportuje soubor z MRS disku jako MZF (typ OBJ, standardní hlavička).
 *
 * @param config MRS konfigurace.
 * @param file Položka adresáře k exportu.
 * @param output_path Cesta k výstupnímu MZF souboru.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_mrs_get_file_mzf ( st_FSMRS_CONFIG *config,
                                               const st_PANEL_MRS_FILE *file, const char *output_path );


/**
 * @brief Exportuje soubor z MRS disku jako MZF s override metadat.
 *
 * Varianta panel_mrs_get_file_mzf, kde uživatel může přepsat jméno,
 * start a exec adresu MZF hlavičky. Bez override je jméno "JMÉNO.PŘÍPONA" bez
 * koncových mezer obou polí (mezera a tečka uvnitř jména zůstanou, import je
 * vrátí přes panel_mrs_mzf_name83(), bug 2026-12-14-003). Data souboru se nemění - jen MZF
 * hlavička použije tyto hodnoty místo hodnot z MRS directory entry.
 *
 * @param config       MRS konfigurace.
 * @param file         Položka adresáře.
 * @param output_path  Cesta k výstupnímu MZF souboru.
 * @param override_name  Jméno pro MZF hlavičku (null-terminated, max 16
 *                       znaků). NULL = ponechat z MRS entry.
 * @param fstrt        Start address pro MZF hlavičku.
 * @param fexec        Exec address pro MZF hlavičku.
 * @return MZDSK_RES_OK nebo chybový kód.
 */
extern en_MZDSK_RES panel_mrs_get_file_mzf_ex ( st_FSMRS_CONFIG *config,
                                                 const st_PANEL_MRS_FILE *file,
                                                 const char *output_path,
                                                 const char *override_name,
                                                 uint16_t fstrt, uint16_t fexec );


/**
 * @brief Aktualizuje STRT a EXEC adresy existujícího MRS souboru.
 *
 * Wrapper nad fsmrs_set_addr - najde directory položku podle file_id
 * z st_PANEL_MRS_FILE a zapíše nové adresy.
 *
 * @param config MRS konfigurace.
 * @param file Položka (z data->files[]) určující cílový soubor.
 * @param fstrt Nová start address (0x0000-0xFFFF).
 * @param fexec Nová exec address (0x0000-0xFFFF).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_mrs_set_addr ( st_FSMRS_CONFIG *config,
                                          const st_PANEL_MRS_FILE *file,
                                          uint16_t fstrt, uint16_t fexec );


/**
 * @brief Doplní jméno a příponu bez výplně na pole adresáře MRS (8 a 3 bajty, výplň 0x20).
 *
 * Stejný převod používají panel_mrs_put_file() a panel_mrs_put_file_mzf_ex(), takže
 * výsledek jde předat fsmrs_search_file() při hledání souboru, který zápis pod tímto
 * jménem odmítne (drag and drop a Put, Overwrite). Delší jméno a přípona se zkrátí.
 *
 * @param[in]  name    Jméno (nejvýš 8 znaků + NUL). Nesmí být NULL.
 * @param[in]  ext     Přípona (nejvýš 3 znaky + NUL), nebo NULL = prázdná.
 * @param[out] fname   Pole jména, 8 bajtů.
 * @param[out] ext_out Pole přípony, 3 bajty.
 */
extern void panel_mrs_pad_name83 ( const char *name, const char *ext,
                                   uint8_t fname[8], uint8_t ext_out[3] );


/**
 * @brief Importuje raw binární soubor na MRS disk.
 *
 * Volající (typicky GUI dialog) předává předvalidované jméno a příponu
 * (bez paddingu, max 8+3 znaky). Backend neprovádí validaci znaků
 * ani zkracování - neplatné jméno může způsobit chybu v knihovně
 * `fsmrs_write_file`.
 *
 * Délka souboru není omezená tělem MZF (65535 B) jako dřív: mez je
 * 0xFFFF bloků po FSMRS_SECTOR_SIZE (16bitový počet bloků v adresáři),
 * delší soubor vrátí MZDSK_RES_DISK_FULL bez zápisu; volné místo hlídá
 * `fsmrs_write_file`. Stejně jako `mzdsk-mrs put`, který mez nemá.
 *
 * @param config MRS konfigurace.
 * @param input_path Cesta ke vstupnímu souboru.
 * @param name Jméno souboru bez paddingu (1-8 znaků + NUL). Nesmí být NULL.
 * @param ext Přípona bez paddingu (0-3 znaky + NUL), nebo NULL pro prázdnou.
 * @param fstrt Start adresa (load address) pro MZF metadata.
 * @param fexec Exec adresa pro MZF metadata.
 * @return MZDSK_RES_OK při úspěchu; MZDSK_RES_DSK_ERROR, když soubor nejde otevřít
 *         nebo přečíst; MZDSK_RES_DISK_FULL podle popisu výše; jinak chyba knihovny.
 */
extern en_MZDSK_RES panel_mrs_put_file ( st_FSMRS_CONFIG *config, const char *input_path,
                                          const char *name, const char *ext,
                                          uint16_t fstrt, uint16_t fexec );


/**
 * @brief Importuje MZF soubor na MRS disk.
 *
 * Přečte MZF hlavičku (jméno, adresy) a tělo, zapíše na MRS disk.
 *
 * @param config MRS konfigurace.
 * @param mzf_path Cesta k MZF souboru.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_mrs_put_file_mzf ( st_FSMRS_CONFIG *config, const char *mzf_path );


/**
 * @brief Odvodí MRS jméno a příponu z MZF hlavičky stejně jako import.
 *
 * Jméno z hlavičky (do prvního 0x0D, nejvýš MZF_FILE_NAME_LENGTH) se převede
 * do ASCII a rozdělí na poslední tečce jako CLI: před ní jméno (nejvýš 8 bajtů), za ní
 * přípona (nejvýš 3 bajty); bez tečky je celé jméno jménem. Volné místo
 * vyplní mezery. Převod podle typu:
 * - CP/M export (ftype 0x22): jméno je už ASCII, jen se maskuje bit 7, který
 *   nese atributy CP/M (R/O, SYS, ARC);
 * - jiný typ: jméno je v Sharp MZ ASCII a převede se po bajtech sharpmz_cnv_from()
 *   (stejný převod znaků jako mzf_tools_get_fname_ex() s MZF_NAME_ASCII_EU, import
 *   CP/M a `mzdsk-mrs put --mzf` bez `--charset`); znaky pod 0x20 vypadnou.
 *   Okrajové mezery a kódy bez ASCII obdoby se ořežou, skutečná mezera (0x20)
 *   uvnitř zůstane a kód bez ASCII obdoby uvnitř se nahradí '_'. Tak se vrátí
 *   jméno, které MRS export zapsal přes mzf_tools_set_fname() (malá písmena, bug
 *   2026-04-22-001; mezera a tečka uvnitř, bug 2026-12-14-003), a jméno nezačne
 *   mezerou (fsmrs_write_file() by vrátil MZDSK_RES_BAD_NAME). Na poslední tečce
 *   dělí i přejmenování (panel_mrs_split_name()); dialog Put as na první jako
 *   validátor mzdsk_validate_83_name(). Stejné pravidlo
 *   používá `panel_mrs_put_file_mzf_ex()` bez
 * override a drag and drop (Overwrite a Rename), aby hledal a zapisoval stejné jméno.
 *
 * @param hdr        MZF hlavička; NULL dá samé mezery.
 * @param[out] fname 8 bajtů jména doplněných mezerami.
 * @param[out] ext   3 bajty přípony doplněné mezerami.
 */
extern void panel_mrs_mzf_name83 ( const st_MZF_HEADER *hdr, uint8_t fname[8], uint8_t ext[3] );


/**
 * @brief Rozdělí zadané "JMÉNO.PŘÍPONA" na jméno a příponu MRS na poslední tečce.
 *
 * Stejné pravidlo jako CLI `parse_mrs_filename()` a panel_mrs_mzf_name83(): jméno
 * je vše před poslední tečkou (nejvýš 8 bajtů), přípona za ní (nejvýš 3 bajty),
 * bez tečky je celý vstup jménem. Znaky se nemění (validaci dělá volající nebo
 * knihovna). Používá ho přejmenování (vstup předvyplněný ze seznamu), aby OK bez
 * úprav u jména s tečkou ("kdos..") jméno nerozbilo (nález kontroly bugu
 * 2026-12-14-003). Dialog Put as dělí na první tečce jako validátor
 * mzdsk_validate_83_name().
 *
 * @param input        Vstup (NUL-terminovaný); NULL = prázdné jméno i přípona.
 * @param[out] name    Jméno, nejvýš 8 znaků + NUL.
 * @param[out] ext     Přípona, nejvýš 3 znaky + NUL.
 * @param[out] has_ext true, pokud vstup obsahuje tečku; smí být NULL.
 */
extern void panel_mrs_split_name ( const char *input, char name[9], char ext[4], bool *has_ext );


/**
 * @brief Importuje MZF soubor na MRS disk s přepsáním cílového jména.
 *
 * Varianta `panel_mrs_put_file_mzf` s volitelným override jména a přípony.
 * Pokud je `override_name` == NULL, použije se jméno z MZF hlavičky.
 *
 * @param config MRS konfigurace.
 * @param mzf_path Cesta k MZF souboru.
 * @param override_name Cílové jméno bez paddingu (max 8 znaků + NUL),
 *                      nebo NULL pro jméno z MZF hlavičky.
 * @param override_ext  Cílová přípona bez paddingu (max 3 znaky + NUL),
 *                      nebo NULL. Pokud je override_name zadán a override_ext
 *                      NULL, přípona je prázdná.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 *
 * @note Volající je zodpovědný za validaci - backend neprovádí kontrolu
 *       znaků ani zkracování.
 */
extern en_MZDSK_RES panel_mrs_put_file_mzf_ex ( st_FSMRS_CONFIG *config, const char *mzf_path,
                                                  const char *override_name,
                                                  const char *override_ext );


/**
 * @brief Smaže soubor z MRS disku.
 *
 * @param config MRS konfigurace.
 * @param file Položka adresáře ke smazání.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_mrs_delete_file ( st_FSMRS_CONFIG *config, const st_PANEL_MRS_FILE *file );


/**
 * @brief Přejmenuje soubor na MRS disku.
 *
 * @param config MRS konfigurace.
 * @param file Položka adresáře.
 * @param new_name Nové jméno (max 8 znaků).
 * @param new_ext Nová přípona (max 3 znaky), nebo NULL.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
extern en_MZDSK_RES panel_mrs_rename_file ( st_FSMRS_CONFIG *config, const st_PANEL_MRS_FILE *file,
                                             const char *new_name, const char *new_ext );


/**
 * @brief Zapíše jedno pole hlavičky souboru z detailu (Start nebo Exec).
 *
 * Druhé pole zapíše s hodnotou souboru beze změny (přes panel_mrs_set_addr()).
 * Po úspěchu adresář znovu načte (panel_mrs_load() nad `detect`,
 * fsmrs_set_addr() zapisuje do `detect->mrs_config` i na disk), přepočítá
 * viditelnost (panel_mrs_dir_update()) a vybere jen soubor `file_idx`
 * (pozice souboru v adresáři se zápisem nemění).
 *
 * @param data Datový model po panel_mrs_load() a panel_mrs_dir_update().
 * @param config MRS konfigurace (obvykle `&detect->mrs_config`).
 * @param detect Výsledek auto-detekce pro nové načtení.
 * @param file_idx Index souboru v `files[]`.
 * @param field Pole: 0 Start, 1 Exec.
 * @param value Nová hodnota pole (0x0000 až 0xFFFF).
 * @return MZDSK_RES_OK při úspěchu; MZDSK_RES_INVALID_PARAM při neplatném
 *         `file_idx`, `field` nebo hodnotě nad 0xFFFF (bez zápisu); jinak chyba knihovny.
 * @post Při chybě se `data` nemění.
 */
extern en_MZDSK_RES panel_mrs_commit_header ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                                              st_MZDSK_DETECT_RESULT *detect, int file_idx, int field,
                                              unsigned int value );


/**
 * @brief Vykreslí MRS adresář (ImGui rendering) podle sdíleného vzoru adresáře.
 *
 * Lišta Get / Put / Get MZF / Put MZF | Delete / Rename, vpravo filtr
 * a přepínač detailu; tabulka souborů, souhrnný řádek a sloupec detailu
 * (Start a Exec se zapíší hned). Zápis, který něco změnil, nastaví
 * *is_dirty = true. Po panel_mrs_reveal() posune tabulka vybraný řádek
 * do pohledu (`dir.scroll_to_selected`).
 *
 * @param data Datový model.
 * @param config MRS konfigurace (pro souborové operace).
 * @param detect Výsledek auto-detekce (pro reload).
 * @param is_dirty Dirty flag.
 * @param cfg Konfigurace aplikace.
 * @param owner_session_id Id session (klíče souborových dialogů, drag&drop); 0 = bez drag&drop.
 * @param busy true = session vykonává úlohu (defragmentace): pruh pod lištou,
 *        akce, detail, drag&drop a dvojklik zakázané; filtr a výběr fungují.
 * @param check Kontrola cíle Get proti otevřeným oknům (RB7); NULL = bez kontroly.
 */
extern void panel_mrs_render ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                                st_MZDSK_DETECT_RESULT *detect, bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                uint64_t owner_session_id, bool busy, mzdisk_target_check_cb check );


/**
 * @brief Argumenty funkce úlohy panel_mrs_defrag_job() (kopíruje je mzdisk_bg_job_start()).
 *
 * Invariant: sizeof <= MZDISK_BG_JOB_ARGS_MAX (hlídá _Static_assert v disk_session.c).
 */
typedef struct st_PANEL_MRS_DEFRAG_ARGS {
    uint16_t fat_block; /**< Číslo bloku FAT (z konfigurace MRS po detekci). */
} st_PANEL_MRS_DEFRAG_ARGS;


/**
 * @brief Funkce úlohy session: defragmentace MRS (mzdisk_bg_job_fn_t).
 *
 * Zkopíruje argumenty (zarovnání bufferu úlohy není zaručené) a zavolá
 * fsmrs_defrag() se zadaným log callbackem. Konfiguraci MRS (`mrs_config`
 * session) nemění - po skončení ji obnoví nová detekce v
 * mzdisk_session_reload_panels().
 *
 * @param disc     Otevřený MRS disk. NULL = chyba.
 * @param args     st_PANEL_MRS_DEFRAG_ARGS. NULL = chyba.
 * @param log      Log callback knihovny (zprávy průběhu); může být NULL.
 * @param log_data Data log callbacku.
 * @return Výsledek fsmrs_defrag(), nebo MZDSK_RES_INVALID_PARAM pro NULL vstup.
 *
 * @pre Volá ji pracovní vlákno úlohy (nebo UI vlákno při synchronním běhu);
 *      UI vlákno mezitím na disk nesahá (session je zaneprázdněná).
 * @post Při chybě může být obraz disku částečně změněný.
 * @par Vedlejší efekty: přepisuje datové bloky, FAT a adresář disku.
 */
extern en_MZDSK_RES panel_mrs_defrag_job ( st_MZDSK_DISC *disc, const void *args,
                                           mzdisk_bg_log_fn_t log, void *log_data );


/**
 * @brief Vykreslí MRS Maintenance tab (ImGui rendering).
 *
 * Poskytuje operace údržby MRS disku:
 * - Defrag: po potvrzení vrátí true; defragmentaci spustí volající jako
 *   úlohu session (mzdisk_session_start_defrag()). Průběh a výsledek
 *   karta čte z @p job (log a řádek výsledku).
 * - Format (File Area): reinicializuje FAT a adresář, zachová systémovou oblast
 *
 * Operace jsou karty pod sebou (panel_maint_imgui.h, koncept d3-maint-v2).
 * Každá operace má potvrzovací dialog s popisem důsledků.
 * Format po potvrzení proběhne hned a výsledek zapíše do @p job
 * (mzdisk_bg_job_set_result(); stavový řádek ho převezme přes
 * mzdisk_session_poll_job()); při úspěchu nastaví *is_dirty a panel
 * znovu načte. Výsledek ukazuje jen karta operace `job->op` (modál
 * výsledku není, K06). Během úlohy
 * (@p busy) jsou tlačítka všech karet zakázaná, karta defragmentace ukazuje
 * průběh a log.
 *
 * @param data Datový model (pro reload po operacích).
 * @param config MRS konfigurace. Nesmí být NULL.
 * @param detect Výsledek auto-detekce (pro reload). Nesmí být NULL.
 * @param is_dirty Dirty flag (nastavuje se při modifikaci disku).
 * @param job Úloha session: čte se stav a log, Format do ní zapíše výsledek. Nesmí být NULL.
 * @param busy true = úloha session běží.
 * @return true = uživatel potvrdil defragmentaci (volající ji má spustit).
 * @pre UI vlákno.
 */
extern bool panel_mrs_maintenance_render ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config,
                                           st_MZDSK_DETECT_RESULT *detect, bool *is_dirty,
                                           st_MZDISK_BG_JOB *job, bool busy );


/**
 * @brief Vynuluje stav dialogů MRS panelu (`data->dlg`) a ukončí rozpracovaný hromadný Get.
 *
 * Volá se, když session ztrácí nebo mění disk (zavření, načtení jiného
 * disku, nové načtení panelů), aby se zastaralé potvrzení neotevřelo nad
 * jiným diskem ve stejném slotu session. Ostatní panely (jiná okna) se
 * nedotknou. Rozpracovaný hromadný Get (`bulk_get`) se ukončí (MRS panel
 * nevlastní sdílený buffer, stav se jen vynuluje). Úlohu session
 * (defragmentaci) nevolá: session ji během běhu k uvolnění nepustí.
 * `dir.filter` zůstane.
 *
 * @param data Datový model panelu session; NULL = nic.
 * @pre UI vlákno.
 * @post Žádný dialog tohoto panelu nečeká, `dlg.rename_index == -1`,
 *       `dlg.hdr.file_idx == -1`
 *       a `bulk_get.run.active == false`.
 */
extern void panel_mrs_dlg_release ( st_PANEL_MRS_DATA *data );


/**
 * @brief Přepočítá viditelnost řádků podle filtru jména (`dir.filter`) a odvybere skryté.
 *
 * Řádek je zobrazený, když jeho jméno "NAME.EXT" (přípona bez koncových
 * mezer) vyhovuje filtru (panel_dir_name_match()). Volá se každý snímek
 * před vykreslením tabulky.
 *
 * @param data Datový model.
 * @post Vybrané řádky jsou podmnožinou zobrazených.
 */
extern void panel_mrs_dir_update ( st_PANEL_MRS_DATA *data );


/**
 * @brief Ukáže a vybere soubor podle file_id ("Show in Directory" z Block Map).
 *
 * Najde soubor s `files[i].file_id == file_id` (stejný klíč jako
 * st_PANEL_MAP_FILE_KEY::id u MRS). Vymaže filtr jména, přepočítá
 * viditelnost (panel_mrs_dir_update()), vybere jen tento soubor
 * (panel_dir_select_only(), kotva na něm) a nastaví
 * `dir.scroll_to_selected`, aby tabulka v příštím snímku posunula řádek
 * do pohledu.
 *
 * @param data    Datový model po panel_mrs_load(); NULL = false.
 * @param file_id MRS file_id souboru (0-255; jiná hodnota = false).
 * @return true = soubor nalezen a vybraný; false = soubor v datech panelu
 *         není; pak se filtr, výběr ani příznak posunu nemění.
 * @post Při true: `dir.filter` je prázdný, vybraný je právě nalezený
 *       zobrazený řádek, invariant "vybrané jsou zobrazené" drží.
 */
extern bool panel_mrs_reveal ( st_PANEL_MRS_DATA *data, int file_id );


/**
 * @brief Smaže všechny vybrané soubory z disku (od posledního k prvnímu).
 *
 * Nereloaduje adresář: po volání je nutné zavolat panel_mrs_load()
 * (nová detekce MRS konfigurace). Úspěšně smazané řádky se odvyberou,
 * řádky, které se smazat nepodařilo, zůstanou vybrané.
 * Každý soubor, který se smazat nepodařilo, dostane v @p err vlastní řádek
 * "JMÉNO.PŘÍPONA: <důvod>\n" s důvodem své chyby (mzdisk_dlg_res_reason() přeložený
 * přes `_()`), v pořadí mazání (od posledního souboru k prvnímu).
 *
 * @param data Datový model (precondition: `selected` je podmnožinou zobrazených).
 * @param config MRS konfigurace disku.
 * @param first_err Výstup: první chyba, nebo MZDSK_RES_OK; může být NULL.
 * @param err      Buffer na řádky chyb; NULL = bez textu chyb.
 * @param err_size Velikost @p err v bajtech; <= 0 = bez textu chyb.
 * @return Počet souborů, které se smazat nepodařilo (0 = vše v pořádku).
 * @post Při platném @p err a `err_size > 0` je v @p err ukončený řetězec
 *       (prázdný = žádná chyba); co se nevejde, se zkrátí po celých znacích
 *       UTF-8 (mzdisk_dlg_append_file_error(), mzdisk_dlg_append_line()).
 */
extern int panel_mrs_delete_selected ( st_PANEL_MRS_DATA *data, st_FSMRS_CONFIG *config, en_MZDSK_RES *first_err,
                                       char *err, int err_size );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_MRS_H */
