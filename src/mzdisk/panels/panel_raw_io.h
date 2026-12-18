/**
 * @file panel_raw_io.h
 * @brief Raw I/O okno - export/import sektorů/bloků do/ze souboru.
 *
 * Nemodální okno otevírané z hexdump panelu tlačítky Get/Put.
 * Umožňuje export (Get) nebo import (Put) libovolného rozsahu
 * sektorů/bloků do/ze souboru s volitelnou inverzí (XOR 0xFF),
 * byte offsetem/počtem a file offsetem.
 *
 * Architektura panel-split:
 *   panel_raw_io.h/.c          - datový model a logika (čisté C)
 *   panel_raw_io_imgui.cpp     - ImGui rendering (C++)
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#ifndef MZDISK_PANEL_RAW_IO_H
#define MZDISK_PANEL_RAW_IO_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdbool.h>
#include <stdint.h>
#include "panels/panel_hexdump.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "config.h"
#include "media.h"


/**
 * @brief Počet snímků, po které se oknu Raw I/O po otevření vnucuje poloha (K20).
 *
 * Hodnota pro st_PANEL_RAW_IO_DATA::recenter_frames, kterou nastaví
 * panel_raw_io_open_from_hexdump(). Musí se rovnat UI_MODAL_RECENTER_FRAMES
 * (uikit `ui_table_tool.h`, hlídá static_assert v panel_raw_io_imgui.cpp);
 * vlastní makro proto, že čistá C logika uikit nevkládá.
 */
#define PANEL_RAW_IO_RECENTER_FRAMES 3


/**
 * @brief Akce Raw I/O operace.
 */
typedef enum en_RAW_IO_ACTION {
    RAW_IO_ACTION_GET = 0,  /**< Export z disku do souboru. */
    RAW_IO_ACTION_PUT,      /**< Import ze souboru na disk. */
} en_RAW_IO_ACTION;


/**
 * @brief Datový model Raw I/O okna.
 *
 * Obsahuje veškerý stav potřebný pro definici rozsahu
 * sektorů/bloků, cesty k souboru a UI stav (dialogy, chyby).
 *
 * @par Invarianty:
 * - V režimu HEXDUMP_ADDR_TRACK_SECTOR: sector_count >= 1.
 * - V režimu HEXDUMP_ADDR_BLOCK: block_count >= 1.
 * - start_sector je 1-based (sector ID).
 * - byte_count == 0 znamená "vše" (žádné omezení).
 */
typedef struct st_PANEL_RAW_IO_DATA {
    bool is_open;                               /**< Okno je otevřené. */
    en_RAW_IO_ACTION action;                    /**< Typ operace (Get/Put). */

    /* adresace */
    en_HEXDUMP_ADDR_MODE addr_mode;             /**< Režim adresování (T/S nebo Block). */
    en_HEXDUMP_SECTOR_ORDER sector_order;       /**< Pořadí procházení sektorů (ID/Phys). */

    /* T/S režim */
    uint16_t start_track;                       /**< Počáteční stopa. */
    uint16_t start_sector;                      /**< Počáteční sektor (1-based sector ID). */
    int32_t sector_count;                       /**< Počet sektorů k přenesení. */

    /* Block režim */
    st_HEXDUMP_BLOCK_CONFIG block_config;       /**< Konfigurace blokového adresování. */
    int32_t start_block;                        /**< Počáteční blok. */
    int32_t block_count;                        /**< Počet bloků k přenesení. */

    /* data */
    bool invert;                                /**< Invertovat data (XOR 0xFF). */
    int32_t byte_offset;                        /**< Offset dat od začátku prvního sektoru/bloku (bajty); smí přesáhnout do dalších sektorů. */
    int32_t byte_count;                         /**< Počet bajtů k přenesení (0 = vše). */

    /* soubor */
    char filepath[MZDISK_CONFIG_PATH_MAX];      /**< Cesta k souboru pro export/import. */
    int64_t file_offset;                        /**< Offset v souboru (byte). */
    bool put_whole_file;                        /**< Put režim: importovat celý soubor od file_offset;
                                                     pokrývá tolik sektorů, kolik je potřeba.
                                                     Při true se sector_count/block_count a byte_count
                                                     v UI ignorují a v execute_put se přepočítají
                                                     podle skutečné velikosti souboru. */

    /* UI stav */
    bool show_put_confirm;                      /**< Potvrzení Put (#44) je otevřené (`*open` modálu vrstvy dialogů). */
    bool show_get_confirm;                      /**< Dotaz na přepis existujícího souboru při Get je otevřený (`*open` modálu vrstvy dialogů). */
    char overwrite_ok[MZDISK_CONFIG_PATH_MAX];  /**< Cesta, jejíž přepis uživatel v tomto okně už potvrdil (souborový dialog, dotaz, předchozí Get); "" = žádná. */
    bool show_error;                            /**< Zobrazit chybovou hlášku. */
    char error_msg[512];                        /**< Text chybové hlášky, přeložený `_()` už při vzniku (obsahuje argumenty jako cestu a čísla stopy a sektoru; okno je krátkodobé, změna jazyka za běhu ho nepřeloží znovu, D6). */
    bool show_success;                          /**< Zobrazit zprávu o úspěchu. */
    char success_msg[256];                      /**< Text zprávy o úspěchu, přeložený při vzniku (ngettext podle počtu bajtů). */
    uint16_t max_track;                         /**< Maximální číslo stopy (z disku). */
    int recenter_frames;                        /**< Počítadlo snímků s vnucenou polohou okna
                                                     (mzdisk_dlg_place_next_window(), horní hrana
                                                     drží při změně výšky); nastaví
                                                     panel_raw_io_open_from_hexdump(), snižuje render. */
} st_PANEL_RAW_IO_DATA;


/**
 * @brief Inicializuje Raw I/O data na výchozí hodnoty.
 *
 * @param data Ukazatel na datový model.
 *
 * @pre data != NULL.
 * @post data je vynulovaný, sector_count=1, block_count=1.
 */
extern void panel_raw_io_init ( st_PANEL_RAW_IO_DATA *data );


/**
 * @brief Otevře Raw I/O okno s parametry z hexdumpu.
 *
 * Převezme aktuální pozici, režim adresování, blokovou konfiguraci
 * a inverzi z hexdump panelu. Nastaví is_open na true.
 *
 * @param data Ukazatel na Raw I/O datový model.
 * @param hd Ukazatel na hexdump datový model (zdrojové parametry).
 * @param action Typ operace (Get nebo Put).
 *
 * @pre data != NULL, hd != NULL.
 * @post data->is_open == true, parametry převzaté z hd,
 *       data->recenter_frames == PANEL_RAW_IO_RECENTER_FRAMES (okno se postaví nad okno session).
 */
extern void panel_raw_io_open_from_hexdump ( st_PANEL_RAW_IO_DATA *data,
                                              const st_PANEL_HEXDUMP_DATA *hd,
                                              en_RAW_IO_ACTION action );


/**
 * @brief Zohlední ruční změnu blokové konfigurace ve formuláři Raw I/O.
 *
 * Mapování bloků knihovnou CP/M (block_config.cpm_map, předvolba CP/M Blocks
 * na P-CP/M80 převzatá z Hexdumpu) platí jen pro generická pole předvolby;
 * když se počátek, první blok nebo počet sektorů na blok liší od předvolby
 * pro block_config.cpm_dpb, vypne cpm_map a Raw I/O dál adresuje lineárně
 * od počátku. Volá ji render po změně pole v oddílu Origin.
 *
 * @param data Datový model; NULL = nic.
 * @post block_config.cpm_map == false, pokud generická pole neodpovídají předvolbě.
 */
extern void panel_raw_io_block_config_edited ( st_PANEL_RAW_IO_DATA *data );


/**
 * @brief Provede Get (export) - čtení sektorů z disku do souboru.
 *
 * Na základě režimu adresování (T/S nebo Block) přepočítá startovní
 * pozici, iteruje přes sektory a zapisuje data do souboru. S block_config.cpm_map
 * (P-CP/M80, P-CP/M80 10x512) polohu každého sektoru počítá knihovna CP/M
 * (panel_hexdump_cpm_sector_at()), jinak se postupuje podle sector_order.
 * Respektuje byte_offset, byte_count, invert a file_offset. S file_offset 0
 * existující soubor nahradí celý, s větším do něj data vloží a zbytek nechá.
 *
 * @param data Datový model s parametry operace.
 * @param disc Otevřený disk.
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_DSK_ERROR při chybě.
 *
 * @pre data != NULL, disc != NULL a otevřený.
 * @post Při úspěchu: soubor na filepath obsahuje exportovaná data,
 *       data->show_success == true, data->success_msg je přeložený text
 *       (`ngettext("Exported %d byte to file", "Exported %d bytes to file", n)`).
 * @post Při chybě: data->show_error == true, data->error_msg naplněný
 *       textem přeloženým `_()` při vzniku.
 */
extern en_MZDSK_RES panel_raw_io_execute_get ( st_PANEL_RAW_IO_DATA *data,
                                                st_MZDSK_DISC *disc );


/**
 * @brief Zda se má Get před zápisem zeptat na přepis existujícího souboru.
 *
 * Ptá se, když Get soubor nahradí celý (file_offset 0), soubor existuje a uživatel jeho přepis v tomto okně ještě
 * nepotvrdil (data->overwrite_ok). Vložení na větší offset se neptá, stejně jako `mzdsk-raw get`.
 *
 * @param data Datový model; NULL = false.
 * @return true = zeptat se.
 */
extern bool panel_raw_io_get_needs_confirm ( const st_PANEL_RAW_IO_DATA *data );


/**
 * @brief Get, který nezapíše do souboru otevřeného v některém okně (RB7, bug 2026-12-17-003).
 *
 * @param data   Datový model s parametry operace; nesmí být NULL.
 * @param disc   Otevřený disk.
 * @param target Výsledek mzdisk_session_check_target() pro `data->filepath` těsně před voláním.
 * @return MZDSK_RES_INVALID_PARAM pro @p target jiný než MZDISK_TARGET_OK (soubor se nezmění,
 *         důvod je přeložený v `data->error_msg`), jinak výsledek panel_raw_io_execute_get().
 */
extern en_MZDSK_RES panel_raw_io_execute_get_checked ( st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc,
                                                       en_MZDISK_TARGET target );


/**
 * @brief Provede Put (import) - zápis dat ze souboru na disk.
 *
 * Na základě režimu adresování přepočítá startovní pozici,
 * iteruje přes sektory a čte data ze souboru na disk. Polohy sektorů
 * počítá stejně jako panel_raw_io_execute_get() (cpm_map: knihovna CP/M).
 * Respektuje byte_offset, byte_count, invert a file_offset.
 *
 * @param data Datový model s parametry operace.
 * @param disc Otevřený disk.
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_DSK_ERROR při chybě.
 *
 * @pre data != NULL, disc != NULL a otevřený.
 * @post Při úspěchu: sektory na disku obsahují importovaná data,
 *       data->show_success == true, data->success_msg je přeložený text
 *       (`ngettext("Imported %d byte from file", "Imported %d bytes from file", n)`,
 *       u prázdného souboru `_("Imported 0 bytes from file (empty)")`).
 * @post Při chybě: data->show_error == true, data->error_msg naplněný
 *       textem přeloženým `_()` při vzniku. Obraz v paměti (GUI) je beze
 *       změny, i když chyba přišla až po zápisu části sektorů.
 */
extern en_MZDSK_RES panel_raw_io_execute_put ( st_PANEL_RAW_IO_DATA *data,
                                                st_MZDSK_DISC *disc );


/**
 * @brief Vykreslí Raw I/O okno (ImGui rendering).
 *
 * Implementováno v panel_raw_io_imgui.cpp. Formulářové okno uikit
 * (`ui_window_begin`, ID `RawIOWin-<owner_id>`) se staví nad okno, ve
 * kterém se funkce volá (mzdisk_dlg_place_next_window() s
 * data->recenter_frames); volá se proto na konci rámu session.
 *
 * @param data Datový model Raw I/O okna.
 * @param disc Otevřený disk.
 * @param hd Data hexdump panelu sesterské session; po úspěšné Put operaci
 *           se na nich zavolá panel_hexdump_refresh(), aby hexview
 *           zobrazil aktuální obsah sektoru (neuloženou editaci nepřepíše,
 *           přepočet pak čeká přes refresh_pending). Může být NULL - pak
 *           se refresh přeskočí.
 * @param is_dirty Příznak neuložených změn (Put operace ho nastaví na true).
 * @param cfg Konfigurace aplikace (pro IGFD cesty).
 * @param owner_id Stabilní id vlastníka (session id) pro unikátní ImGui
 *                 window ID - nutné při multi-window, kdy víc sessions
 *                 může mít Raw I/O otevřený paralelně. 0 = ignorovat,
 *                 chovat se jako single-instance.
 * @param check Kontrola cíle Get proti otevřeným oknům (RB7); NULL = bez kontroly.
 */
extern void panel_raw_io_render ( st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc,
                                   st_PANEL_HEXDUMP_DATA *hd,
                                   bool *is_dirty, st_MZDISK_CONFIG *cfg,
                                   uint64_t owner_id, mzdisk_target_check_cb check );


#ifdef __cplusplus
}
#endif

#endif /* MZDISK_PANEL_RAW_IO_H */
