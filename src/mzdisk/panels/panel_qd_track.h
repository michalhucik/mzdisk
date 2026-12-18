/**
 * @file panel_qd_track.h
 * @brief Panel Track pro Quick Disk: model mapy stopy, tabulky bloků, výběru a zvětšení (čisté C).
 *
 * Track ukazuje jednu stopu obrazu Quick Disku tak, jak ji čte mechanika:
 * bloky v pořadí čtení na vodorovné ose od 0 do skutečné délky stopy,
 * úseky mimo bloky (mezery, zbytek vzoru, neznámá data, konec zápisu),
 * rozsah počtu a chráněné bloky. Zadání a referenční vizuál:
 * `devdocs/quick-disk/concepts/track.spec.md` (v2). Panel je jen pro čtení.
 *
 * Model se počítá z dokumentu (st_MZDSK_QD_DOC) jen při změně obsahu:
 * klíč tvoří ukazatel dokumentu, ukazatel a délka dat obrazu a revize
 * (panel_qd_track_load()). Rozbor stopy dělá model sám (qd_layout_scan()),
 * protože výpis dokumentu (`doc->dir.layout`) platí jen s `dir_ok`;
 * vlastníky bloků bere z výpisu (`doc->dir.entries`), pokud jde otevřít.
 *
 * Úseky mimo bloky dělí model po bajtech: 00h a 16h jsou mezera, známé
 * bajty vzoru (pravidla R3, R-C, R-D a R-K 2) zbytek vzoru, známý zbytek
 * zápisu (R-K 1, R-L) ostatní data, neznámé bajty neznámá data; nuly za
 * posledním nenulovým bajtem stopy jsou konec zápisu (End). Třídu bajtu dává
 * knihovna (mzdsk_qd_outside_classes(), stejná implementace jako
 * mzdsk_qd_unknown_bytes() pro nález Unknown data), panel pravidla nekopíruje.
 *
 * Barvy mapy (PANEL_QD_TRACK_COL_*) nejsou tokeny uikit, jsou doslova ze
 * zadání ve tvaru 0xRRGGBB; barvy souborů bere render z palety Block Map
 * (panel_map_palette, pravidlo R4: soubor i začíná na barvě i % 8).
 *
 * Popisky druhů bloků, konců, oblastí a úseků jsou anglické msgid (N_()).
 * Texty buněk a detailu (panel_qd_track_cell(), panel_qd_track_owner_text(),
 * panel_qd_track_detail()) skládá model už přeložené přes _(), protože je
 * render volá při kreslení každý snímek; jen msgid do modelu neukládá.
 *
 * Architektura panel-split:
 *   panel_qd_track.h/.c          - model (testy test_gui_panel_qd_track)
 *   panel_qd_track_imgui.cpp/.h  - render mapy, tabulky a detailu přes ImGui
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_QD_TRACK_H
#define MZDISK_PANEL_QD_TRACK_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "libs/qd/qd.h"
#include "libs/mzdsk_qd/mzdsk_qd.h"


/** @name Barvy mapy stopy (0xRRGGBB, track.spec.md oddíl Mapa stopy)
 *  @{ */
#define PANEL_QD_TRACK_COL_GAP          0x363A3Fu   /**< Mezera a vedení stopy (plná výplň). */
#define PANEL_QD_TRACK_COL_SYNC         0x696E77u   /**< Synchronizace 16h a značka. */
#define PANEL_QD_TRACK_COL_COUNT        0x8B9099u   /**< Blok s počtem (jako Directory v Block Map). */
#define PANEL_QD_TRACK_COL_HEADER       0xC2C6CCu   /**< Hlavička souboru (jako Metadata v Block Map). */
#define PANEL_QD_TRACK_COL_OTHER        0x777B84u   /**< Ostatní data (Kind Data a Raw, tělo bez vlastníka). */
#define PANEL_QD_TRACK_COL_PATTERN      0x4A4F57u   /**< Čáry šrafy vzoru. */
#define PANEL_QD_TRACK_COL_PATTERN_BG   0x18191Bu   /**< Podklad šrafy vzoru. */
#define PANEL_QD_TRACK_COL_UNKNOWN      0xFFC53Du   /**< Neznámé bajty mimo bloky (jediný jantarový prvek mapy). */
#define PANEL_QD_TRACK_COL_END          0x696E77u   /**< Čára konce zápisu a obrys vzorku End. */
#define PANEL_QD_TRACK_COL_FRAME        0x696E77u   /**< Rám pásu (3,68:1 proti pozadí). */
#define PANEL_QD_TRACK_COL_BRACKET      0xB0B4BAu   /**< Závorka rozsahu počtu. */
#define PANEL_QD_TRACK_COL_PROTECTED    0xFFC53Du   /**< Přerušovaný obrys a značka chráněného bloku. */
#define PANEL_QD_TRACK_COL_SEL_OUTER    0xEDEEF0u   /**< Vnější rámeček výběru (jako Block Map). */
#define PANEL_QD_TRACK_COL_SEL_INNER    0x111113u   /**< Vnitřní rámeček výběru. */
#define PANEL_QD_TRACK_COL_HOVER        0xEDEEF0u   /**< Rámeček bloku pod ukazatelem. */
#define PANEL_QD_TRACK_COL_TEXT_DARK    0x111113u   /**< Číslo bloku na světlé výplni a barvách palety. */
#define PANEL_QD_TRACK_COL_TEXT_LIGHT   0xEDEEF0u   /**< Číslo bloku na šrafě vzoru (Pattern). */
#define PANEL_QD_TRACK_COL_TEXT_ON_OTHER 0x000000u  /**< Číslo bloku na výplni Other data (4,95:1 proti 0x777B84; kritik Track N3). */
/** @} */

/** @brief Šířka plochy obsahu v logických px, pod kterou se detail přesune pod tabulku (K04). */
#define PANEL_QD_TRACK_NARROW_BELOW 700.0f

/** @brief Nejmenší počet řádků tabulky v úzkém panelu (bez záhlaví). */
#define PANEL_QD_TRACK_TABLE_MIN_ROWS 2

/** @brief Počet řádků tabulky v úzkém panelu, pod kterým se vynechá legenda mapy. */
#define PANEL_QD_TRACK_LEGEND_MIN_ROWS 3

/** @brief Šířka sloupce detailu v logických px (jako Block Map). */
#define PANEL_QD_TRACK_DETAIL_W 300.0f

/** @brief Nejmenší rozsah zvětšené mapy v bajtech. */
#define PANEL_QD_TRACK_ZOOM_MIN 1024u

/** @brief Okolí vybraného bloku při "Zoom to selection" v procentech délky bloku na každé straně. */
#define PANEL_QD_TRACK_ZOOM_MARGIN_PCT 10u

/** @brief Nejvíc značek osy (panel_qd_track_axis()). */
#define PANEL_QD_TRACK_AXIS_MAX 12

/** @brief Počet popisků osy zvětšené mapy. */
#define PANEL_QD_TRACK_AXIS_ZOOMED 5

/** @brief Doporučená velikost bufferu textu buňky a hodnoty detailu. */
#define PANEL_QD_TRACK_TEXT_MAX 96

/** @brief Nejvíc řádků detailu vybraného bloku (panel_qd_track_detail()). */
#define PANEL_QD_TRACK_DETAIL_ROWS 12


/**
 * @brief Kategorie mapy a legendy (pořadí = pořadí v legendě).
 */
typedef enum en_PANEL_QD_TRACK_CAT {
    PANEL_QD_TRACK_CAT_GAP = 0,     /**< Mezera: bajty 00h (a 16h) mimo bloky. */
    PANEL_QD_TRACK_CAT_SYNC,        /**< Synchronizace 16h před značkou, značka a 16h za koncem bloku. */
    PANEL_QD_TRACK_CAT_COUNT,       /**< Blok s počtem bloků. */
    PANEL_QD_TRACK_CAT_HEADER,      /**< Blok hlavičky souboru (Kind Header). */
    PANEL_QD_TRACK_CAT_FILE,        /**< Tělo souboru se skutečným vlastníkem (Kind Body); barva podle souboru. */
    PANEL_QD_TRACK_CAT_OTHER,       /**< Ostatní data: Kind Data a Raw, tělo bez vlastníka; mimo bloky známý zbytek zápisu (R-K 1, R-L). */
    PANEL_QD_TRACK_CAT_PATTERN,     /**< Blok vzoru i zbytek vzoru mimo bloky (šrafa; R3, R-C, R-D, R-K 2). */
    PANEL_QD_TRACK_CAT_UNKNOWN,     /**< Neznámé bajty mimo bloky (pravidlo čistého obrazu, mzdsk_qd_outside_classes()). */
    PANEL_QD_TRACK_CAT_END,         /**< Nuly za posledním zapsaným bajtem stopy (bez výplně). */
    PANEL_QD_TRACK_CAT_COUNT_       /**< Počet kategorií (není kategorie). */
} en_PANEL_QD_TRACK_CAT;


/**
 * @brief Oblast bloku vůči rozsahu počtu.
 */
typedef enum en_PANEL_QD_TRACK_AREA {
    PANEL_QD_TRACK_AREA_COUNTED = 0,    /**< Blok s počtem a bloky 1 až `count` (soubory). */
    PANEL_QD_TRACK_AREA_AFTER,          /**< Blok za rozsahem počtu (ochrana, zbytek, vzor). */
    PANEL_QD_TRACK_AREA_NO_COUNT        /**< Stopa nezačíná blokem s počtem; rozsah počtu není. */
} en_PANEL_QD_TRACK_AREA;


/**
 * @brief Druh řádku tabulky bloků.
 */
typedef enum en_PANEL_QD_TRACK_ROW_KIND {
    PANEL_QD_TRACK_ROW_BLOCK = 0,   /**< Blok (index do `blocks`). */
    PANEL_QD_TRACK_ROW_SPAN,        /**< Úsek mimo bloky (index do `spans`); jen se zapnutým `list_gaps`. */
    PANEL_QD_TRACK_ROW_DIVIDER      /**< Dělicí řádek "After the counted range" před prvním blokem za počtem. */
} en_PANEL_QD_TRACK_ROW_KIND;


/**
 * @brief Sloupce tabulky bloků.
 */
typedef enum en_PANEL_QD_TRACK_COL {
    PANEL_QD_TRACK_COL_NUM = 0,     /**< "#": číslo bloku od 0 (úsek bez čísla). */
    PANEL_QD_TRACK_COL_KIND,        /**< "Kind": druh bloku 1:1 podle en_QD_BLOCK_KIND, u úseku jeho název. */
    PANEL_QD_TRACK_COL_OFFSET,      /**< "Track offset": začátek synchronizace ve stopě ("0x025F3"), u úseku jeho začátek. */
    PANEL_QD_TRACK_COL_BODY,        /**< "Body": délka dat bloku, u úseku jeho délka. */
    PANEL_QD_TRACK_COL_TAIL,        /**< "Tail": stav konce 1:1 podle en_QD_TAIL. */
    PANEL_QD_TRACK_COL_OWNER,       /**< "Owner": jméno souboru u hlavičky a těla, jinak "-". */
    PANEL_QD_TRACK_COL_COUNT_       /**< Počet sloupců. */
} en_PANEL_QD_TRACK_COL;


/**
 * @brief Jeden blok stopy v modelu.
 *
 * Invarianty: `owner` je -1 nebo index souboru výpisu (0 = první soubor);
 * `owner >= 0` jen u hlavičky a těla v rozsahu počtu s platným výpisem;
 * `owner_named` = jméno v `owner_name` je z čitelné hlavičky souboru;
 * `crc_known` jen u QDF s koncem uvnitř stopy (QD_TAIL_CRC_OK, CRC_BAD);
 * `prot` = chráněný blok (za rozsahem počtu, platný konec, ne vzor).
 */
typedef struct st_PANEL_QD_TRACK_BLOCK {
    st_QD_BLOCK b;              /**< Kopie bloku z rozboru stopy (offsety ve stopě). */
    int area;                   /**< en_PANEL_QD_TRACK_AREA. */
    int cat;                    /**< en_PANEL_QD_TRACK_CAT výplně těla bloku v mapě. */
    int owner;                  /**< Index souboru, kterému blok patří, nebo -1. */
    int color;                  /**< Index palety Block Map pro PANEL_QD_TRACK_CAT_FILE (owner % 8), jinak 0. */
    uint8_t owner_name[MZDSK_QD_NAME_SIZE]; /**< Jméno souboru v Sharp MZ ASCII (jen s owner_named). */
    bool owner_named;           /**< `owner_name` je platné. */
    bool prot;                  /**< Chráněný blok za rozsahem počtu. */
    bool crc_known;             /**< `crc_stored` a `crc_computed` jsou platné (QDF). */
    uint16_t crc_stored;        /**< CRC uložené za blokem (nižší bajt napřed). */
    uint16_t crc_computed;      /**< CRC-16 spočítané od značky po konec dat. */
} st_PANEL_QD_TRACK_BLOCK;


/**
 * @brief Souvislý úsek stopy mimo bloky jedné kategorie.
 *
 * Invariant: `cat` je GAP, PATTERN, UNKNOWN nebo END; `len > 0`.
 */
typedef struct st_PANEL_QD_TRACK_SPAN {
    uint32_t start;             /**< Offset prvního bajtu ve stopě. */
    uint32_t len;               /**< Délka v bajtech. */
    int cat;                    /**< en_PANEL_QD_TRACK_CAT. */
} st_PANEL_QD_TRACK_SPAN;


/**
 * @brief Řádek tabulky bloků.
 */
typedef struct st_PANEL_QD_TRACK_ROW {
    int kind;                   /**< en_PANEL_QD_TRACK_ROW_KIND. */
    uint32_t index;             /**< Index do `blocks` nebo `spans` (u dělicího řádku 0). */
} st_PANEL_QD_TRACK_ROW;


/**
 * @brief Značka osy mapy.
 */
typedef struct st_PANEL_QD_TRACK_TICK {
    uint32_t offset;            /**< Offset ve stopě. */
    char label[16];             /**< Popisek: offset stopy ("0x04000", panel_qd_offset_text()). */
} st_PANEL_QD_TRACK_TICK;


/**
 * @brief Řádek detailu vybraného bloku: popisek (msgid) a hodnota.
 */
typedef struct st_PANEL_QD_TRACK_INFO {
    const char *label;                      /**< Popisek jako msgid (N_()). */
    char value[PANEL_QD_TRACK_TEXT_MAX];    /**< Hodnota (UTF-8, přeložená při volání). */
    bool mono;                              /**< Hodnota neproporcionálním písmem (čísla). */
} st_PANEL_QD_TRACK_INFO;


/**
 * @brief Model panelu Track (jeden na session, člen `qd_track`).
 *
 * Invarianty (po panel_qd_track_load() s dokumentem):
 * - `blocks[0..n_blocks-1]` jsou bloky rozboru v pořadí na stopě, `spans`
 *   pokrývají právě bajty stopy mimo bloky (mimo `sync_offset` až
 *   `end + post_sync`) v rostoucím pořadí bez překryvu;
 * - `counted_last` je index posledního bloku v rozsahu počtu (UINT32_MAX
 *   bez bloku s počtem); blok i má oblast AFTER právě když `has_count`
 *   a `i > counted_last`;
 * - `cats` má bit `1 << cat` pro každou kategorii přítomnou ve stopě
 *   (pevně pro revizi, ne podle zvětšení);
 * - `rows[0..n_rows-1]` odpovídají `rows_gaps` (stav `list_gaps` při sestavení);
 * - `sel` je -1 nebo index do `blocks`;
 * - `view_start + view_len <= track_size` a `view_len >= 1` (při `track_size > 0`).
 *
 * Vlastnictví: `blocks`, `spans` a `rows` alokuje model, uvolní je
 * panel_qd_track_reset(). Strukturu proto nekopírovat přiřazením.
 */
typedef struct st_PANEL_QD_TRACK_DATA {
    bool is_loaded;                 /**< Model je naplněný z dokumentu (klíč níže). */
    const void *key_doc;            /**< Dokument, ze kterého model vznikl. */
    const uint8_t *key_data;        /**< Data obrazu dokumentu při naplnění. */
    uint32_t key_size;              /**< Délka obrazu při naplnění. */
    uint32_t revision;              /**< Revize dokumentu při naplnění. */

    int format;                     /**< en_QD_FORMAT obrazu. */
    uint32_t header_size;           /**< Bajty souboru před stopou (QDF 16, MZQ 0). */
    uint32_t track_size;            /**< Délka stopy v bajtech. */
    bool scan_ok;                   /**< Rozbor stopy proběhl (bez stopy je model prázdný). */
    bool has_count;                 /**< První blok je blok s počtem. */
    uint32_t count;                 /**< Hodnota počtu (jen s has_count). */
    uint32_t counted_last;          /**< Index posledního bloku v rozsahu počtu; UINT32_MAX bez počtu. */
    uint32_t n_files;               /**< Počet souborů výpisu (0 bez platného výpisu). */
    unsigned cats;                  /**< Bitová maska přítomných kategorií (1 << en_PANEL_QD_TRACK_CAT). */
    uint32_t unknown_total;         /**< Součet neznámých bajtů mimo bloky. */
    uint32_t write_end;             /**< První bajt úseku End (konec zápisu); track_size bez úseku End. */

    uint32_t n_blocks;              /**< Počet bloků. */
    st_PANEL_QD_TRACK_BLOCK *blocks;    /**< Bloky (vlastní model). */
    uint32_t n_spans;               /**< Počet úseků mimo bloky. */
    st_PANEL_QD_TRACK_SPAN *spans;  /**< Úseky mimo bloky (vlastní model). */

    bool list_gaps;                 /**< Zaškrtávátko "List gaps and areas outside blocks" (přežije načtení). */
    bool rows_gaps;                 /**< Stav list_gaps, pro který jsou sestavené `rows`. */
    uint32_t n_rows;                /**< Počet řádků tabulky. */
    st_PANEL_QD_TRACK_ROW *rows;    /**< Řádky tabulky (vlastní model). */

    int sel;                        /**< Vybraný blok, -1 = žádný. */
    bool scroll_to_sel;             /**< Žádost renderu: posunout tabulku na vybraný řádek (render ji shodí). */
    uint32_t view_start;            /**< Začátek zobrazeného rozsahu mapy (offset ve stopě). */
    uint32_t view_len;              /**< Délka zobrazeného rozsahu mapy v bajtech. */
    bool detail_open;               /**< Detail v úzkém okně je rozbalený (přežije načtení). */
    uint32_t drag_view_start;       /**< Začátek zobrazeného rozsahu při začátku tažení pásu (platí jen během tažení). */
    bool export_open;               /**< Formulář Export block je otevřený. */
    uint32_t export_block;          /**< Blok potvrzeného formuláře pro souborový dialog (výběr se mohl změnit). */
    bool export_body;               /**< Volba formuláře: jen data bloku místo celého bloku (přežije načtení). */
    int keys_frame;                 /**< Číslo snímku ImGui, ve kterém měl panel naposledy fokus bez modálu a popupu (panel_keys_focus_ok(); 0 = ještě ne; přežije načtení). Jiný než předchozí snímek = panel se právě vrátil k fokusu (objevení, návrat do okna, zavření modálu nebo nabídky; bug 2026-12-16-003). */
} st_PANEL_QD_TRACK_DATA;


/**
 * @brief Uvolní alokace modelu a vynuluje ho.
 *
 * @param d Model; NULL = nic. Vynulovaný model je platný.
 * @post Model je vynulovaný (žádná alokace, `sel` -1, nenačtený); volby
 *       `list_gaps`, `detail_open` a `export_body` se také vynulují.
 */
extern void panel_qd_track_reset ( st_PANEL_QD_TRACK_DATA *d );


/**
 * @brief Zjistí, zda model neodpovídá dokumentu (jiný dokument, data, délka nebo revize).
 * @param d   Model.
 * @param doc Dokument; NULL = model má být prázdný.
 * @return true = je potřeba panel_qd_track_load().
 */
extern bool panel_qd_track_stale ( const st_PANEL_QD_TRACK_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Naplní model z dokumentu, pokud neodpovídá jeho obsahu.
 *
 * Rozebere stopu (qd_layout_scan()), přiřadí blokům oblast, vlastníka
 * (výpis dokumentu, pokud `dir_ok`), kategorii výplně, ochranu a u QDF
 * uložené a spočítané CRC; rozdělí bajty mimo bloky na úseky a sestaví
 * řádky tabulky. Při novém obsahu zruší výběr, zvětšení i otevřený formulář
 * Export block; volby `list_gaps`, `detail_open` a `export_body` zachová.
 *
 * @param d   Model; nesmí být NULL.
 * @param doc Dokument; NULL nebo bez dat = prázdný nenačtený model.
 * @return true = model se znovu naplnil (obsah se změnil), false = beze změny.
 * @note Při selhání rozboru stopy nebo alokace zůstane model bez bloků
 *       a řádků s `is_loaded` true a `scan_ok` false (klíč dokumentu,
 *       `track_size` a celý zobrazený rozsah platí, render ukáže stopu bez
 *       bloků a stav B); znovu se počítá až při změně dokumentu.
 * @post Invarianty st_PANEL_QD_TRACK_DATA; dokument se nemění.
 */
extern bool panel_qd_track_load ( st_PANEL_QD_TRACK_DATA *d, const st_MZDSK_QD_DOC *doc );


/**
 * @brief Zda panel ukazuje stav B (načtená stopa bez jediného bloku).
 *
 * Stav B (věta "No blocks found..." a Open Maintenance, R-J) řídí počet
 * bloků, ne počet řádků tabulky: se zapnutým výpisem úseků (`list_gaps`)
 * má i stopa bez bloků řádky úseků, stav B ale platí dál.
 *
 * @param d Model; NULL = false.
 * @return true = model je načtený a nemá žádný blok.
 */
extern bool panel_qd_track_no_blocks ( const st_PANEL_QD_TRACK_DATA *d );


/**
 * @brief Zapne nebo vypne výpis úseků mimo bloky v tabulce a znovu sestaví řádky.
 * @param d  Model.
 * @param on true = mezi bloky řádky úseků (Gap, Pattern remainder, Unknown bytes, End).
 * @post `list_gaps == rows_gaps == on`; vybraný blok se ukáže (`scroll_to_sel`).
 */
extern void panel_qd_track_set_list_gaps ( st_PANEL_QD_TRACK_DATA *d, bool on );


/**
 * @brief Řádek tabulky, na kterém je blok.
 * @param d     Model.
 * @param block Index bloku.
 * @return Index řádku, nebo -1.
 */
extern int panel_qd_track_row_of_block ( const st_PANEL_QD_TRACK_DATA *d, int block );


/**
 * @brief Popisek druhu bloku jako msgid, 1:1 podle en_QD_BLOCK_KIND.
 * @param kind Druh (en_QD_BLOCK_KIND).
 * @return "Count", "Header", "Body", "Data", "Pattern", "Raw"; jinak "?".
 */
extern const char *panel_qd_track_kind_label ( int kind );


/**
 * @brief Popisek stavu konce bloku jako msgid, 1:1 podle en_QD_TAIL.
 * @param tail Stav (en_QD_TAIL).
 * @return "CRC OK", "CRC bad", "Text", "Text bad", "Missing"; jinak "?".
 */
extern const char *panel_qd_track_tail_label ( int tail );


/**
 * @brief Je konec bloku platný (CRC sedí, v MZQ text `CRC`)?
 * @param tail Stav (en_QD_TAIL).
 * @return true pro QD_TAIL_CRC_OK a QD_TAIL_TEXT.
 */
extern bool panel_qd_track_tail_ok ( int tail );


/**
 * @brief Popisek oblasti bloku jako msgid.
 * @param area Oblast (en_PANEL_QD_TRACK_AREA).
 * @return "Counted", "After the counted range", "No block count"; jinak "".
 */
extern const char *panel_qd_track_area_label ( int area );


/**
 * @brief Popisek kategorie legendy jako msgid.
 * @param cat Kategorie (en_PANEL_QD_TRACK_CAT).
 * @return "Gap", "Sync", "Count", "Header", "File data", "Other data", "Pattern", "Unknown bytes", "End"; jinak "".
 */
extern const char *panel_qd_track_cat_label ( int cat );


/**
 * @brief Popisek úseku mimo bloky v tabulce jako msgid.
 * @param cat Kategorie úseku.
 * @return "Gap", "Pattern remainder", "Other data", "Unknown bytes", "End"; jinak "".
 */
extern const char *panel_qd_track_span_label ( int cat );


/**
 * @brief Barva kategorie mapy (0xRRGGBB); File data nemá jednu barvu (vrací barvu první položky palety).
 * @param cat Kategorie.
 * @return Barva výplně; Pattern = čáry šrafy, End = čára konce.
 */
extern uint32_t panel_qd_track_cat_rgb ( int cat );


/**
 * @brief Text buňky tabulky.
 *
 * Blok: "#" číslo, Kind podle druhu, Track offset `sync_offset` (panel_qd_offset_text()), Body délka dat,
 * Tail podle konce, Owner jméno souboru nebo "-". Úsek: Kind název úseku,
 * Track offset začátek, Body délka, ostatní prázdné. Dělicí řádek: Kind
 * "After the counted range", ostatní prázdné. Čísla bez oddělovače tisíců,
 * texty přeložené při volání.
 *
 * @param d    Model.
 * @param row  Index řádku tabulky.
 * @param col  Sloupec (en_PANEL_QD_TRACK_COL).
 * @param jp   true = jména souborů v japonské sadě Sharp MZ.
 * @param buf  Výstup (UTF-8); nesmí být NULL.
 * @param size Velikost @p buf (> 0).
 */
extern void panel_qd_track_cell ( const st_PANEL_QD_TRACK_DATA *d, int row, int col, bool jp, char *buf, size_t size );


/**
 * @brief Jméno vlastníka bloku pro tabulku: jméno souboru (UTF-8), u souboru bez čitelné hlavičky "File N" (msgid "File %u"), jinak "-".
 * @param d     Model.
 * @param block Index bloku.
 * @param jp    true = japonská sada Sharp MZ.
 * @param buf   Výstup; nesmí být NULL.
 * @param size  Velikost @p buf (> 0).
 */
extern void panel_qd_track_owner_text ( const st_PANEL_QD_TRACK_DATA *d, int block, bool jp, char *buf, size_t size );


/**
 * @brief Naplní řádky detailu vybraného bloku.
 *
 * Block, Kind, Area, Owner ("JMÉNO (file N)", msgid "%s (file %u)", nebo "-"), Track offset ("0x01F2E"),
 * Body ("8192 B"), Marker ("A5h"), Flag ("05h", u bloku bez příznaku "-"),
 * Gap before ("274 B"); u QDF Stored CRC a Computed CRC ("3A7Ch", bez konce "-"),
 * u MZQ Tail s doslovným stavem konce.
 *
 * @param d     Model.
 * @param block Index bloku.
 * @param jp    true = japonská sada Sharp MZ.
 * @param out   Výstup, nejméně PANEL_QD_TRACK_DETAIL_ROWS položek.
 * @return Počet řádků; 0 pro neplatný blok.
 */
extern int panel_qd_track_detail ( const st_PANEL_QD_TRACK_DATA *d, int block, bool jp, st_PANEL_QD_TRACK_INFO *out );


/**
 * @brief Vybere blok (nebo výběr zruší) a požádá tabulku o posun na něj.
 * @param d     Model.
 * @param block Index bloku; mimo rozsah = výběr zrušit.
 * @return true = výběr je platný blok.
 */
extern bool panel_qd_track_select ( st_PANEL_QD_TRACK_DATA *d, int block );


/**
 * @brief Posune výběr o @p delta bloků (šipky); bez výběru vybere první (delta > 0) nebo poslední blok.
 * @param d     Model.
 * @param delta Krok (záporný = nahoru).
 * @return true = výběr se změnil.
 */
extern bool panel_qd_track_select_step ( st_PANEL_QD_TRACK_DATA *d, int delta );


/**
 * @brief Najde první blok, který odpovídá nálezu obrazu (chráněný, vadný konec, jiná značka, blok v rozsahu počtu bez souboru).
 * @param d Model.
 * @return Index bloku, nebo -1 (nálezy jsou jen mimo bloky nebo žádné).
 */
extern int panel_qd_track_first_finding_block ( const st_PANEL_QD_TRACK_DATA *d );


/**
 * @brief Offset značky bloku v souboru obrazu (cíl "View bytes": hlavička QDF + `marker_offset`).
 * @param d     Model.
 * @param block Index bloku.
 * @return Offset v souboru, nebo UINT32_MAX pro neplatný blok.
 */
extern uint32_t panel_qd_track_marker_file_offset ( const st_PANEL_QD_TRACK_DATA *d, int block );


/**
 * @brief Rozsah bajtů bloku v souboru obrazu pro Export block.
 *
 * Celý blok = od začátku synchronizace (sloupec Offset) po konec bloku včetně
 * CRC, resp. textu `CRC` u MZQ; mezera před blokem ani 16h za ním k němu
 * nepatří. Tělo = jen data bloku (sloupec Body). Offset souboru je offset
 * stopy plus 16 B hlavičky u QDF.
 *
 * @param d         Model.
 * @param block     Index bloku.
 * @param body_only true = jen tělo.
 * @param file_from Výstup: offset souboru obrazu.
 * @param len       Výstup: délka.
 * @return false = blok neexistuje nebo je rozsah prázdný (blok bez dat); výstupy 0.
 */
extern bool panel_qd_track_block_range ( const st_PANEL_QD_TRACK_DATA *d, uint32_t block, bool body_only,
                                         uint32_t *file_from, uint32_t *len );


/**
 * @brief Navržené jméno souboru pro Export block: "<obraz>-block<N>.bin", u těla "<obraz>-block<N>-data.bin".
 * @param image_path Cesta obrazu (UTF-8); bez jména "image".
 * @param block      Index bloku.
 * @param body_only  true = jen tělo.
 * @param out        Výstup.
 * @param size       Velikost @p out.
 */
extern void panel_qd_track_export_name ( const char *image_path, uint32_t block, bool body_only, char *out, size_t size );


/**
 * @brief Je mapa zvětšená (zobrazený rozsah kratší než stopa)?
 * @param d Model.
 * @return true = zvětšená.
 */
extern bool panel_qd_track_zoomed ( const st_PANEL_QD_TRACK_DATA *d );


/**
 * @brief Zvětší mapu na vybraný blok s okolím PANEL_QD_TRACK_ZOOM_MARGIN_PCT a nejmenším rozsahem PANEL_QD_TRACK_ZOOM_MIN.
 * @param d Model.
 * @return false bez výběru (rozsah se nemění).
 */
extern bool panel_qd_track_zoom_to_selection ( st_PANEL_QD_TRACK_DATA *d );


/**
 * @brief Vrátí mapu na celou stopu.
 * @param d Model.
 */
extern void panel_qd_track_zoom_reset ( st_PANEL_QD_TRACK_DATA *d );


/**
 * @brief Zvětší nebo zmenší mapu kolem offsetu (Ctrl+kolečko).
 *
 * Offset @p anchor zůstane na stejném místě pásu; rozsah se omezí na
 * PANEL_QD_TRACK_ZOOM_MIN až celou stopu.
 *
 * @param d      Model.
 * @param anchor Offset ve stopě pod ukazatelem.
 * @param factor Násobek délky rozsahu (< 1 zvětší, > 1 zmenší).
 */
extern void panel_qd_track_zoom_at ( st_PANEL_QD_TRACK_DATA *d, uint32_t anchor, double factor );


/**
 * @brief Posune zobrazený rozsah o @p delta bajtů (tažení pásu), omezený na stopu.
 * @param d     Model.
 * @param delta Posun v bajtech (kladný = doprava ve stopě).
 */
extern void panel_qd_track_pan ( st_PANEL_QD_TRACK_DATA *d, int64_t delta );


/**
 * @brief Rozdělení výšky plochy úzkého panelu pod mapou (panel_qd_track_narrow_fit()).
 */
typedef struct st_PANEL_QD_TRACK_FIT {
    bool legend;            /**< Legenda mapy se kreslí. */
    bool caption;           /**< Popisek nad tabulkou se kreslí. */
    float table_h;          /**< Výška tabulky bloků v px, aspoň PANEL_QD_TRACK_TABLE_MIN_ROWS řádků se záhlavím. */
} st_PANEL_QD_TRACK_FIT;


/**
 * @brief Rozdělí výšku pod mapou v úzkém panelu mezi legendu a tabulku.
 *
 * Řádek vybraného bloku s akcemi má místo vždy, proto je v @p fixed_h. Legenda
 * se vynechá, když by s ní tabulka měla méně než
 * PANEL_QD_TRACK_LEGEND_MIN_ROWS řádků, popisek tabulky, když by s ním
 * i bez legendy měla méně než PANEL_QD_TRACK_TABLE_MIN_ROWS řádků. Pod tento
 * počet se tabulka nezmenší: obsah je pak vyšší než plocha a render ho
 * nechá posouvat.
 *
 * @param avail_h  Výška od spodku mapy po spodek plochy (px).
 * @param legend_h Výška legendy (px).
 * @param cap_h    Výška popisku tabulky s mezerou (px).
 * @param fixed_h  Výška řádku vybraného bloku (i rozbaleného) a mezer (px).
 * @param row_h    Výška řádku tabulky (px).
 * @param border   Součet okrajů tabulky (px).
 * @return Rozdělení.
 */
extern st_PANEL_QD_TRACK_FIT panel_qd_track_narrow_fit ( float avail_h, float legend_h, float cap_h, float fixed_h,
                                                         float row_h, float border );


/**
 * @brief Značky osy pro zobrazený rozsah.
 *
 * Celá stopa: krok je nejmenší mocnina dvou od 16 B, se kterým značek
 * (včetně 0) není víc než 6; u stopy od 96 B je jich 3 až 6. Zvětšená
 * mapa: PANEL_QD_TRACK_AXIS_ZOOMED rovnoměrných značek. Popisky jsou offsety
 * stopy ve tvaru tabulky ("0x04000", panel_qd_offset_text()).
 *
 * @param d   Model.
 * @param out Výstup, nejméně PANEL_QD_TRACK_AXIS_MAX položek.
 * @return Počet značek (0 bez stopy).
 */
extern int panel_qd_track_axis ( const st_PANEL_QD_TRACK_DATA *d, st_PANEL_QD_TRACK_TICK *out );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_QD_TRACK_H */
