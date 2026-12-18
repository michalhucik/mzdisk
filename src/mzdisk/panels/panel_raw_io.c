/**
 * @file panel_raw_io.c
 * @brief Logika Raw I/O okna - export/import sektorů/bloků do/ze souboru.
 *
 * Implementuje Get (export z disku do souboru) a Put (import ze souboru
 * na disk) operace přes rozsah sektorů definovaný v Track/Sector
 * nebo Block režimu. Používá exportované funkce z panel_hexdump
 * (panel_hexdump_advance_sectors, panel_hexdump_get_track_params)
 * pro navigaci po sektorech.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "panels/panel_raw_io.h"
#include "libs/dsk/dsk.h"
#include "dialogs.h"
#include "i18n.h"


void panel_raw_io_init ( st_PANEL_RAW_IO_DATA *data )
{
    if ( !data ) return;
    memset ( data, 0, sizeof ( *data ) );
    data->sector_count = 1;
    data->block_count = 1;
    data->start_sector = 1;
    data->block_config.origin_sector = 1;
    data->block_config.sectors_per_block = 1;
    /* Put: implicitní režim je "celý soubor" - typický use case je
       nahrát kompletní dump bez nutnosti počítat sektory. Pro dílčí
       zápis uživatel checkbox zruší. */
    data->put_whole_file = true;
}


void panel_raw_io_open_from_hexdump ( st_PANEL_RAW_IO_DATA *data,
                                       const st_PANEL_HEXDUMP_DATA *hd,
                                       en_RAW_IO_ACTION action )
{
    if ( !data || !hd ) return;

    data->action = action;
    data->addr_mode = hd->addr_mode;
    data->invert = hd->invert;
    data->max_track = hd->max_track;

    /* převzít blokovou konfiguraci */
    data->block_config = hd->block_config;
    data->sector_order = hd->block_config.sector_order;

    if ( hd->addr_mode == HEXDUMP_ADDR_BLOCK ) {
        data->start_block = hd->block;
        data->block_count = 1;
    } else {
        data->start_track = hd->track;
        data->start_sector = hd->sector;
        data->sector_count = 1;
    }

    data->byte_offset = 0;
    data->byte_count = 0;
    data->file_offset = 0;

    /* vyčistit UI stav */
    data->show_error = false;
    data->error_msg[0] = '\0';
    data->show_success = false;
    data->success_msg[0] = '\0';
    data->show_put_confirm = false;
    data->show_get_confirm = false;
    data->overwrite_ok[0] = '\0';

    /* okno se postaví nad okno session a drží horní hranu, dokud se velikost neustálí */
    data->recenter_frames = PANEL_RAW_IO_RECENTER_FRAMES;
    data->is_open = true;
}


/**
 * @brief Sektor přenosu podle knihovny CP/M (block_config.cpm_map).
 *
 * @param data  Datový model (block_config s cpm_map a cpm_dpb, max_track, start_block).
 * @param index Pořadí sektoru od začátku start_block (0 = začátek přenosu).
 * @param[out] out_track  Absolutní stopa sektoru.
 * @param[out] out_sector ID sektoru.
 * @return false, je-li sektor za DSM nebo stopa za max_track (panel_hexdump_cpm_sector_at()).
 */
static bool cpm_transfer_sector ( const st_PANEL_RAW_IO_DATA *data, int32_t index,
                                  uint16_t *out_track, uint16_t *out_sector )
{
    return panel_hexdump_cpm_sector_at ( &data->block_config, data->start_block, index,
                                         data->max_track, out_track, out_sector );
}


/**
 * @brief Resolvuje startovní track/sector z parametrů operace.
 *
 * V T/S režimu vrátí přímo start_track/start_sector.
 * V Block režimu přepočítá start_block na track/sector: s block_config.cpm_map
 * knihovnou CP/M (cpm_transfer_sector()), jinak pomocí blokové konfigurace
 * a panel_hexdump_advance_sectors().
 *
 * @param data Datový model s parametry.
 * @param disc Otevřený disk.
 * @param[out] out_track Výstupní stopa.
 * @param[out] out_sector Výstupní sektor ID (1-based).
 * @param[out] out_total_sectors Celkový počet sektorů k přenesení.
 * @return true při úspěchu, false pokud pozice je mimo rozsah.
 */
static bool resolve_start_position ( const st_PANEL_RAW_IO_DATA *data,
                                      st_MZDSK_DISC *disc,
                                      uint16_t *out_track,
                                      uint16_t *out_sector,
                                      int32_t *out_total_sectors )
{
    if ( data->addr_mode == HEXDUMP_ADDR_BLOCK ) {
        /* blokový režim: přepočítat start_block na T/S */
        const st_HEXDUMP_BLOCK_CONFIG *cfg = &data->block_config;

        if ( cfg->cpm_map ) {
            if ( !cpm_transfer_sector ( data, 0, out_track, out_sector ) ) return false;
            *out_total_sectors = data->block_count * (int32_t) cfg->sectors_per_block;
            return true;
        }

        int32_t sector_offset = ( data->start_block - cfg->first_block )
                                 * (int32_t) cfg->sectors_per_block;
        if ( sector_offset < 0 ) return false;

        uint16_t t = cfg->origin_track;
        uint16_t s = cfg->origin_sector;

        if ( sector_offset > 0 ) {
            if ( !panel_hexdump_advance_sectors ( disc, data->sector_order,
                                                   &t, &s, (int) sector_offset,
                                                   data->max_track ) ) {
                return false;
            }
        }

        *out_track = t;
        *out_sector = s;
        *out_total_sectors = data->block_count * (int32_t) cfg->sectors_per_block;
    } else {
        /* T/S režim: přímo */
        *out_track = data->start_track;
        *out_sector = data->start_sector;
        *out_total_sectors = data->sector_count;
    }

    return true;
}


/**
 * @brief Posune pozici na sektor s pořadím next v přenosu.
 *
 * S block_config.cpm_map v Block režimu dává polohu každého sektoru knihovna
 * CP/M (cpm_transfer_sector(), i uvnitř bloku, který u P-CP/M80 10x512 přechází
 * ze strany 1 na stranu 0); jinak jde o další sektor podle sector_order
 * (panel_hexdump_advance_sectors()).
 *
 * @param data  Datový model.
 * @param disc  Otevřený disk.
 * @param next  Pořadí sektoru, na který se posouvá (od 0 = start).
 * @param[in,out] track  Aktuální stopa, po návratu nová.
 * @param[in,out] sector Aktuální ID sektoru, po návratu nové.
 * @return false na konci disku nebo za DSM.
 */
static bool advance_position ( const st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc, int32_t next,
                               uint16_t *track, uint16_t *sector )
{
    const st_HEXDUMP_BLOCK_CONFIG *cfg = &data->block_config;
    if ( data->addr_mode == HEXDUMP_ADDR_BLOCK && cfg->cpm_map ) {
        return cpm_transfer_sector ( data, next, track, sector );
    }
    return panel_hexdump_advance_sectors ( disc, data->sector_order, track, sector, 1, data->max_track );
}


void panel_raw_io_block_config_edited ( st_PANEL_RAW_IO_DATA *data )
{
    if ( !data || !data->block_config.cpm_map ) return;
    if ( !panel_hexdump_cpm_map_matches ( &data->block_config ) ) data->block_config.cpm_map = false;
}


bool panel_raw_io_get_needs_confirm ( const st_PANEL_RAW_IO_DATA *data )
{
    if ( !data || data->file_offset > 0 || !data->filepath[0] ) return false;
    if ( strcmp ( data->overwrite_ok, data->filepath ) == 0 ) return false;
    FILE *f = fopen ( data->filepath, "rb" );
    if ( !f ) return false;
    fclose ( f );
    return true;
}


en_MZDSK_RES panel_raw_io_execute_get_checked ( st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc, en_MZDISK_TARGET target )
{
    if ( target == MZDISK_TARGET_OK ) return panel_raw_io_execute_get ( data, disc );
    data->show_success = false;
    data->show_error = true;
    snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s", _ ( mzdisk_dlg_target_reason ( target ) ) );
    return MZDSK_RES_INVALID_PARAM;
}


en_MZDSK_RES panel_raw_io_execute_get ( st_PANEL_RAW_IO_DATA *data,
                                         st_MZDSK_DISC *disc )
{
    if ( !data || !disc ) return MZDSK_RES_DSK_ERROR;

    data->show_error = false;
    data->show_success = false;

    /* resolvovat startovní pozici */
    uint16_t cur_track, cur_sector;
    int32_t total_sectors;

    if ( !resolve_start_position ( data, disc, &cur_track, &cur_sector, &total_sectors ) ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   "%s", _ ( "Start position out of range" ) );
        data->show_error = true;
        return MZDSK_RES_DSK_ERROR;
    }

    if ( total_sectors <= 0 ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   "%s", _ ( "Sector count must be positive" ) );
        data->show_error = true;
        return MZDSK_RES_DSK_ERROR;
    }

    if ( data->filepath[0] == '\0' ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   "%s", _ ( "No file path specified" ) );
        data->show_error = true;
        return MZDSK_RES_DSK_ERROR;
    }

    /* Nejdřív se přečtou všechny sektory do paměti, soubor se otevře až potom: chyba čtení tak existující
     * soubor nezmění (bug 2026-12-17-022). */
    uint8_t *out = NULL;
    size_t out_size = 0, out_capacity = 0;

    /* smyčka přes sektory */
    int32_t bytes_written = 0;
    int32_t byte_limit = data->byte_count; /* 0 = neomezeno */
    uint8_t sector_buf[PANEL_HEXDUMP_MAX_SECTOR_SIZE];
    int32_t skip = data->byte_offset; /* kolik bajtů od začátku se ještě přeskočí */

    for ( int32_t i = 0; i < total_sectors; i++ ) {
        /* počet sektorů aktuální stopy a velikost aktuálního sektoru */
        uint16_t trk_sectors, trk_ssize;
        panel_hexdump_get_track_params ( disc, cur_track, &trk_sectors, &trk_ssize );
        trk_ssize = panel_hexdump_get_sector_size ( disc, cur_track, cur_sector, trk_ssize );

        if ( trk_sectors == 0 ) {
            snprintf ( data->error_msg, sizeof ( data->error_msg ),
                       _ ( "Track %d has no sectors" ), cur_track );
            data->show_error = true;
            free ( out );
            return MZDSK_RES_DSK_ERROR;
        }

        /* Audit L-27: runtime kontrola cur_track/cur_sector > 255 před
           oříznutím do uint8_t pro dsk_read_sector(). */
        if ( cur_track > 255 || cur_sector > 255 ) {
            snprintf ( data->error_msg, sizeof ( data->error_msg ),
                       _ ( "Track/sector %d/%d exceeds uint8_t range" ),
                       cur_track, cur_sector );
            data->show_error = true;
            free ( out );
            return MZDSK_RES_DSK_ERROR;
        }

        /* přečíst sektor */
        int res = dsk_read_sector ( disc->handler, (uint8_t) cur_track,
                                     (uint8_t) cur_sector, sector_buf );
        if ( res != EXIT_SUCCESS ) {
            snprintf ( data->error_msg, sizeof ( data->error_msg ),
                       _ ( "Read error at track %d, sector %d" ), cur_track, cur_sector );
            data->show_error = true;
            free ( out );
            return MZDSK_RES_DSK_ERROR;
        }

        /* aplikovat inverzi */
        if ( data->invert ) {
            for ( uint16_t b = 0; b < trk_ssize; b++ ) {
                sector_buf[b] = (uint8_t) ~sector_buf[b];
            }
        }

        /* určit rozsah bajtů k zapsání z tohoto sektoru */
        uint16_t start_byte = 0;
        uint16_t end_byte = trk_ssize;

        /* byte_offset počítá bajty od začátku prvního sektoru a pokračuje i přes další sektory */
        if ( skip > 0 ) {
            start_byte = ( skip < (int32_t) trk_ssize ) ? (uint16_t) skip : trk_ssize;
            skip -= start_byte;
        }

        /* byte_count: omezit celkový počet */
        if ( byte_limit > 0 ) {
            int32_t remaining = byte_limit - bytes_written;
            if ( remaining <= 0 ) break;
            if ( (int32_t) ( end_byte - start_byte ) > remaining ) {
                end_byte = start_byte + (uint16_t) remaining;
            }
        }

        if ( end_byte > start_byte ) {
            const size_t n = end_byte - start_byte;
            if ( out_size + n > out_capacity ) {
                const size_t capacity = ( out_capacity + n ) * 2;
                uint8_t *grown = (uint8_t *) realloc ( out, capacity );
                if ( !grown ) {
                    snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s", _ ( "Out of memory" ) );
                    data->show_error = true;
                    free ( out );
                    return MZDSK_RES_DSK_ERROR;
                }
                out = grown;
                out_capacity = capacity;
            }
            memcpy ( out + out_size, sector_buf + start_byte, n );
            out_size += n;
            bytes_written += (int32_t) n;
        }

        /* posun na další sektor */
        if ( i + 1 < total_sectors ) {
            if ( !advance_position ( data, disc, i + 1, &cur_track, &cur_sector ) ) {
                snprintf ( data->error_msg, sizeof ( data->error_msg ),
                           _ ( "Reached end of disk at track %d, sector %d" ),
                           cur_track, cur_sector );
                data->show_error = true;
                free ( out );
                return MZDSK_RES_DSK_ERROR;
            }
        }
    }

    /* byte offset za koncem zvolených sektorů: nic k zápisu, existující soubor se nesmí vyprázdnit */
    if ( out_size == 0 ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   "%s", _ ( "Nothing to export: the byte offset is beyond the end of the selected sectors" ) );
        data->show_error = true;
        free ( out );
        return MZDSK_RES_DSK_ERROR;
    }

    /* otevřít výstupní soubor; s offsetem 0 se nahrazuje celý, jinak by po kratším Getu zůstal konec
     * původního obsahu (bug 2026-12-17-022) */
    FILE *f = ( data->file_offset > 0 ) ? fopen ( data->filepath, "r+b" ) : NULL;
    if ( !f ) {
        f = fopen ( data->filepath, "wb" );
    }
    if ( !f ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   _ ( "Cannot open file for writing: %.400s" ), data->filepath );
        data->show_error = true;
        free ( out );
        return MZDSK_RES_DSK_ERROR;
    }

    /* file_offset: seeknout, doplnit nuly pokud soubor kratší */
    if ( data->file_offset > 0 ) {
        fseek ( f, 0, SEEK_END );
        long file_size = ftell ( f );

        if ( (long) data->file_offset > file_size ) {
            /* doplnit nuly */
            long gap = (long) data->file_offset - file_size;
            uint8_t zero = 0;
            fseek ( f, 0, SEEK_END );
            for ( long i = 0; i < gap; i++ ) {
                if ( fwrite ( &zero, 1, 1, f ) != 1 ) break; /* chybu ohlásí ferror() po zápisu dat */
            }
        }

        fseek ( f, (long) data->file_offset, SEEK_SET );
    } else {
        fseek ( f, 0, SEEK_SET );
    }

    const size_t written = fwrite ( out, 1, out_size, f );
    free ( out );
    const bool failed = ferror ( f ) != 0 || written != out_size;
    if ( fclose ( f ) != 0 || failed ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   "%s", _ ( "Write error to file" ) );
        data->show_error = true;
        return MZDSK_RES_DSK_ERROR;
    }

    snprintf ( data->success_msg, sizeof ( data->success_msg ),
               ngettext ( "Exported %d byte to file", "Exported %d bytes to file", (unsigned long) bytes_written ),
               (int) bytes_written );
    data->show_success = true;

    return MZDSK_RES_OK;
}


/**
 * @brief Vlastní zápis Put po sektorech; po chybě může být část sektorů už zapsaná.
 * @param data Parametry operace a výsledné hlášení (ne NULL).
 * @param disc Otevřený disk (ne NULL).
 * @return MZDSK_RES_OK, nebo MZDSK_RES_DSK_ERROR s textem v `data->error_msg`.
 */
static en_MZDSK_RES put_sectors ( st_PANEL_RAW_IO_DATA *data, st_MZDSK_DISC *disc )
{
    data->show_error = false;
    data->show_success = false;

    /* resolvovat startovní pozici */
    uint16_t cur_track, cur_sector;
    int32_t total_sectors;

    if ( !resolve_start_position ( data, disc, &cur_track, &cur_sector, &total_sectors ) ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   "%s", _ ( "Start position out of range" ) );
        data->show_error = true;
        return MZDSK_RES_DSK_ERROR;
    }

    if ( total_sectors <= 0 ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   "%s", _ ( "Sector count must be positive" ) );
        data->show_error = true;
        return MZDSK_RES_DSK_ERROR;
    }

    if ( data->filepath[0] == '\0' ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   "%s", _ ( "No file path specified" ) );
        data->show_error = true;
        return MZDSK_RES_DSK_ERROR;
    }

    /* otevřít vstupní soubor */
    FILE *f = fopen ( data->filepath, "rb" );
    if ( !f ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   _ ( "Cannot open file for reading: %.400s" ), data->filepath );
        data->show_error = true;
        return MZDSK_RES_DSK_ERROR;
    }

    /* zjistit velikost souboru (pro put_whole_file režim a pro kontrolu
       offsetu), pak seeknout na file_offset */
    fseek ( f, 0, SEEK_END );
    long file_size = ftell ( f );
    if ( data->file_offset > 0 ) {
        if ( (long) data->file_offset > file_size ) {
            /* offset za koncem souboru - vše bude nulové */
            fseek ( f, 0, SEEK_END );
        } else {
            fseek ( f, (long) data->file_offset, SEEK_SET );
        }
    } else {
        fseek ( f, 0, SEEK_SET );
    }

    /* smyčka přes sektory */
    int32_t bytes_written = 0;
    int32_t byte_limit = data->byte_count; /* 0 = neomezeno */
    uint8_t sector_buf[PANEL_HEXDUMP_MAX_SECTOR_SIZE];

    /* "Whole file" režim: override byte_limit na přesnou velikost zbytku
       souboru od file_offset, total_sectors na velký horní odhad (smyčka
       se sama ukončí přes break při dosažení byte_limit). */
    if ( data->put_whole_file ) {
        long remaining_in_file = file_size - (long) data->file_offset;
        if ( remaining_in_file < 0 ) remaining_in_file = 0;
        byte_limit = (int32_t) remaining_in_file;
        /* total_sectors už nemá omezovat - dáme dost velký upper bound;
           při vyčerpání disku smyčka spadne na "Reached end of disk". */
        total_sectors = 1 << 24;

        /* Prázdný soubor (nebo file_offset za koncem) - neběží smyčka,
           jinak by byte_limit=0 zapisovalo plné sektory (podmínka "0 =
           neomezeno" se by na to chytla). */
        if ( byte_limit == 0 ) {
            fclose ( f );
            snprintf ( data->success_msg, sizeof ( data->success_msg ),
                       "%s", _ ( "Imported 0 bytes from file (empty)" ) );
            data->show_success = true;
            return MZDSK_RES_OK;
        }
    }
    int32_t skip = data->byte_offset; /* kolik bajtů od začátku se ještě přeskočí */

    for ( int32_t i = 0; i < total_sectors; i++ ) {
        /* počet sektorů aktuální stopy a velikost aktuálního sektoru */
        uint16_t trk_sectors, trk_ssize;
        panel_hexdump_get_track_params ( disc, cur_track, &trk_sectors, &trk_ssize );
        trk_ssize = panel_hexdump_get_sector_size ( disc, cur_track, cur_sector, trk_ssize );

        if ( trk_sectors == 0 ) {
            snprintf ( data->error_msg, sizeof ( data->error_msg ),
                       _ ( "Track %d has no sectors" ), cur_track );
            data->show_error = true;
            fclose ( f );
            return MZDSK_RES_DSK_ERROR;
        }

        /* přečíst existující sektor (pro partial write) */
        int res = dsk_read_sector ( disc->handler, (uint8_t) cur_track,
                                     (uint8_t) cur_sector, sector_buf );
        if ( res != EXIT_SUCCESS ) {
            /* sektor ještě neexistuje - vynulovat */
            memset ( sector_buf, 0, trk_ssize );
        }

        /* určit rozsah bajtů k zápisu do tohoto sektoru */
        uint16_t start_byte = 0;
        uint16_t end_byte = trk_ssize;

        /* byte_offset počítá bajty od začátku prvního sektoru a pokračuje i přes další sektory */
        if ( skip > 0 ) {
            start_byte = ( skip < (int32_t) trk_ssize ) ? (uint16_t) skip : trk_ssize;
            skip -= start_byte;
        }

        /* byte_count: omezit celkový počet */
        if ( byte_limit > 0 ) {
            int32_t remaining = byte_limit - bytes_written;
            if ( remaining <= 0 ) break;
            if ( (int32_t) ( end_byte - start_byte ) > remaining ) {
                end_byte = start_byte + (uint16_t) remaining;
            }
        }

        /* přečíst data ze souboru do sektoru */
        if ( end_byte > start_byte ) {
            size_t to_read = end_byte - start_byte;
            size_t read_count = fread ( sector_buf + start_byte, 1, to_read, f );

            /* pokud soubor kratší, zbytek je nulový */
            if ( read_count < to_read ) {
                memset ( sector_buf + start_byte + read_count, 0,
                         to_read - read_count );
            }

            /* převádějí se jen data ze souboru; zbytek sektoru je ve tvaru, v jakém leží na disku (bug 2026-12-17-023) */
            if ( data->invert ) {
                for ( uint16_t b = start_byte; b < end_byte; b++ ) sector_buf[b] = (uint8_t) ~sector_buf[b];
            }

            bytes_written += (int32_t) to_read;
        }

        /* zapsat sektor na disk (celý přeskočený sektor se nemění) */
        if ( end_byte > start_byte
             && dsk_write_sector ( disc->handler, (uint8_t) cur_track, (uint8_t) cur_sector, sector_buf ) != EXIT_SUCCESS ) {
            snprintf ( data->error_msg, sizeof ( data->error_msg ),
                       _ ( "Write error at track %d, sector %d" ), cur_track, cur_sector );
            data->show_error = true;
            fclose ( f );
            return MZDSK_RES_DSK_ERROR;
        }

        /* posun na další sektor */
        if ( i + 1 < total_sectors ) {
            if ( !advance_position ( data, disc, i + 1, &cur_track, &cur_sector ) ) {
                snprintf ( data->error_msg, sizeof ( data->error_msg ),
                           _ ( "Reached end of disk at track %d, sector %d" ),
                           cur_track, cur_sector );
                data->show_error = true;
                fclose ( f );
                return MZDSK_RES_DSK_ERROR;
            }
        }
    }

    fclose ( f );

    /* byte offset za koncem zvolených sektorů: na disk se nic nezapsalo */
    if ( bytes_written == 0 ) {
        snprintf ( data->error_msg, sizeof ( data->error_msg ),
                   "%s", _ ( "Nothing to import: the byte offset is beyond the end of the selected sectors" ) );
        data->show_error = true;
        return MZDSK_RES_DSK_ERROR;
    }

    snprintf ( data->success_msg, sizeof ( data->success_msg ),
               ngettext ( "Imported %d byte from file", "Imported %d bytes from file", (unsigned long) bytes_written ),
               (int) bytes_written );
    data->show_success = true;

    return MZDSK_RES_OK;
}


en_MZDSK_RES panel_raw_io_execute_put ( st_PANEL_RAW_IO_DATA *data,
                                         st_MZDSK_DISC *disc )
{
    if ( !data || !disc ) return MZDSK_RES_DSK_ERROR;

    /* záloha obrazu: chyba uprostřed (konec disku, zápis) nesmí nechat disk zčásti přepsaný */
    st_HANDLER *h = disc->handler;
    const bool in_memory = h && h->type == HANDLER_TYPE_MEMORY && h->spec.memspec.ptr && h->spec.memspec.size > 0;
    const uint32_t size = in_memory ? (uint32_t) h->spec.memspec.size : 0;
    uint8_t *backup = NULL;
    if ( in_memory ) {
        backup = (uint8_t *) malloc ( size );
        if ( !backup ) {
            snprintf ( data->error_msg, sizeof ( data->error_msg ), "%s", _ ( "Out of memory" ) );
            data->show_error = true;
            return MZDSK_RES_DSK_ERROR;
        }
        memcpy ( backup, h->spec.memspec.ptr, size );
    }

    const en_MZDSK_RES res = put_sectors ( data, disc );
    if ( res != MZDSK_RES_OK && backup
         && ( h->spec.memspec.size == size || generic_driver_truncate ( h, size ) == EXIT_SUCCESS ) ) {
        memcpy ( h->spec.memspec.ptr, backup, size );
    }
    free ( backup );
    return res;
}
