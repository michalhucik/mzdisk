/**
 * @file dir_memory.c
 * @brief Implementace paměti adresářů souborového dialogu (viz dir_memory.h).
 *
 * Čistě C, bez SDL a ImGui. Porovnání cest na Windows je jen ASCII
 * (bez ohledu na velikost písmen).
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <string.h>
#include "dir_memory.h"


/** @brief Je znak oddělovač cesty ('/' nebo '\\')? */
static bool is_sep ( char c )
{
    return c == '/' || c == '\\';
}


/**
 * @brief Je řetězec délky @p len kořenem disku ve tvaru "X:\" nebo "X:/"?
 *
 * @param s   Řetězec.
 * @param len Jeho délka.
 */
static bool is_drive_root ( const char *s, size_t len )
{
    if ( len != 3 ) return false;
    char c = s[0];
    bool alpha = ( c >= 'A' && c <= 'Z' ) || ( c >= 'a' && c <= 'z' );
    return alpha && s[1] == ':' && is_sep ( s[2] );
}


bool mzdisk_dirs_normalize ( const char *in, char *out, size_t out_size )
{
    if ( out == NULL || out_size == 0 ) return false;
    out[0] = '\0';
    if ( in == NULL ) return false;

    size_t len = strlen ( in );
    if ( len == 0 || len >= out_size ) return false;
    memcpy ( out, in, len + 1 );

    while ( len > 1 && is_sep ( out[len - 1] ) && !is_drive_root ( out, len ) ) {
        out[--len] = '\0';
    }
    if ( len == 1 && out[0] == '.' ) {
        out[0] = '\0';
        return false;
    }
    return true;
}


bool mzdisk_dirs_path_equal ( const char *a, const char *b )
{
    if ( a == NULL || b == NULL ) return false;
#ifdef _WIN32
    for ( ; *a != '\0' && *b != '\0'; a++, b++ ) {
        char ca = *a, cb = *b;
        if ( ca >= 'A' && ca <= 'Z' ) ca = (char) ( ca - 'A' + 'a' );
        if ( cb >= 'A' && cb <= 'Z' ) cb = (char) ( cb - 'A' + 'a' );
        if ( ca != cb ) return false;
    }
    return *a == *b;
#else
    return strcmp ( a, b ) == 0;
#endif
}


bool mzdisk_dirs_recent_push ( st_MZDISK_CONFIG *cfg, const char *dirpath )
{
    if ( cfg == NULL ) return false;
    char norm[MZDISK_CONFIG_PATH_MAX];
    if ( !mzdisk_dirs_normalize ( dirpath, norm, sizeof ( norm ) ) ) return false;

    int existing = -1;
    for ( int i = 0; i < cfg->recent_dir_count; i++ ) {
        if ( mzdisk_dirs_path_equal ( cfg->recent_dirs[i], norm ) ) {
            existing = i;
            break;
        }
    }
    if ( existing == 0 ) return false;

    int last;
    if ( existing > 0 ) {
        last = existing;
    } else if ( cfg->recent_dir_count < MZDISK_CONFIG_RECENT_DIRS_MAX ) {
        last = cfg->recent_dir_count++;
    } else {
        last = MZDISK_CONFIG_RECENT_DIRS_MAX - 1;
    }
    for ( int i = last; i > 0; i-- ) {
        memcpy ( cfg->recent_dirs[i], cfg->recent_dirs[i - 1], MZDISK_CONFIG_PATH_MAX );
    }
    memcpy ( cfg->recent_dirs[0], norm, strlen ( norm ) + 1 );
    return true;
}


const char *mzdisk_dirs_display_name ( const char *path )
{
    if ( path == NULL ) return "";
    const char *last = path;
    for ( const char *p = path; *p != '\0'; p++ ) {
        if ( is_sep ( *p ) ) last = p + 1;
    }
    return ( *last == '\0' ) ? path : last;
}


bool mzdisk_dirs_bookmark_set ( st_MZDISK_BOOKMARK *bm, const char *name, const char *path )
{
    if ( bm == NULL || path == NULL ) return false;
    size_t plen = strlen ( path );
    if ( plen == 0 || plen > MZDISK_CONFIG_PATH_MAX - 1 ) return false;

    const char *src = ( name != NULL && name[0] != '\0' ) ? name : mzdisk_dirs_display_name ( path );
    size_t n = strlen ( src );
    if ( n > MZDISK_CONFIG_BOOKMARK_NAME_MAX - 1 ) {
        n = MZDISK_CONFIG_BOOKMARK_NAME_MAX - 1;
        /* ořez na hranici znaku UTF-8: nezačínat uprostřed vícebajtového znaku */
        while ( n > 0 && ( (unsigned char) src[n] & 0xC0 ) == 0x80 ) n--;
    }

    memset ( bm, 0, sizeof ( *bm ) );
    for ( size_t i = 0; i < n; i++ ) {
        bm->name[i] = ( src[i] == '\t' ) ? ' ' : src[i];
    }
    memcpy ( bm->path, path, plen );
    return true;
}


bool mzdisk_dirs_bookmarks_assign ( st_MZDISK_CONFIG *cfg, const char *const *names,
                                    const char *const *paths, int count, int *rejected )
{
    if ( rejected != NULL ) *rejected = 0;
    if ( cfg == NULL || count < 0 || ( count > 0 && ( names == NULL || paths == NULL ) ) ) return false;

    st_MZDISK_BOOKMARK list[MZDISK_CONFIG_BOOKMARKS_MAX];
    int n = 0, rej = 0;
    for ( int i = 0; i < count; i++ ) {
        if ( n < MZDISK_CONFIG_BOOKMARKS_MAX && mzdisk_dirs_bookmark_set ( &list[n], names[i], paths[i] ) ) {
            n++;
        } else {
            rej++;
        }
    }
    if ( rejected != NULL ) *rejected = rej;

    bool same = ( n == cfg->bookmark_count );
    for ( int i = 0; same && i < n; i++ ) {
        same = strcmp ( list[i].name, cfg->bookmarks[i].name ) == 0
               && strcmp ( list[i].path, cfg->bookmarks[i].path ) == 0;
    }
    if ( same ) return false;

    memset ( cfg->bookmarks, 0, sizeof ( cfg->bookmarks ) );
    for ( int i = 0; i < n; i++ ) cfg->bookmarks[i] = list[i];
    cfg->bookmark_count = n;
    return true;
}


bool mzdisk_dlg_track_before_open ( en_MZDISK_DLG_TRACK *t, bool dialog_opened )
{
    if ( t == NULL || dialog_opened ) return false;
    bool pickup = ( *t == MZDISK_DLG_TRACK_OPEN );
    *t = MZDISK_DLG_TRACK_REQUESTED;
    return pickup;
}


bool mzdisk_dlg_track_frame ( en_MZDISK_DLG_TRACK *t, bool dialog_opened )
{
    if ( t == NULL ) return false;
    if ( *t == MZDISK_DLG_TRACK_REQUESTED && dialog_opened ) {
        *t = MZDISK_DLG_TRACK_OPEN;
        return false;
    }
    if ( *t == MZDISK_DLG_TRACK_OPEN && !dialog_opened ) {
        *t = MZDISK_DLG_TRACK_IDLE;
        return true;
    }
    return false;
}
