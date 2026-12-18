/**
 * @file panel_hexdump.h
 * @brief Hexdump panel - prohlížeč sektorových/blokových dat.
 *
 * Zobrazuje hexdump vybraného sektoru nebo bloku disku.
 * Podporuje dva režimy adresování:
 * - Track/Sector: přímá navigace stopou a sektorem (1 sektor)
 * - Block: univerzální blokové adresování s konfigurovatelným
 *   počátkem (origin track/sector), prvním číslem bloku a počtem
 *   sektorů na blok. Umožňuje pokrýt libovolný FS (FSMZ, CP/M, MRS).
 *
 * V blokovém režimu je konfigurovatelné pořadí procházení sektorů:
 * - ID: sekvenční postup podle sector ID (1, 2, 3, ...), přeskakuje
 *   nesekvenční ID - emuluje chování řadiče disketové jednotky.
 * - Phys: postup podle fyzické pozice v DSK obrazu (sinfo[] pole),
 *   zachycuje všechny sektory včetně nesekvenčních.
 *
 * Model dávky D5 (logika bez ImGui, testy `test_gui_panel_hexdump`):
 * inspektor kurzoru (panel_hexdump_cursor_info(): stopa a sektor pod
 * kurzorem, File offset v souboru DSK, hodnoty), Auto inverze podle stopy
 * (rozhodnutí 5), navigace včetně PgUp a PgDn (panel_hexdump_navigate()),
 * čekající akce modálu #41 Unsaved Changes (navigace, konec editace, Save
 * s neuloženou editací), klávesy editace (panel_hexdump_handle_keys(),
 * render jen sbírá klávesy do st_HEXDUMP_KEYS) a zápis s chybovým modálem
 * (panel_hexdump_write(), rozhodnutí 6).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_HEXDUMP_H
#define MZDISK_PANEL_HEXDUMP_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "dialogs.h"

/* Forward deklarace pro Raw I/O datový model (panel_raw_io.h includuje tuto
   hlavičku, opačný include by byl cyklus; pre-flight D5, N16) */
struct st_PANEL_RAW_IO_DATA;


/** @brief Maximální velikost jednoho sektoru v bajtech. */
#define PANEL_HEXDUMP_MAX_SECTOR_SIZE 1024

/** @brief Maximální počet sektorů na blok. */
#define PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK 8

/**
 * @brief Maximální velikost datového bufferu hexdumpu.
 *
 * Musí pojmout celý blok (max_sectors_per_block * max_sector_size).
 */
#define PANEL_HEXDUMP_MAX_DATA ( PANEL_HEXDUMP_MAX_SECTOR_SIZE * PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK )


/**
 * @brief Barva bajtu 0x00 a tečky za netisknutelný znak v ASCII sloupci (0xRRGGBB, K19).
 *
 * Jediná nová barva Hexdumpu D5 (ruling D5 "barva ztlumených bajtů 00",
 * pre-flight N6): ostatní barvy pohledu jsou existující tokeny uikit
 * `UI_COL_*`. Kontrast 4,64:1 na zebře `#1A1A1C`.
 */
#define PANEL_HEXDUMP_COL_ZERO 0x80848Du

/** @brief Rozteč bajtu v hex sloupci (logické px, K18). */
#define PANEL_HEXDUMP_BYTE_PITCH 24

/** @brief Mezera navíc mezi skupinami po 8 bajtech (logické px, K18). */
#define PANEL_HEXDUMP_GROUP_GAP 8

/** @brief Rozteč znaku v ASCII sloupci (logické px, K18; 16 znaků = 128 px). */
#define PANEL_HEXDUMP_CHAR_PITCH 8

/** @brief Výška řádku hex pohledu (logické px, K14, ruling 18 px). */
#define PANEL_HEXDUMP_ROW_H 18

/** @brief Výška záhlaví hex pohledu (logické px). */
#define PANEL_HEXDUMP_HEADER_H 28

/** @brief Šířka inspektoru kurzoru (logické px, rozhodnutí 4). */
#define PANEL_HEXDUMP_INSPECTOR_W 280

/**
 * @brief Nejmenší šířka plochy panelu, od které se inspektor ukáže (logické px); pod ní se skryje sám.
 *
 * Původně 900 px (rám pohledu 601 px + mezera 19 px + inspektor 280 px). Od V08 je rám s posuvníkem
 * řádků o 8 px širší (609 px), proto 908: mezera rám - inspektor zůstane na hranici aspoň 19 px
 * i s posuvníkem (M5 review dodatečné vlny D5; zadání chce 16 px). Rozměry rámu jsou měřené
 * při měřítku 1,0 (headless test `test_hex_inspector_gap_at_threshold`).
 */
#define PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W 908

/**
 * @brief Počet bajtů na řádek hex pohledu.
 *
 * Jediná konstanta šířky řádku pro model (šipky nahoru a dolů, Home, End)
 * i render (sloupce, záhlaví "00" až "0F", hit test).
 */
#define PANEL_HEXDUMP_COLS 16


/**
 * @brief Režim zobrazení znaků v textovém sloupci hexdumpu.
 *
 * Určuje, jakým způsobem se převádějí bajty na zobrazitelné znaky
 * v ASCII sloupci hexdumpu.
 */
typedef enum en_HEXDUMP_CHARSET {
    HEXDUMP_CHARSET_RAW = 0,            /**< Raw bajty - printable ASCII (0x20-0x7E), ostatní '.'. */
    HEXDUMP_CHARSET_SHARPMZ_EU_ASCII,   /**< Sharp MZ EU -> ASCII (sharpmz_convert_to_ASCII). */
    HEXDUMP_CHARSET_SHARPMZ_JP_ASCII,   /**< Sharp MZ JP -> ASCII (sharpmz_jp_convert_to_ASCII). */
    HEXDUMP_CHARSET_SHARPMZ_EU_UTF8,    /**< Sharp MZ EU -> UTF-8. */
    HEXDUMP_CHARSET_SHARPMZ_JP_UTF8,    /**< Sharp MZ JP -> UTF-8. */
    HEXDUMP_CHARSET_SHARPMZ_EU_CG1,     /**< Sharp MZ EU ASCII -> video kód -> mzglyphs EU sada 1. */
    HEXDUMP_CHARSET_SHARPMZ_EU_CG2,     /**< Sharp MZ EU ASCII -> video kód -> mzglyphs EU sada 2. */
    HEXDUMP_CHARSET_SHARPMZ_JP_CG1,     /**< Sharp MZ JP ASCII -> video kód -> mzglyphs JP sada 1. */
    HEXDUMP_CHARSET_SHARPMZ_JP_CG2,     /**< Sharp MZ JP ASCII -> video kód -> mzglyphs JP sada 2. */
} en_HEXDUMP_CHARSET;


/**
 * @brief Režim adresování hexdumpu.
 *
 * Určuje, jakým způsobem uživatel naviguje na data na disku.
 */
typedef enum en_HEXDUMP_ADDR_MODE {
    HEXDUMP_ADDR_TRACK_SECTOR = 0,  /**< Přímé adresování stopou a sektorem. */
    HEXDUMP_ADDR_BLOCK,             /**< Blokové adresování s konfigurovatelným počátkem. */
} en_HEXDUMP_ADDR_MODE;


/**
 * @brief Pořadí procházení sektorů při sekvenčním čtení.
 *
 * Určuje, jak se postupuje od jednoho sektoru k dalšímu
 * při blokovém adresování (a budoucím raw importu/exportu).
 *
 * Na standardních Sharp MZ discích (sekvenční ID 1..N) se obě
 * varianty chovají identicky. Rozdíl nastává u disků s nesekvenčními
 * ID sektorů (např. LEMMINGS: sektory 1-9 + 22 na jedné stopě).
 */
typedef enum en_HEXDUMP_SECTOR_ORDER {
    HEXDUMP_SECTOR_ORDER_ID = 0,    /**< Podle ID - jako řadič: hledá sektor s ID+1 na stopě,
                                         pokud neexistuje, přejde na další stopu od jejího
                                         nejnižšího ID (obvykle 1). */
    HEXDUMP_SECTOR_ORDER_PHYS,      /**< Podle fyzické pozice: postupuje v pořadí uložení
                                         sektorů v DSK obrazu (sinfo[] pole). */
} en_HEXDUMP_SECTOR_ORDER;


/**
 * @brief Režim zpracování klávesového vstupu editace podle modifikátorů.
 *
 * Výsledek panel_hexdump_key_input_mode(); určuje, ze kterého zdroje se
 * v editačním režimu berou zapisovaná data (navigace šipkami, Home, End,
 * Tab a Escape platí ve všech režimech).
 */
typedef enum en_HEXDUMP_KEY_INPUT {
    HEXDUMP_KEY_INPUT_KEYS = 0,     /**< Bez Ctrl a Alt: hex sloupec z kláves (ImGui::IsKeyPressed),
                                         ASCII sloupec ze znakové fronty (panel_hexdump_ascii_char()). */
    HEXDUMP_KEY_INPUT_NONE,         /**< Ctrl bez Alt: zkratka aplikace, nic se nezapíše. */
    HEXDUMP_KEY_INPUT_CHARS_ONLY,   /**< Alt nebo Ctrl+Alt (AltGr): jen znaková fronta
                                         (io.InputQueueCharacters) v ASCII sloupci, hex sloupec
                                         nezapisuje nic. */
} en_HEXDUMP_KEY_INPUT;


/**
 * @brief Konfigurace blokového adresování.
 *
 * Definuje počátek blokového prostoru (origin track/sector),
 * číslo prvního bloku na tomto počátku a kolik fyzických sektorů
 * tvoří jeden blok.
 *
 * @par Příklady:
 * - Celý disk (FSMZ):  origin_track=0, origin_sector=1, first_block=0, sectors_per_block=1
 * - CP/M SD bloky:     origin_track=4, origin_sector=1, first_block=0, sectors_per_block=2
 * - CP/M HD bloky:     origin_track=4, origin_sector=1, first_block=0, sectors_per_block=4
 * - P-CP/M80 bloky:    origin_track=2, origin_sector=1, first_block=0, sectors_per_block=4,
 *                      cpm_map=true (pořadí stop strana 0, pak strana 1 pozpátku)
 * - MRS celý disk:     origin_track=0, origin_sector=1, first_block=0, sectors_per_block=1
 *
 * @par Invarianty:
 * - cpm_map == true jen tehdy, když generická pole odpovídají předvolbě
 *   panel_hexdump_preset_cpm() pro cpm_dpb (panel_hexdump_set_block_config()
 *   mapování jinak vypne); generická pole pak slouží jen k zobrazení.
 */
typedef struct st_HEXDUMP_BLOCK_CONFIG {
    uint16_t origin_track;          /**< Stopa, kde začíná blok first_block. */
    uint16_t origin_sector;         /**< Sektor ID (1-based), kde začíná blok first_block. */
    int32_t first_block;            /**< Číslo přiřazené prvnímu bloku na origin pozici. */
    uint16_t sectors_per_block;     /**< Počet fyzických sektorů na jeden blok (1, 2, 4, ...). */
    en_HEXDUMP_SECTOR_ORDER sector_order; /**< Pořadí procházení sektorů (ID nebo Phys). */
    bool cpm_map;                   /**< Každý sektor bloku počítá knihovna CP/M s cpm_dpb
                                         (panel_hexdump_cpm_sector_at(), nelineární pořadí stop: P-CP/M80,
                                         P-CP/M80 10x512, kde blok přesahuje ze strany 1 na stranu 0);
                                         sector_order se pak nepoužije. */
    st_MZDSK_CPM_DPB cpm_dpb;       /**< DPB pro cpm_map (platné jen při cpm_map == true). */
} st_HEXDUMP_BLOCK_CONFIG;


/**
 * @brief Akce, která čeká na volbu v modálu #41 Unsaved Changes.
 *
 * Vzniká jen v editaci s neuloženými změnami (edit_mode && edit_dirty).
 * Discard (panel_hexdump_pending_discard()) editaci zahodí a akci provede
 * (u SAVE, SAVE_AS, OPEN, RELOAD, CLOSE a EXIT ji provede volající), Cancel
 * (panel_hexdump_pending_cancel()) nechá editaci i změny beze změny.
 * OPEN (M4 dávky D6), CLOSE a EXIT (bug 2026-12-13-002) nabízejí v #41 navíc
 * Write (panel_hexdump_pending_write()): změny se zapíšou a akci pak provede
 * volající. RELOAD Write nenabízí: Reload ze souboru zahodí všechny změny
 * v paměti včetně právě zapsaných.
 */
typedef enum en_HEXDUMP_PENDING {
    HEXDUMP_PENDING_NONE = 0,       /**< Nic nečeká, modál #41 je zavřený. */
    HEXDUMP_PENDING_LEAVE_EDIT,     /**< Konec editace (Esc, vypnutí Edit). */
    HEXDUMP_PENDING_NAV,            /**< Navigace uložená v pending_nav (steppery, PgUp, PgDn, režim). */
    HEXDUMP_PENDING_SAVE,           /**< Save disku (menu, lišta, Ctrl+S; K12). */
    HEXDUMP_PENDING_SAVE_AS,        /**< Save As disku. */
    HEXDUMP_PENDING_OPEN,           /**< Open nebo Open Recent jiného disku do session (M4 D6); cestu drží session (pending_hex_open_path). */
    HEXDUMP_PENDING_RELOAD,         /**< Reload disku ze souboru (M4 D6). */
    HEXDUMP_PENDING_CLOSE,          /**< Zavření disku nebo okna session (File > Close Disk, Ctrl+W, křížek detached okna; bug 2026-12-13-002). */
    HEXDUMP_PENDING_EXIT,           /**< Ukončení aplikace (File > Exit, Ctrl+Q, zavření hlavního okna; bug 2026-12-13-002). */
    HEXDUMP_PENDING_SAVE_COPY,      /**< Save Copy As disku (finální review větve quick-disk, M1); jako SAVE_AS bez Write. */
} en_HEXDUMP_PENDING;


/**
 * @brief Druh navigace panel_hexdump_navigate().
 */
typedef enum en_HEXDUMP_NAV_KIND {
    HEXDUMP_NAV_GOTO = 0,           /**< Režim Track/Sector na `track` a `sector`; stopa se ořízne na disk, ID sektoru na rozsah ID cílové stopy (nejnižší až nejvyšší ID). */
    HEXDUMP_NAV_BLOCK,              /**< Režim Block na blok `block` (i za koncem disku: out_of_range). */
    HEXDUMP_NAV_PAGE,               /**< O `dir` (+1 / -1) sektor po ID přes hranu stopy (PgDn, PgUp); v režimu Block o blok. */
    HEXDUMP_NAV_PAGE_TRACK,         /**< O `dir` stopu, sektor s nejnižším ID (Ctrl+PgDn, Ctrl+PgUp); jen režim Track/Sector. */
    HEXDUMP_NAV_MODE,               /**< Přepnutí režimu adresování na `mode` (pozice se drží). */
} en_HEXDUMP_NAV_KIND;


/**
 * @brief Požadavek na navigaci (vstup panel_hexdump_navigate(), uložený jako pending_nav).
 *
 * Význam polí závisí na `kind`, ostatní pole se ignorují.
 */
typedef struct st_HEXDUMP_NAV {
    en_HEXDUMP_NAV_KIND kind;       /**< Druh navigace. */
    int track;                      /**< GOTO: cílová stopa. */
    int sector;                     /**< GOTO: cílové ID sektoru. */
    int block;                      /**< BLOCK: cílové číslo bloku. */
    int dir;                        /**< PAGE, PAGE_TRACK: směr, kladný = vpřed, záporný = vzad (velikost se nebere). */
    en_HEXDUMP_ADDR_MODE mode;      /**< MODE: nový režim adresování. */
} st_HEXDUMP_NAV;


/**
 * @brief Údaje inspektoru o bajtu pod kurzorem (výstup panel_hexdump_cursor_info()).
 *
 * @par Invarianty:
 * - `valid == false`: platí jen `track` a `sector` (aktuální pozice panelu),
 *   ostatní pole jsou nulová (inspektor ukáže "-").
 * - `has_word == false` na posledním bajtu bufferu.
 */
typedef struct st_PANEL_HEXDUMP_CURSOR_INFO {
    bool valid;                     /**< Data jsou načtená a kurzor leží v nich. */
    uint16_t track;                 /**< Absolutní stopa sektoru pod kurzorem (v bloku ta, kam kurzor padne). */
    uint16_t sector;                /**< ID sektoru pod kurzorem. */
    uint32_t offset;                /**< Pozice kurzoru v bufferu (od začátku sektoru, v režimu Block od začátku bloku). */
    bool has_file_offset;           /**< file_offset je známý (sektor se v obrazu našel). */
    uint32_t file_offset;           /**< Absolutní pozice bajtu v souboru DSK (K15, ověřitelná hex editorem). */
    uint8_t value;                  /**< Zobrazená hodnota (po inverzi, je-li zapnutá). */
    uint8_t disk_byte;              /**< Bajt uložený v obraze, tj. hodnota, která se zapíše ("Disk byte"). */
    bool has_word;                  /**< Existuje následující bajt pro Word LE. */
    uint16_t word_le;               /**< Zobrazená hodnota a následující zobrazený bajt jako little endian. */
    char bin[10];                   /**< Zobrazená hodnota binárně po nibblech ("1001 0010"). */
} st_PANEL_HEXDUMP_CURSOR_INFO;


/**
 * @brief Klávesy jednoho snímku pro panel_hexdump_handle_keys().
 *
 * Render jen sbírá stav kláves (ImGui), význam určuje model. Pole `ch`
 * plní render jen ze znakové fronty (panel_hexdump_ascii_char(); respektuje
 * rozložení i AltGr, bugy 2026-12-10-002, 2026-12-14-010 a -011).
 * `nibble` plní z kláves 0-9, A-F
 * a numerické klávesnice bez ohledu na modifikátory; model ho při Ctrl
 * nebo Alt ignoruje (panel_hexdump_key_input_mode()).
 */
typedef struct st_HEXDUMP_KEYS {
    bool left;                      /**< Šipka vlevo: kurzor o bajt zpět. */
    bool right;                     /**< Šipka vpravo: kurzor o bajt vpřed. */
    bool up;                        /**< Šipka nahoru: kurzor o řádek (16 B) výš. */
    bool down;                      /**< Šipka dolů: kurzor o řádek níž. */
    bool home;                      /**< Home: začátek řádku; s Ctrl začátek bufferu. */
    bool end;                       /**< End: konec řádku; s Ctrl konec bufferu. */
    bool tab;                       /**< Tab: v editaci přepne hex a ASCII sloupec. */
    bool escape;                    /**< Esc: v editaci ji ukončí (se změnou #41). */
    bool ctrl_enter;                /**< Ctrl+Enter: Write (K12), jen v editaci se změnou. */
    bool page_up;                   /**< PgUp: předchozí sektor nebo blok; s Ctrl předchozí stopa. */
    bool page_down;                 /**< PgDn: další sektor nebo blok; s Ctrl další stopa. */
    bool ctrl;                      /**< Stisknutý Ctrl (io.KeyCtrl). */
    bool alt;                       /**< Stisknutý Alt (io.KeyAlt); Ctrl+Alt je AltGr, ne zkratka (N3). */
    int nibble;                     /**< Hex číslice 0-15 stisknuté klávesy; -1 = žádná. */
    uint8_t ch;                     /**< Napsaný znak (0x20-0x7E se zapisuje, jiné se ignorují); 0 = žádný. */
} st_HEXDUMP_KEYS;


/**
 * @brief Výsledek panel_hexdump_handle_keys().
 */
typedef enum en_HEXDUMP_KEY_RESULT {
    HEXDUMP_KEY_NONE = 0,           /**< Klávesy nic nezměnily. */
    HEXDUMP_KEY_HANDLED,            /**< Změnil se kurzor, data, pozice nebo vznikla čekající akce #41. */
    HEXDUMP_KEY_WRITE,              /**< Ctrl+Enter v editaci se změnou: volající zavolá panel_hexdump_write(). */
} en_HEXDUMP_KEY_RESULT;


/**
 * @brief Akce lišty a inspektoru, jejichž povolení určuje panel_hexdump_action_disabled_reason().
 */
typedef enum en_HEXDUMP_ACTION {
    HEXDUMP_ACT_EDIT = 0,   /**< Přepínač Edit (zapnutí i vypnutí editace). */
    HEXDUMP_ACT_WRITE,      /**< Write (zápis editace na disk, i Ctrl+Enter). */
    HEXDUMP_ACT_REVERT,     /**< Revert (zahození změn, editace zůstane). */
    HEXDUMP_ACT_GET,        /**< Get (okno Raw I/O, export sektorů do souboru). */
    HEXDUMP_ACT_PUT,        /**< Put (okno Raw I/O, import sektorů ze souboru). */
    HEXDUMP_ACT_ORIGIN,     /**< Formulář ORIGIN a předvolby (konfigurace blokového adresování). */
} en_HEXDUMP_ACTION;


/**
 * @brief Datový model hexdump panelu.
 *
 * Obsahuje aktuálně zobrazený sektor/blok, navigační stav,
 * konfiguraci blokového adresování, volby zobrazení
 * (inverze, kódování znaků) a editační stav.
 *
 * @par Invarianty:
 * - V režimu HEXDUMP_ADDR_TRACK_SECTOR: data_size <= PANEL_HEXDUMP_MAX_SECTOR_SIZE
 * - V režimu HEXDUMP_ADDR_BLOCK: data_size <= sectors_per_block * sector_size
 * - block_config.sectors_per_block >= 1
 * - Pokud edit_mode == true, undo_data obsahuje kopii dat před editací
 *   (po Write data zapsaná na disk).
 * - edit_dirty == true znamená, že od vstupu do editace (resp. posledního
 *   Write nebo Revert) se zapisovalo do data[] (neuložené změny); příznak
 *   zůstává, i když uživatel vrátí bajt na původní hodnotu.
 * - edit_mode == true jen při is_loaded == true (chyba čtení editaci ukončí).
 * - refresh_pending == true znamená, že se disk změnil během editace
 *   s neuloženými změnami a přepočet (panel_hexdump_refresh()) se odložil.
 *   Nastavuje ho jen panel_hexdump_refresh() při edit_mode && edit_dirty;
 *   shodí ho každé čtení pozice (panel_hexdump_refresh(), navigace)
 *   a model ho dožene, jakmile editace nemá změny (Write, Revert, Discard,
 *   konec editace; pre-flight N4). Session ho dožene i ve views_frame.
 * - pending != HEXDUMP_PENDING_NONE jen při edit_mode && edit_dirty
 *   (modál #41 je otevřený); pending_nav platí jen při pending == NAV.
 * - 0 <= cursor_pos <= max ( 0, data_size - 1 ) po každé změně dat modelem.
 * - span_count sektorů span_* pokrývá data[] v pořadí (součet span_size
 *   == data_size), span_count <= PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK.
 * - out_of_range == true implikuje read_error == true a data_size == 0.
 * - edit_convert_error == true právě když edit_convert_error_msgid != NULL.
 */
typedef struct st_PANEL_HEXDUMP_DATA {
    bool is_loaded;                 /**< Data jsou načtená. */
    uint16_t track;                 /**< Aktuální stopa (pro track/sector režim i jako výsledek konverze). */
    uint16_t sector;                /**< ID aktuálního sektoru (pro track/sector režim i jako výsledek konverze); nemusí začínat 1 (sds400: strana 0 ID 11-20). */
    uint16_t max_track;             /**< Maximální číslo stopy. */
    uint16_t max_sector;            /**< Počet sektorů na aktuální stopě. */
    uint16_t sector_id_lo;          /**< Nejnižší ID sektoru aktuální stopy (dolní mez kroku sektoru a Goto; 1, když stopu nejde přečíst). */
    uint16_t sector_id_hi;          /**< Nejvyšší ID sektoru aktuální stopy (horní mez kroku sektoru a Goto; max_sector, když stopu nejde přečíst). */
    uint16_t sector_ord;            /**< Pořadí aktuálního sektoru podle vzestupných ID na stopě (1..max_sector, text "(x/N)"); 0 = ID na stopě není. */
    uint16_t max_sector_id;         /**< Nejvyšší ID sektoru na celém disku (panel_hexdump_max_sector_id() při init; rezerva textu pozice lišty, N2). */
    uint16_t first_sector_id0;      /**< Nejnižší ID sektoru stopy 0 (1, když stopa nejde přečíst); počáteční sektor a počátek předvolby Whole Disk (bug 2026-12-14-008: sds400 má na stopě 0 ID 11-20). */
    uint16_t sector_size;           /**< Velikost sektoru na aktuální stopě v bajtech. */
    uint16_t data_size;             /**< Skutečná velikost načtených dat v bajtech. */
    uint8_t data[PANEL_HEXDUMP_MAX_DATA]; /**< Raw data (bez auto-inverze). */
    bool read_error;                /**< Chyba při čtení (data nejsou načtená). */
    bool out_of_range;              /**< Režim Block: blok leží mimo disk (důvod read_error, render "Out of range"). */
    bool invert;                    /**< Invertovat data při zobrazení (XOR 0xFF). */
    bool invert_auto;               /**< Inverzi nastavuje čtení podle stopy (panel_hexdump_auto_inverted(), rozhodnutí 5); ruční změna ho vypne (K17). Po init true. */
    bool fs_all_inverted;           /**< Souborový systém má na médiu invertovaná data všech stop (MRS, P-CP/M80 10x512;
                                         mzdsk_detect_all_tracks_inverted()). Nastavuje panel_hexdump_set_fs_inversion(),
                                         po init false (jen pravidlo geometrie). */
    bool inspector_on;              /**< Volba uživatele: inspektor kurzoru zobrazit (přepínač lišty); po init true. Stav per session. */
    en_HEXDUMP_CHARSET charset;     /**< Kódování znaků v textovém sloupci. */

    /* sektory načtené do data[] (plní panel_hexdump_read_sector()) */
    int span_count;                                                 /**< Počet sektorů v data[] (0 bez dat). */
    uint16_t span_track[PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK];       /**< Absolutní stopa i-tého sektoru. */
    uint16_t span_sector[PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK];      /**< ID i-tého sektoru. */
    uint16_t span_size[PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK];        /**< Bajtů i-tého sektoru v data[]. */
    bool span_has_offset[PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK];      /**< span_file_offset[i] je známý. */
    uint32_t span_file_offset[PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK]; /**< Absolutní pozice dat i-tého sektoru v souboru DSK (dsk_read_short_sector_info()). */

    /* blokové adresování */
    en_HEXDUMP_ADDR_MODE addr_mode;     /**< Aktuální režim adresování. */
    int32_t block;                      /**< Aktuální číslo bloku (v blokovém režimu). */
    st_HEXDUMP_BLOCK_CONFIG block_config; /**< Konfigurace blokového adresování. */

    /* editační stav */
    bool edit_mode;                      /**< Editace je aktivní. */
    bool edit_dirty;                     /**< V data[] jsou neuložené změny oproti undo_data[]. */
    uint8_t undo_data[PANEL_HEXDUMP_MAX_DATA]; /**< Kopie dat před editací (undo buffer). */
    int cursor_pos;                      /**< Pozice kurzoru (byte index 0-based v rámci data[]). */
    bool cursor_in_ascii;                /**< Kurzor je v ASCII sloupci (jinak v hex sloupci). */
    bool cursor_high_nibble;             /**< V hex sloupci: editujeme horní nibble (true) nebo dolní (false). */
    en_HEXDUMP_PENDING pending;          /**< Akce čekající na modál #41 (render ho kreslí, dokud není NONE). */
    st_HEXDUMP_NAV pending_nav;          /**< Odložená navigace (platí při pending == HEXDUMP_PENDING_NAV). */
    bool refresh_pending;                /**< Disk se změnil během neuložené editace a přepočet (panel_hexdump_refresh()) čeká, až editace nebude mít změny. */

    /* indikace neúspěšné konverze znaku při ASCII editaci (round-trip, audit H-22);
       model text neskládá (pre-flight N17): render přeloží msgid a dosadí parametry */
    bool edit_convert_error;                     /**< Poslední zápis znaku selhal kvůli nekonvertibilitě v aktuální znakové sadě. */
    const char *edit_convert_error_msgid;        /**< Nepřeložený formát hlášky (N_(), statický řetězec; parametry %c znak, %s kódování); NULL bez chyby. */
    char edit_convert_error_char;                /**< Znak, který nešel zakódovat (0x20-0x7E). */
    const char *edit_convert_error_charset_msgid; /**< Nepřeložený název kódování (N_(), statický řetězec); NULL bez chyby. */
} st_PANEL_HEXDUMP_DATA;


/**
 * @brief Inicializuje hexdump data - nastaví na stopu 0, sektor 1.
 *
 * Nastaví režim na Track/Sector a výchozí blokovou konfiguraci
 * (origin T0/S1, first_block=0, sectors_per_block=1), zapne Auto
 * inverzi (invert_auto) a inspektor (inspector_on). Limity disku
 * (max_track, max_sector_id) zjistí jednou tady; po změně geometrie
 * je session obnoví přes panel_hexdump_reload() (mzdisk_session_reload_panels()),
 * která bez neuložené editace volá tuto funkci.
 *
 * @note Vedlejší efekt: čte hlavičky všech stop (panel_hexdump_max_sector_id()).
 * @param hd Datový model.
 * @param disc Otevřený disk (pro zjištění limitů).
 *
 * @pre hd != NULL, disc != NULL a otevřený.
 * @post hd je inicializován (předchozí obsah včetně editace zahozen), první
 *       sektor je načtený, invert odpovídá stopě 0, pending == NONE.
 */
extern void panel_hexdump_init ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc );


/**
 * @brief Načte data z disku do datového modelu.
 *
 * V režimu Track/Sector čte jeden sektor přímo dle ID.
 * V režimu Block čte sectors_per_block po sobě jdoucích sektorů
 * počínaje sektorem odpovídajícím zvolenému bloku. Pořadí
 * procházení sektorů uvnitř bloku je dáno block_config.sector_order.
 *
 * Pro každý načtený sektor vyplní span_* (stopa, ID, velikost a poloha
 * dat v souboru DSK přes dsk_read_short_sector_info()). Při invert_auto
 * nastaví invert podle stopy prvního sektoru (panel_hexdump_auto_inverted(),
 * i při chybě čtení). Editační stav, kurzor ani refresh_pending nemění:
 * volající, který čte během editace, ručí za konzistenci (přednostně
 * volat panel_hexdump_refresh() nebo panel_hexdump_navigate()).
 *
 * @param hd Datový model (track/sector nebo block musí být nastavené).
 * @param disc Otevřený disk.
 *
 * @pre hd != NULL, disc != NULL a otevřený.
 * @post Při úspěchu: hd->is_loaded == true, hd->data a hd->data_size platné,
 *       span_count >= 1. Při chybě: hd->read_error == true, is_loaded == false,
 *       data_size == 0, span_count == 0; v režimu Block s blokem mimo disk
 *       navíc out_of_range == true.
 */
extern void panel_hexdump_read_sector ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc );


/**
 * @brief Obnoví zobrazená data na stejné pozici po zápisu na disk jinde (views_frame).
 *
 * Neuložená editace (edit_mode && edit_dirty) má přednost: data[] se
 * nemění a jen se nastaví refresh_pending (ruling D5 "Hexdump drží pozici
 * a kurzor, při neuložené editaci se jeho přepočet odloží"). Jinak se
 * znovu přečte aktuální pozice (panel_hexdump_read_sector(): stopa
 * a sektor, nebo blok, adresování, inverze a kódování zůstávají),
 * cursor_pos se ořízne na max ( 0, data_size - 1 ), v editaci bez změn se
 * undo_data[] srovná s novými daty a refresh_pending se shodí. Když čtení
 * v editaci bez změn selže (stopa zmizela, chyba obrazu), editace skončí:
 * bez dat není co editovat (invariant edit_mode => is_loaded).
 *
 * @param hd   Datový model; NULL = nic.
 * @param disc Otevřený disk; NULL = nic.
 * @pre UI vlákno; disk nepatří běžící úloze session.
 * @post Bez neuložené editace: data[] odpovídají disku, refresh_pending == false,
 *       0 <= cursor_pos <= max ( 0, data_size - 1 ). Při chybě čtení
 *       read_error == true (jako panel_hexdump_read_sector()) a edit_mode == false.
 * @note Vedlejší efekt: čtení sektorů disku.
 */
extern void panel_hexdump_refresh ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc );


/**
 * @brief Přenačtení panelů session po změně disku nebo geometrie (mzdisk_session_reload_panels()).
 *
 * Bez neuložené editace (edit_mode && edit_dirty neplatí) je to
 * panel_hexdump_init(): stopa 0, sektor 1, výchozí zobrazení. S neuloženou
 * editací se editace nezahazuje a uživatele se nic neptá (rozhodnutí M4
 * dávky D6, potvrzené Michalem): limity max_track a max_sector_id se
 * vezmou z nové geometrie a pak se zavolá panel_hexdump_refresh(), takže
 * pozice, data[], undo_data[], kurzor a editace zůstanou a nastaví se
 * refresh_pending (render ukáže pruh M3). Pozice nemusí na nové geometrii
 * existovat (Shrink): Write pak selže chybovým modálem a změny zůstanou;
 * Discard nebo Revert odložený přepočet dožene, čtení skončí read_error
 * a editace skončí (invariant edit_mode => is_loaded).
 *
 * @param hd   Datový model; NULL = nic.
 * @param disc Otevřený disk s aktuálními tracks_rules; NULL = nic.
 * @pre UI vlákno; disk nepatří běžící úloze session.
 * @post Bez neuložené editace: stav jako po panel_hexdump_init().
 * @post S neuloženou editací: edit_mode, edit_dirty, data[], pozice a kurzor
 *       beze změny, refresh_pending == true, max_track a max_sector_id
 *       odpovídají disku.
 * @note Vedlejší efekt: čte hlavičky všech stop (panel_hexdump_max_sector_id()),
 *       bez editace navíc první sektor.
 */
extern void panel_hexdump_reload ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc );


/**
 * @brief Přepočítá číslo bloku na fyzickou stopu a sektor.
 *
 * Na základě block_config a geometrie disku vypočte, na které
 * stopě a sektoru začíná zadaný blok. S block_config.cpm_map počítá
 * začátek bloku knihovna CP/M (mzdsk_cpm_block_to_physical(), blok
 * first_block = blok 0 DPB, bloky mimo 0..DSM jsou mimo rozsah). Jinak
 * postupuje od origin pozice dle zvoleného pořadí sektorů
 * (block_config.sector_order):
 * - ID: sekvenčně podle sector ID, přeskakuje nesekvenční.
 * - Phys: podle fyzické pozice v sinfo[] poli.
 *
 * @param hd Datový model s nastavenou block_config a block.
 * @param disc Otevřený disk (pro zjištění geometrie a sector ID mapy).
 * @param[out] out_track Výstupní stopa.
 * @param[out] out_sector Výstupní sektor ID (1-based).
 * @return true pokud je blok v platném rozsahu disku, false jinak.
 *
 * @pre hd != NULL, disc != NULL, out_track != NULL, out_sector != NULL.
 */
extern bool panel_hexdump_block_to_track_sector ( const st_PANEL_HEXDUMP_DATA *hd,
                                                    st_MZDSK_DISC *disc,
                                                    uint16_t *out_track,
                                                    uint16_t *out_sector );


/**
 * @brief Nastaví blokovou konfiguraci z detekovaného CP/M presetu.
 *
 * Nastaví origin na absolutní stopu logické stopy dpb->off
 * (mzdsk_cpm_logical_track_to_abs()), sektor 1, first_block=0
 * a sectors_per_block dle dpb->block_size a velikosti fyzického sektoru.
 * U nelineárního pořadí stop (P-CP/M80) zapne cpm_map s kopií DPB,
 * u lineárního (SD, HD, vlastní DPB) cpm_map vypne.
 *
 * @param hd Datový model.
 * @param dpb CP/M DPB s parametry presetu.
 *
 * @pre hd != NULL, dpb != NULL.
 * @post block_config je nastavena pro CP/M blokové adresování.
 */
extern void panel_hexdump_preset_cpm ( st_PANEL_HEXDUMP_DATA *hd,
                                        const st_MZDSK_CPM_DPB *dpb );


/**
 * @brief Zjistí, zda generická pole blokové konfigurace odpovídají předvolbě CP/M Blocks.
 *
 * Porovná origin_track, origin_sector, first_block, sectors_per_block a sector_order
 * s tím, co by nastavila panel_hexdump_preset_cpm() pro cfg->cpm_dpb. Podle výsledku
 * panel_hexdump_set_block_config() a panel_raw_io_block_config_edited() ponechají
 * nebo vypnou cpm_map.
 *
 * @param cfg Konfigurace (cpm_dpb musí být platné); NULL = false.
 * @return true = pole odpovídají předvolbě.
 */
extern bool panel_hexdump_cpm_map_matches ( const st_HEXDUMP_BLOCK_CONFIG *cfg );


/**
 * @brief Poloha 512B sektoru v blokovém číslování CP/M (cpm_map).
 *
 * Sektor index (od 0) se počítá od začátku bloku block (číslování Hexdumpu
 * a Raw I/O, first_block = blok 0 DPB); index >= block_size / 512 pokračuje
 * do dalších bloků. Polohu dává mzdsk_cpm_record_to_physical() pro záznam
 * (block - first_block) * block_size / 128 + 4 * index, takže platí pořadí
 * stop i stran DPB (P-CP/M80 10x512: blok může začít na straně 1 a skončit
 * na straně 0).
 *
 * @param cfg        Konfigurace s platným cpm_dpb; NULL = false.
 * @param block      Číslo bloku v číslování konfigurace.
 * @param index      Pořadí sektoru od začátku bloku (>= 0).
 * @param max_track  Nejvyšší absolutní stopa disku.
 * @param[out] out_track  Absolutní stopa.
 * @param[out] out_sector ID sektoru.
 * @return false, je-li blok mimo 0..DSM, index záporný nebo stopa za max_track.
 */
extern bool panel_hexdump_cpm_sector_at ( const st_HEXDUMP_BLOCK_CONFIG *cfg, int32_t block, int32_t index,
                                          uint16_t max_track, uint16_t *out_track, uint16_t *out_sector );


/**
 * @brief Nastaví blokovou konfiguraci pro celý disk (1 blok = 1 sektor).
 *
 * Nastaví origin na stopu 0 a její nejnižší ID sektoru (first_sector_id0, obvykle 1), first_block=0,
 * sectors_per_block=1, bez mapování knihovnou CP/M (cpm_map=false).
 *
 * @param hd Datový model.
 *
 * @pre hd != NULL; hd prošel panel_hexdump_init() (first_sector_id0; 0 se bere jako 1).
 * @post block_config je nastavena pro lineární sektorové adresování.
 */
extern void panel_hexdump_preset_whole_disk ( st_PANEL_HEXDUMP_DATA *hd );


/**
 * @brief Nejvyšší ID sektoru na celém disku (přes hlavičky všech stop).
 *
 * Text pozice lišty ukazuje ID sektoru; ID může být větší než počet
 * sektorů stopy (např. 193 až 201 na stopě s 9 sektory). Lišta podle této
 * hodnoty rezervuje šířku čísla sektoru (N2 re-review D5), aby se Edit,
 * Get a Put při listování neposunuly.
 *
 * @param disc Otevřený disk; NULL nebo bez pravidel geometrie = 0.
 * @return Nejvyšší ID (0 až 255); 0, když žádnou stopu nejde přečíst.
 * @note Vedlejší efekt: čte hlavičku každé stopy (dsk_read_short_track_info()); volá se při init, ne v každém snímku.
 */
extern uint16_t panel_hexdump_max_sector_id ( st_MZDSK_DISC *disc );


/**
 * @brief Zjistí počet sektorů a velikost sektoru na dané stopě.
 *
 * Exportovaná verze interní funkce pro použití z panel_raw_io.
 *
 * @param disc Otevřený disk.
 * @param track Číslo stopy.
 * @param[out] sectors Počet sektorů.
 * @param[out] sector_size Velikost sektoru v bajtech.
 *
 * @pre disc != NULL, sectors != NULL, sector_size != NULL.
 * @post *sectors a *sector_size obsahují parametry stopy,
 *       nebo 0/256 pokud stopa neexistuje.
 */
extern void panel_hexdump_get_track_params ( st_MZDSK_DISC *disc, uint16_t track,
                                              uint16_t *sectors, uint16_t *sector_size );


/**
 * @brief Velikost jednoho sektoru; sektory jedné stopy ji smějí mít různou.
 *
 * Tolik bajtů přenese dsk_read_sector() a dsk_write_sector(). Používá ji i panel_raw_io.
 *
 * @param disc      Otevřený disk.
 * @param track     Číslo stopy.
 * @param sector    ID sektoru.
 * @param trk_ssize Velikost z hlavičky stopy (panel_hexdump_get_track_params()).
 * @return Velikost sektoru v bajtech, nejvýš PANEL_HEXDUMP_MAX_SECTOR_SIZE; trk_ssize, když sektor
 *         na stopě není, nebo disk nemá handler.
 */
extern uint16_t panel_hexdump_get_sector_size ( st_MZDSK_DISC *disc, uint16_t track, uint16_t sector,
                                                uint16_t trk_ssize );


/**
 * @brief Posune pozici (track, sector_id) o zadaný počet sektorů vpřed.
 *
 * Exportovaná verze interní funkce pro použití z panel_raw_io.
 * Postup závisí na zvoleném pořadí sektorů (ID nebo Phys).
 *
 * @param disc Otevřený disk.
 * @param order Pořadí procházení sektorů.
 * @param[in,out] track Aktuální stopa, aktualizuje se.
 * @param[in,out] sector_id Aktuální sector ID, aktualizuje se.
 * @param count Počet sektorů k přeskočení.
 * @param max_track Maximální číslo stopy.
 * @return true pokud je výsledná pozice platná, false pokud přetekla konec disku.
 *
 * @pre disc != NULL, track != NULL, sector_id != NULL, count >= 0.
 * @post Při úspěchu: *track a *sector_id ukazují na platný sektor.
 */
extern bool panel_hexdump_advance_sectors ( st_MZDSK_DISC *disc, en_HEXDUMP_SECTOR_ORDER order,
                                             uint16_t *track, uint16_t *sector_id,
                                             int count, uint16_t max_track );


/**
 * @brief Aktivuje editační režim.
 *
 * Uloží kopii aktuálních dat do undo_data a nastaví edit_mode na true.
 * Kurzor existuje i mimo editaci (D5), proto zůstává na své pozici
 * (oříznuté na data) i ve svém sloupci; nibble začíná horním.
 *
 * @param hd Datový model; NULL nebo bez načtených dat (is_loaded == false,
 *           data_size == 0) = bez efektu.
 *
 * @post Při načtených datech: hd->edit_mode == true, hd->undo_data obsahuje
 *       kopii hd->data, hd->edit_dirty == false, pending == NONE, chyba
 *       převodu smazaná, 0 <= cursor_pos < data_size.
 */
extern void panel_hexdump_enter_edit ( st_PANEL_HEXDUMP_DATA *hd );


/**
 * @brief Určí režim klávesového vstupu editace podle stisknutých modifikátorů.
 *
 * Ctrl bez Alt je zkratka aplikace (Ctrl+1 až Ctrl+7, Ctrl+S, ...), takže
 * se nezapisuje nic. Na Windows posílá AltGr (pravý Alt na rozloženích jako
 * cs, de, pl) modifikátory Ctrl+Alt a slouží k psaní znaků (např. @ # $ { } [ ]);
 * fyzická klávesa je přitom písmeno nebo číslice, proto hex sloupec při Alt
 * nezapisuje nic (jinak by se místo znaku zapsala hex číslice klávesy);
 * ASCII sloupec bere znak vždy jen ze znakové fronty. Samotný Alt se posuzuje
 * stejně, protože některé platformy mohou hlásit AltGr jen jako Alt
 * [neověřeno]; Alt+klávesa bez Ctrl stejně znak nepíše, takže se nic
 * nezapíše. Pravidlo odpovídá ImGui, které znaky v InputText ignoruje jen
 * při (io.KeyCtrl && !io.KeyAlt).
 *
 * @param ctrl Stisknutý Ctrl (io.KeyCtrl).
 * @param alt  Stisknutý Alt (io.KeyAlt).
 * @return HEXDUMP_KEY_INPUT_NONE pro ctrl && !alt, HEXDUMP_KEY_INPUT_CHARS_ONLY
 *         pro alt, jinak HEXDUMP_KEY_INPUT_KEYS.
 */
extern en_HEXDUMP_KEY_INPUT panel_hexdump_key_input_mode ( bool ctrl, bool alt );


/**
 * @brief Vybere znak pro zápis do ASCII sloupce ze znakové fronty snímku.
 *
 * Jediný zdroj je znaková fronta (io.InputQueueCharacters), která respektuje
 * rozložení klávesnice i AltGr. Vrátí se první znak 0x20-0x7E; znak mimo ASCII
 * (např. `ě` z klávesy 2 české klávesnice) nezapíše nic (bug 2026-12-14-010)
 * a písmeno doručené jen jako znak bez klávesové události (dotyková klávesnice,
 * IME, VK_PACKET) se zapíše (bug 2026-12-14-011). Kód klávesy se nepoužívá:
 * klávesa a její znak nechodí vždy ve stejném snímku (opakování kláves ImGui
 * a OS mají jiné časování, pohyb myši v dávce událostí odloží znak do dalšího
 * snímku), takže záloha z kódu klávesy psala znaky navíc. Předpoklad: s editací
 * ASCII sloupce je textový vstup platformy zapnutý (panel_hexdump_wants_text_input()).
 *
 * @param chars Znaky fronty snímku (kódové body Unicode), může být NULL při count == 0.
 * @param count Počet znaků ve frontě.
 * @return Znak 0x20-0x7E k zápisu, nebo 0 (nic nezapsat).
 */
extern uint8_t panel_hexdump_ascii_char ( const uint32_t *chars, int count );


/**
 * @brief Potřebuje editace textový vstup platformy (znakovou frontu)?
 *
 * Všechny znaky ASCII sloupce (i přes AltGr) přicházejí jen ze
 * znakové fronty (io.InputQueueCharacters), kterou SDL3 plní jen při zapnutém textovém
 * vstupu okna. Rám ho podle této funkce zapíná (mzdisk_frame_text_input_action()); hex
 * sloupec ho nepotřebuje. Bug 2026-12-10-002.
 *
 * @param hd Datový model; NULL = false.
 * @return true při editaci s kurzorem v ASCII sloupci.
 */
extern bool panel_hexdump_wants_text_input ( const st_PANEL_HEXDUMP_DATA *hd );


/**
 * @brief Ukončí editaci a zahodí změny (data z undo bufferu), bez přístupu k disku.
 *
 * Zkopíruje undo_data zpět do data a vypne editační režim; kurzor zůstává
 * (existuje i mimo editaci). Odložený přepočet (refresh_pending) nedožene,
 * protože nemá disk: dožene ho další views_frame session. Na rozdíl od
 * panel_hexdump_revert_changes() editace končí. Render používá
 * panel_hexdump_leave_edit() a panel_hexdump_revert_changes(), které
 * přepočet doženou hned.
 *
 * @param hd Datový model; NULL = bez efektu.
 *
 * @post hd->edit_mode == false, hd->edit_dirty == false, pending == NONE,
 *       chyba převodu smazaná, hd->data == kopie dat před editací (pokud
 *       editace běžela).
 */
extern void panel_hexdump_cancel_edit ( st_PANEL_HEXDUMP_DATA *hd );


/**
 * @brief Zapíše změněné bajty editace zpět na disk (sloučení s čerstvým obsahem sektorů).
 *
 * Sektory: v režimu Track/Sector jeden sektor (track, sector), v režimu
 * Block všechny sektory bloku (sectors_per_block) podle sector_order
 * stejně jako panel_hexdump_read_sector().
 *
 * Zápis slučuje (M1 review D5): nejdřív přečte všechny sektory znovu
 * z disku a přes jejich obsah položí jen bajty, které uživatel změnil
 * (data[i] != undo_data[i]); teprve potom sektory zapíše. Souběžná změna
 * jiných bajtů téhož sektoru (Raw I/O, adresář, Boot Sector během
 * editace) se tak nepřepíše. Chyba čtení zastaví zápis dřív, než se
 * zapíše první sektor; chyba zápisu uprostřed bloku může nechat dřívější
 * sektory bloku zapsané (data[] i edit_dirty zůstanou). Proto `*disk_written`
 * hlásí, zda zápis začal, i při chybě (final I1 D5, stejný vzor jako
 * panel_boot_run_ex()).
 *
 * Po úspěšném zápisu data[] i undo_data obsahují sloučený obsah (tj. to,
 * co je na disku) a edit_dirty je false.
 *
 * @param hd Datový model s editovanými daty.
 * @param disc Otevřený disk.
 * @param disk_written Výstup: true = došlo aspoň k pokusu o zápis prvního
 *        sektoru (disk mohl být změněn, i když funkce vrátí chybu); false =
 *        chyba nastala dřív, disk je beze změny. NULL = nehlásit.
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_DSK_ERROR při chybě (neplatné
 *         parametry, mimo editaci, blok mimo disk, chyba čtení nebo zápisu,
 *         geometrie se od čtení změnila tak, že sektory nepokryjí data_size).
 *
 * @pre hd != NULL, disc != NULL, hd->edit_mode == true, hd->is_loaded == true.
 * @post Při úspěchu: sektory na disku obsahují změněné bajty a jinak svůj
 *       dosavadní obsah, hd->data == hd->undo_data == obsah disku,
 *       hd->edit_dirty == false, `*disk_written == true`.
 * @post Při `*disk_written == true` volající ohlásí zápis session
 *       (mzdisk_session_note_write()) bez ohledu na návratovou hodnotu.
 * @note Vedlejší efekt: čtení a zápis sektorů disku (UI vlákno).
 */
extern en_MZDSK_RES panel_hexdump_write_data ( st_PANEL_HEXDUMP_DATA *hd,
                                                 st_MZDSK_DISC *disc, bool *disk_written );


/**
 * @brief Je stopa invertovaná podle geometrie (FSMZ formát 16 x 256 B)?
 *
 * Jen pravidlo geometrie: pravidlo stopy (disc->tracks_rules) má 16 sektorů
 * po 256 B. Souborový systém nezohledňuje; Auto inverze Hexdumpu používá
 * panel_hexdump_auto_inverted(), které přidá i FS s invertovanými daty
 * všech stop.
 *
 * @param disc  Otevřený disk; NULL nebo bez tracks_rules = false.
 * @param track Absolutní stopa.
 * @return true = data stopy jsou na médiu invertovaná; false = ne, nebo stopa neexistuje.
 */
extern bool panel_hexdump_track_inverted ( st_MZDSK_DISC *disc, uint16_t track );


/**
 * @brief Inverze stopy pro Auto režim: geometrie nebo FS s invertovanými daty všech stop.
 *
 * Stejné pravidlo jako mzdsk_detect_track_inverted(), jen FS část je
 * v hd->fs_all_inverted (nastavuje panel_hexdump_set_fs_inversion()).
 *
 * @param hd    Datový model; NULL = jen geometrie.
 * @param disc  Otevřený disk; NULL nebo bez tracks_rules = false.
 * @param track Absolutní stopa.
 * @return true = data stopy jsou na médiu invertovaná; false = ne, nebo stopa v obrazu není.
 */
extern bool panel_hexdump_auto_inverted ( const st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, uint16_t track );


/**
 * @brief Předá Hexdumpu, zda FS disku má invertovaná data všech stop.
 *
 * Volá session po panel_hexdump_init() / _reload() s hodnotou
 * mzdsk_detect_all_tracks_inverted() (init příznak nuluje). Je-li zapnuté
 * Auto, přepočte inverzi aktuální stopy; data ani editaci nemění
 * (data[] drží surové bajty, inverze je jen zobrazení).
 *
 * @param hd   Datový model; NULL = bez efektu.
 * @param disc Otevřený disk (pro přepočet Auto); NULL = inverze vypnutá.
 * @param all  true = MRS nebo CP/M s invertovanými daty.
 * @post hd->fs_all_inverted == all; při invert_auto
 *       hd->invert == panel_hexdump_auto_inverted ( hd, disc, hd->track ).
 */
extern void panel_hexdump_set_fs_inversion ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, bool all );


/**
 * @brief Ručně zapne nebo vypne inverzi zobrazení (zaškrtávátko Invert).
 *
 * Vypne Auto (invert_auto = false), takže ruční stav drží i přes hranu
 * stopy (K17).
 *
 * @param hd Datový model; NULL = bez efektu.
 * @param on Nový stav inverze.
 * @post hd->invert == on, hd->invert_auto == false.
 */
extern void panel_hexdump_set_invert ( st_PANEL_HEXDUMP_DATA *hd, bool on );


/**
 * @brief Zapne Auto inverzi (čip "Auto") a nastaví inverzi podle aktuální stopy.
 *
 * @param hd   Datový model; NULL = bez efektu.
 * @param disc Otevřený disk (geometrie stopy, FS příznak hd->fs_all_inverted); NULL = inverze vypnutá.
 * @post hd->invert_auto == true, hd->invert == panel_hexdump_auto_inverted ( hd, disc, hd->track ).
 */
extern void panel_hexdump_set_invert_auto ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc );


/**
 * @brief Naplní údaje inspektoru o bajtu pod kurzorem.
 *
 * Stopa a sektor jsou ty, do kterých kurzor padne (v režimu Block
 * podle span_*), File offset je absolutní pozice bajtu v souboru DSK
 * (poloha dat sektoru + pozice v sektoru, K15). Hodnoty Hex/Dec/Bin/Word
 * jsou zobrazené (po inverzi), disk_byte je bajt v data[] (v editaci
 * hodnota, která se zapíše). Funkce disk nečte.
 *
 * @param hd Datový model; NULL = false.
 * @param ci Výstup; NULL = false. Vždy se nejdřív vynuluje.
 * @return true = data jsou načtená a kurzor leží v nich (ci->valid);
 *         false = bez dat (chyba čtení, Out of range): ci obsahuje jen
 *         track a sector aktuální pozice panelu.
 */
extern bool panel_hexdump_cursor_info ( const st_PANEL_HEXDUMP_DATA *hd, st_PANEL_HEXDUMP_CURSOR_INFO *ci );


/**
 * @brief Provede navigaci (steppery, PgUp, PgDn, přepnutí režimu), nebo ji při neuložené editaci odloží.
 *
 * Nejdřív spočítá a ověří cílovou pozici podle `nav->kind`
 * (en_HEXDUMP_NAV_KIND). Cíl mimo disk (viz níže) a cíl shodný s aktuální
 * pozicí (stejný režim, stopa, sektor a blok, u GOTO i po oříznutí) nic
 * nezmění a vrátí false, a to i s neuloženou editací: #41 se pro ně
 * neotevře (M9 review D5). Při edit_mode && edit_dirty se platný cíl
 * nepřečte: požadavek se uloží do pending_nav, pending =
 * HEXDUMP_PENDING_NAV (render otevře #41) a funkce vrátí false; BLOCK na
 * blok mimo disk je s neuloženou editací neplatný cíl.
 * PAGE v režimu Track/Sector krokuje po ID jako
 * řadič (vpřed panel_hexdump_advance_sectors() s HEXDUMP_SECTOR_ORDER_ID,
 * vzad na předchozí ID, z prvního sektoru na poslední souvislé ID
 * předchozí stopy), v režimu Block o blok. Když cíl leží mimo disk (PAGE
 * a PAGE_TRACK za okrajem, PAGE v Block na blok mimo disk, PAGE_TRACK
 * v režimu Block), nic se nezmění a vrátí false. Při přesunu se editace
 * bez změn ukončí (jako dnes), pozice se přečte (panel_hexdump_read_sector(),
 * Auto inverze), refresh_pending se shodí a kurzor se ořízne na
 * max ( 0, data_size - 1 ) (N21). BLOCK na blok mimo disk se bez
 * neuložené editace provede (stepper ukáže číslo) a skončí out_of_range.
 *
 * @param hd   Datový model; NULL = false.
 * @param disc Otevřený disk; NULL = false.
 * @param nav  Požadavek (zkopíruje se); NULL = false.
 * @return true = pozice se změnila a přečetla; false = bez pohybu (okraj
 *         disku, stejný cíl) nebo navigace čeká na #41 (pending == NAV).
 * @pre UI vlákno; disk nepatří běžící úloze session.
 * @note Vedlejší efekt: čtení sektorů disku.
 */
extern bool panel_hexdump_navigate ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, const st_HEXDUMP_NAV *nav );


/**
 * @brief Ukončí editaci (Esc, vypnutí přepínače Edit), se změnou ji odloží na #41.
 *
 * Mimo editaci jen dožene odložený přepočet. V editaci se změnou nastaví
 * pending = HEXDUMP_PENDING_LEAVE_EDIT a vrátí false. Bez změny editaci
 * ukončí (data zůstanou, kurzor také) a dožene refresh_pending (N4).
 *
 * Odchylka od rozhraní plánu: navíc parametr `disc`, aby šlo odložený
 * přepočet dohnat hned (ruling N4).
 *
 * @param hd   Datový model; NULL = true (nic).
 * @param disc Otevřený disk pro dohnání přepočtu; NULL = přepočet dožene views_frame.
 * @return true = editace skončila (nebo neběžela); false = čeká na #41.
 * @note Vedlejší efekt: případné čtení sektorů disku.
 */
extern bool panel_hexdump_leave_edit ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc );


/**
 * @brief Revert v editaci (tlačítko Revert): zahodí změny, editace zůstane otevřená.
 *
 * Obnoví data[] z undo_data, shodí edit_dirty a chybu převodu, kurzor
 * zůstane. Pak dožene odložený přepočet (refresh_pending, N4): data
 * i undo_data se srovnají s diskem. Mimo editaci bez efektu. Na rozdíl
 * od panel_hexdump_cancel_edit() editace neskončí.
 *
 * @param hd   Datový model; NULL = bez efektu.
 * @param disc Otevřený disk; NULL = přepočet dožene views_frame.
 * @post V editaci: edit_mode == true, edit_dirty == false, pending == NONE.
 * @note Vedlejší efekt: případné čtení sektorů disku.
 */
extern void panel_hexdump_revert_changes ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc );


/**
 * @brief Stráž Save a Save As disku: s neuloženou editací hexu odloží uložení na #41 (K12).
 *
 * @param hd      Datový model; NULL = false.
 * @param save_as true = Save As, false = Save.
 * @return true = uložení je blokované, pending = SAVE nebo SAVE_AS (volající
 *         přepne na Hexdump a neuloží; po Discard uloží); false = bez
 *         neuložené editace, volající uloží hned.
 */
extern bool panel_hexdump_request_save ( st_PANEL_HEXDUMP_DATA *hd, bool save_as );


/**
 * @brief Stráž Save Copy As disku: s neuloženou editací hexu odloží kopii na #41 (jako Save As).
 *
 * Kopie bere obraz v paměti, ve kterém neuložená editace hexu není; bez
 * dotazu by uživatel uložil kopii bez právě editovaných bajtů. #41 nabídne
 * Cancel a Discard (Write ne, jako u Save a Save As); po Discard vrátí rám
 * st_PANEL_HEXDUMP_FRAME::save_request == 3 a otevře dialog Save Copy As.
 *
 * @param hd Datový model; NULL = false.
 * @return true = kopie je blokovaná, pending = SAVE_COPY (volající přepne na
 *         Hexdump a dialog neotevře); false = bez neuložené editace.
 */
extern bool panel_hexdump_request_save_copy ( st_PANEL_HEXDUMP_DATA *hd );


/**
 * @brief Stráž akcí, které by zahodily model Hexdumpu: s neuloženou editací hexu odloží akci na #41.
 *
 * Open, Open Recent a Reload (M4 D6) model znovu inicializují
 * (mzdisk_session_load()), zavření disku, okna a ukončení aplikace
 * (bug 2026-12-13-002) ho zahodí. Editace hexu se do dirty disku
 * nepromítá, takže dotaz na neuložený disk ji nechrání. Volající proto
 * akci nejdřív předá sem; modál #41 pro OPEN, CLOSE a EXIT nabízí Cancel,
 * Discard a Write, pro RELOAD jen Cancel a Discard (Reload ze souboru by
 * zapsané změny stejně zahodil).
 *
 * @param hd   Datový model; NULL = false.
 * @param kind HEXDUMP_PENDING_OPEN, _RELOAD, _CLOSE nebo _EXIT; jiná hodnota = false.
 * @return true = editace má neuložené změny, pending = kind (volající přepne
 *         na Hexdump a akci neprovede; po Discard (u OPEN, CLOSE a EXIT i po
 *         Write) ji provede podle st_PANEL_HEXDUMP_FRAME::replace_request);
 *         false = bez neuložené editace (pending se nemění), volající
 *         pokračuje hned.
 * @note Dosavadní čekající akci (jiný druh pending) přepíše. Volající,
 *       kteří ji přepsat nesmějí (zavření a ukončení v rámu), kontrolují
 *       `pending != HEXDUMP_PENDING_NONE` předem.
 */
extern bool panel_hexdump_request_replace ( st_PANEL_HEXDUMP_DATA *hd, en_HEXDUMP_PENDING kind );


/**
 * @brief Write v modálu #41 u čekajícího OPEN, CLOSE nebo EXIT: zapíše změny a uvolní akci.
 *
 * Volá panel_hexdump_write(). Při úspěchu editace zůstane otevřená bez
 * změn (dožene se odložený přepočet) a vrátí se čekající druh, akci
 * provede volající. Při chybě panel_hexdump_write() otevře `err` (titulek
 * "Write failed"), čekající akce zanikne a editace i změny zůstanou.
 * Čekající RELOAD Write nemá (Reload ze souboru zahodí všechny změny
 * v paměti): funkce pak nic nezapíše a pending nechá beze změny; stejně
 * u ostatních druhů (NAV, LEAVE_EDIT, SAVE, SAVE_AS).
 *
 * @param hd   Datový model; NULL = HEXDUMP_PENDING_NONE.
 * @param disc Otevřený disk; NULL = chyba bez modálu (vrátí NONE, akce zanikne).
 * @param err  Chybový modál session; NULL = chyba se jen vrátí.
 * @param disk_written Výstup jako u panel_hexdump_write(): true = zápis začal
 *        (i při chybě uprostřed bloku); NULL = nehlásit. Bez čekajícího
 *        OPEN, CLOSE nebo EXIT false.
 * @return Čekající druh (OPEN, CLOSE nebo EXIT) = zapsáno, akci provede
 *         volající; HEXDUMP_PENDING_NONE = chyba zápisu, nebo nečekal žádný
 *         z nich (jiný druh pending, i RELOAD, se nemění).
 * @post Po čekajícím OPEN, CLOSE nebo EXIT: pending == NONE.
 * @post Při chybě: edit_mode, edit_dirty a data[] beze změny.
 * @pre UI vlákno; disk nepatří běžící úloze session.
 * @note Vedlejší efekt: zápis sektorů disku; při `*disk_written == true`
 *       volající ohlásí zápis session (note_write), i když vrátí NONE.
 */
extern en_HEXDUMP_PENDING panel_hexdump_pending_write ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc,
                                                        st_MZDISK_ERROR_DIALOG *err, bool *disk_written );


/**
 * @brief Discard v modálu #41: zahodí editaci a provede čekající akci.
 *
 * Data se vrátí z undo_data, editace skončí. NAV: provede uloženou
 * navigaci (panel_hexdump_navigate()). LEAVE_EDIT, SAVE, SAVE_AS, SAVE_COPY,
 * OPEN, RELOAD, CLOSE a EXIT: dožene odložený přepočet (refresh_pending, N4);
 * uložení disku u SAVE, SAVE_AS a SAVE_COPY, Open, Reload, zavření
 * a ukončení u OPEN, RELOAD, CLOSE a EXIT provede volající podle návratové
 * hodnoty.
 *
 * @param hd   Datový model; NULL = HEXDUMP_PENDING_NONE.
 * @param disc Otevřený disk (navigace, přepočet).
 * @return Druh akce, která čekala (HEXDUMP_PENDING_NONE = nic nečekalo).
 * @post pending == NONE, edit_mode == false.
 * @note Vedlejší efekt: čtení sektorů disku.
 */
extern en_HEXDUMP_PENDING panel_hexdump_pending_discard ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc );


/**
 * @brief Cancel (i Esc) v modálu #41: čekající akce zanikne, editace a změny zůstanou.
 *
 * @param hd Datový model; NULL = bez efektu.
 * @post pending == NONE; pozice, data a edit_dirty beze změny.
 */
extern void panel_hexdump_pending_cancel ( st_PANEL_HEXDUMP_DATA *hd );


/**
 * @brief Zpracuje klávesy jednoho snímku (logika dřívějšího handle_edit_input).
 *
 * Pod otevřeným #41 (pending != NONE) nedělá nic. PgUp a PgDn (s Ctrl
 * po stopách) navigují i mimo editaci (panel_hexdump_navigate(), se
 * změnou v editaci vznikne pending NAV). S načtenými daty kurzor
 * pohybují šipky, Home a End (řádek; s Ctrl celý buffer) i mimo editaci.
 * Jen v editaci: Tab přepne sloupec, Esc ukončí editaci
 * (panel_hexdump_leave_edit()), Ctrl+Enter se změnou vrátí
 * HEXDUMP_KEY_WRITE a data zapisuje `nibble` (hex sloupec, jen bez Ctrl
 * a Alt) nebo `ch` (ASCII sloupec, bez Ctrl, nebo s Alt: AltGr) podle
 * panel_hexdump_key_input_mode(). Znak se převede podle `charset`
 * s kontrolou zpětného převodu (audit H-22); nepřevoditelný znak nastaví
 * edit_convert_error s msgid a parametry (N17) a nic nezapíše. Uživatel
 * edituje zobrazenou hodnotu, do data[] jde při inverzi invertovaná.
 *
 * @param hd   Datový model; NULL = HEXDUMP_KEY_NONE.
 * @param disc Otevřený disk (navigace, dohnání přepočtu); NULL = navigace nic.
 * @param k    Klávesy snímku; NULL = HEXDUMP_KEY_NONE.
 * @return HEXDUMP_KEY_WRITE, HEXDUMP_KEY_HANDLED (změnil se kurzor, data,
 *         pozice nebo vznikla čekající akce), jinak HEXDUMP_KEY_NONE.
 * @pre Volající ověřil, že klávesy patří panelu (fokus, bez aktivního prvku a modálu).
 * @note Vedlejší efekty: mění kurzor, data[], edit_dirty, pozici a pending.
 */
extern en_HEXDUMP_KEY_RESULT panel_hexdump_handle_keys ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc,
                                                         const st_HEXDUMP_KEYS *k );


/**
 * @brief Write: zapíše editaci na disk, chybu ohlásí chybovým modálem (rozhodnutí 6).
 *
 * Volá panel_hexdump_write_data(). Při chybě otevře `err`
 * (mzdisk_dlg_error_set_res(): titulek N_("Write failed"), důvod
 * mzdisk_dlg_res_reason()) a editace i změny zůstanou. Po úspěchu
 * editace zůstane otevřená bez změn a dožene se odložený přepočet (N4).
 *
 * @param hd   Datový model; NULL = false.
 * @param disc Otevřený disk; NULL = false.
 * @param err  Chybový modál session; NULL = chyba se jen vrátí.
 * @param disk_written Výstup z panel_hexdump_write_data(): true = zápis
 *        začal (i při chybě uprostřed bloku); NULL = nehlásit. Při NULL
 *        hd nebo disc se nemění.
 * @return true = zapsáno; false = chyba (nebo neplatné parametry).
 * @pre hd->edit_mode a hd->is_loaded (jinak panel_hexdump_write_data() selže).
 * @note Vedlejší efekt: zápis sektorů disku; při `*disk_written == true`
 *       volající ohlásí zápis session (note_write), i když vrátí false.
 */
extern bool panel_hexdump_write ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc, st_MZDISK_ERROR_DIALOG *err,
                                  bool *disk_written );


/**
 * @brief Má se inspektor kurzoru zobrazit?
 *
 * @param hd              Datový model; NULL = false.
 * @param panel_w_logical Šířka plochy panelu v logických px.
 * @return `hd->inspector_on && panel_w_logical >= PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W`.
 */
extern bool panel_hexdump_inspector_shown ( const st_PANEL_HEXDUMP_DATA *hd, float panel_w_logical );


/**
 * @brief Stav přepínače inspektoru na liště (V03 posudku výsledku D5).
 *
 * Přepínač ukazuje skutečný stav inspektoru, ne jen volbu uživatele: v ploše
 * užší než PANEL_HEXDUMP_INSPECTOR_MIN_PANEL_W se inspektor nevejde, přepínač
 * je vypnutý a zakázaný a bublina říká důvod ("The window is too narrow for
 * the inspector."). Volba hd->inspector_on se tím nemění a po rozšíření
 * okna platí.
 *
 * @par Invarianty:
 * - on == panel_hexdump_inspector_shown() (skutečně kreslený inspektor).
 * - narrow == !enabled pro hd != NULL; on implikuje enabled.
 */
typedef struct st_PANEL_HEXDUMP_INSP_TOGGLE {
    bool on;        /**< Přepínač kreslit zapnutý (inspektor je vidět). */
    bool enabled;   /**< Přepínač je povolený (plocha je dost široká; klik mění hd->inspector_on). */
    bool narrow;    /**< Plocha je úzká: bublina přidá důvod. */
} st_PANEL_HEXDUMP_INSP_TOGGLE;


/**
 * @brief Spočítá stav přepínače inspektoru pro šířku plochy (V03).
 *
 * @param hd              Datový model; NULL = vše false.
 * @param panel_w_logical Šířka plochy panelu v logických px.
 * @return Stav přepínače (viz st_PANEL_HEXDUMP_INSP_TOGGLE).
 * @note Čistá funkce, model nemění.
 */
extern st_PANEL_HEXDUMP_INSP_TOGGLE panel_hexdump_inspector_toggle ( const st_PANEL_HEXDUMP_DATA *hd,
                                                                    float panel_w_logical );


/**
 * @brief Změřené šířky skupin lišty Hexdumpu (px) pro panel_hexdump_toolbar_plan().
 *
 * Lišta má tři části: navigační skupinu (segment režimu, popisky a steppery,
 * text pozice), akční skupinu (Edit, Get a Put; značka Modified, Revert
 * a Write) a přepínač inspektoru. Šířky měří render (CalcTextSize, rozměry
 * uikit), model z nich jen rozhoduje.
 *
 * Stabilní lišta (V01 posudku výsledku D5): render šířky měří nezávisle na
 * stavu editace a na současné pozici. Akce editace (Modified, Revert
 * s popiskem, Write) jsou v šířkách vždy, text pozice má šířku nejširšího
 * tvaru na disku. Rozvržení je proto v prohlížení i v editaci stejné a
 * Edit, Get a Put se nehýbou; mimo editaci zůstane místo akcí editace prázdné.
 *
 * @par Invarianty:
 * - Všechny šířky a úspory jsou >= 0; úspora kroku je nejvýš šířka prvku, který zkracuje.
 * - Šířky skupin jsou plné (bez zkrácení), včetně vnitřních mezer a oddělovačů.
 * - Žádná šířka nezávisí na hd->edit_mode, hd->edit_dirty ani na současné stopě a sektoru.
 */
typedef struct st_PANEL_HEXDUMP_TB_WIDTHS {
    float nav_w;            /**< Navigační skupina s popisky stepperů a rezervovanou šířkou textu pozice. */
    float actions_w;        /**< Akční skupina v pořadí druhého řádku: Edit, oddělovač, Get, Put, oddělovač, Modified, Revert, Write (s mezerami; akce editace rezervované vždy). */
    float toggle_w;         /**< Přepínač inspektoru. */
    float row_join_w;       /**< O kolik je jednořádková lišta delší než součet skupin: oddělovač s mezerami mezi navigační a akční skupinou (oddělovač před přepínačem je v actions_w místo oddělovače před Modified). */
    float group_gap;        /**< Mezera mezi levou a pravou skupinou lišty (UI_TOOLBAR_GROUP_GAP). */
    float save_revert;      /**< Úspora kroku 1: Revert jen ikona (počítá se vždy, i mimo editaci). */
    float save_get_put;     /**< Úspora kroku 2: Get a Put jen ikony. */
    float save_info;        /**< Úspora kroku 3: text pozice do bubliny stepperu. */
    float save_labels;      /**< Úspora kroku 4: popisky stepperů do bublin. */
} st_PANEL_HEXDUMP_TB_WIDTHS;


/**
 * @brief Rozvržení lišty Hexdumpu: zkrácení a zalomení akční skupiny na druhý řádek.
 *
 * @par Invarianty:
 * - wrap == false: level 0 až 4 kroků N1 v jednom řádku a lišta se po
 *   `level` krocích vejde do šířky (panel_dir_toolbar_wrap() vrací
 *   wrap == false jen tehdy).
 * - wrap == true: level == 4; příznaky kroků platí po řádcích (kroky 1 a 2
 *   pro druhý řádek s akční skupinou, kroky 3 a 4 pro první).
 * - Žádný funkční prvek se neskrývá (ruling úzké lišty D5).
 */
typedef struct st_PANEL_HEXDUMP_TB_PLAN {
    int level;              /**< Kroky zkracování jednořádkové lišty (0 až 4, panel_dir_toolbar_level()); při zalomení 4. */
    bool wrap;              /**< Akční skupina je na druhém řádku; přepínač inspektoru zůstává vpravo na prvním. */
    bool icons_get_put;     /**< Krok 2: Get a Put jen ikony. */
    bool info_in_tip;       /**< Krok 3: text pozice v bublině stepperu. */
    bool labels_in_tip;     /**< Krok 4: popisky stepperů v bublinách. */
    bool revert_icon;       /**< Krok 1: Revert jen ikona. */
} st_PANEL_HEXDUMP_TB_PLAN;


/**
 * @brief Rozvrhne lištu Hexdumpu do šířky plochy (pořadí N1 dávky D6 a ruling úzké lišty D5).
 *
 * 1. Jeden řádek: plná šířka `nav_w + row_join_w + actions_w + group_gap
 *    + toggle_w`; kroky zkracování 1 až 4 přes panel_dir_toolbar_level()
 *    v pořadí N1 (rozhodnutí Michala D6, nahrazuje K16): 1. Revert jen
 *    ikona, 2. Get a Put jen ikony, 3. text pozice do bubliny stepperu,
 *    4. popisky stepperů do bublin. Text pozice tak zůstane vidět co
 *    nejdéle (en při 1280 x 800 v prohlížení i v editaci). Vejde-li se
 *    lišta po `level` krocích, zůstává v jednom řádku.
 * 2. Nevejde-li se ani po všech 4 krocích, akční skupina se zalomí na druhý
 *    řádek. První řádek (`nav_w + group_gap + toggle_w`) zkracuje jen kroky
 *    3 a 4, druhý (`actions_w`) jen kroky 1 a 2, každý jen tolik, kolik
 *    potřebuje (pořadí kroků zůstává).
 * Výpočet dělá sdílené panel_dir_toolbar_wrap() (stejně jako Boot Sector).
 * Funkční prvky se nikdy neskrývají; je-li plocha užší než zkrácený řádek,
 * lišta přetéká (minimum prvního řádku při měřítku 1,0 je asi 500 px,
 * plocha panelu při nejmenším okně je větší [neověřeno pro všechny jazyky]).
 *
 * @param avail_w Šířka plochy lišty v px.
 * @param w       Změřené šířky; NULL = jednořádková lišta bez zkrácení.
 * @return Rozvržení.
 */
extern st_PANEL_HEXDUMP_TB_PLAN panel_hexdump_toolbar_plan ( float avail_w, const st_PANEL_HEXDUMP_TB_WIDTHS *w );


/**
 * @brief Rozměry hex pohledu (rám, okno řádků a posuvníky) pro danou plochu; společné pro disketu i Quick Disk.
 *
 * Všechny hodnoty jsou v px. X obsahu se počítá od levé hrany rámu
 * neposunutého pohledu, viditelná je část šířky view_w od vodorovného posuvu.
 *
 * @par Invarianty:
 * - hscroll == false: frame_w je plná šířka obsahu (s posuvníkem řádků o jeho šířku větší) a content_w == view_w.
 * - hscroll == true: frame_w je šířka plochy a content_w > view_w; největší posuv je content_w - view_w.
 * - child_h == rows_h, s vodorovným posuvníkem o jeho výšku víc.
 */
typedef struct st_PANEL_HEXDUMP_VIEW_FIT {
    float frame_w;      /**< Šířka rámu pohledu. */
    float child_h;      /**< Výška okna řádků včetně vodorovného posuvníku. */
    float rows_h;       /**< Výška viditelných řádků (bez vodorovného posuvníku). */
    float content_w;    /**< Šířka posouvaného obsahu. */
    float view_w;       /**< Viditelná šířka obsahu (bez svislého posuvníku). */
    bool vscroll;       /**< Řádky se do výšky nevejdou, rám má posuvník řádků. */
    bool hscroll;       /**< Rám se do šířky plochy nevejde, řádky mají vodorovný posuvník. */
} st_PANEL_HEXDUMP_VIEW_FIT;


/**
 * @brief Rozvrhne hex pohled do plochy: kdy se ukáže svislý a vodorovný posuvník a jak velké je okno řádků.
 *
 * Vodorovný posuvník je jen v ploše užší než rám (v širokém okně pohled
 * zůstává beze změny). Ubere řádkům výšku, jen když už není kam růst; může
 * tím vyvolat i posuvník řádků. Nejméně jeden řádek zůstane vidět vždy.
 *
 * @param full_w    Šířka rámu s celým obsahem bez posuvníku řádků.
 * @param avail_w   Šířka plochy pro rám.
 * @param total_h   Výška všech řádků.
 * @param max_h     Nejvyšší výška okna řádků.
 * @param row_h     Výška řádku (> 0).
 * @param scrollbar Tloušťka posuvníku.
 * @param border    Tloušťka okraje rámu.
 * @return Rozměry pohledu.
 * @note Čistá funkce.
 */
extern st_PANEL_HEXDUMP_VIEW_FIT panel_hexdump_view_fit ( float full_w, float avail_w, float total_h, float max_h,
                                                          float row_h, float scrollbar, float border );


/**
 * @brief Vodorovný rozsah buňky v hex pohledu (px od levé hrany neposunutého rámu); x1 <= x0 = žádná buňka.
 */
typedef struct st_PANEL_HEXDUMP_SPAN {
    float x0;           /**< Levá hrana. */
    float x1;           /**< Pravá hrana. */
} st_PANEL_HEXDUMP_SPAN;


/**
 * @brief Cílový vodorovný posuv hex pohledu, při kterém je vidět kurzor; společný pro disketu i Quick Disk.
 *
 * Vidět musí být celá buňka @p cell (sloupec, do kterého se píše). Vejde-li
 * se s ní do pohledu i protějšek @p pair (tatáž pozice ve druhém sloupci),
 * platí totéž pro obě. Posuv se mění, jen když buňka vidět není, a to
 * o nejmenší krok s okrajem @p margin. Při návratu doleva se posuv vrátí na 0
 * (je vidět i sloupec offsetu), pokud tam buňka vidět bude.
 *
 * @param scroll    Současný posuv.
 * @param view_w    Viditelná šířka (st_PANEL_HEXDUMP_VIEW_FIT::view_w).
 * @param content_w Šířka obsahu (st_PANEL_HEXDUMP_VIEW_FIT::content_w).
 * @param margin    Okraj kolem buňky po posunutí.
 * @param cell      Buňka kurzoru.
 * @param pair      Protějšek; prázdný rozsah = nebrat ohled.
 * @return Posuv 0 až content_w - view_w; 0, když se obsah vejde.
 * @note Čistá funkce.
 */
extern float panel_hexdump_scroll_x ( float scroll, float view_w, float content_w, float margin,
                                      st_PANEL_HEXDUMP_SPAN cell, st_PANEL_HEXDUMP_SPAN pair );


/**
 * @brief Změní konfiguraci blokového adresování (formulář ORIGIN, předvolby) a blok přečte znovu.
 *
 * S neuloženou editací (edit_mode && edit_dirty) konfiguraci odmítne
 * (Write by zapsal na jiné sektory) a nic nezmění; render formulář v tom
 * stavu zakazuje (panel_hexdump_action_disabled_reason() s
 * HEXDUMP_ACT_ORIGIN). Jinak hodnoty ořízne (origin_track <= max_track,
 * origin_sector >= 1, sectors_per_block 1 až
 * PANEL_HEXDUMP_MAX_SECTORS_PER_BLOCK), editaci bez změn ukončí a uloží
 * je. V režimu Block blok přečte znovu (panel_hexdump_read_sector(),
 * kurzor se ořízne, refresh_pending se shodí); v režimu Track/Sector se
 * konfigurace jen uloží.
 *
 * @param hd   Datový model; NULL = false.
 * @param disc Otevřený disk; NULL = false.
 * @param cfg  Nová konfigurace (zkopíruje se před změnou, smí ukazovat na hd->block_config); NULL = false.
 * @return true = konfigurace se změnila; false = odmítnuto (neuložená editace) nebo neplatné parametry.
 * @pre UI vlákno; disk nepatří běžící úloze session.
 * @note Vedlejší efekt: v režimu Block čtení sektorů disku.
 */
extern bool panel_hexdump_set_block_config ( st_PANEL_HEXDUMP_DATA *hd, st_MZDSK_DISC *disc,
                                             const st_HEXDUMP_BLOCK_CONFIG *cfg );


/**
 * @brief Proč je akce lišty nebo inspektoru zakázaná (bublina zakázaného prvku, pre-flight N13).
 *
 * Pravidla:
 * - HEXDUMP_ACT_EDIT: v editaci vždy povolený (vypnutí, se změnou #41);
 *   jinak bez dat "The block is outside the disk." (out_of_range),
 *   "The sector could not be read." (read_error), jinak "No data.".
 * - HEXDUMP_ACT_WRITE: při @p busy text úlohy; bez změny v editaci "No changes to write.".
 * - HEXDUMP_ACT_REVERT: bez změny v editaci "No changes to revert.".
 * - HEXDUMP_ACT_GET a HEXDUMP_ACT_PUT: jen při @p busy text úlohy.
 * - HEXDUMP_ACT_ORIGIN: s neuloženou editací "Write or revert the changes first.".
 *
 * Text úlohy je PANEL_DIR_BUSY_ACTION_TIP (panel_dir.h, jediná definice)
 * ("Not available while the disk is being defragmented."). Rám panel při
 * úloze nekreslí (pruh zaneprázdnění), @p busy je obrana.
 *
 * @param hd     Datový model; NULL = "No data.".
 * @param action Akce.
 * @param busy   true = session má běžící úlohu (mzdisk_session_is_busy()).
 * @return Nepřeložené msgid (statický řetězec, volající ho přeloží `_()`),
 *         nebo NULL = akce je povolená.
 */
extern const char *panel_hexdump_action_disabled_reason ( const st_PANEL_HEXDUMP_DATA *hd,
                                                          en_HEXDUMP_ACTION action, bool busy );


/**
 * @brief Výsledek jednoho snímku panel_hexdump_render() pro rám session.
 *
 * @par Invarianty:
 * - wrote nezávisí na úspěchu: neúspěšný Write, který už začal zapisovat
 *   (chyba I/O uprostřed bloku), má wrote == true i write_failed == true;
 *   chyba před prvním zápisem má wrote == false (final I1 D5, stejné
 *   pravidlo jako st_PANEL_BOOT_FRAME).
 * - save_request je 0 až 3; replace_request je 0 až 4.
 * - wrote a write_failed platí i pro Write v #41 u OPEN, CLOSE a EXIT
 *   (panel_hexdump_pending_write(), M4 preflightu D6). Rám zpracuje wrote
 *   (mzdisk_session_note_write(), stavový řádek) dřív než replace_request,
 *   aby byl disk po Write dirty a akce se pak zeptala na uložení disku
 *   (#2, u ukončení #3). RELOAD Write v #41 nemá, replace_request == 2
 *   vzniká jen po Discard.
 * - replace_request != 0 jen po úspěšném Write (OPEN, CLOSE, EXIT) nebo po
 *   Discard; po Cancel a po neúspěšném Write je 0 a čekající akce zanikne.
 */
typedef struct st_PANEL_HEXDUMP_FRAME {
    bool wrote;          /**< Write v tomto snímku (lišta, Ctrl+Enter, #41 u OPEN, CLOSE a EXIT) zapsal nebo mohl zapsat na disk (i neúspěšný): rám zavolá mzdisk_session_note_write(). */
    bool write_failed;   /**< Write v tomto snímku selhal: rám nastaví LAST_OP_FAILED, jinak při wrote "Hexdump - OK" (i při dalším zápisu); chybový modál už otevřel panel_hexdump_write(). */
    int save_request;    /**< 0 = nic; 1 = Save, 2 = Save As, 3 = Save Copy As: uživatel v #41 zvolil Discard u čekajícího uložení, rám uloží. */
    int replace_request; /**< 0 = nic; 1 = Open, 2 = Reload, 3 = zavření disku nebo okna, 4 = ukončení aplikace: uživatel v #41 zvolil Write (úspěšný, ne u Reload) nebo Discard u čekající akce, rám ji provede. */
    bool wants_text_input; /**< Panel v tomto snímku směl brát klávesy a edituje ASCII sloupec (panel_hexdump_wants_text_input()): rám zapne textový vstup SDL (mzdisk_frame_text_input_action(), bug 2026-12-10-002). */
} st_PANEL_HEXDUMP_FRAME;


/**
 * @brief Vykreslí hexdump panel (ImGui rendering, koncept D5).
 *
 * Tenká vrstva nad modelem (`panel_hexdump_imgui.cpp`): lišta (segment
 * Track / Sector | Block, steppery, Edit, Get, Put; vpravo Modified,
 * Revert, Write a přepínač inspektoru) se zkracováním
 * panel_dir_toolbar_level(), hex pohled (záhlaví, řádky 18 px se zebrou,
 * kurzor, změněné bajty, ImGuiListClipper), inspektor (CURSOR, VALUE,
 * DISPLAY, ORIGIN) a stavy (chyba čtení, Out of range, bez dat). Navigace
 * jde přes panel_hexdump_navigate(), klávesy přes st_HEXDUMP_KEYS
 * a panel_hexdump_handle_keys(), Write přes panel_hexdump_write(), modál
 * #41 pro každé `pending` (Discard u SAVE a SAVE_AS vrátí save_request;
 * u OPEN, CLOSE a EXIT tlačítka Cancel, Discard a Write s otázkou podle
 * druhu, Write přes panel_hexdump_pending_write(), Write i Discard vrátí
 * replace_request 1, 3 nebo 4; u RELOAD jen Cancel a Discard, Discard
 * vrátí replace_request 2).
 * Neuložená editace s odloženým přepočtem (refresh_pending) má pod lištou
 * a mezerou PANEL_TOOLBAR_BODY_GAP pruh upozornění ui_notice_bar() (M3 D6).
 * Prvky panelu nemají klávesovou navigaci ImGui (ImGuiItemFlags_NoNav,
 * vzor Block Map), aby šipky, PgUp, PgDn, Home, End a Tab nedostala
 * navigace i hexdump zároveň.
 *
 * @param hd          Datový model.
 * @param disc        Otevřený disk (čtení při navigaci, zápis při editaci); NULL = prázdný stav.
 * @param detect      Výsledek auto-detekce FS (předvolba CP/M Blocks); smí být NULL.
 * @param raw_io_data Datový model Raw I/O okna (Get a Put); NULL = Get a Put zakázané.
 * @param busy        true = session má běžící úlohu: Get, Put a Write zakázané (obrana; rám
 *                    panel při úloze nekreslí, viz render_active_panel()).
 * @param err         Chybový modál session pro chybu zápisu; smí být NULL.
 * @return Výsledek snímku (zápis, chyba zápisu, požadavek uložení).
 * @pre Uvnitř okna obsahu session, UI vlákno.
 * @note Vedlejší efekty: čtení a zápis sektorů disku, změny modelu.
 */
extern st_PANEL_HEXDUMP_FRAME panel_hexdump_render ( st_PANEL_HEXDUMP_DATA *hd,
                                                     st_MZDSK_DISC *disc,
                                                     const st_MZDSK_DETECT_RESULT *detect,
                                                     struct st_PANEL_RAW_IO_DATA *raw_io_data,
                                                     bool busy,
                                                     st_MZDISK_ERROR_DIALOG *err );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_HEXDUMP_H */
