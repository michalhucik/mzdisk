/**
 * @file fs_utf8.c
 * @brief Implementace souborových operací nad cestami v UTF-8.
 *
 * Na Windows převádí cesty na UTF-16 a volá "široká" API, jinde používá
 * POSIX funkce přímo. Viz fs_utf8.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include "fs_utf8.h"

#include <fcntl.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#include <io.h>
#include <wchar.h>
#endif


#ifdef _WIN32

/**
 * @brief Převede řetězec v UTF-8 na nově alokovaný UTF-16 řetězec.
 *
 * @param s Řetězec v UTF-8 (nesmí být NULL).
 * @return Alokovaný řetězec (uvolní volající přes free()), nebo NULL při
 *         neplatném UTF-8 nebo nedostatku paměti (errno = EINVAL, resp. ENOMEM).
 */
static wchar_t *fs_widen ( const char *s )
{
    int n = MultiByteToWideChar ( CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0 );
    if ( n <= 0 ) {
        errno = EINVAL;
        return NULL;
    }
    wchar_t *w = (wchar_t *) malloc ( (size_t) n * sizeof ( wchar_t ) );
    if ( !w ) {
        errno = ENOMEM;
        return NULL;
    }
    if ( MultiByteToWideChar ( CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n ) <= 0 ) {
        free ( w );
        errno = EINVAL;
        return NULL;
    }
    return w;
}

#endif /* _WIN32 */


FILE *mzdisk_fs_fopen ( const char *path, const char *mode )
{
    if ( !path || !mode ) return NULL;
#ifdef _WIN32
    wchar_t *wp = fs_widen ( path );
    wchar_t *wm = fs_widen ( mode );
    FILE *f = NULL;
    if ( wp && wm ) f = _wfopen ( wp, wm );
    free ( wp );
    free ( wm );
    return f;
#else
    return fopen ( path, mode );
#endif
}


int mzdisk_fs_rename_replace ( const char *from, const char *to )
{
    if ( !from || !to ) return -1;
#ifdef _WIN32
    wchar_t *wf = fs_widen ( from );
    wchar_t *wt = fs_widen ( to );
    int r = -1;
    if ( wf && wt && MoveFileExW ( wf, wt, MOVEFILE_REPLACE_EXISTING ) ) r = 0;
    free ( wf );
    free ( wt );
    return r;
#else
    return ( rename ( from, to ) == 0 ) ? 0 : -1;
#endif
}


int mzdisk_fs_remove ( const char *path )
{
    if ( !path ) return -1;
#ifdef _WIN32
    wchar_t *w = fs_widen ( path );
    int r = -1;
    if ( w && _wremove ( w ) == 0 ) r = 0;
    free ( w );
    return r;
#else
    return ( remove ( path ) == 0 ) ? 0 : -1;
#endif
}


/**
 * @brief Načte stat cesty a vrátí mtime, velikost a typ.
 *
 * @param[in]  path       Cesta (UTF-8).
 * @param[out] mtime_sec  Sekundy mtime (smí být NULL).
 * @param[out] mtime_nsec Nanosekundy mtime (smí být NULL); Windows 0.
 * @param[out] size       Velikost (smí být NULL).
 * @param[out] is_dir     true pokud jde o adresář (smí být NULL).
 * @param[out] is_reg     true pokud jde o běžný soubor (smí být NULL).
 * @return true pokud cesta existuje; false jinak (výstupy se nemění).
 */
static bool fs_stat_raw ( const char *path, long long *mtime_sec, long long *mtime_nsec,
                          long long *size, bool *is_dir, bool *is_reg )
{
    if ( !path ) return false;
    long long nsec = 0;
#ifdef _WIN32
    struct _stat64 st;
    wchar_t *w = fs_widen ( path );
    if ( !w ) return false;
    int r = _wstat64 ( w, &st );
    free ( w );
    if ( r != 0 ) return false;
#else
    struct stat st;
    if ( stat ( path, &st ) != 0 ) return false;
#if defined(__APPLE__)
    /* macOS: nanosekundová složka je v st_mtimespec, st_mtim tam není. */
    nsec = (long long) st.st_mtimespec.tv_nsec;
#elif defined(__linux__)
    nsec = (long long) st.st_mtim.tv_nsec;
#endif
#endif
    if ( mtime_sec ) *mtime_sec = (long long) st.st_mtime;
    if ( mtime_nsec ) *mtime_nsec = nsec;
    if ( size ) *size = (long long) st.st_size;
    if ( is_dir ) *is_dir = ( ( st.st_mode & S_IFMT ) == S_IFDIR );
    if ( is_reg ) *is_reg = ( ( st.st_mode & S_IFMT ) == S_IFREG );
    return true;
}


bool mzdisk_fs_stat ( const char *path, long long *mtime_sec, long long *mtime_nsec, long long *size )
{
    return fs_stat_raw ( path, mtime_sec, mtime_nsec, size, NULL, NULL );
}


bool mzdisk_fs_file_id ( const char *path, uint64_t id[2] )
{
    if ( !path || !id ) return false;
#ifdef _WIN32
    wchar_t *w = fs_widen ( path );
    if ( !w ) return false;
    HANDLE h = CreateFileW ( w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS, NULL );
    free ( w );
    if ( h == INVALID_HANDLE_VALUE ) return false;
    BY_HANDLE_FILE_INFORMATION info;
    const bool ok = GetFileInformationByHandle ( h, &info ) != 0;
    CloseHandle ( h );
    if ( !ok ) return false;
    id[0] = info.dwVolumeSerialNumber;
    id[1] = ( (uint64_t) info.nFileIndexHigh << 32 ) | info.nFileIndexLow;
#else
    struct stat st;
    if ( stat ( path, &st ) != 0 ) return false;
    id[0] = (uint64_t) st.st_dev;
    id[1] = (uint64_t) st.st_ino;
#endif
    return true;
}


/**
 * @brief Zda je jméno (bez ohledu na příponu a velikost písmen) zařízení Windows.
 * @param name Jméno bez cesty.
 * @return true = CON, PRN, AUX, NUL, COM1-9 nebo LPT1-9.
 */
static bool fs_is_device_name ( const char *name )
{
    char stem[5];
    size_t n = strcspn ( name, "." );
    while ( n > 0 && name[n - 1] == ' ' ) n--;
    if ( n != 3 && n != 4 ) return false;
    for ( size_t i = 0; i < n; i++ ) {
        stem[i] = ( name[i] >= 'a' && name[i] <= 'z' ) ? (char) ( name[i] - 'a' + 'A' ) : name[i];
    }
    stem[n] = '\0';
    if ( n == 3 ) {
        return strcmp ( stem, "CON" ) == 0 || strcmp ( stem, "PRN" ) == 0 || strcmp ( stem, "AUX" ) == 0
            || strcmp ( stem, "NUL" ) == 0;
    }
    return stem[3] >= '1' && stem[3] <= '9' && ( strncmp ( stem, "COM", 3 ) == 0 || strncmp ( stem, "LPT", 3 ) == 0 );
}


void mzdisk_fs_safe_name ( char *name, size_t size )
{
    if ( !name ) return;
    for ( char *p = name; *p; p++ ) {
        const unsigned char c = (unsigned char) *p;
        if ( c < 0x20 || strchr ( "/\\:*?\"<>|", c ) ) *p = '_';
    }
    size_t n = strlen ( name );
    while ( n > 0 && ( name[n - 1] == ' ' || name[n - 1] == '.' ) ) name[--n] = '\0';
    if ( fs_is_device_name ( name ) ) {
        if ( n + 2 <= size ) memmove ( name + 1, name, n + 1 );
        name[0] = '_';
    }
}


bool mzdisk_fs_is_file ( const char *path )
{
    bool reg = false;
    return fs_stat_raw ( path, NULL, NULL, NULL, NULL, &reg ) && reg;
}


bool mzdisk_fs_is_dir ( const char *path )
{
    bool dir = false;
    return fs_stat_raw ( path, NULL, NULL, NULL, &dir, NULL ) && dir;
}


/**
 * @brief Vytvoří jeden adresář (bez rodičů).
 *
 * @param path Cesta (UTF-8).
 * @return 0 při úspěchu, -1 při chybě (včetně již existujícího adresáře).
 */
static int fs_mkdir_one ( const char *path )
{
#ifdef _WIN32
    wchar_t *w = fs_widen ( path );
    int r = -1;
    if ( w && _wmkdir ( w ) == 0 ) r = 0;
    free ( w );
    return r;
#else
    return ( mkdir ( path, 0777 ) == 0 ) ? 0 : -1;
#endif
}


int mzdisk_fs_mkdir_p ( const char *path )
{
    if ( !path || path[0] == '\0' ) return -1;
    if ( mzdisk_fs_is_dir ( path ) ) return 0;

    size_t len = strlen ( path );
    char *buf = (char *) malloc ( len + 1 );
    if ( !buf ) return -1;
    memcpy ( buf, path, len + 1 );

    for ( size_t i = 1; i < len; i++ ) {
        if ( buf[i] != '/' && buf[i] != '\\' ) continue;
        char sep = buf[i];
        buf[i] = '\0';
        /* Prefixy typu "C:" nebo kořen selžou a nevadí; rozhoduje až poslední kontrola. */
        if ( !mzdisk_fs_is_dir ( buf ) ) fs_mkdir_one ( buf );
        buf[i] = sep;
    }
    if ( !mzdisk_fs_is_dir ( buf ) ) fs_mkdir_one ( buf );
    int r = mzdisk_fs_is_dir ( buf ) ? 0 : -1;
    free ( buf );
    return r;
}


int mzdisk_fs_close_written ( FILE *f )
{
    if ( !f ) return -1;
    const bool failed = ferror ( f ) != 0;
    return ( fclose ( f ) != 0 || failed ) ? -1 : 0;
}


int mzdisk_fs_copy_file ( const char *from, const char *to )
{
    if ( !from || !to ) return -1;

    size_t tmp_size = strlen ( to ) + 32;
    char *tmp = (char *) malloc ( tmp_size );
    if ( !tmp ) return -1;
    snprintf ( tmp, tmp_size, "%s.tmp.%d", to, (int) getpid () );

    int result = -1;
    FILE *in = mzdisk_fs_fopen ( from, "rb" );
    if ( !in ) {
        free ( tmp );
        return -1;
    }
    FILE *out = mzdisk_fs_fopen ( tmp, "wb" );
    if ( !out ) {
        fclose ( in );
        free ( tmp );
        return -1;
    }

    bool ok = true;
    unsigned char chunk[4096];
    size_t n;
    while ( ( n = fread ( chunk, 1, sizeof ( chunk ), in ) ) > 0 ) {
        if ( fwrite ( chunk, 1, n, out ) != n ) {
            ok = false;
            break;
        }
    }
    if ( ferror ( in ) ) ok = false;
    fclose ( in );
    if ( fclose ( out ) != 0 ) ok = false;

    if ( ok && mzdisk_fs_rename_replace ( tmp, to ) == 0 ) {
        result = 0;
    } else {
        mzdisk_fs_remove ( tmp );
    }
    free ( tmp );
    return result;
}


bool mzdisk_fs_paths_same ( const char *a, const char *b )
{
    if ( !a || !b ) return false;
    for ( ;; ) {
        char ca = *a, cb = *b;
        const bool sa = ( ca == '/' || ca == '\\' );
        const bool sb = ( cb == '/' || cb == '\\' );
        if ( sa && sb ) {
            while ( *a == '/' || *a == '\\' ) a++;
            while ( *b == '/' || *b == '\\' ) b++;
            continue;
        }
#ifdef _WIN32
        if ( ca >= 'A' && ca <= 'Z' ) ca = (char) ( ca - 'A' + 'a' );
        if ( cb >= 'A' && cb <= 'Z' ) cb = (char) ( cb - 'A' + 'a' );
#endif
        if ( ca != cb ) return false;
        if ( ca == '\0' ) return true;
        a++;
        b++;
    }
}


void mzdisk_fs_print_init ( st_MZDISK_FS_PRINT *p )
{
    p->size = 0;
    p->hash = 14695981039346656037ULL;
}


void mzdisk_fs_print_add ( st_MZDISK_FS_PRINT *p, const void *data, size_t size )
{
    const uint8_t *b = (const uint8_t *) data;
    uint64_t hash = p->hash;
    for ( size_t i = 0; i < size; i++ ) hash = ( hash ^ b[i] ) * 1099511628211ULL;
    p->hash = hash;
    p->size += size;
}


bool mzdisk_fs_print_file ( const char *path, st_MZDISK_FS_PRINT *p )
{
    FILE *f = mzdisk_fs_fopen ( path, "rb" );
    if ( !f ) return false;
    st_MZDISK_FS_PRINT sum;
    mzdisk_fs_print_init ( &sum );
    uint8_t buf[16384];
    size_t n;
    while ( ( n = fread ( buf, 1, sizeof ( buf ), f ) ) > 0 ) mzdisk_fs_print_add ( &sum, buf, n );
    const bool ok = ferror ( f ) == 0;
    fclose ( f );
    if ( ok ) *p = sum;
    return ok;
}


bool mzdisk_fs_print_equal ( const st_MZDISK_FS_PRINT *a, const st_MZDISK_FS_PRINT *b )
{
    return a->size == b->size && a->hash == b->hash;
}


int mzdisk_fs_path_join ( const char *dir, const char *name, char *out, size_t out_size )
{
    if ( !out || out_size == 0 ) return -1;
    out[0] = '\0';
    if ( !dir || !name ) return -1;

    size_t dl = strlen ( dir );
    size_t nl = strlen ( name );
    bool sep = ( dl > 0 && dir[dl - 1] != '/' && dir[dl - 1] != '\\' );
    size_t total = dl + ( sep ? 1 : 0 ) + nl;
    if ( total >= out_size ) return -1;

    memcpy ( out, dir, dl );
    if ( sep ) out[dl] = '/';
    memcpy ( out + dl + ( sep ? 1 : 0 ), name, nl + 1 );
    return 0;
}


int mzdisk_fs_make_temp ( const char *prefix, const char *suffix, char *out, size_t out_size )
{
    if ( !out || out_size == 0 || !prefix || !suffix ) {
        errno = EINVAL;
        return -1;
    }
    out[0] = '\0';
#ifdef _WIN32
    wchar_t wdir[MAX_PATH + 2];
    DWORD wn = GetTempPathW ( MAX_PATH + 1, wdir );
    if ( wn == 0 || wn > MAX_PATH ) {
        errno = ENOENT;
        return -1;
    }
    char dir[4 * ( MAX_PATH + 2 )];
    if ( WideCharToMultiByte ( CP_UTF8, 0, wdir, -1, dir, (int) sizeof ( dir ), NULL, NULL ) <= 0 ) {
        errno = EINVAL;
        return -1;
    }
    static unsigned s_counter = 0;
    for ( int attempt = 0; attempt < 100; attempt++ ) {
        unsigned r = ( (unsigned) GetTickCount64 () * 2654435761u ) ^ ( (unsigned) GetCurrentProcessId () << 16 )
                     ^ ( ++s_counter * 40503u );
        int n = snprintf ( out, out_size, "%s%s%08x%s", dir, prefix, r, suffix );
        if ( n <= 0 || (size_t) n >= out_size ) {
            out[0] = '\0';
            errno = ERANGE;
            return -1;
        }
        wchar_t *w = fs_widen ( out );
        if ( !w ) {
            out[0] = '\0';
            return -1;
        }
        int fd = _wopen ( w, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE );
        int e = errno;
        free ( w );
        if ( fd >= 0 ) {
            _close ( fd );
            return 0;
        }
        if ( e != EEXIST ) {
            out[0] = '\0';
            errno = e;
            return -1;
        }
    }
    out[0] = '\0';
    errno = EEXIST;
    return -1;
#else
    const char *dir = getenv ( "TMPDIR" );
    if ( !dir || !dir[0] ) dir = "/tmp";
    size_t dl = strlen ( dir );
    bool sep = ( dl > 0 && dir[dl - 1] != '/' );
    int n = snprintf ( out, out_size, "%s%s%sXXXXXX%s", dir, sep ? "/" : "", prefix, suffix );
    if ( n <= 0 || (size_t) n >= out_size ) {
        out[0] = '\0';
        errno = ERANGE;
        return -1;
    }
    int fd = mkstemps ( out, (int) strlen ( suffix ) );
    if ( fd < 0 ) {
        int e = errno;
        out[0] = '\0';
        errno = e;
        return -1;
    }
    close ( fd );
    return 0;
#endif
}
