/**
 * @file cpm_names.c
 * @brief Sanitizace a skládání jmen souborů CP/M sdílené adresářem CP/M a Block Map.
 *
 * Kontrakty viz cpm_names.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <stdint.h>
#include "cpm_names.h"


void cpm_names_sanitize ( st_MZDSK_CPM_FILE_INFO_EX *file )
{
    if ( !file ) return;
    for ( int j = 0; file->filename[j]; j++ ) {
        uint8_t c = (uint8_t) file->filename[j];
        if ( c < 0x20 || c > 0x7E ) file->filename[j] = ' ';
    }
    for ( int j = 0; file->extension[j]; j++ ) {
        uint8_t c = (uint8_t) file->extension[j];
        if ( c < 0x20 || c > 0x7E ) file->extension[j] = ' ';
    }
}


void cpm_names_key_name ( const st_MZDSK_CPM_FILE_INFO_EX *file, char *buf, size_t size )
{
    if ( !buf || size == 0 ) return;
    if ( !file ) {
        buf[0] = '\0';
    } else if ( file->extension[0] ) {
        snprintf ( buf, size, "%s.%s", file->filename, file->extension );
    } else {
        snprintf ( buf, size, "%s", file->filename );
    }
}
