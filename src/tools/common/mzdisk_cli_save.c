/**
 * @file    mzdisk_cli_save.c
 * @brief   Společné hlášení selhání uložení obrazu (DSK, Quick Disk) a kontrola výstupu pro CLI nástroje mzdisk.
 *
 * Implementace pomocníků deklarovaných v mzdisk_cli_save.h.
 */

#include <stdio.h>
#include <string.h>
#include <errno.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#endif

#include "tools/common/mzdisk_cli_save.h"

/**
 * @brief Vypíše na stderr hlášení o selhání uložení obrazu zadaného druhu.
 *
 * @param kind Druh obrazu ("DSK file", "Quick Disk image").
 * @param reason Stručný důvod (nesmí být NULL).
 * @param detail Podrobnost nebo NULL (pak se vynechá).
 * @param rescue_path Cesta k obnovovací kopii nebo NULL.
 * @param rescue_current true = kopie obsahuje obraz z tohoto uložení,
 *                       false = starší kopie bez posledních změn.
 *
 * @post Na stderr je jeden nebo dva řádky zakončené novým řádkem.
 */
static void print_save_error_kind ( const char *kind, const char *reason, const char *detail,
                                    const char *rescue_path, bool rescue_current ) {
    if ( detail != NULL ) {
        fprintf ( stderr, "Error: Could not save %s: %s (%s)\n", kind, reason, detail );
    } else {
        fprintf ( stderr, "Error: Could not save %s: %s\n", kind, reason );
    }
    if ( rescue_path != NULL ) {
        if ( rescue_current ) {
            fprintf ( stderr, "A complete copy of the modified image was saved to: %s\n", rescue_path );
        } else {
            fprintf ( stderr, "A complete copy from an earlier failed save (without the latest changes) is at: %s\n",
                      rescue_path );
        }
    }
}


/**
 * @brief Vypíše na stderr hlášení o selhání uložení DSK obrazu.
 *
 * @param reason Stručný důvod (nesmí být NULL).
 * @param detail Podrobnost nebo NULL (pak se vynechá).
 * @param rescue_path Cesta k obnovovací kopii nebo NULL.
 * @param rescue_current true = kopie obsahuje obraz z tohoto uložení,
 *                       false = starší kopie bez posledních změn.
 *
 * @post Na stderr je jeden nebo dva řádky zakončené novým řádkem.
 */
void mzdisk_cli_print_save_error ( const char *reason, const char *detail,
                                   const char *rescue_path, bool rescue_current ) {
    print_save_error_kind ( "DSK file", reason, detail, rescue_path, rescue_current );
}


/**
 * @brief Ohlásí selhání mzdsk_disc_save().
 *
 * Detail a cesta kopie se berou z disku jen pro @c MZDSK_RES_DSK_ERROR
 * (u ostatních kódů se zápis nezkoušel a uložené hodnoty by byly zastaralé).
 *
 * @param disc Disk, jehož uložení selhalo.
 * @param res Návratový kód mzdsk_disc_save() různý od @c MZDSK_RES_OK.
 */
void mzdisk_cli_report_save_error ( const st_MZDSK_DISC *disc, en_MZDSK_RES res ) {
    const char *detail = NULL;
    const char *rescue_path = NULL;
    bool current = false;
    if ( res == MZDSK_RES_DSK_ERROR ) {
        detail = mzdsk_disc_save_error_detail ( disc );
        rescue_path = mzdsk_disc_rescue_path ( disc );
        current = mzdsk_disc_rescue_is_current ( disc );
    }
    mzdisk_cli_print_save_error ( mzdsk_get_error ( res ), detail, rescue_path, current );
}


/**
 * @brief Ohlásí selhání generic_driver_save_memory_safe() bez st_MZDSK_DISC.
 *
 * Kopie je aktuální jen po selhání ve fázi ORIG_OPEN až ORIG_CLOSE; po
 * selhání ve fázi RESCUE_* (nebo NONE) vede struktura jen dřívější kopii.
 *
 * Druh "DSK file" a důvod mzdsk_get_error ( MZDSK_RES_DSK_ERROR ), jinak
 * mzdisk_cli_report_rescue_save_error_kind().
 *
 * @param rescue Struktura předaná generic_driver_save_memory_safe().
 */
void mzdisk_cli_report_rescue_save_error ( const st_GENERIC_DRIVER_RESCUE *rescue ) {
    mzdisk_cli_report_rescue_save_error_kind ( rescue, "DSK file", mzdsk_get_error ( MZDSK_RES_DSK_ERROR ) );
}


/**
 * @brief Ohlásí selhání bezpečného uložení obrazu zadaného druhu (viz mzdisk_cli_save.h).
 *
 * @param rescue Výsledek uložení.
 * @param kind Druh obrazu.
 * @param reason Důvod.
 *
 * @note Detail se skládá do lokálního bufferu (256 B); delší text se ořízne.
 */
void mzdisk_cli_report_rescue_save_error_kind ( const st_GENERIC_DRIVER_RESCUE *rescue, const char *kind,
                                                const char *reason ) {
    char detail[256];
    const char *phase = generic_driver_save_phase_name ( rescue->fail_phase );
    if ( rescue->fail_errno != 0 ) {
        snprintf ( detail, sizeof ( detail ), "%s: %s", phase, strerror ( rescue->fail_errno ) );
    } else {
        snprintf ( detail, sizeof ( detail ), "%s", phase );
    }
    bool current = ( rescue->fail_phase >= GENERIC_DRIVER_SAVE_PHASE_ORIG_OPEN &&
                     rescue->fail_phase < GENERIC_DRIVER_SAVE_PHASE_COUNT );
    print_save_error_kind ( kind, reason, detail, generic_driver_rescue_path ( rescue ), current );
}


#ifdef _WIN32

/**
 * @brief Otevře soubor jen kvůli identitě (bez práva čtení a zápisu, sdílení povolené).
 *
 * @param path Cesta v kódové stránce ANSI, stejně jako ji dostává fopen() nástrojů (nesmí být NULL).
 * @param[out] info Údaje o souboru.
 * @return Otevřený handle (zavře volající CloseHandle()), nebo INVALID_HANDLE_VALUE.
 */
static HANDLE open_identity ( const char *path, BY_HANDLE_FILE_INFORMATION *info ) {
    HANDLE h = CreateFileA ( path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS, NULL );
    if ( h != INVALID_HANDLE_VALUE && !GetFileInformationByHandle ( h, info ) ) {
        CloseHandle ( h );
        h = INVALID_HANDLE_VALUE;
    }
    return h;
}

#endif /* _WIN32 */


/**
 * @brief Zda obě cesty vedou na tentýž existující soubor.
 *
 * @param a První cesta (nesmí být NULL).
 * @param b Druhá cesta (nesmí být NULL).
 * @return true = tentýž soubor; false = jiný, neexistující nebo nezjistitelný.
 */
static bool same_file ( const char *a, const char *b ) {
#ifdef _WIN32
    /* index souboru platí, jen dokud je soubor otevřený: oba handly proto zároveň */
    BY_HANDLE_FILE_INFORMATION ia, ib;
    HANDLE ha = open_identity ( a, &ia );
    if ( ha == INVALID_HANDLE_VALUE ) return false;
    HANDLE hb = open_identity ( b, &ib );
    bool same = false;
    if ( hb != INVALID_HANDLE_VALUE ) {
        same = ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber && ia.nFileIndexHigh == ib.nFileIndexHigh
               && ia.nFileIndexLow == ib.nFileIndexLow;
        CloseHandle ( hb );
    }
    CloseHandle ( ha );
    return same;
#else
    struct stat sa, sb;
    return stat ( a, &sa ) == 0 && stat ( b, &sb ) == 0 && sa.st_dev == sb.st_dev && sa.st_ino == sb.st_ino;
#endif
}


bool mzdisk_cli_check_not_source ( const char *image_path, const char *output_path ) {
    if ( image_path == NULL || output_path == NULL || !same_file ( image_path, output_path ) ) return true;
    fprintf ( stderr, "Error: Output file '%s' is the disk image being read.\n", output_path );
    return false;
}
