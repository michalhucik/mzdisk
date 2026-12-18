/**
 * @file   mzdsk_qd_io.c
 * @author Michal Hucik <hucik@ordoz.com>
 * @brief  Model Quick Disku: převod MZQ <-> QDF se zprávou o ztrátách a bezpečné uložení obrazu.
 *
 * Popis rozhraní je v mzdsk_qd.h.
 *
 * - **Převod** (mzdsk_qd_convert()) staví na převodech knihovny qd
 *   (qd_qdf_to_mzq(), qd_qdf_from_mzq()) a ke zprávě st_QD_CONV_REPORT
 *   přidává neznámé bajty zdroje mimo bloky podle R3, R-C, R-D, R-K a R-L
 *   (mzdsk_qd_unknown_bytes()) a rozhodnutí, zda převod potřebuje souhlas
 *   se ztrátou (design `devdocs/quick-disk/design.md`, Výchozí volby,
 *   Convert). Zdroj bez bloků odmítne dřív, než se výstup sestaví.
 * - **Uložení** (mzdsk_qd_save_image()) postupem
 *   generic_driver_save_memory_safe() (obnovovací kopie, pak přepis cíle
 *   bez počátečního zkrácení, fáze a hlášení v st_GENERIC_DRIVER_RESCUE),
 *   ale vlastní implementací nad mzdsk_qd_fs_* s cestou v UTF-8 i na
 *   Windows (otevřený bod R-F, finální review C1).
 *
 * Globální stav má jen testovací vložení chyby uložení
 * (mzdsk_qd_test_save_fault()); modul nic nevypisuje.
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

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

#include "mzdsk_qd.h"
#include "mzdsk_qd_fs.h"
#include "../qd/qd_mzq.h"
#include "../qd/qd_qdf.h"
#include "../generic_driver/generic_driver.h"


/* ------------------------------------------------------------------------
 * Převod
 * ------------------------------------------------------------------------ */


/**
 * @brief Rozhodne, zda převod potřebuje souhlas se ztrátou (invariant st_MZDSK_QD_CONV::needs_accept).
 *
 * Ztráta = qd_conv_report_lossy() (vynechaný nebo vadný blok v rozsahu
 * počtu, jiný rozbor výsledku), nebo vynechaný useknutý blok, vadný konec
 * za rozsahem počtu, surový blok a neznámé bajty mimo bloky. `bad_tails`
 * pokrývá už qd_conv_report_lossy(); `stray_bytes` se nepočítá (zahrnuje
 * i známé bajty, ty zastupuje `unknown_dropped`).
 *
 * @param info Zpráva s vyplněnými `rep` a `unknown_dropped`.
 * @return true = převod ztrácí data.
 */
static bool mzdsk_qd_conv_needs_accept ( const st_MZDSK_QD_CONV *info ) {
    return ( qd_conv_report_lossy ( &info->rep ) == 1 )
           || ( info->rep.dropped != 0 )
           || ( info->rep.extra_dropped != 0 )
           || ( info->rep.extra_bad_tails != 0 )
           || ( info->rep.raw_blocks != 0 )
           || ( info->unknown_dropped != 0 );
}


en_MZDSK_QD_RES mzdsk_qd_convert ( const st_MZDSK_QD_DOC *src, en_QD_FORMAT to, st_QD_IMAGE *out,
                                   st_MZDSK_QD_CONV *info ) {
    st_MZDSK_QD_CONV local;
    if ( !info ) info = &local;
    memset ( info, 0, sizeof ( *info ) );
    if ( out ) memset ( out, 0, sizeof ( *out ) );

    if ( !src || !out || !src->img.data || ( src->img.size == 0 )
         || ( ( to != QD_FORMAT_MZQ ) && ( to != QD_FORMAT_QDF ) ) ) {
        info->lib_err = QD_ERROR_ARG;
        return MZDSK_QD_ERR_LIB;
    };
    const en_QD_FORMAT from = src->img.format;
    if ( ( from != QD_FORMAT_MZQ ) && ( from != QD_FORMAT_QDF ) ) {
        info->lib_err = QD_ERROR_FORMAT;
        return MZDSK_QD_ERR_LIB;
    };
    /* převod do téhož formátu není převod (kopie patří Save Copy As) */
    if ( to == from ) {
        info->lib_err = QD_ERROR_ARG;
        return MZDSK_QD_ERR_LIB;
    };

    /* rozbor zdroje: bloky, data mimo bloky a neznámé bajty (R3, R-C, R-D, R-K, R-L) */
    st_QD_LAYOUT layout;
    en_QD_ERROR err = qd_image_scan ( &src->img, &layout );
    if ( err != QD_OK ) {
        info->lib_err = err;
        return MZDSK_QD_ERR_LIB;
    };
    uint32_t track_size = 0;
    const uint8_t *track = qd_image_track ( &src->img, &track_size );
    info->unknown_dropped = mzdsk_qd_unknown_bytes ( track, track_size, &layout, NULL );
    info->rep.blocks_in = layout.n_blocks;
    info->rep.stray_bytes = qd_layout_stray_bytes ( track, &layout );
    const uint32_t n_blocks = layout.n_blocks;
    qd_layout_free ( &layout );
    info->needs_accept = mzdsk_qd_conv_needs_accept ( info );

    if ( n_blocks == 0 ) return MZDSK_QD_ERR_NO_BLOCKS;

    /* knihovna zprávu na začátku vynuluje a vyplní celou (po chybě neúplnou) */
    if ( to == QD_FORMAT_MZQ ) {
        err = qd_qdf_to_mzq ( &src->img, MZDSK_QD_CONVERT_MZQ_PAD, out, &info->rep );
    } else {
        err = qd_qdf_from_mzq ( &src->img, out, &info->rep );
    };
    info->needs_accept = mzdsk_qd_conv_needs_accept ( info );
    if ( err != QD_OK ) {
        /* knihovna výstup při chybě vynuluje; pro jistotu ho uvolníme sami */
        qd_image_free ( out );
        info->lib_err = err;
        return MZDSK_QD_ERR_LIB;
    };
    return MZDSK_QD_OK;
}


/* ------------------------------------------------------------------------
 * Uložení
 *
 * Stejný postup a stejné hlášení jako generic_driver_save_memory_safe()
 * (obnovovací kopie vedle cíle, pak přepis cíle bez počátečního zkrácení),
 * jen všechny soubory jdou přes mzdsk_qd_fs_* s cestou v UTF-8 (Windows přes
 * UTF-16). generic_driver se tu nepoužívá: bez GLib otevírá úzkou cestou
 * a na Windows by cesta mimo ASCII skončila souborem s jiným jménem.
 * ------------------------------------------------------------------------ */


#ifdef _WIN32
/** @brief FILE* nad deskriptorem CRT (Windows: _fdopen()). */
#define MZDSK_QD_FDOPEN( fd, mode ) _fdopen ( fd, mode )
/** @brief Deskriptor CRT souboru FILE* (Windows: _fileno()). */
#define MZDSK_QD_FILENO( fh ) _fileno ( fh )
/** @brief Zavření deskriptoru CRT (Windows: _close()). */
#define MZDSK_QD_FDCLOSE( fd ) _close ( fd )
#else
/** @brief FILE* nad deskriptorem (POSIX fdopen()). */
#define MZDSK_QD_FDOPEN( fd, mode ) fdopen ( fd, mode )
/** @brief Deskriptor souboru FILE* (POSIX fileno()). */
#define MZDSK_QD_FILENO( fh ) fileno ( fh )
/** @brief Zavření deskriptoru (POSIX close()). */
#define MZDSK_QD_FDCLOSE( fd ) close ( fd )
#endif

/** @brief Velikost bloku při porovnání obnovovací kopie s obrazem (B). */
#define MZDSK_QD_RESCUE_CMP_CHUNK 65536u
/** @brief Nejvyšší pořadové číslo `-N` jména obnovovací kopie v téže sekundě (jako generic_driver). */
#define MZDSK_QD_RESCUE_MAX_SEQ 999

/** @brief Fáze, ve které má uložení testovacím vložením selhat (NONE = vypnuto; mzdsk_qd_test_save_fault()). */
static en_GENERIC_DRIVER_SAVE_PHASE s_qd_fault_phase = GENERIC_DRIVER_SAVE_PHASE_NONE;
/** @brief Zbývající počet vložených selhání (> 0), záporné = pokaždé, 0 = vypnuto. */
static int s_qd_fault_count = 0;


void mzdsk_qd_test_save_fault ( en_GENERIC_DRIVER_SAVE_PHASE phase, int count ) {
    if ( ( count == 0 ) || ( phase <= GENERIC_DRIVER_SAVE_PHASE_NONE ) || ( phase >= GENERIC_DRIVER_SAVE_PHASE_COUNT ) ) {
        s_qd_fault_phase = GENERIC_DRIVER_SAVE_PHASE_NONE;
        s_qd_fault_count = 0;
        return;
    };
    s_qd_fault_phase = phase;
    s_qd_fault_count = count;
}


/**
 * @brief Má fáze testovacím vložením selhat? Započte jedno selhání.
 * @param phase Právě prováděná fáze.
 * @return true = selhat (vložená chyba), false = provést skutečnou operaci.
 */
static bool mzdsk_qd_fault_hit ( en_GENERIC_DRIVER_SAVE_PHASE phase ) {
    if ( ( phase != s_qd_fault_phase ) || ( phase == GENERIC_DRIVER_SAVE_PHASE_NONE ) || ( s_qd_fault_count == 0 ) ) {
        return false;
    };
    if ( s_qd_fault_count > 0 ) s_qd_fault_count--;
    return true;
}


/**
 * @brief Délka otevřeného souboru podle deskriptoru.
 * @param fd Deskriptor CRT.
 * @param size Výstup: délka v bajtech.
 * @return 0 = OK, -1 = chyba (errno podle CRT).
 */
static int mzdsk_qd_fd_size ( int fd, uint64_t *size ) {
#ifdef _WIN32
    struct _stat64 st;
    if ( _fstat64 ( fd, &st ) != 0 ) return -1;
#else
    struct stat st;
    if ( fstat ( fd, &st ) != 0 ) return -1;
#endif
    *size = ( uint64_t ) st.st_size;
    return 0;
}


/**
 * @brief Synchronizuje obsah souboru s úložištěm (POSIX fsync(), Windows _commit()).
 *
 * EINVAL, ENOTSUP a EOPNOTSUPP (souborový systém synchronizaci nepodporuje:
 * FUSE, sdílené složky virtuálních strojů, některé síťové svazky) se
 * počítají za úspěch, stejně jako v generic_driver; data už jsou zapsaná
 * (fflush() uspěl).
 * @param fd Deskriptor CRT (vyrovnávací paměť stdio už vyprázdněná).
 * @return 0 = OK nebo nepodporováno, -1 = chyba (errno).
 */
static int mzdsk_qd_fd_sync ( int fd ) {
#ifdef _WIN32
    int rc = _commit ( fd );
#else
    int rc = fsync ( fd );
#endif
    if ( rc == 0 ) return 0;
    if ( errno == EINVAL ) return 0;
#ifdef ENOTSUP
    if ( errno == ENOTSUP ) return 0;
#endif
#ifdef EOPNOTSUPP
    if ( errno == EOPNOTSUPP ) return 0;
#endif
    return rc;
}


/**
 * @brief Zkrátí soubor na zadanou délku (POSIX ftruncate(), Windows _chsize_s()).
 * @param fd Deskriptor CRT otevřený pro zápis.
 * @param size Nová délka.
 * @return 0 = OK, -1 = chyba (errno).
 */
static int mzdsk_qd_fd_truncate ( int fd, uint64_t size ) {
#ifdef _WIN32
    errno_t e = _chsize_s ( fd, ( __int64 ) size );
    if ( e != 0 ) {
        errno = e;
        return -1;
    };
    return 0;
#else
    return ftruncate ( fd, ( off_t ) size );
#endif
}


/**
 * @brief Best effort synchronizace adresáře, ve kterém právě vznikl soubor @p path (jen POSIX).
 *
 * Chyba se ignoruje a výsledek uložení nemění; errno volajícího zůstane. Na
 * Windows nic nedělá (stejně jako generic_driver).
 * @param path Cesta k souboru (UTF-8).
 */
static void mzdsk_qd_dir_sync ( const char *path ) {
#ifdef _WIN32
    ( void ) path;
#else
    int saved = errno;
    const char *slash = strrchr ( path, '/' );
    char *dir = NULL;
    if ( !slash ) dir = strdup ( "." );
    else if ( slash == path ) dir = strdup ( "/" );
    else {
        dir = malloc ( ( size_t ) ( slash - path ) + 1 );
        if ( dir ) {
            memcpy ( dir, path, ( size_t ) ( slash - path ) );
            dir[slash - path] = '\0';
        };
    };
    if ( dir ) {
        int flags = O_RDONLY;
#ifdef O_DIRECTORY
        flags |= O_DIRECTORY;
#endif
        int fd = open ( dir, flags );
        if ( fd >= 0 ) {
            ( void ) fsync ( fd );
            ( void ) close ( fd );
        };
        free ( dir );
    };
    errno = saved;
#endif
}


/**
 * @brief Zapíše celý blok do souboru (fáze RESCUE_WRITE nebo ORIG_WRITE).
 *
 * Vložená chyba zapíše polovinu bloku a skončí ENOSPC (krátký zápis
 * uprostřed, jako plný disk), stejně jako generic_driver.
 * @param fh Soubor otevřený pro zápis.
 * @param ptr Data.
 * @param size Délka.
 * @param phase Fáze pro vložení chyby.
 * @return 0 = zapsáno celé, -1 = chyba (errno; neznámá chyba stdio = EIO).
 */
static int mzdsk_qd_write_all ( FILE *fh, const uint8_t *ptr, size_t size, en_GENERIC_DRIVER_SAVE_PHASE phase ) {
    if ( mzdsk_qd_fault_hit ( phase ) ) {
        if ( size / 2 ) ( void ) fwrite ( ptr, 1, size / 2, fh );
        errno = ENOSPC;
        return -1;
    };
    if ( size == 0 ) return 0;
    errno = 0;
    if ( fwrite ( ptr, 1, size, fh ) != size ) {
        if ( errno == 0 ) errno = EIO;
        return -1;
    };
    return 0;
}


/**
 * @brief Jméno obnovovací kopie vedle cíle: `<cesta bez přípony>.rescue-<stamp>[-<seq>].<přípona>`.
 *
 * Stejné pravidlo jako generic_driver: přípona je část jména souboru od
 * poslední tečky (tečka na začátku jména příponu nezačíná), oddělovač
 * adresářů je '/', na Windows i '\\'.
 * @param filename Cíl (UTF-8).
 * @param stamp Čas "YYYYMMDD-HHMMSS".
 * @param seq Pořadí jména (0 = bez `-N`).
 * @return Nový řetězec (malloc(), uvolní volající free()), NULL = nedostatek paměti.
 */
static char* mzdsk_qd_rescue_name ( const char *filename, const char *stamp, int seq ) {
    const char *base = filename;
    for ( const char *p = filename; *p; p++ ) {
#ifdef _WIN32
        if ( ( *p == '/' ) || ( *p == '\\' ) ) base = p + 1;
#else
        if ( *p == '/' ) base = p + 1;
#endif
    };
    const char *dot = strrchr ( base, '.' );
    if ( dot == base ) dot = NULL;
    size_t stem_len = dot ? ( size_t ) ( dot - filename ) : strlen ( filename );
    const char *ext = dot ? dot : "";
    char seqbuf[16] = "";
    if ( seq > 0 ) snprintf ( seqbuf, sizeof ( seqbuf ), "-%d", seq );
    size_t len = stem_len + strlen ( ".rescue-" ) + strlen ( stamp ) + strlen ( seqbuf ) + strlen ( ext ) + 1;
    char *out = malloc ( len );
    if ( !out ) return NULL;
    memcpy ( out, filename, stem_len );
    snprintf ( &out[stem_len], len - stem_len, ".rescue-%s%s%s", stamp, seqbuf, ext );
    return out;
}


/**
 * @brief Shoduje se soubor délkou i obsahem s obrazem?
 * @param path Soubor (UTF-8).
 * @param ptr Obraz.
 * @param size Délka obrazu.
 * @return true = shoda bajt po bajtu; false = jiný obsah, jiná délka nebo nejde přečíst.
 */
static bool mzdsk_qd_file_matches ( const char *path, const uint8_t *ptr, size_t size ) {
    FILE *fh = mzdsk_qd_fs_fopen ( path, "rb" );
    if ( !fh ) return false;
    uint64_t fsize = 0;
    bool same = ( mzdsk_qd_fd_size ( MZDSK_QD_FILENO ( fh ), &fsize ) == 0 ) && ( fsize == ( uint64_t ) size );
    uint8_t *buf = same ? malloc ( MZDSK_QD_RESCUE_CMP_CHUNK ) : NULL;
    if ( same && !buf ) same = false;
    size_t off = 0;
    while ( same && ( off < size ) ) {
        size_t n = size - off;
        if ( n > MZDSK_QD_RESCUE_CMP_CHUNK ) n = MZDSK_QD_RESCUE_CMP_CHUNK;
        if ( fread ( buf, 1, n, fh ) != n ) same = false;
        else if ( memcmp ( buf, &ptr[off], n ) != 0 ) same = false;
        off += n;
    };
    free ( buf );
    fclose ( fh );
    return same;
}


/**
 * @brief Vytvoří úplnou obnovovací kopii obrazu vedle cíle.
 *
 * Nový soubor (mzdsk_qd_fs_create_excl()), zápis, fflush(), synchronizace,
 * kontrola délky, fclose(), pak best effort synchronizace adresáře (POSIX).
 * Při chybě se nedokončený soubor smaže.
 * @param filename Cíl (UTF-8), podle něj jméno kopie.
 * @param ptr Obraz.
 * @param size Délka obrazu.
 * @param out_path Výstup: cesta k úplné kopii (malloc(), vlastní volající), NULL při chybě.
 * @param phase Výstup: fáze chyby (při úspěchu beze změny).
 * @return 0 = kopie je úplná a zavřená, -1 = chyba (errno = první chyba).
 */
static int mzdsk_qd_rescue_create ( const char *filename, const uint8_t *ptr, size_t size,
                                    char **out_path, en_GENERIC_DRIVER_SAVE_PHASE *phase ) {
    *out_path = NULL;

    char stamp[32];
    time_t now = time ( NULL );
    struct tm tmv;
    memset ( &tmv, 0, sizeof ( tmv ) );
#ifdef _WIN32
    ( void ) localtime_s ( &tmv, &now );
#else
    ( void ) localtime_r ( &now, &tmv );
#endif
    if ( 0 == strftime ( stamp, sizeof ( stamp ), "%Y%m%d-%H%M%S", &tmv ) ) strcpy ( stamp, "00000000-000000" );

    if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_OPEN ) ) {
        *phase = GENERIC_DRIVER_SAVE_PHASE_RESCUE_OPEN;
        errno = EACCES;
        return -1;
    };
    char *path = NULL;
    int fd = -1;
    for ( int seq = 0; seq <= MZDSK_QD_RESCUE_MAX_SEQ; seq++ ) {
        path = mzdsk_qd_rescue_name ( filename, stamp, seq );
        if ( !path ) {
            *phase = GENERIC_DRIVER_SAVE_PHASE_RESCUE_OPEN;
            errno = ENOMEM;
            return -1;
        };
        fd = mzdsk_qd_fs_create_excl ( path );
        if ( fd >= 0 ) break;
        int e = errno;
        free ( path );
        path = NULL;
        if ( e != EEXIST ) {
            *phase = GENERIC_DRIVER_SAVE_PHASE_RESCUE_OPEN;
            errno = e;
            return -1;
        };
    };
    if ( fd < 0 ) {
        *phase = GENERIC_DRIVER_SAVE_PHASE_RESCUE_OPEN;
        errno = EEXIST;
        return -1;
    };

    FILE *fh = MZDSK_QD_FDOPEN ( fd, "wb" );
    if ( !fh ) {
        int e = errno;
        MZDSK_QD_FDCLOSE ( fd );
        ( void ) mzdsk_qd_fs_remove ( path );
        free ( path );
        *phase = GENERIC_DRIVER_SAVE_PHASE_RESCUE_OPEN;
        errno = e ? e : EIO;
        return -1;
    };

    en_GENERIC_DRIVER_SAVE_PHASE ph = GENERIC_DRIVER_SAVE_PHASE_NONE;
    int err = 0;
    if ( mzdsk_qd_write_all ( fh, ptr, size, GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE ) != 0 ) {
        ph = GENERIC_DRIVER_SAVE_PHASE_RESCUE_WRITE;
        err = errno;
    };
    if ( !ph ) {
        if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_FLUSH ) ) err = ENOSPC;
        else if ( fflush ( fh ) != 0 ) err = errno ? errno : EIO;
        if ( err ) ph = GENERIC_DRIVER_SAVE_PHASE_RESCUE_FLUSH;
    };
    if ( !ph ) {
        if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_SYNC ) ) err = EIO;
        else if ( mzdsk_qd_fd_sync ( MZDSK_QD_FILENO ( fh ) ) != 0 ) err = errno ? errno : EIO;
        if ( err ) ph = GENERIC_DRIVER_SAVE_PHASE_RESCUE_SYNC;
    };
    if ( !ph ) {
        uint64_t got = 0;
        if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_SIZE ) ) err = EIO;
        else if ( mzdsk_qd_fd_size ( MZDSK_QD_FILENO ( fh ), &got ) != 0 ) err = errno ? errno : EIO;
        else if ( got != ( uint64_t ) size ) err = EIO;
        if ( err ) ph = GENERIC_DRIVER_SAVE_PHASE_RESCUE_SIZE;
    };
    errno = 0;
    int close_rc = fclose ( fh );
    int close_err = errno;
    if ( !ph ) {
        if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_RESCUE_CLOSE ) ) err = EIO;
        else if ( close_rc != 0 ) err = close_err ? close_err : EIO;
        if ( err ) ph = GENERIC_DRIVER_SAVE_PHASE_RESCUE_CLOSE;
    };
    if ( ph ) {
        /* nedokončenou kopii nikdy nenabízet */
        ( void ) mzdsk_qd_fs_remove ( path );
        free ( path );
        *phase = ph;
        errno = err ? err : EIO;
        return -1;
    };
    mzdsk_qd_dir_sync ( path );
    *out_path = path;
    return 0;
}


/**
 * @brief Přepíše cíl obrazem bez počátečního zkrácení (chybějící případně vytvoří).
 *
 * "r+b" (existující soubor se otevřením nezkrátí), zápis od začátku,
 * fflush(), synchronizace, zkrácení na délku obrazu jen u delšího souboru
 * (a znovu synchronizace), fclose(). Soubor se zavře i po chybě.
 * Chybí-li cíl (ENOENT) a @p flags obsahuje GENERIC_DRIVER_SAVE_CREATE_MISSING,
 * vytvoří se výhradně jako nový (soubor, který mezitím vznikl, se nepřepíše:
 * ORIG_OPEN, EEXIST); bez příznaku chybějící cíl = ORIG_OPEN s ENOENT.
 * @param filename Cíl (UTF-8).
 * @param ptr Obraz.
 * @param size Délka obrazu.
 * @param flags en_GENERIC_DRIVER_SAVE_FLAGS.
 * @param phase Výstup: fáze první chyby (při úspěchu beze změny).
 * @return 0 = cíl zapsaný a zavřený, -1 = chyba (errno = první chyba).
 */
static int mzdsk_qd_orig_overwrite ( const char *filename, const uint8_t *ptr, size_t size, unsigned flags,
                                     en_GENERIC_DRIVER_SAVE_PHASE *phase ) {
    FILE *fh = NULL;
    bool created = false;
    errno = 0;
    if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_ORIG_OPEN ) ) errno = EACCES;
    else {
        fh = mzdsk_qd_fs_fopen ( filename, "r+b" );
        if ( !fh && ( errno == ENOENT ) && ( flags & GENERIC_DRIVER_SAVE_CREATE_MISSING ) ) {
            int fd = mzdsk_qd_fs_create_excl ( filename );
            if ( fd >= 0 ) {
                errno = 0;
                fh = MZDSK_QD_FDOPEN ( fd, "wb" );
                if ( !fh ) {
                    int e = errno;
                    MZDSK_QD_FDCLOSE ( fd );
                    ( void ) mzdsk_qd_fs_remove ( filename );
                    errno = e ? e : EIO;
                } else {
                    created = true;
                };
            };
        };
    };
    if ( !fh ) {
        *phase = GENERIC_DRIVER_SAVE_PHASE_ORIG_OPEN;
        if ( errno == 0 ) errno = EIO;
        return -1;
    };

    en_GENERIC_DRIVER_SAVE_PHASE ph = GENERIC_DRIVER_SAVE_PHASE_NONE;
    int err = 0;
    if ( fseek ( fh, 0, SEEK_SET ) != 0 ) {
        ph = GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE;
        err = errno ? errno : EIO;
    } else if ( mzdsk_qd_write_all ( fh, ptr, size, GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE ) != 0 ) {
        ph = GENERIC_DRIVER_SAVE_PHASE_ORIG_WRITE;
        err = errno;
    };
    if ( !ph ) {
        if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_ORIG_FLUSH ) ) err = ENOSPC;
        else if ( fflush ( fh ) != 0 ) err = errno ? errno : EIO;
        if ( err ) ph = GENERIC_DRIVER_SAVE_PHASE_ORIG_FLUSH;
    };
    if ( !ph ) {
        if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_ORIG_SYNC ) ) err = EIO;
        else if ( mzdsk_qd_fd_sync ( MZDSK_QD_FILENO ( fh ) ) != 0 ) err = errno ? errno : EIO;
        if ( err ) ph = GENERIC_DRIVER_SAVE_PHASE_ORIG_SYNC;
    };
    if ( !ph ) {
        int fd = MZDSK_QD_FILENO ( fh );
        uint64_t cur = 0;
        if ( mzdsk_qd_fd_size ( fd, &cur ) != 0 ) err = errno ? errno : EIO;
        else if ( cur > ( uint64_t ) size ) {
            if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_ORIG_TRUNCATE ) ) err = EIO;
            else if ( mzdsk_qd_fd_truncate ( fd, ( uint64_t ) size ) != 0 ) err = errno ? errno : EIO;
            else if ( mzdsk_qd_fd_sync ( fd ) != 0 ) err = errno ? errno : EIO;
        };
        if ( err ) ph = GENERIC_DRIVER_SAVE_PHASE_ORIG_TRUNCATE;
    };
    errno = 0;
    int close_rc = fclose ( fh );
    int close_err = errno;
    if ( !ph ) {
        if ( mzdsk_qd_fault_hit ( GENERIC_DRIVER_SAVE_PHASE_ORIG_CLOSE ) ) err = EIO;
        else if ( close_rc != 0 ) err = close_err ? close_err : EIO;
        if ( err ) ph = GENERIC_DRIVER_SAVE_PHASE_ORIG_CLOSE;
    };
    if ( ph ) {
        *phase = ph;
        errno = err ? err : EIO;
        return -1;
    };
    if ( created ) mzdsk_qd_dir_sync ( filename );
    return 0;
}


/**
 * @brief Zapíše do struktury obnovovací kopie selhání a vrátí MZDSK_QD_ERR_IO.
 *
 * @param rescue Struktura volajícího (nesmí být NULL).
 * @param phase Fáze chyby (NONE = odmítnutí před zápisem).
 * @param err errno chyby (0 = neznámé, zapíše se EIO).
 * @return MZDSK_QD_ERR_IO (errno = `rescue->fail_errno`).
 */
static en_MZDSK_QD_RES mzdsk_qd_save_failed ( st_GENERIC_DRIVER_RESCUE *rescue, en_GENERIC_DRIVER_SAVE_PHASE phase,
                                              int err ) {
    rescue->fail_phase = phase;
    rescue->fail_errno = err ? err : EIO;
    errno = rescue->fail_errno;
    return MZDSK_QD_ERR_IO;
}


en_MZDSK_QD_RES mzdsk_qd_save_image ( const st_QD_IMAGE *img, const char *path_utf8, unsigned flags,
                                      st_GENERIC_DRIVER_RESCUE *rescue ) {
    if ( !rescue ) {
        errno = EINVAL;
        return MZDSK_QD_ERR_IO;
    };
    rescue->fail_phase = GENERIC_DRIVER_SAVE_PHASE_NONE;
    rescue->fail_errno = 0;
    rescue->fallback_phase = GENERIC_DRIVER_SAVE_PHASE_NONE;
    rescue->fallback_errno = 0;
    if ( !img || !img->data || ( img->size == 0 ) || !path_utf8 || !path_utf8[0] ) {
        return mzdsk_qd_save_failed ( rescue, GENERIC_DRIVER_SAVE_PHASE_NONE, EINVAL );
    };

    const uint8_t *ptr = img->data;
    const size_t size = img->size;
    en_GENERIC_DRIVER_SAVE_PHASE ph = GENERIC_DRIVER_SAVE_PHASE_NONE;

    /* 1. úplná obnovovací kopie (nebo dřívější, pokud se bajtově shoduje) */
    if ( !( rescue->path && mzdsk_qd_file_matches ( rescue->path, ptr, size ) ) ) {
        char *fresh = NULL;
        if ( mzdsk_qd_rescue_create ( path_utf8, ptr, size, &fresh, &ph ) != 0 ) {
            /* cíl netknutý; dřívější úplná kopie (je-li) zůstává */
            return mzdsk_qd_save_failed ( rescue, ph, errno );
        };
        if ( rescue->path ) {
            /* starší kopie téhož obrazu: nahradila ji úplná novější; neúspěch smazání
               nevadí (soubor zůstane jako další zachráněná data), modul nic nevypisuje */
            ( void ) mzdsk_qd_fs_remove ( rescue->path );
            free ( rescue->path );
        };
        rescue->path = fresh;
    };

    /* 2. přepis cíle; při chybě kopie zůstává pro obnovu */
    if ( mzdsk_qd_orig_overwrite ( path_utf8, ptr, size, flags, &ph ) != 0 ) {
        return mzdsk_qd_save_failed ( rescue, ph, errno );
    };

    /* 3. cíl je celý a zavřený: kopie už není potřeba */
    ( void ) mzdsk_qd_fs_remove ( rescue->path );
    free ( rescue->path );
    rescue->path = NULL;
    return MZDSK_QD_OK;
}
