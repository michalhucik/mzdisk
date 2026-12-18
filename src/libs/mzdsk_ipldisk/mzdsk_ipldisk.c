/**
 * @file   mzdsk_ipldisk.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Implementace souborového systému FSMZ (MZ-BASIC disk / IPLDISK).
 *
 * Implementuje nízkoúrovňové operace nad souborovým systémem FSMZ:
 * čtení/zápis alokačních bloků, správu IPLPRO a DINFO bloků,
 * operace s adresářem a souborovými daty.
 *
 * Popis MZ800_FS:
 *
 * Logický záznam na disku je invertovaný, z tohoto důvodu je
 * potřeba označení strany a samotná data enkódovat pomocí CPL.
 *
 * Celý disk má jednotný fyzický formát: 16 sektorů po 256 bajtech.
 *
 * Logický formát je rozdělen na alokační bloky. Jeden alokační blok odpovídá
 * velikosti jednoho fyzického sektoru.
 *
 * Alokační blok č. 0 má fyzické umístění - track: 1, sector: 1.
 * Alokační blok č. 1 má fyzické umístění - track: 1, sector: 2.
 * Alokační blok č. 15 má fyzické umístění - track: 1, sector: 16.
 * Alokační blok č. 16 má fyzické umístění - track: 0, sector: 1.
 *
 * Disk s dvoustranným formátem 80 stop: 80 * 2 * 16 = 2560 alokačních bloků.
 *
 * 1. fyzická stopa (MZFS BOOT):
 * Alokační blok 0 obsahuje bootstrap header (st_FSMZ_IPLPRO_BLOCK).
 * Alokační bloky 1-14 mohou být použity pro krátký bootstrap loader
 * (max. 3 584 bajtů). Alokační blok 15 obsahuje disk info a bitmapu
 * alokace (st_FSMZ_DINFO_BLOCK).
 *
 * 0. fyzická stopa:
 * Alokační bloky 16-23 (resp. 16-31 u IPLDISK) obsahují adresář.
 * Od farea (typicky blok 48) začíná souborová oblast.
 *
 * Port z fstool/fsmz.c. Z80 asm kód odstraněn.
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

#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "mzdsk_ipldisk.h"
#include "libs/dsk/dsk.h"
#include "libs/endianity/endianity.h"


/**
 * @brief Přepočet FSMZ alokačního bloku na logickou stopu a fyzický sektor.
 *
 * Formát používá obrácenou logiku strany, proto musíme udělat konverzi:
 *
 * stopa  logická stopa
 * ==========================
 * 0      1
 * 1      0
 * 2      3
 * 3      2
 * ...
 *
 * Stopu vracíme v horním bajtu a sektor ve spodním.
 *
 * @param block Číslo alokačního bloku.
 * @return Horní bajt = stopa, spodní bajt = sektor (1-based).
 */
uint16_t fsmz_block2trsec ( uint16_t block ) {
    uint16_t trsec;

    /* Audit L-3: block << 4 wrapuje v uint16_t pro block >= 4096.
       Maximální FSMZ disk má 80 stop * 16 sektorů = 1280 bloků
       (nebo 160 stop * 16 = 2560 u MZ-800 double sided), takže
       validní FSMZ data nikdy nedosáhnou hranice. Clamp chrání
       při propagaci korupt metadat. */
    if ( block >= 4096 ) {
        return 0; /* invalid marker */
    }

    trsec = ( block << 4 ) & 0xff00; /* stopa */

    /* obrátíme stranu */
    if ( trsec & 0x0100 ) {
        trsec -= 0x0100;
    } else {
        trsec += 0x0100;
    };

    trsec += ( (uint8_t) block & 0x0f ) + 1; /* sektor */

    return trsec;
}


/**
 * @brief Přepočet stopy a sektoru na číslo alokačního bloku.
 *
 * @param track Číslo stopy.
 * @param sector Číslo sektoru (1-based).
 * @return Číslo alokačního bloku.
 */
uint16_t fsmz_trsec2block ( uint8_t track, uint8_t sector ) {
    uint16_t block = ( track * FSMZ_SECTORS_ON_TRACK ) + sector - 1;
    return block;
}


/**
 * @brief Přečte nebo zapíše jeden FSMZ alokační blok.
 *
 * Interně převede číslo bloku na stopu a sektor pomocí fsmz_block2trsec
 * a deleguje na mzdsk_disc_read_sector_sized() resp. mzdsk_disc_write_sector_sized(); sektor jiné velikosti než
 * FSMZ_SECTOR_SIZE je chyba.
 *
 * @param ioop Směr operace (FSMZ_IOOP_READ nebo FSMZ_IOOP_WRITE).
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param block Číslo alokačního bloku.
 * @param dma Datový buffer (min. FSMZ_SECTOR_SIZE bajtů).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_rw_block ( en_FSMZ_IOOP ioop, st_MZDSK_DISC *disc, uint16_t block, void* dma ) {
    uint8_t track;
    uint8_t sector;
    uint16_t trsec;

    trsec = fsmz_block2trsec ( block );
    track = (uint8_t) ( ( trsec >> 8 ) & 0xff );
    sector = (uint8_t) trsec & 0xff;

    if ( FSMZ_IOOP_READ == ioop ) {
        return mzdsk_disc_read_sector_sized ( disc, track, sector, dma, FSMZ_SECTOR_SIZE );
    };
    return mzdsk_disc_write_sector_sized ( disc, track, sector, dma, FSMZ_SECTOR_SIZE );
}


/**
 * @brief Přečte IPLPRO blok (alokační blok 0) a provede endianity korekci.
 *
 * Načte alokační blok 0 do struktury st_FSMZ_IPLPRO_BLOCK a konvertuje
 * vícebajtová pole (fsize, fstrt, fexec, block) z little-endian na
 * nativní byte order hostitele.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param iplpro Výstupní buffer pro IPLPRO blok.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_read_iplpro ( st_MZDSK_DISC *disc, st_FSMZ_IPLPRO_BLOCK *iplpro ) {
    en_MZDSK_RES err;
    err = fsmz_read_blocks ( disc, FSMZ_ALOCBLOCK_IPLPRO, sizeof ( st_FSMZ_IPLPRO_BLOCK ), iplpro );
    if ( err ) return err;
    iplpro->fsize = endianity_bswap16_LE ( iplpro->fsize );
    iplpro->fstrt = endianity_bswap16_LE ( iplpro->fstrt );
    iplpro->fexec = endianity_bswap16_LE ( iplpro->fexec );
    iplpro->block = endianity_bswap16_LE ( iplpro->block );
    return MZDSK_RES_OK;
}


/**
 * @brief Zapíše IPLPRO blok do alokačního bloku 0 s endianity korekcí.
 *
 * Vytvoří lokální kopii vstupní struktury, konvertuje vícebajtová pole
 * do little-endian a zapíše na disk. Vstupní struktura se nemodifikuje.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param iplpro Ukazatel na IPLPRO blok k zápisu.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fs_mz_write_iplpro ( st_MZDSK_DISC *disc, st_FSMZ_IPLPRO_BLOCK *iplpro ) {
    st_FSMZ_IPLPRO_BLOCK iplpro_LE;
    memcpy ( &iplpro_LE, iplpro, sizeof ( st_FSMZ_IPLPRO_BLOCK ) );
    iplpro_LE.fsize = endianity_bswap16_LE ( iplpro_LE.fsize );
    iplpro_LE.fstrt = endianity_bswap16_LE ( iplpro_LE.fstrt );
    iplpro_LE.fexec = endianity_bswap16_LE ( iplpro_LE.fexec );
    iplpro_LE.block = endianity_bswap16_LE ( iplpro_LE.block );
    return fsmz_write_blocks ( disc, FSMZ_ALOCBLOCK_IPLPRO, sizeof ( st_FSMZ_IPLPRO_BLOCK ), &iplpro_LE );
}


/**
 * @brief Přečte DINFO blok (alokační blok 15) a provede endianity korekci.
 *
 * Načte alokační blok 15 do struktury st_FSMZ_DINFO_BLOCK a konvertuje
 * vícebajtová pole (used, blocks) z little-endian na nativní byte order.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param dinfo Výstupní buffer pro DINFO blok.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_read_dinfo ( st_MZDSK_DISC *disc, st_FSMZ_DINFO_BLOCK *dinfo ) {
    en_MZDSK_RES err;
    err = fsmz_read_blocks ( disc, FSMZ_ALOCBLOCK_DINFO, sizeof ( st_FSMZ_DINFO_BLOCK ), dinfo );
    if ( err ) return err;
    dinfo->used = endianity_bswap16_LE ( dinfo->used );
    dinfo->blocks = endianity_bswap16_LE ( dinfo->blocks );
    return MZDSK_RES_OK;
}


/**
 * @brief Zapíše DINFO blok do alokačního bloku 15 s endianity korekcí.
 *
 * Vytvoří lokální kopii vstupní struktury, konvertuje vícebajtová pole
 * do little-endian a zapíše na disk. Vstupní struktura se nemodifikuje.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param dinfo Ukazatel na DINFO blok k zápisu.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_write_dinfo ( st_MZDSK_DISC *disc, st_FSMZ_DINFO_BLOCK *dinfo ) {
    st_FSMZ_DINFO_BLOCK dinfo_LE;
    memcpy ( &dinfo_LE, dinfo, sizeof ( st_FSMZ_DINFO_BLOCK ) );
    dinfo_LE.used = endianity_bswap16_LE ( dinfo_LE.used );
    dinfo_LE.blocks = endianity_bswap16_LE ( dinfo_LE.blocks );
    return fsmz_write_blocks ( disc, FSMZ_ALOCBLOCK_DINFO, sizeof ( st_FSMZ_DINFO_BLOCK ), &dinfo_LE );
}


/**
 * @brief Interní funkce pro načtení jednoho bloku adresáře.
 *
 * Načte alokační blok do disc->cache a nastaví dir->dir_bl na tuto cache.
 * Na big-endian systémech provede byte-swap vícebajtových polí položek.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param dir Struktura adresáře (bude aktualizována).
 * @param block Číslo alokačního bloku adresáře.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
static en_MZDSK_RES fsmz_internal_read_dir_block ( st_MZDSK_DISC *disc, st_FSMZ_DIR *dir, uint16_t block ) {
    en_MZDSK_RES err;
    err = fsmz_read_block ( disc, block, disc->cache );
    if ( err ) return err;
    dir->dir_bl = (st_FSMZ_DIR_BLOCK*) disc->cache;
#ifdef __BYTE_ORDER
#if __BYTE_ORDER == __BIG_ENDIAN
    int i;
    for ( i = 0; i < FSMZ_DIRITEMS_PER_BLOCK; i++ ) {
        dir->dir_bl->item[i].fsize = endianity_bswap16_LE ( dir->dir_bl->item[i].fsize );
        dir->dir_bl->item[i].fstrt = endianity_bswap16_LE ( dir->dir_bl->item[i].fstrt );
        dir->dir_bl->item[i].fexec = endianity_bswap16_LE ( dir->dir_bl->item[i].fexec );
        dir->dir_bl->item[i].block = endianity_bswap16_LE ( dir->dir_bl->item[i].block );
    };
#endif
#else
    /* pokud neznáme __BYTE_ORDER, detekujeme za běhu */
    uint16_t ui16 = 0x0001;
    uint8_t *ui8 = ( uint8_t* ) & ui16;
    if ( *ui8 != 0x01 ) {
        int i;
        for ( i = 0; i < FSMZ_DIRITEMS_PER_BLOCK; i++ ) {
            dir->dir_bl->item[i].fsize = endianity_bswap16_LE ( dir->dir_bl->item[i].fsize );
            dir->dir_bl->item[i].fstrt = endianity_bswap16_LE ( dir->dir_bl->item[i].fstrt );
            dir->dir_bl->item[i].fexec = endianity_bswap16_LE ( dir->dir_bl->item[i].fexec );
            dir->dir_bl->item[i].block = endianity_bswap16_LE ( dir->dir_bl->item[i].block );
        };
    };
#endif
    return MZDSK_RES_OK;
}


/**
 * @brief Interní funkce pro zápis jednoho bloku adresáře s endianity korekcí.
 *
 * Vytvoří lokální kopii bloku adresáře, provede endianity korekci
 * a zapíše na disk.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param block Číslo alokačního bloku adresáře.
 * @param dir_bl Ukazatel na blok adresáře k zápisu.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
static en_MZDSK_RES fsmz_internal_write_dir_block ( st_MZDSK_DISC *disc, uint16_t block, st_FSMZ_DIR_BLOCK *dir_bl ) {
    st_FSMZ_DIR_BLOCK dir_bl_LE;

    memcpy ( &dir_bl_LE, dir_bl, sizeof ( st_FSMZ_DIR_BLOCK ) );

#ifdef __BYTE_ORDER
#if __BYTE_ORDER == __BIG_ENDIAN
    int i;
    for ( i = 0; i < FSMZ_DIRITEMS_PER_BLOCK; i++ ) {
        dir_bl_LE.item[i].fsize = endianity_bswap16_LE ( dir_bl_LE.item[i].fsize );
        dir_bl_LE.item[i].fstrt = endianity_bswap16_LE ( dir_bl_LE.item[i].fstrt );
        dir_bl_LE.item[i].fexec = endianity_bswap16_LE ( dir_bl_LE.item[i].fexec );
        dir_bl_LE.item[i].block = endianity_bswap16_LE ( dir_bl_LE.item[i].block );
    };
#endif
#else
    /* pokud neznáme __BYTE_ORDER, detekujeme za běhu */
    uint16_t ui16 = 0x0001;
    uint8_t *ui8 = ( uint8_t* ) & ui16;
    if ( *ui8 != 0x01 ) {
        int i;
        for ( i = 0; i < FSMZ_DIRITEMS_PER_BLOCK; i++ ) {
            dir_bl_LE.item[i].fsize = endianity_bswap16_LE ( dir_bl_LE.item[i].fsize );
            dir_bl_LE.item[i].fstrt = endianity_bswap16_LE ( dir_bl_LE.item[i].fstrt );
            dir_bl_LE.item[i].fexec = endianity_bswap16_LE ( dir_bl_LE.item[i].fexec );
            dir_bl_LE.item[i].block = endianity_bswap16_LE ( dir_bl_LE.item[i].block );
        };
    };
#endif

    return fsmz_write_block ( disc, block, &dir_bl_LE );
}


/**
 * @brief Otevře adresář - načte první blok (alokační blok 16).
 *
 * Nastaví pozici na 1, čímž přeskočí rezervovanou první položku
 * (32 bajtů s obsahem 0x80, 0x01, 0x00...).
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param dir Výstupní struktura adresáře.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_open_dir ( st_MZDSK_DISC *disc, st_FSMZ_DIR *dir ) {
    dir->position = 1;
    return fsmz_internal_read_dir_block ( disc, dir, FSMZ_ALOCBLOCK_DIR );
}


/**
 * @brief Načte blok adresáře obsahující zadanou pozici položky.
 *
 * Vypočítá, ve kterém alokačním bloku se nachází požadovaná pozice,
 * načte tento blok a nastaví dir->position.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param dir Struktura adresáře (bude aktualizována).
 * @param dir_position Index položky adresáře.
 * @param fsmz_dir_items Maximální počet položek adresáře.
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_FILE_NOT_FOUND pokud
 *         pozice přesahuje limit, jinak chybový kód.
 */
en_MZDSK_RES fsmz_read_dirblock_with_diritem_position ( st_MZDSK_DISC *disc, st_FSMZ_DIR *dir, uint8_t dir_position, uint8_t fsmz_dir_items ) {
    /* Pozn. k auditu M-2: `fsmz_dir_items` je v této knihovně 1-based
     * maximální pozice (63 pro FSMZ_MAX_DIR_ITEMS, 127 pro IPLDISK),
     * ne count. `fsmz_read_dir` iteruje postupně s inkrementem
     * `position++` a potřebuje, aby volání s `position == dir_items`
     * prošlo (to je poslední validní slot). Striktní `>=` zablokuje
     * normální iteraci na koncové pozici - viz test_fsmz_defrag.
     * Ochrana proti OOB bloku se řeší na straně volajícího. */
    if ( dir_position > fsmz_dir_items ) return MZDSK_RES_FILE_NOT_FOUND;
    en_MZDSK_RES err = fsmz_internal_read_dir_block ( disc, dir, FSMZ_ALOCBLOCK_DIR + ( dir_position >> 3 ) );
    if ( err ) return err;
    dir->position = dir_position;
    return MZDSK_RES_OK;
}


/**
 * @brief Zapíše aktuální blok adresáře zpět na disk.
 *
 * Blok je určen aktuální pozicí v dir. Provede endianity korekci
 * před zápisem.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param dir Struktura adresáře s aktuální pozicí.
 * @param fsmz_dir_items Maximální počet položek adresáře.
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_FILE_NOT_FOUND pokud
 *         pozice přesahuje limit, jinak chybový kód.
 */
en_MZDSK_RES fsmz_write_dirblock ( st_MZDSK_DISC *disc, st_FSMZ_DIR *dir, uint8_t fsmz_dir_items ) {
    if ( dir->position > fsmz_dir_items ) return MZDSK_RES_FILE_NOT_FOUND;
    return fsmz_internal_write_dir_block ( disc, FSMZ_ALOCBLOCK_DIR + ( dir->position >> 3 ), dir->dir_bl );
}


/**
 * @brief Uloží jednu položku adresáře na zadanou pozici.
 *
 * Načte příslušný blok adresáře, zkopíruje položku na pozici
 * diritem_position a blok zapíše zpět na disk.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param diritem Položka adresáře k uložení.
 * @param diritem_position Pozice v adresáři (1-63 resp. 1-127).
 * @param fsmz_dir_items Maximální počet položek adresáře.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_save_diritem_to_position ( st_MZDSK_DISC *disc, st_FSMZ_DIR_ITEM *diritem, uint8_t diritem_position, uint8_t fsmz_dir_items ) {
    st_FSMZ_DIR dir;
    en_MZDSK_RES err = fsmz_read_dirblock_with_diritem_position ( disc, &dir, diritem_position, fsmz_dir_items );
    if ( err ) return err;
    st_FSMZ_DIR_ITEM *diritem_dst = &dir.dir_bl->item[ ( diritem_position ) & 0x07 ];
    memcpy ( diritem_dst, diritem, sizeof ( st_FSMZ_DIR_ITEM ) );
    return fsmz_write_dirblock ( disc, &dir, fsmz_dir_items );
}


/**
 * @brief Sekvenční čtení další položky adresáře.
 *
 * Standardní hodnota fsmz_dir_items je 63 pro MZ-800 Disc BASIC.
 * IPLDISK pracuje s adresářem o velikosti 16 sektorů a fsmz_dir_items je 127.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param dir Struktura adresáře (pozice se inkrementuje).
 * @param fsmz_dir_items Maximální počet položek adresáře (63 nebo 127).
 * @param[out] res Výstupní chybový kód: MZDSK_RES_OK = OK,
 *                 MZDSK_RES_FILE_NOT_FOUND = konec adresáře, záporné = chyba.
 * @return Ukazatel na položku adresáře, nebo NULL při chybě/konci.
 *
 * @warning Vrácený ukazatel směřuje do disc->cache a je platný pouze
 *          do dalšího čtení sektoru.
 */
st_FSMZ_DIR_ITEM* fsmz_read_dir ( st_MZDSK_DISC *disc, st_FSMZ_DIR *dir, uint8_t fsmz_dir_items, en_MZDSK_RES *res ) {
    st_FSMZ_DIR_ITEM *diritem;

    if ( dir->position > fsmz_dir_items ) {
        *res = MZDSK_RES_FILE_NOT_FOUND;
        return NULL;
    };

    if ( !( dir->position & 0x07 ) ) {
        *res = fsmz_read_dirblock_with_diritem_position ( disc, dir, dir->position, fsmz_dir_items );
        if ( *res ) return NULL;
    };
    diritem = &dir->dir_bl->item [ dir->position & 0x07 ];
    dir->position++;
    *res = MZDSK_RES_OK;
    return diritem;
}


/**
 * @brief Kontinuální čtení řady po sobě jdoucích alokačních bloků.
 *
 * Čte 'size' bajtů počínaje alokačním blokem 'block'. Pokud 'size'
 * není násobkem FSMZ_SECTOR_SIZE, poslední neúplný blok se čte
 * přes disc->cache.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param block Číslo počátečního alokačního bloku.
 * @param size Počet bajtů ke čtení.
 * @param dst Cílový buffer (musí pojmout alespoň 'size' bajtů).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_read_blocks ( st_MZDSK_DISC *disc, uint16_t block, uint16_t size, void *dst ) {
    en_MZDSK_RES err;

    while ( size ) {
        if ( size < FSMZ_SECTOR_SIZE ) {
            err = fsmz_read_block ( disc, block, disc->cache );
            if ( err ) return err;
            memcpy ( dst, disc->cache, size );
            break;
        } else {
            err = fsmz_read_block ( disc, block++, dst );
            if ( err ) return err;
            size -= FSMZ_SECTOR_SIZE;
            dst = (void *) ( (size_t) dst + FSMZ_SECTOR_SIZE );
        };
    };
    return MZDSK_RES_OK;
}


/**
 * @brief Kontinuální zápis řady po sobě jdoucích alokačních bloků.
 *
 * Zapisuje 'size' bajtů počínaje alokačním blokem 'block'. Pokud 'size'
 * není násobkem FSMZ_SECTOR_SIZE, poslední neúplný blok se doplní
 * nulami přes disc->cache.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param block Číslo počátečního alokačního bloku.
 * @param size Počet bajtů k zápisu.
 * @param src Zdrojový buffer (musí obsahovat alespoň 'size' bajtů).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_write_blocks ( st_MZDSK_DISC *disc, uint16_t block, uint16_t size, void *src ) {
    en_MZDSK_RES err;

    while ( size ) {
        if ( size < FSMZ_SECTOR_SIZE ) {
            memcpy ( disc->cache, src, size );
            memset ( disc->cache + size, 0x00, FSMZ_SECTOR_SIZE - size );
            err = fsmz_write_block ( disc, block, disc->cache );
            if ( err ) return err;
            break;
        } else {
            err = fsmz_write_block ( disc, block++, src );
            if ( err ) return err;
            size -= FSMZ_SECTOR_SIZE;
            src = (void *) ( (size_t) src + FSMZ_SECTOR_SIZE );
        };
    };
    return MZDSK_RES_OK;
}


/**
 * @brief Vyhledá soubor v adresáři podle jména v Sharp MZ ASCII.
 *
 * Standardní hodnota fsmz_dir_items je 63 pro MZ-800 Disc BASIC.
 * IPLDISK pracuje s adresářem o velikosti 16 sektorů a fsmz_dir_items je 127.
 *
 * Pokud je soubor nalezen, vrátí ukazatel na DIR_ITEM a res = MZDSK_RES_OK.
 * Při nenalezeném záznamu res = MZDSK_RES_FILE_NOT_FOUND.
 * Při chybě res < 0.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param mz_fname Jméno souboru v Sharp MZ ASCII (zakončeno 0x0d).
 * @param dir_cache Struktura adresáře pro cachování (může být NULL).
 * @param fsmz_dir_items Maximální počet položek adresáře.
 * @param[out] res Výstupní chybový kód.
 * @return Ukazatel na nalezenou položku, nebo NULL.
 */
st_FSMZ_DIR_ITEM* fsmz_search_file ( st_MZDSK_DISC *disc, uint8_t *mz_fname, st_FSMZ_DIR *dir_cache, uint8_t fsmz_dir_items, en_MZDSK_RES *res ) {
    st_FSMZ_DIR dir_local_cache;
    st_FSMZ_DIR *dir_p = &dir_local_cache;
    st_FSMZ_DIR_ITEM *diritem;
    en_MZDSK_RES err;

    if ( dir_cache != NULL ) dir_p = dir_cache;

    *res = fsmz_open_dir ( disc, dir_p );
    if ( *res ) return ( NULL );

    while ( 1 ) {
        diritem = fsmz_read_dir ( disc, dir_p, fsmz_dir_items, &err );
        if ( err ) break;

        if ( diritem->ftype ) {
            if ( !mzdsk_mzstrcmp ( mz_fname, diritem->fname ) ) {
                return ( diritem );
            };
        };
    };

    *res = err;
    return ( NULL );
}


/**
 * @brief Přepočet velikosti souboru na počet potřebných alokačních bloků.
 *
 * Interní funkce. Velikost se dělí 256 a zaokrouhluje nahoru.
 *
 * @param size Velikost souboru v bajtech (max. 65535).
 * @return Počet potřebných alokačních bloků.
 */
static uint16_t fsmz_size2blocks ( uint16_t size ) {
    uint16_t blocks = size >> 8;
    if ( size & 0xff ) {
        blocks++;
    };
    return ( blocks );
}


/**
 * @brief Vypočítá velikost v bajtech z počtu alokačních bloků.
 *
 * @param blocks Počet alokačních bloků.
 * @return Velikost v bajtech (blocks * FSMZ_SECTOR_SIZE).
 */
uint32_t fsmz_size_from_blocks ( uint16_t blocks ) {
    return ( (uint32_t) blocks * FSMZ_SECTOR_SIZE );
}


/**
 * @brief Vypočítá počet potřebných alokačních bloků pro zadanou velikost.
 *
 * Zaokrouhluje nahoru - pokud size není násobkem FSMZ_SECTOR_SIZE,
 * přidá jeden blok navíc.
 *
 * @param size Velikost v bajtech.
 * @return Počet potřebných alokačních bloků.
 */
uint16_t fsmz_blocks_from_size ( uint32_t size ) {
    uint16_t blocks = ( size % FSMZ_SECTOR_SIZE ) ? ( ( size / FSMZ_SECTOR_SIZE ) + 1 ) : ( size / FSMZ_SECTOR_SIZE );
    return blocks;
}


/**
 * @brief Naplní seznam souvislým úsekem bloků.
 *
 * Interní funkce fsmz_file_blocks(): dřívější výpočet obsazení souboru
 * (fsmz_blocks_from_size(fsize) bloků od block), useknutý na posledním
 * čísle bloku 0xFFFF.
 *
 * @param fsize Velikost souboru v bajtech.
 * @param block První blok.
 * @param[out] list Výstupní pole.
 * @param list_max Kapacita pole.
 * @param[out] count Počet bloků v list.
 * @return MZDSK_RES_OK, nebo MZDSK_RES_BUFFER_SMALL.
 */
static en_MZDSK_RES fsmz_file_blocks_contiguous ( uint16_t fsize, uint16_t block,
                                                  uint16_t *list, uint16_t list_max, uint16_t *count ) {
    uint16_t n = fsmz_blocks_from_size ( fsize );
    /* úsek končí na posledním čísle bloku, nepřetéká na 0 */
    if ( (uint32_t) block + n > FSMZ_BLOCK_NUMBERS ) n = (uint16_t) ( FSMZ_BLOCK_NUMBERS - block );
    if ( n > list_max ) return MZDSK_RES_BUFFER_SMALL;
    for ( uint16_t i = 0; i < n; i++ ) {
        list [ i ] = (uint16_t) ( block + i );
    }
    *count = n;
    return MZDSK_RES_OK;
}


/**
 * @brief Zkusí soubor vyložit jako řetěz bloků (FSMZ_FTYPE_BSD).
 *
 * Interní funkce fsmz_file_blocks(). Řetěz musí mít právě
 * floor(fsize / 254) + 1 bloků v rozsahu first_block až last_block, bez
 * opakování, a poslední odkaz musí být 0.
 *
 * @param disc Otevřený disk.
 * @param fsize Délka dat bez odkazů.
 * @param block První blok řetězu.
 * @param first_block Nejnižší platný blok.
 * @param last_block Nejvyšší platný blok.
 * @param[out] list Výstupní pole (zapisuje se jen při *valid == 1).
 * @param list_max Kapacita pole.
 * @param[out] count Počet bloků v list.
 * @param[out] valid 1 = řetěz prošel kontrolou, 0 = nepoužitelný.
 * @return MZDSK_RES_OK (i pro neplatný řetěz), MZDSK_RES_BUFFER_SMALL
 *         jen pro platný řetěz, který se do list nevejde, nebo chyba čtení
 *         sektoru. Řetěz se ověřuje v lokálním poli, takže neplatný řetěz
 *         delší než list_max nebrání souvislému náhradnímu tvaru.
 */
static en_MZDSK_RES fsmz_file_blocks_chain ( st_MZDSK_DISC *disc, uint16_t fsize, uint16_t block,
                                             uint16_t first_block, uint16_t last_block,
                                             uint16_t *list, uint16_t list_max, uint16_t *count, int *valid ) {
    uint8_t buf [ FSMZ_SECTOR_SIZE ];
    uint16_t chain [ FSMZ_CHAIN_BLOCKS_MAX ];
    const uint16_t n = (uint16_t) ( fsize / FSMZ_CHAIN_DATA_SIZE + 1 );
    uint16_t cur = block;

    *valid = 0;

    for ( uint16_t i = 0; i < n; i++ ) {
        if ( cur < first_block || cur > last_block ) return MZDSK_RES_OK;
        for ( uint16_t j = 0; j < i; j++ ) {
            if ( chain [ j ] == cur ) return MZDSK_RES_OK;
        }
        chain [ i ] = cur;

        en_MZDSK_RES err = fsmz_read_block ( disc, cur, buf );
        if ( err ) return err;
        uint16_t next = (uint16_t) ( buf [ FSMZ_CHAIN_DATA_SIZE ] | ( buf [ FSMZ_CHAIN_DATA_SIZE + 1 ] << 8 ) );

        if ( i + 1 == n ) {
            if ( next != 0 ) return MZDSK_RES_OK;
        } else {
            if ( next == 0 ) return MZDSK_RES_OK;
            cur = next;
        }
    }

    if ( n > list_max ) return MZDSK_RES_BUFFER_SMALL;
    memcpy ( list, chain, n * sizeof ( uint16_t ) );
    *count = n;
    *valid = 1;
    return MZDSK_RES_OK;
}


/**
 * @brief Zkusí soubor vyložit jako index s úseky (FSMZ_FTYPE_BRD).
 *
 * Interní funkce fsmz_file_blocks(). Index musí ležet v rozsahu,
 * položky 0 až (fsize - 1) / 128 musí být nenulové s úsekem celým
 * v rozsahu a bez překryvu s indexem i mezi sebou, ostatní položky nulové.
 *
 * @param disc Otevřený disk.
 * @param fsize Nejvyšší číslo záznamu.
 * @param block Indexový blok.
 * @param first_block Nejnižší platný blok.
 * @param last_block Nejvyšší platný blok.
 * @param[out] list Výstupní pole (obsah platí jen při *valid == 1).
 * @param list_max Kapacita pole.
 * @param[out] count Počet bloků v list.
 * @param[out] valid 1 = index prošel kontrolou, 0 = nepoužitelný.
 * @return MZDSK_RES_OK (i pro neplatný index), MZDSK_RES_BUFFER_SMALL,
 *         nebo chyba čtení sektoru.
 */
static en_MZDSK_RES fsmz_file_blocks_indexed ( st_MZDSK_DISC *disc, uint16_t fsize, uint16_t block,
                                               uint16_t first_block, uint16_t last_block,
                                               uint16_t *list, uint16_t list_max, uint16_t *count, int *valid ) {
    uint8_t buf [ FSMZ_SECTOR_SIZE ];
    uint16_t segs [ FSMZ_INDEX_ENTRIES ];
    const uint32_t nseg = ( (uint32_t) fsize + FSMZ_INDEX_RECORDS_PER_SEGMENT - 1 ) / FSMZ_INDEX_RECORDS_PER_SEGMENT;

    *valid = 0;
    if ( nseg > FSMZ_INDEX_ENTRIES ) return MZDSK_RES_OK;
    if ( block < first_block || block > last_block ) return MZDSK_RES_OK;

    en_MZDSK_RES err = fsmz_read_block ( disc, block, buf );
    if ( err ) return err;

    for ( uint32_t i = 0; i < FSMZ_INDEX_ENTRIES; i++ ) {
        uint16_t e = (uint16_t) ( buf [ i * 2 ] | ( buf [ i * 2 + 1 ] << 8 ) );
        if ( i >= nseg ) {
            if ( e != 0 ) return MZDSK_RES_OK;
            continue;
        }
        /* úsek celý v rozsahu (pozor na přetečení e + 15) */
        if ( e == 0 || e < first_block || e > last_block
             || ( last_block - e ) < ( FSMZ_INDEX_SEGMENT_BLOCKS - 1 ) ) return MZDSK_RES_OK;
        /* index nesmí ležet v úseku */
        if ( (uint32_t) block >= e && (uint32_t) block < (uint32_t) e + FSMZ_INDEX_SEGMENT_BLOCKS ) return MZDSK_RES_OK;
        /* úseky se nesmí překrývat (počítáno v uint32_t, bez přetečení) */
        for ( uint32_t j = 0; j < i; j++ ) {
            uint32_t lo = ( segs [ j ] > e ) ? segs [ j ] : e;
            uint32_t hi_j = (uint32_t) segs [ j ] + FSMZ_INDEX_SEGMENT_BLOCKS;
            uint32_t hi_e = (uint32_t) e + FSMZ_INDEX_SEGMENT_BLOCKS;
            uint32_t hi = ( hi_j < hi_e ) ? hi_j : hi_e;
            if ( lo < hi ) return MZDSK_RES_OK;
        }
        segs [ i ] = e;
    }

    const uint32_t n = 1 + nseg * FSMZ_INDEX_SEGMENT_BLOCKS;
    if ( n > list_max ) return MZDSK_RES_BUFFER_SMALL;

    list [ 0 ] = block;
    for ( uint32_t i = 0; i < nseg; i++ ) {
        for ( uint16_t b = 0; b < FSMZ_INDEX_SEGMENT_BLOCKS; b++ ) {
            list [ 1 + i * FSMZ_INDEX_SEGMENT_BLOCKS + b ] = (uint16_t) ( segs [ i ] + b );
        }
    }
    *count = (uint16_t) n;
    *valid = 1;
    return MZDSK_RES_OK;
}


/**
 * @brief Vypíše bloky, které soubor skutečně zabírá, podle jeho rozložení.
 *
 * Řetěz (FSMZ_FTYPE_BSD) a index s úseky (FSMZ_FTYPE_BRD) se použijí jen
 * po přísné kontrole tvaru, jinak souvislý úsek jako dřív. Podrobný
 * kontrakt viz deklarace v mzdsk_ipldisk.h.
 *
 * @param disc Otevřený disk. Nesmí být NULL.
 * @param ftype Typ souboru z adresářové položky.
 * @param fsize Pole fsize z adresářové položky.
 * @param block Pole block z adresářové položky.
 * @param first_block Nejnižší platný blok dat (obvykle DINFO farea).
 * @param last_block Nejvyšší platný blok (fsmz_last_usable_block(), u repair DINFO blocks z geometrie).
 * @param[out] list Výstupní pole čísel bloků.
 * @param list_max Kapacita pole list.
 * @param[out] count Počet bloků v list. Nesmí být NULL.
 * @param[out] layout Zjištěné rozložení; smí být NULL.
 * @return MZDSK_RES_OK, MZDSK_RES_BUFFER_SMALL, MZDSK_RES_INVALID_PARAM,
 *         nebo chyba čtení sektoru.
 */
en_MZDSK_RES fsmz_file_blocks ( st_MZDSK_DISC *disc, uint8_t ftype, uint16_t fsize, uint16_t block,
                                uint16_t first_block, uint16_t last_block,
                                uint16_t *list, uint16_t list_max, uint16_t *count,
                                en_FSMZ_FILE_LAYOUT *layout ) {
    en_MZDSK_RES err;
    int valid = 0;

    if ( disc == NULL || list == NULL || count == NULL ) return MZDSK_RES_INVALID_PARAM;
    *count = 0;

    if ( ftype == FSMZ_FTYPE_BSD ) {
        err = fsmz_file_blocks_chain ( disc, fsize, block, first_block, last_block, list, list_max, count, &valid );
        if ( err ) return err;
        if ( valid ) {
            if ( layout ) *layout = FSMZ_FILE_LAYOUT_CHAIN;
            return MZDSK_RES_OK;
        }
    } else if ( ftype == FSMZ_FTYPE_BRD ) {
        err = fsmz_file_blocks_indexed ( disc, fsize, block, first_block, last_block, list, list_max, count, &valid );
        if ( err ) return err;
        if ( valid ) {
            if ( layout ) *layout = FSMZ_FILE_LAYOUT_INDEXED;
            return MZDSK_RES_OK;
        }
    }

    if ( layout ) *layout = FSMZ_FILE_LAYOUT_CONTIGUOUS;
    return fsmz_file_blocks_contiguous ( fsize, block, list, list_max, count );
}


/**
 * @brief Uvolní paměť rozpisu z fsmz_dir_blocks_build().
 *
 * @param db Rozpis. Smí být NULL.
 */
void fsmz_dir_blocks_free ( st_FSMZ_DIR_BLOCKS *db ) {
    if ( db == NULL ) return;
    for ( uint16_t i = 0; i < db->items_count; i++ ) {
        free ( db->items [ i ].list );
        db->items [ i ].list = NULL;
        db->items [ i ].count = 0;
        free ( db->items [ i ].shape );
        db->items [ i ].shape = NULL;
        db->items [ i ].shape_count = 0;
    }
    db->items_count = 0;
    free ( db->claims );
    db->claims = NULL;
}


/**
 * @brief Přičte nebo odečte seznam bloků v počítadlech obsazení.
 *
 * @param claims Pole FSMZ_BLOCK_NUMBERS počítadel.
 * @param list Bloky.
 * @param count Počet bloků.
 * @param add 1 = přičíst, 0 = odečíst.
 */
static void fsmz_claims_apply ( uint8_t *claims, const uint16_t *list, uint16_t count, int add ) {
    for ( uint16_t i = 0; i < count; i++ ) {
        if ( add ) {
            claims [ list [ i ] ]++;
        } else {
            claims [ list [ i ] ]--;
        }
    }
}


/**
 * @brief Nastaví položce rozpisu seznam bloků (kopie do nové alokace).
 *
 * @param item Položka rozpisu; dosavadní list se uvolní.
 * @param list Bloky.
 * @param count Počet bloků.
 * @param layout Rozložení.
 * @return MZDSK_RES_OK, nebo MZDSK_RES_UNKNOWN_ERROR při nedostatku paměti.
 */
static en_MZDSK_RES fsmz_dir_blocks_item_set ( st_FSMZ_DIR_BLOCKS_ITEM *item, const uint16_t *list,
                                               uint16_t count, en_FSMZ_FILE_LAYOUT layout ) {
    uint16_t *copy = NULL;
    if ( count ) {
        copy = (uint16_t *) malloc ( count * sizeof ( uint16_t ) );
        if ( copy == NULL ) return MZDSK_RES_UNKNOWN_ERROR;
        memcpy ( copy, list, count * sizeof ( uint16_t ) );
    }
    free ( item->list );
    item->list = copy;
    item->count = count;
    item->layout = layout;
    return MZDSK_RES_OK;
}


/**
 * @brief Zjistí, zda je blok v bitmapě DINFO obsazený.
 *
 * @param dinfo DINFO v paměti. Nesmí být NULL.
 * @param block Číslo bloku.
 * @return 1 = bit bloku je nastavený, 0 = volný nebo mimo bitmapu.
 */
int fsmz_dinfo_block_is_set ( const st_FSMZ_DINFO_BLOCK *dinfo, uint16_t block ) {
    if ( block < dinfo->farea ) return 0;
    uint32_t rel = (uint32_t) block - dinfo->farea;
    if ( rel >= FSMZ_FAREA_BITMAP_SIZE * 8 ) return 0;
    return ( dinfo->map [ rel / 8 ] >> ( rel % 8 ) ) & 1;
}


/**
 * @brief Vytvoří rozpis obsazení bloků všemi soubory adresáře s vyřešením konfliktů.
 *
 * Postup a kontrakt viz deklarace v mzdsk_ipldisk.h. Referenční obsazení
 * (pref) tvoří výchozí rozložení všech souborů a bootstrap; rozhodnutí
 * o každém souboru se počítá jen proti pref, proto nezávisí na pořadí.
 *
 * @param disc Otevřený disk. Nesmí být NULL.
 * @param fsmz_dir_items Maximální počet položek adresáře.
 * @param first_block Nejnižší platný blok dat.
 * @param last_block Nejvyšší platný blok.
 * @param bitmap_hint DINFO s bitmapou z disku; smí být NULL.
 * @param[out] out Rozpis (při chybě uvolněný).
 * @return MZDSK_RES_OK, chyba čtení IPLPRO nebo adresáře,
 *         MZDSK_RES_UNKNOWN_ERROR (paměť), MZDSK_RES_INVALID_PARAM.
 */
en_MZDSK_RES fsmz_dir_blocks_build ( st_MZDSK_DISC *disc, uint8_t fsmz_dir_items,
                                     uint16_t first_block, uint16_t last_block,
                                     const st_FSMZ_DINFO_BLOCK *bitmap_hint,
                                     st_FSMZ_DIR_BLOCKS *out ) {
    en_MZDSK_RES err;
    st_FSMZ_IPLPRO_BLOCK iplpro;
    st_FSMZ_DIR dir;
    st_FSMZ_DIR_ITEM *diritem;
    uint16_t *list = NULL;
    uint16_t *contig = NULL;
    uint8_t *pref = NULL;
    uint8_t *mark = NULL;
    uint8_t cand [ FSMZ_IPLDISK_MAX_DIR_ITEMS ];
    uint8_t conflict [ FSMZ_IPLDISK_MAX_DIR_ITEMS ];

    if ( disc == NULL || out == NULL ) return MZDSK_RES_INVALID_PARAM;
    memset ( out, 0x00, sizeof ( *out ) );
    if ( fsmz_dir_items > FSMZ_IPLDISK_MAX_DIR_ITEMS ) return MZDSK_RES_INVALID_PARAM;
    out->first_block = first_block;
    out->last_block = last_block;

    out->claims = (uint8_t *) calloc ( FSMZ_BLOCK_NUMBERS, 1 );
    pref = (uint8_t *) calloc ( FSMZ_BLOCK_NUMBERS, 1 );
    mark = (uint8_t *) calloc ( FSMZ_BLOCK_NUMBERS, 1 );
    list = (uint16_t *) malloc ( FSMZ_DIR_BLOCKS_ITEM_MAX * sizeof ( uint16_t ) );
    contig = (uint16_t *) malloc ( FSMZ_FILE_BLOCKS_MAX * sizeof ( uint16_t ) );
    if ( out->claims == NULL || pref == NULL || mark == NULL || list == NULL || contig == NULL ) {
        err = MZDSK_RES_UNKNOWN_ERROR;
        goto fail;
    }

    /* bootstrap ve FAREA zabírá souvislý úsek (do pref i claims) */
    err = fsmz_read_iplpro ( disc, &iplpro );
    if ( err ) goto fail;
    if ( iplpro.ftype == 0x03 && 0 == memcmp ( iplpro.iplpro, "IPLPRO", 6 ) && iplpro.block >= first_block ) {
        uint16_t n = 0;
        fsmz_file_blocks_contiguous ( iplpro.fsize, iplpro.block, list, FSMZ_FILE_BLOCKS_MAX, &n );
        out->boot_block = iplpro.block;
        out->boot_count = n;
        fsmz_claims_apply ( pref, list, n, 1 );
        fsmz_claims_apply ( out->claims, list, n, 1 );
    }

    /* položky adresáře (disc->cache drží aktuální blok adresáře) */
    err = fsmz_open_dir ( disc, &dir );
    if ( err ) goto fail;
    while ( 1 ) {
        diritem = fsmz_read_dir ( disc, &dir, fsmz_dir_items, &err );
        if ( err ) break;
        if ( diritem->ftype && out->items_count < FSMZ_IPLDISK_MAX_DIR_ITEMS ) {
            st_FSMZ_DIR_BLOCKS_ITEM *it = &out->items [ out->items_count++ ];
            it->position = (uint8_t) ( dir.position - 1 );
            it->ftype = diritem->ftype;
            it->fsize = diritem->fsize;
            it->block = diritem->block;
        }
    }
    if ( err != MZDSK_RES_FILE_NOT_FOUND ) goto fail;

    /* výchozí rozložení -> list a pref; chyba čtení = UNREADABLE, souvislý úsek */
    for ( uint16_t i = 0; i < out->items_count; i++ ) {
        st_FSMZ_DIR_BLOCKS_ITEM *it = &out->items [ i ];
        uint16_t n = 0;
        en_FSMZ_FILE_LAYOUT layout = FSMZ_FILE_LAYOUT_CONTIGUOUS;
        err = fsmz_file_blocks ( disc, it->ftype, it->fsize, it->block, first_block, last_block,
                                 list, FSMZ_FILE_BLOCKS_MAX, &n, &layout );
        if ( err ) {
            layout = FSMZ_FILE_LAYOUT_CONTIGUOUS;
            it->state = FSMZ_DIR_BLOCKS_UNREADABLE;
            out->unreadable_count++;
            err = fsmz_file_blocks_contiguous ( it->fsize, it->block, list, FSMZ_FILE_BLOCKS_MAX, &n );
            if ( err ) goto fail;
        }
        it->shape_valid = ( layout != FSMZ_FILE_LAYOUT_CONTIGUOUS );
        err = fsmz_dir_blocks_item_set ( it, list, n, layout );
        if ( err ) goto fail;
        if ( it->shape_valid && n ) {
            it->shape = (uint16_t *) malloc ( n * sizeof ( uint16_t ) );
            if ( it->shape == NULL ) {
                err = MZDSK_RES_UNKNOWN_ERROR;
                goto fail;
            }
            memcpy ( it->shape, list, n * sizeof ( uint16_t ) );
            it->shape_count = n;
        }
        fsmz_claims_apply ( pref, it->list, it->count, 1 );
    }

    /* Rozhodnutí proti pevnému pref (nezávislé na pořadí položek).
       1. konflikt a kandidát na přepnutí; 2. kandidát, který sdílí blok
       s jiným kandidátem, se nepřepne; 3. přepnutí nebo sjednocení. */
    memset ( cand, 0, sizeof ( cand ) );
    memset ( conflict, 0, sizeof ( conflict ) );
    for ( uint16_t i = 0; i < out->items_count; i++ ) {
        st_FSMZ_DIR_BLOCKS_ITEM *it = &out->items [ i ];
        if ( !it->shape_valid ) continue;
        for ( uint16_t k = 0; k < it->shape_count && !conflict [ i ]; k++ ) {
            if ( pref [ it->shape [ k ] ] > 1 ) conflict [ i ] = 1;
        }
        if ( !conflict [ i ] || bitmap_hint == NULL ) continue;

        uint16_t n = 0;
        err = fsmz_file_blocks_contiguous ( it->fsize, it->block, contig, FSMZ_FILE_BLOCKS_MAX, &n );
        if ( err ) goto fail;
        for ( uint16_t k = 0; k < it->shape_count; k++ ) mark [ it->shape [ k ] ] = 1;
        int ok = 1;
        for ( uint16_t k = 0; k < n && ok; k++ ) {
            uint16_t b = contig [ k ];
            if ( !mark [ b ] && pref [ b ] > 0 ) ok = 0;
            if ( !fsmz_dinfo_block_is_set ( bitmap_hint, b ) ) ok = 0;
        }
        for ( uint16_t k = 0; k < it->shape_count; k++ ) mark [ it->shape [ k ] ] = 0;
        cand [ i ] = (uint8_t) ok;
    }

    for ( uint16_t i = 0; i < out->items_count; i++ ) {
        if ( !cand [ i ] ) continue;
        st_FSMZ_DIR_BLOCKS_ITEM *it = &out->items [ i ];
        int shared = 0;
        for ( uint16_t k = 0; k < it->shape_count; k++ ) mark [ it->shape [ k ] ] = 1;
        for ( uint16_t j = 0; j < out->items_count && !shared; j++ ) {
            if ( j == i || !cand [ j ] ) continue;
            const st_FSMZ_DIR_BLOCKS_ITEM *other = &out->items [ j ];
            for ( uint16_t k = 0; k < other->shape_count && !shared; k++ ) {
                if ( mark [ other->shape [ k ] ] ) shared = 1;
            }
        }
        for ( uint16_t k = 0; k < it->shape_count; k++ ) mark [ it->shape [ k ] ] = 0;
        /* 2 = kandidát bez souběhu, přepne se */
        if ( !shared ) cand [ i ] = 2;
    }

    for ( uint16_t i = 0; i < out->items_count; i++ ) {
        st_FSMZ_DIR_BLOCKS_ITEM *it = &out->items [ i ];
        if ( !conflict [ i ] ) continue;

        uint16_t n = 0;
        err = fsmz_file_blocks_contiguous ( it->fsize, it->block, contig, FSMZ_FILE_BLOCKS_MAX, &n );
        if ( err ) goto fail;

        if ( cand [ i ] == 2 ) {
            it->state = FSMZ_DIR_BLOCKS_DEMOTED;
            err = fsmz_dir_blocks_item_set ( it, contig, n, it->layout );
            if ( err ) goto fail;
        } else {
            /* tvar, za ním bloky souvislého úseku mimo tvar (bez opakování) */
            uint16_t total = it->shape_count;
            memcpy ( list, it->shape, it->shape_count * sizeof ( uint16_t ) );
            for ( uint16_t k = 0; k < it->shape_count; k++ ) mark [ it->shape [ k ] ] = 1;
            for ( uint16_t k = 0; k < n; k++ ) {
                if ( !mark [ contig [ k ] ] ) list [ total++ ] = contig [ k ];
            }
            for ( uint16_t k = 0; k < it->shape_count; k++ ) mark [ it->shape [ k ] ] = 0;
            it->state = FSMZ_DIR_BLOCKS_UNCERTAIN;
            err = fsmz_dir_blocks_item_set ( it, list, total, it->layout );
            if ( err ) goto fail;
        }
    }

    for ( uint16_t i = 0; i < out->items_count; i++ ) {
        fsmz_claims_apply ( out->claims, out->items [ i ].list, out->items [ i ].count, 1 );
    }

    free ( list );
    free ( contig );
    free ( pref );
    free ( mark );
    return MZDSK_RES_OK;

fail:
    free ( list );
    free ( contig );
    free ( pref );
    free ( mark );
    fsmz_dir_blocks_free ( out );
    return err;
}


/**
 * @brief Rozložení, podle kterého se čtou a přesouvají data souboru z rozpisu.
 *
 * @param it Položka rozpisu. Nesmí být NULL.
 * @return Rozložení dat (viz deklarace).
 */
en_FSMZ_FILE_LAYOUT fsmz_dir_blocks_data_layout ( const st_FSMZ_DIR_BLOCKS_ITEM *it ) {
    if ( it->shape_valid && it->state != FSMZ_DIR_BLOCKS_DEMOTED ) return it->layout;
    return FSMZ_FILE_LAYOUT_CONTIGUOUS;
}


/**
 * @brief Délka dat souboru v bajtech podle rozložení.
 *
 * @param layout Rozložení dat.
 * @param fsize Pole fsize položky adresáře.
 * @return Délka dat v bajtech.
 */
uint32_t fsmz_file_data_size ( en_FSMZ_FILE_LAYOUT layout, uint16_t fsize ) {
    if ( layout == FSMZ_FILE_LAYOUT_INDEXED ) return (uint32_t) fsize * FSMZ_RECORD_SIZE;
    return fsize;
}


/**
 * @brief Přečte data souboru podle rozložení z rozpisu.
 *
 * Kontrakt viz deklarace v mzdsk_ipldisk.h.
 *
 * @param disc Otevřený disk.
 * @param it Položka rozpisu.
 * @param[out] dst Cílový buffer.
 * @param dst_size Kapacita dst.
 * @param[out] out_size Délka dat.
 * @param[out] layout Použité rozložení; smí být NULL.
 * @return MZDSK_RES_OK nebo chybový kód.
 */
en_MZDSK_RES fsmz_read_file_data ( st_MZDSK_DISC *disc, const st_FSMZ_DIR_BLOCKS_ITEM *it,
                                   uint8_t *dst, uint32_t dst_size, uint32_t *out_size,
                                   en_FSMZ_FILE_LAYOUT *layout ) {
    uint8_t buf [ FSMZ_SECTOR_SIZE ];
    en_MZDSK_RES err;

    if ( disc == NULL || it == NULL || out_size == NULL ) return MZDSK_RES_INVALID_PARAM;

    const en_FSMZ_FILE_LAYOUT lay = fsmz_dir_blocks_data_layout ( it );
    const uint32_t size = fsmz_file_data_size ( lay, it->fsize );
    *out_size = size;
    if ( layout ) *layout = lay;

    if ( it->state == FSMZ_DIR_BLOCKS_UNREADABLE ) return MZDSK_RES_DSK_ERROR;
    if ( size > dst_size ) return MZDSK_RES_BUFFER_SMALL;
    if ( size == 0 ) return MZDSK_RES_OK;
    if ( dst == NULL ) return MZDSK_RES_INVALID_PARAM;

    if ( lay == FSMZ_FILE_LAYOUT_CHAIN ) {
        uint32_t done = 0;
        for ( uint16_t k = 0; k < it->shape_count && done < size; k++ ) {
            err = fsmz_read_block ( disc, it->shape [ k ], buf );
            if ( err ) return err;
            uint32_t n = size - done;
            if ( n > FSMZ_CHAIN_DATA_SIZE ) n = FSMZ_CHAIN_DATA_SIZE;
            memcpy ( dst + done, buf, n );
            done += n;
        }
        return ( done == size ) ? MZDSK_RES_OK : MZDSK_RES_UNKNOWN_ERROR;
    }

    if ( lay == FSMZ_FILE_LAYOUT_INDEXED ) {
        /* shape = index, pak úseky po 16 blocích v pořadí položek indexu; 8 záznamů na blok */
        const uint32_t per_block = FSMZ_SECTOR_SIZE / FSMZ_RECORD_SIZE;
        for ( uint32_t r = 0; r < it->fsize; r += per_block ) {
            uint32_t seg = r / FSMZ_INDEX_RECORDS_PER_SEGMENT;
            uint32_t blk = ( r % FSMZ_INDEX_RECORDS_PER_SEGMENT ) / per_block;
            uint32_t k = 1 + seg * FSMZ_INDEX_SEGMENT_BLOCKS + blk;
            if ( k >= it->shape_count ) return MZDSK_RES_UNKNOWN_ERROR;
            err = fsmz_read_block ( disc, it->shape [ k ], buf );
            if ( err ) return err;
            uint32_t off = r * FSMZ_RECORD_SIZE;
            uint32_t n = size - off;
            if ( n > FSMZ_SECTOR_SIZE ) n = FSMZ_SECTOR_SIZE;
            memcpy ( dst + off, buf, n );
        }
        return MZDSK_RES_OK;
    }

    return fsmz_read_blocks ( disc, it->block, (uint16_t) size, dst );
}


/**
 * @brief Přečte data souboru na pozici adresáře.
 *
 * Kontrakt viz deklarace v mzdsk_ipldisk.h.
 *
 * @param disc Otevřený disk.
 * @param fsmz_dir_items Maximální počet položek adresáře.
 * @param position Pozice položky (1 až fsmz_dir_items).
 * @param[out] dst Cílový buffer.
 * @param dst_size Kapacita dst.
 * @param[out] out_size Délka dat.
 * @param[out] layout Použité rozložení; smí být NULL.
 * @return MZDSK_RES_OK nebo chybový kód.
 */
en_MZDSK_RES fsmz_read_file_by_position ( st_MZDSK_DISC *disc, uint8_t fsmz_dir_items, uint8_t position,
                                          uint8_t *dst, uint32_t dst_size, uint32_t *out_size,
                                          en_FSMZ_FILE_LAYOUT *layout ) {
    st_FSMZ_DINFO_BLOCK dinfo;
    st_FSMZ_DIR_BLOCKS db;

    if ( disc == NULL || out_size == NULL ) return MZDSK_RES_INVALID_PARAM;
    *out_size = 0;

    en_MZDSK_RES err = fsmz_read_dinfo ( disc, &dinfo );
    if ( err ) return err;
    err = fsmz_dir_blocks_build ( disc, fsmz_dir_items, dinfo.farea, fsmz_last_usable_block ( disc, &dinfo ), &dinfo, &db );
    if ( err ) return err;

    err = MZDSK_RES_FILE_NOT_FOUND;
    for ( uint16_t i = 0; i < db.items_count; i++ ) {
        if ( db.items [ i ].position != position ) continue;
        err = fsmz_read_file_data ( disc, &db.items [ i ], dst, dst_size, out_size, layout );
        break;
    }
    fsmz_dir_blocks_free ( &db );
    return err;
}


/**
 * @brief Volné místo pro výpis jako DIR v BASICu: blocks - used (0 při used >= blocks).
 *
 * Blok s číslem blocks BASIC nepoužívá (měřeno), proto ne blocks + 1 - used.
 *
 * @param dinfo DINFO v paměti. Nesmí být NULL.
 * @return Počet volných bloků podle čítače used.
 */
uint16_t fsmz_dinfo_free_blocks ( const st_FSMZ_DINFO_BLOCK *dinfo ) {
    return ( dinfo->used < dinfo->blocks ) ? (uint16_t) ( dinfo->blocks - dinfo->used ) : 0;
}


/**
 * @brief Nejvyšší blok, který lze na disku číst a evidovat v bitmapě.
 *
 * @param disc Otevřený disk. Nesmí být NULL.
 * @param dinfo DINFO v paměti (použije se farea). Nesmí být NULL.
 * @return Číslo nejvyššího použitelného bloku.
 */
uint16_t fsmz_last_usable_block ( st_MZDSK_DISC *disc, const st_FSMZ_DINFO_BLOCK *dinfo ) {
    uint32_t last = (uint32_t) dinfo->farea + FSMZ_FAREA_BITMAP_SIZE * 8 - 1;
    if ( disc->tracks_rules != NULL ) {
        uint32_t sectors = (uint32_t) disc->tracks_rules->total_tracks * FSMZ_SECTORS_ON_TRACK;
        if ( sectors == 0 ) return 0;
        if ( last > sectors - 1 ) last = sectors - 1;
    }
    return (uint16_t) last;
}


/**
 * @brief Aktualizuje volume_number v DINFO bloku na disku.
 *
 * Přečte DINFO z disku, změní volume_number a zapíše zpět.
 * Používá disc->cache jako pracovní buffer.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param volume_number Nová hodnota volume_number (0 = master, >0 = slave).
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_update_dinfo_volume_number ( st_MZDSK_DISC *disc, uint8_t volume_number ) {

    en_MZDSK_RES err;
    st_FSMZ_DINFO_BLOCK *dinfo_bl = (st_FSMZ_DINFO_BLOCK*) disc->cache;

    err = fsmz_read_dinfo ( disc, dinfo_bl );
    if ( err ) return err;

    dinfo_bl->volume_number = volume_number;

    return fsmz_write_dinfo ( disc, dinfo_bl );
}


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
void fsmz_update_farea_bitmap ( uint8_t *map, uint8_t setres, uint16_t farea_block, uint16_t count_blocks ) {

    uint16_t map_byte = ( farea_block / 8 );
    uint8_t map_bit = ( farea_block & 0x07 );
    uint8_t i = 1 << map_bit;

    while ( count_blocks-- ) {

        if ( setres == FSMZ_DINFO_BITMAP_RESET ) {
            map [ map_byte ] &= ~i;
        } else {
            map [ map_byte ] |= i;
        };

        map_bit++;

        if ( map_bit == 0x08 ) {
            map_bit = 0;
            map_byte++;
            i = 1;
        } else {
            i = i << 1;
        };
    };
}


/**
 * @brief Označí nebo uvolní v DINFO v paměti bloky ze seznamu a upraví čítač used.
 *
 * Bloky mimo bitmapu přeskočí; used změní o počet bloků, jejichž bit
 * se skutečně změnil, při uvolňování nejde pod 0. Na disk nezapisuje.
 *
 * @param dinfo DINFO v paměti. Nesmí být NULL.
 * @param setres FSMZ_DINFO_BITMAP_SET nebo FSMZ_DINFO_BITMAP_RESET.
 * @param list Absolutní čísla bloků.
 * @param count Počet bloků v list.
 * @return Počet bloků, jejichž bit se změnil.
 */
uint16_t fsmz_update_dinfo_blocks_list ( st_FSMZ_DINFO_BLOCK *dinfo, uint8_t setres,
                                         const uint16_t *list, uint16_t count ) {
    uint16_t done = 0;

    for ( uint16_t i = 0; i < count; i++ ) {
        if ( list [ i ] < dinfo->farea ) continue;
        uint16_t rel = (uint16_t) ( list [ i ] - dinfo->farea );
        if ( rel >= FSMZ_FAREA_BITMAP_SIZE * 8 ) continue;
        int is_set = ( dinfo->map [ rel / 8 ] >> ( rel % 8 ) ) & 1;
        if ( is_set == ( setres == FSMZ_DINFO_BITMAP_SET ) ) continue;
        fsmz_update_farea_bitmap ( (uint8_t *) &dinfo->map, setres, rel, 1 );
        done++;
    }

    if ( setres == FSMZ_DINFO_BITMAP_RESET ) {
        dinfo->used = ( dinfo->used > done ) ? (uint16_t) ( dinfo->used - done ) : 0;
    } else {
        dinfo->used = (uint16_t) ( dinfo->used + done );
    }
    return done;
}


/**
 * @brief Aktualizuje DINFO bitmapu na disku pro zadaný rozsah bloků.
 *
 * Přečte DINFO z disku, aktualizuje počítadlo obsazených bloků (used)
 * a bitmapu souborové oblasti, pak zapíše DINFO zpět na disk.
 * Číslo bloku se automaticky přepočítá relativně k farea.
 *
 * Pokud blok leží mimo souborovou oblast (před farea nebo za koncem
 * bitmapy), funkce se tiše vrátí s MZDSK_RES_OK bez modifikace disku.
 * Tím se bezpečně ošetří volání s bloky v boot tracku (např. mini bootstrap
 * s block=1), které do FAREA bitmapy nepatří.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param setres FSMZ_DINFO_BITMAP_SET (obsadit) nebo FSMZ_DINFO_BITMAP_RESET (uvolnit).
 * @param block Absolutní číslo alokačního bloku.
 * @param count_blocks Počet bloků k označení.
 * @return MZDSK_RES_OK při úspěchu, jinak chybový kód.
 */
en_MZDSK_RES fsmz_update_dinfo_farea_bitmap ( st_MZDSK_DISC *disc, uint8_t setres, uint16_t block, uint16_t count_blocks ) {

    en_MZDSK_RES err;
    st_FSMZ_DINFO_BLOCK *dinfo_bl = (st_FSMZ_DINFO_BLOCK*) disc->cache;

    err = fsmz_read_dinfo ( disc, dinfo_bl );
    if ( err ) return err;

    /* Blok musí ležet ve FAREA - bloky v boot tracku do bitmapy nepatří */
    if ( block < dinfo_bl->farea ) {
        return MZDSK_RES_OK;
    }

    uint16_t farea_block = block - dinfo_bl->farea;

    /* Kontrola rozsahu bitmapy */
    if ( ( farea_block + count_blocks ) > ( FSMZ_FAREA_BITMAP_SIZE * 8 ) ) {
        return MZDSK_RES_OK;
    }

    if ( setres == FSMZ_DINFO_BITMAP_RESET ) {
        dinfo_bl->used -= count_blocks;
    } else {
        dinfo_bl->used += count_blocks;
    }

    fsmz_update_farea_bitmap ( ( uint8_t* ) & dinfo_bl->map, setres, farea_block, count_blocks );

    return fsmz_write_dinfo ( disc, dinfo_bl );
}


/**
 * @brief Smaže soubor z disku podle jména v Sharp MZ ASCII.
 *
 * Standardní hodnota fsmz_dir_items je 63 pro MZ-800 Disc BASIC.
 * IPLDISK pracuje s adresářem o velikosti 16 sektorů a fsmz_dir_items je 127.
 *
 * Nastaví ftype na 0 v adresáři, uvolní v DINFO bitmapě bloky, které
 * soubor skutečně zabírá, a sníží čítač used o počet skutečně uvolněných
 * bitů. Bloky určí rozpis fsmz_dir_blocks_build() s bitmapou z disku
 * (řetěz u ftype 03h, index a úseky u ftype 04h, jinak souvislý úsek;
 * u nerozhodnutelného konfliktu sjednocení obou výkladů) a uvolní se jen
 * ty, které nezabírá žádný jiný soubor ani bootstrap. Když nejde přečíst
 * některý soubor 03h/04h (jiný i mazaný), položka se smaže a bloky
 * zůstanou obsazené.
 * Tak maže soubory i disketový BASIC (změřeno v emulátoru, bug
 * 2026-12-11-002); dřívější výpočet souvislého úseku u souborů 03h
 * a 04h uvolňoval bloky jiných souborů. Bloky mimo bitmapu se přeskočí
 * (dřív se celý úsek, který bitmapu přesahoval, neuvolnil vůbec).
 *
 * Pokud má soubor nastavený příznak locked a force == 0, funkce
 * vrátí MZDSK_RES_FILE_LOCKED a neprovede žádnou změnu. Chyba čtení
 * DINFO nebo adresáře a poškozené farea (menší než FSMZ_ALOCBLOCK_DIR + 8,
 * MZDSK_RES_FORMAT_ERROR) se vrátí dřív, než se disk změní; chyba zápisu
 * DINFO po zápisu adresáře nechá soubor smazaný a bloky obsazené.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param mz_fname Jméno souboru v Sharp MZ ASCII (zakončeno 0x0d).
 * @param fsmz_dir_items Maximální počet položek adresáře.
 * @param force Pokud 1, ignorovat příznak locked; pokud 0, ctít lock.
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_FILE_NOT_FOUND pokud
 *         soubor nenalezen, MZDSK_RES_FILE_LOCKED pokud je soubor
 *         uzamčen a force == 0, MZDSK_RES_FORMAT_ERROR pro poškozené
 *         farea, jinak chybový kód.
 */
en_MZDSK_RES fsmz_unlink_file ( st_MZDSK_DISC *disc, uint8_t *mz_fname, uint8_t fsmz_dir_items, uint8_t force ) {
    st_FSMZ_DIR dir;
    st_FSMZ_DIR_ITEM *diritem;
    st_FSMZ_DINFO_BLOCK dinfo;
    st_FSMZ_DIR_BLOCKS db;
    uint16_t list [ FSMZ_DIR_BLOCKS_ITEM_MAX ];
    uint16_t count = 0;
    uint8_t position;
    en_MZDSK_RES err;


    err = fsmz_open_dir ( disc, &dir );
    if ( err ) return err;

    while ( 1 ) {
        diritem = fsmz_read_dir ( disc, &dir, fsmz_dir_items, &err );
        if ( err ) break;

        if ( diritem->ftype ) {
            if ( !mzdsk_mzstrcmp ( mz_fname, diritem->fname ) ) break;
        };
    };
    if ( err ) return err;

    /* ochrana proti smazání uzamčeného souboru - vynucuje se, pokud
       volající explicitně nežádá force=1 */
    if ( diritem->locked && !force ) {
        return MZDSK_RES_FILE_LOCKED;
    }
    position = (uint8_t) ( dir.position - 1 );

    /* Bloky k uvolnění se zjistí před první změnou disku: rozpis všech
       souborů (fsmz_dir_blocks_build prochází adresář přes disc->cache,
       diritem tím přestává platit) a z bloků mazaného souboru jen ty,
       které nezabírá žádný jiný soubor ani bootstrap. */
    err = fsmz_read_dinfo ( disc, &dinfo );
    if ( err ) return err;

    /* poškozené farea: bez spolehlivé hranice FAREA nejde nic bezpečně uvolnit */
    uint16_t last_block = fsmz_last_usable_block ( disc, &dinfo );
    if ( dinfo.farea < FSMZ_ALOCBLOCK_DIR + 8 || last_block < dinfo.farea ) return MZDSK_RES_FORMAT_ERROR;

    err = fsmz_dir_blocks_build ( disc, fsmz_dir_items, dinfo.farea, last_block, &dinfo, &db );
    if ( err ) return err;
    for ( uint16_t i = 0; i < db.items_count; i++ ) {
        const st_FSMZ_DIR_BLOCKS_ITEM *it = &db.items [ i ];
        if ( it->position != position ) continue;
        /* Některý soubor 03h/04h nejde přečíst (i mazaný): jeho skutečné bloky
           nejsou známé a mohly by ležet v seznamu mazaného souboru, nebo by
           souvislý odhad mazaného souboru zasáhl cizí blok. Položka se smaže,
           bloky zůstanou obsazené (ztráta místa, ne dat). */
        if ( db.unreadable_count ) break;
        for ( uint16_t k = 0; k < it->count; k++ ) {
            if ( db.claims [ it->list [ k ] ] == 1 ) list [ count++ ] = it->list [ k ];
        }
        break;
    }
    fsmz_dir_blocks_free ( &db );

    /* smazat položku adresáře (blok adresáře znovu načíst do disc->cache) */
    err = fsmz_read_dirblock_with_diritem_position ( disc, &dir, position, fsmz_dir_items );
    if ( err ) return err;
    dir.dir_bl->item [ position & 0x07 ].ftype = 0x00;

    err = fsmz_internal_write_dir_block ( disc, FSMZ_ALOCBLOCK_DIR + ( position >> 3 ), dir.dir_bl );
    if ( err ) return err;

    /* uvolnit bloky v bitmapě a snížit used o jejich počet (jako DELETE v BASICu) */
    fsmz_update_dinfo_blocks_list ( &dinfo, FSMZ_DINFO_BITMAP_RESET, list, count );
    return fsmz_write_dinfo ( disc, &dinfo );
}


/**
 * @brief Přejmenuje soubor na disku.
 *
 * Standardní hodnota fsmz_dir_items je 63 pro MZ-800 Disc BASIC.
 * IPLDISK pracuje s adresářem o velikosti 16 sektorů a fsmz_dir_items je 127.
 *
 * Zkontroluje, zda nové jméno ještě neexistuje. Pokud ano, vrátí
 * MZDSK_RES_FILE_EXISTS. Pak najde soubor se starým jménem a přejmenuje ho.
 *
 * Pokud má soubor nastavený příznak locked a force == 0, funkce
 * vrátí MZDSK_RES_FILE_LOCKED a neprovede žádnou změnu.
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
en_MZDSK_RES fsmz_rename_file ( st_MZDSK_DISC *disc, uint8_t *mz_fname, uint8_t *new_mz_fname, uint8_t fsmz_dir_items, uint8_t force ) {
    st_FSMZ_DIR dir;
    st_FSMZ_DIR_ITEM *diritem;
    en_MZDSK_RES err;
    int8_t i;

    if ( new_mz_fname == NULL || new_mz_fname [ 0 ] < 0x20 ) return MZDSK_RES_BAD_NAME;

    /* Lokální kopie nového jména: nesmíme zapisovat do bufferu volajícího.
     * Viz komentář v fsmz_write_file(). Audit H-6. */
    uint8_t local_new_fname [ FSMZ_FNAME_LENGTH ];
    memcpy ( local_new_fname, new_mz_fname, FSMZ_FNAME_LENGTH );
    local_new_fname [ FSMZ_FNAME_LENGTH - 1 ] = 0x0d;

    fsmz_search_file ( disc, local_new_fname, NULL, fsmz_dir_items, &err );
    if ( err == MZDSK_RES_OK ) return ( MZDSK_RES_FILE_EXISTS );
    if ( err != MZDSK_RES_FILE_NOT_FOUND ) return err;


    err = fsmz_open_dir ( disc, &dir );
    if ( err ) return err;


    while ( 1 ) {
        diritem = fsmz_read_dir ( disc, &dir, fsmz_dir_items, &err );
        if ( err ) break;

        if ( diritem->ftype ) {
            if ( !mzdsk_mzstrcmp ( mz_fname, diritem->fname ) ) break;
        };
    };
    if ( err ) return err;

    /* ochrana proti přejmenování uzamčeného souboru - vynucuje se, pokud
       volající explicitně nežádá force=1 */
    if ( diritem->locked && !force ) {
        return MZDSK_RES_FILE_LOCKED;
    }

    /* přejmenovat položku adresáře - iterujeme přes lokální kopii,
     * která má zaručenou velikost FSMZ_FNAME_LENGTH. */
    i = 0;
    while ( i < (int8_t) FSMZ_FNAME_LENGTH && !( local_new_fname[i] < 0x20 ) ) {
        diritem->fname[i] = local_new_fname[i];
        i++;
    };

    while ( (size_t) i < sizeof ( diritem->fname ) ) {
        diritem->fname[i++] = 0x0d;
    };

    return fsmz_internal_write_dir_block ( disc, FSMZ_ALOCBLOCK_DIR + ( ( dir.position - 1 ) >> 3 ), dir.dir_bl );
}


/**
 * @brief Aktualizuje fstrt, fexec a ftype existujícího souboru v adresáři.
 *
 * Vyhledá položku v adresáři podle jména, respektuje lock flag (force=0)
 * a přepíše vybrané pole directory entry. Data souboru ani jeho alokační
 * bloky se nemění - jde o metadata-only update.
 *
 * @param disc Otevřený disk. Nesmí být NULL.
 * @param mz_fname Jméno v Sharp MZ ASCII (zakončeno 0x0d).
 * @param fstrt Ukazatel na novou start address; NULL = nezměnit.
 * @param fexec Ukazatel na novou exec address; NULL = nezměnit.
 * @param ftype Ukazatel na nový typ souboru; NULL = nezměnit. Hodnota 0x00
 *              by zneplatnila položku adresáře a není povolena.
 * @param fsmz_dir_items Maximální počet položek adresáře (63 nebo 127).
 * @param force Pokud 1, ignorovat příznak locked; pokud 0, ctít lock.
 * @return MZDSK_RES_OK při úspěchu,
 *         MZDSK_RES_INVALID_PARAM pokud jsou všechny ukazatele NULL
 *         nebo pokud ftype ukazuje na 0x00,
 *         MZDSK_RES_FILE_NOT_FOUND pokud soubor nenalezen,
 *         MZDSK_RES_FILE_LOCKED pokud je soubor uzamčen a force == 0,
 *         jinak chybový kód čtení/zápisu adresáře.
 */
en_MZDSK_RES fsmz_set_addr ( st_MZDSK_DISC *disc, uint8_t *mz_fname,
                              const uint16_t *fstrt, const uint16_t *fexec,
                              const uint8_t *ftype,
                              uint8_t fsmz_dir_items, uint8_t force ) {
    st_FSMZ_DIR dir;
    st_FSMZ_DIR_ITEM *diritem;
    en_MZDSK_RES err;

    /* vyžadujeme alespoň jednu změnu */
    if ( fstrt == NULL && fexec == NULL && ftype == NULL ) return MZDSK_RES_INVALID_PARAM;

    /* ftype == 0x00 by zneplatnila položku - zakázat */
    if ( ftype != NULL && *ftype == 0x00 ) return MZDSK_RES_INVALID_PARAM;

    err = fsmz_open_dir ( disc, &dir );
    if ( err ) return err;

    while ( 1 ) {
        diritem = fsmz_read_dir ( disc, &dir, fsmz_dir_items, &err );
        if ( err ) break;

        if ( diritem->ftype ) {
            if ( !mzdsk_mzstrcmp ( mz_fname, diritem->fname ) ) break;
        };
    };
    if ( err ) return err;

    /* ctít lock flag pokud není force */
    if ( diritem->locked && !force ) {
        return MZDSK_RES_FILE_LOCKED;
    }

    if ( fstrt != NULL ) diritem->fstrt = *fstrt;
    if ( fexec != NULL ) diritem->fexec = *fexec;
    if ( ftype != NULL ) diritem->ftype = *ftype;

    return fsmz_internal_write_dir_block ( disc, FSMZ_ALOCBLOCK_DIR + ( ( dir.position - 1 ) >> 3 ), dir.dir_bl );
}


/**
 * @brief Aktualizuje fname, fstrt, fexec a ftype v IPLPRO bloku.
 *
 * Read-modify-write: přečte IPLPRO, ověří že obsahuje platnou hlavičku
 * ("IPLPRO" magic + ftype==0x03), volitelně upraví vybraná pole a zapíše
 * zpět. Endianity a komentář/data zůstávají zachovány. Jméno se kopíruje
 * do pevné délky FSMZ_IPLFNAME_LENGTH a doplňuje se terminátorem 0x0d
 * (stejně jako fsmz_rename_file pro directory).
 *
 * Pokud IPLPRO neobsahuje platnou hlavičku (disk bez bootstrapu nebo po
 * `boot clear`), funkce vrátí MZDSK_RES_FILE_NOT_FOUND a NIC na disk
 * nezapíše. Pro instalaci nového bootstrapu slouží fsmz_write_file +
 * nastavení ftype=0x03 + IPLPRO magic (viz fsmz_write_bootstrap v
 * mzdsk_ipldisk_tools).
 *
 * @param disc Otevřený disk. Nesmí být NULL.
 * @param mz_fname Nové jméno v Sharp MZ ASCII (aspoň FSMZ_IPLFNAME_LENGTH
 *                 bajtů). NULL = nezměnit.
 * @param fstrt Ukazatel na novou start address. NULL = nezměnit.
 * @param fexec Ukazatel na novou exec address. NULL = nezměnit.
 * @param ftype Ukazatel na nový typ. NULL = nezměnit; jiný než 0x03 odmítnut.
 * @return MZDSK_RES_OK při úspěchu,
 *         MZDSK_RES_INVALID_PARAM pokud všechny ukazatele NULL nebo
 *         ftype != 0x03,
 *         MZDSK_RES_FILE_NOT_FOUND pokud IPLPRO hlavička není platná
 *         (chybí "IPLPRO" magic nebo ftype != 0x03) - disk není
 *         modifikován,
 *         jinak chybový kód čtení/zápisu IPLPRO.
 */
en_MZDSK_RES fsmz_set_iplpro_header ( st_MZDSK_DISC *disc,
                                       const uint8_t *mz_fname,
                                       const uint16_t *fstrt,
                                       const uint16_t *fexec,
                                       const uint8_t *ftype ) {
    st_FSMZ_IPLPRO_BLOCK iplpro;
    en_MZDSK_RES err;

    if ( mz_fname == NULL && fstrt == NULL && fexec == NULL && ftype == NULL ) {
        return MZDSK_RES_INVALID_PARAM;
    }
    /* ROM zavádí jen hlavičku 0x03 "IPLPRO"; s jiným typem by bootstrap přestal existovat (bug 2026-12-17-026) */
    if ( ftype != NULL && *ftype != 0x03 ) return MZDSK_RES_INVALID_PARAM;

    err = fsmz_read_iplpro ( disc, &iplpro );
    if ( err ) return err;

    /* Ochrana proti tiché korupci: set má smysl pouze na disku, který už
     * obsahuje platný IPLPRO. Jinak bychom zapsali partial header bez
     * "IPLPRO" magic a vytvořili nekonzistentní stav (viz BUG E1 v
     * final-test-report-linux-2026-04-22-000.md). */
    if ( iplpro.ftype != 0x03
         || strncmp ( (const char*) iplpro.iplpro, "IPLPRO", 6 ) != 0 ) {
        return MZDSK_RES_FILE_NOT_FOUND;
    }

    if ( mz_fname != NULL ) {
        /* kopírovat do FSMZ_IPLFNAME_LENGTH a doplnit 0x0d terminátor.
         * Analogie fsmz_rename_file - nepředpokládáme, že vstupní buffer
         * je korektně zakončený, takže zajistíme invariant sami. */
        int i = 0;
        while ( i < (int) FSMZ_IPLFNAME_LENGTH && mz_fname[i] >= 0x20 ) {
            iplpro.fname[i] = mz_fname[i];
            i++;
        }
        while ( i < (int) FSMZ_IPLFNAME_LENGTH ) {
            iplpro.fname[i++] = 0x0d;
        }
    }
    if ( fstrt != NULL ) iplpro.fstrt = *fstrt;
    if ( fexec != NULL ) iplpro.fexec = *fexec;
    if ( ftype != NULL ) iplpro.ftype = *ftype;

    return fs_mz_write_iplpro ( disc, &iplpro );
}


/**
 * @brief Vyhledá volné souvislé místo na disku.
 *
 * Přečte DINFO bitmapu a hledá první souvislý úsek volných
 * alokačních bloků požadované velikosti v blocích farea až blocks - 1
 * (nejvýš po konec bitmapy). Rozhoduje jen bitmapa: čítač `used` je
 * podle KB (fsmz-mrs-format.md, DINFO) jen údaj pro výpis volného místa
 * a disketový BASIC podle něj nealokuje; na starších obrazech se od
 * bitmapy může lišit. Při blocks <= farea je rozsah prázdný (DISK_FULL);
 * num_blocks == 0 vrací MZDSK_RES_NO_SPACE (prázdný úsek se nehledá,
 * řeší ho volající). *start_block platí jen při MZDSK_RES_OK.
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param num_blocks Požadovaný počet souvislých volných bloků.
 * @param[out] start_block Výstup: číslo počátečního bloku nalezeného úseku.
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_DISK_FULL pokud
 *         není dostatek volných bloků celkem, MZDSK_RES_NO_SPACE pokud
 *         není dostatek souvislého místa, jinak chybový kód.
 */
en_MZDSK_RES fsmz_check_free_blocks ( st_MZDSK_DISC *disc, uint16_t num_blocks, uint16_t *start_block ) {

    en_MZDSK_RES err;
    st_FSMZ_DINFO_BLOCK *dinfo_bl;
    int8_t tst_phase;
    uint16_t disc_blocks;
    uint16_t map_byte;
    uint8_t map_bit;
    uint8_t i;
    uint16_t tst_blocks;

    dinfo_bl = (st_FSMZ_DINFO_BLOCK*) disc->cache;
    err = fsmz_read_dinfo ( disc, dinfo_bl );
    if ( err ) return err;
    /* je místo na disku? volné bity v prohledávaném rozsahu, ne čítač used */
    disc_blocks = ( dinfo_bl->blocks > dinfo_bl->farea ) ? (uint16_t) ( dinfo_bl->blocks - dinfo_bl->farea ) : 0;
    if ( disc_blocks > FSMZ_FAREA_BITMAP_SIZE * 8 ) disc_blocks = FSMZ_FAREA_BITMAP_SIZE * 8;
    uint16_t free_blocks = 0;
    for ( uint16_t rel = 0; rel < disc_blocks; rel++ ) {
        if ( !( ( dinfo_bl->map [ rel / 8 ] >> ( rel % 8 ) ) & 1 ) ) free_blocks++;
    }
    if ( num_blocks > free_blocks ) return MZDSK_RES_DISK_FULL;

    /* je souvislé místo na disku? */
    map_byte = 0;
    map_bit = 0;
    i = 1;
    tst_phase = 0;

    tst_blocks = num_blocks;

    while ( disc_blocks ) {

        if ( map_byte >= FSMZ_FAREA_BITMAP_SIZE ) break;

        if ( dinfo_bl->map [ map_byte ] & i ) {
            tst_phase = 0;
        } else {
            if ( !tst_phase ) {
                tst_phase = 1;
                *start_block = dinfo_bl->farea + ( map_byte * 8 ) + map_bit;
                tst_blocks = num_blocks - 1;
            } else {
                tst_blocks--;
            };

            if ( !tst_blocks ) {
                tst_phase = 2;
                break;
            };
        };

        map_bit++;
        if ( map_bit == 0x08 ) {
            map_bit = 0;
            map_byte++;
            i = 1;
        } else {
            i = i << 1;
        };
        disc_blocks--;
    };

    if ( tst_phase != 2 ) return MZDSK_RES_NO_SPACE;

    return MZDSK_RES_OK;
}


/**
 * @brief Najde první volný blok bitmapy DINFO v paměti.
 *
 * Prohledává bloky farea až blocks - 1 (stejný rozsah jako
 * fsmz_check_free_blocks()), nejvýš last_block.
 *
 * @param dinfo DINFO v paměti. Nesmí být NULL.
 * @param last_block Nejvyšší použitelný blok.
 * @param from Blok, od kterého hledat (nejméně farea).
 * @param[out] block Nalezený blok.
 * @return 1 = nalezen, 0 = žádný volný blok.
 */
static int fsmz_alloc_find_free ( const st_FSMZ_DINFO_BLOCK *dinfo, uint16_t last_block, uint32_t from, uint16_t *block ) {
    uint32_t end = dinfo->blocks;   /* výlučně, jako fsmz_check_free_blocks() */
    if ( end > (uint32_t) last_block + 1 ) end = (uint32_t) last_block + 1;
    if ( end > (uint32_t) dinfo->farea + FSMZ_FAREA_BITMAP_SIZE * 8 ) end = (uint32_t) dinfo->farea + FSMZ_FAREA_BITMAP_SIZE * 8;
    if ( from < dinfo->farea ) from = dinfo->farea;
    for ( uint32_t b = from; b < end; b++ ) {
        if ( !fsmz_dinfo_block_is_set ( dinfo, (uint16_t) b ) ) {
            *block = (uint16_t) b;
            return 1;
        }
    }
    return 0;
}


/**
 * @brief Najde první úsek count volných souvislých bloků bitmapy DINFO v paměti.
 *
 * @param dinfo DINFO v paměti. Nesmí být NULL.
 * @param last_block Nejvyšší použitelný blok.
 * @param count Počet souvislých bloků.
 * @param[out] block První blok úseku.
 * @return 1 = nalezen, 0 = souvislé místo chybí.
 */
static int fsmz_alloc_find_run ( const st_FSMZ_DINFO_BLOCK *dinfo, uint16_t last_block, uint16_t count, uint16_t *block ) {
    uint16_t start;
    uint32_t from = dinfo->farea;
    while ( fsmz_alloc_find_free ( dinfo, last_block, from, &start ) ) {
        uint16_t k = 1;
        while ( k < count ) {
            uint16_t b;
            if ( !fsmz_alloc_find_free ( dinfo, last_block, (uint32_t) start + k, &b ) || b != start + k ) break;
            k++;
        }
        if ( k == count ) {
            *block = start;
            return 1;
        }
        from = (uint32_t) start + k + 1;
    }
    return 0;
}


/**
 * @brief Označí blok v bitmapě DINFO v paměti a přidá ho do seznamu alokace.
 *
 * @param dinfo DINFO v paměti.
 * @param block Blok.
 * @param list Seznam alokovaných bloků.
 * @param count Počet bloků v seznamu (zvýší se o 1).
 */
static void fsmz_alloc_take ( st_FSMZ_DINFO_BLOCK *dinfo, uint16_t block, uint16_t *list, uint16_t *count ) {
    uint32_t rel = (uint32_t) block - dinfo->farea;
    dinfo->map [ rel / 8 ] |= (uint8_t) ( 1u << ( rel % 8 ) );
    list [ ( *count )++ ] = block;
}


/**
 * @brief Zapíše soubor na disk v zadaném rozložení.
 *
 * Kontrakt viz deklarace v mzdsk_ipldisk.h.
 *
 * @param disc Otevřený disk (RW).
 * @param ftype Typ souboru.
 * @param layout Rozložení dat.
 * @param mz_fname Jméno v Sharp MZ ASCII.
 * @param fstrt Startovací adresa.
 * @param fexec Spouštěcí adresa.
 * @param locked Příznak uzamčení.
 * @param src Data.
 * @param src_size Délka dat.
 * @param dir_position 0 = první volná položka s kontrolou jména, jinak pozice.
 * @param fsmz_dir_items Maximální počet položek adresáře.
 * @return MZDSK_RES_OK nebo chybový kód.
 */
en_MZDSK_RES fsmz_write_file_ex ( st_MZDSK_DISC *disc, uint8_t ftype, en_FSMZ_FILE_LAYOUT layout,
                                  const uint8_t *mz_fname, uint16_t fstrt, uint16_t fexec,
                                  uint8_t locked, const uint8_t *src, uint32_t src_size,
                                  uint8_t dir_position, uint8_t fsmz_dir_items ) {
    en_MZDSK_RES err;
    uint16_t fsize;
    uint8_t position = dir_position;

    if ( disc == NULL || ftype == 0 ) return MZDSK_RES_INVALID_PARAM;
    if ( src == NULL && src_size != 0 ) return MZDSK_RES_INVALID_PARAM;
    if ( dir_position > fsmz_dir_items ) return MZDSK_RES_INVALID_PARAM;
    switch ( layout ) {
        case FSMZ_FILE_LAYOUT_CONTIGUOUS:
        case FSMZ_FILE_LAYOUT_CHAIN:
            if ( src_size > 0xFFFF ) return MZDSK_RES_INVALID_PARAM;
            fsize = (uint16_t) src_size;
            break;
        case FSMZ_FILE_LAYOUT_INDEXED:
            if ( src_size % FSMZ_RECORD_SIZE || src_size > FSMZ_FILE_DATA_MAX ) return MZDSK_RES_INVALID_PARAM;
            fsize = (uint16_t) ( src_size / FSMZ_RECORD_SIZE );
            break;
        default:
            return MZDSK_RES_INVALID_PARAM;
    }

    if ( mz_fname == NULL || mz_fname [ 0 ] < 0x20 ) return MZDSK_RES_BAD_NAME;

    /* Lokální kopie jména: do bufferu volajícího se nezapisuje (audit H-6). */
    uint8_t local_fname [ FSMZ_FNAME_LENGTH ];
    memcpy ( local_fname, mz_fname, FSMZ_FNAME_LENGTH );
    local_fname [ FSMZ_FNAME_LENGTH - 1 ] = 0x0d;

    /* jméno a volná položka adresáře (před alokací a zápisem dat) */
    if ( position == 0 ) {
        st_FSMZ_DIR dir;
        st_FSMZ_DIR_ITEM *diritem;

        fsmz_search_file ( disc, local_fname, NULL, fsmz_dir_items, &err );
        if ( err == MZDSK_RES_OK ) return MZDSK_RES_FILE_EXISTS;
        if ( err != MZDSK_RES_FILE_NOT_FOUND ) return err;

        err = fsmz_open_dir ( disc, &dir );
        if ( err ) return err;
        while ( 1 ) {
            diritem = fsmz_read_dir ( disc, &dir, fsmz_dir_items, &err );
            if ( err ) break;
            if ( !diritem->ftype ) break;
        }
        if ( err == MZDSK_RES_FILE_NOT_FOUND ) return MZDSK_RES_DIR_FULL;
        if ( err ) return err;
        position = (uint8_t) ( dir.position - 1 );
    }

    st_FSMZ_DIR_ITEM item;
    memset ( &item, 0, sizeof ( item ) );
    item.ftype = ftype;
    memcpy ( item.fname, local_fname, sizeof ( item.fname ) );
    item.locked = locked;
    item.fsize = fsize;
    item.fstrt = fstrt;
    item.fexec = fexec;

    if ( layout == FSMZ_FILE_LAYOUT_CONTIGUOUS ) {
        uint16_t num_blocks = fsmz_size2blocks ( fsize );
        uint16_t start_block = 0;
        if ( num_blocks == 0 ) {
            /* Prázdný souvislý soubor nezabírá žádný blok (fsmz_blocks_from_size(0) = 0);
               fsmz_check_free_blocks() 0 bloků neumí (dřív NO_SPACE, defrag pak selhal
               až po formátu). Pole block = farea, bitmapa beze změny. */
            st_FSMZ_DINFO_BLOCK d0;
            err = fsmz_read_dinfo ( disc, &d0 );
            if ( err ) return err;
            item.block = d0.farea;
            return fsmz_save_diritem_to_position ( disc, &item, position, fsmz_dir_items );
        }
        err = fsmz_check_free_blocks ( disc, num_blocks, &start_block );
        if ( err ) return err;
        err = fsmz_write_blocks ( disc, start_block, fsize, (void *) src );
        if ( err ) return err;
        item.block = start_block;
        err = fsmz_save_diritem_to_position ( disc, &item, position, fsmz_dir_items );
        if ( err ) return err;
        return fsmz_update_dinfo_farea_bitmap ( disc, FSMZ_DINFO_BITMAP_SET, start_block, num_blocks );
    }

    /* řetěz a index: alokace v paměti, pak zápis dat, položky a DINFO */
    st_FSMZ_DINFO_BLOCK dinfo;
    err = fsmz_read_dinfo ( disc, &dinfo );
    if ( err ) return err;
    const uint16_t last_block = fsmz_last_usable_block ( disc, &dinfo );

    uint16_t *alloc = (uint16_t *) malloc ( FSMZ_FILE_BLOCKS_MAX * sizeof ( uint16_t ) );
    if ( alloc == NULL ) return MZDSK_RES_UNKNOWN_ERROR;
    uint16_t alloc_count = 0;
    uint8_t buf [ FSMZ_SECTOR_SIZE ];

    if ( layout == FSMZ_FILE_LAYOUT_CHAIN ) {
        const uint16_t n = (uint16_t) ( fsize / FSMZ_CHAIN_DATA_SIZE + 1 );
        uint16_t b;
        for ( uint16_t k = 0; k < n; k++ ) {
            if ( !fsmz_alloc_find_free ( &dinfo, last_block, dinfo.farea, &b ) ) {
                free ( alloc );
                return MZDSK_RES_DISK_FULL;
            }
            fsmz_alloc_take ( &dinfo, b, alloc, &alloc_count );
        }
        for ( uint16_t k = 0; k < n; k++ ) {
            uint32_t off = (uint32_t) k * FSMZ_CHAIN_DATA_SIZE;
            uint32_t len = ( off < src_size ) ? src_size - off : 0;
            if ( len > FSMZ_CHAIN_DATA_SIZE ) len = FSMZ_CHAIN_DATA_SIZE;
            memset ( buf, 0x00, sizeof ( buf ) );
            if ( len ) memcpy ( buf, src + off, len );
            uint16_t next = ( k + 1 < n ) ? alloc [ k + 1 ] : 0;
            buf [ FSMZ_CHAIN_DATA_SIZE ] = (uint8_t) ( next & 0xFF );
            buf [ FSMZ_CHAIN_DATA_SIZE + 1 ] = (uint8_t) ( next >> 8 );
            err = fsmz_write_block ( disc, alloc [ k ], buf );
            if ( err ) {
                free ( alloc );
                return err;
            }
        }
        item.block = alloc [ 0 ];
    } else {
        const uint32_t nseg = ( (uint32_t) fsize + FSMZ_INDEX_RECORDS_PER_SEGMENT - 1 ) / FSMZ_INDEX_RECORDS_PER_SEGMENT;
        uint16_t index_block;
        uint16_t segs [ FSMZ_INDEX_ENTRIES ];
        uint32_t free_total = 0;
        for ( uint32_t b = dinfo.farea; b <= last_block && b < (uint32_t) dinfo.farea + FSMZ_FAREA_BITMAP_SIZE * 8 && b < dinfo.blocks; b++ ) {
            if ( !fsmz_dinfo_block_is_set ( &dinfo, (uint16_t) b ) ) free_total++;
        }
        if ( free_total < 1 + nseg * FSMZ_INDEX_SEGMENT_BLOCKS ) {
            free ( alloc );
            return MZDSK_RES_DISK_FULL;
        }
        if ( !fsmz_alloc_find_free ( &dinfo, last_block, dinfo.farea, &index_block ) ) {
            free ( alloc );
            return MZDSK_RES_DISK_FULL;
        }
        fsmz_alloc_take ( &dinfo, index_block, alloc, &alloc_count );
        for ( uint32_t s = 0; s < nseg; s++ ) {
            if ( !fsmz_alloc_find_run ( &dinfo, last_block, FSMZ_INDEX_SEGMENT_BLOCKS, &segs [ s ] ) ) {
                free ( alloc );
                return MZDSK_RES_NO_SPACE;
            }
            for ( uint16_t k = 0; k < FSMZ_INDEX_SEGMENT_BLOCKS; k++ ) {
                fsmz_alloc_take ( &dinfo, (uint16_t) ( segs [ s ] + k ), alloc, &alloc_count );
            }
        }
        /* úseky: 8 záznamů na blok, nezapsané záznamy FSMZ_RECORD_FILL */
        for ( uint32_t s = 0; s < nseg; s++ ) {
            for ( uint16_t k = 0; k < FSMZ_INDEX_SEGMENT_BLOCKS; k++ ) {
                uint32_t off = ( s * FSMZ_INDEX_SEGMENT_BLOCKS + k ) * FSMZ_SECTOR_SIZE;
                uint32_t len = ( off < src_size ) ? src_size - off : 0;
                if ( len > FSMZ_SECTOR_SIZE ) len = FSMZ_SECTOR_SIZE;
                memset ( buf, FSMZ_RECORD_FILL, sizeof ( buf ) );
                if ( len ) memcpy ( buf, src + off, len );
                err = fsmz_write_block ( disc, (uint16_t) ( segs [ s ] + k ), buf );
                if ( err ) {
                    free ( alloc );
                    return err;
                }
            }
        }
        memset ( buf, 0x00, sizeof ( buf ) );
        for ( uint32_t s = 0; s < nseg; s++ ) {
            buf [ s * 2 ] = (uint8_t) ( segs [ s ] & 0xFF );
            buf [ s * 2 + 1 ] = (uint8_t) ( segs [ s ] >> 8 );
        }
        err = fsmz_write_block ( disc, index_block, buf );
        if ( err ) {
            free ( alloc );
            return err;
        }
        item.block = index_block;
    }

    err = fsmz_save_diritem_to_position ( disc, &item, position, fsmz_dir_items );
    if ( !err ) err = fsmz_read_dinfo ( disc, &dinfo );
    if ( !err ) {
        fsmz_update_dinfo_blocks_list ( &dinfo, FSMZ_DINFO_BITMAP_SET, alloc, alloc_count );
        err = fsmz_write_dinfo ( disc, &dinfo );
    }
    free ( alloc );
    return err;
}


/**
 * @brief Zapíše soubor na disk.
 *
 * Standardní hodnota fsmz_dir_items je 63 pro MZ-800 Disc BASIC.
 * IPLDISK pracuje s adresářem o velikosti 16 sektorů a fsmz_dir_items je 127.
 *
 * Rozložení podle typu (fsmz_write_file_ex()): FSMZ_FTYPE_BSD jako řetěz
 * bloků s odkazy, FSMZ_FTYPE_BRD jako index s úseky (data jsou záznamy po
 * FSMZ_RECORD_SIZE B, fsize musí být jejich násobkem), ostatní typy jako
 * souvislý úsek. Dřív se zapisovaly souvisle všechny typy a soubor 03h
 * BASIC nepřečetl (bug 2026-12-11-002).
 *
 * @param disc Ukazatel na diskovou strukturu. Nesmí být NULL.
 * @param ftype Souborový typ (0x01-0x05).
 * @param mz_fname Jméno souboru v Sharp MZ ASCII (zakončeno 0x0d).
 * @param fsize Délka dat v bajtech.
 * @param fstrt Startovací adresa v paměti Z80.
 * @param fexec Spouštěcí adresa v paměti Z80.
 * @param src Zdrojový buffer s daty souboru.
 * @param fsmz_dir_items Maximální počet položek adresáře.
 * @return MZDSK_RES_OK při úspěchu, MZDSK_RES_FILE_EXISTS pokud
 *         soubor již existuje, MZDSK_RES_DISK_FULL / MZDSK_RES_NO_SPACE /
 *         MZDSK_RES_DIR_FULL při nedostatku místa, MZDSK_RES_INVALID_PARAM
 *         pro ftype 0 a pro FSMZ_FTYPE_BRD s fsize, které není násobkem
 *         FSMZ_RECORD_SIZE, jinak chybový kód.
 */
en_MZDSK_RES fsmz_write_file ( st_MZDSK_DISC *disc, uint8_t ftype, uint8_t *mz_fname, uint16_t fsize, uint16_t fstrt, uint16_t fexec, void *src, uint8_t fsmz_dir_items ) {
    en_FSMZ_FILE_LAYOUT layout = FSMZ_FILE_LAYOUT_CONTIGUOUS;
    if ( ftype == FSMZ_FTYPE_BSD ) layout = FSMZ_FILE_LAYOUT_CHAIN;
    if ( ftype == FSMZ_FTYPE_BRD ) layout = FSMZ_FILE_LAYOUT_INDEXED;
    if ( mz_fname == NULL || mz_fname [ 0 ] < 0x20 ) return MZDSK_RES_BAD_NAME;
    return fsmz_write_file_ex ( disc, ftype, layout, mz_fname, fstrt, fexec, 0,
                                (const uint8_t *) src, fsize, 0, fsmz_dir_items );
}


/**
 * @brief Vrátí řetězec s verzí knihovny mzdsk_ipldisk.
 * @return Statický řetězec s verzí (např. "1.0.0").
 */
const char* mzdsk_ipldisk_version ( void ) {
    return MZDSK_IPLDISK_VERSION;
}
