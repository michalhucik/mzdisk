/**
 * @file panel_info.h
 * @brief Informační panel - read-only zobrazení geometrie a vlastností disku.
 *
 * Ekvivalent CLI nástroje mzdsk-info (bez hexdump a raw přístupu).
 * Zobrazuje geometrii, identifikovaný formát, track rules a FS-specifické
 * statistiky (FSMZ bloky, CP/M alokace, MRS FAT).
 *
 * Architektura panel-split:
 *   panel_info.h/.c   - datový model + logika naplnění (čisté C)
 *   panel_info_imgui.cpp - ImGui rendering (C++)
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_INFO_H
#define MZDISK_PANEL_INFO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "libs/dsk/dsk_tools.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"
#include "panel_map.h"
#include "config.h"


/** @brief Maximální počet track rules pro zobrazení. */
#define PANEL_INFO_MAX_RULES 16


/**
 * @brief Informace o jednom track rule (pro zobrazení v GUI).
 */
typedef struct st_PANEL_INFO_TRACK_RULE {
    uint16_t from_track;        /**< První stopa pravidla. */
    uint16_t count_tracks;      /**< Počet stop v pravidle. */
    uint16_t sectors;           /**< Počet sektorů na stopu. */
    uint16_t sector_size;       /**< Velikost sektoru v bajtech (dekódováno). */
    bool is_inverted;           /**< Data skupiny stop na médiu invertovaná: 16x256 B (FSMZ, boot), nebo FS s invertovanými daty všech stop (MRS, P-CP/M80 10x512). */
} st_PANEL_INFO_TRACK_RULE;


/** @brief Počet řádků tabulky DPB (SPT, BSH, BLM, EXM, DSM, DRM, AL0, AL1, CKS, OFF). */
#define PANEL_INFO_DPB_ROWS 10


/**
 * @brief Nejmenší šířka plochy obsahu pro karty ve dvou sloupcích (logické px).
 *
 * Dva sloupce po 360 px a mezera 16 px (`d5-info.spec.md`, Úzké okno).
 * Při užší ploše jdou karty pod sebe v pořadí GEOMETRY, FILESYSTEM,
 * BOOTSTRAP. Render porovnává s ui_px ( PANEL_INFO_TWO_COL_MIN_W ).
 */
#define PANEL_INFO_TWO_COL_MIN_W 736


/** @brief Největší počet řádků obsazenosti (System area, Used, Free, Reserved, Bad). */
#define PANEL_INFO_MAX_USAGE_ROWS 5

/** @brief Největší počet řádků pododdílu LAYOUT (MRS: FAT, Directory, Data area). */
#define PANEL_INFO_MAX_LAYOUT_ROWS 3

/** @brief Největší počet dvojic pododdílu DIRECTORY SLOTS (CP/M: Used, Free, Blocked, Total). */
#define PANEL_INFO_MAX_SLOT_PAIRS 4

/** @brief Největší počet popisků jedné karty (FILESYSTEM CP/M: 2 řádky obsazenosti + 10 polí DPB). */
#define PANEL_INFO_MAX_CARD_LABELS 16

/** @brief Velikost bufferu textu bubliny řádku (přeložený text s čísly). */
#define PANEL_INFO_TIP_MAX 256


/**
 * @brief Akce, kterou panel Info žádá po rámu okna.
 */
typedef enum en_PANEL_INFO_ACTION {
    PANEL_INFO_ACTION_NONE = 0,     /**< Žádná akce. */
    PANEL_INFO_ACTION_SHOW_BOOT     /**< Uživatel stiskl "Show in Boot Sector": rám přepne session na Boot Sector. */
} en_PANEL_INFO_ACTION;


/**
 * @brief Karta panelu Info se sloupcem popisků (panel_info_card_labels()).
 *
 * Karta BOOTSTRAP sloupec popisků nemá (dva řádky bez popisků).
 */
typedef enum en_PANEL_INFO_CARD {
    PANEL_INFO_CARD_GEOMETRY = 0,   /**< Karta GEOMETRY: Total tracks, Sides, Total size. */
    PANEL_INFO_CARD_FILESYSTEM      /**< Karta FILESYSTEM: řádky obsazenosti a LAYOUT (FSMZ, MRS) nebo pole DPB (CP/M). */
} en_PANEL_INFO_CARD;


/**
 * @brief Způsob kreslení čtverečku legendy a segmentu pruhu obsazenosti.
 *
 * Barvy jsou konstanty Block Map (ruling N6): šrafa panel_map_draw_hatch(),
 * Used PANEL_MAP_COL_FILES, Free dutě PANEL_MAP_COL_FREE_OUTLINE
 * (v pruhu plocha PANEL_MAP_COL_BAR_FREE), Bad PANEL_MAP_COL_BAD.
 */
typedef enum en_PANEL_INFO_SWATCH {
    PANEL_INFO_SWATCH_HATCH = 0,    /**< Šrafa: System area a Reserved (bloky mimo souborovou oblast, K03). */
    PANEL_INFO_SWATCH_USED,         /**< Plná barva Used. */
    PANEL_INFO_SWATCH_FREE,         /**< Dutý čtvereček, v pruhu plocha Free. */
    PANEL_INFO_SWATCH_BAD           /**< Plná barva Bad (MRS). */
} en_PANEL_INFO_SWATCH;


/**
 * @brief Jeden řádek obsazenosti karty FILESYSTEM a zároveň segment pruhu.
 *
 * @par Invarianty:
 * - label je statické anglické msgid (N_()), render ho překládá přes _().
 * - bytes == blocks * block_size modelu.
 * - tip je přeložený text s čísly, nebo "" (řádek bez bubliny).
 * - help_icon == true jen u Reserved (ikona circle-help s bublinou tip).
 * - bar_fmt je "Used %d %%" u Used, "Free %d %%" u Free, jinak NULL;
 *   text segmentu pruhu se tak řídí řádkem, ne typem čtverečku (T7a M2).
 */
typedef struct st_PANEL_INFO_USAGE_ROW {
    const char *label;              /**< msgid: "System area", "Used", "Free", "Reserved", "Bad". */
    int blocks;                     /**< Počet bloků. */
    uint64_t bytes;                 /**< Velikost v bajtech (blocks * block_size). */
    int pct;                        /**< Procento celku (panel_info_percents() přes všechny řádky, součet 100). */
    en_PANEL_INFO_SWATCH swatch;    /**< Způsob kreslení čtverečku a segmentu. */
    bool help_icon;                 /**< true = za velikostí ikona circle-help (Reserved). */
    const char *bar_fmt;            /**< msgid formátu textu segmentu pruhu s jedním %d (procenta), nebo NULL = segment bez textu. */
    char tip[PANEL_INFO_TIP_MAX];   /**< Bublina řádku (přeložená, s čísly), nebo "". */
} st_PANEL_INFO_USAGE_ROW;


/**
 * @brief Jeden řádek pododdílu LAYOUT (rozsah bloků, K05).
 *
 * @par Invarianty:
 * - label je statické msgid (N_()); first <= last.
 * - tip je přeložený text, nebo "" (bez ikony circle-help).
 */
typedef struct st_PANEL_INFO_LAYOUT_ROW {
    const char *label;              /**< msgid: "File area", "Directory", "FAT", "Data area". */
    int first;                      /**< První blok rozsahu. */
    int last;                       /**< Poslední blok rozsahu. */
    char tip[PANEL_INFO_TIP_MAX];   /**< Bublina ikony circle-help (MRS FAT), nebo "". */
} st_PANEL_INFO_LAYOUT_ROW;


/**
 * @brief Jedna dvojice pododdílu DIRECTORY SLOTS (popisek a hodnota).
 *
 * @par Invarianty:
 * - label je statické msgid (N_()); tip ukazuje na statické msgid nebo je NULL.
 */
typedef struct st_PANEL_INFO_SLOT_PAIR {
    const char *label;              /**< msgid: "Used", "Free", "Usable", "Blocked", "Total". */
    int value;                      /**< Počet slotů. */
    const char *tip;                /**< msgid bubliny (CP/M Blocked), nebo NULL. */
} st_PANEL_INFO_SLOT_PAIR;


/**
 * @brief Datový model informačního panelu (dávka D5: souhrn, pruh obsazenosti a karty).
 *
 * Naplní se voláním panel_info_load() z modelu Block Map (obsazenost)
 * a z disku (geometrie, bootstrap, DPB, adresář CP/M, LAYOUT MRS),
 * renderuje se v panel_info_render().
 *
 * Zaniklá pole (D5): `dsk_format` (řádek "DSK format" se nestaví, ruling),
 * `has_fsmz_info` a `fsmz_total/used/free_blocks` (obsazenost z modelu
 * mapy, `usage`), `has_boot_info` (nahrazuje `has_boot_card` + `boot_valid`),
 * `boot_type[16]` (`boot_type_msgid`), `has_fsmz_boot_area`,
 * `fsmz_boot_tracks`, `fsmz_boot_blocks` (bootstrap jednou pro všechny FS,
 * vada 1), `has_cpm_info` (nahrazuje `has_cpm_dpb`), `cpm_block_size`,
 * `cpm_total_blocks`, `cpm_dir_entries`, `cpm_reserved_tracks` (výklad
 * DPB, panel_info_dpb_rows()) a `cpm_preset_name` (`variant_msgid`).
 *
 * @par Invarianty:
 * - Pokud is_loaded == false, obsah ostatních členů je nedefinovaný.
 * - has_usage == true => usage.valid == true a usage.total == součet řádků.
 * - fs_unreadable == true => has_usage == false a fs_type je FSMZ, CP/M nebo MRS.
 * - boot_valid == true => has_boot_card == true; boot_unreadable vylučuje boot_valid.
 * - fsmz_* jsou platná jen pro fs_type == MZDSK_FS_FSMZ s načtenou mapou
 *   (jinak 0 / false); mrs_* jen při has_mrs_info.
 *
 * @par Ownership:
 * Hodnotový typ; variant_msgid a boot_type_msgid ukazují na statické
 * anglické msgid (N_()), render je překládá přes _().
 */
typedef struct st_PANEL_INFO_DATA {
    bool is_loaded;                     /**< Data jsou naplněna. */

    /* geometrie */
    uint16_t total_tracks;              /**< Celkový počet stop. */
    uint8_t sides;                      /**< Počet stran disku. */
    uint8_t unformatted_tracks;         /**< Počet stop, které hlavička obrazu uvádí navíc jako neformátované (tracks_rules->unformatted_tracks); > 0 = karta GEOMETRY ukáže upozornění (bug 2027-01-01-001). */
    int rule_count;                     /**< Počet track rules. */
    st_PANEL_INFO_TRACK_RULE rules[PANEL_INFO_MAX_RULES]; /**< Pravidla geometrie. */

    /* identifikace */
    en_MZDSK_FS_TYPE fs_type;           /**< Typ FS z auto-detekce. */
    const char *variant_msgid;          /**< Varianta FS pro souhrn: N_("MZ-BASIC") (FSMZ), N_("SD (Lamac)"), N_("HD (Lucky-Soft)"), N_("Custom") (CP/M); NULL pro MRS, Boot only a disk bez FS. */

    /* celková velikost */
    uint32_t total_size_bytes;          /**< Celková velikost dat disku v bajtech. */

    /* obsazenost (zdroj Block Map, panel_map_fs_usage()) */
    bool has_usage;                     /**< usage je platná (FSMZ, CP/M, MRS s načtenou mapou). */
    st_PANEL_MAP_FS_USAGE usage;        /**< Obsazenost FS v blocích (System, Used, Free, Reserved, Bad, celek a rozpad Used). */
    uint32_t block_size;                /**< Velikost bloku FS v bajtech (FSMZ 256, MRS 512, CP/M z DPB); 0 bez obsazenosti (has_usage == false). */
    bool fs_unreadable;                 /**< FS je rozpoznaný (FSMZ, CP/M, MRS), ale mapa se nenačetla: karta FILESYSTEM ukáže "Not readable.". */

    /* bootstrap (IPLPRO) - jednou pro všechny FS */
    bool has_boot_card;                 /**< Disk má boot stopu FSMZ (tracks_rules->mzboot_track == 1), karta BOOTSTRAP se kreslí i s neplatnou hlavičkou. */
    bool boot_valid;                    /**< Hlavička IPLPRO je platná (fsmz_tool_test_iplpro_header()); pole boot_* níže jsou platná. */
    bool boot_unreadable;               /**< Boot stopa existuje, ale blok 0 (IPLPRO) se nepodařilo přečíst. */
    const char *boot_type_msgid;        /**< Typ z panel_boot_classify() (N_("Mini"|"Bottom"|"Over FSMZ"|"Normal")); NULL bez platné hlavičky. */
    char boot_name[18];                 /**< Název bootstrap programu (ASCII fallback). */
    uint8_t mz_boot_name[18];           /**< Originální jméno v Sharp MZ ASCII. */
    int mz_boot_name_len;               /**< Délka platných bajtů v mz_boot_name. */
    uint16_t boot_blocks;               /**< Velikost bootstrapu v blocích (zaokrouhleno nahoru). */
    uint16_t boot_size_bytes;           /**< Velikost bootstrapu v bajtech. */
    uint16_t boot_start_block;          /**< Počáteční blok bootstrapu. */

    /* FSMZ (platné jen pro fs_type == MZDSK_FS_FSMZ s načtenou mapou) */
    int fsmz_farea;                     /**< DINFO farea (první blok souborové oblasti, LAYOUT "File area"). */
    int fsmz_last_block;                /**< DINFO `blocks` (blok Reserved; souborová oblast je farea .. blocks - 1). */
    int fsmz_dinfo_used;                /**< Čítač DINFO `used` (text upozornění K01). */
    int fsmz_bitmap_used;               /**< Hodnota `used` podle bitmapy: farea + počet všech nastavených bitů pro bloky farea .. blocks (vzorec fsmz_tool_repair_dinfo(); bit bloku `blocks` se počítá, i když je ve výpisu Reserved). Číslo "bitmap gives" v upozornění K01. */
    bool fsmz_dinfo_mismatch;           /**< fsmz_dinfo_used != fsmz_bitmap_used: upozornění "Repair in Maintenance fixes it" (K01); po Repair vždy false. */
    int fsmz_dir_used;                  /**< Obsazené položky adresáře (soubory modelu mapy). */
    int fsmz_dir_total;                 /**< Kapacita adresáře FSMZ_MAX_DIR_ITEMS (63). */

    /* MRS LAYOUT a adresář (platné jen při has_mrs_info) */
    bool has_mrs_info;                  /**< fsmrs_init() nad diskem uspěla (jen fs_type == MZDSK_FS_MRS). */
    int mrs_fat_first;                  /**< První blok FAT (cfg.fat_block). */
    int mrs_fat_last;                   /**< Poslední blok FAT (fat_block + fat_sectors - 1). */
    int mrs_dir_first;                  /**< První blok adresáře (cfg.dir_block). */
    int mrs_dir_last;                   /**< Poslední blok adresáře (dir_block + dir_sectors - 1). */
    int mrs_data_first;                 /**< První datový blok (cfg.data_block). */
    int mrs_data_last;                  /**< Poslední blok, jehož stopa je v obraze (fsmrs_block2trsec() proti tracks_rules; 160 stop: 1439, 134 stop: 1205). */
    int mrs_files_used;                 /**< Obsazené sloty adresáře (cfg.used_files). */
    int mrs_files_usable;               /**< Použitelné sloty (cfg.usable_files). */
    int mrs_files_total;                /**< Všechny sloty (cfg.max_files). */

    /* CP/M (platné jen pro fs_type == MZDSK_FS_CPM) */
    bool has_cpm_dpb;                   /**< cpm_dpb je platný (CP/M disk). */
    st_MZDSK_CPM_DPB cpm_dpb;           /**< Kopie DPB z detekce (pododdíl DISK PARAMETER BLOCK, panel_info_dpb_rows()). */
    bool has_cpm_dir_stats;             /**< cpm_dir_stats je platný (mzdsk_cpm_get_dir_stats() uspěla). */
    st_MZDSK_CPM_DIR_STATS cpm_dir_stats; /**< Obsazení adresářových slotů (Total, Used, Free, Blocked); total == used + free + blocked. */

} st_PANEL_INFO_DATA;


/**
 * @brief Jeden řádek tabulky DPB: pole, hodnota a výklad (třetí sloupec karty FILESYSTEM).
 *
 * @par Invarianty:
 * - field ukazuje na statický řetězec (jméno pole DPB, nepřekládá se).
 * - value a meaning jsou ukončené nulou; meaning je prázdný, kde pole výklad nemá.
 */
typedef struct st_PANEL_INFO_DPB_ROW {
    const char *field;      /**< Jméno pole ("SPT", "BSH", ...). */
    char value[8];          /**< Hodnota: desítkově, AL0 a AL1 "0x%02X". */
    char meaning[64];       /**< Výklad pole přeložený přes ngettext() ("351 blocks"), nebo "". */
} st_PANEL_INFO_DPB_ROW;


/**
 * @brief Naplní datový model informačního panelu z otevřeného disku a modelu Block Map.
 *
 * Geometrie z disc->tracks_rules; obsazenost, blok a pole FSMZ (DINFO,
 * počet souborů adresáře) z @p map přes panel_map_fs_usage(), takže Info
 * a Block Map ukazují stejná čísla (ruling D5, `d5-info-states.spec.md`).
 * Bootstrap jednou pro všechny FS s boot stopou FSMZ: IPLPRO z bloku 0,
 * typ panel_boot_classify() s DINFO jen u FS FSMZ (Boot only bez DINFO,
 * vada 3). U CP/M kopie DPB z detekce a obsazení adresářových slotů
 * mzdsk_cpm_get_dir_stats(); u MRS LAYOUT a sloty z fsmrs_init() nad
 * aktuálním obsahem disku (fat_block z detekce).
 *
 * @param data   Výstupní datový model (celý se přepíše).
 * @param disc   Otevřený diskový obraz; čte se (sektorové I/O).
 * @param detect Výsledek auto-detekce filesystému.
 * @param map    Model mapy načtený z téhož disku a detekce (panel_map_load());
 *               smí být NULL: pak has_usage == false, fs_unreadable == false
 *               a pole fsmz_* zůstanou 0 (fsmz_dir_total 63 u FSMZ).
 *
 * @pre data, disc a detect nejsou NULL; disc je platně otevřený; disk
 *      nepatří běžící úloze session (UI vlákno). Session volá panel_map_load()
 *      před panel_info_load().
 * @post data->is_loaded == true. Chyby čtení nejsou fatální: projeví se
 *       jako fs_unreadable, boot_unreadable, has_cpm_dir_stats == false
 *       nebo has_mrs_info == false.
 * @note Vedlejší efekt: čtení sektorů disku (mění obsah disc->cache).
 */
extern void panel_info_load ( st_PANEL_INFO_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                              const st_PANEL_MAP_DATA *map );


/**
 * @brief Převede hodnoty na celá procenta se součtem 100 (metoda největšího zbytku).
 *
 * Každá hodnota dostane dolní celou část `values[i] * 100 / součet`; zbylé
 * body do 100 dostanou hodnoty s největším zbytkem, při shodě dřívější
 * index. Text pruhu obsazenosti ("Used 61 %") se tak sečte na 100 (K09).
 *
 * @param values Hodnoty (>= 0); NULL = nic.
 * @param n      Počet hodnot (<= 0 = nic).
 * @param pct    Výstup n procent; NULL = nic.
 * @post Součet pct == 100, je-li součet values > 0; jinak jsou všechna pct 0.
 * @note Bez vedlejších efektů. Záporná hodnota se bere jako 0.
 */
extern void panel_info_percents ( const int *values, int n, int *pct );


/**
 * @brief Sestaví deset řádků tabulky DPB s výkladem polí (karta FILESYSTEM, výjimka z D6, K07).
 *
 * Pořadí SPT, BSH, BLM, EXM, DSM, DRM, AL0, AL1, CKS, OFF. Výklad (třetí
 * sloupec) přes ngettext(), plurál podle počtu:
 * - SPT: "%u B sectors per track" s velikostí logického sektoru 128 a plurálem podle SPT;
 * - BSH: "%u B per block" (velikost bloku z DPB);
 * - DSM: "%u blocks" (DSM + 1);
 * - DRM: "%u directory entries" (DRM + 1);
 * - AL0: "%u directory blocks" (počet nastavených bitů AL0 a AL1);
 * - OFF: "%u reserved tracks";
 * BLM, EXM, AL1 a CKS výklad nemají ("").
 *
 * @param dpb  DPB; NULL = 0 řádků.
 * @param rows Výstupní pole PANEL_INFO_DPB_ROWS řádků; NULL = 0 řádků.
 * @return PANEL_INFO_DPB_ROWS (10), nebo 0 při NULL argumentu.
 * @note Překlad výkladu probíhá při volání (aktuální jazyk gettextu).
 */
extern int panel_info_dpb_rows ( const st_MZDSK_CPM_DPB *dpb, st_PANEL_INFO_DPB_ROW rows[PANEL_INFO_DPB_ROWS] );


/**
 * @brief Text velikosti pro Info: pod 1024 B "N B", jinak celé KB dolů ("122 KB").
 *
 * Velikosti řádků obsazenosti a bloku v souhrnu ("2 KB" "per block").
 * KB se zaokrouhlují dolů (FSMZ Free 125440 B = "122 KB", zadání
 * `d5-info-states.spec.md`); celé formátovací msgid "%u B" a "%llu KB" přes _(),
 * aby překlad mohl změnit oddělovač i jednotku.
 *
 * @param bytes Velikost v bajtech.
 * @param buf   Výstup; NULL = nic.
 * @param size  Velikost výstupu (0 = nic).
 * @post buf je ukončený nulou (při size > 0).
 * @note Překlad formátu při volání (aktuální jazyk gettextu).
 */
extern void panel_info_size_text ( uint64_t bytes, char *buf, size_t size );


/**
 * @brief Sestaví řádky obsazenosti karty FILESYSTEM (a segmenty pruhu) z usage modelu.
 *
 * Pořadí a výběr (zadání `d5-info-states.spec.md`):
 * - System area (šrafa) jen FSMZ a MRS; FSMZ s bublinou "Blocks 0-N: boot
 *   header, DINFO, directory and unused space below the file area.".
 *   Popisek se záměrně liší od kategorie "System" v USAGE Block Map (V04
 *   posudku výsledku D5): u FSMZ je to celá oblast pod souborovou oblastí
 *   (bloky 0 .. farea-1), kterou Block Map dělí na System, Metadata (DINFO),
 *   Directory a případně Bootstrap; u MRS je číslo shodné s kategorií
 *   System mapy (bloky FAT 0xFF);
 * - Used vždy, bublina rozpadu: FSMZ "Files N, bootstrap N", MRS
 *   "FAT N, directory N, files N", CP/M "Directory N, files N";
 * - Free vždy (dutý), bez bubliny;
 * - text segmentu pruhu (bar_fmt) mají jen Used ("Used %d %%") a Free
 *   ("Free %d %%"), ostatní řádky NULL;
 * - Reserved (šrafa) jen FSMZ s reserved > 0, ikona circle-help a bublina
 *   "Block N lies outside the file area. The disk BASIC does not use it."
 *   (rozhodnutí 3);
 * - Bad jen MRS s bad > 0.
 * Procenta přes všechny vrácené řádky panel_info_percents() (součet 100).
 *
 * @param d    Model; NULL nebo bez obsazenosti (has_usage == false) = 0 řádků.
 * @param rows Výstup PANEL_INFO_MAX_USAGE_ROWS řádků; NULL = 0.
 * @return Počet řádků (2 až 5), nebo 0.
 * @note Bubliny se překládají při volání (ngettext()/gettext()).
 */
extern int panel_info_usage_rows ( const st_PANEL_INFO_DATA *d, st_PANEL_INFO_USAGE_ROW rows[PANEL_INFO_MAX_USAGE_ROWS] );


/**
 * @brief Sestaví řádky pododdílu LAYOUT ("blocks N-M", K05).
 *
 * - FSMZ (has_usage): "File area" farea .. blocks - 1; "Directory"
 *   FSMZ_ALOCBLOCK_DIR .. + (FSMZ_MAX_DIR_ITEMS + 1) / FSMZ_DIRITEMS_PER_BLOCK - 1 (16-23).
 * - MRS (has_mrs_info): "FAT" s bublinou (originální ovladač MRS značí třetí
 *   blok FAT jako blok adresáře; čísla z usage.used_meta a usage.used_dir),
 *   "Directory", "Data area".
 * - CP/M a ostatní: 0 řádků (CP/M má místo LAYOUT tabulku DPB).
 *
 * @param d    Model; NULL = 0.
 * @param rows Výstup PANEL_INFO_MAX_LAYOUT_ROWS řádků; NULL = 0.
 * @return Počet řádků (0, 2 nebo 3).
 */
extern int panel_info_layout_rows ( const st_PANEL_INFO_DATA *d, st_PANEL_INFO_LAYOUT_ROW rows[PANEL_INFO_MAX_LAYOUT_ROWS] );


/**
 * @brief Sestaví dvojice pododdílu DIRECTORY SLOTS.
 *
 * - FSMZ (has_usage): "Used" fsmz_dir_used, "Free" fsmz_dir_total - used, "Total" fsmz_dir_total.
 * - MRS (has_mrs_info): "Used", "Usable", "Total".
 * - CP/M (has_cpm_dir_stats): "Used", "Free", "Blocked" (s bublinou), "Total".
 *
 * @param d     Model; NULL = 0.
 * @param pairs Výstup PANEL_INFO_MAX_SLOT_PAIRS dvojic; NULL = 0.
 * @return Počet dvojic (0, 3 nebo 4).
 */
extern int panel_info_slot_pairs ( const st_PANEL_INFO_DATA *d, st_PANEL_INFO_SLOT_PAIR pairs[PANEL_INFO_MAX_SLOT_PAIRS] );


/**
 * @brief Nepřeložené popisky (msgid) řádků karty se sloupcem popisků, jen viditelné řádky.
 *
 * Z nich render spočítá šířku sloupce popisků (nejdelší přeložený text
 * + 24 px, u řádků obsazenosti včetně čtverečku legendy) dřív, než kartu
 * kreslí (`d5-info.spec.md`, Pravidla).
 * - GEOMETRY: "Total tracks", "Sides", "Total size" (řádek "DSK format"
 *   se nestaví).
 * - FILESYSTEM: nejdřív popisky panel_info_usage_rows() (v tomto pořadí),
 *   pak CP/M jména polí DPB ("SPT" ... "OFF", nepřekládají se, render je
 *   měří neproporcionálním písmem), FSMZ a MRS popisky panel_info_layout_rows().
 *   Nečitelný FS (fs_unreadable) a disk bez rozpoznaného FS: 0.
 * Dvojice DIRECTORY SLOTS do sloupce nepatří (mají vlastní řádek).
 *
 * @param d    Model; NULL nebo is_loaded == false = 0.
 * @param card Karta.
 * @param out  Výstupní pole ukazatelů na statické řetězce; NULL = 0.
 * @param max  Kapacita out (stačí PANEL_INFO_MAX_CARD_LABELS); <= 0 = 0.
 * @return Počet zapsaných popisků (nejvýš max).
 */
extern int panel_info_card_labels ( const st_PANEL_INFO_DATA *d, en_PANEL_INFO_CARD card,
                                    const char **out, int max );


/**
 * @brief Vykreslí panel Info: souhrn, pruh obsazenosti a karty (render v panel_info_imgui.cpp).
 *
 * Rozvržení podle `d5-info.spec.md` a `d5-info-states.spec.md`: řádek
 * souhrnu (FS, varianta, bloky, velikost bloku), pruh `##info_bar` (jen
 * s obsazeností), karty GEOMETRY, BOOTSTRAP (disk s boot stopou FSMZ)
 * a FILESYSTEM (FSMZ, CP/M, MRS) ve dvou sloupcích od
 * PANEL_INFO_TWO_COL_MIN_W, jinak pod sebou v posuvné ploše `##info_scroll`.
 * Panel disk nečte, kreslí data z panel_info_load().
 *
 * @param data Model (panel_info_load()); NULL nebo nenačtený = jen věta.
 * @param cfg  Konfigurace (boot_name_charset: kódování jména bootstrapu); smí být NULL (EU UTF-8).
 * @param busy true = session má běžící úlohu: nad souhrnem ui_notice_bar,
 *             tlačítko "Show in Boot Sector" zakázané s bublinou důvodu.
 * @return PANEL_INFO_ACTION_SHOW_BOOT po stisku tlačítka (jen bez busy), jinak NONE.
 * @pre Uvnitř okna plochy panelu, v UI vlákně.
 * @note Konfiguraci nemění (combo kódování zaniklo, rozhodnutí 2).
 */
extern en_PANEL_INFO_ACTION panel_info_render ( const st_PANEL_INFO_DATA *data, const st_MZDISK_CONFIG *cfg, bool busy );


/**
 * @brief Text bubliny zkráceného prvního řádku karty BOOTSTRAP: jméno a typ bootstrapu.
 *
 * Jméno se převádí stejně jako v řádku karty (mzname_display_convert()
 * z originálního jména mz_boot_name v kódování @p charset, T2 M5), ne ze
 * záložního ASCII jména boot_name; za mezerou následuje přeložený typ
 * (boot_type_msgid), nebo nic. V CG režimech jsou to glyfy PUA, které má
 * i základní písmo bubliny (mzglyphs.ttf je sloučené do obou písem uikit).
 *
 * @param d       Model s platným bootstrapem; NULL = prázdný text.
 * @param charset Kódování jména (en_MZDSK_NAME_CHARSET), totéž jako pro řádek.
 * @param buf     Výstupní buffer (vždy ukončený nulou při size >= 1).
 * @param size    Velikost bufferu; delší text se zkrátí.
 * @pre buf != NULL, size >= 1.
 * @note Nevolá ImGui, volatelné i mimo snímek; typ se překládá při volání (gettext()).
 * @note Definice je v `panel_info_imgui.cpp`, ne v `panel_info.c`: převod jména
 *       mzname_display_convert() je v C++ souboru `mzname_display_imgui.cpp`, který
 *       vkládá ImGui (kreslení a měření jmen). Funkci proto nalinkují jen cíle s render vrstvou
 *       Info (GUI, `test_gui_panel_info_imgui`), ne čistě C `test_gui_panel_info`.
 */
extern void panel_info_boot_tip_text ( const st_PANEL_INFO_DATA *d, int charset, char *buf, size_t size );


/**
 * @brief [test] Sloupce karty FILESYSTEM z posledního vykresleného snímku panel_info_render().
 *
 * Hodnoty jsou od levé hrany obsahu karty v px; před prvním snímkem
 * s kartou FILESYSTEM jsou všechny -1.
 *
 * @param[out] value_x Sloupec hodnot (počty bloků, LAYOUT, hodnoty DPB); smí být NULL.
 * @param[out] third_x Třetí sloupec: velikosti řádků obsazenosti i výklad polí DPB (V06); smí být NULL.
 */
extern void panel_info_render_test_columns ( float *value_x, float *third_x );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_INFO_H */
