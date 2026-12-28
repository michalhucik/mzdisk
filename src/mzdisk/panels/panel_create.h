/**
 * @file panel_create.h
 * @brief Okno "Create New Disk" - datový model, presety a API.
 *
 * Samostatné ImGui okno pro vytvoření nového diskového obrazu. Médium
 * Floppy disk (DSK) podporuje předdefinované formáty (MZ-BASIC, CP/M SD/HD,
 * MRS, Lemmings) a custom geometrii s pravidlovým systémem a volitelně
 * provede inicializaci souborového systému (format). Médium Quick Disk
 * (návrh `devdocs/quick-disk/design.md`, Výchozí volby) vytvoří obraz QDF
 * (výchozí) nebo MZQ, naformátovaný (výchozí) nebo nenaformátovaný (Blank).
 *
 * Architektura panel-split:
 *   panel_create.h/.c          - datový model, presety, logika vytváření (čisté C)
 *   panel_create_imgui.cpp     - ImGui rendering (C++)
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_CREATE_H
#define MZDISK_PANEL_CREATE_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "libs/dsk/dsk.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/qd/qd.h"
#include "config.h"
#include "media.h"


/** @brief Maximální počet pravidel geometrie v Create okně. */
#define PANEL_CREATE_MAX_RULES 32

/** @brief Počet předdefinovaných presetů. */
#define PANEL_CREATE_PRESET_COUNT 6

/** @brief Index presetu "Custom format" (vždy první). */
#define PANEL_CREATE_PRESET_CUSTOM 0

/**
 * @brief Nejvíc viditelných řádků tabulky pravidel; nad tento počet má tabulka vlastní posuvník.
 *
 * Spec d2-create ("nad 5 pravidel vnitřní posuvník tabulky"). Vlastní
 * posuvník tabulka dostane jen tehdy, když se tělo formuláře se zkrácenou
 * tabulkou vejde pod strop okna (panel_create_rules_capped()); jinak se
 * posouvá celé tělo a tabulka nemá strop (nikdy dva vnořené posuvníky).
 * Podle tohoto počtu řádků se počítá i potřebná výška okna pro jeho
 * umístění (panel_create_window_top()).
 */
#define PANEL_CREATE_RULES_VISIBLE_ROWS 5

/**
 * @brief Horní hrana okna Create jako podíl výšky okna volajícího (12 %, ruling D2).
 *
 * Výchozí poloha; když se okno pod ni nevejde, posune se výš
 * (panel_create_window_top()).
 */
#define PANEL_CREATE_TOP_FRAC 0.12f

/**
 * @brief Pojistka ustálení okna: nejvíc měřených snímků, po kterých se okno ukáže i bez shody rozměrů.
 *
 * Běžně se okno ustálí za 3 až 5 snímků (vnořená okna s automatickou
 * výškou se dopočítávají s jednosnímkovým zpožděním). Pojistka brání
 * tomu, aby kmitající rozměr nechal okno skryté navždy.
 */
#define PANEL_CREATE_SETTLE_MAX_FRAMES 12


/**
 * @brief Druh nového média v okně Create (volba "Floppy disk" / "Quick Disk").
 */
typedef enum en_PANEL_CREATE_MEDIUM {
    PANEL_CREATE_MEDIUM_FLOPPY = 0,     /**< Disketa: obraz DSK podle presetu a pravidel geometrie (výchozí). */
    PANEL_CREATE_MEDIUM_QD              /**< Quick Disk: obraz QDF nebo MZQ (mzdsk_qd_create()); geometrie, FS a inverze se nevolí. */
} en_PANEL_CREATE_MEDIUM;


/**
 * @brief Pravidlo geometrie v editovatelné formě (UI stav).
 *
 * Jedno pravidlo popisuje sektory na stopách od from_track dále
 * (dokud nepřijde další pravidlo s vyšším from_track).
 *
 * @invariant sector_size_idx je v rozsahu 0..3 (128/256/512/1024 B).
 * @invariant order_idx je v rozsahu 0..3 (Custom/Normal/LEC/LEC HD).
 */
typedef struct st_PANEL_CREATE_RULE {
    int from_track;                         /**< Absolutní stopa, od které pravidlo platí. */
    int sectors;                            /**< Počet sektorů na stopě. */
    int sector_size_idx;                    /**< Index velikosti sektoru: 0=128, 1=256, 2=512, 3=1024. */
    int order_idx;                          /**< Index řazení sektorů: 0=Custom, 1=Normal, 2=LEC, 3=LEC HD. */
    uint8_t filler;                         /**< Filler byte pro nové sektory. */
    uint8_t sector_map[DSK_MAX_SECTORS];    /**< Mapa ID sektorů na stopě. */
} st_PANEL_CREATE_RULE;


/**
 * @brief Předdefinované pravidlo presetu (const data).
 *
 * Statická data popisující jednu vrstvu geometrie v presetu.
 * sector_map == NULL znamená automatické generování podle order_idx.
 */
typedef struct st_PANEL_CREATE_PREDEF_RULE {
    uint8_t from_track;                 /**< Absolutní stopa od které pravidlo platí. */
    uint8_t sectors;                    /**< Počet sektorů na stopě. */
    int ssize_idx;                      /**< Index velikosti sektoru (0..3). */
    int order_idx;                      /**< Index řazení sektorů (0..3). */
    const uint8_t *sector_map;          /**< Mapa sektorů, nebo NULL pro auto z order_idx. */
    uint8_t filler;                     /**< Filler byte. */
} st_PANEL_CREATE_PREDEF_RULE;


/**
 * @brief Předdefinovaný formát/preset.
 *
 * Obsahuje název, výchozí geometrii a pravidla.
 * Pole formattable určuje, zda preset umožňuje inicializaci FS.
 */
typedef struct st_PANEL_CREATE_PREDEF {
    const char *name;                           /**< Název presetu jako msgid (N_()); render ho překládá `_()`. */
    int default_sides;                          /**< Výchozí počet stran (1 nebo 2). */
    int default_tracks;                         /**< Výchozí celkový počet absolutních stop. */
    int count_rules;                            /**< Počet pravidel geometrie. */
    const st_PANEL_CREATE_PREDEF_RULE *rules;   /**< Pole předdefinovaných pravidel. */
    bool formattable;                           /**< Preset umožňuje formátování FS. */
} st_PANEL_CREATE_PREDEF;


/**
 * @brief Stav ustálení rozměrů okna Create po otevření (nález W1 posudku D2).
 *
 * Okno s automatickou výškou obsahuje vnořené okno těla s automatickou
 * výškou; ImGui dopočítává jejich velikost se zpožděním jednoho snímku,
 * takže výška okna v prvních snímcích po otevření kolísá. Render okno
 * proto drží skryté (bez vynechání rozvržení), dokud se výška okna,
 * výška těla a potřebná výška okna mezi dvěma po sobě jdoucími měřeními
 * nezmění (panel_create_settle_update()), a teprve pak ho ukáže a otevře
 * modály.
 *
 * @invariant settled == false implikuje visible_frames == 0.
 * @invariant frames <= PANEL_CREATE_SETTLE_MAX_FRAMES.
 */
typedef struct st_PANEL_CREATE_SETTLE {
    int frames;             /**< Měřené snímky před ustálením (okno skryté). */
    int visible_frames;     /**< Viditelné snímky po ustálení (0 = okno ještě nebylo vidět). */
    bool settled;           /**< Rozměry jsou ustálené (nebo vypršela pojistka); okno se kreslí viditelně. */
    float last_win_h;       /**< Výška okna z minulého měření v px. */
    float last_body_h;      /**< Výška těla formuláře z minulého měření v px. */
    float last_need_h;      /**< Potřebná výška okna z minulého měření v px. */
} st_PANEL_CREATE_SETTLE;


/**
 * @brief Hlavní stav Create okna.
 *
 * Obsahuje veškerý editovatelný stav: výběr presetu, geometrii,
 * pravidla, cestu k souboru a výstupní flagy po vytvoření disku.
 * Navíc stav ustálení okna (settle), který čte i režim snímků.
 *
 * @invariant preset_idx je v rozsahu 0..PANEL_CREATE_PRESET_COUNT-1.
 * @invariant count_rules je v rozsahu 1..PANEL_CREATE_MAX_RULES.
 * @invariant sides je 1 nebo 2.
 * @invariant medium je hodnota en_PANEL_CREATE_MEDIUM; qd_format je QD_FORMAT_QDF nebo QD_FORMAT_MZQ.
 *            Nastavení diskety (preset, pravidla, format_filesystem) se při Quick Disku nemění,
 *            jen se nepoužije.
 */
typedef struct st_PANEL_CREATE_DATA {
    bool is_open;                           /**< Okno je otevřené (řídí ImGui::Begin). */

    /* médium */
    int medium;                             /**< Druh média (en_PANEL_CREATE_MEDIUM), výchozí disketa. */
    int qd_format;                          /**< Formát nového Quick Disku (en_QD_FORMAT), výchozí QD_FORMAT_QDF (design, Výchozí volby). */
    bool qd_blank;                          /**< Nový Quick Disk nenaformátovaný (Blank); výchozí false = naformátovaný. */

    /* nastavení geometrie */
    int preset_idx;                         /**< Index aktuálního presetu. */
    int sides;                              /**< Počet stran (1 nebo 2). */
    int tracks;                             /**< Celkový počet absolutních stop. */
    int count_rules;                        /**< Počet aktivních pravidel. */
    st_PANEL_CREATE_RULE rules[PANEL_CREATE_MAX_RULES]; /**< Editovatelná pravidla geometrie. */
    bool format_filesystem;                 /**< Inicializovat souborový systém po vytvoření. */

    /* soubor */
    char filename[256];                     /**< Jméno výstupního souboru bez přípony (příponu dává panel_create_extension()). */
    char directory[MZDISK_CONFIG_PATH_MAX]; /**< Cílový adresář. */

    /* výstup po Create */
    bool created;                           /**< Příznak: disk byl úspěšně vytvořen (ke zpracování app_imgui). */
    char created_filepath[MZDISK_CONFIG_PATH_MAX + 260]; /**< Plná cesta k vytvořenému souboru (DSK, QDF nebo MZQ). */

    /* potvrzení přepisu */
    bool confirm_overwrite;                 /**< Příznak: čekáme na potvrzení přepisu existujícího souboru
                                                 (zároveň `*open` modálu "File already exists"). */

    /* modál Custom Sector Map */
    bool map_open;                          /**< Modál Custom Sector Map je otevřený (`*open` vrstvy dialogů). */
    int map_rule_idx;                       /**< Index pravidla, jehož mapu modál edituje (platí při map_open). */
    uint8_t map_edit[DSK_MAX_SECTORS];      /**< Rozpracovaná kopie mapy sektorů; do pravidla až po OK. */

    /* chybová hláška */
    char error_msg[2048 + 64];              /**< Poslední chybová hláška (prázdný řetězec = žádná chyba), přeložená `_()` už při vzniku (obsahuje cestu nebo text chyby knihovny; okno je krátkodobé, D6). Velikost aspoň MZDISK_DLG_REASON_MAX + 64 (hlídá panel_create.c): místo pro předponu "Cannot save DSK file: " a celý text z mzdisk_dlg_save_failure_text() včetně cesty obnovovací kopie (jako `last_save_error` session). */

    /* vykreslovací stav */
    st_PANEL_CREATE_SETTLE settle;          /**< Ustálení rozměrů po otevření; nuluje ho panel_create_init()
                                                 a render při každém otevření okna. */
} st_PANEL_CREATE_DATA;


/**
 * @brief Vrátí ukazatel na pole předdefinovaných presetů.
 *
 * @return Statické pole o PANEL_CREATE_PRESET_COUNT prvcích.
 */
extern const st_PANEL_CREATE_PREDEF* panel_create_get_presets ( void );


/**
 * @brief Inicializuje stav Create okna na výchozí hodnoty.
 *
 * Nastaví výchozí preset (MZ-BASIC, index 1), naplní pravidla
 * z presetu a nastaví výchozí jméno souboru. Médium je disketa
 * (PANEL_CREATE_MEDIUM_FLOPPY); volby Quick Disku jsou QDF a naformátovaný
 * obraz (qd_blank false), platí po přepnutí panel_create_set_medium().
 * Složka je mzdisk_config_dialog_dir() nad `last_create_dir`: existující
 * složka posledního New Disk, jinak poslední Open, jinak náhradní složka
 * dialogů (může být prázdná).
 *
 * @param data Ukazatel na datový model Create okna. Nesmí být NULL.
 * @param cfg Ukazatel na konfiguraci (pro last_create_dir a last_open_dir). Nesmí být NULL.
 *
 * @pre data != NULL, cfg != NULL.
 * @post data je kompletně inicializovaný a připravený k zobrazení.
 */
extern void panel_create_init ( st_PANEL_CREATE_DATA *data, const st_MZDISK_CONFIG *cfg );


/**
 * @brief Naplní pravidla z vybraného presetu.
 *
 * Přepíše sides, tracks, count_rules a rules[] hodnotami z presetu.
 * Automaticky nastaví format_filesystem podle presetu (formattable).
 *
 * @param data Ukazatel na datový model. Nesmí být NULL.
 * @param preset_idx Index presetu (0..PANEL_CREATE_PRESET_COUNT-1).
 *
 * @pre data != NULL, preset_idx je platný.
 * @post Pravidla, sides, tracks a format_filesystem jsou přepsány z presetu.
 */
extern void panel_create_load_preset ( st_PANEL_CREATE_DATA *data, int preset_idx );


/**
 * @brief Přepne preset na "Custom format" a vypne formátování (K09).
 *
 * Volá se při první změně pravidla geometrie (pole pravidla, Map, koš,
 * "+ Add rule") a při změně stran u presetu, který jednostranný disk
 * nepodporuje. Pravidla, strany ani stopy nemění. Formátování se vypne,
 * protože Custom formátovat nejde (panel_create_execute() by jinak
 * vytvořil formátovaný disk z presetu, ne z upravených pravidel).
 *
 * @param data Datový model; NULL = nic.
 * @post data->preset_idx == PANEL_CREATE_PRESET_CUSTOM, data->format_filesystem == false.
 */
extern void panel_create_mark_custom ( st_PANEL_CREATE_DATA *data );


/**
 * @brief Přidá na konec pravidlo 16 x 256 B, pořadí Normal, filler 0xFF a přepne na Custom.
 *
 * Nové pravidlo začíná na stopě o jednu vyšší než poslední pravidlo
 * (u prázdného seznamu na stopě 0); mapa sektorů je vygenerovaná pro
 * pořadí Normal (dsk_tools_make_sector_map()).
 *
 * @param data Datový model; NULL = nic.
 * @return true = pravidlo přidáno; false = už je PANEL_CREATE_MAX_RULES
 *         pravidel (nebo NULL), stav se nemění.
 * @post Při true: count_rules o 1 větší, panel_create_mark_custom().
 */
extern bool panel_create_add_rule ( st_PANEL_CREATE_DATA *data );


/**
 * @brief Odebere pravidlo na indexu @p idx (další se posunou) a přepne na Custom.
 *
 * @param data Datový model; NULL = nic.
 * @param idx  Index pravidla 0 až count_rules - 1.
 * @return true = odebráno; false = zbývá jediné pravidlo, index je mimo
 *         rozsah nebo data je NULL (stav se nemění).
 * @post Při true: count_rules o 1 menší, panel_create_mark_custom().
 */
extern bool panel_create_remove_rule ( st_PANEL_CREATE_DATA *data, int idx );


/**
 * @brief Nastaví pořadí sektorů pravidla a přepne na Custom.
 *
 * Pro pořadí jiné než Custom (0) přegeneruje mapu sektorů pravidla
 * přes dsk_tools_make_sector_map() (Normal = 1, 2, ..., N). Pořadí Custom
 * mapu nechá, edituje ji modál Map.
 *
 * @param data      Datový model; NULL = nic.
 * @param idx       Index pravidla 0 až count_rules - 1 (jinak nic).
 * @param order_idx Pořadí 0 až 3 (Custom/Normal/LEC/LEC HD; jinak nic).
 * @post Při platných parametrech: rules[idx].order_idx == order_idx, panel_create_mark_custom().
 */
extern void panel_create_set_rule_order ( st_PANEL_CREATE_DATA *data, int idx, int order_idx );


/**
 * @brief Nastaví počet stran; u presetu bez jednostranné varianty přepne na Custom.
 *
 * Presety CP/M SD (2) a CP/M HD (3) jednostranný disk podporují
 * (formátovací funkce berou počet stran), proto preset zůstane
 * (rozhodnutí autora D2, výjimka z K09). Ostatní presety při skutečné
 * změně přejdou na Custom (panel_create_mark_custom()). Po přechodu na
 * dvě strany se počet stop srovná na sudý (stejný ořez jako
 * panel_create_set_tracks()); srovnání samo preset nepřepíná.
 *
 * @param data  Datový model; NULL = nic.
 * @param sides Počet stran 1 nebo 2 (jiná hodnota = nic).
 * @post data->sides == sides; při dvou stranách je data->tracks sudé.
 */
extern void panel_create_set_sides ( st_PANEL_CREATE_DATA *data, int sides );


/**
 * @brief Nastaví celkový počet stop s ořezem; preset ani Format nemění.
 *
 * Ořízne na 1 až DSK_MAX_TOTAL_TRACKS; při dvou stranách zaokrouhlí lichý
 * počet nahoru na sudý (na DSK_MAX_TOTAL_TRACKS, který je sudý, dolů).
 * Preset zůstane (výjimka z K09, rozhodnutí Michala 2026-12-10):
 * formátovací funkce presetů MZ-BASIC, CP/M SD, CP/M HD a MRS berou
 * data->tracks, preset s jiným počtem stop tedy vytvoří formátovaný disk.
 * Pravidla geometrie se nemění, každé platí od svého from_track dál.
 *
 * @param data   Datový model; NULL = nic.
 * @param tracks Požadovaný celkový počet absolutních stop.
 * @post 1 <= data->tracks <= DSK_MAX_TOTAL_TRACKS; při dvou stranách sudé.
 * @post preset_idx a format_filesystem beze změny.
 */
extern void panel_create_set_tracks ( st_PANEL_CREATE_DATA *data, int tracks );


/**
 * @brief Otevře modál Custom Sector Map pro pravidlo @p idx.
 *
 * Zkopíruje mapu sektorů pravidla do data->map_edit (rozpracovaná kopie,
 * kterou modál edituje) a nastaví map_rule_idx a map_open. Preset se
 * nemění (Cancel nic nezmění).
 *
 * @param data Datový model; NULL = nic.
 * @param idx  Index pravidla 0 až count_rules - 1.
 * @return true = modál se má otevřít; false = neplatný index nebo NULL.
 */
extern bool panel_create_open_map ( st_PANEL_CREATE_DATA *data, int idx );


/**
 * @brief Potvrdí modál Custom Sector Map: zapíše mapu do pravidla, pořadí Custom, preset Custom.
 *
 * Zkopíruje prvních `sectors` položek data->map_edit do mapy pravidla
 * map_rule_idx a nastaví jeho pořadí na Custom (0): vytvoření disku
 * použije vlastní mapu jen u pořadí Custom (dsk_tools_create_image()),
 * u Normal/LEC by upravená mapa propadla. Pak panel_create_mark_custom()
 * a map_open = false.
 *
 * @param data Datový model; NULL nebo neplatný map_rule_idx = nic.
 * @post rules[map_rule_idx].order_idx == 0, preset Custom, map_open == false.
 */
extern void panel_create_apply_map ( st_PANEL_CREATE_DATA *data );


/**
 * @brief Celková velikost dat disku v bajtech podle pravidel, stran a stop.
 *
 * Každá absolutní stopa 0 až tracks - 1 má geometrii posledního pravidla
 * s from_track <= stopa (pravidla jsou seřazená vzestupně).
 *
 * @param data Datový model; NULL = 0.
 * @return Součet sectors x velikost sektoru přes všechny stopy.
 */
extern uint64_t panel_create_total_bytes ( const st_PANEL_CREATE_DATA *data );


/**
 * @brief Nastaví druh nového média (Floppy disk / Quick Disk).
 *
 * Ostatní volby (preset a pravidla diskety, formát a Blank Quick Disku)
 * zůstávají, takže přepnutí tam a zpět nic neztratí.
 *
 * @param data   Datový model; NULL = nic.
 * @param medium Hodnota en_PANEL_CREATE_MEDIUM (jiná = nic).
 * @post data->medium == medium.
 */
extern void panel_create_set_medium ( st_PANEL_CREATE_DATA *data, int medium );


/**
 * @brief Přípona výstupního souboru podle média a formátu.
 *
 * @param data Datový model; NULL = ".dsk".
 * @return ".dsk" pro disketu, ".qdf" nebo ".mzq" pro Quick Disk (statický řetězec).
 */
extern const char *panel_create_extension ( const st_PANEL_CREATE_DATA *data );


/**
 * @brief Délka souboru nového Quick Disku (jen informace, rozhodnutí R-I).
 *
 * QDF QD_QDF_FILE_SIZE (81 936 B) naformátovaný i Blank, MZQ
 * QD_MZQ_FORMATTED_SIZE (61 454 B) naformátovaný i Blank (mzdsk_qd_create()).
 *
 * @param data Datový model; NULL = 0.
 * @return Délka v bajtech; 0 pro neznámý formát.
 */
extern uint32_t panel_create_qd_file_size ( const st_PANEL_CREATE_DATA *data );


/**
 * @brief Poznámka k nenaformátovanému Quick Disku (msgid).
 *
 * @param data Datový model.
 * @return "Format this disk before adding files." pro Quick Disk s Blank, jinak NULL.
 */
extern const char *panel_create_qd_blank_note ( const st_PANEL_CREATE_DATA *data );


/**
 * @brief Provede vytvoření obrazu (DSK nebo Quick Disk) podle aktuálního stavu.
 *
 * Disketa: podle hodnoty format_filesystem a preset_idx rozhodne, zda vytvoří
 * pouze prázdný obraz (dsk_tools_create_image) nebo zformátovaný disk
 * (mzdsk_tools_format_basic/cpm_sd/cpm_hd, fsmrs_format_fs).
 *
 * Quick Disk: obraz vznikne v paměti (mzdsk_qd_create() s qd_format
 * a qd_blank) a zapíše ho mzdsk_qd_save_image() s obnovovací kopií
 * (GENERIC_DRIVER_SAVE_CREATE_MISSING); dokument v paměti se pak uvolní.
 * Okno, ze kterého se Create volá, funkce nemění: nový soubor otevře rám
 * až podle data->created, takže při jakémkoli selhání zůstane v okně
 * původní dokument.
 *
 * Soubor otevřený v jiném okně (MZDISK_TARGET_OPEN_ELSEWHERE) a soubor okna
 * s neuloženými změnami (MZDISK_TARGET_UNSAVED), tedy každý @p target jiný než
 * MZDISK_TARGET_OK, se odmítne dřív než dotazem na přepis i po jeho potvrzení
 * (bugy 2026-12-16-007 a 2026-12-17-001).
 * Volající proto cíl ověřuje před každým voláním znovu, pro cestu z
 * panel_create_target_path().
 *
 * Sestaví plnou cestu (panel_create_target_path()) a výsledek uloží
 * do data->created_filepath. Při úspěchu nastaví data->created = true.
 * Při chybě naplní data->error_msg.
 *
 * @param data Ukazatel na datový model. Nesmí být NULL.
 * @param target Výsledek mzdisk_session_check_new_disk() pro cestu nového souboru.
 * @return EXIT_SUCCESS při úspěchu, EXIT_FAILURE při chybě.
 *
 * @pre data->filename a data->directory jsou platné řetězce.
 * @post Při úspěchu data->created == true a data->created_filepath je naplněn.
 * @post Odmítnutý cíl: nic se nezapíše, created i confirm_overwrite jsou false a error_msg je
 *       mzdisk_dlg_target_reason().
 * @post Při chybě data->error_msg obsahuje popis chyby přeložený `_()` při
 *       vzniku; část z knihovny (mzdsk_get_error(), detail selhání uložení)
 *       zůstává anglicky.
 * @post Selže-li uložení Quick Disku, error_msg nese "Cannot save Quick Disk file: ",
 *       důvod, fázi uložení a případnou cestu k obnovovací kopii (mzdisk_dlg_save_failure_text()).
 * @post Obraz diskety vzniká v paměti a soubor se otevře až při uložení (mzdsk_disc_save()). Selže-li uložení,
 *       je existující soubor beze změny, nebo (chyba až při jeho přepisu) neúplný a vedle něj zůstane úplná
 *       obnovovací kopie (`<jméno>.rescue-*.dsk`). error_msg nese "Cannot save DSK file: ", důvod, detail a cestu
 *       ke kopii stejně jako chyba Save (mzdisk_dlg_save_failure_text()). Soubor ani kopii funkce nemaže.
 */
extern int panel_create_execute ( st_PANEL_CREATE_DATA *data, en_MZDISK_TARGET target );


/**
 * @brief Plná cesta nového souboru: directory/filename + panel_create_extension().
 * @param data Datový model; nesmí být NULL.
 * @param buf  Výstup; nesmí být NULL.
 * @param size Velikost @p buf (> 0); delší cesta se ořízne.
 */
extern void panel_create_target_path ( const st_PANEL_CREATE_DATA *data, char *buf, size_t size );


/**
 * @brief Kontrola cesty nového souboru proti otevřeným oknům (dodává ji rám).
 * @param path Cesta nového souboru (UTF-8).
 * @return MZDISK_TARGET_OK; jakákoli jiná hodnota = Create cíl odmítne s důvodem mzdisk_dlg_target_reason().
 */
typedef en_MZDISK_TARGET ( *panel_create_check_target_cb ) ( const char *path );


/**
 * @brief Vynuluje stav ustálení okna (okno se znovu skryje, dokud se neustálí).
 *
 * @param s Stav ustálení; NULL = nic.
 * @post s->settled == false, s->frames == 0, s->visible_frames == 0.
 */
extern void panel_create_settle_reset ( st_PANEL_CREATE_SETTLE *s );


/**
 * @brief Zapíše měření jednoho snímku okna Create a rozhodne, zda je okno ustálené.
 *
 * Volá se jednou za snímek po vykreslení okna. Byl-li stav už ustálený
 * (snímek se kreslil viditelně), jen zvýší visible_frames. Jinak zvýší
 * frames a okno prohlásí za ustálené, když se všechny tři hodnoty liší
 * od minulého měření méně než o 0,5 px (shoda dvou po sobě jdoucích
 * snímků; první měření se nikdy neshoduje), nebo když frames dosáhne
 * PANEL_CREATE_SETTLE_MAX_FRAMES (pojistka proti kmitání). Ustálený stav
 * platí až do panel_create_settle_reset().
 *
 * @param s      Stav ustálení; NULL = vrací true.
 * @param win_h  Výška okna v tomto snímku v px.
 * @param body_h Výška těla formuláře (vnořeného okna) v tomto snímku v px.
 * @param need_h Potřebná výška okna (pro umístění) v tomto snímku v px.
 * @return true = příští snímek se kreslí viditelně (okno ustálené).
 * @post Při návratu true platí s->settled == true.
 */
extern bool panel_create_settle_update ( st_PANEL_CREATE_SETTLE *s, float win_h, float body_h, float need_h );


/**
 * @brief Horní hrana okna Create vůči horní hraně okna volajícího.
 *
 * Výchozí hrana je @p top_frac výšky okna volajícího (12 %). Když by se
 * okno o potřebné výšce @p need_h pod ni nevešlo nad stavový řádek
 * (dolní mez @p bottom), posune se hrana výš na bottom - need_h, nejvýš
 * však na @p min_top (spodek lišty okna). Potřebná výška je výška okna se
 * zkrácenou tabulkou o PANEL_CREATE_RULES_VISIBLE_ROWS řádcích, takže
 * hrana nezávisí na počtu pravidel presetu, se kterým se okno otevřelo.
 * Výsledek je zaokrouhlený dolů na celé px (potřebná výška nahoru).
 *
 * @param host_h   Výška okna volajícího v px.
 * @param top_frac Podíl výšky pro výchozí horní hranu (PANEL_CREATE_TOP_FRAC).
 * @param min_top  Nejvyšší dovolená horní hrana v px od horní hrany okna volajícího.
 * @param bottom   Dolní mez okna Create v px od horní hrany okna volajícího (horní hrana stavového řádku).
 * @param need_h   Potřebná výška okna v px; <= 0 = neznámá (výchozí hrana).
 * @return Horní hrana v px od horní hrany okna volajícího; nikdy menší než min_top
 *         ani větší než výchozí hrana (pokud výchozí hrana není nad min_top).
 */
extern float panel_create_window_top ( float host_h, float top_frac, float min_top, float bottom, float need_h );


/**
 * @brief Strop výšky těla formuláře Create (vnořené okno s posuvníkem) v px.
 *
 * Tělo smí být vysoké nejvýš strop okna bez záhlaví (titulek a horní
 * okraj), části pod tělem (mezera, patička) a dolního okraje okna.
 * Všechny míry se berou ze skutečného rozvržení minulého snímku,
 * výsledek je zaokrouhlený dolů na celé px, aby se tělo s přesně
 * odpovídajícím obsahem vešlo bez posuvníku.
 *
 * @param max_h  Strop výšky okna v px.
 * @param head_h Vzdálenost horní hrany těla od horní hrany okna v px.
 * @param tail_h Výška obsahu pod tělem (mezera za tělem a patička) v px.
 * @param pad_y  Dolní vnitřní okraj okna v px.
 * @param min_h  Nejmenší strop těla v px.
 * @return Strop těla, nejméně @p min_h.
 */
extern float panel_create_body_max_h ( float max_h, float head_h, float tail_h, float pad_y, float min_h );


/**
 * @brief Rozhodne, zda má tabulka pravidel vlastní strop a posuvník.
 *
 * Strop (tabulka zkrácená na PANEL_CREATE_RULES_VISIBLE_ROWS řádků
 * s vlastním posuvníkem) dostane tabulka jen při více pravidlech, než se
 * jich vejde, a jen když se tělo se zkrácenou tabulkou vejde pod strop
 * těla. Jinak tabulka strop nemá a posouvá se celé tělo: nikdy nejsou
 * vidět dva vnořené posuvníky.
 *
 * @param count_rules Počet pravidel.
 * @param rest_h      Výška obsahu těla bez tabulky pravidel v px (z minulého snímku).
 * @param capped_h    Výška zkrácené tabulky v px (záhlaví + PANEL_CREATE_RULES_VISIBLE_ROWS řádků).
 * @param body_max_h  Strop výšky těla v px (panel_create_body_max_h()).
 * @return true = tabulka se stropem a vlastním posuvníkem; false = tabulka v plné výšce.
 */
extern bool panel_create_rules_capped ( int count_rules, float rest_h, float capped_h, float body_max_h );


/**
 * @brief Vykreslí Create New Disk okno (ImGui rendering).
 *
 * Implementováno v panel_create_imgui.cpp. Formulářové okno uikit
 * (`create_new_disk`, šířka UI_FORM_WINDOW_MAX_W, automatická výška
 * nejvýš po horní hranu stavového řádku okna volajícího; při nedostatku
 * místa se posouvá tělo formuláře a patička Close / Create zůstává vidět;
 * tabulka pravidel nad PANEL_CREATE_RULES_VISIBLE_ROWS řádků s vlastním
 * posuvníkem, jen když se tělo se zkrácenou tabulkou vejde -
 * panel_create_rules_capped()) s modály Custom Sector Map (#42)
 * a "File already exists" (#43).
 *
 * Ustálení (W1 posudku D2): po otevření je okno skryté, dokud
 * panel_create_settle_update() nenahlásí ustálené rozměry; první viditelný
 * snímek má konečnou výšku a polohu. Skrývá se nastavením interního
 * příznaku `ImGuiWindow::Hidden = true` hned po `Begin()`: prvky se dál
 * rozvrhují (`SkipItems` zůstává false) a `ImGui::Render()` kreslí jen
 * kořenová okna `Active && !Hidden`, vnořená okna jen přes kořen.
 * `HiddenFramesCannotSkipItems` před `Begin()` se nepoužívá, protože
 * neskryje první snímek okna, které ještě neexistuje. Jde o interní stav
 * ImGui (`imgui_internal.h`): při upgradu ImGui znovu ověřit, že Render()
 * skryté kořeny vynechává a FindHoveredWindow() je přeskakuje.
 * Modály se kreslí až nad viditelným oknem, takže se centrují nad jeho
 * konečnou polohu.
 *
 * Umístění: okno se postaví nad kořenové okno volajícího (hlavní okno, nebo
 * okno session g_create_target_id, z jehož render_session_frame() se volá)
 * horní hranou podle panel_create_window_top() (12 % jeho výšky, výš až
 * pod lištu, když se okno s tabulkou o PANEL_CREATE_RULES_VISIBLE_ROWS
 * řádcích nad stavový řádek nevejde). Poloha se vnucuje do prvního
 * viditelného snímku, pak ji smí uživatel měnit.
 *
 * Při !data->is_open ji volá ##MainWindow každý snímek (ne render_session_frame()
 * cílové session): jen tak se zaznamená zavření a příští otevření okno znovu
 * skryje a umístí. Při otevřeném okně ji volá render_session_frame() cílové
 * session, a to jen ve snímcích, kdy hostitelské okno session vrátí z
 * `ImGui::Begin()` true; ve snímcích, kdy je detached okno session skryté
 * nebo oříznuté (Begin() vrací false), se nevolá, okno Create se v nich
 * nekreslí a ustálení (data->settle) stojí. Přechod is_open se tím
 * neztratí: zavřít ho jde jen z jeho viditelného okna (Close, Esc, Create)
 * a zavřené okno zaznamená ##MainWindow. Statický stav
 * v panel_create_imgui.cpp (jedno okno Create na proces):
 * - s_was_open - is_open v předchozím snímku; přechod false -> true
 *   vynuluje data->settle a míry níže, přechod true -> false zavře modály
 *   (map_open, confirm_overwrite).
 * - s_tail_h, s_rest_h, s_need_h - míry minulého snímku (obsah pod tělem,
 *   tělo bez tabulky, potřebná výška okna) pro strop těla, strop tabulky
 *   a horní hranu.
 *
 * @param data Datový model Create okna; NULL = jen zaznamená zavřené okno.
 * @param cfg Konfigurace aplikace (pro IGFD cesty a last_create_dir).
 * @param check Kontrola cíle; volá se těsně před každým panel_create_execute(),
 *              tedy i po potvrzení přepisu. NULL = bez kontroly.
 * @pre Volá se z render smyčky uvnitř ImGui snímku, v kontextu okna
 *      volajícího s rámem render_session_frame() (lišta nahoře, stavový
 *      řádek ui_statusline_height() dole).
 * @note Vedlejší efekty: Create zapíše soubor DSK (panel_create_execute())
 *       a nastaví data->created; Close / Esc nastaví data->is_open = false;
 *       render mění data->settle.
 */
extern void panel_create_render ( st_PANEL_CREATE_DATA *data, st_MZDISK_CONFIG *cfg,
                                  panel_create_check_target_cb check );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_CREATE_H */
