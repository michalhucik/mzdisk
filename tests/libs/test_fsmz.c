/**
 * @file test_fsmz.c
 * @brief Testy FSMZ filesystem operací.
 *
 * Testuje formátování, repair, defrag, datové soubory BASICu (03h, 04h)
 * a edge cases.
 * FSMZ má složité nízkoúrovňové API (blokové čtení adresáře),
 * proto testujeme hlavně tool-level funkce.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "test_framework.h"

#include "libs/dsk/dsk.h"
#include "libs/dsk/dsk_tools.h"
#include "libs/generic_driver/generic_driver.h"
#include "libs/generic_driver/memory_driver.h"
#include "libs/mzdsk_global/mzdsk_global.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk.h"
#include "libs/mzdsk_ipldisk/mzdsk_ipldisk_tools.h"
#include "libs/mzdsk_detect/mzdsk_detect.h"


/* ====================================================================
 *  Pomocné funkce
 * ==================================================================== */

static int create_formatted_fsmz ( st_MZDSK_DISC *disc, int tracks )
{
    memset ( disc, 0, sizeof ( st_MZDSK_DISC ) );

    st_HANDLER *h = (st_HANDLER *) calloc ( 1, sizeof ( st_HANDLER ) );
    if ( !h ) return EXIT_FAILURE;

    h->driver = &g_memory_driver_realloc;
    h->spec.memspec.ptr = (uint8_t *) calloc ( 1, 1 );
    h->spec.memspec.size = 1;
    h->type = HANDLER_TYPE_MEMORY;
    h->status = HANDLER_STATUS_READY;

    size_t desc_size = dsk_tools_compute_description_size ( 1 );
    st_DSK_DESCRIPTION *desc = (st_DSK_DESCRIPTION *) malloc ( desc_size );
    if ( !desc ) { free ( h ); return EXIT_FAILURE; }

    memset ( desc, 0, desc_size );
    desc->count_rules = 1;
    desc->tracks = (uint8_t) tracks;
    desc->sides = 1;
    dsk_tools_assign_description ( desc, 0, 0, 16, DSK_SECTOR_SIZE_256,
                                    DSK_SEC_ORDER_NORMAL, NULL, 0x00 );

    int res = dsk_tools_create_image ( h, desc );
    free ( desc );
    if ( res != EXIT_SUCCESS ) {
        free ( h->spec.memspec.ptr );
        free ( h );
        return EXIT_FAILURE;
    }

    disc->handler = h;
    disc->tracks_rules = dsk_tools_get_tracks_rules ( h );
    disc->format = dsk_tools_identformat_from_tracks_rules ( disc->tracks_rules );
    disc->sector_info_cb = mzdsk_sector_info_cb;
    disc->sector_info_cb_data = disc;
    disc->cache = (uint8_t *) malloc ( 1024 );

    en_MZDSK_RES mres = fsmz_tool_fast_format ( disc );
    if ( mres != MZDSK_RES_OK ) return EXIT_FAILURE;

    return EXIT_SUCCESS;
}


static void close_disc ( st_MZDSK_DISC *disc )
{
    if ( disc->cache ) { free ( disc->cache ); disc->cache = NULL; }
    if ( disc->tracks_rules ) {
        dsk_tools_destroy_track_rules ( disc->tracks_rules );
        disc->tracks_rules = NULL;
    }
    if ( disc->handler ) {
        if ( disc->handler->spec.memspec.ptr )
            free ( disc->handler->spec.memspec.ptr );
        free ( disc->handler );
        disc->handler = NULL;
    }
}


/**
 * @brief Zapíše soubor na FSMZ disk.
 *
 * Používá správný FSMZ API pattern: fsmz_open_dir + fsmz_read_dir
 * pro nalezení volného slotu + fsmz_write_block pro data.
 */
static en_MZDSK_RES put_raw_fsmz_file ( st_MZDSK_DISC *disc, const char *name,
                                           uint16_t data_size, uint8_t fill )
{
    uint16_t num_blocks = ( data_size + FSMZ_SECTOR_SIZE - 1 ) / FSMZ_SECTOR_SIZE;
    if ( num_blocks == 0 ) num_blocks = 1;

    /* Najít volné bloky */
    uint16_t start_block;
    en_MZDSK_RES res = fsmz_check_free_blocks ( disc, num_blocks, &start_block );
    if ( res != MZDSK_RES_OK ) return res;

    /* Zapsat data */
    uint8_t block_data[FSMZ_SECTOR_SIZE];
    memset ( block_data, fill, FSMZ_SECTOR_SIZE );
    for ( uint16_t b = 0; b < num_blocks; b++ ) {
        res = fsmz_write_block ( disc, start_block + b, block_data );
        if ( res != MZDSK_RES_OK ) return res;
    }

    /* Najít volný slot přes fsmz_open_dir + fsmz_read_dir */
    st_FSMZ_DIR dir;
    res = fsmz_open_dir ( disc, &dir );
    if ( res != MZDSK_RES_OK ) return res;

    en_MZDSK_RES err = MZDSK_RES_OK;
    st_FSMZ_DIR_ITEM *diritem;
    while ( 1 ) {
        diritem = fsmz_read_dir ( disc, &dir, FSMZ_MAX_DIR_ITEMS, &err );
        if ( err != MZDSK_RES_OK ) break;
        if ( diritem->ftype == 0x00 ) break; /* volný slot */
    }

    if ( err == MZDSK_RES_FILE_NOT_FOUND ) return MZDSK_RES_DIR_FULL;
    if ( err != MZDSK_RES_OK ) return err;

    /* Naplnit dir entry */
    diritem->ftype = 0x01;
    memset ( diritem->fname, 0x0D, FSMZ_FNAME_LENGTH );
    size_t nlen = strlen ( name );
    if ( nlen > 16 ) nlen = 16;
    memcpy ( diritem->fname, name, nlen );
    diritem->fname[nlen] = 0x0D;
    diritem->fsize = data_size;
    diritem->fstrt = 0x1200;
    diritem->fexec = 0x1200;
    diritem->block = start_block;

    /* fsmz_read_dir() pozici po vrácení položky inkrementuje */
    dir.position--;
    fsmz_write_dirblock ( disc, &dir, FSMZ_MAX_DIR_ITEMS );
    fsmz_update_dinfo_farea_bitmap ( disc, FSMZ_DINFO_BITMAP_SET,
                                      start_block, num_blocks );
    return MZDSK_RES_OK;
}



/* ====================================================================
 *  Pomocné funkce pro datové soubory BASICu (ftype 03h a 04h)
 *
 *  Tvar podle měření v emulátoru (K&P V1.5A a Sharp MZ-2Z046, bug
 *  2026-12-11-002): 03h = řetěz bloků s 254 B dat a 2 B odkazem (LE,
 *  0 = konec), bloků floor(fsize/254)+1; 04h = indexový blok s 2 B LE
 *  začátky úseků po 16 blocích, fsize = nejvyšší číslo záznamu
 *  (128 záznamů po 32 B na úsek).
 * ==================================================================== */


/**
 * @brief Zapíše adresářovou položku do prvního volného slotu.
 *
 * Data ani bitmapu nemění.
 *
 * @param disc Otevřený testovací disk.
 * @param name Jméno v ASCII (max. 16 znaků).
 * @param ftype Typ souboru.
 * @param fsize Pole fsize.
 * @param block Pole block.
 * @return MZDSK_RES_OK, nebo chybový kód adresáře.
 */
static en_MZDSK_RES put_dir_entry ( st_MZDSK_DISC *disc, const char *name, uint8_t ftype,
                                    uint16_t fsize, uint16_t block )
{
    st_FSMZ_DIR dir;
    en_MZDSK_RES res = fsmz_open_dir ( disc, &dir );
    if ( res != MZDSK_RES_OK ) return res;

    en_MZDSK_RES err = MZDSK_RES_OK;
    st_FSMZ_DIR_ITEM *diritem;
    while ( 1 ) {
        diritem = fsmz_read_dir ( disc, &dir, FSMZ_MAX_DIR_ITEMS, &err );
        if ( err != MZDSK_RES_OK ) break;
        if ( diritem->ftype == 0x00 ) break;
    }
    if ( err == MZDSK_RES_FILE_NOT_FOUND ) return MZDSK_RES_DIR_FULL;
    if ( err != MZDSK_RES_OK ) return err;

    memset ( diritem, 0x00, sizeof ( *diritem ) );
    diritem->ftype = ftype;
    memset ( diritem->fname, 0x0D, FSMZ_FNAME_LENGTH );
    size_t nlen = strlen ( name );
    if ( nlen > 16 ) nlen = 16;
    memcpy ( diritem->fname, name, nlen );
    diritem->fsize = fsize;
    diritem->block = block;

    /* fsmz_read_dir() pozici po vrácení položky inkrementuje */
    dir.position--;
    return fsmz_write_dirblock ( disc, &dir, FSMZ_MAX_DIR_ITEMS );
}


/**
 * @brief Označí v DINFO bloky ze seznamu jako obsazené a přičte je k used.
 *
 * Vedlejší efekt: pro každý blok přečte a zapíše DINFO na disk.
 *
 * @param disc Otevřený testovací disk.
 * @param list Absolutní čísla bloků (ve FAREA).
 * @param n Počet bloků.
 */
static void mark_blocks ( st_MZDSK_DISC *disc, const uint16_t *list, int n )
{
    for ( int i = 0; i < n; i++ ) {
        fsmz_update_dinfo_farea_bitmap ( disc, FSMZ_DINFO_BITMAP_SET, list[i], 1 );
    }
}


/**
 * @brief Zjistí, zda je blok v bitmapě DINFO obsazený.
 *
 * @param disc Otevřený testovací disk.
 * @param block Absolutní číslo bloku (ve FAREA).
 * @return 1 obsazený, 0 volný, -1 chyba čtení.
 */
static int block_is_used ( st_MZDSK_DISC *disc, uint16_t block )
{
    st_FSMZ_DINFO_BLOCK dinfo;
    if ( fsmz_read_dinfo ( disc, &dinfo ) != MZDSK_RES_OK ) return -1;
    uint16_t rel = block - dinfo.farea;
    return ( dinfo.map[rel / 8] >> ( rel % 8 ) ) & 1;
}


/**
 * @brief Vrátí čítač used z DINFO.
 *
 * @param disc Otevřený testovací disk.
 * @return Hodnota used, nebo 0xFFFF při chybě čtení DINFO.
 */
static uint16_t dinfo_used ( st_MZDSK_DISC *disc )
{
    st_FSMZ_DINFO_BLOCK dinfo;
    if ( fsmz_read_dinfo ( disc, &dinfo ) != MZDSK_RES_OK ) return 0xFFFF;
    return dinfo.used;
}


/**
 * @brief Zapíše blok s 254 B výplně a 2 B odkazem na další blok (LE).
 *
 * Vedlejší efekt: zápis bloku na disk; bitmapu ani adresář nemění.
 *
 * @param disc Otevřený testovací disk.
 * @param block Číslo zapisovaného bloku.
 * @param fill Bajt výplně dat.
 * @param next Odkaz na další blok (0 = konec řetězu).
 */
static void write_link_block ( st_MZDSK_DISC *disc, uint16_t block, uint8_t fill, uint16_t next )
{
    uint8_t buf[FSMZ_SECTOR_SIZE];
    memset ( buf, fill, sizeof ( buf ) );
    buf[254] = (uint8_t) ( next & 0xFF );
    buf[255] = (uint8_t) ( next >> 8 );
    fsmz_write_block ( disc, block, buf );
}


/**
 * @brief Vytvoří řetězený soubor 03h: data, odkazy, adresář a bitmapu.
 *
 * @param disc Otevřený testovací disk.
 * @param name Jméno v ASCII.
 * @param fsize Délka dat bez odkazů.
 * @param chain Bloky řetězu v pořadí.
 * @param n Počet bloků řetězu.
 * @return MZDSK_RES_OK, nebo chybový kód adresáře.
 */
static en_MZDSK_RES put_chain_file ( st_MZDSK_DISC *disc, const char *name, uint16_t fsize,
                                     const uint16_t *chain, int n )
{
    for ( int i = 0; i < n; i++ ) {
        write_link_block ( disc, chain[i], 0x58, ( i + 1 < n ) ? chain[i + 1] : 0 );
    }
    mark_blocks ( disc, chain, n );
    return put_dir_entry ( disc, name, 0x03, fsize, chain[0] );
}


/**
 * @brief Vytvoří indexový soubor 04h: index, úseky, adresář a bitmapu.
 *
 * @param disc Otevřený testovací disk.
 * @param name Jméno v ASCII.
 * @param records Nejvyšší číslo záznamu (fsize).
 * @param index Blok indexu.
 * @param segs Začátky úseků po 16 blocích.
 * @param nsegs Počet úseků.
 * @return MZDSK_RES_OK, nebo chybový kód adresáře.
 */
static en_MZDSK_RES put_indexed_file ( st_MZDSK_DISC *disc, const char *name, uint16_t records,
                                       uint16_t index, const uint16_t *segs, int nsegs )
{
    uint8_t buf[FSMZ_SECTOR_SIZE];
    memset ( buf, 0x00, sizeof ( buf ) );
    for ( int i = 0; i < nsegs; i++ ) {
        buf[i * 2] = (uint8_t) ( segs[i] & 0xFF );
        buf[i * 2 + 1] = (uint8_t) ( segs[i] >> 8 );
    }
    fsmz_write_block ( disc, index, buf );
    mark_blocks ( disc, &index, 1 );

    memset ( buf, 0x20, sizeof ( buf ) );
    for ( int i = 0; i < nsegs; i++ ) {
        for ( uint16_t b = 0; b < 16; b++ ) {
            uint16_t blk = segs[i] + b;
            fsmz_write_block ( disc, blk, buf );
            mark_blocks ( disc, &blk, 1 );
        }
    }
    return put_dir_entry ( disc, name, 0x04, records, index );
}


/**
 * @brief Vytvoří souvislý soubor na zadaném místě (data, adresář, bitmapa).
 *
 * @param disc Otevřený testovací disk.
 * @param name Jméno v ASCII.
 * @param ftype Typ souboru.
 * @param fsize Velikost v bajtech.
 * @param block První blok.
 * @param fill Bajt výplně dat.
 * @return MZDSK_RES_OK, nebo chybový kód adresáře.
 */
static en_MZDSK_RES put_contig_file_at ( st_MZDSK_DISC *disc, const char *name, uint8_t ftype,
                                         uint16_t fsize, uint16_t block, uint8_t fill )
{
    uint8_t buf[FSMZ_SECTOR_SIZE];
    memset ( buf, fill, sizeof ( buf ) );
    uint16_t n = fsmz_blocks_from_size ( fsize );
    for ( uint16_t b = 0; b < n; b++ ) {
        uint16_t blk = block + b;
        fsmz_write_block ( disc, blk, buf );
        mark_blocks ( disc, &blk, 1 );
    }
    return put_dir_entry ( disc, name, ftype, fsize, block );
}

/** @brief Spočte počet souborů v FSMZ adresáři. */
static int count_fsmz_files ( st_MZDSK_DISC *disc )
{
    st_FSMZ_DIR dir;
    en_MZDSK_RES res = fsmz_open_dir ( disc, &dir );
    if ( res != MZDSK_RES_OK ) return -1;

    int count = 0;
    en_MZDSK_RES err = MZDSK_RES_OK;
    while ( 1 ) {
        st_FSMZ_DIR_ITEM *item = fsmz_read_dir ( disc, &dir,
                                                    FSMZ_MAX_DIR_ITEMS, &err );
        if ( err != MZDSK_RES_OK ) break;
        if ( item->ftype != 0x00 ) count++;
    }
    return count;
}


/* ====================================================================
 *  Testy: základní operace
 * ==================================================================== */


/** @brief Naformátovaný FSMZ disk má prázdný adresář. */
static int test_fsmz_format_empty ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 0 );

    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT ( fsmz_read_dinfo ( &disc, &dinfo ) == MZDSK_RES_OK, "read dinfo" );
    TEST_ASSERT ( dinfo.blocks > 0, "blocks > 0" );

    close_disc ( &disc );
    return 0;
}


/** @brief Put soubor a najít v adresáři. */
static int test_fsmz_put_file ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "HELLO", 256, 0xAA ) == MZDSK_RES_OK, "put" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 1 );

    close_disc ( &disc );
    return 0;
}


/** @brief Put + read roundtrip. */
static int test_fsmz_roundtrip ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "ROUND", 512, 0xBB ) == MZDSK_RES_OK, "put" );

    /* Najít v adresáři */
    st_FSMZ_DIR dir;
    fsmz_open_dir ( &disc, &dir );
    en_MZDSK_RES err;
    st_FSMZ_DIR_ITEM *item = fsmz_read_dir ( &disc, &dir, FSMZ_MAX_DIR_ITEMS, &err );
    TEST_ASSERT ( err == MZDSK_RES_OK, "read dir" );
    TEST_ASSERT ( item->ftype != 0x00, "file exists" );

    /* Přečíst data bloků */
    uint8_t buf[256];
    fsmz_read_block ( &disc, item->block, buf );
    TEST_ASSERT_BYTE ( buf, 0, 0xBB );
    TEST_ASSERT_BYTE ( buf, 255, 0xBB );

    fsmz_read_block ( &disc, item->block + 1, buf );
    TEST_ASSERT_BYTE ( buf, 0, 0xBB );

    close_disc ( &disc );
    return 0;
}


/** @brief Defrag zachová soubory. */
static int test_fsmz_defrag ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "AAA", 256, 0x11 ) == MZDSK_RES_OK, "A" );
    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "BBB", 256, 0x22 ) == MZDSK_RES_OK, "B" );
    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "CCC", 256, 0x33 ) == MZDSK_RES_OK, "C" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 3 );

    /* Smazat prostřední (BBB) přes fsmz_save_diritem_to_position */
    {
        st_FSMZ_DIR dir;
        fsmz_open_dir ( &disc, &dir );
        en_MZDSK_RES err;
        /* Najít BBB (druhý soubor) */
        fsmz_read_dir ( &disc, &dir, FSMZ_MAX_DIR_ITEMS, &err ); /* AAA */
        st_FSMZ_DIR_ITEM *bbb = fsmz_read_dir ( &disc, &dir, FSMZ_MAX_DIR_ITEMS, &err ); /* BBB */
        TEST_ASSERT ( err == MZDSK_RES_OK, "find BBB" );
        uint16_t block = bbb->block;
        bbb->ftype = 0x00;
        fsmz_write_dirblock ( &disc, &dir, FSMZ_MAX_DIR_ITEMS );
        fsmz_update_dinfo_farea_bitmap ( &disc, FSMZ_DINFO_BITMAP_RESET, block, 1 );
    }
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 2 );

    TEST_ASSERT ( fsmz_tool_defrag ( &disc, FSMZ_MAX_DIR_ITEMS, NULL, NULL ) == MZDSK_RES_OK,
                  "defrag" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 2 );

    /* Data prvního souboru zachována */
    st_FSMZ_DIR dir;
    fsmz_open_dir ( &disc, &dir );
    en_MZDSK_RES err;
    st_FSMZ_DIR_ITEM *first = fsmz_read_dir ( &disc, &dir, FSMZ_MAX_DIR_ITEMS, &err );
    TEST_ASSERT ( err == MZDSK_RES_OK && first->ftype != 0x00, "first file after defrag" );
    uint8_t buf[256];
    fsmz_read_block ( &disc, first->block, buf );
    TEST_ASSERT_BYTE ( buf, 0, 0x11 );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Audit H-5: defrag musí vrátit INVALID_PARAM u non-memory handleru.
 */
static int test_fsmz_defrag_rejects_file_handler ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    en_HANDLER_TYPE orig_type = disc.handler->type;
    disc.handler->type = HANDLER_TYPE_FILE;

    en_MZDSK_RES res = fsmz_tool_defrag ( &disc, FSMZ_MAX_DIR_ITEMS, NULL, NULL );
    TEST_ASSERT ( res == MZDSK_RES_INVALID_PARAM,
                  "defrag must reject non-memory handler" );

    disc.handler->type = orig_type;

    close_disc ( &disc );
    return 0;
}


/** @brief Repair opraví poškozenou bitmapu. */
static int test_fsmz_repair ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "FILE1", 256, 0xAA ) == MZDSK_RES_OK, "put" );

    /* Poškodit DINFO - vynulovat bitmapu */
    st_FSMZ_DINFO_BLOCK dinfo;
    fsmz_read_dinfo ( &disc, &dinfo );
    memset ( dinfo.map, 0, sizeof ( dinfo.map ) );
    dinfo.used = 0;
    fsmz_write_dinfo ( &disc, &dinfo );

    /* Repair */
    TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK,
                  "repair" );

    fsmz_read_dinfo ( &disc, &dinfo );
    TEST_ASSERT ( dinfo.used > 0, "used blocks restored" );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Repair opraví i poškozená pole farea a blocks (BUG 11).
 *
 * Simuluje stav, kdy DINFO byl přepsán náhodnými daty (např. chybou
 * uživatele nebo poškozením sektoru). Repair musí obnovit pole @c farea
 * a @c blocks na hodnoty odvozené z geometrie disku, ne je ponechat.
 */
static int test_fsmz_repair_dinfo_geometry ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "FILE1", 256, 0xAA ) == MZDSK_RES_OK, "put" );

    /* Zapamatovat si správné hodnoty pro ověření po repair */
    st_FSMZ_DINFO_BLOCK dinfo_good;
    fsmz_read_dinfo ( &disc, &dinfo_good );

    /* Poškodit DINFO - celý blok náhodnými daty */
    st_FSMZ_DINFO_BLOCK dinfo_bad;
    memset ( &dinfo_bad, 0x5A, sizeof ( dinfo_bad ) );
    dinfo_bad.blocks = 0x1DE5;       /* 7653 - stejně jako v bug reportu */
    dinfo_bad.farea = 0xAA;
    dinfo_bad.used = 0xFFFF;
    fsmz_write_dinfo ( &disc, &dinfo_bad );

    /* Repair */
    TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK,
                  "repair" );

    st_FSMZ_DINFO_BLOCK dinfo;
    fsmz_read_dinfo ( &disc, &dinfo );
    TEST_ASSERT_EQ_INT ( dinfo.blocks, dinfo_good.blocks );
    TEST_ASSERT_EQ_INT ( dinfo.farea, dinfo_good.farea );
    TEST_ASSERT ( dinfo.used > 0 && dinfo.used < dinfo.blocks, "used in range" );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief P2.6: Repair DINFO kde blocks=0 a farea=0 (úplné vynulování polí).
 *
 * Specifický edge: `dinfo.blocks = 0` by vedlo k nedefinovanému dělení
 * v mnoha operacích, proto repair musí toto pole jednoznačně přepsat
 * hodnotou odvozenou z geometrie, ne nechat na nule.
 */
static int test_fsmz_repair_dinfo_zero_blocks ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    /* Ulož si správné hodnoty pro porovnání */
    st_FSMZ_DINFO_BLOCK dinfo_good;
    fsmz_read_dinfo ( &disc, &dinfo_good );

    /* Poškodit: jen blocks a farea na nulu, zbytek nechat */
    st_FSMZ_DINFO_BLOCK dinfo_bad;
    fsmz_read_dinfo ( &disc, &dinfo_bad );
    dinfo_bad.blocks = 0;
    dinfo_bad.farea = 0;
    fsmz_write_dinfo ( &disc, &dinfo_bad );

    /* Repair */
    TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK,
                  "repair" );

    st_FSMZ_DINFO_BLOCK dinfo;
    fsmz_read_dinfo ( &disc, &dinfo );
    TEST_ASSERT_EQ_INT ( dinfo.blocks, dinfo_good.blocks );
    TEST_ASSERT_EQ_INT ( dinfo.farea, dinfo_good.farea );
    TEST_ASSERT ( dinfo.blocks > 0, "blocks not zero" );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief P2.6: Repair DINFO, kde blocks je nesmyslně velké (přesah geometrie).
 *
 * Pokud blocks > fyzický počet bloků, repair musí hodnotu umenšit na
 * skutečnou kapacitu.
 */
static int test_fsmz_repair_dinfo_oversize_blocks ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    st_FSMZ_DINFO_BLOCK dinfo_good;
    fsmz_read_dinfo ( &disc, &dinfo_good );

    /* Nastavit blocks na nesmyslně velkou hodnotu */
    st_FSMZ_DINFO_BLOCK dinfo_bad;
    fsmz_read_dinfo ( &disc, &dinfo_bad );
    dinfo_bad.blocks = 0xFFFF;
    dinfo_bad.farea = 0xFE;
    fsmz_write_dinfo ( &disc, &dinfo_bad );

    TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK,
                  "repair" );

    st_FSMZ_DINFO_BLOCK dinfo;
    fsmz_read_dinfo ( &disc, &dinfo );
    TEST_ASSERT_EQ_INT ( dinfo.blocks, dinfo_good.blocks );
    TEST_ASSERT_EQ_INT ( dinfo.farea, dinfo_good.farea );

    close_disc ( &disc );
    return 0;
}


/* ====================================================================
 *  Edge cases
 * ==================================================================== */


/** @brief Soubor o velikosti 1 bajt. */
static int test_fsmz_one_byte_file ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "TINY", 1, 0xFF ) == MZDSK_RES_OK, "put" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 1 );

    close_disc ( &disc );
    return 0;
}


/** @brief Soubory přesně na hranicích bloků. */
static int test_fsmz_block_boundaries ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    /* 256B = 1 blok, 512B = 2 bloky, 257B = 2 bloky */
    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "B256", 256, 0xAA ) == MZDSK_RES_OK, "256B" );
    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "B512", 512, 0xBB ) == MZDSK_RES_OK, "512B" );
    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "B257", 257, 0xCC ) == MZDSK_RES_OK, "257B" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 3 );

    close_disc ( &disc );
    return 0;
}


/** @brief Plný disk - malý disk, mnoho souborů. */
static int test_fsmz_disk_full ( void )
{
    /* 10 stop = 160 bloků, minus ~48 systémových = ~112 datových */
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 10 ) );

    char name[17];
    int i;
    en_MZDSK_RES res;
    for ( i = 0; i < 130; i++ ) {
        snprintf ( name, sizeof ( name ), "F%03d", i );
        res = put_raw_fsmz_file ( &disc, name, 256, (uint8_t) i );
        if ( res != MZDSK_RES_OK ) break;
    }
    TEST_ASSERT ( i > 0, "at least one file" );
    TEST_ASSERT ( i < 130, "must fail (disk or dir full)" );

    close_disc ( &disc );
    return 0;
}


/** @brief Put na read-only disk selže. */
static int test_fsmz_readonly_fails ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    generic_driver_set_handler_readonly_status ( disc.handler, 1 );

    en_MZDSK_RES res = put_raw_fsmz_file ( &disc, "RO", 256, 0x00 );
    TEST_ASSERT ( res != MZDSK_RES_OK, "put on RO must fail" );

    close_disc ( &disc );
    return 0;
}


/** @brief Format file area zachová bootstrap (IPLPRO). */
static int test_fsmz_format_preserves_bootstrap ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    /* Zapamatovat IPLPRO */
    st_FSMZ_IPLPRO_BLOCK iplpro_before;
    fsmz_read_iplpro ( &disc, &iplpro_before );

    TEST_ASSERT ( put_raw_fsmz_file ( &disc, "TEMP", 256, 0xAA ) == MZDSK_RES_OK, "put" );

    TEST_ASSERT ( fsmz_tool_format_file_area ( &disc ) == MZDSK_RES_OK, "format" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 0 );

    /* IPLPRO zachován */
    st_FSMZ_IPLPRO_BLOCK iplpro_after;
    fsmz_read_iplpro ( &disc, &iplpro_after );
    TEST_ASSERT_EQ_MEM ( &iplpro_before, &iplpro_after, sizeof ( st_FSMZ_IPLPRO_BLOCK ) );

    close_disc ( &disc );
    return 0;
}


/** @brief FSMZ detekce. */
static int test_fsmz_detect ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    st_MZDSK_DETECT_RESULT result;
    TEST_ASSERT ( mzdsk_detect_filesystem ( &disc, &result ) == MZDSK_RES_OK, "detect" );
    TEST_ASSERT_EQ_INT ( result.type, MZDSK_FS_FSMZ );

    close_disc ( &disc );
    return 0;
}



/* ====================================================================
 *  Testy: datové soubory BASICu 03h a 04h (bug 2026-12-11-002)
 * ==================================================================== */


/** @brief Výčet bloků řetězu 03h, indexu 04h a souvislého souboru. */
static int test_fsmz_file_blocks_layouts ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    const uint16_t chain[] = { 100, 101, 200, 201 };
    TEST_ASSERT ( put_chain_file ( &disc, "C", 762, chain, 4 ) == MZDSK_RES_OK, "put chain" );
    const uint16_t segs[] = { 110, 126 };
    TEST_ASSERT ( put_indexed_file ( &disc, "X", 129, 150, segs, 2 ) == MZDSK_RES_OK, "put indexed" );

    uint16_t list[FSMZ_FILE_BLOCKS_MAX];
    uint16_t count = 0;
    en_FSMZ_FILE_LAYOUT layout;

    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x03, 762, 100, 48, 1279, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "chain list" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_CHAIN );
    TEST_ASSERT_EQ_INT ( count, 4 );
    for ( int i = 0; i < 4; i++ ) TEST_ASSERT_EQ_INT ( list[i], chain[i] );

    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x04, 129, 150, 48, 1279, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "index list" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_INDEXED );
    TEST_ASSERT_EQ_INT ( count, 33 );
    TEST_ASSERT_EQ_INT ( list[0], 150 );
    TEST_ASSERT_EQ_INT ( list[1], 110 );
    TEST_ASSERT_EQ_INT ( list[16], 125 );
    TEST_ASSERT_EQ_INT ( list[17], 126 );
    TEST_ASSERT_EQ_INT ( list[32], 141 );

    /* délka řetězu nesedí na floor(fsize/254)+1 -> souvislý tvar */
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x03, 1100, 100, 48, 1279, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "short chain" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_CONTIGUOUS );
    TEST_ASSERT_EQ_INT ( count, 5 );
    TEST_ASSERT_EQ_INT ( list[0], 100 );
    TEST_ASSERT_EQ_INT ( list[4], 104 );

    /* index má nenulovou položku za posledním úsekem -> souvislý tvar */
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x04, 100, 150, 48, 1279, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "index extra entry" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_CONTIGUOUS );
    TEST_ASSERT_EQ_INT ( count, 1 );

    /* index v rozsahu, ale druhý úsek (126 až 141) přesahuje poslední blok 135 */
    const uint16_t segs_low[] = { 110, 126 };
    TEST_ASSERT ( put_indexed_file ( &disc, "L", 129, 100, segs_low, 2 ) == MZDSK_RES_OK, "put L" );
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x04, 129, 100, 48, 135, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "segment out of range" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_CONTIGUOUS );
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x04, 129, 100, 48, 141, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "segment at end" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_INDEXED );

    /* jiný typ je vždy souvislý */
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x01, 513, 300, 48, 1279, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "contiguous" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_CONTIGUOUS );
    TEST_ASSERT_EQ_INT ( count, 3 );

    /* malý buffer */
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x04, 129, 150, 48, 1279, list, 32,
                                     &count, &layout ) == MZDSK_RES_BUFFER_SMALL, "buffer small" );

    /* neplatný řetěz delší než buffer nebrání souvislému tvaru, který se vejde:
       fsize 508 čeká řetěz 3 bloků, blok 400 má odkaz 0, souvisle 2 bloky */
    write_link_block ( &disc, 400, 0x41, 0 );
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x03, 508, 400, 48, 1279, list, 2,
                                     &count, &layout ) == MZDSK_RES_OK, "chain fallback fits" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_CONTIGUOUS );
    TEST_ASSERT_EQ_INT ( count, 2 );

    close_disc ( &disc );
    return 0;
}


/** @brief Zacyklený řetěz 03h se nebere jako řetěz. */
static int test_fsmz_file_blocks_chain_loop ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    write_link_block ( &disc, 100, 0x58, 101 );
    write_link_block ( &disc, 101, 0x58, 100 );

    uint16_t list[FSMZ_FILE_BLOCKS_MAX];
    uint16_t count = 0;
    en_FSMZ_FILE_LAYOUT layout;
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x03, 600, 100, 48, 1279, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "loop" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_CONTIGUOUS );
    TEST_ASSERT_EQ_INT ( count, 3 );

    close_disc ( &disc );
    return 0;
}


/** @brief Prázdný soubor 04h (fsize 0) zabírá jen nulový indexový blok. */
static int test_fsmz_file_blocks_empty_indexed ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_indexed_file ( &disc, "E", 0, 150, NULL, 0 ) == MZDSK_RES_OK, "put" );

    uint16_t list[FSMZ_FILE_BLOCKS_MAX];
    uint16_t count = 0;
    en_FSMZ_FILE_LAYOUT layout;
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x04, 0, 150, 48, 1279, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "empty" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_INDEXED );
    TEST_ASSERT_EQ_INT ( count, 1 );
    TEST_ASSERT_EQ_INT ( list[0], 150 );

    close_disc ( &disc );
    return 0;
}


/** @brief Index s překrývajícími se úseky nebo ležící v úseku se nebere jako index. */
static int test_fsmz_file_blocks_index_overlap ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    uint16_t list[FSMZ_FILE_BLOCKS_MAX];
    uint16_t count = 0;
    en_FSMZ_FILE_LAYOUT layout;

    /* úseky 110 a 120 se překrývají (110 až 125 a 120 až 135) */
    const uint16_t segs_ovl[] = { 110, 120 };
    TEST_ASSERT ( put_indexed_file ( &disc, "O", 129, 100, segs_ovl, 2 ) == MZDSK_RES_OK, "put O" );
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x04, 129, 100, 48, 1279, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "overlap" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_CONTIGUOUS );

    /* index 205 leží v úseku 200 až 215 */
    const uint16_t segs_in[] = { 200 };
    TEST_ASSERT ( put_indexed_file ( &disc, "I", 10, 300, segs_in, 1 ) == MZDSK_RES_OK, "put I" );
    uint8_t buf[FSMZ_SECTOR_SIZE];
    memset ( buf, 0x00, sizeof ( buf ) );
    buf[0] = 200 & 0xFF;
    buf[1] = 200 >> 8;
    fsmz_write_block ( &disc, 205, buf );
    TEST_ASSERT ( fsmz_file_blocks ( &disc, 0x04, 10, 205, 48, 1279, list, FSMZ_FILE_BLOCKS_MAX,
                                     &count, &layout ) == MZDSK_RES_OK, "index in segment" );
    TEST_ASSERT_EQ_INT ( layout, FSMZ_FILE_LAYOUT_CONTIGUOUS );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Připraví disk s originálem řetězu 03h a jeho souvislou kopií se zastaralým odkazem.
 *
 * Originál C: řetěz 100, 101, 200, 201 (fsize 762). Kopie P: soubor 03h
 * uložený souvisle na 300 až 302 (fsize 762), jehož první blok nese odkaz
 * 101 (tak vypadá soubor vytažený s odkazy a vložený zpět). Řetěz kopie
 * 300 -> 101 -> 200 -> 201 má správnou délku i konec, kontrolou tvaru tedy
 * projde; rozpis ho musí poznat podle konfliktu s originálem.
 *
 * @param disc Výstup: naformátovaný testovací disk.
 * @return EXIT_SUCCESS, nebo EXIT_FAILURE.
 */
static int make_stale_copy_disc ( st_MZDSK_DISC *disc )
{
    if ( create_formatted_fsmz ( disc, 80 ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    const uint16_t chain[] = { 100, 101, 200, 201 };
    if ( put_chain_file ( disc, "C", 762, chain, 4 ) != MZDSK_RES_OK ) return EXIT_FAILURE;
    if ( put_contig_file_at ( disc, "P", 0x03, 762, 300, 0x58 ) != MZDSK_RES_OK ) return EXIT_FAILURE;
    write_link_block ( disc, 300, 0x58, 101 );
    return EXIT_SUCCESS;
}


/** @brief Rozpis přepne souvislou kopii se zastaralým řetězem na souvislý úsek. */
static int test_fsmz_dir_blocks_stale_copy ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( make_stale_copy_disc ( &disc ) );

    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT ( fsmz_read_dinfo ( &disc, &dinfo ) == MZDSK_RES_OK, "dinfo" );
    st_FSMZ_DIR_BLOCKS db;
    TEST_ASSERT ( fsmz_dir_blocks_build ( &disc, FSMZ_MAX_DIR_ITEMS, 48, 1279, &dinfo, &db ) == MZDSK_RES_OK, "build" );
    TEST_ASSERT_EQ_INT ( db.items_count, 2 );
    /* originál: řetěz koliduje, souvislý úsek 100-102 má blok 102 volný v bitmapě -> nejistý */
    TEST_ASSERT_EQ_INT ( db.items[0].layout, FSMZ_FILE_LAYOUT_CHAIN );
    TEST_ASSERT_EQ_INT ( db.items[0].state, FSMZ_DIR_BLOCKS_UNCERTAIN );
    TEST_ASSERT_EQ_INT ( db.items[0].count, 5 );
    /* kopie: souvislý úsek 300-302 čistý a v bitmapě obsazený -> přepnutá */
    TEST_ASSERT_EQ_INT ( db.items[1].state, FSMZ_DIR_BLOCKS_DEMOTED );
    TEST_ASSERT_EQ_INT ( db.items[1].count, 3 );
    TEST_ASSERT_EQ_INT ( db.claims[101], 1 );
    TEST_ASSERT_EQ_INT ( db.claims[301], 1 );
    fsmz_dir_blocks_free ( &db );
    TEST_ASSERT ( db.claims == NULL, "freed" );

    /* bez bitmapy se nepřepíná: obě položky nejisté */
    TEST_ASSERT ( fsmz_dir_blocks_build ( &disc, FSMZ_MAX_DIR_ITEMS, 48, 1279, NULL, &db ) == MZDSK_RES_OK, "build nohint" );
    TEST_ASSERT_EQ_INT ( db.items[1].state, FSMZ_DIR_BLOCKS_UNCERTAIN );
    fsmz_dir_blocks_free ( &db );

    /* příliš velký adresář */
    TEST_ASSERT ( fsmz_dir_blocks_build ( &disc, 128, 48, 1279, NULL, &db ) == MZDSK_RES_INVALID_PARAM, "dir items" );

    close_disc ( &disc );
    return 0;
}


/** @brief Smazání kopie se zastaralým řetězem uvolní její souvislý úsek, originál zůstane. */
static int test_fsmz_unlink_stale_copy ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( make_stale_copy_disc ( &disc ) );
    uint16_t used0 = dinfo_used ( &disc );

    uint8_t name[] = { 'P', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink" );

    for ( uint16_t b = 300; b <= 302; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 101 ), 1 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 200 ), 1 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 201 ), 1 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 - 3 );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 1 );

    close_disc ( &disc );
    return 0;
}


/** @brief Smazání originálu uvolní celý jeho řetěz, souvislá kopie zůstane. */
static int test_fsmz_unlink_original_with_stale_copy ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( make_stale_copy_disc ( &disc ) );
    uint16_t used0 = dinfo_used ( &disc );

    uint8_t name[] = { 'C', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink" );

    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 100 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 101 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 200 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 201 ), 0 );
    for ( uint16_t b = 300; b <= 302; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), 1 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 - 4 );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Repair obsadí řetěz originálu i celý souvislý úsek kopie se zastaralým řetězem.
 *
 * Souvislý výklad originálu (blok 102) neobsadí, protože ho neměla
 * obsazený ani stará bitmapa.
 */
static int test_fsmz_repair_stale_copy ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( make_stale_copy_disc ( &disc ) );

    TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK, "repair" );

    const uint16_t used_blocks[] = { 100, 101, 200, 201, 300, 301, 302 };
    for ( int i = 0; i < 7; i++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, used_blocks[i] ), 1 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 102 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 202 ), 0 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), FSMZ_DEFAULT_FAREA_BLOCK + 7 );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Bitmapa nafouknutá dřívějším repair: oba soubory jsou kandidáty a žádný se nepřepne.
 *
 * Zastaralá kopie jako v make_stale_copy_disc(), navíc obsazený blok 102
 * (souvislý výklad originálu). `era` originálu uvolní jen bloky, které
 * nesdílí s kopií (100, 102), řetěz 101, 200, 201 i kopie zůstanou.
 */
static int test_fsmz_polluted_bitmap_no_demotion ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( make_stale_copy_disc ( &disc ) );
    const uint16_t extra[] = { 102 };
    mark_blocks ( &disc, extra, 1 );

    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT ( fsmz_read_dinfo ( &disc, &dinfo ) == MZDSK_RES_OK, "dinfo" );
    st_FSMZ_DIR_BLOCKS db;
    TEST_ASSERT ( fsmz_dir_blocks_build ( &disc, FSMZ_MAX_DIR_ITEMS, 48, 1279, &dinfo, &db ) == MZDSK_RES_OK, "build" );
    TEST_ASSERT_EQ_INT ( db.items[0].state, FSMZ_DIR_BLOCKS_UNCERTAIN );
    TEST_ASSERT_EQ_INT ( db.items[1].state, FSMZ_DIR_BLOCKS_UNCERTAIN );
    fsmz_dir_blocks_free ( &db );

    uint16_t used0 = dinfo_used ( &disc );
    uint8_t name[] = { 'C', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink" );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 100 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 102 ), 0 );
    const uint16_t kept[] = { 101, 200, 201, 300, 301, 302 };
    for ( int i = 0; i < 6; i++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, kept[i] ), 1 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 - 2 );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Repair kopie se zastaralým řetězem na smazaný originál a vynulovanou bitmapou.
 *
 * Originál C ze make_stale_copy_disc() se smaže (jeho řetěz 100, 101, 200, 201
 * se uvolní), bitmapa se vynuluje. Řetěz kopie P (300, 101, 200, 201) pak
 * projde kontrolou tvaru, stará bitmapa ale s adresářem nesouhlasí, takže
 * repair musí obsadit i souvislá data kopie 300-302.
 */
static int test_fsmz_repair_stale_copy_deleted_original ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( make_stale_copy_disc ( &disc ) );
    uint8_t name[] = { 'C', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink C" );

    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT ( fsmz_read_dinfo ( &disc, &dinfo ) == MZDSK_RES_OK, "dinfo" );
    memset ( dinfo.map, 0x00, sizeof ( dinfo.map ) );
    TEST_ASSERT ( fsmz_write_dinfo ( &disc, &dinfo ) == MZDSK_RES_OK, "zero bitmap" );

    TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK, "repair" );
    for ( uint16_t b = 300; b <= 302; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), 1 );

    close_disc ( &disc );
    return 0;
}


/** @brief Repair neobsadí souvislý úsek řetězu bez konfliktu, který stará bitmapa neměla. */
static int test_fsmz_repair_chain_no_contig ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    const uint16_t chain[] = { 100, 150 };
    TEST_ASSERT ( put_chain_file ( &disc, "CH", 300, chain, 2 ) == MZDSK_RES_OK, "put CH" );

    TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK, "repair" );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 100 ), 1 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 150 ), 1 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 101 ), 0 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), FSMZ_DEFAULT_FAREA_BLOCK + 2 );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Znepřístupní blok FSMZ přejmenováním ID jeho sektoru (čtení pak selže).
 *
 * @param disc Otevřený disk.
 * @param block Číslo bloku.
 * @return EXIT_SUCCESS, pokud čtení bloku po změně selhává.
 */
static int break_block ( st_MZDSK_DISC *disc, uint16_t block )
{
    uint16_t trsec = fsmz_block2trsec ( block );
    uint8_t track = (uint8_t) ( trsec >> 8 );
    uint8_t sector = (uint8_t) ( trsec & 0xFF );
    if ( dsk_tools_set_sector_id ( disc->handler, track, (uint8_t) ( sector - 1 ), 0xF0 ) != EXIT_SUCCESS ) return EXIT_FAILURE;
    uint8_t buf [ FSMZ_SECTOR_SIZE ];
    return ( fsmz_rw_block ( FSMZ_IOOP_READ, disc, block, buf ) != MZDSK_RES_OK ) ? EXIT_SUCCESS : EXIT_FAILURE;
}


/**
 * @brief Nečitelný blok jiného řetězu: `era` smaže položku, ale bloky neuvolní;
 *        repair ponechá bity staré bitmapy.
 */
static int test_fsmz_unreadable_other_chain ( void )
{
    for ( int op = 0; op < 2; op++ ) {
        st_MZDSK_DISC disc;
        TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
        const uint16_t a[] = { 100, 150 };
        const uint16_t b[] = { 200, 250 };
        TEST_ASSERT ( put_chain_file ( &disc, "A", 300, a, 2 ) == MZDSK_RES_OK, "put A" );
        TEST_ASSERT ( put_chain_file ( &disc, "B", 300, b, 2 ) == MZDSK_RES_OK, "put B" );
        TEST_ASSERT_OK ( break_block ( &disc, 200 ) );
        uint16_t used0 = dinfo_used ( &disc );

        if ( op == 0 ) {
            uint8_t name[] = { 'A', 0x0D };
            TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink" );
            TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 1 );
            TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 100 ), 1 );
            TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 150 ), 1 );
            TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 );
        } else {
            TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK, "repair" );
            const uint16_t kept[] = { 100, 150, 200, 250 };
            for ( int i = 0; i < 4; i++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, kept[i] ), 1 );
        }
        close_disc ( &disc );
    }
    return 0;
}


/**
 * @brief Rozhodnutí o zastaralém řetězu nezávisí na pořadí položek v adresáři.
 *
 * Originál C: řetěz 100 -> 150 -> 200 -> 201 (druhý blok nesousedí s prvním),
 * kopie P: souvisle 300-302 s odkazem 150. Pro obě pořadí v adresáři
 * musí `era P` uvolnit jen 300-302 a `era C` jen řetěz originálu.
 */
static int test_fsmz_stale_copy_order_independent ( void )
{
    for ( int order = 0; order < 2; order++ ) {
        for ( int victim = 0; victim < 2; victim++ ) {
            st_MZDSK_DISC disc;
            TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
            const uint16_t chain[] = { 100, 150, 200, 201 };
            if ( order == 1 ) {
                TEST_ASSERT ( put_contig_file_at ( &disc, "P", 0x03, 762, 300, 0x58 ) == MZDSK_RES_OK, "put P" );
            }
            TEST_ASSERT ( put_chain_file ( &disc, "C", 762, chain, 4 ) == MZDSK_RES_OK, "put C" );
            if ( order == 0 ) {
                TEST_ASSERT ( put_contig_file_at ( &disc, "P", 0x03, 762, 300, 0x58 ) == MZDSK_RES_OK, "put P" );
            }
            write_link_block ( &disc, 300, 0x58, 150 );
            uint16_t used0 = dinfo_used ( &disc );

            uint8_t name[] = { (uint8_t) ( victim ? 'C' : 'P' ), 0x0D };
            TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink" );

            int c_used = victim ? 0 : 1;
            int p_used = victim ? 1 : 0;
            for ( int i = 0; i < 4; i++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, chain[i] ), c_used );
            for ( uint16_t b = 300; b <= 302; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), p_used );
            TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 101 ), 0 );
            TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 - ( victim ? 4 : 3 ) );

            close_disc ( &disc );
        }
    }
    return 0;
}


/** @brief Smazání souboru mimo první blok adresáře (pozice 9) zapíše správný blok adresáře. */
static int test_fsmz_unlink_second_dir_block ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    char name[4] = "F0";
    for ( int i = 0; i < 9; i++ ) {
        name[1] = (char) ( '1' + i );
        TEST_ASSERT ( put_contig_file_at ( &disc, name, 0x01, 256, (uint16_t) ( 100 + i ), 0xAA ) == MZDSK_RES_OK, "put" );
    }
    const uint16_t chain[] = { 120, 130 };
    TEST_ASSERT ( put_chain_file ( &disc, "CH", 300, chain, 2 ) == MZDSK_RES_OK, "put CH" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 10 );

    uint8_t mz[] = { 'C', 'H', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, mz, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 9 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 120 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 130 ), 0 );
    for ( uint16_t b = 100; b < 109; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), 1 );

    uint8_t f9[] = { 'F', '9', 0x0D };
    en_MZDSK_RES res;
    TEST_ASSERT ( fsmz_search_file ( &disc, f9, NULL, FSMZ_MAX_DIR_ITEMS, &res ) != NULL, "F9 kept" );

    close_disc ( &disc );
    return 0;
}


/** @brief Unlink s poškozeným farea v DINFO odmítne smazání a disk nezmění. */
static int test_fsmz_unlink_bad_farea ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    TEST_ASSERT ( put_contig_file_at ( &disc, "B", 0x01, 256, 100, 0xAA ) == MZDSK_RES_OK, "put B" );

    st_FSMZ_DINFO_BLOCK dinfo;
    fsmz_read_dinfo ( &disc, &dinfo );
    dinfo.farea = 0;
    fsmz_write_dinfo ( &disc, &dinfo );

    uint8_t name[] = { 'B', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_FORMAT_ERROR, "format error" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 1 );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Smazání řetězu 03h uvolní přesně jeho bloky, ne blok souboru za ním.
 *
 * Řetěz 100, 101, 200, 201 (fsize 762) a souvislý soubor B na 102 až 104.
 * Dřívější výpočet uvolnil 100 až 102 (blok souboru B) a 200, 201 nechal.
 */
static int test_fsmz_unlink_chain_03h ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_contig_file_at ( &disc, "B", 0x01, 768, 102, 0xAA ) == MZDSK_RES_OK, "put B" );
    const uint16_t chain[] = { 100, 101, 200, 201 };
    TEST_ASSERT ( put_chain_file ( &disc, "C", 762, chain, 4 ) == MZDSK_RES_OK, "put C" );
    uint16_t used0 = dinfo_used ( &disc );

    uint8_t name[] = { 'C', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink" );

    for ( int i = 0; i < 4; i++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, chain[i] ), 0 );
    for ( uint16_t b = 102; b <= 104; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), 1 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 - 4 );

    close_disc ( &disc );
    return 0;
}


/** @brief Smazání souboru 04h uvolní index a všechny úseky, nic jiného. */
static int test_fsmz_unlink_indexed_04h ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_contig_file_at ( &disc, "B", 0x01, 256, 101, 0xAA ) == MZDSK_RES_OK, "put B" );
    const uint16_t segs[] = { 110, 126 };
    TEST_ASSERT ( put_indexed_file ( &disc, "X", 129, 100, segs, 2 ) == MZDSK_RES_OK, "put X" );
    uint16_t used0 = dinfo_used ( &disc );

    uint8_t name[] = { 'X', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink" );

    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 100 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 101 ), 1 );
    for ( uint16_t b = 110; b < 142; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), 0 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 - 33 );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Soubor 03h uložený souvisle (bez platného řetězu) se maže jako souvislý.
 *
 * Bajty 254-255 bloku 100 obsahují 300 (blok souboru B), dál řetěz nedává smysl.
 * Smazat se smí jen 100 až 102, blok 300 musí zůstat obsazený.
 */
static int test_fsmz_unlink_03h_contiguous_fallback ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    TEST_ASSERT ( put_contig_file_at ( &disc, "B", 0x01, 256, 300, 0xAA ) == MZDSK_RES_OK, "put B" );
    TEST_ASSERT ( put_contig_file_at ( &disc, "P", 0x03, 700, 100, 0x41 ) == MZDSK_RES_OK, "put P" );
    write_link_block ( &disc, 100, 0x41, 300 );
    uint16_t used0 = dinfo_used ( &disc );

    uint8_t name[] = { 'P', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, name, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink" );

    for ( uint16_t b = 100; b <= 102; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 300 ), 1 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 - 3 );

    close_disc ( &disc );
    return 0;
}


/** @brief Repair započítá do bitmapy řetězy 03h a úseky 04h. */
static int test_fsmz_repair_chain_and_index ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );

    const uint16_t chain[] = { 100, 101, 200, 201 };
    TEST_ASSERT ( put_chain_file ( &disc, "C", 762, chain, 4 ) == MZDSK_RES_OK, "put C" );
    TEST_ASSERT ( put_contig_file_at ( &disc, "B", 0x01, 768, 102, 0xAA ) == MZDSK_RES_OK, "put B" );
    const uint16_t segs[] = { 160, 176 };
    TEST_ASSERT ( put_indexed_file ( &disc, "X", 200, 150, segs, 2 ) == MZDSK_RES_OK, "put X" );

    st_FSMZ_DINFO_BLOCK dinfo;
    fsmz_read_dinfo ( &disc, &dinfo );
    memset ( dinfo.map, 0, sizeof ( dinfo.map ) );
    dinfo.used = 0;
    fsmz_write_dinfo ( &disc, &dinfo );

    TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK, "repair" );

    for ( int i = 0; i < 4; i++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, chain[i] ), 1 );
    for ( uint16_t b = 102; b <= 104; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), 1 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 150 ), 1 );
    for ( uint16_t b = 160; b < 192; b++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, b ), 1 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 105 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 151 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 192 ), 0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 202 ), 0 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), FSMZ_DEFAULT_FAREA_BLOCK + 4 + 3 + 33 );

    close_disc ( &disc );
    return 0;
}

/* ====================================================================
 *  main
 * ==================================================================== */



/* ====================================================================
 *  Testy: zápis, čtení a defrag souborů BASICu 03h a 04h
 * ==================================================================== */


/**
 * @brief Najde pozici položky adresáře podle jména.
 *
 * @param disc Otevřený testovací disk.
 * @param name Jméno v ASCII.
 * @param[out] item Kopie položky (smí být NULL).
 * @return Pozice (ID + 1), 0 = nenalezeno.
 */
static uint8_t find_position ( st_MZDSK_DISC *disc, const char *name, st_FSMZ_DIR_ITEM *item )
{
    st_FSMZ_DIR dir;
    en_MZDSK_RES err;
    st_FSMZ_DIR_ITEM *it = fsmz_tool_get_diritem_pointer_and_dir_by_name ( disc, (char *) name, &dir, FSMZ_MAX_DIR_ITEMS, &err );
    if ( err != MZDSK_RES_OK || it == NULL ) return 0;
    if ( item ) memcpy ( item, it, sizeof ( *item ) );
    return (uint8_t) ( dir.position - 1 );
}


/**
 * @brief Zapíše soubor přes fsmz_write_file() s daty podle vzorku ( i * mul + add ) & 0xFF.
 *
 * @param disc Otevřený testovací disk.
 * @param name Jméno v ASCII (do 16 znaků).
 * @param ftype Typ souboru.
 * @param size Délka dat.
 * @param add Posun vzorku.
 * @return Výsledek fsmz_write_file().
 */
static en_MZDSK_RES write_pattern_file ( st_MZDSK_DISC *disc, const char *name, uint8_t ftype, uint16_t size, uint8_t add )
{
    uint8_t fname[FSMZ_FNAME_LENGTH];
    memset ( fname, 0x0D, sizeof ( fname ) );
    memcpy ( fname, name, strlen ( name ) );
    uint8_t *data = (uint8_t *) malloc ( size ? size : 1 );
    if ( !data ) return MZDSK_RES_UNKNOWN_ERROR;
    for ( uint32_t i = 0; i < size; i++ ) data[i] = (uint8_t) ( i * 7 + add );
    en_MZDSK_RES res = fsmz_write_file ( disc, ftype, fname, size, 0x1200, 0x0000, data, FSMZ_MAX_DIR_ITEMS );
    free ( data );
    return res;
}


/**
 * @brief Přečte soubor podle jména a porovná ho se vzorkem write_pattern_file().
 *
 * @param disc Otevřený testovací disk.
 * @param name Jméno v ASCII.
 * @param size Očekávaná délka dat.
 * @param add Posun vzorku.
 * @param layout Očekávané rozložení.
 * @return 1 = shoda, 0 = jinak.
 */
static int pattern_file_matches ( st_MZDSK_DISC *disc, const char *name, uint32_t size, uint8_t add, en_FSMZ_FILE_LAYOUT layout )
{
    uint8_t pos = find_position ( disc, name, NULL );
    if ( pos == 0 ) return 0;
    uint8_t *buf = (uint8_t *) malloc ( 0x10000 );
    if ( !buf ) return 0;
    uint32_t got = 0;
    en_FSMZ_FILE_LAYOUT lay = FSMZ_FILE_LAYOUT_CONTIGUOUS;
    int ok = ( fsmz_read_file_by_position ( disc, FSMZ_MAX_DIR_ITEMS, pos, buf, 0x10000, &got, &lay ) == MZDSK_RES_OK );
    ok = ok && got == size && lay == layout;
    for ( uint32_t i = 0; ok && i < size; i++ ) {
        if ( buf[i] != (uint8_t) ( i * 7 + add ) ) ok = 0;
    }
    free ( buf );
    return ok;
}


/**
 * @brief Zápis 03h je řetěz po prvních volných blocích: přeskočí díru, odkazy LE, konec 0, výplň nulami.
 *
 * Díra po smazaném souboru H (1 blok) mezi A a B: první blok řetězu jde do
 * díry, další dva za B. 600 B = floor(600 / 254) + 1 = 3 bloky.
 */
static int test_fsmz_write_chain_03h ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    TEST_ASSERT ( write_pattern_file ( &disc, "A", 0x01, 256, 1 ) == MZDSK_RES_OK, "A" );
    TEST_ASSERT ( write_pattern_file ( &disc, "H", 0x01, 256, 2 ) == MZDSK_RES_OK, "H" );
    TEST_ASSERT ( write_pattern_file ( &disc, "B", 0x01, 256, 3 ) == MZDSK_RES_OK, "B" );
    st_FSMZ_DIR_ITEM h, b;
    TEST_ASSERT ( find_position ( &disc, "H", &h ) != 0, "find H" );
    TEST_ASSERT ( find_position ( &disc, "B", &b ) != 0, "find B" );
    uint8_t hname[] = { 'H', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, hname, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink H" );
    uint16_t used0 = dinfo_used ( &disc );

    TEST_ASSERT ( write_pattern_file ( &disc, "C", 0x03, 600, 9 ) == MZDSK_RES_OK, "put C" );
    st_FSMZ_DIR_ITEM c;
    TEST_ASSERT ( find_position ( &disc, "C", &c ) != 0, "find C" );
    TEST_ASSERT_EQ_INT ( c.ftype, 0x03 );
    TEST_ASSERT_EQ_INT ( c.fsize, 600 );
    TEST_ASSERT_EQ_INT ( c.block, h.block );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 + 3 );

    const uint16_t chain[] = { h.block, (uint16_t) ( b.block + 1 ), (uint16_t) ( b.block + 2 ) };
    uint8_t buf[FSMZ_SECTOR_SIZE];
    for ( int i = 0; i < 3; i++ ) {
        TEST_ASSERT_EQ_INT ( block_is_used ( &disc, chain[i] ), 1 );
        TEST_ASSERT ( fsmz_read_block ( &disc, chain[i], buf ) == MZDSK_RES_OK, "read" );
        uint16_t link = (uint16_t) ( buf[254] | ( buf[255] << 8 ) );
        TEST_ASSERT_EQ_INT ( link, ( i < 2 ) ? chain[i + 1] : 0 );
    }
    /* poslední blok: 600 - 2 * 254 = 92 B dat, zbytek nuly */
    TEST_ASSERT_BYTE ( buf, 91, (uint8_t) ( 599 * 7 + 9 ) );
    TEST_ASSERT_BYTE ( buf, 92, 0x00 );
    TEST_ASSERT_BYTE ( buf, 253, 0x00 );

    uint16_t list[16], count;
    en_FSMZ_FILE_LAYOUT lay;
    TEST_ASSERT ( fsmz_file_blocks ( &disc, c.ftype, c.fsize, c.block, 0, 0xFFFF, list, 16, &count, &lay ) == MZDSK_RES_OK, "shape" );
    TEST_ASSERT_EQ_INT ( lay, FSMZ_FILE_LAYOUT_CHAIN );
    TEST_ASSERT_EQ_INT ( count, 3 );
    TEST_ASSERT ( pattern_file_matches ( &disc, "C", 600, 9, FSMZ_FILE_LAYOUT_CHAIN ), "read back" );

    close_disc ( &disc );
    return 0;
}


/** @brief 03h s daty na násobek 254 B má prázdný blok navíc; prázdný soubor má jeden blok s odkazem 0. */
static int test_fsmz_write_chain_03h_edges ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    uint16_t used0 = dinfo_used ( &disc );
    TEST_ASSERT ( write_pattern_file ( &disc, "K", 0x03, 254, 4 ) == MZDSK_RES_OK, "254" );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 + 2 );
    TEST_ASSERT ( pattern_file_matches ( &disc, "K", 254, 4, FSMZ_FILE_LAYOUT_CHAIN ), "254 read" );
    TEST_ASSERT ( write_pattern_file ( &disc, "E", 0x03, 0, 0 ) == MZDSK_RES_OK, "empty" );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 + 3 );
    TEST_ASSERT ( pattern_file_matches ( &disc, "E", 0, 0, FSMZ_FILE_LAYOUT_CHAIN ), "empty read" );
    close_disc ( &disc );
    return 0;
}


/**
 * @brief Zápis 04h: index do první volné díry, úseky po 16 souvislých blocích, výplň 0x20.
 *
 * 129 záznamů (4128 B) = 2 úseky. Díra 1 blok (smazaný H) dostane index,
 * úseky jdou za B. Položky indexu 2 až 127 jsou 0; záznam 130 (druhý
 * záznam druhého úseku) je nevyplněný = 0x20.
 */
static int test_fsmz_write_indexed_04h ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    TEST_ASSERT ( write_pattern_file ( &disc, "A", 0x01, 256, 1 ) == MZDSK_RES_OK, "A" );
    TEST_ASSERT ( write_pattern_file ( &disc, "H", 0x01, 256, 2 ) == MZDSK_RES_OK, "H" );
    TEST_ASSERT ( write_pattern_file ( &disc, "B", 0x01, 256, 3 ) == MZDSK_RES_OK, "B" );
    st_FSMZ_DIR_ITEM h, b;
    TEST_ASSERT ( find_position ( &disc, "H", &h ) != 0, "find H" );
    TEST_ASSERT ( find_position ( &disc, "B", &b ) != 0, "find B" );
    uint8_t hname[] = { 'H', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, hname, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink H" );
    uint16_t used0 = dinfo_used ( &disc );

    TEST_ASSERT ( write_pattern_file ( &disc, "R", 0x04, 129 * 32, 5 ) == MZDSK_RES_OK, "put R" );
    st_FSMZ_DIR_ITEM r;
    TEST_ASSERT ( find_position ( &disc, "R", &r ) != 0, "find R" );
    TEST_ASSERT_EQ_INT ( r.fsize, 129 );
    TEST_ASSERT_EQ_INT ( r.block, h.block );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 + 33 );

    uint8_t buf[FSMZ_SECTOR_SIZE];
    TEST_ASSERT ( fsmz_read_block ( &disc, r.block, buf ) == MZDSK_RES_OK, "index" );
    const uint16_t s0 = (uint16_t) ( buf[0] | ( buf[1] << 8 ) );
    const uint16_t s1 = (uint16_t) ( buf[2] | ( buf[3] << 8 ) );
    TEST_ASSERT_EQ_INT ( s0, b.block + 1 );
    TEST_ASSERT_EQ_INT ( s1, b.block + 17 );
    for ( int i = 4; i < FSMZ_SECTOR_SIZE; i++ ) TEST_ASSERT_BYTE ( buf, i, 0x00 );

    TEST_ASSERT ( fsmz_read_block ( &disc, s1, buf ) == MZDSK_RES_OK, "seg1" );
    TEST_ASSERT_BYTE ( buf, 0, (uint8_t) ( 128 * 32 * 7 + 5 ) );
    TEST_ASSERT_BYTE ( buf, 31, (uint8_t) ( ( 128 * 32 + 31 ) * 7 + 5 ) );
    TEST_ASSERT_BYTE ( buf, 32, 0x20 );
    TEST_ASSERT ( fsmz_read_block ( &disc, (uint16_t) ( s1 + 15 ), buf ) == MZDSK_RES_OK, "seg1 end" );
    TEST_ASSERT_BYTE ( buf, 255, 0x20 );
    for ( uint16_t k = 0; k < 16; k++ ) {
        TEST_ASSERT_EQ_INT ( block_is_used ( &disc, (uint16_t) ( s0 + k ) ), 1 );
        TEST_ASSERT_EQ_INT ( block_is_used ( &disc, (uint16_t) ( s1 + k ) ), 1 );
    }
    TEST_ASSERT ( pattern_file_matches ( &disc, "R", 129 * 32, 5, FSMZ_FILE_LAYOUT_INDEXED ), "read back" );

    /* smazání uvolní přesně index a úseky */
    uint8_t rname[] = { 'R', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, rname, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink R" );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 );

    close_disc ( &disc );
    return 0;
}


/** @brief 04h: délka mimo násobek 32 = INVALID_PARAM; prázdný soubor = jen nulový index. */
static int test_fsmz_write_indexed_04h_edges ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    uint16_t used0 = dinfo_used ( &disc );
    TEST_ASSERT ( write_pattern_file ( &disc, "BAD", 0x04, 33, 0 ) == MZDSK_RES_INVALID_PARAM, "33 B" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 0 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 );

    TEST_ASSERT ( write_pattern_file ( &disc, "Z", 0x04, 0, 0 ) == MZDSK_RES_OK, "empty" );
    st_FSMZ_DIR_ITEM z;
    TEST_ASSERT ( find_position ( &disc, "Z", &z ) != 0, "find Z" );
    TEST_ASSERT_EQ_INT ( z.fsize, 0 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 + 1 );
    uint8_t buf[FSMZ_SECTOR_SIZE];
    TEST_ASSERT ( fsmz_read_block ( &disc, z.block, buf ) == MZDSK_RES_OK, "index" );
    for ( int i = 0; i < FSMZ_SECTOR_SIZE; i++ ) TEST_ASSERT_BYTE ( buf, i, 0x00 );
    TEST_ASSERT ( pattern_file_matches ( &disc, "Z", 0, 0, FSMZ_FILE_LAYOUT_INDEXED ), "read back" );
    close_disc ( &disc );
    return 0;
}


/**
 * @brief Chybí 16 souvislých bloků pro úsek (NO_SPACE) nebo bloky pro řetěz (DISK_FULL): disk beze změny.
 */
static int test_fsmz_write_layout_no_space ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT ( fsmz_read_dinfo ( &disc, &dinfo ) == MZDSK_RES_OK, "dinfo" );
    const uint16_t last = fsmz_last_usable_block ( &disc, &dinfo );

    /* každý desátý blok obsazený: volných dost, souvislých 16 nikde */
    for ( uint32_t bl = dinfo.farea; bl <= last; bl += 10 ) {
        uint16_t b16 = (uint16_t) bl;
        mark_blocks ( &disc, &b16, 1 );
    }
    uint16_t used0 = dinfo_used ( &disc );
    TEST_ASSERT ( write_pattern_file ( &disc, "R", 0x04, 32, 0 ) == MZDSK_RES_NO_SPACE, "no run" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 0 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 );

    /* všechno obsazené kromě 2 bloků: řetěz 600 B potřebuje 3 */
    for ( uint32_t bl = dinfo.farea; bl <= last; bl++ ) {
        uint16_t b16 = (uint16_t) bl;
        if ( bl != (uint32_t) dinfo.farea + 5 && bl != (uint32_t) dinfo.farea + 55 ) mark_blocks ( &disc, &b16, 1 );
    }
    used0 = dinfo_used ( &disc );
    TEST_ASSERT ( write_pattern_file ( &disc, "C", 0x03, 600, 0 ) == MZDSK_RES_DISK_FULL, "chain full" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 0 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, (uint16_t) ( dinfo.farea + 5 ) ), 0 );

    /* 500 B = 2 bloky řetězu se vejdou i do roztroušených bloků */
    TEST_ASSERT ( write_pattern_file ( &disc, "D", 0x03, 500, 3 ) == MZDSK_RES_OK, "chain fits" );
    TEST_ASSERT ( pattern_file_matches ( &disc, "D", 500, 3, FSMZ_FILE_LAYOUT_CHAIN ), "read back" );
    close_disc ( &disc );
    return 0;
}


/**
 * @brief Defrag zachová řetěz 03h a index 04h: data, rozložení, zámek a adresy; disk se zhutní.
 */
static int test_fsmz_defrag_chain_and_index ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    TEST_ASSERT ( write_pattern_file ( &disc, "H1", 0x01, 300, 1 ) == MZDSK_RES_OK, "H1" );
    TEST_ASSERT ( write_pattern_file ( &disc, "P", 0x01, 700, 2 ) == MZDSK_RES_OK, "P" );
    TEST_ASSERT ( write_pattern_file ( &disc, "H2", 0x01, 256, 3 ) == MZDSK_RES_OK, "H2" );
    TEST_ASSERT ( write_pattern_file ( &disc, "Q", 0x01, 256, 4 ) == MZDSK_RES_OK, "Q" );
    uint8_t n1[] = { 'H', '1', 0x0D }, n2[] = { 'H', '2', 0x0D };
    TEST_ASSERT ( fsmz_unlink_file ( &disc, n1, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink H1" );
    TEST_ASSERT ( fsmz_unlink_file ( &disc, n2, FSMZ_MAX_DIR_ITEMS, 0 ) == MZDSK_RES_OK, "unlink H2" );
    /* řetěz přes díry H1 (2 bloky), H2 (1 blok) a za Q; index v díře, úseky za řetězem */
    TEST_ASSERT ( write_pattern_file ( &disc, "C", 0x03, 1000, 6 ) == MZDSK_RES_OK, "C" );
    TEST_ASSERT ( write_pattern_file ( &disc, "R", 0x04, 200 * 32, 8 ) == MZDSK_RES_OK, "R" );

    /* zámek na C */
    st_FSMZ_DIR_ITEM c;
    uint8_t cpos = find_position ( &disc, "C", &c );
    TEST_ASSERT ( cpos != 0, "find C" );
    c.locked = 1;
    TEST_ASSERT ( fsmz_save_diritem_to_position ( &disc, &c, cpos, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK, "lock" );
    uint16_t used0 = dinfo_used ( &disc );

    TEST_ASSERT ( fsmz_tool_defrag ( &disc, FSMZ_MAX_DIR_ITEMS, NULL, NULL ) == MZDSK_RES_OK, "defrag" );

    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 4 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 );
    TEST_ASSERT ( pattern_file_matches ( &disc, "P", 700, 2, FSMZ_FILE_LAYOUT_CONTIGUOUS ), "P" );
    TEST_ASSERT ( pattern_file_matches ( &disc, "Q", 256, 4, FSMZ_FILE_LAYOUT_CONTIGUOUS ), "Q" );
    TEST_ASSERT ( pattern_file_matches ( &disc, "C", 1000, 6, FSMZ_FILE_LAYOUT_CHAIN ), "C" );
    TEST_ASSERT ( pattern_file_matches ( &disc, "R", 200 * 32, 8, FSMZ_FILE_LAYOUT_INDEXED ), "R" );
    TEST_ASSERT ( find_position ( &disc, "C", &c ) != 0, "find C" );
    TEST_ASSERT_EQ_INT ( c.locked, 1 );
    TEST_ASSERT_EQ_INT ( c.fstrt, 0x1200 );

    /* zhutnění: P (3) + Q (1) + C (4) + R (1 + 32) = 41 bloků od farea bez děr */
    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT ( fsmz_read_dinfo ( &disc, &dinfo ) == MZDSK_RES_OK, "dinfo" );
    for ( uint16_t k = 0; k < 41; k++ ) TEST_ASSERT_EQ_INT ( block_is_used ( &disc, (uint16_t) ( dinfo.farea + k ) ), 1 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, (uint16_t) ( dinfo.farea + 41 ) ), 0 );

    /* repair po defragu bitmapu nemění */
    TEST_ASSERT ( fsmz_tool_repair_dinfo ( &disc, FSMZ_MAX_DIR_ITEMS ) == MZDSK_RES_OK, "repair" );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 );

    close_disc ( &disc );
    return 0;
}


/**
 * @brief Nečitelný blok řetězu: čtení vrátí DSK_ERROR a defrag skončí před formátem (adresář beze změny).
 */
static int test_fsmz_read_and_defrag_unreadable ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    const uint16_t chain[] = { 100, 150 };
    TEST_ASSERT ( put_chain_file ( &disc, "C", 300, chain, 2 ) == MZDSK_RES_OK, "put C" );
    TEST_ASSERT ( write_pattern_file ( &disc, "A", 0x01, 256, 1 ) == MZDSK_RES_OK, "A" );
    TEST_ASSERT_OK ( break_block ( &disc, 150 ) );

    uint8_t pos = find_position ( &disc, "C", NULL );
    TEST_ASSERT ( pos != 0, "find C" );
    uint8_t buf[512];
    uint32_t got = 0;
    TEST_ASSERT ( fsmz_read_file_by_position ( &disc, FSMZ_MAX_DIR_ITEMS, pos, buf, sizeof ( buf ), &got, NULL ) == MZDSK_RES_DSK_ERROR, "read" );

    uint16_t used0 = dinfo_used ( &disc );
    TEST_ASSERT ( fsmz_tool_defrag ( &disc, FSMZ_MAX_DIR_ITEMS, NULL, NULL ) != MZDSK_RES_OK, "defrag fails" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 2 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 );
    TEST_ASSERT_EQ_INT ( block_is_used ( &disc, 100 ), 1 );

    /* malý buffer: BUFFER_SMALL a out_size s délkou dat */
    pos = find_position ( &disc, "A", NULL );
    TEST_ASSERT ( fsmz_read_file_by_position ( &disc, FSMZ_MAX_DIR_ITEMS, pos, buf, 100, &got, NULL ) == MZDSK_RES_BUFFER_SMALL, "small" );
    TEST_ASSERT_EQ_INT ( got, 256 );
    /* prázdná pozice */
    TEST_ASSERT ( fsmz_read_file_by_position ( &disc, FSMZ_MAX_DIR_ITEMS, 40, buf, sizeof ( buf ), &got, NULL ) == MZDSK_RES_FILE_NOT_FOUND, "empty slot" );
    close_disc ( &disc );
    return 0;
}



/**
 * @brief Prázdný souvislý soubor: zápis projde bez alokace (block = farea) a defrag ho zachová.
 *
 * Dřív fsmz_check_free_blocks() s 0 bloky vrátila NO_SPACE a defrag disku
 * s takovým souborem selhal až po formátu.
 */
static int test_fsmz_write_empty_contiguous ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    uint16_t used0 = dinfo_used ( &disc );
    TEST_ASSERT ( write_pattern_file ( &disc, "E", 0x01, 0, 0 ) == MZDSK_RES_OK, "empty" );
    TEST_ASSERT ( write_pattern_file ( &disc, "F", 0x01, 300, 2 ) == MZDSK_RES_OK, "F" );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 + 2 );
    st_FSMZ_DIR_ITEM e;
    TEST_ASSERT ( find_position ( &disc, "E", &e ) != 0, "find E" );
    TEST_ASSERT_EQ_INT ( e.fsize, 0 );
    TEST_ASSERT ( fsmz_tool_defrag ( &disc, FSMZ_MAX_DIR_ITEMS, NULL, NULL ) == MZDSK_RES_OK, "defrag" );
    TEST_ASSERT_EQ_INT ( count_fsmz_files ( &disc ), 2 );
    TEST_ASSERT_EQ_INT ( dinfo_used ( &disc ), used0 + 2 );
    TEST_ASSERT ( pattern_file_matches ( &disc, "E", 0, 0, FSMZ_FILE_LAYOUT_CONTIGUOUS ), "E" );
    TEST_ASSERT ( pattern_file_matches ( &disc, "F", 300, 2, FSMZ_FILE_LAYOUT_CONTIGUOUS ), "F" );
    close_disc ( &disc );
    return 0;
}


/**
 * @brief Nastaví čítač used v DINFO testovacího disku, bitmapu nechá.
 *
 * @param disc Otevřený testovací disk.
 * @param used Nová hodnota čítače.
 * @return 0 = zapsáno, 1 = chyba čtení nebo zápisu DINFO.
 */
static int dinfo_set_used ( st_MZDSK_DISC *disc, uint16_t used )
{
    st_FSMZ_DINFO_BLOCK dinfo;
    if ( fsmz_read_dinfo ( disc, &dinfo ) != MZDSK_RES_OK ) return 1;
    dinfo.used = used;
    return ( fsmz_write_dinfo ( disc, &dinfo ) == MZDSK_RES_OK ) ? 0 : 1;
}


/**
 * @brief Volné místo souvislého zápisu a bootstrapu rozhoduje bitmapa, ne čítač used.
 *
 * Čítač used je podle KB jen údaj pro výpis volného místa (BASIC podle
 * něj nealokuje). Dřív fsmz_check_free_blocks() s nadsazeným used
 * odmítla zápis s DISK_FULL, i když bitmapa měla místo; s podhodnoceným
 * used a plnou bitmapou vracela NO_SPACE místo DISK_FULL.
 */
static int test_fsmz_free_space_ignores_used ( void )
{
    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT_OK ( fsmz_read_dinfo ( &disc, &dinfo ) );
    const uint16_t blocks = dinfo.blocks;

    /* used = blocks: podle used plný disk, bitmapa prázdná */
    TEST_ASSERT ( dinfo_set_used ( &disc, blocks ) == 0, "set used" );
    uint16_t start = 0;
    TEST_ASSERT_EQ_INT ( fsmz_check_free_blocks ( &disc, 10, &start ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( start, dinfo.farea );
    TEST_ASSERT ( write_pattern_file ( &disc, "A", 0x01, 1000, 1 ) == MZDSK_RES_OK, "put with inflated used" );
    TEST_ASSERT ( pattern_file_matches ( &disc, "A", 1000, 1, FSMZ_FILE_LAYOUT_CONTIGUOUS ), "A" );

    /* plná bitmapa, used nízko: DISK_FULL podle bitmapy */
    TEST_ASSERT_OK ( fsmz_read_dinfo ( &disc, &dinfo ) );
    memset ( dinfo.map, 0xFF, sizeof ( dinfo.map ) );
    dinfo.used = dinfo.farea;
    TEST_ASSERT_OK ( fsmz_write_dinfo ( &disc, &dinfo ) );
    TEST_ASSERT_EQ_INT ( fsmz_check_free_blocks ( &disc, 1, &start ), MZDSK_RES_DISK_FULL );
    TEST_ASSERT_EQ_INT ( write_pattern_file ( &disc, "B", 0x01, 300, 2 ), MZDSK_RES_DISK_FULL );

    /* jeden volný blok (poslední v rozsahu): 1 blok projde, 2 bloky DISK_FULL */
    const uint16_t last_rel = (uint16_t) ( blocks - dinfo.farea - 1 );
    dinfo.map [ last_rel / 8 ] &= (uint8_t) ~( 1u << ( last_rel % 8 ) );
    TEST_ASSERT_OK ( fsmz_write_dinfo ( &disc, &dinfo ) );
    TEST_ASSERT_EQ_INT ( fsmz_check_free_blocks ( &disc, 1, &start ), MZDSK_RES_OK );
    TEST_ASSERT_EQ_INT ( start, blocks - 1 );
    TEST_ASSERT_EQ_INT ( fsmz_check_free_blocks ( &disc, 2, &start ), MZDSK_RES_DISK_FULL );

    /* blocks <= farea (poškozené DINFO): prázdný rozsah, DISK_FULL i s prázdnou bitmapou */
    memset ( dinfo.map, 0x00, sizeof ( dinfo.map ) );
    dinfo.blocks = dinfo.farea;
    TEST_ASSERT_OK ( fsmz_write_dinfo ( &disc, &dinfo ) );
    TEST_ASSERT_EQ_INT ( fsmz_check_free_blocks ( &disc, 1, &start ), MZDSK_RES_DISK_FULL );
    close_disc ( &disc );
    return 0;
}


/**
 * @brief Blok s číslem blocks: výpis volného místa a bloková mapa jako disketový BASIC.
 *
 * K&P V1.5A i Sharp MZ-2Z046 zapisují jen do bloků farea až blocks - 1
 * (měřeno v emulátoru 2026-12-12); DIR hlásí blocks - used. Volný blok
 * blocks je v mapě FSMZ_BLOCK_OVER_FAREA, obsazený zůstává FSMZ_BLOCK_USED.
 */
static int test_fsmz_last_block_not_usable ( void )
{
    st_FSMZ_DINFO_BLOCK d;
    memset ( &d, 0, sizeof ( d ) );
    d.farea = 48;
    d.blocks = 2047;
    d.used = 48;
    TEST_ASSERT_EQ_INT ( fsmz_dinfo_free_blocks ( &d ), 1999 );
    d.used = 2047;
    TEST_ASSERT_EQ_INT ( fsmz_dinfo_free_blocks ( &d ), 0 );
    d.used = 2048;
    TEST_ASSERT_EQ_INT ( fsmz_dinfo_free_blocks ( &d ), 0 );

    st_MZDSK_DISC disc;
    TEST_ASSERT_OK ( create_formatted_fsmz ( &disc, 80 ) );
    st_FSMZ_DINFO_BLOCK dinfo;
    TEST_ASSERT_OK ( fsmz_read_dinfo ( &disc, &dinfo ) );
    const int last = dinfo.blocks;
    en_FSMZ_BLOCK_TYPE *map = (en_FSMZ_BLOCK_TYPE *) calloc ( FSMZ_BLOCK_NUMBERS, sizeof ( en_FSMZ_BLOCK_TYPE ) );
    TEST_ASSERT_NOT_NULL ( map );
    st_FSMZ_MAP_STATS st0, st1;
    TEST_ASSERT_OK ( fsmz_tool_get_block_map ( &disc, map, FSMZ_BLOCK_NUMBERS, &st0 ) );
    TEST_ASSERT_EQ_INT ( map [ last - 1 ], FSMZ_BLOCK_FREE );
    TEST_ASSERT_EQ_INT ( map [ last ], FSMZ_BLOCK_OVER_FAREA );

    /* obsazený blok blocks se neskryje */
    const uint16_t rel = (uint16_t) ( last - dinfo.farea );
    dinfo.map [ rel / 8 ] |= (uint8_t) ( 1u << ( rel % 8 ) );
    TEST_ASSERT_OK ( fsmz_write_dinfo ( &disc, &dinfo ) );
    TEST_ASSERT_OK ( fsmz_tool_get_block_map ( &disc, map, FSMZ_BLOCK_NUMBERS, &st1 ) );
    TEST_ASSERT_EQ_INT ( map [ last ], FSMZ_BLOCK_USED );
    TEST_ASSERT_EQ_INT ( st1.over_farea, st0.over_farea - 1 );
    TEST_ASSERT_EQ_INT ( st1.farea_used, st0.farea_used + 1 );

    free ( map );
    close_disc ( &disc );
    return 0;
}

int main ( void )
{
    memory_driver_init ();

    TEST_INIT ();

    /* základní operace */
    RUN_TEST ( test_fsmz_format_empty );
    RUN_TEST ( test_fsmz_put_file );
    RUN_TEST ( test_fsmz_roundtrip );
    RUN_TEST ( test_fsmz_defrag );
    RUN_TEST ( test_fsmz_defrag_rejects_file_handler );
    RUN_TEST ( test_fsmz_repair );
    RUN_TEST ( test_fsmz_repair_dinfo_geometry );
    RUN_TEST ( test_fsmz_repair_dinfo_zero_blocks );
    RUN_TEST ( test_fsmz_repair_dinfo_oversize_blocks );
    RUN_TEST ( test_fsmz_detect );

    /* datové soubory BASICu 03h a 04h */
    RUN_TEST ( test_fsmz_file_blocks_layouts );
    RUN_TEST ( test_fsmz_file_blocks_chain_loop );
    RUN_TEST ( test_fsmz_file_blocks_empty_indexed );
    RUN_TEST ( test_fsmz_file_blocks_index_overlap );
    RUN_TEST ( test_fsmz_dir_blocks_stale_copy );
    RUN_TEST ( test_fsmz_unlink_stale_copy );
    RUN_TEST ( test_fsmz_unlink_original_with_stale_copy );
    RUN_TEST ( test_fsmz_repair_stale_copy );
    RUN_TEST ( test_fsmz_stale_copy_order_independent );
    RUN_TEST ( test_fsmz_polluted_bitmap_no_demotion );
    RUN_TEST ( test_fsmz_repair_chain_no_contig );
    RUN_TEST ( test_fsmz_repair_stale_copy_deleted_original );
    RUN_TEST ( test_fsmz_unreadable_other_chain );
    RUN_TEST ( test_fsmz_unlink_second_dir_block );
    RUN_TEST ( test_fsmz_unlink_bad_farea );
    RUN_TEST ( test_fsmz_unlink_chain_03h );
    RUN_TEST ( test_fsmz_unlink_indexed_04h );
    RUN_TEST ( test_fsmz_unlink_03h_contiguous_fallback );
    RUN_TEST ( test_fsmz_repair_chain_and_index );
    RUN_TEST ( test_fsmz_write_chain_03h );
    RUN_TEST ( test_fsmz_write_chain_03h_edges );
    RUN_TEST ( test_fsmz_write_indexed_04h );
    RUN_TEST ( test_fsmz_write_indexed_04h_edges );
    RUN_TEST ( test_fsmz_write_layout_no_space );
    RUN_TEST ( test_fsmz_defrag_chain_and_index );
    RUN_TEST ( test_fsmz_read_and_defrag_unreadable );
    RUN_TEST ( test_fsmz_write_empty_contiguous );
    RUN_TEST ( test_fsmz_free_space_ignores_used );
    RUN_TEST ( test_fsmz_last_block_not_usable );

    /* edge cases */
    RUN_TEST ( test_fsmz_one_byte_file );
    RUN_TEST ( test_fsmz_block_boundaries );
    RUN_TEST ( test_fsmz_disk_full );
    RUN_TEST ( test_fsmz_readonly_fails );
    RUN_TEST ( test_fsmz_format_preserves_bootstrap );

    TEST_SUMMARY ();
}
