/**
 * @file config.h
 * @brief Konfigurace aplikace mzdisk - ukládání/načítání z mzdisk.ini.
 *
 * Spravuje persistentní nastavení aplikace v INI souboru v adresáři
 * nastavení (mzdisk_config_set_dir(); výchozí je pracovní adresář).
 * Ukládá poslední použité adresáře, viditelnost tabů, seznam
 * posledních otevřených souborů, paměť souborového dialogu (poslední
 * adresáře, záložky, rozbalení skupin Places) a nastavení jazyka, fontu
 * a tématu.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_CONFIG_H
#define MZDISK_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>


/** @brief Maximální délka cesty v konfiguraci. */
#define MZDISK_CONFIG_PATH_MAX 1024

/** @brief Název konfiguračního souboru. */
#define MZDISK_CONFIG_FILENAME "mzdisk.ini"

/** @brief Název souboru rozvržení oken ImGui v adresáři nastavení. */
#define MZDISK_IMGUI_INI_FILENAME "mzdisk-imgui.ini"


/**
 * @brief Režim konverze Sharp MZ ASCII jmen pro zobrazení v GUI.
 *
 * Určuje, jakou konverzní funkci použít pro zobrazení bootstrap jména
 * a FSMZ souborových jmen. UTF-8 režimy zobrazují speciální znaky
 * pomocí Unicode ekvivalentů, ASCII režimy je mapují na nejbližší
 * ASCII znak.
 */
typedef enum en_MZDSK_NAME_CHARSET {
    MZDSK_NAME_CHARSET_EU_UTF8 = 0,    /**< SharpMZ-EU -> UTF-8 (výchozí pro GUI). */
    MZDSK_NAME_CHARSET_JP_UTF8,        /**< SharpMZ-JP -> UTF-8. */
    MZDSK_NAME_CHARSET_EU_ASCII,       /**< SharpMZ-EU -> ASCII. */
    MZDSK_NAME_CHARSET_JP_ASCII,       /**< SharpMZ-JP -> ASCII. */
    MZDSK_NAME_CHARSET_EU_CG1,        /**< SharpMZ-EU -> MZ-CG1 (pixel-art glyfy, EU sada 1). */
    MZDSK_NAME_CHARSET_EU_CG2,        /**< SharpMZ-EU -> MZ-CG2 (pixel-art glyfy, EU sada 2). */
    MZDSK_NAME_CHARSET_JP_CG1,        /**< SharpMZ-JP -> MZ-CG1 (pixel-art glyfy, JP sada 1). */
    MZDSK_NAME_CHARSET_JP_CG2,        /**< SharpMZ-JP -> MZ-CG2 (pixel-art glyfy, JP sada 2). */
    MZDSK_NAME_CHARSET_COUNT           /**< Počet režimů (sentinel). */
} en_MZDSK_NAME_CHARSET;


/**
 * @brief Identifikátory panelů okna (položek levé navigace).
 *
 * Hodnota je st_MZDISK_SESSION::active_tab a indexuje pole tab_visible
 * v konfiguraci. Pořadí navigace a zkratek Ctrl+1 až Ctrl+7 určuje
 * mzdisk_frame_nav_items() (app_frame.h): MZDISK_TAB_GEOMETRY_EDIT tam
 * položku nemá (od D4 součást Geometry), hodnota zůstává kvůli klíči
 * tab_geometry_edit v mzdisk.ini a mzdisk_frame_resolve_tab() ji převede
 * na MZDISK_TAB_GEOMETRY.
 * FS Directory a FS Maintenance jsou sdílené pro všechny typy FS
 * (FSMZ/CP/M/MRS) a jsou dostupné jen u disku s FS panely
 * (mzdisk_session_has_fs_panels()).
 */
typedef enum en_MZDISK_TAB {
    MZDISK_TAB_INFO = 0,            /**< Informační panel. */
    MZDISK_TAB_GEOMETRY,             /**< Geometrie: tabulka stop a úpravy vybrané stopy (od D4 i bývalá Geometry Edit). */
    MZDISK_TAB_GEOMETRY_EDIT,        /**< Bývalá Geometry Edit: bez položky navigace, alias MZDISK_TAB_GEOMETRY (jen kvůli mzdisk.ini). */
    MZDISK_TAB_BOOT_SECTOR,          /**< Boot sector viewer. */
    MZDISK_TAB_BLOCK_MAP,            /**< Bloková/sektorová mapa. */
    MZDISK_TAB_HEXDUMP,              /**< Hexdump viewer/editor. */
    MZDISK_TAB_FS_DIR,               /**< FS directory (FSMZ/CP/M/MRS). */
    MZDISK_TAB_FS_MAINT,             /**< FS maintenance (FSMZ/CP/M/MRS). */
    MZDISK_TAB_COUNT                 /**< Počet tabů (sentinel). */
} en_MZDISK_TAB;


/**
 * @brief Režim řešení duplicitních jmen při exportu souborů v GUI.
 *
 * Globální preference pro všechny exportní operace (Get, Export All)
 * ve všech FS panelech (FSMZ, CP/M, MRS).
 */
typedef enum en_MZDSK_EXPORT_DUP_MODE {
    MZDSK_EXPORT_DUP_RENAME    = 0,    /**< Automaticky přejmenovat s ~N suffixem (výchozí). */
    MZDSK_EXPORT_DUP_OVERWRITE = 1,    /**< Přepsat existující soubor bez dotazu. */
    MZDSK_EXPORT_DUP_SKIP      = 2,    /**< Přeskočit existující soubor. */
    MZDSK_EXPORT_DUP_ASK       = 3,    /**< Zobrazit dialog s dotazem pro každý konflikt. */
    MZDSK_EXPORT_DUP_COUNT              /**< Počet režimů (sentinel). */
} en_MZDSK_EXPORT_DUP_MODE;


/** @brief Maximální počet položek v seznamu posledních otevřených souborů. */
#define MZDISK_CONFIG_RECENT_MAX 10

/** @brief Maximální počet položek v seznamu posledních adresářů souborového dialogu (skupina Recent). */
#define MZDISK_CONFIG_RECENT_DIRS_MAX 10

/** @brief Maximální počet uživatelských záložek souborového dialogu. */
#define MZDISK_CONFIG_BOOKMARKS_MAX 32

/** @brief Velikost bufferu jména záložky včetně koncové nuly (jméno má nejvýše 127 bajtů). */
#define MZDISK_CONFIG_BOOKMARK_NAME_MAX 128

/**
 * @brief Uživatelská záložka adresáře souborového dialogu.
 *
 * Invarianty (zaručuje mzdisk_dirs_bookmark_set()): name je neprázdné,
 * bez znaku TAB, zakončené nulou, oříznuté na hranici znaku UTF-8;
 * path je neprázdná a zakončená nulou. Struktura vlastní svá data (kopie).
 */
typedef struct st_MZDISK_BOOKMARK {
    char name[MZDISK_CONFIG_BOOKMARK_NAME_MAX];   /**< Zobrazované jméno záložky (UTF-8). */
    char path[MZDISK_CONFIG_PATH_MAX];            /**< Cesta adresáře (UTF-8), beze změny normalizace. */
} st_MZDISK_BOOKMARK;

/** @brief Maximální délka řetězce jazyka v konfiguraci. */
#define MZDISK_CONFIG_LANG_MAX 16

/**
 * @brief Minimální měřítko UI v procentech.
 *
 * Hodnoty MZDISK_CONFIG_UI_SCALE_MIN/MAX/DEFAULT musí odpovídat
 * UI_SCALE_USER_MIN/MAX/DEFAULT z libs/uikit/ui_scale.h (config.c nesmí
 * includovat C++ hlavičku uikit). Shodu hlídá static_assert
 * v app_imgui.cpp (spolu s MZDISK_SHOT_DPI_SCALE_MIN/MAX ze shot_mode.h).
 */
#define MZDISK_CONFIG_UI_SCALE_MIN 75

/** @brief Maximální měřítko UI v procentech (viz MZDISK_CONFIG_UI_SCALE_MIN). */
#define MZDISK_CONFIG_UI_SCALE_MAX 150

/** @brief Výchozí měřítko UI v procentech (viz MZDISK_CONFIG_UI_SCALE_MIN). */
#define MZDISK_CONFIG_UI_SCALE_DEFAULT 100


/**
 * @brief Konfigurace aplikace.
 *
 * Obsahuje všechna persistentní nastavení. Naplní se voláním
 * mzdisk_config_load(), uloží voláním mzdisk_config_save().
 */
typedef struct st_MZDISK_CONFIG {
    char last_open_dir[MZDISK_CONFIG_PATH_MAX];     /**< Poslední adresář pro Open Disk. */
    char last_get_dir[MZDISK_CONFIG_PATH_MAX];      /**< Poslední adresář pro Get (export MZF). */
    char last_put_dir[MZDISK_CONFIG_PATH_MAX];      /**< Poslední adresář pro Put (import MZF). */
    char last_create_dir[MZDISK_CONFIG_PATH_MAX];   /**< Poslední adresář pro Create New Disk. */
    bool tab_visible[MZDISK_TAB_COUNT];              /**< Viditelnost tabů; od D1 se v GUI nepoužívá, zachováno kvůli kompatibilitě mzdisk.ini (klíče se dál čtou a zapisují). */

    /* poslední otevřené soubory (MRU) */
    char recent_files[MZDISK_CONFIG_RECENT_MAX][MZDISK_CONFIG_PATH_MAX]; /**< MRU seznam cest. */
    int recent_count;                                /**< Počet platných položek v recent_files. */

    /* paměť souborového dialogu (od kroku 2b) */
    char recent_dirs[MZDISK_CONFIG_RECENT_DIRS_MAX][MZDISK_CONFIG_PATH_MAX]; /**< Poslední adresáře dialogu (normalizované, nejnovější první); klíče recent_dir_1..10. */
    int recent_dir_count;                            /**< Počet platných položek v recent_dirs (0..MZDISK_CONFIG_RECENT_DIRS_MAX). */
    st_MZDISK_BOOKMARK bookmarks[MZDISK_CONFIG_BOOKMARKS_MAX];               /**< Uživatelské záložky dialogu v pořadí zobrazení; klíče bookmark_1..32 (jméno TAB cesta). */
    int bookmark_count;                              /**< Počet platných záložek (0..MZDISK_CONFIG_BOOKMARKS_MAX). */
    bool places_bookmarks_open;                      /**< Skupina Bookmarks v Places je rozbalená (výchozí false). */
    bool places_recent_open;                         /**< Skupina Recent v Places je rozbalená (výchozí false). */
    bool places_devices_open;                        /**< Skupina Devices v Places je rozbalená (výchozí true). */

    /* nastavení (Settings okno) */
    char language[MZDISK_CONFIG_LANG_MAX];           /**< Jazyk: "auto", "en", "cs". */
    int ui_scale_percent;                            /**< Měřítko UI v % (MZDISK_CONFIG_UI_SCALE_MIN..MAX, výchozí MZDISK_CONFIG_UI_SCALE_DEFAULT). Při načtení se ořezává. */

    /* kódování Sharp MZ ASCII jmen */
    int boot_name_charset;                           /**< Režim konverze bootstrap jména (en_MZDSK_NAME_CHARSET). */
    int fsmz_name_charset;                           /**< Režim konverze FSMZ souborových jmen (en_MZDSK_NAME_CHARSET). */

    /* export */
    int export_dup_mode;                             /**< Režim řešení duplicit při exportu (en_MZDSK_EXPORT_DUP_MODE). */

    /* drag&drop */
    int dnd_dup_mode;                                /**< Režim řešení duplicit při DnD mezi sessions (en_MZDSK_EXPORT_DUP_MODE). */

    /* layout */
    float create_splitter_w;                         /**< Šířka levého panelu dřívějšího Create okna se splitterem ("staré" px z doby písma 28 px); od D2 (okno je jeden formulář bez děliče) se v GUI nepoužívá, zachováno kvůli kompatibilitě mzdisk.ini (klíč se dál čte a zapisuje). */
    float filebrowser_splitter_w;                    /**< Šířka Places panelu ve FileBrowseru (pozice splitteru v "starých" px z doby písma 28 px; přepočet LegacyPxToPx/PxToLegacyPx v ui_helpers.h). */
    bool dir_detail_visible;                         /**< Sloupec detailu vpravo od tabulky adresářů (od D3); klíč dir_detail_visible, výchozí true. V úzkém okně ho panel skryje sám, tato volba se tím nemění. */

    /* multi-window */
    bool open_in_new_window;                         /**< Pokud true, File > Open Disk / Recent otevře do nového detached okna místo nahrazení disku. */
} st_MZDISK_CONFIG;


/**
 * @brief Nastaví adresář nastavení, ve kterém leží mzdisk.ini.
 *
 * Ovlivní mzdisk_config_load(), mzdisk_config_save() i
 * mzdisk_config_file_path(). Adresář se nezakládá. Stav je globální pro
 * proces; výchozí je pracovní adresář (prázdný řetězec).
 *
 * @param dir Adresář v UTF-8; NULL nebo "" = pracovní adresář (cesta
 *            souboru je pak přesně MZDISK_CONFIG_FILENAME).
 * @return true při úspěchu; false (adresář se nezmění), pokud by cesta
 *         "<dir>/mzdisk.ini.tmp.<pid>" přetekla MZDISK_CONFIG_PATH_MAX.
 * @pre UI vlákno (bez synchronizace).
 */
extern bool mzdisk_config_set_dir ( const char *dir );


/**
 * @brief Vrátí plnou cestu k mzdisk.ini v aktuálním adresáři nastavení.
 *
 * @return Řetězec v UTF-8 ve statickém bufferu modulu (platí do dalšího
 *         mzdisk_config_set_dir()); při pracovním adresáři přesně "mzdisk.ini".
 */
extern const char *mzdisk_config_file_path ( void );


/**
 * @brief Inicializuje konfiguraci na výchozí hodnoty.
 *
 * Všechny cesty se nastaví na ".". Paměť souborového dialogu je prázdná,
 * skupiny Places Bookmarks a Recent sbalené, Devices rozbalená.
 *
 * @param cfg Ukazatel na konfiguraci.
 */
extern void mzdisk_config_init ( st_MZDISK_CONFIG *cfg );


/**
 * @brief Načte konfiguraci z mzdisk.ini v adresáři nastavení.
 *
 * Pokud soubor neexistuje nebo je nečitelný, ponechá výchozí hodnoty.
 * Chybějící klíče nechají výchozí hodnotu. Recent a záložky dialogu
 * (recent_dir_N, bookmark_N) se načtou přes validaci mzdisk_dirs_normalize()
 * a mzdisk_dirs_bookmark_set(); neplatné položky se přeskočí. Řádek delší
 * než interní buffer (MZDISK_CONFIG_PATH_MAX + MZDISK_CONFIG_BOOKMARK_NAME_MAX
 * + 64 bajtů) se zahodí celý a jeho zbytek se nevyhodnotí jako další klíč.
 *
 * @param cfg Ukazatel na konfiguraci (musí být předem inicializovaná).
 * @return true při úspěšném načtení, false pokud soubor neexistuje.
 */
extern bool mzdisk_config_load ( st_MZDISK_CONFIG *cfg );


/**
 * @brief Uloží konfiguraci do mzdisk.ini v adresáři nastavení.
 *
 * Je-li zápis potlačen přes mzdisk_config_set_save_suppressed(), nedělá
 * nic (soubor se nevytvoří ani nezmění) a vrací true.
 *
 * Je-li zaregistrovaný filtr (mzdisk_config_set_save_filter()), zapíše
 * kopii, kterou připravil; @p cfg se nemění. Po úspěšném zápisu posune
 * baseline zaregistrovaného watch (mzdisk_config_set_save_watch()).
 *
 * @param cfg Ukazatel na konfiguraci.
 * @return true při úspěšném uložení (nebo potlačeném zápisu), false při chybě zápisu nebo NULL cfg.
 */
extern bool mzdisk_config_save ( const st_MZDISK_CONFIG *cfg );


/**
 * @brief Zapne/vypne potlačení zápisu konfigurace.
 *
 * Používá režim deterministických snímků, aby žádný kód (včetně panelů,
 * které volají mzdisk_config_save() přímo) nezměnil mzdisk.ini.
 * Stav je globální pro proces (modul-level), výchozí hodnota je false.
 *
 * @param suppressed true = mzdisk_config_save() nic nezapisuje.
 */
extern void mzdisk_config_set_save_suppressed ( bool suppressed );


/**
 * @brief Filtr zápisu konfigurace: připraví kopii, která se místo cfg zapíše do INI.
 *
 * @param cfg  Konfigurace předaná mzdisk_config_save() (jen čte).
 * @param out  Výstup (jiný objekt než cfg); filtr ho MUSÍ celý naplnit.
 * @param user Ukazatel zaregistrovaný spolu s filtrem.
 */
typedef void ( *mzdisk_config_save_filter_cb_t ) ( const st_MZDISK_CONFIG *cfg, st_MZDISK_CONFIG *out, void *user );


/**
 * @brief Zaregistruje filtr zápisu konfigurace (pro všechna volání mzdisk_config_save()).
 *
 * mzdisk_config_save() pak zapíše kopii připravenou filtrem; předaná
 * konfigurace se nemění. GUI tím drží neuložený náhled okna Settings
 * mimo mzdisk.ini i u panelů, které zapisují config přímo. Stav je
 * globální pro proces, výchozí bez filtru.
 *
 * @param fn   Filtr; NULL = bez filtru (zapisuje se cfg).
 * @param user Ukazatel předávaný filtru; jeho životnost hlídá volající (do odregistrování).
 * @pre UI vlákno (bez synchronizace).
 */
extern void mzdisk_config_set_save_filter ( mzdisk_config_save_filter_cb_t fn, void *user );


/**
 * @brief Přidá cestu na začátek seznamu posledních otevřených souborů.
 *
 * Pokud soubor v seznamu už je, přesune se na první pozici a platí nový zápis
 * cesty; vyřadí se všechny zápisy, které se liší jen oddělovači (na Windows
 * i velikostí písmen ASCII, mzdisk_fs_paths_same()).
 * Pokud je seznam plný, odstraní nejstarší položku. Delší cesta se ořízne.
 *
 * @param cfg Ukazatel na konfiguraci.
 * @param filepath Absolutní cesta k souboru obrazu; smí ukazovat i do cfg->recent_files.
 *
 * @pre cfg != NULL, filepath != NULL a neprázdný (jinak se nic nestane).
 * @post filepath je na indexu 0, recent_count <= MZDISK_CONFIG_RECENT_MAX.
 */
extern void mzdisk_config_add_recent ( st_MZDISK_CONFIG *cfg, const char *filepath );


/**
 * @brief Vymaže seznam posledních otevřených souborů.
 *
 * @param cfg Ukazatel na konfiguraci.
 *
 * @pre cfg != NULL.
 * @post recent_count == 0.
 */
extern void mzdisk_config_clear_recent ( st_MZDISK_CONFIG *cfg );


/**
 * @brief Stav sledování externí změny konfiguračního souboru.
 *
 * Drží podpis (mtime + size) posledního známého stavu `mzdisk.ini` a
 * timestamp posledního pollu pro throttling. Používá se pro detekci
 * změn configu z jiné běžící instance GUI mzdisk: watch si po každém
 * vlastním uložení zapamatuje novou signaturu, a v hlavní render
 * smyčce se periodicky ověřuje, zda se signatura na disku neliší.
 *
 * Invariant: pokud je `last_size == -1`, ostatní `last_*` fieldy
 * jsou nedefinované a poll je vyhodnotí jako "soubor neexistuje".
 */
typedef struct st_MZDISK_CONFIG_WATCH {
    long long last_mtime_sec;     /**< st_mtime v sekundách (0 = neznámý). */
    long long last_mtime_nsec;    /**< Nanosekundy mtime: st_mtim.tv_nsec (Linux), st_mtimespec.tv_nsec (macOS), jinak 0. */
    long long last_size;          /**< Velikost souboru v bajtech (-1 = neznámý/neexistuje). */
    unsigned  last_check_ms;      /**< SDL_GetTicks() hodnota posledního pollu. */
    unsigned  poll_interval_ms;   /**< Throttling interval mezi reálnými stat() voláními (výchozí 500). */
    char      path[MZDISK_CONFIG_PATH_MAX]; /**< Cesta k INI souboru. */
} st_MZDISK_CONFIG_WATCH;


/**
 * @brief Inicializuje watch nad zadaným INI souborem.
 *
 * Zkopíruje cestu, nastaví `poll_interval_ms = 500` a ostatní pole
 * označí jako neznámé (`last_size = -1`). Po inicializaci je obvyklé
 * ihned zavolat `mzdisk_config_watch_mark_saved()`, který zachytí
 * aktuální signaturu souboru jako baseline.
 *
 * @param w        Ukazatel na watch strukturu. Nesmí být NULL.
 * @param ini_path Cesta k INI souboru (typicky MZDISK_CONFIG_FILENAME).
 *                 Nesmí být NULL. Při přetečení bufferu se oříže.
 *
 * @pre w != NULL, ini_path != NULL.
 * @post w->path obsahuje null-terminated cestu, w->last_size == -1.
 */
extern void mzdisk_config_watch_init ( st_MZDISK_CONFIG_WATCH *w, const char *ini_path );


/**
 * @brief Zachytí aktuální signaturu INI souboru jako baseline.
 *
 * Volat po každém úspěšném `mzdisk_config_save()`, aby vlastní zápis
 * nevyvolal v `mzdisk_config_watch_poll()` false-positive detekci
 * externí změny. Pokud soubor neexistuje, baseline se označí jako
 * "neznámý" (`last_size = -1`) a následující poll vrátí false.
 *
 * @param w Ukazatel na watch strukturu. NULL se tiše ignoruje.
 */
extern void mzdisk_config_watch_mark_saved ( st_MZDISK_CONFIG_WATCH *w );


/**
 * @brief Zaregistruje watch, jehož baseline mzdisk_config_save() posune po každém úspěšném zápisu.
 *
 * Vlastní zápis (i z panelů, které volají mzdisk_config_save() přímo)
 * se tak v mzdisk_config_watch_poll() nehlásí jako externí změna.
 * Potlačený zápis (mzdisk_config_set_save_suppressed()) baseline nemění.
 *
 * @param w Watch nad MZDISK_CONFIG_FILENAME; NULL = bez watch. Musí žít do odregistrování.
 * @pre UI vlákno (bez synchronizace).
 */
extern void mzdisk_config_set_save_watch ( st_MZDISK_CONFIG_WATCH *w );


/**
 * @brief Provede kontrolu externí změny INI souboru (throttlováno).
 *
 * Pokud od minulého skutečného `stat()` voláním uplynulo méně než
 * `w->poll_interval_ms`, vrátí ihned `false` bez syscallu. Jinak
 * provede `stat()` a porovná mtime+size s baseline. Při detekci
 * změny aktualizuje baseline na novou signaturu a vrátí `true` -
 * stejná změna se v dalším pollu už znovu nehlásí.
 *
 * Neexistující soubor vrátí `false` (baseline zůstane -1).
 *
 * @param w      Ukazatel na watch strukturu. NULL vrátí false.
 * @param now_ms Aktuální čas v ms (typicky z `SDL_GetTicks()`).
 *
 * @return true  Soubor byl externě změněn od posledního `mark_saved`
 *               (volající musí provést reload configu + apply).
 * @return false Buď throttle aktivní, nebo soubor beze změny,
 *               nebo neexistuje, nebo w == NULL.
 */
extern bool mzdisk_config_watch_poll ( st_MZDISK_CONFIG_WATCH *w, unsigned now_ms );


/**
 * @brief Vyřeší duplicitní jméno výstupního souboru při exportu.
 *
 * Pokud soubor na zadané cestě existuje, podle režimu dup_mode buď
 * přepíše cestu na unikátní variantu s ~N suffixem (RENAME),
 * ponechá cestu beze změny (OVERWRITE), nebo vrátí příznak přeskočení (SKIP).
 * Režim ASK je zpracováván volajícím před voláním této funkce.
 *
 * @param[in,out] path       Cesta k výstupnímu souboru. Při RENAME se přepíše
 *                           na unikátní cestu. Buffer musí mít alespoň path_size bajtů.
 * @param[in]     path_size  Velikost bufferu path.
 * @param[in]     dup_mode   Režim řešení duplicit (en_MZDSK_EXPORT_DUP_MODE).
 *                           Režim ASK nesmí být předán - volající ho musí zpracovat sám.
 *
 * RENAME počítá jméno přes mzdisk_config_export_rename_candidate()
 * (první volné NAME~N.EXT, N = 2..999).
 *
 * @return 0 = soubor se má zapsat (cesta v path je připravena).
 * @return 1 = soubor se má přeskočit (SKIP a soubor existuje).
 * @return -1 = chyba RENAME (cesta má MZDISK_CONFIG_PATH_MAX znaků
 *         nebo víc, kandidát se nevejde do path_size, nebo nebylo volné
 *         N do 999); path pak obsahuje prázdný řetězec. Dlouhá cesta se
 *         neořezává (kandidát by patřil jinému souboru).
 *
 * @pre path != NULL, path_size > 0, dup_mode != MZDSK_EXPORT_DUP_ASK.
 */
extern int mzdisk_config_resolve_export_dup ( char *path, int path_size, int dup_mode );


/**
 * @brief Spočítá první volné jméno s příponou ~N pro přejmenování.
 *
 * Z cesty `NAME.EXT` tvoří postupně `NAME~2.EXT`, `NAME~3.EXT`, ...
 * (bez přípony `NAME~2`, ...) a vrátí první, která na hostitelském FS
 * neexistuje; zkouší N od 2 do 999. Přípona je část za poslední
 * tečkou, jen pokud tečka leží za posledním oddělovačem adresáře
 * (`/` nebo `\`), takže tečka v názvu adresáře se nepočítá.
 * Stejné pravidlo používá RENAME větev mzdisk_config_resolve_export_dup().
 *
 * Funkce jen počítá jméno: nic nevytváří a zdrojový soubor ani řetězec
 * `path` nemění. Existenci `path` neověřuje (volající ji zná).
 * Mezi výpočtem a zápisem může soubor vzniknout jinak (TOCTOU), což
 * GUI nad vlastním adresářem nepovažuje za problém.
 *
 * @param[in]  path     Cesta k existujícímu souboru. Nesmí být NULL.
 * @param[out] out      Buffer pro kandidáta. Nesmí být NULL.
 * @param[in]  out_size Velikost bufferu `out` v bajtech.
 *
 * @return 0 = kandidát je v `out`.
 * @return -1 = kandidát se nevejde do `out` (pak `out` obsahuje prázdný
 *         řetězec, je-li `out_size > 0`), N přesáhlo 999, cesta je delší
 *         než `MZDISK_CONFIG_PATH_MAX - 1` nebo je argument neplatný
 *         (NULL, `out_size <= 0`).
 *
 * @pre `out` nepřekrývá `path`.
 */
extern int mzdisk_config_export_rename_candidate ( const char *path, char *out, int out_size );


/**
 * @brief Nastaví náhradní složku souborových dialogů (viz mzdisk_config_dialog_dir()).
 *
 * Volá ji aplikace jednou při startu s výsledkem mzdisk_paths_dialog_fallback().
 * Text se zkopíruje (nejvýš MZDISK_CONFIG_PATH_MAX - 1 bajtů) bez koncových
 * oddělovačů '/' a '\\' (kořen "/" a "C:\\" zůstane); NULL nebo "" náhradní
 * složku zruší.
 *
 * @param dir Složka v UTF-8, nebo NULL.
 * @pre Jen z vlákna GUI (statický stav modulu bez zámku).
 */
extern void mzdisk_config_set_dialog_fallback ( const char *dir );

/**
 * @brief Složka, ve které začne souborový dialog.
 *
 * Pořadí: @p remembered (zapamatovaná složka dialogu, např. `last_get_dir`),
 * jinak `cfg->last_open_dir`, jinak náhradní složka z
 * mzdisk_config_set_dialog_fallback(). Přeskočí se složka prázdná, výchozí "."
 * z mzdisk_config_init() (i "./", ".\\"; znamenala pracovní adresář) a složka,
 * která neexistuje nebo není adresářem (mzdisk_fs_is_dir()). Dialog, který ještě
 * nikdo nepoužil, tak začne tam, kde naposled Open, a ne v pracovním adresáři
 * (na macOS z Finderu "/").
 *
 * @param cfg        Konfigurace, nebo NULL (pak jen @p remembered a náhradní složka).
 * @param remembered Zapamatovaná složka dialogu, nebo NULL / "".
 * @return Cesta pro FileDialogConfig::path; "" = bez složky (IGFD pak použije
 *         pracovní adresář jako dřív). Nikdy NULL. Ukazuje do @p cfg, na
 *         @p remembered nebo do statického stavu modulu.
 * @note Sahá na souborový systém (stat). Jen z vlákna GUI.
 */
extern const char *mzdisk_config_dialog_dir ( const st_MZDISK_CONFIG *cfg, const char *remembered );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_CONFIG_H */
