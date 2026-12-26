/**
 * @file launch.h
 * @brief Spuštění GUI se soubory: parametry příkazové řádky, seznam cest a zpráva pro běžící program.
 *
 * Čisté C bez SDL a ImGui. Návrh: devdocs/mzdisk/15-spousteni/README.md.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_LAUNCH_H
#define MZDISK_LAUNCH_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif


/** @brief Největší přijatá zpráva mezi procesy v bajtech (pojistka proti cizím datům). */
#define MZDISK_LAUNCH_MSG_MAX ( 4u * 1024u * 1024u )


/**
 * @brief Seznam cest v UTF-8, fronta FIFO.
 *
 * Invarianty: `items` má `count` platných neprázdných řetězců; prázdný seznam
 * smí mít `items == NULL`. Vynulovaná struktura je platný prázdný seznam.
 * Řetězce i pole vlastní seznam, uvolní je mzdisk_paths_clear().
 */
typedef struct st_MZDISK_PATHS {
    char **items;       /**< Cesty (vlastní seznam). */
    int count;          /**< Počet cest. */
} st_MZDISK_PATHS;


/**
 * @brief Parametry spuštění, které se netýkají režimu snímků (ty čte mzdisk_shot_parse()).
 */
typedef struct st_MZDISK_LAUNCH {
    st_MZDISK_PATHS files;      /**< Soubory k otevření tak, jak byly zadané (i relativní). */
    bool new_process;           /**< `--new-process`: nepředávat běžícímu programu. */
    const char *unknown;        /**< První neznámá volba, nebo NULL (ukazuje do argv). */
} st_MZDISK_LAUNCH;


/** @brief Co se má se souborem udělat. */
typedef enum en_MZDISK_FILE_KIND {
    MZDISK_FILE_IMAGE = 0,      /**< Obraz disku, i s neznámou příponou (rozhodne načtení). */
    MZDISK_FILE_MZF             /**< Soubor MZF (`.mzf`, `.m12`): patří na disk (Put). */
} en_MZDISK_FILE_KIND;


/**
 * @brief Přidá kopii cesty na konec seznamu.
 * @param list Seznam.
 * @param path Cesta (UTF-8); NULL nebo "" se nepřidá.
 * @return false při chybě alokace nebo prázdné cestě (seznam beze změny).
 */
extern bool mzdisk_paths_add ( st_MZDISK_PATHS *list, const char *path );

/**
 * @brief Vyjme první cestu ze seznamu.
 * @param list Seznam.
 * @param out  Kopie cesty; cesta, která se nevejde, se vyjme a výstup je "".
 * @param size Velikost @p out (> 0).
 * @return false, když je seznam prázdný (výstup je "").
 */
extern bool mzdisk_paths_pop ( st_MZDISK_PATHS *list, char *out, size_t size );

/**
 * @brief Uvolní obsah seznamu.
 * @param list Seznam; NULL = nic.
 * @post Seznam je prázdný a znovu použitelný.
 */
extern void mzdisk_paths_clear ( st_MZDISK_PATHS *list );


/**
 * @brief Přečte z příkazové řádky soubory k otevření a volbu `--new-process`.
 *
 * Parametr bez pomlčky na začátku je soubor, `--` ukončí volby. Volby režimu
 * snímků, `--ui-dpi-scale`, `--video-driver` (i s hodnotou) a `--console` přeskočí.
 * Neznámá volba se jen zapíše do `unknown`, spuštění nezastaví.
 *
 * @param argc Počet parametrů.
 * @param argv Parametry v UTF-8 (argv[0] se přeskakuje); musí přežít @p out.
 * @param out  Výsledek; přepíše se, uvolní ho mzdisk_paths_clear ( &out->files ).
 */
extern void mzdisk_launch_parse ( int argc, char **argv, st_MZDISK_LAUNCH *out );

/**
 * @brief Zda se má jen vypsat verze programu (`mzdisk --version`).
 *
 * Platí jen tehdy, když je `--version` jediný parametr (stejně jako v TapeMZ).
 * S dalšími parametry se program spustí normálně a `--version` je neznámá volba
 * (mzdisk_launch_parse() ji zapíše do `unknown`).
 *
 * @param argc Počet parametrů.
 * @param argv Parametry (argv[0] se přeskakuje).
 * @return true = vypsat verzi a skončit bez okna.
 */
extern bool mzdisk_launch_wants_version ( int argc, char **argv );

/**
 * @brief Převede cesty na absolutní podle pracovního adresáře procesu.
 * @param list Seznam; cesta, kterou převést nejde, zůstane beze změny.
 * @return false, když v seznamu zůstala relativní cesta (jinému procesu se předat nesmí, vyložil by ji po svém).
 */
extern bool mzdisk_launch_make_absolute ( st_MZDISK_PATHS *list );

/**
 * @brief Druh souboru podle přípony (bez ohledu na velikost písmen).
 * @param path Cesta; NULL = MZDISK_FILE_IMAGE.
 * @return en_MZDISK_FILE_KIND.
 */
extern en_MZDISK_FILE_KIND mzdisk_launch_file_kind ( const char *path );


/**
 * @brief Cesta k souboru z řádku textu puštěného do okna (SDL_EVENT_DROP_TEXT).
 *
 * Pod X11 (SDL 3.4.2) přijde soubor přetažený ze Souborů nebo jiného programu GTK 4 jako text, ne jako
 * SDL_EVENT_DROP_FILE: SDL vezme první textový typ v pořadí zdroje a GTK nabízí text/plain dřív než text/uri-list
 * (bug 2026-12-18-002). Text je obyčejná cesta, jiné programy mohou poslat URI.
 *
 * Přijme URI `file:` (`file:///cesta`, `file://localhost/cesta`, `file:/cesta`, schéma i localhost bez ohledu na
 * velikost písmen, `%XX` dekóduje) a absolutní cestu (POSIX `/`; na Windows `X:\`, `X:/` a `\\`, z URI se úvodní
 * lomítko před `X:` vypustí). Okrajové mezery, tabulátory a konce řádků ignoruje. Odmítne cizí host, jiné schéma,
 * relativní cestu, řídicí znaky, neplatné `%` a `%00`. Zda soubor existuje, neověřuje.
 *
 * @param text Řádek textu (UTF-8); NULL = odmítnout.
 * @param out  Výsledná cesta (UTF-8).
 * @param size Velikost @p out (> 0).
 * @return true = @p out obsahuje cestu; false = text cestou není nebo se nevejde (@p out je pak "").
 */
extern bool mzdisk_launch_drop_text_path ( const char *text, char *out, size_t size );

/**
 * @brief Zda místo polohy puštění vzít polohu z posledního SDL_EVENT_DROP_POSITION.
 *
 * Tah z programu pod Waylandem do okna X11 předá GNOME (most mutteru) jako nové puštění bez polohy: SDL ohlásí
 * x = y = 0, poloha je jen v událostech DROP_POSITION předchozího, prázdného tahu (bug 2026-12-18-002).
 *
 * @param drop_window Okno události puštění (SDL_WindowID).
 * @param x           Poloha puštění v okně.
 * @param y           Poloha puštění v okně.
 * @param last_window Okno posledního SDL_EVENT_DROP_POSITION; 0 = žádné nepřišlo.
 * @return true = poloha puštění chybí (0, 0) a poslední poloha patří témuž oknu.
 */
extern bool mzdisk_launch_drop_use_last_pos ( uint32_t drop_window, float x, float y, uint32_t last_window );


/**
 * @brief Složí zprávu pro běžící program: hlavička a cesty, každá ukončená nulou.
 * @param list Absolutní cesty; prázdný seznam = otevřít nové okno.
 * @param size Délka zprávy v bajtech.
 * @return Zpráva (uvolní volající přes free()), nebo NULL při chybě alokace či překročení MZDISK_LAUNCH_MSG_MAX.
 */
extern char *mzdisk_launch_pack ( const st_MZDISK_PATHS *list, size_t *size );

/**
 * @brief Rozebere zprávu z mzdisk_launch_pack() a cesty přidá na konec seznamu.
 * @param data Zpráva (nemusí být platná).
 * @param size Délka v bajtech.
 * @param list Seznam, do kterého se cesty přidají.
 * @return Počet cest (0 = nové okno), nebo -1 pro neplatnou zprávu (seznam beze změny).
 */
extern int mzdisk_launch_unpack ( const void *data, size_t size, st_MZDISK_PATHS *list );


/**
 * @brief Na Windows nahradí parametry z CRT (kódová stránka ANSI) parametry z GetCommandLineW() v UTF-8.
 *
 * Hvězdičku ve jménu tak nerozbalí CRT jako masku. Jinde nedělá nic.
 *
 * @param argc Počet parametrů z main(); přepíše se.
 * @param argv Parametry z main(); přepíšou se polem, které patří procesu do konce běhu.
 * @post Při chybě zůstanou oba beze změny.
 */
extern void mzdisk_launch_utf8_args ( int *argc, char ***argv );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_LAUNCH_H */
