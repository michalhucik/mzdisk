/**
 * @file config_paths.c
 * @brief Rozhodování o cestách nastavení GUI (viz config_paths.h).
 *
 * Čistě C modul bez SDL a ImGui; souborové operace jdou přes fs_utf8.h.
 * Nic nevypisuje.
 *
 * @par Licence:
 * GNU General Public License v3 (GPLv3)
 */

#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "config_paths.h"
#include "config.h"
#include "fs_utf8.h"


/** @brief Jméno pokusného souboru pro zkoušku zápisu (za ním ".<pid>"). */
#define MZDISK_PATHS_WRITE_TEST_NAME ".mzdisk-write-test"

/** @brief Předpona dočasného souboru atomického zápisu (za ní "<pid>"); musí odpovídat config.c. */
#define MZDISK_PATHS_TMP_INFIX ".tmp."


/**
 * @brief Zkontroluje, zda je adresář použitelný pro nastavení.
 *
 * Podmínky viz mzdisk_paths_choose_config_dir(). Vedlejší efekty: mkdir_p,
 * vytvoření a smazání pokusného souboru.
 *
 * @param dir      Kandidát (UTF-8), neprázdný.
 * @param out_size Velikost výstupního bufferu, do kterého se cesta zkopíruje.
 * @return true pokud je adresář použitelný.
 */
static bool paths_dir_usable ( const char *dir, size_t out_size )
{
    const long pid = (long) getpid();
    char name[64];

    /* nejdelší soubor, který config.c v adresáři vytvoří */
    snprintf ( name, sizeof ( name ), "%s%s%ld", MZDISK_CONFIG_FILENAME, MZDISK_PATHS_TMP_INFIX, pid );
    size_t len = strlen ( dir );
    size_t sep = ( len > 0 && ( dir[len - 1] == '/' || dir[len - 1] == '\\' ) ) ? 0 : 1;
    if ( len + sep + strlen ( name ) + 1 > MZDISK_CONFIG_PATH_MAX ) return false;
    if ( len + 1 > out_size ) return false;

    if ( mzdisk_fs_mkdir_p ( dir ) != 0 ) return false;
    if ( !mzdisk_fs_is_dir ( dir ) ) return false;

    char probe[MZDISK_CONFIG_PATH_MAX];
    snprintf ( name, sizeof ( name ), "%s.%ld", MZDISK_PATHS_WRITE_TEST_NAME, pid );
    if ( mzdisk_fs_path_join ( dir, name, probe, sizeof ( probe ) ) != 0 ) return false;
    FILE *f = mzdisk_fs_fopen ( probe, "wb" );
    if ( !f ) return false;
    int cl = fclose ( f );
    int rm = mzdisk_fs_remove ( probe );
    return ( cl == 0 && rm == 0 );
}


en_MZDISK_CFGDIR_SOURCE mzdisk_paths_choose_config_dir ( const char *env_dir, const char *pref_dir,
                                                         char *out, size_t out_size )
{
    if ( env_dir && env_dir[0] != '\0' && paths_dir_usable ( env_dir, out_size ) ) {
        memcpy ( out, env_dir, strlen ( env_dir ) + 1 );
        return MZDISK_CFGDIR_ENV;
    }
    if ( pref_dir && pref_dir[0] != '\0' && paths_dir_usable ( pref_dir, out_size ) ) {
        memcpy ( out, pref_dir, strlen ( pref_dir ) + 1 );
        return MZDISK_CFGDIR_PREF;
    }
    if ( out_size > 0 ) out[0] = '\0';
    return MZDISK_CFGDIR_CWD;
}


en_MZDISK_MIGRATE mzdisk_paths_migrate_config ( const char *config_dir, const char * const *src_dirs,
                                                int src_count, int *src_index )
{
    char dst[MZDISK_CONFIG_PATH_MAX];
    if ( !config_dir || config_dir[0] == '\0' ) return MZDISK_MIGRATE_NOT_NEEDED;
    if ( mzdisk_fs_path_join ( config_dir, MZDISK_CONFIG_FILENAME, dst, sizeof ( dst ) ) != 0 ) return MZDISK_MIGRATE_FAILED;
    if ( mzdisk_fs_is_file ( dst ) ) return MZDISK_MIGRATE_NOT_NEEDED;

    for ( int i = 0; src_dirs && i < src_count; i++ ) {
        char src[MZDISK_CONFIG_PATH_MAX];
        if ( !src_dirs[i] ) continue;
        if ( mzdisk_fs_path_join ( src_dirs[i], MZDISK_CONFIG_FILENAME, src, sizeof ( src ) ) != 0 ) continue;
        if ( !mzdisk_fs_is_file ( src ) ) continue;

        if ( mzdisk_fs_copy_file ( src, dst ) != 0 ) return MZDISK_MIGRATE_FAILED;

        /* rozložení oken: jen když cíl nemá vlastní; selhání výsledek nemění */
        char isrc[MZDISK_CONFIG_PATH_MAX], idst[MZDISK_CONFIG_PATH_MAX];
        if ( mzdisk_fs_path_join ( src_dirs[i], MZDISK_IMGUI_INI_FILENAME, isrc, sizeof ( isrc ) ) == 0 &&
             mzdisk_fs_path_join ( config_dir, MZDISK_IMGUI_INI_FILENAME, idst, sizeof ( idst ) ) == 0 &&
             mzdisk_fs_is_file ( isrc ) && !mzdisk_fs_is_file ( idst ) ) {
            (void) mzdisk_fs_copy_file ( isrc, idst );
        }
        if ( src_index ) *src_index = i;
        return MZDISK_MIGRATE_DONE;
    }
    return MZDISK_MIGRATE_NO_SOURCE;
}


void mzdisk_paths_resource_root ( const char *base_path, char *out, size_t out_size )
{
    if ( out_size == 0 ) return;
    out[0] = '\0';
    if ( !base_path || base_path[0] == '\0' ) return;

    char probe[MZDISK_CONFIG_PATH_MAX];
    if ( mzdisk_fs_path_join ( base_path, "ui_resources", probe, sizeof ( probe ) ) != 0 ) return;
    if ( !mzdisk_fs_is_dir ( probe ) ) return;
    size_t len = strlen ( base_path );
    if ( len + 1 > out_size ) return;
    memcpy ( out, base_path, len + 1 );
}


void mzdisk_paths_locale_dir ( const char *base_path, char *out, size_t out_size )
{
    if ( out_size == 0 ) return;
    if ( base_path && base_path[0] != '\0' ) {
        char cand[MZDISK_CONFIG_PATH_MAX];
        if ( mzdisk_fs_path_join ( base_path, "locale", cand, sizeof ( cand ) ) == 0 &&
             mzdisk_fs_is_dir ( cand ) && strlen ( cand ) + 1 <= out_size ) {
            memcpy ( out, cand, strlen ( cand ) + 1 );
            return;
        }
    }
    if ( mzdisk_fs_is_dir ( "locale" ) ) {
        snprintf ( out, out_size, "%s", "locale" );
        return;
    }
    snprintf ( out, out_size, "%s", "src/locale" );
}


int mzdisk_paths_manual ( const char * const *roots, int n_roots, const char *lang,
                          char *out, size_t out_size )
{
    if ( !out ) return -1;
    if ( out_size > 0 ) out[0] = '\0';
    if ( out_size == 0 ) return -1;

    /* "cs" -> adresář cz, vše ostatní -> en */
    const char *dir = ( lang && strcmp ( lang, "cs" ) == 0 ) ? "cz" : "en";
    char rels[3][128];
    snprintf ( rels[0], sizeof ( rels[0] ), "docs/%s/gui-mzdisk.html", dir );
    snprintf ( rels[1], sizeof ( rels[1] ), "docs-html/%s/gui-mzdisk.html", dir );
    snprintf ( rels[2], sizeof ( rels[2] ), "docs/%s/gui-mzdisk.md", dir );

    for ( int r = 0; r < n_roots && roots; r++ ) {
        if ( !roots[r] ) continue;
        for ( int i = 0; i < 3; i++ ) {
            char cand[MZDISK_CONFIG_PATH_MAX];
            if ( mzdisk_fs_path_join ( roots[r], rels[i], cand, sizeof ( cand ) ) != 0 ) continue;
            if ( !mzdisk_fs_stat ( cand, NULL, NULL, NULL ) ) continue;
            size_t len = strlen ( cand );
            if ( len + 1 > out_size ) return -1; /* nalezeno, ale nevejde se: neořezávat */
            memcpy ( out, cand, len + 1 );
            return 0;
        }
    }
    return -1;
}


void mzdisk_paths_lang_from_po_header ( const char *hdr, char *out, size_t out_size )
{
    if ( !out || out_size == 0 ) return;
    out[0] = '\0';
    if ( !hdr ) return;

    static const char key[] = "Language:";
    const size_t klen = sizeof ( key ) - 1;
    const char *p = hdr;
    /* Řádek "Language:" musí začínat na začátku hlavičky nebo za '\n' */
    while ( *p ) {
        if ( strncmp ( p, key, klen ) == 0 ) {
            p += klen;
            while ( *p == ' ' || *p == '\t' ) p++;
            size_t n = 0;
            while ( p[n] && p[n] != '\n' && p[n] != '\r' && p[n] != ' ' && p[n] != '\t' &&
                    p[n] != '_' && p[n] != '-' && p[n] != '.' && p[n] != '@' ) {
                n++;
            }
            if ( n > out_size - 1 ) n = out_size - 1;
            memcpy ( out, p, n );
            out[n] = '\0';
            return;
        }
        const char *nl = strchr ( p, '\n' );
        if ( !nl ) return;
        p = nl + 1;
    }
}


int mzdisk_paths_file_uri ( const char *path, char *out, size_t out_size )
{
    static const char hex[] = "0123456789ABCDEF";
    if ( out && out_size > 0 ) out[0] = '\0';
    if ( !path || !out || out_size == 0 ) return -1;

    const char *prefix;
    const unsigned char c0 = (unsigned char) path[0];
    const bool drive = ( ( c0 >= 'A' && c0 <= 'Z' ) || ( c0 >= 'a' && c0 <= 'z' ) ) && path[1] == ':';
    if ( drive ) prefix = "file:///";
    else if ( c0 == '/' || c0 == '\\' ) prefix = "file://";
    else return -1;

    /* shell Windows soubor podle %XX s bajty UTF-8 nenajde (bug 2026-12-17-030) */
    const bool windows = drive || c0 == '\\';

    size_t pos = strlen ( prefix );
    if ( pos + 1 > out_size ) return -1;
    memcpy ( out, prefix, pos );

    for ( const unsigned char *p = (const unsigned char *) path; *p; p++ ) {
        unsigned char c = ( *p == '\\' ) ? '/' : *p;
        bool plain = ( c >= 'A' && c <= 'Z' ) || ( c >= 'a' && c <= 'z' ) || ( c >= '0' && c <= '9' ) ||
                     c == '-' || c == '.' || c == '_' || c == '~' || c == '/' || c == ':' ||
                     ( windows && c >= 0x80 );
        size_t need = plain ? 1 : 3;
        if ( pos + need + 1 > out_size ) {
            out[0] = '\0';
            return -1;
        }
        if ( plain ) {
            out[pos++] = (char) c;
        } else {
            out[pos++] = '%';
            out[pos++] = hex[c >> 4];
            out[pos++] = hex[c & 15];
        }
    }
    out[pos] = '\0';
    return 0;
}


/**
 * @brief Je cesta kořenem svazku ("/", "//", "\\", "C:", "C:\\", "C:/")?
 * @param p Cesta (neprázdná).
 * @return true = kořen.
 */
static bool paths_is_root ( const char *p )
{
    if ( ( ( p[0] >= 'A' && p[0] <= 'Z' ) || ( p[0] >= 'a' && p[0] <= 'z' ) ) && p[1] == ':' ) p += 2;
    while ( *p == '/' || *p == '\\' ) p++;
    return *p == '\0';
}


const char *mzdisk_paths_dialog_fallback ( const char *cwd, const char *documents, const char *home )
{
    if ( cwd && cwd[0] != '\0' && !paths_is_root ( cwd ) ) return cwd;
    if ( documents && documents[0] != '\0' ) return documents;
    if ( home && home[0] != '\0' ) return home;
    return "";
}
