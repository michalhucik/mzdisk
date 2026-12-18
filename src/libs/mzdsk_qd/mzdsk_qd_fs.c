/**
 * @file   mzdsk_qd_fs.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Souborové operace modelu Quick Disku s cestou v UTF-8 (Windows přes UTF-16).
 *
 * Popis rozhraní je v mzdsk_qd_fs.h.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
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

#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <wchar.h>
#else
#include <unistd.h>
#endif

#include "mzdsk_qd_fs.h"


#ifdef _WIN32

/**
 * @brief Převede řetězec v UTF-8 na nově alokovaný řetězec UTF-16.
 *
 * @param s Řetězec v UTF-8 (nesmí být NULL).
 * @return Alokovaný řetězec (uvolní volající free()), nebo NULL: neplatná
 *         sekvence UTF-8 (errno EILSEQ) nebo nedostatek paměti (ENOMEM).
 */
static wchar_t* mzdsk_qd_fs_widen ( const char *s ) {
    int n = MultiByteToWideChar ( CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, NULL, 0 );
    if ( n <= 0 ) {
        errno = EILSEQ;
        return NULL;
    };
    wchar_t *w = malloc ( ( size_t ) n * sizeof ( wchar_t ) );
    if ( !w ) {
        errno = ENOMEM;
        return NULL;
    };
    if ( MultiByteToWideChar ( CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, w, n ) <= 0 ) {
        free ( w );
        errno = EILSEQ;
        return NULL;
    };
    return w;
}


/**
 * @brief Převede chybu Win32 (GetLastError()) na errno.
 *
 * @param e Kód chyby Win32.
 * @return errno: ENOENT, EACCES, EEXIST, EXDEV, ENOSPC, ENAMETOOLONG, jinak EIO.
 */
static int mzdsk_qd_fs_win_errno ( DWORD e ) {
    switch ( e ) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_DRIVE:
            return ENOENT;
        case ERROR_ACCESS_DENIED:
        case ERROR_SHARING_VIOLATION:
        case ERROR_LOCK_VIOLATION:
        case ERROR_WRITE_PROTECT:
            return EACCES;
        case ERROR_ALREADY_EXISTS:
        case ERROR_FILE_EXISTS:
            return EEXIST;
        case ERROR_NOT_SAME_DEVICE:
            return EXDEV;
        case ERROR_DISK_FULL:
        case ERROR_HANDLE_DISK_FULL:
            return ENOSPC;
        case ERROR_FILENAME_EXCED_RANGE:
            return ENAMETOOLONG;
        default:
            return EIO;
    };
}

#endif /* _WIN32 */


FILE* mzdsk_qd_fs_fopen ( const char *path_utf8, const char *mode ) {
    if ( !path_utf8 || !mode ) {
        errno = EINVAL;
        return NULL;
    };
#ifdef _WIN32
    wchar_t *w = mzdsk_qd_fs_widen ( path_utf8 );
    if ( !w ) return NULL;
    wchar_t *wm = mzdsk_qd_fs_widen ( mode );
    if ( !wm ) {
        free ( w );
        return NULL;
    };
    FILE *fh = _wfopen ( w, wm );
    int e = errno;
    free ( w );
    free ( wm );
    errno = e;
    return fh;
#else
    return fopen ( path_utf8, mode );
#endif
}


int mzdsk_qd_fs_create_excl ( const char *path_utf8 ) {
    if ( !path_utf8 ) {
        errno = EINVAL;
        return -1;
    };
#ifdef _WIN32
    wchar_t *w = mzdsk_qd_fs_widen ( path_utf8 );
    if ( !w ) return -1;
    int fd = _wopen ( w, _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY, _S_IREAD | _S_IWRITE );
    int e = errno;
    free ( w );
    errno = e;
    return fd;
#else
    return open ( path_utf8, O_WRONLY | O_CREAT | O_EXCL, 0666 );
#endif
}


int mzdsk_qd_fs_remove ( const char *path_utf8 ) {
    if ( !path_utf8 ) {
        errno = EINVAL;
        return -1;
    };
#ifdef _WIN32
    wchar_t *w = mzdsk_qd_fs_widen ( path_utf8 );
    if ( !w ) return -1;
    int rc = _wremove ( w );
    int e = errno;
    free ( w );
    errno = e;
    return rc;
#else
    return remove ( path_utf8 );
#endif
}


int mzdsk_qd_fs_replace ( const char *from_utf8, const char *to_utf8 ) {
    if ( !from_utf8 || !to_utf8 ) {
        errno = EINVAL;
        return -1;
    };
#ifdef _WIN32
    wchar_t *wf = mzdsk_qd_fs_widen ( from_utf8 );
    if ( !wf ) return -1;
    wchar_t *wt = mzdsk_qd_fs_widen ( to_utf8 );
    if ( !wt ) {
        free ( wf );
        return -1;
    };
    BOOL ok = MoveFileExW ( wf, wt, MOVEFILE_REPLACE_EXISTING );
    DWORD le = ok ? 0 : GetLastError ();
    free ( wf );
    free ( wt );
    if ( ok ) return 0;
    errno = mzdsk_qd_fs_win_errno ( le );
    return -1;
#else
    return rename ( from_utf8, to_utf8 );
#endif
}


int mzdsk_qd_fs_stat ( const char *path_utf8, bool *is_regular ) {
    if ( is_regular ) *is_regular = false;
    if ( !path_utf8 ) {
        errno = EINVAL;
        return -1;
    };
#ifdef _WIN32
    wchar_t *w = mzdsk_qd_fs_widen ( path_utf8 );
    if ( !w ) return -1;
    struct _stat64 st;
    int rc = _wstat64 ( w, &st );
    int e = errno;
    free ( w );
    errno = e;
    if ( rc != 0 ) return -1;
    if ( is_regular ) *is_regular = ( ( st.st_mode & _S_IFMT ) == _S_IFREG );
#else
    struct stat st;
    if ( stat ( path_utf8, &st ) != 0 ) return -1;
    if ( is_regular ) *is_regular = S_ISREG ( st.st_mode );
#endif
    return 0;
}


bool mzdsk_qd_fs_paths_same ( const char *a, const char *b ) {
    if ( !a || !b ) return false;
#ifdef _WIN32
    wchar_t *wa = mzdsk_qd_fs_widen ( a );
    wchar_t *wb = wa ? mzdsk_qd_fs_widen ( b ) : NULL;
    wchar_t *fa = NULL, *fb = NULL;
    bool same = false;
    if ( wa && wb ) {
        DWORD na = GetFullPathNameW ( wa, 0, NULL, NULL );
        DWORD nb = GetFullPathNameW ( wb, 0, NULL, NULL );
        fa = ( na > 0 ) ? malloc ( ( size_t ) na * sizeof ( wchar_t ) ) : NULL;
        fb = ( nb > 0 ) ? malloc ( ( size_t ) nb * sizeof ( wchar_t ) ) : NULL;
        if ( fa && fb && ( GetFullPathNameW ( wa, na, fa, NULL ) > 0 ) && ( GetFullPathNameW ( wb, nb, fb, NULL ) > 0 ) ) {
            for ( wchar_t *p = fa; *p; p++ ) if ( *p == L'/' ) *p = L'\\';
            for ( wchar_t *p = fb; *p; p++ ) if ( *p == L'/' ) *p = L'\\';
            same = ( _wcsicmp ( fa, fb ) == 0 );
        };
    };
    free ( wa );
    free ( wb );
    free ( fa );
    free ( fb );
    return same;
#else
    char *ra = realpath ( a, NULL );
    char *rb = realpath ( b, NULL );
    bool same = ( ra != NULL ) && ( rb != NULL ) && ( strcmp ( ra, rb ) == 0 );
    free ( ra );
    free ( rb );
    return same;
#endif
}


#ifdef _WIN32

/**
 * @brief Otevře soubor nebo adresář jen kvůli identitě (bez práva čtení a zápisu, sdílení povolené).
 * @param path_utf8 Cesta v UTF-8 (nesmí být NULL).
 * @param info Výstup: údaje o souboru.
 * @return Otevřený handle (zavře volající CloseHandle()), nebo INVALID_HANDLE_VALUE.
 */
static HANDLE mzdsk_qd_fs_open_identity ( const char *path_utf8, BY_HANDLE_FILE_INFORMATION *info ) {
    wchar_t *w = mzdsk_qd_fs_widen ( path_utf8 );
    if ( !w ) return INVALID_HANDLE_VALUE;
    HANDLE h = CreateFileW ( w, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             FILE_FLAG_BACKUP_SEMANTICS, NULL );
    free ( w );
    if ( ( h != INVALID_HANDLE_VALUE ) && !GetFileInformationByHandle ( h, info ) ) {
        CloseHandle ( h );
        h = INVALID_HANDLE_VALUE;
    };
    return h;
}

#endif /* _WIN32 */


bool mzdsk_qd_fs_same_target ( const char *a, const char *b ) {
    if ( !a || !b ) return false;
    if ( mzdsk_qd_fs_paths_same ( a, b ) ) return true;
#ifdef _WIN32
    /* index souboru platí, jen dokud je soubor otevřený: oba handly proto zároveň */
    BY_HANDLE_FILE_INFORMATION ia, ib;
    bool same = false;
    HANDLE ha = mzdsk_qd_fs_open_identity ( a, &ia );
    if ( ha == INVALID_HANDLE_VALUE ) return false;
    HANDLE hb = mzdsk_qd_fs_open_identity ( b, &ib );
    if ( hb != INVALID_HANDLE_VALUE ) {
        same = ( ia.dwVolumeSerialNumber == ib.dwVolumeSerialNumber ) && ( ia.nFileIndexHigh == ib.nFileIndexHigh )
            && ( ia.nFileIndexLow == ib.nFileIndexLow );
        CloseHandle ( hb );
    };
    CloseHandle ( ha );
    return same;
#else
    struct stat sa, sb;
    return ( stat ( a, &sa ) == 0 ) && ( stat ( b, &sb ) == 0 ) && ( sa.st_dev == sb.st_dev ) && ( sa.st_ino == sb.st_ino );
#endif
}


int mzdsk_qd_fs_read_file ( const char *path_utf8, uint32_t max, uint8_t **data, uint32_t *size ) {
    if ( data ) *data = NULL;
    if ( size ) *size = 0;
    if ( !path_utf8 || !data || !size ) {
        errno = EINVAL;
        return -1;
    };
    FILE *fh = mzdsk_qd_fs_fopen ( path_utf8, "rb" );
    if ( !fh ) return -1;

    /* délka a druh souboru z otevřeného deskriptoru (ne podle jména) */
    uint64_t fsize = 0;
    bool regular = false;
#ifdef _WIN32
    struct _stat64 st;
    if ( _fstat64 ( _fileno ( fh ), &st ) == 0 ) {
        regular = ( ( st.st_mode & _S_IFMT ) == _S_IFREG );
        fsize = ( st.st_size > 0 ) ? ( uint64_t ) st.st_size : 0;
    } else {
        int e = errno;
        fclose ( fh );
        errno = e;
        return -1;
    };
#else
    struct stat st;
    if ( fstat ( fileno ( fh ), &st ) == 0 ) {
        regular = S_ISREG ( st.st_mode );
        fsize = ( st.st_size > 0 ) ? ( uint64_t ) st.st_size : 0;
    } else {
        int e = errno;
        fclose ( fh );
        errno = e;
        return -1;
    };
#endif
    if ( !regular ) {
        fclose ( fh );
        errno = EINVAL;
        return -1;
    };
    if ( fsize > max ) {
        fclose ( fh );
        errno = EFBIG;
        return -1;
    };

    uint32_t n = ( uint32_t ) fsize;
    uint8_t *buf = malloc ( n ? n : 1 );
    if ( !buf ) {
        fclose ( fh );
        errno = ENOMEM;
        return -1;
    };
    size_t got = n ? fread ( buf, 1, n, fh ) : 0;
    /* soubor delší, než hlásila velikost (mezitím rostl), se bere jako chyba čtení */
    bool extra = ( fgetc ( fh ) != EOF );
    fclose ( fh );
    if ( ( got != n ) || extra ) {
        free ( buf );
        errno = EIO;
        return -1;
    };
    *data = buf;
    *size = n;
    return 0;
}


int mzdsk_qd_fs_write_replace ( const char *path_utf8, const void *a, size_t a_size,
                                const void *b, size_t b_size ) {
    if ( !path_utf8 || !path_utf8[0] || ( !a && a_size ) || ( !b && b_size ) ) {
        errno = EINVAL;
        return -1;
    };

    /* jedinečné dočasné jméno vedle cíle, vytvořené výhradně (cizí soubor se nepřepíše) */
    size_t plen = strlen ( path_utf8 );
    size_t tlen = plen + sizeof ( ".qdtmp-999" );
    char *tmp = malloc ( tlen );
    if ( !tmp ) {
        errno = ENOMEM;
        return -1;
    };
    int fd = -1;
    for ( int seq = 0; seq <= MZDSK_QD_FS_TMP_MAX_SEQ; seq++ ) {
        if ( seq == 0 ) snprintf ( tmp, tlen, "%s.qdtmp", path_utf8 );
        else snprintf ( tmp, tlen, "%s.qdtmp-%d", path_utf8, seq );
        fd = mzdsk_qd_fs_create_excl ( tmp );
        if ( fd >= 0 ) break;
        if ( errno != EEXIST ) {
            int e = errno;
            free ( tmp );
            errno = e;
            return -1;
        };
    };
    if ( fd < 0 ) {
        free ( tmp );
        errno = EEXIST;
        return -1;
    };

#ifdef _WIN32
    FILE *fh = _fdopen ( fd, "wb" );
#else
    FILE *fh = fdopen ( fd, "wb" );
#endif
    int err = 0;
    if ( !fh ) {
        err = errno ? errno : EIO;
#ifdef _WIN32
        _close ( fd );
#else
        close ( fd );
#endif
    } else {
        errno = 0;
        if ( ( a_size && ( fwrite ( a, 1, a_size, fh ) != a_size ) )
             || ( b_size && ( fwrite ( b, 1, b_size, fh ) != b_size ) ) ) {
            err = errno ? errno : EIO;
        };
        if ( !err && ( fflush ( fh ) != 0 ) ) err = errno ? errno : EIO;
        errno = 0;
        if ( ( fclose ( fh ) != 0 ) && !err ) err = errno ? errno : EIO;
    };
    if ( !err && ( mzdsk_qd_fs_replace ( tmp, path_utf8 ) != 0 ) ) err = errno ? errno : EIO;
    if ( err ) {
        /* smaže se jen vlastní dočasný soubor (vytvořený výhradně výše) */
        ( void ) mzdsk_qd_fs_remove ( tmp );
        free ( tmp );
        errno = err;
        return -1;
    };
    free ( tmp );
    return 0;
}
