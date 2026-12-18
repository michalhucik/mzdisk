/**
 * @file panel_map.h
 * @brief Model mapy bloků disku (Block Map): typy bloků, vlastníci, soubory, počty, pruh rozvržení, výběr.
 *
 * Unifikuje tři API (FSMZ, CP/M, MRS) do společného modelu: typ každého
 * bloku, jeho vlastník (soubor), seznam souborů s počtem bloků, úseků
 * a barvou z palety, počty bloků podle typu (USAGE), pruh rozvržení disku
 * v bajtech a výběr souboru jako identitu (st_PANEL_MAP_FILE_KEY), která
 * přežije přepočet. Vlastníky počítá model sám z disku (ne z dat
 * adresářových panelů), takže je mapa správná i po zápisu z Hexdumpu nebo
 * Raw I/O. Přepočet po zápisu řídí session (`views_stale`,
 * mzdisk_session_views_frame()).
 *
 * Barvy D4 (konstanty PANEL_MAP_COL_*, paleta panel_map_palette) nejsou
 * tokeny uikit; render je bere odtud. Hodnoty jsou doslova
 * z `devdocs/mzdisk/10-redesign/concepts/d4-map.spec.md` ve tvaru 0xRRGGBB.
 *
 * Texty modelu (popisky typů a segmentů pruhu) jsou msgid značené N_();
 * překládá je až render přes _().
 *
 * Architektura panel-split:
 *   panel_map.h/.c       - datový model + logika naplnění (čisté C)
 *   panel_map_imgui.cpp  - ImGui rendering (C++)
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_MAP_H
#define MZDISK_PANEL_MAP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_cpm/mzdsk_cpm.h"


/** @brief Maximální počet bloků v mapě (FSMZ: 160*16=2560, CP/M: 4096, MRS: 1440). */
#define PANEL_MAP_MAX_BLOCKS 4096

/** @brief Počet bloků v boot track mapě (stopa 1 CP/M a MRS disků = 16 FSMZ sektorů). */
#define PANEL_MAP_BOOT_BLOCKS 16

/** @brief Maximální počet segmentů pruhu rozvržení (jeden na každou kategorii USAGE). */
#define PANEL_MAP_MAX_LAYOUT_SEGMENTS 9

/** @brief Maximální počet souborů v modelu (CP/M HD má až 256 adresářových položek). */
#define PANEL_MAP_MAX_FILES 256

/** @brief Počet barev palety souborů (panel_map_palette). */
#define PANEL_MAP_PALETTE_COUNT 8

/** @brief Vlastník bloku bez souboru (struktura, volno, mimo disk, sirotčí blok). */
#define PANEL_MAP_OWNER_NONE (-1)

/** @brief Nejmenší velikost buňky mřížky v logických px (panel_map_grid_cell_px()). */
#define PANEL_MAP_CELL_MIN 10

/** @brief Největší velikost buňky mřížky v logických px (panel_map_grid_cell_px()). */
#define PANEL_MAP_CELL_MAX 28

/** @brief Mezera mezi buňkami mřížky v logických px. */
#define PANEL_MAP_CELL_GAP 2


/* =====================================================================
 *  Barvy D4 (0xRRGGBB, doslova z d4-map.spec.md)
 * ===================================================================== */

/** @brief Systémové bloky, boot a rezervované stopy CP/M (buňka, pruh, USAGE). */
#define PANEL_MAP_COL_SYSTEM        0x4A4F57u
/** @brief Bootstrap FSMZ a invertovaná stopa. */
#define PANEL_MAP_COL_BOOTSTRAP     0xFFA057u
/** @brief Metadata (FSMZ DINFO, MRS FAT). */
#define PANEL_MAP_COL_META          0xC2C6CCu
/** @brief Adresářové bloky. */
#define PANEL_MAP_COL_DIR           0x8B9099u
/** @brief Vadné bloky MRS. */
#define PANEL_MAP_COL_BAD           0xFF9592u
/**
 * @brief Souhrnná barva souborů v pruhu rozvržení a v USAGE (ne v mřížce, tam je paleta).
 *
 * R03 finální opravné vlny D4: `#62676F` místo `#696E77`, aby text "Files"
 * (PANEL_MAP_COL_BAR_TEXT `#EDEEF0`) v segmentu pruhu měl kontrast 4,90:1
 * (dřív 4,41:1, pod 4,5:1 pro 12 px text).
 */
#define PANEL_MAP_COL_FILES         0x62676Fu
/** @brief Obrys duté volné buňky (1 px, bez výplně). */
#define PANEL_MAP_COL_FREE_OUTLINE  0x363A3Fu
/** @brief Čáry šrafy (Over area FSMZ, Not on disk MRS). */
#define PANEL_MAP_COL_HATCH         0x363A3Fu
/** @brief Podklad šrafy. */
#define PANEL_MAP_COL_HATCH_BG      0x18191Bu
/** @brief Plocha segmentu Free v pruhu rozvržení. */
#define PANEL_MAP_COL_BAR_FREE      0x18191Bu
/** @brief Text uvnitř segmentu Files v pruhu rozvržení. */
#define PANEL_MAP_COL_BAR_TEXT      0xEDEEF0u
/** @brief Rámeček buňky pod ukazatelem myši (1 px). */
#define PANEL_MAP_COL_HOVER         0xEDEEF0u
/** @brief Vnější rámeček vybraného bloku (2 px). */
#define PANEL_MAP_COL_SEL_OUTER     0xEDEEF0u
/** @brief Vnitřní rámeček vybraného bloku (1 px). */
#define PANEL_MAP_COL_SEL_INNER     0x111113u
/**
 * @brief Krytí ztlumených buněk souborů (MAP_BLOCK_FILE) při výběru souboru v procentech.
 *
 * Šrafa a duté volné buňky se netlumí. Struktury mají vlastní krytí
 * PANEL_MAP_DIM_STRUCT_ALPHA_PCT.
 */
#define PANEL_MAP_DIM_ALPHA_PCT     40

/**
 * @brief Krytí ztlumených struktur při výběru souboru v procentech (R04 finální opravné vlny D4).
 *
 * Platí pro všechny plné buňky kromě souborů: System (i rezervované),
 * Bootstrap, Metadata / FAT, Directory, Bad a buňky BOOT TRACK; tlumí se
 * i čtvereček barvy jen v mřížce a boot řadě, ne v USAGE. Při 40 % splývala
 * ztlumená buňka System (`#282A2E`) s vnitřkem volné buňky `#111113`
 * (ΔE00 7,7); při 70 % je `#393C43` a ΔE00 proti `#111113` 13,7 (kritérium >= 13,2)
 * (měření v DECISIONS.md, Finální opravná vlna D4). Omezení: hodnota 0..100.
 */
#define PANEL_MAP_DIM_STRUCT_ALPHA_PCT 70


/**
 * @brief Unifikovaný typ bloku pro vizualizaci.
 *
 * Mapuje specifické typy z FSMZ/CP/M/MRS do společné sady. Hodnoty jsou
 * indexy do st_PANEL_MAP_DATA::counts, proto MAP_BLOCK_NOT_ON_DISK musí
 * zůstat poslední.
 */
typedef enum en_MAP_BLOCK_TYPE {
    MAP_BLOCK_FREE = 0,         /**< Volný blok (CP/M, MRS; FSMZ jen v souborové oblasti farea .. blocks - 1, M7). */
    MAP_BLOCK_FILE,             /**< Souborový blok (FSMZ USED, CP/M obsazený mimo adresář, MRS FAT 1..max). */
    MAP_BLOCK_SYSTEM,           /**< Systémový/boot blok (FSMZ blok 0 a volné buňky pod farea (M7), boot řada CP/M a MRS, MRS FAT 0xFF). */
    MAP_BLOCK_META,             /**< Metadata (FSMZ DINFO, MRS FAT). */
    MAP_BLOCK_DIR,              /**< Adresářový blok (FSMZ DIR, CP/M AL0/AL1, MRS 0xFD). */
    MAP_BLOCK_BOOTSTRAP,        /**< Bootstrap loader (FSMZ, boot řada CP/M a MRS). */
    MAP_BLOCK_BAD,              /**< Vadný blok (MRS 0xFE). */
    MAP_BLOCK_RESERVED,         /**< Rezervovaný blok; model ho nenastavuje (rezervované stopy CP/M leží mimo bloky, viz system_tracks), hodnota zůstává kvůli kompatibilitě. */
    MAP_BLOCK_OVER,             /**< Blok za hranicí souborové oblasti FSMZ (OVER_FAREA). */
    MAP_BLOCK_NOT_ON_DISK,      /**< MRS blok, jehož stopa (fsmrs_block2trsec()) v obraze není. */
} en_MAP_BLOCK_TYPE;


/**
 * @brief Identita souboru napříč přepočty mapy (výběr, "Show in Directory").
 *
 * Dva klíče označují tentýž soubor, právě když se shodují všechny tři
 * členy (jméno, user, id).
 *
 * @par Invarianty:
 * - name[] je vždy ukončené nulou.
 * - CP/M: user 0-15, id == -1; FSMZ a MRS: user == -1.
 */
typedef struct st_PANEL_MAP_FILE_KEY {
    char name[32];  /**< CP/M a MRS "NAME.EXT" v ASCII (bez tečky při prázdné příponě); FSMZ surové bajty Sharp MZ ASCII do terminátoru, render je převádí podle kódování session jako adresář. */
    int user;       /**< CP/M user 0-15; FSMZ a MRS -1. */
    int id;         /**< MRS file_id; FSMZ slot v adresáři (dir.position - 2 jako panel_fsmz); CP/M -1. */
} st_PANEL_MAP_FILE_KEY;


/**
 * @brief Jeden soubor mapy (řádek FILES).
 *
 * @par Invarianty:
 * - blocks == počet bloků b mřížky s owner[b] == index souboru.
 * - blocks == 0 právě když first_block == -1 a fragments == 0.
 * - 0 <= color < PANEL_MAP_PALETTE_COUNT.
 */
typedef struct st_PANEL_MAP_FILE {
    st_PANEL_MAP_FILE_KEY key;  /**< Identita souboru. */
    int blocks;                 /**< Počet bloků souboru v mřížce. */
    int fragments;              /**< Počet souvislých úseků. */
    int first_block;            /**< Nejnižší blok, -1 bez bloků. */
    int color;                  /**< Index do panel_map_palette (0..PANEL_MAP_PALETTE_COUNT-1). */
} st_PANEL_MAP_FILE;


/**
 * @brief Jeden segment pruhu rozvržení disku.
 *
 * Kategorie a pořadí segmentů odpovídají řádkům USAGE (System, Bootstrap,
 * Metadata, Directory, Files, Bad, Free, Over area / Not on disk), segment
 * vzniká jen pro kategorii s nenulovou velikostí. Všechny velikosti jsou
 * v bajtech (u CP/M i rezervované stopy, oprava smíchaných jednotek
 * Alloc Map).
 *
 * @par Invarianty:
 * - label != NULL, size_bytes > 0.
 * - label a detail ukazují na statické msgid (N_()), render je překládá _().
 */
typedef struct st_PANEL_MAP_LAYOUT_SEGMENT {
    const char *label;          /**< Název kategorie (msgid, stejný jako panel_map_type_label()). */
    const char *detail;         /**< Doplňující popis pro bublinu (msgid), NULL = žádný. */
    uint32_t size_bytes;        /**< Velikost segmentu v bajtech. */
    en_MAP_BLOCK_TYPE type;     /**< Typ bloku pro barvu (CP/M rezervované stopy = MAP_BLOCK_SYSTEM). */
} st_PANEL_MAP_LAYOUT_SEGMENT;


/**
 * @brief Datový model mapy bloků (jeden na session, `session->map_data`).
 *
 * Naplní ho panel_map_load(); výběr mění panel_map_select_block(),
 * panel_map_select_file() a panel_map_clear_selection().
 *
 * @par Invarianty (po panel_map_load()):
 * - blocks[], owner[] jsou platné pro [0..block_count).
 * - owner[b] je PANEL_MAP_OWNER_NONE nebo index do files[0..file_total);
 *   owner[b] >= 0 jen u blocks[b] == MAP_BLOCK_FILE (soubor bez souboru
 *   v adresáři, tzv. sirotčí blok, má typ FILE a vlastníka NONE).
 * - Součet counts[] == block_count; u BOOT_ONLY (block_count == 0)
 *   == boot_block_count (počty boot řady, jediné zobrazené buňky).
 * - FSMZ: žádný blok b < fsmz_farea není MAP_BLOCK_FREE (M7, volné buňky
 *   pod souborovou oblastí jsou MAP_BLOCK_SYSTEM).
 * - has_selection == false => sel_file == -1 && sel_block == -1.
 * - has_selection == true => 0 <= sel_file < file_total,
 *   files[sel_file].key odpovídá selection a sel_block je -1 nebo blok
 *   s owner[sel_block] == sel_file.
 *
 * @par Ownership:
 * Hodnotový typ, nevlastní dynamickou paměť; texty segmentů jsou statické.
 */
typedef struct st_PANEL_MAP_DATA {
    bool is_loaded;                                 /**< Mřížka (nebo u BOOT_ONLY boot řada) je naplněná. */
    en_MZDSK_FS_TYPE fs_type;                       /**< Typ FS z detekce. */
    int block_count;                                /**< Počet bloků mřížky (BOOT_ONLY a UNKNOWN: 0). */
    uint32_t block_size;                            /**< Velikost bloku v bajtech (FSMZ 256, MRS 512, CP/M z DPB; BOOT_ONLY 256). */
    int system_tracks;                              /**< CP/M systémové absolutní stopy mimo mřížku: DPB OFF krát části logické stopy (P-CP/M80 10x512: válec = 2), u P-CP/M80 + boot stopa za datovou oblastí; jinak 0. */
    st_MZDSK_CPM_DPB cpm_dpb;                       /**< Kopie DPB pro převod bloku na stopu (platná jen pro CP/M). */
    en_MAP_BLOCK_TYPE blocks[PANEL_MAP_MAX_BLOCKS]; /**< Typ každého bloku. */
    int16_t owner[PANEL_MAP_MAX_BLOCKS];            /**< Index vlastníka do files[], nebo PANEL_MAP_OWNER_NONE. */
    int counts[MAP_BLOCK_NOT_ON_DISK + 1];          /**< Počet bloků podle typu (index en_MAP_BLOCK_TYPE). */

    int file_total;                                 /**< Počet platných položek files[] (nejvýš PANEL_MAP_MAX_FILES). */
    st_PANEL_MAP_FILE files[PANEL_MAP_MAX_FILES];   /**< Soubory v pořadí adresáře. */

    /* boot track mapa (CP/M, MRS a BOOT_ONLY) */
    bool has_boot_map;                                      /**< Boot řada je naplněná. */
    int boot_block_count;                                   /**< Počet bloků v boot řadě (16). */
    en_MAP_BLOCK_TYPE boot_blocks[PANEL_MAP_BOOT_BLOCKS];   /**< Typ každého bloku boot řady. */

    /* pruh rozvržení disku */
    bool has_disk_layout;                                                   /**< Pruh je naplněný (aspoň jeden segment). */
    int layout_segment_count;                                               /**< Počet segmentů. */
    st_PANEL_MAP_LAYOUT_SEGMENT layout_segments[PANEL_MAP_MAX_LAYOUT_SEGMENTS]; /**< Segmenty v pořadí USAGE. */
    uint32_t layout_total_bytes;                                            /**< Součet size_bytes segmentů. */

    /* DINFO FSMZ (platné jen pro FSMZ s přečteným DINFO, jinak 0 / false) */
    bool fsmz_has_dinfo;                    /**< DINFO (blok 15) se přečetl; pole fsmz_* jsou platná. */
    int fsmz_farea;                         /**< DINFO farea: první blok souborové oblasti (bloky pod ním jsou System, M7). */
    int fsmz_last_block;                    /**< DINFO `blocks`: blok za souborovou oblastí, který disketový BASIC nepoužívá (Info řádek Reserved). */
    int fsmz_dinfo_used;                    /**< DINFO `used`: čítač obsazených bloků (Info ho porovná s fsmz_farea + fsmz_bitmap_bits, upozornění K01). */
    int fsmz_bitmap_bits;                   /**< Počet VŠECH nastavených bitů bitmapy DINFO pro bloky farea .. blocks (včetně bitu bloku `blocks`, který je ve výpisu Reserved); stejný rozsah počítá fsmz_tool_repair_dinfo() do `used`. */

    /* výběr souboru (přežije přepočet, hledá se podle selection) */
    bool has_selection;                     /**< Je vybraný soubor. */
    st_PANEL_MAP_FILE_KEY selection;        /**< Identita vybraného souboru (platná jen při has_selection). */
    int sel_file;                           /**< Index vybraného souboru do files[], -1 bez výběru. */
    int sel_block;                          /**< Vybraný blok (dvojitý rámeček), -1 bez výběru nebo u souboru bez bloků. */
    bool scroll_files;                      /**< Žádost renderu: v příštím snímku posunout FILES na vybraný řádek (klik do mřížky, šipky); render ho shodí. */
} st_PANEL_MAP_DATA;


/**
 * @brief Paleta barev souborů (0xRRGGBB, pořadí ze spec d4-map.spec.md).
 *
 * Index je st_PANEL_MAP_FILE::color.
 */
extern const uint32_t panel_map_palette[PANEL_MAP_PALETTE_COUNT];


/**
 * @brief Naplní model mapy bloků z otevřeného disku a zachová výběr.
 *
 * Podle typu FS spočítá typy bloků (FSMZ fsmz_tool_get_block_map(),
 * CP/M mzdsk_cpm_get_alloc_map() + AL0/AL1, MRS FAT z fsmrs_init() nad
 * aktuálním obsahem disku), vlastníky (CP/M z raw adresáře, FSMZ z polí
 * `block` a `size` adresáře se souvislým během oříznutým začátkem dalšího
 * souboru a u ftype 03h s řetězem odkazů v bajtech 254-255 bloků, pravidlo
 * R9 je hypotéza; MRS z hodnoty FAT = file_id), seznam souborů
 * v pořadí adresáře, počty, barvy a pruh rozvržení. MRS bloky, jejichž
 * stopa v obraze není (disc->tracks_rules), jsou MAP_BLOCK_NOT_ON_DISK.
 * FSMZ: volné buňky pod souborovou oblastí (blok < DINFO farea, včetně
 * bloku 0 bez platné IPLPRO) jsou MAP_BLOCK_SYSTEM, ne MAP_BLOCK_FREE (M7):
 * Free mapy je tak shodné s Free Info (panel_map_fs_usage()); pole
 * fsmz_has_dinfo, fsmz_farea, fsmz_last_block, fsmz_dinfo_used
 * a fsmz_bitmap_bits se naplní z DINFO.
 *
 * Barvy: soubory v pořadí adresáře, soubor s indexem i začne na barvě
 * `i % 8` a od ní cyklicky dostane první barvu palety, kterou nemá žádný
 * už obarvený soubor s během sousedícím na disku (blok b-1 nebo b+1);
 * když jsou obsazené všechny, `i % 8`.
 *
 * Výběr: byl-li před voláním vybraný soubor, znovu se najde podle klíče
 * (jméno, user, id); vybraný blok zůstane, pokud dál patří souboru, jinak
 * se nastaví na jeho první blok. Nenajde-li se, výběr se zruší.
 *
 * @param data   Model (při prvním volání vynulovaný nebo s has_selection == false).
 * @param disc   Otevřený diskový obraz; čte se (sektorové I/O přes cache disku).
 * @param detect Výsledek auto-detekce FS (CP/M DPB, MRS fat_block).
 *
 * @pre data, disc a detect nejsou NULL; disk nepatří běžící úloze session (UI vlákno).
 * @post is_loaded == true, pokud se podařilo načíst mřížku (BOOT_ONLY: boot řadu);
 *       UNKNOWN a chyba čtení: is_loaded == false, block_count == 0.
 * @note Vedlejší efekt: čtení sektorů disku (mění obsah disc->cache).
 */
extern void panel_map_load ( st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect );


/**
 * @brief Obsazenost souborového systému v blocích, společná pro Info a Block Map.
 *
 * Info a Block Map berou obsazenost ze stejného zdroje (ruling D5 k posudku
 * konceptů v1, `d5-info-states.spec.md`, oddíl "Zdroj obsazenosti"): typy
 * bloků modelu mapy (CP/M alokační mapa, FSMZ bitmapa DINFO a kategorie
 * fsmz_tool_get_block_map(), MRS FAT). Celek je jen oblast FS; bloky za
 * hranicí (FSMZ "Over area" za blokem `blocks`, MRS "Not on disk") do něj
 * nepatří.
 *
 * @par Invarianty (valid == true):
 * - total == system + used + free + reserved + bad.
 * - used == used_files + used_bootstrap + used_meta + used_dir.
 * - FSMZ: reserved <= 1, bad == 0; MRS a CP/M: reserved == 0; CP/M: system == 0.
 *
 * @par Ownership:
 * Hodnotový typ bez ukazatelů.
 */
typedef struct st_PANEL_MAP_FS_USAGE {
    bool valid;             /**< false: BOOT_ONLY, UNKNOWN, mapa nenačtená (ostatní členy jsou 0). */
    int system;             /**< FSMZ bloky 0 .. farea-1 (IPLPRO, DINFO, adresář, volné buňky); MRS FAT 0xFF; CP/M 0 (rezervované stopy nejsou bloky). */
    int used;               /**< FSMZ obsazené bloky (Files + Bootstrap) v farea .. blocks-1; MRS FAT + adresář + soubory; CP/M adresář + soubory. */
    int free;               /**< Volné bloky v oblasti FS (FSMZ jen farea .. blocks-1). */
    int reserved;           /**< FSMZ blok `blocks` (1, leží-li v mřížce), jinak 0. */
    int bad;                /**< MRS vadné bloky (FAT 0xFE), jinak 0. */
    int total;              /**< Součet pěti řádků; MRS bez Not on disk, FSMZ bez Over area. */
    int used_files;         /**< Rozpad Used pro bublinu: souborové bloky (MAP_BLOCK_FILE). */
    int used_bootstrap;     /**< Rozpad Used: bootstrap (FSMZ MAP_BLOCK_BOOTSTRAP v souborové oblasti). */
    int used_meta;          /**< Rozpad Used: metadata (MRS FAT, MAP_BLOCK_META). */
    int used_dir;           /**< Rozpad Used: adresářové bloky (CP/M AL0/AL1, MRS 0xFD). */
} st_PANEL_MAP_FS_USAGE;


/**
 * @brief Spočítá obsazenost FS z typů bloků načteného modelu mapy.
 *
 * Prochází blocks[] podle pozice:
 * - FSMZ (vyžaduje fsmz_has_dinfo): b < fsmz_farea je System; fsmz_farea
 *   <= b < fsmz_last_block podle typu (FILE, BOOTSTRAP = Used, FREE =
 *   Free); b == fsmz_last_block je Reserved; bloky za ním (Over area)
 *   se nepočítají.
 * - MRS a CP/M podle typu: SYSTEM (a RESERVED) = System, META, DIR, FILE,
 *   BOOTSTRAP = Used, FREE = Free, BAD = Bad; MAP_BLOCK_NOT_ON_DISK
 *   a MAP_BLOCK_OVER mimo celek.
 *
 * @param map Načtený model (panel_map_load()); smí být NULL.
 * @param out Výstup; smí být NULL (pak jen návratová hodnota). Při
 *            false je vynulovaný (valid == false).
 * @return true = obsazenost spočítaná (FSMZ s DINFO, CP/M nebo MRS
 *         s načtenou mřížkou); false = NULL model, BOOT_ONLY, UNKNOWN,
 *         nenačtená mřížka nebo FSMZ bez DINFO.
 * @note Bez vedlejších efektů, disk nečte.
 */
extern bool panel_map_fs_usage ( const st_PANEL_MAP_DATA *map, st_PANEL_MAP_FS_USAGE *out );


/**
 * @brief Vrátí počet obsazených bloků mřížky ("used" bubliny pruhu).
 *
 * Součet counts[] kromě MAP_BLOCK_FREE, MAP_BLOCK_OVER a
 * MAP_BLOCK_NOT_ON_DISK. Rezervované stopy CP/M (system_tracks) nejsou
 * bloky a nezapočítávají se.
 *
 * @param data Model; NULL = 0.
 * @return Počet obsazených bloků (>= 0).
 */
extern int panel_map_used_count ( const st_PANEL_MAP_DATA *data );


/**
 * @brief Jeden řádek seznamu USAGE (kategorie s nenulovým počtem).
 *
 * @par Invarianty:
 * - value > 0.
 * - is_tracks == true jen u type == MAP_BLOCK_SYSTEM na CP/M disku
 *   (rezervované stopy leží mimo bloky mřížky).
 */
typedef struct st_PANEL_MAP_USAGE_ROW {
    en_MAP_BLOCK_TYPE type;     /**< Kategorie (barva, způsob kreslení čtverečku, název panel_map_type_label()). */
    int value;                  /**< Počet bloků kategorie; při is_tracks počet rezervovaných stop CP/M. */
    bool is_tracks;             /**< true = value jsou stopy (render ukáže "N tracks"), false = bloky. */
} st_PANEL_MAP_USAGE_ROW;


/**
 * @brief Naplní řádky USAGE v pořadí spec d4-map.spec.md.
 *
 * Pořadí kategorií je stejné jako u segmentů pruhu rozvržení: System,
 * Bootstrap, Metadata, Directory, Files, Bad, Free, Over area, Not on
 * disk. Kategorie s nulovým počtem se vynechá. U CP/M s rezervovanými
 * stopami (system_tracks > 0) je řádek System počet stop (is_tracks).
 * U BOOT_ONLY jsou counts[] počty boot řady (panel_map_load()), takže
 * řádky popisují 16 bloků boot stopy.
 *
 * @param data     Načtený model; NULL = 0 řádků.
 * @param rows     Výstupní pole; NULL = 0 řádků.
 * @param max_rows Kapacita rows (stačí PANEL_MAP_MAX_LAYOUT_SEGMENTS); při menší se zapíše jen prvních max_rows řádků.
 * @return Počet zapsaných řádků (0..max_rows).
 */
extern int panel_map_usage_rows ( const st_PANEL_MAP_DATA *data, st_PANEL_MAP_USAGE_ROW *rows, int max_rows );


/**
 * @brief Vybere soubor, kterému patří blok (klik do mřížky).
 *
 * @param data  Model.
 * @param block Číslo bloku mřížky.
 * @return true = blok patří souboru, ten je vybraný a sel_block == block;
 *         false = blok mimo rozsah nebo bez vlastníka (volno, struktura,
 *         mimo disk), výběr je zrušený.
 * @pre data != NULL.
 */
extern bool panel_map_select_block ( st_PANEL_MAP_DATA *data, int block );


/**
 * @brief Vybere soubor podle indexu (klik do FILES, šipky).
 *
 * @param data     Model.
 * @param file_idx Index do files[].
 * @return true = vybraný, sel_block == files[file_idx].first_block;
 *         false = index mimo 0..file_total-1, výběr se nemění.
 * @pre data != NULL.
 */
extern bool panel_map_select_file ( st_PANEL_MAP_DATA *data, int file_idx );


/**
 * @brief Posune výběr v seznamu FILES o `delta` řádků (šipky nahoru a dolů).
 *
 * Bez výběru vybere při delta > 0 první a při delta < 0 poslední soubor.
 * S výběrem se cíl ořízne na 0..file_total-1; je-li stejný jako dosavadní
 * výběr (kraj seznamu), nic se nemění. Výběr jde přes
 * panel_map_select_file() (sel_block = první blok souboru).
 *
 * @param data  Model; NULL = false.
 * @param delta Posun (-1 nahoru, +1 dolů); 0 = false.
 * @return true = výběr se změnil; false = beze změny (bez souborů, na kraji, delta 0).
 */
extern bool panel_map_select_step ( st_PANEL_MAP_DATA *data, int delta );


/**
 * @brief Zruší výběr souboru (Esc, klik do volné buňky).
 *
 * @param data Model; NULL = nic.
 * @post has_selection == false, sel_file == -1, sel_block == -1.
 */
extern void panel_map_clear_selection ( st_PANEL_MAP_DATA *data );


/**
 * @brief Složí text "stopa / sektory" bloku pro SELECTED a bublinu.
 *
 * Stopa je absolutní stopa obrazu, sektory jsou ID fyzických sektorů
 * číslovaná od 1 (jako Geometry). Blok v jednom sektoru: "9 / 8"; blok
 * přes více sektorů jedné stopy: "29 / 4-7"; blok přes hranu stopy:
 * "29 / 8 - 30 / 2". Převod: FSMZ fsmz_block2trsec(), MRS
 * fsmrs_block2trsec(), CP/M vzorec mzdsk_cpm_block_to_physical() pro
 * první i poslední 128B záznam bloku (4 záznamy na 512B sektor jako
 * knihovna).
 *
 * @param data  Načtený model.
 * @param disc  Disk; jeho tracks_rules ověří, že stopa v obraze je (smí být NULL = bez ověření).
 * @param block Číslo bloku mřížky.
 * @param buf   Výstupní buffer.
 * @param size  Velikost bufferu.
 * @return true = text v buf; false = blok mimo rozsah, stopa mimo obraz,
 *         FS bez mřížky nebo neplatný buffer (buf je pak prázdný, je-li size > 0).
 */
extern bool panel_map_block_location ( const st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc, int block,
                                       char *buf, size_t size );


/**
 * @brief Spočítá velikost buňky mřížky a počet sloupců z plochy.
 *
 * s = clamp(floor(sqrt(w * h / n)) - 2, PANEL_MAP_CELL_MIN, PANEL_MAP_CELL_MAX),
 * sloupce = floor(w / (s + PANEL_MAP_CELL_GAP)), nejméně 1. Je-li
 * blocks_per_track > 0 a vejde se aspoň jedna celá stopa, sloupce se
 * zaokrouhlí dolů na násobek blocks_per_track (FSMZ 16, MRS 9, CP/M 0).
 * Kdyby pak mřížka (ceil(n / sloupce) řádků) přetekla výšku h, buňka se
 * zmenšuje po 1 px a sloupce se přepočítají, dokud se nevejde. Při nejmenší
 * buňce se mřížka nemusí vejít na výšku (posuv).
 *
 * @param w                Šířka plochy mřížky v logických px.
 * @param h                Výška plochy mřížky v logických px.
 * @param n                Počet bloků (<= 0 se bere jako 1).
 * @param blocks_per_track Bloků na stopu pro zaokrouhlení sloupců; 0 = bez zaokrouhlení.
 * @param columns          Výstup: počet sloupců (>= 1); NULL = nevracet.
 * @return Velikost buňky v logických px (PANEL_MAP_CELL_MIN..PANEL_MAP_CELL_MAX).
 */
extern int panel_map_grid_cell_px ( float w, float h, int n, int blocks_per_track, int *columns );


/**
 * @brief Spočítá šířky segmentů pruhu (rozvržení Block Map, obsazenost Info) v poměru velikostí.
 *
 * Segment s nenulovou velikostí dostane floor(total_w * size / součet),
 * nejméně @p min_w; segment s nulovou velikostí šířku 0 (nekreslí se).
 * Rozdíl mezi @p total_w a součtem šířek (zbytek po zaokrouhlení dolů
 * i přídavek za minimální šířky) jde nejširšímu segmentu (při shodě
 * prvnímu z nich), takže součet šířek je přesně @p total_w. Zaokrouhlení
 * dolů je oříznutí na celé číslo (hodnoty jsou nezáporné), bez libm.
 *
 * @param sizes   Velikosti segmentů (bajty nebo bloky, stejná jednotka); n položek.
 * @param n       Počet segmentů (<= 0 = nic se nezapíše).
 * @param total_w Šířka pruhu v px (>= 0).
 * @param min_w   Nejmenší šířka segmentu s nenulovou velikostí v px.
 * @param out     Výstup: n šířek v px.
 * @post Součet velikostí 0 nebo total_w <= 0: všechny šířky 0. Jinak součet
 *       šířek == total_w; nejširší segment může při velkém @p min_w a mnoha
 *       malých segmentech vyjít menší (pruh je pak plný až po pravý okraj).
 * @pre sizes != NULL a out != NULL, je-li n > 0.
 */
extern void panel_map_bar_widths ( const uint64_t *sizes, int n, float total_w, float min_w, float *out );


/**
 * @brief Vrátí název kategorie bloku pro USAGE a pruh (msgid, překlad až v renderu).
 *
 * MAP_BLOCK_META je u MRS "FAT", jinde "Metadata".
 *
 * @param type Typ bloku.
 * @param fs   Typ FS.
 * @return Statický msgid ("System", "Files", ...); neznámý typ "Unknown".
 */
extern const char *panel_map_type_label ( en_MAP_BLOCK_TYPE type, en_MZDSK_FS_TYPE fs );


/**
 * @brief Krytí ztlumené buňky daného typu při výběru souboru (R04).
 *
 * Soubory (MAP_BLOCK_FILE, i bez vlastníka) PANEL_MAP_DIM_ALPHA_PCT,
 * ostatní plné typy (struktury: System, Reserved, Metadata / FAT,
 * Directory, Bootstrap, Bad) PANEL_MAP_DIM_STRUCT_ALPHA_PCT. Volné buňky
 * (dutý obrys) a šrafa (Over area, Not on disk) se netlumí: 100.
 *
 * @param type Typ bloku.
 * @return Krytí v procentech (0..100).
 */
extern int panel_map_dim_alpha_pct ( en_MAP_BLOCK_TYPE type );


/**
 * @brief Akce, kterou mapa bloků v daném snímku žádá po rámu okna.
 */
typedef enum en_PANEL_MAP_ACTION {
    PANEL_MAP_ACTION_NONE = 0,      /**< Nic. */
    PANEL_MAP_ACTION_SHOW_IN_DIR    /**< "Show in Directory" (tlačítko nebo Enter): ukázat vybraný soubor (data->selection) v Directory. */
} en_PANEL_MAP_ACTION;


/**
 * @brief Vykreslí mapu bloků podle d4-map.spec.md (ImGui rendering, panel_map_imgui.cpp).
 *
 * Souhrn (počet a velikost bloků), pruh rozvržení, vlevo BOOT TRACK
 * a mřížka bloků (barvy souborů z palety, dutá volná buňka, šrafa Over
 * area / Not on disk, ztlumení ostatních obsazených buněk při výběru),
 * vpravo USAGE, FILES a SELECTED s tlačítkem "Show in Directory".
 * Disk bez FS (UNKNOWN) ukáže prázdný stav, BOOT_ONLY jen BOOT TRACK,
 * USAGE a větu. Klik do buňky souboru nebo na řádek FILES soubor vybere,
 * klik do buňky bez souboru výběr zruší. Klávesy (jen ve fokusovaném okně,
 * bez aktivního prvku, popupu a modálu): šipky nahoru a dolů mění výběr
 * (panel_map_select_step()), Enter = Show in Directory, Esc zruší výběr.
 *
 * @param data         Model (mění se jen výběr).
 * @param disc         Disk pro převod bloku na stopu a sektory v SELECTED
 *                     a v bublině (panel_map_block_location()); smí být NULL.
 * @param fsmz_charset Kódování jmen FSMZ jako v adresáři session
 *                     (en_MZDSK_NAME_CHARSET, konfigurace fsmz_name_charset);
 *                     u CP/M a MRS se nepoužije.
 * @return PANEL_MAP_ACTION_SHOW_IN_DIR, když uživatel v tomto snímku žádá
 *         ukázat vybraný soubor v Directory (výběr je pak platný); jinak
 *         PANEL_MAP_ACTION_NONE. Přepnutí panelu a panel_X_reveal() dělá volající.
 * @pre data != NULL; uvnitř okna plochy panelu, UI vlákno; disk nepatří běžící úloze.
 */
extern en_PANEL_MAP_ACTION panel_map_render ( st_PANEL_MAP_DATA *data, st_MZDSK_DISC *disc, int fsmz_charset );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_MAP_H */
