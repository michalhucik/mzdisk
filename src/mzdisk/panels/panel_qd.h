/**
 * @file panel_qd.h
 * @brief Panel Directory pro Quick Disk: datový model adresáře, akce a úpravy (čisté C).
 *
 * Řádky se plní z výpisu dokumentu mzdsk_qd (st_MZDSK_QD_DOC::dir) ve
 * fyzickém pořadí souborů na disku; panel drží kopie hlaviček, ne ukazatele
 * do dokumentu. Výběr, filtr a kotva jsou ve sdíleném stavu adresáře
 * (st_PANEL_DIR_STATE, panel_dir.h), stav dialogů (Delete, Rename,
 * Properties) v datech panelu, takže každé okno má vlastní.
 *
 * Úpravy (Rename, Delete, Properties) volají operace modelu mzdsk_qd, které
 * běží na kopii bajtů a výsledek ověří; povolené jsou jen nad čistým obrazem
 * (mzdsk_qd_doc_is_clean(), design `devdocs/quick-disk/design.md`, oddíl
 * Bezpečnost úprav). Put z počítače jde přes dnd_import_files() (dragdrop.c),
 * který k zápisu volá panel_qd_put_mzf_file(); Get zapisuje MZF přes
 * panel_qd_get_file(). Přetažení mezi okny (dragdrop.c, úkol 11) používá
 * tytéž funkce pro QD a diskety a pro QD na QD celou hlavičku.
 *
 * Nabídka More (etapa B, úkol 5): Replace (panel_qd_replace_file()), Change
 * order (panel_qd_order_*), Put raw data (panel_qd_put_raw()), import MZT
 * jako jedna úprava s dotazem na kolize předem (panel_qd_mzt_*) a export MZT
 * (panel_qd_export_mzt()).
 *
 * Indexy souborů v API jsou od 0 (jako mzdsk_qd), UI je ukazuje od 1; čísla
 * bloků jsou indexy rozboru stopy od 0 (blok s počtem = 0).
 *
 * Architektura panel-split:
 *   panel_qd.h/.c          - model, texty buněk, pravidla akcí, operace (testy test_gui_panel_qd)
 *   panel_qd_imgui.cpp/.h  - render adresáře přes ImGui
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_H
#define MZDISK_PANEL_QD_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "libs/mzdsk_qd/mzdsk_qd.h"
#include "config.h"
#include "media.h"
#include "panels/panel_dir.h"
#include "panels/panel_bulk_get.h"
#include "panels/panel_qd_info.h"


/**
 * @brief Nejvíc řádků adresáře Quick Disku (= PANEL_DIR_MAX_ROWS).
 *
 * Platný počet dovolí nejvýš QD_DIR_FILES_MAX souborů; výpis s neplatným
 * počtem (0FFh, lichý) vypisuje dvojice, dokud jsou bloky, a může být delší.
 * Řádky nad tuto mez se nezobrazí (`truncated`).
 */
#define PANEL_QD_MAX_FILES PANEL_DIR_MAX_ROWS


/** @brief Velikost bufferu jména v UTF-8 (16 znaků Sharp MZ ASCII po nejvýš 4 bajtech a nula). */
#define PANEL_QD_NAME_UTF8_MAX 80

/** @brief Velikost bufferu komentáře v UTF-8 (38 znaků po nejvýš 4 bajtech a nula). */
#define PANEL_QD_CMNT_UTF8_MAX 160

/** @brief Doporučená velikost bufferu textu buňky a stavu (panel_qd_cell_text(), panel_qd_status_text()). */
#define PANEL_QD_CELL_MAX 128

/** @brief Velikost polí Type, Start a Exec ve formuláři Put raw data (text čísla s předponou nebo příponou a nula). */
#define PANEL_QD_NUM_MAX 16

/** @brief Nejdelší tělo souboru Quick Disku v bajtech (`fsize` hlavičky má 16 bitů). */
#define PANEL_QD_RAW_MAX 65535

/** @brief Důvod odmítnutí souboru delšího než PANEL_QD_RAW_MAX (msgid): Put raw data i přesun z diskety. */
#define PANEL_QD_TOO_LONG_REASON N_ ( "The file is longer than 65535 bytes, which is the limit of one Quick Disk file." )

/** @brief Výchozí typ souboru ve formuláři Put raw data (RB6, text pole). */
#define PANEL_QD_RAW_TYPE_DEFAULT "01h"

/** @brief Výchozí adresa uložení i spuštění ve formuláři Put raw data (RB6, text pole). */
#define PANEL_QD_RAW_ADDR_DEFAULT "1200h"

/** @brief Velikost bufferu zprávy po importu a exportu MZT (st_PANEL_QD_DLG::note). */
#define PANEL_QD_NOTE_MAX 1024


/**
 * @brief Důvod nedostupnosti úprav nad obrazem s nálezy (msgid, bublina zakázaných akcí a pruh pod lištou).
 */
#define PANEL_QD_NOT_CLEAN_TIP N_ ( "This image has findings; only reading and copies are allowed." )


/**
 * @brief Sloupce tabulky adresáře Quick Disku (bez sloupce zaškrtávátek).
 */
typedef enum en_PANEL_QD_COL {
    PANEL_QD_COL_NUM = 0,   /**< "#": pořadí souboru od 1. */
    PANEL_QD_COL_NAME,      /**< "Name": jméno v UTF-8 podle kódování; vadná hlavička "?". */
    PANEL_QD_COL_TYPE,      /**< "Type": typ souboru "01h"; vadná hlavička "?". */
    PANEL_QD_COL_BYTES,     /**< "Bytes": velikost z hlavičky (fsize) dekadicky; vadná hlavička "?". */
    PANEL_QD_COL_START,     /**< "Start": adresa uložení "1200h"; vadná hlavička "?". */
    PANEL_QD_COL_EXEC,      /**< "Exec": adresa spuštění "1200h"; vadná hlavička "?". */
    PANEL_QD_COL_BLOCKS,    /**< "Blocks": bloky hlavičky a těla "1 / 2" (od 0); chybějící tělo "?". */
    PANEL_QD_COL_STATUS,    /**< "Status": "OK", nebo důvod z příznaků QD_DIR_F_* (panel_qd_status_text()). */
    PANEL_QD_COL_COUNT      /**< Počet sloupců (není sloupec). */
} en_PANEL_QD_COL;


/**
 * @brief Akce adresáře Quick Disku: prvních PANEL_QD_ACT_BAR_COUNT jsou tlačítka lišty (v pořadí zobrazení), zbytek položky nabídky More.
 */
typedef enum en_PANEL_QD_ACT {
    PANEL_QD_ACT_PUT = 0,       /**< Put: import souborů MZF z počítače (nezávisí na výběru). */
    PANEL_QD_ACT_GET,           /**< Get: export vybraných souborů jako MZF. */
    PANEL_QD_ACT_RENAME,        /**< Rename: přejmenování jediného vybraného souboru. */
    PANEL_QD_ACT_DELETE,        /**< Delete: smazání vybraných souborů (s potvrzením). */
    PANEL_QD_ACT_PROPERTIES,    /**< Properties: úprava hlavičky jediného vybraného souboru. */
    PANEL_QD_ACT_REPLACE,       /**< Replace: nový obsah jediného vybraného souboru z MZF, jméno i pořadí zůstanou (i v kontextové nabídce). */
    PANEL_QD_ACT_ORDER,         /**< Change order: pořadí všech souborů na disku (nezávisí na výběru ani filtru). */
    PANEL_QD_ACT_PUT_RAW,       /**< Put raw data: libovolný soubor s hlavičkou podle formuláře. */
    PANEL_QD_ACT_IMPORT_MZT,    /**< Import MZT: všechny soubory z MZT jako jedna úprava. */
    PANEL_QD_ACT_EXPORT_MZT,    /**< Export MZT: vybrané soubory do jednoho MZT v pořadí disku. */
    PANEL_QD_ACT_COUNT          /**< Počet akcí (není akce). */
} en_PANEL_QD_ACT;

/** @brief Počet akcí s vlastním tlačítkem v liště (ostatní jsou v nabídce More). */
#define PANEL_QD_ACT_BAR_COUNT PANEL_QD_ACT_REPLACE


/**
 * @brief Prázdný stav tabulky adresáře (žádný zobrazený řádek).
 */
typedef enum en_PANEL_QD_EMPTY {
    PANEL_QD_EMPTY_NONE = 0,        /**< Tabulka má zobrazené řádky. */
    PANEL_QD_EMPTY_NO_FILES,        /**< "No files yet": platný počet 0 a za ním žádné bloky kromě vzoru (akce Put). */
    PANEL_QD_EMPTY_NO_MATCHES,      /**< "No matches": soubory jsou, filtr žádný neukáže (akce Clear filter). */
    PANEL_QD_EMPTY_NO_COUNT,        /**< "No directory count": stopa nezačíná blokem s počtem, nebo výpis nejde otevřít. */
    PANEL_QD_EMPTY_EXTRA_BLOCKS     /**< "No listed files. Additional blocks found.": platný počet 0, za ním bloky, které nejsou vzorem (`extra_blocks`). */
} en_PANEL_QD_EMPTY;


/**
 * @brief Pole formuláře Properties (en_PANEL_QD_PROP).
 */
typedef enum en_PANEL_QD_PROP {
    PANEL_QD_PROP_NAME = 0,     /**< Jméno (16 znaků Sharp MZ ASCII), editovatelné. */
    PANEL_QD_PROP_TYPE,         /**< Typ souboru (2 hex číslice), editovatelný. */
    PANEL_QD_PROP_START,        /**< Adresa uložení (4 hex číslice), editovatelná. */
    PANEL_QD_PROP_EXEC,         /**< Adresa spuštění (4 hex číslice), editovatelná. */
    PANEL_QD_PROP_COMMENT,      /**< Komentář (38 B Sharp MZ ASCII), editovatelný. */
    PANEL_QD_PROP_SIZE,         /**< Velikost těla (fsize), jen ke čtení: Properties tělo nemění. */
    PANEL_QD_PROP_EXTRA,        /**< Bajty 12h a 13h hlavičky, jen ke čtení (ukazují se hex). */
    PANEL_QD_PROP_COUNT         /**< Počet polí (není pole). */
} en_PANEL_QD_PROP;


/**
 * @brief Jeden soubor adresáře Quick Disku (kopie položky výpisu st_QD_DIR_ENTRY).
 *
 * Invarianty: `hdr` je platné jen bez příznaku QD_DIR_F_HEADER_KIND
 * (jinak vynulované); `body_block` je QD_DIR_NO_BLOCK právě s příznakem
 * QD_DIR_F_BODY_MISSING.
 */
typedef struct st_PANEL_QD_FILE {
    uint32_t index;             /**< Pořadí souboru od 0 (fyzické pořadí na disku). */
    uint32_t header_block;      /**< Index bloku hlavičky v rozboru stopy (od 0). */
    uint32_t body_block;        /**< Index bloku těla, nebo QD_DIR_NO_BLOCK. */
    st_QD_FILE_HEADER hdr;      /**< Hlavička souboru (jen bez QD_DIR_F_HEADER_KIND). */
    uint32_t body_size;         /**< Délka dat těla (0 bez těla). */
    uint8_t body_flag;          /**< Příznak bloku těla (QD_FLAG_BODY standardně). */
    uint16_t flags;             /**< Příznaky QD_DIR_F_* (0 = položka v pořádku). */
} st_PANEL_QD_FILE;


/**
 * @brief Rozpracovaný formulář Properties jednoho souboru.
 *
 * Invarianty: `row` je -1 (formulář prázdný), nebo index do `files[]`
 * platný v době otevření; `hdr` drží Type, Start a Exec (pole 0 až 2)
 * s hodnotami souboru v `orig`; `name_orig` a `cmnt_orig` jsou texty
 * z hlavičky v kódování platném při otevření. Velikost a `extra` se
 * neupravují (panel_qd_prop_editable()).
 */
typedef struct st_PANEL_QD_PROPS {
    bool open;                                  /**< Modál Properties je otevřený. */
    int row;                                    /**< Index souboru v `files[]`; -1 = žádný. */
    int charset;                                /**< Režim kódování jmen při otevření (en_MZDSK_NAME_CHARSET); určuje sadu jména a komentáře i filtr po zápisu. */
    char name[PANEL_QD_NAME_UTF8_MAX];          /**< Editované jméno (UTF-8). */
    char name_orig[PANEL_QD_NAME_UTF8_MAX];     /**< Jméno z hlavičky při otevření (UTF-8). */
    char cmnt[PANEL_QD_CMNT_UTF8_MAX];          /**< Editovaný komentář (UTF-8). */
    char cmnt_orig[PANEL_QD_CMNT_UTF8_MAX];     /**< Komentář z hlavičky při otevření (UTF-8). */
    st_PANEL_DIR_HDR_EDIT hdr;                  /**< Pole Type, Start, Exec (sdílený stav hex polí panel_dir). */
    uint16_t fsize;                             /**< Velikost z hlavičky (jen ke čtení). */
    uint8_t extra[2];                           /**< Bajty 12h a 13h z hlavičky (jen ke čtení). */
    const char *error;                          /**< msgid chyby posledního zápisu (panel_qd_props_apply()), ukazuje se ve formuláři do další úpravy pole; NULL = žádná. Statická životnost. */
} st_PANEL_QD_PROPS;


/**
 * @brief Počet snímků po otevření Change order, ve kterých seznam roluje na vybraný řádek.
 *
 * V prvním snímku okna ImGui ještě nezná výšku obsahu a posun ořízne na 0,
 * proto se žádost opakuje i ve druhém.
 */
#define PANEL_QD_ORDER_SCROLL_FRAMES 2


/**
 * @brief Rozpracované pořadí souborů v modálu Change order.
 *
 * Invarianty při `open`: `n` je počet souborů na disku (aspoň 2), `order` je
 * permutace 0 až n - 1 a `sel` leží v 0 až n - 1.
 */
typedef struct st_PANEL_QD_ORDER {
    bool open;                                  /**< Modál Change order je otevřený. */
    int n;                                      /**< Počet souborů (všechny, bez ohledu na filtr). */
    int order[PANEL_QD_MAX_FILES];              /**< order[i] = dosavadní pořadí (od 0) souboru, který bude i-tý. */
    int sel;                                    /**< Vybraná nová pozice (od 0). */
    int scroll_frames;                          /**< Kolik dalších snímků modálu má seznam odrolovat na `sel`; po otevření PANEL_QD_ORDER_SCROLL_FRAMES. */
    const char *error;                          /**< msgid chyby posledního zápisu; NULL = žádná. Statická životnost. */
} st_PANEL_QD_ORDER;


/**
 * @brief Rozpracované nahrazení obsahu souboru (Replace...).
 *
 * Invarianty: `row` je -1, nebo index do `files[]` zvolený při otevření
 * souborového dialogu; při `open` jsou `path` a `new_size` vyplněné.
 */
typedef struct st_PANEL_QD_REPLACE {
    bool open;                                  /**< Potvrzení Replace je otevřené. */
    int row;                                    /**< Nahrazovaný soubor (index do `files[]`); -1 = žádný. */
    char path[MZDISK_CONFIG_PATH_MAX];          /**< Cesta k MZF (UTF-8). */
    uint32_t new_size;                          /**< Délka těla v MZF při otevření potvrzení. */
} st_PANEL_QD_REPLACE;


/**
 * @brief Formulář Put raw data.
 *
 * Čísla jsou texty, jak je uživatel napsal (dekadicky nebo hexadecimálně
 * s 0x či h), převádí je až zápis.
 */
typedef struct st_PANEL_QD_RAW {
    bool open;                                  /**< Modál Put raw data je otevřený. */
    char path[MZDISK_CONFIG_PATH_MAX];          /**< Cesta k souboru s daty (UTF-8). */
    long long size;                             /**< Délka souboru při otevření formuláře; -1 = nejde zjistit. */
    char name[PANEL_QD_NAME_UTF8_MAX];          /**< Jméno na disku (UTF-8). */
    char type[PANEL_QD_NUM_MAX];                /**< Typ souboru, 0 až 0FFh. */
    char start[PANEL_QD_NUM_MAX];               /**< Adresa uložení, 0 až 0FFFFh. */
    char exec[PANEL_QD_NUM_MAX];                /**< Adresa spuštění, 0 až 0FFFFh. */
    const char *error;                          /**< msgid chyby posledního zápisu, do další úpravy pole; NULL = žádná. Statická životnost. */
} st_PANEL_QD_RAW;


/**
 * @brief Rozpracovaný import MZT (RB5: vše, nebo nic).
 *
 * Kolize jmen se řeší předem nad pracovní kopií dokumentu: postupně se na ní
 * provádějí záznamy podle zvolených akcí, takže dotaz vidí i jména, která
 * přidal sám import. Dokument se změní až v panel_qd_mzt_commit().
 *
 * Invarianty: `rec.n` >= 1, `act` a `replaced` mají místo pro všechny záznamy
 * a soubory; záznamy před `pos` mají akci rozhodnutou a na `work` provedenou;
 * `asking` = záznam `pos` koliduje a čeká na panel_qd_mzt_choose().
 *
 * Vlastnictví: strukturu i všechny její buffery vlastní st_PANEL_QD_DLG::mzt;
 * alokuje ji panel_qd_mzt_begin(), uvolní panel_qd_mzt_commit(),
 * panel_qd_mzt_cancel() a panel_qd_dlg_release().
 */
typedef struct st_PANEL_QD_MZT {
    uint8_t *data;                              /**< Obsah souboru MZT. */
    uint32_t size;                              /**< Délka `data`. */
    st_MZDSK_QD_MZT rec;                        /**< Přenášené záznamy v `data`. */
    en_MZDSK_QD_ITEM *act;                      /**< Zvolená akce každého záznamu. */
    uint32_t revision;                          /**< Revize dokumentu při otevření MZT. */
    st_MZDSK_QD_DOC work;                       /**< Pracovní kopie dokumentu s už rozhodnutými záznamy. */
    uint32_t base;                              /**< Počet souborů před importem (další v `work` přidal import). */
    bool *replaced;                             /**< replaced[i] = soubor i (od 0, i < base) už tento import nahradil. */
    uint32_t pos;                               /**< První nerozhodnutý záznam; rec.n = vše rozhodnuto. */
    bool asking;                                /**< Záznam `pos` čeká na volbu uživatele. */
    bool can_replace;                           /**< Dotaz smí nabídnout Replace (jediný soubor toho jména a nezapsal ho import). */
    bool has_all;                               /**< Volba platí i pro další kolize (Apply to all). */
    en_MZDSK_QD_ITEM act_all;                   /**< Volba pro další kolize; platí jen s `has_all`. */
    uint8_t name[MZDSK_QD_NAME_SIZE];           /**< Jméno kolidujícího záznamu (Sharp MZ ASCII do 0Dh). */
} st_PANEL_QD_MZT;


/**
 * @brief Výsledek importu MZT (panel_qd_mzt_commit()).
 */
typedef struct st_PANEL_QD_MZT_RESULT {
    uint32_t total;                             /**< Počet přenášených záznamů MZT (bez hlaviček CMTSPEED). */
    uint32_t added;                             /**< Přidané soubory (i přejmenované). */
    uint32_t replaced;                          /**< Nahrazené soubory. */
    uint32_t skipped;                           /**< Záznamy vynechané volbou Skip. */
    uint32_t lost_comment;                      /**< Soubory, které přišly o konec komentáře MZF. */
    uint32_t skipped_speed;                     /**< Přeskočené hlavičky rychlosti CMTSPEED. */
    int failed_record;                          /**< Záznam, na kterém import skončil (od 1); 0 = chyba není u záznamu. */
    uint8_t failed_name[MZDSK_QD_NAME_SIZE];    /**< Jméno toho záznamu (Sharp MZ ASCII do 0Dh). */
    const char *reason;                         /**< msgid důvodu chyby; NULL při úspěchu. Statická životnost. */
} st_PANEL_QD_MZT_RESULT;


/**
 * @brief Stav dialogů panelu Directory Quick Disku.
 *
 * Součást st_PANEL_QD_DATA, takže každé okno má vlastní dialogy. Načtení
 * adresáře (panel_qd_load()) se stejnou revizí dokumentu stav zachová,
 * s jinou revizí ho vynuluje (index dialogu by mohl ukazovat na jiný soubor);
 * panel_qd_dlg_release() ho vynuluje vždy a uvolní rozpracovaný import MZT.
 *
 * Invarianty: `rename_index` je -1 nebo index do `files[]` platný v době
 * otevření dialogu.
 */
typedef struct st_PANEL_QD_DLG {
    bool pending_delete;                        /**< Potvrzení Delete je otevřené. */
    bool pending_rename;                        /**< Modál Rename je otevřený. */
    int rename_index;                           /**< Index přejmenovávaného souboru; -1 = žádný. */
    char rename_buf[PANEL_QD_NAME_UTF8_MAX];    /**< Nové jméno v modálu Rename (UTF-8). */
    const char *rename_error;                   /**< msgid chyby posledního zápisu Rename (panel_qd_rename_submit()); platí, dokud `rename_buf` je `rename_error_name`; NULL = žádná. Statická životnost. */
    char rename_error_name[PANEL_QD_NAME_UTF8_MAX]; /**< Jméno, se kterým Rename naposledy selhal (UTF-8). */
    st_PANEL_QD_PROPS props;                    /**< Formulář Properties. */
    st_PANEL_QD_ORDER order;                    /**< Modál Change order. */
    st_PANEL_QD_REPLACE replace;                /**< Potvrzení Replace. */
    st_PANEL_QD_RAW raw;                        /**< Formulář Put raw data. */
    st_PANEL_QD_MZT *mzt;                       /**< Rozpracovaný import MZT (vlastněný), nebo NULL. */
    bool mzt_apply_all;                         /**< Zaškrtávátko Apply to all v dotazu na kolizi importu MZT. */
    bool note_open;                             /**< Zpráva po importu nebo exportu MZT je otevřená. */
    const char *note_title;                     /**< msgid titulku zprávy. Statická životnost. */
    char note[PANEL_QD_NOTE_MAX];               /**< Přeložený text zprávy. */
} st_PANEL_QD_DLG;


/**
 * @brief Datový model panelu Directory Quick Disku.
 *
 * Invarianty (po panel_qd_load() s dokumentem):
 * - `files[0..file_count-1]` jsou položky výpisu v pořadí na disku, nejvýš
 *   PANEL_QD_MAX_FILES (`truncated` = výpis byl delší);
 * - `selected[i]` je true jen pro zobrazené řádky (`dir.visible[i]`), drží
 *   panel_qd_dir_update();
 * - `revision` je st_MZDSK_QD_DOC::revision v okamžiku naplnění; render
 *   model obnoví, když se liší.
 *
 * Vlastnictví: struktura nedrží ukazatele do dokumentu. Vlastní jen
 * rozpracovaný import `dlg.mzt` (uvolní ho panel_qd_dlg_release()), proto se
 * nesmí kopírovat, dokud import běží.
 */
typedef struct st_PANEL_QD_DATA {
    bool is_loaded;                             /**< Model je naplněný z dokumentu. */
    uint32_t revision;                          /**< Revize dokumentu při naplnění. */
    bool clean;                                 /**< Obraz je čistý (mzdsk_qd_doc_is_clean()), úpravy jsou povolené. */
    bool dir_ok;                                /**< Výpis jde otevřít (st_MZDSK_QD_DOC::dir_ok). */
    bool has_count;                             /**< Stopa začíná blokem s počtem (st_QD_LAYOUT::has_count). */
    uint32_t n_blocks;                          /**< Počet bloků rozboru stopy (i za rozsahem počtu). */
    uint32_t extra_blocks;                      /**< Bloky za rozsahem počtu, které nejsou vzorem po formátování (QD_BLOCK_PATTERN). */
    bool truncated;                             /**< Výpis měl víc než PANEL_QD_MAX_FILES položek. */
    int file_count;                             /**< Počet řádků v `files`. */
    st_PANEL_QD_FILE files[PANEL_QD_MAX_FILES]; /**< Soubory v pořadí na disku. */
    bool selected[PANEL_QD_MAX_FILES];          /**< Výběr (jen zobrazené řádky). */
    st_PANEL_DIR_STATE dir;                     /**< Filtr, viditelnost řádků a kotva výběru. */
    st_PANEL_QD_DLG dlg;                        /**< Stav dialogů. */
    st_PANEL_BULK_GET bulk_get;                 /**< Rozpracovaný hromadný Get; panel_qd_load() a panel_qd_dlg_release() ho ukončí. */
    bool name_jp;                               /**< Kódování jmen naposledy předané panel_qd_dir_update() je japonské (jména mimo panel, např. dotaz kolize v dragdrop.c); přežije panel_qd_load(). */
} st_PANEL_QD_DATA;


/**
 * @brief Naplní model z dokumentu Quick Disku.
 *
 * Zachová filtr, dočasný detail úzkého okna a `name_jp`; výběr, viditelnost
 * a kotvu vynuluje (viditelnost přepočte panel_qd_dir_update()). Stav dialogů
 * zachová, jen když model byl naplněný ze stejné revize dokumentu; při jiné
 * revizi (úprava mimo panel, např. přetažení nebo Put z jiného okna) dialogy
 * zavře jako panel_qd_dlg_release(), aby se nepoužily na zastaralý řádek.
 *
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument; NULL nebo bez dat = model bez souborů s `is_loaded` false
 *            (dialogy zůstanou).
 * @post Invarianty st_PANEL_QD_DATA; dokument se nemění.
 */
extern void panel_qd_load ( st_PANEL_QD_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Vynuluje stav dialogů panelu (session ztrácí nebo mění médium).
 *
 * @param d Model; NULL = nic.
 * @post Žádný dialog nečeká, `dlg.rename_index == -1`, `dlg.props.row == -1`,
 *       `dlg.replace.row == -1`, rozpracovaný import MZT je uvolněný.
 */
extern void panel_qd_dlg_release ( st_PANEL_QD_DATA *d );


/**
 * @brief Zjistí, zda kódování jmen používá japonskou sadu Sharp MZ ASCII.
 *
 * @param charset Režim kódování jmen (en_MZDSK_NAME_CHARSET, config.h), jako u FSMZ.
 * @return true pro režimy `*_JP_*` (UTF-8, ASCII, CG1, CG2).
 */
extern bool panel_qd_charset_jp ( int charset );


/**
 * @brief Počet znaků jména před zakončením 0Dh (nejvýš MZDSK_QD_NAME_MAX).
 *
 * @param name Pole jména, MZDSK_QD_NAME_SIZE bajtů.
 * @return 0 až MZDSK_QD_NAME_MAX.
 */
extern int panel_qd_name_len ( const uint8_t name[17] );


/**
 * @brief Jméno souboru v UTF-8 (mzdsk_qd_name_to_utf8()); vadná hlavička "?".
 *
 * @param f    Soubor.
 * @param jp   true = japonská sada.
 * @param out  Výstup; nesmí být NULL.
 * @param size Velikost @p out (> 0).
 */
extern void panel_qd_name_utf8 ( const st_PANEL_QD_FILE *f, bool jp, char *out, size_t size );


/**
 * @brief Přepočítá viditelnost řádků podle filtru jména a odvybere skryté.
 *
 * @param d       Model.
 * @param charset Režim kódování jmen (en_MZDSK_NAME_CHARSET); filtr porovnává jméno v UTF-8.
 * @post Vybrané řádky jsou podmnožinou zobrazených; `d->name_jp` odpovídá @p charset.
 */
extern void panel_qd_dir_update ( st_PANEL_QD_DATA *d, int charset );


/**
 * @brief Ukáže a vybere soubor podle jeho pořadí ve výpisu ("Show in Directory" z Track).
 *
 * Najde soubor s `files[i].index == file_index` (index položky výpisu
 * dokumentu, st_QD_DIR_ENTRY::index, jako vlastník bloku v modelu Track).
 * Vymaže filtr jména, přepočítá viditelnost (panel_qd_dir_update()),
 * vybere jen tento soubor (panel_dir_select_only(), kotva na něm)
 * a nastaví `dir.scroll_to_selected`, aby tabulka v příštím snímku
 * posunula řádek do pohledu.
 *
 * @param d          Model po panel_qd_load(); NULL = false.
 * @param file_index Pořadí souboru ve výpisu od 0.
 * @param charset    Režim kódování jmen (en_MZDSK_NAME_CHARSET) pro panel_qd_dir_update().
 * @return true = soubor nalezen a vybraný; false = soubor v modelu není
 *         (filtr, výběr ani příznak posunu se pak nemění).
 * @post Při true: `dir.filter` je prázdný, vybraný je právě nalezený řádek.
 */
extern bool panel_qd_reveal ( st_PANEL_QD_DATA *d, int file_index, int charset );


/**
 * @brief Text buňky tabulky.
 *
 * "#" od 1, typ "%02Xh", velikost dekadicky, adresy "%04Xh", bloky
 * "hlavička / tělo" (od 0, chybějící tělo "?"), stav panel_qd_status_text().
 * Pole hlavičky u položky s QD_DIR_F_HEADER_KIND jsou "?" (žádné domýšlení).
 *
 * @param d    Model.
 * @param row  Index řádku; mimo rozsah = prázdný text.
 * @param col  Sloupec (en_PANEL_QD_COL); mimo rozsah = prázdný text.
 * @param jp   Kódování jména (true = japonská sada).
 * @param buf  Výstup (UTF-8); nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_cell_text ( const st_PANEL_QD_DATA *d, int row, int col, bool jp, char *buf, size_t size );


/**
 * @brief Popisek jednoho příznaku položky výpisu (msgid).
 *
 * @param flag Jeden bit QD_DIR_F_*.
 * @return Statický msgid; neznámý bit "Unknown problem".
 */
extern const char *panel_qd_flag_msgid ( uint16_t flag );


/**
 * @brief Počet nastavených známých příznaků QD_DIR_F_* položky.
 *
 * @param flags Příznaky položky.
 * @return 0 = položka v pořádku.
 */
extern int panel_qd_flag_count ( uint16_t flags );


/**
 * @brief Text sloupce Status, přeložený při volání.
 *
 * "OK" bez příznaků; jinak popisek prvního příznaku v pořadí hodnot
 * QD_DIR_F_* a při více příznacích " (+N)".
 *
 * @param flags Příznaky položky.
 * @param buf   Výstup; nesmí být NULL.
 * @param size  Velikost @p buf (> 0).
 */
extern void panel_qd_status_text ( uint16_t flags, char *buf, size_t size );


/**
 * @brief Počet vybraných zobrazených souborů.
 * @param d Model.
 * @return Počet.
 */
extern int panel_qd_count_selected ( const st_PANEL_QD_DATA *d );


/**
 * @brief Zjistí, zda je akce dostupná, a případně důvod nedostupnosti.
 *
 * - Put: čistý obraz;
 * - Get: aspoň jeden vybraný soubor a žádný vybraný není poškozený (Get jde
 *   i nad obrazem s nálezy);
 * - Rename a Properties: čistý obraz a právě jeden vybraný soubor;
 * - Delete: čistý obraz a aspoň jeden vybraný soubor;
 * - Replace: jako Properties;
 * - Change order: čistý obraz, aspoň dva soubory a úplný výpis (`truncated` false);
 * - Put raw data a Import MZT: čistý obraz;
 * - Export MZT: jako Get;
 * - `busy`: nic.
 *
 * @param d      Model.
 * @param act    Akce (en_PANEL_QD_ACT).
 * @param busy   true = session je zaneprázdněná.
 * @param reason Výstup (smí být NULL): při false msgid důvodu pro bublinu
 *               (PANEL_QD_NOT_CLEAN_TIP, PANEL_DIR_BUSY_ACTION_TIP, poškozená
 *               položka), nebo NULL, když důvodem je jen výběr; při true NULL.
 * @return true = akci lze spustit.
 */
extern bool panel_qd_action_enabled ( const st_PANEL_QD_DATA *d, int act, bool busy, const char **reason );


/**
 * @brief Prázdný stav tabulky (nic se nezobrazuje).
 *
 * @param d Model po panel_qd_dir_update().
 * @return en_PANEL_QD_EMPTY.
 */
extern int panel_qd_empty_state ( const st_PANEL_QD_DATA *d );


/**
 * @brief Nepřeložený důvod chyby operace modelu Quick Disku pro chybový modál.
 *
 * MZDSK_QD_ERR_LIB s chybou knihovny QD_ERROR_NO_SPACE, QD_ERROR_LIMIT,
 * QD_ERROR_PROTECTED nebo QD_ERROR_ALLOC dá konkrétní text; ostatní
 * mzdisk_dlg_qd_res_reason().
 *
 * @param res     Výsledek operace.
 * @param lib_err Chyba knihovny (st_MZDSK_QD_DOC::lib_err po neúspěšné úpravě).
 * @return Statický msgid, nikdy NULL.
 */
extern const char *panel_qd_res_reason ( en_MZDSK_QD_RES res, en_QD_ERROR lib_err );


/**
 * @brief Režim kolize jmen pro cíl Quick Disk: platí režim z nastavení beze změny.
 *
 * Od etapy B má Quick Disk Overwrite jako Replace: obsah souboru se nahradí
 * na místě, jméno a pořadí zůstanou (RB2). Co režim sám neurčuje, řeší
 * dragdrop.c: soubor zapsaný touž dávkou se nepřepíše (uloží se ~N) a při
 * více souborech kolidujícího jména se i Overwrite zeptá, bez volby Replace.
 *
 * @param mode en_MZDSK_EXPORT_DUP_MODE.
 * @return @p mode.
 */
extern int panel_qd_dup_mode ( int mode );


/**
 * @brief Přidá soubor MZF ze souboru v počítači za poslední soubor (Put, QD_CONV_PLAIN).
 *
 * Načte MZF (mzf_load() nad paměťovým handlerem souboru) a zapíše ho
 * mzdsk_qd_put_mzf() s typem beze změny. Jméno na disku je jméno z hlavičky
 * MZF (bajty do první 0Dh); s @p auto_rename první volné "jméno~N"
 * (mzdsk_qd_name_auto_rename()), když jméno z MZF na disku už je.
 *
 * @param doc         Dokument (čistý obraz).
 * @param mzf_path    Cesta k MZF.
 * @param auto_rename true = při kolizi jména zapsat pod jménem s ~N.
 * @param name_utf8   Výstup (smí být NULL): jméno z MZF v UTF-8 (evropská sada), i při chybě, pokud šlo MZF načíst.
 * @param name_size   Velikost @p name_utf8.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_IO (MZF nejde načíst); MZDSK_QD_ERR_EXISTS
 *         (kolize bez @p auto_rename); chyby mzdsk_qd_put_mzf()
 *         a mzdsk_qd_name_auto_rename().
 * @post Při chybě je dokument beze změny (mzdsk_qd_put_mzf()).
 */
extern en_MZDSK_QD_RES panel_qd_put_mzf_file ( st_MZDSK_QD_DOC *doc, const char *mzf_path, bool auto_rename,
                                               char *name_utf8, size_t name_size );


/**
 * @brief Uloží soubor jako MZF do počítače (Get).
 *
 * Převod mzdsk_qd_get_mzf() (bajty 12h a 13h se ztratí, komentář MZF = 38 B
 * z QD a nuly), zápis mzdsk_qd_get_to_file(): jedinečný dočasný soubor vedle
 * cíle vytvořený výhradně (`<cíl>.qdtmp`, při obsazeném jménu `<cíl>.qdtmp-N`)
 * a nahrazení cíle. Existující cíl zůstane až do úspěchu beze změny a cizí
 * soubor jménem `<cíl>.qdtmp` se nepřepíše ani nesmaže. Cesta je v UTF-8.
 * Používá ji Get adresáře QD i přetažení z QD na disketu (dragdrop.c).
 *
 * @param doc   Dokument s výpisem (i obraz s nálezy).
 * @param index Pořadí souboru od 0.
 * @param path  Cílová cesta.
 * @return MZDSK_QD_OK; chyby mzdsk_qd_get_mzf(); MZDSK_QD_ERR_IO při chybě zápisu.
 */
extern en_MZDSK_QD_RES panel_qd_get_file ( const st_MZDSK_QD_DOC *doc, uint32_t index, const char *path );


/**
 * @brief Get z adresáře do zvoleného souboru: panel_qd_get_file(), jen když cíl není soubor žádného okna (RB7).
 *
 * Kontrolu proti oknům dělá volající těsně před voláním
 * (mzdisk_session_check_target()), rozhodnutí podle výsledku patří sem.
 *
 * @param doc    Dokument s výpisem (i obraz s nálezy).
 * @param index  Pořadí souboru od 0.
 * @param target Výsledek mzdisk_session_check_target() pro @p path těsně před voláním.
 * @param path   Cílová cesta (UTF-8).
 * @return MZDSK_QD_ERR_SAME_PATH = cíl je soubor některého okna, nic se
 *         nezapsalo; jinak výsledek panel_qd_get_file().
 */
extern en_MZDSK_QD_RES panel_qd_get_file_checked ( const st_MZDSK_QD_DOC *doc, uint32_t index, en_MZDISK_TARGET target,
                                                   const char *path );


/**
 * @brief Jméno souboru v počítači pro Get: "<jméno>.mzf".
 *
 * Jméno v UTF-8 bez znaků, které nejdou použít ve jménu souboru
 * (`/ \ : * ? " < > |` a řídicí znaky nahradí `_`), bez koncových mezer;
 * prázdné jméno dá "file<N>.mzf" (N = pořadí od 1).
 *
 * @param f    Soubor.
 * @param jp   true = japonská sada.
 * @param out  Výstup; nesmí být NULL.
 * @param size Velikost @p out (> 0).
 */
extern void panel_qd_host_file_name ( const st_PANEL_QD_FILE *f, bool jp, char *out, size_t size );


/**
 * @brief Důvod, proč jméno nejde zapsat (validace modálu Rename a pole Name v Properties).
 *
 * @param utf8 Jméno v UTF-8.
 * @param jp   true = japonská sada.
 * @return NULL = jméno jde zapsat (mzdsk_qd_name_from_utf8()); jinak msgid.
 */
extern const char *panel_qd_name_invalid_reason ( const char *utf8, bool jp );


/**
 * @brief Přejmenuje soubor a ponechá ho vybraný.
 *
 * Po úspěchu model znovu načte a vybere tentýž řádek podle čísla (pořadí se
 * přejmenováním nemění), je-li ho filtr vidět.
 *
 * @param d       Model.
 * @param doc     Dokument (čistý).
 * @param row     Index souboru.
 * @param utf8    Nové jméno v UTF-8.
 * @param charset Režim kódování jmen (en_MZDSK_NAME_CHARSET).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_INDEX; MZDSK_QD_ERR_NAME; chyby mzdsk_qd_rename().
 * @post Při chybě je dokument i model beze změny.
 */
extern en_MZDSK_QD_RES panel_qd_rename ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, int row, const char *utf8,
                                         int charset );


/**
 * @brief Otevře modál Rename pro jeden soubor (výchozí jméno, bez staré chyby).
 *
 * @param d    Model.
 * @param row  Index souboru.
 * @param jp   true = japonská sada (jméno v `rename_buf`).
 * @return true = modál se otevře; false = neplatný řádek.
 * @post Při úspěchu `pending_rename`, `rename_index == row`, `rename_buf` je
 *       současné jméno, `rename_error` NULL.
 */
extern bool panel_qd_rename_open ( st_PANEL_QD_DATA *d, int row, bool jp );


/**
 * @brief Potvrdí modál Rename: přejmenuje soubor `rename_index` na `rename_buf` (panel_qd_rename()).
 *
 * Úspěch modál uzavře (`pending_rename` false, `rename_index` -1, chyba
 * smazaná). Při chybě modál zůstane otevřený se jménem v `rename_buf`
 * a chybou `rename_error` (panel_qd_res_reason(), u neplatného jména
 * panel_qd_name_invalid_reason()), kterou ukáže panel_qd_rename_error().
 *
 * @param d       Model s otevřeným modálem Rename.
 * @param doc     Dokument (čistý).
 * @param charset Režim kódování jmen (en_MZDSK_NAME_CHARSET).
 * @return Výsledek panel_qd_rename().
 * @post Při chybě je dokument i model souborů beze změny, `pending_rename` true.
 */
extern en_MZDSK_QD_RES panel_qd_rename_submit ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, int charset );


/**
 * @brief Chyba pro modál Rename: validace jména, jinak chyba posledního zápisu, dokud se jméno nezměnilo.
 *
 * @param d  Model.
 * @param jp true = japonská sada.
 * @return msgid nebo NULL (OK povolené).
 */
extern const char *panel_qd_rename_error ( const st_PANEL_QD_DATA *d, bool jp );


/**
 * @brief Chyba pro formulář Properties: validace (panel_qd_props_invalid_reason()), jinak `props.error`.
 *
 * @param d Model.
 * @return msgid nebo NULL.
 */
extern const char *panel_qd_props_error ( const st_PANEL_QD_DATA *d );


/**
 * @brief Smaže vybrané zobrazené soubory jednou operací a vybere nejbližší přeživší.
 *
 * Po úspěchu model znovu načte a vybere soubor, který zaujal místo prvního
 * smazaného (u smazání konce seznamu poslední zbylý); není-li vidět, nejbližší
 * zobrazený za ním, jinak před ním.
 *
 * @param d       Model (výběr je podmnožinou zobrazených).
 * @param doc     Dokument (čistý).
 * @param charset Režim kódování jmen (filtr).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_INDEX bez výběru; chyby mzdsk_qd_delete().
 * @post Při chybě je dokument i model (včetně výběru) beze změny.
 */
extern en_MZDSK_QD_RES panel_qd_delete_selected ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, int charset );


/**
 * @brief Zjistí, zda pole Properties jde upravit.
 *
 * @param field Pole (en_PANEL_QD_PROP).
 * @return true pro Name, Type, Start, Exec a Comment; false pro Size a Extra (i mimo rozsah).
 */
extern bool panel_qd_prop_editable ( int field );


/**
 * @brief Otevře formulář Properties nad souborem (hodnoty z hlavičky).
 *
 * @param d       Model.
 * @param row     Index souboru (bez QD_DIR_F_HEADER_KIND).
 * @param charset Režim kódování jmen a komentáře.
 * @return true = formulář je otevřený; false pro neplatný řádek nebo vadnou hlavičku.
 */
extern bool panel_qd_props_open ( st_PANEL_QD_DATA *d, int row, int charset );


/**
 * @brief Důvod, proč formulář Properties nejde použít (validace).
 *
 * @param d Model s otevřeným formulářem.
 * @return NULL = hodnoty jdou zapsat; jinak msgid (jméno, typ nad FFh,
 *         adresa nad FFFFh, komentář s nepovoleným znakem nebo delší než 38 znaků).
 */
extern const char *panel_qd_props_invalid_reason ( const st_PANEL_QD_DATA *d );


/**
 * @brief Zjistí, zda se hodnoty formuláře Properties liší od hlavičky.
 * @param d Model s otevřeným formulářem.
 * @return true = je co zapsat.
 */
extern bool panel_qd_props_changed ( const st_PANEL_QD_DATA *d );


/**
 * @brief Zapíše formulář Properties do hlavičky souboru (mzdsk_qd_set_header()).
 *
 * Velikost (`fsize`) a bajty `extra` se berou z hlavičky souboru, ne
 * z formuláře; nezměněný komentář se nepřekóduje (bajty zůstanou), změněný
 * se zapíše v Sharp MZ ASCII a zbytek 38 B se doplní bajty 00h. Výplň 00h je
 * volba mzdisku [neověřeno]: vědomostní báze bajt výplně komentáře neurčuje
 * (uvádí jen 38 B komentáře v hlavičce QD a že monitor QS komentář nevyplňuje).
 * Po úspěchu model znovu načte, soubor zůstane vybraný a formulář se zavře.
 *
 * @param d   Model s otevřeným formulářem.
 * @param doc Dokument (čistý).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_INDEX (formulář bez souboru);
 *         MZDSK_QD_ERR_NAME (neplatné hodnoty, panel_qd_props_invalid_reason());
 *         chyby mzdsk_qd_set_header().
 * @post Při chybě je dokument beze změny a formulář zůstane otevřený (`open`
 *       true, i když ho modál při potvrzení zavřel); chyba knihovny se uloží
 *       do `props.error` (panel_qd_res_reason()), chyba validace ne (tu hlásí
 *       panel_qd_props_invalid_reason()).
 */
extern en_MZDSK_QD_RES panel_qd_props_apply ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc );


/**
 * @brief Nahradí v dokumentu obsah souboru tělem a hlavičkou z MZF, jméno a pořadí zůstanou (RB2).
 *
 * Hlavička (typ, adresy, komentář) se bere z MZF jako při Put
 * (mzdsk_qd_replace_mzf(), QD_CONV_PLAIN), jméno v MZF se nepoužije.
 * Model panelu nemění (používá ji i přetažení a Put, dragdrop.c).
 *
 * @param doc   Dokument (čistý).
 * @param index Pořadí souboru na disku od 0.
 * @param path  Cesta k MZF (UTF-8).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_IO (MZF nejde načíst); chyby mzdsk_qd_replace_mzf().
 * @post Při chybě je dokument beze změny.
 */
extern en_MZDSK_QD_RES panel_qd_replace_mzf ( st_MZDSK_QD_DOC *doc, uint32_t index, const char *path );


/**
 * @brief Replace v adresáři: panel_qd_replace_mzf() a nové načtení modelu.
 *
 * Nahrazený soubor zůstane po úspěchu vybraný.
 *
 * @param d     Model.
 * @param doc   Dokument (čistý).
 * @param index Pořadí souboru na disku od 0 (rozhoduje index, ne jméno: jmen může být víc stejných).
 * @param path  Cesta k MZF (UTF-8).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_IO (MZF nejde načíst); chyby mzdsk_qd_replace_mzf().
 * @post Při chybě je dokument i model beze změny.
 */
extern en_MZDSK_QD_RES panel_qd_replace_file ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, uint32_t index,
                                               const char *path );


/**
 * @brief Připraví potvrzení Replace pro soubor `dlg.replace.row`: ověří MZF a zjistí novou délku.
 *
 * @param d    Model; `dlg.replace.row` je nahrazovaný soubor.
 * @param path Cesta k MZF (UTF-8).
 * @return MZDSK_QD_OK = potvrzení je otevřené; MZDSK_QD_ERR_INDEX (neplatný řádek);
 *         MZDSK_QD_ERR_IO (MZF nejde načíst nebo cesta je moc dlouhá).
 */
extern en_MZDSK_QD_RES panel_qd_replace_prepare ( st_PANEL_QD_DATA *d, const char *path );


/**
 * @brief Věta pod dotazem na kolizi jména s cílem Quick Disk (přetažení, Put i Import MZT).
 * @param can_replace true = dotaz nabízí Replace (jediný soubor toho jména).
 * @return Přeložený text se životností katalogu překladů.
 */
extern const char *panel_qd_exists_note ( bool can_replace );


/**
 * @brief Otevře modál Change order se současným pořadím všech souborů.
 *
 * Vybraná bude pozice jediného vybraného souboru adresáře, jinak první.
 *
 * @param d Model.
 * @return true = modál je otevřený; false, když Change order není povolené
 *         (panel_qd_action_enabled()).
 */
extern bool panel_qd_order_open ( st_PANEL_QD_DATA *d );


/**
 * @brief Posune vybraný soubor v rozpracovaném pořadí; výběr jde s ním.
 *
 * @param d     Model s otevřeným modálem.
 * @param delta O kolik pozic (záporné = nahoru); na kraji seznamu se zastaví.
 * @return true = pořadí se změnilo.
 * @post Chyba posledního zápisu je při změně smazaná.
 */
extern bool panel_qd_order_move ( st_PANEL_QD_DATA *d, int delta );


/**
 * @brief Zjistí, zda se rozpracované pořadí liší od pořadí na disku (Apply povolené).
 * @param d Model.
 * @return true = je co zapsat.
 */
extern bool panel_qd_order_changed ( const st_PANEL_QD_DATA *d );


/**
 * @brief Zapíše rozpracované pořadí na disk (mzdsk_qd_reorder()) a modál zavře.
 *
 * Výběr a kotva adresáře jdou za svými soubory.
 *
 * @param d   Model s otevřeným modálem.
 * @param doc Dokument (čistý).
 * @return MZDSK_QD_OK (bez změny pořadí se dokument nemění); MZDSK_QD_ERR_INDEX
 *         (modál není otevřený nebo neodpovídá modelu); chyby mzdsk_qd_reorder().
 * @post Při chybě je dokument beze změny a modál zůstane otevřený s důvodem
 *       v `dlg.order.error`.
 */
extern en_MZDSK_QD_RES panel_qd_order_apply ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc );


/**
 * @brief Převede text čísla: dekadicky, nebo hexadecimálně s předponou 0x či příponou h.
 *
 * Mezery na krajích se přeskočí. Záporné číslo, jiné znaky, prázdný text
 * a hodnota nad @p max se odmítnou.
 *
 * @param text Text.
 * @param max  Nejvyšší přípustná hodnota.
 * @param out  Výstup (smí být NULL); při chybě beze změny.
 * @return true = platné číslo.
 */
extern bool panel_qd_parse_number ( const char *text, uint32_t max, uint32_t *out );


/**
 * @brief Důvod, proč vstupy Put raw data nejdou použít.
 *
 * @param name  Jméno v UTF-8.
 * @param jp    true = japonská sada jména.
 * @param type  Typ (panel_qd_parse_number(), nejvýš 0FFh).
 * @param start Adresa uložení (nejvýš 0FFFFh).
 * @param exec  Adresa spuštění (nejvýš 0FFFFh).
 * @param size  Délka dat v bajtech; záporná = soubor nejde číst.
 * @return NULL = vstupy jsou platné; jinak msgid.
 */
extern const char *panel_qd_put_raw_invalid_reason ( const char *name, bool jp, const char *type, const char *start,
                                                     const char *exec, long long size );


/**
 * @brief Přidá za poslední soubor obsah libovolného souboru s hlavičkou podle zadání (RB6).
 *
 * Jméno se převádí v sadě naposledy zobrazeného adresáře (`name_jp`). Po
 * úspěchu model znovu načte a nový soubor vybere (je-li ho filtr vidět).
 *
 * @param d     Model.
 * @param doc   Dokument (čistý).
 * @param path  Cesta k datům (UTF-8), nejvýš PANEL_QD_RAW_MAX bajtů.
 * @param name  Jméno v UTF-8.
 * @param type  Typ (text čísla).
 * @param start Adresa uložení (text čísla).
 * @param exec  Adresa spuštění (text čísla).
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NAME (neplatné jméno nebo číslo, viz
 *         panel_qd_put_raw_invalid_reason()); MZDSK_QD_ERR_LIMIT (delší data);
 *         MZDSK_QD_ERR_IO (soubor nejde číst); chyby mzdsk_qd_put_raw().
 * @post Při chybě je dokument i model beze změny.
 */
extern en_MZDSK_QD_RES panel_qd_put_raw ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc, const char *path,
                                          const char *name, const char *type, const char *start, const char *exec );


/**
 * @brief Otevře formulář Put raw data s výchozími hodnotami (typ 01h, adresy 1200h, jméno podle souboru).
 *
 * Výchozí jméno je jméno souboru v počítači bez přípony, zkrácené na
 * MZDSK_QD_NAME_MAX znaků; když ho Sharp MZ ASCII nemá, zůstane prázdné.
 *
 * @param d    Model.
 * @param path Cesta k datům (UTF-8).
 * @return true = formulář je otevřený; false = cesta je prázdná nebo moc dlouhá.
 */
extern bool panel_qd_raw_open ( st_PANEL_QD_DATA *d, const char *path );


/**
 * @brief Chyba formuláře Put raw data: neplatné vstupy, jinak chyba posledního zápisu.
 * @param d Model.
 * @return msgid nebo NULL (Put povolené).
 */
extern const char *panel_qd_raw_error ( const st_PANEL_QD_DATA *d );


/**
 * @brief Potvrdí formulář Put raw data (panel_qd_put_raw() s hodnotami formuláře).
 *
 * @param d   Model s otevřeným formulářem.
 * @param doc Dokument (čistý).
 * @return Výsledek panel_qd_put_raw().
 * @post Úspěch formulář zavře; při chybě zůstane otevřený s hodnotami
 *       a důvodem v `dlg.raw.error`.
 */
extern en_MZDSK_QD_RES panel_qd_raw_submit ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc );


/**
 * @brief Zapíše vybrané zobrazené soubory do jednoho MZT v pořadí disku (mzdsk_qd_export_mzt()).
 *
 * @param d          Model.
 * @param doc        Dokument (i obraz s nálezy).
 * @param target     Výsledek mzdisk_session_check_target() pro @p path těsně před voláním.
 * @param path       Cíl (UTF-8); existující soubor se nahradí, o přepsání rozhoduje volající.
 * @param n_files    Výstup (smí být NULL): počet zapsaných souborů, při chybě 0.
 * @param lost_extra Výstup (smí být NULL): soubory s nenulovým bajtem 12h nebo 13h, který MZF nepřenese.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_SAME_PATH (cíl je soubor některého okna, nic se nezapsalo);
 *         MZDSK_QD_ERR_INDEX bez výběru; chyby mzdsk_qd_export_mzt().
 */
extern en_MZDSK_QD_RES panel_qd_export_mzt ( const st_PANEL_QD_DATA *d, const st_MZDSK_QD_DOC *doc,
                                             en_MZDISK_TARGET target, const char *path, uint32_t *n_files,
                                             uint32_t *lost_extra );


/**
 * @brief Jméno souboru v počítači pro Export MZT.
 *
 * Jediný vybraný soubor: jeho jméno (jako panel_qd_host_file_name()), víc
 * souborů: jméno obrazu disku bez přípony; vždy s příponou ".mzt".
 *
 * @param d          Model.
 * @param image_path Cesta k obrazu (UTF-8); NULL nebo prázdná = "files.mzt".
 * @param out        Výstup; nesmí být NULL.
 * @param size       Velikost @p out (> 0).
 */
extern void panel_qd_mzt_file_name ( const st_PANEL_QD_DATA *d, const char *image_path, char *out, size_t size );


/**
 * @brief Spočítá soubory daného jména na disku (porovnání jako qd_dir_find(): do 0Dh, bez poškozených hlaviček).
 *
 * @param doc   Dokument.
 * @param name  Jméno v Sharp MZ ASCII ukončené 0Dh (nejvýš 17 bajtů).
 * @param first Výstup (smí být NULL): pořadí prvního takového souboru od 0; bez shody beze změny.
 * @return Počet souborů (0 i při neplatném výpisu nebo NULL argumentu).
 */
extern int panel_qd_name_matches ( const st_MZDSK_QD_DOC *doc, const uint8_t *name, uint32_t *first );


/**
 * @brief Načte MZT a připraví jeho import; dokument se nemění.
 *
 * Dřívější rozpracovaný import se zahodí. Dál volající opakuje
 * panel_qd_mzt_next_collision() a panel_qd_mzt_choose() a nakonec volá
 * panel_qd_mzt_commit() nebo panel_qd_mzt_cancel().
 *
 * @param d    Model.
 * @param doc  Dokument (čistý).
 * @param path Cesta k MZT (UTF-8), nejvýš MZDSK_QD_LOAD_MAX bajtů.
 * @return MZDSK_QD_OK; MZDSK_QD_ERR_NOT_CLEAN; MZDSK_QD_ERR_IO;
 *         MZDSK_QD_ERR_LIMIT; MZDSK_QD_ERR_FORMAT (není platné MZT);
 *         MZDSK_QD_ERR_LIB (nedostatek paměti, NULL argument).
 * @post Při chybě `dlg.mzt` je NULL.
 */
extern en_MZDSK_QD_RES panel_qd_mzt_begin ( st_PANEL_QD_DATA *d, const st_MZDSK_QD_DOC *doc, const char *path );


/**
 * @brief Najde další záznam MZT, u kterého musí rozhodnout uživatel.
 *
 * Záznamy bez kolize a kolize řešené volbou pro všechny se rozhodnou samy.
 * Replace pro všechny nikdy nepřepíše soubor, který zapsal sám import
 * (přidá se jako ~N), a při více souborech kolidujícího jména se zeptá
 * znovu, bez Replace (RB2). Když některý záznam nejde provést z jiného
 * důvodu (málo místa), už se neptá: chybu ohlásí panel_qd_mzt_commit().
 *
 * @param d Model s rozpracovaným importem.
 * @return true = čeká volba pro záznam `dlg.mzt->pos` (`name`, `can_replace`);
 *         false = vše je rozhodnuto (nebo import neběží).
 * @post Dokument se nemění. Opakované volání bez volby vrací totéž.
 */
extern bool panel_qd_mzt_next_collision ( st_PANEL_QD_DATA *d );


/**
 * @brief Zvolí akci pro záznam, na který se ptá panel_qd_mzt_next_collision().
 *
 * @param d         Model s čekajícím dotazem.
 * @param act       MZDSK_QD_ITEM_SKIP, MZDSK_QD_ITEM_RENAME nebo MZDSK_QD_ITEM_REPLACE.
 * @param apply_all true = platí i pro další kolize tohoto importu.
 * @return true = volba přijatá; false = žádný dotaz nečeká, neplatná akce,
 *         nebo Replace bez `can_replace` (dotaz čeká dál).
 */
extern bool panel_qd_mzt_choose ( st_PANEL_QD_DATA *d, en_MZDSK_QD_ITEM act, bool apply_all );


/**
 * @brief Provede import MZT jednou úpravou: vše, nebo nic (mzdsk_qd_put_mzt()).
 *
 * Když se dokument od panel_qd_mzt_begin() změnil (jiná revize), import se
 * odmítne. Po úspěchu se změnou se model znovu načte (výběr zmizí).
 *
 * @param d   Model.
 * @param doc Dokument.
 * @param out Výsledek (nesmí být NULL); při chybě jsou počty kromě `total` 0.
 * @return MZDSK_QD_OK (samé Skip dokument ani revizi nemění);
 *         MZDSK_QD_ERR_VERIFY s vlastním `out->reason` (jiná revize);
 *         MZDSK_QD_ERR_LIB (import neběží); chyby mzdsk_qd_put_mzt().
 * @post Rozpracovaný import je uvolněný; při chybě je dokument beze změny.
 */
extern en_MZDSK_QD_RES panel_qd_mzt_commit ( st_PANEL_QD_DATA *d, st_MZDSK_QD_DOC *doc,
                                             st_PANEL_QD_MZT_RESULT *out );


/**
 * @brief Zahodí rozpracovaný import MZT (Cancel v dotazu); dokument se nemění.
 * @param d Model; bez importu nebo NULL = nic.
 */
extern void panel_qd_mzt_cancel ( st_PANEL_QD_DATA *d );


/**
 * @brief Připraví zprávu po importu MZT (přeskočené CMTSPEED, zkrácené komentáře).
 *
 * @param d Model.
 * @param r Výsledek úspěšného importu.
 * @post `dlg.note_open` je true, jen když je co hlásit; text je přeložený.
 */
extern void panel_qd_note_import ( st_PANEL_QD_DATA *d, const st_PANEL_QD_MZT_RESULT *r );


/**
 * @brief Připraví zprávu po exportu MZT (bajty 12h a 13h hlavičky, které MZF nepřenese).
 *
 * @param d          Model.
 * @param lost_extra Počet souborů z panel_qd_export_mzt(); 0 = zpráva se neotevře.
 */
extern void panel_qd_note_export ( st_PANEL_QD_DATA *d, uint32_t lost_extra );


/**
 * @brief Text souhrnného řádku pod tabulkou z modelu Info (volné místo), přeložený při volání.
 *
 * "Free: N B, Largest next file: N B, Files left: N" a při mezi chráněným
 * blokem ", Limited by block #N" (texty panel_qd_info_space_*()); bez
 * platného místa "Free: Unknown".
 *
 * @param info Model Info Quick Disku; NULL nebo nenačtený = prázdný text.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_summary_text ( const st_PANEL_QD_INFO_DATA *info, char *buf, size_t size );


/**
 * @brief Které sloupce skrýt v úzké tabulce (méně důležité nejdřív).
 *
 * Pořadí skrývání: Blocks, Exec, Start. Sloupec se skryje, dokud se pevné
 * sloupce se sloupcem jména (nejméně @p name_min) nevejdou do @p table_w.
 *
 * @param table_w  Šířka tabulky.
 * @param fixed_w  Šířky pevných sloupců včetně odsazení buněk, indexované
 *                 en_PANEL_QD_COL (hodnota u PANEL_QD_COL_NAME se ignoruje).
 * @param other_w  Šířka ostatních pevných částí (sloupec zaškrtávátek).
 * @param name_min Nejmenší šířka sloupce jména.
 * @return Bitová maska skrytých sloupců (bit = 1 << en_PANEL_QD_COL).
 */
extern unsigned panel_qd_hidden_columns ( float table_w, const float *fixed_w, float other_w, float name_min );


/**
 * @brief Text komentáře hlavičky v UTF-8 (do prvního bajtu pod 20h).
 *
 * @param cmnt Komentář, QD_HEADER_CMNT_SIZE bajtů.
 * @param jp   true = japonská sada.
 * @param out  Výstup; nesmí být NULL.
 * @param size Velikost @p out (> 0).
 */
extern void panel_qd_comment_utf8 ( const uint8_t *cmnt, bool jp, char *out, size_t size );


/**
 * @brief Převede komentář z UTF-8 do 38 B Sharp MZ ASCII (zbytek doplní bajty 00h, výplň [neověřeno]).
 *
 * Bajt výplně je volba mzdisku: vědomostní báze ho neurčuje (jen 38 B
 * komentáře v hlavičce QD; monitor QS komentář nevyplňuje) [neověřeno].
 *
 * @param utf8 Komentář v UTF-8 (může být prázdný).
 * @param jp   true = japonská sada.
 * @param out  Výstup, QD_HEADER_CMNT_SIZE bajtů; při chybě beze změny.
 * @return true; false pro znak mimo Sharp MZ ASCII, řídicí znak (pod 20h),
 *         neplatné UTF-8 nebo víc než QD_HEADER_CMNT_SIZE znaků.
 */
extern bool panel_qd_comment_from_utf8 ( const char *utf8, bool jp, uint8_t *out );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_QD_H */
