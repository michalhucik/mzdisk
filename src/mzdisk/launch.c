/**
 * @file launch.c
 * @brief Spuštění GUI se soubory: implementace launch.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include "launch.h"

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#else
#include <unistd.h>
#endif


/** @brief Hlavička zprávy mezi procesy; číslo je verze formátu. */
static const char LAUNCH_MAGIC[] = "mzdisk-open 1\n";


bool mzdisk_paths_add ( st_MZDISK_PATHS *list, const char *path )
{
    if ( !list || !path || path[0] == '\0' ) return false;
    const size_t len = strlen ( path ) + 1;
    char *copy = malloc ( len );
    if ( !copy ) return false;
    char **items = realloc ( list->items, ( (size_t) list->count + 1 ) * sizeof ( *items ) );
    if ( !items ) {
        free ( copy );
        return false;
    }
    memcpy ( copy, path, len );
    list->items = items;
    list->items[list->count++] = copy;
    return true;
}


bool mzdisk_paths_pop ( st_MZDISK_PATHS *list, char *out, size_t size )
{
    out[0] = '\0';
    if ( !list || list->count == 0 ) return false;
    char *first = list->items[0];
    list->count--;
    memmove ( list->items, list->items + 1, (size_t) list->count * sizeof ( *list->items ) );
    const size_t len = strlen ( first );
    if ( len < size ) memcpy ( out, first, len + 1 );
    free ( first );
    return true;
}


void mzdisk_paths_clear ( st_MZDISK_PATHS *list )
{
    if ( !list ) return;
    for ( int i = 0; i < list->count; i++ ) free ( list->items[i] );
    free ( list->items );
    list->items = NULL;
    list->count = 0;
}


/**
 * @brief Zda za volbou následuje hodnota jako samostatný parametr (viz mzdisk_shot_parse()).
 * @param a Volba.
 * @return true = další parametr je hodnota volby, ne soubor.
 */
static bool launch_option_has_value ( const char *a )
{
    if ( strcmp ( a, "--ui-dpi-scale" ) == 0 || strcmp ( a, "--video-driver" ) == 0 ) return true;
    return strncmp ( a, "--shot-", 7 ) == 0 && strcmp ( a, "--shot-dirty" ) != 0 && strcmp ( a, "--shot-busy" ) != 0;
}


void mzdisk_launch_parse ( int argc, char **argv, st_MZDISK_LAUNCH *out )
{
    memset ( out, 0, sizeof ( *out ) );
    bool options = true;
    for ( int i = 1; i < argc; i++ ) {
        const char *a = argv[i];
        if ( !options || a[0] != '-' ) {
            (void) mzdisk_paths_add ( &out->files, a );
        } else if ( strcmp ( a, "--" ) == 0 ) {
            options = false;
        } else if ( strcmp ( a, "--new-process" ) == 0 ) {
            out->new_process = true;
        } else if ( launch_option_has_value ( a ) ) {
            i++;
        } else if ( strcmp ( a, "--console" ) != 0 && strncmp ( a, "--shot-", 7 ) != 0 && !out->unknown ) {
            out->unknown = a;
        }
    }
}


bool mzdisk_launch_wants_version ( int argc, char **argv )
{
    return argc == 2 && argv != NULL && argv[1] != NULL && strcmp ( argv[1], "--version" ) == 0;
}


#ifdef _WIN32
/**
 * @brief Převede UTF-16 na nově alokovaný řetězec UTF-8.
 * @param w Řetězec UTF-16.
 * @return Řetězec (free()), nebo NULL při chybě.
 */
static char *launch_from_wide ( const wchar_t *w )
{
    const int n = WideCharToMultiByte ( CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL );
    char *s = ( n > 0 ) ? malloc ( (size_t) n ) : NULL;
    if ( s && WideCharToMultiByte ( CP_UTF8, 0, w, -1, s, n, NULL, NULL ) <= 0 ) {
        free ( s );
        s = NULL;
    }
    return s;
}
#endif


/**
 * @brief Absolutní podoba cesty podle pracovního adresáře procesu.
 * @param path Cesta (UTF-8).
 * @return Nový řetězec (free()), nebo NULL při chybě (na POSIX i pro už absolutní cestu).
 */
static char *launch_absolute ( const char *path )
{
#ifdef _WIN32
    char *out = NULL;
    const int wn = MultiByteToWideChar ( CP_UTF8, 0, path, -1, NULL, 0 );
    wchar_t *w = ( wn > 0 ) ? malloc ( (size_t) wn * sizeof ( *w ) ) : NULL;
    if ( w && MultiByteToWideChar ( CP_UTF8, 0, path, -1, w, wn ) > 0 ) {
        const DWORD n = GetFullPathNameW ( w, 0, NULL, NULL );
        wchar_t *full = ( n > 0 ) ? malloc ( (size_t) n * sizeof ( *full ) ) : NULL;
        if ( full ) {
            const DWORD got = GetFullPathNameW ( w, n, full, NULL );
            if ( got > 0 && got < n ) out = launch_from_wide ( full );
        }
        free ( full );
    }
    free ( w );
    return out;
#else
    if ( path[0] == '/' ) return NULL;
    char cwd[4096];
    if ( !getcwd ( cwd, sizeof ( cwd ) ) ) return NULL;
    const size_t a = strlen ( cwd ), b = strlen ( path );
    char *out = malloc ( a + b + 2 );
    if ( !out ) return NULL;
    memcpy ( out, cwd, a );
    size_t at = a;
    if ( a == 0 || cwd[a - 1] != '/' ) out[at++] = '/';
    memcpy ( out + at, path, b + 1 );
    return out;
#endif
}


bool mzdisk_launch_make_absolute ( st_MZDISK_PATHS *list )
{
    bool all = true;
    for ( int i = 0; i < list->count; i++ ) {
        char *full = launch_absolute ( list->items[i] );
        if ( !full ) {
#ifdef _WIN32
            all = false;
#else
            if ( list->items[i][0] != '/' ) all = false;
#endif
            continue;
        }
        free ( list->items[i] );
        list->items[i] = full;
    }
    return all;
}


/**
 * @brief Porovná konec cesty s příponou bez ohledu na velikost písmen ASCII.
 * @param path Cesta.
 * @param ext  Přípona malými písmeny i s tečkou.
 * @return true při shodě.
 */
static bool launch_has_ext ( const char *path, const char *ext )
{
    const size_t n = strlen ( path ), e = strlen ( ext );
    if ( n < e ) return false;
    for ( size_t i = 0; i < e; i++ ) {
        char c = path[n - e + i];
        if ( c >= 'A' && c <= 'Z' ) c = (char) ( c - 'A' + 'a' );
        if ( c != ext[i] ) return false;
    }
    return true;
}


en_MZDISK_FILE_KIND mzdisk_launch_file_kind ( const char *path )
{
    if ( path && ( launch_has_ext ( path, ".mzf" ) || launch_has_ext ( path, ".m12" ) ) ) return MZDISK_FILE_MZF;
    return MZDISK_FILE_IMAGE;
}


/**
 * @brief Hodnota šestnáctkové číslice.
 * @param c Znak.
 * @return 0 až 15, nebo -1 pro jiný znak.
 */
static int launch_hex ( char c )
{
    if ( c >= '0' && c <= '9' ) return c - '0';
    if ( c >= 'a' && c <= 'f' ) return c - 'a' + 10;
    if ( c >= 'A' && c <= 'F' ) return c - 'A' + 10;
    return -1;
}


/**
 * @brief Porovná začátek řetězce s předponou bez ohledu na velikost písmen ASCII.
 * @param s      Řetězec.
 * @param prefix Předpona malými písmeny.
 * @return true, když @p s začíná @p prefix.
 */
static bool launch_starts_nocase ( const char *s, const char *prefix )
{
    for ( ; *prefix; s++, prefix++ ) {
        char c = *s;
        if ( c >= 'A' && c <= 'Z' ) c = (char) ( c - 'A' + 'a' );
        if ( c != *prefix ) return false;
    }
    return true;
}


/**
 * @brief Zda je cesta absolutní na této platformě.
 * @param p Cesta.
 * @return true pro POSIX `/...`; na Windows pro `X:\`, `X:/` a `\\...`.
 */
static bool launch_is_absolute ( const char *p )
{
#ifdef _WIN32
    const bool drive = ( ( p[0] >= 'A' && p[0] <= 'Z' ) || ( p[0] >= 'a' && p[0] <= 'z' ) ) && p[1] == ':'
                       && ( p[2] == '\\' || p[2] == '/' );
    return drive || ( p[0] == '\\' && p[1] == '\\' );
#else
    return p[0] == '/';
#endif
}


bool mzdisk_launch_drop_text_path ( const char *text, char *out, size_t size )
{
    if ( size == 0 ) return false;
    out[0] = '\0';
    if ( !text ) return false;

    /* okrajové bílé znaky */
    const char *b = text;
    while ( *b == ' ' || *b == '\t' || *b == '\r' || *b == '\n' ) b++;
    const char *e = b + strlen ( b );
    while ( e > b && ( e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r' || e[-1] == '\n' ) ) e--;
    if ( e == b ) return false;

    bool uri = false;
    if ( launch_starts_nocase ( b, "file:" ) ) {
        uri = true;
        b += 5;
        if ( b[0] == '/' && b[1] == '/' ) {
            /* autorita: prázdná nebo localhost, jiný stroj se otevřít nedá */
            const char *host = b + 2;
            const char *slash = host;
            while ( slash < e && *slash != '/' ) slash++;
            const size_t hl = (size_t) ( slash - host );
            if ( slash >= e ) return false;
            if ( hl != 0 && !( hl == 9 && launch_starts_nocase ( host, "localhost" ) ) ) return false;
            b = slash;
        } else if ( b[0] != '/' ) {
            return false;
        }
    }

    size_t n = 0;
    for ( const char *p = b; p < e; p++ ) {
        unsigned char c = (unsigned char) *p;
        if ( uri && c == '%' ) {
            const int hi = ( p + 1 < e ) ? launch_hex ( p[1] ) : -1;
            const int lo = ( p + 2 < e ) ? launch_hex ( p[2] ) : -1;
            if ( hi < 0 || lo < 0 ) goto reject;
            c = (unsigned char) ( hi * 16 + lo );
            p += 2;
        }
        if ( c < 0x20 || c == 0x7F ) goto reject;
        if ( n + 1 >= size ) goto reject;
        out[n++] = (char) c;
    }
    out[n] = '\0';

#ifdef _WIN32
    /* file:///C:/... dává /C:/...; úvodní lomítko před písmenem jednotky pryč */
    if ( uri && out[0] == '/' && ( ( out[1] >= 'A' && out[1] <= 'Z' ) || ( out[1] >= 'a' && out[1] <= 'z' ) )
         && out[2] == ':' ) {
        memmove ( out, out + 1, n );
    }
#endif
    if ( !launch_is_absolute ( out ) ) goto reject;
    return true;

reject:
    out[0] = '\0';
    return false;
}


bool mzdisk_launch_drop_use_last_pos ( uint32_t drop_window, float x, float y, uint32_t last_window )
{
    return last_window != 0 && last_window == drop_window && x == 0.0f && y == 0.0f;
}


char *mzdisk_launch_pack ( const st_MZDISK_PATHS *list, size_t *size )
{
    const size_t head = sizeof ( LAUNCH_MAGIC ) - 1;
    size_t total = head;
    for ( int i = 0; i < list->count; i++ ) total += strlen ( list->items[i] ) + 1;
    if ( total > MZDISK_LAUNCH_MSG_MAX ) return NULL;
    char *msg = malloc ( total );
    if ( !msg ) return NULL;
    memcpy ( msg, LAUNCH_MAGIC, head );
    size_t at = head;
    for ( int i = 0; i < list->count; i++ ) {
        const size_t len = strlen ( list->items[i] ) + 1;
        memcpy ( msg + at, list->items[i], len );
        at += len;
    }
    *size = total;
    return msg;
}


int mzdisk_launch_unpack ( const void *data, size_t size, st_MZDISK_PATHS *list )
{
    const size_t head = sizeof ( LAUNCH_MAGIC ) - 1;
    const char *msg = data;
    if ( !msg || size < head || size > MZDISK_LAUNCH_MSG_MAX || memcmp ( msg, LAUNCH_MAGIC, head ) != 0 ) return -1;
    if ( size > head && msg[size - 1] != '\0' ) return -1;
    int count = 0;
    for ( size_t at = head; at < size; at += strlen ( msg + at ) + 1 ) {
        if ( mzdisk_paths_add ( list, msg + at ) ) count++;
    }
    return count;
}


void mzdisk_launch_utf8_args ( int *argc, char ***argv )
{
#ifdef _WIN32
    int n = 0;
    LPWSTR *w = CommandLineToArgvW ( GetCommandLineW (), &n );
    if ( !w ) return;
    char **out = ( n > 0 ) ? calloc ( (size_t) n + 1, sizeof ( *out ) ) : NULL;
    bool ok = ( out != NULL );
    for ( int i = 0; ok && i < n; i++ ) {
        out[i] = launch_from_wide ( w[i] );
        ok = ( out[i] != NULL );
    }
    LocalFree ( w );
    if ( ok ) {
        *argc = n;
        *argv = out;
    } else if ( out ) {
        for ( int i = 0; i < n; i++ ) free ( out[i] );
        free ( out );
    }
#else
    (void) argc;
    (void) argv;
#endif
}
