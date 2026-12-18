/**
 * @file panel_bulk_get.c
 * @brief Hromadný Get společný panelům adresáře: kolize, dotaz, pokračování a souhrn chyb.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdio.h>
#include <string.h>

#include "panels/panel_bulk_get.h"
#include "config.h"
#include "dialogs.h"
#include "fs_utf8.h"
#include "i18n.h"


/**
 * @brief Klíč existujícího souboru: identita v souborovém systému, jinak otisk cesty.
 *
 * Identita platí i pro jména lišící se jen velikostí písmen mimo ASCII
 * (Sharp MZ má např. Ä i ä), která NTFS bere jako tentýž soubor. Náhradní
 * otisk (FNV-1a 64) sjednocuje jen písmena ASCII.
 *
 * @param path Cesta.
 * @param key  Výstup.
 */
static void file_key ( const char *path, uint64_t key[2] )
{
    if ( mzdisk_fs_file_id ( path, key ) ) return;
    uint64_t h = 14695981039346656037ull;
    for ( ; *path; path++ ) {
        unsigned char c = (unsigned char) *path;
        if ( c >= 'A' && c <= 'Z' ) c = (unsigned char) ( c + 32 );
        h = ( h ^ c ) * 1099511628211ull;
    }
    key[0] = UINT64_MAX;
    key[1] = h;
}


/**
 * @brief Zda soubor na cestě vznikl tímto hromadným Get.
 * @param b    Stav.
 * @param path Cesta.
 * @return true = přepsáním by se ztratil soubor z téže dávky.
 */
static bool written_here ( const st_PANEL_BULK_GET *b, const char *path )
{
    uint64_t key[2];
    file_key ( path, key );
    for ( int i = 0; i < b->written_count; i++ ) {
        if ( b->written[i][0] == key[0] && b->written[i][1] == key[1] ) return true;
    }
    return false;
}


/**
 * @brief Zda soubor existuje a jde otevřít pro čtení (stejné pravidlo jako mzdisk_config_resolve_export_dup()).
 * @param path Cesta (UTF-8).
 * @return true = existuje.
 */
static bool target_exists ( const char *path )
{
    FILE *f = mzdisk_fs_fopen ( path, "rb" );
    if ( !f ) return false;
    fclose ( f );
    return true;
}


/**
 * @brief Připojí řádek chyby souboru a započítá neúspěch.
 * @param b      Stav.
 * @param src    Zdroj (jméno souboru).
 * @param idx    Index souboru.
 * @param reason Důvod (msgid).
 */
static void note_failed ( st_PANEL_BULK_GET *b, const st_PANEL_BULK_GET_SRC *src, int idx, const char *reason )
{
    char name[PANEL_BULK_GET_NAME_MAX] = "";
    src->name ( src->ctx, idx, name, (int) sizeof ( name ) );
    b->failed_count++;
    (void) mzdisk_dlg_append_line ( b->errors, sizeof ( b->errors ), &b->err_len, "%s: %s\n", name, _ ( reason ) );
}


/**
 * @brief Zapíše jeden soubor podle rozhodnutého režimu (bez dotazu).
 * @param b    Stav.
 * @param src  Zdroj.
 * @param idx  Index souboru.
 * @param path Cíl; při Rename se změní na jméno s ~N.
 * @param mode MZDSK_EXPORT_DUP_RENAME, _OVERWRITE nebo _SKIP.
 */
static void write_one ( st_PANEL_BULK_GET *b, const st_PANEL_BULK_GET_SRC *src, int idx,
                        char path[PANEL_BULK_GET_PATH_MAX], int mode )
{
    if ( mode == MZDSK_EXPORT_DUP_OVERWRITE && written_here ( b, path ) ) mode = MZDSK_EXPORT_DUP_RENAME;

    const int r = mzdisk_config_resolve_export_dup ( path, PANEL_BULK_GET_PATH_MAX, mode );
    if ( r == 1 ) return; /* Skip */
    if ( r != 0 ) {
        note_failed ( b, src, idx, mzdisk_dlg_res_reason ( MZDSK_RES_INVALID_PARAM ) );
        return;
    }
    const char *reason = panel_bulk_get_one ( src, idx, path );
    if ( reason ) {
        note_failed ( b, src, idx, reason );
        return;
    }
    b->ok_count++;
    if ( b->written_count < PANEL_DIR_MAX_ROWS ) file_key ( path, b->written[b->written_count++] );
}


const char *panel_bulk_get_one ( const st_PANEL_BULK_GET_SRC *src, int idx, const char *path )
{
    const char *refused = panel_get_target_reason ( src->check, src->session_id, path );
    return refused ? refused : src->write ( src->ctx, idx, path );
}


/**
 * @brief Pokračuje od `next_idx` do prvního dotazu nebo do konce výběru.
 * @param b   Stav.
 * @param src Zdroj.
 * @return true = všechny soubory vyřízené; false = čeká se na odpověď.
 */
static bool resume ( st_PANEL_BULK_GET *b, const st_PANEL_BULK_GET_SRC *src )
{
    for ( ; b->next_idx < src->count; b->next_idx++ ) {
        const int i = b->next_idx;
        if ( !src->selected[i] ) continue;

        char name[PANEL_BULK_GET_NAME_MAX] = "";
        src->name ( src->ctx, i, name, (int) sizeof ( name ) );
        mzdisk_fs_safe_name ( name, sizeof ( name ) );
        char path[PANEL_BULK_GET_PATH_MAX];
        if ( mzdisk_fs_path_join ( b->dirpath, name, path, sizeof ( path ) ) != 0 ) {
            note_failed ( b, src, i, mzdisk_dlg_res_reason ( MZDSK_RES_INVALID_PARAM ) );
            continue;
        }

        const int mode = ( b->override_mode >= 0 ) ? b->override_mode : src->dup_mode;
        if ( mode == MZDSK_EXPORT_DUP_ASK && target_exists ( path ) ) {
            b->conflict_idx = i;
            memcpy ( b->conflict_path, path, sizeof ( b->conflict_path ) );
            b->ask_pending = true;
            return false;
        }
        /* cíl neexistuje: režim je jedno, Rename ho nepřepíše ani tehdy, když mezitím vznikl */
        write_one ( b, src, i, path, ( mode == MZDSK_EXPORT_DUP_ASK ) ? MZDSK_EXPORT_DUP_RENAME : mode );
    }
    return true;
}


bool panel_bulk_get_start ( st_PANEL_BULK_GET *b, const st_PANEL_BULK_GET_SRC *src, const char *dirpath )
{
    memset ( b, 0, sizeof ( *b ) );
    b->active = true;
    b->override_mode = -1;
    snprintf ( b->dirpath, sizeof ( b->dirpath ), "%s", dirpath );
    if ( b->dirpath[0] == '\0' ) {
        for ( ; b->next_idx < src->count; b->next_idx++ ) {
            if ( src->selected[b->next_idx] ) note_failed ( b, src, b->next_idx, mzdisk_dlg_res_reason ( MZDSK_RES_INVALID_PARAM ) );
        }
        return true;
    }
    return resume ( b, src );
}


bool panel_bulk_get_answer ( st_PANEL_BULK_GET *b, const st_PANEL_BULK_GET_SRC *src, int mode, bool apply_all )
{
    if ( !b->active || b->next_idx != b->conflict_idx || b->conflict_path[0] == '\0' ) return false;
    b->ask_pending = false;

    if ( mode != MZDSK_EXPORT_DUP_OVERWRITE && mode != MZDSK_EXPORT_DUP_RENAME && mode != MZDSK_EXPORT_DUP_SKIP ) {
        b->conflict_path[0] = '\0';
        b->cancelled = true;
        b->next_idx = src->count;
        return true;
    }
    if ( apply_all ) b->override_mode = mode;

    char path[PANEL_BULK_GET_PATH_MAX];
    memcpy ( path, b->conflict_path, sizeof ( path ) );
    b->conflict_path[0] = '\0';
    if ( b->conflict_idx < src->count ) write_one ( b, src, b->conflict_idx, path, mode );
    b->next_idx = b->conflict_idx + 1;
    return resume ( b, src );
}


int panel_bulk_get_finish ( st_PANEL_BULK_GET *b, const char *label, char *out, int size )
{
    b->active = false;
    b->ask_pending = false;
    if ( b->failed_count > 0 && out && size > 0 ) {
        int len = 0;
        out[0] = '\0';
        if ( label ) (void) mzdisk_dlg_append_line ( out, (size_t) size, &len, "%s: ", label );
        (void) mzdisk_dlg_append_line ( out, (size_t) size, &len, "%d OK, %d failed:\n%s", b->ok_count, b->failed_count,
                                        b->errors );
    }
    return b->failed_count;
}


const char *panel_get_target_reason ( mzdisk_target_check_cb check, uint64_t session_id, const char *path )
{
    return check ? mzdisk_dlg_target_reason ( check ( session_id, path ) ) : NULL;
}
