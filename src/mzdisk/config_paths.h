/**
 * @file config_paths.h
 * @brief Rozhodování o cestách nastavení GUI: adresář nastavení, převzetí starého
 *        mzdisk.ini, kořen zdrojů, adresář překladů a file: URI (bez SDL a ImGui).
 *
 * Modul je čistě C a nezávisí na SDL ani ImGui; volající (start aplikace) mu
 * předá hodnoty, které zjistil sám (proměnná prostředí MZDISK_CONFIG_DIR,
 * výsledek SDL_GetPrefPath, SDL_GetBasePath). Souborové operace jdou přes
 * fs_utf8.h, takže cesty jsou v UTF-8. Žádná funkce modulu nic nevypisuje
 * (ani pracovní adresář, ani @c base_path); hlášky skládá volající.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_CONFIG_PATHS_H
#define MZDISK_CONFIG_PATHS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>


/**
 * @brief Zdroj, ze kterého byl vybrán adresář nastavení.
 */
typedef enum en_MZDISK_CFGDIR_SOURCE {
    MZDISK_CFGDIR_ENV,   /**< Proměnná prostředí MZDISK_CONFIG_DIR. */
    MZDISK_CFGDIR_PREF,  /**< Uživatelský adresář aplikace (SDL_GetPrefPath). */
    MZDISK_CFGDIR_CWD    /**< Nouzově pracovní adresář; výstupní cesta je "". */
} en_MZDISK_CFGDIR_SOURCE;


/**
 * @brief Výsledek převzetí starého mzdisk.ini.
 */
typedef enum en_MZDISK_MIGRATE {
    MZDISK_MIGRATE_NOT_NEEDED,  /**< V adresáři nastavení už mzdisk.ini existuje. */
    MZDISK_MIGRATE_NO_SOURCE,   /**< Žádný ze zdrojových adresářů nemá mzdisk.ini. */
    MZDISK_MIGRATE_DONE,        /**< mzdisk.ini zkopírováno ze src_dirs[*src_index]. */
    MZDISK_MIGRATE_FAILED       /**< Kopie mzdisk.ini selhala, cíl nevznikl. */
} en_MZDISK_MIGRATE;


/**
 * @brief Vybere použitelný adresář nastavení: ENV, pak PREF, pak pracovní adresář.
 *
 * Kandidát je použitelný, když platí vše z: neprázdná cesta, cesta se jménem
 * "mzdisk.ini.tmp.<pid>" se vejde do MZDISK_CONFIG_PATH_MAX, cesta se vejde do
 * @p out, mzdisk_fs_mkdir_p() uspěje, cesta je adresář a v něm jde vytvořit
 * a smazat pokusný soubor ".mzdisk-write-test.<pid>". @p env_dir se zkouší jen
 * když je neprázdný, @p pref_dir jen když není NULL ani prázdný. Nepoužitelný
 * kandidát se tiše přeskočí.
 *
 * @param env_dir  Hodnota MZDISK_CONFIG_DIR (UTF-8); NULL nebo "" = nezadáno.
 * @param pref_dir Výsledek SDL_GetPrefPath (UTF-8); NULL nebo "" = nezjištěno.
 * @param[out] out Vybraná cesta (přesně jak ji dostal vstup); pro
 *                 MZDISK_CFGDIR_CWD prázdný řetězec. Při out_size == 0 se nezapisuje.
 * @param out_size Velikost @p out včetně koncové nuly.
 * @return Zdroj vybrané cesty; MZDISK_CFGDIR_CWD, když není použitelný ENV ani PREF.
 *
 * @post U ENV a PREF adresář existuje a je zapisovatelný (v okamžiku zkoušky).
 * @note Vedlejší efekt: mohou vzniknout adresáře (mkdir_p) i u kandidáta, který
 *       se nakonec ukáže jako nepoužitelný (nemažou se). Pokusný soubor se maže.
 */
extern en_MZDISK_CFGDIR_SOURCE mzdisk_paths_choose_config_dir ( const char *env_dir, const char *pref_dir,
                                                                char *out, size_t out_size );


/**
 * @brief Převezme starý mzdisk.ini (a mzdisk-imgui.ini) do adresáře nastavení.
 *
 * Když v @p config_dir existuje mzdisk.ini, nedělá nic (NOT_NEEDED; tím se
 * řeší i případ, že zdroj a cíl jsou tentýž adresář). Jinak vezme první zdroj
 * z @p src_dirs, který mzdisk.ini má, a zkopíruje ho bajtově
 * (mzdisk_fs_copy_file()). Teprve po úspěšném zkopírování mzdisk.ini se
 * zkopíruje i mzdisk-imgui.ini, ale jen když ho zdroj má a cíl ne; selhání
 * této druhé kopie výsledek nemění (DONE). Zdroje se nemění.
 *
 * @param config_dir Cílový adresář (UTF-8) a musí existovat; NULL nebo ""
 *                   dává NOT_NEEDED (není kam kopírovat).
 * @param src_dirs   Pole zdrojových adresářů v pořadí důležitosti; prvek NULL
 *                   se přeskočí, "" značí pracovní adresář.
 * @param src_count  Počet prvků @p src_dirs (<= 0 dává NO_SOURCE).
 * @param[out] src_index Při DONE index použitého zdroje; jinak se nemění. Smí být NULL.
 * @return Viz en_MZDISK_MIGRATE.
 *
 * @post Při FAILED cílový mzdisk.ini nevznikl a dočasný soubor se neponechává.
 */
extern en_MZDISK_MIGRATE mzdisk_paths_migrate_config ( const char *config_dir, const char * const *src_dirs,
                                                       int src_count, int *src_index );


/**
 * @brief Určí kořen zdrojů (adresář, ve kterém leží ui_resources).
 *
 * "<base_path>/ui_resources" dává @p base_path, jinak "" (zdroje se hledají relativně
 * v pracovním adresáři, tak běží `build-gui/mzdisk` z kořene repozitáře). Zdroje vedle programu
 * mají přednost: pracovní adresář může patřit jinému programu se složkou téhož jména (emulátor mz800emu).
 *
 * @param base_path Adresář programu (např. SDL_GetBasePath, UTF-8); NULL nebo ""
 *                  = neznámý (pak se zkouší jen pracovní adresář).
 * @param[out] out  Kořen zdrojů: "" nebo kopie @p base_path (bez úpravy). Je-li
 *                  @p base_path delší než @p out, vrací se "".
 * @param out_size  Velikost @p out včetně koncové nuly; 0 = nezapisuje se nic.
 */
extern void mzdisk_paths_resource_root ( const char *base_path, char *out, size_t out_size );


/**
 * @brief Určí adresář s přeloženými katalogy (.mo).
 *
 * Pořadí: "<base_path>/locale" (mzdisk_fs_path_join()), když existuje; jinak "locale"
 * v pracovním adresáři; jinak "src/locale". Důvod pořadí viz mzdisk_paths_resource_root().
 *
 * @param base_path Adresář programu (UTF-8); NULL nebo "" = neznámý (vynechá se).
 * @param[out] out  Vybraná cesta; při oříznutí varianty s @p base_path se použije další.
 * @param out_size  Velikost @p out včetně koncové nuly; 0 = nezapisuje se nic.
 */
extern void mzdisk_paths_locale_dir ( const char *base_path, char *out, size_t out_size );


/**
 * @brief Převede absolutní cestu na file: URI.
 *
 * Zpětná lomítka se mění na '/', všechny bajty mimo A-Z a-z 0-9 - . _ ~ / :
 * se kódují jako %XX (velkými písmeny). V cestě ve tvaru Windows (písmeno disku
 * nebo '\\' na začátku) zůstanou bajty UTF-8 mimo ASCII nekódované: shell Windows
 * %XX nevykládá jako UTF-8 a adresář s diakritikou by nenašel (bug 2026-12-17-030),
 * SDL_OpenURL() je předá v UTF-16. Cesta s písmenem disku
 * ("C:\\...") dostane předponu "file:///", absolutní POSIX cesta (začíná '/'
 * nebo '\\') "file://". Jiné (relativní) cesty se odmítnou. Chování pro UNC cesty
 * není ověřeno [neověřeno].
 *
 * @param path Cesta v UTF-8.
 * @param[out] out URI; při chybě prázdný řetězec (je-li out_size > 0).
 * @param out_size Velikost @p out včetně koncové nuly.
 * @return 0 při úspěchu, -1 při NULL argumentu, relativní cestě nebo oříznutí.
 */
extern int mzdisk_paths_file_uri ( const char *path, char *out, size_t out_size );


/**
 * @brief Najde soubor uživatelské příručky GUI (gui-mzdisk) pro daný jazyk.
 *
 * Jazyk @p lang "cs" se mapuje na adresář "cz", cokoli jiného (včetně NULL
 * a "") na "en". Pro každý kořen z @p roots v daném pořadí (prázdný řetězec =
 * relativně k pracovnímu adresáři) se zkouší cesty (spojení přes
 * mzdisk_fs_path_join(), existence přes mzdisk_fs_stat()):
 * "docs/<dir>/gui-mzdisk.html", "docs-html/<dir>/gui-mzdisk.html",
 * "docs/<dir>/gui-mzdisk.md". První existující se zapíše do @p out. Kořen
 * dřívější v poli má přednost před formátem v pozdějším kořeni.
 *
 * @param roots   Pole kořenů (UTF-8); prvek NULL se přeskočí. Smí být NULL při @p n_roots <= 0.
 * @param n_roots Počet prvků @p roots.
 * @param lang    Kód jazyka rozhraní po vyhodnocení "auto" (např. "cs", "en", "de"); smí být NULL.
 * @param[out] out Nalezená cesta (UTF-8); při neúspěchu "" (je-li out_size > 0).
 * @param out_size Velikost @p out včetně koncové nuly.
 * @return 0 = nalezeno; -1 = nenalezeno, cesta se nevešla do @p out (nikdy se neořízne)
 *         nebo neplatný argument (@p out NULL).
 *
 * @post Nic se nevytváří ani nemění, jen se čte stav souborového systému.
 */
extern int mzdisk_paths_manual ( const char * const *roots, int n_roots, const char *lang,
                                 char *out, size_t out_size );


/**
 * @brief Vytáhne kód jazyka z hlavičky gettext katalogu (hodnota gettext("")).
 *
 * Hledá řádek "Language:" na začátku řádku hlavičky; hodnotu zbaví okolních
 * mezer a koncového CR/LF a ořízne na samotný jazyk bez regionu, kódování
 * a varianty (první úsek před '_', '-', '.' nebo '@'): "cs_CZ.UTF-8" -> "cs".
 * Výsledek tak odpovídá kódům, které očekává mzdisk_paths_manual().
 *
 * @param hdr      Hlavička katalogu (UTF-8); NULL nebo "" = bez katalogu (angličtina).
 * @param[out] out Kód jazyka; "" při NULL/prázdné hlavičce, chybějícím řádku
 *                 Language nebo prázdné hodnotě. Delší hodnota se bezpečně ořízne.
 * @param out_size Velikost @p out včetně koncové nuly; 0 = nic se nezapíše.
 *
 * @post Čistá funkce, nemění žádný stav.
 */
extern void mzdisk_paths_lang_from_po_header ( const char *hdr, char *out, size_t out_size );


/**
 * @brief Vybere náhradní složku souborových dialogů pro dialog bez zapamatované složky.
 *
 * Pracovní adresář, pokud není prázdný a není kořenem svazku ("/", "C:\\", "D:");
 * jinak složka Dokumenty, jinak domovská složka, jinak prázdný text. Aplikace
 * spuštěná z Finderu na macOS má pracovní adresář "/", dialog by tam začínal
 * (hlášení testera 2026-12-28); ze spuštění v terminálu zůstává pracovní adresář
 * jako dřív. Existenci složek nekontroluje (volající je bere z SDL, které vrací
 * jen existující).
 *
 * @param cwd       Pracovní adresář (UTF-8), nebo NULL.
 * @param documents Složka Dokumenty (UTF-8), nebo NULL.
 * @param home      Domovská složka (UTF-8), nebo NULL.
 * @return Jeden ze vstupních ukazatelů, nebo statický "" (nikdy NULL).
 * @note Bez vedlejších efektů.
 */
extern const char *mzdisk_paths_dialog_fallback ( const char *cwd, const char *documents, const char *home );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_CONFIG_PATHS_H */
