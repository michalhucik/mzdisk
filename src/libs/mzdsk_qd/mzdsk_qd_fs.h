/**
 * @file   mzdsk_qd_fs.h
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Souborové operace modelu Quick Disku s cestou v UTF-8 (i na Windows).
 *
 * Model Quick Disku (`mzdsk_qd`) bere všechny cesty v UTF-8: GUI je má
 * z dialogů a z `mzdisk.ini`, CLI `mzdsk-qd` z příkazové řádky převedené
 * do UTF-8. Úzké API CRT (`fopen()`, `open()`, `remove()`, `rename()`) ale
 * na Windows vykládá cestu podle kódové stránky (ANSI, nebo locale CRT po
 * setlocale()), takže cesta mimo ASCII skončí jiným souborem nebo chybou.
 * Tento modul proto na Windows převede cestu do UTF-16
 * (`MultiByteToWideChar ( CP_UTF8, MB_ERR_INVALID_CHARS, ... )`) a volá
 * široká API (`_wfopen()`, `_wopen()`, `_wremove()`, `MoveFileExW()`,
 * `_wstat64()`, `GetFullPathNameW()`); jinde volá POSIX funkce s cestou
 * beze změny.
 *
 * Neplatná sekvence UTF-8 v cestě na Windows = chyba s errno EILSEQ (nic
 * se neotevře ani nezmění). Na ostatních systémech se cesta nekontroluje.
 *
 * Modul nemá globální stav a nic nevypisuje. Používají ho mzdsk_qd_doc_load(),
 * mzdsk_qd_save_image(), mzdsk_qd_get_to_file() a CLI `mzdsk-qd`.
 *
 * @par Changelog:
 * - 2026-12-15: první verze (mzdsk_qd 1.5.0): otevření, výhradní vytvoření,
 *   smazání, nahrazení, stav souboru, shoda cest, čtení celého souboru
 *   a zápis přes jedinečný dočasný soubor
 * - 2026-12-16: mzdsk_qd 1.6.0: mzdsk_qd_fs_same_target() (shoda cíle i podle identity souboru)
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <https://www.gnu.org/licenses/>.
 */

#ifndef MZDSK_QD_FS_H
#define MZDSK_QD_FS_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>


/**
 * @brief Nejvyšší pořadové číslo `-N` jména dočasného souboru v mzdsk_qd_fs_write_replace().
 *
 * Jména se zkoušejí v pořadí `<cíl>.qdtmp`, `<cíl>.qdtmp-1` až
 * `<cíl>.qdtmp-MZDSK_QD_FS_TMP_MAX_SEQ`; když jsou všechna obsazená,
 * zápis skončí EEXIST.
 */
#define MZDSK_QD_FS_TMP_MAX_SEQ 999


/**
 * @brief Otevře soubor s cestou v UTF-8 (jako fopen()).
 *
 * @param path_utf8 Cesta v UTF-8 (nesmí být NULL).
 * @param mode Režim jako u fopen() (jen ASCII znaky, např. "rb", "r+b").
 * @return FILE*, nebo NULL (errno: EILSEQ neplatné UTF-8 na Windows, ENOMEM,
 *         jinak podle CRT).
 */
extern FILE* mzdsk_qd_fs_fopen ( const char *path_utf8, const char *mode );


/**
 * @brief Vytvoří nový soubor výhradně (O_CREAT | O_EXCL) a otevře ho pro zápis.
 *
 * Existující soubor (i ten, který vznikl mezi kontrolou a vytvořením) se
 * nikdy neotevře ani nezkrátí. Na Windows `_wopen()` s `_O_BINARY`, jinde
 * `open()` s právy 0666 (upraví je umask).
 *
 * @param path_utf8 Cesta v UTF-8 (nesmí být NULL).
 * @return Deskriptor CRT (zavře ho volající, nebo ho předá fdopen()),
 *         nebo -1 (errno: EEXIST = jméno je obsazené, EILSEQ, ENOMEM, jinak
 *         podle CRT).
 */
extern int mzdsk_qd_fs_create_excl ( const char *path_utf8 );


/**
 * @brief Smaže soubor s cestou v UTF-8 (jako remove()).
 *
 * @param path_utf8 Cesta v UTF-8 (nesmí být NULL).
 * @return 0 = smazáno, -1 = chyba (errno).
 */
extern int mzdsk_qd_fs_remove ( const char *path_utf8 );


/**
 * @brief Přejmenuje soubor a případný existující cíl nahradí.
 *
 * Windows: `MoveFileExW ( ..., MOVEFILE_REPLACE_EXISTING )`, chyba Win32 se
 * převede na errno (ENOENT, EACCES, EEXIST, EXDEV, ENOSPC, jinak EIO);
 * cíl, který je adresář, dá EACCES. Jinde rename().
 *
 * @param from_utf8 Zdrojový soubor (UTF-8).
 * @param to_utf8 Cíl (UTF-8).
 * @return 0 = hotovo, -1 = chyba (errno); zdroj i cíl pak zůstanou, jak byly.
 */
extern int mzdsk_qd_fs_replace ( const char *from_utf8, const char *to_utf8 );


/**
 * @brief Zjistí, zda cesta existuje, a případně zda je to běžný soubor.
 *
 * @param path_utf8 Cesta v UTF-8 (nesmí být NULL).
 * @param is_regular Výstup (smí být NULL): true = běžný soubor; při chybě false.
 * @return 0 = cesta existuje, -1 = neexistuje nebo nejde zjistit (errno).
 */
extern int mzdsk_qd_fs_stat ( const char *path_utf8, bool *is_regular );


/**
 * @brief Zjistí, zda dvě cesty ukazují na tentýž soubor (levně, bez identity souboru).
 *
 * Windows: úplné cesty přes `GetFullPathNameW()`, sjednocení '/' na '\\'
 * a porovnání bez ohledu na velikost písmen (`_wcsicmp()`, i mimo ASCII
 * podle CRT [neověřeno pro všechny jazyky]). Jinde realpath() obou cest;
 * cesta, která neexistuje, se s ničím neshoduje. Krátká jména 8.3,
 * junctions a pevné odkazy se neřeší.
 *
 * @param a Cesta (UTF-8).
 * @param b Cesta (UTF-8).
 * @return true = tentýž soubor; false = různé, nebo nejde zjistit (NULL,
 *         neplatné UTF-8, chyba systému).
 */
extern bool mzdsk_qd_fs_paths_same ( const char *a, const char *b );


/**
 * @brief Zjistí, zda dvě cesty vedou na tentýž cíl: podle cesty i podle identity souboru (RB7).
 *
 * Ochrana zdroje před přepsáním výstupem. Tentýž cíl je stejná úplná cesta
 * (mzdsk_qd_fs_paths_same()), nebo dva existující soubory se stejnou
 * identitou: Windows sériové číslo svazku a index souboru
 * z `GetFileInformationByHandle()`, jinde `st_dev` a `st_ino` ze stat().
 * Chytí tak i pevný a symbolický odkaz, krátké jméno a jiný zápis cesty.
 * Soubory se jen otevřou bez práva čtení a zápisu a hned zavřou.
 *
 * @param a Cesta (UTF-8).
 * @param b Cesta (UTF-8).
 * @return true = tentýž cíl; false = různé, nebo nejde zjistit (NULL,
 *         neplatné UTF-8, chybějící nebo nepřístupný soubor při různých
 *         cestách).
 * @note Svazek, který identitu souborů nepodporuje, smí podle systému vrátit
 *       shodné nebo nestálé indexy [neověřeno]; pak rozhoduje hlavně cesta.
 */
extern bool mzdsk_qd_fs_same_target ( const char *a, const char *b );


/**
 * @brief Načte celý běžný soubor do paměti.
 *
 * @param path_utf8 Cesta v UTF-8 (nesmí být NULL).
 * @param max Nejvyšší přípustná délka v bajtech.
 * @param data Výstup: buffer (malloc(), uvolní volající free(); u prázdného
 *             souboru buffer délky 1 bez obsahu); při chybě NULL.
 * @param size Výstup: délka v bajtech; při chybě 0.
 * @return 0 = načteno; -1 = chyba: errno EFBIG (soubor delší než @p max),
 *         EINVAL (nejde o běžný soubor, NULL argument), EIO (soubor se během
 *         čtení změnil nebo krátké čtení), ENOMEM, EILSEQ, jinak podle CRT.
 */
extern int mzdsk_qd_fs_read_file ( const char *path_utf8, uint32_t max, uint8_t **data, uint32_t *size );


/**
 * @brief Zapíše dva po sobě jdoucí bloky dat do souboru přes jedinečný dočasný soubor a nahradí cíl.
 *
 * Postup: dočasné jméno vedle cíle se vytvoří výhradně
 * (mzdsk_qd_fs_create_excl(): `<cíl>.qdtmp`, při obsazeném jménu
 * `<cíl>.qdtmp-1` až `-MZDSK_QD_FS_TMP_MAX_SEQ`), zapíše se @p a a za něj
 * @p b, fflush() a fclose(), pak mzdsk_qd_fs_replace() na cíl. Cizí soubor,
 * který už má jméno `<cíl>.qdtmp`, se tak nikdy nepřepíše ani nesmaže.
 * Selže-li cokoli po vytvoření dočasného souboru, smaže se jen tento
 * (vlastní) dočasný soubor; existující cíl zůstane beze změny.
 *
 * @param path_utf8 Cíl (UTF-8); existující soubor se nahradí (o přepsání
 *                  rozhoduje volající předem).
 * @param a První blok (smí být NULL při @p a_size 0).
 * @param a_size Délka prvního bloku.
 * @param b Druhý blok (smí být NULL při @p b_size 0).
 * @param b_size Délka druhého bloku.
 * @return 0 = cíl obsahuje přesně @p a a @p b; -1 = chyba (errno; EEXIST =
 *         všechna dočasná jména obsazená, ENAMETOOLONG nebo ENOMEM při
 *         sestavení jména, jinak chyba vytvoření, zápisu nebo nahrazení).
 * @post Po chybě nezůstane žádný soubor, který funkce vytvořila.
 */
extern int mzdsk_qd_fs_write_replace ( const char *path_utf8, const void *a, size_t a_size,
                                       const void *b, size_t b_size );


#ifdef __cplusplus
}
#endif

#endif /* MZDSK_QD_FS_H */
