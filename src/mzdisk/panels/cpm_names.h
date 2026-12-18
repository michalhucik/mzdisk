/**
 * @file cpm_names.h
 * @brief Jména souborů CP/M v GUI: sanitizace a skládání "NAME.EXT" sdílené adresářem CP/M a Block Map.
 *
 * Neutrální modul bez závislosti na ImGui a bez vazby na konkrétní panel.
 * Volá ho panel_cpm.c (adresář CP/M) i panel_map.c (model Block Map), aby
 * klíč souboru mapy (st_PANEL_MAP_FILE_KEY::name) a jméno v adresáři byly
 * shodné; panel_cpm_reveal() je porovnává přes strcmp. Dřív žily funkce
 * v panel_map.c jako panel_map_cpm_sanitize() a panel_map_cpm_key_name()
 * a panel_cpm.c kvůli nim includoval panel_map.h (nález M4 finálního review D4).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_CPM_NAMES_H
#define MZDISK_CPM_NAMES_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stddef.h>
#include "libs/mzdsk_cpm/mzdsk_cpm.h"


/**
 * @brief Sanitizuje jméno a příponu souboru CP/M: znaky mimo 0x20-0x7E nahradí mezerou.
 *
 * Jediné místo sanitizace jmen CP/M v GUI: volá ho panel_cpm_load() i model
 * mapy (panel_map_load()), aby klíč souboru mapy a jméno v adresáři panelu
 * CP/M byly shodné. Knihovna (mzdsk_cpm_read_directory_ex()) už maskuje bit 7.
 *
 * @param file Soubor z mzdsk_cpm_read_directory_ex(); NULL = nic.
 * @post filename a extension obsahují jen znaky 0x20-0x7E (délka beze změny).
 */
extern void cpm_names_sanitize ( st_MZDSK_CPM_FILE_INFO_EX *file );


/**
 * @brief Složí jméno souboru CP/M "NAME.EXT" (bez tečky při prázdné příponě).
 *
 * Tvar klíče souboru mapy CP/M (st_PANEL_MAP_FILE_KEY::name) i jména,
 * podle kterého panel CP/M filtruje a hledá soubor v panel_cpm_reveal().
 *
 * @param file Soubor (po cpm_names_sanitize()); NULL = prázdný řetězec.
 * @param buf  Výstupní buffer, vždy ukončený nulou (při size > 0); NULL = nic.
 * @param size Velikost bufferu (stačí 13; delší jméno se zkrátí); 0 = nic.
 */
extern void cpm_names_key_name ( const st_MZDSK_CPM_FILE_INFO_EX *file, char *buf, size_t size );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_CPM_NAMES_H */
