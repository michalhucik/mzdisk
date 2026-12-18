/**
 * @file   mzdsk_ipldisk.h
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Veřejné API knihovny mzdsk_ipldisk - souborový systém FSMZ (MZ-BASIC disk).
 *
 * Knihovna implementuje nízkoúrovňové operace nad souborovým systémem FSMZ,
 * který používají počítače Sharp MZ-800 s diskovým BASICem a programem IPLDISK.
 *
 * Disk má jednotný fyzický formát: 16 sektorů po 256 bajtech na stopu.
 * Logický formát používá alokační bloky, kde jeden blok odpovídá jednomu
 * fyzickému sektoru. Číslování alokačních bloků začíná na stopě 1, sektoru 1.
 *
 * Struktura disku:
 * - Alokační blok 0: bootstrap (IPLPRO) hlavička
 * - Alokační bloky 1-14: volné nebo krátký bootstrap loader
 * - Alokační blok 15: informace o disku (DINFO) s bitmapou alokace
 * - Alokační bloky 16-23 (resp. 16-31 u IPLDISK): adresář
 * - Od bloku "farea" (typicky 48): souborová data
 *
 * IPLDISK rozšiřuje adresář na 16 sektorů (bloky 16-31),
 * čímž zvyšuje maximální počet položek ze 63 na 127.
 *
 * Port z fstool/fsmz. Interní FSMZ_ prefixy zachovány.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 *
 * Copyright (C) 2015-2026 Michal Hucik <hucik@ordoz.com>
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


#ifndef MZDSK_IPLDISK_H
#define MZDSK_IPLDISK_H

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

#include "libs/dsk/dsk.h"
#include "libs/mzdsk_global/mzdsk_global.h"


    /* =====================================================================
     * Konstanty formátu FSMZ
     * ===================================================================== */

    /** @brief Kódovaná velikost FSMZ sektoru pro DSK vrstvu (256 bajtů). */
#define FSMZ_DSK_SECTOR_SSIZE DSK_SECTOR_SIZE_256

    /** @brief Velikost jednoho FSMZ sektoru (alokačního bloku) v bajtech. */
#define FSMZ_SECTOR_SIZE 0x0100

    /** @brief Počet sektorů na jedné stopě FSMZ disku. */
#define FSMZ_SECTORS_ON_TRACK 16

    /** @brief Číslo alokačního bloku obsahujícího IPLPRO hlavičku. */
#define FSMZ_ALOCBLOCK_IPLPRO   0

    /** @brief Číslo alokačního bloku obsahujícího informace o disku (DINFO). */
#define FSMZ_ALOCBLOCK_DINFO    15

    /** @brief Číslo prvního alokačního bloku adresáře. */
#define FSMZ_ALOCBLOCK_DIR      16

    /** @brief Počet položek adresáře v jednom alokačním bloku (256 / 32 = 8). */
#define FSMZ_DIRITEMS_PER_BLOCK 8

    /** @brief Délka jména souboru v IPLPRO bloku (kratší než standardní MZF). */
#define FSMZ_IPLFNAME_LENGTH  13

    /** @brief Délka jména souboru v adresáři (standardní MZF délka). */
#define FSMZ_FNAME_LENGTH  17

    /** @brief Délka komentáře v IPLPRO bloku. */
#define FSMZ_IPLCMNT_LENGTH  224

    /** @brief Terminátorový bajt jména souboru (CR). */
#define FSMZ_FNAME_TERMINATOR 0x0d

    /** @brief Výchozí číslo alokačního bloku začátku souborové oblasti (farea). */
#define FSMZ_DEFAULT_FAREA_BLOCK  0x30

    /** @brief Velikost bitmapy souborové oblasti v DINFO bloku. */
#define FSMZ_FAREA_BITMAP_SIZE  250

    /**
     * @brief Maximální počet položek adresáře pro standardní MZ-800 Disc BASIC.
     *
     * Adresář zabírá 8 sektorů (bloky 16-23), první položka (32 bajtů) je
     * rezervovaná, takže zbývá 63 použitelných položek.
     */
#define FSMZ_MAX_DIR_ITEMS 63

    /**
     * @brief Maximální počet položek adresáře pro IPLDISK.
     *
     * IPLDISK rozšiřuje adresář na 16 sektorů (bloky 16-31), čímž
     * zvyšuje kapacitu na 127 položek. Tento rozšířený adresář je
     * z BASICu čitelný pouze z části.
     */
#define FSMZ_IPLDISK_MAX_DIR_ITEMS 127

    /** @brief Hodnota pro resetování bitu v DINFO bitmapě (blok volný). */
#define FSMZ_DINFO_BITMAP_RESET     0

    /** @brief Hodnota pro nastavení bitu v DINFO bitmapě (blok obsazený). */
#define FSMZ_DINFO_BITMAP_SET       1

    /** @brief Hodnota volume_number pro bootovatelný (master) disk. */
#define FSMZ_DINFO_MASTER   0

    /** @brief Hodnota volume_number pro nebootovatelný (slave) disk. */
#define FSMZ_DINFO_SLAVE   1

    /**
     * @brief ftype datového souboru BASICu se sekvenčním přístupem (BSD, `WOPEN#`).
     *
     * Soubor je řetěz bloků: v každém bloku FSMZ_CHAIN_DATA_SIZE bajtů dat
     * a v posledních 2 B (LE) číslo dalšího bloku, 0 = konec. Pole fsize je
     * délka dat bez odkazů, bloků je floor(fsize / 254) + 1. Změřeno
     * v emulátoru v disketovém BASICu K&P V1.5A a Sharp MZ-2Z046 V1.0A
     * (bug 2026-12-11-002, KB fsmz-mrs-format.md); na HW neověřeno.
     */
#define FSMZ_FTYPE_BSD   0x03

    /**
     * @brief ftype datového souboru BASICu s náhodným přístupem (BRD, `XOPEN#`).
     *
     * Pole block ukazuje na indexový blok: 128 položek po 2 B (LE), položka i
     * je první blok úseku FSMZ_INDEX_SEGMENT_BLOCKS souvislých bloků se
     * záznamy i * 128 + 1 až (i + 1) * 128 (záznam 32 B). Pole fsize je nejvyšší
     * číslo záznamu; BASIC alokuje úseky 0 až (fsize - 1) / 128, ostatní
     * položky indexu jsou nulové. Zdroj měření jako u FSMZ_FTYPE_BSD.
     */
#define FSMZ_FTYPE_BRD   0x04

    /** @brief Počet datových bajtů v bloku řetězu souboru FSMZ_FTYPE_BSD (zbylé 2 B jsou odkaz). */
#define FSMZ_CHAIN_DATA_SIZE   254

    /** @brief Počet souvislých bloků jednoho úseku souboru FSMZ_FTYPE_BRD. */
#define FSMZ_INDEX_SEGMENT_BLOCKS   16

    /** @brief Počet záznamů v jednom úseku souboru FSMZ_FTYPE_BRD (16 x 256 B / 32 B). */
#define FSMZ_INDEX_RECORDS_PER_SEGMENT   128

    /** @brief Počet položek indexového bloku souboru FSMZ_FTYPE_BRD (256 B / 2 B). */
#define FSMZ_INDEX_ENTRIES   ( FSMZ_SECTOR_SIZE / 2 )

    /**
     * @brief Nejvyšší počet bloků jednoho souboru, který vrátí fsmz_file_blocks().
     *
     * Index a plně obsazený index souboru FSMZ_FTYPE_BRD (1 + 128 x 16 bloků);
     * řetěz (nejvýš 65535 / 254 + 1) i souvislý soubor (nejvýš 256) jsou menší.
     */
#define FSMZ_FILE_BLOCKS_MAX   ( 1 + FSMZ_INDEX_ENTRIES * FSMZ_INDEX_SEGMENT_BLOCKS )

    /**
     * @brief Nejvyšší počet bloků v seznamu jednoho souboru v rozpisu st_FSMZ_DIR_BLOCKS.
     *
     * Sjednocení tvaru (nejvýš FSMZ_FILE_BLOCKS_MAX) a souvislého úseku (nejvýš 256 bloků).
     */
#define FSMZ_DIR_BLOCKS_ITEM_MAX   ( FSMZ_FILE_BLOCKS_MAX + 256 )

    /** @brief Nejvyšší počet bloků řetězu souboru FSMZ_FTYPE_BSD (65535 / 254 + 1). */
#define FSMZ_CHAIN_BLOCKS_MAX   ( 0xFFFF / FSMZ_CHAIN_DATA_SIZE + 1 )

    /** @brief Počet možných čísel bloků (uint16_t), velikost pole st_FSMZ_DIR_BLOCKS::claims. */
#define FSMZ_BLOCK_NUMBERS   0x10000

    /** @brief Délka záznamu souboru FSMZ_FTYPE_BRD v bajtech (KB fsmz-mrs-format.md). */
#define FSMZ_RECORD_SIZE   32

    /** @brief Výplň nezapsaného záznamu souboru FSMZ_FTYPE_BRD (mezera, KB fsmz-mrs-format.md). */
#define FSMZ_RECORD_FILL   0x20

    /** @brief Nejvyšší počet záznamů souboru FSMZ_FTYPE_BRD (128 položek indexu x 128 záznamů). */
#define FSMZ_RECORDS_MAX   ( FSMZ_INDEX_ENTRIES * FSMZ_INDEX_RECORDS_PER_SEGMENT )

    /**
     * @brief Nejvyšší délka dat souboru v bajtech pro fsmz_read_file_data() a fsmz_write_file_ex().
     *
     * Soubor FSMZ_FTYPE_BRD s FSMZ_RECORDS_MAX záznamy (512 KiB); ostatní
     * rozložení mají nejvýš 65535 B (pole fsize).
     */
#define FSMZ_FILE_DATA_MAX   ( (uint32_t) FSMZ_RECORDS_MAX * FSMZ_RECORD_SIZE )

    /**
     * @brief Rozložení bloků souboru na disku, jak ho určila fsmz_file_blocks().
     */
    typedef enum en_FSMZ_FILE_LAYOUT {
        FSMZ_FILE_LAYOUT_CONTIGUOUS = 0, /**< Souvislý úsek fsmz_blocks_from_size(fsize) bloků od pole block. */
        FSMZ_FILE_LAYOUT_CHAIN,          /**< Řetěz bloků s odkazy (FSMZ_FTYPE_BSD). */
        FSMZ_FILE_LAYOUT_INDEXED,        /**< Indexový blok a úseky po 16 blocích (FSMZ_FTYPE_BRD). */
    } en_FSMZ_FILE_LAYOUT;


    /**
     * @brief Jistota rozložení souboru v rozpisu st_FSMZ_DIR_BLOCKS.
     */
    typedef enum en_FSMZ_DIR_BLOCKS_STATE {
        FSMZ_DIR_BLOCKS_SURE = 0,       /**< Souvislý typ, neplatný tvar, nebo řetěz/index bez konfliktu; list = to rozložení. */
        FSMZ_DIR_BLOCKS_DEMOTED,        /**< Řetěz/index koliduje, souvislý úsek je čistý, v bitmapě celý obsazený a s žádným jiným takovým kandidátem soubor nekoliduje: soubor vložený souvisle se zastaralými odkazy; list = souvislý úsek. */
        FSMZ_DIR_BLOCKS_UNCERTAIN,      /**< Řetěz/index koliduje a rozhodnout nejde; list = tvar, za ním bloky souvislého úseku mimo tvar. */
        FSMZ_DIR_BLOCKS_UNREADABLE,     /**< Soubor 03h/04h, jehož blok nešel přečíst; list = souvislý úsek, skutečné bloky neznámé. */
    } en_FSMZ_DIR_BLOCKS_STATE;


    /**
     * @brief Obsazení bloků jedním souborem v rozpisu st_FSMZ_DIR_BLOCKS.
     *
     * @invariant list má count <= FSMZ_DIR_BLOCKS_ITEM_MAX prvků, všechny < FSMZ_BLOCK_NUMBERS, bez opakování.
     * @invariant shape_valid == 1 právě když fsmz_file_blocks() vrátila řetěz nebo index.
     */
    typedef struct st_FSMZ_DIR_BLOCKS_ITEM {
        uint8_t position;                           /**< Pozice položky v adresáři (1 až fsmz_dir_items), pro fsmz_read_dirblock_with_diritem_position() */
        uint8_t ftype;                              /**< ftype položky */
        uint16_t fsize;                             /**< fsize položky */
        uint16_t block;                             /**< block položky */
        uint8_t shape_valid;                        /**< 1 = řetěz nebo index prošel kontrolou tvaru */
        en_FSMZ_FILE_LAYOUT layout;                 /**< Rozložení z fsmz_file_blocks() (tvar, nebo souvislý úsek) */
        en_FSMZ_DIR_BLOCKS_STATE state;             /**< Jistota rozložení a význam list */
        uint16_t count;                             /**< Počet bloků v list */
        uint16_t *list;                             /**< Bloky, které soubor může zabírat (podle state); vlastní je rozpis, uvolní fsmz_dir_blocks_free() */
        uint16_t shape_count;                       /**< Počet bloků v shape (0, pokud shape_valid == 0) */
        uint16_t *shape;                            /**< Ověřený řetěz nebo index a úseky bez ohledu na state (NULL, pokud shape_valid == 0); vlastní je rozpis */
    } st_FSMZ_DIR_BLOCKS_ITEM;


    /**
     * @brief Rozpis obsazení bloků všemi soubory adresáře a bootstrapem.
     *
     * Vytvoří ho fsmz_dir_blocks_build(), uvolní fsmz_dir_blocks_free().
     *
     * @invariant claims[b] = počet seznamů list (a bootstrapu), které obsahují blok b.
     * @invariant items[0 .. items_count - 1] jsou platné položky adresáře v pořadí adresáře;
     *            jejich state nezávisí na tomto pořadí.
     */
    typedef struct st_FSMZ_DIR_BLOCKS {
        uint16_t first_block;                       /**< Nejnižší platný blok dat použitý při kontrole tvaru */
        uint16_t last_block;                        /**< Nejvyšší platný blok použitý při kontrole tvaru */
        uint8_t items_count;                        /**< Počet platných položek v items */
        uint8_t unreadable_count;                   /**< Počet položek se state FSMZ_DIR_BLOCKS_UNREADABLE */
        st_FSMZ_DIR_BLOCKS_ITEM items [ FSMZ_IPLDISK_MAX_DIR_ITEMS ]; /**< Soubory adresáře (ftype != 0) */
        uint16_t boot_block;                        /**< První blok bootstrapu ve FAREA */
        uint16_t boot_count;                        /**< Počet bloků bootstrapu ve FAREA (0 = žádný) */
        uint8_t *claims;                            /**< FSMZ_BLOCK_NUMBERS počítadel obsazení bloku (heap) */
    } st_FSMZ_DIR_BLOCKS;


    /* =====================================================================
     * Datové struktury
     * ===================================================================== */

    /**
     * @brief Sektor popisující bootstrap (IPLPRO) - alokační blok 0.
     *
     * Obsahuje hlavičku bootstrap programu s typem souboru (vždy 0x03),
     * klíčovým slovem "IPLPRO", jménem, adresami a číslem počátečního
     * alokačního bloku tělesa bootstrap programu.
     *
     * @note Jméno souboru (fname) je kratší než standardní MZF jméno -
     *       má pouze FSMZ_IPLFNAME_LENGTH (13) bajtů, zakončeno 0x0d.
     *
     * @invariant ftype musí být vždy 0x03.
     * @invariant iplpro musí obsahovat "IPLPRO" (6 bajtů).
     */
    typedef struct st_FSMZ_IPLPRO_BLOCK {
        uint8_t ftype;                              /**< Typ souboru - vždy 0x03 */
        uint8_t iplpro[6];                          /**< Klíčové slovo "IPLPRO" */
        uint8_t fname [ FSMZ_IPLFNAME_LENGTH ];     /**< Jméno bootstrap programu, zakončeno 0x0d */
        uint16_t fsize;                             /**< Velikost bootstrap programu v bajtech */
        uint16_t fstrt;                             /**< Startovací adresa v paměti Z80 */
        uint16_t fexec;                             /**< Spouštěcí adresa v paměti Z80 */
        uint8_t unused[4];                          /**< Rezervované bajty (0x00) */
        uint16_t block;                             /**< Počáteční alokační blok bootstrap programu */
        uint8_t cmnt[FSMZ_IPLCMNT_LENGTH];          /**< Komentář - některé diskety ho obsahují, jinak nepoužito */
    } st_FSMZ_IPLPRO_BLOCK;


    /**
     * @brief Sektor s informacemi o disku (DINFO) - alokační blok 15.
     *
     * Obsahuje číslo svazku (volume), začátek souborové oblasti (farea),
     * počet obsazených bloků, celkový počet bloků a bitmapu alokace.
     *
     * Bitmapa nepopisuje bloky od začátku disku, ale začíná až od bloku
     * definovaného hodnotou farea. Maximální velikost souborové oblasti
     * je tedy 250 * 8 = 2000 alokačních bloků.
     *
     * @invariant used <= blocks
     * @invariant farea >= FSMZ_ALOCBLOCK_DIR + 8 (minimálně za adresářem)
     */
    typedef struct st_FSMZ_DINFO_BLOCK {
        uint8_t volume_number;                      /**< Master = 0 (bootovatelný), slave > 0 */
        uint8_t farea;                              /**< Alokační blok začátku souborové oblasti (typicky 0x30) */
        uint16_t used;                              /**< Počet obsazených bloků na celém disku */
        uint16_t blocks;                            /**< Celkový počet bloků na disku - 1 */
        uint8_t map[FSMZ_FAREA_BITMAP_SIZE];        /**< Bitmapa souborové oblasti - obsazený blok = 1 */
    } st_FSMZ_DINFO_BLOCK;


    /**
     * @brief Položka adresáře FSMZ (32 bajtů).
     *
     * Každá položka popisuje jeden soubor na disku. Pokud je ftype == 0x00,
     * položka se považuje za smazanou.
     *
     * Souborové typy:
     * - 0x00: smazaná položka
     * - 0x01: binární program v nativním tvaru
     * - 0x02: bootstrap
     * - 0x03: BASIC data
     * - 0x05: BASIC program
     *
     * @invariant Jméno souboru je zakončeno 0x0d.
     * @invariant sizeof(st_FSMZ_DIR_ITEM) == 32
     */
    typedef struct st_FSMZ_DIR_ITEM {
        uint8_t ftype;                              /**< Souborový typ (0x00 = smazaná položka) */
        uint8_t fname [ FSMZ_FNAME_LENGTH ];        /**< Jméno souboru, zakončeno 0x0d */
        uint8_t locked;                             /**< Příznak uzamčení souboru */
        uint8_t unused1;                            /**< Rezervovaný bajt */
        uint16_t fsize;                             /**< Velikost souboru v bajtech */
        uint16_t fstrt;                             /**< Startovací adresa v paměti Z80 */
        uint16_t fexec;                             /**< Spouštěcí adresa v paměti Z80 */
        uint8_t unused2[4];                         /**< Rezervované bajty */
        uint16_t block;                             /**< Počáteční alokační blok dat souboru */
    } st_FSMZ_DIR_ITEM;


    /**
     * @brief Jeden sektor (blok) adresáře (256 bajtů).
     *
     * Obsahuje FSMZ_DIRITEMS_PER_BLOCK (8) položek adresáře.
     *
     * Adresář zabírá alokační bloky 16-23 (standardní BASIC) nebo
     * 16-31 (IPLDISK rozšířený formát).
     */
    typedef struct st_FSMZ_DIR_BLOCK {
        st_FSMZ_DIR_ITEM item [ FSMZ_DIRITEMS_PER_BLOCK ]; /**< Pole položek adresáře */
    } st_FSMZ_DIR_BLOCK;


    /**
     * @brief Struktura pro sekvenční čtení adresáře.
     *
     * Udržuje aktuální pozici v adresáři a ukazatel na načtený blok.
     * Používá se při iteraci přes položky adresáře.
     *
     * @note Ukazatel dir_bl typicky ukazuje do cache bufferu disku
     *       (disc->cache), takže jeho platnost závisí na tom, zda
     *       nedošlo k přečtení jiného sektoru.
     */
    typedef struct st_FSMZ_DIR {
        int8_t position;                            /**< Aktuální pozice v adresáři (index položky) */
        st_FSMZ_DIR_BLOCK *dir_bl;                  /**< Ukazatel na aktuálně načtený blok adresáře */
    } st_FSMZ_DIR;


    /**
     * @brief Směr I/O operace nad alokačním blokem.
     */
    typedef enum en_FSMZ_IOOP {
        FSMZ_IOOP_READ = (uint8_t) 0,              /**< Operace čtení */
        FSMZ_IOOP_WRITE = (uint8_t) 1,              /**< Operace zápisu */
    } en_FSMZ_IOOP;


    /* =====================================================================
     * Veřejné funkce
     * ===================================================================== */

    /**
     * @brief Přepočet FSMZ alokačního bloku na logickou stopu a fyzický sektor.
     *
     * FSMZ formát používá obrácenou logiku stran - liché logické stopy
     * se mapují na sudé fyzické a naopak. Stopa je v horním bajtu
     * výsledku, sektor ve spodním.
     *
     * @param block Číslo alokačního bloku.
     * @return Horní bajt = stopa, spodní bajt = sektor (1-based).
     */
    extern uint16_t fsmz_block2trsec ( uint16_t block );

    /**
     * @brief Přepočet stopy a sektoru na číslo alokačního bloku.
     *
     * @param track Číslo stopy.
     * @param sector Číslo sektoru (1-based).
     * @return Číslo alokačního bloku.
     */
    extern uint16_t fsmz_trsec2block ( uint8_t track, uint8_t sector );

    /**
     * @brief Přečte nebo zapíše jeden FSMZ alokační blok.
     *
     * Interně převede číslo bloku na stopu/sektor a zavolá
     * mzdsk_disc_read_sector_sized() resp. mzdsk_disc_write_sector_sized(); sektor jiné
     * velikosti než FSMZ_SECTOR_SIZE je chyba.
     *
     * @param ioop Směr operace (FSMZ_IOOP_READ nebo FSMZ_IOOP_WRITE).
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param block Číslo alokačního bloku.
     * @param dma Datový buffer (min. FSMZ_SECTOR_SIZE bajtů).
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_rw_block ( en_FSMZ_IOOP ioop, st_MZDSK_DISC *disc, uint16_t block, void* dma );

    /**
     * @brief Makro pro čtení jednoho alokačního bloku.
     * @param disc Ukazatel na diskovou strukturu.
     * @param block Číslo alokačního bloku.
     * @param dma Cílový buffer.
     */
#define fsmz_read_block( disc, block, dma) fsmz_rw_block ( FSMZ_IOOP_READ, disc, block, dma )

    /**
     * @brief Makro pro zápis jednoho alokačního bloku.
     * @param disc Ukazatel na diskovou strukturu.
     * @param block Číslo alokačního bloku.
     * @param dma Zdrojový buffer.
     */
#define fsmz_write_block( disc, block, dma) fsmz_rw_block ( FSMZ_IOOP_WRITE, disc, block, dma )

    /**
     * @brief Přečte IPLPRO blok (alokační blok 0) a provede endianity korekci.
     *
     * Vícebajtová pole (fsize, fstrt, fexec, block) se automaticky
     * konvertují z little-endian na nativní byte order hostitele.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param iplpro Výstupní buffer pro IPLPRO blok.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_read_iplpro ( st_MZDSK_DISC *disc, st_FSMZ_IPLPRO_BLOCK *iplpro );

    /**
     * @brief Zapíše IPLPRO blok do alokačního bloku 0 s endianity korekcí.
     *
     * Vstupní data se před zápisem konvertují do little-endian,
     * vstupní struktura se nemodifikuje (kopíruje se interně).
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param iplpro Ukazatel na IPLPRO blok k zápisu.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fs_mz_write_iplpro ( st_MZDSK_DISC *disc, st_FSMZ_IPLPRO_BLOCK *iplpro );

    /**
     * @brief Přečte DINFO blok (alokační blok 15) a provede endianity korekci.
     *
     * Vícebajtová pole (used, blocks) se automaticky konvertují
     * z little-endian na nativní byte order hostitele.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param dinfo Výstupní buffer pro DINFO blok.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_read_dinfo ( st_MZDSK_DISC *disc, st_FSMZ_DINFO_BLOCK *dinfo );

    /**
     * @brief Zapíše DINFO blok do alokačního bloku 15 s endianity korekcí.
     *
     * Vstupní data se před zápisem konvertují do little-endian,
     * vstupní struktura se nemodifikuje (kopíruje se interně).
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param dinfo Ukazatel na DINFO blok k zápisu.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_write_dinfo ( st_MZDSK_DISC *disc, st_FSMZ_DINFO_BLOCK *dinfo );

    /**
     * @brief Otevře adresář - načte první blok (alokační blok 16).
     *
     * Nastaví pozici na 1 (přeskočí rezervovanou první položku)
     * a načte první blok adresáře do disc->cache.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param dir Výstupní struktura adresáře.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_open_dir ( st_MZDSK_DISC *disc, st_FSMZ_DIR * dir );

    /**
     * @brief Načte blok adresáře obsahující zadanou pozici položky.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param dir Struktura adresáře (bude aktualizována).
     * @param dir_position Index položky adresáře.
     * @param fsmz_dir_items Maximální počet položek adresáře (63 nebo 127).
     * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_FILE_NFND pokud pozice
     *         přesahuje limit, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_read_dirblock_with_diritem_position ( st_MZDSK_DISC *disc, st_FSMZ_DIR *dir, uint8_t dir_position, uint8_t fsmz_dir_items );

    /**
     * @brief Sekvenční čtení další položky adresáře.
     *
     * Při dosažení hranice alokačního bloku automaticky načte další blok.
     * Pozice v dir se po každém volání inkrementuje.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param dir Struktura adresáře (pozice se inkrementuje).
     * @param fsmz_dir_items Maximální počet položek adresáře (63 nebo 127).
     * @param[out] res Výstupní chybový kód: MZDSK_RES_OK = OK,
     *                 MZDSK_RES_FILE_NFND = konec adresáře, záporné = chyba.
     * @return Ukazatel na položku adresáře, nebo NULL při chybě/konci.
     *
     * @warning Vrácený ukazatel směřuje do disc->cache a platí pouze
     *          do dalšího čtení sektoru.
     */
    extern st_FSMZ_DIR_ITEM* fsmz_read_dir ( st_MZDSK_DISC *disc, st_FSMZ_DIR *dir, uint8_t fsmz_dir_items, en_MZDSK_RES *res );

    /**
     * @brief Zapíše aktuální blok adresáře zpět na disk.
     *
     * Blok je určen pozicí v dir. Provede endianity korekci.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param dir Struktura adresáře s aktuální pozicí.
     * @param fsmz_dir_items Maximální počet položek adresáře.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_write_dirblock ( st_MZDSK_DISC *disc, st_FSMZ_DIR *dir, uint8_t fsmz_dir_items );

    /**
     * @brief Uloží jednu položku adresáře na zadanou pozici.
     *
     * Načte příslušný blok adresáře, nahradí položku na pozici
     * a blok zapíše zpět.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param diritem Položka adresáře k uložení.
     * @param diritem_position Pozice v adresáři (1-63 resp. 1-127).
     * @param fsmz_dir_items Maximální počet položek adresáře.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_save_diritem_to_position ( st_MZDSK_DISC *disc, st_FSMZ_DIR_ITEM *diritem, uint8_t diritem_position, uint8_t fsmz_dir_items );

    /**
     * @brief Kontinuální čtení řady po sobě jdoucích alokačních bloků.
     *
     * Čte 'size' bajtů počínaje alokačním blokem 'block'. Pokud 'size'
     * není násobkem FSMZ_SECTOR_SIZE, poslední blok se čte přes cache.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param block Číslo počátečního alokačního bloku.
     * @param size Počet bajtů ke čtení.
     * @param dst Cílový buffer.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_read_blocks ( st_MZDSK_DISC *disc, uint16_t block, uint16_t size, void *dst );

    /**
     * @brief Kontinuální zápis řady po sobě jdoucích alokačních bloků.
     *
     * Zapisuje 'size' bajtů počínaje alokačním blokem 'block'. Pokud 'size'
     * není násobkem FSMZ_SECTOR_SIZE, poslední blok se doplní nulami.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param block Číslo počátečního alokačního bloku.
     * @param size Počet bajtů k zápisu.
     * @param src Zdrojový buffer.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_write_blocks ( st_MZDSK_DISC *disc, uint16_t block, uint16_t size, void *src );

    /**
     * @brief Vyhledá soubor v adresáři podle jména v Sharp MZ ASCII.
     *
     * Prohledá adresář sekvenčně od začátku. Porovnává jména pomocí
     * mzdsk_mzstrcmp. Ignoruje smazané položky (ftype == 0).
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param mz_fname Jméno souboru v Sharp MZ ASCII (zakončeno 0x0d).
     * @param dir_cache Struktura adresáře pro cachování (může být NULL - použije se lokální).
     * @param fsmz_dir_items Maximální počet položek adresáře (63 nebo 127).
     * @param[out] res Výstupní chybový kód: MZDSK_RES_OK = nalezeno,
     *                 MZDSK_RES_FILE_NFND = nenalezeno, záporné = chyba.
     * @return Ukazatel na nalezenou položku adresáře, nebo NULL.
     *
     * @warning Vrácený ukazatel směřuje do disc->cache.
     */
    extern st_FSMZ_DIR_ITEM* fsmz_search_file ( st_MZDSK_DISC *disc, uint8_t *mz_fname, st_FSMZ_DIR *dir_cache, uint8_t fsmz_dir_items, en_MZDSK_RES *res );

    /**
     * @brief Vypočítá velikost v bajtech z počtu alokačních bloků.
     *
     * @param blocks Počet alokačních bloků.
     * @return Velikost v bajtech (blocks * FSMZ_SECTOR_SIZE).
     */
    extern uint32_t fsmz_size_from_blocks ( uint16_t blocks );

    /**
     * @brief Vypočítá počet potřebných alokačních bloků pro zadanou velikost.
     *
     * Zaokrouhluje nahoru - pokud size není násobkem FSMZ_SECTOR_SIZE,
     * přidá jeden blok navíc.
     *
     * @param size Velikost v bajtech.
     * @return Počet potřebných alokačních bloků.
     */
    extern uint16_t fsmz_blocks_from_size ( uint32_t size );

    /**
     * @brief Vypíše bloky, které soubor skutečně zabírá, podle jeho rozložení.
     *
     * Soubor FSMZ_FTYPE_BSD se bere jako řetěz a FSMZ_FTYPE_BRD jako index
     * s úseky jen tehdy, když na disku projde přísnou kontrolou tvaru, který
     * zapisuje BASIC:
     * - řetěz: právě floor(fsize / 254) + 1 bloků, každý v rozsahu
     *   first_block až last_block, bez opakování, poslední odkaz 0;
     * - index: indexový blok v rozsahu, položky 0 až (fsize - 1) / 128
     *   nenulové s úsekem celým v rozsahu, bez překryvu s indexem ani mezi
     *   sebou, ostatní položky nulové, fsize nejvýš 128 x 128.
     *
     * Jinak (jiný ftype, nebo kontrola neprošla, např. soubor 03h vložený
     * souvisle nástrojem bez odkazů) vrátí souvislý úsek
     * fsmz_blocks_from_size(fsize) bloků od block, stejně jako dřívější
     * výpočet; souvislý úsek se proti rozsahu nekontroluje. Přísná kontrola
     * brání tomu, aby se náhodná data souvislého souboru vyložila jako
     * odkazy na bloky jiných souborů.
     *
     * Čte bloky do vlastního lokálního bufferu, disc->cache nemění, takže
     * ji lze volat i během průchodu adresářem (fsmz_read_dir drží blok
     * adresáře v disc->cache).
     *
     * @param disc Otevřený disk. Nesmí být NULL.
     * @param ftype Typ souboru z adresářové položky.
     * @param fsize Pole fsize z adresářové položky.
     * @param block Pole block z adresářové položky.
     * @param first_block Nejnižší platný blok dat (obvykle DINFO farea).
     * @param last_block Nejvyšší platný blok (fsmz_last_usable_block(), u repair DINFO blocks z geometrie).
     * @param[out] list Výstupní pole čísel bloků; pořadí: řetěz v pořadí odkazů,
     *                  index a pak úseky podle položek, souvislý vzestupně.
     * @param list_max Kapacita pole list (FSMZ_FILE_BLOCKS_MAX stačí vždy).
     * @param[out] count Počet bloků v list. Nesmí být NULL.
     * @param[out] layout Zjištěné rozložení; smí být NULL.
     * @return MZDSK_RES_OK; MZDSK_RES_BUFFER_SMALL, když se seznam do list
     *         nevejde (obsah list a count je pak nedefinovaný);
     *         MZDSK_RES_INVALID_PARAM pro NULL disc, list nebo count;
     *         chybu čtení sektoru (pak se nic nevrací).
     */
    extern en_MZDSK_RES fsmz_file_blocks ( st_MZDSK_DISC *disc, uint8_t ftype, uint16_t fsize, uint16_t block,
                                           uint16_t first_block, uint16_t last_block,
                                           uint16_t *list, uint16_t list_max, uint16_t *count,
                                           en_FSMZ_FILE_LAYOUT *layout );

    /**
     * @brief Vytvoří rozpis obsazení bloků všemi soubory adresáře s vyřešením konfliktů.
     *
     * Každý soubor dostane rozložení z fsmz_file_blocks(); chyba čtení bloku
     * při zkoumání tvaru dá state FSMZ_DIR_BLOCKS_UNREADABLE a souvislý úsek.
     * Konflikty se rozhodují v jednom průchodu proti pevnému referenčnímu
     * obsazení (výchozí rozložení ostatních souborů a bootstrap), takže výsledek
     * nezávisí na pořadí položek v adresáři. Soubor s platným řetězem nebo
     * indexem T a souvislým úsekem C:
     * - T nesdílí blok s referencí ostatních: FSMZ_DIR_BLOCKS_SURE, list = T;
     * - jinak je soubor kandidátem, když bloky C mimo T nikdo jiný nedrží
     *   a bitmap_hint má celý C obsazený; kandidát, jehož T nesdílí blok
     *   s T jiného kandidáta, je FSMZ_DIR_BLOCKS_DEMOTED, list = C (soubor
     *   vložený souvisle, jehož data nesou zastaralé odkazy do řetězu jiného
     *   souboru);
     * - jinak FSMZ_DIR_BLOCKS_UNCERTAIN, list = T sjednocené s C.
     * Bez bitmap_hint se nepřepíná nikdy (místo DEMOTED je UNCERTAIN).
     * Nápověda předpokládá bitmapu, kterou neobsadil dřívější souvislý
     * výpočet repair (starší verze značily souvislý úsek i u řetězů);
     * na takovém disku jsou kandidáty oba soubory a žádný se nepřepne.
     * Známé omezení (souběh dvou poškození): je-li kandidátem jen originál
     * (jeho souvislý úsek nafoukl dřívější repair) a kopie ne (bit v jejím
     * úseku chybí), přepne se originál a mazání kopie uvolní jeho řetěz.
     *
     * Bootstrap (IPLPRO blok s ftype 03h a podpisem "IPLPRO", block >= first_block)
     * se do claims započítá jako souvislý úsek.
     *
     * Prochází adresář přes disc->cache: ukazatele na položky adresáře získané
     * před voláním přestanou platit.
     *
     * @param disc Otevřený disk. Nesmí být NULL.
     * @param fsmz_dir_items Maximální počet položek adresáře (nejvýš FSMZ_IPLDISK_MAX_DIR_ITEMS).
     * @param first_block Nejnižší platný blok dat (obvykle DINFO farea).
     * @param last_block Nejvyšší platný blok (fsmz_last_usable_block()).
     * @param bitmap_hint DINFO s bitmapou z disku pro rozhodnutí DEMOTED; smí být NULL.
     * @param[out] out Rozpis; při úspěchu ho volající uvolní fsmz_dir_blocks_free(),
     *                 při chybě je už uvolněný.
     * @return MZDSK_RES_OK; chyba čtení IPLPRO nebo adresáře; MZDSK_RES_UNKNOWN_ERROR
     *         při nedostatku paměti; MZDSK_RES_INVALID_PARAM pro NULL disc nebo out
     *         a pro fsmz_dir_items > FSMZ_IPLDISK_MAX_DIR_ITEMS.
     */
    extern en_MZDSK_RES fsmz_dir_blocks_build ( st_MZDSK_DISC *disc, uint8_t fsmz_dir_items,
                                                uint16_t first_block, uint16_t last_block,
                                                const st_FSMZ_DINFO_BLOCK *bitmap_hint,
                                                st_FSMZ_DIR_BLOCKS *out );

    /**
     * @brief Uvolní paměť rozpisu z fsmz_dir_blocks_build().
     *
     * Bezpečné volat opakovaně i na vynulovanou strukturu.
     *
     * @param db Rozpis. Smí být NULL.
     */
    extern void fsmz_dir_blocks_free ( st_FSMZ_DIR_BLOCKS *db );

    /**
     * @brief Zjistí, zda je blok v bitmapě DINFO obsazený.
     *
     * @param dinfo DINFO v paměti. Nesmí být NULL.
     * @param block Číslo bloku.
     * @return 1 = bit bloku je nastavený, 0 = volný nebo mimo bitmapu (před farea, za jejím koncem).
     */
    extern int fsmz_dinfo_block_is_set ( const st_FSMZ_DINFO_BLOCK *dinfo, uint16_t block );


    /**
     * @brief Nejvyšší blok, který lze na disku číst a evidovat v bitmapě.
     *
     * Minimum z farea + 8 x FSMZ_FAREA_BITMAP_SIZE - 1 a počtu sektorů obrazu - 1
     * (pokud disc->tracks_rules existuje). Pole DINFO blocks se záměrně nepoužívá:
     * poškozená hodnota by jinak shodila kontrolu tvaru všech řetězů a indexů.
     *
     * @param disc Otevřený disk. Nesmí být NULL.
     * @param dinfo DINFO v paměti (použije se farea). Nesmí být NULL.
     * @return Číslo nejvyššího použitelného bloku (0 pro obraz bez stop).
     */
    extern uint16_t fsmz_last_usable_block ( st_MZDSK_DISC *disc, const st_FSMZ_DINFO_BLOCK *dinfo );


    /**
     * @brief Volné místo pro výpis, jak ho hlásí DIR disketového BASICu: blocks - used.
     *
     * Disketové BASICy K&P V1.5A a Sharp MZ-2Z046 V1.0A zapisují jen do bloků
     * farea až blocks - 1; blok s číslem blocks nepoužijí, ani když je
     * v bitmapě volný a used je nízko (měřeno v emulátoru 2026-12-12). DIR
     * hlásí floor((blocks - used) / 4) KB (KB fsmz-mrs-format.md, DINFO).
     * Hodnota vychází z čítače used, ne z bitmapy (o zápisu rozhoduje
     * bitmapa, viz fsmz_check_free_blocks()).
     *
     * @param dinfo DINFO v paměti. Nesmí být NULL.
     * @return blocks - used, nebo 0, když used >= blocks.
     */
    extern uint16_t fsmz_dinfo_free_blocks ( const st_FSMZ_DINFO_BLOCK *dinfo );

    /**
     * @brief Smaže soubor z disku podle jména v Sharp MZ ASCII.
     *
     * Nastaví ftype na 0 v adresáři a uvolní alokované bloky
     * v DINFO bitmapě.
     *
     * Pokud je soubor označen příznakem locked, funkce standardně
     * vrátí MZDSK_RES_FILE_LOCKED a nic neprovede. Pokud je force == 1,
     * lock flag je ignorován a soubor je smazán.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param mz_fname Jméno souboru v Sharp MZ ASCII (zakončeno 0x0d).
     * @param fsmz_dir_items Maximální počet položek adresáře.
     * @param force Pokud 1, ignorovat příznak locked; pokud 0, ctít lock.
     * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_FILE_NOT_FOUND pokud
     *         soubor nenalezen, MZDSK_RES_FILE_LOCKED pokud je soubor
     *         uzamčen a force == 0, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_unlink_file ( st_MZDSK_DISC *disc, uint8_t *mz_fname, uint8_t fsmz_dir_items, uint8_t force );

    /**
     * @brief Přejmenuje soubor na disku.
     *
     * Zkontroluje, zda nové jméno ještě neexistuje. Jméno se ukládá
     * v Sharp MZ ASCII s terminátorem 0x0d.
     *
     * Pokud je soubor označen příznakem locked, funkce standardně
     * vrátí MZDSK_RES_FILE_LOCKED a nic neprovede. Pokud je force == 1,
     * lock flag je ignorován a soubor je přejmenován.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param mz_fname Původní jméno souboru v Sharp MZ ASCII.
     * @param new_mz_fname Nové jméno souboru v Sharp MZ ASCII.
     * @param fsmz_dir_items Maximální počet položek adresáře.
     * @param force Pokud 1, ignorovat příznak locked; pokud 0, ctít lock.
     * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_FILE_EXISTS pokud
     *         nové jméno již existuje, MZDSK_RES_FILE_LOCKED pokud je
     *         soubor uzamčen a force == 0, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_rename_file ( st_MZDSK_DISC *disc, uint8_t *mz_fname, uint8_t *new_mz_fname, uint8_t fsmz_dir_items, uint8_t force );

    /**
     * @brief Aktualizuje pole fstrt, fexec a ftype existujícího souboru v adresáři.
     *
     * Vyhledá soubor v adresáři podle jména (Sharp MZ ASCII) a volitelně
     * přepíše hodnoty fstrt (startovací adresa), fexec (spouštěcí adresa)
     * a ftype (souborový typ) v directory entry. Data souboru se nemění.
     *
     * Pro každý parametr: pokud je odpovídající ukazatel NULL, hodnota
     * se neupravuje. Tím lze vyměnit jen jednu z hodnot bez nutnosti
     * znát ostatní.
     *
     * Pokud je soubor označen příznakem locked, funkce standardně vrátí
     * MZDSK_RES_FILE_LOCKED. Při force == 1 je lock ignorován.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param mz_fname Jméno souboru v Sharp MZ ASCII (zakončeno 0x0d).
     * @param fstrt Ukazatel na novou startovací adresu (NULL = nezměnit).
     * @param fexec Ukazatel na novou spouštěcí adresu (NULL = nezměnit).
     * @param ftype Ukazatel na nový typ souboru (NULL = nezměnit;
     *              platné hodnoty 0x01-0xFF, 0x00 je rezervováno pro
     *              smazanou položku a není povoleno - vrátí MZDSK_RES_INVALID_PARAM).
     * @param fsmz_dir_items Maximální počet položek adresáře (63 nebo 127).
     * @param force Pokud 1, ignorovat příznak locked; pokud 0, ctít lock.
     * @return MZDSK_RES_OK při úspěchu,
     *         MZDSK_RES_FILE_NOT_FOUND pokud soubor nenalezen,
     *         MZDSK_RES_FILE_LOCKED pokud je soubor uzamčen a force == 0,
     *         MZDSK_RES_INVALID_PARAM pokud jsou všechny tři ukazatele NULL
     *         nebo pokud ftype ukazuje na hodnotu 0x00,
     *         jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_set_addr ( st_MZDSK_DISC *disc, uint8_t *mz_fname,
                                         const uint16_t *fstrt, const uint16_t *fexec,
                                         const uint8_t *ftype,
                                         uint8_t fsmz_dir_items, uint8_t force );

    /**
     * @brief Aktualizuje pole fname, fstrt, fexec a ftype v IPLPRO bloku.
     *
     * Přečte IPLPRO blok, ověří že obsahuje platnou hlavičku (ftype==0x03
     * a "IPLPRO" magic), volitelně přepíše vybraná pole a zapíše zpět.
     * Data bootstrapu samotná se nemění - jde o metadata-only update
     * hlavičky v alokačním bloku 0.
     *
     * Pro každý parametr: pokud je ukazatel NULL, hodnota se neupravuje.
     * Alespoň jeden ukazatel musí být nenulový.
     *
     * Pokud IPLPRO hlavička není platná (disk bez bootstrapu nebo po
     * `boot clear`), funkce vrátí MZDSK_RES_FILE_NOT_FOUND a na disk
     * nic nezapíše. Nový bootstrap je nutno instalovat přes boot put
     * cestu (knihovní fsmz_write_bootstrap).
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param mz_fname Nové jméno bootstrap programu v Sharp MZ ASCII.
     *                 Bufferu musí mít aspoň FSMZ_IPLFNAME_LENGTH (13)
     *                 bajtů. NULL = nezměnit. Pokud je kratší, doplní
     *                 se terminátorem 0x0d.
     * @param fstrt Ukazatel na novou startovací adresu. NULL = nezměnit.
     * @param fexec Ukazatel na novou spouštěcí adresu. NULL = nezměnit.
     * @param ftype Ukazatel na nový typ bootstrapu. NULL = nezměnit.
     *              Povolená je jen hodnota 0x03, jinou ROM nezavede
     *              a hlavička by byla neplatná.
     * @return MZDSK_RES_OK při úspěchu,
     *         MZDSK_RES_INVALID_PARAM pokud jsou všechny ukazatele NULL
     *         nebo pokud ftype ukazuje na jinou hodnotu než 0x03,
     *         MZDSK_RES_FILE_NOT_FOUND pokud IPLPRO hlavička není
     *         platná - disk není modifikován,
     *         jinak chybový kód čtení/zápisu IPLPRO bloku.
     */
    extern en_MZDSK_RES fsmz_set_iplpro_header ( st_MZDSK_DISC *disc,
                                                  const uint8_t *mz_fname,
                                                  const uint16_t *fstrt,
                                                  const uint16_t *fexec,
                                                  const uint8_t *ftype );

    /**
     * @brief Zapíše soubor na disk v rozložení podle typu (obal fsmz_write_file_ex()).
     *
     * Zkontroluje, že jméno neexistuje, a zapíše soubor do první volné
     * položky adresáře:
     * - FSMZ_FTYPE_BSD (03h) jako řetěz bloků s odkazy (FSMZ_FILE_LAYOUT_CHAIN),
     *   fsize v adresáři = délka dat;
     * - FSMZ_FTYPE_BRD (04h) jako index s úseky (FSMZ_FILE_LAYOUT_INDEXED):
     *   src jsou záznamy po FSMZ_RECORD_SIZE B, fsize musí být jejich
     *   násobkem a do adresáře se zapíše počet záznamů (fsize / 32);
     * - ostatní typy jako souvislý úsek (FSMZ_FILE_LAYOUT_CONTIGUOUS).
     * Příznak locked je 0. Podrobnosti alokace a pořadí zápisu viz
     * fsmz_write_file_ex().
     *
     * @param disc Ukazatel na diskovou strukturu (RW). Nesmí být NULL.
     * @param ftype Souborový typ (nesmí být 0).
     * @param mz_fname Jméno souboru v Sharp MZ ASCII (zakončeno 0x0d).
     * @param fsize Délka dat v bajtech.
     * @param fstrt Startovací adresa v paměti Z80.
     * @param fexec Spouštěcí adresa v paměti Z80.
     * @param src Zdrojový buffer s daty souboru (fsize bajtů).
     * @param fsmz_dir_items Maximální počet položek adresáře.
     * @return MZDSK_RES_OK; MZDSK_RES_FILE_EXISTS (jméno existuje);
     *         MZDSK_RES_BAD_NAME; MZDSK_RES_DIR_FULL; MZDSK_RES_DISK_FULL
     *         nebo MZDSK_RES_NO_SPACE při nedostatku (souvislého) místa;
     *         MZDSK_RES_INVALID_PARAM pro ftype 0 a pro FSMZ_FTYPE_BRD
     *         s fsize mimo násobek FSMZ_RECORD_SIZE; jinak chyba I/O.
     */
    extern en_MZDSK_RES fsmz_write_file ( st_MZDSK_DISC *disc, uint8_t ftype, uint8_t *mz_fname, uint16_t fsize, uint16_t fstrt, uint16_t fexec, void *src, uint8_t fsmz_dir_items );


    /**
     * @brief Zapíše soubor na disk v zadaném rozložení.
     *
     * Rozložení a pole fsize položky adresáře:
     * - FSMZ_FILE_LAYOUT_CONTIGUOUS: souvislý úsek ceil(src_size / 256) bloků
     *   (první vhodné místo podle fsmz_check_free_blocks()), fsize = src_size;
     *   prázdný soubor (src_size 0) nezabírá žádný blok, pole block = farea;
     * - FSMZ_FILE_LAYOUT_CHAIN: floor(src_size / 254) + 1 bloků, každý první
     *   volný blok (jako BASIC, řetěz přeskakuje díry); v bloku 254 B dat
     *   (zbytek posledního bloku nuly) a v bajtech 254-255 odkaz LE na další
     *   blok, v posledním 0; fsize = src_size;
     * - FSMZ_FILE_LAYOUT_INDEXED: src jsou záznamy po FSMZ_RECORD_SIZE B,
     *   fsize = src_size / FSMZ_RECORD_SIZE; indexový blok = první volný blok,
     *   každý úsek (0 až (fsize - 1) / 128) = první místo s 16 volnými
     *   souvislými bloky; nevyplněné záznamy posledního úseku jsou
     *   FSMZ_RECORD_FILL, nepoužité položky indexu 0.
     * Tvar řetězu a indexu odpovídá měření v BASICu (KB fsmz-mrs-format.md),
     * obsah výplně za daty se od BASICu liší (BASIC tam nechává zbytek bufferu).
     *
     * Pořadí: kontrola parametrů, při dir_position == 0 kontrola jména
     * a volné položky adresáře, alokace (jen v paměti), zápis dat, zápis
     * položky adresáře, nakonec DINFO (bitmapa a used o počet bloků). Chyba
     * před zápisem položky adresáře nechá v bitmapě vše beze změny.
     *
     * @param disc Otevřený disk (RW). Nesmí být NULL.
     * @param ftype Typ souboru do adresáře (nesmí být 0).
     * @param layout Rozložení dat na disku.
     * @param mz_fname Jméno v Sharp MZ ASCII (FSMZ_FNAME_LENGTH bajtů, terminátor 0x0d doplní funkce).
     * @param fstrt Startovací adresa.
     * @param fexec Spouštěcí adresa.
     * @param locked Příznak uzamčení položky.
     * @param src Data (smí být NULL při src_size 0).
     * @param src_size Délka dat: CONTIGUOUS a CHAIN nejvýš 65535, INDEXED
     *                 násobek FSMZ_RECORD_SIZE nejvýš FSMZ_FILE_DATA_MAX.
     * @param dir_position 0 = první volná položka a kontrola, že jméno
     *                     neexistuje; jinak pozice 1 až fsmz_dir_items, na
     *                     kterou se položka zapíše bez kontroly jména (defrag).
     * @param fsmz_dir_items Maximální počet položek adresáře.
     * @return MZDSK_RES_OK; MZDSK_RES_INVALID_PARAM (velikost, rozložení, ftype 0,
     *         pozice); MZDSK_RES_BAD_NAME; MZDSK_RES_FILE_EXISTS; MZDSK_RES_DIR_FULL;
     *         MZDSK_RES_DISK_FULL (málo volných bloků); MZDSK_RES_NO_SPACE (chybí
     *         souvislé místo pro souvislý soubor nebo úsek indexu); chyba I/O.
     */
    extern en_MZDSK_RES fsmz_write_file_ex ( st_MZDSK_DISC *disc, uint8_t ftype, en_FSMZ_FILE_LAYOUT layout,
                                             const uint8_t *mz_fname, uint16_t fstrt, uint16_t fexec,
                                             uint8_t locked, const uint8_t *src, uint32_t src_size,
                                             uint8_t dir_position, uint8_t fsmz_dir_items );


    /**
     * @brief Rozložení, podle kterého se čtou a přesouvají data souboru z rozpisu.
     *
     * Řetěz nebo index, pokud prošel kontrolou tvaru a soubor nebyl přepnut
     * na souvislý úsek (FSMZ_DIR_BLOCKS_DEMOTED); jinak souvislý úsek. Soubor
     * ve stavu FSMZ_DIR_BLOCKS_UNCERTAIN se čte podle tvaru, protože tak ho
     * čte i BASIC.
     *
     * @param it Položka rozpisu. Nesmí být NULL.
     * @return Rozložení dat.
     */
    extern en_FSMZ_FILE_LAYOUT fsmz_dir_blocks_data_layout ( const st_FSMZ_DIR_BLOCKS_ITEM *it );


    /**
     * @brief Délka dat souboru v bajtech podle rozložení.
     *
     * @param layout Rozložení dat.
     * @param fsize Pole fsize položky adresáře.
     * @return INDEXED: fsize * FSMZ_RECORD_SIZE (záznamy 1 až fsize); jinak fsize.
     */
    extern uint32_t fsmz_file_data_size ( en_FSMZ_FILE_LAYOUT layout, uint16_t fsize );


    /**
     * @brief Přečte data souboru podle rozložení z rozpisu.
     *
     * Souvislý úsek: fsize bajtů od pole block. Řetěz: 254 B z každého bloku
     * řetězu oříznuté na fsize. Index: záznamy 1 až fsize po FSMZ_RECORD_SIZE B
     * z úseků podle indexu. Nečitelný soubor (FSMZ_DIR_BLOCKS_UNREADABLE)
     * vrátí MZDSK_RES_DSK_ERROR, ne souvislý odhad.
     *
     * @param disc Otevřený disk. Nesmí být NULL.
     * @param it Položka rozpisu z fsmz_dir_blocks_build() (platná až do fsmz_dir_blocks_free()).
     * @param[out] dst Cílový buffer; smí být NULL, pokud je délka dat 0.
     * @param dst_size Kapacita dst.
     * @param[out] out_size Délka dat (nastaví se i při MZDSK_RES_BUFFER_SMALL). Nesmí být NULL.
     * @param[out] layout Použité rozložení; smí být NULL.
     * @return MZDSK_RES_OK, MZDSK_RES_BUFFER_SMALL, MZDSK_RES_INVALID_PARAM,
     *         MZDSK_RES_DSK_ERROR pro nečitelný soubor, nebo chyba čtení.
     * @note Vedlejší efekt: přepisuje disc->cache (čtení posledního neúplného bloku).
     */
    extern en_MZDSK_RES fsmz_read_file_data ( st_MZDSK_DISC *disc, const st_FSMZ_DIR_BLOCKS_ITEM *it,
                                              uint8_t *dst, uint32_t dst_size, uint32_t *out_size,
                                              en_FSMZ_FILE_LAYOUT *layout );


    /**
     * @brief Přečte data souboru na pozici adresáře (rozpis s bitmapou z disku a fsmz_read_file_data()).
     *
     * @param disc Otevřený disk. Nesmí být NULL.
     * @param fsmz_dir_items Maximální počet položek adresáře.
     * @param position Pozice položky v adresáři (1 až fsmz_dir_items; ID + 1).
     * @param[out] dst Cílový buffer; smí být NULL, pokud je délka dat 0.
     * @param dst_size Kapacita dst.
     * @param[out] out_size Délka dat (nastaví se i při MZDSK_RES_BUFFER_SMALL). Nesmí být NULL.
     * @param[out] layout Použité rozložení; smí být NULL.
     * @return Jako fsmz_read_file_data(); MZDSK_RES_FILE_NOT_FOUND, pokud na pozici
     *         není platná položka; chyba fsmz_dir_blocks_build().
     * @note Vedlejší efekt: přepisuje disc->cache; ukazatele na položky adresáře
     *       získané před voláním přestanou platit.
     */
    extern en_MZDSK_RES fsmz_read_file_by_position ( st_MZDSK_DISC *disc, uint8_t fsmz_dir_items, uint8_t position,
                                                     uint8_t *dst, uint32_t dst_size, uint32_t *out_size,
                                                     en_FSMZ_FILE_LAYOUT *layout );

    /**
     * @brief Aktualizuje bitmapu souborové oblasti v paměti.
     *
     * Nastaví nebo resetuje bity v bitmapě pro zadaný rozsah bloků.
     * Pracuje přímo nad polem v paměti - nezapisuje na disk.
     *
     * @param map Ukazatel na bitmapu (FSMZ_FAREA_BITMAP_SIZE bajtů).
     * @param setres FSMZ_DINFO_BITMAP_SET (obsadit) nebo FSMZ_DINFO_BITMAP_RESET (uvolnit).
     * @param farea_block Počáteční blok relativně k farea.
     * @param count_blocks Počet bloků k označení.
     */
    extern void fsmz_update_farea_bitmap ( uint8_t *map, uint8_t setres, uint16_t farea_block, uint16_t count_blocks );

    /**
     * @brief Označí nebo uvolní v DINFO v paměti bloky ze seznamu a upraví čítač used.
     *
     * Pracuje nad strukturou v paměti, na disk nezapisuje. Bloky mimo
     * bitmapu (před farea nebo za jejím koncem) přeskočí. Čítač used změní
     * o počet bloků, jejichž bit se skutečně změnil (stejně jako BASIC:
     * o počet bloků souboru); při uvolňování nejde pod 0.
     *
     * @param dinfo DINFO v paměti. Nesmí být NULL.
     * @param setres FSMZ_DINFO_BITMAP_SET (obsadit) nebo FSMZ_DINFO_BITMAP_RESET (uvolnit).
     * @param list Absolutní čísla bloků (např. z fsmz_file_blocks()).
     * @param count Počet bloků v list.
     * @return Počet bloků, jejichž bit se změnil.
     */
    extern uint16_t fsmz_update_dinfo_blocks_list ( st_FSMZ_DINFO_BLOCK *dinfo, uint8_t setres,
                                                    const uint16_t *list, uint16_t count );

    /**
     * @brief Aktualizuje volume_number v DINFO bloku na disku.
     *
     * Přečte DINFO, změní volume_number a zapíše zpět.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param volume_number Nová hodnota volume_number (0 = master, >0 = slave).
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_update_dinfo_volume_number ( st_MZDSK_DISC *disc, uint8_t volume_number );

    /**
     * @brief Aktualizuje DINFO bitmapu na disku pro zadaný rozsah bloků.
     *
     * Přečte DINFO z disku, aktualizuje počítadlo obsazených bloků
     * a bitmapu, pak zapíše DINFO zpět. Číslo bloku se automaticky
     * přepočítá relativně k farea.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param setres FSMZ_DINFO_BITMAP_SET nebo FSMZ_DINFO_BITMAP_RESET.
     * @param block Absolutní číslo alokačního bloku.
     * @param count_blocks Počet bloků k označení.
     * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_update_dinfo_farea_bitmap ( st_MZDSK_DISC *disc, uint8_t setres, uint16_t block, uint16_t count_blocks );

    /**
     * @brief Vyhledá volné souvislé místo na disku.
     *
     * Prohledá DINFO bitmapu (bloky farea až blocks - 1, nejvýš po konec
     * bitmapy) a najde první souvislý úsek volných alokačních bloků
     * požadované velikosti. Rozhoduje jen bitmapa, čítač `used` se nečte
     * (podle KB je to jen údaj pro výpis volného místa). Při blocks <= farea
     * je rozsah prázdný (DISK_FULL); num_blocks == 0 vrací MZDSK_RES_NO_SPACE.
     * *start_block platí jen při MZDSK_RES_OK.
     *
     * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
     * @param num_blocks Požadovaný počet souvislých volných bloků.
     * @param[out] start_block Výstup: číslo počátečního bloku nalezeného úseku.
     * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_DISK_FULL pokud
     *         bitmapa nemá dost volných bloků celkem, MZDSK_RES_NO_SPACE
     *         pokud není dostatek souvislého místa, jinak chybový kód.
     */
    extern en_MZDSK_RES fsmz_check_free_blocks ( st_MZDSK_DISC *disc, uint16_t num_blocks, uint16_t *start_block );


    /* =====================================================================
     * Verze knihovny
     * ===================================================================== */

    /** @brief Verze knihovny mzdsk_ipldisk. */
#define MZDSK_IPLDISK_VERSION "1.7.3"

    /**
     * @brief Vrátí řetězec s verzí knihovny mzdsk_ipldisk.
     * @return Statický řetězec s verzí (např. "1.0.0").
     */
    extern const char* mzdsk_ipldisk_version ( void );


#ifdef __cplusplus
}
#endif

#endif /* MZDSK_IPLDISK_H */
