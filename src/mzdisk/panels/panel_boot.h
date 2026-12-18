/**
 * @file panel_boot.h
 * @brief Model panelu Boot Sector: IPLPRO, DINFO, systémové stopy a operace s bootstrapem.
 *
 * Zobrazuje kompletní informace z boot sektoru (alokační blok 0):
 * IPLPRO hlavičku se všemi poli (jméno, typ, adresy, velikost) a u FS FSMZ
 * blok DINFO (alokační blok 15) tak, jak jsou pole uložená. Dostupné pro
 * libovolný disk s FSMZ boot trackem (FSMZ, CP/M, MRS i BOOT_ONLY).
 *
 * Operace s bootstrapem (en_PANEL_BOOT_OP) jdou přes panel_boot_run():
 * - Get: export bootstrapu do MZF (jen s platnou IPLPRO),
 * - Put Bottom (bloky 1-14/15, všechny FS), Put Normal (FAREA) a Put Over
 *   (za oblastí bitmapy DINFO; Normal a Over jen plný FSMZ), jen bez platné
 *   IPLPRO,
 * - Clear, Rename, Set (jen s platnou IPLPRO).
 * Chyba validace i chyba I/O otevře chybový modál vrstvy D2
 * (st_MZDISK_ERROR_DIALOG, rozhodnutí 6 dávky D5); důvody zákazu operací
 * vrací panel_boot_op_disabled_reason().
 *
 * Pro CP/M disky doplňuje kartu "System Tracks" - informace o rezervovaných
 * stopách obsahujících CCP+BDOS+BIOS, které miniboot načítá do paměti Z80.
 *
 * Architektura panel-split:
 *   panel_boot.h/.c          - datový model + logika (čisté C)
 *   panel_boot_imgui.cpp     - ImGui rendering (C++), lišta a karty podle
 *                              `devdocs/mzdisk/10-redesign/concepts/d5-boot.spec.md`
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_BOOT_H
#define MZDISK_PANEL_BOOT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "config.h"
#include "dialogs.h"
#include "media.h"


/**
 * @brief Šířka plochy panelu (logické px), pod kterou jde karta BOTTOM BOOTSTRAP pod levý sloupec karet.
 *
 * Zadání `d5-boot.spec.md` (Umístění a rozměry, Úzké okno).
 */
#define PANEL_BOOT_NARROW_W 860

/**
 * @brief Nejvyšší počet popisků, které vrátí panel_boot_card_labels().
 *
 * IPLPRO 10 + DINFO 4 nebo SYSTEM TRACKS 5 + BOTTOM BOOTSTRAP 1 = nejvýš 16;
 * rezerva pro budoucí řádky.
 */
#define PANEL_BOOT_MAX_CARD_LABELS 24


/**
 * @brief Operace panelu Boot Sector (lišta a modály; panel_boot_run()).
 */
typedef enum en_PANEL_BOOT_OP {
    PANEL_BOOT_OP_GET = 0,      /**< Get: export bootstrapu do MZF souboru (cesta = cíl). */
    PANEL_BOOT_OP_PUT_BOTTOM,   /**< Put > Bottom: MZF jako bottom bootstrap od bloku 1 (cesta = zdroj; ui.preserve_fsmz). */
    PANEL_BOOT_OP_PUT_NORMAL,   /**< Put > Normal: MZF do volného místa FAREA plného FSMZ (cesta = zdroj). */
    PANEL_BOOT_OP_PUT_OVER,     /**< Put > Over: MZF za oblast bitmapy DINFO plného FSMZ (cesta = zdroj). */
    PANEL_BOOT_OP_CLEAR,        /**< Clear: smazání bootstrapu (modál #33, cesta se nepoužije). */
    PANEL_BOOT_OP_RENAME,       /**< Rename: nové jméno z ui.rename_buf (modál #34, cesta se nepoužije). */
    PANEL_BOOT_OP_SET           /**< Set: STRT, EXEC a typ z ui.set_* (modál #35, cesta se nepoužije). */
} en_PANEL_BOOT_OP;


/**
 * @brief Stav ovládání panelu Boot Sector (zaškrtávátko, modály a jejich vstup).
 *
 * panel_boot_load() tuto část modelu zachová: přepočet pohledů po zápisu
 * jinde (mzdisk_session_views_frame()) tak nezavře otevřený modál ani
 * nezahodí rozepsaný vstup (concern úkolu 1 dávky D5). Nový disk v session
 * stav vynuluje (mzdisk_session_load()).
 *
 * @par Invarianty:
 * - rename_buf a suggested_name jsou vždy ukončené nulou.
 * - initialized == false jen před prvním panel_boot_load() (nulový stav);
 *   první načtení nastaví výchozí preserve_fsmz = true.
 */
typedef struct st_PANEL_BOOT_UI {
    bool initialized;               /**< Výchozí hodnoty už nastavilo panel_boot_load() (zaškrtávátko se pak nepřepisuje). */
    bool preserve_fsmz;             /**< Zaškrtávátko "Preserve FSMZ compatibility (Mini mode)": Put Bottom na plném FSMZ nejvýš do bloku 14. */
    bool show_clear_confirm;        /**< Modál Clear (#33) je otevřený (mzdisk_dlg_confirm(), po volbě false). */
    bool show_rename;               /**< Modál Rename (#34) je otevřený (mzdisk_dlg_rename(), po volbě false). */
    char rename_buf[20];            /**< Editovaný ASCII název v modálu Rename. */
    bool show_set;                  /**< Modál Set (#35) je otevřený (vrstva dialogů, po OK nebo Cancel false). */
    uint16_t set_fstrt;             /**< Editovaná start address v modálu Set. */
    uint16_t set_fexec;             /**< Editovaná exec address v modálu Set. */
    char suggested_name[64];        /**< Navržené jméno souboru pro Get ("<jméno>.mzf", panel_boot_begin_get()). */
} st_PANEL_BOOT_UI;


/**
 * @brief Datový model boot sector panelu.
 *
 * Obsahuje zpracovaná data z IPLPRO hlavičky (alokační blok 0)
 * a DINFO bloku (alokační blok 15) a stav ovládání panelu (ui).
 * Data se naplní voláním panel_boot_load() a renderují
 * v panel_boot_render().
 *
 * @par Invarianty:
 * - Pokud has_iplpro == false, pole iplpro_* nejsou platná.
 * - Pole name, mz_name, fsize, fstrt, fexec, block* a boot_type_msgid
 *   jsou platná jen při iplpro_valid (jinak nulová, boot_type_msgid NULL).
 * - Pokud has_dinfo == false, pole dinfo_* nejsou platná.
 * - name[] je vždy null-terminated.
 * - max_bottom_blocks odpovídá ui.preserve_fsmz a is_full_fsmz
 *   (panel_boot_load(), panel_boot_set_preserve()).
 *
 * @par Vlastnictví:
 * boot_type_msgid ukazuje na statický literál z panel_boot_classify().
 */
typedef struct st_PANEL_BOOT_DATA {
    bool is_loaded;                 /**< Panel má nějaká data k zobrazení (disk má FSMZ boot track). */
    en_MZDSK_FS_TYPE fs_type;       /**< Typ filesystému (karta DINFO jen pro MZDSK_FS_FSMZ, ruling N12). */

    /* IPLPRO hlavička (alokační blok 0) */
    bool has_iplpro;                /**< Blok 0 se podařilo přečíst. */
    bool iplpro_valid;              /**< Hlavička prošla validací (ftype==0x03, "IPLPRO"). */
    char name[18];                  /**< Jméno bootstrap programu (ASCII fallback pro názvy souborů). */
    uint8_t mz_name[18];            /**< Originální jméno v Sharp MZ ASCII (pro konverzi dle zvoleného kódování). */
    int mz_name_len;                /**< Délka platných bajtů v mz_name. */
    uint8_t ftype;                  /**< Typ souboru (očekávaná hodnota 0x03; uložen i u neplatné hlavičky). */
    uint16_t fsize;                 /**< Velikost bootstrap programu v bajtech. */
    uint16_t fstrt;                 /**< Startovací adresa v paměti Z80. */
    uint16_t fexec;                 /**< Spouštěcí adresa v paměti Z80. */
    uint16_t block;                 /**< Počáteční alokační blok bootstrap programu. */
    uint16_t block_count;           /**< Počet alokačních bloků (zaokrouhleno nahoru). */
    uint16_t block_end;             /**< Koncový alokační blok (block + block_count - 1); při block_count == 0 (fsize == 0) rovno block. */
    const char *boot_type_msgid;    /**< Typ bootstrapu: msgid z panel_boot_classify() ("Mini", "Bottom", "Over FSMZ", "Normal"), překládá render; NULL bez platné IPLPRO. */

    /* DINFO blok (alokační blok 15) */
    bool has_dinfo;                 /**< DINFO blok je platný (přečtený); jen FS FSMZ (panel_boot_read_summary(), final M1 D5). */
    uint8_t volume_number;          /**< Master (0) nebo slave (>0). */
    uint8_t farea;                  /**< Počáteční blok souborové oblasti. */
    uint16_t dinfo_used;            /**< Uložený čítač obsazených bloků (`used`). */
    uint16_t dinfo_blocks;          /**< Uložené pole `blocks` (číslo posledního bloku, karta "Last block"). */

    /* System tracks (CP/M reserved stopy s CCP+BDOS+BIOS) */
    bool has_system_tracks;         /**< Disk má systémové stopy (CP/M). */
    uint16_t system_tracks_off;     /**< DPB.off - celkový počet rezervovaných stop (včetně boot). */
    uint16_t system_tracks_count;   /**< Počet systémových stop (off - 1, bez boot tracku). */
    uint32_t system_tracks_size;    /**< Celková velikost systémových stop v bajtech. */
    char system_tracks_range[64];   /**< Textový popis rozsahu stop (např. "0, 2-3"). */

    /* Bottom bootstrap */
    uint16_t max_bottom_blocks;     /**< Maximální počet bloků pro bottom bootstrap (podle ui.preserve_fsmz). */
    bool is_full_fsmz;              /**< Disk je v plném FSMZ formátu (DSK_TOOLS_IDENTFORMAT_MZBASIC). */

    st_PANEL_BOOT_UI ui;            /**< Stav ovládání; panel_boot_load() ho zachová. */
} st_PANEL_BOOT_DATA;


/**
 * @brief Výsledek jednoho snímku panel_boot_render() pro rám okna.
 *
 * @par Invarianty:
 * - ok a wrote mají smysl jen při op_done.
 * - wrote nezávisí na ok: neúspěšná operace, která už začala zapisovat
 *   (chyba I/O uprostřed), má wrote == true; chyba validace před prvním
 *   zápisem a Get mají wrote == false (panel_boot_run_ex()).
 */
typedef struct st_PANEL_BOOT_FRAME {
    bool op_done;   /**< V tomto snímku proběhla operace panel_boot_run_ex() (i Get a i neúspěšná). */
    bool ok;        /**< Operace skončila MZDSK_RES_OK (stavový řádek "Boot - OK", jinak "Boot - FAILED"). */
    bool wrote;     /**< Operace zapsala nebo mohla zapsat na disk (i neúspěšná): rám volá mzdisk_session_note_write(). */
} st_PANEL_BOOT_FRAME;


/**
 * @brief Změřené šířky lišty Boot Sector (px) pro panel_boot_toolbar_plan().
 *
 * Lišta má dvě skupiny: Get a Put (první řádek při zalomení) a Rename, Set,
 * oddělovač a Clear (druhý řádek při zalomení). Mezi skupinami je
 * v jednom řádku oddělovač s mezerami. Šířky měří render (CalcTextSize,
 * rozměry uikit), model z nich jen rozhoduje.
 *
 * @par Invarianty:
 * - Všechny šířky a úspory jsou >= 0; úspora kroku je nejvýš šířka prvků, které zkracuje.
 * - Šířky skupin jsou plné (bez zkrácení), včetně vnitřních mezer a oddělovačů.
 */
typedef struct st_PANEL_BOOT_TB_WIDTHS {
    float get_put_w;        /**< Skupina Get a Put (s mezerou mezi nimi). */
    float edit_w;           /**< Skupina Rename, Set, oddělovač a Clear (s mezerami). */
    float join_w;           /**< Oddělovač s mezerami mezi skupinami v jednom řádku. */
    float save_set;         /**< Úspora kroku 1: Set jen ikona. */
    float save_rename;      /**< Úspora kroku 2: Rename jen ikona. */
    float save_get_put;     /**< Úspora kroku 3: Get a Put jen ikony (Put dál se šipkou). */
} st_PANEL_BOOT_TB_WIDTHS;


/**
 * @brief Rozvržení lišty Boot Sector: zkrácení a zalomení skupiny Rename, Set a Clear na druhý řádek.
 *
 * @par Invarianty:
 * - wrap == false: level 0 až 3 a lišta se po `level` krocích vejde do šířky
 *   (panel_dir_toolbar_wrap() vrací wrap == false jen tehdy).
 * - wrap == true: level == 3; příznaky kroků platí po řádcích (krok 3 první
 *   řádek, kroky 1 a 2 druhý).
 * - Žádný funkční prvek se neskrývá ani neořízne (ruling úzké lišty D5);
 *   Clear se nezkracuje.
 */
typedef struct st_PANEL_BOOT_TB_PLAN {
    int level;              /**< Kroky zkracování jednořádkové lišty (0 až 3); při zalomení 3. */
    bool wrap;              /**< Rename, Set a Clear jsou na druhém řádku. */
    bool icon_set;          /**< Krok 1: Set jen ikona. */
    bool icon_rename;       /**< Krok 2: Rename jen ikona. */
    bool icons_get_put;     /**< Krok 3: Get a Put jen ikony. */
} st_PANEL_BOOT_TB_PLAN;


/**
 * @brief Rozvrhne lištu Boot Sector do šířky plochy (zadání "Lišta" a ruling úzké lišty D5).
 *
 * 1. Jeden řádek: plná šířka `get_put_w + join_w + edit_w`; kroky Set,
 *    Rename, Get a Put přes panel_dir_toolbar_wrap(). Vejde-li se lišta po
 *    `level` krocích, zůstává v jednom řádku.
 * 2. Jinak se skupina Rename, Set a Clear zalomí na druhý řádek; první řádek
 *    (`get_put_w`) zkracuje jen krok 3, druhý (`edit_w`) jen kroky 1 a 2,
 *    každý jen tolik, kolik potřebuje.
 * Je-li plocha užší i než zkrácený řádek, řádek přetéká (asi 140 px při
 * měřítku 1,0 a en [neověřeno pro všechny jazyky]).
 *
 * @param avail_w Šířka plochy lišty v px.
 * @param w       Změřené šířky; NULL = jednořádková lišta bez zkrácení.
 * @return Rozvržení.
 * @note Čistá funkce.
 */
extern st_PANEL_BOOT_TB_PLAN panel_boot_toolbar_plan ( float avail_w, const st_PANEL_BOOT_TB_WIDTHS *w );


/**
 * @brief Souhrn bootstrapu z bloku 0 (IPLPRO) a na FS FSMZ z bloku 15 (DINFO).
 *
 * Jedno čtení pro Boot Sector (panel_boot_load()) i Info (panel_info_load()),
 * aby oba panely ukázaly stejný typ bootstrapu a jméno (final M1 D5).
 *
 * @par Invarianty:
 * - readable == false: všechna ostatní pole kromě DINFO jsou nulová.
 * - valid == false: fsize, fstrt, fexec, block*, name*, mz_name* jsou nulové
 *   (prázdné řetězce) a type_msgid == NULL; ftype platí při readable.
 * - has_dinfo == true jen pro fs_type == MZDSK_FS_FSMZ; pole DINFO jsou jinak nulová.
 * - block_end == block + block_count - 1, při block_count == 0 block_end == block.
 * - name[] a mz_name[] jsou zakončené nulou; mz_name_len < sizeof ( mz_name ).
 *
 * @par Vlastnictví:
 * type_msgid ukazuje na statický literál z panel_boot_classify().
 */
typedef struct st_PANEL_BOOT_SUMMARY {
    bool readable;              /**< Blok 0 (IPLPRO) se podařilo přečíst. */
    bool valid;                 /**< Hlavička IPLPRO je platná (fsmz_tool_test_iplpro_header()). */
    uint8_t ftype;              /**< Surový typ z bloku 0 (i u neplatné hlavičky). */
    uint16_t fsize;             /**< Velikost bootstrapu v bajtech. */
    uint16_t fstrt;             /**< Startovací adresa v paměti Z80. */
    uint16_t fexec;             /**< Spouštěcí adresa v paměti Z80. */
    uint16_t block;             /**< Počáteční alokační blok. */
    uint16_t block_count;       /**< Počet bloků (velikost zaokrouhlená nahoru). */
    uint16_t block_end;         /**< Poslední blok (viz invarianty). */
    char name[18];              /**< Jméno jako ASCII záložní text (sharpmz_cnv_from()). */
    uint8_t mz_name[18];        /**< Jméno v Sharp MZ ASCII (pro převod podle zvoleného kódování). */
    int mz_name_len;            /**< Počet platných bajtů v mz_name. */
    const char *type_msgid;     /**< Typ bootstrapu z panel_boot_classify(); NULL bez platné hlavičky. */
    bool has_dinfo;             /**< DINFO přečtené (jen FS FSMZ); bere se v úvahu pro "Over FSMZ". */
    uint8_t volume_number;      /**< DINFO: master (0) nebo slave (>0). */
    uint8_t farea;              /**< DINFO: začátek souborové oblasti. */
    uint16_t dinfo_used;        /**< DINFO: uložený čítač `used`. */
    uint16_t dinfo_blocks;      /**< DINFO: uložené pole `blocks` (číslo posledního bloku). */
} st_PANEL_BOOT_SUMMARY;


/**
 * @brief Přečte souhrn bootstrapu: IPLPRO z bloku 0, DINFO z bloku 15 jen na FS FSMZ.
 *
 * Pravidlo DINFO převzaté z Info: blok 15 boot stopy je DINFO jen na FS
 * FSMZ; na Boot only, CP/M a MRS je to libovolný obsah a fsmz_read_dinfo()
 * ho nevaliduje, proto se nečte (jinak by bootstrap od bloku 16 mohl
 * vyjít jako "Over FSMZ" jen v jednom panelu).
 *
 * @param disc    Otevřený disk; NULL = nulový souhrn.
 * @param fs_type Typ FS z auto-detekce (DINFO jen pro MZDSK_FS_FSMZ).
 * @param out     Výstup; NULL = nic. Vždy se nejdřív vynuluje.
 * @post Platí invarianty st_PANEL_BOOT_SUMMARY.
 * @note Vedlejší efekt: čtení bloků 0 a 15 disku (cache disku). Chyba čtení
 *       se nehlásí jinak než příznaky readable a has_dinfo.
 */
extern void panel_boot_read_summary ( st_MZDSK_DISC *disc, en_MZDSK_FS_TYPE fs_type, st_PANEL_BOOT_SUMMARY *out );


/**
 * @brief Klasifikuje typ bootstrapu podle pozice a rozsahu bloků (sdílí Boot Sector a Info).
 *
 * Pravidla v pořadí:
 * - "Mini": block >= 1 a block_end <= 14 (bloky 1-14, DINFO a adresář nedotčené).
 * - "Bottom": block >= 1, block < 16 a block_end > 14 (přesahuje do DINFO a adresáře).
 * - "Over FSMZ": have_dinfo a block > dinfo_blocks (za hranicí souborové oblasti).
 * - "Normal": jinak (bootstrap v souborové oblasti, nebo blok 0).
 *
 * @param block        Počáteční blok bootstrapu (IPLPRO `block`).
 * @param block_end    Poslední blok bootstrapu (block + počet bloků - 1; při nulové velikosti block).
 * @param have_dinfo   DINFO je platné a má se brát v úvahu (jen FS FSMZ, panel_boot_read_summary()).
 * @param dinfo_blocks DINFO `blocks` (platné jen při have_dinfo).
 * @return Statický anglický msgid značený N_() ("Mini", "Bottom", "Over FSMZ",
 *         "Normal"); překládá ho až render přes _(). Nikdy NULL.
 * @note Čistá funkce bez vedlejších efektů.
 */
extern const char *panel_boot_classify ( uint16_t block, uint16_t block_end, bool have_dinfo,
                                         uint16_t dinfo_blocks );


/**
 * @brief Naplní datový model boot panelu z otevřeného disku a zachová stav ovládání.
 *
 * Přes panel_boot_read_summary() (stejné čtení jako Info) přečte IPLPRO
 * blok (alokační blok 0), zvaliduje hlavičku, uloží jméno (ASCII fallback
 * i Sharp MZ bajty) a na FS FSMZ přečte DINFO blok (volume, farea, uložené
 * `used` a `blocks`); na ostatních FS zůstane has_dinfo false. U CP/M
 * spočítá systémové stopy. Všechna pole modelu mimo `ui` se před načtením
 * vynulují. Pole `ui` (zaškrtávátko, otevřené modály a jejich vstup)
 * zůstane beze změny, jen při prvním načtení (`ui.initialized == false`)
 * se nastaví výchozí `preserve_fsmz = true`.
 *
 * Panel je dostupný pro libovolný disk s FSMZ boot trackem
 * (mzboot_track == 1).
 *
 * @param data Výstupní datový model (nulový, nebo z dřívějšího načtení).
 * @param disc Otevřený diskový obraz.
 * @param detect Výsledek auto-detekce filesystému.
 *
 * @pre data != NULL, disc je platně otevřený, detect je naplněný.
 * @post data->is_loaded == true, pokud disk má boot track; data->ui.initialized == true.
 * @post max_bottom_blocks odpovídá ui.preserve_fsmz.
 * @note Vedlejší efekt: čtení sektorů disku (cache disku).
 */
extern void panel_boot_load ( st_PANEL_BOOT_DATA *data, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect );


/**
 * @brief Nastaví zaškrtávátko "Preserve FSMZ compatibility (Mini mode)" a přepočítá Max bottom blocks.
 *
 * Plný FSMZ s preserve: 14 bloků (1-14, před DINFO); bez preserve: celkový
 * počet FSMZ bloků disku - 1. Ostatní disky: 15 bloků bez ohledu na
 * preserve (dnes jediný přepočet místo kopie v renderu, inventura kap. 5).
 *
 * @param d        Model.
 * @param disc     Otevřený disk (počet stop pro režim bez preserve).
 * @param preserve Nová hodnota zaškrtávátka.
 * @pre d != NULL, disc != NULL.
 * @post d->ui.preserve_fsmz == preserve, d->max_bottom_blocks přepočítané.
 */
extern void panel_boot_set_preserve ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, bool preserve );


/**
 * @brief Důvod, proč operace není povolená (bubliny zakázaných prvků lišty a nabídky Put).
 *
 * Pořadí kontrol: busy; model bez dat; u Put Normal a Over plný FSMZ;
 * u Put nečitelný blok 0 a platná IPLPRO; u Get, Clear, Rename a Set
 * platná IPLPRO.
 *
 * @param d    Model; NULL = "No boot sector data available.".
 * @param op   Operace.
 * @param busy true = session má běžící úlohu (obrana, rám panel při úloze nekreslí; ruling N13).
 * @return NULL = povoleno; jinak nepřeložený msgid (N_()) se statickou životností:
 *         PANEL_DIR_BUSY_ACTION_TIP (panel_dir.h) při busy,
 *         "No boot sector data available.", "Needs a full FSMZ disk." (Normal, Over
 *         mimo plný FSMZ), "IPLPRO header not readable." (Put bez čitelného bloku 0),
 *         "Clear the current bootstrap first." (Put s platnou IPLPRO),
 *         "No valid bootstrap." (Get, Clear, Rename, Set bez platné IPLPRO).
 * @note Čistá funkce nad modelem.
 */
extern const char *panel_boot_op_disabled_reason ( const st_PANEL_BOOT_DATA *d, en_PANEL_BOOT_OP op, bool busy );


/**
 * @brief Provede operaci panelu; chybu ohlásí do chybového modálu, po zápisu model znovu načte.
 *
 * Nejdřív ověří panel_boot_op_disabled_reason() (bez busy); zakázaná operace
 * otevře modál s přeloženým důvodem a disk nemění. Pak:
 * - GET: panel_boot_get_bootstrap() do @p path,
 * - PUT_BOTTOM: bottom bootstrap z @p path podle `d->ui.preserve_fsmz`
 *   (příliš velký MZF, existující hlavička a nečitelný MZF dají volný
 *   text důvodu),
 * - PUT_NORMAL, PUT_OVER: panel_boot_put_normal() / panel_boot_put_over(),
 * - CLEAR: panel_boot_clear(),
 * - RENAME: panel_boot_rename() s `d->ui.rename_buf`,
 * - SET: panel_boot_set_header() s `d->ui.set_*`.
 * Chyba validace jde do mzdisk_dlg_error_set_text(), chyba knihovny (I/O)
 * do mzdisk_dlg_error_set_res() s důvodem z mzdisk_dlg_res_reason();
 * titulky N_("Get bootstrap failed"), N_("Put bootstrap failed")
 * (Bottom, Normal, Over), N_("Clear bootstrap failed"),
 * N_("Rename bootstrap failed"), N_("Set header failed"); řádek File nese
 * @p path (jen Get a Put). Po operaci, která zapsala nebo mohla zapsat
 * (i neúspěšné, viz panel_boot_run_ex()), zavolá panel_boot_load() (stav
 * ovládání zůstane). Obal panel_boot_run_ex() bez výstupu zápisu.
 *
 * @param d      Model (stav ovládání čte, po zápisu ho přenačte).
 * @param disc   Otevřený disk.
 * @param detect Výsledek auto-detekce (pro panel_boot_load()).
 * @param op     Operace.
 * @param path   Cesta k MZF (GET cíl, PUT zdroj); u ostatních ignorovaná (smí být NULL).
 * @param err    Chybový modál session; NULL = chyba se jen vrátí.
 * @return MZDSK_RES_OK při úspěchu; MZDSK_RES_INVALID_PARAM pro zakázanou
 *         operaci, NULL argument nebo chybějící cestu; jinak kód chyby operace
 *         (např. MZDSK_RES_NO_SPACE pro příliš velký bottom bootstrap).
 * @pre UI vlákno; disk nepatří běžící úloze session.
 * @post Při chybě je `err->open == true` (je-li err) a disk se nezměnil
 *       u chyb validace; částečný zápis při chybě I/O uprostřed operace
 *       knihovna nevrací zpět.
 * @note Vedlejší efekty: zápis na disk a do souboru @p path (Get), čtení
 *       souboru @p path (Put), přenačtení modelu.
 */
extern en_MZDSK_RES panel_boot_run ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                                     en_PANEL_BOOT_OP op, const char *path, st_MZDISK_ERROR_DIALOG *err );


/**
 * @brief Jako panel_boot_run(), navíc ohlásí, zda operace zapsala nebo mohla zapsat na disk.
 *
 * `*disk_written` je true, když operace došla k prvnímu zápisu na disk
 * (příznak se nastaví těsně před ním), tedy i při chybě I/O uprostřed
 * operace, kdy mohl zůstat částečný zápis. Je false pro Get, zakázanou
 * operaci a chyby před prvním zápisem: chybějící argument, existující
 * hlavička, nečitelný MZF, příliš velký bootstrap, nedostatek místa
 * ve FAREA, typ 0x00 u Set, chyba čtení bloku 0 (Rename, Set) nebo DINFO.
 * Model se přenačte právě při `*disk_written == true`.
 *
 * @param d            Model.
 * @param disc         Otevřený disk.
 * @param detect       Výsledek auto-detekce.
 * @param op           Operace.
 * @param path         Cesta k MZF (Get a Put).
 * @param err          Chybový modál session; NULL = chyba se jen vrátí.
 * @param disk_written Výstup: disk mohl být změněn; NULL = nehlásit.
 * @return Stejně jako panel_boot_run().
 * @post Při `*disk_written == true` volající označí session jako změněnou
 *       (mzdisk_session_note_write()), i když operace selhala.
 */
extern en_MZDSK_RES panel_boot_run_ex ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                                        en_PANEL_BOOT_OP op, const char *path, st_MZDISK_ERROR_DIALOG *err,
                                        bool *disk_written );


/**
 * @brief Get bootstrapu, který nepřepíše soubor otevřený v některém okně (RB7, bug 2026-12-17-003).
 *
 * @param d      Model.
 * @param disc   Otevřený disk.
 * @param detect Výsledek auto-detekce.
 * @param target Výsledek mzdisk_session_check_target() pro @p path těsně před voláním.
 * @param path   Cílový soubor MZF (UTF-8).
 * @param err    Chybový modál session; odmítnutý cíl i chyba Get mají titulek "Get bootstrap failed".
 * @return MZDSK_RES_INVALID_PARAM pro @p target jiný než MZDISK_TARGET_OK (soubor se nezmění),
 *         jinak výsledek panel_boot_run() s PANEL_BOOT_OP_GET.
 */
extern en_MZDSK_RES panel_boot_get_checked ( st_PANEL_BOOT_DATA *d, st_MZDSK_DISC *disc, st_MZDSK_DETECT_RESULT *detect,
                                             en_MZDISK_TARGET target, const char *path, st_MZDISK_ERROR_DIALOG *err );


/**
 * @brief Připraví modál Rename: předvyplní ASCII jméno bootstrapu a modál otevře.
 * @param d Model (s platnou IPLPRO; jinak se předvyplní prázdné jméno).
 * @post d->ui.show_rename == true, d->ui.rename_buf == d->name (oříznuté).
 */
extern void panel_boot_begin_rename ( st_PANEL_BOOT_DATA *d );


/**
 * @brief Připraví modál Set: předvyplní STRT, EXEC a typ z hlavičky a modál otevře.
 * @param d Model.
 * @post d->ui.show_set == true, ui.set_* odpovídají fstrt, fexec, ftype.
 */
extern void panel_boot_begin_set ( st_PANEL_BOOT_DATA *d );


/**
 * @brief Připraví navržené jméno souboru pro Get ("<jméno>.mzf", prázdné jméno "bootstrap.mzf").
 * @param d Model.
 * @post d->ui.suggested_name je ukončené nulou.
 */
extern void panel_boot_begin_get ( st_PANEL_BOOT_DATA *d );


/**
 * @brief Popisky řádků všech viditelných karet pro společný sloupec hodnot (zadání "Ke stavbě").
 *
 * Pořadí: IPLPRO HEADER ("Name", "Name encoding", "File type", "Size",
 * "Start address", "Exec address", "Start block", "Block count",
 * "Block range", "Bootstrap type"; vždy, i když se při neplatné hlavičce
 * řádky nekreslí, aby sloupec nepřeskakoval po Put a Clear), DINFO jen
 * pro `fs_type == MZDSK_FS_FSMZ` ("Volume", "File area start",
 * "Used blocks", "Last block"), SYSTEM TRACKS jen s `has_system_tracks`
 * ("Reserved tracks", "System tracks", "Abs. track range", "Total size",
 * "Content") a BOTTOM BOOTSTRAP ("Max bottom blocks").
 *
 * @param d   Model; NULL nebo bez dat = 0.
 * @param out Výstupní pole msgid (statické literály N_()); smí být NULL jen při max <= 0.
 * @param max Kapacita @p out (stačí PANEL_BOOT_MAX_CARD_LABELS).
 * @return Počet zapsaných msgid (nejvýš @p max).
 * @note Překlad a měření dělá render; čistá funkce.
 */
extern int panel_boot_card_labels ( const st_PANEL_BOOT_DATA *d, const char **out, int max );


/**
 * @brief Exportuje bootstrap do MZF souboru.
 *
 * Přečte IPLPRO hlavičku, zjistí umístění bootstrap dat
 * a uloží je jako MZF soubor (hlavička + tělo).
 *
 * @param disc Otevřený disk.
 * @param mzf_path Cesta k výstupnímu MZF souboru.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 *
 * @pre disc musí mít platný IPLPRO header.
 */
extern en_MZDSK_RES panel_boot_get_bootstrap ( st_MZDSK_DISC *disc, const char *mzf_path );


/**
 * @brief Nainstaluje bottom bootstrap z MZF souboru.
 *
 * Načte MZF, zapíše data od bloku 1 a aktualizuje IPLPRO hlavičku.
 * Na plném FSMZ v režimu Mini (data->ui.preserve_fsmz) nepřesáhne blok 14.
 * V režimu free (bez preserve) může využít více FSMZ bloků.
 * Na non-FSMZ discích limit je 15 bloků (1-15).
 *
 * @param data Datový model (ui.preserve_fsmz; max_bottom_blocks se přepočítá).
 * @param disc Otevřený disk.
 * @param mzf_path Cesta ke vstupnímu MZF souboru.
 * @return MZDSK_RES_OK při úspěchu; MZDSK_RES_FORMAT_ERROR při existující
 *         platné hlavičce, MZDSK_RES_NO_SPACE pro příliš velký bootstrap,
 *         jinak chybový kód čtení MZF nebo zápisu.
 *
 * @pre disc musí mít boot track. IPLPRO musí být prázdný (nejdřív clear).
 * @note Text důvodu pro modál skládá panel_boot_run(); tato funkce nic nehlásí.
 */
extern en_MZDSK_RES panel_boot_put_bottom ( st_PANEL_BOOT_DATA *data,
                                             st_MZDSK_DISC *disc,
                                             const char *mzf_path );


/**
 * @brief Nainstaluje normální FSMZ bootstrap z MZF souboru.
 *
 * Najde volné místo ve FAREA, zapíše data, aktualizuje IPLPRO
 * hlavičku, DINFO bitmapu a nastaví volume jako master.
 *
 * @param disc Otevřený disk.
 * @param mzf_path Cesta ke vstupnímu MZF souboru.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 *
 * @pre disc musí být v plném FSMZ formátu. IPLPRO musí být prázdný.
 */
extern en_MZDSK_RES panel_boot_put_normal ( st_MZDSK_DISC *disc, const char *mzf_path );


/**
 * @brief Nainstaluje over-FAREA bootstrap z MZF souboru (experimentální).
 *
 * Umístí bootstrap za oblast pokrytou DINFO bitmapou. Zapíše data,
 * aktualizuje IPLPRO hlavičku.
 *
 * @param disc Otevřený disk.
 * @param mzf_path Cesta ke vstupnímu MZF souboru.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 *
 * @pre disc musí být v plném FSMZ formátu. IPLPRO musí být prázdný.
 */
extern en_MZDSK_RES panel_boot_put_over ( st_MZDSK_DISC *disc, const char *mzf_path );


/**
 * @brief Odstraní bootstrap z disku.
 *
 * Na plném FSMZ: uvolní bloky v DINFO bitmapě, vyčistí IPLPRO,
 * nastaví disk jako slave.
 * Na ostatních: pouze vyčistí IPLPRO blok.
 *
 * @param disc Otevřený disk.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 *
 * @pre disc musí mít boot track.
 */
extern en_MZDSK_RES panel_boot_clear ( st_MZDSK_DISC *disc );


/**
 * @brief Přejmenuje bootstrap (upraví fname v IPLPRO bloku).
 *
 * Konvertuje ASCII jméno na Sharp MZ ASCII (délka FSMZ_IPLFNAME_LENGTH)
 * a zavolá fsmz_set_iplpro_header s ostatními poli NULL.
 *
 * @param disc Otevřený disk.
 * @param new_ascii_name Nové jméno v ASCII.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 *
 * @pre Disk má platnou IPLPRO hlavičku.
 */
extern en_MZDSK_RES panel_boot_rename ( st_MZDSK_DISC *disc, const char *new_ascii_name );


/**
 * @brief Aktualizuje STRT a EXEC v IPLPRO hlavičce.
 *
 * Wrapper nad fsmz_set_iplpro_header - upraví jen tato pole bez změny dat
 * bootstrapu. Pokud user nechce měnit některý field, předá stejnou hodnotu
 * jako je aktuální. Typ se nemění: ROM zavádí jen typ 0x03, s jiným by
 * bootstrap přestal existovat (bug 2026-12-17-026).
 *
 * @param disc Otevřený disk.
 * @param fstrt Nová start address (0x0000-0xFFFF).
 * @param fexec Nová exec address (0x0000-0xFFFF).
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_INVALID_PARAM pro NULL disk,
 *         jinak chybový kód.
 *
 * @pre Disk má platnou IPLPRO hlavičku.
 */
extern en_MZDSK_RES panel_boot_set_header ( st_MZDSK_DISC *disc, uint16_t fstrt, uint16_t fexec );


/**
 * @brief Vykreslí panel Boot Sector (lišta, karty, modály, souborové dialogy) a provede jeho operace (ImGui).
 *
 * Bez dat (disk bez boot stopy) jen prázdný stav "No boot sector data
 * available." bez lišty. Jinak lišta Get, Put (nabídka Bottom, Normal,
 * Over), Rename, Set a Clear a karty IPLPRO HEADER, DINFO (FS FSMZ) nebo
 * SYSTEM TRACKS (CP/M) a BOTTOM BOOTSTRAP se společným sloupcem hodnot;
 * pod PANEL_BOOT_NARROW_W jsou karty pod sebou. F2 otevře Rename
 * (panel_keys_allowed()), Delete nedělá nic (K22). Operace jdou přes
 * panel_boot_run(); chyby do @p err.
 *
 * @param data             Datový model.
 * @param disc             Otevřený disk (pro operace).
 * @param detect           Výsledek auto-detekce FS.
 * @param cfg              Konfigurace (kódování jména `boot_name_charset`, adresáře Get a Put; mění se a ukládá).
 * @param owner_session_id Id session pro klíče souborových dialogů ("BootGetDlg-<id>", "BootPutDlg-<id>").
 * @param busy             true = session má běžící úlohu (obrana: operace zakázané; rám panel při úloze nekreslí).
 * @param err              Chybový modál session.
 * @param check            Kontrola cíle Get proti otevřeným oknům (RB7); NULL = bez kontroly.
 * @return Výsledek snímku (operace, úspěch, zápis) pro stavový řádek a mzdisk_session_note_write().
 * @pre Uvnitř okna plochy panelu, UI vlákno.
 */
extern st_PANEL_BOOT_FRAME panel_boot_render ( st_PANEL_BOOT_DATA *data, st_MZDSK_DISC *disc,
                                               st_MZDSK_DETECT_RESULT *detect, st_MZDISK_CONFIG *cfg,
                                               uint64_t owner_session_id, bool busy,
                                               st_MZDISK_ERROR_DIALOG *err, mzdisk_target_check_cb check );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_BOOT_H */
