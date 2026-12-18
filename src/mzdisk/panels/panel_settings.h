/**
 * @file panel_settings.h
 * @brief Okno "Settings" - datový model a API.
 *
 * Samostatné ImGui okno pro nastavení aplikace mzdisk.
 * Umožňuje konfigurovat (sekce okna): jazyk (roletka s vlajkami), měřítko UI
 * (slider 75 až 150 %), chování exportu při existujícím souboru, chování
 * Drag&Drop při kolizi jmen a otevírání disků v novém okně. Oddíl
 * Settings Folder ukazuje adresář nastavení a nabízí Open Folder a Reset
 * Settings (panel_settings_apply_reset()); souborové akce provádí rám
 * (app_imgui.cpp) podle příznaků open_folder_requested a reset_requested
 * a výsledek vrací do folder_msg (řádek pod tlačítky, rozhodnutí R5).
 *
 * Změny se do configu zapisují přímo (náhled; jazyk a měřítko UI se projeví
 * hned). Editační cyklus: panel_settings_begin_edit() při otevření uloží
 * zálohu pěti editovaných polí, Save (panel_settings_commit()) požádá
 * o uložení configu, Cancel, Esc i zavření křížkem (panel_settings_cancel())
 * vrátí jen těchto pět polí; zbytek configu (seznam posledních souborů,
 * poslední adresář, ...) změněný za otevřeného okna zůstává. Do INI jde
 * za otevřeného okna jen záloha (panel_settings_config_for_save()). Externí
 * změna INI z jiné instance za otevřeného okna mění zálohu, ne náhled
 * (panel_settings_merge_external()).
 *
 * Architektura panel-split:
 *   panel_settings.h/.c          - datový model a logika (čisté C)
 *   panel_settings_imgui.cpp     - ImGui rendering (C++)
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_SETTINGS_H
#define MZDISK_PANEL_SETTINGS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include "config.h"


/** @brief Počet dostupných jazyků (auto + explicitní locale). */
#define PANEL_SETTINGS_LANG_COUNT 12



/**
 * @brief Hláška oddílu Settings Folder (řádek pod tlačítky Open Folder a Reset Settings).
 *
 * Hlášky jsou v okně Settings, ne v chybovém modálu ani ve stavovém řádku
 * (Settings je globální okno bez session, rozhodnutí R5). Nastavuje je rám
 * (app_imgui.cpp) po provedení akce, nuluje panel_settings_begin_edit().
 */
typedef enum en_PANEL_SETTINGS_FOLDER_MSG {
    PANEL_SETTINGS_FOLDER_MSG_NONE,          /**< Bez hlášky. */
    PANEL_SETTINGS_FOLDER_MSG_OPEN_FAILED,   /**< "Could not open the folder." (barva chyby). */
    PANEL_SETTINGS_FOLDER_MSG_RESET_DONE,    /**< "Settings were reset. The window layout returns to default after restart." (tlumeně). */
    PANEL_SETTINGS_FOLDER_MSG_SAVE_FAILED,   /**< "Settings could not be saved." (barva chyby; reset platí jen v paměti). */
    PANEL_SETTINGS_FOLDER_MSG_LAYOUT_FAILED  /**< "Settings were reset, but the window layout file could not be deleted." (barva chyby;
                                                  mzdisk.ini je uložený, mzdisk-imgui.ini zůstal a po restartu se načte staré rozložení). */
} en_PANEL_SETTINGS_FOLDER_MSG;


/**
 * @brief Záloha polí configu, která okno Settings edituje (pro Cancel).
 *
 * Jen tato pole Cancel vrací; ostatní stav configu (recent_files,
 * last_open_dir, okna, ...) mezitím mění jiné části aplikace a záloha
 * celé konfigurace by jejich změny zahodila (bug 2026-12-10-003).
 *
 * @invariant language je ukončený nulou.
 */
typedef struct st_PANEL_SETTINGS_SNAPSHOT {
    char language[MZDISK_CONFIG_LANG_MAX]; /**< Jazyk ("auto", "en", "cs", ...). */
    int ui_scale_percent;                  /**< Měřítko UI v %. */
    int export_dup_mode;                   /**< Režim duplicit při exportu (en_MZDSK_EXPORT_DUP_MODE). */
    int dnd_dup_mode;                      /**< Režim duplicit při DnD (en_MZDSK_EXPORT_DUP_MODE). */
    bool open_in_new_window;               /**< Otevírat disky v novém okně. */
} st_PANEL_SETTINGS_SNAPSHOT;


/**
 * @brief Stav Settings okna.
 *
 * Změny se promítají přímo do configu. Příznaky ui_scale_changed a
 * lang_changed signalizují volajícímu v app_imgui.cpp,
 * že má provést odpovídající akci (změna měřítka UI, locale).
 *
 * @invariant snapshot_valid == true právě mezi panel_settings_begin_edit()
 *            a panel_settings_cancel() / panel_settings_commit().
 * @invariant snapshot.ui_scale_percent je v rozsahu MZDISK_CONFIG_UI_SCALE_MIN..MAX (zajišťuje načtení configu a slider).
 * @invariant config_dir je ukončený nulou; panel_settings_init() ho vyprázdní,
 *            rám ho naplní jednou při startu (po init) a dál se nemění.
 */
typedef struct st_PANEL_SETTINGS_DATA {
    bool is_open;               /**< Okno je otevřené (řídí kreslení okna). */

    st_PANEL_SETTINGS_SNAPSHOT snapshot; /**< Záloha editovaných polí pro Cancel (platí při snapshot_valid). */
    bool snapshot_valid;        /**< Snapshot obsahuje platnou zálohu (okno se edituje). */

    /* příznaky pro app_imgui.cpp (zpracovat a resetovat) */
    bool ui_scale_changed;      /**< Příznak: měřítko UI se změnilo (slider, Cancel) - volající ho má aplikovat. */
    bool lang_changed;          /**< Příznak: jazyk se změnil (výběr, Cancel) - zavolat i18n_set_language(). */
    bool save_requested;        /**< Příznak: Save kliknut - volající má uložit config. */

    /* oddíl Settings Folder */
    char config_dir[MZDISK_CONFIG_PATH_MAX]; /**< Adresář nastavení k zobrazení (UTF-8); plní rám, v režimu snímků neutrální text (R8). */
    bool reset_confirm_open;    /**< Potvrzovací modál Reset Settings je otevřený. */
    bool reset_requested;       /**< Příznak: reset potvrzen - rám má uložit config, smazat mzdisk-imgui.ini a vypnout io.IniFilename. */
    bool open_folder_requested; /**< Příznak: Open Folder kliknut - rám má otevřít config_dir ve správci souborů. */
    en_PANEL_SETTINGS_FOLDER_MSG folder_msg; /**< Hláška pod tlačítky oddílu; nuluje panel_settings_begin_edit(). */
} st_PANEL_SETTINGS_DATA;


/**
 * @brief Inicializuje Settings okno.
 *
 * @param data Ukazatel na datový model Settings okna. Nesmí být NULL.
 *
 * @pre data != NULL.
 * @post data->is_open == false, changed příznaky i požadavky oddílu Settings
 *       Folder (reset_confirm_open, reset_requested, open_folder_requested)
 *       jsou false, folder_msg == PANEL_SETTINGS_FOLDER_MSG_NONE, config_dir == "".
 */
extern void panel_settings_init ( st_PANEL_SETTINGS_DATA *data );


/**
 * @brief Otevře okno Settings a zazálohuje editovaná pole configu.
 *
 * @param data Datový model okna; nesmí být NULL.
 * @param cfg  Aktuální konfigurace (jen čte); nesmí být NULL.
 * @post data->is_open, data->snapshot_valid; snapshot obsahuje language,
 *       ui_scale_percent, export_dup_mode, dnd_dup_mode a open_in_new_window z cfg.
 *       data->folder_msg == PANEL_SETTINGS_FOLDER_MSG_NONE (hláška z minulého
 *       otevření se neukazuje). Příznaky změn se nemění.
 */
extern void panel_settings_begin_edit ( st_PANEL_SETTINGS_DATA *data, const st_MZDISK_CONFIG *cfg );


/**
 * @brief Zruší editaci: vrátí pět editovaných polí ze zálohy a zavře okno (Cancel, Esc, křížek).
 *
 * Ostatní pole cfg nemění. Když se jazyk nebo měřítko UI vrácením mění
 * (náhled se už projevil), nastaví lang_changed / ui_scale_changed, aby
 * volající vrácenou hodnotu aplikoval. Bez platné zálohy jen zavře okno.
 *
 * @param data Datový model okna; nesmí být NULL.
 * @param cfg  Konfigurace aplikace (zapisuje se); nesmí být NULL.
 * @post !data->is_open, !data->snapshot_valid.
 */
extern void panel_settings_cancel ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg );


/**
 * @brief Potvrdí editaci (Save): požádá o uložení configu a zavře okno.
 *
 * Config už obsahuje hodnoty z náhledu, funkce ho nemění.
 *
 * @param data Datový model okna; nesmí být NULL.
 * @post data->save_requested, !data->is_open, !data->snapshot_valid.
 */
extern void panel_settings_commit ( st_PANEL_SETTINGS_DATA *data );


/**
 * @brief Připraví kopii configu pro zápis do INI: za otevřené editace s pěti poli okna ze zálohy.
 *
 * Náhled okna Settings žije v cfg, ale do mzdisk.ini (a tím do ostatních
 * instancí přes watch) smí jít až po Save. Každý zápis configu za
 * otevřeného okna (recent po otevření disku, ukončení aplikace, ...)
 * proto zapisuje jazyk, měřítko UI, oba režimy duplicit a otevírání
 * v novém okně ze zálohy; ostatní pole aktuální. Bez editace
 * (!data->snapshot_valid) je výsledek přesná kopie cfg.
 *
 * @param data Datový model okna; nesmí být NULL.
 * @param cfg  Aktuální konfigurace (s náhledem); nesmí být NULL.
 * @param out  Výstup; nesmí být NULL ani totéž co @p cfg (náhled v cfg by se přepsal).
 * @pre out != cfg; při aliasu (nebo NULL argumentu) funkce nic nedělá.
 * @post *out = *cfg, při data->snapshot_valid s pěti poli z data->snapshot. cfg se nemění.
 *
 * Signatura podle mzdisk_config_save_filter_cb_t viz panel_settings_save_filter().
 */
extern void panel_settings_config_for_save ( const st_PANEL_SETTINGS_DATA *data, const st_MZDISK_CONFIG *cfg,
                                             st_MZDISK_CONFIG *out );


/**
 * @brief Sloučí externě změněný config (jiná instance zapsala mzdisk.ini) s náhledem okna Settings.
 *
 * Bez otevřené editace (!data->snapshot_valid) je výsledek přesná kopie
 * @p ext. Za otevřeného okna Settings se pět polí okna (jazyk, měřítko UI,
 * oba režimy duplicit, otevírání v novém okně) z @p ext zapíše do zálohy
 * data->snapshot - Cancel pak vrátí externí hodnoty - a ve výsledku
 * zůstane náhled z @p cfg; ostatní pole (seznam posledních souborů,
 * adresáře, ...) se převezmou z @p ext.
 *
 * @param data Datový model okna (záloha se může změnit); NULL = nic.
 * @param cfg  Aktuální konfigurace aplikace (s náhledem); NULL = nic.
 * @param ext  Konfigurace načtená z externě změněného INI; NULL = nic.
 * @param out  Výstup; smí být alias @p cfg nebo @p ext. NULL = nic.
 * @post *out = *ext, při data->snapshot_valid s pěti poli okna z *cfg;
 *       data->snapshot má pak pět polí z *ext. snapshot_valid a is_open se nemění.
 * @note Volající má aplikovat rozdíl mezi *cfg a *out (jazyk, měřítko UI)
 *       a teprve pak *cfg přepsat; za editace se tak náhled jazyka ani
 *       měřítka nezmění.
 */
extern void panel_settings_merge_external ( st_PANEL_SETTINGS_DATA *data, const st_MZDISK_CONFIG *cfg,
                                            const st_MZDISK_CONFIG *ext, st_MZDISK_CONFIG *out );


/**
 * @brief Sestaví konfiguraci po resetu: výchozí hodnoty, historie z aktuální.
 *
 * Výsledek je mzdisk_config_init() a z @p cur se převezme seznam posledních
 * souborů (recent_files, recent_count) a zapamatované adresáře
 * (last_open_dir, last_get_dir, last_put_dir, last_create_dir) a paměť
 * souborového dialogu: poslední adresáře (recent_dirs, recent_dir_count)
 * a záložky (bookmarks, bookmark_count). Příznaky rozbalení skupin Places
 * (places_*_open) jsou výchozí. Vše ostatní (jazyk, měřítko UI, režimy
 * duplicit, okna, rozdělovače, ...) je výchozí.
 *
 * @param cur Aktuální konfigurace (jen čte); NULL = nic.
 * @param out Výstup; NULL = nic. Smí být alias @p cur.
 * @post *out je výchozí konfigurace s historií, posledními adresáři a záložkami z *cur.
 */
extern void panel_settings_reset_config ( const st_MZDISK_CONFIG *cur, st_MZDISK_CONFIG *out );


/**
 * @brief Provede potvrzený reset nastavení v paměti a požádá rám o jeho uložení.
 *
 * Přepíše @p cfg výsledkem panel_settings_reset_config(). Je-li okno Settings
 * v editaci (data->snapshot_valid), nastaví i zálohu z nového @p cfg
 * (rozhodnutí R6): Cancel po resetu tak staré hodnoty nevrátí a filtr zápisu
 * (panel_settings_save_filter()) zapíše výchozí. Nastaví lang_changed,
 * ui_scale_changed a reset_requested; rám po aplikaci jazyka a měřítka config
 * uloží, smaže mzdisk-imgui.ini a vypne io.IniFilename. Okno zůstává otevřené.
 *
 * @param data Datový model okna; NULL = nic.
 * @param cfg  Konfigurace aplikace (přepisuje se); NULL = nic.
 * @post data->reset_requested, data->lang_changed, data->ui_scale_changed;
 *       při snapshot_valid má záloha pět polí okna z nového *cfg.
 */
extern void panel_settings_apply_reset ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg );


/**
 * @brief Určí hlášku oddílu Settings Folder po provedení resetu v rámu.
 *
 * Přednost: neuložený config (SAVE_FAILED) před nesmazaným souborem
 * rozložení oken (LAYOUT_FAILED) před úspěchem (RESET_DONE).
 *
 * @param saved     mzdisk_config_save() uspěl.
 * @param layout_ok mzdisk-imgui.ini po resetu neexistuje (smazán, nebyl nebo se nepoužívá).
 * @return SAVE_FAILED při !saved, jinak LAYOUT_FAILED při !layout_ok, jinak RESET_DONE.
 */
extern en_PANEL_SETTINGS_FOLDER_MSG panel_settings_reset_msg ( bool saved, bool layout_ok );


/**
 * @brief Filtr zápisu configu (mzdisk_config_save_filter_cb_t) nad panel_settings_config_for_save().
 *
 * Aplikace ho registruje přes mzdisk_config_set_save_filter() s datovým
 * modelem okna Settings jako @p user; každé mzdisk_config_save() (i přímo
 * z panelů) pak za otevřené editace zapíše pole okna ze zálohy.
 *
 * @param cfg  Konfigurace k zápisu (s náhledem).
 * @param out  Výstup (jiný objekt než cfg).
 * @param user Ukazatel na st_PANEL_SETTINGS_DATA; NULL = přesná kopie cfg.
 */
extern void panel_settings_save_filter ( const st_MZDISK_CONFIG *cfg, st_MZDISK_CONFIG *out, void *user );


/**
 * @brief Uvolní textury vlajek alokované v load_flag_textures.
 *
 * Volat před ImGui::DestroyContext(). Audit M-33.
 */
extern void panel_settings_shutdown ( void );


/**
 * @brief Převede řetězec jazyka z INI na index.
 *
 * @param lang Řetězec jazyka ("auto", "en", "cs", "de", ...).
 * @return Index jazyka (0..PANEL_SETTINGS_LANG_COUNT-1), nebo 0 pro neznámou hodnotu.
 */
extern int panel_settings_lang_str_to_idx ( const char *lang );


/**
 * @brief Vrátí INI řetězec jazyka pro daný index.
 *
 * @param idx Index jazyka (0..PANEL_SETTINGS_LANG_COUNT-1).
 * @return Statický řetězec ("auto", "en", "cs", ...).
 */
extern const char * panel_settings_lang_idx_to_str ( int idx );


/**
 * @brief Vrátí zobrazované názvy jazyků.
 *
 * @return Statické pole PANEL_SETTINGS_LANG_COUNT řetězců.
 */
extern const char * const * panel_settings_get_lang_names ( void );


/**
 * @brief Vrátí cesty k PNG vlajkám.
 *
 * Cesty jsou relativní ke kořeni zdrojů ("ui_resources/imgui/images/flags/..."),
 * bez předpony "./"; volající je spojí s kořenem (mzdisk_app_resource_root(),
 * mzdisk_fs_path_join()), prázdný kořen = pracovní adresář.
 *
 * @return Statické pole PANEL_SETTINGS_LANG_COUNT cest.
 */
extern const char * const * panel_settings_get_flag_paths ( void );



/**
 * @brief Vykreslí Settings okno (ImGui rendering).
 *
 * Implementováno v panel_settings_imgui.cpp. Kreslí se jen při
 * data->is_open; okno otevírá volající přes panel_settings_begin_edit().
 * Změny se projevují okamžitě - příznaky v data signalizují volajícímu,
 * jaké akce provést. Save volá panel_settings_commit(), Cancel, Esc
 * a křížek panel_settings_cancel(). Oddíl Settings Folder: Open Folder
 * nastaví data->open_folder_requested, Reset Settings... otevře potvrzovací
 * modál (data->reset_confirm_open) a potvrzení volá panel_settings_apply_reset().
 *
 * @param data Datový model Settings okna.
 * @param cfg Konfigurace aplikace (čte i zapisuje přímo).
 */
extern void panel_settings_render ( st_PANEL_SETTINGS_DATA *data, st_MZDISK_CONFIG *cfg );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_SETTINGS_H */
