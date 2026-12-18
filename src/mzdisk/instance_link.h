/**
 * @file instance_link.h
 * @brief Jeden běžící program na adresář nastavení: volba vedoucího procesu a předání zprávy.
 *
 * Vedoucí je první proces nad daným adresářem nastavení; drží zámek, který
 * systém uvolní i po pádu, a přijímá zprávy ostatních. Bez SDL a ImGui, bez
 * vláken. Návrh: devdocs/mzdisk/15-spousteni/README.md.
 *
 * - Windows: pojmenovaný mutex a skryté okno, zpráva `WM_COPYDATA`.
 * - Jinde: `mzdisk.lock` (flock()) a soket `mzdisk.sock` v adresáři nastavení.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_INSTANCE_LINK_H
#define MZDISK_INSTANCE_LINK_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif


/** @brief Jak dlouho spouštěný proces čeká na odpověď běžícího programu (ms). */
#define MZDISK_INSTANCE_TIMEOUT_MS 8000

/** @brief Jak dlouho odesílatel hledá příjem vedoucího, který právě vzniká nebo končí (ms). */
#define MZDISK_INSTANCE_FIND_MS 1000


/** @brief Spojení vedoucího procesu (neprůhledné, vlastní ho volající). */
typedef struct st_MZDISK_INSTANCE st_MZDISK_INSTANCE;


/** @brief Výsledek mzdisk_instance_open(). */
typedef enum en_MZDISK_INSTANCE_ROLE {
    MZDISK_INSTANCE_LEADER = 0,     /**< Tento proces je vedoucí a přijímá zprávy. */
    MZDISK_INSTANCE_OTHER,          /**< Vedoucí už běží jinde. */
    MZDISK_INSTANCE_UNAVAILABLE     /**< Zámek nebo příjem nejde založit: procesy o sobě nevědí. */
} en_MZDISK_INSTANCE_ROLE;


/**
 * @brief Příjem zprávy ve vedoucím procesu.
 *
 * Na POSIX se volá z mzdisk_instance_poll(), na Windows při výběru zpráv oken, vždy
 * ve vlákně, které spojení založilo. Nesmí otevírat dialog ani čekat:
 * odesílatel na návrat čeká.
 *
 * @param data Zpráva (platí jen během volání).
 * @param size Délka v bajtech.
 * @param user Ukazatel z mzdisk_instance_open().
 * @return true = zpráva přijatá (odesílatel skončí), false = odmítnutá.
 */
typedef bool ( *mzdisk_instance_message_cb_t ) ( const void *data, size_t size, void *user );


/**
 * @brief Pokusí se stát vedoucím procesem adresáře nastavení.
 * @param config_dir Absolutní cesta adresáře (UTF-8).
 * @param cb         Příjem zpráv.
 * @param user       Ukazatel pro @p cb; musí žít do mzdisk_instance_close().
 * @param link       Spojení, jen při MZDISK_INSTANCE_LEADER, jinak NULL; zavírá mzdisk_instance_close().
 * @return en_MZDISK_INSTANCE_ROLE.
 * @pre Na Windows vlákno, které pak vybírá zprávy oken.
 */
extern en_MZDISK_INSTANCE_ROLE mzdisk_instance_open ( const char *config_dir, mzdisk_instance_message_cb_t cb, void *user,
                                                      st_MZDISK_INSTANCE **link );

/**
 * @brief Pošle zprávu vedoucímu procesu a počká na přijetí.
 *
 * Když příjem vedoucího do MZDISK_INSTANCE_FIND_MS nenajde (vedoucí mezitím
 * skončil), vrátí false a volající má zkusit mzdisk_instance_open() znovu. Na
 * Windows předá vedoucímu právo přenést své okno do popředí.
 *
 * @param config_dir Absolutní cesta adresáře (UTF-8), stejná jako u vedoucího.
 * @param data       Zpráva.
 * @param size       Délka v bajtech (> 0).
 * @param timeout_ms Nejdelší čekání na odpověď v ms.
 * @return true, když ji vedoucí přijal. Po false vypršením času ji vedoucí může zpracovat později.
 */
extern bool mzdisk_instance_send ( const char *config_dir, const void *data, size_t size, int timeout_ms );

/**
 * @brief Vyřídí čekající zprávy; volá se každý průchod hlavní smyčkou.
 * @param link Spojení; NULL = nic.
 * @pre Na Windows vlákno vybírá zprávy všech svých oken (SDL_PollEvent() do vyčerpání); zprávy doručí tento výběr
 *      a funkce sama nic nedělá.
 * @note Na POSIX vyřídí nejvýš jedno spojení a na zprávu, kterou odesílatel nedopoví, čeká nejvýš 0,25 s.
 */
extern void mzdisk_instance_poll ( st_MZDISK_INSTANCE *link );

/**
 * @brief Zruší spojení; další spuštěný proces se stane vedoucím.
 * @param link Spojení; NULL = nic.
 */
extern void mzdisk_instance_close ( st_MZDISK_INSTANCE *link );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_INSTANCE_LINK_H */
