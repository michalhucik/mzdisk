/**
 * @file    mzdisk_cli_save.h
 * @brief   Společné hlášení selhání uložení DSK obrazu pro CLI nástroje mzdisk.
 *
 * Sjednocuje text chyby při uložení obrazu na stderr. Při selhání uložení
 * knihovna (mzdsk_disc_save(), generic_driver_save_memory_safe()) nechá
 * vedle obrazu úplnou obnovovací kopii; pomocníci vypíšou její cestu,
 * aby uživatel o upravená data nepřišel.
 *
 * Formát (stderr, anglicky kvůli lokalizaci):
 * @code
 * Error: Could not save DSK file: <reason> (<detail>)
 * A complete copy of the modified image was saved to: <path>
 * @endcode
 * Část ` (<detail>)` se vynechá, pokud detail není k dispozici; druhý řádek
 * se vypíše jen tehdy, když obnovovací kopie existuje. Obsahuje-li kopie
 * starší stav z dřívějšího neúspěšného uložení (poslední uložení selhalo už
 * při vytváření kopie), druhý řádek zní:
 * @code
 * A complete copy from an earlier failed save (without the latest changes) is at: <path>
 * @endcode
 *
 * Obraz jiného druhu než DSK (Quick Disk v `mzdsk-qd`) hlásí
 * mzdisk_cli_report_rescue_save_error_kind() s vlastním druhem, např.
 * `Error: Could not save Quick Disk image: <reason> (<detail>)`.
 */

#ifndef MZDISK_CLI_SAVE_H
#define MZDISK_CLI_SAVE_H

#include <stdbool.h>

#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/generic_driver/generic_driver.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Vypíše na stderr hlášení o selhání uložení DSK obrazu.
 *
 * @param reason Stručný důvod (nesmí být NULL).
 * @param detail Podrobnost (fáze a strerror) nebo NULL; při NULL se vynechá.
 * @param rescue_path Cesta k obnovovací kopii nebo NULL (druhý řádek se nevypíše).
 * @param rescue_current true = kopie obsahuje obraz z tohoto uložení;
 *                       false = starší kopie z dřívějšího neúspěšného
 *                       uložení (bez posledních změn). Bez kopie se ignoruje.
 *
 * @post Na stderr je jeden nebo dva řádky zakončené novým řádkem.
 */
extern void mzdisk_cli_print_save_error ( const char *reason, const char *detail,
                                          const char *rescue_path, bool rescue_current );

/**
 * @brief Ohlásí selhání mzdsk_disc_save().
 *
 * Důvod je mzdsk_get_error(res). Detail chyby a cesta obnovovací kopie
 * se přidají jen pro @c MZDSK_RES_DSK_ERROR: u ostatních kódů
 * (např. @c MZDSK_RES_WRITE_PROTECTED) se uložení nepokoušelo zapisovat
 * a detail z dřívějšího pokusu by byl zavádějící. Větu o kopii volí podle
 * mzdsk_disc_rescue_is_current().
 *
 * @param disc Disk, jehož uložení selhalo (platný, vlastní volající).
 * @param res Návratový kód mzdsk_disc_save() různý od @c MZDSK_RES_OK.
 */
extern void mzdisk_cli_report_save_error ( const st_MZDSK_DISC *disc, en_MZDSK_RES res );

/**
 * @brief Ohlásí selhání generic_driver_save_memory_safe() (mzdsk-dsk, bez st_MZDSK_DISC).
 *
 * Důvod je mzdsk_get_error(@c MZDSK_RES_DSK_ERROR), detail je název fáze
 * (generic_driver_save_phase_name()) a strerror(fail_errno), pokud je
 * fail_errno nenulové; delší detail se ořízne na 255 znaků. Cesta kopie je
 * generic_driver_rescue_path(); za aktuální se kopie považuje jen po
 * selhání ve fázi ORIG_OPEN až ORIG_CLOSE (stejné pravidlo jako
 * mzdsk_disc_rescue_is_current()).
 *
 * @param rescue Struktura předaná generic_driver_save_memory_safe() (nesmí být NULL).
 */
extern void mzdisk_cli_report_rescue_save_error ( const st_GENERIC_DRIVER_RESCUE *rescue );

/**
 * @brief Ohlásí selhání bezpečného uložení obrazu jiného druhu než DSK (Quick Disk).
 *
 * Stejný detail a stejné pravidlo aktuální kopie jako
 * mzdisk_cli_report_rescue_save_error(), jen první řádek nese druh obrazu
 * a důvod volajícího: `Error: Could not save <kind>: <reason> (<detail>)`.
 * Struktura @p rescue má tvar st_GENERIC_DRIVER_RESCUE (vyplňuje ji
 * generic_driver_save_memory_safe() nebo mzdsk_qd_save_image()).
 *
 * @param rescue Výsledek uložení (nesmí být NULL).
 * @param kind Druh obrazu anglicky, např. "Quick Disk image" (nesmí být NULL).
 * @param reason Stručný důvod anglicky (nesmí být NULL).
 */
extern void mzdisk_cli_report_rescue_save_error_kind ( const st_GENERIC_DRIVER_RESCUE *rescue, const char *kind,
                                                       const char *reason );

/**
 * @brief Ověří, že výstupní soubor není obraz, ze kterého se čte; jinak vypíše chybu na stderr.
 *
 * Export do vlastního zdroje by obraz nahradil exportovanými daty, platí proto i s `--overwrite`. Soubory se porovnávají
 * podle identity (svazek a číslo souboru), poznají se tedy i přes odkaz a jiný zápis cesty.
 *
 * @param image_path  Cesta k otevřenému obrazu (NULL = neznámá, kontrola projde).
 * @param output_path Cesta k výstupnímu souboru (NULL nebo neexistující = kontrola projde).
 * @return true = lze zapisovat, false = výstup je zdrojový obraz (chyba je vypsaná).
 */
extern bool mzdisk_cli_check_not_source ( const char *image_path, const char *output_path );

#ifdef __cplusplus
}
#endif

#endif /* MZDISK_CLI_SAVE_H */
